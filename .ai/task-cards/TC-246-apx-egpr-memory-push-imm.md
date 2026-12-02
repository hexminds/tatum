---
card_id: TC-246
title: P21 批次十一：EGPR 内存基址/变址与 push 立即数
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0184, ADR-0183, ADR-0177, ADR-0172, ADR-0181, ADR-0182]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-246 EGPR 内存基址/变址与 push 立即数

## 状态

Confirmed（2026-12-02 用户要求「继续按 ADR-0183 D5 推进 EGPR 内存基址和
push/pop 立即数支持」；ADR-0184 同时置 Accepted，可以写实现代码）。

## 目标

按 ADR-0184 D1–D6：

1. 让已标 `R2OK` 的传统 GPR 形式接受 EGPR（r16–r31）作内存基址/变址，
   删除入口的 `AS264` 拦截；
2. 给 `push imm` 的 `6A/n+ibs` 与 `68/n+iz` 两行加 `R2OK`；
3. 反汇编接受 map0 REX2 的 B4/X4 内存基址/变址并渲染 r16–r31。

不新增形式、不新增编码种类、不新增诊断码；`lea`、`shld`/`shrd`、
`bt` 族与段寄存器继续留白。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0184（本批，Accepted）、ADR-0183 D5、ADR-0177、
  ADR-0172 D7、ADR-0032 D2
- 取证：NASM 3.02 `-f bin` 实测（`temp/egpr_probe_*.asm`，不入库），
  字节表见 ADR-0184 §2

## 变更级别与理由

L2：改变用户可见编码（EGPR 可作内存基址/变址、`{rex2} push imm`），
且改汇编器与反汇编器核心路径，按 `change-control.md` §1 必须有
Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm.c`：
  a. `dispatch_insn()` 的 `AS264` 入口循环改为对内存基址/变址里的
     EGPR 调 `reg_cpu_allows()`（APX 能力门控），不再直接拒绝；
  b. `egpr_operand()` 增补内存基址/变址（供匹配阶段的跳过与诊断）；
  c. 匹配阶段新增「内存 EGPR 只放行 kind 4 且 `r2ok`」过滤；
  d. `emit_gpr_form()` 的 EGPR 检测扩到内存基址/变址，payload 追加
     `0x10`（B4）与 `0x20`（X4）。
- `tools/insns.dat`：`push imm` 的 `6A` 与 `68` 两行加 `R2OK`。
- `src/lang_insn_tables.h`：重新生成（不手改）。
- `src/lang_disasm.c`：
  a. `Ctx` 增 `mem_base4`/`mem_index4`，`parse_rex2()` 从 payload
     bit4/bit5 取值；
  b. `decode_modrm()` 在基址/变址上补 bit4，变址低 3 位=4 时按
     `mem_index4` 判定；`mod=00 rm=101 + B4` 与 SIB base=101 + B4
     拒解；
  c. 删除 `render_form()` 里 `payload & 0x30` 的整段拒绝；
  d. `render_mem()` 在 REX2 上下文用 `render_reg_apx()`。
- 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`（新增 `tc246-*`，删除已转正
  的 `*-egpr-mem-gap` / `tc243-push-imm-rex2-gap` 标签）。
- 文档：ADR-0184 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。

### 2. 取向

- 继续把 REX2 视为前缀替换：低 3 位仍在 ModRM/SIB，bit4 进 payload。
- 复用 `mem_analyze()` 的 `[reg*s]` 地址压缩与基址低 3 位=5 的
  disp8 强制；不复用 EVEX 的内存路径。
