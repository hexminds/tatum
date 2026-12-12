---
title: 30 天入门到独立贡献
doc_id: ONBOARDING-30D
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# 30 天入门到独立贡献

> **前提**：每天 2–3 小时；已获书面授权可以克隆/构建/运行；未获授权只做阅读日，不执行构建与提交。30 天后目标是**能独立完成 L0/L1、参与 L2 评审、看懂主要流水线**，不是「精通所有模块」。真实精通要靠后续任务积累。
>
> 学习记录放本地 `temp/onboarding-journal.md`（`temp/` 不入库），每天写三行：今天做了什么、看到什么结果、还有什么不懂。

## 0. 30 天路线图

| 周 | 主题 | 周末验收 |
| --- | --- | --- |
| 第 1 周 | 定位、环境、构建、测试、L0 | 能独立跑通构建 + 全量 CTest + 三条文档门禁；完成一次 L0 |
| 第 2 周 | 流水线、词法、语法、指令表、编码、对象 | 能解释 `mov eax, 60` 的字节从哪来；能定位一个 Golden 用例 |
| 第 3 周 | 宏、执行引擎、反汇编、诊断、CLI、质量 | 能按验证矩阵为一个改动选对测试；能读 `tatum-dbg` 会话 |
| 第 4 周 | 分级、任务卡、TDD、评审、capstone | 独立完成一张 L1 卡并收尾；能评审别人的 diff |

每天的结构固定：**读（30–50 分钟）→ 做（60–90 分钟）→ 记（10 分钟）**。读不完就只读标题与结论，不要卡住；做不完把命令与报错记下来，第二天继续。

## 第 1 周：先跑起来

### Day 1 项目定位与许可

- **读**：[`README.md`](README.md) 的「能力」「已知限制」「许可」；[`docs/charter.md`](../charter.md) §1–§3；`LICENSE` §1–§3。
- **做**：用 10 行话写下：Tatum 做什么、不做什么、输入输出是什么、为什么是专有软件、外部贡献需要什么。
- **交付**：`temp/onboarding-journal.md` 的「Day 1」段落。
- **检查**：能说清「不生成可执行文件」「不提供链接器」两条 Non-goal。

### Day 2 环境检查

- **读**：[`docs/onboarding/01-environment.md`](01-environment.md) §1–§3。
- **做**：

  ```sh
  git --version
  cmake --version
  python --version
  cc --version        # Windows 用 cl
  ```

  缺 CMake 时按 §2 用 `vswhere` 找 VS 自带版本。
- **交付**：把每条命令的版本贴进 journal；记下缺哪些可选工具。
- **检查**：`git config core.hooksPath .githooks` 已执行。

### Day 3 第一次 Debug 构建

- **读**：[`01-environment.md`](01-environment.md) §4；[`docs/operations.md`](../operations.md) §2。
- **做**：

  ```sh
  tools/build.sh
  ```

  Windows 没有 bash 时，用 Developer PowerShell + §4.2 的 CMake 命令。
- **交付**：构建退出码、产物路径、耗时；遇到错误贴前 20 行。
- **检查**：`build/bin/Debug/tatum --help` 能输出选项。

### Day 4 第一次运行

- **读**：[`README.md`](README.md) 的「第一个程序」「生成 64 位 ELF 目标文件」。
- **做**：按 [`01-environment.md`](01-environment.md) §5 创建 `hi.asm`，运行并核对 `48 69`；再跑一次 `-E` 与 `-f elf64 -l`。
- **交付**：`hi.bin` 的十六进制、`hello.lst` 的 `mov`/`ret` 两行。
- **检查**：能解释 `B8 3C 00 00 00` 中哪部分是操作码、哪部分是立即数。

### Day 5 第一次测试

- **读**：[`docs/testing.md`](../testing.md) §1.1；[`tests/AGENTS.md`](../../tests/AGENTS.md) 的目录地图。
- **做**：

  ```sh
  ctest --test-dir build -C Debug --output-on-failure
  python tests/check_docs.py
  python tests/gen_test_docs.py --check
  python tests/doc_version.py --check
  ```

