#!/usr/bin/env python3
"""生成指令模式表（src/lang_insn_tables.h）。

数据源：tools/insns.dat（语法见该文件头部注释）。每条指令的每个
操作数形式对应一行模式，由 lang_asm.c 中的模式引擎匹配并编码，
替代手写的表族与分派分支。

重新生成：python tools/gen_insn_tables.py

生成文件纳入源码树，正常构建不依赖 Python；只有修改数据时才需要
重新生成。生成结果使用 LF 换行，保证跨平台一致。
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

from gen_cpu_tables import FEATURES, INSTRUCTIONS, feat_ident

TOOLS_DIR = Path(__file__).resolve().parent
DAT_PATH = TOOLS_DIR / "insns.dat"
OUT_PATH = TOOLS_DIR.parent / "src" / "lang_insn_tables.h"

# ---------------------------------------------------------------------------
# 词汇表
# ---------------------------------------------------------------------------

# 操作数类型词 -> 生成的枚举名。
OPERAND_TYPES = {
    "vx": "INSN_OP_VX",
    "vx/mvx": "INSN_OP_VX_MEM",
    "mvx": "INSN_OP_MEM_VX",
    "xmm": "INSN_OP_XMM",
    "ymm": "INSN_OP_YMM",
    "xmm/m16": "INSN_OP_XMM_M16",
    "xmm/m32": "INSN_OP_XMM_M32",
    "xmm/m64": "INSN_OP_XMM_M64",
    "xmm/m128": "INSN_OP_XMM_M128",
    "ymm/m256": "INSN_OP_YMM_M256",
    "m32": "INSN_OP_M32",
    "m64": "INSN_OP_M64",
    "m32!": "INSN_OP_M32_REQ",
    "m64!": "INSN_OP_M64_REQ",
    "r32": "INSN_OP_R32",
    "r64": "INSN_OP_R64",
    "r32/m32": "INSN_OP_R32_M32",
    "r64/m64": "INSN_OP_R64_M64",
    "imm8": "INSN_OP_IMM8",
}

# 可作为 ModRM.reg / VEX.vvvv 角色的纯寄存器类型词。
REG_TYPES = {"vx", "xmm", "ymm", "r32", "r64", "r32/m32", "r64/m64"}

# 可作为 ModRM.rm 角色的类型词：除立即数外的全部类型。
RM_TYPES = set(OPERAND_TYPES) - {"imm8"}

# 仅内存、或寄存器/内存皆可的类型词（存储形式的首操作数必须属于此集合）。
MEM_TYPES = {"vx/mvx", "mvx", "xmm/m16", "xmm/m32", "xmm/m64",
             "xmm/m128", "ymm/m256", "m32", "m64", "m32!", "m64!",
             "r32/m32", "r64/m64"}

PP = {"NP": 0, "66": 1, "F3": 2, "F2": 3}
MAP = {"0F": 1, "0F38": 2, "0F3A": 3}
ROLE = {None: 0, "NDS": 1, "NDD": 2}  # 0=vvvv 保留、1=NDS(op1)、2=NDD(op0)

L_AUTO = 0xFF

ENC_RE = re.compile(
    r"^VEX\.((?:[A-Za-z0-9]+\.)*)(NP|66|F3|F2)\.(0F38|0F3A|0F):"
    r"([0-9A-Fa-f]{2})(/r|/[0-7]|/s|/n)(\+ib)?$"
)

FLAGS = {"NDS", "NDD", "W", "L0", "L1"}


def fail(line: int, msg: str) -> None:
    where = "%s:%d" % (DAT_PATH.name, line) if line else DAT_PATH.name
    sys.stderr.write("gen_insn_tables.py: %s: %s\n" % (where, msg))
    sys.exit(1)


class Form:
    def __init__(self, mn: str, ops: list[str], role: int, pp: int,
                 map_: int, opc: int, ext: int, ib: bool, w: int, l: int,
                 store: bool, feat: str | None, line: int) -> None:
        self.mn = mn
        self.ops = ops
        self.role = role
        self.pp = pp
        self.map = map_
        self.opc = opc
        self.ext = ext
        self.ib = ib
        self.w = w
        self.l = l
        self.store = store
        self.feat = feat
        self.line = line


# ---------------------------------------------------------------------------
# 解析与校验
# ---------------------------------------------------------------------------

def parse() -> list[Form]:
    forms: list[Form] = []
    feat_keys = {k for k, _ in FEATURES}
    legacy_mns = {mn for mn, _ in INSTRUCTIONS}

    for lineno, raw in enumerate(DAT_PATH.read_text(encoding="utf-8")
                                 .splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split()
        if len(fields) != 4:
            fail(lineno, "expected 4 fields (mnemonic operands encoding "
                 "feature), got %d" % len(fields))
        mn, ops_text, enc, feat = fields

        if mn != mn.lower() or not mn.isalnum():
            fail(lineno, "mnemonic '%s' must be lowercase alphanumeric" % mn)
        if mn in legacy_mns:
            fail(lineno, "'%s' is still registered in gen_cpu_tables.py "
                 "INSTRUCTIONS; remove it there to avoid double-sourcing" % mn)

        if ops_text == "void":
            ops: list[str] = []
        else:
            ops = ops_text.split(",")
        if len(ops) > 4:
            fail(lineno, "at most 4 operands are supported")
        for op in ops:
            if op not in OPERAND_TYPES:
                fail(lineno, "unknown operand type '%s'" % op)

        m = ENC_RE.match(enc)
        if not m:
            fail(lineno, "unsupported encoding spec '%s'" % enc)
        flag_text = m.group(1)
        flags = [s for s in flag_text.split(".") if s]
        for flag in flags:
            if flag not in FLAGS:
                fail(lineno, "unknown encoding flag '%s'" % flag)
        if len(flags) != len(set(flags)):
            fail(lineno, "duplicate encoding flag in '%s'" % enc)
        if "NDS" in flags and "NDD" in flags:
            fail(lineno, "NDS and NDD are mutually exclusive")
        if "L0" in flags and "L1" in flags:
            fail(lineno, "L0 and L1 are mutually exclusive")
        role = ROLE["NDS"] if "NDS" in flags else (
            ROLE["NDD"] if "NDD" in flags else 0)
        pp = PP[m.group(2)]
        map_ = MAP[m.group(3)]
        opc = int(m.group(4), 16)
        rm_token = m.group(5)
        store = rm_token == "/s"
        nomodrm = rm_token == "/n"
        ext = 0xFF if rm_token == "/r" else (
            0 if (store or nomodrm) else int(rm_token[1:]))
        ib = m.group(6) is not None
        w = 1 if "W" in flags else 0
        l = 1 if "L1" in flags else (0 if "L0" in flags else L_AUTO)

        # 角色约定：
        #   /r 时 ModRM.reg = 第一操作数；/s（存储形式）时 ModRM.reg =
        #   最后一个非 imm8 操作数、ModRM.rm = 第一操作数。
        #   NDS/NDD 时 vvvv 分别取第二/第一操作数，否则为保留值。
        #   其余形式 ModRM.rm = 最后一个非 imm8 操作数。
        #   /n 表示无 ModRM（零操作数形式）。
        if nomodrm:
            if ops:
                fail(lineno, "/n forms must not declare operands")
            if "NDS" in flags or "NDD" in flags:
                fail(lineno, "/n forms cannot use NDS/NDD")
            if ib:
                fail(lineno, "/n forms cannot append an immediate")
            if l == L_AUTO:
                fail(lineno, "/n forms must specify L0 or L1")
        else:
            if not ops:
                fail(lineno, "VEX forms need at least one operand")
            reg_idx = (len(ops) - 1 - (1 if ib else 0)) if store else 0
            if store and ops[0] not in MEM_TYPES:
                fail(lineno, "store form (/s) requires the first operand to "
                     "be memory-capable")
            if (ext == 0xFF or store) and ops[reg_idx] not in REG_TYPES:
                fail(lineno, "ModRM.reg operand must be a register type")
            if role == 1 and (len(ops) < 2 or ops[1] not in REG_TYPES):
                fail(lineno, "NDS requires the second operand to be a "
                     "register type (VEX.vvvv)")
            if role == 2 and ops[0] not in REG_TYPES:
                fail(lineno, "NDD requires the first operand to be a "
                     "register type (VEX.vvvv)")
            if ib and ops[-1] != "imm8":
                fail(lineno, "+ib requires the last operand to be 'imm8'")
            rm_idx = 0 if store else (len(ops) - 1 - (1 if ib else 0))
            if rm_idx < 0 or ops[rm_idx] not in RM_TYPES:
                fail(lineno, "no operand can serve as ModRM.rm")

        if feat == "-":
            feat_key = None
        else:
            if feat not in feat_keys:
                fail(lineno, "unknown feature key '%s'" % feat)
            feat_key = feat

        forms.append(Form(mn, ops, role, pp, map_, opc, ext, ib, w, l,
                          store, feat_key, lineno))

    # 同一助记符的形式必须连续，否则按区间索引会漏掉后面的形式。
    seen: set[str] = set()
    prev = None
    for f in forms:
        if f.mn != prev:
            if f.mn in seen:
                fail(f.line, "forms of '%s' must be consecutive" % f.mn)
            seen.add(f.mn)
            prev = f.mn
    return forms


# ---------------------------------------------------------------------------
# 代码生成
# ---------------------------------------------------------------------------

HEADER = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_insn_tables.py（数据源：tools/insns.dat）
 * 重新生成：python tools/gen_insn_tables.py
 *
 * 指令模式数据库：每条指令的每个操作数形式对应一行模式，由
 * lang_asm.c 中的模式引擎匹配并编码。新增或调整指令形式时只需
 * 修改 tools/insns.dat 并重新运行生成器。
 */
#ifndef TATUM_LANG_INSN_TABLES_H
#define TATUM_LANG_INSN_TABLES_H

#include "lang_cpu_tables.h"

/* 操作数类型词：与 tools/insns.dat 中的词汇一一对应。 */
enum {
    INSN_OP_VX,       /* vx：xmm/ymm；同一形式内所有 vx 等宽 */
    INSN_OP_VX_MEM,   /* vx/mvx：等宽向量寄存器，或内存 */
    INSN_OP_MEM_VX,   /* mvx：仅内存，宽度随形式的向量宽度 */
    INSN_OP_XMM,      /* xmm：固定 xmm 寄存器 */
    INSN_OP_YMM,      /* ymm：固定 ymm 寄存器 */
    INSN_OP_XMM_M16,  /* xmm/m16：xmm 或 16 位内存 */
    INSN_OP_XMM_M32,  /* xmm/m32：xmm 或 32 位内存 */
    INSN_OP_XMM_M64,  /* xmm/m64：xmm 或 64 位内存 */
    INSN_OP_XMM_M128, /* xmm/m128：xmm 或 128 位内存 */
    INSN_OP_YMM_M256, /* ymm/m256：ymm 或 256 位内存 */
    INSN_OP_M32,      /* m32：仅 32 位内存，宽度前缀可省略 */
    INSN_OP_M64,      /* m64：仅 64 位内存，宽度前缀可省略 */
    INSN_OP_M32_REQ,  /* m32!：仅 32 位内存，必须写宽度前缀 */
    INSN_OP_M64_REQ,  /* m64!：仅 64 位内存，必须写宽度前缀 */
    INSN_OP_R32,      /* r32：32 位通用寄存器 */
    INSN_OP_R64,      /* r64：64 位通用寄存器 */
    INSN_OP_R32_M32,  /* r32/m32：32 位通用寄存器或 32 位内存 */
    INSN_OP_R64_M64,  /* r64/m64：64 位通用寄存器或 64 位内存 */
    INSN_OP_IMM8,     /* imm8：8 位立即数（值域在编码阶段检查） */
};

typedef struct {
    unsigned char nops;
    unsigned char ops[4]; /* INSN_OP_* */
    unsigned char pp;     /* 0=NP、1=66、2=F3、3=F2 */
    unsigned char map;    /* 1=0F、2=0F38、3=0F3A */
    unsigned char opc;    /* map 后的操作码字节 */
    unsigned char role;   /* 0=vvvv 保留、1=NDS（vvvv=op1）、2=NDD（vvvv=op0） */
    unsigned char ext;    /* ModRM.reg 组扩展；0xFF 表示 /r（reg=第一操作数） */
    unsigned char ib;     /* 非 0：末尾追加 imm8 */
    unsigned char w;      /* VEX.W */
    unsigned char l;      /* 0xFF=随操作数，0/1=强制 VEX.L */
    unsigned char store;  /* 非 0：存储形式（reg=最后操作数，rm=第一操作数） */
} InsnForm;

typedef struct {
    const char    *mn;
    unsigned       feat;       /* CPU_FEAT_*；0 表示不限制 */
    unsigned short first_form; /* 该助记符在 INSN_FORMS 中的起始下标 */
    unsigned char  n_forms;
} InsnDef;

"""


