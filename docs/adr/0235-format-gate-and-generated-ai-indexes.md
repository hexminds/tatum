---
title: Enforce clang-format in the commit gate and generate the .ai indexes
adr_id: ADR-0235
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0235 Enforce clang-format in the commit gate and generate the .ai indexes

- **状态**：Accepted
- **日期**：2026-12-13
- **批准**：2026-12-13 funnyddq（用户当次批准；L2 变更，批准后由本轮提交）
- **影响范围**：构建/工具链（`.clang-format`、`.clang-tidy`、`tools/format.py`）、提交门禁
  （`.githooks/pre-commit`）、CI（`ci.yml`）、生成物契约（`.ai/sessions/INDEX.md`、
  `.ai/task-cards/INDEX.md`）、`docs/c-coding-style.md` §5/§9
- **相关**：`docs/c-coding-style.md` §5/§9、`docs/process/definition-of-done.md` §3、
  `docs/process/session-handoff.md` §6、TC-238（3352606）、TC-338

## 1. 背景与问题

两件事在同一轮暴露，它们有共同的成因：**规则存在，但没有可执行的门禁**。

1. **格式没有事实源。** `docs/c-coding-style.md` §5 用散文规定缩进、括号与行宽，但仓库里没有
   格式化配置，所以「符合规范」只能靠人读。实际结果：4 空格缩进与 Attach 括号大体一致，但断行
   位置全凭手写，`clang-format` 按 LLVM 默认跑一遍，137 个受管文件里 120 个被判定不合规 ——
   差异全是断行选择，不是风格分歧。更糟的是文档自身有矛盾：§5.2 示例用 Attach，§5.3 示例用
   Allman，读者无法判断哪个是规则。
2. **索引是空文件。** TC-238（3352606）新增 `.ai/sessions/INDEX.md`（自称「214 份一行一条」）与
   `.ai/task-cards/INDEX.md`（「238 张按状态分组」），但两次提交里两者的 blob 都是 `e69de29`
   （Git 的空文件）。`git log --follow` 显示从创建至今没有任何内容。与此同时
   `docs/process/session-handoff.md` §6 规定「新记录写完后补一行」，
   `docs/process/ai-workflow.md` §3 与会话启动必读链都把这份文件当作检索入口 —— 契约存在，
   文件不存在。手写 324 份记录的一行索引也不现实，约定从未被执行。

共同点：**靠自觉维持的规则会静默失效**，而且要等到有人真的去读那个文件才发现。

## 2. 决策

把两件事都变成「一个事实源 + 一条命令 + 一道门禁」。

**格式**

- 仓库根新增 `.clang-format`，`BasedOnStyle: LLVM` + 4 空格 + `ColumnLimit: 100` +
  `BreakBeforeBraces: Attach` + `PointerAlignment: Right`。它是唯一事实源；
  `c-coding-style.md` §5 降级为解释文档，并显式声明「与配置冲突时以配置为准」。
- 新增 `.clang-tidy` 作为静态分析基线，`WarningsAsErrors` 留空（建议性，不阻断）。
- 新增 `tools/format.py` 作为唯一入口：`--check`、`--check --staged`、`--tidy`，内置排除清单。
- 排除 5 个文件：4 个生成头（`diag_codes_table.h`、`lang_cpu_tables.h`、`lang_insn_tables.h`、
  `lang_asm_reserved.h`）与逐字内嵌 NASM `macros/*.mac` 的 `nasm_use_pkgs.h`。理由都是
  「字节本身就是契约」（ADR-0003 的直接推论）。
- 一次性全量重排 122 个文件（7,281+/9,827−，净减 2,546 行），作为独立的纯格式提交，
  不与功能改动混在一起。
- 门禁分层：提交钩子只查**暂存**的 C/H 文件（毫秒级，不阻塞无关工作）；CI 对全量跑 `--check`，
  并把 clang-format 钉在 23.1.4。本机缺工具时钩子降级为警告（退出码 2），不拒绝提交。

**索引**

