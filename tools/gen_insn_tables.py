#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成指令模式表（src/lang_insn_tables.h 与 src/lang_insn_tables.c）。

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

from gen_cpu_tables import FEATURES, feat_init, feat_mask

import env_config  # noqa: F401

TOOLS_DIR = Path(__file__).resolve().parent
DAT_PATH = TOOLS_DIR / "insns.dat"
OUT_HDR = TOOLS_DIR.parent / "src" / "lang_insn_tables.h"
OUT_SRC = TOOLS_DIR.parent / "src" / "lang_insn_tables.c"
# 清单交叉引用的访问分类表（ADR-0065 D3）：与 insns.dat 配对，
# 缺项/字母个数不符/可访存位置写 `-` 一律拒绝生成。
ACC_PATH = TOOLS_DIR / "xref_access.dat"

# ---------------------------------------------------------------------------
# 词汇表
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# 操作数类型词词汇表
#
# 每个类型词的匹配与诊断语义全部由描述符驱动：生成
# lang_insn_tables.h 中的 InsnOpDesc 表，lang_asm.c 的模式引擎查表
# 匹配与报错。新增类型词只需在 TYPE_WORDS 中登记并重新生成，
# C 源码无需改动。
#
# 描述符字段（与生成头文件中的 InsnOpDesc 一一对应）：
#   kind：     K_VPATH 寄存器/内存（字段 reg_w/mem_w）；K_GPATH gpr 族
#              （共享宽度语义）；K_FIXREG 固定寄存器（cl/ax）；
#              K_ST / K_ST0 / K_IMM 特殊种类。
#   flags：    F_VEC 寄存器必须是向量寄存器；F_REG_ONLY 不允许内存；
#              F_MEM_ONLY 不允许寄存器；F_FIXED_SRC 内存必须显式宽度且
#              不参与共享（rm8/rm16/rm32）；F_NO_BYTE 拒绝 8 位；
#              F_MEM_REQ 内存缺显式宽度报 NEED_SIZE（mK! 族）；
#              F_MEM_MODE 内存宽度随模式（远间接 m16:N：显式宽度优先、
#              缺省取模式默认，配 mem_w = -2 使用）。
#   reg_w：    VPATH 固定寄存器宽度（0=共享向量宽度 vx 族）；GPATH 的
#              期望宽度 want（0=无）；FIXREG 的寄存器宽度。
#   reg_code： FIXREG 的固定编码（cl=1、ax=0）。
#   mem_w：    0=不允许内存；-1=随 L 的向量宽度；-2=任意；>0=固定宽度。
#   err_kind/err_width：MATCH_KIND/MATCH_WIDTH 时的诊断类别（E_*），
#              C 侧按类别格式化，保证新增词不需要新文案分支。
#   size_hint：MATCH_NEED_SIZE 的宽度提示（H_*）。
# ---------------------------------------------------------------------------

K_VPATH, K_GPATH, K_FIXREG, K_ST, K_ST0, K_IMM, K_KREG, K_MMX, K_SREG, \
    K_SFIX, K_FARPTR = 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10
# 绝对地址内存（moffs）：A0–A3 一类「操作码 + 16 位偏移」的地址形式，
# 没有 ModRM，也不接受基址/变址/符号位移。
K_MOFFS = 11
# 控制/调试/测试寄存器（ADR-0022）：宽度 0 的特殊寄存器，编码在
# ModRM.reg，只做匹配（编码号由 RegDef.code 提供）；不参与共享宽度。
K_CREG, K_DREG, K_TREG = 12, 13, 14
# K_TMM：tile 寄存器 tmm0–tmm7（ADR-0159）。与 k/mm 同域（宽度 0、code 0..7），
# 靠 RegDef.tmm 区分。
K_TMM = 15
# K_FIXVEC：固定向量寄存器（xmm0，ADR-0206）。与 K_FIXREG 同属
# 「只匹配、不提供编码号」，但匹配的是带 F_VEC 标志的向量寄存器域。
K_FIXVEC = 16
F_VEC, F_REG_ONLY, F_MEM_ONLY, F_FIXED_SRC, F_NO_BYTE, F_MEM_REQ, \
    F_VEC_ANY, F_BCST, F_VSIB, F_FAR, F_NOSHARE, F_FAR_OK, F_MEM_MODE, \
    F_SIB = \
    1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192
E_IMM8, E_ST, E_ST0, E_AX, E_MEM, E_GPR, E_GPR_RANGE, E_GPR_REGMEM, \
    E_GPR_REGMEM_RANGE, E_GPR_REGMEM_EXPL, E_VEC, E_VEC_ANY, E_VEC_MEM, \
    E_CL, E_IMM, E_VEC_REGMEM, E_VEC3, E_KREG, E_VSIB = range(19)
# E_MMX/E_SREG/E_FARPTR 追加在末尾：C 侧 OPE_* 按同序声明，数值必须一致。
E_MMX = 19
E_SREG = 20
E_FARPTR = 21
# E_FIXVEC/E_FIXECX/E_FIXEDX：固定寄存器写错时的诊断类别（ADR-0206）。
# 数值必须与 C 侧 OPE_* 同序：OPE_AL/OPE_CREG/OPE_DREG/OPE_TREG 占
# 22..25，故新类别从 26 起。别按 TYPE_WORDS 声明顺序推——那会错位。
E_FIXVEC = 26
E_FIXECX = 27
E_FIXEDX = 28
E_AL = 22
E_CREG = 23
E_DREG = 24
E_TREG = 25
H_WORD, H_TWORD, H_BYTE, H_DWORD, H_DWQ = 0, 1, 2, 3, 4

