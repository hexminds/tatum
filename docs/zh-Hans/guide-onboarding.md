---
title: 新人上手
doc_id: GUIDE-ONBOARDING
version: 0.11
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: guide
source_of_truth: false
---
# 新人上手

> 这是入门材料的入口页；详细内容已归纳到[`onboarding/`](./onboarding/README.md)。本页只回答「先读哪、怎么走」，不复制环境、流程与逐日计划。

## 1. 五分钟：项目是什么

Tatum 是一个用 C11 实现的 x86 汇编工具链：四个独立工具——`tatum`（宏预处理、汇编、目标文件生成与反汇编，含 `preproc`/`lang`/`asm` 三个前端）、`tatum-dbg`（交互式汇编）、`tatum-link`（链接器）与 `tatum-ar`（归档写入器）——每个只依赖 C 运行库，不引入第三方运行时依赖，Windows / Linux / macOS 构建同一份字节。

先读三处，不要展开：

1. [`../README.md`](../README.md) 的「能力」「已知限制」。
2. [`charter.md`](./charter.md) §1–§3：范围、原则、Non-goals。
3. [`glossary.md`](./glossary.md)：术语的唯一出处。

Tatum 是**专有软件**；外部开发者先读[`../CONTRIBUTING.md`](../CONTRIBUTING.md) 与[`onboarding/README.md`](./onboarding/README.md) §0 的许可边界。

## 2. 入门材料

| 文档 | 回答什么问题 | 什么时候读 |
| --- | --- | --- |
| [`onboarding/README.md`](./onboarding/README.md) | 我能不能做、该走哪条路线 | 第一天 |
| [`onboarding/environment.md`](./onboarding/environment.md) | 装什么、怎么构建、怎么跑第一个程序、报错怎么办 | 第一天 |
| [`onboarding/workflow.md`](./onboarding/workflow.md) | 改动分几级、任务卡、TDD、验证、提交/评审、外部贡献 | 第一次改东西前 |
| [`onboarding/codebase-tour.md`](./onboarding/codebase-tour.md) | 代码在哪、流水线怎么走、改动进哪个模块 | 第一次读代码 |
| [`onboarding/tutorial-30-days.md`](./onboarding/tutorial-30-days.md) | 30 天每天做什么、交付什么 | 想系统走一遍 |

## 3. 最短闭环（约 60 分钟）

已获授权且环境已装好时：

```sh
git config core.hooksPath .githooks
python tools/build.py
ctest --test-dir build/debug --output-on-failure
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

任何一步失败，先看
[`onboarding/environment.md`](./onboarding/environment.md)
§7，不要跳过或改编译器选项掩盖问题。

## 4. 选择路线

| 路线 | 阅读顺序 | 第一个练习 |
| --- | --- | --- |
| 开发者 `D` | 本页 → `onboarding/environment` → `codebase-tour` → `workflow` → `testing` | L0 文档修正，然后领一张 L1 卡 |
| 测试 `T` | 本页 → `onboarding/environment` → `testing` → `workflow` → `codebase-tour` | 跑双配置 CTest，补一个负例断言 |
| 架构/评审 `ARCH`/`REV` | 本页 → `onboarding/codebase-tour` → `workflow` → `charter` → `05` → `adr/` | 评审一个 ADR，写影响面与否决项 |
| 文档/发布 `DOC`/`REL` | 本页 → `onboarding/environment` → `workflow` → `09` → `index` | 跑文档门禁，修一个索引缺口 |
| 外部合作者 `CONTRIB` | 本页 → `CONTRIBUTING` → `onboarding/workflow` §9 → `environment` | 先确认授权，再按卡执行 |

职责与决策权见 [`roles.md`](./roles.md)。

## 5. 必须记住的四件事

1. **先定级**：L0 文档/补测试，
   L1 内部实现或纯数据行，
   L2 语言可见行为/ 公共契约/生成物契约，
   L3 红线与架构不变量；判断不清按高一级。
2. **黄区及以上先有卡**：
   没有 `status: Confirmed` 的任务卡，不写实现代码。
3. **正确性改动先写失败测试**；
   纯文档按文档门禁验证。
4. **收尾不是说完就完**：勾 DoD、升版、
   更新 status/log、写交接记录。

详细步骤与例子见
[`onboarding/workflow.md`](./onboarding/workflow.md)。

## 6. 十条禁区

1. 不读代码/文档就断
   言功能存在或已完成。
2. 不构建、不测试就声称完成；
   不伪造测试记录。
3. 不为通过测试改 Golden、放宽判据、删用例或跳过测试。
4. 不手改生成物；只改源头并重新生成，
   跑对应 `--check`。
5. 不把 NASM 的行为当成设计标准；
   差异先按 SDM/iced-x86 判责。
6. 不在没有任务卡（黄区及以上）
   或没有设计方案时写实现代码。
7. 不覆盖用户未提交的修改，不做与任务无关的重构。
8. 不在发现文档冲突时自行「顺手统一」；
   按 `AGENTS.md` §10 停手记录。
9. 不把遗留问题留在对话里；写进 `development-status.md`、
   `../../tracking/development-log.md` 或 `tracking/bug-log.md`。
10. 不未经授权提交、
    推送或执行破坏性 Git 操作。

## 7. 入门完成的标志

- [ ] 能完成 Debug/Release 构建与全量 CTest；
- [ ] 能独立完成一次
  L0（升版 + 三条文档门禁）；
- [ ] 能说清 L0–L3 并给自己的改动定级；
- [ ]
  能画出主流水线并解释一条指令的字节从哪来；
- [ ] 能独立开一张
  L1 卡并按验证矩阵收尾；
- [ ]
  外部合作者能说清许可边界与被授权范围。

选择一条路线后，直接进入
[`onboarding/environment.md`](./onboarding/environment.md)；
想系统学习就按
[`onboarding/tutorial-30-days.md`](./onboarding/tutorial-30-days.md) 执行。
