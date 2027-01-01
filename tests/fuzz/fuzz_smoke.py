#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""变异 fuzz 冒烟入口（ADR-0055 / TC-072、TC-085）。

每轮先掷 **mode**，两条出口都要打到（ADR-0055 D8）：

- ``assemble``（约 2/3）：把种子语料做确定性随机变异，喂给
  ``--syntax tatum|nasm -f bin|elf64``；
- ``disasm``（约 1/3）：造**任意字节**喂给 ``--disasm``（反汇编不要求输入
  是文本，见 ``binary_blob``）。

两条路径共用同一份判据，只判三条：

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
        --tatum build-asan/bin/Debug/tatum.exe --iterations 3000

    # 判据自检：注入人造结果，确认三条判据真的会红
    python tests/fuzz/fuzz_smoke.py --self-test

**确定性口径**：同一 ``--seed`` + **同一版脚本**必得同一序列
（``random.Random(seed)``）。改脚本（增删 mode、改消费顺序）会换序列，
属预期——要复现旧失败样本，用当时那版脚本。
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

# ================================================================
# 反汇编 mode（ADR-0055 D8 / TC-085）
# ================================================================

# 每轮走反汇编的概率。不给比例时两个出口里 assemble 仍要保住原有密度，
# 而反汇编单轮便宜得多（一次线性扫描，无宏展开、无布局趟），
# 同样的轮数下 1/3 已足够覆盖它的分支。取舍写进 ADR-0055 D8。
DISASM_SHARE = 1.0 / 3.0

DISASM_BITS = (16, 32, 64)

# 长度里刻意含 0：空文件走 `disasm_run_file` 的 `n == 0` 早退。
DISASM_LENGTHS = (0, 1, 2, 5, 15, 64, 300, 1200, 4096)

# 多字节前缀（段超越、操作数/地址尺寸、REX、VEX、EVEX）。越界与截断最容易
# 藏在这些字节里——纯随机字节大多第一个字节就 `UNKNOWN`，覆盖不到「吃完前缀
# 才发现后面没了」的分支。
PREFIXISH = (0x66, 0x67, 0xF0, 0xF2, 0xF3, 0x2E, 0x36, 0x3E, 0x26,
             0x64, 0x65, 0x0F, 0x8F, 0xC4, 0xC5, 0x62, 0x8C, 0x8E,
             0xC6, 0xC7, 0xFF)

# 抑制池只放**合法**规格：非法码是 CL018（退出 2，属合法用法错误），
# 混进来只会让判据变噪音。
DISASM_SUPPRESS = ("DS001", "DS002", "DS003", "DS004", "DS005", "DS", "IO")

ENDBR64 = b"\xF3\x0F\x1E\xFA"


