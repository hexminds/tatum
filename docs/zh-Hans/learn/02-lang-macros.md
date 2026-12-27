---
title: 原生 tatum 方言——# 宏语言
doc_id: LEARN-LANG-MACROS
version: 0.4
status: Draft
owner: funnyddq
last_reviewed: 2026-12-28
category: guide
source_of_truth: false
---

# 2. 原生 `tatum` 方言：`#` 宏

> 目标：驾驭随汇编器内置的结构化 `#` 指令宏语言（`--syntax=tatum`，即默认）。这是一门*编译期*语言——它在字节产出之前运行，构建一张语句列表，随后汇编器把该列表转成机器码。

## 2.0 观察宏层

对 `tatum` 而言，相当于预处理器列表的是 `--emit-asm`：它转储**语句 IR**（规范化汇编）而非汇编。本模块的每个示例都用它：

```bash
printf 'bits 64\n#const N = 5\ndb N\n' | tatum --no-config --emit-asm -
```

```text
bits 64
db 5
```

有两条规则支配名称如何从宏层流入汇编，它们解释了大多数意外：

1. **普通语句只替换名称**——`db N + 1` 在 `#const N = 5` 下变为 `db 5 + 1`；加法稍后由汇编器完成，而不是宏层。
2. **`#expr` 调用不会在汇编操作数内触发**——`db twice(3)` 被原样下传，汇编器报告 `AS013`。先把结果落到一个 `#const` 里。

## 2.1 `#const`——求值常量

```asm
bits 64
#const N = 5
db N          ; db 5
db N + 1      ; db 5 + 1  （仅名称替换）
```

`#const` 在定义时存一个 `int64` 值；它不可赋值。需要参数时用 `#expr`。

## 2.2 `#expr`——参数化取值

```asm
bits 64
#expr twice(x) = x * 2
#const v = twice(21)   ; 把调用落到一个 #const 里……
db v                   ; db 42
```

`#expr` 没有 `{}` 体——其体是 `= expr`；`{}` 保留给语句块。调用只出现在*宏层表达式*里（`#const`/`#var`/`#if` 的值）。零参数调用写作 `NAME()`。

表达式语言是类 C 的（优先级 `|| && | ^ & == != = <> < <= > >= << >> + - * / %`，左结合，无三元/逗号）。相等接受 `==`、`!=`、`=` 与 `<>`。

## 2.3 `#var` 与赋值

`#var` 声明一个*可变*绑定；变更就是普通的 `name = expr`（不带 `#var` 前缀）：

```asm
bits 64
#var i = 0
#while (i < 3) {
  db i          ; db 0, db 1, db 2
  i = i + 1
}
```

循环内**不要**写 `#var i = i + 1`：块内的 `#var` 会创建一个*新的遮蔽*绑定（每个 `{}` 块都是一个作用域），于是外层 `i` 永不改变，循环永远运行（直到迭代上限）。每个宏展开帧也各自拥有一个独立的 `#var` 实例。

## 2.4 `#macro`、参数与 `#local`

```asm
bits 64
#macro loop3() {
  #local top
top: nop
  dec rax
  jnz top
}
loop3()
```

`--emit-asm` 展示 `#local` 发明的新标签名：

```text
bits 64
..@1.top : nop
dec rax
jnz ..@1.top
```

`#local` 只在 `#macro` 体内有效。宏参数可声明形状类别（`value`、`tokens`、`stmt`、`ident`、`reg`、`mem`、`imm`）；`reg`/`mem`/`imm` 是仅限宏的形状检查，在 `#expr` 参数上会被拒绝。

## 2.5 循环：`#for`、`#while`、`#repeat`

```asm
bits 64
#for (i in 0..8)         { db i }   ; 0..7  （左闭右开）
#for (i in 8..0 step -1) { db i }   ; 8..1
#for (i in 0..8 step 2)  { db i }   ; 0,2,4,6
#for (r in [eax, ebx, ecx]) { push r }
#repeat (3) { db 0xCC }
#while (i < 3) { ... }
```

`#for` 接受三种序列形式：列表字面量 `[a, b, c]`、范围 `a..b`（整数，默认步长 `+1`）以及一个 `tokens` 参数（在顶层逗号处切分）。`#break` / `#continue` 作用于最内层循环；`#return` 结束当前宏。

## 2.6 条件与特性探测

```asm
bits 64
#const FEATURE = 1
#if (FEATURE == 1) {
  db 0xAA
} #elseif (FEATURE == 2) {
  db 0xBB
} #else {
  db 0xCC
}
```

