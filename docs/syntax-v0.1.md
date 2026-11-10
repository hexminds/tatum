# tatum 语言语法规范 v0.1（设计草案）

> 状态：设计草案；词法（`src/lang_lexer.c`）、语法分析（`src/lang_ast.c`、
> `src/lang_parser.c`）、执行器（`src/lang_exec.c`、`src/lang_ir.c`、
> `src/lang_run.c`）、汇编器（`src/lang_asm.c`、`src/lang_symbol.c`）、
> x86-64 常用整数子集指令编码与 CLI 接入已实现。
>
> 本文描述 `exp/modern-macro` 分支上的目标语言。仓库同时保留 `%` 前缀的
> 宏预处理器（见 `docs/keywords.md`），两者互相独立；新语言前端需显式
> 指定 `--frontend=lang`，默认把程序汇编为 flat binary，`--emit-asm`
> 输出语句 IR 的规范化文本（诊断转储）。
>
> 本文只记录已经确定的设计；尚未确定的部分集中列在第 11 节，并以
> `TBD` 标注，不得在实现中自行选择。

## 1. 设计目标

- 现代、简洁、人类可读，不受 MASM/NASM 传统语法束缚。
- 全解析语句模型：整份源文件先完成词法与语法解析，再执行。
  放弃行透传与字节恒等。
- 语义明确优先于隐式行为；语言特性之间保持一致。
- 不要求兼容现有 `%` 前缀语法。

## 2. 词法

### 2.1 元语句与宏调用

- 元语句使用可配置前缀，默认 `#`。
- 宏调用是裸标识符，不带前缀。
- 前缀只影响元语句的识别，不改变宏调用的拼写。

### 2.2 语句边界

- 换行结束一条语句。
- `;` 仅用于在同一行内分隔多条语句；`;` 不再是注释。
- 注释：
  - `//` 行注释，到行尾结束；
  - `/* ... */` 块注释，不嵌套，可以跨行。
- 注释按空白参与词法：块注释内部的换行不结束语句。

### 2.3 续行

- 只有 `()` 与 `[]` 内部的换行**不**结束语句。
- `{}` 是语句块，块内的换行仍然结束语句。
- 不使用反斜杠续行；`()`/`[]` 内的换行已经覆盖表达式排版需求。

```text
#for (i in 0..
        7) { }          // 合法：() 内换行不结束语句
```

### 2.4 标识符与字面量

- 标识符：`[A-Za-z_][A-Za-z0-9_]*`，仅 ASCII。
- 数字字面量：
  - 十进制，如 `123`；
  - 十六进制 `0x`/`0X`、二进制 `0b`/`0B`、八进制 `0o`/`0O`，
    如 `0x1F`、`0b1010`、`0o17`；
  - 不支持 `_` 分隔符，也不支持 `$` 前缀；
  - 数字后紧跟标识符字符（如 `12ab`、`0x1G`）按非法数字字面量报错。
  - 浮点字面量：`digits '.' digits [e/E [符号] digits]` 或
    `digits e/E [符号] digits`，如 `1.5`、`1e3`、`2.5E-4`；只在
    `float`/`double` 数据伪指令中合法（见 9.2），出现在其他表达式
    中报错。
- 字符串字面量：
  - 双引号 `"..."` 表示字节串，只在 `db` 中作为操作数（见 9.2）；
  - 单引号 `'...'` 表示单字节字符常量，按整数参与汇编期表达式；
  - 两者都支持转义：`\\`、`\'`、`\"`、`\n`、`\r`、`\t`、`\0`、
    `\xHH`（两位十六进制）；其他转义报错；
  - 不允许跨行，未闭合时报 `unterminated string literal`；
  - 词法阶段保留原文（含引号与转义序列），解码在汇编期进行；
    单引号必须恰好解码出一个字节，否则报错。

## 3. 语句与块

- 块必须使用花括号 `{}`，不使用 `#end` 之类结束标记。
- 不存在悬挂 `#else`：`#else` 绑定最近的未配对 `#if`。
- 每个 `{}` 块引入一个词法作用域，`#local` 的作用域以其为边界。
- 普通语句的记号范围到换行为止；`()`/`[]` 分组之外的 `;`、所在块的
  `}` 或输入结束同样结束普通语句。分组内部的 `;` 与换行一样不结束
  普通语句，因此宏调用的 `stmt` 实参可以先把完整记号序列交给调用点
  校验。普通语句内部出现 `{` 是语法错误，`}` 不会被普通语句吞掉。
- 块语句的头部与 `{` 之间、块 `}` 与后续 `#elseif`/`#else` 之间
  允许换行或 `;`。

## 4. 定义

### 4.1 `#const`

```text
#const NAME = expr
```

- 在定义时求值，保存 int64 值。
- 不可赋值；对 `#const` 赋值是编译期错误。
- 不带参数列表；需要参数化的值使用 `#expr`。

### 4.2 `#expr`

```text
#expr NAME(p1: value, p2: tokens) = expr
```

- 每次调用在调用点求值。
- 定义体用 `=`，不使用 `{}`；`{}` 严格保留给语句块。
- 展开结果作为一个整体（主表达式）参与外层表达式：
  `db align_up(x, 8) * 2` 等价于 `db (align_up 的结果) * 2`。
- 长表达式依靠 `()` 内部换行排版。
- 零参调用必须写作 `NAME()`；不带 `()` 的 `NAME` 是标识符，不是调用。
- 定义时参数列表必须写 `()`，零参定义写作 `#expr NAME() = expr`。

#### 4.2.1 表达式

- 原子：数字、字符串、标识符、`$`、调用 `NAME(args)`、括号 `(expr)`。
- `$` 表示当前位置，值为 `org 基址 + 段输出偏移 + 段内偏移`；只能在
  汇编期求值（见 9.2），出现在执行期表达式中报错。
- 字符串字面量不产生执行期值：单引号字符常量在汇编期按字节值参与
  表达式，双引号字符串只允许作为 `db` 操作数。
- 调用参数是表达式，按顶层逗号分隔；零参调用写作 `NAME()`。
- 一元运算符：`+` `-` `~` `!`。
- 二元运算符按 C 风格优先级从低到高：

| 优先级 | 运算符 |
| --- | --- |
| 1 | `\|\|` |
| 2 | `&&` |
| 3 | `\|` |
| 4 | `^` |
| 5 | `&` |
| 6 | `==` `!=` |
| 7 | `<` `<=` `>` `>=` |
| 8 | `<<` `>>` |
| 9 | `+` `-` |
| 10 | `*` `/` `%` |

- 除一元运算符外均为左结合。
- 没有三目运算符，也没有逗号运算符。
- `defined(name)` 与 `is_macro(name)` 按普通调用解析：参数恰好是一个
  标识符。`defined(name)` 在 `name` 是 `#const`/`#var`/`#expr` 绑定时
  返回 `1`；`is_macro(name)` 在 `name` 是宏时返回 `1`；否则返回 `0`。
- `#expr` 不支持变参：定义或调用时报错。

### 4.3 `#macro`

```text
#macro NAME(p1, p2: ident, body: stmt) {
    ...
}
```

- `{}` 内是语句序列。
- 调用形式为 `NAME(args)`，出现在语句位置；零参调用写作 `NAME()`。
- 默认允许递归；递归深度受第 7 节的上限约束。
- 宏体内不得嵌套定义 `#macro`，执行到嵌套定义时报错。
- 后定义的宏覆盖先前的同名定义（与 `#expr` 一致）。

### 4.4 参数类别

- 参数可以写成 `name` 或 `name: class`。
- 未标注 = `tokens`。
- 标注是**调用点契约**：只在调用点校验，通过后按该类别的语义替换。
- 类别闭集：

| 类别 | 调用点校验 | 替换语义 |
| --- | --- | --- |
| `tokens`（默认） | 不校验 | 任意记号序列按原文替换 |
| `ident` | 恰好一个标识符 | 使用调用点传入的名字，不做幂等改名 |
| `value` | 一个表达式 | 在调用点求值，宏体按值使用 |
| `stmt` | 恰好一条语句 | 按语句结构替换 |

