---
id: TC-211
title: 修复 bits 32/16 下 64 位通用寄存器被 VEX/XOP 形式接受
status: Done
level: L0
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: -
---

# TC-211 bits 32/16 下 r64 匹配修复

## 状态

Confirmed（2026-12-01 用户指定「先修复 bits 32 下 r64 的匹配问题」）

## 目标

`bits 32`（以及 `bits 16`）下，任何把 64 位通用寄存器当操作数的形式都报 `AS185: 64-bit operand is not available in %d-bit mode`，不再被 VEX/EVEX/XOP 的匹配层放行。合法输入（如内存 `m64`、`bits 32` 的 32 位寄存器）字节不变。

## 依据

- 规范：`docs/charter.md` INV-01、INV-06；`docs/syntax-v0.1.md`「`bits 32` 没有 REX」。
- 既有实现：`emit_desc_*` 与 `enc_gpr_common` 已有 `AS185`（`lang_asm.c` 的 5209/6196 行）；VEX 路径缺同一判定。
- 实测：`bits 32` + `andn rax, rbx, rcx` / `vcvtss2si rax, xmm0` / `blcfill rax, rbx` 被接受并编出 REX.W 形式；NASM 3.02 均拒绝（`instruction not supported in 32-bit mode`）。`bits 32` + `mov rax, rbx` 已正确报 `AS185`。

## 变更级别与理由

L0：修复与既有定义（与 NASM 3.02 实测、`bits 32` 无 REX）不符的 bug，不改语言定义、不加数据行、不改变合法输入的字节。不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`：在 `dispatch_insn` 的形式匹配成功分支里、调用 `emit_insn_form` 之前，对 `kind=0/6/11`（VEX/EVEX/XOP）遍历 `ol->ops`；若操作数是通用寄存器且宽度为 8、当前模式不是 64，则按该操作数的行列报 `AS185` 并返回。legacy/GPR 与 SSE 保留各自更具体的既有诊断。
   - `tests/unit/test_lang_asm.c`：新增 VEX/XOP 的 `bits 32`、`bits 16` 负例；补 `bits 32` 的 `m64` 内存正例与 `r32` 正例；`umonitor rax` 的 AS234 断言保持原样。
   - `.ai/bug-log.md`：新增 BUG-043，记录现象/根因/修复/验证/教训。
   - 文档：`development-status.md`（第 184 条已知边界改为已修，新增第 185 条）、`development-log.md`、`plan/roadmap.md`（P20 追加）、`design-insn-tables.md`（一句实现记录）、TC-210 卡的「未纳入」改为已由本卡收口、交接记录。
2. **取向**
   - 判据放在**匹配成功后的统一入口**，只对缺这道判定的 `kind=0/6/11` 生效：`reg_is_gpr(op->reg) && op->reg->width == 8 && a->bits != 64`。
   - 只检查 `OP_REG` 操作数：内存操作数 `m64`（`fld qword [eax]`、`movsd xmm0, [eax]` 等）在 32 位模式合法，不能按 `f->w == 1` 一刀切。
   - 诊断复用既有 `AS185` 文案，位置取违规操作数（INV-06）。不碰 SSE 路径，`umonitor rax` 仍报更具体的 AS234。
3. **兼容性与影响面**
   - 只拒绝此前被错误接受的非法程序；合法程序的选行、字节、反汇编与既有 Golden 不变。
   - `umonitor rax` 等 SSE 负例继续报 AS234，legacy 继续报 AS185，诊断码与文案无变化。
   - 全量检索后确认没有「`bits 32` + r64 被接受」的既有断言（本批新增的负例除外）；矩阵、审计、生成物与能力键不变。
4. **被否决的方案与理由**
   - 只在 VEX 分支补检查：EVEX/XOP 与部分 SSE 形式同样缺，按 kind 补会漏且难保持同步。
   - 按 `f->w == 1` 拒绝：会误伤合法的 `m64` 内存形式与 64 位操作数宽度由内存表达的形式。
   - 在匹配层静默跳过 r64 形式：用户会收到「无匹配形式」而不是明确的 `AS185`，诊断质量下降（AS121 误导）。
5. **验证方式**
   - 负例：`bits 32` + `andn rax, rbx, rcx`（VEX）、`vcvtss2si rax, xmm0`（VEX）、`blcfill rax, rbx`（XOP）、`llwpcb rax`（XOP）、`bits 16` + `blcfill rax, rbx`；均预期 `AS185`。
   - 正例：`bits 32` + `blcfill eax, ebx`、`andn eax, ebx, ecx`、`movsd xmm0, qword [eax]`、`fld qword [eax]`、`llwpcb eax`；字节与 NASM 3.02 一致（已有矩阵条目或单测覆盖）。
   - 全量：Debug/Release 构建与 CTest；矩阵、审计 `--check`、文档门禁。

## 允许改动的文件（白名单）

- `.ai/bug-log.md`
- `.ai/task-cards/TC-211-r64-mode-gate.md`
- `.ai/task-cards/TC-210-xop-tbm-lwp.md`（仅「未纳入」一行改为已收口）
- `.ai/sessions/SESSION-20261201-16.md`
- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/plan/roadmap.md`
- `docs/design-insn-tables.md`
- `docs/diagnostics.md`（生成物：`gen_diag_codes.py` 因新增一个 AS185 调用点而重新生成，856→857）

## 明确禁止

- 不得按 kind 分别补检查，也不得改数据行、生成器、能力键或反汇编。
- 不得用 `f->w == 1` 拒绝内存 `m64` 形式。
- 不得改动 `bits 32` 的合法 32 位操作数行为或既有诊断码文案。
- 不得为过测试改 Golden / 删用例。

## 测试计划

红阶段：上述负例当前成功（失败断言），正例当前通过。绿阶段：统一入口拦截后，负例报 `AS185`、正例字节不变。验证：单测全绿、全量矩阵、审计不变、Debug/Release 284/284、文档门禁。

## DoD

- [x] 统一入口的 r64 模式判定落地（`kind=0/6/11`）
- [x] 负例覆盖 VEX/XOP 与 16/32 位模式
- [x] 合法的 `m64` 内存与 `r32` 正例字节不变
- [x] 矩阵/审计/全量 CTest/文档门禁全绿
- [x] BUG-043 已记；数字与文档同步；提交待单独授权

## 实际改动 / 偏离项

- 与方案一致：在 `dispatch_insn` 的 `MATCH_OK` 分支、发射之前，对 `kind=0/6/11` 遍历 `OP_REG`，`reg_is_gpr && width == 8 && a->bits != 64` 时按操作数行列报 `AS185`。
- 偏离 1（实现中收窄）：初版对**所有** kind 生效，导致既有 `bits 32\numonitor rax` 的断言从 AS234（「only available in 64-bit mode」）变成 AS185，属诊断回退。实测 SSE 发射路径本就按模式校验 GPR 宽度（`cvtsi2sd xmm0, rax` 报 AS105），legacy/MOFFS 也已有 AS185；最终把门控限定到缺该判定的 `kind=0/6/11`，SSE/legacy 诊断保持原样。
- 生成物：新增一个 `AS185` 调用点，`tests/gen_diag_codes.py` 重新生成 `docs/diagnostics.md`（调用点 856→857，码表未变）。
- 实测：`test_lang_asm` 12050；Debug/Release 各 284/284；矩阵 1091 条（1071 通过、1067 逐字节相同、不符 0）；审计 `--check` 一致（1187/91/599）。
