---
card_id: TC-112
title: 多行宏参数规格补齐（MIN+ 贪婪、MIN-* 无上界、%{A:B} 范围、%+N/%-N 条件码、%unimacro、默认值补齐口径）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T08:00:00+08:00
related_adr: [ADR-0076, ADR-0074]
related_task: [TC-111]
related_inv: [INV-01]
---

# TC-112 多行宏参数规格补齐

## 目标

把 `nasm_macro_matrix` 5.6 节（多行宏）剩下的 **8 条 `gap`** 清零，并修掉
写卡时发现的第 9 处偏差（带默认值时 `%0` 的口径）。判据沿用 ADR-0074：
与 nasm 3.02 **逐字节相同**，`EXPECT` 表同步删登记项、防止「修好了但忘了
改标签」漂移。

8 条 `gap`：`greedy-param`、`param-range`、`param-range-rev`、
`param-range-neg`、`default-unbounded`、`condcode-invert`、
`condcode-check`、`unimacro`。

## 依据

- 语义全部量自 nasm 3.02（`nasm -e` / `nasm -f bin`），数据点记在 ADR-0076 §2。
- 决策与理由：ADR-0076（D1–D6，其中 D3 是**破坏性**的 `%0` 口径变更）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`。

## 方案

| 项 | 语义（nasm 实测） | 落点 |
| --- | --- | --- |
| `MIN+` 贪婪 | 最后一个形参吸收剩余实参（逗号连接），`argc = min` | `handle_macro_def()` 置 `Macro.greedy`；`invoke_multiline()` 入帧前合并 |
| `MIN-*` 无上界 | `max_params = INT_MAX`，复用重载匹配与 overlap 检查 | 同上 |
| 默认值补齐 | 补到 `min + n_defaults`（截断到 `max`），`%0` 取补齐后个数 | `invoke_multiline()` 的补齐循环 + `MacroFrame.padding` |
| `%{A:B}` / `%{A}` | 正/反向连接；负索引按补齐后个数；越界报 `PP077` | `body_substitute()` 识别 `%`+`{`…`}` |
| `%+N` / `%-N` | 条件码校验 / 反转，输出小写；15 对反向表；非条件码报 `PP078` | `body_substitute()` 识别 `%+`/`%-`+数字；静态对照表 |
| `%unimacro` | 与 `%unmacro` 同语义（按名删、不看计数） | `handle_unimacro()` + 指令分派 |

## 影响文件

- `src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/macro.c`
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`
- 测试：`tests/compare_nasm/nasm_macro_matrix.py`（删 8 条登记、加 6 条用例）、
  `tests/unit/test_directives.c`（新增 1c 节）
- 文档：`docs/adr/0076-*`（新增）+ `docs/adr/README.md`、`docs/macro-system.md`
  （§3.6 `%0` 口径、§4.2 参数规格、§4.3 替换表）、
  `docs/comparison/nasm-macro-gap-2026-11.md`、`docs/plan/roadmap.md` §12 P16、
  `docs/development-status.md`、`docs/development-log.md`、
  `tests/test-cases.cmake` + 重新生成的 `docs/test-cases.md`

## 验收

- `nasm_macro_matrix`：全部用例与 `EXPECT` 零不符；5.6 节 19 条全 `same`。
- CTest Debug/Release 全绿；`unit_tests.py` 全绿；六道文档门禁全绿。
- 逐字节对拍：贪婪（`1+`/`2+`）、范围（正/反/负/单值/越界）、条件码 15 对
  全表、`1-*` 补齐、`%unimacro` 共 30+ 数据点全部 `SAME`。

## 不做

- `0+`：NASM 的退化形态（`%0`=0、`%1` 空），报 `PP012`。
- `%unmacro`/`%unimacro` 的按签名删除：仍按名删全部重载（既有行为）。
- `%rotate` 与贪婪的交互：贪婪下 `argc = min`，旋转无意义。
- 5.5 预处理器函数（TC-113）、5.10–5.14 条件/上下文杂项、6.x/7.x 标准宏
  与宏包（TC-116 / TC-117）。

## 收口结果

- 5.6 节 **25 条 25 `same`**（原 19 条 11 same / 8 gap；本卡新增 6 条用例）。
- 宏矩阵 **136 条 63/13/59** → **142 条 77 same / 13 diff / 51 gap / 1 nasm_err**，
  `EXPECT` 删 8 条。
- CTest **280/280**（Debug + Release）、`unit_tests.py` **268**、语料
  `nasm_corpus_syntax` **71/71**、六道文档门禁全绿。
- 诊断码 **451 → 453**（`PP077` 范围越界、`PP078` 非条件码），覆盖
  **696 → 704**；ADR **75 → 76**；受控文档 **130** 份 / 2458 处 ID 引用。

## 留痕

1. **越界守卫要用数组真实长度**：补齐上界从 `max_params` 改成
   `min + 默认值个数` 后，`%N` 分支若继续假设「数组补满 `max_params`」就会
   越界读——语料 `simd/x86_64/jchuff-sse2.asm` 直接段错误。守卫改成
   `(size_t)idx > mf->args.n`；**不能用 `actual_nargs`**，默认值解析期间它
   还是补齐前的旧值，会让「默认值引用更早参数」失效。
2. **条件码反向不能推规则**：`pe↔po` 是唯一不在 `n` 上做文章的一对；
   按「加/去 `n`」实现会错三对。15 对表逐条量自 `nasm -E`。
3. **矩阵没覆盖的偏差要靠写卡时的对拍发现**：`%0` 的补齐口径藏了一整轮，
   因为原用例只测 `%1`/`%2`。凡「一个概念有多个可观测量」（`%0`、
   `%{A:B}`、负索引）要各测一遍。
4. **`%{-1}` 不是参数范围**：范围语法只认 `<num>` 与 `<num>:<num>`；NASM
   对 `%{-1}` 会回落到 `%-1` 条件码形式并报「不是条件码」，本实现直接报
   `PP077`。两者都拒，只是诊断文字不同。
5. **`%macro d 1 9` 仍是 `PP015`**：NASM 是「告警 + 忽略该默认值」，tatum
   报错。要改得先给 `PP015` 找新使用点（删码会破坏前缀内无空洞），
   记在报告 §6.4。
