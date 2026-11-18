#!/usr/bin/env python3
"""语义级校验：原始 5150 ROM 与 tatum 产物是否只差「编码选择」，不差语义。

`cmp_rom.py` 回答「字节哪里不同」，本脚本回答「**语义哪里不同**」，后者才是
翻译是否正确的判据。

做法：

1. 两侧都用 iced-x86 按 16 位线性解码（数据表会被当指令，没关系——两侧都歪
   在同一处，对齐算法能吃掉）。
2. 先用**助记符序列**做 difflib 对齐。助记符不受编码长度与位移漂移影响，所以
   这一步能把「结构差异」与「编码差异」分开。
3. 对每个对齐上的指令对，逐操作数比较：
   - 助记符必须相同（两侧都经 iced 归一，`jne`/`jnz` 这类别名自动收敛）；
   - 寄存器必须相同；
   - 立即数、内存位移若落在 ROM 内（0xE000–0xFFFF），先减去该点的**局部
     漂移**再比 —— 漂移来自 tatum 的分支松弛，符号引用是对的，字节自然不同；
   - 分支目标同理按漂移补偿。
4. 输出：结构差异数、语义差异数（逐条打印）、编码差异数（不打印，只计数）。

退出码：0 = 无结构差异且无语义差异（只剩编码选择）；1 = 存在语义差异。

需要 Python 包 `iced-x86`。
"""

import argparse
import difflib
import sys

import iced_x86

BASE = 0xE000
ROM_LO, ROM_HI = 0xE000, 0x10000   # 段内偏移的取值域（含 FFFF）
_KIND_NAMES = {
    value: name
    for name, value in vars(iced_x86.OpKind).items()
    if not name.startswith("_") and isinstance(value, int)
}


def decode(data):
    dec = iced_x86.Decoder(16, data, ip=BASE)
    out = []
    while dec.can_decode:
        ins = dec.decode()
        out.append(ins)
    return out


def is_rom_addr(value):
    return ROM_LO <= value < ROM_HI


def collect_pairs(da, db, opcodes):
    """把「助记符对齐」的 equal 段展开成逐条指令对。"""
    pairs = []
    for tag, i1, i2, j1, j2 in opcodes:
        if tag != "equal":
            continue
        for k in range(i2 - i1):
            pairs.append((da[i1 + k], db[j1 + k]))
    return pairs


def build_drift(pairs):
    """逐条指令对的漂移表 [(原偏移, 漂移)]，按原偏移排序。

    漂移 = 原始偏移 − tatum 偏移。**不能按「对齐段」取常量**：助记符相同不
    代表长度相同（`jmp short` 2 字节 vs `jmp near` 3 字节），漂移会在段内部
    变化，只有逐条指令对才准。
    """
    points = sorted((x.ip, x.ip - y.ip) for x, y in pairs)
    return points


def drift_at(runs, addr):
    """取 addr 处的漂移估计：最后一个原偏移 ≤ addr 的指令对的漂移。

    数据表落在指令流之外，用最近的前一条指令外推——漂移单调不减，这个估计
    对表区成立。
    """
    best = runs[0][1] if runs else 0
    for start, drift in runs:
        if start <= addr:
            best = drift
        else:
            break
    return best


def addr_ok(va, vb, runs):
    """两个「地址类」取值是否指向同一处逻辑位置。

    漂移定义为「原始偏移 − tatum 偏移」，按点取值：`drift(p) = O(p) - T(p)`。
    同一逻辑地址 q 在两侧的编码值因此满足 `T(q) == O(q) - drift(q)`，即
    tatum 那一侧应当是「原值减去该地址处的漂移」。0xFFFF、0xF000 这类数据/
    段值不参与漂移，只能靠完全相同通过。
    """
    if va == vb:
        return True
    if is_rom_addr(va) and is_rom_addr(vb):
        return vb == va - drift_at(runs, va)
    return False


def kind_name(kind):
    """OpKind 的短名（`OpKind.IMMEDIATE16` → `IMMEDIATE16`）。

    iced 的 OpKind 是一组 int 常量而不是枚举，`str()` 只给数字，所以要自己
    反查名字表。
    """
    return _KIND_NAMES.get(int(kind), str(kind))


def mem_disp(ins):
    """内存操作数的位移（16 位掩码）。旧版 iced 只给 memory_displacement，
    新版两者都有，这里统一取值。"""
    value = getattr(ins, "memory_displacement64", None)
    if value is None:
        value = ins.memory_displacement
    return value & 0xFFFF


