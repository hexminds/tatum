---
title: 任务卡模板与规则
doc_id: PROCESS-TASK-CARD
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-15
source_of_truth: false
---

# 任务卡（Task Card）

任务卡是一次实现任务的**授权边界**：允许改什么、依据什么、怎么算做完。
它不是待办清单。命名 `TC-<三位序号>-<slug>.md`，存放于 `.ai/task-cards/`，
永久保留。

## 1. 规则

- 绿区动作（跑检查、补测试、文档措辞）可免卡；**黄区及以上无卡不开工**。
- 一张卡原则上 **1 个模块 + 1 类改动**；跨模块改动拆卡。
- 「允许改动的文件」是白名单；越界必须在交接记录里显式说明。
- 「验收」必须引用 `AGENTS.md` §6.1 对应行的验证矩阵，不得自行降级。
- L2/L3 任务必须有 `Accepted` 状态的 ADR 编号，否则不得开工。
- 涉及生成物时，卡内列出「生成器 + 检查脚本」；只许可改源头，不许可
  改产物（ADR-0003）。
- 收口时在卡末填「实际改动 / 偏离项」，与交接记录互相印证。

## 2. 模板

```markdown
---
card_id: TC-001
title: <一句话目标>
level: L0 | L1 | L2 | L3
status: Draft | Confirmed | Done | Abandoned
owner: funnyddq
created: YYYY-MM-DD
related_adr: [ADR-NNNN]
related_task: [B2.5 / C3 / ...]
---

# TC-001 <一句话目标>

## 目标
<能被不了解上下文的人看懂。>

## 依据
- 规范条款：`docs/syntax-v0.1.md` §x / `AGENTS.md` §x
- 设计章节：`docs/design-insn-tables.md` §x
- ADR：<L2/L3 必须为 Accepted>
- 上游计划项：`docs/development-plan.md` <任务组>

## 变更级别与理由
<按 change-control.md §1 定级，写清判定依据。>

## 允许改动的文件（白名单）
- <path>
- <path>

## 明确禁止
- <例如：不得改 `docs/test-cases.cmake` 之外的测试登记；不得手改生成物>
- <通用禁止项引用 AGENTS.md 红线>

## 实现要点
<步骤与设计要点，不写大段代码。>

## 测试计划（先于实现填写）
- 新增/修改的测试：<文件 + 用例编号>
- 期望值来源：<NASM 版本 / iced-x86 版本 / 手工推导 / 既有 Golden>
- 失败路径：<本批要覆盖的负例>

## 验收
- [ ] 按 `AGENTS.md` §6.1 对应行执行（写明是哪一行）
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 实际改动 / 偏离项（完成后填写）
<改动清单、测试结果、偏离项、未解决问题；无则写「无」。>
```

## 3. 与交接记录的关系

任务卡记录**授权**，`.ai/sessions/` 交接记录记录**实际发生的事**。
两者不一致时，以交接记录的「偏离项」为审计起点，按
`change-control.md` §4 判断是补办 ADR 还是回滚。
