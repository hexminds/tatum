---
card_id: TC-115
title: 上下文局部名与栈帧指令（%$/%$$、%pop name、%stacksize/%arg/%local）
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T10:35:00+08:00
related_adr: [ADR-0079, ADR-0077, ADR-0074]
related_task: [TC-114]
related_inv: [INV-01]
---

# TC-115 上下文局部名与栈帧指令

## 目标

把 `nasm_macro_matrix` 5.10（上下文栈，2/6）与 5.11（栈帧，0/2）的
**6 条 `gap`** 清零：`%pop name`、`%$name`、`%$$name`、`%define %$name`、
`%stacksize`/`%arg`、`%local name:type`。判据沿用 ADR-0074：与 nasm 3.02
**逐字节相同**。

## 依据

- 语义量自 nasm 3.02（`-f bin` 字节 + `-E` 文本 + 错误文案）与 NASM 源码
  `asm/preproc.c`（`case PP_STACKSIZE` / `PP_ARG` / `PP_LOCAL` 是**内建**
  指令，不是标准宏；`%local` 的 TASM 形态与宏局部标签同名不同义）。
  数据点记在 ADR-0079 §2。
- 决策与理由：ADR-0079（D1–D6）。
- 防漂移：`tests/compare_nasm/nasm_macro_matrix.py` 的 `EXPECT`。

## 方案

| 特性 | 落点 |
| --- | --- |
| 上下文结构 | `PP.ctx` 由 `char **` 改为 `{name, number, MacroStore *locals}` 数组；新增 `PP.ctx_serial` |
| `%$name`/`%$$name` | 展开阶段解析 MREF：数 `$` 上溯 N 层；命中局部宏则展开，否则降级为标识符 `..@<number>.<名字>` |
| 行首例外 | `exec_line` 分派对 `$` 开头的 MREF 不算未知指令，落回普通语句 |
| `%pop [name]` | 名字大小写**不敏感**比较，不匹配报 `PP092` 且**不弹栈**；匿名上下文显示 `anonymous` |
| `%push`/`%repl` | 允许匿名（`PP044`/`PP047` 语义收窄为「实参不是标识符」） |
| `%define` 系列 | `%define`/`%assign`/`%xdefine`/`%defstr`/`%deftok`/`%undef` 接受 `%$name`、`%$$name` |
| `%stacksize` | 全局状态（`StackSize`/`StackPointer`/`ArgOffset`/`LocalOffset`），四模型照抄 NASM，与 `bits` 无关 |
| `%arg` | 逗号列表、`ALIGN(size, StackSize)`、定义**全局**单行宏 `(reg±off)`、`ArgOffset` 跨指令累加 |
| `%local name:type` | TASM 局部变量：负偏移、`LocalOffset` 累加、末尾把 `%$localsize` 累加赋值；**无冒号形态保持宏局部标签**（有意偏离，ADR-0079 D5） |

## 影响文件

- `src/preproc.c`：上下文结构 + `%$` 解析 + 六条 `%define` 分支的名字形态 +
  `%stacksize`/`%arg`/`%local` + `%pop` 校验
