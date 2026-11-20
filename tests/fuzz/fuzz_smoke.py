#!/usr/bin/env python3
"""变异 fuzz 冒烟入口（ADR-0055 / TC-072）。

把种子语料做确定性随机变异，喂给 ``tatum``，只判三条：

1. 退出码必须属于契约集合 ``{0, 1, 2}``（``keywords.md`` §11：0 成功、
   1 处理错误、2 用法错误）。Windows 上的崩溃会以 ``0xC0000005`` 这类
   大数或负数出现，一律判红。
2. stderr 不含 sanitizer 报告（``AddressSanitizer`` / ``runtime error``）。
   在 ASan 构建上这是「有没有越界」的唯一直接证据。
3. 单轮不超过 ``--timeout`` 秒（默认 10）。死循环与指数级展开在这里暴露。

**不比诊断文本、不要求一定编出字节**——找语义错误是 golden 与对拍的活，
fuzz 只负责「不许崩、不许卡」。

用法::

    # 常规树（CTest 里就是这么跑的）
    python tests/fuzz/fuzz_smoke.py --tatum build/bin/Debug/tatum.exe

    # ASan 树长跑（ADR-0055 D6）
    python tests/fuzz/fuzz_smoke.py \
        --tatum build-asan/bin/Debug/tatum.exe --iterations 2000

    # 判据自检：注入人造结果，确认三条判据真的会红
    python tests/fuzz/fuzz_smoke.py --self-test

同一 ``--seed`` 必得同一序列（``random.Random(seed)``），失败可复现。
"""

from __future__ import annotations

import argparse
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time

OK_EXIT_CODES = (0, 1, 2)
SANITIZER_MARKERS = ("AddressSanitizer", "runtime error")

# 变异用的词汇池：都是「能进入语法深处」的片段，纯随机字节大多死在第
# 一行，覆盖不到编码器。含非 ASCII 与 NUL 也是为了打词法与文本池。
VOCAB = [
    b"bits 64\n",
    b"bits 16\n",
    b"bits 32\n",
    b"org 0x100\n",
    b"section .text\n",
    b"%macro m 1\n",
    b"%endmacro\n",
    b"%rep 8\n%endrep\n",
    b"%if 1\n%else\n%endif\n",
    b"#macro m(a)\n#endmacro\n",
    b"#for i in 1, 2, 3\n#endfor\n",
    b"cpu 8086\n",
    b"cpu skylake\n",
    b"mov rax, [rbx+rcx*4+0x10]\n",
    b"mov ax, word [bx+si]\n",
    b"vaddps zmm0{k1}{z}, zmm1, [rax]{1to16}\n",
    b"cs xlatb\n",
    b"rep movsb\n",
    b"lock add dword [rax], 1\n",
    b"db 0x90, 'abc', 0\n",
    b"dd 0x11223344\n",
    b"jmp .l\n.l:\n",
    b"a" * 300 + b":\n",
    b"[",
    b"]",
    b"{k7}",
    b",",
    b"$",
    b"\xef\xbb\xbf",
    b"\x00\x01\x02",
    b"\xc3\x28",
    b"0xffffffffffffffff",
    b"'unterminated",
    b"%" * 40,
]


def check_result(rc: int, stderr: str, timed_out: bool) -> tuple[bool, str]:
    """单轮判据。返回 ``(通过, 不通过的理由)``。"""
    if timed_out:
        return False, "timeout"
    if rc not in OK_EXIT_CODES:
        return False, f"exit code {rc:#x}" if rc > 2 else f"exit code {rc}"
    for marker in SANITIZER_MARKERS:
        if marker in stderr:
            return False, f"sanitizer report ({marker})"
    return True, ""


def mutate(rng: random.Random, data: bytes) -> bytes:
    """对 ``data`` 做 1–8 次随机变异。空结果补一个字节，避免全是空文件。"""
    buf = bytearray(data)
    for _ in range(rng.randint(1, 8)):
        op = rng.randrange(6)
        if op == 0 and buf:  # 单字节替换（含非 ASCII）
            buf[rng.randrange(len(buf))] = rng.randrange(256)
        elif op == 1:  # 插入词汇片段
            at = rng.randrange(len(buf) + 1)
            buf[at:at] = rng.choice(VOCAB)
        elif op == 2 and len(buf) > 2:  # 删除区间
            start = rng.randrange(len(buf))
            del buf[start:start + rng.randint(1, min(64, len(buf) - start))]
        elif op == 3 and len(buf) > 8:  # 块复制（制造重复标签/重复展开）
            start = rng.randrange(len(buf))
            chunk = buf[start:start + rng.randint(1, 64)]
            buf[rng.randrange(len(buf) + 1):] += chunk
        elif op == 4 and buf:  # 整行丢弃
            lines = bytes(buf).split(b"\n")
            if len(lines) > 1:
                del lines[rng.randrange(len(lines))]
                buf = bytearray(b"\n".join(lines))
        elif op == 5 and buf:  # 整行复制
            lines = bytes(buf).split(b"\n")
            lines.insert(rng.randrange(len(lines) + 1), rng.choice(lines))
            buf = bytearray(b"\n".join(lines))
    return bytes(buf) if buf else b"\n"


