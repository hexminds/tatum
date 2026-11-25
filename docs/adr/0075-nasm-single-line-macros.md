---
title: 单行宏与表达式向 NASM 对齐（%[...]、%? 族、%defalias、`%substr` 语义与 `=`/`<>`）
adr_id: ADR-0075
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0075 单行宏与表达式向 NASM 对齐

- **状态**：Accepted（funnyddq 2026-11-23 在 `TC-111 单行宏（推荐）` 选项上
  选定；后续在 ADR-0074 的判据「逐字节相同」下执行。其中 `%substr` 语义与
  三个诊断码降级属**破坏性变更**，按 `process/change-control.md` 记在这里，
  不另开提案）
- **日期**：2026-11-23（TC-111）
- **影响范围**：`src/preproc.c`（`%[...]`、`%?` 族、`%,`、`%clear`、
  `%defalias` 家族、`%idefstr`/`%ideftok`、`%strcat`、`%substr`、`%assign`
  的表达式路径、单行宏实参切分）、`src/preproc.h`（`PP.aliases_off`）、
  `src/macro.{h,c}`（`MK_ALIAS`、`ms_clear_single`/`ms_clear_alias`）、
  `src/expr.c` 与 `src/lang_parser.c` / `src/lang_eval.c`（`=`、`<>`）、
  `src/lexer.c` / `src/lang_lexer.c`（`<>` 两字符运算符合并）、
  `src/diag_codes.def`（`PP076` 新增，`PP063`–`PP065` 降为 warning）、
  `tests/`（矩阵用例、单测、golden）
- **相关**：ADR-0074（NASM 方言与「逐字节相同」判据）、ADR-0056（诊断码体系）、
  ADR-0040（单行宏重定义语义）、ADR-0069（引号与转义）、
  ADR-0070/0072（前端与流水线与默认 `asm`）

## 1. 背景

`docs/comparison/nasm-macro-gap-2026-11.md` 用 130 条探针把 NASM 3.02 手册
第 5/6/7 章的宏/预处理器特性逐条对拍，结论是 **18 条静默错字节（`bytes_diff`）
里有 17 条集中在单行宏**（`%?` 族、`%[...]`、`%,` 一类），另有 12 条
`%defalias` 家族与字符串指令的 `gap`。这类偏差在用户侧**不报错、字节不同**，
比报错更危险，必须先清零。

TC-110 已把这张表变成门禁（`tests/compare_nasm/nasm_macro_matrix.py` +
`EXPECT` 防漂移），因此本 ADR 的每一条决策都有**可执行的判据**，不是凭手册
描述推断。

## 2. 决策

### D1 `%[...]`：括号内**完整展开**后取文本当宏名

NASM 实测（字符串 `"abcdef"` 类基线，见 §3）：

| 定义 | 表达式 | nasm 结果 |
| --- | --- | --- |
| `%define n bar`、`%define bar 7` | `%[n]` | `07` |
| `%define bar 7` | `%[bar]` | `07` |
| `%define name bar`、`%define foo_bar 22` | `%[foo_%[name]]` | `16`（=22） |
| `%define n bar`、`%define bar 7`、`%define name bar` | `%[foo_%[name]]` | `foo_7`（未定义符号） |

第 4 行是关键：若「单层替换」则内层得 `bar`、拼出 `foo_bar`；nasm 出
`foo_7`，说明括号内是**完整展开**的。故实现为：切片 → `pp_expand` →
渲染文本 → 若指向宏再展开一层，否则结果即内容。未闭合报新码 `PP076`。

### D2 `%?`/`%??`/`%*?`/`%*??` 统一为「调用拼写 / 声明拼写」

NASM 2.15.04 起 `%*?`/`%*??` 与 `%?`/`%??` 同义（`*` 形态是历史拼写）。
单行宏与多行宏同口径：含 `??` 取声明拼写（`Macro.decl_name`），否则取调用
拼写（调用点记号文本）。`macro-system.md` §9 原先那条「`%?` 在单行宏里原样
输出属设计限制」的记录**作废**——它与 NASM 5.3.5 相反。

词法上 `?` 不是标识符起始字符，`%*?` 是散件（`%` + `*` + `?`，`%*??` 更是
`?` `?` 两个标点），所以在**构建宏体时**把它们合成一个 `TK_MREF`，语义交给
`substitute_args`；`%,` 同理合成 `TK_MREF ","`。

### D3 `%,`：紧随的形参展开非空时才产逗号

`%define f(a,b) a%,b` + `f(1,2)` → `1,2`；`%define h(a) 1%,a` + `h()` → `1`。

### D4 `%defalias` 家族：别名不复制宏体，按 target **当前**定义展开

