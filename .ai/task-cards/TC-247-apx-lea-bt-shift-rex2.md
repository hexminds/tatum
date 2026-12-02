---
card_id: TC-247
title: P21 批次十二：lea 与 shld/shrd/bt 族的 REX2 扩面
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0185, ADR-0184, ADR-0183, ADR-0182, ADR-0177]
related_task: [P21 §13]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-247 `lea` 与 `shld`/`shrd`/`bt` 族的 REX2 扩面

## 状态

Confirmed（2026-12-02 用户要求「继续开发」；ADR-0185 同时置 Accepted，
可以写实现代码）。

## 目标

按 ADR-0185 D1–D5：给 `lea` 一行、`bt`/`bts`/`btr`/`btc` 各两行、
`shld`/`shrd` 各两行共 **13 行**加 `R2OK`，让这些形式接受 `{rex2}` 与
EGPR（r16–r31）作寄存器、内存基址/变址。不新增形式、不新增编码种类、
不新增诊断码；编码器与反汇编器不改。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0185（本批，Accepted）、ADR-0184 D6、ADR-0182 D2/D3、
  ADR-0177 D2/D4、ADR-0032 D2
- 取证：NASM 3.02 `-f bin` 实测（`temp/egpr_probe_bt*.asm`，不入库），
  字节表见 ADR-0185 §2

## 变更级别与理由

L2：改变用户可见编码（`lea`/`bt` 族/`shld`/`shrd` 接受 REX2 与 EGPR），
按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：
  - `lea gprW,memg` 加 `R2OK`；
  - `bt`/`bts`/`btr`/`btc` 的 `gprmW,gprW` 与 `gprmW,imm` 各 2 行，
    共 8 行加 `R2OK`；
  - `shld`/`shrd` 的 `gprmW,gprW,cl` 与 `gprmW,gprW,imm` 各 2 行，
    共 4 行加 `R2OK`。
- `src/lang_insn_tables.h`：重新生成（不手改），`r2ok` 188→201。
- 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`（新增 `tc247-*`；把
  `tc239-rex2-lea-gap`、`tc246-lea-gap` 转为正例并删 gap 标签）。
- 文档：ADR-0185 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。

### 2. 取向

- 继续把 REX2 视为前缀替换：低 3 位仍在 ModRM/SIB，bit4 进 payload；
  复用 `mem_analyze()` 的 `[reg*s]` 压缩与基址低 3 位=5 的 disp8 强制。
- 行级 `R2OK` 是唯一放行口径；寄存器 EGPR 与内存 EGPR 同一道门。
- `bt` 族的 `/4`–`/7`、`shld`/`shrd` 的 `cl`/imm、`lea` 的 `memg`
  宽度共享都沿用既有发射与渲染路径，不新增分支。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} lea rax, [rbx]` | `D5 08 8D 03` |
| `{rex2} lea eax, [rbx]` | `D5 00 8D 03` |
| `{rex2} lea rax, [r16]` | `D5 18 8D 00` |
| `lea rax, [r16+r17*2+8]` | `D5 38 8D 44 48 08` |
| `{rex2} lea r16, [rax]` | `D5 48 8D 00` |
| `lea r16, [r31]` | `D5 59 8D 07` |
| `{rex2} lea r16, [r16]` | `D5 58 8D 00` |
| `lea r31, [r16]` | `D5 5C 8D 38` |
| `lea eax, [r16]` | `D5 10 8D 00` |
| `lea ax, [r16]` | `66 D5 10 8D 00` |
| `{rex2} bt rax, rbx` | `D5 88 A3 D8` |
| `{rex2} bt rax, r16` | `D5 C8 A3 C0` |
| `bt r16, rax` | `D5 98 A3 C0` |
| `{rex2} bt r16, rbx` | `D5 98 A3 D8` |
| `bt r16, 3` | `D5 98 BA E0 03` |
| `bt qword [r16], 3` | `D5 98 BA 20 03` |
| `bt qword [r16], rax` | `D5 98 A3 00` |
| `bt qword [rax], r16` | `D5 C8 A3 00` |
| `bt word [r16], ax` | `66 D5 90 A3 00` |
| `bt dword [r16], eax` | `D5 90 A3 00` |
| `bt qword [r16+r17*2], rax` | `D5 B8 A3 04 48` |
| `bts qword [r16], rax` | `D5 98 AB 00` |
| `bts qword [rbx+r16*2], r16` | `D5 E8 AB 04 43` |
| `btr qword [rax], r16` | `D5 C8 B3 00` |
| `btr r16, r16` | `D5 D8 B3 C0` |
| `btc qword [r16], r16` | `D5 D8 BB 00` |
| `btc r16, 3` | `D5 98 BA F8 03` |
| `{rex2} shld rax, rbx, cl` | `D5 88 A5 D8` |
| `shld rax, r16, cl` | `D5 C8 A5 C0` |
| `shld r16, rax, cl` | `D5 98 A5 C0` |
| `shld qword [r16], rax, cl` | `D5 98 A5 00` |
| `shld qword [r16], rax, 3` | `D5 98 A4 00 03` |
| `shld rax, r16, 3` | `D5 C8 A4 C0 03` |
| `shld r16, rax, 3` | `D5 98 A4 C0 03` |
| `{rex2} shld ax, bx, 3` | `66 D5 80 A4 D8 03` |
| `{rex2} shrd rax, rbx, 3` | `D5 88 AC D8 03` |
| `shrd r16, rax, cl` | `D5 98 AD C0` |
| `shrd qword [rax], r16, cl` | `D5 C8 AD 00` |
| `shrd qword [r16], rax, 3` | `D5 98 AC 00 03` |
| `shrd rax, r16, 3` | `D5 C8 AC C0 03` |

