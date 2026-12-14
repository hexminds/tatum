---
title: 分支与提交策略
doc_id: PROC-BRANCH
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: true
---

# 分支与提交策略

> 本文件规定分支模型、提交粒度与推送规则。
> 提交信息格式的权威在 [`AGENTS.md`](../../AGENTS.md) §9；本文件补充分支层面的约定。

## 1. 现状

- 单分支 `master`，无远端保护规则，无 CI。
- 单人 + AI 结对开发，提交历史保持线性。
- `origin/master` 已落后本地较多，
  推送需用户明确授权后才执行。

这些是事实描述，不是理想状态。之所以不做「主干 + PR」
流程：本项目没有第二个人审代码，PR 只会变成自己给自己点通过；
门禁的价值由本地钩子与 ctest 承担。

## 2. 默认工作流

```
master ──●──●──●──●──>   一批改动 = 一个（或两个）提交
```

- 默认直接在 `master` 上工作，不建功能分支。
- 一批改动结束后按 [`definition-of-done.md`](definition-of-done.md) §3 验证并提交。
- 若需要补记提交哈希（本项目的历史习惯），
  另起一个 `docs(...)` 提交，不 `--amend` 到已提交的历史里。

## 3. 何时开分支

| 情形 | 分支 | 说明 |
| --- | --- | --- |
| 探索性方案，可能整体放弃 | `exp/<主题>` | 例如形式模型的两种改法对比；见 [`definition-of-ready.md`](definition-of-ready.md) §6 |
| 需要对比两套实现 | `exp/<主题>-<变体>` | 对比结论写进 ADR，删分支前先记录 |
| 用户要求隔离的大改造 | `feat/<主题>` | 合回 `master` 前必须全绿 |

命名用 kebab-case，不带个人名前缀（单人项目无意义）。
分支合回后删除，避免积累陈旧分支。

## 4. 提交规则

- **格式**：`<type>(<scope>): <编号锚点> <描述>`，
  正文空行后 bullet 展开。
- `type` 取 `feat|fix|perf|refactor|test|docs|build|ci|chore|style|revert`。
- 编号锚点（`TC-x` / `ADR-x` / 批次号如 `B2.5` / 版本号变化）
  必须保留，用于追溯。
- 一批一提交；「顺手修的无关问题」
  单独成提交，不混进主提交。
- 提交前钩子会自动跑文档门禁；钩子失败必须修内容，
  不得 `--no-verify`。

## 5. 推送与远端

- **推送前必须获得用户明确授权**（[`AGENTS.md`](../../AGENTS.md) 红线第 8 条）。
  授权范围按次生效，不默认延续到下一次。
- 推送前先 `git log --oneline origin/master..master`
  让用户看清将推送的内容规模。
- 禁止 `push --force` 到已被他人引用的分支；`master` 上永不 force。
- 远端仓库的新建、改名、删除同样属于需批准动作。

## 6. 回滚

| 目标 | 做法 | 禁止 |
| --- | --- | --- |
| 撤销尚未提交的改动 | `git restore <file>`（先确认是自己的改动） | `git checkout -- .` 覆盖用户未提交内容 |
| 撤销已提交但未推送 | 新提交做反向修改 | `reset --hard`（会丢历史） |
| 撤销已推送 | 新提交 + 说明 | `push --force` |
| 临时切换查看旧状态 | `git switch --detach <sha>` | 在 detached 上直接提交后丢失 |

## 7. 与变更分级的关系

[`change-control.md`](change-control.md) 的 L2/L3
变更需要 `Accepted` 的 ADR，但 ADR 本身也走同一套分支与提交规则：
先提交 ADR（`docs(adr): ...`），再提交实现，两者不混在一个提交里，便于事后单独回溯决策。
