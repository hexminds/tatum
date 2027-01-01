---
title: 会话交接协议
doc_id: PROCESS-SESSION-HANDOFF
version: 0.14
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# 会话交接协议

## 1. 为什么必须有

AI 每轮会话的上下文不连续。**代码会留下，理由不会。** 没有交接记录，下一轮只剩代码可读，于是被否决的方案会被重新提出、临时决定被当成架构约束、已完成与未完成被混淆。

本项目此前用 [`tracking/development-log.md`](../development-log.md)（批级编年）与[`docs/development-status.md`](../development-status.md)（快照）承担了部分职责，但两者都不记录**单轮会话内的临时决定与偏离项**。交接记录补这一层。

## 2. 与既有文档的分工

| 文档 | 回答什么 | 粒度 | 维护 |
| --- | --- | --- | --- |
| `.ai/sessions/SESSION-*.md` | 这一轮做了什么、为什么、哪里偏离了 | 每轮会话 | 新增，append-only |
| [`docs/development-status.md`](../development-status.md) | 现在在哪儿、下一步做什么 | 每批 | 整体重写 |
| [`tracking/development-log.md`](../development-log.md) | 整个项目怎么走到今天的 | 每批 | 追加 |
| [`tracking/bug-log.md`](../../tracking/bug-log.md) | 缺陷的现象/根因/修复/教训（本仓代码） | 每个 Bug | 追加 |
| [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) | 其它 AI 接手要用的实操陷阱索引（症状 → 判据 → 权威出处，**非事实源**） | 每轮增量 | 交接时同步 |
| [`reference/nasm-bugs.md`](../reference/nasm-bugs.md) | NASM 等外部工具缺陷 | 每个外部工具 Bug | 追加 |

同一事实只写一处：交接记录写「本轮」的细节，log 只引用交接记录编号，不重复叙述。

## 3. 何时写

| 时机 | 要求 |
| --- | --- |
| 每轮 AI 协作结束 | 必须 |
| 上下文即将切换或压缩 | 必须 |
| 出现偏离、临时决定、未解决问题 | 必须，当场写 |
| 停下等待用户决策 | 必须，写明「等谁决定什么」 |
| 仅提问、未改动任何文件 | 可免 |

命名 `SESSION-<YYYYMMDD>-<两位序号>.md`，存 `.ai/sessions/`，入库不忽略。

**时间戳格式（强制）**：凡记录「时刻」一律用 ISO 8601 含秒与时区 `YYYY-MM-DDTHH:MM:SS+08:00`，区间写 `<起> ~ <止>`。仅表示日期的字段（frontmatter `date`、任务卡 `created`）保持 `YYYY-MM-DD`。历史记录不改写，规范只约束新增记录。

状态取值：

| 状态 | 含义 | 必填 |
| --- | --- | --- |
| `Complete` | 本轮目标全部完成，验证与文档同步已做 | 测试证据、文档同步勾选 |
| `Partial` | 有明确未完成项或偏离项，但可继续 | 「未解决 / 被阻塞」与「下一轮第一件事」 |
| `Blocked` | 需用户决策或环境阻塞，无法继续 | 阻塞原因、等谁决定什么 |

## 4. 模板

```markdown
---
session_id: SESSION-20261115-01
date: 2026-11-15
author: funnyddq + AI
milestone: P8
related_cards: [TC-00x]
related_adr: [ADR-NNNN]
status: Complete | Partial | Blocked
---

# SESSION-20261115-01

## 时间
<YYYY-MM-DDTHH:MM:SS+08:00> ~ <YYYY-MM-DDTHH:MM:SS+08:00>

## 本轮目标
<一句话>

## 实际改动
| 文件 | 改动 | 关联 |
| --- | --- | --- |
| <path> | <做了什么> | ADR-xxxx / B2.5 |

## 做出的决定
- <决定>：理由 <...>；是否已固化到 ADR <...>

## 临时决定与偏离项
- <与文档不符或未经 ADR 的临时处理；无则写「无」>

## 未解决 / 被阻塞
- <问题、需要谁决策、下一步建议>

## Bug 记录
- <只写 BUG-NNN + 一句话；细节在 tracking/bug-log.md。无则写「无」>

## 测试证据
- 命令：<实际执行的命令>
- 结果：<通过数 / 失败数 / SKIP 及原因>
- 未执行的验证：<原因，不得静默省略>

## 文档同步情况
- [ ] development-status.md
- [ ] development-log.md
- [ ] 设计/规范文档
- [ ] 生成物重新生成
- [ ] `.ai/handoff-practices.md`（本轮新增可复用陷阱已同步；无则写「无」）

## 下一轮开场必读
1. `AGENTS.md`
2. `.ai/sessions/<本文件>`
3. <本轮涉及的文档>

## 下一轮第一件事
<具体、可执行，不要写「继续开发」。>
```

## 5. 开场协议（新会话）

1. 读 [`AGENTS.md`](../../AGENTS.md)（红线与验证矩阵）。
2. 读 [`docs/development-status.md`](../development-status.md)（当前状态）。
3. 读 `.ai/sessions/` 中最新一份交接记录。
4. 复核上轮「测试证据」「文档同步」是否齐全。
5. 复述：当前阶段、进行中的任务、未决问题、已知偏离项。
6. 等确认后再动手。

**禁止**：跳过交接记录直接开工；
把上轮的临时决定当成既定架构。

## 6. 保留策略

- **只归档，不删除**：
  `git rm` / 物理删除任何交接记录都属违规（`AGENTS.md` §8「删除文档」）。
- **按月归档**：跨月后把上月记录移到 `.ai/sessions/archive/<YYYY-MM>/`。
  2026-11 及更早已在 `archive/2026-11/`。
- **索引**：`.ai/sessions/INDEX.md` 是唯一检索入口（日期 / 会话 / 主体 / 位置）。
  它是**生成物**：写完新记录后跑 `python tools/gen_ai_index.py` 重新生成，
  不要手改；索引过期会让提交钩子变红。
- **含「偏离项」或「临时决定」的记录永久保留**，
  归档也不改变其可被引用性（`tools/check_docs.py` 递归校验 SESSION 引用）。
- **单份体积**：≤ 8 KB（`tools/check_context_budget.py` 门禁，
  2026-12-02 起生效）。
  超出说明该把细节写进 `../../../tracking/development-log.md`，交接只留结论与指针。
