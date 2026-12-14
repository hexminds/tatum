---
title: 提交门禁强制 clang-format，并生成 .ai 索引
adr_id: ADR-0235
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0235 提交门禁强制 clang-format，并生成 .ai 索引

- **状态**：Accepted
- **日期**：2026-12-13
- **批准**：2026-12-13 funnyddq（该轮由用户批准；属 L2 变更，批准后由本轮提交）
- **影响范围**：build/toolchain（`.clang-format`、`.clang-tidy`、`tools/format.py`）、提交门禁
  （`.githooks/pre-commit`）、CI（`ci.yml`）、生成产物契约（`.ai/sessions/INDEX.md`、
  `.ai/task-cards/INDEX.md`）、`docs/c-coding-style.md` §5/§9
- **相关**：`docs/c-coding-style.md` §5/§9、`docs/process/definition-of-done.md` §3、
  `docs/process/session-handoff.md` §6、TC-238（3352606）、TC-338

## 1. 背景与问题

同一轮浮现两件事，且同出一因：**规则存在，却没有可执行的闸门**。

1. **格式无事实源**：`docs/c-coding-style.md` §5 用散文规定缩进、花括号与行宽，但仓库没有
   格式化器配置，于是「是否符合」依赖人来读。实际结果：4 空格缩进与 Attach 花括号大体一致，但换行
   位置全靠手工——用 LLVM 默认值跑 `clang-format`，137 个受管文件里有 120 个被判不符，
   且每一处差异都是换行选择，不是风格分歧。更糟的是文档自相矛盾：§5.2 示例用 Attach，§5.3 示例用
   Allman，读者无从判断哪条才是规则。
2. **索引是空文件**：TC-238（3352606）新增 `.ai/sessions/INDEX.md`（声称「214 条，每条一行」）和
   `.ai/task-cards/INDEX.md`（「238 张卡，按状态分组」），但两次提交里它们的 blob 都是 `e69de29`
   （Git 的空文件）。`git log --follow` 显示自创建以来没有任何内容。与此同时
   `docs/process/session-handoff.md` §6 要求「写完一条新记录后加一行」，
   而 `docs/process/ai-workflow.md` §3 与会话启动必读链把这个文件当作搜索入口——契约存在，
   文件却不存在。手工为 324 条记录写一行索引也不现实，且该惯例从未被执行。

共同点：**靠自律维系的规则会静默失效**，只有真有人去读那个文件时才暴露。

## 2. 决策

两者都变成「一个事实源 + 一条命令 + 一道闸门」。

**格式**

- 仓库根新增 `.clang-format`：`BasedOnStyle: LLVM` + 4 空格 + `ColumnLimit: 100` +
  `BreakBeforeBraces: Attach` + `PointerAlignment: Right`。它是唯一事实源；
  `c-coding-style.md` §5 变为解释性文档，并明确写「冲突时以配置为准」。
- 新增 `.clang-tidy` 作为静态分析基线，`WarningsAsErrors` 留空（仅建议，不阻断）。
- 新增 `tools/format.py` 作为唯一入口：`--check`、`--check --staged`、`--tidy`，内置排除清单。
- 五个文件被排除：4 个生成头文件（`diag_codes_table.h`、`lang_cpu_tables.h`、`lang_insn_tables.h`、
  `lang_asm_reserved.h`）以及逐字嵌入 NASM `macros/*.mac` 的 `nasm_use_pkgs.h`。每处的理由都是
  「字节本身就是契约」（ADR-0003 的直接推论）。
- 一次性重排 122 个文件（7,281+/9,827−，净删 2,546 行），作为单独的纯格式提交，
  不与功能变更混在一起。
- 分层闸门：提交钩子只检查**已暂存**的 C/H 文件（毫秒级，不阻断无关工作）；CI 对所有文件跑 `--check`
  并固定 clang-format 为 23.1.4。本地缺工具时钩子降级为警告（退出码 2），而非拒绝提交。

**索引**