def load_seeds(seed_dir: str) -> list[bytes]:
    seeds = []
    if os.path.isdir(seed_dir):
        for name in sorted(os.listdir(seed_dir)):
            if name.endswith(".asm"):
                with open(os.path.join(seed_dir, name), "rb") as handle:
                    seeds.append(handle.read())
    if not seeds:  # 种子目录缺失也不能让门禁静默通过
        seeds = [b"bits 64\nmov rax, rbx\njmp .l\n.l:\nret\n"]
    return seeds


def run_one(tatum: str, workdir: str, data: bytes, frontend: str,
            fmt: str, timeout: float) -> tuple[int, str, bool]:
    src = os.path.join(workdir, "case.asm")
    out = os.path.join(workdir, "case.bin")
    with open(src, "wb") as handle:
        handle.write(data)
    cmd = [tatum, "--no-config", "--frontend", frontend, "-f", fmt,
           "-o", out, src]
    try:
        proc = subprocess.run(cmd, cwd=workdir, stdout=subprocess.DEVNULL,
                              stderr=subprocess.PIPE, timeout=timeout)
        return proc.returncode, proc.stderr.decode("utf-8", "replace"), False
    except subprocess.TimeoutExpired:
        return 0, "", True


def save_failure(failures_dir: str, index: int, data: bytes, reason: str,
                 stderr: str) -> str:
    os.makedirs(failures_dir, exist_ok=True)
    base = os.path.join(failures_dir, f"fail-{index:05d}")
    with open(base + ".asm", "wb") as handle:
        handle.write(data)
    with open(base + ".log", "w", encoding="utf-8", newline="\n") as handle:
        handle.write(f"reason: {reason}\n")
        handle.write("stderr:\n")
        handle.write(stderr)
    return base + ".asm"


def self_test() -> int:
    """对 ``check_result`` 注入人造结果，确认三条判据真的会红。"""
    cases = [
        # (rc, stderr, timed_out, 期望通过?)
        (0, "", False, True),
        (1, "case.asm:1:1: error: nope\n", False, True),
        (2, "usage: tatum\n", False, True),
        (139, "", False, False),
        (0xC0000005, "", False, False),
        (0, "==7==ERROR: AddressSanitizer: heap-buffer-overflow\n", False, False),
        (0, "case.asm:1:1: runtime error: load of misaligned address\n", False, False),
        (0, "", True, False),
    ]
    failed = 0
    for rc, stderr, timed_out, want_ok in cases:
        ok, reason = check_result(rc, stderr, timed_out)
        if ok != want_ok:
            print(f"self-test FAIL: rc={rc:#x} timed_out={timed_out} "
                  f"want_ok={want_ok} got ok={ok} ({reason})")
            failed += 1
    total = len(cases)
    if failed:
        print(f"self-test: {total - failed}/{total} passed, {failed} failed")
        return 1
    print(f"self-test: {total}/{total} passed")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="tatum 变异 fuzz 冒烟（ADR-0055）")
    parser.add_argument("--tatum", help="tatum 可执行文件路径")
    parser.add_argument("--iterations", type=int, default=120)
    parser.add_argument("--seed", type=int, default=20261121)
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--seeds", default=os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "seeds"))
    parser.add_argument("--failures-dir", default=os.path.join("temp", "fuzz-failures"))
    parser.add_argument("--quiet", action="store_true")
    parser.add_argument("--self-test", action="store_true",
                        help="只跑判据自检，不调用 tatum")
    args = parser.parse_args()

    if args.self_test:
        return self_test()
    if not args.tatum:
        parser.error("--tatum 必填（除非用 --self-test）")
    if not os.path.isfile(args.tatum):
        print(f"fuzz_smoke: 找不到可执行文件 {args.tatum}", file=sys.stderr)
        return 2

    seeds = load_seeds(args.seeds)
    rng = random.Random(args.seed)
    workdir = tempfile.mkdtemp(prefix="tatum-fuzz-")
    started = time.time()
    failures = 0
    combos = [("lang", "bin"), ("preproc", "bin"), ("lang", "elf64")]
    try:
        for index in range(1, args.iterations + 1):
            data = mutate(rng, rng.choice(seeds))
            frontend, fmt = combos[rng.randrange(len(combos))]
            rc, stderr, timed_out = run_one(args.tatum, workdir, data,
                                            frontend, fmt, args.timeout)
            ok, reason = check_result(rc, stderr, timed_out)
            if not ok:
                failures += 1
                path = save_failure(args.failures_dir, index, data, reason, stderr)
                print(f"fuzz_smoke: 第 {index} 轮判红（{reason}），"
                      f"样本已存 {path}", file=sys.stderr)
                print(f"  复现： {args.tatum} --no-config --frontend {frontend} "
                      f"-f {fmt} -o out.bin {path}", file=sys.stderr)
                return 1
            if not args.quiet and index % 40 == 0:
                print(f"fuzz_smoke: {index}/{args.iterations} ...")
    finally:
        shutil.rmtree(workdir, ignore_errors=True)

    elapsed = time.time() - started
    print(f"fuzz_smoke: {args.iterations}/{args.iterations} ok, "
          f"seeds={len(seeds)}, seed={args.seed}, {elapsed:.1f}s")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
