---
title: 入门索引
doc_id: ONBOARDING-INDEX
version: 0.8
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# 入门索引

> **读者**：第一次参与 Tatum 的内部开发者、测试人员、架构/评审人员、文档/发布人员，以及获得书面授权的外部合作开发者。**目标**：先判断自己能不能做、该读什么，再按环境 → 流程 → 代码地图 → 30 天 tutorial 的顺序走完一个可验证的闭环。

## 0. 先读许可，再读命令

Tatum 是**专有软件**，不是开源项目。根目录 [`LICENSE`](../../LICENSE) 是唯一授权依据：

- 默认只允许**阅读**与**备份一份**；不授予使用、复制、修改、分发、再许可或生产构建的权利。
- 外部开发者如果要克隆、构建、运行、提交代码或文档，必须先取得 Hexminds Corporation 的**书面授权**；仓库当前没有公开的 CLA、DCO、Issue 模板或 PR 流程。
- 任何提交都会按 `LICENSE` §3 处理；不要提交你无权授权的代码、文档、语料或二进制。

> 未获授权时：可以读本索引与 `environment`–`codebase-tour` 的阅读路径，但不要执行构建、不要复制代码到其它项目，也不要开 PR。获授权后，从 `environment.md` 开始执行。

## 1. 五分钟：Tatum 是什么

Tatum 是一个用 C11 实现的 x86 汇编工具链：**四个独立工具**——`tatum`（宏预处理、汇编、目标文件生成与反汇编，含 `preproc`/`lang`/`asm` 三个前端）、`tatum-dbg`（交互式汇编）、`tatum-link`（链接器）与 `tatum-ar`（归档写入器）——每个只依赖 C 运行库，不引入第三方运行时；Windows / Linux / macOS 对同一份源码产出相同字节。

先读三处，不要展开：

1. [`README.md`](../../README.md) 的「能力」表：产品边界与已知限制。
2. [`charter.md`](../charter.md) §1–§3：做什么、不做什么、Non-goals。
3. [`glossary.md`](../glossary.md)：术语的唯一出处；遇到不认识的词先查这里，不要自造同义词。

设计取向是**语法清晰、行为可解释、易于扩展**；不追求兼容既有汇编器语法，但提供 `--syntax nasm` 方言，以逐字节对拍为判据。

## 2. 选择你的路线

先读 [`roles.md`](../roles.md) 确认职责与决策权，再按路线走。

| 路线 | 你主要做什么 | 必读顺序 | 第一个可验证动作 |
| --- | --- | --- | --- |
| 开发者 `D` | 实现、修缺陷、补测试 | 本页 → `environment` → `codebase-tour` → `workflow` → `testing` | 跑通 Debug 构建与全量 CTest，做一次 L0 |
| 测试人员 `T` | 用例、对拍、回归、报告 | 本页 → `environment` → `testing` → `workflow` → `codebase-tour` | 跑一次双配置 CTest，补一个负例断言 |
| 架构/评审 `ARCH`/`REV` | 设计、ADR、评审 | 本页 → `codebase-tour` → `workflow` → `charter` → `high-level-design` → `adr/` | 评审一个 ADR，写影响面与否决项 |
| 文档/发布 `DOC`/`REL` | 文档、版本、发布 | 本页 → `environment` → `workflow` → `operations` → `index` | 跑一轮文档门禁，修一个索引缺口 |
| 外部合作者 `CONTRIB` | 在书面授权范围内贡献 | 本页 → `workflow` 的「外部贡献」 → `environment` | 先确认授权与范围，再按卡执行 |

## 3. 四份主文档

| 文档 | 回答什么问题 | 什么时候读 |
| --- | --- | --- |
| [`environment.md`](./environment.md) | 我要装什么、怎么构建、怎么跑第一个程序、报错怎么办 | 第一天 |
| [`workflow.md`](./workflow.md) | 改动分几级、任务卡怎么写、先写什么测试、怎么提交/评审 | 第一次改东西之前 |
| [`codebase-tour.md`](./codebase-tour.md) | 代码在哪、流水线怎么走、不同改动该进哪个模块 | 第一次读代码 |
| [`tutorial-30-days.md`](./tutorial-30-days.md) | 30 天每天做什么、交付什么、怎么验收 | 想系统走一遍时 |

