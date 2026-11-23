---
card_id: TC-113
title: 预处理器函数补齐（25 个函数 + %is*() 谓词族）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T09:26:45+08:00
related_adr: [ADR-0077, ADR-0074]
related_task: [TC-112]
related_inv: [INV-01]
---

# TC-113 预处理器函数补齐

## 目标

把 `nasm_macro_matrix` 5.5 节（预处理器函数）26 条用例里的 **25 条 `gap`**
清零，并顺带开掉 5.3 节最后一条 `gap`（`%define G(a+)` 卡在 `%count`）。
判据沿用 ADR-0074：与 nasm 3.02 **逐字节相同**，`EXPECT` 表同步删登记项。

## 依据

- 语义全部量自 nasm 3.02（`nasm -f bin` 字节 + `nasm -E` 展开），数据点记在
  ADR-0077 §2；**`%selbits` 例外：`-E` 的 BITS 上下文与真实汇编不同，只信字节**。
- 决策与理由：ADR-0077（D1–D10）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`。

## 方案

| 分组 | 函数 | 落点 |
| --- | --- | --- |
| 数值 | `%abs` `%eval` `%hex` `%count` `%find` `%findi` `%strlen` `%ord` `%limit` | 新增 `ppfunc_expand()` 分派 + 各处理函数 |
| 字符串 | `%str` `%substr` `%strcat` `%hs2b` `%b2hs` `%chr` `%num` `%env` `%realpath` `%pathsearch` `%depend` | 同上；`%str` 由特判并入表 |
| 选择/空 | `%sel` `%cond` `%selbits` `%null` `%map` `%tok` | 惰性展开；`%selbits` 需 `PP.bits` |
| 谓词 | `%is*()` 26 个（`%is`/`%isn`/`%isdef`…`%ismacro` 及负向） | 构造 `[占位, 实参…]` 复用 `cond_*()` |

## 影响文件

- `src/preproc.c`：函数分派表 + 25 个处理函数 + `%is*()` 族 + `bits` 跟踪 +
  `cond_expr()` 增 `negate` 参数 + `cond_defined()` 认函数名
- `src/preproc.h`：`PP.bits`
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`
- 测试：`tests/compare_nasm/nasm_macro_matrix.py`（删 5.5 的登记项 + 新增
  直接测 `%map`/`%count` 口径的用例）、`tests/unit/test_directives.c`（新增一节）
- 文档：`docs/adr/0077-*`（新增）+ `docs/adr/README.md`、
  `docs/macro-system.md`（新增「预处理器函数」一节）、
  `docs/comparison/nasm-macro-gap-2026-11.md`、`docs/plan/roadmap.md` §12 P16、
  `docs/development-status.md`、`docs/development-log.md`、
  `tests/test-cases.cmake` + 重新生成的 `docs/test-cases.md`

## 验收

- `nasm_macro_matrix`：全部用例与 `EXPECT` 零不符；5.5 节 26 条全 `same`。
- 5.3 节 31 条全 `same`（`a+` 随 `%count` 落地）。
- CTest Debug/Release 全绿；`unit_tests.py` 全绿；七道文档门禁全绿。
- 逐字节对拍数据点：26 个函数各 ≥1 条 + 边界（`%abs(INT64_MIN)`、`%hex(-1)`、
  `%num` 的位数/进制矩阵、`%ord` 索引、`%substr` 负长度、`%count` 三个展开口径、
  `%map` 三种分组形态、`%selbits` 三种模式）。

## 不做

- `%isdirective`/`%isndirective`、`%isfile`/`%isnfile`：依赖 `%ifdirective`/`%iffile`，
  归 TC-114。
- `%isusable`/`%isusing`：依赖 `%use`，归 TC-117。
- `%pragma limit`：`%limit` 的 `reset`/`current` 暂等价，TC-114 落地后可动。
- `%limit` 认 NASM 的限制名（`passes`/`macro-tokens`/…）：一律返回 0。

## 收口结果

- 5.5 节 **39 条 39 `same`**（原 26 条 1 same / 25 gap；本卡新增 13 条钉口径
  与边界：`%count` 三个展开口径、`%map` 三种分组形态、`%abs(INT64_MIN)`、
  `%hex(-1)`、`%num` 的位数/进制/负进制、`%ord` 区间、`%substr()` 缺省长度）。
- 5.3 节 **31 条 31 `same`**（`a+` 贪婪形参随 `%count` 落地）。
- 宏矩阵 **142 条 77/13/51/1** → **155 条 117 same / 13 diff / 24 gap /
  1 nasm_err**，`EXPECT` 删 27 条登记（65 → 38），与 `EXPECT` 不符 **0**。
- CTest **280/280**（Debug + Release，各约 54 s）、`unit_tests.py` **268**、
  语料 `nasm_corpus_syntax` **71/71**、七道文档门禁全绿。
- 诊断码 **453 → 460**（`PP079`–`PP085`），覆盖 **704 → 717**；ADR **76 → 77**；
  受控文档 **131** 份 / **2490** 处 ID 引用；`test_directives` 检查数
  **1057**。

## 留痕

1. **空展开的空白归属不是小事**：`%sel` 越界 / `%null` / `%!NAME` 命中空
   展开时，被替换记号的空白必须交给**后一个**记号，否则 `db %sel(0,x), 3`
   渲染成 `db, 3`（nasm 是 `db , 3`，且多空格一样折叠成一个）。非空展开同理
   （`pf_fix_lead()`），漏了就是 `db20`/`dbhi` 一类黏连。ADR-0077 D3.1。
2. **`&` 形参修饰符不是「要求展开」**：它是「实参展开后**转引号字符串**」。
   按「忽略」实现时 `%map(q,1,2)` 出 `01 02` 而不是 `'1','2'`——**静默**错
   字节，而且矩阵当时没有直接测 `%map` 的用例（`fn-map` 被 `%count` 的惰性
   口径吃掉了）。缺口清零时必须补「真正测到它」的用例。
3. **`%ifnum -12` 判假是类错误不是个案**：`CA_NUM` 原先要求「恰好一个
   `TK_NUMBER`」，任何带符号字面量都掉进去。`cond_kind()` 剥一层符号后
   `%if`/`%elif`/`%isnum` 三条路径同时受益。
4. **`%count` 只做 `%[...]` 间接展开**：单行宏与嵌套函数调用一概不展开。
   代码里因此**不能**复用 `pf_arg_text()` 那种「先展开」的辅助函数。
5. **`%strlen`/`%ord`/`%b2hs`/`%hs2b`/`%strcat` 遇非字符串实参要字符串化**
   （按记号文本），不是报 `PP080`：`%strlen(12)`=2、`%b2hs(0x4142)`
   出 `'307834313432'`。报错才是偏差——第一版就错在这里。
6. **`%limit` 用 tatum 自有键名**（`rep`/`macro-levels`/`include`），
   `errors` 之类 NASM 键返回 0 而不是猜一个默认值：`--max-errors` 不在
   预处理器视野里，猜出来的数字是假的。
7. **`%selbits` 只能看字节**：`nasm -E` 的 BITS 上下文不可信（`[bits 32]`
   后仍打 `db 1`，字节是 `02`）。
8. **`%map` 的 `()` 与省略括号是两回事**（手册 5.5.14 特意点明）：`()` 是
   **一个空固定参数**，省略才是无固定参数。第一版把 `()` 当空列表，
   `w:()` 拼成 `w((),1)`。
