---
card_id: TC-248
title: P21 批次十三：push/pop 段寄存器（fs/gs）的 REX2 支持
level: L2
status: Done
owner: funnyddq
created: 2026-12-02
completed: 2026-12-02
related_adr: [ADR-0186, ADR-0185, ADR-0182, ADR-0181, ADR-0177, ADR-0017]
related_task: [P21 §14]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-248 `push`/`pop` 段寄存器（fs/gs）的 REX2 支持

## 状态

Confirmed（2026-12-02 用户要求「继续开发」；ADR-0186 同时置 Accepted，
可以写实现代码）。

## 目标

按 ADR-0186 D1–D4：给 `push fs`/`push gs`/`pop fs`/`pop gs` 四行加 `R2OK`，让这些 FIXED 形式接受 `{rex2}`，发出 `D5 80 A0/A8/A1/A9`；反汇编把这些字节解成可重编文本。不新增形式、不新增编码种类、不新增诊断码；es/cs/ss/ds 不动。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（FIXED 规格、`R2OK`、生成物）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0186（本批，Accepted）、ADR-0185 D5、ADR-0182 D2/D3、
  ADR-0181、ADR-0177 D2/D4、ADR-0017
- 取证：NASM 3.02 `-f bin` 实测（`bits 64`），字节表见 ADR-0186 §2

## 变更级别与理由

L2：改变用户可见编码（段寄存器 push/pop 接受 REX2），按
`change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：`push fs`/`push gs`/`pop fs`/`pop gs` 四行的编码
  规格改为 `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`。
- `tools/gen_insn_tables.py`：`ENC_FIXED_RE` 前缀组加入 `R2OK`；FIXED
  分支置 `r2ok`；校验 `R2OK` 固定字节以操作码开头；更新
  `InsnForm.r2ok` 注释。
- `src/lang_insn_tables.h`：重新生成（不手改），`r2ok` 201→205。
- `src/lang_asm.c`：`kind == 2` 发射块加 REX2 分支。
- `src/lang_disasm.c`：`render_kind2()` 接受 REX2 并校验 payload。
- 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`（新增 `tc248-*`）。
- 文档：ADR-0186 与 ADR 索引、`syntax-v0.1.md` §9.7、
  `design-insn-tables.md`、`development-status.md`、
  `development-log.md`、本卡与交接记录。

### 2. 取向

- 继续把 REX2 视为前缀替换：`66`（若有）在 `D5` 之前；0F 映射由 payload 的 M0 位表达；W/R/X/B 全 0；固定字节流跳过开头的 `0F`。
- 行级 `R2OK` 是唯一放行口径；`{rex2}` 预检与匹配过滤沿用 ADR-0177 的既有机制，不给 FIXED 另开旁路。
- 反汇编复用 `parse_rex2()` 与 `fixed_split()`；只加 payload 校验与
  `{rex2} ` 文本前缀。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} push fs` | `D5 80 A0` |
| `{rex2} pop fs` | `D5 80 A1` |
| `{rex2} push gs` | `D5 80 A8` |
| `{rex2} pop gs` | `D5 80 A9` |
| `{rex2} push es` | NASM 拒绝（64 位与 32 位） |

### 4. 被否决的方案与理由

- **给 es/cs/ss/ds 也标 `R2OK`**：长模式不可用，NASM 也拒绝。
- **复制 REX2 专用数据行**：同操作码、同操作数，只差前缀；复制会改形式数并失去行序复用。
- **手改生成头文件**：违反 INV-02。
- **反汇编继续退 `db`**：破坏「产物可重编」的往返判据。
- **为 FIXED 另造 REX2 旗标**：语义与 GPR 的 `R2OK` 相同，另造只扩大
  分支面。

### 5. 验证方式

- **红阶段**：先加测试；`{rex2} push fs` 报 `AS105`，`D5 80 A0` 退 `db`。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；非 REX2 回归字节不变
  （`push fs` = `0F A0`、`pop gs` = `0F A9`）。
- **负例**：`bits 32` 下 `{rex2} push fs` → `AS270`；
  `cpu x86-64` 下 `{rex2} push fs` → APX 能力缺口；`{rex2} push es`
  → 拒收；`D5 88 A0`（W=1）反汇编不得成为 `{rex2} push fs`。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致。
- **门禁**：Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、`check_insn_tables.py`、文档门禁与
  `git diff --check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（生成物；不得手改）
- `src/lang_asm.c` / `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0186-apx-rex2-segment-push-pop.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-248-apx-rex2-segment-push-pop.md` / `.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`。
- 不得顺带给 es/cs/ss/ds 加 `R2OK`，不得启动 32 位 EGPR 地址或
  `bt` 族 APX EVEX/NF 形状。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c`（TC-248 正例/负例）、
  `test_lang_disasm.c`（4 条解码 + 1 条负例 + 整段往返）、
  `nasm_syntax_matrix.py`（`tc248-*`）。
- 红阶段命令与预期失败：`{rex2} push fs` 报 `AS105`；反汇编
  `D5 80 A0` 退 `db`。
- 失败路径：§5 负例的诊断码。

## 验收

- [x] 红阶段：先写测试并看到失败（asm 5 条、disasm 5 条）
- [x] 绿阶段：实现后相关测试全绿（asm 13871、disasm 10257 checks）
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

- `tools/insns.dat`：`push fs`/`push gs`/`pop fs`/`pop gs` 四行改为
  `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`；`src/lang_insn_tables.h` 重生成
  （`r2ok` 201→205，3853 形式 / 1713 助记符不变）。
- `tools/gen_insn_tables.py`：`ENC_FIXED_RE` 支持 `R2OK`，FIXED 分支置
  `r2ok` 并校验固定字节以操作码开头；`InsnForm.r2ok` 注释扩为
  kind=4/2。
- `src/lang_asm.c`：`kind == 2` 发射块加 REX2 分支（`D5 <payload>`，
  `0F` 映射 payload=0x80 并跳过该字节）。
- `src/lang_disasm.c`：`render_kind2()` 允许合成 REX、校验 payload、
  文本前补 `{rex2} `。
- 测试：`test_lang_asm.c` 新增 TC-248 正例/负例；`test_lang_disasm.c`
  新增 4 条解码 + `D5 88 A0` 负例 + 整段往返；`nasm_syntax_matrix.py`
  新增 `tc248-*` 6 条。
- 偏离项：无。
- 验证：Debug/Release 各 284/284；矩阵 1715 条（1639 `same`、1663 条
  NASM 通过、与 EXPECT 不符 0）；iced 276 例 0 mismatch；
  `check_insn_tables.py` 与文档门禁通过。
