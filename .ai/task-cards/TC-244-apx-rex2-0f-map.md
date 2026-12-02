---
card_id: TC-244
title: P21 批次九：REX2 的 M0=1 0F 映射与 test/imul/mul/div/idiv、mov cr/dr 扩面
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0182, ADR-0180, ADR-0177, ADR-0181, ADR-0172]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-244 REX2 的 M0=1 0F 映射与同族行扩面

## 状态

Confirmed（2026-12-02 用户选定「全族 20 行」与「2 操作数 `imul`
择短登记为 diff」；ADR-0182 同时置 Accepted，可以写实现代码）。
Completed（2026-12-02 红→绿与全量验证完成，文档已收口；尚未提交）。

## 目标

按 ADR-0182 D1–D7 给 20 条既有数据行加 `R2OK`，并让反汇编接受
`D5` 的 M0=1（0F 映射）字节：

- `{rex2} test rax, rbx` = `D5 08 85 D8`、`test rax, r16` =
  `D5 48 85 C0`、`{rex2} test rax, 1` = `D5 08 F7 C0 01 00 00 00`；
- `{rex2} imul rax, rbx` = `D5 88 AF C3`、`imul rax, r16` =
  `D5 98 AF C0`、`{rex2} imul rax` = `D5 08 F7 E8`；
- `{rex2} mul rax` = `D5 08 F7 E0`、`div r16` = `D5 18 F7 F0`、
  `idiv r16` = `D5 18 F7 F8`；
- `{rex2} mov cr0, rax` = `D5 80 22 C0`、`mov cr0, r16` =
  `D5 90 22 C0`、`{rex2} mov rax, cr0` = `D5 80 20 C0`；
- 反汇编这些字节输出可重编文本；非 REX2 的 `test rax, 1` =
  `48 A9 …` 等既有字节零变化。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0182（本批，Accepted）、ADR-0180 D5（留白清单）、
  ADR-0177（REX2 机制）、ADR-0181（`push`/`pop` 的 REX2）、
  ADR-0172（EGPR 与 `AS264`）
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_rex2_0f*.asm`，不入库）

## 变更级别与理由

L2：改变用户可见编码（上述族接受 `{rex2}` 与 EGPR，反汇编新增
M0=1 解码），按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：20 行加 `R2OK`（D1 表）；不新增形式。
- `tools/gen_insn_tables.py`：删除「`R2OK` 只允许 map0」的校验，
  允许 `NONE` 与 `0F` 两种映射（ADR-0182 D2）。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重生成，
  不手改；预期 diff 仅 20 处 `r2ok` 位。
- `src/lang_disasm.c`：`parse_rex2()` 接受 M0=1，置 `c->map = 1`
  与 `c->opc`；其余路径不动。
- `tests/unit/test_lang_asm.c`：新增 §3 字节表正例、EGPR 自动选择、
  非 REX2 回归与负例。
- `tests/unit/test_lang_disasm.c`：新增 M0=1 与 map0 的解码、整段
  往返与 `db` 留白用例。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc244-*`；
  `{rex2} imul rax, 1` 登记 `diff`。
- 文档：ADR-0182 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`（若计数变化）、`development-status.md`、
  `development-log.md`、本卡与交接记录。
- **预期 C 改动仅反汇编一处**：`src/lang_asm.c` 不在白名单内；
  红阶段若证明编码器需要改，先停下补方案并请示。生成器只删一条
  ADR-0177 时代的防御校验（D2）。

### 2. 取向

- 继续把 REX2 视为前缀替换：行序、宽度规则、立即数择优与
  `/r`、`/s`、`/N`、`/o` 的发射路径全部复用。
- M0=1 只在反汇编多一条「map=1、无 0F 字节」的判定；编码器按
  `f->map != 0` 早已发 M0。
- `test` 的 `A8`/`A9` 保持非 REX2，让 `F6/0`/`F7/0` 接住 REX2，
  与 NASM 字节一致。
- `mov cr/dr` 只开 `gpr64` 四条，W=0；`gpr32` 的 `N64` 行不标。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} test rax, rbx` | `D5 08 85 D8` |
| `test rax, r16` | `D5 48 85 C0` |
| `{rex2} test al, 1` | `D5 00 F6 C0 01` |
| `{rex2} test rax, 1` | `D5 08 F7 C0 01 00 00 00` |
| `{rex2} test ax, 1` | `66 D5 00 F7 C0 01 00` |
| `{rex2} test qword [rax], 1` | `D5 08 F7 00 01 00 00 00` |
| `{rex2} imul rax, rbx` | `D5 88 AF C3` |
| `imul rax, r16` | `D5 98 AF C0` |
| `imul r16, rax` | `D5 C8 AF C0` |
| `{rex2} imul r16, r17` | `D5 D8 AF C1` |
| `{rex2} imul ax, bx` | `66 D5 80 AF C3` |
| `{rex2} imul rax, qword [rbx]` | `D5 88 AF 03` |
| `{rex2} imul rax` | `D5 08 F7 E8` |
| `{rex2} imul r16, 0x1234` | `D5 58 69 C0 34 12 00 00` |
| `{rex2} imul rax, 1`（diff） | NASM `D5 08 6B C0 01`；tatum 既有择短差异 |
| `{rex2} mul rax` | `D5 08 F7 E0` |
| `mul r16` | `D5 18 F7 E0` |
| `{rex2} div r16` | `D5 18 F7 F0` |
| `{rex2} idiv r16` | `D5 18 F7 F8` |
| `{rex2} mov cr0, rax` | `D5 80 22 C0` |
| `mov cr0, r16` | `D5 90 22 C0` |
| `{rex2} mov rax, cr0` | `D5 80 20 C0` |
| `{rex2} mov r16, cr0` | `D5 90 20 C0` |
| `{rex2} mov dr0, rax` | `D5 80 23 C0` |
| `test rax, 1`（不变） | `48 A9 01 00 00 00` |
| `imul rax, rbx`（不变） | `48 0F AF C3` |
| `mov cr0, rax`（不变） | `0F 22 C0` |

