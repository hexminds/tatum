---
id: TC-171
title: VEX 遗留移动与 MXCSR 状态族（10 个助记符）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
completed: 2026-11-30
adr: ADR-0123
---

# TC-171 VEX 遗留移动与 MXCSR 状态族

## 状态

Confirmed（2026-11-30T10:44:50+08:00，用户在选项卡片上选定
「VEX 遗留移动/MXCSR 族（推荐）」）

## 目标

按 ADR-0123 补 `vmovhlps`/`vmovlhps`/`vmovhpd`/`vmovhps`/`vmovlpd`/
`vmovlps`/`vmovntdqa`/`vmaskmovdqu`/`vldmxcsr`/`vstmxcsr` 的 14 个
VEX.128 形式，使汇编字节与 NASM 3.02 逐字节相同，反汇编可往返。

## 设计方案

1. **改动点与文件**
   - `tools/insns.dat`：AVX 数据移动段加 14 行（规格见 ADR-0123 D1）。
   - `tools/xref_access.dat`：11 条键（D3；`vmovhpd` 等四族各两条）。
   - `src/lang_insn_tables.h`：重新生成。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：18 条用例。
   - `tests/unit/test_lang_asm.c`：编码正例、`0x67` 变体、负例与
     `lang_is_mnemonic`。
   - `tests/unit/test_lang_disasm.c`：14 条整段往返。
   - `docs/syntax-v0.1.md`、`docs/comparison/…audit…md`（重新生成）。
2. **取向**：纯数据行；复用 `xmm`/`m64`/`m128`/`m` 类型词与 `NDS`/
   `/s`/`avx` 门控，不新增类型词、不改生成器与编码器。
3. **兼容性与影响面**：只新增助记符，不改既有形式与字节；指令表
   进入生成物，需重生成并跑双向核对；审计报告候选数变化。
4. **被否决的方案**：只登记两操作数缩写（反汇编无法回编）；
   新增 `m32` 类型词（与 `ldmxcsr m` 口径冲突）；门控用 `sse41`
   （VEX 形式属 AVX）。
5. **验证方式**：字节取自 ADR-0123 §1 的 NASM 3.02 实测；矩阵 18 条、
   单测逐字节、反汇编往返；审计报告 `--check` 复现。

## 范围

- `tools/insns.dat`、`tools/xref_access.dat`、`src/lang_insn_tables.h`
- `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`
- `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`docs/adr/README.md`、`.ai/sessions/`

## 不在范围

- AVX-512 的 EVEX 版同族（`vmovhpd` 等带掩码/元组压缩的形式）。
- `vmovd xmm0, xmm1` 这类 SDM 未定义、NASM 自收的写法。
- 其他审计候选（KeyLocker、TBM、MOVDIRI、hint_nop 等）。

## 测试计划（红阶段先写）

1. 矩阵 18 条先红（当前全部 `AS121`）：14 条全形式 + 省略中位的
   `vmovhlps xmm0, xmm1`、`vmovlhps xmm0, xmm1`、`vmovhpd xmm0, [eax]`、
   `vmovlps xmm0, [eax]`。
2. 单测：
   - `vmovhlps xmm0, xmm1, xmm2` = `C5 F0 12 C2`、`vmovlhps` 同理
     `C5 F0 16 C2`；
   - `vmovhpd xmm0, xmm1, [rax]` = `C5 F1 16 00`、存储 `C5 F9 17 00`；
   - `vmovhps` 载入/存储 = `C5 F0 16 00` / `C5 F8 17 00`；
   - `vmovlpd` 载入/存储 = `C5 F1 12 00` / `C5 F9 13 00`；
   - `vmovlps` 载入/存储 = `C5 F0 12 00` / `C5 F8 13 00`；
   - `vmovntdqa xmm0, [rax]` = `C4 E2 79 2A 00`；
   - `vmaskmovdqu xmm0, xmm1` = `C5 F9 F7 C1`；
   - `vldmxcsr [rax]` = `C5 F8 AE 10`、`vstmxcsr [rax]` = `C5 F8 AE 18`；
   - `0x67` 变体：`vmovhpd xmm0, xmm1, [eax]` = `67 C5 F1 16 00`、
     `vldmxcsr [eax]` = `67 C5 F8 AE 10`；
   - 省略中位：`vmovhlps xmm0, xmm1` = `C5 F8 12 C1`；
   - 负例：`vmovhlps xmm0, xmm1, [rax]`、`vmaskmovdqu xmm0, xmm1, xmm2`、
     `cpu 8086\nvldmxcsr [rax]`；
   - `lang_is_mnemonic("vmovhlps")` 真、`vmovhlpss` 假。
3. 反汇编往返：14 条整段。
4. 回归：矩阵 270→288、宏矩阵 186、语料 71/71、双配置 CTest、零 warning。

## 验收

- 18 条新增判据与现行三判据全绿；四道文档门禁通过。
- 审计报告候选 323→313（10 个助记符消失），`--check` 逐字节复现。
- 指令表计数、`test_lang_asm`/`test_lang_disasm` 检查项与本批实测一致；
  ADR-0123 转 Accepted。
