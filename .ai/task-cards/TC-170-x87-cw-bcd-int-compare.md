---
id: TC-170
title: x87 控制字与 BCD/整数比较族（含 WAIT 前缀序与 m80 类型词）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
completed: 2026-11-30
adr: ADR-0122
---

# TC-170 x87 控制字与 BCD/整数比较族

## 状态

Confirmed（2026-11-30T10:12:00+08:00，用户在方案卡片上选定
「批准完整方案」）

## 目标

按 ADR-0122 补 `fstcw`/`ficom`/`ficomp`/`fbld`/`fbstp` 七个形式，新增
类型词 `m80`（宽度可省略），并修 WAIT 前缀序（`9B` 必须在 `0x67` 之前），
使汇编/反汇编产物与 NASM 3.02 逐字节相同。

## 设计方案

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：类型词表加 `"m80"`（`K_VPATH` +
     `F_MEM_ONLY` + `mem_w=10` + `H_TWORD`，无 `F_MEM_REQ`）；
     `X87_MEM_TYPES` 加 `"m80"`。
   - `tools/insns.dat`：7 行（规格见 ADR-0122 D1）。
   - `tools/xref_access.dat`：`fstcw w`、`ficom r`、`ficomp r`、
     `fbld r`、`fbstp w`。
   - `src/lang_asm.c`：语句拼装处剥离指令体首字节 `0x9B`，先发它再发
     前缀组（ADR-0122 D3）。
   - `src/lang_insn_tables.h`：重新生成。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：8 条用例。
   - `tests/unit/test_lang_asm.c`：编码正例 + 多宽度负例 + 命名正反例。
   - `tests/unit/test_lang_disasm.c`：`fbld`/`fbstp`/`ficom`/`ficomp`
     往返；`9B D9 38` 仍拆 `fwait` + `fnstcw`。
   - `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`（类型词与
     x87 形式清单）、`docs/comparison/…audit…md`（重新生成）。
2. **取向**：数据行 + 一个类型词 + 一处拼装顺序修补；不新增诊断码，
   不改 `X87` 规格语法，不动反汇编渲染宽度（既有 `tword`/`word`
   渲染逻辑按 `mem_w` 工作）。
3. **兼容性与影响面**：新增助记符与类型词会改指令表计数与生成物；
   `9B` 前移只影响「WAIT + 语句级前缀」的组合（当前仅 x87 五条），
   无前缀时字节不变；`fstsw`/`fstenv`/`fsave`/`finit` 等既有形式的
   无前缀字节不变，须回归。
4. **被否决的方案**：`m80!` 不加类型词（`fbld [eax]` 仍被拒）；
   全族跟随 NASM 的 32 位缺省（`AS119` 的立意被推翻，另开 ADR 才行）。
5. **验证方式**：矩阵 8 条（字节取自 ADR-0122 §1 表的 NASM 3.02 实测）；
   单测断言显式/省略宽度两路的字节；`ficom [eax]` 与 `fiadd [eax]`
   仍报 `AS119`；反汇编往返；审计报告重生成后候选 326→323。

## 范围

- `tools/insns.dat`、`tools/xref_access.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`、`src/lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`docs/adr/README.md`、`.ai/bug-log.md`（BUG-032）

## 不在范围

- NASM 的 x87 缺省宽度（`ficom [eax]`/`fiadd [eax]`/`fld [eax]` 取 32 位）。
- 其他 x87 族（`fcmov*`、`fxtract`、`fprem*` 等，均已在表内）。
- TBM、KeyLocker、`movdiri`/`cldemote`/`ptwrite`/`rdpid`、`hint_nop*`。
- 599 条「未定」候选的定性。

## 测试计划（红阶段先写）

1. 8 条矩阵用例先红（`fstcw word [rax]` 等目前 `AS121`；
   `fstsw word [eax]` 目前是**字节差**而不是拒收，属 `diff` 类）。
2. 单测：
   - `fstcw word [rax]` = `9B D9 38`、`fstcw [eax]` = `9B 67 D9 38`、
     `fstsw word [eax]` = `9B 67 DD 38`（WAIT 序回归）；
   - `fbld tword [rax]` = `DF 20`、`fbld [eax]` = `67 DF 20`、
     `fbstp [eax]` = `67 DF 30`；
   - `ficom word [eax]` = `67 DE 10`、`ficom dword [eax]` = `67 DA 10`、
     `ficomp word [eax]` = `67 DE 18`、`ficomp dword [eax]` = `67 DA 18`；
   - 负例：`ficom [eax]`、`ficomp [eax]` 报 `AS119`（多宽度）；
     `fbld qword [rax]` 报宽度不符；`lang_is_mnemonic("fstcw")` 真、
     `fstcww` 假。
3. 反汇编往返：`fbld tword [rax]`、`fbstp tword [rax]`、
   `ficom word [rax]`、`ficomp dword [rax]`；`9B D9 38` 仍拆成
   `fwait` + `fnstcw`。
4. 回归：矩阵 262→270、宏矩阵 186、语料 71/71、双配置 CTest、零 warning。

## 验收

- 8 条新增判据与现行三判据全绿；四道文档门禁通过。
- 审计报告候选 326→323（`fbld`/`fbstp`/`fstcw` 消失，`ficom [eax]`
  按 D6 保留），`--check` 逐字节复现。
- 类型词 84→85、指令表计数、`test_lang_asm` 检查项与本批实测一致；
  BUG-032 入台账；ADR-0122 转 Accepted。
