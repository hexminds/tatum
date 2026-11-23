---
card_id: TC-116
title: 标准宏（__?…?__ 内置宏族、struc NAME, base、alignb、sectalign）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T17:58:35+08:00
related_adr: [ADR-0080, ADR-0074, ADR-0078]
related_task: [TC-115, TC-109]
related_inv: [INV-01]
---

# TC-116 标准宏

## 目标

把 `nasm_macro_matrix` 6.x 的 **13 条静默 `diff`** 与 **3 条 `gap`** 清零：
`__?…?__` 内置宏族、`struc NAME, base`、`alignb`、`sectalign`。判据沿用
ADR-0074：与 nasm 3.02 **逐字节相同**。6.x 是 P16 里唯一一整节都落在
`diff` 的地方——`diff` 对用户静默发生，优先级高于同级的 `gap`。

## 依据

- 语义量自 nasm 3.02（`-f bin` 字节 + `-E` 文本 + 错误文案）与标准宏源
  `macros/standard.mac`。24 个内置宏的值、类型与引号形态记在 ADR-0080 §2；
  其中三条只能实测得出：`__?PASS?__` 终趟是 2、`__?TIME_NUM?__` 是
  `HHMMSS`（171238）、`-E` 下 `__?BITS?__` 恒 16。
- 决策与理由：ADR-0080（D1–D8）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`；本卡把
  13 + 3 条登记项全部删掉，并新增钉值用例（不只 `%ifdef`，还要比字节）。

## 方案

| 特性 | 落点 |
| --- | --- |
| `__?…?__` 族 | `MK_BUILTIN` + 新字段 `Macro.stdmac`（借用静态名）；`%ifdef`/`%undef` 自动成立 |
| `__?FILE?__`/`__?LINE?__` | 前者复用 `string_encode`；后者取 `calltok->line`（宏体内 = 定义处），**不复用** `BUILTIN_LINE` |
| `__?BITS?__`/`__?PTR?__` | `PP.bits`（与 `%selbits()` 同源） |
| `__?PASS?__` | 新 `PP.pass`（`preproc` 前端 3、`asm`/`lang` 2），由 `run_stream_into()` 设 |
| `__?OUTPUT_FORMAT?__` | 新 `PP.ofmt`（裸标识符），由 `opt->format` 经 `format_name()` 传入 |
| `__?SECT?__` | 新 `PP.sect`（默认 `.text`），只在裸 `section NAME` 后更新；展开时用 `lex_line_quiet()` 重新词法 `[section <name>]` |
| 日期时间族 | `time()`+`localtime`/`gmtime`+`strftime`；`DATE_NUM`/`TIME_NUM`/`POSIX` 是数值 |
| 版本族 | 报方言兼容级别 3.02（D3） |
| `__?NASM_LIMITS?__` | 由 `PP_LIMITS[]` 生成（与 `%limit` 同源） |
| `struc NAME, base` | `asm_struc` 接受可选 `, <expr>`；`base` 已是结构字段，只需解析赋值 |
| `alignb` | `asm_align()` 加 fill 参数（0）；`struc` 上下文只推进偏移 |
| `sectalign` | 新 `asm_sectalign()`：单调增长当前节对齐，`on`/`off` 切标志，不改字节 |

## 影响文件

- `src/macro.h`：`Macro.stdmac`
- `src/preproc.h`：`PP.ofmt` / `PP.pass` / `PP.sect`
- `src/preproc.c`：内置宏注册与展开、`section` 跟踪、`pp_set_output_format()` /
  `pp_set_pass()`
- `src/lang_asm.c`：`asm_struc` 第二参数、`alignb`/`sectalign` 分派与实现、
  `nasm_opens_stmt()` 的语句头表
- `src/preproc.c`：`ASM_DIR_NAMES[]` 补 `alignb`/`sectalign`
- `src/diag_codes.def`：`AS248`
- `tests/compare_nasm/nasm_macro_matrix.py`：删 16 条 `EXPECT`、加钉值用例
- `tests/unit/test_directives.c`：内置宏族与 `section` 跟踪
- `tests/unit/test_nasm_macros.c`：`struc NAME, base` / `alignb` / `sectalign`

## 验收

- `nasm_macro_matrix`：6.x **17/17 `same`**，全表 `diff` 归零，`EXPECT` 零不符。
- `nasm_syntax_matrix`（58 条）与 `nasm_corpus_syntax`（71/71）不退化。
- CTest 双档全绿；`unit_tests.py` 全绿；七道文档门禁全绿。

## 不做

- `__?DEBUG_FORMAT?__` / `__?NASM_SNAPSHOT?__` / `__?ENDIAN?__`：nasm 3.02
  自身也未定义。
- `SOURCE_DATE_EPOCH`：3.02 实测不生效。
- 多节 `-f bin` 的对齐填充：既有 `diff`，本卡不动。
- `segment` / `absolute` 指令：tatum 没有，`__?SECT?__` 只有 `section` 一个
  更新源。
