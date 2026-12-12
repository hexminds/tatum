---
adr_id: ADR-0203
title: 外部工具缺陷台账移入 docs/external-tools
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0203 外部工具缺陷台账移入 `docs/external-tools/`

## 状态

Accepted（2026-12-03，用户选定目录结构与「直接删除旧路径」）。

## 背景

- `AGENTS.md` §2.9 与 §6 把 NASM 等外部工具缺陷登记在
  `.ai/nasm-bugs.md`，编号沿用项目级 `BUG-NNN`。
- `.ai/` 的定位是 AI 协作运行时记录（任务卡、交接、本仓缺陷台账），
  外部工具缺陷是**长期受控事实**，与运行时记录的生命周期不同。
- `docs/` 已有 `comparison/`（外部对比报告）与 `compatibility/`
  （编码兼容性报告），但没有存放外部工具缺陷台账的位置。

## 决策

1. 新建 `docs/external-tools/`，NASM 缺陷台账移到
   `docs/external-tools/nasm-bugs.md`，加文档 frontmatter，
   `source_of_truth: true`。
2. 目录按外部工具扩展；以后 iced-x86 等工具的缺陷可平级新增，
   文件名 `<tool>-bugs.md`。
3. 原 `.ai/nasm-bugs.md` **直接删除**，不留存根；同步更新
   `AGENTS.md`、`docs/00-index.md`、流程文档、来源表、测试脚本
   `check_docs.py` 与当前任务卡/交接中的引用。
4. `BUG-NNN` 编号序列、条目格式与 append-only 规则不变；
   `.ai/bug-log.md` 继续只收本仓代码缺陷。
5. 历史记录（`development-log.md`、既有 ADR、既有交接）不回写；
   它们描述当时的事实，由本 ADR 与新的编年条目说明迁移。

## 被否决的方案

- **放在 `docs/comparison/`**：该目录约定为 `source_of_truth: false`
  的对比报告，与 append-only 台账的权威性冲突。
- **按工具建 `docs/nasm/bugs.md`**：只有一个文件时目录偏重，
  查找路径也不如 `external-tools/` 直观。
- **在 `.ai/nasm-bugs.md` 留跳转存根**：产生第二个非事实源文件，
  与仓库「不留兼容层」的取向不一致。

## 影响

- `docs/00-index.md` §1.2 登记新文档，§1.8 删除旧行。
- `tests/check_docs.py` 的 `BUG-NNN` 定义源改为新路径。
- 所有指向旧路径的 Markdown 链接同步更新，`check_docs` 必须通过。
- 工具与脚本不依赖该文件路径，无需其他改动。
