---
title: 代码地图
doc_id: ONBOARDING-TOUR
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
source_of_truth: false
---

# 代码地图

> 目标：知道一个改动该进哪个目录、哪条流水线、哪类测试；不要求背下所有函数。分层与模块职责的权威是 [`../high-level-design.md`](../high-level-design.md)；本文是新人视角的索引。

## 1. 仓库顶层

```text
src/            C 源码：CLI、配置、预处理、词法、语法、执行、汇编、对象、反汇编、链接器（link/）、归档器（ar/）
tests/          C 单元测试、Python 黑盒、Golden、NASM/iced 对拍、fuzz、语料
tools/          数据源、生成器、构建入口、基准、诊断、文档工具、取证
docs/           规范、设计、ADR、计划、流程、状态（入口 index.md）
website/        VitePress 文档中心
.ai/            任务卡、交接记录、Bug 台账
.githooks/      pre-commit 文档门禁
include/        唯一公共头文件 tatum/tatum.h
```

`include/tatum/tatum.h` 是唯一的公共头文件（库入口 `tatum_run_file`/`tatum_run_stream`）；其余都在 `src/`，模块边界靠 `src/*.h` 的契约与 `CMakeLists.txt` 的链接关系维持。

## 2. 主流水线

```text
源文件
  │
  ├─ 方言/模式分派（cli/main）：--syntax tatum | nasm | masm | asm86
  │    × -E / --no-preprocess（ADR-0260；默认：tatum 汇编）
  │
  ├─ preproc（preproc.c / macro.c / expr.c / lexer.c）
  │    nasm/masm/asm86 的文本预处理器（内存流水线的前半段，或 -E 输出）；
  │    tatum 方言改走 lang_exec
  │
  ├─ lang_lexer（lang_lexer.c）
  │    新语言记号流（换行敏感）
  │
  ├─ lang_parser / lang_ast（lang_parser.c / lang_ast.c）
  │    模块、语句、表达式
  │
  ├─ lang_exec（lang_exec.c / exec.c / lang_eval.c）
  │    离线执行引擎（16/32/64 寄存器、64 KiB 扁平内存）
  │
  ├─ lang_ir（lang_ir.c）
  │    语句 IR：带源位置的记号序列
  │
  └─ lang_asm（lang_asm.c + lang_insn_tables.h + lang_cpu_tables.h）
       两趟汇编、模式匹配、编码、重定位
          │
          └─ lang_obj（lang_obj.c / dwarf.c / codeview.c）
               flat binary / ELF32 / ELF64 / COFF / Mach-O

独立工具（各自链接 tatum_core + opts）：
  tatum-dbg   dbg — 交互式汇编前端（ADR-0052）
  tatum-link  link/ — link_coff|link_elf|link_macho|link_omf → link_merge → link_*_out
  tatum-ar    ar/ — ar_omf|ar_coff|ar_elf → ar_lib
```

反汇编是反方向，但和汇编共用同一份指令数据源：`lang_disasm.c` 使用 `INSN_FORMS` / `INSN_DEFS` 等表；判据是**往返**（反汇编文本能被 `lang_asm` 重新汇编成同样的字节）。

## 3. 一次 `mov eax, 60` 的追踪

输入（`hello.asm`）：

```asm
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
```

命令：

```sh
build/bin/Debug/tatum -f elf64 -g -l hello.lst -o hello.o hello.asm
```

它经过：

1. **方言/模式分派**：不带 `--syntax` 时用默认的 `tatum` 方言，不运行文本预处理趟；`bits`/`global`/`section` 是汇编指令，稍后由 `lang_asm` 处理。
2. **lang_lexer**：把 `mov`、`eax`、`,`、`60` 变成带源位置的记号。
3. **lang_parser / lang_ast**：识别为一条指令语句，操作数是寄存器与立即数。
4. **lang_exec / lang_ir**：执行模块（本片段没有可展开的东西），渲染出 `lang_asm` 消费的语句 IR。
5. **lang_asm**：两趟汇编。第一趟确定标签/符号与指令长度；第二趟按 `lang_insn_tables.h` 的形式匹配 `mov r32, imm32`，选择 `B8+rd id` 编码，写出 `B8 3C 00 00 00`。
6. **lang_obj**：按 `-f elf64` 写 ELF64 ET_REL 节、符号与重定位；`-l` 同时写清单。
7. 清单里能看到：

```text
    4  00000000                           _start:
    5  00000000  B8 3C 00 00 00           mov eax, 60
    6  00000005  C3                       ret
```

读代码时按这条链找：`lang_lexer.c` → `lang_parser.c` → `lang_exec.c` → `lang_ir.c` → `lang_asm.c` → `lang_obj.c`（`preproc.c` 路径只在 `preproc`/`asm` 前端下适用）。不要从 `main.c` 一路读到底。

## 4. 按改动类型找入口