- 新增 `tools/gen_ai_index.py`，从 `.ai/sessions/**/SESSION-*.md` 的 frontmatter 与
  `.ai/task-cards/TC-*.md` 的 `status` 字段生成两份 `INDEX.md`，`--check` 校验是否过期。
- 两份索引声明为生成物：不得手改，记录或卡片增删后重跑生成器。`session-handoff.md` §6 的
  「补一行」改为「重跑生成器」。
- 生成器只读不改：`task-cards/INDEX.md` 不改变任何卡的状态（延续 TC-238 的约束）。
- 索引抬头显式写「不要整读，用 grep 定位」，避免 57 KB 的表格进入启动必读。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只写 format 脚本，不进门禁 | 与现状等价：规范继续靠自觉，重排后仍会漂移。 |
| 钩子里对全仓跑 `--check` | 每次提交多 3 分钟，且一个没碰过的历史文件能挡住无关提交，等于鼓励 `--no-verify`。 |
| 不排除生成物，改为在生成器输出里加 `// clang-format off` | 可行但更脆：新增生成器时容易漏，而漏了的后果是生成物 `--check` 静默变红；脚本里的 `EXCLUDE` 是显式清单，漏了会立刻在 diff 里看到。 |
| 用系统 `apt` 装的 clang-format | 版本随发行版漂移，断行结果随之改变，门禁会真假红。必须钉版本。 |
| 索引继续手工维护 | 324 份记录、337 张卡，手工维护从未发生过（见 §1），也没有理由预期它会发生。 |
| 索引改成每周/每月汇总 | 会丢掉「按日期/卡号定位到具体一份」的能力，而这是 `session-handoff.md` §6 定义的唯一检索入口。 |

## 4. 后果

**正面**

- 格式从「读散文」变成「跑命令」：不合规在提交时就被拦住，不再依赖评审时肉眼比对。
- `c-coding-style.md` §5.2/§5.3 的自相矛盾被消除（统一 Attach），文档与配置一一对应。
- 会话启动依赖的检索入口第一次真的有内容：324 份记录、337 张卡可按日期/状态定位。
- 索引过期会被钩子和 CI 同时拦住，不会再度静默空掉。

**负面**

- 122 个文件的一次性重排让 `git blame` 在那些行上跳到本次提交。缓解：单独一次纯格式提交，
  提交信息里写清；需要追溯时用 `git blame -w`（忽略空白差异）。
- clang-format 版本成为事实源的一部分：升级二进制等同于改格式，必须单独提交并全量重排。
  这条约束会长期存在。
- 钩子多了一次子进程调用（约 20 ms/文件）。暂存 C/H 通常 ≤ 5 个文件，可接受。
- 两份索引合计约 110 KB，是仓库里体积最大的文本文件。它们不是必读文件，但 `grep` 之外的操作
  （例如编辑器打开）会变慢。
- 生成器的主体抽取依赖历史 frontmatter 的两种写法与「本轮…」小节命名，属于对旧记录的软约定；
  新增记录若既无 `topic` 又无 `本轮*` 小节，主体列会为空。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 出现一次「本地钩子绿、CI 红」的格式判定分歧（说明版本或配置不稳定）。
- `tools/format.py` 的 `EXCLUDE` 清单在一个季度内需要修改两次以上（说明生成物边界在漂移，
  应改为生成器自带 `clang-format off`）。
- 索引体积超过 200 KB，或索引生成时间超过 5 秒（说明检索入口该换数据结构）。
- clang-format 主版本升级（当前 23.1.4）。

## 6. 依据

- `docs/c-coding-style.md` §5、§9（本次改写）
- `.clang-format`、`.clang-tidy`、`tools/format.py`、`tools/gen_ai_index.py`
- `.githooks/pre-commit`、`.github/workflows/ci.yml`、`.github/workflows/docs-ci.yml`
- TC-238 提交 `3352606`（新增两个空 INDEX）、`docs/development-log.md` 对应条目
- ADR-0003（生成物不得手改）、ADR-0008（任务卡门禁）
