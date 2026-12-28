---
id: TC-165
title: SSE/VEX 近似倒数与倒数平方根补码
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
completed: 2026-11-30
adr: ADR-0117
---

# TC-165 SSE/VEX 近似倒数与倒数平方根补码

## 状态

Confirmed（2026-11-30T01:24:41+08:00，用户在方案卡片上选定
「批准 ADR-0117 / TC-165」）

## 目标

按 ADR-0117 在 `tools/insns.dat` 补 8 个形式（`rcpps`/`rcpss`/`rsqrtps`/`rsqrtss` 与 VEX 版），使汇编与反汇编都支持 `0F 52/53` 这一族，产物字节与 NASM 3.02 逐字节相同。

## 范围

- `tools/insns.dat`：SSE 段 4 行、VEX 段 4 行（规格见 ADR-0117 §2 D2）。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重新生成。
- `tests/compare_nasm/nasm_syntax_matrix.py`：既有 `CASES` 加 8 条。
- `tests/unit/test_lang_asm.c`：三模式正例 + 操作数个数负例。
- `tests/unit/test_disasm.c`：`rcpps` 与 `vrcpss` 往返用例。
- `docs/syntax-v0.1.md` §9.x：SSE/VEX 指令清单补 8 条。

## 不在范围

- `src/lang_asm.c` 手写分派分支、新诊断码、新 CPU 特性键。
- x87（`fstcw`/`fbld`/`fbstp`）、PCLMUL 别名、TBM、KeyLocker、
  `movdiri`/`cldemote`/`ptwrite` 等审计中同批发现的其他缺口。
- `vrcp14*`/`vrcp28*`（AVX-512 ER）语义与文档改动。

## 测试计划（红阶段先写）

1. 8 条矩阵用例先红：`nasm 3.02 -f bin` 与 `tatum --syntax nasm -f bin` 逐字节比较；预探针已给出双方字节（ADR-0117 §1 表）。
2. 单测 `sse_reciprocal_family`：
   - 正例：`bits 16/32/64` 下 `rcpps xmm0, xmm1`、`vrcpss xmm0, xmm1,
     xmm2` 等代表形式，断言字节；
   - 负例：`rcpps xmm0, xmm1, xmm2`（多一个操作数）报 `AS121`/`AS105` 族错误；`vrcpps xmm0, xmm1`（VEX 少一个操作数）报错。
3. 反汇编往返：`rcpps xmm0, xmm1` 与 `vrcpss xmm0, xmm1, xmm2` 汇编→
   反汇编→重编，字节相同。
4. 回归：语法矩阵 137→145 条、宏矩阵 186、语料 71/71、双配置 CTest 全绿、构建零 warning。

## 验收

- 8 条新增判据与现行三判据全绿；`check_docs`/`doc_version`/
  `gen_test_docs --check`/`gen_diag_codes --check` 四道门禁通过。
- 文档计数（指令形式数、矩阵用例数、`test_lang_asm` 检查项）与本批实测一致；ADR-0117 状态转 Accepted。
