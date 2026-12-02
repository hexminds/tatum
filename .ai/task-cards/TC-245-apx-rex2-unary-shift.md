---
card_id: TC-245
title: P21 批次十：传统一元与移位指令的 REX2 扩面
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0183, ADR-0182, ADR-0181, ADR-0177, ADR-0179, ADR-0172]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-245 传统一元与移位指令的 REX2 扩面

## 状态

Confirmed（2026-12-02 用户确认「确认开工」；ADR-0183 同时置
Accepted，可以写实现代码）。

## 目标

按 ADR-0183 D1–D6 给 56 条既有数据行加 `R2OK`，不新增形式：

- `inc`/`dec`：`gprm8`（`FE /0`、`FE /1`）与 `gprmW`（`FF /0`、
  `FF /1`）共 4 行；
- `neg`/`not`：`gprm8`/`gprmW` 的 `F6 /3`、`F7 /3`、`F6 /2`、`F7 /2`
  共 4 行；
- `shl`/`shr`/`sar`：每条 6 行（`D2`/`D3` 的 `cl`、`D0`/`D1` 的隐式 1、
  `C0`/`C1+ibu` 的 imm8），共 18 行；
- `sal`：6 行；
- `rol`/`ror`/`rcl`/`rcr`：每条 6 行，共 24 行。

验收字节见 ADR-0183 §2，`{rex2}` 与 EGPR 自动选择都必须与 NASM
3.02 逐字节一致。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0183（本批，Accepted）、ADR-0182 D6（留白）、
  ADR-0181 D6、ADR-0180 D5、ADR-0177（REX2 机制）、
  ADR-0179（同族 EVEX）、ADR-0172（EGPR 与 `AS264`）
- 取证：NASM 3.02 `-f bin` 实测
  （`temp/probe_unary_shift_rex2*.asm`，不入库）

## 变更级别与理由

L2：改变用户可见编码（上述族接受 `{rex2}` 与 EGPR，反汇编新增
map0 REX2 解码），按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：56 行加 `R2OK`（D1 表）；不新增形式。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重生成，
  不手改；预期 diff 仅 56 处 `r2ok` 位，`r2ok` 形式 130→186。
- `tests/unit/test_lang_asm.c`：新增字节正例、EGPR 自动选择、
  非 REX2 回归与负例。
- `tests/unit/test_lang_disasm.c`：新增解码与整段往返。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc245-*`。
- 文档：ADR-0183 与 ADR 索引（已建）、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。
- **预期零 C 改动**：`src/lang_asm.c` 与 `src/lang_disasm.c` 不在
  白名单内；红阶段若证明需要改，先停下补方案并请示。

### 2. 取向

- 继续把 REX2 视为前缀替换：行序、宽度规则、隐式 1 的 `D0`/`D1`
  择优、`ibu` 立即数与 `/X` 组号全部复用。
- `inc`/`dec` 的 `40+r` 短形式是 `N64`，不标；长模式 `inc ax` 走
  `FF /0`（`66 D5 00 FF C0`）。
- `sal` 与 `shl` 同编码，两条模板各自打标，行序不变。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} inc rax` | `D5 08 FF C0` |
| `{rex2} inc ax` | `66 D5 00 FF C0` |
| `{rex2} inc al` | `D5 00 FE C0` |
| `{rex2} inc qword [rax]` | `D5 08 FF 00` |
| `inc r16` / `dec r16` | `D5 18 FF C0` / `D5 18 FF C8` |
| `{rex2} dec eax` | `D5 00 FF C8` |
| `{rex2} dec al` | `D5 00 FE C8` |
| `{rex2} neg rax` / `neg ax` / `neg al` | `D5 08 F7 D8` / `66 D5 00 F7 D8` / `D5 00 F6 D8` |
| `neg r16` | `D5 18 F7 D8` |
| `{rex2} not rax` / `not ax` / `not al` | `D5 08 F7 D0` / `66 D5 00 F7 D0` / `D5 00 F6 D0` |
| `not r16` | `D5 18 F7 D0` |
| `{rex2} shl rax, cl` / `shl rax, 1` / `shl rax, 2` | `D5 08 D3 E0` / `D5 08 D1 E0` / `D5 08 C1 E0 02` |
| `{rex2} shl ax, cl` / `{rex2} shl al, 1` | `66 D5 00 D3 E0` / `D5 00 D0 E0` |
| `{rex2} shl qword [rax], 2` | `D5 08 C1 20 02` |
| `{rex2} shr word [rax], 1` | `66 D5 00 D1 28` |
| `{rex2} sar dword [rax], cl` | `D5 00 D3 38` |
| `shl r16, cl` / `shl r16, 1` / `shr r16, 3` / `sar r16, cl` | `D5 18 D3 E0` / `D5 18 D1 E0` / `D5 18 C1 E8 03` / `D5 18 D3 F8` |
| `sal r16, 2` | `D5 18 C1 E0 02` |
| `{rex2} rol eax, 2` / `{rex2} ror al, 3` | `D5 00 C1 C0 02` / `D5 00 C0 C8 03` |
| `rol r16, 1` / `ror r16, cl` | `D5 18 D1 C0` / `D5 18 D3 C8` |
| `{rex2} rcl rax, 1` / `{rex2} rcr ax, cl` | `D5 08 D1 D0` / `66 D5 00 D3 D8` |
| `rcl r16, 3` / `rcr r16, cl` | `D5 18 C1 D0 03` / `D5 18 D3 D8` |
| `{rex2} rcl qword [rax+8], 1` | `D5 08 D1 50 08` |
| `{rex2} inc byte [rsp]` | `D5 00 FE 04 24` |
| `{rex2} dec word [r12]` | `66 D5 01 FF 0C 24` |
| `inc rax`（不变） | `48 FF C0` |
| `inc ax`（不变） | `66 FF C0` |
| `shl rax, 1`（不变） | `48 D1 E0` |
| `ror al, 3`（不变） | `C0 C8 03` |

