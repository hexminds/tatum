---
title: 变更控制
doc_id: PROCESS-CHANGE-CONTROL
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: true
---

# 变更控制

## 1. 变更分级

| 级别 | 触发 | ADR | 确认 |
| --- | --- | --- | --- |
| **L0** | 修 bug（符合既有定义）、注释、格式、补测试、文档措辞 | 否 | 无需 |
| **L1** | 内部实现细节、`insns.dat` 第一层纯数据行、局部重构不改契约、计划内任务顺序调整 | 否（任务卡即可） | 任务卡 |
| **L2** | 语言可见行为、公共 API/CLI 契约、新编码种类、生成物契约、新增运行时依赖、验证矩阵调整 | **必需** | 任务卡 + ADR |
| **L3** | [`AGENTS.md`](../../AGENTS.md) 红线、架构不变量、项目定位与非目标、文档框架本身 | **必需** | ADR + funnyddq 明确批准 |

判断不清按高一级。L2 的具体触发清单见
[`../adr/README.md`](../adr/README.md) §1。

## 2. 分级与验证矩阵的对应

变更级别决定「要不要 ADR 与任务卡」，
[`../testing.md`](../testing.md) §1.1 决定「跑哪些验证」。
两者独立，不要混用：

| 变更内容 | 级别 | 必做验证（[`../testing.md`](../testing.md) §1.1 行） |
| --- | --- | --- |
| 文档措辞、新增章节（不涉生成物） | L0/L1 | 纯文档行：`check_docs.py` + 相关文档检查 |
| 第一层指令数据行 | L1 | 指令数据行：重新生成 + `check_insn_tables.py` + NASM/iced 核对 + 完整 ctest |
| 词法 DFA / 语料 / 生成器 | L2 | 词法 DFA 行：`check_lexer_dfa.py` + C/JS 差分 + Golden |
| 编码器 / 词法 / 解析器 / 执行器核心代码 | L2 | 核心代码行：先写失败测试 + 模块测试 + 完整 ctest |
| CLI 选项 / 诊断 / 退出码 | L2 | CLI 行：成功与失败路径 Golden + 契约测试 + 文档同步 |
| 新增/修改 CTest 用例 | L1 | 测试登记行：更新 `tests/test-cases.cmake` + 重新生成 [`docs/test-cases.md`](../test-cases.md) |
| 配置项 / 默认值 | L2 | 配置行：`--show-config` Golden + 优先级测试 + 文档同步 |

## 3. 文档同步顺序

一次变更涉及多份文档时，按此顺序更新，
避免中间状态被误当结论：

1. **代码 / 数据** → 2. **测试** → 3. **生成物**（重新生成）→ 4. **设计文档**
（`design-*`、[`high-level-design.md`](../high-level-design.md)）→ 5. **规范**
（[`syntax-v0.1.md`](../syntax-v0.1.md)、[`macro-system.md`](../macro-system.md)、
[`keywords.md`](../keywords.md)）→ 6. **[`development-status.md`](../development-status.md)**
（快照）→ 7. **[`development-log.md`](../development-log.md)**（编年）→ 8. **`.ai/sessions/`**
（交接）→ 9. **ADR 索引**（新增 ADR 时）

理由：规范与设计描述「应该是什么」，
status/log 描述「实际是什么」；
先改前者再改后者，才不会把过程状态写成结论。

## 4. 出现不一致时

1. 停止实现。
2. 记录偏离项到当前交接记录的「临时决定与偏离项」。
3. 说明冲突的两个出处、判断的优先级、
   建议动作（补 ADR / 修文档 / 回滚代码）。
4. 等决策。**不要自行选择一边改掉，让「看起来一致」。**

## 5. 需要 ADR 但来不及写时

先写 `status: Proposed` 的 ADR 骨架（背景 + 决策一句话），
在交接记录里注明「ADR 未定稿」。**不得以「后面补」
为由跳过记录**——没有记录的决策等于没有决策。

## 6. 回滚

- 代码回滚用 revert，不用 `reset --hard`。
- 已升版的文档不因代码回滚而降版，
  而是在同一 ADR 下追加「已回滚」说明。
- 生成物回滚必须重新生成，不得手工还原。