| 你要改 | 先读 | 主要文件 | 必跑 |
| --- | --- | --- | --- |
| 新增/修正指令 | `guide-add-instruction.md`、`design-insn-tables.md` | `tools/insns.dat`、`src/lang_asm.c` | 重生成、`check_insn_tables`、`nasm_diff`/`iced_check` |
| 新语言词法 | `syntax-v0.1.md` §2–§4、`high-level-design` §2 | `src/lang_lexer.c`、`tools/lexer-dfa.json` | `check_lexer_dfa`、`lexer_dfa_diff` |
| 预处理/宏 | `macro-system.md`、`high-level-design` §3 | `src/preproc.c`、`src/macro.c`、`src/expr.c` | Golden、宏用例、全量 CTest |
| 语法/语句 | `syntax-v0.1.md` §5–§9、`high-level-design` | `src/lang_parser.c`、`src/lang_ast.c` | Golden、负例、全量 CTest |
| 编码/重定位 | `design-insn-tables.md`、`design-object-files.md` | `src/lang_asm.c`、`src/lang_obj.c` | 逐字节对拍、对象结构检查 |
| 目标文件格式 | `design-object-files.md` | `src/lang_obj.c`、`src/dwarf.c`、`src/codeview.c` | 对象测试、外部工具核对 |
| 链接器（`tatum-link`） | `design-linker.md` | `src/link/link_main.c`、`src/link/link_*.c` | 链接器 Golden、全量 CTest |
| 归档写入器（`tatum-ar`） | `design-linker.md` §18/§22 | `src/ar/ar_main.c`、`src/ar/ar_*.c` | 归档器 Golden、全量 CTest |
| 反汇编 | `design-disassembler.md` | `src/lang_disasm.c` | 往返、`iced_check`、Golden |
| 执行引擎 | `design-execution-engine.md` | `src/exec.c`、`src/lang_exec.c`、`src/lang_eval.c` | 单元测试、`tatum-dbg` 手工核对 |
| 诊断 | `diagnostics.md`、`high-level-design` | `src/diag.c`、`src/diag_codes.def` | 重生成、Golden、stdout/stderr/rc |
| CLI/配置 | `operations.md`、`high-level-design` §1 | `src/cli.c`、`src/opts.c`、`src/config.c` | `--show-config` Golden、优先级测试 |
| 文档/索引 | `index.md`、`AGENTS.md` | `docs/`、`tests/check_docs.py` | 三条文档门禁 |
| 测试/工具 | `testing.md`、`tools/README.md` | `tests/`、`tools/` | 对应 CTest/手动脚本 |

## 5. 测试与工具的落点

| 你想验证 | 目录 | 入口 |
| --- | --- | --- |
| C 单元行为 | `tests/unit/` | `ctest -R test_` |
| 端到端 Golden | `tests/golden/` | `ctest -R golden` |
| 与 NASM/iced 逐例对拍 | `tests/compare_nasm/` | `ctest -R nasm_diff`、`iced_check` |
| C/JS 词法差分 | `tests/lexer_diff/` | `ctest -R lexer_dfa_diff` |
| fuzz/崩溃 | `tests/fuzz/` | `ctest -R fuzz_short`、`fuzz_smoke` |
| 真实语料 | `tools/e2e/` + `tests/corpus/` | `nasm_syntax_corpus.py`（CTest） |
| 取证/一次性分析 | `tools/probes/` | 目录 README |
| 基准 | `tools/bench/` | 手动 |
| 文档链接/图 | `tools/docs/` | 手动 |

`tools/e2e/` 是脚本，`tests/corpus/` 是只读输入语料，二者不是一回事。

## 6. 调试入口

```sh
# 选项与诊断码
build/bin/Debug/tatum --help
build/bin/Debug/tatum --show-config actual

# 只看宏展开
build/bin/Debug/tatum -E macro.asm

# 写清单，核对每条指令的偏移与字节
build/bin/Debug/tatum -f elf64 -g -l out.lst -o out.o in.asm

# 反汇编 flat binary
build/bin/Debug/tatum --disasm --disasm-bits 64 code.bin

# 交互式逐行汇编
build/bin/Debug/tatum-dbg

# 把 OMF 对象链接成 MZ EXE
build/bin/Debug/tatum-link -o app.exe app.obj

# 建一个 Microsoft Library 并用 -l 拉回
build/bin/Debug/tatum-ar r app.lib app.obj lib.obj
build/bin/Debug/tatum-link -e start -o app.exe -l app.lib app.obj
```

`tatum-dbg` 的命令表、回显与回滚规则见 [`../reference/tatum-dbg.md`](../reference/tatum-dbg.md)。

测试定位：

```sh
ctest --test-dir build -C Debug -R <用例名> --output-on-failure
python tests/unit_tests.py -k <子串>
```

## 7. 按角色的阅读顺序

| 角色 | 第一周读 | 第二周读 |
| --- | --- | --- |
| 开发者 | `README` → `environment` → `high-level-design` §1 → `syntax-v0.1` §2–§9 | `lang_asm.c` → `design-insn-tables` → `design-object-files` |
| 测试 | `testing` → `tests/AGENTS.md` → `codebase-tour` | `compare_nasm` → `golden` → `fuzz` |
| 架构/评审 | `charter` → `high-level-design` → `design-*` 文档 | `adr/README` → 相关 ADR → `traceability` |
| 文档/发布 | `index` → `glossary` → `document-versioning` | `operations` → `website/` |

## 8. 三条读代码原则

1. **先看数据流，不看函数清单**：从输入文件到输出字节，按 §2 的流水线找，不要从 `main.c` 逐行读。
2. **先看测试，再看实现**：Golden/差分用例通常比实现更清楚地说明「什么是正确」。
3. **先看单一事实源**：行为定义在 `syntax-v0.1`/`macro-system`/ `design-*`，实现与注释冲突时以文档为准；发现冲突按 `AGENTS.md` §10 停手记录。

下一步：[`tutorial-30-days.md`](./tutorial-30-days.md)。