```text
#macro counter(name: ident, init: value) {
    name: .word init
}
#macro emit(s: stmt) { s }
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

counter(my_ctr, 0)      // → my_ctr: .word 0
counter([rbp - 8], 0)   // 调用点报错：expected ident
emit(mov rax, 1)        // → mov rax, 1
emit(mov rax; mov rbx)  // 调用点报错：expected stmt
```

- `ident` 只校验“是一个标识符”并保留调用点上下文，不做 gensym；
  宏内自造的名字由 `#local` 负责。
- `value` 与 `tokens` 的区别只在是否求值：需要表达式原文时用
  `tokens`。
- 操作数类别（`register`、`mem`、`imm` 等）暂不加入，等指令语义
  层落地后再作为扩展。
- 形参默认值写作 `name[: class] = <tokens>`，保存为记号序列。
  带默认值的形参必须位于参数列表尾部且连续，其后只允许出现变参。
  省略实参时使用默认值，并按该形参的类别语义处理（`value` 在调用点
  求值，`tokens` 原样替换）。
- 宏调用识别：普通语句以标识符开头、紧跟 `(`，且配对的 `)` 位于该
  语句末尾，并且该标识符未被任何绑定遮蔽时，才作为宏调用展开；否则
  保持普通语句。
- 若最后一个固定形参是 `stmt` 且没有变参，该实参吞掉剩余全部记号，
  因此 `emit(mov rax, 1)` 是一个实参而不是两个。
- 变参写作 `name...`，必须是最后一个形参，且不能同时带类别标注或
  默认值。

### 4.5 `#local`

- `#local a, b` 是静态声明，不产生输出，在定义宏时处理。
- 只能出现在 `#macro` 体内；`#expr` 与 `#const` 不适用。
- 可出现在宏体任意语句位置（包括嵌套 `{}` 块内）。
- 作用域：从声明行开始，到**所在 `{}` 块**结束；宏体本身也是一个块。
- 先声明后使用：在声明行之前以标识符形式出现同名，定义时报错。
- 不得外泄：同一个宏体内，被声明的名字不得在该块之外（声明前或
  块结束后）以标识符出现，否则定义时报错
  `local 'tmp' escapes its block`。
- 同名重复声明、与形参同名、声明名不是标识符，均报错。
- 新鲜名的粒度：每次宏展开 × 每个声明点各一个；同一展开内循环多轮
  执行时保持不变。
- 新鲜名的拼写为 `..@<展开序号>.<名字>`，其中展开序号从 1 开始按宏
  调用递增（与现有 `%local` 的拼写一致）。该拼写只用于输出，源程序
  不能直接引用。
- 只影响标识符；字符串内容与记号拼接结果不参与。

```text
#macro ret_zero() {
    cmp rax, 0
    #local done
    jne done
    xor rax, rax
done:
}
```

```text
#macro gen(flag: value) {
    #if (flag) {
        #local tmp
        tmp: nop
        jmp tmp
    }
    // 此处不能再出现 tmp，否则定义时报 escapes its block
}
```

- 同一块在 `#for` 中执行多轮时，新鲜名不变；因此循环体内定义同名
  标签会按普通重复定义报错。这是确定行为，不是遗漏。

### 4.6 `#var` 与赋值

```text
#var n = 0
#while (n < 8) {
    db n
    n = n + 1
}
```

- `#var NAME = expr` 声明一个可变绑定。
- 赋值语句写作 `name = expr`，只对 `#var` 合法。
- `#const` 不可赋值。
- 每个宏展开帧拥有独立的 `#var` 实例；宏内修改不影响调用者。
- 同一作用域内重复定义 `#const`/`#var` 报错；内层块可以遮蔽外层同名
  绑定，块结束后恢复外层绑定。

## 5. 控制流

### 5.1 条件

```text
#if (cond) {
    ...
} #elseif (cond) {
    ...
} #else {
    ...
}
```

- `#if` 与 `#elseif` 的条件必须带括号：`#if (cond)`、`#elseif (cond)`。
- 不使用 `#else if`，写作 `#elseif`。
- `defined(name)` 与 `is_macro(name)` 取代 `#ifdef` / `#ifndef` /
  `#ifmacro` 一族。
- 条件必须是 `value` 表达式。

### 5.2 循环

```text
#while (cond) { ... }
#repeat (n) { ... }
#for (x in seq) { ... }
```

- `#while` 的条件必须带括号。
- `#repeat (n)` 的 `n` 在每次执行到该语句时求值，必须非负。
- `#for` 的 `seq` 支持三种形式：
  - 列表字面量：`[a, b, c]`，元素是记号序列；
  - 范围：`a..b`，元素是整数；
  - `tokens` 参数：按顶层逗号切分。
- 循环变量每次迭代建立一个新绑定，并遮蔽外层同名。
- 序列不是一等值：不能存入 `#const`，只作为 `#for` 头部与参数
  的语法形式存在。

#### 5.2.1 范围

```text
#for (i in 0..8)          { db i }   // 0..7
#for (i in 8..0 step -1)  { db i }   // 8..1
#for (i in 8..-1 step -1) { db i }   // 8..0
#for (i in 0..8 step 2)   { db i }   // 0,2,4,6
```

- `a..b` 是**左闭右开**区间：包含 `a`，不包含 `b`。
- 默认步长为 `+1`；可用 `step n` 指定。
- `step 0` 报错。
- 升序要求 `i < b`，降序要求 `i > b`；起点不满足条件时零次迭代。
- `0..7` 表示 0 到 6；表示 8 个元素写作 `0..8`。

### 5.3 跳转

- `#break`：结束最内层循环；不在循环内是错误。
- `#continue`：进入最内层循环的下一轮；不在循环内是错误。
- `#return`：从当前宏返回，不带值；`#return expr` 是语法错误。可以
  从任意嵌套循环直接返回，立即结束整个宏并跳过宏体剩余语句；不在
  宏内是错误。

## 6. 名称解析与卫生

- 形参是卫生的：宏体内对形参的引用不会捕获调用点的同名符号。
- 宏展开帧的父作用域是全局作用域：宏体可以读取全局 `#const`/`#var`/
  `#expr` 与宏，但看不到调用点所在块的局部绑定。
- `#for` 循环变量与 `#var` 绑定按展开帧隔离。
- `#local` 声明的名字按第 4.5 节生成新鲜名，用于宏体内作为文本
  输出的标签或符号。
- 未声明的标识符保持字面，可有意定义全局标签。
- 自由名的解析时机：
  - 编译期名字（其他宏、`#const`、`#expr`）在**执行时**按当前
    全局环境解析；后定义可见，重定义立即生效，支持互递归；
  - 汇编符号（如 `printf`、`.data`）交给符号表，在汇编期全局解析。

```text
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()          // 执行时 helper 已存在，展开成功
```

## 7. 递归与上限

- 宏默认允许递归，不需要额外修饰符。
- 展开深度超过上限时报错，错误信息必须包含调用链，例如
  `gen_table -> gen_table -> ...`，便于定位。
- 上限：

| 项 | 默认值 | 配置键 |
| --- | --- | --- |
| 宏展开深度 | 256 | `max-depth` |
| `#include` 嵌套 | 64 | `max-include` |
| 单次循环迭代数 | 1,000,000 | `max-rep` |

- 单次循环迭代数同时约束 `#repeat (n)` 的 `n`、`#while` 的迭代次数
  与 `#for` 的序列元素个数。

## 8. 执行与输出

### 8.1 语句 IR

- 宏展开产出带源位置的**语句 IR**：每条普通语句保存为记号序列，
  标签与数据伪指令的语义见第 9 节。
- 汇编器直接消费 IR，不经过文本中间层。
- `--emit-asm` 是诊断转储：把 IR 渲染为规范化汇编文本，一条语句
  一行，记号之间用一个空格分隔，供人工检查；它不属于编译路径，也
  不承诺与输入字节相同。
- 诊断指向原始源位置，并附带展开链（`#macro` 调用链以 note 输出）。

### 8.2 作用域与名字替换

- 顶层语句在全局作用域执行；每个 `{}` 块、循环体与宏体各引入一个
  子作用域。
