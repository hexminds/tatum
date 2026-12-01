---
card_id: TC-227
title: P20 第四十四批：NASM 别名与 movsxd r32 补口
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0167]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-227 NASM 别名与 movsxd r32 补口

## 状态

Confirmed（2026-12-01 用户经选项卡片选定「别名与小补口批」；
ADR-0167 已置 Accepted，可以写实现代码）

## 目标

消化审计里的 7 条候选：4 个宽度固定别名（`movsxb`/`movsxw`/`movzxb`/`movzxw`）、
2 个纯改名别名（`salx`→`shlx`、`vbcstnebf16ps`→`vbcstnebf162ps`）、
1 个真 ISA 缺口（`movsxd r32, r/m32`，`63 /r` 无 `REX.W`，仅 64 位模式）。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（GPR、`B64`、`rm8`/`rm16`）、
  `docs/syntax-v0.1.md` §9（指令覆盖与别名）
- ADR：ADR-0167（本批，**须 Accepted**）；ADR-0115（审计）、
  ADR-0031 D4（movsxd 别名）、ADR-0118 / ADR-0121（源码层别名先例）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 14 条；iced-x86 1.22 逐条解回；
  Intel SDM `MOVSX/MOVZX/MOVSXD` 形式表

## 变更级别与理由

L2：新增 6 个别名的语言可见行为，并放宽既有 `movsxd` 的 32 位目标限制
（原 `ADR-0031 D4` 只登记 `gpr64`）。既有字节、公共 API、CLI 契约、
诊断格式与生成物契约不变。按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`movsxd` 段追加 `gpr32,rm32 GPR.B64.NONE:63/r` 一行。
   - `src/lang_asm.c`：新增 6 项别名表与解析函数；在 `dispatch_insn()`
     里改写助记符/固定源宽度；`lang_is_mnemonic()` 纳入别名。
   - `src/lang_insn_tables.h`：只跑生成器。
   - `tests/unit/test_lang_asm.c`：正例/负例/高亮断言；翻转
     `asm_fail("movsxd eax, ebx")`。
   - `tests/unit/test_lang_disasm.c`：`63 C3` → `movsxd eax, ebx` 等 DecCase。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc227-*`。
   - 文档：本 ADR、ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     审计报告、`.ai/nasm-bugs.md`、本卡、交接。
2. **取向**
   - 宽度固定别名在源码层把助记符改写成基础指令，内存源缺宽度时补宽度，
     寄存器源校验宽度；不复用型 `rm8`/`rm16` 的「必须显式宽度」路径。
   - 纯改名别名直接改写助记符后走既有数据表，零新增数据行。
   - `movsxd` 32 位形式用 `GPR.B64` 限制到长模式，与 `arpl` 的 `N64` 互斥。
3. **兼容性与影响面**
   - 纯增量：既有助记符、字节、诊断码与 CLI 契约不变；唯一行为放宽是
     `movsxd eax, ebx` 由拒绝转为接受（NASM 与 SDM 一致）。
   - 生成物：形式 3519→**3520**、助记符 1704 不变、能力键 101 不变；
     `insns.dat` 4284→**4287** 行。
   - 审计：候选 39→**34**、两侧成功 1239→**1244**、未定 599 不变
     （`movsxw ax` / `movzxw ax` 两条 16 位目标留作候选，见 ADR §4）。
   - 反汇编：`63 C3` 由 `DS001`（无法匹配）转为 `movsxd eax, ebx`；
     `48 63 C3` 仍为 `movsx rax, ebx`（行序首匹配不变）。
4. **被否决的方案与理由**：见 ADR-0167 §4——数据行表达别名、补
   `r16,r/m16` 形式、纯改名也写数据行、`movsxd` 内存隐式宽度、
   复制 NASM 的 `bswap ax`/`jmpe ax` 缺陷。
5. **验证方式**
   - 期望字节来源：ADR-0167 §2（NASM 3.02 实测 + iced-x86 解码）。
   - 正例：14 条别名/`movsxd` 字节 + 高位寄存器与 `disp8` 变体。
   - 负例：宽度冲突、16 位目标、操作数个数、`bits 32` 的 `movsxd`、
     内存缺宽度词。
   - 反汇编：`63 C3`、`48 63 C3`、`bits 32` 的 `63 C3`（`arpl`）。
   - 矩阵：`tc227-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `tests/check_insn_tables.py`。
   - 审计：重新生成 + `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0167-nasm-aliases-movsxd.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-227-nasm-aliases.md`