def generate(forms: list[Form]) -> str:
    lines = [HEADER]

    lines.append("static const InsnForm INSN_FORMS[] = {\n")
    for f in forms:
        ops = [OPERAND_TYPES[o] for o in f.ops] + ["0"] * (4 - len(f.ops))
        lines.append("    {%d, {%s}, %d, %d, 0x%02X, %d, 0x%02X, %d, %d, "
                     "0x%02X, %d}, /* %s */\n"
                     % (len(f.ops), ", ".join(ops), f.pp, f.map, f.opc,
                        f.role, f.ext, 1 if f.ib else 0, f.w, f.l,
                        1 if f.store else 0, f.mn))
    lines.append("};\n\n")

    lines.append("static const InsnDef INSN_DEFS[] = {\n")
    index = 0
    i = 0
    while i < len(forms):
        mn = forms[i].mn
        n = 0
        while i + n < len(forms) and forms[i + n].mn == mn:
            n += 1
        feat = feat_ident(forms[i].feat) if forms[i].feat else "0"
        lines.append('    {"%s", %s, %d, %d},\n'
                     % (mn, feat, index, n))
        index += n
        i += n
    lines.append("};\n\n")

    lines.append("""\
/* 助记符查找：忽略大小写。cpu_mn_eq 由 lang_cpu_tables.h 提供。 */
static const InsnDef *insn_db_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof INSN_DEFS / sizeof INSN_DEFS[0]; i++) {
        if (cpu_mn_eq(INSN_DEFS[i].mn, mn)) {
            return &INSN_DEFS[i];
        }
    }
    return NULL;
}

#endif /* TATUM_LANG_INSN_TABLES_H */
""")

    return "".join(lines)


def main() -> int:
    forms = parse()
    text = generate(forms)
    OUT_PATH.write_text(text, encoding="utf-8", newline="\n")
    mnemonics = len({f.mn for f in forms})
    print("generated %s: %d mnemonics, %d forms"
          % (OUT_PATH.as_posix(), mnemonics, len(forms)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
