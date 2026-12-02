---
card_id: TC-250
title: P21 批次十五：8/16 位 EGPR 名字（r16w–r31w、r16b–r31b）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0188, ADR-0187, ADR-0177, ADR-0172, ADR-0020, ADR-0023]
related_task: [P21 §16]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-250 8/16 位 EGPR 名字（`r16w`–`r31w`、`r16b`–`r31b`）

## 状态

Confirmed（2026-12-02 用户要求「继续开发」；ADR-0188 同时置 Accepted，
可以写实现代码）。

## 目标

按 ADR-0188 D1–D4：在 `tools/regs.dat` 增加 16 个 16 位 EGPR 名字与
16 个 8 位 EGPR 名字并重生成寄存器表，使它们在既有 `R2OK` 传统行上
可作寄存器操作数；反汇编把对应 REX2 字节解成可重编文本。不新增形式、
不新增编码种类、不新增诊断码；不改汇编器；地址寄存器仍不接受 8/16
位 EGPR；`bt` 族 APX EVEX/NF 与 `{rex2}` + `{vex}`/`{evex}` 不动。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（寄存器数据与生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0188（本批，Accepted）、ADR-0187 D4、ADR-0177 D5、
  ADR-0172 D1、ADR-0020 D1、ADR-0023
- 取证：NASM 3.02 `-f bin` 实测（`bits 64`），字节表见 ADR-0188 §2

## 变更级别与理由

L2：改变用户可见编码（新增寄存器名、接受 8/16 位 REX2 操作数），
按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/regs.dat`：在 `r16d`–`r31d` 段之后加 16 行
  `r16w 2 16 - apx` … 与 16 行 `r16b 1 16 - apx` …，并同步注释口径。
- `src/lang_cpu_tables.h`：重新生成（不手改），寄存器 244→**276**。
- `src/lang_disasm.c`：`render_reg_apx()` 增加 `width == 2` 与
  `width == 1` 分支，分别渲染 `r<code>w`、`r<code>b`。
- 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`（新增 `tc250-*`）。
- 文档：ADR-0188 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。

### 2. 取向

- 宽度前缀沿用 `want_size_prefix()`（ADR-0020 D1）：宽度 2 在
  `bits 64` 发 `0x66`，发在 `D5` 之前；宽度 1 不发额外前缀。
- REX2 触发与 `R2OK` 过滤沿用 ADR-0177 / ADR-0187 的既有机制；
  payload 只在 `width == 8` 时置 W，8/16 位恒 W=0；B3/B4/R3/R4 与
  低 3 位的分工不变。
- 高 8 位冲突走既有 `AS166`（`emit_gpr_form()` 与 `build_rex()`），
  不新增诊断。
- 反汇编复用 `parse_rex2()` / `decode_modrm()` / `render_kind4()`；
  唯一改动是 APX 渲染函数接受宽度 1/2。
- 地址寄存器不放宽：`[r16w]` / `[r16b]` 继续由 `AS040` / `AS041`
  拒收。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `mov r16w, ax` | `66 D5 10 89 C0` |
| `mov ax, r16w` | `66 D5 40 89 C0` |
| `mov r16w, 1` | `66 D5 10 B8 01 00` |
| `mov r16b, al` | `D5 10 88 C0` |
| `mov al, r16b` | `D5 40 88 C0` |
| `mov r16b, 1` | `D5 10 B0 01` |
| `add r16w, ax` | `66 D5 10 01 C0` |
| `add r16b, al` | `D5 10 00 C0` |
| `inc r16w` / `inc r16b` | `66 D5 10 FF C0` / `D5 10 FE C0` |
| `mov [rax], r16w` / `mov r16w, [rax]` | `66 D5 40 89 00` / `66 D5 40 8B 00` |
| `mov [rax], r16b` / `mov r16b, [rax]` | `D5 40 88 00` / `D5 40 8A 00` |
| `mov r31w, ax` / `mov ax, r31w` | `66 D5 11 89 C7` / `66 D5 44 89 F8` |
| `mov r16w, r17w` | `66 D5 50 89 C8` |
| `mov r16w, [r16d+4]` | `67 66 D5 50 8B 40 04` |
| `mov r16b, spl` / `mov spl, r16b` | `D5 10 88 E0` / `D5 40 88 C4` |
| `lea r16w, [rax]` | `66 D5 40 8D 00` |
| `bt r16w, ax` | `66 D5 90 A3 C0` |
| `push r16w` | `66 D5 10 50` |

### 4. 被否决的方案与理由

