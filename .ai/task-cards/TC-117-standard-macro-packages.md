---
card_id: TC-117
title: 标准宏包（`%use`、能力谓词与六个内嵌包）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
completed: 2026-11-23
related_adr: [ADR-0081, ADR-0074, ADR-0078, ADR-0080]
related_task: [TC-110, TC-114, TC-116]
related_inv: [INV-01]
---

# TC-117 标准宏包

## 目标

把 `nasm_macro_matrix` 最后 8 条 `gap` 清零：5.7 的 `%ifusable`/
`%ifusing` 两条，7.x 的 `altreg` / `smartalign` / `fp` / `ifunc` /
`masm` / `vtern` 六条。判据沿用 ADR-0074：与 nasm 3.02 **逐字节相同**。
每个包另补一条功能用例，避免「只验证加载成功」的假阳性。

## 依据

- 语义量与源码事实：ADR-0081 §2（NASM 3.02 `asm/preproc.c`、
  `macros/*.mac`、`macros.pl`、`asm/floats.c`；本机 `-f bin` 取证）。
- 决策与理由：ADR-0081 D1–D8。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`；8 条登记
  项全部删除，新增功能用例未登记即按 `same` 判。

## 方案

| 特性 | 落点 |
| --- | --- |
| `%use` + 包表 | `src/preproc.c` 新增 6 项静态包表、`PP.use_loaded[]`、`handle_use()` |
| 内嵌包源码 | 新 `src/nasm_use_pkgs.h`（BSD-2-Clause 头 + 六个宏源码字符串数组） |
| 包源码执行 | `exec_source()` 内存行源；临时换 `out`/`listing`/`line_markers` 为丢弃态 |
| 能力谓词 | `COND_DIRS` 与 `PP_FUNCS` 增 usable/using 四种参数与 12+4 个名字 |
| `floatize` / `ilog2` token | `MacroBuiltin` 增三类；`expand_macro_at()` 在实参展开后转专用函数 |
| `Inf`/`NaN`/`SNaN` 标记 | 无参内建展开为不透明名，只由 `floatize` 识别 |
| MASM `ptr`/`flat` | `PP.masm_loaded` 打开时，`exec_line()` 写出前做记号改写 |
| 诊断 | `PP098`–`PP103`（`src/diag_codes.def` + 重生成表与文档） |

## 影响文件

- `src/macro.h`：`MacroBuiltin` 三类新内建
- `src/preproc.h`：`PP.use_loaded[]` / `PP.masm_loaded`
- `src/preproc.c`：`%use`、能力谓词、包执行、内建 token、MASM 改写
- `src/nasm_use_pkgs.h`：六个包的宏源码（新增，带 NASM 版权头）
- `src/diag_codes.def`：`PP098`–`PP103`
- `tests/compare_nasm/nasm_macro_matrix.py`：删 8 条 `EXPECT`，加功能用例
- `tests/unit/test_nasm_macros.c` 或 `test_directives.c`：`%use`、谓词、
  未知包负例、浮点/ifunc/MASM 改写
- `docs/macro-system.md`、`docs/comparison/nasm-macro-gap-2026-11.md`、
  `docs/development-log.md`、`docs/development-status.md`、`docs/plan/roadmap.md`

## 验收

- `nasm_macro_matrix`：7.x 6/6 `same`、5.7 两条转 `same`，全表 `diff`/`gap`
  均为 0，`EXPECT` 零不符；六个包各至少一条功能用例逐字节相同。
- `nasm_syntax_matrix`（58 条）与 `nasm_corpus_syntax`（71/71）不退化。
- CTest Debug/Release 全绿；`unit_tests.py` 全绿；七道文档门禁全绿。
- 诊断码 479，覆盖表无空洞、无僵尸码。

## 不做

- 用户侧 `default rel` / `[default]`：NASM 包里那一行只在加载时被吞掉，
  不把它变成 tatum 的新语法。
- `float80*`/`float128*` 做任意精度十进制换算：best-effort，已知偏离入档。
- 允许外部文件覆盖内嵌包或用 `-I` 搜索包：NASM 不做，保持编进二进制。
- 修 `__USE_<PKG>__` 别名的 NASM 笔误：修了会静默改用户分支。
