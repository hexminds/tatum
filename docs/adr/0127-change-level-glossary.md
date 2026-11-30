---
title: 变更级别术语入表
adr_id: ADR-0127
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0127 变更级别术语入表

- **状态**：Accepted（2026-11-30，用户指令「为术语表补全变更级别说明并
  创建 ADR」）
- **日期**：2026-11-30
- **影响范围**：`docs/02-glossary.md` §3（新增术语行）、
  `docs/adr/README.md`（索引）
- **相关**：`AGENTS.md` §5（变更分级速查）、§7（术语红线）、
  `docs/process/change-control.md` §1（分级权威）、
  `docs/process/task-card.md` §1（`level` 字段入口）

## 1. 背景与问题

`L0`–`L3` 这套变更级别在 `AGENTS.md` §5、`process/change-control.md` §1、
任务卡的 `level` 字段与 `definition-of-ready.md` 第 5 项中广泛使用，但
`02-glossary.md` 没有对应条目。

`AGENTS.md` §7 要求「只能用 `docs/02-glossary.md` 里的名称」，并要求新
术语先入表。术语表缺项带来两个具体问题：

1. 读者从任务卡看到 `level: L0 | L1 | L2 | L3`，只能跳到流程文档反推
   含义，入口不完整；
2. 「变更级别」与「优先级」「风险等级」在口语中容易混用，缺少禁用词
   约束。

上一轮审计已给 `task-card.md` 补上指向 `change-control.md` §1 的入口；
本 ADR 解决术语表本身的缺项，并明确**定义归属仍在 change-control §1**，
不在术语表复制第二份分级规则。

## 2. 决策

在 `02-glossary.md` §3「工程与验证」增加一行术语：

- **术语名**：变更级别（change level），取值 `L0`–`L3`。
- **定义粒度**：每级一句范围，加上「判定见 `change-control.md` §1」的
  入口；完整触发清单、ADR 要求与确认方式只保留在 change-control §1。
- **禁止用法**：优先级、风险等级。
- **不新增或调整任何级别**，不改 `AGENTS.md` §5 速查表，不改验证矩阵。

任务卡的 `level` 字段与 `definition-of-ready.md` 第 5 项继续指向
`change-control.md` §1，术语表只承担术语索引与禁用词约束。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 把完整分级表复制进术语表 | 形成双事实源；`AGENTS.md` §6 要求每类事实只有一处权威，分级规则改动时术语表必然漂移 |
| 只在 `task-card.md` 补指针，不建术语条目 | 任务卡是模板而非术语权威；`AGENTS.md` §7 明确要求术语先入表，指针不能替代条目 |
| 用「变更等级」作为术语名 | 与 `AGENTS.md` §5、`change-control.md` §1 的既有用词不一致，会制造同义漂移 |

## 4. 后果

**正面**

- 术语表补上 `L0`–`L3`，`AGENTS.md` §7「术语以术语表为准」不再有已知
  缺口。
- 定义仍只存在于 `change-control.md` §1，不增加第二份分级规则。
- 「优先级」「风险等级」被登记为禁止用法，减少与既有概念混淆。

**负面**

- 术语表与 `change-control.md` 之间多一个指针；`check_docs.py` 只校验
  ID 与链接存在，不校验章节号语义，指针失效不会被门禁发现。
- 术语行仍是一句话复述，`change-control.md` §1 改级时必须同步复审本行。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- `change-control.md` §1 的级别名称、数量或触发范围发生变化。
- 术语表条目与 `change-control.md` §1 出现不一致。
- `AGENTS.md` §5 速查表重写，或分级不再是四级。

## 6. 依据

- `AGENTS.md` §5（变更分级速查）、§6（单一事实源）、§7（术语红线）
- `docs/process/change-control.md` §1（分级权威）
- `docs/process/task-card.md` §1（`level` 与卡状态定义入口）
- `.ai/sessions/SESSION-20261130-08.md`（术语表缺项的审计记录）