- 普通语句中的标识符若能在当前作用域链找到编译期绑定（`#const`、
  `#var`、形参、`#local`），替换为该绑定的文本；否则保持字面。
- 普通语句不解析表达式，也不展开 `#expr` 调用：`db a + 1` 只做名字
  替换，`db twice(5)` 原样输出。
- `ident` 实参与 `#local` 新鲜名按标识符文本替换；`tokens` 实参按
  记号序列拼接；`value` 实参替换为其十进制文本；`stmt` 实参作为
  整条语句替换。

### 8.3 表达式求值

- 整数为 64 位有符号（int64）；加减乘按无符号回绕。
- 除零、`INT64_MIN / -1`、移位位数不在 `0..63` 内均报错。
- `>>` 为算术右移；`&&` / `||` 短路求值，结果为 `0` 或 `1`。
- 字符串字面量与 `$` 不是编译期值，出现在执行期表达式中报错。
- 字面量超出 64 位范围报 `invalid integer literal`。

### 8.4 上限与诊断

- 宏展开深度与单次循环迭代数分别受 `max-depth`、`max-rep` 约束，
  超限时报错并附带展开链。
- 宏定义时完成 `#local` 的声明检查；执行到宏内嵌套 `#macro` 时报错。

## 9. 汇编语句与符号解析

执行器产出的语句 IR 由汇编器消费，按输出格式生成 flat binary
（默认）或 ELF64 目标文件（`-f elf64`，见 9.5）。每条普通语句按
以下规则分类：先剥离开头的标签前缀链，再按语句体首记号判定。

### 9.1 标签

- `name:` 定义普通标签，并把它记为局部标签的归属基。
- `.name:` 定义局部标签，完整名为 `<归属基>.name`；在定义任何普通
  标签之前使用 `.name:` 报错
  `local label '.name' without preceding non-local label`。
- `..@N.name:`（`#local` 新鲜名）按完整名直接定义，不改变归属基。
  该拼写只由宏系统生成，源程序不能直接书写。
- 标签可以独占一条语句，也可以作为语句前缀（`start: db 1`）；一条
  语句允许连续的多个标签前缀，都定义在当前位置。
- 标签的值是地址：`org 基址 + 段在输出中的偏移 + 段内偏移`。
- 同一完整名重复定义报错 `duplicate symbol`。
- 引用：数据伪指令操作数表达式中的标识符按完整名查找；`.name`
  形式的引用先归属到当前归属基再查找。未定义时报 `undefined symbol`。
- 汇编符号与编译期名字是两个命名空间：`#const`/`#var`/形参在执行期
  已完成文本替换，交给汇编器的标识符只有汇编符号；`defined()` 只
  查询编译期绑定，不查询汇编符号。

### 9.2 数据伪指令

```text
db 1, 2, 0xFF
dw start
dd -1
dq 0x1234
```

- `db`/`dw`/`dd`/`dq`：每个操作数宽度分别为 1/2/4/8 字节，按小端
  写出。
- `float`/`double`：每个操作数宽度分别为 4/8 字节，按 IEEE-754
  位模式小端写出。操作数可以是浮点字面量（可带一元 `+`/`-`）、整数
  表达式（取其低 32/64 位作为位模式），或整数位模式字面量（如
  `float 0x3f800000`）；浮点值超出目标宽度可表示范围时报错。浮点
  字面量只在此处合法。
- 操作数是逗号分隔的表达式，至少一个；在汇编期按第 8.3 节规则求值
  为 int64。表达式原子允许数字、标识符（符号引用）、`$` 与单引号
  字符常量；双引号字符串只在 `db` 中逐字节输出（不追加 NUL），出现
  在其他宽度或指令操作数中报错；调用形式报错。
- `db` 的字符串操作数按解码后的字节原样写出，可与其他表达式混用；
  空字符串不产生字节。
- `$`：当前位置，值为 `org 基址 + 段输出偏移 + 段内偏移`；同一语句内
  按操作数写出的先后顺序逐个求值。
- `resb`/`resw`/`resd`/`resq count`：预留 count 个 1/2/4/8 字节元素，
  flat binary 中写零。count 必须是第一趟可确定的常量表达式，不得
  引用符号或 `$`，不得为负。重复语句使用 `#repeat`。
- `align n[, fill]`：把当前段的段内偏移对齐到 n 字节，n 必须是正的
  2 的幂。填充字节默认为 0，第二操作数可指定（按 `db` 的值域）。
  对齐只影响当前段，不改变其他段。
- 值域：N 位宽度接受 `[-(2^(N-1)), 2^N - 1]` 内的值，写出其低 N 位；
  超出时报 `value out of range`。
- 伪指令名大小写不敏感；标签与符号名大小写敏感。

### 9.3 org、section 与 cpu

- `org expr`：设置起始地址（默认为 0）。它必须是程序的第一条汇编
  语句（其前不允许标签、数据、`section` 或其他产生输出的语句），
  至多出现一次；表达式只含常量（不含符号与 `$`）。`cpu` 不
  产生输出，可以出现在 `org` 之前。
- `-f elf64` 下 `org` 报错 `org requires flat binary output`
  （ET_REL 的节地址由链接器决定，节内地址从 0 起）；elf64 下符号
  值为节内偏移（flat binary 下仍为 `org 基址 + 段输出偏移 +
  段内偏移`）。
- `section name` / `section .name`：切换当前段，不存在则创建。
  默认段为 `.text`。段切换本身不产生字节。
- `cpu name`：设置从该语句起后续指令允许使用的 CPU 能力，不产生
  字节。默认（未出现 `cpu`）不做任何限制；后续 `cpu` 覆盖此前设置，
  只影响其后的语句。名称大小写不敏感，比较时忽略 `-`、`_` 与 `.`
  （因此 `sse4.1` 与 `sse41` 等价）。
  - 名称解析：先按型号名或别名查找 `[cpu]` 表，再按 `[isa]` 键查找。
    指令集级别名称（如 `sse4.1`、`avx2`、`x86-64`）没有模式上限，
    可跨模式使用；型号名则受 `max_bits` 约束（见下）。
  - 指令集级别（`[isa]`，按 `parent` 链累积，较高级别包含较低级别）：
    `cx8`、`cx16`、`sse`、`sse2`、`sse3`、`ssse3`、`sse4.1`、`sse4.2`、
    `rdtscp`、`popcnt`、`movbe`、`abm`、`avx`、`xsave`、`rdrand`、
    `bmi1`、`avx2`、`rdseed`、`pku`、`avx512f`；正交扩展（不挂在这条
    链条上，需型号显式启用）：`amd3dnow`（3DNow!）、`sse4a`、`fma`、
    `f16c`、`bmi2`、`aes`、`avx512cd`、`avx512bw`、`avx512dq`、
    `avx512vl`、`avx512er`、`avx512pf`。另有底层键 `x87`、`mmx`、
    `i8086`、`i286`、`i386`、`i486`、`i586`、`i686`，可单独使用。
  - x86-64 基线：`x86-64`、`x64`、`generic64`、`baseline`（包含
    SSE2）。
  - CPU 型号：`[cpu]` 表共 61 条条目，含 58 个实际型号与上列 3 个
    x86-64 基线名；部分型号带别名（如 `386`、`p4`、`athlon64`）。
    - 16 位：`8086`、`8088`、`80186`、`80188`、`80286`。
    - 32 位：`386dx`、`386sx`、`486dx`、`486sx`、`486dx2`、`486dx4`、
      `pentium`、`pentium-pro`、`pentium-mmx`、`pentium2`、`pentium3`、
      `pentium4`、`pentium-m`、`am386`、`am486`、`am5x86`、`k5`、`k6`、
      `k6-2`、`k6-3`、`athlon`、`athlon-xp`。
    - 64 位：`prescott`、`core`、`core2`、`penryn`、`nehalem`、`westmere`、
      `sandybridge`、`ivybridge`、`haswell`、`broadwell`、`skylake`、
      `kabylake`、`coffeelake`、`icelake`、`cometlake`、`tigerlake`、
      `alderlake`、`raptorlake`、`skylake-avx512`、`cascadelake`、
      `sapphirerapids`、`k8`、`k10`、`bulldozer`、`piledriver`、
      `steamroller`、`excavator`、`zen`、`zen2`、`zen3`、`zen4`。
    - 其中 `386dx`、`386sx`、`486dx`、`486sx`、`486dx2`、`486dx4`
      的规范名以数字开头且含字母，词法分析会把它当作数字字面量而报
      `invalid numeric literal`，`cpu` 指令须改用字母别名：`i386dx`、
      `i386sx`、`i486dx`、`i486sx`、`i486dx2`、`i486dx4`。
  - 模式限制：本汇编器只产生 64 位输出，`max_bits` 小于 64 的型号
    （上述 16/32 位型号）会报错 `cpu '...' cannot execute 64-bit
    code; this assembler only emits 64-bit output`。这些行保留在数据
    表中，作为总线宽度与能力信息的记录，并为将来支持 16/32 位输出
    做准备。
  - `data_bus` 与 `addr_bus` 仅作参考信息，不参与能力门控（例如
    386SX 与 386DX 的指令编码相同）。
  - `cpu all`：取消限制。
  - 指令所需扩展不在当前能力集合内时报错，例如
    `instruction 'roundss' requires SSE4.1, which is not enabled by cpu 'x86-64'`。
  - 数据来源：`tools/cpus.dat` 的 `[isa]`（键、显示名、父键、类别、
    最低位宽）与 `[cpu]`（型号、别名、厂商、年份、最大位宽、数据总线、
    地址总线、指令集键列表）两张表；`tools/gen_cpu_tables.py` 生成
    `src/lang_cpu_tables.h`。已迁移至模式数据库的指令（见
    `tools/insns.dat`）的扩展要求随指令数据登记。新增型号或调整扩展
    只需修改数据文件并重新生成。
