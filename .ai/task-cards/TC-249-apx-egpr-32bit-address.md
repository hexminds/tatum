---
card_id: TC-249
title: P21 批次十四：32 位 EGPR 地址（r16d–r31d 与 0x67）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0187, ADR-0186, ADR-0185, ADR-0184, ADR-0023, ADR-0177]
related_task: [P21 §15]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-249 32 位 EGPR 地址（`r16d`–`r31d` 与 `0x67`）

## 状态

Confirmed（2026-12-02 用户要求「继续开发」；ADR-0187 同时置 Accepted，
可以写实现代码）。

## 目标

按 ADR-0187 D1–D4：在 `tools/regs.dat` 增加 `r16d`–`r31d` 并重生成
寄存器表，使 32 位 EGPR 可作内存基址/变址（`0x67` 由既有地址尺寸
判据发出），同时放开 32 位 EGPR 寄存器操作数；反汇编把这些字节解成
可重编文本。不新增形式、不新增编码种类、不新增诊断码；不改汇编器；
`r16w`/`r16b` 与 `bt` 族 APX EVEX/NF 不动。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（寄存器数据与生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0187（本批，Accepted）、ADR-0186 §5、ADR-0185 D5、
  ADR-0184 D2/D6、ADR-0023、ADR-0177 D5
- 取证：NASM 3.02 `-f bin` 实测（`bits 64`），字节表见 ADR-0187 §2

## 变更级别与理由

L2：改变用户可见编码（新增寄存器名、接受 `0x67` 下的 EGPR 地址），
按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/regs.dat`：`r16`–`r31` 之后加 16 行 `r16d`–`r31d`
  （`r16d 4 16 - apx` …），并改写注释里「NASM 拒收 r16d」的旧口径。
- `src/lang_cpu_tables.h`：重新生成（不手改）。
- `src/lang_disasm.c`：`render_reg_apx()` 增加 `width == 4` 分支，
  渲染 `r<code>d`。
- 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`（新增 `tc249-*`）。
- 文档：ADR-0187 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。

### 2. 取向

- 地址尺寸继续由操作数宽度决定（ADR-0023）：基址/变址是 4 字节寄存器
  时 `want_addr_prefix()` 为真，语句级 `0x67` 发在段前缀之后、`66` 与
  `D5` 之前；数据宽度照旧由形式决定。
- REX2 触发与 `R2OK` 过滤沿用 ADR-0177 / ADR-0184 的既有机制；
  B4/X4 取 `code & 16`，低 3 位仍在 ModRM/SIB。
- 反汇编复用 `parse_rex2()` / `decode_modrm()` / `render_mem()`；
  唯一改动是 APX 渲染函数接受宽度 4。
- `r16w`/`r16b` 不注册：长模式没有 16 位寻址，8/16 位 EGPR 操作数
  不是本批目标。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `mov eax, [r16d]` | `67 D5 10 8B 00` |
| `mov rax, [r16d]` | `67 D5 18 8B 00` |
| `mov eax, [r20d]` | `67 D5 10 8B 04 24` |
| `mov eax, [r21d]` | `67 D5 10 8B 45 00` |
| `mov eax, [r16d+r17d*2]` | `67 D5 30 8B 04 48` |
| `mov eax, [r31d]` | `67 D5 11 8B 07` |
| `mov eax, [r16d*4]` | `67 D5 20 8B 04 85 00 00 00 00` |
| `mov [r16d], eax` | `67 D5 10 89 00` |
| `mov r16d, eax` | `D5 10 89 C0` |
| `mov eax, r16d` | `D5 40 89 C0` |
| `{rex2} mov eax, [ebx]` | `67 D5 00 8B 03` |
| `bits 32` 的 `mov eax, [r16d]` | NASM 拒绝；本仓报 `AS270`（REX2 需要 64 位模式） |

### 4. 被否决的方案与理由

- **只教汇编器识别 `[r16d]`、不注册寄存器名**：词法与操作数解析共用
  寄存器表，不注册只能当符号。
- **同批注册 `r16w`/`r16b`**：长模式没有 16 位寻址；8/16 位操作数会
  扩大字节与诊断面，与本批目标无关。
- **给 32 位 EGPR 地址单开数据行**：同操作码、同操作数，只差前缀。
- **反汇编继续退 `db`**：破坏「产物可重编」的往返判据。
- **按 `adsz` 猜渲染宽度**：寄存器操作数与地址共用 `render_reg_apx()`，
  宽度已是两条路径各自的正确输入。

### 5. 验证方式

- **红阶段**：先加测试；`mov eax, [r16d]` 报 `AS012`，`67 D5 10 8B 00`
  退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；既有非 EGPR 字节不变
  （`mov eax, [ebx]` 仍 `67 8B 03`、`mov rax, [r16]` 仍 `D5 18 8B 00`）。
- **负例**：`bits 32` 的 `mov eax, [r16d]` → `AS270`；
  `cpu x86-64` 下同写法 → 能力缺口；`[r16d+r16]` 混合地址尺寸 →
  `AS049`。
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
- `docs/adr/0187-apx-egpr-32bit-address.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-249-apx-egpr-32bit-address.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_cpu_tables.h`。
- 不得注册 `r16w`/`r16b`，不得改汇编器逻辑，不得启动 `bt` 族 APX
  EVEX/NF 形状或 `{rex2}` + `{vex}`/`{evex}` 组合。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`（TC-249 正例/负例）、
  `test_lang_disasm.c`（8 条解码 + 整段往返）、`nasm_syntax_matrix.py`
  （`tc249-*`）。
- 红阶段命令与预期失败：`mov eax, [r16d]` 报 `AS012`；反汇编
  `67 D5 10 8B 00` 退 `db`。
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

- 实际改动与白名单一致：`tools/regs.dat` 新增 16 行并改写注释口径；
  `src/lang_cpu_tables.h` 重生成（寄存器 228→**244**）；`lang_disasm.c`
  的 `render_reg_apx()` 放行宽度 4；汇编器零改动。
- 测试：`test_lang_asm` 新增 24 条（21 正例 + 3 负例）；`test_lang_disasm`
  新增 11 条解码 + 1 段往返；矩阵新增 `tc249-*` 11 条（其中
  `tc249-bits32`/`tc249-mixed-addr` 两侧都拒）。
- 偏离项 1（已记录）：`bits 32` 的 `mov eax, [r16d]` 由 `AS270`
  （「'{rex2}' requires 64-bit mode」）拒收，不是能力缺口文案；已在
  ADR-0187 §2 与本文验证节同步。
- 偏离项 2（已记录）：`B8+rd id`（W=0）的文本从 `mov r16, …` 改为
  `mov r16d, …`（ADR-0180 D3 的 idz 渲染口径被本批取代），字节往返
  不变；已在 `design-insn-tables.md` 的 TC-249 段记录。
- 验证：`test_lang_asm` 13871→**13923**、`test_lang_disasm` 10257→
  **10348**；矩阵 1715→**1726**（1648 `same`、1672 条 NASM 通过、
  与 EXPECT 不符 0）；iced 276 例 0 mismatch；`check_insn_tables.py`
  通过；Debug/Release 各 **284/284**、0 warning；`check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`、
  `git diff --check` 全绿。`context-map.md` 按既有惯例不重生成
  （生成器硬编码 0.1，重生成会与 `doc_version` 冲突；导航表非事实源）。
- 验收勾选：红阶段已见失败（23 条 asm、11 条 disasm）；生成物已重生成；
  受控文档各只升一轮 `+0.1`；未提交（等授权）。
