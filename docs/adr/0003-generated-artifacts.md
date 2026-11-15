---
title: 生成物必须由生成器产出且逐字节一致
adr_id: ADR-0003
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-15
source_of_truth: true
---

# ADR-0003 生成物必须由生成器产出且逐字节一致

- **状态**：Accepted
- **日期**：2026-11-15（回溯记录）
- **影响范围**：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h`、
  `docs/test-cases.md`、词法 DFA 产物、`docs/web/img/*.svg`
- **相关**：`AGENTS.md` §5.1、§7.1

## 1. 背景与问题

仓库里有若干内容由脚本生成：指令表与 CPU 表头文件、测试用例文档、
词法 DFA 的 JS/SVG/语料、网站图示。生成物一旦被手工修改，下一次生成
就会覆盖掉修改，或反过来让生成器与产物长期不一致——两种情况下，
「以为改了」和「实际行为」会分叉。

问题是：生成物能不能手工微调，一致性怎么保证。

## 2. 决策

生成物**只由生成器产出**，与生成器逐字节一致；每个生成器配一个检查
脚本，在验证矩阵中强制执行。改需求时改源头（数据文件或生成器），
再重新生成，不得直接改产物。

| 生成物 | 生成器 | 检查 |
| --- | --- | --- |
| `src/lang_insn_tables.h`、`src/lang_cpu_tables.h` | `tools/gen_insn_tables.py`、`tools/gen_cpu_tables.py` | `tests/check_insn_tables.py` |
| `docs/test-cases.md` | `tests/gen_test_docs.py` | `--check` |
| `docs/web/js/lexer-dfa.js`、`tests/lexer_diff/corpus.json`、`docs/img/lexer-dfa.svg`、`syntax-v0.1.md` §2.5 AUTOGEN | `tools/gen_lexer_dfa.py` | `tests/check_lexer_dfa.py` |
| `docs/web/img/*.svg` | `tools/render_web_diagrams.py` | 重新渲染后检查 `git diff` |

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 允许手工微调生成物 | 下次生成即丢失；或长期不再生成，产物与生成器漂移且无人察觉 |
| 生成物不入库，构建时生成 | 要求使用者安装 Python 与生成期依赖；代码评审看不到表内容，diff 失去意义 |
| 只靠代码评审纪律，不加检查脚本 | 纪律不可执行；生成物与生成器不一致时，评审者无法逐字节确认 |

## 4. 后果

**正面**

- 表内容可评审、可 diff、可追溯；生成器与产物不一致会在 CI/本地
  立即暴露。
- 生成器的幂等性缺陷也会被 `--check` 顺带发现。

**负面**

- 改一行数据要走「改数据 → 生成 → 跑检查 → 提交」四步，比手改慢。
- 生成器成为关键路径：生成器有 bug 时，所有相关批次都阻塞。
- 给生成物加 frontmatter 之类的元数据，必须改生成器而不能改文件
  （见 ADR-0003 与本批 frontmatter 改造的处理）。

## 5. 复审触发条件

- 出现生成器无法表达、又必须交付的内容，导致「只能手改」的局面。
- 某个检查脚本的执行时间超过可接受阈值，实际被跳过。
- 生成器与产物出现两次以上「检查通过但语义错误」（检查只比字节，
  不能验证语义正确性）。

## 6. 依据

- `AGENTS.md` §5.1 生成物规则（四条）、§7.1 生成器与验证工具。
- `tests/gen_test_docs.py`、`tests/check_insn_tables.py`、
  `tests/check_lexer_dfa.py` 的实现。
