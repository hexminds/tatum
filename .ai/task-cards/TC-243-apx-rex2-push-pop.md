---
card_id: TC-243
title: P21 批次八：传统 `push`/`pop` 的 REX2 扩面
level: L2
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0181, ADR-0180, ADR-0177, ADR-0171, ADR-0172]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-243 传统 `push`/`pop` 的 REX2 扩面

## 状态

Confirmed（2026-12-02T12:55:44+08:00 用户确认「确认开工」；
ADR-0181 同时置 Accepted，可以写实现代码）
Completed（2026-12-02 红→绿与全量验证完成，文档已收口；尚未提交）

## 目标

按 ADR-0181 D1–D6 给 8 条传统 `push`/`pop` 数据行加 `R2OK`：

- `{rex2} push rax` = `D5 00 50`、`push r16` = `D5 10 50`；
- `{rex2} push ax` = `66 D5 00 50`、`{rex2} push r8` = `D5 01 50`；
- `{rex2} push qword [rax]` = `D5 00 FF 30`、
  `{rex2} pop qword [rax]` = `D5 00 8F 00`；
- `{rex2} push word [rax]` = `66 D5 00 FF 30`、
  `{rex2} pop word [rax]` = `66 D5 00 8F 00`；
- 反汇编这些字节输出可重编文本；`pushp`/`popp`（`D5 08/09/18/19`）
  字节与文本零变化。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.6/§9.7
- ADR：ADR-0181（本批，须 Accepted）、ADR-0180 D5（留白清单）、
  ADR-0177（REX2 机制）、ADR-0171（`pushp`/`popp` 的 kind=12）、
  ADR-0172（EGPR 与 `AS264`）
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_push_rex2*.asm`，不入库）

## 变更级别与理由

L2：改变用户可见编码（`push`/`pop` 接受 `{rex2}` 与 EGPR），按
`change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：8 行加 `R2OK`（D1 表）；不新增形式。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重生成，不手改；
  预期 diff 仅 8 处 `r2ok` 位。
- `tests/unit/test_lang_asm.c`：新增 §3 字节表用例、EGPR 用例与负例
  （`push qword [r16]` → `AS264`、`{rex2} push 1` 按实测诊断码）。
- `tests/unit/test_lang_disasm.c`：新增 `D5 ... 50–5F` / `FF 30` /
  `8F 00` 的解码、往返与 db 留白用例；`D5 08 50` 仍为 `pushp rax`。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc243-*`；把
  `tc239-egpr-push-gap` 从 `gap` 翻成 `same`；`{rex2} push imm` 登记
  `gap`。
- 文档：ADR-0181 与 ADR 索引、`syntax-v0.1.md` §9.6/§9.7、
  `design-insn-tables.md`、`development-status.md`、`development-log.md`、
  本卡与交接记录。
- **预期零 C 改动**：`src/lang_asm.c` 与 `src/lang_disasm.c` 不在
  白名单内。红阶段若证明必须改 C，先停下补方案并请示，不得直接改。

### 2. 取向

- 继续把 REX2 视为前缀替换：行序、宽度规则、`/o` 与 `/N` 的发射路径
  全部复用。
- 传统 `push`/`pop` 的 REX2 恒 W=0；与 `pushp`/`popp`（W=1）以
  payload bit3 分界，kind=12 的识别条件不动。
- 反汇编恒带 `{rex2}` 前缀；EGPR 内存基址仍退 `db`（`AS264`）。
- 不把立即数、段寄存器、32 位形式混进本批。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} push rax` | `D5 00 50` |
| `{rex2} pop rax` | `D5 00 58` |
| `{rex2} push r8` | `D5 01 50` |
| `{rex2} pop r8` | `D5 01 58` |
| `{rex2} push r15` | `D5 01 57` |
| `{rex2} pop r15` | `D5 01 5F` |
| `push r16` | `D5 10 50` |
| `pop r16` | `D5 10 58` |
| `push r24` | `D5 11 50` |
| `{rex2} push ax` | `66 D5 00 50` |
| `{rex2} pop ax` | `66 D5 00 58` |
| `{rex2} push qword [rax]` | `D5 00 FF 30` |
| `{rex2} pop qword [rax]` | `D5 00 8F 00` |
| `{rex2} push word [rax]` | `66 D5 00 FF 30` |
| `{rex2} pop word [rax]` | `66 D5 00 8F 00` |
| `pushp rax`（不变） | `D5 08 50` |
| `pushp r16`（不变） | `D5 18 50` |

