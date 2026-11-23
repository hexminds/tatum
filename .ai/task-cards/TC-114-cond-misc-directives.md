---
card_id: TC-114
title: 条件与杂项指令补齐（%ifdirective / %iffile / %note / %pragma / %line / %! 引号形态）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T10:01:51+08:00
related_adr: [ADR-0078, ADR-0077, ADR-0074]
related_task: [TC-113]
related_inv: [INV-01]
---

# TC-114 条件与杂项指令补齐

## 目标

把 `nasm_macro_matrix` 5.7 / 5.12 / 5.13 / 5.14 的 **6 条 `gap`** 清零：
`%ifdirective`、`%iffile`、`%note`、`%pragma`（3 条）、`%line`；顺带落地它们
的 `%is*()` 函数形态（`%isdirective`/`%isndirective`/`%isfile`/`%isnfile`）与
`%!` 的引号形态。判据沿用 ADR-0074：与 nasm 3.02 **逐字节相同**。

## 依据

- 语义量自 nasm 3.02（`-f bin` 字节 + `-E` 展开 + 错误文案），数据点记在
  ADR-0078 §2；手册 5.7.10–5.7.12 / 5.12 / 5.13 / 5.14.1 作交叉验证。
- 决策与理由：ADR-0078（D1–D9）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`。

## 方案

| 特性 | 落点 |
| --- | --- |
| `%ifdirective`/`%ifndirective` + `%isdirective()`/`%isndirective()` | 新条件种类 `CA_DIR`/`CA_NDIR`；两张名字表（预处理器指令 / 汇编伪指令） |
| `%iffile`/`%ifnfile` + `%isfile()`/`%isnfile()` | 新条件种类 `CA_FILE`/`CA_NFILE`；引号串解码 + `file_is_readable()` 探测（`stat` 且须是普通文件） |
| `%note <msg>` | 消息走 `%error`/`%warning` 同一渲染路径后追加到预处理清单（`pp->listing`） |
| `%pragma <ns> <dir> [args…]` | `ignore` 无条件忽略；`preproc sane_empty_expansion` 记账（`PP.sane_empty`）；`limit` 改活动上限；其余静默忽略 |
| `%line n[+m] [file]` | `PP.line_off`/`line_inc`/`line_file` + `PP.cur_path`（include 相对搜索仍按真实路径），只影响报告 |
| `%!` + 引号串 | `pp_expand` 的 `%!` 分支接受 `TK_STRING` 变量名 |
| `%limit` 修正 | `current`/`reset` 分开；`maximum` 改 `0xffffffff`；上限 0 = 无上限 |

## 影响文件

- `src/preproc.c`：名字表 + 4 个条件种类 + 4 个 `%is*()` + `%pragma`/`%line`/
  `%note` + `%!` 引号形态 + `%limit`/`%rep` 上限口径
- `src/preproc.h`：`PP.sane_empty` / `PP.line_off` / `PP.line_inc` /
  `PP.line_file` / `PP.cur_path`
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`
- 测试：`tests/compare_nasm/nasm_macro_matrix.py`（6 条转 `same` + 新增 4 条）、
  `tests/unit/test_directives.c`（新增一节）
- 文档：`docs/adr/0078-*`（新增）+ `docs/adr/README.md`、
  `docs/macro-system.md`（新增「杂项指令」一节）、`docs/comparison/nasm-macro-gap-2026-11.md`、
  `docs/plan/roadmap.md` §12 P16、`docs/development-status.md`、
  `docs/development-log.md`、`tests/test-cases.cmake` + 重新生成的
  `docs/test-cases.md`

## 验收

- `nasm_macro_matrix`：全部用例与 `EXPECT` 零不符；5.7/5.12/5.13/5.14 六条
  转 `same`，`gap` 24 → 17（其中 1 条转成 `nasm_err` 登记）。
- CTest Debug/Release 全绿；`unit_tests.py` 全绿；七道文档门禁全绿。
- 逐字节对拍数据点：`%ifdirective` 的 `%` 前缀/裸名/无参/引号串、
  `%iffile` 的三种引号与不存在路径、`%note` 有无 `-l`、`%pragma limit rep`
  的生效与 `%limit` 四档、`%line` 的行号偏移与文件名、`%!` 引号形态。

## 不做

- `%ifusable`/`%isusable`/`%ifusing`/`%isusing`：依赖 `%use`，归 TC-117
  （理由见 ADR-0078 D1：先答 1 是谎报能力，先答 0 是静默 `diff`）。
