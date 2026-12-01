---
card_id: TC-233
title: P20 第四十八批：movsx / movzx 的 r16 目的形式
level: L2
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0173, ADR-0115, ADR-0054, ADR-0122, ADR-0167]
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-233 `movsx` / `movzx` 的 r16 目的形式

## 状态

Draft（2026-12-02T07:19:04+08:00 起草）
Confirmed（2026-12-02T07:24:50+08:00 用户确认「按方案开工」，ADR-0173 已置
Accepted）
Completed（2026-12-02T07:32:00+08:00 红→绿与全量验证完成，文档已收口；
2026-12-02T07:38:58+08:00 经用户授权提交 `e077f80` 并推送 origin/master）

## 目标

按 ADR-0173 D1–D6 补 `movsx gpr16,rm16` 与 `movzx gpr16,rm16` 两条形式，
删掉 `lang_asm.c` 中基于错误断言（「SDM 没有 r16,r/m16 形式」）的硬编码
拒绝，关闭审计候选 4 条（14→10），并修掉 `66 0F BF C3` 被解成
`movsx eax, bx` 的往返断裂。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01 ~ INV-04）
- 设计章节：`docs/design-insn-tables.md`（形式模型与行序）、
  `docs/syntax-v0.1.md` §9（指令段）
- ADR：ADR-0173（本批，须 Accepted）、ADR-0115（候选不等于缺陷）、
  ADR-0054（取证层级）、ADR-0122（缺省宽度口径）、ADR-0167
  （`movsx`/`movzx` 的宽度别名）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_movsx16.py`、
  `temp/probe_rest14.py`）

## 变更级别与理由

L2：加指令形式属 L1，但同时删掉一处硬编码拒绝、改变
`movsx`/`movzx` 的语言可见接受集与反汇编输出文本，按
`change-control.md` §1 取高一级，必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`movsx` 块加 `gpr16,rm16 GPR.0F:BF/r i386`，
     `movzx` 块加 `gpr16,rm16 GPR.0F:B7/r i386`；均插在 `gpr16,rm8`
     之后，保持同助记符相邻。
   - `src/lang_asm.c`：删除宽度别名分支里的硬编码拒绝（约 8975–8984 行）
     及其错误注释；别名分支的其余校验不动。
   - `src/lang_insn_tables.h`：由 `gen_insn_tables.py` 重生成（形式 +2）。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py` 新增 `tc233-*`。
   - 文档：ADR-0173 / ADR 索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`plan/roadmap.md`、`development-status.md`、
     `development-log.md`、覆盖审计报告与会话交接。
2. **取向**
   - 只加数据行，不改编码器路径：`gpr16` 目的走既有 66 前缀逻辑
     （`movsx ax, bl` 已证明可用）。
   - 反汇编不改匹配器：新行在第一趟以 `width_ok(2)` 命中即可，
     第二趟「66 当纯前缀」保留给真正的前缀滥用。
   - 裸内存继续要求显式宽度词（`AS119`），不做宽度推断。
3. **兼容性与影响面**
   - 形式 3529→3531、助记符 1713 不变、能力键 103 不变、
     `insns.dat` 行数 4300→4302。
   - 审计 1264/14/599 → 1268/10/599，`--check` 须能复现。
   - 既有 `movsx`/`movzx` 的 r32/r64 形式字节必须零变化。
   - `AS119` 提示文案保持不变（仍是单值 `size_hint`），不属本批改动。
4. **被否决的方案与理由**：见 ADR-0173 §4——只加行不删硬编码、
   只删硬编码不加行、改写编码、按目的宽度推断源宽度、四族并批。
5. **验证方式**
   - 逐字节期望：`movsx ax, bx` `66 0f bf c3`、`movzx ax, bx`
     `66 0f b7 c3`、`movsxw ax, bx` / `movzxw ax, bx` 同上、
     `movsx ax, word [rbx]` `66 0f bf 03`、`movsx r8w, r9w`
     `66 45 0f bf c1`、`bits 16` 下无 `66`。
   - 负例：`movsx ax, [rbx]`（`AS119`）、`movsxw ax, bl`（`AS120`）、
     `movsx ax, eax`、`movzx ax, r8w` 在 `bits 32`。
   - 往返：`66 0F BF C3` ↔ `movsx ax, bx`、`0F BF C3` ↔
     `movsx eax, bx`。
   - 红→绿、审计 `--check`、Debug/Release CTest 284/284、0 warning、
     三判据不退化、文档门禁与 `git diff --check` 全绿。

## 白名单（允许改动的文件）

- `tools/insns.dat`
- `src/lang_asm.c`
- `src/lang_insn_tables.h`（生成物）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `docs/adr/0173-movsx-movzx-r16-dest.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` / `docs/plan/roadmap.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-233-movsx-movzx-r16.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **数据**：`tools/insns.dat` 加 `movsx gpr16,rm16 GPR.0F:BF/r i386` 与
  `movzx gpr16,rm16 GPR.0F:B7/r i386`，各贴同助记符的 `gpr16,rm8` 之后
  （连同两段注释共 +5 行）；形式 3529→**3531**、助记符 1713 / 能力键 103
  不变、`insns.dat` 4302→**4307** 行。
- **源码**：删掉 `src/lang_asm.c` 宽度别名分支里的硬编码拒绝（10 行，
  含注释）；其余别名校验（内存源宽度改写、`AS120` 尺寸不匹配）未动。
- **反汇编**：零源码改动。新行在第一趟以 `width_ok(2)` 命中，
  `66 0F BF C3` 从「第二趟把 66 当纯前缀」的 `movsx eax, bx` 修正为
  `movsx ax, bx`，往返恢复。
- **翻转的旧断言（依据同一错误前提，已记录）**：
  `test_lang_asm.c` 的 `asm_fail("movzx ax, ax")`（注释「目标宽度必须
  大于源」）与 `asm_fail("movsxw ax, bx")` / `asm_fail("movzxw ax, bx")`
  （注释「SDM 无 MOVSX r16, r/m16 形式」）改为 `asm_ok` 并核对字节。
  这两处不是「改测试迁就实现」——前提本身被 SDM 与 NASM 推翻。
- **验证**：红阶段 8 项汇编失败、16 项反汇编失败（含两条往返断裂）、
  9 条矩阵不符；绿阶段 `test_lang_asm` 12949→**12981**、
  `test_lang_disasm` 8023→**8090**，矩阵 1330→**1340**（1316 `same`、
  1320 条 NASM 通过、不符 0）；审计 1264/14/599→**1268/10/599** 且
  `--check` 一致；诊断调用点 882→**881**、码仍 505；Debug/Release 各
  **284/284**、0 warning。