### 4. 被否决的方案与理由

- **复制 REX2 数据行**：见 ADR-0182 §4，形式数与生成物 diff 会扩大。
- **只开 M0=1 的 6 行**：见 ADR-0182 §4，同族拆批成本高。
- **给 `test` 累加器行也标 `R2OK`**：与 NASM 的 REX2 字节不同。
- **给 `gpr32,cr/dr` 标 `R2OK`**：`N64` 行在 64 位模式不可达。
- **本批修复 `imul` 的 `6B` 择短**：改既有非 REX2 字节，独立取舍。

### 5. 验证方式

- **红阶段**：先加测试并看到失败；`AS267`/`AS269` 现状、
  `D5 88 AF C3` / `D5 80 22 C0` 反汇编退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；非 REX2 回归字节不变。
- **负例**：`test r16, [rax]` / `imul rax, [r16]` → `AS264`；
  `bits 32` 的 `{rex2}` → `AS270`；`{rex2}` + `{evex}` → `AS268`。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：`gen_insn_tables.py --check`、`check_insn_tables.py`、
  审计 `--check`、Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、文档门禁与 `git diff --check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `tools/gen_insn_tables.py`（仅删除 `R2OK` 的 map0 限制）
- `src/lang_insn_tables.h`（生成物；不得手改）
- `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0182-apx-rex2-0f-map-families.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅当审计数字变化）
- `.ai/task-cards/TC-244-apx-rex2-0f-map.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`。
- 不得改 `src/lang_asm.c`（若红阶段证明必须改，先停下补方案）。
- 不得顺带修复 2 操作数 `imul` 的择短（D7）。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`、`test_lang_disasm.c`、
  `nasm_syntax_matrix.py` 的 `tc244-*`。
- 红阶段命令与预期失败：
  `build/bin/Debug/tatum.exe --no-config --frontend=asm --syntax nasm
  -f bin` 对 §3 正例报 `AS267`/`AS269`；反汇编 M0=1 字节退 `db`。
- 失败路径：§5 负例的诊断码。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行验证
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、ADR 索引

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02）：
  - `tools/insns.dat`：20 行加 `R2OK`（`test` 4 行、`imul` 6 行、
    `mul` 2 行、`div` 2 行、`idiv` 2 行、`mov cr/dr` 的 4 条 gpr64 行）；
    `src/lang_insn_tables.h` 由生成器重写，形式 3853 / 助记符 1713 不变，
    `r2ok` 形式 110→**130**。
  - `tools/gen_insn_tables.py`：按修订后的 D2 删除「`R2OK` 只允许 map0」
    的防御校验，允许 `NONE` 与 `0F` 两种映射。
  - `src/lang_disasm.c`：`parse_rex2()` 接受 M0=1，`c->map = 1`、
    `c->opc` 取 payload 后的操作码；`src/lang_asm.c` 零改动。
  - `tests/unit/test_lang_asm.c`：新增 25 条正例、5 条回归与 5 条负例。
  - `tests/unit/test_lang_disasm.c`：新增 25 条解码、1 段整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 29 条 `tc244-*`；
    `tc244-imul2-imm-diff` 登记 `diff`。
  - 文档：ADR-0182 / ADR 索引、`syntax-v0.1.md` §9.7、
    `design-insn-tables.md`、`development-status.md`、
    `development-log.md`、本卡与会话交接。
- 验证：
  - 红阶段：`test_lang_asm` 27 项、`test_lang_disasm` 26 项失败。
  - 绿阶段：`test_lang_asm` **13625**、`test_lang_disasm` **9416**；
    矩阵全量 **1607**（1562 条 NASM 通过、1534 `same`、不符 0，
    `tc244-imul2-imm-diff` 按 `diff` 通过）；iced 276 例 0 mismatch；
    审计 `--check` 一致。
  - `gen_insn_tables.py --check`、`check_insn_tables.py` 通过；
    Debug/Release CTest 各 **284/284**、0 warning。
- 偏离项：
  - 方案最初写「编码器零改动、生成器不动」；红阶段被生成器的
    「`R2OK` 只允许 map0」拦下。按流程先改 ADR D2 与卡内方案/白名单，
    再删除该防御校验，属方案修订而非事后回填。
  - 反汇编 `D5 58 69 C0 …` 的行序先命中三操作数 `69` 行，文本是
    `{rex2} imul r16, r16, 0x1234`（与非 REX2 的既有渲染一致），
    测试按实际文本登记；往返字节不变。
  - `{rex2} {evex} test` 由 `{evex}` 的形状检查先拒（`test` 无 EVEX
    形式），测试改为只断言拒收；AS268 的冲突语义仍由 TC-239 的
    `add` 用例覆盖。
