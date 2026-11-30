---
title: 新人上手
doc_id: GUIDE-ONBOARDING
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# 新人上手

> **读者**：第一次参与 Tatum 的开发者、测试人员、架构/评审人员。
> **目标**：30–60 分钟知道项目是什么、现在在哪、工作怎么流转，并完成
> 第一个可验证的小改动。本文只给路径与练习，不复制规范；与链接文档
> 冲突时，以被链接的单一事实源为准。

## 1. 五分钟：项目是什么

Tatum 是一个用 C11 实现的 x86 汇编工具链：一个可执行文件完成宏预处理、
汇编、目标文件生成与反汇编，不引入第三方运行时依赖，Windows / Linux /
macOS 构建同一份字节。

先读三处，不要展开：

1. [`../README.md`](../README.md) 的「能力」表：知道产品边界。
2. [`01-charter.md`](./01-charter.md) §1–§3：做什么、不做什么、Non-goals。
3. [`02-glossary.md`](./02-glossary.md)：遇到不认识的词先查这里。

设计取向是**语法清晰、行为可解释、易于扩展**；不追求兼容既有汇编器
语法，但提供 `--syntax nasm` 方言，以逐字节对拍为判据。

## 2. 十五分钟：现在在哪

| 想知道 | 读哪里 |
| --- | --- |
| 当前阶段、最近完成、下一步、未完成事项、关键数字 | [`development-status.md`](./development-status.md) |
| 阶段、任务组、批次与范围边界 | [`plan/roadmap.md`](./plan/roadmap.md) |
| 上一轮实际发生了什么、有哪些偏离项 | `.ai/sessions/` 最新一份 |
| 为什么这样设计 | [`adr/README.md`](./adr/README.md) 与对应 ADR |

**不要**整读 `development-log.md`、`test-cases.md`、
`tests/test-cases.cmake` 或任何生成物；用 `grep` 定位后按行读取。

## 3. 十分钟：工作怎么流转

任务生命周期只有一条主线（详见
[`process/ai-workflow.md`](./process/ai-workflow.md) §2）：

```
读状态 → 复述目标 → 判 L0–L3 → L2/L3 先写 ADR → 写设计方案 → 建任务卡
→ Confirmed 后实现（先失败测试）→ 按验证矩阵验证 → 同步文档 → 交接
```

必须记住的四件事：

1. **变更分级**：L0 文档/补测试，L1 内部实现或纯数据行，L2 语言可见
   行为/公共契约/生成物契约，L3 红线与架构不变量。判断不清按高一级。
   见 [`process/change-control.md`](./process/change-control.md) §1。
2. **任务卡是授权边界**：黄区及以上没有 `status: Confirmed` 的卡，
   不得写实现代码。见 [`process/task-card.md`](./process/task-card.md)。
3. **先写失败测试**：核心代码、指令数据行、检查脚本都有红阶段要求；
   纯文档按文档门禁验证。见 [`process/tdd-policy.md`](./process/tdd-policy.md)。
4. **收尾不是说完就完**：更新 `development-status.md`、追加
   `development-log.md`、写交接记录、登记缺陷（如有）。见
   [`process/definition-of-done.md`](./process/definition-of-done.md)。

## 4. 选择你的路线

先读 [`roles.md`](./roles.md) 确认自己戴哪顶帽子，再按对应路线走。

| 路线 | 阅读顺序 | 第一个练习 |
| --- | --- | --- |
| 开发者 | 本页 → `00-index.md` → `01`/`02`/`03` → `05` → 相关 06 文档 → `ai-workflow` | 下面的 L0 练习，然后领一张 L1 纯数据行/小批次卡 |
| 测试人员 | 本页 → `testing.md` → `test-cases.md` → `03` → `07` → `08` | 跑一次双配置基线 CTest，为一个负例补断言 |
| 架构 / 评审 | 本页 → `01-charter` → `05` → 06 组设计文档 → `adr/README` → `07` | 评审一个 ADR，写出影响面与否决项 |
| 文档 / 发布 | 本页 → `00-index` → `02-glossary` → `document-versioning` → `09-operations` | 跑一轮文档门禁，修一个索引或术语缺口 |