`%define real 9` → `%defalias al real` → `%undef real` → `%define real 5`，
此后 `al` 得 **5**（不是 9）。存储用一个 `MK_ALIAS` 条目（`Macro.target` 只放
名字），展开时解析别名链（环检测靠展开栈 + 步数上限 64）。

配套语义：`%ifdefalias`/`%ifndefalias`/`%elif(defalias)` **只认别名**（普通宏
不算）；`%undefalias` 只删别名；`%aliases on|off` 是全局开关，off 时别名按
未定义处理（原样留在输出里，不报错）。

### D5 `%clear` 只清单行宏；`%clear defalias` 只清别名

多行宏（`MK_MULTI`）两种情况都不动——NASM 的 `%clear` 作用域是单行宏表。

### D6 `%idefstr` / `%ideftok`：字符串指令的大小写不敏感变体

与 `%idefine` 同族，生成 `icase` 的 `MK_LAZY` 条目；`define_str_macro()` 因此
加 `icase` 形参。

### D7 `=` 与 `<>` 进表达式，置于相等层级

NASM 里 `=` 是「等于」（与 `==` 同义）、`<>` 是「不等于」（与 `!=` 同义），
二者**不是**参数修饰符——`%define V(a) a=1+2` + `V(3)` 得 `1`，就是表达式。
实测 `db 3=1+2` → `01`、`db 3<>4` → `01`、`db 3<4` → `01`、`db 8>4` → `01`。

两条表达式路径都要认（本项目有两套求值器）：

| 路径 | 位置 | 入口 |
| --- | --- | --- |
| 预处理表达式 | `src/expr.c` | `%assign`/`%if`/`%strlen`/`%substr` 等 |
| lang 表达式 | `src/lang_parser.c` + `src/lang_eval.c` | `db`/`times`/指令操作数 |

词法侧 `<>` 原被切成 `<` `>` 两个记号，须加进两字符运算符合并表
（`is_two_char_op`、`lang_lexer` 的 `match_two_char`）。

### D8 `f()` 对**有形参**的单行宏是「一个空实参」，不是零个

`%define h(a) 1%,a` + `h()` 在 NASM 里得 `1`（一个空实参，`%,a` 不产逗号）；
而 `%define f()` 是零参函数式宏，`f()` 才是 0 个实参。判据：nasm 对
`%define q(a,b)` + `q()` 的报错是「exists, but not taking 1 parameter」——
它把 `()` 数成 1 个。

故实参切分加 `empty_as_one` 形参，只有 `nparams > 0` 时为真。

### D9 `%strcat` 的逗号可选

`%strcat s "ab" "cd"` 与 `%strcat s "ab", "cd"` 等价。实现按「每个逗号段内
每个字符串记号各算一个参数」处理（NASM 只接受字符串常量，逐个取即可覆盖）。

### D10 `%substr` 语义改为 NASM（**破坏性**）

旧实现的四处口径与 NASM 不同，全部改掉：

| 项 | 旧（Tatum） | 新（NASM 实测） |
| --- | --- | --- |
| 缺省长度 | 到字符串末尾 | **1** |
| `start` ≤ 0 | 0 报错；负数从末尾计 | **一律当 1** |
| `start` 越过串尾 | 报错 | **空串** |
| 负长度 | 报错 | 末尾下标 = `len + n`（0 基），即到倒数 `|n|-1` 个字符为止 |
| 逗号 | 必需 | 可选；但**长度必须跟在逗号后**（`"abcdef" 2 3` 的 `3` 被忽略） |

数据点（`"abcdef"`，`len=6`）：`(1,-1)→abcdef`、`(2,-1)→bcdef`、`(1,-6)→a`、
`(2,-6)→""`、`(3,-3)→cd`、`(2)`→`b`、`(2,-2)`→`bcde`、`(9)`→`""`。

### D11 三个诊断码由 error 降为 warning（严格侧偏离）

`%substr` 的三种退化输入在 NASM 里**静默**：`start==0`、`start` 越界、负长度
使结果为空。Tatum 不再报错（否则与 NASM 的字节相同判据冲突），但仍给
**warning**，因为这三类几乎必然是用户笔误：

| 码 | 新级别 | 触发 |
| --- | --- | --- |
| `PP063` | warning | `start == 0`，按 1 处理 |
| `PP064` | warning | `start` 越过串尾，结果空串 |
| `PP065` | warning | 负长度使结果为空串 |

这是**有意偏离**（NASM 静默、Tatum 告警），不改变产物字节，可用
`--suppress PP063` 一类关掉。新增 `PP076`（`%[...]` 未闭合）。

## 3. 验证