### 4. 被否决的方案与理由

- **只做一元族、移位另批**：同一条 REX2 路径，拆批只增加文档与矩阵
  改动，且 `shl`/`sal` 同编码。
- **只标部分形状**：会产生「部分形状可用」的行级例外，违背行级
  `R2OK` 的简单口径。
- **给 `40+r` 短形式打标**：`N64`，64 位不可达。
- **用 EVEX 接住 `{rex2}`**：两装饰符互斥（`AS268`）。
- **本批连 `shld`/`shrd` 或 `bt` 族**：操作数形状/映射不同，混批让
  红阶段失败层难定位。
- **复制 REX2 数据行**：见 ADR-0183 §4。

### 5. 验证方式

- **红阶段**：先加测试并看到失败；当前实测 `{rex2} inc rax` 报
  `AS267`、`inc r16` 报 `AS269`，`D5 08 FF C0` 反汇编退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；非 REX2 回归字节不变。
- **负例**：`shl qword [r16], 1` / `inc qword [r16]` → `AS264`；
  `bits 32` 的 `{rex2}` → `AS270`；`{rex2} {evex} shl rax, 1` →
  `AS268`；`{rex2} inc ah` → `AS166`；`cpu x86-64` 下显式 `{rex2}`
  → 能力缺口。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：`gen_insn_tables.py --check`、`check_insn_tables.py`、
  审计 `--check`、Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、文档门禁与 `git diff --check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物；不得手改）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0183-apx-rex2-unary-shift.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅当审计数字变化）
- `.ai/task-cards/TC-245-apx-rex2-unary-shift.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`。
- 不得改 `src/lang_asm.c` / `src/lang_disasm.c`（若红阶段证明必须改，
  先停下补方案）。
- 不得顺带改 `shld`/`shrd`、`bt` 族或 `push`/`pop` 立即数/段寄存器。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`、`test_lang_disasm.c`、
  `nasm_syntax_matrix.py` 的 `tc245-*`。
- 红阶段命令与预期失败：
  `build/bin/Debug/tatum.exe --no-config --frontend=asm --syntax nasm
  -f bin` 对 §3 正例报 `AS267`/`AS269`；反汇编 map0 REX2 字节退 `db`。
- 失败路径：§5 负例的诊断码。

## 验收

- [x] 红阶段：先写测试并看到失败（`test_lang_asm` 41、`test_lang_disasm` 40）
- [x] 绿阶段：实现后相关测试全绿（asm **13723**、disasm **9732**）
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行验证
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）
- [x] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、ADR 索引

## 实际改动 / 偏离项（完成后填写）

- `tools/insns.dat`：`$incdec` 2 行、`neg`/`not` 4 行、`$shift4` 6 行、
  `sal` 6 行、`$rot` 6 行加 `R2OK`；展开后 56 条形式，形式总数 3853 /
  助记符 1713 / 能力键 103 不变，`r2ok` 形式 130→**186**。
- `src/lang_insn_tables.h`：由生成器重生成，未手改。
- `src/lang_asm.c` / `src/lang_disasm.c`：**零改动**（与方案一致）。
- 测试：`test_lang_asm` 新增 35 正例、4 回归、6 负例；`test_lang_disasm`
  新增 39 条解码与 1 段整段往返；矩阵新增 `tc245-*` 47 条。
- 偏离项：`sal` 与 `shl` 同编码，反汇编按行序把 `D5 18 C1 E0 02` 渲染
  成 `{rex2} shl r16, 0x2`，故解码用例的期望文本用 `shl`（原方案写
  `sal`，已按实际渲染改正，往返字节不变）。
- 留白：EGPR 内存基址（`AS264`）、`shld`/`shrd`、`bt` 族。
