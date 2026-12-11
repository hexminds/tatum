---
card_id: TC-323
title: 宪章能力表现状校准与反汇编非目标修正
level: L3
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0228]
related_task: TC-322
related_inv: [INV-01]
---

# TC-323 宪章能力表现状校准与反汇编非目标修正

## 目标

- 把 `docs/01-charter.md` §2 的能力表校准到当前实现：补齐目标文件、
  链接、归档、反汇编、执行引擎、交互式前端，删掉易漂移的运行数字。
- 修正 §3 第 3 条「不做反汇编器」与 ADR-0053、`--disasm` 和
  `tatum-dbg` 的 `U` 之间的矛盾。
- 其余非目标与 §1/§4 及以后各节逐字不动。

## 依据

- ADR-0228（本批次，Accepted 后开工）
- ADR-0053 / ADR-0058（反汇编的授权范围与诊断）
- ADR-0052 / ADR-0112（交互式前端与执行引擎）
- ADR-0219～ADR-0227（链接器与归档工具的范围）
- `AGENTS.md` §6（运行数字只在 `development-status.md` 维护）

## 变更级别与理由

L3：修改 `docs/01-charter.md`。宪章是范围与定位的唯一事实源，按
`change-control.md` §1 属 L3，需 `Accepted` ADR 与 funnyddq 明确批准。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `docs/01-charter.md` §2：按能力域重写 9 行左右的表；状态只写
  「已实现」等定性词，权威文档指向 `design-*` / `adr/*`。
- `docs/01-charter.md` §3 第 3 条：改为「不做独立的通用反汇编器产品」，
  并写明限定范围（ADR-0053/0058）。
- `docs/adr/0228-charter-capability-calibration.md`（新增）与
  `docs/adr/README.md`（索引一行）。
- `docs/development-status.md`、`docs/development-log.md`、
  `.ai/sessions/`、本卡。

### 2. 取向

- 表格列维持「能力 / 当前状态 / 权威文档」三列，不引入第四列。
- 运行数字一律不写；需要数字时写「规模见 `development-status.md`」。
- 非目标修正只改第 3 条一句的限定语，不重排 §3 编号，避免下游引用
  错位。

### 3. 兼容性与影响面

- 纯文档：不改代码、生成物、CLI、诊断与测试；不需要重跑构建与 ctest
  （`testing.md` §1.1「纯文档」行）。
- `docs/07-traceability.md` 不涉及 FR/NFR，无需改动。
- 下游引用宪章 §2/§3 的行号会变化，`check_docs` 会校验链接与 ID。

### 4. 被否决的方案与理由

见 ADR-0228 §3：只补 `tatum-ar` 一行、保留并更新确切数字、删掉 §3
第 3 条、只改 §2 不碰 §3、整表重写成产品介绍。

### 5. 验证方式

- `python tests/check_docs.py`：链接、ID、引用一致。
- `python tests/doc_version.py --check`：两份受控文档各升一次版。
- 人工核对 §2 每行的权威文档真实存在且描述对应能力；§3 除第 3 条外
  逐字未变。

## 允许改动的文件（白名单）

- `docs/01-charter.md`
- `docs/adr/0228-charter-capability-calibration.md`（新增）
- `docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不改 §1、§4 及其后各节；不新增或删除非目标；不改项目定位。
- 不改代码、生成物、测试、诊断与 CLI。
- 不把助记符/形式/用例等运行数字写进宪章。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 纯文档改动，无新增测试；验证为 `check_docs.py` 与
  `doc_version.py --check` 通过，并人工比对 §3 第 1、2、4–7 条逐字未变。

## 验收

- [x] ADR-0228 状态 Accepted 且用户明确批准
- [x] §2 每行能力都能在对应权威文档找到依据
- [x] §3 仅第 3 条措辞变化，其余条目逐字未变
- [x] 受控文档升版且 `check_docs` / `doc_version --check` 通过
- [x] 提交信息含编号锚点（提交需另行授权）

## 需要同步的文档

- [x] `docs/adr/README.md`
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- §2 由 9 行改为 11 行：删除「853 助记符 / 1462 形式」「PE32+ 进行中」
  「AVX-512 门控补齐…进行中」，补齐目标文件、两类链接、`tatum-ar`、
  反汇编、执行与交互式前端、配置；规模指向 `development-status.md`。
- §3 第 3 条改为「不做独立的通用反汇编器产品」，限定为共享
  `insns.dat` 的表逆用、`--disasm` 与 `U` 转储（ADR-0053/0058）；第 1、
  2、4–7 条逐字未动。
- 验证：`check_docs`（301 文档 / 228 ADR / 6107 引用）、
  `doc_version --check`（4 份升版）、`gen_test_docs --check`、
  `gen_diag_codes --check`、`check_doc_cpu_names`、`check_insn_tables`、
  `check_lexer_dfa` 与 `check_context_budget --boot` 全部通过；纯文档，
  未重跑 ctest。
- 偏离项：无。

## 风险

- **过度改写**：宪章是 L3 契约，改得越多越容易把「定位」写成「实现
  细节」。只校准事实，不重写原则与非目标。
- **数字回流**：把「4240 形式」写回宪章会立刻开始漂移，必须只指向
  status。
- **编号错位**：§3 保持 7 条与顺序，仅改第 3 条措辞，避免其它文档按
  编号引用时失配。