- **判据**：`tests/compare_nasm/nasm_macro_matrix.py`（CTest `nasm_macro_matrix`），
  逐字节相同才算 `same`。TC-111 前后：**130 条 38 same / 18 diff / 73 gap / 1 nasm_err**
  → **136 条 63 same / 13 diff / 59 gap / 1 nasm_err**；`EXPECT` 表同步删掉
  19 条已补齐项（防漂移机制要求「修好了必须删登记」）。
- 5.3 单行宏：**31 条 29 same**（唯一 `gap` 是 `%define G(a+) %count(a)`，
  卡在 `%count`——属 TC-113 的预处理器函数，不是 `a+` 修饰符本身）；
  5.4 字符串指令 **7/7 same**；5.7 条件汇编 9 条 5 same（其余 4 条属 TC-114）。
- 剩余 13 条 `diff` 全在 6.x 标准宏（`__?FILE?__` 时间/版本族），归 TC-116。
- 单测：`test_directives.c` 新增 1b 节 14 个 `run_ok`/`run_err` 检查（770 checks）；
  golden `str_substr`/`str_strcat` 扩到覆盖新口径；删除 3 条 `fail_substr_*`
  （它们断言的正是被去掉的 error）。

## 4. 方言范围：预处理层不分叉

`%substr` 这类语义住在 `src/preproc.c`，而预处理器是 `--syntax` 两档**共用**
的（方言只影响词法与 `lang_asm` 的形式选择）。因此本卡的对齐**同时作用于
默认 `tatum` 方言**，不提供「按方言分叉」：

- 新增能力（`%[...]`、`%?` 族、`%,`、`%defalias` 家族、`%clear`、
  `%idefstr`/`%ideftok`、`=`/`<>`、`%strcat` 空格分隔）此前一律报错或原样
  输出，对既有源码无影响；
- **破坏性的只有 `%substr` 的五处口径**与 `PP063`–`PP065` 的级别；
- 若要按方言分叉，得把 `syntax` 一路透进 `PP`，并让同一份源码在两个方言下
  产出不同字节——与「预处理器语义只有一套」的设计冲突，收益为零。

`syntax-v0.1.md` §9.5.3 原写「默认方言行为一字不改」，已限定为「**语言层**
行为不改」并指向本节。

## 5. 后果

- **破坏性**：依赖旧 `%substr` 口径的用户源码会变（缺省长度由「到末尾」变
  1、负 start 不再从末尾计）。仓内受影响面只有 1 个 golden 用例与 3 条
  fail 用例，已同步；对外需在 `09-operations` 的兼容性说明里点到。
- **不再有「单行宏里 `%?` 原样输出」的设计限制**，`macro-system.md` §9 那条
  需勘误。
- `PP.aliases_off` 这类新字段**必须在 `pp_init()` 里显式初始化**——`PP` 由
  `malloc` 分配、逐字段赋初值，漏一个字段读到的是 `0xCC`（MSVC Debug 填充），
  表现为「`%aliases` 一直是 off」（本次踩过，见 §6 第 3 条）。
- 表达式里多认两个运算符，`=` 在 lang 侧与语句级赋值的 `IDENT =` 形态不冲突
  （后者在语句解析处先吃掉）。

## 6. 踩过的坑（留给后续卡）

1. **`%[...]` 用「原地改 + 回扫」会多展一层**：同一个下标把 `n → bar → 7`
   连展两次，`%[n]` 变成 `7` 而 `%[bar]` 拼不出名字。改成**构建式**（一边扫
   一边 clone 进新向量，替换结果不再回扫）才对；最终目标实现是「直接
   `pp_expand` 括号内切片」，那些手工单层替换代码已删。
2. **快路径会掩盖改动**：`exec_source` 在 `!pp->line_changed` 时直接吐原文
   （字节级恒等）。`%[...]` 的「结果即内容」分支忘了置 `line_changed`，现象
   是输出里原封不动留着 `%[bar]`——看起来像没命中，其实是命中后被渲染覆盖。
3. **新字段不初始化 = 读到垃圾**：见 §5 第三条。
4. **`PP` 的每个新字段都要在 `pp_init` 里写一行**，否则调试打印出来是 204。

## 7. 不做

- `a+`（贪心形参）与 `%count`：前者属 TC-112 的形参规格，后者属 TC-113。
- `%[...]` 里的普通 `[` 嵌套（`%[a[b]]`）：NASM 只认 `%[` 嵌套，本卡不扩。
- `%substr` 的**函数**形态 `%substr()`（缺省长度 -1）：属 TC-113。
- 其余 59 条 `gap`：按 roadmap §12 P16 的 TC-112～TC-117 分卡推进。
