# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""「跨签名可合一」对的静态近似 dry-run —— **结论：已否证，勿据此设计门禁**。

背景：ADR-0054 初稿（0.1）打算用「静态交集模型」算出所有「两行都能接受同一
输入」的形式对，让生成器强制登记。本脚本就是那个模型的实现。跑出来的数字
（朴素 632 对 / 279 助记符，补 `F_NO_BYTE`/`F_MEM_REQ`/`F_FAR` 后 379 对 /
190 助记符）**同时误报和漏报**：

- 误报：`inc [rax]` / `add [rax], 1` / `mov [rax], 1` 实测报
  `operand size required`（GPR 族裸内存不是宽度自由），模型却当自由；
- 漏报：`push [rax]`（`m16` vs `m64`）模型检不出——两者 `mem_w` 不相交，
  但都接受裸内存（宽度由形式给）；
- 噪声：`vaddpd` 的 `vx/mvx` 与 `m64bcst` 并置，而 bcst 行要求 `{1toN}`，
  裸内存根本进不去。

因此 ADR-0054 修订到 0.2 起，把「逐对裁决表」换成「宽度默认见证套件」
（断言实际字节，不建模）。本脚本留档只为**保留否证证据**，不是待启用的工具。

用法：`python tools/probes/insn_overlap_dryrun.py`
"""
import re
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "tools" / "insns.dat"
GEN = ROOT / "tools" / "gen_insn_tables.py"

# --------------------------------------------------------------------------
# 从生成器里取出 TYPE_WORDS（避免手抄一份会漂移）
# --------------------------------------------------------------------------
ns = {}
text = GEN.read_text(encoding="utf-8")
m = re.search(r"^(K_VPATH.*?)\n\n", text, re.S | re.M)
exec(m.group(1), ns)  # 常量（K_* / F_* / E_* / H_*）
m = re.search(r"^TYPE_WORDS = \{.*?^\}", text, re.S | re.M)
exec(m.group(0), ns)
TW = ns["TYPE_WORDS"]
K_VPATH, K_GPATH, K_FIXREG = ns["K_VPATH"], ns["K_GPATH"], ns["K_FIXREG"]
K_ST, K_ST0, K_IMM, K_KREG = ns["K_ST"], ns["K_ST0"], ns["K_IMM"], ns["K_KREG"]
K_MMX, K_SREG, K_SFIX, K_FARPTR = ns["K_MMX"], ns["K_SREG"], ns["K_SFIX"], ns["K_FARPTR"]
K_MOFFS, K_CREG, K_DREG, K_TREG = ns["K_MOFFS"], ns["K_CREG"], ns["K_DREG"], ns["K_TREG"]
F_REG_ONLY, F_MEM_ONLY = ns["F_REG_ONLY"], ns["F_MEM_ONLY"]
F_FIXED_SRC, F_MEM_REQ = ns["F_FIXED_SRC"], ns["F_MEM_REQ"]


def attrs(word):
    _ident, _c, kind, flags, reg_w, reg_code, mem_w = TW[word][:7]
    return kind, flags, reg_w, reg_code, mem_w


# 「寄存器」与「内存」两个侧面，各自给一个「可接受形状」的集合表示：
#   None        = 不接受该侧面
#   "*"         = 任意宽度（含「随形式」「不限」）
#   set[int]    = 具体宽度集合
def sides(word):
    kind, flags, reg_w, reg_code, mem_w = attrs(word)
    reg = mem = None
    if kind in (K_VPATH,):
        if reg_w >= 0 and not (flags & F_MEM_ONLY):
            reg = "*" if reg_w == 0 else {reg_w}
        if mem_w != 0 and not (flags & F_REG_ONLY):
            mem = "*" if mem_w < 0 else {mem_w}
    elif kind == K_GPATH:
        if not (flags & F_MEM_ONLY):
            reg = "*" if reg_w == 0 else {reg_w}
        if not (flags & F_REG_ONLY):
            # GPATH 的内存宽度跟 want 走；F_FIXED_SRC 要求显式宽度，
            # 但宽度值仍是 want，因此只要 want 为 0 就按「可变」处理
            mem = "*" if reg_w == 0 else {reg_w}
    elif kind in (K_FIXREG, K_SFIX):
        reg = {reg_w} if reg_w > 0 else set()
    elif kind == K_IMM or kind == K_FARPTR:
        mem = "*"  # 立即数：值域由编码期决定，宽度可变
    elif kind == K_MOFFS:
        mem = "*"
    elif kind in (K_ST, K_ST0):
        reg = {"st"}
    elif kind in (K_KREG, K_MMX, K_SREG, K_CREG, K_DREG, K_TREG):
        reg = {kind}
    return kind, reg, mem


def inter(a, b):
    if a is None or b is None:
        return None
    if a == "*" or b == "*":
        return "*"
    return a & b or None


def word_intersect(wa, wb):
    """两个类型词是否存在共同操作数形状；返回 (可合一, 差异说明)。"""
    ka, ra, ma = sides(wa)
    kb, rb, mb = sides(wb)
    # 种类族必须相容：不同族的寄存器域不相交（st/gpr/k/mmx/sreg…）
    if ka != kb and not ({ka, kb} <= {K_VPATH, K_GPATH}):
        return False, None
    ri = inter(ra, rb)
    mi = inter(ma, mb)
    if ri is None and mi is None:
        return False, None
    if ri is not None and mi is not None:
        # 两个侧面都相交 → 一定相交；宽度若不同则值得注意
        diffs = []
        if ra != rb:
            diffs.append(f"reg {ra}/{rb}")
        if ma != mb:
            diffs.append(f"mem {ma}/{mb}")
        return True, diffs
    # 只有一侧相交时，另一侧必须都为空（否则形状不同也能相交）
    diffs = []
    if ri is not None and ra != rb:
        diffs.append(f"reg {ra}/{rb}")
    if mi is not None and ma != mb:
        diffs.append(f"mem {ma}/{mb}")
    return True, diffs


# --------------------------------------------------------------------------
# 解析 insns.dat（含 $group 展开）
# --------------------------------------------------------------------------
groups = {}
rows = []           # (mnemonic, [typeword...], lineno, raw)
for ln, line in enumerate(SRC.read_text(encoding="utf-8").splitlines(), 1):
    s = line.split(";")[0].rstrip()
    if not s.strip():
        continue
    if s.startswith("$group"):
        m = re.match(r"\$group\s+(\S+)\s*\{(.*)\}", s)
        if m:
            names = re.findall(r"(\w+):", m.group(2))
            groups[m.group(1)] = names
        continue
    parts = s.split()
    if parts[0].startswith("$"):
        name = parts[0][1:]
        if name not in groups or len(parts) < 2:
            continue
        ops = [o.strip() for o in parts[1].split(",")]
        for mn in groups[name]:
            rows.append((mn, ops, ln, s))
        continue
    if len(parts) < 2 or not re.match(r"^[a-z][a-z0-9]*$", parts[0]):
        continue
    ops = [o.strip() for o in parts[1].split(",")]
    rows.append((parts[0], ops, ln, s))

print(f"展开后功能行：{len(rows)}")

by = defaultdict(list)
for mn, ops, ln, raw in rows:
    by[(mn, len(ops))].append((ln, ops, raw))

pairs = []
unknown = 0
for (mn, n), lst in by.items():
    for i in range(len(lst)):
        for j in range(i + 1, len(lst)):
            la, oa, rawa = lst[i]
            lb, ob, rawb = lst[j]
            if oa == ob:
                continue                      # 同签名：已由 A2 / IMM_RANK 管
            ok = True
            diffs = []
            for x, y in zip(oa, ob):
                if x not in TW or y not in TW:
                    unknown += 1
                    ok = False
                    break
                good, d = word_intersect(x, y)
                if not good:
                    ok = False
                    break
                diffs += d
            if ok:
                pairs.append((mn, la, oa, lb, ob, diffs))

print(f"跨签名可合一对：{len(pairs)}（跳过未登记类型词 {unknown} 次）")
byfile = defaultdict(list)
for p in pairs:
    byfile[p[0]].append(p)
print(f"涉及助记符：{len(byfile)}")

print("\n--- 明细 ---")
for mn in sorted(byfile):
    for _mn, la, oa, lb, ob, diffs in byfile[mn]:
        print(f"{mn:12s} L{la:<5d} {','.join(oa):24s} <-> L{lb:<5d} {','.join(ob):24s} | {'; '.join(diffs) if diffs else '同形状'}")