## 4. 现在在哪

| 想知道 | 读哪里 |
| --- | --- |
| 当前阶段、最近完成、下一步、关键数字 | [`../development-status.md`](../development-status.md) |
| 阶段、任务组、批次与范围边界 | [`../plan/roadmap.md`](../plan/roadmap.md) |
| 上一轮实际发生了什么、有哪些偏离项 | `.ai/sessions/` 最新一份 |
| 为什么这样设计 | [`../adr/README.md`](../adr/README.md) 与对应 ADR |
| 测试策略与验证矩阵 | [`../testing.md`](../testing.md) §1.1 |
| 构建、发布、环境坑 | [`../operations.md`](../operations.md) |

**不要**整读 `../../../tracking/development-log.md`、`test-cases.md`、`tests/test-cases.cmake` 或任何生成物；用 `grep` 定位后按行读取。

## 5. 最短闭环（约 60 分钟）

已获授权、环境已装好时，按下面顺序做一遍；每步都有预期结果：

```sh
git clone https://github.com/hexminds/tatum.git
cd tatum
git config core.hooksPath .githooks
python tools/build.py
ctest --test-dir build/debug --output-on-failure
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

预期：构建退出码 0；CTest 全绿（缺 NASM/iced-x86 时相关用例 SKIP 77）；三条文档门禁都打印 OK。任何一步失败，先看 `environment.md` §7 的排错表，不要跳过。

## 6. 工作怎么流转（只记四件事）

1. **先定级**：L0 文档/补测试，L1 内部实现或纯数据行，L2 语言可见行为/ 公共契约/生成物契约，L3 红线与架构不变量；判断不清按高一级。
2. **黄区及以上先有卡**：没有 `status: Confirmed` 的任务卡，不写实现代码。
3. **正确性改动先写失败测试**；纯文档按文档门禁验证。
4. **收尾不是说完就完**：勾 DoD、升版受控文档、更新 `development-status.md`、追加 `../../../tracking/development-log.md`、写交接记录。

详细步骤与例子见 [`workflow.md`](./workflow.md)。

## 7. 遇到问题找谁

| 问题 | 去处 |
| --- | --- |
| 不知道自己的职责/决策权 | [`../roles.md`](../roles.md) |
| 不认识某个词 | [`../glossary.md`](../glossary.md) |
| 不确定改动级别、要不要 ADR | [`../process/change-control.md`](../process/change-control.md) §1 |
| 不知道怎么开卡、卡里写什么 | [`../process/task-card.md`](../process/task-card.md) |
| 不知道跑哪些验证 | [`../testing.md`](../testing.md) §1.1 |
| 构建/测试报错 | [`environment.md`](./environment.md) §7、[`../operations.md`](../operations.md) §3 |
| 文档之间冲突 | `AGENTS.md` §10：停止、记录、说明两个出处、等决策 |
| 外部贡献/许可 | [`../../CONTRIBUTING.md`](../../CONTRIBUTING.md)、[`../../LICENSE`](../../LICENSE) |

## 8. 入门完成的标志

- [ ] 能在自己的机器上完成 Debug 与 Release 构建；
- [ ] 能跑全量 CTest，并解释 SKIP 77 的含义；
- [ ] 能独立完成一次 L0 文档修正（升版 + 三条门禁）；
- [ ] 能说清 L0–L3 的区别，并为自己的改动选对级别；
- [ ] 能画出 `源码 → 预处理 → 词法 → 语法 → 执行/汇编 → 目标文件`的主流水线；
- [ ] 能独立开一张 L1 任务卡，按验证矩阵收尾；
- [ ] 外部合作者能说清许可边界与自己被授权的范围。

接下来：按 [`tutorial-30-days.md`](./tutorial-30-days.md) 走 30 天，或直接做 [`workflow.md`](./workflow.md) §4 的 L0 练习。
