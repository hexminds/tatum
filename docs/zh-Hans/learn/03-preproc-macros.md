---
title: nasm 方言——% 文本宏预处理器
doc_id: LEARN-PREPROC-MACROS
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# 3. `nasm` 方言：`%` 文本宏（`--syntax=nasm`）

> 目标：掌握 NASM 兼容的 `%` 指令预处理器。它是一个*文本*展开器：逐行重写源码文本，其输出才是稍后被汇编的内容。它对指令一无所知——只操作记号。

## 3.0 观察展开

`-E` 是本模块最重要的标志：它只运行预处理器并打印展开后的文本。`%` 预处理器属于 `--syntax=nasm`（本模块每条命令都要带上该标志）。

```bash
printf '%%define W 5\ndb W\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 5
```

`nasm` 方言上有两种模式：`--syntax=nasm -E` 只展开，`--syntax=nasm` 展开后在内存中汇编，`--syntax=nasm --no-preprocess` 汇编已展开的文本。在默认 `tatum` 方言下保存 `%define` 会报告 `AS165`（消息指向 `--syntax=nasm`）。

## 3.1 单行宏

```asm
%define  WIDTH 8          ; 惰性：体在调用时展开
%xdefine NOW   WIDTH + 1  ; 急切：在定义时展开、冻结
%assign  TOTAL 1 + 2 * 3  ; 在定义时求值为 int64
```

```bash
printf '%%define a 1\n%%define lazy a + 1\n%%xdefine eager a + 1\n%%define a 2\ndb lazy\ndb eager\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 2 + 1
db 1 + 1
```

`lazy` 在调用时重读 `a`（`2 + 1`）；`eager` 在定义时已冻结（`1 + 1`）。`%assign` 只存一个*数字*：`db %assign` 式输出是一个十进制字面量。`%undef NAME` 删除一个宏。

`i` 变体（`%idefine`、`%ixdefine`、`%iassign`、`%imacro`、`%irmacro`）使*宏名*不区分大小写。

## 3.2 参数与 `%+`

```asm
%define add(a, b) (a + b)
db add(1, 2)          ; → db (1 + 2)
%define PRE 0x
db PRE %+ ff          ; → db 0xff   （拼接，然后重新词法分析）
```

`%0` 是实参个数，`%1`..`%N` 是位置实参。`%+` 把其左侧记号与右侧记号的文本合并，然后对结果重新词法分析并重新展开。花括号分组实参：`add({1,2}, 3)`。

## 3.3 多行宏

```asm
%macro pair 2
  db %1, %2
%endmacro
pair 1, 2            ; → db 1, 2
```

- `%%` 声明一个调用局部标签；每次调用获得新的 `..@N.` 前缀：

```asm
%macro loop_top 0
%%top: nop
  jmp %%top
%endmacro
loop_top
loop_top
```

```text
..@1.top: nop
  jmp ..@1.top
..@2.top: nop
  jmp ..@2.top
```

- `%rotate N` 旋转位置实参，让宏可以遍历其参数列表：

```asm
%macro rot 2
  %rotate 1
  db %1, %2
%endmacro
rot 1, 2            ; → db 2, 1
```

- `%exitmacro` 立即结束当前宏展开；`%exitrep` 提前结束一个 `%rep` 循环。

## 3.4 `%rep`——展开式重复

```asm
%assign i 0
%rep 10
  %if i = 3
    %exitrep
  %endif
  db i
  %assign i i + 1
%endrep
```

```text
db 0
db 1
db 2
```

`%rep` 在展开期求值，只是把其体复制 `n` 次——构建表格与重复数据的经典方式。

## 3.5 条件

```asm
%ifdef  SYM       ; 已定义？
%ifndef SYM       ; 未定义？
%ifidn  A, B      ; 记号相同（区分大小写）
%ifidni A, B      ; 记号相同（不区分大小写）
%ifnum  42        ; 是数字
%ifstr  "x"       ; 是字符串
%ifempty          ; 实参为空
%ifdirective %define   ; 是本实现的一个指令
%iffile  "inc.inc"     ; 文件存在（不做 include 路径搜索）
```

每个 `%if` 家族都有 `%elif`/`%else` 与配对的 `%endif`，外加 `%is*()` 函数形式（`%isdirective()`、`%isfile()`、…）：

