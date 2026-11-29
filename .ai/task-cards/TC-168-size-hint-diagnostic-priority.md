---
id: TC-168
title: 内存操作数缺显式尺寸时的诊断优先级
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0120
---

# TC-168 内存操作数缺显式尺寸时的诊断优先级

## 状态

Confirmed（2026-11-30T07:46:09+08:00，用户在选项卡片上选定
「先修诊断再一起提」）

## 目标

按 ADR-0120 修掉「同一助记符的 SSE 形态把『缺显式尺寸』误报成『必须是
通用寄存器』」的诊断选择缺陷：`cvtsi2sd xmm0, [eax]` / `cvtsi2ss xmm0,
[eax]` 改报 `AS119`（与 VEX 形态的 `vcvtsi2sd` 一致），产物字节与
诊断码集不变。

## 范围

- `src/lang_asm.c`：`enc_insn_db()` 里失败候选的平局规则（D1）。
- `tests/unit/test_lang_asm.c`：两条正例 + 一条反向边界。

## 不在范围

- `insns.dat` 任何行序调整（INV-04）、新诊断码、文案格式改动。
- 其他诊断优先级问题（`mov [rax], cr0` 报「8 位通用寄存器」一类）——
  根因不同（没有 `MATCH_NEED_SIZE` 候选），不在本卡。

## 设计方案

1. **改动点**：`src/lang_asm.c` 的 `enc_insn_db()` 形式遍历尾部，
   现在只有 `if (pos > best_pos)` 一条更新条件。
2. **取向**：新增平局分支——`pos == best_pos && tag == MATCH_NEED_SIZE
   && best_tag == MATCH_KIND && ol->ops[pos].kind == OP_MEM` 时同样更新
   `best_pos/best_tag/best_type/best_vw`。只碰这一个条件，不引入打分制。
3. **兼容性与影响面**：只改「全部形式落空时报哪条诊断」，不改任何
   命中路径，故产物字节零变化；`MATCH_WIDTH` 走既有 `width_op` 通道，
   不受影响；`AS105`/`AS119` 码与文案模板都不变。
4. **被否决的方案**：调 `insns.dat` 行序（改语义）、按助记符特判
   （违反 INV-03）、一律 NEED_SIZE 优先（会把「写错类别」误报成
   「缺尺寸」）；理由见 ADR-0120 §3。
5. **验证方式**：期望值来自同族 VEX 形态的既有一致行为
   （`vcvtsi2sd xmm0, xmm1, [eax]` 实测 `AS119`，2026-11-30 探针）与
   SDM `CVTSI2SD` 的 `r/m32`、`r/m64` 两种源宽度。

## 测试计划（红阶段先写）

1. 红：`asm_fail_msg("cvtsi2sd xmm0, [rax]\n", "[AS119]")` 与
   `asm_fail_msg("cvtsi2ss xmm0, [rax]\n", "[AS119]")` 先失败
   （当前是 `AS105`），并断言文案含 `dword or qword`。
2. 红：反向边界 `asm_fail_msg("cvtsi2sd xmm0, bl\n", "[AS105]")`——
   寄存器写错仍须报类型错误（平局规则只对内存操作数生效）。
3. 绿：完整 Debug/Release ctest，确认没有既有用例依赖被改掉的文案。
4. 审计报告重新生成：两条候选的诊断文本变化，分类计数应保持
   944 / 334 / 599 不变。

## 验收

- 上述三条断言通过；双配置 CTest 各 284/284、构建零 warning；
  四道文档门禁通过；ADR-0120 状态 Accepted。