- flat binary 输出：各段按首次出现的顺序拼接，段内按语句顺序，
  段间无对齐填充。
- 节属性（`-f elf64` 专用）：`section name(exec, write, alloc,
  progbits|nobits, align=N)`，括号内为逗号分隔的属性表——类型
  `progbits`（默认，有文件内容）| `nobits`（无文件内容，仅占
  大小），互斥，同现报错；旗标 `exec`、`write`、`alloc`（布尔，
  独立覆盖默认值）；`align=N`（N 为正的 2 的幂，默认 1）。
- 公认默认：精确拼写 `.text`→exec+alloc、`.data`→write+alloc、
  `.bss`→nobits+write+alloc（`.text`/`.data` 为 progbits 类型），
  均 align=1；其余节名统一默认 alloc/progbits/noexec/nowrite/
  align=1。显式属性独立覆盖。从不写 `section` 时的隐式默认节即
  `.text`，沿用其公认默认。
- 属性只在节首次出现时声明；重开已有节时再写属性报错
  `section '<name>' attributes already declared`（防静默覆盖）；
  重开时不写属性 = 纯切换。
- `resb` 系列在 `nobits` 节中不写文件字节、仅增大节大小；
  `progbits` 节中写零（与 flat binary 现状一致）；`align` 的
  填充字节在 `nobits` 节中同样不写文件字节。节内 `align n` 的
  elf64 下 `sh_addralign` 取 max(属性 `align=N`, 节内 `align`
  指令值)，文件内仍填 fill 字节。
- flat binary 下写节属性报错
  `section attributes require elf64 output`。

### 9.4 符号解析

- 两趟：第一趟计算每条语句的大小并收集符号定义；第二趟求值表达式
  并写出字节。允许前向引用。
- 数据伪指令的大小只依赖操作数个数与宽度，与表达式的值无关。指令的
  大小由助记符与操作数形态（寄存器宽度、显式宽度前缀、直接/间接
  分支）决定；直接分支在自动松弛模式下需要迭代布局，使每条分支在
  rel8 与 rel32 之间稳定后再固定符号值（见 9.6）。
- 符号值在第一趟布局稳定后确定，第二趟不再改变任何语句的大小。
- `global name[, ...]` / `extern name[, ...]`：逗号分隔标识符
  列表；`.name` 形式按 9.1 的引用规则先归属到当前归属基。
  - `global x` 允许写在 `x:` 定义之前（前置声明）；第一趟末校验
    `x` 在文件中有定义。
  - `extern` 是文件作用域声明：对符号的引用可以出现在 `extern`
    声明之前；声明与引用的顺序无关——绑定与重定位与顺序无关
    （符号表内的先后顺序仍按声明顺序，extern 依次排在 GLOBAL
    组内）。
  - 校验规则（第一趟末统一执行）：(1) `global x` 且 `x` 未定义 →
    报 `global symbol 'x' is not defined`；(2) `extern x` 且
    `x` 在文件中有定义 → 报错（extern 与定义冲突）；(3) 同一符号
    同时 `global` 与 `extern` → 报错；(4) 重复 `extern x` /
    重复 `global x` → 幂等，允许；(5) 无隐式 extern：未定义且
    未声明 extern 的符号引用维持 `undefined symbol` 报错。
  - 声明的 extern 即进符号表（SHN_UNDEF），即使从未被引用。
  - elf64 下 `global` 的符号 binding=GLOBAL，其余标签 LOCAL；
    所有符号 type=STT_NOTYPE。flat binary 下 `global`/`extern`
    一律报错（`'global' requires elf64 output` 风格，与 org 报错
    一致）。
- 表达式级规则（elf64）：纯常量（数字、同节标签差、`$` 与同节
  标签之差）无重定位；`sym`、`sym±常量`、`常量±sym` 对 sym 产生
  重定位，加数 = 常量部分；`$` 作为写入值对节符号产生重定位，
  类型按写入宽度；同节标签差是唯一消解语境（汇编期可算差）；
  跨节差、`sym1 + sym2`、`ext1 - ext2`、含符号的乘除等报错
  （extern 只能 ± 纯常量）。
- elf64 下任何符号引用（含本地标签）都产生重定位，不消解；
  例外是直接分支的本地短分支照旧松弛（两趟后距离确定 → 直接
  编码，无重定位），extern 目标固定 near。
