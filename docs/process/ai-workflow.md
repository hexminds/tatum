---
title: AI 协作流程
doc_id: PROCESS-AI-WORKFLOW
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-15
source_of_truth: true
---

# AI 协作流程

> **与 `AGENTS.md` 的关系**：`AGENTS.md` 是强制规范，本文件是它的
> 操作展开。任何冲突以 `AGENTS.md` 为准；本文件不新增约束，只说明
> 怎么执行。

## 1. 角色与权限

本项目由单人（funnyddq）与 AI 协作完成，权限差异体现在「AI 能自己
决定什么」：

| 级别 | 可自主执行 | 必须先获得确认 |
| --- | --- | --- |
| 🟢 绿区 | 跑检查脚本、补测试、改文档措辞、格式整理、读代码与文档 | — |
| 🟡 黄区 | 在已批准的任务组内实现、内部重构、补数据行、写文档草稿 | 任务组范围或验收标准变更 |
| 🔴 红区 | 起草提案 | 改 `AGENTS.md` 红线、改语言可见行为、改公共 API/CLI 契约、改验证矩阵、删除文档、改生成物契约、git 历史操作 |

判断不清按高一级处理。红区动作无论是否已在计划中，都要先确认。

## 2. 任务生命周期

```
0. 读必读文档（§3）
1. 复核上一轮交接记录（.ai/sessions/ 最新一份）
2. 复述目标与关联文档条款，含糊处先提问
3. 判定变更级别（process/change-control.md §1）
4. L2/L3 先补 ADR；L0/L1 可直接开工
5. 黄区及以上写任务卡（process/task-card.md），红区等确认
6. 实现：先写失败测试（核心代码），再写实现
7. 验证：按 AGENTS.md §6.1 的验证矩阵
8. 收尾：同步文档、写交接记录、报告测试结果
```

## 3. 上下文加载矩阵

按任务类型决定读什么，避免整读大文件（`AGENTS.md` §5.1 禁止整读
生成物与大型数据文件）。

| 任务类型 | 必读 | 按需 |
| --- | --- | --- |
| 任何任务（起点） | `AGENTS.md`、`docs/development-status.md`、`.ai/sessions/` 最新 | `docs/00-index.md` |
| 新增指令（第一层） | `AGENTS.md` §5–§6、`docs/guide-add-instruction.md`、`docs/design-insn-tables.md` §2 | `docs/syntax-v0.1.md` §9 |
| 新编码种类（第三层） | 上者 + `docs/architecture.md` 相关模块 + `src/lang_asm.c` 匹配/发射路径 | 相关 ADR |
| 词法 / 语法 / 宏 | `docs/macro-system.md` 或 `docs/syntax-v0.1.md` 对应章节 | `docs/architecture.md` §2–§3 |
| 文档批次 | `AGENTS.md` §5.1、§6.1、§9.1 | `docs/00-index.md`、相关文档 |
| 配置 / CLI | `docs/keywords.md` 第 7 节、`docs/testing.md` 的 Golden 说明 | `src/opts.c` |
| 构建 / 跨平台 | `AGENTS.md` §7–§8、`docs/testing.md` | `.gitattributes`、`CMakeLists.txt` |

读取上限：单轮任务开工前读的文档不超过 6 份；需要更多时先说明理由。

## 4. 定位命令（避免整读）

```sh
grep -n '^#\{1,3\} ' docs/design-insn-tables.md      # 看章节结构
sed -n 'START,ENDp' docs/syntax-v0.1.md              # 只读相关区间
grep -n 'avx512' tools/insns.dat | head              # 定位数据行
```

大文件（`tests/test-cases.cmake`、`docs/test-cases.md`、`tools/insns.dat`、
`src/lang_*tables.h`）只允许用 `grep` 或检查脚本访问，不整读。

## 5. 收尾动作

每轮结束前必须完成（`AGENTS.md` §6.5 完成定义）：

1. `git diff` 无无关修改。
2. 按验证矩阵跑完检查；报告格式见 `AGENTS.md` §6.6。
3. 生成物已重新生成（涉及时）。
4. `docs/development-status.md` 的状态、下一步、未完成事项已更新。
5. `docs/development-log.md` 追加本批条目。
6. 写 `.ai/sessions/` 交接记录（`process/session-handoff.md`）。
7. 发现并修复的缺陷登记到 `.ai/bug-log.md`。

## 6. 反模式（发现即停）

- 没读代码/文档就断言功能存在或已完成。
- 没构建、没测试就声称完成；伪造测试记录。
- 为了让测试通过而改预期值、删用例、放宽判据。
- 手改生成物。
- 把遗留问题留在聊天里，不写进 status/log。
- 一次改动顺手重构无关模块。
- 在 `insns.dat` 里插入数据行时不确认行序（见 ADR-0002）。
