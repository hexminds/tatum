---
card_id: TC-251
title: P21 批次十六：bt 族没有 EVEX/NF 形状（关闭留白）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0189, ADR-0185, ADR-0183, ADR-0187, ADR-0177]
related_task: [P21 §17]
related_inv: [INV-01, INV-03]
---

# TC-251 `bt` 族没有 EVEX/NF 形状（关闭留白）

## 状态

Confirmed（2026-12-02 用户要求「继续开发」；ADR-0189 同时置 Accepted）。

## 目标

按 ADR-0189 D1–D4：用 Intel APX 规范证明 `bt`/`bts`/`btr`/`btc`
不在 EVEX-promoted 清单里，关闭 ADR-0183 / ADR-0185 / ADR-0187 与
`development-status.md` 中的「`bt` 族 APX EVEX/NF 形状」留白；用
单测与 NASM 对拍矩阵锁定 `AS266` 拒绝行为。不改 `insns.dat`、
`regs.dat`、`src/` 与任何生成物。

## 依据

- 规范：Intel APX Architecture Specification，355828-007US Rev 7.0，
  §3.1.5（p. 62 起）；全文检索 `BT`/`BTS`/`BTR`/`BTC`/`0F A3` 等
  0 命中。
- 现状：ADR-0185 的 REX2 字节表；`AS266` 拒绝路径。
- ADR：ADR-0189（本批，Accepted）、ADR-0183 D5、ADR-0185 D5、
  ADR-0187 D4、ADR-0177 D6。

## 变更级别与理由

L2：关闭横跨三份 Accepted ADR 的设计留白，需要新的 Accepted ADR 取代；
按 `change-control.md` §1 先立 ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `docs/adr/0189-apx-bt-no-evex-nf.md`：新建并 Accepted。
- `docs/adr/README.md`：索引行（版本 1.118）。
- `tests/unit/test_lang_asm.c`：`bt`/`bts`/`btr`/`btc` 的
  `{evex}` / `{nf}` 负例，断言 `AS266`。
- `tests/compare_nasm/nasm_syntax_matrix.py`：`tc251-*`，两侧都拒绝。
- `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、
  `docs/development-status.md`、`docs/development-log.md`：删除留白项，
  写明「`bt` 族仅 REX2（ADR-0189）」。
- 本卡与交接记录。

### 2. 取向

- **判定依据只认规范**：以 APX 规范的 EVEX-promoted 完整表为准，
  不以「NASM 尚未支持」推断形状存在。
- **现有拒绝路径不动**：`{evex}` / `{nf}` 走 `AS266`；
  `{rex2}` 走 ADR-0185 的 REX2 行（`{rex2} bt rax, rbx` =
  `D5 88 A3 D8`）。
- **测试只锁定既有行为**，不引入新诊断、不改数据表。

### 3. 兼容性与影响面

- 不改任何接受面、字节、公共 API/CLI 契约或生成物；
- 既有 REX2 字节零变化；
- Golden 与 CTest 清单不变（只增加既有单测内的断言）。

### 4. 被否决的方案与理由

- **等 NASM 支持再做**：规范已给出完整清单，等一个不会出现的形状
  没有意义。
- **自行设计 EVEX 编码**：无架构依据，违反 INV-03。
- **只改 status 不写 ADR**：留白横跨三份 Accepted ADR，必须用新的
  决策记录取代，否则 INV-01 无法收口。
- **同批处理 `xchg` 等未标 `R2OK` 的行**：扩大范围，与证伪无关。

### 5. 验证方式

- 单测：`{evex} bt rax, rbx`、`bt {nf} rax, rbx`、
  `{nf} btc rax, rbx`、`{evex} bts qword [rax], 3` 均报 `AS266`；
  `{rex2} bt rax, rbx` 仍为 `D5 88 A3 D8`（回归）。
- 矩阵：`tc251-*` 全部 `nasm_err`（NASM 3.02 同样拒绝）。
- 门禁：`check_insn_tables.py`（未改数据，仍应通过）、Debug/Release
  全量 CTest、`check_docs.py` / `gen_test_docs.py --check` /
  `doc_version.py --check` / `git diff --check`。
- **无红阶段**：本批不实现新行为，测试锁定的是当前已正确的拒绝
  行为；先跑一次确认现状，再加断言。

## 允许改动的文件（白名单）

- `docs/adr/0189-apx-bt-no-evex-nf.md` / `docs/adr/README.md`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-251-apx-bt-no-evex-nf.md` / `.ai/sessions/`

## 明确禁止

- 不得新增 `bt` 族的 EVEX 行或 EVEX 编码种类。
- 不得改 `insns.dat` / `regs.dat` / `src/` / 生成物。
- 不得把 `{evex} bt` 做成「接受但警告」。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] `AS266` 负例与 REX2 回归测试全绿
- [x] 矩阵 `tc251-*` 全部符合 `nasm_err`
- [x] 留白在三份 ADR 的取代关系与 status/syntax/design 中已写明
- [x] 未改源码、数据表与生成物
- [x] 受控文档各只升一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 需要同步的文档

- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、ADR 索引

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：新增 ADR-0189（Accepted）与索引行（1.118）；
  `test_lang_asm` 新增 5 条 `AS266` 负例与 1 条 REX2 回归；矩阵新增
  `tc251-*` 5 条（全部 `nasm_err`）；syntax §9.7、design-insn-tables、
  status、log 删除留白并同步升版。未改 `insns.dat`/`regs.dat`/`src/`/
  生成物。
- 取证：Intel APX 规范 355828-007US Rev 7.0 §3.1.5（完整提升清单）
  与全文检索均无 `BT`/`BTS`/`BTR`/`BTC`；NASM 3.02 同样拒绝
  `{evex} bt`。
- 偏离项（已记录）：本批不实现新行为，因此**没有红阶段**；先手工
  确认 `AS266`，再加回归断言。`context-map.md` 按既有惯例不重生成。
- 验证：`test_lang_asm` 14007→**14019**；矩阵 1752→**1757**
  （1693 条 NASM 通过、1668 逐字节相同、0 不符）；iced 276 例
  0 mismatch；`check_insn_tables.py` 通过；Debug/Release 各
  **284/284**、0 warning；`check_docs.py`、`gen_test_docs.py --check`、
  `doc_version.py --check` 与 `git diff --check` 全绿。
- 验收勾选：测试、矩阵、留白关闭、零源码改动、文档升版均已完成；
  未提交（等授权）。
