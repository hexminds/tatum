# tools 目录

本目录放**开发期工具**：数据源、生成器、构建入口、基准、诊断、文档工具与取证脚本。产品代码在 `src/`，测试与门禁在 `tests/`；这里的东西除生成器外通常**不进 CTest**。

## 目录

| 路径 | 用途 | 是否门禁 |
| --- | --- | --- |
| `*.dat`、`lexer-dfa.json` | 指令、CPU、寄存器、交叉引用与 DFA 数据源 | 生成器输入 |
| `gen_*.py` | 由数据源生成头文件、DFA 产物与 NASM 宏包 | 由 `tests/check_*` 校验 |
| `build.py` | 统一构建入口（跨平台，Python 3 标准库） | 手动 |
| `bench/` | 汇编、反汇编、内存与预处理基准 | 不进 CTest |
| `diag/` | 开发期诊断与检视脚本 | 手动 |
| `docs/` | 文档链接检查与内联图渲染 | 手动 |
| `e2e/` | 真实 NASM 语料的端到端对拍 | 手动；`nasm_syntax_corpus.py` 由 CTest 调用 |
| `probes/` | 已发表结论背后的可重跑取证脚本 | 不进 CTest |
| `um/` | 用户手册示例校验 | 手动 |
| `bios-port/` | IBM 5150 BIOS 移植验证 | 手动 |

`tools/e2e/` 与 `tests/corpus/` 不是一回事：前者是**脚本**，后者是libjpeg-turbo SIMD 的**只读输入语料**。

## 旧路径迁移映射（TC-178，2026-11-30）

历史 ADR、`development-log.md` 旧条目与旧交接里的路径是记录时路径，未原地改写；需要重跑时按此表换算：

| 旧路径 | 新路径 |
| --- | --- |
| `tools/bench_assemble.py` | `tools/bench/bench_assemble.py` |
| `tools/bench_disasm.py` | `tools/bench/bench_disasm.py` |
| `tools/bench_memory.py` | `tools/bench/bench_memory.py` |
| `tools/corpus/` | `tools/e2e/` |
| `tools/audit_insn_coverage.py` | `tools/probes/audit_insn_coverage.py` |
| `tools/list_extensions.py` | `tools/diag/list_extensions.py` |
| `tools/check_doc_links.py` | `tools/docs/check_doc_links.py` |
| `tools/render_web_diagrams.py` | `tools/docs/render_web_diagrams.py` |

## 新文件放哪里

- 数据表 → `tools/` 根，配一个 `gen_*.py` 与 `tests/check_*`；
- 性能基准 → `tools/bench/`，不注册 CTest；
- 开发期定位脚本 → `tools/diag/`；
- 文档链接/渲染 → `tools/docs/`；
- 真实语料端到端 → `tools/e2e/`，输入语料放 `tests/corpus/`；
- 已发表结论的取证 → `tools/probes/`，结论落地后按 ADR-0008 开卡；
- 可重复回归 → 不放这里，放 `tests/` 并注册 CTest。