- `%ifdirective` 的 `[]` 方括号形式：手册说有、实测 3.02 不认。
- `%note` 进汇编清单：需要 IR 侧信道，装饰性输出不值当（ADR-0078 D4）。
- `%line` 的 `#` 行首形式、`--no-line` 选项。
- `%pragma` 的 `output`/`list`/`debug` 具名指令：只接受不实现。

## 收口结果

- 5.7 节 **9/11 `same`**（2 条 `gap` 是 `%ifusable`/`%ifusing`，随 TC-117）、
  5.12 **1/1**、5.13 **6 条 5 `same` + 1 `nasm_err`**（`pragma-limit-enforced`
  两侧都按 `%rep` 超限报错，正是判据要的「报错也一致」）、5.14 **3/3**
  ——本卡目标 6 条 `gap` 全部清零。
- 宏矩阵 **155 条 117/13/24/1** → **161 条 129 same / 13 diff / 17 gap /
  2 nasm_err**，`EXPECT` 删 7 条登记、新增 6 条用例（`ifdirective-bare`、
  `iffile-quotes`、`pragma-limit-enforced`、`pragma-limit-zero`、
  `pragma-unknown`、`line-inc-name`），与 `EXPECT` 不符 **0**。
- CTest **280/280**（Debug + Release，各约 52–54 s）、`unit_tests.py` **268**、
  七道文档门禁全绿；`test_directives` 检查数 **1057 → 1205**。
- 诊断码 **460 → 464**（`PP086`–`PP089`），覆盖 **717 → 721**；ADR **77 → 78**；
  受控文档 **131 → 132** 份 / **2490 → 2514** 处 ID 引用。

## 留痕

1. **`%ifdirective` 答的是「本实现能力」，不是 NASM 表**：两张名字表必须与
   `pp_directive_depth()`/`COND_DIRS[]`/`exec_line()` 的 `%macro` 族分支、
   `lang_asm.c` 的 `asm_body()` 分派链**同源**，否则 `%ifdirective %rep` 说
   有、用到时 `PP070`。与 NASM 3.02 的差异是能力差：`align`/`struc`/`endstruc`/
   `istruc`/`at`/`iend`/`double`/`type` tatum 答 1 而 NASM 答 0（那边是 stdmac
   宏/格式相关），`dt`/`do`/`dy`/`dz`/`res*`/`incbin`/`sectalign`/`default` 等
   tatum 答 0。**别照手册列名抄**——手册的 `[db]` 方括号形式 3.02 实测不认。
2. **`%iffile` 只看「是不是普通文件」**：目录必须判假，`fopen()` 在 Windows 上
   对目录也能成功。落点是 `_stat64`/`stat` + `_S_IFREG`/`S_ISREG`。
   另外它**不搜索 include 路径**（`%pathsearch` 才搜），实参必须是引号串，
   否则 `PP087`——这条 NASM 也报错，可以放心收严。
3. **`%note` 只进预处理清单**：它既不是 warning 也不是 error，控制台与错误流
   都不该出现；消息恰为单个字符串常量时按字符串语义去引号（`note: plain`
   而不是 `note: "plain"`），否则整条走宏展开。汇编清单不渲染（ADR-0078 D4）。
4. **`%pragma` 未知命名空间/未知键一律静默**：手册明说不是错误。`limit` 的
   生效点是 `%rep` 校验，`0` 必须解释成「不限」——校验条件因此从
   `count > max` 改成 `max > 0 && count > max`，否则 `%pragma limit rep 0`
   反而全禁。
5. **`%limit maximum` 是 4294967295，不是 `INT64_MAX`**：`reset`/`default`
   等价于编译期默认值、`current` 才是活动值（被 `%pragma limit` 改过的那个）。
   第一版三档都返回同一个数，`%pragma limit` 因此看起来「没生效」。
6. **`%line` 的偏移会被算两遍**：`exec_line` 传给 `handle_line` 的记号已经带
   显示偏移，第一版按「源行号」再减一次 → `%line -101` → `AS240`。正确写法是
   `line_off += base - tv->v[0].line`（增量）。作用域按文件
   （`pp_do_stream()` 进出清/还原），且必须单独维护 `cur_path`，否则
   `%line` 之后同文件里的 `%include "x.inc"` 会按伪文件名找不到。
7. **`asm` 前端诊断仍不认 `%line`（BUG-025）**：清单与 `; file` 行标记跟着走，
   但 `--frontend=asm` 的**诊断行号**还是中间流行号。这是既有缺陷，ADR-0078 D6
   记为已知边界——**量错误行号时先 `-E` 出 `.pp` 再 `--frontend=lang` 编**。
8. **`%!` 只有「后接引号串」一种形态**：`%!{TATUM.X}` 在 3.02 里原样输出后在
   表达式层报错，不是语法。别为它加 `{}` 分支。