```bash
printf '%%define MODE fast\n%%ifdef MODE\ndb 1\n%%else\ndb 2\n%%endif\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 1
```

## 3.6 上下文栈：`%push` / `%pop`

上下文栈为 `%$` 前缀局部名与 `%$$` 前缀上下文参数划界：

```asm
%push outer
%define %$x 7
db %$x            ; → db 7
%pop
```

`%repl` 替换栈顶上下文，`%$name` 读栈顶上下文的局部，`%$$name` 读上下文参数，`%$label` 引用在栈顶上下文定义的标签（例如 `jmp %$top`）。

## 3.7 间接引用与自名

`%[...]` 完全展开其内容，然后把结果用作宏名：

```asm
%define n bar
%define bar 7
db %[n]                ; → db 7
%define name bar
%define foo_bar 22
db %[foo_%[name]]      ; → db 22
```

`%?`、`%??` 与 `%00` 是宏体内的自引用记号：`%?` 是调用拼写，`%??` 是声明拼写，`%00` 是局部标签前缀。

## 3.8 字符串宏与函数族

```asm
%defstr S hello        ; 字符串化
%deftok T 'db 1'       ; 把字符串记号化回源码
%strcat C 'foo', 'bar' ; 拼接
%strlen 'abcd'         ; 4
%substr 'hello', 1, 3  ; 'hel'
```

内建函数展开为字符串，可出现在任何单行展开发生处（要求紧跟一个无空白的 `(`）。完整家族：

| 用途 | 函数 |
| --- | --- |
| 算术 | `%abs`、`%eval`、`%hex`、`%num`、`%chr`、`%ord` |
| 选择 | `%sel`、`%cond`、`%selbits`、`%count`、`%null` |
| 字符串 | `%strlen`、`%substr`、`%strcat`、`%str`、`%tok`、`%hs2b`、`%b2hs` |
| 搜索 | `%find`、`%findi`、`%limit` |
| 环境/文件 | `%env`、`%realpath`、`%pathsearch`、`%depend` |
| 映射 | `%map` |
| 谓词 | `%is*()` 家族（`%isdirective`、`%isfile`、…） |

```bash
printf 'db %%eval(1+2*3)\ndb %%hex(255)\ndb %%num(255,4,16)\ndb %%chr(65)\ndb %%sel(2,10,20,30)\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 7
db 0xff
db `00ff`
db `A`
db 20
```

## 3.9 用 `%rmacro` 递归

普通 `%macro` 不能调用自身；`%rmacro`/`%irmacro` 声明递归宏（受 256 层展开深度约束）：

```asm
%rmacro nest 1
  db %1
  %if %1 < 3
    nest (%1 + 1)
  %endif
%endmacro
nest 1
```

```text
db 1
db (1 + 1)
db ((1 + 1) + 1)
```

## 3.10 文件包含

`%include "file"` 插入文本；`%pathsearch` 通过 `-I` include 路径解析名称并展开为完整路径；`%depend` 记录一个依赖。

## 3.11 预定义宏

`__FILE__`、`__LINE__` 与 `__COUNTER__` 在*展开期*求值；NASM 方言的 `__?…?__` 家族（`__?FILE?__`、`__?LINE?__`、`__?BITS?__`、`__?PASS?__`、`__?OUTPUT_FORMAT?__`、`__?SECT?__`、`__?NASM_VER?__`、…）在 `nasm` 方言中可用。此外还有汇编器侧的标准宏 `struc`、`alignb` 与 `sectalign`。

## 3.12 实验

1. 写一个带 `%%` 局部标签的 `%macro`，调用三次，用 `-E` 确认 `..@N.` 编号递增。
2. 用 `%rep` + `%assign` 构建一个 8 项表格，再用 `%rotate` 重写它。
3. 用 `%ifidn` 基于宏实参在两条代码路径间选择，并用 `-E` 确认。
4. 把 `%[...]` 嵌套三层，运行前先预测结果。
5. 组合 `%defstr`/`%deftok`/`%strcat` 以编程方式构建一个标识符。

权威细节：[`macro-system.md`](../macro-system.md) 与 [`keywords.md`](../keywords.md) §3–§6。

下一篇：[04-assembly.md](04-assembly.md) —— 指令、操作数与输出格式。