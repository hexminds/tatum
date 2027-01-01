---
id: TC-164
title: SSE 谓词比较助记符别名
status: Done
level: L2
phase: P19
owner: funnyddq
created: 2026-11-30
completed: 2026-11-30
adr: ADR-0116
---

# TC-164 SSE 谓词比较助记符别名

## 状态

Confirmed（2026-11-30T00:33:01+08:00，用户在方案卡片上选定
「批准完整方案」）

## 目标

按 ADR-0116 在 `src/lang_asm.c` 的源码层补 20 个 `cmp<cc>{ps,pd,ss,sd}` 别名，产物字节与 NASM 3.02 逐字节相同；不改指令表、编码规格与反汇编。

## 范围

- `src/lang_asm.c`：静态 `CmpPredDef` 表、`asm_stmt_inner()` 分派点注入
  imm8、`lang_is_mnemonic()` 同步识别。
- `tests/compare_nasm/nasm_syntax_matrix.py`：既有 `CASES` 加 20 条
  （三模式由矩阵既有口径覆盖）。
- `tests/unit/test_lang_asm.c`：三模式正例、错误操作数个数、CPU 门控、别名拼错四类负例。
- `docs/syntax-v0.1.md` §9.x：别名表与 imm8 映射入规范。

## 不在范围

- `tools/insns.dat`、`tools/gen_insn_tables.py`、`generated tables` 改动。
- 反汇编输出别名；`movsx`/`movzx` 短形式择优；350 个 VEX/EVEX 新指令。
- 新诊断码、新 CPU 特性键。

## 测试计划（红阶段先写）

1. 20 条矩阵用例先红：三模式下 `cmp<cc><type> xmm0, xmm1` 的字节与 `nasm 3.02` 一致（预探针已证 60/60 可行）。
2. 单测 `sse_predicate_alias_three_modes`：16/32/64 位各取代表别名，断言字节与基础指令 + imm8 相同。
3. 单测 `sse_predicate_alias_rejects_bad_form`：多/少操作数、拼错别名报既有 `AS` 诊断，CPU 不足时报与基础指令同一门控。
4. 单测 `sse_predicate_alias_mnemonic_visible`：`lang_is_mnemonic()`
   对 20 个别名均为 true，拼写相近的假名为 false。

## 验证清单

- [ ] 红阶段矩阵 20 条 + 单测 4 条先红，绿阶段全绿。
- [ ] 现行三判据全绿：语法矩阵、宏矩阵、语料 71/71。
- [ ] Debug/Release CTest 各 284/284，构建零 warning。
- [ ] 四道文档门禁全绿；若为受控文档改动，按 `doc_version.py` 升版。
- [ ] 产物字节对既有 golden 零变化（只新增别名入口）。