### 4. 被否决的方案与理由

- **复制 REX2 数据行**：见 ADR-0181 §4，形式数与生成物 diff 会扩大。
- **并进 kind=12**：见 ADR-0181 §4，W 位语义相反。
- **本批连立即数/段寄存器一起做**：见 ADR-0181 §4，属既有缺口或
  独立决策。

### 5. 验证方式

- **红阶段**（已实测）：`push r16`/`pop r16` → `AS269`；
  `{rex2} push rax` / `{rex2} push 1` → `AS267`；
  `D5 00 50`、`D5 10 50`、`D5 01 50`、`66 D5 00 FF 30` 反汇编 → `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；`pushp`/`popp` 不回归。
- **负例**：`push qword [r16]` → `AS264`；`{rex2} push 1` 按实测诊断码
  登记矩阵 `gap`；`bits 32` 的 `{rex2} push eax` → `AS270`。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：`gen_insn_tables.py --check`、`check_insn_tables.py`、
  审计 `--check`、Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、文档门禁与 `git diff --check`。

## 白名单（允许改动的文件）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物；不得手改）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0181-apx-rex2-push-pop.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅当审计数字变化）
- `.ai/task-cards/TC-243-apx-rex2-push-pop.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02）：
  - `tools/insns.dat`：8 行加 `R2OK`（`push`/`pop` 的 gpr16、gpr64、
    m16、m64）；`src/lang_insn_tables.h` 由生成器重写，形式 3853 /
    助记符 1713 不变，`r2ok` 形式 102→**110**。
  - 编码器与反汇编**零改动**：通用 REX2 分支按 D64/D16 发 W=0，
    `/o`、`FF /6`、`8F /0` 全部复用既有路径；`pushp`/`popp`（kind=12）
    的 W=1 识别条件未动。
  - `tests/unit/test_lang_asm.c`：新增 16 条正例、5 条回归与 4 条负例；
    移除 TC-239 里已转正的 `push r16` 负例。
  - `tests/unit/test_lang_disasm.c`：新增 15 条解码与 1 段整段往返；
    删除 `D5 00 50` 的 db 留白用例。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 20 条 `tc243-*`；
    `tc239-egpr-push-gap` 从 `gap` 翻成 `same`。
  - 文档：ADR-0181 / ADR 索引、`syntax-v0.1.md` §9.7、
    `design-insn-tables.md`、`development-status.md`、`development-log.md`、
    本卡与会话交接。
- 验证：
  - 红阶段：`test_lang_asm` 17 项、`test_lang_disasm` 16 项失败；
    `tc243-*` 矩阵 20 条中 16 条不符。
  - 绿阶段：`test_lang_asm` **13555**、`test_lang_disasm` **9214**；
    矩阵全量 **1578**（1533 条 NASM 通过、1507 `same`、不符 0）；
    iced 276 例 0 mismatch；审计 `--check` 一致。
  - Debug/Release CTest 各 **284/284**、0 warning；
    `gen_insn_tables.py --check` 与 `check_insn_tables.py` 通过；
    文档门禁与 `git diff --check` 通过。
- 偏离项：
  - 方案预期零 C 改动，实测成立。
  - `{rex2} push 1` 的实测诊断是 `AS105`（方案只写「形状诊断」），
    矩阵标签已按实测登记。