- **只补 `r16w` 不补 `r16b`**：同一套 REX2 机制，只补一半会留下无
  理由的差异面，且反汇编往返需要两种宽度同时成立。
- **同批放开 8/16 位 EGPR 作地址寄存器**：长模式没有 16 位寻址，
  8 位从来不是地址寄存器。
- **单开数据行或新编码种类**：同操作码、同操作数，只差 `66` 与
  寄存器名；复制会改形式数并破坏行序复用。
- **反汇编继续退 `db`**：破坏「产物可重编」的往返判据。
- **按 `has66` 猜渲染宽度**：宽度由形式声明给出，按前缀猜会混入
  16 位地址等其它 `66` 场景。

### 5. 验证方式

- **红阶段**：先加测试；`mov r16w, ax` 报 `AS105`，反汇编
  `66 D5 10 89 C0` 解成 `{rex2} mov r16d, eax`（第二趟丢弃 `66`，
  往返丢字节）。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；既有非 EGPR 字节不变
  （`mov ax, bx` 仍 `66 89 D8`、`push r16` 仍 `D5 10 50`）。
- **负例**：`mov ah, r16b` / `mov r16b, ah` → `AS166`；
  `bits 32` 的 `mov r16w, ax` → `AS212`；`cpu x86-64` → 能力缺口；
  `mov [r16w], eax` → `AS040`；`mov eax, r16w` → 宽度失配。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：Debug/Release 全量 CTest、`gen_cpu_tables.py` 重生成、
  `check_insn_tables.py`、`nasm_syntax_matrix.py`、`iced_check.py`、
  文档门禁与 `git diff --check`。

## 允许改动的文件（白名单）

- `tools/regs.dat`
- `src/lang_cpu_tables.h`（生成物；不得手改）
- `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0188-apx-egpr-8bit-16bit-names.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-250-apx-egpr-8bit-16bit-names.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_cpu_tables.h`。
- 不得改汇编器逻辑，不得把 8/16 位 EGPR 作地址寄存器，不得启动
  `bt` 族 APX EVEX/NF 形状或 `{rex2}` + `{vex}`/`{evex}` 组合。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`（TC-250 正例/负例）、
  `test_lang_disasm.c`（解码 + 整段往返）、`nasm_syntax_matrix.py`
  （`tc250-*`）。
- 红阶段命令与预期失败：`mov r16w, ax` 报 `AS105`；反汇编
  `66 D5 10 89 C0` 解成 `{rex2} mov r16d, eax`（丢 `66`）。
- 失败路径：§5 负例的诊断码。

## 验收

- [x] 红阶段：先写测试并看到失败
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」一行验证（含
      重新生成 + `check_insn_tables.py` + NASM 对拍 + iced-x86 核对 +
      Debug/Release 全量 ctest）
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且每份只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、ADR 索引

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`tools/regs.dat` 新增 32 行（16 个宽度 2、
  16 个宽度 1）并改写注释；`src/lang_cpu_tables.h` 重生成（寄存器
  244→**276**）；`lang_disasm.c` 的 `render_reg_apx()` 放行宽度 2/1；
  汇编器零改动。
- 测试：`test_lang_asm` 13923→**14007**（正例 36、负例 7）；
  `test_lang_disasm` 10348→**10595**（30 条解码 + 1 段往返）；矩阵
  1726→**1752**（其中 `tc250-*` 26 条：20 `same`、5 `nasm_err`、
  1 `gap:xchg-not-r2ok`）。
- 偏离项 1（已记录）：红阶段实测与初稿不同——`mov r16w, ax` 报
  `AS105`（不是 `AS012`）；`66 D5 10 89 C0` 解成
  `{rex2} mov r16d, eax`（第二趟丢 `66`，不是退 `db`；已登记
  BUG-051）。ADR-0188 §1 与本文「验证方式」已按实测改写。
- 偏离项 2（已记录）：`xchg` 行未标 `R2OK`，NASM 接受而本仓拒收；
  矩阵登记为 `gap:xchg-not-r2ok`，不静默扩大接受面。
- 偏离项 3（已记录）：`context-map.md` 按既有惯例不重生成（生成器
  硬编码 `0.1`，重生成会与 `doc_version` 冲突；导航表非事实源）。
- 验证：`check_insn_tables.py` 通过；矩阵 0 不符；iced 276 例
  0 mismatch；Debug/Release 各 **284/284**、0 warning；
  `check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`
  与 `git diff --check` 全绿。
- 验收勾选：红阶段已见失败；生成物已重生成；受控文档各只升一轮
  `+0.1`；未提交（等授权）。