- 行级 `R2OK` 仍是唯一放行口径；内存 EGPR 与寄存器 EGPR 同一道门。
- `push imm` 不新增形式；W 由既有宽度推导自然为 0。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} mov rax, [r16]` | `D5 18 8B 00` |
| `{rex2} mov rax, [r17]` | `D5 18 8B 01` |
| `{rex2} mov rax, [r20]` | `D5 18 8B 04 24` |
| `{rex2} mov rax, [r21]` | `D5 18 8B 45 00` |
| `{rex2} mov rax, [r16+8]` | `D5 18 8B 40 08` |
| `{rex2} mov rax, [r16+r17*2]` | `D5 38 8B 04 48` |
| `{rex2} mov rax, [r16+r20*2]` | `D5 38 8B 04 60` |
| `{rex2} mov rax, [rbx+r16*2]` | `D5 28 8B 04 43` |
| `{rex2} mov rax, [r16+r21*4+0x1234]` | `D5 38 8B 84 A8 34 12 00 00` |
| `{rex2} mov [r16], rax` | `D5 18 89 00` |
| `{rex2} mov qword [r16], 1` | `D5 18 C7 00 01 00 00 00` |
| `{rex2} inc qword [r16]` | `D5 18 FF 00` |
| `{rex2} shl qword [r16], 1` | `D5 18 D1 20` |
| `{rex2} push qword [r16]` | `D5 10 FF 30` |
| `{rex2} pop qword [r16]` | `D5 10 8F 00` |
| `{rex2} imul rax, [r16]` | `D5 98 AF 00` |
| `{rex2} test [r16], rax` | `D5 18 85 00` |
| `{rex2} mov rax, [r16*2]` | `D5 38 8B 04 00` |
| `{rex2} mov rax, [r16*4]` | `D5 28 8B 04 85 00 00 00 00` |
| `{rex2} mov rax, [r31]` | `D5 19 8B 07` |
| `{rex2} push 1` / `push {rex2} 1` | `D5 00 6A 01` |
| `{rex2} push 0x7f` | `D5 00 6A 7F` |
| `{rex2} push 0x80` | `D5 00 68 80 00 00 00` |
| `{rex2} push 0x1234` | `D5 00 68 34 12 00 00` |
| `{rex2} push 0xffffffff` | `D5 00 6A FF` |
| `mov rax, [rbx]`（不变） | `48 8B 03` |
| `push 1`（不变） | `6A 01` |

### 4. 被否决的方案与理由

- **只做基址、不做变址**：B4/X4 同一套位，拆开会让 `[r16+r17*2]`
  报错而 `[r16]` 可用，矩阵要按位拆标签。
- **用 EVEX 接住 EGPR 内存**：EVEX 内存基址只有 3 位，无法表达 bit4。
- **顺带给 `lea`/`shld`/`shrd`/`bt` 标 `R2OK`**：各自操作数形状与
  映射不同，混批让红阶段失败层难定位（沿用 ADR-0183 D5 的拆批口径）。
- **`push imm` 复制 REX2 专用行**：同操作码、同立即数，只差前缀；
  复制会改形式数并失去行序复用。
- **反汇编继续对 B4/X4 退 `db`**：汇编器已能发出这些字节，退 `db`
  会破坏「产物可重编」的往返判据。

### 5. 验证方式

- **红阶段**：先加测试；当前 `{rex2} mov rax, [r16]` 报 `AS264`，
  `{rex2} push 1` 报 `AS105`，`D5 18 8B 00` 反汇编退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；非 REX2 回归字节不变。
- **负例**：`lea rax, [r16]` → `AS264`（形式未标 `R2OK`，无 B4/X4）；
  `cpu x86-64` 下 `mov rax, [r16]` → 能力缺口；`{rex2}` + `bits 32`
  → `AS270`；`mov rax, [r16]` 不得静默截断成 `[rax]`。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、`check_insn_tables.py`、文档门禁与 `git diff --check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物；不得手改）
- `src/lang_asm.c` / `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0184-apx-egpr-memory-push-imm.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅当审计数字变化）
- `.ai/task-cards/TC-246-apx-egpr-memory-push-imm.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`。
- 不得顺带改 `lea`、`shld`/`shrd`、`bt` 族或段寄存器 `push`/`pop`。
- 不得删除诊断码 `AS264` 的定义（保留为历史码）。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`、`test_lang_disasm.c`、
  `nasm_syntax_matrix.py` 的 `tc246-*`。
- 红阶段命令与预期失败：`tatum --frontend=asm --syntax nasm -f bin`
  对 §3 正例报 `AS264`/`AS105`；反汇编 `D5 18 8B 00` 退 `db`。
- 失败路径：§5 负例的诊断码。

## 验收

- [x] 红阶段：先写测试并看到失败（`test_lang_asm` 37 条、`test_lang_disasm` 26 条）
- [x] 绿阶段：实现后相关测试全绿（asm 13785、disasm 9946 checks）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」与
      「指令数据行/编码表」两行验证
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）
- [x] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、ADR 索引

## 实际改动 / 偏离项（完成后填写）

- `tools/insns.dat`：`push imm` 的 `6A/n+ibs` 与 `68/n+iz` 两行加
  `R2OK`；`src/lang_insn_tables.h` 重生成（`r2ok` 186→188，3853 形式
  不变）。
- `src/lang_asm.c`：入口 `AS264` 拦截改为内存 EGPR 的 `reg_cpu_allows()`
  门控；`mem_egpr_reg()` 供匹配过滤与诊断；匹配阶段只放行 kind 4 且
  `r2ok` 的内存 EGPR；`emit_gpr_form()` 的 EGPR 检测扩到内存，payload
  按 `code & 8`/`code & 16` 发 B3/X3/B4/X4。
- `src/lang_disasm.c`：`Ctx` 增 `mem_base4`/`mem_index4`，
  `parse_rex2()`/`decode_modrm()` 解 B4/X4 并拒解无法重编的
  `mod=00 rm=101+B4` / SIB base=101+B4；`render_mem()` 在 REX2 下用
  `render_reg_apx()`；删除 `payload & 0x30` 的整段拒绝。
- 测试：`test_lang_asm.c` 转正 TC-239/240/242/243/244/245 的 EGPR 内存
  负例并新增 TC-246 正例/负例；`test_lang_disasm.c` 新增 TC-246 解码与
  整段往返；`nasm_syntax_matrix.py` 新增 `tc246-*` 并删除已转正的 gap。
- **偏离 1**：`lea rax, [r16]` 等未标 `R2OK` 的内存 EGPR 仍发 `AS264`
  而不是 `AS269`——诊断门禁要求每个码都有调用点，`AS264` 不能成为
  「未使用」的保留码；语义仍是「EGPR 不能作该形式的内存基址/变址」。
  ADR-0184 D1/§5 与本文 §5 已同步。
- **偏离 2**：`test rax, [r16]` 本身不是 tatum 支持的操作数顺序（只接受
  `rm, reg`），原负例无法直接转正；TC-244 改测 `test [r16], rax`，矩阵
  中该例改名为 `tc244-test-reg-mem-gap` 并注明与 EGPR 无关。
- 验证：Debug/Release 各 284/284；矩阵 1685 条（与 EXPECT 不符 0）；
  iced 276 例 0 mismatch；`check_insn_tables.py`、审计与文档门禁通过。