### 4. 被否决的方案与理由

- **只做内存 EGPR**：`R2OK` 行级旗标同时放开寄存器与内存；拆开需新增
  机制，且 NASM 两者本就是同一套前缀。
- **同批做 `bt` 族的 APX EVEX/NF 形状**：涉及标志抑制语义与新编码种类，
  属独立取舍（ADR-0185 D5）。
- **同批做段寄存器 `push`/`pop`**：`FIXED` 形状与模式门控，不走 GPR 行。
- **复制 REX2 专用数据行**：同操作码、同操作数，只差前缀；复制会改
  形式数并失去行序复用。
- **反汇编继续退 `db`**：汇编器已能发出这些字节，退 `db` 会破坏
  「产物可重编」的往返判据。

### 5. 验证方式

- **红阶段**：先加测试；当前 `{rex2} lea rax, [rbx]` 报 `AS267`、
  `lea rax, [r16]` 报 `AS264`、`{rex2} bt rax, r16` 报 `AS267`、
  `D5 18 8D 00` 与 `D5 98 A3 00` 反汇编退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；非 REX2 回归字节不变。
- **负例**：`cpu x86-64` 下 `lea rax, [r16]` → 能力缺口 `AS085`；
  `bits 32` 下 `{rex2} lea eax, ebx` → `AS270`；
  `{rex2} lea rax, rbx`（寄存器源）→ 按 `memg` 形状诊断拒收；
  `lea {evex} rax, rbx` 两侧都拒（既有 `nasm_err`）。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、`check_insn_tables.py`、AST 覆盖审计、文档门禁与
  `git diff --check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物；不得手改）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0185-apx-lea-bt-shift-rex2.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅当审计数字变化）
- `.ai/task-cards/TC-247-apx-lea-bt-shift-rex2.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`。
- 不得改 `src/lang_asm.c` / `src/lang_disasm.c`（本批预期零 C 改动；
  若必须改，先改本卡方案并记录偏离项）。
- 不得顺带做段寄存器 `push`/`pop`、`bt` 族 APX EVEX/NF 形状或
  32 位 EGPR 地址。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`（TC-247 正例/负例）、
  `test_lang_disasm.c`（解码表 + 整段往返）、
  `nasm_syntax_matrix.py`（`tc247-*`，并把两条 `*-lea-gap` 转正）。
- 红阶段命令与预期失败：`tatum --frontend=asm --syntax=nasm -f bin`
  对 §3 正例报 `AS264`/`AS267`/`AS269`；反汇编 `D5 18 8D 00` 等退 `db`。
- 失败路径：§5 负例的诊断码。

## 验收

- [x] 红阶段：先写测试并看到失败（`test_lang_asm` 4 条、`test_lang_disasm`
      33 条解码失败）
- [x] 绿阶段：实现后相关测试全绿（asm 13851、disasm 10214 checks）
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

- `tools/insns.dat`：`lea gprW,memg` 一行、`bt`/`bts`/`btr`/`btc` 的
  `gprmW,gprW` 与 `gprmW,imm` 共 8 行、`shld`/`shrd` 的
  `gprmW,gprW,cl` 与 `gprmW,gprW,imm` 共 4 行加 `R2OK`；
  `src/lang_insn_tables.h` 重生成（`r2ok` 188→201，3853 形式不变）。
- `src/lang_asm.c` / `src/lang_disasm.c`：**零改动**（与方案一致）。
- 测试：`test_lang_asm.c` 新增 TC-247 正例/负例，并删除 TC-239/TC-246
  块里已转正的 `lea` 负例；`test_lang_disasm.c` 新增 33 条解码与 1 段
  整段往返；`nasm_syntax_matrix.py` 新增 `tc247-*`，把
  `tc239-rex2-lea-gap` 改名为 `tc239-rex2-lea`、
  `tc246-lea-gap` 改名为 `tc246-lea-egpr-mem` 并删除对应 gap 标签。
- 偏离项：无。
- 验证：Debug/Release 各 284/284；矩阵 1709 条（1634 `same`、1658 条
  NASM 通过、与 EXPECT 不符 0）；iced 276 例 0 mismatch；
  `check_insn_tables.py` 与文档门禁通过。