条件必须加括号；写 `#elseif`，绝不写 `#else if`。没有 `#ifdef`/`#ifndef`——用 `defined(name)` 与 `is_macro(name)`：

```asm
#if (defined(FEATURE)) { db 1 } #else { db 2 }
```

## 2.7 `#assert` 与内建分级

`#assert` 是布局不变式与「仅当汇编状态存在时才有的内建」的零字节关卡：

```asm
bits 64
#assert (__BITS__ == 64, "must be 64-bit")
```

在 `bits 32` 下这会报告 `EX071: assertion failed: must be 64-bit`（断言在汇编期检查——`--emit-asm` 不求值它们）。

内建分为三级：

- **A 级（展开期，无汇编器状态）：** `defined`、`is_macro`、`is_reg`/`is_mem`/`is_imm`、`is_label`、`op_size`（bits）、`reg_class`、`reg_id`、`is_mnemonic`、`is_segment_register`、`has_isa`，外加字符串常量 `__FILE__`、`__LINE__`、`__ARCH__`（`"x86"`）、`__ENDIAN__`（`"little"`）、`__ABI__`、`__FORMAT__`。
- **B 级（汇编期）：** `__BITS__`、`__SECTION__`、`__CPU__`、`__ORG__`、`__SECTION_FLAGS__`、`__SECTION_TYPE__`、`__SECTION_BITS__`、`cpu_has`。
- **C 级（布局期，仅限 `#assert`）：** `sym_kind`、`sym_type`、`sym_bind`、`sym_vis`、`sym_global`、`section_of`、`sym_offset`、`sym_common_size`、`sym_common_align`、`sym_private_extern`、`__SECTION_ALIGN__`、`__SECTION_SIZE__`。

在展开期使用 B/C 级名称会报告 `EX069`；C 级名称或字符串值出现在 `#assert` 之外会报告 `EX070`。

## 2.8 `#include` 与 `#import`

`#import "path" as alias` 把另一个 `lang` 文件作为隔离的编译期模块加载。给定 `lib.ttm`：

```asm
#const MASK = 0xFF
#expr double(x) = x * 2
#macro emit_pair(hi, lo) { db hi, lo }
```

```asm
bits 64
#import "lib.ttm" as os
db os::MASK          ; db 255
#const d = os::double(21)
db d                 ; db 42
os::emit_pair(1, 2)  ; db 1 , 2
```

被导入的文件必须仅含声明（无指令/标签/状态指令）；其导出是顶层作用域的 `#const`/`#expr`/`#macro`（`#var` 保持私有）；别名在词法作用域内解析，宏以定义它的文件的顶层作用域为父级运行。`#include` 做纯文本包含。

## 2.9 标识符合成与编译期字符串

`#ident(...)` 与 `#sym(...)` 在语句需要名字的地方用部件拼出一个名字，
双引号字符串则是编译期值：

```asm
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
}

#const MAJOR = 1
#const MINOR = 2
#const BANNER = "tatum v" + str(MAJOR) + "." + str(MINOR)
db BANNER, 0
```

- `#ident(...)` 是卫生的（`..@<展开号>.<parts>`，`#local` 命名空间），且只能在 `#macro` 体内使用；`#sym(...)` 是显式公共形式（`<parts>`，无前缀），也可以在顶层使用。
- 部件先经当前作用域替换，替换后必须各自是一个标识符或一个非负整数，且首个部件必须是标识符。否则报 `EX073`。
- 双引号字符串是编译期字符串值：`+` 拼接、`==`/`!=` 逐字节比较，`str()` / `hex()` / `strlen()` / `substr()` 对其操作。与整数混用报 `EX074`。

## 2.10 实验

1. 重跑 §2.2，但直接写 `db twice(21)`，阅读 `AS013` 诊断，再用一个 `#const` 修复。
2. 把 §2.6 的例子改成 `#const FEATURE = 2`，确认 `#elseif` 分支胜出。
3. 取 §2.3 的循环，重新引入 `#var i = i + 1` 以观察迭代上限诊断，然后修复。
4. 写一个用 `#for` + `#repeat` 生成 256 项跳转表的宏，并用 `--emit-asm` 检查。
5. 在产出 8 字节后使用 `#assert (__SECTION_SIZE__ == 8, "size check")`，改变计数确认它通过/失败。
6. 把 §2.9 的跳转表改成用 `#sym(isr_, i)` 导出的 ISR 表，用 `--emit-asm` 检查生成的名字。

权威细节：[`syntax-v0.1.md`](../syntax-v0.1.md) §3–§9。

下一篇：[03-preproc-macros.md](03-preproc-macros.md) —— `%` 指令文本宏预处理器。