- `src/preproc.h`：`PPCtx` 定义、`PP.ctx_serial`、栈帧四个字段
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`
- 测试：`tests/compare_nasm/nasm_macro_matrix.py`（6 条转 `same` + 新增用例）、
  `tests/unit/test_directives.c`（新增一节）
- 文档：`docs/adr/0079-*`（新增）+ `docs/adr/README.md`、
  `docs/macro-system.md`（§3.12 上下文局部名与栈帧）、`docs/keywords.md`、
  `docs/comparison/nasm-macro-gap-2026-11.md`、`docs/plan/roadmap.md` §12 P16、
  `docs/development-status.md`、`docs/development-log.md`、
  `tests/test-cases.cmake` + 重新生成的 `docs/test-cases.md`

## 验收

- `nasm_macro_matrix`：全部用例与 `EXPECT` 零不符；5.10 / 5.11 六条转
  `same`（5.10 12/12、5.11 7/7），`gap` 17 → 11、`same` 129 → 146。
- CTest Debug/Release 全绿；`unit_tests.py` 全绿；七道文档门禁全绿。
- 逐字节对拍数据点：`%$`/`%$$`/`%$$$` 三层、局部宏大小写敏感与
  `%pop` 名字大小写不敏感的反差、`%pop` 不匹配不弹栈、匿名 `%push`、
  `flat`/`flat64`/`small`/`large` 四模型的参数偏移与步长、
  `%arg` 的 `oword` 对齐、`%local` 的负偏移与 `%$localsize` 累加。

## 不做

- `%local` 无冒号形态的收窄（保持 tatum 既有的宏局部标签；NASM 3.02 对
  `%local foo` 报 syntax error，属有意偏离）。
- NASM「`%$` 解析失败后整行漏到输出」的行为（tatum 报错即丢弃该行）。
- `%stacksize` 的 TASM 别名（`%model`）与 `%arg`/`%local` 的类型词扩展
  （`real4`/`tbyte` 之类，NASM 的 `parse_size` 只认整数字节名）。
- 栈帧指令生成**代码**（`enter`/`leave`/`sub esp`）：NASM 也不生成，
  它只定义名字。

## 收口结果

- 5.10 上下文栈 **12/12 `same`**、5.11 栈帧 **7/7 `same`**：6 条原 `gap`
  全部转正，另加 11 条钉口径用例（`pop-name-icase`、`push-anon`、
  `ctx-label-jmp`、`ctx-three-deep`、`ctx-macro-icase`、`repl-anon`、
  `arg-multi`、`arg-flat64`、`arg-small`、`arg-large`、`local-multi`）。
- 宏矩阵 **161 条 129/13/17/2 → 172 条 146 same / 13 diff / 11 gap /
  2 nasm_err**，`EXPECT` 32 → 26，与登记零不符。
- CTest **280/280**（Debug 51 s / Release 49 s）、`unit_tests.py` **268**、
  七道文档门禁全绿；`test_directives` 检查数 **1205 → 1313**。
- 诊断码 **464 → 472**（`PP090`–`PP097`），覆盖 **721 → 738**；ADR
  **78 → 79**；受控文档 **132 → 133** 份 / **2533** 处 ID 引用。

## 留痕

1. **行首 dispatch 会吞掉 `%$name` 语句**：`%$val equ 7` 的首记号是 MREF，
   `exec_line` 的「指令行」分支独占整条语句，`pp_directive_depth()` 里
   返回 false 只是「不是指令」，语句已经被吞了（整行消失且不报错）。
   必须在分支条件上排除 `%$name` 形态，让它走普通语句的展开路径。
2. **降级成标识符要置 `pp->line_changed`**：否则字节级恒等快速路径把
   原文写回，`db %$val` 还是 `db %$val`——改了个寂寞。这类「只改记号、
   不改语义」的改写最容易漏这个标记。
3. **`%local` 是双语义同名指令**：带冒号 = TASM 局部变量，不带冒号 =
   tatum 既有的宏局部标签。判据只能是「第一个名字后面有没有 `:`」。
   NASM 3.02 对 `%local foo` 直接报语法错（它只认 `%%foo`），保留旧形态
   属**有意偏离**，已登记进 `macro-system.md` §3.12.2 与对比报告 §5.6。
4. **`%stacksize`/`%arg`/`%local` 不是标准宏，是预处理器内建**：
   在 NASM 源码 `asm/preproc.c` 的 `case PP_STACKSIZE/PP_ARG/PP_LOCAL` 里。
   于是不能靠 `%use`/宏包实现，只能照那段 C 翻译，包括看着像反了的
   `small`→`bp+6`、`large`→`bp+4`（手册没给数值，源码与实测都这样）。
5. **两处大小写口径相反**：局部宏名**敏感**（`%define %$V` 不认 `%$v`）、
   `%pop NAME` **不敏感**。都是 NASM 的现成行为，别「统一」。
6. **`%pop` 名字不匹配不能弹栈**：弹了会让后续 `%$name` 整体错位，错误
   会在很远处以「未定义符号」爆掉。NASM 的报错分支根本不 pop，照抄。
7. **`%$name` 未命中会漏 `..@` 标识符进汇编器**：tatum 的汇编词法不收
   `@`，于是报 `LX004`。这是既有边界（ADR-0079 §4 已记），不去拦——
   NASM 那边同样把 `..@N.name` 漏下去，只是它报「未定义符号」。