- **交付**：CTest 通过/失败/SKIP 数量；三条门禁输出。
- **检查**：能解释 SKIP 77 是「缺外部工具」，不是失败。

### Day 6 仓库地图与当前状态

- **读**：[`docs/index.md`](../index.md) §1–§2；[`docs/roles.md`](../roles.md)；[`docs/development-status.md`](../development-status.md) 的「最近完成/下一步」；`.ai/sessions/` 最新一份。
- **做**：画一张自己的目录地图：`src/`、`tests/`、`tools/`、`docs/`、`website/`、`.ai/` 各放什么。
- **交付**：地图 + 你选择的角色（D/T/ARCH/DOC/REL）。
- **检查**：能在 30 秒内说出「改文档先看哪、改数据行先看哪」。

### Day 7 第一次 L0：修一个真实小问题

- **读**：[`02-workflow.md`](02-workflow.md) §3.1、§8。
- **做**：找一个错别字或失效链接，只改一个受控文档：

  ```sh
  python tests/doc_version.py --bump docs/<文件>.md
  python tests/check_docs.py
  python tests/gen_test_docs.py --check
  python tests/doc_version.py --check
  git diff -- docs/<文件>.md
  ```

- **交付**：diff + 三条门禁输出；不要自行提交，等授权。
- **周验收**：构建、全量 CTest、文档门禁、L0 四项都完成。

## 第 2 周：看懂一条指令怎么变成字节

### Day 8 主流水线

- **读**：[`docs/high-level-design.md`](../high-level-design.md) §1；[`03-codebase-tour.md`](03-codebase-tour.md) §2。
- **做**：不看文档，凭记忆画 `preproc → lang_lexer → lang_parser →
  lang_ast/IR → lang_exec 或 lang_asm → lang_obj`。
- **交付**：手绘图拍照/文本版。
- **检查**：能指出 `lang_exec` 与 `lang_asm` 是两条分派路径。

### Day 9 词法

- **读**：[`syntax-v0.1.md`](../syntax-v0.1.md) §2–§4；`high-level-design` §2；`tests/lexer_diff/README`（如有）。
- **做**：跑 `ctest -R lexer_dfa_diff`；用 `-E` 看一段宏展开前后的文本。
- **交付**：一段源文本 → 记号清单（自己列，不必完全精确）。
- **检查**：能说清 `()`/`[]` 内外的换行规则差异。

### Day 10 语法与 AST

- **读**：[`syntax-v0.1.md`](../syntax-v0.1.md) §5–§9；`high-level-design` 中 `lang_parser`/`lang_ast` 段。
- **做**：在 `tests/golden/cases/` 选一个正常用例，读输入与期望输出；跑 `ctest -R "<用例名>"`（或 `ctest -R golden`）。
- **交付**：该用例的「输入 → AST/IR → 输出」三句话。
- **检查**：能区分语句、表达式、操作数三类节点。

### Day 11 指令数据表

- **读**：[`docs/guide-add-instruction.md`](../guide-add-instruction.md) 的检查清单；[`design-insn-tables.md`](../design-insn-tables.md)。
- **做**：在 `tools/insns.dat` 找一条你认识的指令，读它的形式、门控、编码字段；跑：

  ```sh
  python tests/check_insn_tables.py
  ```

- **交付**：该数据行的字段解释。
- **检查**：知道生成物是 `src/lang_insn_tables.h`，不得手改。

### Day 12 编码器

- **读**：`high-level-design` 中 `lang_asm` 段；[`design-insn-tables.md`](../design-insn-tables.md) 的匹配规则。
- **做**：用 `-l` 生成清单，核对 `mov eax, 60` 的 `B8 3C 00 00 00`；跑 `ctest -R "nasm_diff|iced_check"`。
- **交付**：一条「形式匹配 → 选编码 → 写字节」的说明。
- **检查**：能解释为什么不是 `C7 C0 3C 00 00 00`。

### Day 13 目标文件

- **读**：[`design-object-files.md`](../design-object-files.md)；`high-level-design` 中 `lang_obj` 段。
- **做**：分别生成 `bin`、`elf64`、`win64`，用 `-l` 对照；有 `llvm-readobj` 或 `objdump` 时看节头与符号。
- **交付**：三种格式的文件头/节表差异各一句。
- **检查**：知道 `-f` 决定 writer，`lang_asm` 只填中间表示。

