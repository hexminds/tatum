---
title: 任务卡模板与规则
doc_id: PROCESS-TASK-CARD
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# 任务卡（Task Card）

任务卡是一次实现任务的**授权边界**：允许改什么、依据什么、方案是什么、
怎么算做完。它不是待办清单。命名 `TC-<三位序号>-<slug>.md`，存放于
`.ai/task-cards/`，永久保留。

## 1. 规则

- 绿区动作（跑检查、补测试、文档措辞、格式）可免卡；**黄区及以上
  无 `status: Confirmed` 的卡不得写实现代码**（权限分级见
  [`AGENTS.md`](../../AGENTS.md) §4，无卡不得写实现见 §2）。
- `level` 的 L0–L3 含义与判定依据见 [`change-control.md`](change-control.md) §1；卡内只记结论，
  不复述分级规则。
- 卡状态：`Draft` = 方案未定或未获授权；`Confirmed` = 已批准，可写实现
  代码；`Done` = 验收完成并归档；`Abandoned` = 放弃，须在卡末写原因与
  替代卡。
- **「设计方案」是编码前的必填项**。填不出该节，等于 DoR 未通过
  （[`definition-of-ready.md`](definition-of-ready.md) §5），不得开工。
- 一张卡原则上 **1 个模块 + 1 类改动**；跨模块改动拆卡。
- 「允许改动的文件」是白名单；越界必须在交接记录里显式说明。
- 「验收」必须引用 [`AGENTS.md`](../../AGENTS.md) §2.2 验证矩阵的对应行，不得自行降级。
- L2/L3 任务必须有 `Accepted` 状态的 ADR 编号，否则不得开工；
  卡内「设计方案」只写实现取向，不重写 ADR 的决策理由。
- 涉及生成物时，卡内列出「生成器 + 检查脚本」；只许可改源头，
  不许可改产物（ADR-0003）。
- **TDD 证据是验收项**：卡内留「红阶段命令 + 失败数」与「绿阶段命令 +
  通过数」，无证据视为未先写测试。
- 涉及受控文档时，卡内列出本轮升版的目标文件；一次任务只做一轮 `+0.1`，
  对应一次提交（[`document-versioning.md`](document-versioning.md)）。
- 实现与方案不一致时，**先改方案**（并在「偏离项」写明改动原因），
  不得按实现回填方案让两者「看起来一致」。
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
related_inv: [INV-01]
---

# TC-001 <一句话目标>

## 目标
<能被不了解上下文的人看懂：改完后哪条命令的哪段输出会变。>

## 依据
- 规范条款：`docs/syntax-v0.1.md` §x / `docs/01-charter.md` §x / INV-xx
- 设计章节：`docs/05-high-level-design.md` §x / `docs/design-insn-tables.md` §x
- ADR：<L2/L3 必须为 Accepted>
- 上游计划项：`docs/plan/roadmap.md` <任务组>

## 变更级别与理由
<按 change-control.md §1 定级，写清判定依据。>

## 设计方案（编码前必填）
1. **改动点与文件**：<每个文件改什么，一句话一个文件。>
2. **取向**：<数据结构 / 接口 / 编码路径 / 段内偏移与重定位的取向；>
   <与既有实现的关系：复用哪个模块、是否新增函数、放在哪一层。>
3. **兼容性与影响面**：<会不会改到既有字节、公共 API、CLI 契约、生成物；>
   <若会，影响哪些既有用例 / Golden。>
4. **被否决的方案与理由**：<至少一条；没有备选的方案不是方案。>
5. **验证方式**：<用例名 + 期望值来源（SDM 表号 / NASM 版本 / iced-x86 版本 / 手工推导）>。

## 允许改动的文件（白名单）
- <path>
- <path>

## 明确禁止
- <例如：不得改 `tests/test-cases.cmake` 之外的测试登记；不得手改生成物>
- <通用禁止项引用 AGENTS.md §8>

## 测试计划（先于实现填写）
- 新增/修改的测试：<文件 + 用例编号>
- 红阶段命令与预期失败：<命令 + 预期失败用例名与断言差异>
- 失败路径：<本批要覆盖的负例>

## 验收
- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2 对应行执行完整验证（写明是哪一行）
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档
- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] <设计/规范章节、`07-traceability.md` 对应行、ADR 索引>

## 实际改动 / 偏离项（完成后填写）
<改动清单、红/绿证据、升版清单、与设计方案的差异及原因、未解决问题；
无则写「无」。>
```

## 3. 与交接记录的关系

任务卡记录**授权与方案**，`.ai/sessions/` 交接记录记录**实际发生的事**。
两者不一致时，以交接记录的「偏离项」为审计起点，按
[`change-control.md`](change-control.md) §4 判断是补办 ADR 还是回滚。

交接记录必须写明本轮的卡号；没有卡号又动了实现代码，按
[`AGENTS.md`](../../AGENTS.md) §8 第 1 条处理（越权改动）。
