# .ai/ — AI 协作运行时产物

本目录仅存放 **AI 协作运行时状态**，不是缓存，不得加入 `.gitignore`。项目级跟踪记录（`task-cards/`、`bug-log.md`、`development-log.md`）已迁至仓库根 `tracking/`（无版本锁、不进文档站点）。

| 目录 / 文件 | 用途 | 生命周期 |
| --- | --- | --- |
| `sessions/` | 会话交接记录（每轮结束或上下文切换时写入） | 最近 30 天 + 每阶段最后一份 |
| `handoff-practices.md` | 跨 AI 接手要点：实操陷阱的「症状 → 判据 → 权威出处」索引，**不是事实源** | 每轮交接增量同步，长期保留 |
| `inbox/` | 跨仓需求与同仓并发工作线交接单（五段：事实/依据/请求/验收/回执） | 处理完即删 |
| `STATUS.md` | 自动状态看板（`python tools/gen_ai_index.py`） | 生成物，不得手改 |

## 三层边界

- `.ai/`：AI 协作运行时（`sessions/`、`inbox/`、`handoff-practices.md`、`STATUS.md`、`README.md`）。
- `tracking/`：项目级跟踪与审计记录（`task-cards/`、`bug-log.md`、`development-log.md`），无版本锁、不进文档站点。
- `docs/`：受控规范文档，带版本锁与索引门禁。

外部工具（NASM 等）自身的缺陷不在 `tracking/`，见
[`docs/reference/nasm-bugs.md`](../docs/reference/nasm-bugs.md)（ADR-0203）。

## 为什么必须入库

AI 辅助开发最大的漂移来源不是代码，而是**上下文丢失**：新会话不知道上次为什么这样设计、哪些决定是临时的、哪些是硬约束。任务卡与交接记录让「决策理由」和代码一起被评审、被 diff、被追溯。

## 规则

- 文件名：任务卡 `TC-<三位序号>-<slug>.md`；交接
  `SESSION-<YYYYMMDD>-<两位序号>.md`。
- 模板见 `docs/process/task-card.md` 与 `docs/process/session-handoff.md`。
- 任务卡的「允许改动的文件」是白名单，AI 不得越界。
- 交接记录必须含：实际改动、未解决问题、下轮必读、偏离项（如有）。
- 每轮收尾必须同步 `handoff-practices.md`：本轮新增的可复用陷阱按「触发 → 症状 → 判据 → 权威出处」补入，没有则明确写「无」。运行数字、任务状态与个人路径不进该文件。
- 与本目录的分工：`docs/development-status.md` 回答「现在在哪儿」，`tracking/development-log.md` 回答「怎么走到今天的」，本目录回答「这一轮具体发生了什么」。

## 与 `.workbuddy/` 的分工

`.workbuddy/`（本机工作区记忆）是 **AI 工具的本机运行时**，已被 `.gitignore` 排除，**不要**把它改回受控（跨仓来单统一走受控目录 `.ai/inbox/`，不再放 `.workbuddy/inbox/`）：

- 它按会话自动追加、按 30 天蒸馏重写，与「append-only + 可追溯」的评审要求相反；入库只会产生无锚点的提交噪声。
- 它与 `tracking/development-log.md`（编年）、`docs/operations.md` §3（本机环境坑）内容重叠，入库即造成双事实源，而 `tests/check_docs.py` 不读该目录，漂移无人能查。
- 结论若确有跨会话价值，上移到本目录（流程/决策）或 `docs/`（环境约束），再让记忆只做本地速查。**上移时剥掉本机特定值**——绝对路径、代理端口、账号相关的取值留在本地记忆里；写进 `docs/` 的只能是「现象 + 原理 + 排查顺序」，否则别人照着抄会掉沟里。跨仓来单按约定处理完即删。
- `.workbuddy/memory/MEMORY.md` 只留指针（指向本目录与 `docs/`），**不得**再写项目事实、状态或数字：它是 WorkBuddy 每轮注入的私有文件，写在那儿的事实其它 AI 看不见，还会与 `docs/` 双源漂移（2027-01-02 改写为指针，见 `TC-534`；其余私有笔记原样保留，不删除）。
- 本机私有环境笔记放 `.local/`（gitignored，入口 `.local/AGENTS.local.md`，其中远程主机篇 `ubuntu.md` / `silverfox.md` **只在要连该主机时按需读**，日常本地任务不要读）；跨 AI 的环境结论仍以 `docs/operations.md` §1/§3 与 `.ai/handoff-practices.md` §1 为准。

## 历史记录

本目录于 2026-11-15 引入。此前的批次记录在 `tracking/development-log.md`，不迁移、不改写。