def binary_blob(rng: random.Random) -> bytes:
    """造一段喂给 ``--disasm`` 的字节。四种形态，见 TC-085 设计 §3。"""
    length = rng.choice(DISASM_LENGTHS)
    kind = rng.randrange(4)
    if kind == 0:  # 纯随机
        return bytes(rng.randrange(256) for _ in range(length))
    if kind == 1:  # 前缀密集
        return bytes(rng.choice(PREFIXISH) for _ in range(length))
    if kind == 2:  # 混合：让「认不出之后重新同步」的路径也被走到
        return bytes(rng.choice(PREFIXISH) if rng.random() < 0.7
                     else rng.randrange(256) for _ in range(length))
    return ENDBR64 * (length // len(ENDBR64))  # 整块重复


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


def run_case(tatum: str, workdir: str, data: bytes | None, name: str,
             extra_args: list[str],
             timeout: float) -> tuple[int, str, bool]:
    """写样本 → 调一次 ``tatum``。两个 mode 共用（差别只在 ``extra_args``）。

    ``data is None`` 表示**不写文件**：用来打「输入不存在」那条早退
    （``read_all`` 失败），此时 ``name`` 必须是一个从不落盘的路径。
    """
    path = os.path.join(workdir, name)
    if data is not None:
        with open(path, "wb") as handle:
            handle.write(data)
    cmd = [tatum, "--no-config", *extra_args, path]
    try:
        proc = subprocess.run(cmd, cwd=workdir, stdout=subprocess.DEVNULL,
                              stderr=subprocess.PIPE, timeout=timeout)
        return proc.returncode, proc.stderr.decode("utf-8", "replace"), False
    except subprocess.TimeoutExpired:
        return 0, "", True


def save_failure(failures_dir: str, index: int, data: bytes, sample: str,
                 reason: str, stderr: str, reproduce: str) -> str:
    """落样本与 stderr；复现命令必须能直接粘去跑，否则样本等于没存。"""
    os.makedirs(failures_dir, exist_ok=True)
    base = os.path.join(failures_dir, f"fail-{index:05d}")
    suffix = os.path.splitext(sample)[1]
    path = base + suffix
    with open(path, "wb") as handle:
        handle.write(data)
    with open(base + ".log", "w", encoding="utf-8", newline="\n") as handle:
        handle.write(f"reason: {reason}\n")
        handle.write(f"sample: {path}\n")
        handle.write(f"reproduce: {reproduce}\n")
        handle.write("stderr:\n")
        handle.write(stderr)
    return path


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
    parser.add_argument("--disasm-share", type=float, default=DISASM_SHARE,
                        help="走反汇编出口的轮数比例（默认 1/3；调覆盖配比或"
                             "强制单出口验证时用，门禁用默认值）")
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
    combos = [("tatum", "bin"), ("nasm", "bin"), ("tatum", "elf64")]
    counts = {"assemble": 0, "disasm": 0}
    try:
        for index in range(1, args.iterations + 1):
            if rng.random() < args.disasm_share:
                mode = "disasm"
                name = "case.bin"
                data = binary_blob(rng)
                bits = rng.choice(DISASM_BITS)
                extra = ["--disasm", "--disasm-bits", str(bits)]
                if rng.random() < 0.5:
                    # 值域取到 0xFFFFFFFF：覆盖 ds_count 的 off > INT_MAX 分界。
                    extra += ["--base", hex(rng.randrange(1 << 32))]
                if rng.random() < 0.4:
                    for code in rng.sample(DISASM_SUPPRESS,
                                           rng.randrange(1, 4)):
                        extra.append("--suppress=" + code)
                if rng.random() < 0.5:
                    extra.append("--show-suppressed")
                if index % 97 == 0:
                    # `read_all` 失败的早退（返回 1，且仍要先出统计再解绑）。
                    name = "missing.bin"
                    data = None
            else:
                mode = "assemble"
                name = "case.asm"
                data = mutate(rng, rng.choice(seeds))
                syntax, fmt = combos[rng.randrange(len(combos))]
                extra = ["--syntax", syntax, "-f", fmt, "-o", "out.bin"]
            counts[mode] += 1

            rc, stderr, timed_out = run_case(args.tatum, workdir, data, name,
                                             extra, args.timeout)
            ok, reason = check_result(rc, stderr, timed_out)
            if not ok:
                failures += 1
                sample_path = os.path.join(
                    args.failures_dir,
                    f"fail-{index:05d}{os.path.splitext(name)[1]}")
                reproduce = " ".join([args.tatum, "--no-config", *extra,
                                      sample_path])
                path = save_failure(args.failures_dir, index,
                                    data if data is not None else b"",
                                    name, reason, stderr, reproduce)
                print(f"fuzz_smoke: 第 {index} 轮判红（{reason}，mode={mode}），"
                      f"样本已存 {path}", file=sys.stderr)
                print(f"  复现： {reproduce}", file=sys.stderr)
                return 1
            if not args.quiet and index % 40 == 0:
                print(f"fuzz_smoke: {index}/{args.iterations} ...")
    finally:
        shutil.rmtree(workdir, ignore_errors=True)

    elapsed = time.time() - started
    print(f"fuzz_smoke: {args.iterations}/{args.iterations} ok, "
          f"assemble={counts['assemble']} disasm={counts['disasm']}, "
          f"seeds={len(seeds)}, seed={args.seed}, {elapsed:.1f}s")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