- `tools/insns.dat`
- `src/lang_asm.c`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/nasm-bugs.md`
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得为别名复制数据行或改变反汇编输出（仍输出基础助记符）。
- 不得登记 SDM 未定义的 `MOVSX/MOVZX r16, r/m16` 形式。
- 不得复制 NASM 的 `bswap ax`/`jmpe ax` 缺陷；不得把 NASM 行为当设计标准。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- 现二进制：6 个别名报 `AS121`，`movsxd eax, ebx` 报 `AS105`。
- 矩阵 `tc227-*` 在 tatum 侧失败。

### 绿阶段

- 改 1 行数据、重新生成；在 `lang_asm.c` 落别名表与匹配前处理；
  补单测/DecCase/矩阵。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc227-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [ ] ADR-0167 置 Accepted；本卡置 Confirmed 后再写实现。
- [ ] 1 行数据与别名实现落地，生成器 `--check` 通过。
- [ ] 红阶段失败证据与绿阶段全量结果记录在交接。
- [ ] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [ ] 关键数字按实测刷新；交接记录写卡号 TC-227。

## 需要同步的文档

- [ ] `docs/adr/0167-nasm-aliases-movsxd.md`（0.1，Accepted）
- [ ] `docs/adr/README.md`（1.92→1.93）
- [ ] `docs/syntax-v0.1.md`（1.50→1.51：别名与 `movsxd` 说明）
- [x] `docs/design-insn-tables.md`（0.95→0.96：源码层别名形态记录）
- [x] `docs/plan/roadmap.md`（0.152→0.153）
- [x] `docs/development-status.md`（2.126→2.127）
- [x] `docs/development-log.md`（0.308→0.309）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（0.5→0.6，重新生成）
- [x] `.ai/nasm-bugs.md`（BUG-048：`bswap ax` / `jmpe ax`）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `tools/insns.dat`：`movsxd` 段追加 `gpr32,rm32 GPR.B64.NONE:63/r -`，
  并调整上方注释；`src/lang_insn_tables.h` 重新生成（3519→3520 形式）。
- `src/lang_asm.c`：新增 `RenameAlias` 表与 `rename_alias_lookup()`；
  `dispatch_insn()` 在数据表查找前处理 6 个别名（宽度固定别名补/校验源宽度、
  纯改名别名换基础助记符）；`lang_is_mnemonic()` 纳入别名。
- `tests/unit/test_lang_asm.c`：新增 17 条正例、14 条负例与 7 条高亮断言，
  翻转 `movsxd eax, ebx` 的旧拒绝用例；`test_lang_asm` 12710→**12771**。
- `tests/unit/test_lang_disasm.c`：新增 `63 C3`、`67 63 03` 两条 DecCase；
  `test_lang_disasm` 7751→**7763**。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc227-*` 15 条，全 `same`。
- `docs/diagnostics.md` / `src/diag_codes_table.h`：新增 3 个 `AS105`/`AS120`
  调用点，重新生成（504 码 / 883 调用点）。
- 文档：ADR-0167（新，Accepted）、ADR 索引 1.92→1.93、`syntax-v0.1.md`
  1.50→1.51、`design-insn-tables.md` 0.95→0.96、`plan/roadmap.md`
  0.152→0.153、`development-status.md` 2.126→2.127、`development-log.md`
  0.308→0.309、审计报告 0.5→0.6（重新生成）、`.ai/nasm-bugs.md` BUG-048。
- 验证：矩阵 **1278** 条（逐字节相同 **1254**、EXPECT 不符 0）；审计候选
  **34**、两侧成功 **1244**、未定 599，`--check` 一致；Debug/Release
  CTest 各 **284/284**；`check_docs`（234 份 / 4615 引用 / 167 ADR）、
  `gen_test_docs --check`、`doc_version --check` 全绿。

### 偏离项

- 预期消化 7 条候选，实际审计候选 39→**34**：`movsxw ax, bx` 与
  `movzxw ax, bx`（16 位目标）仍留候选——SDM 无 `MOVSX/MOVZX r16, r/m16`
  形式，按 ADR-0167 §4 不登记；`movsxw`/`movzxw` 的 32/64 位目标已可用。
- `docs/diagnostics.md` 为生成物，重新生成后计数由旧快照的 500 码 / 860
  调用点变为 **504 码 / 883 调用点**（含本批 3 个），状态文件同步。
- Debug 构建两次出现 `LNK1235: 损坏或无效的 COFF 符号表`（`tatum_core.lib`），
  串行重build即恢复，判为环境的瞬态产物损坏，非代码回归。