def compare_operands(a, b, runs):
    """逐操作数比较；返回 (等价, 说明)。"""
    if a.op_count != b.op_count:
        return False, "操作数个数不同 %d vs %d" % (a.op_count, b.op_count)
    # XCHG 可交换：`xchg dl,dh` 与 `xchg dh,dl` 是同一条指令的两种写法，
    # 1981 年的汇编器按源码顺序编，tatum 做了规范化。
    if a.mnemonic == iced_x86.Mnemonic.XCHG and a.op_count == 2:
        ra = {a.op_register(0), a.op_register(1)}
        rb = {b.op_register(0), b.op_register(1)}
        return (ra == rb), ("" if ra == rb else "xchg 寄存器集合不同")
    for idx in range(a.op_count):
        ka, kb = kind_name(a.op_kind(idx)), kind_name(b.op_kind(idx))
        # 立即数只比值：`83 /r ib`（符号扩展 8 位）与 `81 /r iw` 编同一语义，
        # 是编码选择差异，不该算语义差异。
        if ka.startswith("IMMEDIATE") and kb.startswith("IMMEDIATE"):
            try:
                va, vb = a.immediate(idx) & 0xFFFF, b.immediate(idx) & 0xFFFF
            except (ValueError, IndexError):
                return False, "立即数取值失败"
            if not addr_ok(va, vb, runs):
                return False, "立即数 %04Xh vs %04Xh" % (va, vb)
            continue
        if ka != kb:
            return False, "第 %d 个操作数类别不同（%s vs %s）" % (idx + 1, ka, kb)
        if ka == "REGISTER":
            if a.op_register(idx) != b.op_register(idx):
                return False, "寄存器 %s vs %s" % (a.op_register(idx), b.op_register(idx))
        elif ka in ("NEAR_BRANCH", "NEAR_BRANCH64"):
            if not addr_ok(a.near_branch_target, b.near_branch_target, runs):
                return False, "分支目标 %04Xh vs %04Xh" % (
                    a.near_branch_target, b.near_branch_target)
        elif ka in ("FAR_BRANCH", "FAR_BRANCH16", "FAR_BRANCH32"):
            if a.far_branch_selector != b.far_branch_selector:
                return False, "远跳段值 %04Xh vs %04Xh" % (
                    a.far_branch_selector, b.far_branch_selector)
            if not addr_ok(a.far_branch32, b.far_branch32, runs):
                return False, "远跳偏移 %04Xh vs %04Xh" % (
                    a.far_branch32, b.far_branch32)
        elif ka in ("MEMORY", "MEMORY_SEG"):
            if (a.memory_base, a.memory_index, a.memory_index_scale) != (
                    b.memory_base, b.memory_index, b.memory_index_scale):
                return False, "内存基址/变址不同"
            if a.memory_segment != b.memory_segment:
                return False, "段超越不同 %s vs %s" % (
                    a.memory_segment, b.memory_segment)
            if not addr_ok(mem_disp(a), mem_disp(b), runs):
                return False, "内存位移 %04Xh vs %04Xh" % (mem_disp(a), mem_disp(b))
    return True, ""


def main(argv=None):
    ap = argparse.ArgumentParser(description="语义级校验原始 ROM 与 tatum 产物")
    ap.add_argument("orig")
    ap.add_argument("tatum")
    ap.add_argument("--limit", type=int, default=30, help="最多打印多少条语义差异")
    args = ap.parse_args(argv)

    a = open(args.orig, "rb").read()
    b = open(args.tatum, "rb").read()
    dec = iced_x86.Formatter(iced_x86.FormatterSyntax.INTEL)
    da, db = decode(a), decode(b)

    keys_a = [str(i.mnemonic) for i in da]
    keys_b = [str(i.mnemonic) for i in db]
    opcodes = difflib.SequenceMatcher(None, keys_a, keys_b, autojunk=False).get_opcodes()
    aligned = collect_pairs(da, db, opcodes)
    runs = build_drift(aligned)

    structural = [(t, i1, i2, j1, j2) for t, i1, i2, j1, j2 in opcodes if t != "equal"]
    real = []
    coded = 0
    for x, y in aligned:
        same, why = compare_operands(x, y, runs)
        if not same:
            real.append((x.ip, y.ip, dec.format(x), dec.format(y), why))
        elif x.len != y.len or a[x.ip - BASE:x.ip - BASE + x.len] != \
                b[y.ip - BASE:y.ip - BASE + y.len]:
            coded += 1

    print("原始 %d 条 / tatum %d 条" % (len(da), len(db)))
    print("结构差异 %d 段（助记符序列对不齐处，多为数据表解码）" % len(structural))
    print("对齐上的指令对 %d 组：编码不同 %d 组，语义差异 %d 组"
          % (len(aligned), coded, len(real)))
    if structural:
        print()
        print("结构差异段（前 5 段）：")
        for tag, i1, i2, j1, j2 in structural[:5]:
            off_a = da[i1].ip - BASE if i1 < len(da) else len(a)
            off_b = db[j1].ip - BASE if j1 < len(db) else len(b)
            print("  %-7s 原始 0x%04X（%d 条）  tatum 0x%04X（%d 条）"
                  % (tag, off_a, i2 - i1, off_b, j2 - j1))
    if real:
        print()
        for n, (oa, ob, ta, tb, why) in enumerate(real[: args.limit], 1):
            print("#%d 原始 0x%04X  %-30s" % (n, oa, ta))
            print("   tatum 0x%04X  %-30s   ← %s" % (ob, tb, why))
        if len(real) > args.limit:
            print("… 另有 %d 条未打印" % (len(real) - args.limit))
    return 0 if not real else 1


if __name__ == "__main__":
    sys.exit(main())
