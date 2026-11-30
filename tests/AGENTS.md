# 测试代码编写规范

> 测试策略、验证矩阵与判据的唯一出处是 [`../docs/testing.md`](../docs/testing.md)。
> 本文件只给目录地图、入口命令与新增测试的落点，不复制策略正文。

## 目录地图

| 路径 | 用途 | 入口 |
| --- | --- | --- |
| `tests/CMakeLists.txt` | 测试注册总入口 | `ctest` |
| `tests/unit/` | C 单元测试与 `nasm_macros` 移植用例 | `ctest -R test_` |
| `tests/golden/` | Golden 端到端用例、期望输出与 runner | `ctest -R golden` |
| `tests/compare_nasm/` | NASM/iced-x86 逐例对拍与对象结构检查 | `ctest -R nasm_diff`、`iced_check` |
| `tests/lexer_diff/` | C 实现与 JS DFA 解释器的词法差分 | `ctest -R lexer_dfa_diff` |
| `tests/fuzz/` | libFuzzer harness、字典与种子；短跑门禁 | `ctest -R fuzz_short`、`fuzz_smoke` |
| `tests/ubsan/` | UBSan 陷阱探针与报告 | 手动 |
| `tests/manual/` | 人工跨平台核对（ELF64） | 手动 |
| `tests/corpus/` | libjpeg-turbo SIMD 只读输入语料 | 数据，不直接运行 |
| `tests/report/` | HTML 测试报告模板；生成的 `index.html`/`cases/` 不入库 | `test-report` 目标 |
| `tests/test-cases.cmake` | 每个 CTest 用例的说明数据（手工维护） | `gen_test_docs.py --check` |
| `tests/gen_test_docs.py` | 生成 `docs/test-cases.md` | `--check`（CTest: `test_docs_sync`） |
| `tests/gen_diag_codes.py` | 生成 `docs/diagnostics.md` | `--check`（CTest: `diag_codes_check`） |
| `tests/check_*.py` | 文档、指令表、DFA、CPU 名称一致性门禁 | 见 `docs/testing.md` §2 |
| `tests/unit_tests*.py` | `tatum`、`tatum-dbg`、反汇编出口的黑盒测试 | CTest `unit_python`/`unit_dbg`/`unit_disasm` |
| `tests/Logo` | `unit_tests.py` 启动时打印的终端字标 | **不要删除** |

根目录 `Logo` 是已入库的 HEXMINDS TATUM 品牌字标，与 `tests/Logo` 内容
不同、用途不同，两者都保留。

## 新增测试放哪里

| 你要加的东西 | 放哪里 | 还要做什么 |
| --- | --- | --- |
| C 单元测试 | `tests/unit/test_*.c` | 加进 `tests/unit/CMakeLists.txt` 的 `add_test` 列表 |
| Golden 正常/错误用例 | `tests/golden/cases`、`expected`、`fail_cases` | 更新 `tests/golden/CMakeLists.txt` |
| NASM/iced 逐例对拍 | `tests/compare_nasm/` | 在脚本 `EXPECT` 表登记标签；缺口修掉后同步改标签 |
| 词法差分 | `tests/lexer_diff/` | 更新语料或差分脚本 |
| fuzz/长跑 | `tests/fuzz/` | 短跑注册 CTest；长跑写进说明 |
| 人工跨平台核对 | `tests/manual/` | 在脚本 docstring 写用法 |
| 用例说明 | `tests/test-cases.cmake` | 跑 `python tests/gen_test_docs.py`，**不得手改** `docs/test-cases.md` |
| 输入语料 | `tests/corpus/` | 只读；在 `README.md`/`UPSTREAM.md` 记版本与许可 |
| HTML 报告版式 | `tests/report/` | 生成物写到 `report/index.html`，不入库 |

## 约定

- 新增或修改 CTest 用例必须同步 `tests/test-cases.cmake`，再跑
  `gen_test_docs.py --check`。
- 依赖外部 NASM/iced-x86 的用例在工具缺失时以 77 退出（SKIP），不要
  把环境缺失伪装成失败或成功。
- 不得为通过测试放宽判据、删用例、改 Golden 或跳过测试
  （`AGENTS.md` §8）。
- 外部行为判责按 `docs/testing.md` §2 的口径：先按位宽用 iced-x86 解码，
  不默认 NASM 那侧对。