## 5. 第一个练习：L0 文档修正（约 30 分钟）

目标：走通「改受控文档 → 升版 → 门禁 → 报告」的最小闭环。

1. 找一处真实的小问题：错别字、失效链接、术语不一致。可以用
   `python tests/check_docs.py` 或手工 `grep` 定位。
2. 只改一个受控文档，不顺手重构其它段落。
3. 正文有改动就必须升版：

   ```sh
   python tests/doc_version.py --bump docs/<文件>.md
   ```

4. 跑文档门禁：

   ```sh
   python tests/check_docs.py
   python tests/gen_test_docs.py --check
   python tests/doc_version.py --check
   ```

5. 把 `git diff` 与三条命令的输出贴给 `OWNER` 或当前卡负责人；**不要
   自行提交**。提交授权只来自当次明确要求或已批准计划（`AGENTS.md` §9）。

## 6. 第二个练习：L1 小批次（约 1–2 小时）

目标：走通一张任务卡，而不是只改一行。

1. 在 [`plan/roadmap.md`](./plan/roadmap.md) 里选一个当前任务组内的
   纯数据行或小文档批次，先确认它没有被别人认领。
2. 按 [`process/task-card.md`](./process/task-card.md) 写卡：目标、
   依据、级别、设计方案五要素、白名单、验证方式。
3. 按 [`process/definition-of-ready.md`](./process/definition-of-ready.md)
   自查六项条件；L2/L3 先确认 ADR 已 `Accepted`。
4. 跑基线：按 [`09-operations.md`](./09-operations.md) §2 或
   `tools/build.sh` 构建 Debug，并跑完整 CTest；记录当前用例数。
5. 实现后按 [`testing.md`](./testing.md) §1.1 的验证矩阵执行；指令
   数据行必须跑重新生成、`check_insn_tables.py` 与 `nasm_diff` 对拍。
6. 收尾：勾 DoD、升版受控文档、更新 status/log、写交接记录。

## 7. 十条禁区

1. 不读代码/文档就断言功能存在或已完成。
2. 不构建、不测试就声称完成；不伪造测试记录。
3. 不为通过测试改 Golden、放宽判据、删用例或跳过测试。
4. 不手改生成物；只改源头并重新生成，跑对应 `--check`。
5. 不把 NASM 的行为当成设计标准；差异先按 SDM/iced-x86 判责。
6. 不在没有任务卡（黄区及以上）或没有设计方案时写实现代码。
7. 不覆盖用户未提交的修改，不做与任务无关的重构。
8. 不在发现文档冲突时自行「顺手统一」；按 `AGENTS.md` §10 停手记录。
9. 不把遗留问题留在对话里；写进 `development-status.md`、`development-log.md`
   或 `.ai/bug-log.md`。
10. 不未经授权提交、推送或执行破坏性 Git 操作。

## 8. 遇到问题找谁

| 问题 | 去处 |
| --- | --- |
| 不知道自己的职责/决策权 | [`roles.md`](./roles.md) |
| 不认识某个词 | [`02-glossary.md`](./02-glossary.md) |
| 不确定改动级别、要不要 ADR | [`process/change-control.md`](./process/change-control.md) §1 |
| 不知道怎么开卡、卡里写什么 | [`process/task-card.md`](./process/task-card.md) |
| 文档之间冲突 | `AGENTS.md` §10：停止、记录、说明两个出处、等决策 |
| 被阻塞、需要用户确认 | [`process/notification-protocol.md`](./process/notification-protocol.md) |

读完本页后，下一步不是继续读，而是完成 §5 的 L0 练习；做完再领第一张
真实任务卡。
