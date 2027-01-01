#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""语义级校验：原始 5150 ROM 与 tatum 产物是否只差「编码选择」，不差语义。

`cmp_rom.py` 回答「字节哪里不同」，本脚本回答「**语义哪里不同**」，后者才是
翻译是否正确的判据。

做法：

1. 两侧都用 iced-x86 按 16 位线性解码。
2. 用**助记符序列**做 difflib 对齐。助记符不受编码长度与位移漂移影响，
   所以这一步能把「结构差异」与「编码差异」分开。
3. 用 tatum 的 `-l` 清单把 `db`/`dw`/`resb` 产出的区段标为**数据区**，
   这些地方两侧都被当指令解码，比较没有意义，直接排除并单独计数。
4. 对每个对齐上的指令对，逐操作数比较：
   - 助记符、寄存器必须相同；
   - ROM 内地址（0xE000–0xFFFF）按该点的**局部漂移**补偿：tatum 只做分支
     松弛与短立即数，符号值整体前移，`T(q) == O(q) - drift(q)`；
   - 漂移估计在表边界可能差一两字节，再用**内容指纹**兜底：两个地址处的
     字节若一致，就认定指向同一处逻辑位置。
5. 数据区之外仍有语义差异 → 退出码 1。

需要 Python 包 `iced-x86`。
"""

import argparse
import difflib
import re
import sys

import iced_x86

BASE = 0xE000
ROM_LO, ROM_HI = 0xE000, 0x10000   # 段内偏移的取值域（含 FFFF）
FINGERPRINT = 8                    # 地址内容指纹长度

_KIND_NAMES = {
    value: name
    for name, value in vars(iced_x86.OpKind).items()
    if not name.startswith("_") and isinstance(value, int)
}

# 清单里这些语句产出的是数据而不是指令
DATA_MNEMOS = {"db", "dw", "dd", "dq", "resb", "resw", "resd", "resq"}

# 两个操作数都是寄存器时可交换的指令：`test cx,ax` 与 `test ax,cx` 结果与
# 标志位完全相同，1981 年的汇编器按源码顺序编，tatum 可能规范化。
COMMUTATIVE = {
    iced_x86.Mnemonic.ADD, iced_x86.Mnemonic.ADC, iced_x86.Mnemonic.AND,
    iced_x86.Mnemonic.OR, iced_x86.Mnemonic.XOR, iced_x86.Mnemonic.TEST,
    iced_x86.Mnemonic.XCHG,
}

# `   12  E01A  B9 00 40                 mov CX, 0x4000`
LST_LINE_RE = re.compile(
    r"^\s*(\d+)\s+([0-9A-F]{4})\s+((?:[0-9A-F]{2}(?:\s+|$))*)(.*)$"
)


def decode(data):
    dec = iced_x86.Decoder(16, data, ip=BASE)
    out = []
    while dec.can_decode:
        out.append(dec.decode())
    return out


def load_listing(path):
    """解析 tatum 清单 → [(偏移, 是否数据)]，按偏移升序。"""
    chunks = []
    try:
        text = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return chunks
    for line in text.split("\n"):
        match = LST_LINE_RE.match(line)
        if not match:
            continue
        if not match.group(3).strip():
            continue
        src = match.group(4).strip()
        head = src.split(None, 1)[0].lower() if src else ""
        chunks.append((int(match.group(2), 16) - BASE, head in DATA_MNEMOS))
    chunks.sort()
    return chunks


def data_spans(chunks):
    """清单块 → 数据字节区间 [(lo, hi)]：块长由下一块起点决定。"""
    spans = []
    for idx, (off, is_data) in enumerate(chunks):
        if not is_data:
            continue
        end = chunks[idx + 1][0] if idx + 1 < len(chunks) else off + 1
        if spans and spans[-1][1] == off:
            spans[-1] = (spans[-1][0], end)
        else:
            spans.append((off, end))
    return spans


def in_spans(spans, off):
    for lo, hi in spans:
        if lo <= off < hi:
            return True
        if off < lo:
            break
    return False


def kind_name(kind):
    """OpKind 的短名（iced 的 OpKind 是 int 常量组，`str()` 只给数字）。"""
    return _KIND_NAMES.get(int(kind), str(kind))


def is_rom_addr(value):
    return ROM_LO <= value < ROM_HI


def collect_pairs(da, db, opcodes):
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
    return sorted((x.ip, x.ip - y.ip) for x, y in pairs)


def drift_at(runs, addr):
    """addr 处的漂移估计：最后一个原偏移 ≤ addr 的指令对的漂移。

    漂移单调不减，数据表落在指令流之外时用最近的前一条指令外推。
    """
    best = runs[0][1] if runs else 0
    for start, drift in runs:
        if start <= addr:
            best = drift
        else:
            break
    return best


def drift_bracket(runs, addr):
    """addr 处的漂移**区间** [lo, hi]，由相邻两个对齐点夹出来。

    漂移 = 原始偏移 − tatum 偏移，随地址**单调不减**（tatum 只会更短、不会更长）。
    addr 落在两个对齐点之间时（数据表、表基址、段内空隙），真实漂移必然落在两点
    的漂移之间。这比「取最近前一条的漂移」准一两个字节，而且不引入人为容差：
    区间是单调性推出来的，不是拍出来的。
    """
    lo = hi = runs[0][1] if runs else 0
    for start, drift in runs:
        if start <= addr:
            lo = hi = drift
        else:
            hi = drift
            break
    return lo, hi


def mem_disp(ins):
    """内存操作数位移（16 位掩码）；兼容有无 memory_displacement64 的版本。"""
    value = getattr(ins, "memory_displacement64", None)
    if value is None:
        value = ins.memory_displacement
    return value & 0xFFFF


class Verifier:
    def __init__(self, a_bytes, b_bytes, runs):
        self.a = a_bytes
        self.b = b_bytes
        self.runs = runs
        self.by_fingerprint = 0
        self.by_bracket = 0
        # 放行明细：只计数不留底就等于把判据变成了黑箱，必须能逐条复核。
        self.bracket_hits = []
        self.current = None          # 当前比较的指令对，供放行明细标注来源

    def fingerprint(self, va, vb):
        """两处地址的字节一致 → 指向同一处逻辑位置。"""
        off_a, off_b = va - BASE, vb - BASE
        n = min(FINGERPRINT, len(self.a) - off_a, len(self.b) - off_b)
        if n <= 0:
            return False
        return self.a[off_a:off_a + n] == self.b[off_b:off_b + n]

    def addr_ok(self, va, vb):
        if va == vb:
            return True
        if not (is_rom_addr(va) and is_rom_addr(vb)):
            return False
        lo, hi = drift_bracket(self.runs, va)
        delta = va - vb
        if lo <= delta <= hi:
            if lo != hi:
                self.by_bracket += 1
                self.bracket_hits.append((va, vb, delta, lo, hi, self.current))
            return True
        if self.fingerprint(va, vb):
            self.by_fingerprint += 1
            return True
        return False

    def compare(self, a, b):
        """逐操作数比较；返回 (等价, 说明)。"""
        self.current = (a, b)
        if a.op_count != b.op_count:
            return False, "操作数个数不同 %d vs %d" % (a.op_count, b.op_count)
        # 可交换指令且两侧都是寄存器：按集合比，不看顺序
        if (a.mnemonic in COMMUTATIVE and a.op_count == 2
                and kind_name(a.op_kind(0)) == "REGISTER"
                and kind_name(b.op_kind(0)) == "REGISTER"):
            ra = {a.op_register(0), a.op_register(1)}
            rb = {b.op_register(0), b.op_register(1)}
            return (ra == rb), ("" if ra == rb else "寄存器集合不同")
        for idx in range(a.op_count):
            ka, kb = kind_name(a.op_kind(idx)), kind_name(b.op_kind(idx))
            # 立即数只比值：`83 /r ib`（符号扩展 8 位）与 `81 /r iw` 同语义
            if ka.startswith("IMMEDIATE") and kb.startswith("IMMEDIATE"):
                try:
                    va, vb = a.immediate(idx) & 0xFFFF, b.immediate(idx) & 0xFFFF
                except (ValueError, IndexError):
                    return False, "立即数取值失败"
                if not self.addr_ok(va, vb):
                    return False, "立即数 %04Xh vs %04Xh" % (va, vb)
                continue
            if ka != kb:
                return False, "第 %d 个操作数类别不同（%s vs %s）" % (idx + 1, ka, kb)
            if ka == "REGISTER":
                if a.op_register(idx) != b.op_register(idx):
                    return False, "寄存器 %s vs %s" % (
                        a.op_register(idx), b.op_register(idx))
            elif ka in ("NEAR_BRANCH", "NEAR_BRANCH64"):
                if not self.addr_ok(a.near_branch_target, b.near_branch_target):
                    return False, "分支目标 %04Xh vs %04Xh" % (
                        a.near_branch_target, b.near_branch_target)
            elif ka in ("FAR_BRANCH", "FAR_BRANCH16", "FAR_BRANCH32"):
                if a.far_branch_selector != b.far_branch_selector:
                    return False, "远跳段值 %04Xh vs %04Xh" % (
                        a.far_branch_selector, b.far_branch_selector)
                if not self.addr_ok(a.far_branch32, b.far_branch32):
                    return False, "远跳偏移 %04Xh vs %04Xh" % (
                        a.far_branch32, b.far_branch32)
            elif ka in ("MEMORY", "MEMORY_SEG"):
                if (a.memory_base, a.memory_index, a.memory_index_scale) != (
                        b.memory_base, b.memory_index, b.memory_index_scale):
                    return False, "内存基址/变址不同"
                if a.memory_segment != b.memory_segment:
                    return False, "段超越不同 %s vs %s" % (
                        a.memory_segment, b.memory_segment)
                if not self.addr_ok(mem_disp(a), mem_disp(b)):
                    return False, "内存位移 %04Xh vs %04Xh" % (
                        mem_disp(a), mem_disp(b))
        return True, ""


def main(argv=None):
    ap = argparse.ArgumentParser(description="语义级校验原始 ROM 与 tatum 产物")
    ap.add_argument("orig")
    ap.add_argument("tatum")
    ap.add_argument("--lst", help="tatum 的 -l 清单，用于排除数据区")
    ap.add_argument("--limit", type=int, default=20, help="最多打印多少条语义差异")
    args = ap.parse_args(argv)

    a = open(args.orig, "rb").read()
    b = open(args.tatum, "rb").read()
    fmt = iced_x86.Formatter(iced_x86.FormatterSyntax.INTEL)
    da, db = decode(a), decode(b)

    opcodes = difflib.SequenceMatcher(
        None, [str(i.mnemonic) for i in da], [str(i.mnemonic) for i in db],
        autojunk=False).get_opcodes()
    aligned = collect_pairs(da, db, opcodes)
    spans = data_spans(load_listing(args.lst)) if args.lst else []
    # 数据区里的「指令对」是两侧各自把数据当指令解码后的巧合匹配，漂移可能是
    # 7、22 这种离谱值，会污染区间判据 → 建漂移表前先剔除。
    runs = build_drift(
        [(x, y) for x, y in aligned
         if not (spans and in_spans(spans, y.ip - BASE))])
    verifier = Verifier(a, b, runs)

    def seg_in_data(i, j):
        """结构差异段是否落在数据区（两侧都是把数据当指令解码）。

        tatum 侧直接查；原始侧要先按漂移换算回 tatum 坐标再查——原始 ROM 的
        数据表整体前移了几十个字节，用原始地址查自己的区间必然查不中。
        """
        if not spans:
            return False
        if j < len(db) and in_spans(spans, db[j].ip - BASE):
            return True
        if i < len(da):
            mapped = (da[i].ip - drift_at(runs, da[i].ip)) - BASE
            return in_spans(spans, mapped)
        return False

    all_struct = [op for op in opcodes if op[0] != "equal"]
    structural = [op for op in all_struct if not seg_in_data(op[1], op[3])]
    struct_data = len(all_struct) - len(structural)

    real, coded, in_data = [], 0, 0
    for x, y in aligned:
        if spans and in_spans(spans, y.ip - BASE):
            in_data += 1
            continue
        same, why = verifier.compare(x, y)
        if not same:
            real.append((x.ip, y.ip, fmt.format(x), fmt.format(y), why))
        elif x.len != y.len or a[x.ip - BASE:x.ip - BASE + x.len] != \
                b[y.ip - BASE:y.ip - BASE + y.len]:
            coded += 1

    print("原始 %d 条 / tatum %d 条" % (len(da), len(db)))
    print("结构差异 %d 段（助记符序列对不齐处，另有 %d 段在数据区）"
          % (len(structural), struct_data))
    print("对齐 %d 组：编码不同 %d 组，语义差异 %d 组，数据区跳过 %d 组"
          % (len(aligned), coded, len(real), in_data))
    if verifier.by_fingerprint:
        print("  （其中 %d 处地址由内容指纹认定为同一位置）" % verifier.by_fingerprint)
    if verifier.by_bracket:
        print("  （其中 %d 处地址落在相邻对齐点的漂移区间内，明细如下）"
              % verifier.by_bracket)
        for va, vb, delta, lo, hi, cur in verifier.bracket_hits:
            print("    %04Xh ↔ %04Xh：实际差 %d，漂移区间 [%d, %d]"
                  % (va, vb, delta, lo, hi))
            if cur is not None:
                print("      原始 %-30s tatum %s"
                      % (fmt.format(cur[0]), fmt.format(cur[1])))
    if spans:
        print("数据区 %d 段，共 %d 字节（依清单的 db/dw/resb 行排除）"
              % (len(spans), sum(hi - lo for lo, hi in spans)))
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
