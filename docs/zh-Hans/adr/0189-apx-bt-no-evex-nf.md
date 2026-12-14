---
title: APX 批次十六：bt 族没有 EVEX/NF 形状（关闭留白）
adr_id: ADR-0189
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0189 APX 批次十六：`bt` 族没有 EVEX/NF 形状（关闭留白）

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  证伪对象是 ADR-0183 D5、ADR-0185 D5、
  ADR-0187 D4 与 [`development-status.md`](../development-status.md)「未开工」中的「`bt`
  族的 APX EVEX/NF 形状」）
- **日期**：2026-12-02
- **影响范围（确认后）**：ADR 索引、`tests/`、`docs/`；
  **不改** `tools/insns.dat`、`tools/regs.dat`、`src/` 与任何生成物
- **相关**：ADR-0185 D5（`bt` 族 REX2 扩面）、ADR-0183 D5、
  ADR-0187 D4、ADR-0177 D6（接受面只限 `R2OK` 行）

## 1. 背景与问题

ADR-0183 / ADR-0185 / ADR-0187 在留白清单里写了「`bt` 族的 APX EVEX/NF 形状」，
`development-status.md` 也把它列为「未开工」，
并要求「需以 SDM 为准并定逐字节判据」。这条留白一直没有证据支撑：
NASM 3.02 拒绝 `{evex} bt`，项目内也没有任何可核对的字节。

本批先回答一个前置问题：**这个形状到底存在吗？
** 如果不存在，继续把它挂在「下一步」会持续产生虚假的工作量，
也会让「与本仓拒绝行为不一致」的怀疑无法收口。

## 2. 取证

**来源**：Intel® Advanced Performance Extensions
(Intel® APX) Architecture Specification，
Document Number **355828-007US**，Revision **7.0**（July 2025）。
本机下载后转文本（`pdftotext -layout`，只用于检索，不入库）。

1. **§3.1.5 List of EVEX-Promoted Intel® APX Instructions**（p. 62 起）
   列出全部 EVEX 提升指令，并明确「下表列出**所有** EVEX-promoted Intel APX instructions」。
   表头说明 `FROM` / `ND` / `NF` / `PP` /`OPC`
   / `REG` / `MOD` / `ICLASS` / `OPERANDS`。
2. 在该表中检索 `ICLASS` 列：没有 `BT`、`BTS`、`BTR`、`BTC`。
3. 对全文做大小写不敏感的独立词检索：`\bbt\b`、`\bbts\b`、
   `\bbtr\b`、`\bbtc\b`、`0F A3`、`0F AB`、
   `0F B3`、`0F BB`、`Bit Test` 均为 **0 次命中**。
4. NASM 3.02（`-f bin`，`bits 64`）对 `{evex} bt rax, rbx`
   报 `parser: instruction expected` 一类错误，同样不接受该形状。

结论：APX 只为**一组固定清单**里的传统指令提供 EVEX 提升（含 ND/NF 等），
`bt`/`bts`/`btr`/`btc` 不在其中。
`bt` 族的 APX 支持只有 REX2 一条路径（ADR-0185 已实现并验证）。

## 3. 决策

**D1 — 确认 `bt` 族不存在 APX EVEX/NF 形状。
** 本仓不新增 `insns.dat` 行、不新增 EVEX 编码种类、
不为 `bt`/`bts`/`btr`/`btc` 添加 `{evex}` / `{nf}` 接受面。

**D2 — 维持现有拒绝行为。** `{evex} bt …`、`bt {nf} …`、
`{nf} bt …` 继续由 `AS266`（「`'{evex}'` requires
an EVEX-encoded form of `'bt'`」）拒绝；
`{rex2} bt …` 继续按 ADR-0185 的 REX2 行编码。本批不改任何源码。

**D3 — 关闭留白。** ADR-0183 D5、ADR-0185 D5、
ADR-0187 D4 与 `development-status.md`「未开工」中的「`bt` 族 APX EVEX/NF 形状」
由本 ADR 取代；`syntax-v0.1.md` §9.7 与 `design-insn-tables.md`
的留白清单同步删除该项，改为「`bt` 族仅 REX2（ADR-0189）」。

**D4 — 用测试锁定。** 在 `test_lang_asm` 增加负例，
在 NASM 对拍矩阵增加 `tc251-*`（`nasm_err`：
两侧都拒绝）。这不是实现新行为，而是防止未来误加无依据的接受面。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 按 NASM 的 `{evex}` 拒绝文案继续等 NASM 支持后再做 | 规范已经给出完整提升清单，等待一个不会出现的形状没有意义。 |
| 自行设计一条「类 EVEX」的 `bt` 编码 | 没有架构依据；产出不可在硬件上执行，违反「按 SDM/规范实现」与 INV-03。 |
| 保留留白但从「未开工」降级为「不做」而不写 ADR | 留白横跨三份 Accepted ADR，必须用新的决策记录取代，否则 INV-01 无法收口。 |
| 同时把 `xchg` 等未标 `R2OK` 的行塞进本批 | 与本批「证伪 + 锁定拒绝」无关；会把范围扩大到接受面设计。 |

## 5. 后果

**正面**

- 「`bt` 族 APX EVEX/NF」从待办清单消失，
  status / syntax / design 三处口径与规范一致；
- 拒绝行为有单测与对拍矩阵双保险，不会再被误当成缺口；
- 零代码改动，零生成物变化，回归面最小。

**负面**

- 若未来 APX 规范修订真的加入 `bt` 族，
  需要重新开 ADR 并补逐字节判据；本 ADR 的复审触发条件已写明这一点。

## 6. 复审触发条件

- Intel APX 规范的新修订把 `BT`/`BTS`/`BTR`/`BTC` 加入 EVEX-promoted
  清单；
- NASM / iced-x86 开始接受对应的 `{evex}` 形式；
- 本仓扩展 EVEX 提升清单的判定依据（例如改为以 SDM 卷 2 逐条为准）。

## 7. 依据

- 取证：Intel APX Architecture Specification，355828-007US Rev 7.0，
  §3.1.5（p. 62 起）与全文检索（本机 `temp/apx-spec.txt`，不入库）。
- 现状：ADR-0185 的 REX2 字节表；
  本仓 `AS266` 拒绝路径（`src/lang_asm.c` 的显式前缀冲突检查）。
- 关闭对象：ADR-0183 D5、ADR-0185 D5、ADR-0187 D4。
