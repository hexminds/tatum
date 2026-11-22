---
card_id: TC-111
title: 单行宏机制补齐（%[...]、%? 族、%,、%clear、%defalias 家族、%idefstr/ideftok、%substr 语义、=/<> 比较）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T06:10:00+08:00
related_adr: [ADR-0075, ADR-0074]
related_task: [TC-110]
related_inv: [INV-01]
---

# TC-111 单行宏机制补齐

## 目标

把 `nasm_macro_matrix` 里**静默错字节**与「单行宏家族」的缺口清零：
18 条 `diff` 中 17 条在这一卡，另有 `%defalias` 家族与字符串指令共 12 条 `gap`。
判据沿用 ADR-0074：与 nasm 3.02 **逐字节相同**，`EXPECT` 表同步删登记项。

收口结果：矩阵 **130 条 38 same / 18 diff / 73 gap** →
**136 条 63 same / 13 diff / 59 gap / 1 nasm_err**（新增 6 条用例登记本卡
新钉住的口径）。5.3 单行宏 31 条 **29 same**、5.4 字符串指令 **7/7 same**。

## 依据

- 取证与分块：`docs/comparison/nasm-macro-gap-2026-11.md` §3（5.3/5.4 两节）。
- 决策与理由：ADR-0075（D1–D11，含三处破坏性变更与严格侧偏离）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT` 表——修好一条
  必须删一行，否则红。

## 做了什么

| 项 | 语义（nasm 实测） | 落点 |
| --- | --- | --- |
| `%[...]` | 括号内**完整展开**后取文本当宏名，是宏再展一层，否则结果即内容 | `handle_mref_bracket()` + `find_bracket()`，新码 `PP076` |
| `%?`/`%??`/`%*?`/`%*??` | 调用拼写 / 声明拼写；`*` 形态同义 | `self_name_ref()`/`push_ident_at()`，宏体构建时合成 `TK_MREF` |
| `%,` | 紧随形参非空才产逗号 | `substitute_args()`，宏体构建时合成 `TK_MREF ","` |
| `%clear` / `%clear defalias` | 只清单行宏 / 只清别名 | `handle_clear()` + `ms_clear_single()`/`ms_clear_alias()` |
| `%defalias`/`%idefalias`/`%undefalias`/`%if(def)alias`/`%aliases on\|off` | 不复制宏体，按 target **当前**定义展开 | `MK_ALIAS` + `Macro.target` + `macro_resolve()` 链解析；`PP.aliases_off` |
| `%idefstr`/`%ideftok` | 大小写不敏感变体 | `define_str_macro(..., icase)` |
| `=` / `<>` | 等于 / 不等于（相等层级） | `expr.c` 的 `parse_eq`；`lang_parser.c` 的 `bin_prec` + `lang_eval.c`；两处词法合并表 |
| `f()`（有形参的单行宏） | **一个空实参**（`%define f()` 才是 0 个） | `parse_args(..., empty_as_one, ...)` |
| `%strcat` | 逗号可选 | `handle_strcat()` 逐记号取参 |
| `%substr` | 缺省长度 1；start ≤ 0 当 1；越界空串；负长度到 `len+n`；长度必须跟在逗号后 | `handle_substr()` 重写 + `expr_field_end()` |
| `PP063`/`PP064`/`PP065` | error → **warning**（NASM 静默，tatum 告警） | `diag_codes.def` + 三处 `diag_warn_c` |

## 影响文件

- `src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/macro.c`
- `src/expr.c` / `src/lang_parser.c` / `src/lang_eval.c` / `src/lexer.c` /
  `src/lang_lexer.c`
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`
- 测试：`tests/compare_nasm/nasm_macro_matrix.py`（`EXPECT` 删 19 条、加 6 条用例）、
  `tests/unit/test_directives.c`（新增 1b 节 14 个检查）、
  `tests/golden/{cases,expected}/str_substr` 与 `str_strcat`、
  删除 `tests/golden/fail_cases/fail_substr_{index,range,length}.tasm` 及其
  CTest 注册与用例说明
- 文档：`docs/adr/0075-*`（新增）+ `docs/adr/README.md`、
  `docs/comparison/nasm-macro-gap-2026-11.md`、`docs/plan/roadmap.md` §12 P16、
  `docs/development-status.md`、`docs/development-log.md`、
  `tests/test-cases.cmake` + 重新生成的 `docs/test-cases.md`

## 验收

- `nasm_macro_matrix`：136 条与 `EXPECT` 零不符；5.3 只剩 `define-greedy-modifier`
  一条 `gap`（卡在 `%count`，属 TC-113）。
- CTest 280/280（Debug）；`unit_tests.py` 268；六道文档门禁全绿。
- 新语义与 nasm 逐字节对拍：`%substr` 12 个数据点、`%[...]` 4 例、
  `%?` 族 4 例、`%,` 2 例、别名链 5 例 —— 全部 `SAME`。

## 不做（转后续卡）

- `a+` 贪心形参与 `%count()`：前者 TC-112 的形参规格，后者 TC-113。
- `%substr` 的函数形态（缺省长度 -1）、其余 24 个预处理器函数：TC-113。
- 剩余 13 条 `diff`（6.x 标准宏 `__?FILE?__` 族）：TC-116。
- 5.5/5.6/5.10–5.14 的 59 条 `gap`：按 roadmap §12 P16 分卡推进。

## 留痕

- `%[...]` 的「原地改 + 回扫」写错过一次（多展一层），改成构建式才对；
  最终实现是直接 `pp_expand` 括号内切片。
- `exec_source` 的字节级快路径（`!pp->line_changed` 直接吐原文）会掩盖改动，
  新分支忘记置 `line_changed` 时现象是「看起来没命中」。
- `PP` 新字段必须在 `pp_init()` 里初始化：`malloc` + 逐字段赋值，漏了读到
  `0xCC`，表现为 `%aliases` 永远 off（`%aliases-off` 用例此前「通过」是假的）。
