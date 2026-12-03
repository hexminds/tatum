---
card_id: TC-291
title: 补 24 条显式写出隐式操作数的形式（blendv/mwait 族）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: [ADR-0206]
related_task: 形式级缺口审计（TC-283）§11 的 24 条「非目标」
related_inv: INV-01, INV-03, INV-04
---

# TC-291 补 24 条显式写出隐式操作数的形式

## 目标

按 ADR-0206 补齐审计 §11 的 24 条「非目标」形式，逐字节对齐 NASM 3.02：

1. 隐式 `xmm0` 别名 16 条：`blendvpd`/`blendvps`/`pblendvb`/
   `sha256rnds2` 的 `xmm,xmm/m128,xmm0` 三操作数写法（bits 32/64 ×
   寄存器/内存源）。
2. `mwait` 族 8 条：`mwait`/`mwaitx` 的 `eax,ecx`、
   `tpause`/`umwait` 的 `r32,edx,eax`（bits 32/64）。

显式与隐式写法字节相同，补的是源级接受能力，不改既有产物字节。

## 设计（ADR-0206）

- `tools/gen_insn_tables.py`：新增 `K_FIXREG` 类型词 `xmm0`/`ecx`/`edx`；
  `kind == 2`（FIXED）校验放宽为「全部操作数属于 `FIX_REG_TYPES`」；
  生成器的「跳过末尾固定寄存器」循环从 `("imm","cl")` 扩展到新类型词。
- `src/lang_asm_encode.c`、`src/lang_disasm_render.c`：末尾固定寄存器
  不占 ModRM 的判定同步扩展（与 `cl` 同路径）。
- `tools/insns.dat`：24 条别名行全部标 `ASMONLY`，反汇编仍输出既有
  隐式形式，Golden 不变。能力键不变。
- xref：本族源操作数均为寄存器，不涉及内存访问分类的新键。

## 验收

- 24 条与 NASM 逐字节相同；矩阵加 `tc291-*` 正例与错固定寄存器负例。
- `test_lang_disasm` 全量不回归（ASMONLY 生效）。
- 生成器 `--check`、`check_insn_tables`、Debug/Release CTest 全绿，
  编译警告 0；形式审计 reject 110→86。

## 文件白名单

`docs/adr/0206-explicit-implicit-operands.md` / `docs/adr/README.md` /
`tools/gen_insn_tables.py` / `tools/insns.dat` / `src/lang_asm_encode.c` /
`src/lang_disasm_render.c` / `tests/unit/test_lang_asm.c` /
`tests/compare_nasm/nasm_syntax_matrix.py` / `docs/comparison/
insn-form-gap-audit-2026-12.md` / `docs/development-status.md` /
`docs/development-log.md` / `.ai/sessions/` / `.ai/task-cards/TC-291-*`。

## 不做什么

- 不改编码路径、不新增能力键、不动反汇编 Golden。
- 不把 NASM 宽松项（86 条）算进来——那部分由 ADR-0123/0204 收口。
- 不补「固定寄存器写错值」的静默接受：`mwait ebx,ecx` 必须 `AS105`。

## 实际改动 / 偏离项

- 数据表 8 行（审计 24 条变体）：`pblendvb`/`blendvps`/`blendvpd`/
  `sha256rnds2` 的 `xmm,xmm/m128,xmm0`，`mwait`/`mwaitx` 的
  `eax,ecx`，`tpause`/`umwait` 的 `r32,edx,eax`；全部 `ASMONLY`。
- `gen_insn_tables.py`：`K_FIXVEC=16`、`E_FIXVEC=26/E_FIXECX=27/
  E_FIXEDX=28`、类型词 `xmm0`/`ecx`/`edx`、SSE 与 FIXED 正则放行
  `ASMONLY`、`TRAILING_NO_MODRM`、FIXED 多操作数校验、末尾跳过改 while。
- C 侧：`lang_asm_internal.h` 加 `OPK_FIXVEC`/`OPE_FIXVEC|ECX|EDX`；
  `lang_asm_encode.c` 加固定向量匹配与诊断、末尾跳过改 while；
  `lang_disasm_render.c` 用数值 2/16 判 kind（不引入汇编内部头），
  末尾跳过改 while。
- `xref_access.dat`：blendv 四助记符改 `:2`/`:3` 显式操作数个数。
- 偏离项：`op_is_trailing_fixed()` 在反汇编侧按数值 2/16 判定并注明
  来源，未复制第二份枚举。固定寄存器写错时诊断聚合仍可能选到同
  助记符的其它候选（如 `blendvpd xmm0,xmm1,xmm1` 报 AS101 而非
  AS105），属 `report_match_error` 既有 `best_type` 选择机制的行为，
  非本轮引入；负例已钉住「拒收」这一硬判据。

## 实测

- 24 条变体（bits 32/64）与 NASM 3.02 逐字节相同；负例全部拒收。
- 生成表 4232→4240；矩阵 2150→2162、Python 452→453；
  Debug/Release CTest 各 287/287（`-j 1` 串行），编译警告 0。
- 形式审计 same 10760→10784、reject 110→86（24 非目标清零）。