- 新增 `tools/gen_ai_index.py`，从 `.ai/sessions/**/SESSION-*.md` 的 frontmatter 和
  `.ai/task-cards/TC-*.md` 的 `status` 字段生成两个 `INDEX.md` 文件，`--check` 验证是否过时。
- 两个索引都声明为生成产物：从不手工编辑，增删记录或卡片后重跑生成器。`session-handoff.md` §6 的
  「加一行」变成「重跑生成器」。
- 生成器只读不写：`task-cards/INDEX.md` 不改任何卡片状态（延续 TC-238 的约束）。
- 索引头部写明「勿整篇通读，用 grep 定位」，让 57 KB 的表不进入启动必读集。

## 3. 备选方案与否决理由

| 选项 | 否决理由 |
| --- | --- |
| 只写格式脚本，不加闸门 | 等同于现状：规则仍靠自律，任何一次重排后又会漂移。 |
| 在钩子里对整个仓库跑 `--check` | 每次提交多 3 分钟，且未改动的历史文件会阻断无关提交，助长 `--no-verify`。 |
| 不排除生成产物；改由生成器输出 `// clang-format off` | 可行但更脆弱：新生成器容易漏掉，漏掉会让生成产物在 `--check` 下静默变红；脚本的 `EXCLUDE` 是显式清单，漏项立刻在 diff 里现形。 |
| 用系统 `apt` 的 clang-format | 版本随发行版漂移，换行也随之而变，闸门会因虚假原因变红。应固定版本。 |
| 继续手工维护索引 | 324 条记录与 337 张卡从未被手工维护（见 §1），没有理由指望例外。 |
| 改为每周/每月汇总索引 | 会失去按日期或卡号定位某条记录的能力，而那是 `session-handoff.md` §6 定义的唯一搜索入口。 |

## 4. 后果

**正面**

- 格式从「读散文」变成「跑命令」：不符在提交时被拦下，不再靠评审里的肉眼比对。
- `c-coding-style.md` §5.2/§5.3 的自相矛盾消失（统一为 Attach），文档与配置一一对应。
- 会话启动所依赖的搜索入口终于有了内容：324 条记录与 337 张卡可按日期/状态定位。
- 过时的索引被钩子与 CI 一起拦下，不再静默地再次变空。

**负面**

- 122 个文件的一次性重排会让 `git blame` 在这些行上跳到本次提交。缓解：单独的纯格式提交，
  配清晰说明；追溯时用 `git blame -w`（忽略空白）。
- clang-format 版本成为事实源的一部分：升级二进制等于改变格式，需要单独提交并全量重排。
  这一约束是永久性的。
- 钩子多一次子进程调用（约 20 毫秒/文件）。已暂存的 C/H 文件通常 ≤ 5 个，可接受。
- 两个索引合计约 110 KB，是仓库里最大的文本文件。它们不是必读，但除了 `grep` 之外的任何方式
  （比如用编辑器打开）都会变慢。
- 生成器的正文提取依赖两种历史 frontmatter 拼写与「this round…」段命名，是对旧记录的软约定；
  既无 `topic` 也无 `this round*` 段的新记录会得到空的正文列。

## 5. 复审触发条件

当任一条件成立时，重新评估本决策：

- 出现一次格式决策分歧：本地钩子绿而 CI 红（版本或配置不稳定）。
- `tools/format.py` 的 `EXCLUDE` 清单一个季度内需要改超过两次（生成产物边界在漂移，
  生成器应自行输出 `clang-format off`）。
- 索引大小超过 200 KB，或生成耗时超过 5 秒（搜索入口需要不同数据结构）。
- clang-format 主版本升级（当前 23.1.4）。

## 6. 依据

- `docs/c-coding-style.md` §5、§9（此处重写）
- `.clang-format`、`.clang-tidy`、`tools/format.py`、`tools/gen_ai_index.py`
- `.githooks/pre-commit`、`.github/workflows/ci.yml`、`.github/workflows/docs-ci.yml`
- TC-238 提交 `3352606`（新增两个空 INDEX 文件），`docs/development-log.md` 中对应条目
- ADR-0003（生成产物从不手工编辑）、ADR-0008（任务卡闸门）