# 类型词 -> (C 标识符, 注释, kind, flags, reg_w, reg_code, mem_w,
#            err_kind, err_width, size_hint)。
# 声明顺序即生成枚举的取值顺序：已生成的表依赖数值稳定，只允许追加、
# 不得重排或删除已有词条。
TYPE_WORDS = {
    "vx":      ("INSN_OP_VX", "xmm/ymm；同一形式内所有 vx 等宽",
                K_VPATH, F_VEC, 0, 0, 0, E_VEC_ANY, E_VEC, H_DWQ),
    "vx/mvx":  ("INSN_OP_VX_MEM", "等宽向量寄存器，或内存",
                K_VPATH, F_VEC, 0, 0, -1, E_VEC_REGMEM, E_VEC, H_DWQ),
    "mvx":     ("INSN_OP_MEM_VX", "仅内存，宽度随形式的向量宽度",
                K_VPATH, F_MEM_ONLY, -1, 0, -1, E_MEM, E_VEC_ANY, H_DWQ),
    "xmm":     ("INSN_OP_XMM", "固定 xmm 寄存器",
                K_VPATH, F_VEC, 16, 0, 0, E_VEC, E_VEC, H_DWQ),
    "ymm":     ("INSN_OP_YMM", "固定 ymm 寄存器",
                K_VPATH, F_VEC, 32, 0, 0, E_VEC, E_VEC, H_DWQ),
    "xmm/m16": ("INSN_OP_XMM_M16", "xmm 或 16 位内存",
                K_VPATH, F_VEC, 16, 0, 2, E_VEC_MEM, E_VEC, H_DWQ),
    "xmm/m32": ("INSN_OP_XMM_M32", "xmm 或 32 位内存",
                K_VPATH, F_VEC, 16, 0, 4, E_VEC_MEM, E_VEC, H_DWQ),
    "xmm/m64": ("INSN_OP_XMM_M64", "xmm 或 64 位内存",
                K_VPATH, F_VEC, 16, 0, 8, E_VEC_MEM, E_VEC, H_DWQ),
    "xmm/m128": ("INSN_OP_XMM_M128", "xmm 或 128 位内存",
                 K_VPATH, F_VEC, 16, 0, 16, E_VEC_MEM, E_VEC, H_DWQ),
    "ymm/m256": ("INSN_OP_YMM_M256", "ymm 或 256 位内存",
                 K_VPATH, F_VEC, 32, 0, 32, E_VEC_MEM, E_VEC, H_DWQ),
    "m32":     ("INSN_OP_M32", "仅 32 位内存，宽度前缀可省略",
                K_VPATH, F_MEM_ONLY, -1, 0, 4, E_MEM, E_VEC_ANY, H_DWQ),
    "m64":     ("INSN_OP_M64", "仅 64 位内存，宽度前缀可省略",
                K_VPATH, F_MEM_ONLY, -1, 0, 8, E_MEM, E_VEC_ANY, H_DWQ),
    "m128":    ("INSN_OP_M128", "仅 128 位内存",
                K_VPATH, F_MEM_ONLY, -1, 0, 16, E_MEM, E_VEC_ANY, H_DWQ),
    "m8":      ("INSN_OP_M8", "仅 8 位内存",
                K_VPATH, F_MEM_ONLY, -1, 0, 1, E_MEM, E_VEC_ANY, H_DWQ),
    "m16":     ("INSN_OP_M16", "仅 16 位内存",
                K_VPATH, F_MEM_ONLY, -1, 0, 2, E_MEM, E_VEC_ANY, H_DWQ),
    "m":       ("INSN_OP_MEM", "仅内存，不限制宽度",
                K_VPATH, F_MEM_ONLY, -1, 0, -2, E_MEM, E_VEC_ANY, H_DWQ),
    "m32!":    ("INSN_OP_M32_REQ", "仅 32 位内存，必须写宽度前缀",
                K_VPATH, F_MEM_ONLY | F_MEM_REQ, -1, 0, 4,
                E_MEM, E_VEC_ANY, H_DWQ),
    "m64!":    ("INSN_OP_M64_REQ", "仅 64 位内存，必须写宽度前缀",
                K_VPATH, F_MEM_ONLY | F_MEM_REQ, -1, 0, 8,
                E_MEM, E_VEC_ANY, H_DWQ),
    "m16!":    ("INSN_OP_M16_REQ", "仅 16 位内存，必须写宽度前缀",
                K_VPATH, F_MEM_ONLY | F_MEM_REQ, -1, 0, 2,
                E_MEM, E_VEC_ANY, H_WORD),
    "m80!":    ("INSN_OP_M80_REQ", "仅 80 位内存，必须写宽度前缀",
                K_VPATH, F_MEM_ONLY | F_MEM_REQ, -1, 0, 10,
                E_MEM, E_VEC_ANY, H_TWORD),
    # 80 位内存且**宽度可省略**（ADR-0122 D2）：`fbld`/`fbstp` 只有 80 位
    # 一个形式，与 `m16`（`fnstcw` 一族）同口径；`fld`/`fstp` 仍有
    # m32/m64/m80 三档，继续用 `m80!` 强制显式宽度。
    "m80":     ("INSN_OP_M80", "仅 80 位内存，宽度前缀可省略",
                K_VPATH, F_MEM_ONLY, -1, 0, 10,
                E_MEM, E_VEC_ANY, H_TWORD),
    "st":      ("INSN_OP_ST", "x87 栈寄存器 st(0)..st(7)",
                K_ST, 0, 0, 0, 0, E_ST, E_ST, H_DWQ),
    "st0":     ("INSN_OP_ST0", "仅 x87 栈顶 st(0)",
                K_ST0, 0, 0, 0, 0, E_ST0, E_ST0, H_DWQ),
    # 固定向量寄存器 xmm0（ADR-0206）：blendv 族的隐式控制掩码只取
    # xmm0；带 F_VEC 让反汇编走向量渲染分支。宽度 16 字节、编码号 0。
    "xmm0":    ("INSN_OP_XMM0", "固定向量寄存器 xmm0（不参与编码）",
                K_FIXVEC, F_VEC, 16, 0, 0, E_FIXVEC, E_FIXVEC, H_DWQ),
    "ax":      ("INSN_OP_AX", "固定 16 位累加器 ax（不参与编码）",
                K_FIXREG, 0, 2, 0, 0, E_AX, E_AX, H_DWQ),
    "eax":     ("INSN_OP_EAX", "固定 32 位累加器 eax（不参与编码）",
                K_FIXREG, 0, 4, 0, 0, E_AX, E_AX, H_DWQ),
    # 固定 64 位累加器（ADR-0030 D1）：只服务 `xchg rax, r64` 的 `90/o`
    # 短形式。与 ax/eax 同走 OPK_FIXREG 的通用分支（比宽度与编码号 0），
    # 不需要新的匹配分支。
    "rax":     ("INSN_OP_RAX", "固定 64 位累加器 rax（不参与编码）",
                K_FIXREG, 0, 8, 0, 0, E_AX, E_AX, H_DWQ),
    # 隐式 GPR（ADR-0206）：mwait/mwaitx 的 ecx、tpause/umwait 的
    # edx/eax；只匹配寄存器号与宽度，不参与 ModRM 编码。
    "ecx":     ("INSN_OP_ECX", "固定 32 位寄存器 ecx（不参与编码）",
                K_FIXREG, 0, 4, 1, 0, E_FIXECX, E_FIXECX, H_DWQ),
    "edx":     ("INSN_OP_EDX", "固定 32 位寄存器 edx（不参与编码）",
                K_FIXREG, 0, 4, 2, 0, E_FIXEDX, E_FIXEDX, H_DWQ),
    "r8":      ("INSN_OP_R8", "8 位通用寄存器",
                K_VPATH, 0, 1, 0, 0, E_GPR, E_GPR, H_DWQ),
    "r16":     ("INSN_OP_R16", "16 位通用寄存器",
                K_VPATH, 0, 2, 0, 0, E_GPR, E_GPR, H_DWQ),
    "r32":     ("INSN_OP_R32", "32 位通用寄存器",
                K_VPATH, 0, 4, 0, 0, E_GPR, E_GPR, H_DWQ),
    "r64":     ("INSN_OP_R64", "64 位通用寄存器",
                K_VPATH, 0, 8, 0, 0, E_GPR, E_GPR, H_DWQ),
    # 8 位通用寄存器或 8 位内存：内存侧宽度**可由形式推出**，不必写前缀。
    # 与 r32/m8 同族，只是 reg_w = 1；服务 setcc（唯一 m8 形式）。
    # 不能复用 gprm8：那是「共享宽度」，宽度要等另一个操作数给，单操作数
    # 场景无处可来；而 gprm8 还被 inc/dec/neg/not/imul/mul/div/idiv 共用，
    # 那些是**真多解**（各有 gprmW 的 16/32/64 档），改它会静默取 8 位。
    # err_width 用 E_GPR 而不是同族的 E_VEC：后者会把 `setz eax` 报成
    # 「must be a xmm register」。r 族的 12 个既有词有同样瑕疵，已由
    # TC-071 一并订正（`E_VEC` 现在是「期望宽度来自共享向量宽度」的专用值）。
    # kind 必须是 GPATH 而不是 VPATH 的 r 族：VPATH 的寄存器分支只校验、
    # **不设共享宽度**，`setz al` 到发射阶段会因 width == 0 报
    # `operand size required`。GPATH 的寄存器分支本来就会写 `*gw`。
    "r8/m8":   ("INSN_OP_R8_M8", "8 位通用寄存器或 8 位内存（宽度由形式确定）",
                K_GPATH, 0, 1, 0, 1, E_GPR_REGMEM, E_GPR, H_BYTE),
    "r16/m16": ("INSN_OP_R16_M16", "16 位通用寄存器或 16 位内存",
                K_VPATH, 0, 2, 0, 2, E_GPR_REGMEM, E_GPR_REGMEM, H_WORD),
    "r32/m8":  ("INSN_OP_R32_M8", "32 位通用寄存器或 8 位内存",
                K_VPATH, 0, 4, 0, 1, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    "r32/m16": ("INSN_OP_R32_M16", "32 位通用寄存器或 16 位内存",
                K_VPATH, 0, 4, 0, 2, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    "r64/m8":  ("INSN_OP_R64_M8", "64 位通用寄存器或 8 位内存",
                K_VPATH, 0, 8, 0, 1, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    "r32/m32": ("INSN_OP_R32_M32", "32 位通用寄存器或 32 位内存",
                K_VPATH, 0, 4, 0, 4, E_GPR_REGMEM, E_GPR, H_DWQ),
    "r64/m64": ("INSN_OP_R64_M64", "64 位通用寄存器或 64 位内存",
                K_VPATH, 0, 8, 0, 8, E_GPR_REGMEM, E_GPR, H_DWQ),
    "imm8":    ("INSN_OP_IMM8", "8 位立即数（值域在编码阶段检查）",
                K_IMM, 0, 0, 0, 0, E_IMM8, E_IMM8, H_DWQ),
    # 32 位立即数（XOP 的 +id，TBM bextr）：与 imm8 同为「只判种类」的
    # K_IMM，宽度由形式后缀决定、值域在编码阶段检查；单词独立存在是为了
    # 让 rm 角色校验与诊断指称宽度时不再借用 imm8 的语义。
    "imm32":   ("INSN_OP_IMM32", "32 位立即数（VEX MAP7 / XOP +id；值域在编码阶段检查）",
                K_IMM, 0, 0, 0, 0, E_IMM, E_IMM, H_DWQ),
    "gpr8":    ("INSN_OP_GPR8", "8 位通用寄存器",
                K_GPATH, F_REG_ONLY, 1, 0, 0, E_GPR, E_GPR, H_DWQ),
    "gpr16":   ("INSN_OP_GPR16", "16 位通用寄存器",
                K_GPATH, F_REG_ONLY, 2, 0, 0, E_GPR, E_GPR, H_DWQ),
    "gpr32":   ("INSN_OP_GPR32", "32 位通用寄存器",
                K_GPATH, F_REG_ONLY, 4, 0, 0, E_GPR, E_GPR, H_DWQ),
    "gpr64":   ("INSN_OP_GPR64", "64 位通用寄存器",
                K_GPATH, F_REG_ONLY, 8, 0, 0, E_GPR, E_GPR, H_DWQ),
    "gprW":    ("INSN_OP_GPRW", "16/32/64 位通用寄存器",
                K_GPATH, F_REG_ONLY | F_NO_BYTE, 0, 0, 0,
                E_GPR_RANGE, E_GPR_RANGE, H_DWQ),
    "gprm8":   ("INSN_OP_GPRM8", "8 位通用寄存器或内存（共享宽度）",
                K_GPATH, 0, 1, 0, 0, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    "gprmW":   ("INSN_OP_GPRMW", "16/32/64 位通用寄存器或内存（共享宽度）",
                K_GPATH, F_NO_BYTE, 0, 0, 0,
                E_GPR_REGMEM_RANGE, E_GPR_REGMEM_RANGE, H_DWQ),
    "memg":    ("INSN_OP_MEMG", "仅内存，宽度与另一操作数共享",
                K_GPATH, F_MEM_ONLY, 0, 0, 0, E_MEM, E_VEC_ANY, H_DWQ),
    "rm8":     ("INSN_OP_RM8", "8 位通用寄存器或 8 位内存（固定宽度源）",
                K_GPATH, F_FIXED_SRC, 1, 0, 0,
                E_GPR_REGMEM_EXPL, E_GPR_REGMEM_EXPL, H_BYTE),
    "rm16":    ("INSN_OP_RM16", "16 位通用寄存器或 16 位内存",
                K_GPATH, F_FIXED_SRC, 2, 0, 0,
                E_GPR_REGMEM_EXPL, E_GPR_REGMEM_EXPL, H_WORD),
    # 16 位源（LAR/LSL 的源操作数恒为 r/m16）：寄存器必须 16 位，内存的
    # 宽度词可省略（`lar eax, [eax]`），写了必须是 `word`。
    # F_NOSHARE 是关键：宽度只做校验、**不参与共享**——否则
    # `lar eax, word [eax]` 会与目的寄存器的 32 位宽度冲突，把 SDM 的
    # 正规写法判成宽度不匹配（TC-027 实测踩过）。故不能用 rm16：
    # rm16 属 K_GPATH，它的 F_FIXED_SRC 会强制内存必须写宽度前缀。
    "rm16s":   ("INSN_OP_RM16S", "16 位源：16 位通用寄存器或 16 位内存（宽度可省略、不共享）",
                K_VPATH, F_NOSHARE, 2, 0, 2,
                E_GPR_REGMEM, E_GPR, H_WORD),
    "rm32":    ("INSN_OP_RM32", "32 位通用寄存器或 32 位内存",
                K_GPATH, F_FIXED_SRC, 4, 0, 0,
                E_GPR_REGMEM_EXPL, E_GPR_REGMEM_EXPL, H_DWORD),
    "rm64":    ("INSN_OP_RM64", "64 位通用寄存器或 64 位内存（分支间接）",
                K_GPATH, 0, 8, 0, 0, E_GPR_REGMEM, E_GPR, H_DWQ),
    "cl":      ("INSN_OP_CL", "固定 8 位寄存器 cl",
                K_FIXREG, 0, 1, 1, 0, E_CL, E_VEC_ANY, H_DWQ),
    "imm":     ("INSN_OP_IMM", "立即数（宽度由编码后缀决定）",
                K_IMM, 0, 0, 0, 0, E_IMM, E_VEC_ANY, H_DWQ),
    "vzx":     ("INSN_OP_VZX", "xmm/ymm/zmm；同一形式内等宽",
                K_VPATH, F_VEC_ANY, 0, 0, 0, E_VEC3, E_VEC, H_DWQ),
    "vzx/mvzx": ("INSN_OP_VZX_MEM", "等宽向量寄存器（含 zmm），或内存",
                 K_VPATH, F_VEC_ANY, 0, 0, -1, E_VEC_REGMEM, E_VEC, H_DWQ),
    "mvzx":    ("INSN_OP_MEM_VZX", "仅内存，宽度随形式的向量宽度",
                K_VPATH, F_MEM_ONLY, -1, 0, -1, E_MEM, E_VEC_ANY, H_DWQ),
    "zmm":     ("INSN_OP_ZMM", "固定 zmm 寄存器",
                K_VPATH, F_VEC_ANY, 64, 0, 0, E_VEC, E_VEC, H_DWQ),
    "zmm/m512": ("INSN_OP_ZMM_M512", "zmm 或 512 位内存",
                 K_VPATH, F_VEC_ANY, 64, 0, 64, E_VEC_MEM, E_VEC, H_DWQ),
    "k":       ("INSN_OP_K", "掩码寄存器 k0..k7（reg/rm/vvvv 均可）",
                K_KREG, 0, 0, 0, 0, E_KREG, E_KREG, H_DWQ),
    "m32bcst": ("INSN_OP_M32_BCST", "32 位内存，{1toN} 广播（EVEX.b）",
                K_VPATH, F_MEM_ONLY | F_BCST, -1, 0, 4,
                E_MEM, E_VEC_ANY, H_DWQ),
    "m64bcst": ("INSN_OP_M64_BCST", "64 位内存，{1toN} 广播（EVEX.b）",
                K_VPATH, F_MEM_ONLY | F_BCST, -1, 0, 8,
                E_MEM, E_VEC_ANY, H_DWQ),
    "m256":    ("INSN_OP_M256", "仅 256 位内存，宽度前缀可省略",
                K_VPATH, F_MEM_ONLY, -1, 0, 32, E_MEM, E_VEC_ANY, H_DWQ),
    # VSIB（gather/scatter）：变址必须是向量寄存器。索引的**元素**宽度
    # 不参与编码（由助记符决定），故只约束索引寄存器本身是 xmm/ymm/zmm；
    # 索引 bit4 由 EVEX.V' 承载，见 design-insn-tables.md §4.1。
    "vsibx":   ("INSN_OP_VSIBX", "VSIB 内存，变址为 xmm",
                K_VPATH, F_MEM_ONLY | F_VSIB, -1, 0, -2,
                E_VSIB, E_VEC_ANY, H_DWQ),
    "vsiby":   ("INSN_OP_VSIBY", "VSIB 内存，变址为 ymm",
                K_VPATH, F_MEM_ONLY | F_VSIB, -1, 0, -2,
                E_VSIB, E_VEC_ANY, H_DWQ),
    "vsibz":   ("INSN_OP_VSIBZ", "VSIB 内存，变址为 zmm",
                K_VPATH, F_MEM_ONLY | F_VSIB, -1, 0, -2,
                E_VSIB, E_VEC_ANY, H_DWQ),
    # MMX（D6）：mm0-mm7 与 k 寄存器同处「宽度 0 / code 0..7」的编码域，
    # 只能靠 RegDef.mmx 区分。mm/m64 允许 64 位内存（宽度前缀可省略）。
    "mm":      ("INSN_OP_MM", "MMX 寄存器 mm0..mm7",
                K_MMX, F_REG_ONLY, 0, 0, 0, E_MMX, E_MMX, H_DWQ),
    "mm/m64":  ("INSN_OP_MM_M64", "mm 或 64 位内存",
                K_MMX, 0, 0, 0, 8, E_MMX, E_MMX, H_DWQ),
    # 段寄存器（G1）：es/cs/ss/ds 宽度同为 2，但编码域独立 0..3，
    # 靠 RegDef.sreg 与通用寄存器区分，且不得作地址寄存器。
    "sreg":    ("INSN_OP_SREG", "段寄存器 es/cs/ss/ds",
                K_SREG, 0, 2, 0, 0, E_SREG, E_SREG, H_WORD),
    # 控制/调试/测试寄存器（ADR-0022）：宽度 0——它们不提供操作数宽度
    # （宽度由指令隐含并由 GPR 侧的数字给出），编码在 ModRM.reg。
    "cr":      ("INSN_OP_CR", "控制寄存器 cr0/cr2-cr4/cr8",
                K_CREG, 0, 0, 0, 0, E_CREG, E_CREG, H_DWQ),
    "dr":      ("INSN_OP_DR", "调试寄存器 dr0-dr7",
                K_DREG, 0, 0, 0, 0, E_DREG, E_DREG, H_DWQ),
    "tr":      ("INSN_OP_TR", "测试寄存器 tr3-tr7",
                K_TREG, 0, 0, 0, 0, E_TREG, E_TREG, H_DWQ),
    # 固定段寄存器：只用于 FIXED 行（push/pop es 等操作码内置的形式），
    # 让 `push es` 与 `push ds` 的签名可区分。
    "es":      ("INSN_OP_ES", "段寄存器 es", K_SFIX, 0, 2, 0, 0,
                E_SREG, E_SREG, H_WORD),
    "cs":      ("INSN_OP_CS", "段寄存器 cs", K_SFIX, 0, 2, 1, 0,
                E_SREG, E_SREG, H_WORD),
    "ss":      ("INSN_OP_SS", "段寄存器 ss", K_SFIX, 0, 2, 2, 0,
                E_SREG, E_SREG, H_WORD),
    "ds":      ("INSN_OP_DS", "段寄存器 ds", K_SFIX, 0, 2, 3, 0,
                E_SREG, E_SREG, H_WORD),
    # fs/gs 是 82386 起才有的（ADR-0017）：类型词本身不带能力要求，
    # 运行时的寄存器级检查（RegDef.cpu）负责在 cpu 8086/286 上报错。
    "fs":      ("INSN_OP_FS", "段寄存器 fs", K_SFIX, 0, 2, 4, 0,
                E_SREG, E_SREG, H_WORD),
    "gs":      ("INSN_OP_GS", "段寄存器 gs", K_SFIX, 0, 2, 5, 0,
                E_SREG, E_SREG, H_WORD),
    # 远指针立即数（G2）：`jmp seg:off` / `call seg:off`，两个常量。
    # 操作数本身在语法层就是 seg:off 二元组（Operand.kind = OP_FARPTR），
    # 不是普通立即数，因此单列一个 kind：普通 imm 形式不接受它，它也
    # 不接受普通 imm。
    # 偏移宽度随模式（bits 16 两字节、bits 32 四字节），由发射端取，
    # 类型词只说「段 16 位 + 偏移按模式」（ADR-0024 §8.2，原名 ptr1616）。
    "ptrfar": ("INSN_OP_PTRFAR", "远指针立即数 seg:off（段 16 位，偏移宽度随模式）",
                K_FARPTR, 0, 0, 0, 0, E_FARPTR, E_FARPTR, H_WORD),
    # 远内存 m16:N：只服务 `jmp far [mem]`/`call far [mem]`。
    # F_FAR 要求源码里必须写 `far` 修饰符——`jmp [bx]` 是**近**间接跳转
    # （FF /4），绝不能让它静默落到 FF /5 上。
    # F_MEM_MODE + mem_w = -2：m16:16 / m16:32 / m16:64 由模式决定，
    # 且显式宽度可以覆盖（bits 16 的 `dword`、bits 32 的 `word`、
    # bits 64 的 `dword`），一个固定宽度表达不完（ADR-0024 §8.3）。
    # F_NOSHARE：宽度只用于校验，不参与共享宽度——否则
    # `les r16, far [bx]` 的操作数宽度会被顶成 dword。
    "mfar":    ("INSN_OP_MFAR", "远内存 m16:N（宽度随模式，必须写 far）",
                K_VPATH, F_MEM_ONLY | F_FAR | F_NOSHARE | F_MEM_MODE, -1, 0, -2,
                E_MEM, E_MEM, H_WORD),
    # 远指针装载（`les`/`lds`）的源：`far` 可省略（与 NASM 一致），
    # 写了也当作冗余修饰符忽略。宽度由**目的寄存器**定（`les ax, …` 是
    # m16:16、`les eax, …` 是 m16:32），故 mem_w = -3 表示「16 或 32，
    # 且必须与目的宽度一致」——显式 `word`/`dword` 与目的对上才接受
    # （ADR-0030 D2：NASM 接受 `les eax, dword [eax]`，本仓原先一律拒收）。
    "mfarld":  ("INSN_OP_MFARLD", "远内存 m16:16/m16:32（宽度随目的寄存器）",
                K_VPATH, F_MEM_ONLY | F_NOSHARE | F_FAR_OK, -1, 0, -3,
                E_MEM, E_MEM, H_WORD),
    # 累加器 al（G3）：与 ax 同属固定寄存器机制，只在宽度（1）与
    # 编码号（0）上不同；`mov al, ...` / `test al, imm` 的短形式靠它
    # 与 gprm8 区分开，从而排在长形式之前。
    "al":      ("INSN_OP_AL", "固定 8 位累加器 al（不参与编码）",
                K_FIXREG, 0, 1, 0, 0, E_AL, E_AL, H_DWQ),
    # moffs（G3）：绝对地址内存，操作数与「操作码 + 16 位偏移」直接对应，
    # 没有 ModRM。只服务 bits 16 的 A0–A3（数据行写 MOFFS.[o32.]B16.<opc>），
    # 位移可以是常量或符号（ADR-0016：两趟定长，符号第二趟求值）。
    "moffs8":  ("INSN_OP_MOFFS8", "8 位绝对地址内存（A0/A2）",
                K_MOFFS, F_MEM_ONLY, -1, 0, 1, E_MEM, E_MEM, H_BYTE),
    "moffs16": ("INSN_OP_MOFFS16", "16 位绝对地址内存（A1/A3）",
                K_MOFFS, F_MEM_ONLY, -1, 0, 2, E_MEM, E_MEM, H_WORD),
    "moffs32": ("INSN_OP_MOFFS32", "32 位绝对地址内存（A1/A3 + 0x66）",
                K_MOFFS, F_MEM_ONLY, -1, 0, 4, E_MEM, E_MEM, H_DWORD),
    # 64 位源、16 位内存（`mov es, rax`）：`r32/m16` 的 64 位版。
    # `8E` 只取源的低 16 位，位宽不改变编码，所以数据行配 `D64`
    # （宽度 8 但**不发 REX.W**，ADR-0018 D4 / TC-067）。
    "r64/m16": ("INSN_OP_R64_M16", "64 位通用寄存器或 16 位内存（8E 的 64 位源）",
                K_VPATH, 0, 8, 0, 2, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    # 512 位内存块（ADR-0126）：movdir64b/enqcmd(s) 的源操作数。
    # F_NOSHARE：64 字节宽度不参与「同语句共享宽度」推导，否则与目的
    # r16/r32/r64 的 2/4/8 字节撞成宽度冲突。宽度前缀可省略；
    # 写了 `qword` 等小宽度会被判宽度不符（与 NASM 一致）。
    "m512":    ("INSN_OP_M512", "512 位内存块（宽度前缀可省略）",
                K_VPATH, F_MEM_ONLY | F_NOSHARE, -1, 0, 64,
                E_MEM, E_VEC_ANY, H_DWQ),
    # 16 位广播（AVX10 FP16，ADR-0133）：元素 2 字节，disp8 元组 T2。
    "m16bcst": ("INSN_OP_M16_BCST", "16 位内存，{1toN} 广播（EVEX.b）",
                K_VPATH, F_MEM_ONLY | F_BCST, -1, 0, 2,
                E_MEM, E_VEC_ANY, H_DWQ),
    # 384 位内存块（Key Locker，ADR-0158）：aesenc/dec*k l 的句柄是
    # 48 字节，aesenc/decwide*k l 也是。宽度前缀可省略；显式宽度不等于
    # 48 报 AS235（与 m512 的口径一致）。F_NOSHARE：不与目的 xmm 的
    # 16 字节共享宽度。
    "m384":    ("INSN_OP_M384", "384 位内存块（宽度前缀可省略）",
                K_VPATH, F_MEM_ONLY | F_NOSHARE, -1, 0, 48,
                E_MEM, E_VEC_ANY, H_DWQ),
    # tile 寄存器（AMX，ADR-0159）：宽度 0 的特殊寄存器，与 k/mm 同域，
    # 靠 RegDef.tmm 区分。可作 ModRM.reg、ModRM.rm 与 VEX.vvvv。
    "tmm":     ("INSN_OP_TMM", "AMX tile 寄存器 tmm0..tmm7（reg/rm/vvvv 均可）",
                K_TMM, F_REG_ONLY, 0, 0, 0, E_KREG, E_KREG, H_DWQ),
    # 512 位内存且**强制 SIB**（AMX 的 tileloadd/tilestored/t2rpntlvwz*，
    # ADR-0159 D2）：SIB 的 index 是「步长寄存器」，省略即步长 0，所以
    # 无变址时也必须保留 SIB（index=4）。变址是通用寄存器，故不能复用
    # VSIB 族（那里的变址是向量寄存器，宽度与 EVEX V' 规则都不适用）。
    "m512sib": ("INSN_OP_M512SIB", "512 位内存块，强制 SIB（步长寄存器）",
                K_VPATH, F_MEM_ONLY | F_NOSHARE | F_SIB, -1, 0, 64,
                E_MEM, E_VEC_ANY, H_DWQ),
    # APX 立即数目的（ADR-0176 D4）：寄存器或内存，宽度由类型词固定；
    # 内存侧**必须**写宽度前缀（F_MEM_REQ），否则 `add {evex} [rax], 1`
    # 会在 8/16/32/64 四行里静默挑一行。此前 F_MEM_REQ 只在向量分支生效，
    # GPATH 分支在本批一并补上。四个词按宽度分档，服务 map4 的 80/83/81。
    "r8/m8!":   ("INSN_OP_R8_M8_REQ",
                 "8 位通用寄存器或 8 位内存，内存须写宽度前缀",
                 K_GPATH, F_MEM_REQ, 1, 0, 1, E_GPR_REGMEM, E_GPR, H_BYTE),
    "r16/m16!": ("INSN_OP_R16_M16_REQ",
                 "16 位通用寄存器或 16 位内存，内存须写宽度前缀",
                 K_GPATH, F_MEM_REQ, 2, 0, 2, E_GPR_REGMEM, E_GPR_REGMEM,
                 H_WORD),
    "r32/m32!": ("INSN_OP_R32_M32_REQ",
                 "32 位通用寄存器或 32 位内存，内存须写宽度前缀",
                 K_GPATH, F_MEM_REQ, 4, 0, 4, E_GPR_REGMEM, E_GPR_REGMEM,
                 H_DWQ),
    "r64/m64!": ("INSN_OP_R64_M64_REQ",
                 "64 位通用寄存器或 64 位内存，内存须写宽度前缀",
                 K_GPATH, F_MEM_REQ, 8, 0, 8, E_GPR_REGMEM, E_GPR_REGMEM,
                 H_DWQ),
    # 固定宽度的「寄存器或内存（共享宽度）」：ccmp/ctest 的 rm,reg 方向
    # 需要寄存器也能落在 rm（NASM 对 reg,reg 选 0x38/0x84），内存则可由
    # 另一操作数给宽度（`ccmp [rax], rbx` 不写 dword）。gprmW 是宽度自动
    # 推导的变体，EVEX 行需要按行固定 pp/W，故另立 16/32/64 三档。
    # 追加在词表末尾，保持既有枚举值不变（表数据依赖数值稳定）。
    "gprm16":  ("INSN_OP_GPRM16", "16 位通用寄存器或内存（共享宽度）",
                K_GPATH, 0, 2, 0, 0, E_GPR_REGMEM, E_GPR_REGMEM, H_WORD),
    "gprm32":  ("INSN_OP_GPRM32", "32 位通用寄存器或内存（共享宽度）",
                K_GPATH, 0, 4, 0, 0, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
    "gprm64":  ("INSN_OP_GPRM64", "64 位通用寄存器或内存（共享宽度）",
                K_GPATH, 0, 8, 0, 0, E_GPR_REGMEM, E_GPR_REGMEM, H_DWQ),
}

# VSIB 类型词的索引寄存器宽度（字节）；未登记的词为 0（非 VSIB）。
VSIB_INDEX_W = {"vsibx": 16, "vsiby": 32, "vsibz": 64}

# 操作数类型词 -> 生成的枚举名（其余代码沿用）。
OPERAND_TYPES = {w: t[0] for w, t in TYPE_WORDS.items()}

# 可作为 ModRM.reg / VEX.vvvv 角色的纯寄存器类型词。编码器在这些位置
# 直接解引用寄存器（不检查内存），因此内存兼容类型词一律不允许。
REG_TYPES = {"vx", "xmm", "ymm", "vzx", "zmm", "k", "mm", "tmm", "r8", "r16",
             "r32", "r64", "gpr8", "gpr16", "gpr32", "gpr64", "gprW",
             "sreg", "al", "cr", "dr", "tr"}

# 固定寄存器类型词（K_FIXREG/K_SFIX）：只做匹配、不提供编码号。`/o`
# 形式允许它们出现在非编码位置（`xchg ax, gpr16` 的 ax），`/f` 形式
# 则要求首操作数是其中之一（累加器立即数 04/05/A8/A9）。
FIX_REG_TYPES = {w for w, t in TYPE_WORDS.items()
                 if t[2] in (K_FIXREG, K_SFIX, K_FIXVEC)}
# ADR-0206：末尾出现就不占 ModRM 的类型词（`cl`、`xmm0`/固定 GPR）。
# 与 C 侧 emit_gpr_form / roles_of / render 三处的判定保持同表。
TRAILING_NO_MODRM = set(FIX_REG_TYPES) | {"imm"}

# `/o` 形式里能把寄存器号放进操作码低 3 位的类型词（gpr 族纯寄存器）。
GPR_O_TYPES = {w for w, t in TYPE_WORDS.items()
               if t[2] == K_GPATH and (t[3] & F_REG_ONLY)}

# 可作为 ModRM.rm 角色的类型词：除立即数与 cl 外的全部类型。
# 掩码寄存器（k）可作 rm（kmov 的 k↔GPR、k↔k 与掩码算术的第三源）。
# 控制/调试/测试寄存器（ADR-0022）只能出现在 ModRM.reg 位置：
# 它们没有 rm 角色，`mov cr0, cr1` 一类必须被数据行校验挡下。
RM_TYPES = set(OPERAND_TYPES) - {"imm8", "imm32", "imm", "cl", "cr", "dr",
                                 "tr"}

# 存储形式（/s）首操作数（ModRM.rm 目的）可用的类型词。除仅内存/内存
# 兼容词外，还包括固定向量寄存器：窄化存储（vpmovdb 等）与 compress 的
# 目的操作数编码在 ModRM.rm，寄存器与内存两种形式共用同一 /s 行。
MEM_TYPES = {"vx/mvx", "mvx", "xmm/m16", "xmm/m32", "xmm/m64",
             "xmm/m128", "ymm/m256", "m8", "m16", "m32", "m64", "m128",
             "m256", "m", "m32!", "m64!", "m16!", "m80!", "vzx/mvzx",
             "mvzx", "zmm/m512", "r16", "r32", "r64",
             "r16/m16", "r32/m8", "r32/m16", "r64/m8", "r32/m32", "r64/m64",
             "r64/m16",
             "gprm8", "gprmW", "gprm16", "gprm32", "gprm64", "memg",
             "xmm", "ymm", "zmm",
             # gpr32/gpr64 只出现在 rm 角色：`/s` 的第一操作数本来就可以是
             # 纯寄存器（CR/DR/TR 的 GPR 侧就是 `mov eax, cr0`），
             # 校验要表达的是「能当 rm」，不是「一定是内存」。
             "gpr32", "gpr64",
             "vsibx", "vsiby", "vsibz", "mm/m64",
             # AMX（ADR-0159）：ldtilecfg/sttilecfg 的 m512 与
             # tileloadd/tilestored/t2rpntlvwz* 的 m512sib（存储形式首操作数）。
             "m512", "m512sib"}

# x87 内存形式允许的操作数类型词。数值形式（fld/fst/fadd…）必须显式写出
# 宽度前缀，否则 `fld [eax]` 无法知道是 m32 还是 m64；环境块与状态块
# （fldenv/fstenv/frstor/fsave）的尺寸随操作数尺寸变化，不是数值宽度，
# 用不限宽的 `m`，源码也不写前缀（与 NASM 一致）。
# `m16`（可省略前缀）只给控制字/状态字那一对：fldcw/fnstcw 在硬件上只有
# m16 一档，前缀无处可推错（TC-069 / ADR-0054 D7「宽度唯一不强制标注」）。
# `m80`（可省略前缀）同理只给 fbld/fbstp：80 位 BCD 只有一档（ADR-0122 D2）。
X87_MEM_TYPES = {"m16!", "m32!", "m64!", "m80!", "m80", "m", "m16"}

PP = {"NP": 0, "66": 1, "F3": 2, "F2": 3}
MAP = {"NONE": 0, "0F": 1, "0F38": 2, "0F3A": 3,
       "M4": 4, "M5": 5, "M6": 6, "M7": 7,
       "M8": 8, "M9": 9, "M10": 10}
# 0=vvvv 保留、1=NDS(op1)、2=NDD(op0)、3=NDS3(op2，且 rm=op1)、
# 4=NDD3(vvvv=op0、reg=op1、rm=op2)、5=NDM(vvvv=op0、rm=op1、reg=op2)。
# 4/5 只用于 APX（map4）的三操作数形式：两者的差别是 ModRM.reg 与
# ModRM.rm 各自取哪个操作数（ADR-0175 D1）。
ROLE = {None: 0, "NDS": 1, "NDD": 2, "NDS3": 3, "NDD3": 4, "NDM": 5}
ROLE_APX_ND = (2, 4, 5)

L_AUTO = 0xFF

# VEX 前缀形式。M7（VEX MAP7）与 `+id`（32 位尾随立即数）用于 MSR
# imm32 三条（ADR-0205）；`ILEAD` 表示立即数写在第一操作数。
ENC_RE = re.compile(
    r"^VEX\.((?:[A-Za-z0-9]+\.)*)(NP|66|F3|F2)\.(0F38|0F3A|0F|M5|M6|M7):"
    r"([0-9A-Fa-f]{2})(/r|/[0-7]|/s|/n)(\+ib2?|\+id)?(?:\.(R0))?$"
)

# XOP 前缀形式（AMD TBM/LWP 与 XOP 向量族）：XOP.[flag.]*<pp>.<映射>:<操作码>
#                    (/r|/N)[+ib|+ib2]。
#   前缀字节为 8F（三字节），第二字节低 5 位是映射号 8/9/10；其余字段
#   （R/X/B 取反、W、vvvv、L、pp）与 VEX 同义。映射号与 VEX 的 1/2/3 不冲突，
#   解码时按第二字节低 5 位 >= 8 与 0x8F 的 pop 形式区分（ADR-0153）。
#   与 VEX 一样，本族没有 /s 与 /n：XOP 形式的目的恒在寄存器侧。
ENC_XOP_RE = re.compile(
    r"^XOP\.((?:[A-Za-z0-9]+\.)*)(NP|66|F3|F2)\.(M8|M9|M10):"
    r"([0-9A-Fa-f]{2})(/r|/[0-7])(\+ib2?|\+id)?$"
)

# EVEX 前缀形式（AVX-512）：EVEX.[flag.]*<pp>.<映射>:<操作码>
#                    (/r|/N|/s)[+ib|+ib2][.TN]。
#   flag  NDS/NDD/W/L0/L1 与 VEX 相同，另加 L2（强制 512 位，LL=10）
#         与 NM（该形式不接受任何装饰符，EVEX.aaa 等字段须为保留值）；
#   映射  0F/0F38/0F3A 之外还有 M4（APX PUSH2/POP2，ADR-0170）与
#         M5/M6（SDM 的 MAP5/MAP6，AVX10 FP16 等；P0 低三位见 ADR-0133）；
#   TN    内存操作数的 disp8 压缩元组：实际位移 = disp8 × N
#         （T1/T2/T4/T8/T16/T32/T64，缺省表示不压缩，恒用 disp32）。
#   TFV   全向量元组：N 随形式的向量宽度（128/256/512 -> 16/32/64），
#         用于 vzx 等宽度共享行；固定宽度行请使用字面 TN。
#   宽度固定的窄化/压缩形式（QV/HV/OV/T1S）按行使用字面 TN 精确
#   表达，无需引入随 L 变化的元组词。
ENC_EVEX_RE = re.compile(
    r"^EVEX\.((?:[A-Za-z0-9]+\.)*)(NP|66|F3|F2)\.(0F38|0F3A|0F|M4|M5|M6):"
    r"([0-9A-Fa-f]{2})(/r|/[0-7]|/s)(\+ib2?|\+ibu|\+ibs|\+iz|\+n1)?"
    r"(?:\.(T1|T2|T4|T8|T16|T32|T64|TFV))?$"
)

# 传统（非 VEX）前缀形式：SSE.[A16|A32|A64.][W.]<强制前缀>.<映射>:<操作码>
# <ModRM>[+ib|+ib2]，可选 W 标志表示 REX.W；A 标志给出指令级地址尺寸
# （ADR-0126：操作数即地址的 umonitor/movdir64b/enqcmd(s)）；强制前缀可写
# 两个（如 F3+66），按书写顺序发出。
ENC_LEGACY_RE = re.compile(
    r"^SSE\.((?:(?:A16|A32|A64|W|N64|ASMONLY|O16|O32)\.)*)((?:NP|66|F3|F2)(?:\+(?:66|F3|F2))?)\."
    r"(0F38|0F3A|0F):([0-9A-Fa-f]{2})(/r|/[0-7]|/s)(\+ib2?)?$"
)

# 固定字节形式：FIXED.[<模式前缀>.…]<十六进制字节串>[.rep|.repc]，无操作数、
# 无 ModRM，按序发射；.rep 表示仅允许 rep，.repc 表示允许 repe/repne
# （cmps/scas）。
#   o16  该形式是 16 位操作数指令：默认操作数为 32/64 时先发 0x66，
#        默认 16 位时不发（CBW/INSW 等，见 insns.dat 头部说明）。注意
#        PUSHF 不属于这一族：它压的是**模式默认宽度**的标志（ADR-0021）。
#   o32  该形式是 32 位操作数指令：默认操作数为 16 时先发 0x66（CWDE 等）。
#   m64  该形式只在 64 位模式下可编码（CDQE/CQO/SWAPGS 等 64 位专属）。
#   n64  该形式只在非 64 位模式可编码（PUSHA/POPA/PUSHAD 等，ADR-0021）。
#   R2OK 该形式支持 APX REX2 前缀替换（ADR-0186）：固定字节必须以操作码
#        开头（不能是 0x66/F2/F3 或 REX 0x40-0x4F），汇编器据此发
#        `D5 <payload>` 并跳过固定字节里的 0x0F（M0=1 的 0F 映射）。
#   O64OK 该形式接受 `o64` 前缀的 REX.W 注入（ADR-0249）：汇编器在固定
#         字节前发 0x48，反汇编端对残余 REX.W（0x48）回显 `o64 `。默认
#         关闭——只有标了 O64OK 的行（v1 仅 sysret）才响应，避免 `48 90`
#         被影子匹配成 `o64 nop`。
# 前缀**可组合**（`FIXED.o32.n64.60` = 32 位操作数且 64 位模式拒绝）：
# 各前缀彼此正交，o16/o32 管 0x66、m64/n64 管模式、R2OK 管 REX2 前缀替换、
# O64OK 管 `o64` 的 REX.W 注入，判定仍在原有两处（另加 R2OK 的操首字节
# 校验）。
ENC_FIXED_RE = re.compile(
    r"^FIXED\.((?:(?:o16|o32|m64|n64|R2OK|O64OK|ASMONLY)\.)*)((?:[0-9A-Fa-f]{2}){1,4})"
    r"(?:\.(rep|repc))?$"
)

# x87 形式：X87.[WAIT.]<转义字节>:<基字节>(/m|+st)。
#   /m  内存形式：ModRM.reg=<基字节>（组号 0..7），rm=内存操作数；
#   +st 栈寄存器形式：ModRM=<基字节>+st(i).code（基字节低 3 位为 0）。
# WAIT 表示先发射 0x9B（如 fstsw）。
ENC_X87_RE = re.compile(
    r"^X87\.((?:WAIT\.)?)([Dd][89A-Fa-f]):([0-9A-Fa-f]{1,2})(/m|\+st)$"
)

# 3DNow! 形式：3DNOW.<后缀字节>/r。
#   0F 0F /r 之后的 imm8 是**指令身份字节**（AMD 叫 opcode suffix），不是
#   立即数操作数：它决定这条指令是 pfadd 还是 pfmul，用户不可见。故单列
#   一个编码种类（kind=10）与一个 InsnForm.suffix 字段，不复用 `+ib`。
#   只允许 /r：3DNow! 没有存储形式、没有 /N 组号、没有可组合前缀。
ENC_3DNOW_RE = re.compile(r"^3DNOW\.([0-9A-Fa-f]{2})/r$")

# APX REX2 形式（ADR-0171）：`D5 <payload> <base|reg3>`，payload 的 W 位
# 恒 1、R 位取寄存器 bit3；基操作码由模板给出（50=pushp、58=popp），
# 低 3 位在发射期填寄存器号。kind=12，不复用 FIXED（后者只能发固定字节）。
ENC_REX2_RE = re.compile(r"^REX2\.([0-9A-Fa-f]{2})/r$")

# APX REX2 立即数形式（ADR-0201）：`D5 00 <opc> <imm64>`，payload 恒 0
# （无寄存器、W=0），只用于 `jmpabs`。kind=13，不复用 kind 12（后者必须
# 有 r64 操作数）。
ENC_REX2_IMM_RE = re.compile(r"^REX2\.([0-9A-Fa-f]{2})\+io$")

# 通用寄存器形式：GPR.[D64.|D16.][N66.][B16.|B64.]<映射>:<操作码>
#                    (/r|/N|/n|/o|/s|/f)[+立即数]。
#   /r  ModRM.reg = 第一操作数，rm = 最后一个非立即数操作数；
#   /s  存储形式：ModRM.reg = 最后一个非立即数操作数，rm = 第一操作数；
#   /N  ModRM.reg = 固定组号 N（0..7）；
#   /o  寄存器编码进操作码低 3 位（B0/B8/50/58/C8+rd），无 ModRM；
#   /f  操作码完全固定、无 ModRM（04/05/0C/0D/…/A8/A9 的累加器形式），
#      操作数只参与匹配：首操作数必须是固定寄存器（al/ax），末尾可带
#      一个立即数；
#   /n  无 ModRM、无寄存器，可带一个立即数。
# D64 表示默认操作数宽度为 64（不发射 REX.W），push/pop 等使用；
# D16 表示默认操作数宽度为 16（bits 16 下不发射 0x66），`jmp far [mem]`
# 这类「操作数宽度不由操作数给出」的 16 位形式使用；
# N66 表示宽度为 2 时也不发射 0x66（描述符指令使用）；
# B16/B32/B64 为模式限定：B16 只在 bits 16 可选、B32 只在 bits 32 可选、
# B64 只在 64 位模式可选；三者互斥。**不要用它们表达「宽度随模式」**：
# 同签名同立即数码的多行会被判歧义（ADR-0024 §8），宽随模式的立即数
# 用 `iz`（ADR-0025 D3，`push imm` 即如此）；B32 目前无数据行使用，
# 保留给只存在于 bits 32 的形式；
# N64 是 B64 的镜像：非 64 位模式才可编码（push/jmp 的 r32 形式，
# 它们在 64 位模式没有对应编码，ADR-0020 D3）。
# R2OK 表示该传统 GPR 形式支持 APX REX2 前缀替换（ADR-0177 D2）；
# 只有标了它的行能被 `{rex2}` 或 EGPR 操作数命中。
# O2 表示该形式只在全择优档（-O2+）参与选择（ADR-0213）：-O0/-O1 下
# insn_imm_selectable 直接挡掉，使 `mov r64, imm` 回落到 movabs。
ENC_GPR_RE = re.compile(
    r"^GPR\.((?:D64\.|D16\.|N66\.|B16\.|B32\.|B64\.|N64\.|R2OK\.|O2\.|STK\.)*)"
    r"(NONE|0F38|0F3A|0F):([0-9A-Fa-f]{2})"
    r"(/r|/[0-7]|/n|/o|/s|/f)(\+(ib|ibu|ibs|iw|id|idz|is|iz|io|n1))?$"
)

# GPR 立即数后缀 -> 编码：长度与值域在 lang_asm.c 的 emit_gpr_form 中处理。
# ibs（值 3）为符号扩展 imm8 短形式：值域是「imm8 符号扩展到操作数
# 宽度能还原」（`0xFFFF`、`0xFF80` 这类按补码写的立即数也算，ADR-0025
# D2），且要求常量；含符号引用时由 lang_asm.c 跳过（见
# insn_imm_selectable）。
# n1（值 9）为隐式 1：末尾操作数必须是常量 1，且**不发射立即数字节**
# （D0/D1 形式的移位与循环移位）。宽度随模式，0x66 由 want_size_prefix
# 发；`C0`/`C1` 的 imm8 形式排在它后面，非 1 的计数落回那里。
# 值越小=值域越窄（同签名形式的排序契约与 A2 校验依赖此顺序）。
IMM_CODES = {"ib": 1, "ibu": 2, "ibs": 3, "iw": 4, "id": 5, "is": 6,
             "iz": 7, "io": 8, "n1": 9, "idz": 10}

# 同签名形式的排序契约用独立秩表比较，秩小的在前：
#   n1(0) < ib(1) < ibu(2) < ibs(3) < iw(4) < id(5) < idz(6) < is(7)
#   < iz(8) < io(9)
# idz 与 id 的字段同宽（4 字节），排在 id 之后、iz 之前只为表达优先级：
# 「零扩展的 32 位」比「符号扩展的 32 位」更短，要先被尝试（ADR-0032 D1）。
# 不重排 IMM_CODES 的既有数值——InsnForm.imm 会被 emit 侧按字面量分支，
# 改数值等于让生成头文件全表位移。
IMM_RANK = {
    IMM_CODES["n1"]: 0,
    IMM_CODES["ib"]: 1,
    IMM_CODES["ibu"]: 2,
    IMM_CODES["ibs"]: 3,
    IMM_CODES["iw"]: 4,
    IMM_CODES["id"]: 5,
    IMM_CODES["idz"]: 6,
    IMM_CODES["is"]: 7,
    IMM_CODES["iz"]: 8,
    IMM_CODES["io"]: 9,
}

# 直接分支形式：BR.<jmp|jcc|call>:<近操作码>[:<短操作码>]。
# jmp 的短/近操作码为 EB/E9，jcc 为 70+cc/80+cc，call 仅有 E8。
# sjmp 为「只有 rel8 形式」的分支（jcxz/loop/loope/loopne），不参与
# 近分支松弛：布局始终按 2 字节计算，位移超出 rel8 时报错。
# A16/A32/A64 是**指令级地址尺寸**限定（ADR-0024 D5）：E3 数的是哪个计数
#   寄存器由地址尺寸决定，与模式默认值不一致时发射 0x67。
#   `jcxz` = A16、`jecxz` = A32、`jrcxz` = A64；`loop` 一族不带限定
#   （数默认尺寸的寄存器），故仍然无前缀。只允许与 sjmp 组合。
ENC_BR_RE = re.compile(
    r"^BR\.(?:(A16|A32|A64)\.)?(jmp|jcc|call|sjmp):"
    r"([0-9A-Fa-f]{2})(?::([0-9A-Fa-f]{2}))?$"
)

# 远指针立即跳转形式：FAR.<操作码>，恰一个 ptrfar 操作数，按
#   <操作码> + off + seg16 发射（jmp=EA、call=9A）；off 的宽度随模式
#   （bits 16 两字节、bits 32 四字节，ADR-0024 §8.2）。
# 不复用 BR 的原因：BR 的位移是 rel16（相对当前 IP），远指针是绝对的
# 段:偏移二元组，两者值域与语义都不同。
ENC_FAR_RE = re.compile(r"^FAR\.([0-9A-Fa-f]{2})$")

# 绝对地址内存形式（moffs）：MOFFS[.n64].<操作码>，恰一个
#   moffs8/moffs16/moffs32 操作数，按 <操作码> + 偏移（小端）发射，
#   没有 ModRM。
# n64 为模式限定（与 FIXED/GPR 的 n64 同义）：A0–A3 在长模式的偏移是
#   8 字节绝对地址，与 16/32 位的「偏移」不是一回事，且 NASM 在长模式
#   也不走 A0–A3，故 bits 64 一律不匹配、回落 ModRM（ADR-0024 §8.1）。
# 偏移宽度由模式决定，不由数据行表达：bits 16 两字节、bits 32 四字节。
# 0x66 不在这里表达——统一走 want_size_prefix()（ADR-0020 D1）。
ENC_MOFFS_RE = re.compile(r"^MOFFS\.(?:(n64)\.)?([0-9A-Fa-f]{2})$")

# 双立即数形式：ENTER.<操作码>，恰两个立即数操作数（`imm,imm8`），按
#   <操作码> + 第一操作数（16 位小端）+ 第二操作数（8 位）发射，共 3 字节。
# 只有 `enter` 用这个形状（C8 iw ib，ADR-0019）：两个立即数无法用
#   `InsnForm.imm` 的单个码表达，FIXED 又不接受立即数操作数。
# 宽度由 kind 隐含而不是签名——签名写成 `imm,imm8` 只是为了让校验与
#   诊断可读，真正的宽度在 emit_enter_form 里定（改前先读 ADR-0019 D2）。
ENC_ENTER_RE = re.compile(r"^ENTER\.([0-9A-Fa-f]{2})$")

# NM（EVEX 专用）：该形式不接受掩码与广播（VPMOVM2*/VPMOV*2M/VCOMIS*
# 的 EVEX.aaa 等字段必须为保留值）。舍入/SAE 不归 NM 管，仍由 ER/SAE
# 单独声明——VCOMISS 是「无掩码但可 {sae}」的组合。
# NFOK（EVEX 专用）：该形式允许 `{nf}`（APX 的 No Flags），即
# `EVEX.aaa` 的 bit2 可以置 1；低两位仍是掩码位、必须为 0（ADR-0174）。
# EVEX.b 不再由数据行声明——它是 APX 的 ND（New Data Destination），
# 由 role == NDD 推导（ADR-0174 D2 更正 ADR-0170 的 B1 恒 1 口径）。
# NOOPT（EVEX 专用）：本形式**不参与** NASM 的可省略操作数规则（ADR-0074
# D3）。APX 的三操作数 ND 形式按操作数个数选中，若不排除，`add rax, rbx`
# 会被补成 `add rax, rax, rbx` 并静默发出 APX 字节（ADR-0175 D5）。
# ILEAD（VEX MAP7 +id 专用）：立即数写在第一操作数（`uwrmsr imm32,r64`），
# 其余形式一律假定立即数尾随；生成器、编码器与反汇编按此定位（ADR-0205）。
# ASMONLY：别名行只参与汇编匹配，不进反汇编索引；用于 APX ND 别名，
# 使同字节仍反汇编成规范的 `push2`/`pop2`（ADR-0204）。
FLAGS = {"NDS", "NDD", "NDS3", "NDD3", "NDM", "W", "L0", "L1", "L2", "LIG",
         "NM", "B64", "N64", "NFOK", "SEL", "NOOPT", "SCC", "ILEAD",
         "ASMONLY"}
# 广播数量标记 BC<N>：把 {1toN} 的 N 作为匹配条件（见 EVEX 分支）。
BCST_FLAGS = {"BC2": 2, "BC4": 4, "BC8": 8, "BC16": 16, "BC32": 32}

# EVEX 专属的舍入装饰符权限：ER = 接受 {rn,rd,ru,rz}-sae，
# SAE = 接受裸 {sae}。两者都不标的形式拒绝一切舍入装饰符。
EVEX_ROUND = {"ER", "SAE"}


def ib_count(token: str | None) -> int:
    """立即数后缀 -> 末尾 imm8 个数：`+ib` 为 1，`+ib2` 为 2（SSE4a 的
    EXTRQ/INSERTQ 连续两个 imm8）。0 表示无。"""
    if token is None:
        return 0
    return 2 if token == "+ib2" else 1


def legacy_pp(text: str, line: int) -> int:
    """把 SSE 强制前缀文本转为编码值：低 2 位为第一个前缀，
    第 2..3 位为第二个前缀（0 表示无），前缀按书写顺序发出。"""
    parts = text.split("+")
    if len(parts) > 2:
        fail(line, "at most two mandatory prefixes are supported")
    codes = [PP[p] for p in parts]
    if len(codes) == 1:
        return codes[0]
    if codes[0] == 0 or codes[1] == 0:
        fail(line, "NP cannot be combined with another prefix")
    if codes[0] == codes[1]:
        fail(line, "duplicate mandatory prefix in '%s'" % text)
    return codes[0] | (codes[1] << 2)


def fail(line: int, msg: str) -> None:
    where = "%s:%d" % (DAT_PATH.name, line) if line else DAT_PATH.name
    sys.stderr.write("gen_insn_tables.py: %s: %s\n" % (where, msg))
    sys.exit(1)


def acc_fail(line: int, msg: str) -> None:
    where = "%s:%d" % (ACC_PATH.name, line) if line else ACC_PATH.name
    sys.stderr.write("gen_insn_tables.py: %s: %s\n" % (where, msg))
    sys.exit(1)


# 访问类字母 -> 3 位编码（与 lang_asm.c 的 RefAccess 一致：0 不适用、
# 1 读、2 写、3 读改写、4 取地址）。顺序变了要同步改 C 侧枚举。
ACC_CODE = {"-": 0, "r": 1, "w": 2, "x": 3, "a": 4}


def mem_capable(word: str) -> bool:
    """该类型词能否是内存操作数。gpr/向量族（K_GPATH）的「仅寄存器」
    由标志位表达，其余由 mem_w 表达（0 = 不允许内存）。"""
    _ident, _comment, kind, flags, _w, _code, mem_w = TYPE_WORDS[word][:7]
    if kind == 1:  # K_GPATH：gpr 族，寄存器与内存共用同一条目
        return not (flags & 2)
    return mem_w != 0


def load_xref_access(per_mn: dict[str, set[int]]) -> dict[tuple[str, int], list[int]]:
    """解析 tools/xref_access.dat（ADR-0065 D3）并做结构校验。

    per_mn：助记符 -> 该助记符在 insns.dat 里出现过的操作数个数集合；
    多于一种时键必须写成 `助记符:个数`。"""
    if not ACC_PATH.exists():
        acc_fail(0, "missing access table (%s)" % ACC_PATH.name)
    table: dict[tuple[str, int], list[int]] = {}
    seen_line: dict[tuple[str, int], int] = {}
    for no, raw in enumerate(ACC_PATH.read_text(encoding="utf-8").splitlines(),
                             1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) < 2:
            acc_fail(no, "expected `<mnemonic>[:<nops>] <letters...>`")
        key_text = parts[0]
        nops: int | None = None
        if ":" in key_text:
            mn, _, num = key_text.partition(":")
            if not num.isdigit():
                acc_fail(no, "operand count must be decimal in '%s'" % key_text)
            nops = int(num)
        else:
            mn = key_text
        mn = mn.lower()
        if mn not in per_mn:
            acc_fail(no, "unknown mnemonic '%s'" % mn)
        if nops is None:
            if len(per_mn[mn]) > 1:
                acc_fail(no, "'%s' has %d operand counts; write '%s:<n>'"
                         % (mn, len(per_mn[mn]), mn))
            nops = next(iter(per_mn[mn]))
        elif nops not in per_mn[mn]:
            acc_fail(no, "'%s' never has %d operands" % (mn, nops))
        letters: list[int] = []
        for tok in parts[1:]:
            for ch in tok:
                if ch not in ACC_CODE:
                    acc_fail(no, "unknown access letter '%s'" % ch)
                letters.append(ACC_CODE[ch])
        if len(letters) != nops:
            acc_fail(no, "'%s' has %d operands but %d letters"
                     % (key_text, nops, len(letters)))
        key = (mn, nops)
        if key in seen_line:
            acc_fail(no, "duplicate entry for '%s' (first at line %d)"
                     % (key_text, seen_line[key]))
        seen_line[key] = no
        table[key] = letters
    return table


def pack_xref_acc(forms: list[Form]) -> list[int]:
    """把访问表摊到每个形式上（ADR-0065 D4）：4 个操作数 × 3 位。"""
    per_mn: dict[str, set[int]] = {}
    for f in forms:
        per_mn.setdefault(f.mn.lower(), set()).add(len(f.ops))
    table = load_xref_access(per_mn)

    accs: list[int] = []
    for f in forms:
        letters = table.get((f.mn.lower(), len(f.ops)))
        if letters is None:
            for i, o in enumerate(f.ops):
                if mem_capable(o):
                    acc_fail(0, "%s:%d: form '%s' has a memory operand at "
                             "position %d but no access entry"
                             % (DAT_PATH.name, f.line, f.mn, i + 1))
            accs.append(0)
            continue
        for i, o in enumerate(f.ops):
            if mem_capable(o) and letters[i] == 0:
                acc_fail(0, "%s:%d: form '%s' operand %d can be memory but its "
                         "access letter is '-'"
                         % (DAT_PATH.name, f.line, f.mn, i + 1))
        packed = 0
        for i, c in enumerate(letters):
            packed |= c << (3 * i)
        accs.append(packed)
    return accs


def feat_expr(keys: tuple[str, ...] | None) -> str:
    """把 feat 键集合转为 CpuFeat 初始化器（显式两个字；AND 语义：
    cpu 掩码必须同时含这些位）。"""
    if not keys:
        return feat_init(0)
    return feat_init(feat_mask(keys))


class Form:
    def __init__(self, mn: str, ops: list[str], role: int, pp: int,
                 map_: int, opc: int, ext: int, ib: int, w: int, l: int,
                 store: bool, kind: int, fix: bytes,
                 feat: tuple[str, ...] | None,
                 line: int, esc: int = 0, x87mode: int = 0,
                 wait: bool = False, d64: int = 0, no66: int = 0,
                 stk: int = 0,
                 imm: int = 0, modrm: int = 1, br: int = 0, opc2: int = 0,
                 strkind: int = 0, tuple: int = 0, nomask: int = 0,
                 lig: int = 0, bcst: int = 0, er: int = 0,
                 sae: int = 0, op16: int = 0, op32: int = 0,
                 only64: int = 0, b16: int = 0, b64: int = 0,
                 b32: int = 0, d16: int = 0, n64: int = 0,
                 ia: int = 0, suffix: int = 0, is4: int = 0,
                 ibw: int = 1, r0: int = 0, evexb: int = 0,
                 nfok: int = 0, sel: int = 0, noopt: int = 0,
                 r2ok: int = 0, o64ok: int = 0, scc: int = 0,
                 imm_lead: int = 0,
                 no_disasm: int = 0, opt2: int = 0) -> None:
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
        self.kind = kind
        self.fix = fix
        self.feat = feat
        self.line = line
        self.esc = esc
        self.x87mode = x87mode
        self.wait = wait
        self.d64 = d64
        self.no66 = no66
        self.stk = stk
        self.imm = imm
        self.modrm = modrm
        self.br = br
        self.ia = ia
        self.opc2 = opc2
        self.tuple = tuple
        self.nomask = nomask
        self.lig = lig
        self.bcst = bcst
        self.er = er
        self.sae = sae
        self.evexb = evexb
        self.nfok = nfok
        self.sel = sel
        self.noopt = noopt
        self.scc = scc
        self.r2ok = r2ok
        self.o64ok = o64ok
        self.opt2 = opt2
        self.op16 = op16
        self.op32 = op32
        self.only64 = only64
        self.n64 = n64
        self.b16 = b16
        self.b32 = b32
        self.b64 = b64
        self.d16 = d16
        self.suffix = suffix
        self.is4 = is4
        self.ibw = ibw
        self.r0 = r0
        self.imm_lead = imm_lead
        self.no_disasm = no_disasm


# ---------------------------------------------------------------------------
# 反汇编的 strict 判据（TC-070 / ADR-0054 D8）
# ---------------------------------------------------------------------------
#
# 汇编器给同一条语句挑最短的立即数形式（ADR-0025 的择优）。于是像
# `add rax, 5` 的 `48 05 05 00 00 00`（`05 id`）反汇编成 `add rax, 0x5`
# 之后，重编会落到 `83 C0 05`（`ibs`），往返断裂。
#
# 修法是让反汇编对这类「可能是长形式」的立即数写出 `strict dword`——
# 汇编器侧的 `strict` 语义正是「只匹配这个宽度的立即数形式」，实测三条
# （`add` / `push` / `imul`）都能还原长形式。
#
# 但不能无条件写：`mov eax, 5` 的 `B8 05 00 00 00` 没有可接住它的 imm8
# 形式（`C6 /0 ib` 的 r/m 是 `gprm8`），加 strict 只是噪音。判据是「同
# 助记符下存在 `ibs` 形式，且它的非立即数操作数能接受同一个寄存器」——
# 这就是本标志在生成期算的东西（值域另由反汇编在运行期判 int8）。

IMM_WIDE = {IMM_CODES["iw"], IMM_CODES["id"], IMM_CODES["is"],
            IMM_CODES["iz"], IMM_CODES["idz"]}


def _reg_widths(word):
    """类型词作为**寄存器**能出现的宽度集合（字节）。粗粒度近似，只服务
    imm_short 这一个判据，不参与匹配。"""
    _ident, _comment, _kind, flags, reg_w, _code, mem_w, *_ = TYPE_WORDS[word]
    if flags & F_MEM_ONLY:
        return {mem_w} if mem_w > 0 else {1, 2, 4, 8}
    if reg_w > 0:
        return {reg_w}
    # 共享宽度词：gprmW / gprW / vzx 一类，按 F_NO_BYTE 决定要不要 8 位。
    lo = 2 if (flags & F_NO_BYTE) else 1
    return {w for w in (1, 2, 4, 8) if w >= lo}


def _type_overlaps(short, long_):
    """短形式该位置的类型词能否接住长形式该位置的操作数。"""
    if short == long_:
        return True
    return bool(_reg_widths(short) & _reg_widths(long_))


def imm_short_flag(f, forms, peers):
    """该形式的长立即数是否可能被同族的 `ibs` 形式接走。"""
    if f.kind not in (4, 6) or f.imm not in IMM_WIDE:
        return 0
    n = len(f.ops)
    if n < 1:
        return 0
    for j in peers:
        g = forms[j]
        if g is f or g.kind != f.kind:
            continue
        if g.imm != IMM_CODES["ibs"] or len(g.ops) != n:
            continue
        if all(_type_overlaps(g.ops[i], f.ops[i]) for i in range(n - 1)):
            return 1
    return 0


# ---------------------------------------------------------------------------
# 组宏展开
# ---------------------------------------------------------------------------
#
# insns.dat 支持"组宏"减少重复数据（语义见 insns.dat 头部注释）：
#
#   $group <名称> {<助记符>:<值>, <助记符>:<值>, ...}
#   $<名称> <操作数表> <编码模板> <扩展>
#
# 模板行必须紧跟 $group 行之后（允许空行与注释行穿插）；展开顺序为
# 每个成员 × 全部模板（保证同一助记符的形式连续）。模板中的 {p}
# 替换为成员值：{p}、{p+8} 按两位十六进制格式化，{p:X} 按最少位
# 十六进制（用于 /N 组号）；多个运算可按序串联（{p*8+64}），支持
# //、+、-、*、% 四种单步算术。
# ---------------------------------------------------------------------------

GROUP_RE = re.compile(r"^\$group\s+([a-z0-9]+)\s+\{(.*)\}$")
TEMPLATE_RE = re.compile(r"^\$([a-z0-9]+)\s+(\S+)\s+(\S+)\s+(\S+)$")
GROUP_SUBST_RE = re.compile(r"\{p((?:(?://|[-+*%])\d+)*)(?::(X))?\}")


def group_subst(text: str, pval: int) -> str:
    def rep(m) -> str:
        ops, fmt = m.group(1), m.group(2)
        v = pval
        # 运算按书写顺序从左到右串联（`{p*8+64}` 即「组号 × 8 + 0x40」）。
        for op, n in re.findall(r"(//|[-+*%])(\d+)", ops):
            n = int(n)
            if op == "//":
                v = v // n
            elif op == "+":
                v = v + n
            elif op == "-":
                v = v - n
            elif op == "*":
                v = v * n
            else:
                v = v % n
        return ("%X" if fmt == "X" else "%02X") % v
    return GROUP_SUBST_RE.sub(rep, text)


def expand_groups(raw_lines: list[str]) -> list[tuple[int, str]]:
    """在四字段解析前展开 $group 定义与 $name 模板行。"""
    groups: dict[str, list[tuple[str, int, int]]] = {}
    out: list[tuple[int, str]] = []
    pending: tuple[str, list[tuple[int, str, str, str]]] | None = None

    def flush() -> None:
        nonlocal pending
        if pending is None:
            return
        name, tmpls = pending
        if not tmpls:
            fail(groups[name][0][2], "group '$%s' has no template lines"
                 % name)
        for mn, pval, _mline in groups[name]:
            for tline, tops, tenc, tfeat in tmpls:
                out.append((tline, "%s %s %s %s"
                            % (mn, group_subst(tops, pval),
                               group_subst(tenc, pval),
                               group_subst(tfeat, pval))))
        pending = None

    for lineno, raw in enumerate(raw_lines, 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            if not pending:  # 组块内的空行保留，块外原样通过
                out.append((lineno, raw))
            continue
        m = GROUP_RE.match(line)
        if m:
            flush()
            name = m.group(1)
            if name in groups:
                fail(lineno, "duplicate group '$%s'" % name)
            members = []
            for part in m.group(2).split(","):
                k, sep, v = part.strip().partition(":")
                if not sep or not k or not v:
                    fail(lineno, "group member must be mnemonic:value, "
                         "got '%s'" % part.strip())
                try:
                    pval = int(v.strip(), 16)
                except ValueError:
                    fail(lineno, "group value '%s' of member '%s' must be "
                         "hexadecimal" % (v.strip(), k))
                members.append((k, pval, lineno))
            groups[name] = members
            pending = (name, [])
            continue
        m = TEMPLATE_RE.match(line)
        if m:
            name = m.group(1)
            if name not in groups:
                fail(lineno, "unknown group '$%s'" % name)
            if pending is None or pending[0] != name:
                fail(lineno, "templates of group '$%s' must immediately "
                     "follow its $group line" % name)
            pending[1].append(
                (lineno, m.group(2), m.group(3), m.group(4)))
            continue
        if line.startswith("$"):
            fail(lineno, "unknown group directive '%s'" % line.split()[0])
        flush()
        out.append((lineno, raw))
    flush()
    return out


# ---------------------------------------------------------------------------
# 解析与校验
# ---------------------------------------------------------------------------

def parse() -> list[Form]:
    forms: list[Form] = []
    feat_keys = {k for k, _ in FEATURES}

    raw_lines = DAT_PATH.read_text(encoding="utf-8").splitlines()
    for lineno, raw in expand_groups(raw_lines):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split()
        if len(fields) != 4:
            fail(lineno, "expected 4 fields (mnemonic operands encoding "
                 "feature), got %d" % len(fields))
        mn, ops_text, enc, feat = fields

        # ADR-0141：NASM 的 `hint_nopNN` 助记符含 '_'；lang_lexer.c 的
        # 标识符规则本就接受下划线，生成物里助记符只作字符串，故放行。
        if mn != mn.lower() or not all(c.isalnum() or c == '_' for c in mn):
            fail(lineno, "mnemonic '%s' must be lowercase alphanumeric "
                 "or '_'" % mn)

        if ops_text == "void":
            ops: list[str] = []
        else:
            ops = ops_text.split(",")
        if len(ops) > 4:
            fail(lineno, "at most 4 operands are supported")
        for op in ops:
            if op not in OPERAND_TYPES:
                fail(lineno, "unknown operand type '%s'" % op)

        kind = 0
        fix = b""
        esc = 0
        x87mode = 0
        wait = False
        d64 = 0
        d16 = 0
        no66 = 0
        stk = 0
        op16 = 0
        op32 = 0
        only64 = 0
        n64 = 0
        b16 = 0
        b32 = 0
        b64 = 0
        r0 = 0
        tuple_n = 0
        nomask = 0
        lig = 0
        bcst = 0
        er = 0
        sae = 0
        evexb = 0
        nfok = 0
        sel = 0
        noopt = 0
        scc = 0
        r2ok = 0
        o64ok = 0
        opt2 = 0
        imm = 0
        suffix = 0
        is4 = 0
        ibw = 1
        imm_lead = 0
        no_disasm = 0
        modrm = 1
        br = 0
        opc2 = 0
        m = ENC_XOP_RE.match(enc)
        is_xop = m is not None
        if not m:
            m = ENC_RE.match(enc)
        if m:
            kind = 11 if is_xop else 0
            flag_text = m.group(1)
            flags = [s for s in flag_text.split(".") if s]
            for flag in flags:
                # IS4（VEX/XOP /is4：一个寄存器在 imm8[7:4]）由本分支特判；
                # EVEX 走下面的正则分支，不会误收。
                if flag not in FLAGS and flag != "IS4":
                    fail(lineno, "unknown encoding flag '%s'" % flag)
            if len(flags) != len(set(flags)):
                fail(lineno, "duplicate encoding flag in '%s'" % enc)
            if is_xop and "B64" in flags:
                fail(lineno, "B64 is only valid for VEX forms")
            if "ILEAD" in flags and (is_xop or m.group(3) != "M7" or
                                     m.group(6) != "+id"):
                fail(lineno, "ILEAD is only valid for VEX M7 +id forms")
            imm_lead = 1 if "ILEAD" in flags else 0
            role_flags = [x for x in ("NDS", "NDD", "NDS3", "NDD3", "NDM")
                          if x in flags]
            if len(role_flags) > 1:
                fail(lineno, "%s are mutually exclusive"
                     % " and ".join(role_flags))
            is4 = 1 if "IS4" in flags else 0
            if is4 and "NDS" not in flags and "NDD" not in flags:
                fail(lineno, "IS4 requires NDS or NDD")
            if is4 and any(x in flags for x in ("NDS3", "NDD3", "NDM")):
                fail(lineno, "IS4 cannot be combined with NDS3/NDD3/NDM")
            if "L0" in flags and "L1" in flags:
                fail(lineno, "L0 and L1 are mutually exclusive")
            if "L2" in flags:
                fail(lineno, "L2 is only valid for EVEX forms")
            if "LIG" in flags:
                fail(lineno, "LIG is only valid for EVEX forms")
            if set(flags) & set(BCST_FLAGS):
                fail(lineno, "BC<N> is only valid for EVEX forms")
            if "NM" in flags:
                fail(lineno, "NM is only valid for EVEX forms")
            if set(flags) & EVEX_ROUND:
                fail(lineno, "ER/SAE are only valid for EVEX forms")
            pp = PP[m.group(2)]
            map_ = MAP[m.group(3)]
            opc = int(m.group(4), 16)
            rm_token = m.group(5)
            store = rm_token == "/s"
            nomodrm = rm_token == "/n"
            ext = 0xFF if rm_token == "/r" else (
                0 if (store or nomodrm) else int(rm_token[1:]))
            ib = ib_count(m.group(6))
            ibw = 4 if m.group(6) == "+id" else 1
            w = 1 if "W" in flags else 0
            l = 1 if "L1" in flags else (0 if "L0" in flags else L_AUTO)
            # B64：仅长模式可编码（AMX 全部形式，ADR-0159）。
            b64 = 1 if "B64" in flags else 0
            # N64：非 64 位模式才可选（VMREAD/INVEPT 的 r32 行）。
            n64 = 1 if "N64" in flags else 0
            # NOOPT：本形式不参与 NASM 的可省略操作数规则（TC-288：
            # VMOVSS/VMOVSD 的两操作数内存形式）。原先只用于 EVEX。
            noopt = 1 if "NOOPT" in flags else 0
            # R0：ModRM 固定 mod=11、rm=0；reg 取 op0（无操作数时为 0）。
            # 只有 VEX 正则带该后缀组，XOP 恒为 0。
            r0 = 1 if (not is_xop and m.group(7) == "R0") else 0
        else:
            m = ENC_EVEX_RE.match(enc)
            if m:
                kind = 6
                flag_text = m.group(1)
                flags = [f for f in flag_text.split(".") if f]
                for flag in flags:
                    if (flag not in FLAGS and flag not in BCST_FLAGS and
                            flag not in EVEX_ROUND):
                        fail(lineno, "unknown encoding flag '%s'" % flag)
                if len(flags) != len(set(flags)):
                    fail(lineno, "duplicate encoding flag in '%s'" % enc)
                no_disasm = 1 if "ASMONLY" in flags else 0
                role_flags = [x for x in ("NDS", "NDD", "NDS3", "NDD3",
                                          "NDM") if x in flags]
                if len(role_flags) > 1:
                    fail(lineno, "%s are mutually exclusive"
                         % " and ".join(role_flags))
                if sum(1 for f in ("L0", "L1", "L2", "LIG") if f in flags) > 1:
                    fail(lineno, "L0/L1/L2/LIG are mutually exclusive")
                if len(set(flags) & set(BCST_FLAGS)) > 1:
                    fail(lineno, "at most one BC<N> per form")
                pp = PP[m.group(2)]
                map_ = MAP[m.group(3)]
                opc = int(m.group(4), 16)
                rm_token = m.group(5)
                store = rm_token == "/s"
                nomodrm = False
                ext = 0xFF if rm_token == "/r" else (
                    0 if store else int(rm_token[1:]))
                ib = ib_count(m.group(6))
                # APX 立即数（ADR-0176 D3）：+ibs/+iz 与 GPR 行同义，用
                # InsnForm.imm 承载「符号扩展 imm8 / 随操作数宽度的 imm」；
                # +ib/+ib2 保持 imm=0（SSE 的尾随 imm8 路径）。
                imm_tok = m.group(6)
                if imm_tok in ("+ibs", "+iz", "+ibu", "+n1"):
                    imm = IMM_CODES[imm_tok[1:]]
                    ib = 1
                w = 1 if "W" in flags else 0
                # LIG：LL 被硬件忽略的标量形式（EVEX.vaddss 等）。编码时
                # LL 恒为 0，且不受 AVX512VL 门控（标量形式只属 AVX512F）。
                lig = 1 if "LIG" in flags else 0
                for k in set(flags) & set(BCST_FLAGS):
                    bcst = BCST_FLAGS[k]
                l = 2 if "L2" in flags else (
                    1 if "L1" in flags else (
                        0 if ("L0" in flags or lig) else L_AUTO))
                tuple_n = 0xFF if m.group(7) == "TFV" else (
                    int(m.group(7)[1:]) if m.group(7) else 0)
                nomask = 1 if "NM" in flags else 0
                nfok = 1 if "NFOK" in flags else 0
                sel = 1 if "SEL" in flags else 0
                noopt = 1 if "NOOPT" in flags else 0
                scc = 1 if "SCC" in flags else 0
                if scc:
                    # SCC 是 APX map4 的专用 byte3 布局（ADR-0196）：
                    # byte3 = 0b000 d ssss，与 NF/ND/aaa/V4/LL 互斥。
                    if map_ != MAP["M4"]:
                        fail(lineno, "SCC is only valid for APX map4 forms")
                    if "NFOK" in flags:
                        fail(lineno, "SCC cannot be combined with NFOK")
                    if role_flags:
                        fail(lineno, "SCC cannot be combined with %s"
                             % " and ".join(role_flags))
                    if "L1" in flags or "L2" in flags:
                        fail(lineno, "SCC forms are L0/LIG only")
                    if pp not in (0, 1):
                        fail(lineno, "SCC forms allow only NP/66 prefixes")
                er = 1 if "ER" in flags else 0
                sae = 1 if "SAE" in flags else 0
            else:
                m = ENC_LEGACY_RE.match(enc)
                if m:
                    kind = 1
                    flags = [s for s in m.group(1).split(".") if s]
                    if len(flags) != len(set(flags)):
                        fail(lineno, "duplicate encoding flag in '%s'" % enc)
                    ia = 0
                    for flag in flags:
                        if flag in ("A16", "A32", "A64"):
                            if ia:
                                fail(lineno,
                                     "at most one address-size qualifier "
                                     "per form")
                            ia = int(flag[1:])
                        elif flag == "N64":
                            n64 = 1
                        elif flag == "O16":
                            op16 = 1
                        elif flag == "O32":
                            op32 = 1
                        elif flag in ("W", "ASMONLY"):
                            # ASMONLY（ADR-0206）只在此处放行，no_disasm
                            # 在下面由 flags 统一取值。
                            pass
                        else:
                            fail(lineno,
                                 "unknown SSE encoding flag '%s'" % flag)
                    pp = legacy_pp(m.group(2), lineno)
                    map_ = MAP[m.group(3)]
                    opc = int(m.group(4), 16)
                    rm_token = m.group(5)
                    store = rm_token == "/s"
                    nomodrm = False
                    ext = 0xFF if rm_token == "/r" else (
                        0 if store else int(rm_token[1:]))
                    ib = ib_count(m.group(6))
                    w = 1 if "W" in flags else 0
                    l = L_AUTO
                else:
                    m = ENC_FIXED_RE.match(enc)
                    if m:
                        kind = 2
                        fix = bytes.fromhex(m.group(2))
                        pfx = m.group(1).split(".")
                        op16 = 1 if "o16" in pfx else 0
                        op32 = 1 if "o32" in pfx else 0
                        only64 = 1 if "m64" in pfx else 0
                        n64 = 1 if "n64" in pfx else 0
                        o64ok = 1 if "O64OK" in pfx else 0
                        # R2OK（ADR-0186）：FIXED 形式支持 REX2 前缀替换。
                        # 固定字节必须以操作码开头——payload 的 M0 位与
                        # 「跳过 0x0F」都依赖 fix[0] 是操作码，前缀字节会
                        # 让两者错位；o16/o32 的 0x66 由汇编器另行发射，
                        # 不属于这里的错误。
                        r2ok = 1 if "R2OK" in pfx else 0
                        if r2ok:
                            if not fix:
                                fail(lineno, "FIXED.R2OK needs an opcode byte")
                            if fix[0] in (0x66, 0xF2, 0xF3) or \
                                    0x40 <= fix[0] <= 0x4F:
                                fail(lineno, "FIXED.R2OK forms must start with "
                                     "an opcode byte, not a prefix")
                        flags = ["ASMONLY"] if "ASMONLY" in pfx else []
                        pp = map_ = opc = 0
                        store = nomodrm = ib = False
                        ext = 0xFF
                        w = 0
                        l = L_AUTO
                    else:
                        m = ENC_X87_RE.match(enc)
                        if m:
                            kind = 3
                            wait = m.group(1) != ""
                            esc = int(m.group(2), 16)
                            opc = int(m.group(3), 16)
                            x87mode = 1 if m.group(4) == "+st" else 0
                            flags = []
                            pp = map_ = 0
                            store = nomodrm = ib = False
                            ext = 0xFF
                            w = 0
                            l = L_AUTO
                        else:
                            m = ENC_BR_RE.match(enc)
                            if m:
                                kind = 5
                                iaspec = m.group(1)
                                ia = int(iaspec[1:]) if iaspec else 0
                                brname = m.group(2)
                                opc = int(m.group(3), 16)
                                opc2 = int(m.group(4), 16) if m.group(4) else 0
                                if brname == "jmp":
                                    if opc != 0xE9 or opc2 != 0xEB:
                                        fail(lineno,
                                             "jmp branch spec must be "
                                             "BR.jmp:E9:EB")
                                    br = 1
                                    map_ = 0
                                elif brname == "sjmp":
                                    if opc2:
                                        fail(lineno,
                                             "sjmp branch spec must be "
                                             "BR.sjmp:<opcode>")
                                    br = 4
                                    map_ = 0
                                elif brname == "jcc":
                                    if not 0x80 <= opc <= 0x8F or \
                                            opc2 != opc - 0x10:
                                        fail(lineno,
                                             "jcc branch spec must be "
                                             "BR.jcc:8x:7x")
                                    br = 2
                                    map_ = 1
                                else:
                                    if opc != 0xE8 or opc2:
                                        fail(lineno,
                                             "call branch spec must be "
                                             "BR.call:E8")
                                    br = 3
                                    map_ = 0
                                if ia and brname != "sjmp":
                                    fail(lineno,
                                         "address-size qualifier (A16/A32/A64) "
                                         "is only allowed on BR.sjmp")
                                flags = []
                                pp = 0
                                store = nomodrm = ib = False
                                ext = 0xFF
                                w = 0
                                l = L_AUTO
                            else:
                                m = ENC_FAR_RE.match(enc)
                                if m:
                                    kind = 7
                                    opc = int(m.group(1), 16)
                                    flags = []
                                    pp = map_ = 0
                                    store = nomodrm = ib = False
                                    ext = 0xFF
                                    w = 0
                                    l = L_AUTO
                                else:
                                    m = ENC_MOFFS_RE.match(enc)
                                    if m:
                                        kind = 8
                                        n64 = 1 if m.group(1) else 0
                                        opc = int(m.group(2), 16)
                                        flags = []
                                        pp = map_ = 0
                                        store = nomodrm = ib = False
                                        ext = 0xFF
                                        w = 0
                                        l = L_AUTO
                                if not m:
                                    m = ENC_ENTER_RE.match(enc)
                                    if m:
                                        kind = 9
                                        opc = int(m.group(1), 16)
                                        flags = []
                                        pp = map_ = 0
                                        store = nomodrm = ib = False
                                        ext = 0xFF
                                        w = 0
                                        l = L_AUTO
                                if not m:
                                    m = ENC_3DNOW_RE.match(enc)
                                    if m:
                                        kind = 10
                                        suffix = int(m.group(1), 16)
                                        flags = []
                                        pp = 0
                                        map_ = 1
                                        opc = 0x0F
                                        store = nomodrm = ib = False
                                        ext = 0xFF
                                        w = 0
                                        l = L_AUTO
                                if not m:
                                    m = ENC_REX2_RE.match(enc)
                                    if m:
                                        kind = 12
                                        opc = int(m.group(1), 16)
                                        flags = []
                                        pp = map_ = 0
                                        store = nomodrm = ib = False
                                        ext = 0xFF
                                        w = 0
                                        l = L_AUTO
                                if not m:
                                    m = ENC_REX2_IMM_RE.match(enc)
                                    if m:
                                        kind = 13
                                        opc = int(m.group(1), 16)
                                        flags = []
                                        pp = map_ = 0
                                        store = nomodrm = ib = False
                                        ext = 0xFF
                                        w = 0
                                        l = L_AUTO
                                        imm = IMM_CODES["io"]
                                if not m:
                                    m = ENC_GPR_RE.match(enc)
                                    if not m:
                                        fail(lineno,
                                             "unsupported encoding spec '%s'" % enc)
                                    kind = 4
                                    gflags = [s for s in m.group(1).split(".") if s]
                                    for flag in gflags:
                                        if flag not in ("D64", "D16", "N66", "B16",
                                                        "B32", "B64", "N64",
                                                        "R2OK", "O2", "STK"):
                                            fail(lineno,
                                                 "unknown GPR flag '%s' in '%s'"
                                                 % (flag, enc))
                                    if len(gflags) != len(set(gflags)):
                                        fail(lineno,
                                             "duplicate GPR flag in '%s'" % enc)
                                    d64 = 1 if "D64" in gflags else 0
                                    d16 = 1 if "D16" in gflags else 0
                                    no66 = 1 if "N66" in gflags else 0
                                    # STK（ADR-0214）：立即数的宽度声明是
                                    # 操作数尺寸（push 的栈槽），不是字段宽度。
                                    stk = 1 if "STK" in gflags else 0
                                    b16 = 1 if "B16" in gflags else 0
                                    b32 = 1 if "B32" in gflags else 0
                                    b64 = 1 if "B64" in gflags else 0
                                    n64 = 1 if "N64" in gflags else 0
                                    # R2OK（ADR-0177 D2）：该传统 GPR 形式
                                    # 支持 APX REX2 前缀（`{rex2}`/EGPR）。
                                    r2ok = 1 if "R2OK" in gflags else 0
                                    # O2（ADR-0213）：只在全择优档参与选择。
                                    opt2 = 1 if "O2" in gflags else 0
                                    map_ = MAP[m.group(2)]
                                    if map_ not in (0, 1):
                                        fail(lineno,
                                             "GPR forms only support NONE or 0F maps")
                                    # R2OK 允许 map0 与 0F：M0=1 的 0F REX2
                                    # 反汇编已落地（ADR-0182 D2/D3）。
                                    opc = int(m.group(3), 16)
                                    rm_token = m.group(4)
                                    store = rm_token == "/s"
                                    nomodrm = rm_token == "/n"
                                    if rm_token == "/r":
                                        ext = 0xFF
                                        modrm = 1
                                    elif rm_token == "/o":
                                        ext = 0
                                        modrm = 4
                                    elif rm_token == "/f":
                                        ext = 0
                                        modrm = 5
                                    elif rm_token == "/n":
                                        ext = 0
                                        modrm = 0
                                    elif store:
                                        ext = 0
                                        modrm = 3
                                    else:
                                        ext = int(rm_token[1:])
                                        modrm = 2
                                    imm = IMM_CODES[m.group(6)] if m.group(6) else 0
                                    flags = []
                                    pp = 0
                                    ib = False
                                    w = 0
                                    l = L_AUTO
        # 模式限定（op16/op32/only64/n64/d16/b16/b32/b64）在循环头统一
        # 清零，各分支按需覆盖：FIXED 从 o16/o32/m64/n64 前缀取，
        # GPR 从 .N64/.B16/.B32/.B64/.D16/.D64 旗标取，MOFFS 从 n64 取。
        # ia（指令级地址尺寸）只属于 BR 与传统 SSE（操作数即地址），
        # 别的 kind 一律清零。
        if kind not in (0, 4, 8):
            d16 = b16 = b32 = b64 = 0
        if kind not in (1, 5):
            ia = 0

        role = ROLE["NDS3"] if "NDS3" in flags else (
            ROLE["NDS"] if "NDS" in flags else (
                ROLE["NDD"] if "NDD" in flags else (
                    ROLE["NDD3"] if "NDD3" in flags else (
                        ROLE["NDM"] if "NDM" in flags else 0))))

        # 角色约定：
        #   /r 时 ModRM.reg = 第一操作数；/s（存储形式）时 ModRM.reg =
        #   最后一个非 imm8 操作数、ModRM.rm = 第一操作数。
        #   NDS/NDD 时 vvvv 分别取第二/第一操作数，否则为保留值。
        #   其余形式 ModRM.rm = 最后一个非 imm8 操作数。
        #   /n 表示无 ModRM（零操作数形式）。
        #   FIXED 形式发射固定字节序列，只允许无操作数或单个 ax。
        #   X87 /m 形式只有一个内存操作数，基字节为组号 0..7；
        #   X87 +st 形式以 st 操作数取下标，其余操作数必须是 st0。
        if kind == 7:
            if ops != ["ptrfar"]:
                fail(lineno, "FAR forms need exactly one 'ptrfar' operand")
        elif kind == 8:
            moffs_ops = [o for o in ops
                         if o in ("moffs8", "moffs16", "moffs32")]
            if len(ops) != 2 or len(moffs_ops) != 1:
                fail(lineno, "MOFFS forms need exactly one 'moffs8'/"
                     "'moffs16'/'moffs32' operand and one register operand")
            for op in ops:
                if op not in ("moffs8", "moffs16", "moffs32") \
                        and op not in REG_TYPES and op not in FIX_REG_TYPES:
                    fail(lineno, "MOFFS forms only pair a 'moffs*' operand "
                         "with a register")
        elif kind == 9:
            if ops != ["imm", "imm8"]:
                fail(lineno, "ENTER forms need exactly two immediate "
                     "operands written as 'imm,imm8'")
        elif kind == 2:
            # ADR-0206：FIXED 所有操作数只参与匹配、不参与编码，故允许
            # 任意个固定寄存器（`mwait eax,ecx`），但禁止非常规类型词。
            if any(op not in FIX_REG_TYPES for op in ops):
                fail(lineno, "FIXED forms accept only fixed-register "
                     "operands or 'void'")
        elif kind == 3:
            if not ops:
                fail(lineno, "X87 forms need at least one operand")
            if x87mode == 0:
                if len(ops) != 1 or ops[0] not in X87_MEM_TYPES:
                    fail(lineno, "X87 /m forms need exactly one memory operand "
                         "of type m/m16!/m32!/m64!/m80!")
                if opc > 7:
                    fail(lineno, "X87 /m group digit must be 0..7")
            else:
                if len(ops) > 2:
                    fail(lineno, "X87 +st forms take at most two operands")
                if ops.count("st") != 1:
                    fail(lineno, "X87 +st forms need exactly one 'st' operand")
                for op in ops:
                    if op not in ("st", "st0"):
                        fail(lineno, "X87 +st forms only accept st/st0 operands")
                if opc & 7:
                    fail(lineno, "X87 +st base byte must have zero low 3 bits")
        elif kind == 5:
            if ops != ["imm"]:
                fail(lineno, "branch forms need exactly one 'imm' operand")
        elif kind == 4:
            if ops.count("imm") > 1:
                fail(lineno, "at most one immediate operand is supported")
            if modrm == 0:
                if ops and ops != ["imm"]:
                    fail(lineno, "/n GPR forms accept no operands or a "
                         "single 'imm'")
                if bool(ops) != bool(imm):
                    fail(lineno, "/n GPR forms need an immediate suffix "
                         "exactly when they declare 'imm'")
            elif modrm == 4:
                # /o：寄存器号进操作码低 3 位。操作数可以全是寄存器
                # （`xchg ax, gpr16` 的 ax 是固定寄存器、不参与编码），
                # 但必须恰有一个 gpr 族操作数提供寄存器号。
                nreg = len(ops) - (1 if imm else 0)
                if nreg < 1 or nreg > 2:
                    fail(lineno, "/o GPR forms accept one or two register "
                         "operands")
                for op in ops[:nreg]:
                    if op not in REG_TYPES and op not in FIX_REG_TYPES:
                        fail(lineno, "/o GPR forms require register operands")
                if sum(1 for op in ops[:nreg] if op in GPR_O_TYPES) != 1:
                    fail(lineno, "/o GPR forms need exactly one gpr-family "
                         "operand to encode")
                if bool(imm) != (nreg != len(ops)):
                    fail(lineno, "/o GPR forms need an immediate suffix "
                         "exactly when they declare 'imm'")
            elif modrm == 5:
                # /f：操作码完全固定、无 ModRM（累加器立即数 A8/A9、04/05…）。
                # 操作数只参与匹配：首操作数是固定寄存器（al/ax），末尾可带
                # 一个立即数。
                if not ops or (ops[0] not in REG_TYPES and
                               ops[0] not in FIX_REG_TYPES):
                    fail(lineno, "/f GPR forms require a register first "
                         "operand")
                if len(ops) > 2 or (len(ops) == 2 and ops[1] != "imm"):
                    fail(lineno, "/f GPR forms accept one register and an "
                         "optional immediate")
                if (len(ops) == 2) != bool(imm):
                    fail(lineno, "/f GPR forms need an immediate suffix "
                         "exactly when they declare 'imm'")
            else:
                if not ops:
                    fail(lineno, "each form needs at least one operand")
                if imm and ops[-1] != "imm":
                    fail(lineno, "an immediate suffix requires the last "
                         "operand to be 'imm'")
                if not imm and ops[-1] == "imm":
                    fail(lineno, "'imm' requires an immediate suffix")
                last = len(ops) - 1
                while last >= 0 and ops[last] in TRAILING_NO_MODRM:
                    last -= 1
                if store:
                    if ops[0] not in MEM_TYPES:
                        fail(lineno, "store form (/s) requires the first "
                             "operand to be memory-capable")
                    if last < 0 or ops[last] not in REG_TYPES:
                        fail(lineno, "store form (/s) requires a register "
                             "source")
                elif modrm == 1:
                    if ops[0] not in REG_TYPES:
                        fail(lineno, "/r GPR forms require a register first "
                             "operand")
                    if last < 0 or ops[last] not in RM_TYPES:
                        fail(lineno, "no operand can serve as ModRM.rm")
                else:
                    if last < 0 or ops[last] not in RM_TYPES:
                        fail(lineno, "no operand can serve as ModRM.rm")
        elif kind == 10:
            # 3DNow! 恒为「mm 目的 + mm/m64 源」，没有别的形状。
            if len(ops) != 2 or ops[0] != "mm" or \
                    ops[1] not in ("mm", "mm/m64"):
                fail(lineno, "3DNOW forms must be written as 'mm,mm/m64'")
        elif kind == 12:
            # REX2：单 r64 操作数；批次二只做 R0–R15（ADR-0171 D1）。
            if len(ops) != 1 or ops[0] != "r64":
                fail(lineno, "REX2 forms need exactly one 'r64' operand")
        elif kind == 13:
            # REX2 立即数：单个 imm 操作数，固定 8 字节（ADR-0201）。
            if len(ops) != 1 or ops[0] != "imm":
                fail(lineno, "REX2 immediate forms need exactly one 'imm' "
                     "operand")
        elif nomodrm:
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
                fail(lineno, "each form needs at least one operand")
            reg_idx = (len(ops) - 1 - ib) if store else 0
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
            # NDS3：ModRM.rm 取第二操作数、vvvv 取第三操作数（BMI2 的
            # BZHI/SARX/SHLX/SHRX 形状）。因为 rm 不再是最后一个操作数，
            # 角色必须同时约束两个位置，不能只改 vvvv 来源。
            if role == 3:
                if len(ops) != 3 or store or ib:
                    fail(lineno, "NDS3 requires exactly three operands "
                         "without /s or +ib")
                if ops[1] not in RM_TYPES:
                    fail(lineno, "NDS3 requires the second operand to be "
                         "ModRM.rm-capable")
                if ops[2] not in REG_TYPES:
                    fail(lineno, "NDS3 requires the third operand to be a "
                         "register type (VEX.vvvv)")
            # NDD3 / NDM（APX 三操作数 ND，ADR-0175 D1/D7）：
            #   NDD3：vvvv=op0、ModRM.reg=op1、ModRM.rm=op2（`add r,r,r/m`）
            #   NDM ：vvvv=op0、ModRM.rm=op1、ModRM.reg=op2（`add r,m,r`）
            # 两者都要求 op0 进 vvvv 是寄存器，且目的恒为 op0，因此 /s
            # （目的在 rm）与立即数（末位不是 r/m）都不适用。
            if role in (ROLE["NDD3"], ROLE["NDM"]):
                if len(ops) != 3 or store or ib:
                    fail(lineno, "NDD3/NDM require exactly three operands "
                         "without /s or +ib")
                if role == ROLE["NDD3"]:
                    need_reg, need_rm = 1, 2
                else:
                    need_reg, need_rm = 2, 1
                if ops[need_reg] not in REG_TYPES:
                    fail(lineno, "ModRM.reg operand (operand %d) must be a "
                         "register type" % (need_reg + 1))
                if ops[need_rm] not in RM_TYPES:
                    fail(lineno, "ModRM.rm operand (operand %d) must be "
                         "memory- or register-capable" % (need_rm + 1))
                if ops[0] not in REG_TYPES:
                    fail(lineno, "the NDD3/NDM destination (VEX.vvvv) must "
                         "be a register type")
                if map_ != MAP["M4"]:
                    fail(lineno, "NDD3/NDM are APX-only (map M4)")

            # 可省略操作数（ADR-0074 D3）按「nops == n + 1 且 role != 0」
            # 触发，APX 的三操作数形式一旦存在，`add rax, rbx` 就会被补成
            # `add rax, rax, rbx` 并静默发出 APX 字节。这些行必须标 NOOPT
            # （ADR-0175 D5）；漏标即报错，不留静默失效面。
            if (kind == 6 and map_ == MAP["M4"] and role != 0 and
                    len(ops) >= 3 and "NOOPT" not in flags):
                fail(lineno, "APX three-operand forms require the NOOPT flag")
            # IS4：一个寄存器在 imm8[7:4]，rm 与 imm4 的位置由 W 决定。
            #   四操作数：W0 时 op2 进 rm、op3 进 imm4；W1 时相反。
            #   三操作数：W0 时 op1 进 rm、op2 进 imm4；W1 时相反。
            # vvvv 取第二操作数（NDS）或第一操作数（NDD），已在上方校验。
            if is4:
                if len(ops) not in (3, 4) or store or ib:
                    fail(lineno, "IS4 requires three or four operands "
                         "without /s or +ib")
                last_i = len(ops) - 1
                rm_i = last_i if w else last_i - 1
                imm_i = last_i - 1 if w else last_i
                if ops[rm_i] not in RM_TYPES:
                    fail(lineno, "IS4 requires the ModRM.rm operand to be "
                         "memory/register-capable")
                if ops[imm_i] not in REG_TYPES:
                    fail(lineno, "IS4 requires the imm8[7:4] operand to be "
                         "a register type")
            if ibw == 4:
                # +id：32 位立即数。XOP 的 TBM bextr 尾随 imm32；VEX MAP7
                # 的 MSR imm32 可前置（ILEAD，ADR-0205）。其余编码仍挡住。
                if not (is_xop or (kind == 0 and map_ == MAP["M7"])):
                    fail(lineno, "+id is only valid for XOP or VEX MAP7 forms")
                if imm_lead:
                    if len(ops) != 2 or ops[0] != "imm32" or \
                            ops[1] not in RM_TYPES:
                        fail(lineno, "ILEAD requires exactly 'imm32,r64'")
                elif ops[-ib:] != ["imm32"] * ib:
                    fail(lineno, "+id requires the last operand to be "
                         "'imm32'")
            elif ib and imm in (IMM_CODES["ibs"], IMM_CODES["iz"],
                                IMM_CODES["ibu"], IMM_CODES["n1"]):
                # APX 立即数（ADR-0176 D3、ADR-0179 D5）：+ibs/+iz 与
                # +ibu/+n1 只服务 EVEX map4 的 /N 形式，末位统一写 'imm'
                # （宽度与值域由后缀决定：ibu 为无符号 imm8、n1 为隐式 1）。
                if kind != 6:
                    fail(lineno, "+ibs/+iz are only valid for EVEX forms")
                if ext == 0xFF:
                    fail(lineno, "+ibs/+iz require a /N ModRM group")
                if ops[-ib:] != ["imm"] * ib:
                    fail(lineno, "+ibs/+iz require the last operand to be "
                         "'imm'")
            elif ib and ops[-ib:] != ["imm8"] * ib:
                fail(lineno, "+ib/+ib2 require the last %s operand(s) to be "
                     "'imm8'" % ib)
            if "imm32" in ops and ibw != 4:
                fail(lineno, "'imm32' requires the '+id' immediate suffix")
            rm_idx = 0 if store else (len(ops) - 1 if imm_lead
                                      else len(ops) - 1 - ib)
            # 末尾的 cl/固定寄存器与立即数一样不进 ModRM（ADR-0206；
            # 与 emit_gpr_form 及 disasm roles_of 同口径）。由此支持
            # `shl r64, cl` 与 `blendvpd xmm,xmm/m128,xmm0` 一类语法。
            while (not store and rm_idx >= 0 and
                   ops[rm_idx] in TRAILING_NO_MODRM):
                rm_idx -= 1
            if rm_idx < 0 or ops[rm_idx] not in RM_TYPES:
                fail(lineno, "no operand can serve as ModRM.rm")

        if feat == "-":
            feat_key = None
        else:
            # `a+b` 表示「两条扩展都必须具备」（位与语义）。顺序无关，
            # 重复键视为书写错误，避免同一需求出现两种写法。
            parts = feat.split("+")
            if len(set(parts)) != len(parts):
                fail(lineno, "duplicate feature key in '%s'" % feat)
            for part in parts:
                if part not in feat_keys:
                    fail(lineno, "unknown feature key '%s'" % part)
            feat_key = tuple(parts)

        forms.append(Form(mn, ops, role, pp, map_, opc, ext, ib, w, l,
                          store, kind, fix, feat_key, lineno, esc, x87mode,
                          wait, d64, no66, stk, imm, modrm, br, opc2, 0,
                          tuple_n, nomask, lig, bcst, er, sae, op16,
                          op32, only64, b16, b64, d16=d16, n64=n64,
                          b32=b32, ia=ia, suffix=suffix, is4=is4, ibw=ibw,
                          r0=r0,
                          # EVEX.b 是 APX 的 ND：只有 NDD（新数据
                          # 目的）形式才置 1（ADR-0174 D2 更正
                          # ADR-0170 的「B1 恒 1」口径）。
                          # EVEX.b == 1 只是 APX（map4）的 ND；AVX-512 的
                          # NDD 组形式（vprold 一类 imm8 计数移位）b 仍为 0。
                          evexb=1 if (kind == 6 and role in ROLE_APX_ND and
                                     map_ == MAP["M4"]) else 0,
                          nfok=nfok, sel=sel, noopt=noopt, r2ok=r2ok,
                          o64ok=o64ok,
                          scc=scc, imm_lead=imm_lead,
                          no_disasm=no_disasm, opt2=opt2))

    # 同一助记符的形式必须连续，否则按区间索引会漏掉后面的形式。
    seen: set[str] = set()
    prev = None
    for f in forms:
        if f.mn != prev:
            if f.mn in seen:
                fail(f.line, "forms of '%s' must be consecutive" % f.mn)
            seen.add(f.mn)
            prev = f.mn

    # 同一助记符下操作数签名相同的形式：匹配按声明顺序取首条完全匹配
    # 者（见 insns.dat 头部注释），值域窄的形式必须声明在前，否则窄形式
    # 永远匹配不上、宽形式被抢占；签名与立即数后缀都相同的两行互为
    # 歧义，直接拒绝。目前只有 GPR 立即数后缀（IMM_CODES）有值域宽窄。
    sig_line: dict[str, Form] = {}
    bcst_all: dict[str, int] = {}
    prev = None
    for f in forms:
        if f.mn != prev:
            sig_line = {}
            bcst_all = {}
            prev = f.mn
        # 广播数量是匹配条件，参与签名：`xmm,m64bcst` 的 L0/BC2 与 L1/BC4
        # 是两行不同形式，不构成歧义。
        sig = ",".join(f.ops)
        if f.bcst:
            sig += "|bc%d" % f.bcst
        if bcst_all.get(sig, 0) != f.bcst and sig in bcst_all:
            fail(f.line,
                 "form of '%s' with operand list '%s' mixes broadcast-"
                 "unconstrained and BC<N> rows; the unconstrained row "
                 "shadows the constrained one" % (f.mn, ",".join(f.ops)))
        bcst_all[sig] = f.bcst
        if sig in sig_line:
            earlier = sig_line[sig]
            if f.imm == earlier.imm:
                # 不同 kind 的形式允许同签名并存（如 VEX 与 EVEX 的
                # xmm/ymm 转换形式）：无装饰符时按声明顺序取前者，
                # 装饰符（{k}/{z}）只允许 EVEX 形式，后者可达。
                # EVEX 形式必须声明在非 EVEX 形式之后。
                if f.kind != earlier.kind:
                    if earlier.kind == 6:
                        fail(f.line,
                             "EVEX form of '%s' with operand list '%s' must "
                             "follow the non-EVEX form on line %d"
                             % (f.mn, sig, earlier.line))
                else:
                    fail(f.line,
                         "form of '%s' with operand list '%s' duplicates "
                         "line %d (ambiguous: identical signature and "
                         "immediate)"
                         % (f.mn, sig, earlier.line))
            if IMM_RANK.get(f.imm, f.imm) < IMM_RANK.get(earlier.imm,
                                                         earlier.imm):
                fail(f.line,
                     "form of '%s' with operand list '%s' has a narrower "
                     "immediate than line %d; declare narrower forms first "
                     "(first complete match wins)"
                     % (f.mn, sig, earlier.line))
        else:
            sig_line[sig] = f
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
 *
 * 数组定义与查找函数单一定义于 lang_insn_tables.c（ADR-0029），本头只暴露
 * 枚举、结构体定义与 extern 声明；表长度见 INSN_FORMS_COUNT /
 * INSN_DEFS_COUNT 宏（不再用 sizeof 取 extern 数组长度）。
 */
#ifndef TATUM_LANG_INSN_TABLES_H
#define TATUM_LANG_INSN_TABLES_H

#include "lang_cpu_tables.h"

typedef struct {
    unsigned char nops;
    unsigned char ops[4]; /* INSN_OP_* */
    unsigned char pp;     /* 0=NP、1=66、2=F3、3=F2 */
    unsigned char map;    /* 1=0F、2=0F38、3=0F3A、4=MAP4(APX)、
                           * 5=MAP5、6=MAP6、7=MAP7(MSR imm32)、
                           * 8/9/10=XOP 映射 */
    unsigned char opc;    /* map 后的操作码字节 */
    unsigned char role;   /* 0=vvvv 保留、1=NDS（vvvv=op1）、2=NDD（vvvv=op0）、
                           * 3=NDS3（vvvv=op2，rm=op1） */
    unsigned char ext;    /* ModRM.reg 组扩展；0xFF 表示 /r（reg=第一操作数） */
    unsigned char ib;     /* 末尾追加的立即数操作数个数（0/1/2） */
    unsigned char ibw;    /* 立即数的字节宽度：1=imm8（+ib/+ib2）、
                           * 4=+id（VEX MAP7 / XOP 的 imm32） */
    unsigned char w;      /* VEX.W / XOP.W */
    unsigned char l;      /* 0xFF=随操作数，0/1=强制 VEX.L / XOP.L */
    unsigned char store;  /* 非 0：存储形式（reg=最后操作数，rm=第一操作数） */
    unsigned char kind;   /* 0=VEX 前缀、1=传统 SSE 前缀（pp 为强制前缀）、
                           * 2=固定字节序列（无 ModRM）、3=x87、
                           * 4=通用寄存器（宽度由操作数推导）、
                           * 5=直接分支（BR.）、6=EVEX 前缀（+disp8 压缩）、
                           * 7=远指针立即跳转（FAR.：opcode+off16+seg16）、
                           * 8=绝对地址内存（MOFFS.：opcode+offs16，无 ModRM）、
                           * 9=双立即数（ENTER.：opcode+imm16+imm8）、
                           * 10=3DNow!（0F 0F /r + ModRM + 后缀 imm8）、
                           * 11=XOP 前缀（8F + map 8/9/10） */
    unsigned char nfix;   /* kind=2：固定字节个数（1..4） */
    unsigned char fix[4]; /* kind=2：按序发射的固定字节 */
    unsigned char esc;    /* kind=3：x87 转义字节 D8–DF */
    unsigned char x87mode;/* kind=3：0=/m（内存），1=+st（栈寄存器） */
    unsigned char wait;   /* kind=3：非 0 时先发射 0x9B */
    unsigned char d64;    /* kind=4：默认 64 位操作数（不发射 REX.W） */
    unsigned char no66;   /* kind=4：宽度为 2 时不发射 0x66（描述符指令） */
    unsigned char stk;    /* kind=4：立即数的宽度声明是操作数尺寸（ADR-0214）；
                           * word→2 字节操作数、dword→4、qword→8（字段仍 imm32） */
    unsigned char op16;   /* kind=1/2：16 位操作数形式，默认操作数为 32/64 时先发 0x66 */
    unsigned char op32;   /* kind=1/2：32 位操作数形式，默认操作数为 16 时先发 0x66 */
    unsigned char only64; /* kind=2：仅 64 位模式可编码（CDQE/CQO/SWAPGS） */
    unsigned char n64;    /* kind=2：非 64 位模式才可编码（push/pop 段寄存器的
                           * 单字节形式：64 位下非法，16/32 位合法） */
    unsigned char o64ok;  /* kind=2：接受 `o64` 前缀的 REX.W 注入（ADR-0249）。
                           * 汇编器在固定字节前发 0x48；反汇编端对残余 REX.W
                           * （0x48）回显 `o64 `。默认关闭（v1 仅 sysret）。 */
    unsigned char b16;    /* kind=4：仅 bits 16 可选（push imm 的 iw 形式） */
    unsigned char b32;    /* kind=4：仅 bits 32 可选（push imm 的 id 形式） */
    unsigned char b64;    /* kind=4：仅 64 位模式可选（push imm 的 is 形式） */
    unsigned char d16;    /* kind=4：默认操作数宽度 16（bits 16 下不发 0x66） */
    unsigned char imm;    /* kind=4：0=无、1=ib、2=ibu、3=ibs、4=iw、5=id、
                           * 6=is、7=iz（随宽度）、8=io（操作数宽度）、
                           * 9=n1（隐式 1，不发射立即数字节）。
                           * kind=6（APX，ADR-0176）：3=ibs、7=iz，配合
                           * ib=1 表达 map4 的尾随算术立即数；其余情况为 0 */
    unsigned char modrm;  /* kind=4：0=/n、1=/r、2=/N、3=/s、4=/o、5=/f */
    unsigned char br;     /* kind=5：1=jmp、2=jcc、3=call、4=sjmp（只有 rel8） */
    unsigned char ia;     /* kind=1/5：指令级地址尺寸 0=随模式、16/32/64=固定。
                           * kind=5：jcxz/jecxz/jrcxz 的计数寄存器；
                           * kind=1：umonitor/movdir64b/enqcmd(s) 的地址操作数
                           * （异于模式时发 0x67，内存地址寄存器须同宽） */
    unsigned char opc2;   /* kind=5：短分支操作码（EB 或 70+cc） */
    unsigned char tuple;  /* kind=6：EVEX disp8 压缩元组 N（0=不压缩） */
    unsigned char nomask; /* kind=6：非 0 时禁止装饰符（EVEX.aaa 必须为 0） */
    unsigned char lig;    /* kind=6：LL 被忽略的标量形式，不受 AVX512VL 门控 */
    unsigned char bcst;   /* kind=6：匹配时所要求的 {1toN} 数量（0=不限） */
    unsigned char er;     /* kind=6：接受 {rn,rd,ru,rz}-sae 嵌入式舍入 */
    unsigned char sae;    /* kind=6：接受裸 {sae} */
    unsigned char evexb;  /* kind=6：EVEX.b 为 1 = APX 的 ND（新数据目的），
                           * 由 role == NDD 推导；不是广播/舍入（ADR-0174） */
    unsigned char nfok;   /* kind=6：允许 `{nf}`（APX No Flags，EVEX.aaa
                           * bit2）；低两位仍必须为 0（ADR-0174） */
    unsigned char sel;    /* kind=6：只能由 `{evex}`/`{nf}` 选中——
                           * 与同名传统形式同签名时，隐式匹配必须让给
                           * 传统行（ADR-0174 D5） */
    unsigned char noopt;  /* kind=6：不参与 NASM 的可省略操作数规则——
                           * APX 三操作数形式必须标，否则 `add rax, rbx`
                           * 会被补成三操作数（ADR-0175 D5） */
    unsigned char scc;    /* kind=6：APX map4 的 SCC 布局（ADR-0196）——
                           * P1 的 vvvv 是 DFV（直接值），P2 = 0b000 d ssss，
                           * d=ND=0，ssss 来自助记符后缀；与 NF/ND/aaa 互斥 */
    unsigned char r2ok;   /* kind=4/2：支持 APX REX2 前缀替换（ADR-0177 D2、
                           * ADR-0186）。kind=4 为传统 GPR 形式；kind=2 为
                           * FIXED 固定字节形式（段寄存器 push/pop）。
                           * `{rex2}` 或 EGPR 操作数只能命中该标志为 1 的
                           * 形式；其余形式收到 EGPR 报错 */
    unsigned char suffix; /* kind=10：3DNow! 的指令后缀字节（`0F 0F /r`
                           * 之后的 imm8，决定是 pfadd 还是 pfmul） */
    unsigned char is4;    /* VEX/XOP /is4 形式。非 0 时尾随 imm8 的
                           * 高 4 位是一个寄存器号（低 4 位恒 0），
                           * rm/imm4 位置由 w 与操作数个数决定
                           * （四操作数 W0：rm=op2、imm4=op3；W1 反之；
                           *   三操作数 W0：rm=op1、imm4=op2；W1 反之） */
    unsigned char r0;     /* 非 0：ModRM 固定 mod=11、rm=0；reg=op0 的编码
                           * （无操作数时为 0）。tilezero 与 tilerelease
                           * 使用（ADR-0159 D4） */
    unsigned char imm_lead; /* 非 0：立即数在首操作数（`uwrmsr imm32,r64`），
                           * 由 ILEAD 生成；其余形式立即数尾随（ADR-0205） */
    unsigned char no_disasm; /* 非 0：别名行只进汇编、不进反汇编索引
                            * （APX ND 别名，ADR-0204） */
    unsigned char imm_short; /* kind=4：同助记符下存在能接住 int8 值的 `ibs`
                              * 形式（操作数也兼容）。反汇编对这类长立即数
                              * 必须输出 `strict <w>`，否则重编会择优变短
                              * （TC-070 / ADR-0054 D8） */
    unsigned char opt2;   /* kind=4：该形式只在全择优档（-O2+）参与选择；
                           * -O0/-O1 下被 insn_imm_selectable 挡掉
                           * （ADR-0213 D3） */
    unsigned short acc;   /* 每个操作数的访问类（ADR-0065）：3 位一档，
                           * 第 i 个操作数取 (acc >> (3*i)) & 7，
                           * 0=不适用 1=R 2=W 3=RW 4=A；
                           * 数据源 tools/xref_access.dat */
    CpuFeat      feat;    /* 该形式自身所需的最低扩展（全零=不限制） */
} InsnForm;

typedef struct {
    const char    *mn;
    CpuFeat        feat;       /* CPU_FEAT_*；全零表示不限制 */
    unsigned short first_form; /* 该助记符在 INSN_FORMS 中的起始下标 */
    unsigned char  n_forms;
} InsnDef;

"""


SOURCE = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_insn_tables.py（数据源：tools/insns.dat）
 * 重新生成：python tools/gen_insn_tables.py
 *
 * 单一定义（ADR-0029）：操作数类型描述符、指令形式、助记符索引与
 * 查找函数。对外声明见 lang_insn_tables.h。
 */
#include "lang_insn_tables.h"

"""


def generate(forms: list[Form], accs: list[int]) -> tuple[str, str]:
    hdr = [HEADER]
    src = [SOURCE]

    # 操作数类型词枚举：取值顺序即 TYPE_WORDS 声明顺序（表数据依赖
    # 数值稳定，只允许追加词条）。
    hdr.append("/* 操作数类型词：与 tools/insns.dat 中的词汇一一对应。\n"
               " * 声明顺序即取值顺序，只允许追加、不得重排或删除。 */\n")
    hdr.append("enum {\n")
    for word, (ident, comment, *_rest) in TYPE_WORDS.items():
        hdr.append("    %s, /* %s：%s */\n" % (ident, word, comment))
    hdr.append("    INSN_OP_MAX\n};\n\n")

    # 操作数类型描述符：匹配与诊断全部由本表驱动；新增类型词只需在
    # 生成器词汇表（TYPE_WORDS）中登记并重新生成，lang_asm.c 无需改动。
    hdr.append("/* 操作数类型描述符。kind/flags/err 取值的含义与匹配、"
               "诊断行为见 lang_asm.c 的 match_insn_op 与\n"
               " * report_match_error 注释。 */\n")
    hdr.append("typedef struct {\n"
               "    unsigned char kind;      /* 0=寄存器/内存、1=gpr 族、"
               "2=固定寄存器、3=st、4=st0、5=立即数、6=掩码寄存器、"
               "7=MMX、8=段寄存器、9=固定段寄存器、10=远指针立即数、"
               "11=绝对地址内存（moffs） */\n"
               "    unsigned short flags;    /* 1=向量寄存器、2=仅寄存器、"
               "4=仅内存、8=固定源、16=拒绝 8 位、32=内存必须显式宽度、"
               "64=向量含 zmm、128=广播、256=VSIB、"
               "512=必须写 far 修饰符、1024=不参与共享宽度 */\n"
               "    signed char   reg_w;     /* 固定寄存器宽度（0=共享向量"
               "宽度；gpr 族的期望宽度；-1=不允许寄存器） */\n"
               "    unsigned char reg_code;  /* 固定寄存器编码 */\n"
               "    signed char   mem_w;     /* 0=不允许内存；-1=随 L；"
               "-2=任意；>0=固定宽度 */\n"
               "    unsigned char err_kind;  /* MATCH_KIND 诊断类别 */\n"
               "    unsigned char err_width; /* MATCH_WIDTH 诊断类别 */\n"
               "    unsigned char size_hint; /* MATCH_NEED_SIZE 宽度提示 */\n"
               "    unsigned char idx_w;     /* VSIB 变址寄存器宽度；"
               "0=非 VSIB */\n"
               "} InsnOpDesc;\n\n")

    hdr.append("/* 表长度（由生成器固定）：extern 数组不能用 sizeof，"
               "请用这些宏。 */\n")
    hdr.append("#define INSN_FORMS_COUNT %d\n" % len(forms))
    hdr.append("#define INSN_DEFS_COUNT %d\n\n"
               % len({f.mn for f in forms}))
    hdr.append("extern const InsnOpDesc INSN_OP_DESCS[INSN_OP_MAX];\n")
    hdr.append("extern const InsnForm INSN_FORMS[INSN_FORMS_COUNT];\n")
    hdr.append("extern const InsnDef INSN_DEFS[INSN_DEFS_COUNT];\n\n")
    hdr.append("const InsnDef *insn_db_lookup(const char *mn);\n")
    hdr.append("\n#endif /* TATUM_LANG_INSN_TABLES_H */\n")

    src.append("const InsnOpDesc INSN_OP_DESCS[INSN_OP_MAX] = {\n")
    for word, (_ident, _comment, kind, flags, reg_w, reg_code, mem_w,
               err_kind, err_width, size_hint) in TYPE_WORDS.items():
        src.append("    { %d, %d, %d, %d, %d, %d, %d, %d, %d }, /* %s */\n"
                   % (kind, flags, reg_w, reg_code, mem_w, err_kind,
                      err_width, size_hint, VSIB_INDEX_W.get(word, 0), word))
    src.append("};\n\n")

    # 同助记符分组：imm_short 要跨形式看（forms 已按助记符连续排列）。
    mn_groups: dict[str, list[int]] = {}
    for idx, f in enumerate(forms):
        mn_groups.setdefault(f.mn, []).append(idx)

    src.append("const InsnForm INSN_FORMS[INSN_FORMS_COUNT] = {\n")
    for fidx, f in enumerate(forms):
        ops = [OPERAND_TYPES[o] for o in f.ops] + ["0"] * (4 - len(f.ops))
        fix = ["0x%02X" % b for b in f.fix] + ["0"] * (4 - len(f.fix))
        evexb_init = ".evexb = 1, " if f.evexb else ""
        nfok_init = ".nfok = 1, " if f.nfok else ""
        sel_init = ".sel = 1, " if f.sel else ""
        noopt_init = ".noopt = 1, " if f.noopt else ""
        scc_init = ".scc = 1, " if f.scc else ""
        r2ok_init = ".r2ok = 1, " if f.r2ok else ""
        o64ok_init = ".o64ok = 1, " if f.o64ok else ""
        imm_lead_init = ".imm_lead = 1, " if f.imm_lead else ""
        no_disasm_init = ".no_disasm = 1, " if f.no_disasm else ""
        opt2_init = ".opt2 = 1, " if f.opt2 else ""
        stk_init = ".stk = 1, " if f.stk else ""
        # C99 designated initializers：字段按名字绑定，新增/删除字段不会
        # 造成静默错位（2026-11-10 的 Form 构造错位事故即由位置绑定引起）。
        src.append("    { .nops = %d, .ops = {%s}, .pp = %d, .map = %d, "
                     ".opc = 0x%02X, .role = %d, .ext = 0x%02X, .ib = %d, "
                     ".ibw = %d, "
                     ".w = %d, .l = 0x%02X, .store = %d, .kind = %d, "
                     ".nfix = %d, .fix = {%s}, .esc = 0x%02X, .x87mode = %d, "
                     ".wait = %d, .d64 = %d, .no66 = %d, .op16 = %d, "
                     ".op32 = %d, .only64 = %d, .n64 = %d, .b16 = %d, "
                     ".b64 = %d, .b32 = %d, "
                     ".d16 = %d, "
                     ".imm = %d, "
                     ".modrm = %d, .br = %d, .ia = %d, .opc2 = 0x%02X, "
                     ".tuple = %d, .nomask = %d, .lig = %d, .bcst = %d, "
                     ".er = %d, .sae = %d, .suffix = 0x%02X, "
                     ".is4 = %d, "
                     ".r0 = %d, "
                     ".imm_short = %d, "
                     ".acc = 0x%03X, %s"
                     ".feat = %s },"
                     " /* %s */\n"
                     % (len(f.ops), ", ".join(ops), f.pp, f.map, f.opc,
                        f.role, f.ext, f.ib, f.ibw, f.w, f.l,
                        1 if f.store else 0, f.kind, len(f.fix),
                        ", ".join(fix), f.esc, f.x87mode,
                        1 if f.wait else 0, f.d64, f.no66, f.op16,
                        f.op32, f.only64, f.n64, f.b16, f.b64, f.b32, f.d16,
                        f.imm,
                        f.modrm,
                        f.br, f.ia, f.opc2, f.tuple, f.nomask, f.lig,
                        f.bcst,
                        f.er, f.sae, f.suffix,
                        f.is4,
                        f.r0,
                        imm_short_flag(f, forms, mn_groups[f.mn]),
                        accs[fidx], imm_lead_init + no_disasm_init +
                        evexb_init + nfok_init + sel_init + noopt_init +
                        scc_init + r2ok_init + o64ok_init + opt2_init + stk_init,
                        feat_expr(f.feat),
                        f.mn))
    src.append("};\n\n")

    # INSN_DEFS 按助记符（忽略大小写）排序，供二分查找；first_form 仍
    # 指向 INSN_FORMS 中该助记符的起始下标（形式顺序不变）。
    defs = []
    index = 0
    i = 0
    while i < len(forms):
        mn = forms[i].mn
        n = 0
        while i + n < len(forms) and forms[i + n].mn == mn:
            n += 1
        feat = feat_expr(forms[i].feat)
        defs.append((mn, feat, index, n))
        index += n
        i += n
    defs.sort(key=lambda d: d[0].lower())
    src.append("const InsnDef INSN_DEFS[INSN_DEFS_COUNT] = {\n")
    for mn, feat, index, n in defs:
        src.append('    { .mn = "%s", .feat = %s, .first_form = %d, '
                     ".n_forms = %d },\n" % (mn, feat, index, n))
    src.append("};\n\n")

    src.append("""\
/* 助记符比较：忽略大小写，返回 <0 / 0 / >0。 */
static int insn_mn_cmp(const char *a, const char *b) {
    for (;;) {
        char ca = *a;
        char cb = *b;

        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb || !ca) {
            return (int)(unsigned char)ca - (int)(unsigned char)cb;
        }
        a++;
        b++;
    }
}

/* 助记符查找：INSN_DEFS 按助记符（忽略大小写）排序，生成器保证
 * 无重复，二分查找。 */
const InsnDef *insn_db_lookup(const char *mn) {
    size_t lo = 0;
    size_t hi = INSN_DEFS_COUNT;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int    c = insn_mn_cmp(INSN_DEFS[mid].mn, mn);

        if (c < 0) {
            lo = mid + 1;
        } else if (c > 0) {
            hi = mid;
        } else {
            return &INSN_DEFS[mid];
        }
    }
    return NULL;
}
""")

    return "".join(hdr), "".join(src)


def main() -> int:
    forms = parse()
    accs = pack_xref_acc(forms)
    header, source = generate(forms, accs)
    OUT_HDR.write_bytes((header).encode("utf-8"))
    OUT_SRC.write_bytes((source).encode("utf-8"))
    mnemonics = len({f.mn for f in forms})
    print("generated %s + %s: %d mnemonics, %d forms"
          % (OUT_HDR.as_posix(), OUT_SRC.as_posix(), mnemonics, len(forms)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