### Day 14 周验收：讲清一条指令

- **做**：选一条简单指令，从源文件讲到目标字节，写 10 行说明；跑一次全量 Debug CTest。
- **交付**：说明 + 测试结果。
- **检查**：不依赖文档也能说清主链；遇到不确定的模块知道去哪查。

## 第 3 周：宏、执行、反汇编与质量

### Day 15 预处理与宏

- **读**：[`macro-system.md`](../macro-system.md)；`high-level-design` §3。
- **做**：写一个 `%define` + `%rep` 的小例子，跑 `-E`；对照宏展开结果。
- **交付**：源文件、展开结果、你观察到的规则。
- **检查**：能说清单行宏与多行宏的区别。

### Day 16 宏边界与 Golden

- **读**：`tests/golden/` 里 3 个宏相关用例；[`testing.md`](../testing.md) 的 Golden 规则。
- **做**：跑 `ctest -R golden`；挑一个失败/边界用例，读期望输出。
- **交付**：该用例覆盖的边界条件。
- **检查**：知道新增 Golden 要改哪些文件（cases/expected/CMake/test-cases）。

### Day 17 执行引擎

- **读**：[`design-execution-engine.md`](../design-execution-engine.md) §1–§8；[`reference/tatum-dbg.md`](../reference/tatum-dbg.md)。
- **做**：启动 `tatum-dbg`，用 `R`/`T`/`G` 或文档中的命令跑一小段；记录寄存器与内存变化。
- **交付**：一段 10 行会话记录。
- **检查**：知道执行引擎是离线模型，不是真实 CPU。

### Day 18 反汇编与往返

- **读**：[`design-disassembler.md`](../design-disassembler.md)；`high-level-design` 中 `lang_disasm` 段。
- **做**：用 `--disasm` 反汇编 `hi.bin`；把输出再汇编，核对字节。
- **交付**：往返命令与结果。
- **检查**：知道反汇编器与汇编器共用指令表；缺口不能靠改反汇编单边修。

### Day 19 诊断

- **读**：[`diagnostics.md`](../diagnostics.md) 的码空间与分级；`high-level-design` 中 `diag` 段。
- **做**：故意写一个错误输入，记录文件/行/列/码/文案；跑相关 Golden。
- **交付**：一条诊断的完整字段。
- **检查**：知道诊断文案是用户可见契约，改动通常要 L2。

### Day 20 CLI 与配置

- **读**：[`operations.md`](../operations.md) §4；`high-level-design` §1 的 `cli/opts/config`。
- **做**：跑 `tatum --help`、`--show-config default`、`--show-config actual`；改一个配置文件副本，观察优先级。
- **交付**：三份输出的差异。
- **检查**：知道命令行 > 配置文件 > 默认值。

### Day 21 周验收：为一个改动选测试

- **做**：假设你要改「一条诊断文案」，按 [`testing.md`](../testing.md) §1.1 列出要跑的全部命令；再假设改「一条数据行」，列出另一套。
- **交付**：两张验证清单。
- **检查**：能说清为什么纯文档不跑 CTest、数据行为什么要双配置。

## 第 4 周：独立完成一张卡

### Day 22 变更分级与 DoR

- **读**：[`change-control.md`](../process/change-control.md) §1；[`definition-of-ready.md`](../process/definition-of-ready.md) §2。
- **做**：拿 5 个假设改动（错别字、数据行、诊断文案、CLI 选项、架构 Non-goal）逐个定级，写需要 ADR/批准与否。
- **交付**：5 行定级表。
- **检查**：判断不清时知道按高一级。

### Day 23 写一张 L1 任务卡

- **读**：[`task-card.md`](../process/task-card.md)；[`02-workflow.md`](02-workflow.md) §4。
- **做**：选一个低风险 L1（补一条已核对的数据行、补一个 Golden 说明、改一个工具脚本的内部路径），写完整卡：目标、依据、级别、设计五要素、白名单、验证方式。
- **交付**：`.ai/task-cards/TC-<三位>-<slug>.md` 草稿；先不要实现。
- **检查**：请 `OWNER`/导师确认 `status: Confirmed` 后再写代码。