- 写入形态 → 重定位类型表（加数为该字段的写入值）：

  | 写入形态 | 重定位 | 加数 |
  | --- | --- | --- |
  | `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | off |
  | `mov r64, sym`（64 位目标立即数） | `R_X86_64_64`（强制 movabs 形式，不用 C7 imm32sx） | 0 |
  | `mov r32, sym` | `R_X86_64_32` | 0 |
  | 直接 `call`/`jmp`/`jcc sym`（近分支且含符号引用；本地标签同样产生） | `R_X86_64_PLT32` | `disp字段值 − 4` |
  | 内存 `[sym+off]`（默认 RIP-relative） | `R_X86_64_PC32` | `off − 4` |
  | `[abs sym]`（显式绝对） | `R_X86_64_32S` | 0 |
  | `$` 写入数据/立即数 | 对节符号（SECTION 符号）重定位，类型按宽度 | 节内偏移（字段写入值） |

- `常量 − sym` 语义：加数 = 常量部分，链接结果 = S + addend
  （符号恒以正号参与；`-sym`、`5 - sym` 均如此），与 NASM 一致，
  便于交叉核对。
- 带重定位的字段不做值域检查（链接期才知值）；纯常量保持现有
  值域检查。`float`/`double` 与指令 imm8 等含符号引用一律报错。
- 寻址默认：elf64 下内存操作数默认 RIP-relative
  （`mov rax, [sym]` 即 `[rel sym]`），`[rel ...]`/`[abs ...]`
  显式覆盖；flat binary 保持绝对寻址不变。

### 9.5 输出与 CLI

- `--frontend=lang` 默认把程序汇编为 flat binary（`-o` 指定输出
  文件，缺省写标准输出）。
- `-f, --format <bin|elf64>`：lang 前端输出格式，默认 bin。
  `--format=elf64` 产出 ELF64 ET_REL 目标文件，要求
  `--frontend=lang`（否则报
  `tatum: --format=elf64 requires --frontend=lang`），且与
  `--emit-asm` 互斥（报 `tatum: --format=elf64 and --emit-asm
  are mutually exclusive`）；非法值报 `tatum: invalid format '<值>'
  (expected 'bin' or 'elf64')`。目标文件同样经 `-o` 或标准输出写出
  （Windows 下为二进制模式）。
- `--emit-asm` 仍是诊断转储：输出规范化语句 IR 文本，不生成二进制。

### 9.6 指令编码

汇编器支持 x86-64 常用整数与浮点子集，操作数顺序为目标在前
（`mov dst, src`）。

- 数据传送：`mov`、`movabs`、`lea`、`push`、`pop`。
- 算术/逻辑：`add`、`adc`、`sub`、`sbb`、`and`、`or`、`xor`、`cmp`、
  `test`、`inc`、`dec`、`neg`、`not`。
- 整数扩展：`movsx`/`movzx`（源宽度由寄存器或内存宽度前缀决定，
  `movsx` 的 dword 源只支持 64 位目标）、`imul`（单、双、三操作数）、
  `mul`/`div`/`idiv`、`shl`/`shr`/`sar`/`rol`/`ror`（计数为 `cl`
  或 imm8）、`cmovcc`、`setcc`（条件码与 `jcc` 相同）、`xchg`、
  `bswap`。
- 位操作与转换：`bt`/`bts`/`btr`/`btc`（位索引为寄存器或 imm8，
  支持 16/32/64 位）、`bsf`/`bsr`、`cbw`/`cwde`/`cdqe`、
  `cwd`/`cdq`/`cqo`。
- 无操作数指令：`leave`、`int3`、`hlt`、`ud2`、`clc`/`stc`/`cmc`、
  `cld`/`std`、`lahf`/`sahf`。
- 控制转移：`jmp`、`call`、`ret`、`nop`、`int`、`syscall`，以及条件
  跳转：`jo`/`jno`、`jb`/`jc`/`jnae`、`jae`/`jnb`/`jnc`、
  `je`/`jz`、`jne`/`jnz`、`jbe`/`jna`、`ja`/`jnbe`、`js`/`jns`、
  `jp`/`jpe`、`jnp`/`jpo`、`jl`/`jnge`、`jge`/`jnl`、`jle`/`jng`、
  `jg`/`jnle`。
- 寄存器：8/16/32/64 位通用寄存器，包括高字节寄存器
  `ah`/`ch`/`dh`/`bh` 与低字节寄存器 `spl`/`bpl`/`sil`/`dil`；
  SSE 寄存器 `xmm0`–`xmm15`；AVX 寄存器 `ymm0`–`ymm15`；x87 栈寄存器
  `st`（等价 `st(0)`）与 `st(0)`–`st(7)`；名字大小写不敏感。
- 浮点（SSE 标量）：`movss`/`movsd`、`addss`/`addsd`、
  `subss`/`subsd`、`mulss`/`mulsd`、`divss`/`divsd`、
  `sqrtss`/`sqrtsd`、`minss`/`minsd`、`maxss`/`maxsd`、
  `comiss`/`comisd`、`ucomiss`/`ucomisd`、
  `roundss`/`roundsd`（第三操作数为 imm8 舍入模式）、
  `cvtsi2ss`/`cvtsi2sd`、`cvttss2si`/`cvttsd2si`、
  `cvtss2si`/`cvtsd2si`、`cvtss2sd`/`cvtsd2ss`。
- 浮点（SSE/SSE2 打包）：`movaps`/`movups`/`movapd`/`movupd`、
  `addps`/`addpd`、`subps`/`subpd`、`mulps`/`mulpd`、
  `divps`/`divpd`、`sqrtps`/`sqrtpd`、`minps`/`minpd`、
  `maxps`/`maxpd`、`andps`/`andnps`/`orps`/`xorps`、
  `andpd`/`andnpd`/`orpd`/`xorpd`、`unpcklps`/`unpckhps`/
  `unpcklpd`/`unpckhpd`，以及带 imm8 的比较/洗牌形式
  `cmpps`/`cmppd`/`cmpss`/`cmpsd`、`shufps`/`shufpd`，
  `movmskps`/`movmskpd`（目标为 32 位通用寄存器），以及打包转换
  `cvtps2pd`/`cvtpd2ps`/`cvtdq2ps`/`cvtps2dq`/`cvttps2dq`/
  `cvtdq2pd`/`cvtpd2dq`/`cvttpd2dq`。内存操作数的浮点/整数宽度由
  助记符或显式宽度前缀决定。
- 打包整数（SSE2）：`movdqa`/`movdqu`（xmm 与 xmm/m128）、
  `movd`/`movq`（xmm 与 32/64 位通用寄存器或内存之间）、
  `paddb`/`paddw`/`paddd`/`paddq`、`psubb`/`psubw`/`psubd`/
  `psubq`、`paddsb`/`paddsw`/`paddusb`/`paddusw`、`psubsb`/
  `psubsw`/`psubusb`/`psubusw`、`pmullw`/`pmulhw`/`pmulhuw`/
  `pmuludq`/`pmaddwd`/`psadbw`、`pand`/`pandn`/`por`/`pxor`、
  `pcmpeqb`/`pcmpeqw`/`pcmpeqd`、`pcmpgtb`/`pcmpgtw`/`pcmpgtd`、
  `punpcklbw`/`punpcklwd`/`punpckldq`/`punpcklqdq` 与
  `punpckhbw`/`punpckhwd`/`punpckhdq`/`punpckhqdq`、
  `packsswb`/`packssdw`/`packuswb`、`pavgb`/`pavgw`、`pminsw`/
  `pmaxsw`、`pminub`/`pmaxub`、`psllw`/`pslld`/`psllq`、
  `psrlw`/`psrld`/`psrlq`、`psraw`/`psrad`（第二操作数为
  xmm/m128 或 imm8）、`pslldq`/`psrldq`（第二操作数为 imm8）、
  `pshufd`/`pshuflw`/`pshufhw`（第三操作数为 imm8）。
- 打包浮点与重复传送（SSE3）：`addsubps`/`addsubpd`、
  `haddps`/`haddpd`、`hsubps`/`hsubpd`、`movsldup`/`movshdup`/
  `movddup`、`lddqu`（仅内存源）、`fisttp`（x87 截断存储整数）、
  `monitor`/`mwait`。
- 打包整数（SSSE3）：`pshufb`、`phaddw`/`phaddd`/`phaddsw`、
  `phsubw`/`phsubd`/`phsubsw`、`pmaddubsw`/`pmulhrsw`、
  `psignb`/`psignw`/`psignd`、`pabsb`/`pabsw`/`pabsd`、
  `palignr`（第三操作数为 imm8）。
- 打包整数与浮点（SSE4.1）：`blendps`/`blendpd`/`pblendw`、
  `blendvps`/`blendvpd`/`pblendvb`、`dpps`/`dppd`、`mpsadbw`、
  `roundps`/`roundpd`（以上立即数形式第三操作数为 imm8）、
  `extractps`/`insertps`、`pextrb`/`pextrd`/`pextrq`、
  `pinsrb`/`pinsrd`/`pinsrq`（寄存器形式为 r32/r64，内存形式为
  m8/m32/m64）、`movntdqa`（仅内存源）、`packusdw`、`pcmpeqq`、
  `phminposuw`、`pminsb`/`pminsd`/`pminuw`/`pminud`、
  `pmaxsb`/`pmaxsd`/`pmaxuw`/`pmaxud`、`pmuldq`/`pmulld`、
  `pmovsxbw`/`pmovsxbd`/`pmovsxbq`/`pmovsxwd`/`pmovsxwq`/
  `pmovsxdq`、`pmovzxbw`/`pmovzxbd`/`pmovzxbq`/`pmovzxwd`/
  `pmovzxwq`/`pmovzxdq`、`ptest`。
- 字符串比较（SSE4.2）：`pcmpestri`/`pcmpestrm`、`pcmpistri`/
  `pcmpistrm`（第三操作数为 imm8）。
- AVX（VEX 编码浮点/传送子集）：`vmovaps`/`vmovapd`/`vmovups`/
  `vmovupd`、`vmovdqa`/`vmovdqu`（xmm/ymm 与 xmm/ymm/m128/m256）、
  `vmovss`/`vmovsd`（两操作数装载/存储，或三操作数寄存器合并形式）、
  `vmovd`/`vmovq`（xmm 与 r32/r64/m32/m64 之间）、`vmovddup`/
  `vmovsldup`/`vmovshdup`、`vmovntps`/`vmovntpd`/`vmovntdq`（仅存储）、
  `vlddqu`（仅内存源）、`vaddps`/`vaddpd`/`vaddss`/`vaddsd` 等
  `vadd`/`vsub`/`vmul`/`vdiv`/`vmin`/`vmax` 的 `ps`/`pd`/`ss`/`sd`
  三操作数形式、`vandps`/`vandpd`/`vandnps`/`vandnpd`/`vorps`/`vorpd`/
  `vxorps`/`vxorpd`、`vaddsubps`/`vaddsubpd`、`vhaddps`/`vhaddpd`/
  `vhsubps`/`vhsubpd`、`vsqrtps`/`vsqrtpd`（两操作数）与
  `vsqrtss`/`vsqrtsd`（三操作数）、`vmovmskps`/`vmovmskpd`、
  `vbroadcastss`/`vbroadcastsd`、`vinsertf128`/`vextractf128`
  （末位为 imm8）、`vzeroupper`/`vzeroall`、`vptest`。
  转换：`vcvtps2pd`/`vcvtdq2pd`（扩宽：目标 xmm/ymm 决定 128/256
  位形式，寄存器源为 xmm，内存源为半宽 m64/m128）、`vcvtpd2ps`/
  `vcvtpd2dq`/`vcvttpd2dq`（收窄：目标恒为 xmm，寄存器源为
  xmm/ymm；内存源没有 128/256 位宽度前缀可写，裸内存一律按 256
  位处理）、`vcvtdq2ps`/`vcvtps2dq`/`vcvttps2dq`（同宽）、
  `vcvtss2sd`/`vcvtsd2ss`（三操作数标量）、`vcvtss2si`/`vcvttss2si`/
  `vcvtsd2si`/`vcvttsd2si`（目的 r32/r64，源 xmm/m32|m64）、
  `vcvtsi2ss`/`vcvtsi2sd`（三操作数，整数源为 r32/r64 或
  dword/qword 内存）。比较：`vcomiss`/`vucomiss`/`vcomisd`/
  `vucomisd`（两操作数标量，设置标志）、`vcmpps`/`vcmppd`/
  `vcmpss`/`vcmpsd`（三操作数加末位 imm8 谓词）。洗牌与解包：
  `vshufps`/`vshufpd`（三操作数加末位 imm8）、`vunpcklps`/
  `vunpckhps`/`vunpcklpd`/`vunpckhpd`。位测试：`vtestps`/`vtestpd`。
  排列与掩码传送：`vperm2f128`（三操作数加末位 imm8）、
  `vpermilps`/`vpermilpd`（imm8 形式 `dst, src, imm8` 或寄存器
  控制形式 `dst, controls, data`，按第三操作数是否为立即数选择）、
  `vmaskmovps`/`vmaskmovpd`（装载形式 `dst, mask, mem`，存储形式
  `mem, mask, src`）。128 位与 256 位形式分别使用 xmm 与 ymm；
  同一条指令内所有向量操作数宽度必须一致，标量形式只接受 xmm。
- AVX2（VEX 打包整数子集）：`vpadd*`/`vpsub*`（`b`/`w`/`d`/`q` 及
  饱和变体）、`vpand`/`vpandn`/`vpor`/`vpxor`、`vpcmpeq*`/`vpcmpgt*`、
  `vpmin*`/`vpmax*`（`ub`/`sw`/`sb`/`sd`/`uw`/`ud`）、`vpavg*`、
  `vpmullw`/`vpmulhw`/`vpmulhuw`/`vpmuludq`/`vpmaddwd`/`vpsadbw`、
  `vpunpck*`、`vpacksswb`/`vpackssdw`/`vpackuswb`/`vpackusdw`、
  `vphadd*`/`vphsub*`、`vpmaddubsw`/`vpmulhrsw`、`vpsign*`、`vpabs*`、
  `vpshufb`/`vpshufd`/`vpshuflw`/`vpshufhw`、`vpsll*`/`vpsrl*`/`vpsra*`
  （计数为 xmm/m128 或 imm8）、`vpslldq`/`vpsrldq`、`vpmovsx*`/
  `vpmovzx*`、`vpmuldq`/`vpmulld`、`vpcmpeqq`、`vinserti128`/
  `vextracti128`（末位为 imm8）、`vperm2i128`（三操作数加末位
  imm8）、`vpermps`/`vpermd`（`dst, indices, data`，仅 ymm）、
  `vpermq`/`vpermpd`（`dst, src, imm8`，仅 ymm，VEX.W=1）、
  `vpmaskmovd`/`vpmaskmovq`（装载/存储形式同 `vmaskmovps`）。
- AVX-512（EVEX 编码）：算术与位逻辑 `vaddps`/`vaddpd`/`vsubps`/
  `vsubpd`/`vmulps`/`vmulpd`/`vpaddd`/`vpsubd`/`vpandd`/`vpord`/
  `vpxord`（EVEX.NDS，xmm/ymm/zmm 等宽，要求 avx512f）、掩码传送
  `vmovdqu32`（avx512f）/`vmovdqu8`（avx512bw）的装载/存储形式、
  移位立即数 `vpslld`/`vpsrld`（EVEX.NDD：目标在 vvvv、源在
  ModRM.rm）及 qword 形式 `vpsllq`/`vpsrlq`/`vpsraq`（EVEX.NDD.W）、
  变量计数移位 `vpsllvq`/`vpsrlvq`/`vpsravq`（EVEX.NDS.W）、旋转
  `vprold`/`vprord`/`vprolq`/`vprorq`（imm8 与变量计数两种形式，
  qword 为 W1；以上均要求 avx512f，变量计数形式含
  `{1to8}`/`{1to16}` 广播形式）、三目逻辑 `vpternlogd`/`vpternlogq`
  （EVEX.NDS，三操作数加末位 imm8 真值表，qword 为 W1）、洗牌
  `vshufi32x4`/`vshufi64x2`（EVEX.NDS，仅 ymm/zmm，三操作数加
  末位 imm8，qword 为 W1）、排列 `vpermd`/`vpermq`/`vpermps`/
  `vpermpd` 的 EVEX 形式（变量计数 NDS 形式仅 ymm/zmm；`vpermq`/
  `vpermpd` 另有 imm8 形式；qword 为 W1）、双源排列 `vpermi2d`/
  `vpermi2q`/`vpermi2ps`/`vpermi2pd` 与 `vpermt2d`/`vpermt2q`/
  `vpermt2ps`/`vpermt2pd`（EVEX.NDS，xmm/ymm/zmm 等宽；qword 为
  W1；以上均要求 avx512f，含 `{1to4}`/`{1to8}`/`{1to16}` 广播
  形式）、算术扩展 `vscalefps`/`vscalefpd`（EVEX.NDS 三操作数）、
  `vgetexpps`/`vgetexppd` 与 `vrcp14ps`/`vrcp14pd`/`vrsqrt14ps`/
  `vrsqrt14pd`（两操作数）、`vgetmantps`/`vgetmantpd`（两操作数
  加末位 imm8 规格化控制）、`valignd`/`valignq`（EVEX.NDS 三操作数
  加末位 imm8；以上 qword 形式均为 W1，要求 avx512f，含广播形式）、
  前导零计数 `vplzcntd`/`vplzcntq` 与冲突检测 `vpconflictd`/
  `vpconflictq`（两操作数，qword 为 W1，要求 avx512cd，含广播
  形式）、掩码目标比较/测试
  `vpcmpeqd`/`vpcmpeqq`/`vpcmpgtd`/`vpcmpgtq`/`vptestmd`/`vptestmq`
  （目的为 k0..k7，编码进 ModRM.reg；`{kN}` 写掩码编码进 aaa，
  k 目的不允许 `{z}`）、转换 `vcvtdq2ps`（等宽）/`vcvtps2pd`
  （源宽为目标一半，HV 元组 disp8×32）/`vcvtpd2ps`（目标宽为源
  一半，L2 强制 512 形式）。
  标量算术 `vaddss`/`vaddsd`/`vsubss`/`vsubsd`/`vmulss`/`vmulsd`/`vdivss`/`vdivsd`/`vsqrtss`/`vsqrtsd` 的 EVEX
  形式（L0 强制，支持掩码/零合并与嵌入式舍入；ss 为 W0、
  sd 为 W1）。
  内存 disp8 压缩元组按形式登记：全向量元组（TFV）的 N 随形式
  宽度（128/256/512 → 16/32/64），固定宽度行使用字面 T4..T64，
  广播形式按元素大小压缩（dword→T4、qword→T8）；值非 N 倍数时
  用 disp32。广播形式（`{1toN}`）编码 EVEX.b=1。同一助记符的 VEX 与 EVEX 形式按操作数
  宽度与装饰符自动选择（无装饰符时优先声明在前的非 EVEX 形式），
  扩展要求按形式独立检查。

- 浮点/整数传送（SSE/SSE2）：`movlps`/`movhps`/`movhlps`/`movlhps`
  （SSE）、`movlpd`/`movhpd`（SSE2），以及非临时存储
  `movntdq`/`movnti` 与 `maskmovdqu`；`clflush`、`prefetchnta`/
  `prefetcht0`/`prefetcht1`/`prefetcht2` 要求内存操作数。
- 内存屏障与等待：`lfence`/`mfence`/`sfence`、`pause`。
- 字符串指令（仅无操作数形式）：`movsb`/`movsw`/`movsd`/`movsq`、
  `stosb`/`stosw`/`stosd`/`stosq`、`lodsb`/`lodsw`/`lodsd`/`lodsq`、
  `cmpsb`/`cmpsw`/`cmpsd`/`cmpsq`、`scasb`/`scasw`/`scasd`/`scasq`。
  宽度由助记符后缀决定：`b` 无前缀，`w` 为 `66`，`d` 无前缀，`q`
  为 REX.W。`movsd`/`cmpsd` 带操作数时仍按同名 SSE 指令编码。
- 指令前缀：`rep <insn>`（`F3`）用于 movs/stos/lods；`repe <insn>`
  （`F3`）与 `repne <insn>`（`F2`）用于 cmps/scas；其他组合报错。
  `lock <insn>`（`F0`）要求目的操作数为内存，且指令限于
  `add`/`adc`/`and`/`btc`/`btr`/`bts`/`cmpxchg`/`cmpxchg8b`/
  `cmpxchg16b`/`dec`/`inc`/`neg`/`not`/`or`/`sbb`/`sub`/`xadd`/
  `xchg`/`xor`。前缀字节写在指令自身的 `66`/REX 之前。
- 原子指令：`xadd r/m, reg`（`0F C0`/`0F C1`）、
  `cmpxchg r/m, reg`（`0F B0`/`0F B1`）、`cmpxchg8b m64` 与
  `cmpxchg16b m128`（`0F C7 /1`，后者带 REX.W）。
- 系统信息（无操作数）：`cpuid`（`0F A2`）、`rdtsc`（`0F 31`）、
  `rdtscp`（`0F 01 F9`）、`rdpmc`（`0F 33`）、`xgetbv`（`0F 01 D0`）
  与 `xsetbv`（`0F 01 D1`）。
- 位计数与字节序：`popcnt`（`F3 0F B8`）、`lzcnt`（`F3 0F BD`）、
  `tzcnt`（`F3 0F BC`）、`crc32`（`F2 0F 38 F0/F1`，目的为 32/64
  位通用寄存器）与 `movbe`（`0F 38 F0/F1`）；均支持 16/32/64 位宽度
  （`crc32` 来源另有字节形式）。
- 随机数：`rdrand`（`0F C7 /6`）与 `rdseed`（`0F C7 /7`），支持
  16/32/64 位寄存器目的操作数。
- 端口 I/O：`in al/ax/eax, dx|imm8` 与 `out dx|imm8, al/ax/eax`；
  累加器只能是 `al`/`ax`/`eax`，端口为 `dx` 或 8 位立即数。
- 系统寄存器与描述符：`rdmsr`/`wrmsr`、`sysenter`/`sysexit`、
  `swapgs`、`rdpkru`/`wrpkru`、`invd`/`wbinvd`、`clts`、`cli`/`sti`；
  `sgdt`/`sidt`/`lgdt`/`lidt`（内存操作数，可用 `tword`）、
  `invlpg`（内存操作数）、`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`
  （`0F 00 /ext`）与 `smsw`/`lmsw`（`0F 01 /ext`）。
- 浮点（x87）：`fld`/`fst`/`fstp`/`fild`/`fist`/`fistp`，
  `fadd`/`fsub`/`fsubr`/`fmul`/`fdiv`/`fdivr` 及其 `p` 变体，
  `fiadd`/`fisub`/`fisubr`/`fimul`/`fidiv`/`fidivr`，
  `fcom`/`fcomp`/`fcompp`/`fucom`/`fucomp`/`fucompp`，
  `fcomi`/`fcomip`/`fucomi`/`fucomip`，
  `fchs`/`fabs`/`fsqrt`/`frndint`/`fprem`/`fprem1`/`fscale`/`fxch`/
  `ffree`，常量与超越函数（`fld1`/`fldz`/`fldpi`/`fldl2e`/`fldl2t`/
  `fldlg2`/`fldln2`、`f2xm1`/`fyl2x`/`fyl2xp1`/`fsin`/`fcos`/
  `fsincos`/`fpatan`），以及 `fnstsw`/`fstsw`/`fnstcw`/`fldcw`/
  `finit`/`fninit`/`fclex`/`fnclex`/`fwait`/`fnop`/`fdecstp`/
  `fincstp`。x87 内存操作数必须书写宽度前缀（浮点
  `dword`/`qword`/`tword`，整数 `word`/`dword`/`qword`）。
- SSE 标量/打包指令带有最低扩展要求（`movss`、`addps` 等为 SSE，
  `movsd`、`addpd`、打包转换与打包整数指令为 SSE2，`roundss`/
  `roundsd`/`roundps`/`roundpd`、`blend*`、`pblend*`、`dpps`/`dppd`、
  `extractps`/`insertps`、`pextr*`/`pinsr*`、`movntdqa`、`mpsadbw`、
  `packusdw`、`pcmpeqq`、`phminposuw`、`pmins*`/`pmax*`、`pmovsx*`/
  `pmovzx*`、`pmuldq`/`pmulld`、`ptest` 为 SSE4.1，`pcmpestri`/
  `pcmpestrm`/`pcmpistri`/`pcmpistrm` 与 `crc32` 为 SSE4.2，
  `addsubps`/`addsubpd`、`haddps`/`haddpd`、`hsubps`/`hsubpd`、
  `movsldup`/`movshdup`/`movddup`、`lddqu`、`fisttp` 与 `monitor`/
  `mwait` 为 SSE3，`pshufb`、`phadd*`/`phsub*`、`pmaddubsw`/
  `pmulhrsw`、`psign*`、`pabs*`、`palignr` 为 SSSE3）；
  `movlps`/`movhps`/`movhlps`/`movlhps` 与
  `prefetch*` 为 SSE，`movlpd`/`movhpd`、`movntdq`/`movnti`、
  `maskmovdqu`、`clflush`、`lfence`/`mfence`/`sfence`、`pause`
  为 SSE2。`cmpxchg8b` 要求 CX8，`cmpxchg16b` 要求 CX16，
  `rdtscp` 要求 RDTSCP，`xgetbv`/`xsetbv` 要求 XSAVE，`popcnt` 要求
  POPCNT，`lzcnt` 要求 ABM，`tzcnt` 要求 BMI1，`crc32` 要求 SSE4.2，
  `movbe` 要求 MOVBE，`rdrand`/`rdseed` 分别要求 RDRAND/RDSEED，
  `rdpkru`/`wrpkru` 要求 PKU；AVX 浮点/传送形式（`vaddps`、
  `vmovaps`、`vzeroupper` 等）要求 AVX，本实现把所有 `vp*` 打包
  整数 VEX 形式（含 128 位）的最低要求统一记为 AVX2。`cpu` 伪指令
  设置当前允许的扩展，未启用的指令报错；整数、x87、字符串指令以及
  `cpuid`/`rdtsc`/`rdpmc` 等基线系统指令不受该检查限制。
- 操作数形态：
  - 立即数：任意汇编期表达式（按 8.3 求值）；
  - 寄存器（通用、xmm/ymm/zmm、掩码 k0..k7；zmm 与 k 寄存器不可作
    地址寄存器）；
  - EVEX 装饰符：寄存器/内存操作数后可跟掩码 `{k1}`..`{k7}` 与
    可选零合并 `{z}`（必须与掩码同时出现）；内存操作数可跟广播
    `{1toN}`（N 为元素个数，N × 元素字节数必须等于向量宽度，如
    zmm 的 dword 元素为 `{1to16}`、qword 为 `{1to8}`）；标量
    128 位形式的目标操作数可跟嵌入式舍入 `{rn-sae}`/`{rd-sae}`/
    `{ru-sae}`/`{rz-sae}` 或 `{sae}`（编码进 EVEX.b 与 LL 位，
    仅标量形式有效、与广播互斥）。装饰符只允许 EVEX（AVX-512）
    形式的目标操作数（广播必须出现在内存操作数上）；出现装饰符
    时即使操作数为 xmm/ymm 也强制使用 EVEX 编码。
  - 内存：`[base + index*scale + disp]`，`scale` 为 1/2/4/8，
    `base`/`index`/`disp` 均可省略；`[rel expr]` 表示 RIP 相对
    寻址，`disp` 在第二趟按指令末尾计算；`[abs expr]` 表示显式
    绝对寻址（`disp32`，elf64 下对符号产生 `R_X86_64_32S`）。
    elf64 下内存操作数默认 RIP-relative（`[sym]` 等价
    `[rel sym]`），`[rel ...]`/`[abs ...]` 显式覆盖；flat binary
    保持绝对寻址不变。elf64 下 `[base+sym]`/`[index*scale+sym]`
    （带基址/变址寄存器的符号位移）报错（见 9.7）。
- 宽度推导：优先由寄存器操作数决定。内存操作数没有寄存器可推导宽度
  时（如 `inc [rax]`、`mov [rax], 1`），必须书写 `byte`/`word`/
  `dword`/`qword`/`tword` 前缀，缺失时报 `operand size required`。
  浮点助记符可由助记符推导内存宽度；`cvtsi2ss`/`cvtsi2sd` 与
  `vcvtsi2ss`/`vcvtsi2sd` 的内存源及所有 x87 内存操作数仍必须显式
  书写宽度前缀。`vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` 的内存源按
  256 位处理（无 128/256 位宽度前缀可写）。
- 立即数形式选择：ALU 立即数同时支持 `83 /N ib` 短形式与
  `81 /N iz` 宽形式，`imul` 支持 `6B /r ib` 与 `69 /r id`，
  `push` 支持 `6A ib` 与 `68 iz`。**常量**立即数按值域自动选择：
  值落在有符号 8 位范围（-128..127）内时使用短形式，否则使用宽
  形式；**含符号引用**的立即数一律使用宽形式，不参与值域回退
  （语句大小与符号值无关，两趟长度稳定）。`strict byte|word|dword|
  qword` 前缀强制指定立即数编码宽度：`strict byte` 只匹配 1 字节
  立即数形式（值域在编码阶段检查），`strict dword` 只匹配 4 字节
  形式，无对应宽度的形式时报错；`strict` 只允许出现在立即数操作数
  上，单独出现的 `strict` 标识符按普通符号处理。
- `mov reg64, imm` 编码为符号扩展的 imm32；需要完整 64 位立即数时
  使用 `movabs`。
- 高字节寄存器不能与需要 REX 前缀的寄存器同时出现；`spl`/`bpl`/
  `sil`/`dil` 总是带 REX 前缀。
- 直接分支（`jmp`/`jcc`/`call`）的目标是标签或表达式。`call` 固定
  rel32；`jmp` 与 `jcc` 在自动松弛模式下从 rel8 开始，目标超出
  rel8 范围时升级为 rel32。配置键 `branch-relax`（命令行
  `--branch-relax <auto|none>`）选择策略：`auto`（默认，迭代松弛到
  最短可行形式）或 `none`（不做松弛，固定 rel32）。
- 间接分支：`jmp reg/mem`、`call reg/mem`。
- `ret` 可带可选 imm16；`int` 接受 imm8；`syscall` 与 `nop` 无操作数。
- 不支持的助记符报 `unsupported instruction '<name>'`。

### 9.7 本期限制

- 字符串只在 `db` 中支持；`dw`/`dd`/`dq` 与指令操作数中的字符串报错。
- 指令编码覆盖常用整数子集（含 `adc`/`sbb`、`movsx`/`movzx`、
  `imul`、`mul`/`div`/`idiv`、移位与循环移位、`cmovcc`/`setcc`、
  `xchg`、`bswap`、`bt`/`bts`/`btr`/`btc`、`bsf`/`bsr`、
  `cbw`/`cwde`/`cdqe`、`cwd`/`cdq`/`cqo` 与无操作数标志指令）、
  SSE/SSE2 标量、打包浮点、打包整数、SSE3/SSSE3/SSE4 扩展指令、
  AVX/AVX2 的 VEX 浮点、传送与打包整数子集、半宽/非临时传送、
  缓存控制
  指令、字符串指令与串前缀、原子指令、系统信息指令、位计数/CRC/
  字节序、随机数、端口 I/O、系统寄存器与描述符指令及常用 x87
  指令；MMX 暂不支持。AVX/AVX2 仅覆盖上述子集。AVX-512 已支持
  EVEX 首批指令（算术与位逻辑、掩码传送、移位与旋转、掩码目标
  比较/测试、转换、标量舍入、三目逻辑/洗牌/排列、算术扩展与 CD
  计数/冲突检测），装饰符 `{k}{z}`/`{1toN}`/`{rn-sae}` 等；
  剩余缺口为：更多 AVX-512 指令族（BW/DQ/VL）、掩码寄存器指令、
  gather/scatter、融合乘加（FMA）。`cpu` 只能
  检查已实现指令的扩展要求，未实现的扩展指令仍报
  `unsupported instruction`。
- 浮点字面量只作为 `float`/`double` 的初始化原子（可带一元符号）；
  不支持在表达式中对浮点值做算术。
- elf64 目标文件（P9）限制：跨节标签差、extern 参与的差、
  `sym1 + sym2`、非 mov 指令立即数引用符号、基址/变址寄存器 +
  符号位移、nobits 节内数据伪指令与指令（`resb`/`align` 除外，
  报 `cannot emit data in nobits section '<name>'`）均报错；
  `float`/`double` 与指令 imm8 含符号引用报错；不生成 GOT/PLT
  节，符号 `st_size` 恒 0，字符串表不去重；无符号 `type` 指令
  （符号恒 STT_NOTYPE）、无 common/TLS。相关设计见
  `docs/design-object-files.md`。

## 10. 与现有实现的差异

| 现有实现 | 本草案 |
| --- | --- |
| `%` 指令前缀 | `#`，可配置 |
| 行透传与字节恒等 | 全解析 + 语句 IR |
| `%macro` / `%endmacro` | `#macro { }` |
| `%if` / `%else` / `%endif` | `#if (cond) { } #elseif #else` |
| `%ifdef` 一族 | `defined()` / `is_macro()` |
| `%rep` / `%endrep` | `#repeat (n)` / `#for` |
| `%assign` | `#var` + 赋值 |
| `%%name`、`%local` | 显式 `#local`（块作用域） |
| `%rotate`、`%00`、`%?` 等 | 未纳入，TBD |
| 字符串宏指令 | 未纳入，TBD |

## 11. 未决事项

本节新语言语法范围内暂无未决事项。转义序列、字符常量、`$`、`align`
与 `res*` 已在第 2.4、4.2.1 与 9.2 节定案。第 10 节表中标注 TBD 的
项目属于与旧 `%` 前缀语法的对齐范围，尚未纳入本草案。