### Day 24 实现：红 → 绿

- **做**：按卡实现；先让测试红，再改到绿：

  ```sh
  ctest --test-dir build -C Debug -R <用例> --output-on-failure
  # 看到“实际 vs 期望”的失败
  # 改实现（只改白名单）
  ctest --test-dir build -C Debug -R <用例> --output-on-failure
  ```

- **交付**：红/绿两次输出。
- **检查**：红阶段不是环境失败；没有改 Golden 来“变绿”。

### Day 25 验证矩阵

- **做**：按卡里的验证方式跑：相关 CTest、全量 Debug、必要时 Release、生成物 `--check`、文档门禁。
- **交付**：命令 + 退出码 + 关键输出。
- **检查**：失败项要么修掉，要么写进卡的「偏离项」，不能口头带过。

### Day 26 文档与收尾

- **做**：升版受控文档；更新 [`development-status.md`](../development-status.md)、[`development-log.md`](../development-log.md)、`.ai/sessions/`；勾 DoD。
- **交付**：文档 diff 与交接记录。
- **检查**：`git diff` 只含白名单；`doc_version.py --check` 通过。

### Day 27 自评审与提交

- **读**：[`02-workflow.md`](02-workflow.md) §8.4；[`definition-of-done.md`](../process/definition-of-done.md) §3。
- **做**：按评审清单逐条自查；获授权后按提交格式提交。
- **交付**：提交信息 + 验证摘要。
- **检查**：提交信息含 TC/ADR 锚点；没有 `--no-verify`。

### Day 28 Capstone（选一个）

- **A（测试）**：为一条已文档化的既有行为补 Golden/断言，含 `test-cases.cmake` 与 `gen_test_docs.py`。
- **B（缺陷）**：复现一个已登记缺陷，补失败测试并修到绿（需卡）。
- **C（文档）**：把一篇 onboarding 文档在你的机器上逐步执行一遍，修正命令、预期输出与排错项（L0）。
- **D（工具）**：为 `tools/` 某个子目录补 README，说明入口、输入输出、是否门禁（L0/L1）。
- **交付**：可运行的改动 + 验证记录 + 文档同步。
- **检查**：改动在卡的白名单内；没有顺手重构。

### Day 29 Capstone 验证与复盘

- **做**：跑完整验证矩阵；把失败与修正写进卡的「偏离项」；更新 [`development-status.md`](../development-status.md)/[`development-log.md`](../development-log.md)/交接。
- **交付**：一页验证报告。
- **检查**：任何“未跑”的项都写明原因，不用“应该没问题”代替。

### Day 30 演示与反馈

- **做**：用 15 分钟讲：你改了什么、为什么这样改、怎么验证、还剩什么；把入门文档中误导你的地方提成 issue 或文档修正。
- **交付**：演示提纲 + 3 条 onboarding 改进建议。
- **检查**：能独立完成 L0/L1，能参与 L2 评审；不能解释的模块列入下一阶段学习清单。

## 每周固定门禁

```sh
# 代码相关（按需）
tools/build.sh -c both --test

# 文档相关（每周至少一次）
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check

# 站点（改了 docs/website 时）
cd website
npm ci
npm run docs:build
```

## 只有 1 小时的替代路径

如果每天只有 1 小时，把 30 天拉成 6 周：第 1 周只做 Day 1–5，第 2 周 Day 6–10，依此类推；周末验收不能省。不要跳过 Day 7（L0）与 Day 24（红→绿），这两步是后续所有工作的最小闭环。

## 完成后的下一阶段

- 接一张真实的 [`plan/roadmap.md`](../plan/roadmap.md) 任务卡；
- 选一个模块做「源码 + 设计文档 + 测试」三对照阅读；
- 尝试评审一个 ADR，写出影响面、被否决方案与验证缺口；
- 若走架构路线，读 `high-level-design` 与 `design-*` 文档，开始维护一张自己的模块图。

入门材料本身也要维护：发现命令过期、链接失效或术语不一致，按 [`02-workflow.md`](./02-workflow.md) 的 L0 流程修，不要只在聊天里说。
