---
title: Tatum 语言语法规范 v0.1
doc_id: SYNTAX
version: 1.135
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# Tatum 语言语法规范 v0.1

> **读者**：开发者、测试人员、AI Agent（强制约束见 [`AGENTS.md`](../AGENTS.md)）。
>
> 状态：已接受（Accepted）；词法（`src/lang_lexer.c`）、语法分析（`src/lang_ast.c`、`src/lang_parser.c`）、执行器（`src/lang_exec.c`、`src/lang_ir.c`、`src/lang_run.c`）、汇编器（`src/lang_asm.c`、`src/lang_symbol.c`）、x86-64 常用整数子集指令编码与 CLI 接入已实现。
>
> 本文规范原生 `tatum` 方言（`--syntax=tatum`，默认；ADR-0260）。`--syntax` 还可选择兼容方言 `nasm`（`%` 文本预处理器）、`masm` 与 `asm86`（MASM 文本预处理器），见 [`docs/design-frontends.md`](design-frontends.md) 与 [`docs/keywords.md`](keywords.md)。在 `tatum` 下，输入先完成词法与语法解析、卫生展开 `#` 元语句，默认汇编为 flat binary；`-E/--preprocess` 写出展开后的纯汇编文本，`--emit-asm` 输出规范化的语句 IR 文本（诊断转储）。`--syntax=nasm|masm|asm86` 在汇编前运行对应方言的文本预处理器（加 `-E` 则只展开），`--no-preprocess` 直接汇编已展开文本。
>
> 本文只记录已经确定的设计；尚未确定的部分集中列在第 11 节，并以 `TBD` 标注，不得在实现中自行选择。

## 1. 设计目标

- 现代、简洁、人类可读，不受 MASM/NASM 传统语法束缚。
- 全解析语句模型：整份源文件先完成词法与语法解析，再执行。放弃行透传与字节恒等。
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
- 词法器用单一深度计数器 d 判定换行是否结束语句：`(` 与 `[` 无条件使 d+1；`)` 与 `]` 仅在 d>0 时使 d−1（d 不为负，也不报错，闭合括号照常产生记号）。两类括号**共用一个**计数器，因此 `(]` 互相抵消。
- 换行仅在 d==0 时产生语句边界记号；`{}` 不参与计数，块内换行仍然结束语句。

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
- 多字符运算符：`..`（区间）、`...`（变参后缀）、`<<` `>>` `<=` `>=` `==` `!=` `<>` `&&` `||`，按最长匹配，其中 `...` 优先于 `..`。`=` 与 `<>` 是 NASM 的「等于 / 不等于」写法（ADR-0075 D7），与 `==` `!=` 同义；两条表达式路径（预处理与 lang）都认，`--syntax` 两档都接受。
- **`..` 的边界（在词法层面解决）**：除卫生标号（`..@N.name`）外，以 `..` 开头的标识符——即 NASM 的 `..start` 与保留的 `wrt` 名 `..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` / `..tpoff`——仅在 `--syntax=nasm` 方言下生效。在原生 `tatum`（及其他非 NASM 方言）中，普通用户标识符不能以 `@` 开头，因此词法器（`src/lang_lexer.c`）按 `lx.nasm ? is_nasm_id_start(lx.p[2]) : lx.p[2] == '@'` 分派：仅 `..@` 整体扫成一个标识符，其余所有 `..` 直接切为区间运算符，在词法层面直接支持 `0..n`、`n..m`、`(a+1)..n`、`0..(n)` 与 `0 ..n`，无需任何解析层拆分（`src/lang_parser.c` 零改动；TC-502）。
- 数字字面量：
  - 十进制，如 `123`；
  - 十六进制 `0x`/`0X`、二进制 `0b`/`0B`、八进制 `0o`/`0O`，如 `0x1F`、`0b1010`、`0o17`；基前缀后必须至少一位合法数字，否则按非法数字字面量报错（如 `0x`、`0b2`、`0o8`）；
  - 广播装饰符：十进制整数可带 `1toN` 后缀（`(t|T)(o|O) digits`，如 `1to16`），整体收为**单个**数字记号，供 `{1to16}` 等 AVX-512 装饰符在操作数解析时识别（见 9.5）；
  - 不支持 `_` 分隔符，也不支持 `$` 前缀（`$` 是当前位置标点记号）；
  - 数字后紧跟标识符字符（如 `12ab`、`0x1G`、`1_000`）按非法数字字面量报错；
  - 浮点字面量：`十进制整数 [toN 广播段] ['.' digits] [e/E [符号] digits]`（后两组可选但至少出现其一；`1.5`、`1e3`、`2.5E-4`，广播段后仍可接小数/指数段，如 `1to16.5`）；在 `float`/`double` 数据伪指令（见 9.2）、`--syntax=tatum` 下的 `dd`/`dq`/`dt`/`do` 初值（ADR-0278 D1）以及 `tatum` 宏层的编译期浮点值（4.2.1/8.3）中合法，出现在其他表达式中报错。
- 字符串字面量（ADR-0069）：
  - 三种引号都是字节串：单引号 `'...'`、双引号 `"..."`、反引号 `` `...` ``。前两者**不处理任何转义**——`'a\nb'` 与 `"a\nb"` 都是四个字节，`db "C:\path"` 里的反斜杠原样保留；反引号处理转义（下一条）。三种引号都**没有双写逃逸**：`'it''s'` 是「`'it'` 后跟 `'s'`」，第二个串未闭合，报词法错误（与 NASM 一致）。
  - 反引号转义集合：`\\`、`\'`、`\"`、`\?`，以及反斜杠后跟反引号本身；`\a` `\b` `\e` `\f` `\n` `\r` `\t` `\v` 八个控制字符；八进制 `\NNN`（1–3 位，取低 8 位，`\400` = 0）；`\xH` / `\xHH`（1–2 位十六进制）；`\uHHHH`（1–4 位）与 `\UHHHHHHHH`（1–8 位），码点按 UTF-8 编成 1–4 字节。
  - 反引号转义的严格侧例外（NASM 静默通过，这里报错）：未知转义（反引号串里的 `\q`）、零位数值转义（`\x` 后无十六进制位）、代理区码点（`\uD800`）、超过 `0x10FFFF` 的码点。
  - 作为数据伪指令的操作数时逐字节写出（见 9.2）；出现在其他表达式位置时按**多字节字符常量**处理：1..8 字节、小端打包为整数（`'ab'` = 0x6261），超过 8 字节报 `character constant too long (max 8 bytes)`。字符常量接受单引号与反引号，双引号仍只用于数据串（ADR-0069 D3）。
  - 不允许跨行，未闭合时报 `unterminated string literal`；
  - 词法阶段保留原文（含引号），解码在求值／汇编期进行。`%strlen` / `%substr` / `%str` / `%deftok` 与 `db` 共用同一份解码实现（`src/quote.c`，ADR-0069 D4），所以 `%strlen` 对反引号串 `a\x41` 与 `db` 对同一个串都算 2 字节。
  - 空字符常量（`''`，或一对空反引号）报 `empty character constant`。

### 2.5 词法自动机（形式化 DFA）

词法分析器（`src/lang_lexer.c`）的判定逻辑等价于下述**单计数器确定性自动机**。本节的状态表与 δ 转移表由 `tools/lexer-dfa.json` 单一数据源生成（`tools/gen_lexer_dfa.py`），网站演示器与差分测试共用同一数据，三者永不漂移。

**形式化定义。** M = (Q, Σ, δ, q₀)，其中：

- Q 为有限状态集（见状态表）；另带整数**深度计数器 d**（初始 0），是唯一的无界分量——`()`/`[]` 嵌套深度无界，因此 M 是单计数器自动机而非纯 DFA，完整格局为 (q, d)。
- Σ 为输入字符；转移按**字符类**给出（见 δ 表）。换行符 `\r\n` 视为单个换行符号（两字符消耗），孤立 `\r` 同 `\n`；起始处跳过 UTF-8 BOM。
- δ 表中**转移数组顺序即分派优先级**（同状态下先匹配先得）；个别转移带 ≤1 字符的前瞻（如小数点必须后随数字才进入小数段）——这是记法上的便利，等价的全消费自动机恒存在。
- 记号发射是 Mealy 式的：动作挂在转移上（发 `IDENT`/`NUMBER`/…、更新 d，或报错）。「不消费」转移表示回退到 START 重新分派当前字符。
- 错误语义：发出诊断并**终止**扫描（退出码 1），已扫到的记号保留（`--dump-tokens` 可看到部分转储）；数字类与未闭合字符串/块注释的错误位置在记号起点，非法字符的错误位置在当前字符。
- 输入耗尽即成功，自动追加 `EOF` 记号。

**字符类。** δ 表中字符类的含义：`newline`＝`\n` 或 `\r`（`\r\n` 按单个换行符号消耗）、`ws`＝空格/制表符、`eof`＝输入耗尽、`any`＝任意非 eof 字符、`else`＝兜底（含 eof，置于末位时即「其余一切」）、`other`＝不属于任何具体字符类的非 eof 字符；具体类：`slash` `/`、`star` `*`、`backslash` `\`、`quote` `'`/`"`、`semi` `;`、`meta` 元前缀字符、`dot` `.`、`lt` `<`、`gt` `>`、`eq` `=`、`bang` `!`、`amp` `&`、`pipe` `|`、`punct_open` `(`/`[`、`punct_close` `)`/`]`、`punct` 单字符标点与运算符（`+-*/%&|^~!<>=?:,.{}()[]$`）、`id_start` `[A-Za-z_]`、`id_char` `[A-Za-z0-9_]`、`digit` `0-9`、`digit_nonzero` `1-9`、`digit0` `0`、`hexdig` `[0-9a-fA-F]`、`bindig` `0-1`、`octdig` `0-7`、`xX` `x/X`、`bB` `b/B`、`oO` `o/O`、`tT` `t/T`、`eE` `e/E`、`plusminus` `+/-`。

**记号起点（record）与引号记忆。** 从 START 进入记号扫描态的转移带 `record` 标记：把当前 (行, 列) 记为记号起点，后续发射动作取起点到当前位置的原文。`quote` 类与状态有关：在 `STR` 态匹配的是**存储的开引号字符**（因此 `"a'` 中的 `'` 不是闭合符），其余状态匹配 `'` 或 `"`；`backtick` 类单独匹配反引号，只在 `START` 与 `STR_BT` 上使用。单/双引号串的 `\` 走 `any`（普通字节），只有 `STR_BT` 里的 `\` 进 `STR_ESC` 并吃掉下一个字符（ADR-0069）。

**图示。** 全自动机转移图见 [lexer-dfa.svg](img/lexer-dfa.svg)；交互演示器见 docs/web/index.html「词法自动机」章节（可输入源码片段逐字符步进）。

<!-- AUTOGEN:lexer-dfa START (generated by tools/gen_lexer_dfa.py; do not edit) -->

#### 状态表

| 状态 | 名称 | 组 | 说明 |
| --- | --- | --- | --- |
| `START` | 主分派 | main | 按优先级分派：换行→空白→注释→标识符→数字→字符串→元前缀→分号→...→双字符→单字符标点→错误 |
| `SLASH` | 斜杠后 | main | 已消费 '/'，判定 // 注释、/* 注释或单字符标点 |
| `LCOMM` | 行注释 | comment | 吞字符直到换行或 EOF（不消费换行），不产生记号 |
| `BCOMM` | 块注释 | comment | 吞字符直到 */（不嵌套）；内部换行推进行号、不产生语句边界 |
| `BCOMM_STAR` | 块注释星号 | comment | 块注释内已见 '*'，等待 '/' 闭合 |
| `IDENT` | 标识符 | main | [A-Za-z_][A-Za-z0-9_]*，仅 ASCII |
| `STR` | 字符串 | string | '...' 或 "..."；原文保留（含引号），不处理转义，不可跨行 |
| `STR_BT` | 反引号串 | string | `...`；反斜杠转义对（NASM 全集），不可跨行 |
| `STR_ESC` | 反引号串转义 | string | 反引号串内已见反斜杠：跳过下一字符；下一字符为行尾或 EOF 时报未闭合 |
| `ZERO` | 前导 0 | number | 数字记号以 '0' 开头：按次字符分派 0x/0b/0o 或十进制 |
| `DIGITS` | 十进制整数 | number | 十进制整数位；可接 1toN 广播段、小数段或指数段 |
| `D_T` | 广播 t | number | 整数后已见 t/T：必须接 o/O，否则非法数字字面量 |
| `D_TO` | 广播 to | number | 已见 t/T o/O：必须接数字，否则非法数字字面量 |
| `D_BROAD` | 广播数字 | number | 1toN 广播段数字（整体并入 NUMBER 记号，供 {1to16} 装饰符）；其后仍可接小数/指数段 |
| `D_DOT` | 小数点 | number | 已消费 '.'（前瞻保证次字符为数字）：进入小数段 |
| `D_FRAC` | 小数部分 | number | 小数位；记号升级为 FLOAT；其后可接指数段 |
| `D_EXP` | 指数 e | number | 已消费 e/E：必须接数字或符号+数字，否则非法数字字面量 |
| `D_EXP_SIGN` | 指数符号 | number | 指数符号后必须接数字，否则非法数字字面量 |
| `D_EXP_D` | 指数数字 | number | 指数位；记号升级为 FLOAT |
| `HEX0` | 0x 后 | number | 已消费 0x/0X：至少一位十六进制数字，否则非法数字字面量 |
| `HEX` | 十六进制 | number | 十六进制数字；尾随标识符字符（如 0x1G）报非法数字字面量 |
| `BIN0` | 0b 后 | number | 已消费 0b/0B：至少一位二进制数字，否则非法数字字面量 |
| `BIN` | 二进制 | number | 二进制数字；尾随标识符字符（如 0b12）报非法数字字面量 |
| `OCT0` | 0o 后 | number | 已消费 0o/0O：至少一位八进制数字，否则非法数字字面量 |
| `OCT` | 八进制 | number | 八进制数字；尾随标识符字符（如 0o8）报非法数字字面量 |
| `DOT1` | 点 | op | 已消费 '.'：再一个 '.' 为区间 ..，否则单字符标点 |
| `DOT2` | 双点 | op | 已消费 '..'：第三个 '.' 为变参后缀 ...（优先于 ..），否则区间运算符 |
| `LT` | < | op | 已消费 '<'：<< 或 <= 或单字符 |
| `GT` | > | op | 已消费 '>'：>> 或 >= 或单字符 |
| `EQ` | = | op | 已消费 '='：== 或单字符 |
| `BANG` | ! | op | 已消费 '!'：!= 或单字符 |
| `AMP` | & | op | 已消费 '&'：&& 或单字符 |
| `PIPE` | | | op | 已消费 '|'：|| 或单字符 |
| `ERR` | 错误 | error | 错误汇（图示用）：发出诊断、终止扫描，已扫记号保留 |

#### δ 转移表（转移数组顺序即分派优先级；`d` 为深度计数器）

| 源状态 | 字符类 | 前瞻 | 深度 | 动作 | 目标 | 见证 |
| --- | --- | --- | --- | --- | --- | --- |
| `START` | `newline` | — | `0` | 发 `NEWLINE` | `START` | `"\n"` |
| `START` | `newline` | — | `>0` | — | `START` | `"(\n)"` |
| `START` | `ws` | — | `any` | — | `START` | `"a b"` |
| `START` | `slash` | — | `any` | — | `SLASH` | `"/"` |
| `START` | `id_start` | — | `any` | — | `IDENT` | `"abc"` |
| `START` | `digit0` | — | `any` | — | `ZERO` | `"0"` |
| `START` | `digit_nonzero` | — | `any` | — | `DIGITS` | `"9"` |
| `START` | `quote` | — | `any` | — | `STR` | `"\"a\""` |
| `START` | `backtick` | — | `any` | — | `STR_BT` | `"`a`"` |
| `START` | `meta` | — | `any` | 发 `META` | `START` | `"#x"` |
| `START` | `semi` | — | `any` | 发 `SEMI` | `START` | `";"` |
| `START` | `dot` | — | `any` | — | `DOT1` | `"."` |
| `START` | `lt` | — | `any` | — | `LT` | `"<"` |
| `START` | `gt` | — | `any` | — | `GT` | `">"` |
| `START` | `eq` | — | `any` | — | `EQ` | `"="` |
| `START` | `bang` | — | `any` | — | `BANG` | `"!"` |
| `START` | `amp` | — | `any` | — | `AMP` | `"&"` |
| `START` | `pipe` | — | `any` | — | `PIPE` | `"|"` |
| `START` | `punct_open` | — | `any` | 发 `PUNCT` `d+1` | `START` | `"("` |
| `START` | `punct_close` | — | `>0` | 发 `PUNCT` `d-1` | `START` | `"(]"` |
| `START` | `punct_close` | — | `0` | 发 `PUNCT` | `START` | `")"` |
| `START` | `punct` | — | `any` | 发 `PUNCT` | `START` | `"$"` |
| `START` | `other` | — | `any` | 错 `unexpected character '%c'`（here） | `ERR` | `"@"` |
| `SLASH` | `slash` | — | `any` | — | `LCOMM` | `"//x\n"` |
| `SLASH` | `star` | — | `any` | — | `BCOMM` | `"/*x*/"` |
| `SLASH` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"/"` |
| `LCOMM` | `newline` | — | `any` | — 不消费 | `START` | `"//x\n"` |
| `LCOMM` | `eof` | — | `any` | — 不消费 | `START` | `"//x"` |
| `LCOMM` | `any` | — | `any` | — | `LCOMM` | `"//x\n"` |
| `BCOMM` | `star` | — | `any` | — | `BCOMM_STAR` | `"/*x*/"` |
| `BCOMM` | `newline` | — | `any` | — | `BCOMM` | `"/*\n*/"` |
| `BCOMM` | `eof` | — | `any` | 错 `unterminated block comment`（start） | `ERR` | `"/*x"` |
| `BCOMM` | `any` | — | `any` | — | `BCOMM` | `"/*x*/"` |
| `BCOMM_STAR` | `slash` | — | `any` | — | `START` | `"/*x*/"` |
| `BCOMM_STAR` | `newline` | — | `any` | — | `BCOMM` | `"/*x*\ny*/"` |
| `BCOMM_STAR` | `eof` | — | `any` | 错 `unterminated block comment`（start） | `ERR` | `"/*x*"` |
| `BCOMM_STAR` | `any` | — | `any` | — 不消费 | `BCOMM` | `"/*x*y*/"` |
| `IDENT` | `id_char` | — | `any` | — | `IDENT` | `"ab"` |
| `IDENT` | `else` | — | `any` | 发 `IDENT` 不消费 | `START` | `"ab"` |
| `STR` | `quote` | — | `any` | 发 `STRING` | `START` | `"\"a\""` |
| `STR` | `newline` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"\"ab\n"` |
| `STR` | `eof` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"\"ab"` |
| `STR` | `any` | — | `any` | — | `STR` | `"\"ab\""` |
| `STR_BT` | `backtick` | — | `any` | 发 `STRING` | `START` | `"`a`"` |
| `STR_BT` | `backslash` | — | `any` | — | `STR_ESC` | `"`a\\nb`"` |
| `STR_BT` | `newline` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"`ab\n"` |
| `STR_BT` | `eof` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"`ab"` |
| `STR_BT` | `any` | — | `any` | — | `STR_BT` | `"`ab`"` |
| `STR_ESC` | `newline` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"\"a\\\n"` |
| `STR_ESC` | `eof` | — | `any` | 错 `unterminated string literal`（start） | `ERR` | `"\"a\\"` |
| `STR_ESC` | `any` | — | `any` | — | `STR_BT` | `"`a\\nb`"` |
| `ZERO` | `xX` | — | `any` | — | `HEX0` | `"0x1"` |
| `ZERO` | `bB` | — | `any` | — | `BIN0` | `"0b1"` |
| `ZERO` | `oO` | — | `any` | — | `OCT0` | `"0o1"` |
| `ZERO` | `digit` | — | `any` | — | `DIGITS` | `"05"` |
| `ZERO` | `tT` | — | `any` | — | `D_T` | `"0t2"` |
| `ZERO` | `dot` | digit | `any` | — | `D_DOT` | `"0.5"` |
| `ZERO` | `dot` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"0."` |
| `ZERO` | `eE` | — | `any` | — | `D_EXP` | `"0e3"` |
| `ZERO` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0a"` |
| `ZERO` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"0"` |
| `DIGITS` | `digit` | — | `any` | — | `DIGITS` | `"12"` |
| `DIGITS` | `tT` | — | `any` | — | `D_T` | `"1t"` |
| `DIGITS` | `dot` | digit | `any` | — | `D_DOT` | `"1.5"` |
| `DIGITS` | `dot` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"1.."` |
| `DIGITS` | `eE` | — | `any` | — | `D_EXP` | `"1e3"` |
| `DIGITS` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1a"` |
| `DIGITS` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"1"` |
| `D_T` | `oO` | — | `any` | — | `D_TO` | `"1to2"` |
| `D_T` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1t2"` |
| `D_TO` | `digit` | — | `any` | — | `D_BROAD` | `"1to2"` |
| `D_TO` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1to"` |
| `D_BROAD` | `digit` | — | `any` | — | `D_BROAD` | `"1to23"` |
| `D_BROAD` | `dot` | digit | `any` | — | `D_DOT` | `"1to16.5"` |
| `D_BROAD` | `dot` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"1to2."` |
| `D_BROAD` | `eE` | — | `any` | — | `D_EXP` | `"1to2e3"` |
| `D_BROAD` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1to2x"` |
| `D_BROAD` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"1to2"` |
| `D_DOT` | `digit` | — | `any` | — | `D_FRAC` | `"1.5"` |
| `D_FRAC` | `digit` | — | `any` | — | `D_FRAC` | `"1.55"` |
| `D_FRAC` | `eE` | — | `any` | — | `D_EXP` | `"1.5e2"` |
| `D_FRAC` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1.5x"` |
| `D_FRAC` | `else` | — | `any` | 发 `FLOAT` 不消费 | `START` | `"1.5"` |
| `D_EXP` | `digit` | — | `any` | — | `D_EXP_D` | `"1e5"` |
| `D_EXP` | `plusminus` | — | `any` | — | `D_EXP_SIGN` | `"1e-5"` |
| `D_EXP` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1e"` |
| `D_EXP_SIGN` | `digit` | — | `any` | — | `D_EXP_D` | `"1e-5"` |
| `D_EXP_SIGN` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1e+"` |
| `D_EXP_D` | `digit` | — | `any` | — | `D_EXP_D` | `"1e55"` |
| `D_EXP_D` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"1e5e"` |
| `D_EXP_D` | `else` | — | `any` | 发 `FLOAT` 不消费 | `START` | `"1e5"` |
| `HEX0` | `hexdig` | — | `any` | — | `HEX` | `"0x1"` |
| `HEX0` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0x"` |
| `HEX` | `hexdig` | — | `any` | — | `HEX` | `"0x1F"` |
| `HEX` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0x1G"` |
| `HEX` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"0x1"` |
| `BIN0` | `bindig` | — | `any` | — | `BIN` | `"0b1"` |
| `BIN0` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0b2"` |
| `BIN` | `bindig` | — | `any` | — | `BIN` | `"0b10"` |
| `BIN` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0b12"` |
| `BIN` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"0b1"` |
| `OCT0` | `octdig` | — | `any` | — | `OCT` | `"0o1"` |
| `OCT0` | `else` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0o8"` |
| `OCT` | `octdig` | — | `any` | — | `OCT` | `"0o17"` |
| `OCT` | `id_char` | — | `any` | 错 `invalid numeric literal`（start） | `ERR` | `"0o18"` |
| `OCT` | `else` | — | `any` | 发 `NUMBER` 不消费 | `START` | `"0o1"` |
| `DOT1` | `dot` | — | `any` | — | `DOT2` | `".."` |
| `DOT1` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"."` |
| `DOT2` | `dot` | — | `any` | 发 `PUNCT` | `START` | `"..."` |
| `DOT2` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `".."` |
| `LT` | `lt` | — | `any` | 发 `PUNCT` | `START` | `"<<"` |
| `LT` | `eq` | — | `any` | 发 `PUNCT` | `START` | `"<="` |
| `LT` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"<"` |
| `GT` | `gt` | — | `any` | 发 `PUNCT` | `START` | `">>"` |
| `GT` | `eq` | — | `any` | 发 `PUNCT` | `START` | `">="` |
| `GT` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `">"` |
| `EQ` | `eq` | — | `any` | 发 `PUNCT` | `START` | `"=="` |
| `EQ` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"="` |
| `BANG` | `eq` | — | `any` | 发 `PUNCT` | `START` | `"!="` |
| `BANG` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"!"` |
| `AMP` | `amp` | — | `any` | 发 `PUNCT` | `START` | `"&&"` |
| `AMP` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"&"` |
| `PIPE` | `pipe` | — | `any` | 发 `PUNCT` | `START` | `"||"` |
| `PIPE` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `"|"` |

<!-- AUTOGEN:lexer-dfa END -->


## 3. 语句与块

- 块必须使用花括号 `{}`，不使用 `#end` 之类结束标记。
- 不存在悬挂 `#else`：`#else` 绑定最近的未配对 `#if`。
- 每个 `{}` 块引入一个词法作用域，`#local` 的作用域以其为边界。
- 普通语句的记号范围到换行为止；`()`/`[]` 分组之外的 `;`、所在块的 `}` 或输入结束同样结束普通语句。分组内部的 `;` 与换行一样不结束普通语句，因此宏调用的 `stmt` 实参可以先把完整记号序列交给调用点校验。普通语句内部出现 `{` 是语法错误，`}` 不会被普通语句吞掉。
- 块语句的头部与 `{` 之间、块 `}` 与后续 `#elseif`/`#else` 之间允许换行或 `;`。

## 4. 定义

### 4.0 文档注释

文档注释绑定到下一个顶层可文档化声明（`#const`、`#var`、`#expr`、`#macro`、`#struct`、普通标签），或绑定到显式的 `@target <name>`（`ADR-0253`、`ADR-0277`）。可识别的标签有 `@brief`、`@param <name>[: <class>] <desc>`、`@return <type> <desc>`、`@type <type> <desc>`、`@clobber`、`@writes`、`@emits`、`@note`、`@see`、`@deprecated`、`@target`、`@author`、`@version`、`@since`、`@license`、`@copyright`、`@commit`、`@tag`、`@branch`、`@ci`、`@todo`、`@bug`、`@warning`、`@example`、`@repo`、`@url`、`@issue`、`@pr`、`@workflow` 与 `@job`。`<class>` 是 §4.4 中的参数类别之一；`#expr` 的结果类型是 `int64`、`bool` 或 `address`，属于文档层面的细化，不是类型系统。`@param` 的名字/类别会与声明核对（`DC002`），在非 `#expr` 上写 `@return` 报 `DC003`，未绑定的注释报 `DC001`。这些都是 warning；`--emit-doc` 把收集到的模型渲染为 HTML、Markdown 或 JSON。

`#struct` 条目的 `kind` 为 `"struct"`，按声明顺序列出源码中的字段名和声明类型字符串（JSON 中在 `params` 之后紧跟 `fields` 数组，Markdown 中为 `- Fields:` 列表，HTML 中为 `<ul><li>` 列表）。字段不会自动填入 `params`；在 `#struct` 上显式写 `@param` 会报 `DC002` 警告，但该标签仍会像其他标签一样保留在条目里。非结构条目在 JSON 中不带 `fields` 键，Markdown/HTML 中也不带字段段。`--emit-doc` **不**求值或输出布局偏移、字节大小和对齐值（它在解析后返回，而 §4.9 的 `align(N)` 表达式在执行期求值）；偏移仍可通过源码中的 `Name.field` 常量获得。写在 `#struct { ... }` 大括号内部的文档注释不会绑定到单个字段。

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
- 展开结果作为一个整体（主表达式）参与外层表达式：`#const padded = align_up(x, 8) * 2` 等价于 `#const padded = (align_up 的结果) * 2`。
- **`#expr` 调用只活在宏层表达式里**。汇编器语句（`db`/`dw`/`dd`/`dq` 与指令）的操作数是**汇编器表达式**，宏层只做名字替换、不展开函数调用：`db twice(5)` 会原样交下去，
  由汇编器报 `AS013: function calls are notsupported in assembly operands`。要让它进数据伪指令，先落成 `#const`（`#const v = twice(5)` + `db v`），见 §8.2。唯一的例外是布局查询 `sizeof(Name)`（§4.9）：它取的是名字而不是表达式，在操作数位置按名字替换。
- 长表达式依靠 `()` 内部换行排版。
- 零参调用必须写作 `NAME()`；不带 `()` 的 `NAME` 是标识符，不是调用。
- 定义时参数列表必须写 `()`，零参定义写作 `#expr NAME() = expr`。

#### 4.2.1 表达式

- 原子：数字、字符串、标识符、`$`、调用 `NAME(args)`、括号 `(expr)`。
- **点号限定名**（ADR-0276）：`IDENT ('.' IDENT)+` 是一个名字，作用域键按点号拼写（`Name.field`）。它与其他标识符一样解析为编译期常量，键不存在时报 `EX007`。词法器不变（见 §4.9）。
- `$` 表示当前位置，值为 `org 基址 + 段输出偏移 + 段内偏移`；只能在汇编期求值（见 9.2），出现在执行期表达式中报错。
- **编译期字符串值**（ADR-0261）：宏层表达式中的**双引号**字符串字面量是编译期值，类型为 `LVAL_STR`，保存引号之间的原始字节。`#const` / `#var` 可绑定它，`#expr` 函数与宏 `value` 参数可返回它，`+` 拼接两个字符串，`==` / `!=` 逐字节比较并返回 `1` 或 `0`。**不存在隐式的 int/string 强转**：算术、位运算、移位、一元 `-` / `~` 与顺序运算符（`<`、`<=`、`>`、`>=`）都拒绝字符串，在 `+`、`==`、`!=` 中混用整数与字符串报 `EX074`，在仅数值上下文（`#if` 条件、`#for` 区间、`#repeat` 计数）中使用字符串同样报 `EX074`。单引号或反引号字符串**不是**编译期值，报 `EX020`；字符常量仍在汇编期按字节值参与表达式（ADR-0069 D3）。
- **编译期字符串内建**（ADR-0261）：`str(x)` 以十进制格式化整数（`str(42)` 为 `"42"`，`str(-1)` 为 `"-1"`），字符串则原样返回；`hex(n)` 以小写十六进制格式化整数，不带 `0x` 前缀，负数取无符号二进制补码（`hex(255)` 为 `"ff"`）；`strlen(s)` 返回字节长度；`substr(s, start, len)` 返回字节切片 `[start, start + len)`，当 `start < 0`、`len < 0` 或 `start + len > strlen(s)` 时报 `EX075`。合成的字符串超过 65,536 字节报 `EX076`。
- **语句替换**：字符串绑定被替换进普通语句（`db BANNER, 0`）时发射一个保留引号的字符串记号，使数据指令像消费字面量字符串一样消费它。
- **编译期浮点值**（ADR-0278 D1，仅 `tatum` 方言）：宏层表达式里的浮点字面量是类型为 `LVAL_FLOAT` 的编译期值，持有 IEEE-754 binary64 数值。`#const`/`#var` 可绑定它，与整数混用时整数提升为 binary64，`+` `-` `*` `/` 逐步按 binary64 求值并保存每个中间结果（不使用扩展精度，也不调用 `long double`）。除以零、binary64 溢出与非有限字面量（如 `1e999`）报 `EX081`；浮点操作数上的其他运算符（比较、`%`、移位、位运算、逻辑、一元 `~`/`!`）报 `EX074`；需要整数的位置（`#if` 条件、`#for` 范围、`#repeat` 次数、`#assert`）出现浮点值报 `EX019`。绑定被替换进语句时渲染为规范十进制字面量——17 位有效数字、恒含 `.` 或指数（`1.5`、`4.0`、`1e+20`、`-0.0`），负值拆成 `-` 加绝对值——可重新词法分析为单个浮点字面量。`str(x)` 以同样方式渲染浮点；`hex()` 仍只接受整数。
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
| 6 | `==` `!=` `=` `<>` |
| 7 | `<` `<=` `>` `>=` |
| 8 | `<<` `>>` |
| 9 | `+` `-` |
| 10 | `*` `/` `%` |

- 除一元运算符外均为左结合。
- 没有三目运算符，也没有逗号运算符。
- `defined(name)` 与 `is_macro(name)` 按普通调用解析：参数恰好是一个标识符。`defined(name)` 在 `name` 是 `#const`/`#var`/`#expr` 绑定时返回 `1`；`is_macro(name)` 在 `name` 是宏时返回 `1`；否则返回 `0`。
- 保留操作数谓词 `is_reg(operand)`、`is_mem(operand)`、`is_imm(operand)` 捕获其原始操作数记号切片（到分隔符深度为零处的配对 `)`，平衡嵌套的 `()`/`[]`），代入当前作用域中的参数/`#const`/`#var` 绑定，再用共享操作数分类器分类。每个在操作数匹配其类别时返回 `1`，否则返回 `0`。空参数或含顶层逗号的参数报错（`EX067`）。
- **Tier A 内省内建**（ADR-0250，`--syntax=tatum`）在展开期求值，无汇编器状态、不产生字节。`is_label(operand)` 对单个非寄存器标识符返回 `1`（不检查其存在性）。`op_size(operand)`、`reg_class(operand)`、`reg_id(operand)` 读取生成的寄存器表：宽度**以位计**（`rax`→64、`al`→8、`xmm0`→128；非寄存器、宽度为零的表项（mask 与 MMX）以及本地解析、不在生成表中的 x87 `st(i)` 均返回 `0`；按字节除以 8），类别（`1` GPR、`2` vector、`3` x87/MMX、`4` mask、`5` segment、`6` control/debug/test/tile、`0` 非寄存器），以及稳定 id（`code` 加上类别判别值，非寄存器为 `0`）。四个都像操作数谓词一样捕获原始操作数切片；空参数与顶层逗号报 `EX067`。
- `is_mnemonic(operand)` 与 `is_segment_register(operand)` 是 Tier A 名称形状谓词（ADR-0255），像其他查询调用一样捕获一个操作数切片。`is_mnemonic` 在操作数是单个标识符、且命名共享表中的指令助记符时返回 `1`（大小写不敏感，不检查 CPU 能力，不产生诊断）；`is_segment_register` 对单个命名段寄存器的标识符返回 `1`。非标识符操作数返回 `0`；空参数与顶层逗号报 `EX067`。
- `__FILE__` 与 `__LINE__` 是调用点内建，语义与预处理器宏一致：`__LINE__` 给出最内层展开的调用点行号，`__FILE__` 是字符串常量。`__ARCH__`（`"x86"`）、`__ENDIAN__`（`"little"`）、`__ABI__`（`"win64"`、`"sysv"` 或 `"baremetal"`，取自输出格式）与 `__FORMAT__`（当前输出格式的 `-f` 名：`"bin"`、`"elf64"`、`"win64"`、`"macho64"`、`"elf32"`、`"win32"`、`"macho32"` 或 `"omf"`）是不可变字符串常量。字符串常量只能用于 `==`/`!=` 比较；当整数值使用报 `EX020`。`has_isa("name")` 在 ISA 键存在于 `tools/cpus.dat` 且包含在输出格式基线中时返回 `1`；文件中途的 `cpu` 指令不影响它。
- **Tier B 汇编期名字**（`__BITS__`、`__SECTION__`、`__CPU__`、`__SECTION_FLAGS__`、`__SECTION_TYPE__`、`__SECTION_BITS__`、`__ORG__`、`cpu_has("name")`）在存在汇编器状态处求值：`__BITS__` 是当前 `bits` 值（16/32/64），`cpu_has("name")` 在 ISA 键存在于 `tools/cpus.dat` 且被当前 `cpu` 指令允许时返回 `1`（未给 `cpu` 指令时不限制；未知键报 `EX028`），`__SECTION__` 是当前节名（在任何 `section` 指令前为 `".text"`），`__CPU__` 是当前 `cpu` 指令的名称字符串（不受限时为 `"all"`），`__SECTION_FLAGS__` 是当前节在前端规范 ELF64 `SHF_*` 词汇表下的标志位（`SHF_WRITE`=1、`SHF_ALLOC`=2、`SHF_EXECINSTR`=4），在所有输出格式下取值相同（写出器在输出时翻译这些位；如 `.text`=6 = ALLOC|EXECINSTR，`.data`/`.bss`=3 = WRITE|ALLOC，`.rodata`=2 = ALLOC）。`__SECTION_TYPE__` 是当前节在前端词汇表下的类型（`0` PROGBITS、`1` NOBITS），`__SECTION_BITS__` 是当前节的逐节位宽（`16` 或 `32`，在节创建时固定，区别于代码位宽 `__BITS__`），`__ORG__` 是当前 org 基址（最近由 `org` 指令设置的值，默认 `0`）。数值型 Tier B 名字可出现在数据与指令操作数以及 `#assert` 中；`__SECTION__` 与 `__CPU__` 是字符串值，只能出现在 `#assert` 的 `==`/`!=` 比较中（否则 `EX070`）。
- **Tier C 布局相关名字**（`sym_kind(name)`、`sym_type(name)`、`sym_bind(name)`、`sym_vis(name)`、`sym_global(name)`、`section_of(name)`、`__SECTION_ALIGN__`、`__SECTION_SIZE__`、`sym_offset(name)`、`sym_common_size(name)`、`sym_common_align(name)`、`sym_private_extern(name)`）只在最终布局之后、`#assert` 内求值。`sym_kind` 返回 `0` Undefined、`1` Label、`2` Equ、`3` Extern；`section_of` 以字符串返回最终节名，未定义、Equ 与 Extern 符号返回 `""`。`sym_type` 返回符号的 `LangSymType`（`0` NOTYPE、`1` OBJECT、`2` FUNC、`10` IFUNC），`sym_bind` 返回*推导出的*绑定（`0` LOCAL、`1` GLOBAL、`2` WEAK），`sym_vis` 返回可见性（`0` DEFAULT、`1` INTERNAL、`2` HIDDEN、`3` PROTECTED），`sym_global` 在符号属于 global/导出组时返回 `1`。未定义名字或 `equ` 常量对四个元数据函数都返回 `0`（无符号记录）；`extern` 符号有记录且 `global` 置位，所以 `sym_global`/`sym_bind` 为 `1`、`sym_type`/`sym_vis` 为 `0`，除非 `type`/可见性声明覆盖它们。`__SECTION_ALIGN__` 是当前节的最终输出对齐（对象将携带的确切 `sh_addralign`：NASM `-f bin` 为 `attr_align`，否则为 `max(attr_align, max_align)`）。`__SECTION_SIZE__` 是当前节的最终字节大小（对象写出器输出的 `size`；NOBITS 节的大小含 `resb`/`align` 填充）。`sym_offset` 返回符号最终的节内偏移（未定义名字、`equ` 常量与 extern 符号为 `0`），`sym_common_size`/`sym_common_align` 返回 OMF `common` COMDEF 的大小/对齐（非 common 符号为 `0`），`sym_private_extern` 在符号携带 Mach-O private-extern 标志时返回 `1`（否则 `0`）。Tier C 名字出现在 `#assert` 之外报 `EX070`。字符串值只参与 `==`/`!=`，且必须与另一字符串比较（否则 `EX070`）。
- Tier B/C 名字不可用于展开期表达式（`#if`、`#const`、`#var`、`#expr`、宏体）；在这些地方使用报 `EX069`（"builtin requires assembly context"）。
- `#expr` 不支持变参：定义或调用时报错。

#### 4.2.2 内省内建参考

本小节给出 §4.2.1 中每个内省内建的典型应用，按分层（tier）分组。语义、取值范围与错误码已在 §4.2.1 规定，此处不再重复。每个内建只读取汇编器已持有的状态，因此一个不产生任何这些内建的程序会输出逐字节一致的结果（ADR-0250「零膨胀」）。

**Tier A — 展开期。** 由宏展开器在无汇编器状态下求值；可用于 `#if`、`#const`、`#var`、`#expr` 与宏体。

`is_reg(op)` / `is_mem(op)` / `is_imm(op)` — 分类操作数的形状，让单个宏能按形态特化。`is_reg` 与 `is_imm` 按语法分类（无上下文）；`is_mem` 需要当前位宽来消歧裸 `[disp32]`。

```text
; 场景：一个 load 宏按源操作数形态选择编码。
#macro load(dst: value, src: value) {
    #if is_reg(dst) && is_imm(src)
        mov dst, src          ; reg, imm
    #elif is_reg(dst) && is_mem(src)
        mov dst, src          ; reg, mem
    #elif is_mem(dst) && is_reg(src)
        mov dst, src          ; mem, reg
    #endif
}
```

`is_label(op)` — 对单个非寄存器标识符返回 `1`（不检查存在性），因此宏甚至能在符号定义之前区分符号与寄存器。

```text
; 场景：lea 只能取内存/符号地址，寄存器需回退为 mov。
#macro lea_of(dst: value, src: value) {
    #if is_label(src)
        lea dst, [src]        ; 符号地址
    #elif is_mem(src)
        lea dst, src          ; 已成形内存操作数
    #else
        mov dst, src          ; 寄存器：直接传送
    #endif
}
```

`op_size(op)` — 寄存器宽度（以位计），非寄存器（及宽度为零的表项）为 `0`。按字节除以 8。

```text
; 场景：按寄存器宽度选择数据伪指令宽度，为后续存储留出槽位。
#macro emit_slot(reg: value) {
    #const n = op_size(reg) / 8
    #if n == 8
        dq 0
    #elif n == 4
        dd 0
    #elif n == 2
        dw 0
    #elif n == 1
        db 0
    #endif
}
```

`reg_class(op)` — 寄存器类别（`1` GPR、`2` vector、`3` x87/MMX、`4` mask、`5` segment、`6` control/debug/test/tile、`0` 非寄存器）。把宏限制在某个寄存器族。

```text
; 场景：向量路径只在 src 是向量寄存器时展开。
#macro xmm_only(reg: value) {
    #if reg_class(reg) == 2
        pxor reg, reg
    #endif
}
```

`reg_id(op)` — 稳定数字 id（`code` 加上类别判别值，非寄存器为 `0`），用于不经字符串比较地比较两个寄存器；仅在 `is_reg` 门控之后才有意义。

```text
; 场景：dst 与 src 是同一寄存器时跳过复制，避免自覆盖。
#macro move_if_distinct(dst: value, src: value) {
    #if is_reg(dst) && is_reg(src) && reg_id(dst) == reg_id(src)
        ; 同一寄存器，无需移动
    #else
        mov dst, src
    #endif
}
```

`defined(name)` / `is_macro(name)` — 在 `#if` 中做功能探测，用于门控可选代码路径。

```text
; 场景：可选功能开关——只有定义了对应常量才展开调试代码。
#const ENABLE_DEBUG = 1
#if defined(ENABLE_DEBUG)
    int3
#endif
```

`__FILE__` / `__LINE__` — 调用点溯源。`__FILE__` 是字符串常量（只能用于 `==`/`!=` 比较），`__LINE__` 是最内层展开的调用点行号。

```text
; 场景：把宏调用点行号编码进数据，事后可定位来源。
#macro stamp() {
    db (__LINE__ & 0xFF)
}

; 场景：按源文件名启用特定行为。
#if __FILE__ == "boot.asm"
    ; 仅 boot.asm 启用
#endif
```

`__ARCH__` / `__ENDIAN__` / `__ABI__` — 用于条件代码生成的不可变目标/格式常量。`__ARCH__` 为 `"x86"`，`__ENDIAN__` 为 `"little"`，`__ABI__` 为取自输出格式的 `"win64"`、`"sysv"` 或 `"baremetal"`。

```text
; 场景：按 ABI 选择调用序列。
#if __ABI__ == "win64"
    ; Windows x64：rcx/rdx/r8/r9
#elif __ABI__ == "sysv"
    ; SysV：rdi/rsi/rdx/rcx/r8/r9
#endif
```

`__FORMAT__` — 当前输出格式的 `-f` 名，作为字符串常量（`"bin"`、`"elf64"`、`"win64"`、`"macho64"`、`"elf32"`、`"win32"`、`"macho32"` 或 `"omf"`），可用于 `#if` 与 `#assert` 的 `==`/`!=` 字符串比较。

```text
; 场景：按目标格式分派，bin 格式走裸机引导扇区路径，对象格式走标准段布局。
#if __FORMAT__ == "bin"
    ; 裸机平面输出
#else
    ; 对象文件输出
#endif
```

`has_isa("name")` — 当 ISA 键存在于 `tools/cpus.dat` 且在输出格式基线中时返回 `1`；文件中途的 `cpu` 指令不影响它。

```text
; 场景：目标格式基线含 AVX2 时才启用优化路径。
#if has_isa("avx2")
    vpaddd ymm0, ymm0, ymm0
#endif
```

`is_mnemonic(name)` — 当 `name` 是单个命名共享表中指令助记符的标识符时返回 `1`（大小写不敏感、不检查 CPU 能力、不产生诊断）；非标识符返回 `0`。

```text
; 场景：宏按 token 是否为助记符分派，寄存器名/数字都不是助记符。
#macro emit_tok(tok: tokens) {
    #if is_mnemonic(tok)
        tok                ; 直接当作指令发出
    #else
        db 0               ; 非助记符，占位
    #endif
}
```

`is_segment_register(name)` — 当 `name` 是单个命名段寄存器的标识符时返回 `1`；否则（含非标识符）返回 `0`。

```text
; 场景：读取段寄存器前校验操作数确为段寄存器，避免把通用寄存器当段寄存器。
#macro load_seg(seg: value) {
    #if is_segment_register(seg)
        mov ax, seg
    #else
        ; 不是段寄存器，回退
    #endif
}
```

**Tier B — 汇编期。** 在存在汇编器状态处求值（数据/指令操作数、`equ` 与 `#assert`）。

`__BITS__` — 当前 `bits` 值（16/32/64）。

```text
; 场景：断言 64 位模式，并把当前位宽写入数据。
#assert (__BITS__ == 64, "this file requires 64-bit mode")
db __BITS__              ; 汇编期求值为 64
```

`__SECTION__` — 当前节名，作为字符串（默认 `".text"`），只能用于 `#assert` 的 `==`/`!=` 比较。

```text
#assert (__SECTION__ == ".text", "cold code must live in .text")
```

`cpu_has("name")` — 当 ISA 键存在于 `tools/cpus.dat` 且被当前 `cpu` 指令允许时返回 `1`（未给 `cpu` 指令时不限制）；未知键报 `EX028`。

```text
; 场景：断言当前 cpu 指令允许 SSE2（区别于目标基线的 has_isa）。
#assert (cpu_has("sse2"), "sse2 required by the current cpu directive")
```

`__CPU__` — 当前 `cpu` 指令的名称，作为字符串（不受限时为 `"all"`），只能用于 `#assert` 的 `==`/`!=` 字符串比较。

```text
; 场景：断言当前 cpu 指令是特定型号，防止误用超出目标机型的指令。
#assert (__CPU__ == "8086", "this file targets the 8086 CPU")

; 场景：未给 cpu 指令时 __CPU__ 为 "all"（不受限）。
#assert (__CPU__ == "all", "expected unrestricted cpu")
```

`__SECTION_FLAGS__` — 当前节在规范 ELF64 `SHF_*` 词汇表下的标志位（`SHF_WRITE`=1、`SHF_ALLOC`=2、`SHF_EXECINSTR`=4）。可用于汇编表达式与 `#assert`。

```text
; 场景：断言当前节可执行（SHF_EXECINSTR 位），防止把代码放进不可执行节。
#assert ((__SECTION_FLAGS__ & 4) != 0, "code must be in an executable section")

; 场景：把当前节的标志位编码进数据，供下游链接脚本区分节属性。
section .data
db (__SECTION_FLAGS__ & 0xFF)
```

`__SECTION_TYPE__` — 当前节在前端词汇表下的类型：`0` PROGBITS、`1` NOBITS。可用于汇编表达式与 `#assert`。

```text
; 场景：断言当前节是可容纳数据的 PROGBITS，防止把数据写进 NOBITS 节。
section .data
#assert (__SECTION_TYPE__ == 0, ".data must be PROGBITS")

; 场景：断言 .bss 是 NOBITS（只保留空间、不占文件内容）。
section .bss
#assert (__SECTION_TYPE__ == 1, ".bss must be NOBITS")
```

`__SECTION_BITS__` — 当前节的逐节位宽（`16` 或 `32`），在节创建时固定，区别于代码位宽 `__BITS__`（后者可被后续 `bits` 指令改变）。可用于汇编表达式与 `#assert`。

```text
; 场景：断言当前节确以 16 位宽度建立，与后续代码宽度无关。
bits 16
section .text
#assert (__SECTION_BITS__ == 16, ".text was created under bits 16")
```

`__ORG__` — 当前 org 基址（最近由 `org` 指令设置的值，默认 `0`），对扁平输出（`bin`/`omf`）有意义。可用于汇编表达式与 `#assert`。

```text
; 场景：断言引导扇区基址，保证标签地址落在预期段。
bits 16
org 0x7C00
#assert (__ORG__ == 0x7C00, "boot sector must be org'd at 0x7C00")
```

**Tier C — 布局期。** 只在最终布局之后、`#assert` 内求值。

`sym_kind(name)` — 最终符号种类：`0` Undefined、`1` Label、`2` Equ、`3` Extern。

```text
; 场景：断言入口被真正定义成了标签，而非未定义或 extern。
#assert (sym_kind(_start) == 1, "_start must be a defined label")

; 场景：断言某符号是本地定义而非 extern。
#assert (sym_kind(foo) != 3, "foo must not be extern here")
```

`section_of(name)` — 最终节名，作为字符串（未定义/Equ/Extern 为 `""`），只能用于 `#assert` 的 `==`/`!=` 比较。

```text
; 场景：断言处理函数最终落在 .text 节。
#assert (section_of(handler) == ".text", "handler must be in .text")
```

`sym_type(name)` / `sym_bind(name)` / `sym_vis(name)` / `sym_global(name)` — 最终符号元数据：`sym_type` 返回 `0` NOTYPE、`1` OBJECT、`2` FUNC、`10` IFUNC；`sym_bind` 返回推导出的绑定 `0` LOCAL、`1` GLOBAL、`2` WEAK；`sym_vis` 返回 `0` DEFAULT、`1` INTERNAL、`2` HIDDEN、`3` PROTECTED；`sym_global` 在符号属于 global/导出组时返回 `1`。未定义名字与 `equ` 常量对这四个都返回 `0`。

```text
; 场景：断言入口确实导出且类型为 FUNC，防止链接时缺符号或类型错配。
global _start:function
_start:
    ret
#assert (sym_global(_start) == 1, "_start must be exported")
#assert (sym_type(_start) == 2, "_start must be a function")

; 场景：断言内部辅助符号没有泄漏为全局符号。
helper:
    ret
#assert (sym_bind(helper) == 0, "helper must stay local")
```

`__SECTION_ALIGN__` — 当前节的最终输出对齐（对象将携带的确切 `sh_addralign`）。

```text
; 场景：断言当前节的最终对齐不低于 16，供后续 128 位访问使用。
section .text
#assert (__SECTION_ALIGN__ >= 16, ".text must be at least 16-byte aligned")
```

`__SECTION_SIZE__` — 当前节的最终字节大小，与对象写出器输出的 `size` 一致（NOBITS 节的大小含其 `resb`/`align` 填充）。

```text
; 场景：断言引导加载器首段不超过 510 字节，为分区表留出空间。
section .text
; ...
#assert (__SECTION_SIZE__ <= 510, "boot code must fit in 510 bytes")
```

`sym_offset(name)` — 符号最终的节内偏移（未定义名字、`equ` 常量与 extern 符号为 `0`）。

```text
; 场景：断言入口标签落在节内前 64KB，供 16 位近跳转寻址。
section .text
entry:
    nop
#assert (sym_offset(entry) < 0x10000, "entry must be within the first 64K")
```

`sym_common_size(name)` / `sym_common_align(name)` — 符号的 OMF `common` COMDEF 大小与对齐（非 common 符号为 `0`）。

```text
; 场景：断言 16 位 OMF common 块的大小与对齐按声明落账。
bits 16
common buf 16:4
#assert (sym_common_size(buf) == 16, "buf must be 16 bytes")
#assert (sym_common_align(buf) == 4, "buf must be 4-byte aligned")
```

`sym_private_extern(name)` — 当符号携带 Mach-O private-extern 标志时返回 `1`，否则 `0`。

```text
; 场景：断言导出符号确实标记为 private_extern，避免泄漏到动态符号表。
global _helper:private_extern
_helper:
    ret
#assert (sym_private_extern(_helper) == 1, "_helper must stay private_extern")
```

`#assert` 语句本身是 Tier C 名字与布局不变量的零字节门（§3）。由于它在布局之后运行且不产生字节，它不能改变指令大小或引起震荡。

```text
; 场景：断言一段代码块不超过 127 字节，以便别处使用短跳转。
start:
    ; ...
#assert (end - start <= 127, "block exceeds short-jump range")
end:

; 场景：断言当前地址 16 字节对齐。
#assert (($ & 0xF) == 0, "must be 16-byte aligned")
```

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

- `ident` 只校验“是一个标识符”并保留调用点上下文，不做 gensym；宏内自造的名字由 `#local` 负责。
- `value` 与 `tokens` 的区别只在是否求值：需要表达式原文时用 `tokens`。
- 操作数类别（`register`、`mem`、`imm` 等）暂不加入，等指令语义层落地后再作为扩展。
- 形参默认值写作 `name[: class] = <tokens>`，保存为记号序列。带默认值的形参必须位于参数列表尾部且连续，其后只允许出现变参。省略实参时使用默认值，并按该形参的类别语义处理（`value` 在调用点求值，`tokens` 原样替换）。
- 宏调用识别：普通语句以标识符开头、紧跟 `(`，且配对的 `)` 位于该语句末尾，并且该标识符未被任何绑定遮蔽时，才作为宏调用展开；否则保持普通语句。
- 若最后一个固定形参是 `stmt` 且没有变参，该实参吞掉剩余全部记号，因此 `emit(mov rax, 1)` 是一个实参而不是两个。
- 变参写作 `name...`，必须是最后一个形参，且不能同时带类别标注或默认值。

### 4.5 `#local`

- `#local a, b` 是静态声明，不产生输出，在定义宏时处理。
- 只能出现在 `#macro` 体内；`#expr` 与 `#const` 不适用。
- 可出现在宏体任意语句位置（包括嵌套 `{}` 块内）。
- 作用域：从声明行开始，到**所在 `{}` 块**结束；宏体本身也是一个块。
- 先声明后使用：在声明行之前以标识符形式出现同名，定义时报错。
- 不得外泄：同一个宏体内，被声明的名字不得在该块之外（声明前或块结束后）以标识符出现，否则定义时报错 `local 'tmp' escapes its block`。
- 同名重复声明、与形参同名、声明名不是标识符，均报错。
- 新鲜名的粒度：每次宏展开 × 每个声明点各一个；同一展开内循环多轮执行时保持不变。
- 新鲜名的拼写为 `..@<展开序号>.<名字>`，其中展开序号从 1 开始按宏调用递增（与现有 `%local` 的拼写一致）。该拼写只用于输出，源程序不能直接引用。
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

- 同一块在 `#for` 中执行多轮时，新鲜名不变；因此循环体内定义同名标签会按普通重复定义报错。这是确定行为，不是遗漏。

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
- 同一作用域内重复定义 `#const`/`#var` 报错；内层块可以遮蔽外层同名绑定，块结束后恢复外层绑定。

### 4.7 `#import` 与静态命名空间

```text
#import "lib/os.ttm" as os
#const mask = os::MASK
os::emit_pair(1)
```

- `#import "<path>" [as <ident>]` 把另一个 `lang` 文件作为隔离的编译期模块加载。路径按与 `#include` 相同的顺序解析（绝对路径、导入文件所在目录、然后是 `-I` 目录）：空路径、缺失或不可读报 `EX056`；嵌套共用 `--max-include` 上限（`EX057`）；跟踪 note 读作 `imported from '<file>'`（`EX058`）。路径必须是双引号字符串（`PA024`）；其后只允许 `as <ident>`（`PA025`）。
- 省略 `as` 时，从文件名主干推导默认别名；主干不是 ASCII 标识符时报 `EX059`。
- 规范化身份把 `\` 归一为 `/`、折叠 `.` 与 `..` 段、Windows 上转小写；再次导入同一文件复用缓存模块而不重新执行（幂等），同一作用域内把同一别名重新绑定到同一模块是空操作。导入已处于活动导入栈中的文件报环（`EX060`）。
- 被导入文件在自己的顶层作用域运行，且必须是纯声明：只允许元语句（`#const`、`#var`、`#expr`、`#macro`、控制流、`#assert`、嵌套 `#import`）与 `extern`、`type` 原始声明；任何指令、数据/空间指令、标签或状态指令报 `EX061`。被导入文件内的 `#include` 受同一护栏约束。允许的声明性语句进入语句 IR 一次，并归属到被导入文件。
- 导出仅是被导入文件顶层作用域的 `#const`、`#expr` 与 `#macro`；`#var` 保持私有，嵌套导入不传递再导出。`alias::NAME` 读取导出的 `#const`（也可出现在普通语句中，替换为其十进制文本），`alias::macro(...)` 调用导出的宏，`alias::expr(...)` 在宏层表达式中求值导出的 `#expr`；未知别名、未知或未导出的成员、链式 `a::b::X` 与传递调用报 `EX063`。
- 别名绑定在当前词法作用域：同一作用域内与别名、`#const`、`#var`、`#expr` 或 `#macro` 冲突报 `EX062`；内层 `{}` 块可遮蔽外层别名。
- 词法闭包：被导入的 `#macro` 或 `#expr` 以定义文件的顶层作用域作为其调用帧的父作用域（`home_scope`）执行，因此其自由名解析到自身文件的常量、助手与嵌套导入；实参仍在调用者上下文中求值。

### 4.8 `#ident` 与 `#sym`（标识符合成）

```text
#ident(part1, part2, ...)      // 卫生标识符
#sym(part1, part2, ...)        // 显式公共标识符
```

- 两种形式只出现在普通汇编语句的记号流里（标签位置、操作数位置或助记符位置）。它们都不是编译期表达式值：不得出现在 `#const`、`#var`、`#if`、`#expr` 或 `#for` 头部。
- `#ident(...)` 只允许在 `#macro` 体内使用；在顶层使用报 `EX072`。`#sym(...)` 在宏体内与顶层都允许，包括顶层 `#for` 循环内。
- 部件以逗号分隔。每个部件先经当前作用域替换（`#const`、`#var`、`#for` 循环变量、宏形参），替换后必须恰好是一个记号：ASCII 标识符或非负整数字面量（归一为十进制数字）。第一个部件必须是标识符。空参数列表、首个部件非标识符、部件既非标识符也非非负整数、负整数、浮点数、字符串或多记号操作数都报 `EX073`。
- `#ident(...)` 的结果拼写为 `..@<展开序号>.<part1><part2>...`，与 `#local` 共用卫生命名空间：同一次宏展开内两个部件相同的调用产生相同的标签，不同展开总是产生不同的名字。`#sym(...)` 的结果是 `<part1><part2>...`，没有前缀——是一个普通的用户可见标识符，可用于 `global`、`extern` 或 ABI 导出的标号表。
- 合成的标识符超过 255 字节报 `EX076`。部件始终是标识符与非负整数；字符串部件不会被拼进标识符（ADR-0261 D2）。

```text
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
    #for (i in 0 .. n) {
        #ident(entry, i):
            mov eax, i
            ret
    }
}
```

### 4.9 `#struct`（记录布局）

```text
#struct [packed] [align(N)] Name { field: type, field: type, ... }
```

- `#struct` 在编译期描述一份记录布局，并把结果绑成普通的编译期常量。它本身不产出字节；
  汇编器收到的仍是普通标识符与数字。
- `packed` 与 `align(N)` 是可选的前置修饰词，顺序不限。只有当下一个记号是标识符时
  `packed` 才算修饰词，只有当下一个记号是 `(` 时 `align` 才算修饰词——因此结构体本身
  也可以叫 `packed` 或 `align`。修饰词重复是语法错误（`PA004`）。
- 字段写作 `name: type`。类型要么是内置宽度——`byte`（1）、`word`（2）、`dword`（4）、
  `qword`（8）、`tword`（10）、`oword`（16），按大小写不敏感匹配——要么是另一个
  `#struct` 的名字（大小写敏感）。结构体名可以与内置宽度名相同，但字段类型引用先按内置
  宽度解析，因此这样的结构体不能用作字段类型，也不会从它摊平路径。
  被嵌套的结构体必须**先于**使用它的结构体定义；前向引用报 `EX077`。数组
  （`field: dword[4]`）不在本版范围内。
- 布局规则与 C 及 MASM 的 `STRUCT` 一致：
  - 字段放在「不小于当前偏移、且是该字段对齐的倍数」的最小偏移处。
  - 内置宽度的对齐等于自身宽度；嵌套结构体的对齐是该结构体的对齐。
  - 结构体的对齐取各字段对齐的最大值。`packed` 去掉字段之间的全部填充，并把对齐变成 1。
  - `align(N)` 把结构体的对齐抬到 `N`；`N` 是编译期表达式，且必须是正的 2 的幂（否则报
    `EX080`）。自身自然对齐超过 `N` 的字段仍按自身对齐放置，因此结构体对齐是
    `max(N, 自然对齐)`。
  - 大小是当前偏移向上取整到结构体对齐的倍数。
- 布局在 `#struct` 语句执行时算一次，并摊平成当前作用域里的普通常量：
  - `Name.field`——字段的字节偏移。
  - `Name.__size__`——总字节数。
  - `Name.__align__`——结构体的对齐字节数。
  - 字段类型是嵌套结构体时还会绑出完整路径：`Name.field.Inner.g` 是 `g` 相对 `Name`
    起点的偏移。
- 允许空字段表：大小为 0、对齐为 1。
- 字段占用 `__size__` 或 `__align__` 时，与大小/对齐常量在绑定时冲突，报 `EX016`。
- `#struct` 可以出现在 `#macro` 体内。类型注册与 `sizeof` 对整个执行全局可见（第二次展开
  定义同名结构体报 `EX016`），而摊平常量绑定在当前作用域——宏帧——里，随帧消失，与
  `#const` 一致。
- `#import` 进来的模块里定义的结构体类型可以用作字段类型。`alias::Name.field` 不是受支持的
  写法：命名空间只能取到导出常量（`EX063`）。
- `sizeof(Name)` 是宏层内建，返回结构体 `Name` 的大小，等价于 `Name.__size__`。在操作数
  位置它按名字替换（见 §8.2）；结构体名未知报 `EX007`，实参不是标识符报 `EX024`。
- 点号限定名 `IDENT ('.' IDENT)+` 是单个名字，其作用域键按点号拼写（`Name.field`）。宏层
  表达式与操作数位置都接受它。词法器不变：`.` 本就是独立记号，浮点字面量只能跟在数字后面，
  因此 `IDENT '.' IDENT` 没有歧义。MASM 的 `base.field` 成员访问是另一套方言专有写法，
  不受影响。在操作数位置，整条链先按一个键查找；未命中时回落到普通的逐标识符替换，因此
  宏参数后跟 `.名字` 的展开与引入限定名之前完全一致（见 §8.2）。
- 错误：未知字段类型报 `EX077`，字段重名报 `EX078`，结构体包含自身报 `EX079`，对齐值
  非法报 `EX080`；重复的 `#struct Name` 报 `EX016`。

```text
#struct Point { x: dword, y: dword }
#struct packed Header { magic: byte, len: dword }

mov eax, Point.y        ; 4
mov ecx, sizeof(Point)  ; 8
db Header.len           ; 1（packed：无填充）
```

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
- `defined(name)` 与 `is_macro(name)` 取代 `#ifdef` / `#ifndef` / `#ifmacro` 一族。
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
- 序列不是一等值：不能存入 `#const`，只作为 `#for` 头部与参数的语法形式存在。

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
- 右端点可以是表达式；紧凑写法（`0..n`、`n..m`、`(a+1)..n`）、空格写法（`0 .. n`、`0.. n`）、括号写法（`0..(n)`）与不对称写法（`0 ..n`）均受支持（见 §2.4，TC-502）。

### 5.3 跳转

- `#break`：结束最内层循环；不在循环内是错误。
- `#continue`：进入最内层循环的下一轮；不在循环内是错误。
- `#return`：从当前宏返回，不带值；`#return expr` 是语法错误。可以从任意嵌套循环直接返回，立即结束整个宏并跳过宏体剩余语句；不在宏内是错误。

## 6. 名称解析与卫生

- 形参是卫生的：宏体内对形参的引用不会捕获调用点的同名符号。
- 宏展开帧的父作用域是全局作用域：宏体可以读取全局 `#const`/`#var`/ `#expr` 与宏，但看不到调用点所在块的局部绑定。
- `#for` 循环变量与 `#var` 绑定按展开帧隔离。
- `#local` 声明的名字按第 4.5 节生成新鲜名，用于宏体内作为文本输出的标签或符号。
- 未声明的标识符保持字面，可有意定义全局标签。
- 自由名的解析时机：
  - 编译期名字（其他宏、`#const`、`#expr`）在**执行时**按当前全局环境解析；后定义可见，重定义立即生效，支持互递归；
  - 汇编符号（如 `printf`、`.data`）交给符号表，在汇编期全局解析。

```text
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()          // 执行时 helper 已存在，展开成功
```

## 7. 递归与上限

- 宏默认允许递归，不需要额外修饰符。
- 展开深度超过上限时报错，错误信息必须包含调用链，例如 `gen_table -> gen_table -> ...`，便于定位。
- 上限：

| 项 | 默认值 | 配置键 |
| --- | --- | --- |
| 宏展开深度 | 256 | `max-depth` |
| `#include` 嵌套 | 64 | `max-include` |
| 单次循环迭代数 | 1,000,000 | `max-rep` |

- 单次循环迭代数同时约束 `#repeat (n)` 的 `n`、`#while` 的迭代次数与 `#for` 的序列元素个数。

## 8. 执行与输出

### 8.1 语句 IR

- 宏展开产出带源位置的**语句 IR**：每条普通语句保存为记号序列，标签与数据伪指令的语义见第 9 节。
- 汇编器直接消费 IR，不经过文本中间层。
- `--emit-asm` 是诊断转储：把 IR 渲染为规范化汇编文本，一条语句一行，记号之间用一个空格分隔，供人工检查；它不属于编译路径，也不承诺与输入字节相同。
- 诊断指向原始源位置，并附带展开链（`#macro` 调用链以 note 输出）。

### 8.2 作用域与名字替换

- 顶层语句在全局作用域执行；每个 `{}` 块、循环体与宏体各引入一个子作用域。
- 普通语句中的标识符若能在当前作用域链找到编译期绑定（`#const`、`#var`、形参、`#local`），替换为该绑定的文本；否则保持字面。
- 普通语句不解析表达式，也不展开 `#expr` 调用：`db a + 1` 只做名字替换（`#const a = 3` 得到 `db 3 + 1`，加法由汇编器算），`db twice(5)` 原样输出并触发汇编器的 `AS013`。`#expr` 的用武之地是宏层表达式（`#const`/`#if`/`#var` 的值），见 §4.2。
- `ident` 实参与 `#local` 新鲜名按标识符文本替换；`tokens` 实参按记号序列拼接；`value` 实参替换为其十进制文本，当该值是编译期字符串（`LVAL_STR`）时替换为其带引号的文本；`stmt` 实参作为整条语句替换。
- 普通语句中的 `#ident(...)` 与 `#sym(...)` 被替换成一个标识符记号（§4.8）；它们不是编译期表达式值。
- 点号限定名（`Name.field`）是一个名字，整体替换（§4.9）：作用域里有这个键就用它的值替换整条链。否则回落到普通的逐标识符替换，点号前的宏参数仍与引入限定名之前一样替换；只有当链上没有任何标识符被绑定时，汇编器才会收到点号原文（ADR-0274）。布局查询 `sizeof(Name)` 的替换方式相同，结果是结构体的大小。

### 8.3 表达式求值

- 整数为 64 位有符号（int64）；加减乘按无符号回绕。
- 除零、`INT64_MIN / -1`、移位位数不在 `0..63` 内均报错。
- `>>` 为算术右移；`&&` / `||` 短路求值，结果为 `0` 或 `1`。
- `$` 不是编译期值，出现在执行期表达式中报错。双引号字符串字面量在宏层**是**编译期值（`LVAL_STR`，§4.2.1）；单引号或反引号字符串报 `EX020`，字符串出现在仅数值上下文报 `EX074`。
- 字面量超出 64 位范围报 `invalid integer literal`。

### 8.4 上限与诊断

- 宏展开深度与单次循环迭代数分别受 `max-depth`、`max-rep` 约束，超限时报错并附带展开链。
- 宏定义时完成 `#local` 的声明检查；执行到宏内嵌套 `#macro` 时报错。
- **诊断是多错误的**：词法、语法、执行三层各自在层内继续、层间不级联（上一层有错就不进入下一层）；汇编层在第一趟与第二趟内都继续收错。一条失败语句只报一条错误，恢复过程本身不产生次生诊断。词法与语法的恢复动作建立在第 2.5 节的 DFA 之上，不改变 DFA 本身（它只描述「出错之前」的语言）。
- 错误条数上限由 `--max-errors <n>` 控制，内置默认 20；命令行 `0` 表示不限制。达到上限后仍计数但不再输出，并补一条 `too many errors (limit N), stopping`。上限只约束错误，警告与附注照常输出。
- **诊断带稳定错误码**（ADR-0056）：诊断渲染为`文件:行:列: error[AS014]: 消息`，码是必需契约，不存在无码形态。码表与逐码含义见 [`diagnostics.md`](./diagnostics.md)。码一旦发布即不再改含义、不再复用；废弃只标注不删号。
- 级别固定三级：`error` 计入退出码（有即 1）、`warning` 不影响退出码、`note` 是附注（如宏展开回溯链）且不参与计数。`too many errors` 那条终止说明带 `CL016`（由 `--max-errors` 触发）。
- `warning` 与 `note` 可按码或按前缀抑制：`--suppress <码或前缀>`、环境变量 `TATUM_SUPPRESS`、配置项 `suppress`，三来源取并集；`error` 不可抑制（ADR-0057）。抑制是原地丢弃——不输出、不计数。
- `warning` 可用 `-W/-w` 族提升为 `error`（ADR-0100 / TC-137）：规格沿用两位前缀或五位码，**抑制先于提升**，`note` 永不提升；提升后码与文案不变，但计入退出码并受 `--max-errors` 约束。详见 `design-frontends.md` §2。

## 9. 汇编语句与符号解析

执行器产出的语句 IR 由汇编器消费，按输出格式生成 flat binary（默认）或 ELF64 目标文件（`-f elf64`，见 `design-frontends.md` §2）。每条普通语句按以下规则分类：先剥离开头的标签前缀链，再按语句体首记号判定。

### 9.1 标签

- `name:` 定义普通标签，并把它记为局部标签的归属基。
- `.name:` 定义局部标签，完整名为 `<归属基>.name`；在定义任何普通标签之前使用 `.name:` 报错 `local label '.name' without preceding non-local label`。
- `..@N.name:`（`#local` 新鲜名）按完整名直接定义，不改变归属基。该拼写只由宏系统生成，源程序不能直接书写。
- 名字的形态是标识符 `[A-Za-z_][A-Za-z0-9_]*`。`.`、`$`、`@`、数字开头与非 ASCII 都不属于标识符字符，写出来会在更早的语句解析阶段失败（`.:` 与 `$cs:` 都报 `expected label, directive or instruction`）；点语法只有 `.name:` 这一种。`_cs`、`cs1`、`st0` 都是合法名字——保留词按**整名**匹配，不做前缀判定。
- **顶层标签名不得是「在操作数位置会被优先吃掉」的名字**：
  - 寄存器名（`ax`/`al`/`rax`/`es`/`cs`/`ss`/`ds`/`fs`/`gs`/`xmm0`/`st` 等）报 `label name 'ax' is a register`；
  - 尺寸前缀词（`byte`/`word`/`dword`/`qword`/`tword`）报 `label name 'byte' is a size specifier`。理由是这类名字**定义得出来却永远引用不到**：`ax: nop` 之后 `jmp ax` 编的是 `FF E0`（间接跳寄存器），`byte:` 之后 `jmp byte` 直接报「尺寸前缀需要内存操作数」。寄存器匹配不分大小写（`AX:` 同样报错），但符号本身区分大小写（`Foo` 与 `foo` 是两个符号）。助记符、伪指令、`far`/`near`/`short`/`strict`/`rel`、`rep` 族与 `lock` **不受限制**：它们只占语句位置，`mov: nop` + `jmp mov` 实测编出 `90 EB FD`，标签可达。
- 局部标签豁免上一条：`.ax:` / `.cs:` 里的 `.ax` / `.cs` 是另一个记号，不会被寄存器表吃掉，实测可正常定义与引用（ADR-0015）。
- 标签可以独占一条语句，也可以作为语句前缀（`start: db 1`）；一条语句允许连续的多个标签前缀，都定义在当前位置。
- 标签的值是地址：`org 基址 + 段在输出中的偏移 + 段内偏移`。
- 同一完整名重复定义报错 `duplicate symbol`。
- 引用：数据伪指令操作数表达式中的标识符按完整名查找；`.name` 形式的引用先归属到当前归属基再查找。未定义时报 `undefined symbol`。
- 汇编符号与编译期名字是两个命名空间：`#const`/`#var`/形参在执行期已完成文本替换，交给汇编器的标识符只有汇编符号；`defined()` 只查询编译期绑定，不查询汇编符号。

### 9.2 数据伪指令

```text
db 1, 2, 0xFF
dw start
dd -1
dq 0x1234
```

- `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz`：每个操作数宽度分别为 1/2/4/8/10/16/32/64 字节，按小端写出。
- `float`/`double`：每个操作数宽度分别为 4/8 字节，按 IEEE-754 位模式小端写出。操作数可以是浮点字面量（可带一元 `+`/`-`）、整数表达式（取其低 32/64 位作为位模式），或整数位模式字面量（如 `float 0x3f800000`）；浮点值超出目标宽度可表示范围时报错。浮点字面量在此处、`--syntax=tatum` 下的 `dd`/`dq`/`dt`/`do` 初值以及宽数据初值（见下条）中合法。
- **`tatum` 浮点初值**（ADR-0278 D1）：`--syntax=tatum` 下 `dd`/`dq` 接受裸浮点字面量，字节与 NASM 方言相同（`dd 1.5` → `00 00 C0 3F`）；`dd`/`dq`/`dt`/`do` 还接受**浮点常量表达式**——字面量、整数与 `+` `-` `*` `/` 加括号混用。表达式结果按 binary64 求值后再用整数位操作转换：`dq` 写 binary64 位模式，`dd` 按就近偶数把 binary64 舍入到 binary32，装不下时报 `AS298`；`dt`/`do` 把 binary64 精确加宽到 80 位 x87 与 128 位 binary128（binary64 的指数范围总在两者之内）。诊断：`AS296` 除以零、`AS297` 不支持的运算符或非数值操作数、`AS298` 结果非有限或装不下、`AS137` 符号引用。裸字面量仍走既有精确路径（`dt`/`do` 十进制转换、NASM `dd`/`dq`），`db`/`dw`/`dy`/`dz` 仍拒绝浮点，`nasm`/`masm`/`asm86` 方言不变。
- **宽数据初值**（ADR-0198、ADR-0199）：`dt`/`do`/`dy`/`dz` 与 NASM 3.02 一致，**不接受整数**操作数，报 `AS275`。`dt` 的浮点初值写 80 位 x87 扩展位模式（显式整数位），`do` 写 128 位四精度位模式（隐式整数位），十进制与十六进制字面量都按 round-half-even 精确舍入；超出最大有限值写 Inf，下溢写 0 或次正规，`-0.0` 保留符号位。`dy`/`dz` 没有 256/512 位浮点格式，浮点操作数报 `AS276`。字符串操作数按元素宽度零填充（`dt 'abc'` → 10 字节，`do 'abc'` → 16 字节）。
- 操作数是逗号分隔的表达式，至少一个；在汇编期按第 8.3 节规则求值为 int64。表达式原子允许数字、标识符（符号引用）、`$` 与多字节字符常量；引号记号（三种引号）作为**字符串**逐字节输出（不追加 NUL），可出现在 `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` 中（见下一条）；出现在指令操作数中报错；调用形式报错。
- **空声明**（TC-228 / ADR-0168）：`db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` 单独一行（无操作数）与 NASM 3.02 一致——成功、产 0 字节、不产生输出语句；NASM 的 `db-empty` warning 不引入本仓。`dt`/`do`/`dy`/`dz` 的带操作数写法按上一条处理（字符串可用；整数拒绝；`dt`/`do` 浮点写 80/128 位，`dy`/`dz` 浮点拒绝），不再落 `AS121`。
- **独立 `o16`/`o32` 行**（TC-228 / ADR-0168）：与 NASM 3.02 一致，前缀可以独占一条语句；本仓按 `want_size_prefix` 的同源判据逐行处理——请求 16 位而当前不是 `bits 16`、或请求 32 位而当前是 `bits 16` 时发一个 `0x66`，否则产 0 字节。**不持久**：下一句的 operand size 不受影响（`o16\nmov eax, 1` 编 `66 b8 01 00 00 00`）；同一行的多前缀（`o16 o32`）与「前缀修饰指令」（`o16 nop`）仍按既有路径报 `AS121`/`PA006`，另批评估；`o64`/`a16`/`a32` 不在本批。
- 字符串操作数按解码后的字节原样写出，可与其他表达式混用；空字符串不产生字节。宽度大于 1 时按元素宽度**零填充**到整数倍（`dw 'abc'` → `61 62 63 00`、`dd "ab"` → `61 62 00 00`、`dt 'abc'` → 10 字节），与 NASM 一致（ADR-0031 D7、ADR-0198 D3）。
- `$`：当前位置，值为 `org 基址 + 段输出偏移 + 段内偏移`；同一语句内按操作数写出的先后顺序逐个求值。
- `$$`：当前节的起始地址，值为 `org 基址 + 该节的段输出偏移`（对象格式为节内偏移 0）。`$ - $$` 因此恒为节内偏移，与 NASM 同义（ADR-0073 D2）。
- `times count statement`：把**一条**语句重复 count 次（ADR-0073 D1）。body 可以是数据伪指令（`times 4 db 0`）或指令（`times 3 nop`）；不得带标签，不得是 `org`/`section`/`align`/`bits`/`cpu`/`global`/ `extern`/`type`，也不得嵌套 `times`。count 是 **critical expression**：在布局期（第一趟）求值，只能依赖字面量、`$`、`$$` 与本语句**之前**已定址的标签——前向引用与未定义报 `AS242` 并点名符号，负数报 `AS243`，上限与 `%rep` 共用 `--max-rep`，`times 0 db 0` 合法（0 字节）。典型用法是引导扇区的定长填充：`times 510 - ($ - $$) db 0` 之后写 `dw 0xAA55`，产物恰好 512 字节，且代码增删时填充量自动跟着变。
- `resb`/`resw`/`resd`/`resq`/`rest`/`reso`/`resy`/`resz count`：预留 count 个 1/2/4/8/10/16/32/64 字节元素，flat binary 中写零。count 必须是第一趟可确定的常量表达式，不得引用符号或 `$`，不得为负。要按内容重复写出用 `times`（见上条），要重复任意语句块用 `#repeat`。
- `align n[, fill]`：把当前段的段内偏移对齐到 n 字节，n 必须是正的 2 的幂。填充字节默认为 0，第二操作数可指定（按 `db` 的值域）。对齐只影响当前段，不改变其他段。
- 值域：N 位宽度接受 `[-(2^(N-1)), 2^N - 1]` 内的值，写出其低 N 位；超出时报 `value out of range`。
- 伪指令名大小写不敏感；标签与符号名大小写敏感。

### 9.3 org、section 与 cpu

- `org expr`：设置起始地址（默认为 0）。它必须是程序的第一条汇编语句（其前不允许标签、数据、`section` 或其他产生输出的语句），至多出现一次；表达式只含常量（不含符号与 `$`）。`cpu` 不产生输出，可以出现在 `org` 之前。**空 `org`**（TC-228 / ADR-0168）例外：NASM 3.02 把它当「多行宏没取 0 参数」的 warning、等价空语句；本仓同样接受、产 0 字节，不设 origin、不置「已用 org」、不受首条语句约束，也不检查输出格式。
- 对象格式（`-f elf64` / `-f win64`）下 `org` 报错 `org requires flat binary output`（可重定位文件的节地址由链接器决定，节内地址从 0 起）；对象格式下符号值为节内偏移（flat binary 下仍为 `org 基址 + 段输出偏移 + 段内偏移`）。
- `section name` / `section .name`：切换当前段，不存在则创建。默认段为 `.text`。段切换本身不产生字节。
- `cpu name`：设置从该语句起后续指令允许使用的 CPU 能力，不产生字节。默认（未出现 `cpu`）不做任何限制；后续 `cpu` 覆盖此前设置，只影响其后的语句。名称大小写不敏感，比较时忽略 `-`、`_` 与 `.`（因此 `sse4.1` 与 `sse41` 等价）。
  - 名称解析：先按型号名或别名查找 `[cpu]` 表，再按 `[isa]` 键查找。指令集级别名称（如 `sse4.1`、`avx2`、`x86-64`）没有模式上限，可跨模式使用；型号名则受 `max_bits` 约束（见下）。
  - 指令集级别（`[isa]`，按 `parent` 链累积，较高级别包含较低级别）：`cx8`、`cx16`、`sse`、`sse2`、`sse3`、`ssse3`、`sse4.1`、`sse4.2`、`rdtscp`、`popcnt`、`movbe`、`abm`、`avx`、`xsave`、`rdrand`、`bmi1`、`avx2`、`rdseed`、`pku`、`avx512f`；正交扩展（不挂在这条链条上，需型号显式启用）：`amd3dnow`（3DNow!）、`sse4a`、`fma`、`fma4`（AMD FMA4）、`f16c`、`bmi2`、`adx`、`aes`、`pclmul`（PCLMULQDQ）、`sha`（SHA）、`fsgsbase`（FSGSBASE）、`vmx`（VMX）、`cet`（CET）、`fxsr`（FXSAVE/ FXRSTOR，Intel 的 CPUID.01H:EDX.FXSR 与 SSE 位不同，K6/Athlon 一代必须能区分）、`avx512cd`、`avx512bw`、`avx512dq`、`avx512vl`、`avx512er`、`avx512pf`、`avx512ifma`（IFMA）、`avx512vbmi`（VBMI）、`avx512vp2intersect`（VP2INTERSECT）、`avx512vbmi2`（VBMI2，`CPUID.(EAX=7,ECX=0):ECX[6]`）、`avx512bitalg`（BITALG，`CPUID.(EAX=7,ECX=0):ECX[12]`）、`avx512vpopcntdq`（VPOPCNTDQ，`CPUID.(EAX=7,ECX=0):ECX[14]`）、`avx512vnni`（VNNI，`CPUID.(EAX=7,ECX=0):ECX[11]`）、`gfni`（GFNI，Galois 域仿射变换与乘法，`CPUID.(EAX=7,ECX=0):ECX[8]`）、`vpclmulqdq`（VPCLMULQDQ，`CPUID.(EAX=7,ECX=0):EBX[10]`，Ice Lake 起；512 位 EVEX 形式另需 `avx512f`）、`prefetchw`（PREFETCHW，`CPUID.80000001H:ECX[8]`）、`prefetchwt1`（PREFETCHWT1，`CPUID.(EAX=7,ECX=0):ECX[0]`，目前只有 `knl` 具备）、`rdpid`（RDPID，`CPUID.(EAX=7,ECX=0):ECX[22]`）、`cldemote`（CLDEMOTE，`CPUID.(EAX=7,ECX=0):ECX[25]`）、`movdir`（MOVDIRI/MOVDIR64B，`CPUID.(EAX=7,ECX=0):ECX[27]` 与 `ECX[28]`）、`ptwrite`（PTWRITE，`CPUID.(EAX=14H,ECX=0):EBX[4]`）、`uintr`（UINTR/SENDUIPI，`CPUID.(EAX=7,ECX=0):EDX[5]`）、`waitpkg`（WAITPKG/UMONITOR/UMWAIT/TPAUSE，`CPUID.(EAX=7,ECX=0):ECX[5]`）、`enqcmd`（ENQCMD/ENQCMDS，`CPUID.(EAX=7,ECX=0):ECX[29]`）、`avx512fp16`（AVX-512 FP16，`CPUID.(EAX=7,ECX=0):EDX[23]`）、`avx512bf16`（AVX-512 BF16，`CPUID.(EAX=7,ECX=1):EAX[5]`）、`avx10-1`（AVX10.1，`CPUID.(EAX=24H,ECX=0):EBX[7:0] ≥ 1`）、`avx10-2`（AVX10.2，版本 ≥ 2；父级包含 `avx10-1`）、`avxneconvert`（AVX-NE-CONVERT，`CPUID.(EAX=7,ECX=1):EDX[5]`，父级 `avx`）、`avx10vnniint8`（AVX10.2 VNNI-INT8，`CPUID.(EAX=7,ECX=1):EDX[4]`，父级 `avx10-2`）、`avx10vnniint16`（AVX10.2 VNNI-INT16，`CPUID.(EAX=7,ECX=1):EDX[10]`，父级 `avx10-2`）、`lkgs`（LKGS，`CPUID.(EAX=7,ECX=0):ECX[18]`）、`prefetchi`（PREFETCHI，NASM 手册 PREFETCHIT0/1 特性标记）、`movrs`（MOVRS，NASM 手册 MOVRS/PREFETCHRST2 特性标记）、`avxvnni`（AVX-VNNI VEX 形式，`CPUID.(EAX=7,ECX=1):EAX[4]`，父级 `avx`）、`avxvnniint8`（AVX-VNNI-INT8 VEX 形式，`CPUID.(EAX=7,ECX=1):EDX[4]`，父级 `avx`）、`avxvnniint16`（AVX-VNNI-INT16 VEX 形式，`CPUID.(EAX=7,ECX=1):EDX[10]`，父级 `avx`）、`tbm`（TBM，`CPUID 8000_0001H:ECX[21]`）、`lwp`（LWP，`CPUID 8000_0001H:ECX[15]`）、`xop`（XOP，`CPUID 8000_0001H:ECX[11]`）、`kl`（Key Locker，`CPUID.07H:ECX[23]`）、`aeskle`（AESKLE，`CPUID.19H:EBX[0]`，父级 `kl`）、`widekl`（WIDE_KL，`CPUID.19H:EBX[2]`，父级 `aeskle`）、`amx-tile`（AMX-TILE，tile 配置与 tilezero/tileloadd 等，父级 `-`）、`amx-int8`（AMX-INT8，父级 `amx-tile`）、`amx-bf16`（AMX-BF16，父级 `amx-tile`）、`amx-fp16`（AMX-FP16，父级 `amx-tile`）、`amx-fp8`（AMX-FP8，父级 `amx-tile`）、`amx-transpose`（AMX-TRANSPOSE，父级 `amx-tile`）、`amx-movrs`（AMX-MOVRS，父级 `amx-tile`）、`amx-complex`（AMX-COMPLEX，父级 `amx-tile`）、`amx-tf32`（AMX-TF32，父级 `amx-tile`）、`amx-avx512`（AMX-AVX512，父级 `amx-tile` 与 `avx512f`）、`sha512`（SHA-512 扩展，`CPUID.(EAX=7,ECX=1):EAX[0]`，父级 `avx`）、`sm3`（SM3，`CPUID.(EAX=7,ECX=1):EAX[1]`，父级 `avx`）、`sm4`（SM4，`CPUID.(EAX=7,ECX=1):EAX[2]`，父级 `avx`）、`rao-int`（RAO-INT，`CPUID.(EAX=7,ECX=1):EAX[3]`，父级 `i686`）、`avx512bmm`（AVX-512BMM，手册 F.1.115 的 vbitrev 指令，`CPUID.(EAX=7,ECX=1):EAX[6]`，双父级 `avx512f,avx512vl`）、`apx`（APX 栈操作族：EVEX map4 的 push2/pop2 与 REX2 的 pushp/popp，含 EGPR r16–r31，父级 `x86-64`）。另有底层键 `x87`、`mmx`、`i8086`、`i80186`、`i286`、`i386`、`i486`、`i586`、`i686`，可单独使用。`avx5124fmaps`（AVX512-4FMAPS，`CPUID.(EAX=7,ECX=0):EDX[2]`）与 `avx5124vnniw`（AVX512-4VNNIW，`CPUID.(EAX=7,ECX=0):EDX[3]`）是独立位，父级 `avx512f`。系统/虚拟化侧另有 `invpcid`、`serialize`、`wbnoinvd`、`svm`、`sgx`、`sev`（父级 `svm`）、`clzero`、`monitorx`、`rdpru` 九个键，均按对应 CPUID 位独立门控，`svm` 与 `vmx` 不可互相代替。`i80186` 表示 186 新增的整数指令（无操作数指令、压入 8 位立即数、立即数移位与三操作数乘法等），`i286` 与更高的键通过 `parent` 链**包含**它——`cpu 286` 能编这些指令，`cpu 8086` 不能；具体清单与诊断见 9.6。
  - `vaes`（VAES）与 `avx10-1` 是仅有的两个**有两个父级**的键：VAES 硬件上蕴含 AVX 与 AES-NI，故 `cpu vaes` 同时点亮三位；`avx10-1` 在 128/256 位提供 AVX-512 指令集，父级取 `avx512f,avx512vl`，`avx10-2` 再以 `avx10-1` 为父。键 id 用 `-`，`cpu` 行写 `avx10.1`/`avx10.2` 与 `avx10-1`/`avx10-2` 等价（比较忽略 `.`/`-`/`_`）。AVX10 的 512 位支持在硬件上是可选项，本实现按「有键即可用 512 位」近似处理。
  - x86-64 基线：`x86-64`、`x64`、`generic64`、`baseline`（包含 SSE2）。
  - CPU 型号：`[cpu]` 表共 62 条条目，含 59 个实际型号与上列 3 个 x86-64 基线名；部分型号带别名（如 `386`、`p4`、`athlon64`）。
    - 16 位：`8086`、`8088`、`80186`、`80188`、`80286`。
    - 32 位：`386dx`、`386sx`、`486dx`、`486sx`、`486dx2`、`486dx4`、`pentium`、`pentium-pro`、`pentium-mmx`、`pentium2`、`pentium3`、`pentium4`、`pentium-m`、`am386`、`am486`、`am5x86`、`k5`、`k6`、`k6-2`、`k6-3`、`athlon`、`athlon-xp`。
    - 64 位：`prescott`、`core`、`core2`、`penryn`、`nehalem`、`westmere`、`sandybridge`、`ivybridge`、`haswell`、`broadwell`、`skylake`、`kabylake`、`coffeelake`、`icelake`、`cometlake`、`tigerlake`、`alderlake`、`raptorlake`、`skylake-avx512`、`cascadelake`、`sapphirerapids`、`knl`（Xeon Phi x200，别名 `xeon-phi-x200`）、`k8`、`k10`、`bulldozer`、`piledriver`、`steamroller`、`excavator`、`zen`、`zen2`、`zen3`、`zen4`。
    - 其中 `386dx`、`386sx`、`486dx`、`486sx`、`486dx2`、`486dx4` 的规范名以数字开头且含字母，词法分析会把它当作数字字面量而报 `invalid numeric literal`，`cpu` 指令须改用字母别名：`i386dx`、`i386sx`、`i486dx`、`i486sx`、`i486dx2`、`i486dx4`。
  - 模式限制：型号可执行的位宽必须覆盖当前 `bits`（见下一条）：`bits 64` 下 `max_bits` 小于 64 的型号（上述 16/32 位型号）报错 `cpu '...' cannot execute 64-bit code`；`bits 16` 下 `max_bits` 为 16 的型号（`8086`/`8088`/`80186`/`80188`/`80286`）可用。
  - `data_bus` 与 `addr_bus` 仅作参考信息，不参与能力门控（例如 386SX 与 386DX 的指令编码相同）。
  - `cpu all`：取消限制。
  - 指令所需扩展不在当前能力集合内时报错，例如 `instruction 'roundss' requires SSE4.1, which is not enabled by cpu 'x86-64'`。数据行可把一个形式登记为需要**多位**扩展（`feat` 列写 `a+b`，见 `tools/insns.dat` 的 `vaes+avx512f`），
    此时诊断按位序列出全部缺口：`instruction 'vaesenc' requires AVX-512F and VAES, which is notenabled by cpu 'vaes'`。形状全中而只是能力不足时优先报能力缺口，不会退化成「操作数必须是 xmm/ymm」。
  - AVX-512VL：EVEX 形式的有效向量长度小于 512 位（xmm/ymm）时，硬件要求 `avx512vl`；因此即使数据行只登记了 `avx512f`/`avx512bw`/ `avx512dq`，此类形式仍额外要求 `avx512vl`，否则报
    `instruction 'vaddps' requires AVX-512VL, which is not enabled by cpu 'avx512f'`。两个例外：512 位（zmm）形式不需要 `avx512vl`；LL 被忽略的标量形式（数据行 `.LIG.`，如 `vaddss xmm1{rz-sae}, xmm2, xmm3`）
    只属 `avx512f`。无装饰符且存在 VEX 等价形式的输入（如 `vaddps xmm1,xmm2, xmm3`）命中 VEX 形式，不受本规则影响。`avx512vl` 自身包含 `avx512f`，但不含 `avx512bw`/`avx512dq`；同时需要 BW/DQ 与 VL 时用型号名（如 `skylake-avx512`）。
  - 数据来源：`tools/cpus.dat` 的 `[isa]`（键、显示名、父键、类别、最低位宽）与 `[cpu]`（型号、别名、厂商、年份、最大位宽、数据总线、地址总线、指令集键列表）两张表；`tools/gen_cpu_tables.py` 生成 `src/lang_cpu_tables.h`。能力掩码为 128 位（两个 64 位字），`[isa]` 键上限 128 个。已迁移至模式数据库的指令（见 `tools/insns.dat`）的扩展要求随指令数据登记。新增型号或调整扩展只需修改数据文件并重新生成。
- flat binary 输出：各段按首次出现的顺序拼接，段内按语句顺序，段间无对齐填充。
- 节属性（`-f elf64` 专用）：`section name(exec, write, alloc,progbits|nobits, align=N)`，括号内为逗号分隔的属性表——类型 `progbits`（默认，
  有文件内容）| `nobits`（无文件内容，仅占大小），互斥，同现报错；旗标 `exec`、`write`、`alloc`（布尔，独立覆盖默认值）；`align=N`（N 为正的 2 的幂，默认取该节的自然对齐，见下一条）。
- 公认默认：精确拼写 `.text`→exec+alloc（自然对齐 16）、`.data`→write+alloc、`.bss`→nobits+write+alloc（自然对齐 8）、`.rodata`→alloc（自然对齐 8）；其余节名统一默认 alloc/progbits/noexec/nowrite/align=1。**自然对齐还会被内容抬高**：`db`/`dw`/`dd`/`dq` 与 `float`/`double` 分别把当前节抬到 1/2/4/8（ADR-0031 D6），因此 `.data` 里写过 `dq` 之后对齐至少是 8。显式属性独立覆盖。从不写 `section` 时的隐式默认节即 `.text`，沿用其公认默认。
- 属性只在节首次出现时声明；重开已有节时再写属性报错 `section '<name>' attributes already declared`（防静默覆盖）；重开时不写属性 = 纯切换。
- **COFF COMDAT 声明**（ADR-0278 D2；仅 `--syntax=tatum` 配合 `-f win64`/`-f win32`）：属性表还接受 `comdat=<选择>`、`leader=<符号>`、`assoc=<节>`。选择名为 `nodup`(1)、`any`(2)、`same_size`(3)、`exact`(4)、`assoc`(5)、`largest`(6)，大小写不敏感。选择 1–4 与 6 要求 `leader=` 指向本节内已定义且声明为 `global` 的标签；写手在节旗标上 OR 入 `IMAGE_SCN_LNK_COMDAT`，并填写节符号 aux 的 `Number`(0) 与 `Selection`(1–6)，leader 仍是普通外部符号。`comdat=assoc` 要求 `assoc=` 指向已声明且非 `assoc` 的 COMDAT 节并拒绝 `leader=`，只把 1 起始的关联节号写进 `Number`（链接器据此同步存活状态）。任何违规——未知选择值、leader 缺失/未定义/非 global、关联缺失/自指/未知/非 COMDAT、或其他选择配 `assoc=`——都在 `section` 行报 `AS300`；在 `tatum` 方言或 COFF 输出之外使用这三个属性报 `AS299`；重复属性报 `AS148`。未声明这些属性的节，COFF 字节保持完全不变；`src/link/` 不改动（既有 COFF COMDAT 读取器负责应用选择 1–6）。
- `resb` 系列在 `nobits` 节中不写文件字节、仅增大节大小；`progbits` 节中写零（与 flat binary 现状一致）；`align` 的填充字节在 `nobits` 节中同样不写文件字节。节内 `align n` 的 elf64 下 `sh_addralign` 取 max(属性 `align=N`, 节内 `align` 指令值, 内容的自然对齐)，文件内仍填 fill 字节。
- flat binary 下写节属性报错 `section attributes require elf64 output`。
- `bits 16|32|64`：设置从该语句起后续指令的代码位宽，不产生字节，默认 `bits 64`。同一文件可多次切换，每条语句按当时的位宽编码：
  - `bits 64`（默认）：默认操作数 32 位，16 位操作数补 `0x66`；内存操作数用 64 位基址/变址（`[rax+rbx*2+8]`，可带比例与 SIB）；近分支/调用为 rel32；可用 REX 与全部 VEX/EVEX 编码。
  - `bits 16`：默认操作数 16 位，16 位操作数**不**补 `0x66`；内存操作数按 16 位组合寄存器编码（`[bx+si]`、`[bp+di+4]`、`[0x1234]` 绝对 disp16），没有 SIB、没有比例变址；近分支/调用为 rel16。32/64 位寄存器与 64 位专属编码（`cdqe`/`cqo`/`swapgs`、`movsq`）报错，`[rel ...]` 不可用。
  - `bits 32`（ADR-0024）：默认操作数 32 位、默认地址 32 位、无 REX（`mov eax, ebx` = `89 D8`）；16 位操作数补 `0x66`、16 位地址补 `0x67`（`mov ax, [bx]` = `67 66 8B 07`）；近分支/调用为 rel32；段超越与段前缀词可用；64 位操作数、REX 寄存器（`r8d`…、`xmm8`…、`spl`/`bpl`/`sil`/`dil`）与 `[rel ...]` 报错，文案带 `in 32-bit mode` 或 `in 16-bit mode`。寄存器可用性对所有形式、所有操作数位置一致——写在 ModRM 的 rm 字段或 reg 字段都拒绝（ADR-0041）。
  - 位宽与输出格式强制绑定（ADR-0048 D2 / ADR-0223 / ADR-0224）：`bits 16` 支持 flat binary 与 `-f omf`（`-f elf64` 下报 `bits 16 requires flat binary output`，其他对象格式报 `format '...' requires bits 64|32`）；`bits 32` 支持 flat binary、`-f elf32|win32|macho32` 与 `-f omf`（对 `-f elf64` 报 `bits 32 requires flat binary output`，对 `-f win64|macho64` 报 `format 'win64' requires bits 64` 一类）；`bits 64` 只支持 flat binary 与 `-f elf64|win64|macho64`（对三个 32 位格式报 `format 'elf32' requires bits 32` 一类，对 `-f omf` 报 `format 'omf' requires bits 16 or bits 32`）。三个 32 位格式的**缺省位宽就是 32**，`-f omf` 的缺省位宽就是 16，都不必显式写 `bits 32`/`bits 16`；同一 `-f omf` 模块允许 16/32 位节并存，OMF 用 SEGDEF 的 P 位逐节表达，同一节内多次 `bits` 以最后一次为准。

### 9.3.1 `reflect start, end`

- `reflect start, end`（仅默认 tatum 方言，ADR-0251）是裸指令：它向只读可分配节 `.tatum.symtab` 追加一条固定的 24 字节记录，并把标签名追加到配套的、以 NUL 结尾、按对象去重的 `.tatum.strtab` 节。它从不切换或写入当前节。
- 操作数是按 §9.1 标签引用规则的标签名（`.name` 局部名解析到当前归属基）；恰好需要两个操作数。两个标签都必须在本对象中定义且位于同一节；`end` 是范围最后一个字节之后一格，允许 `start == end`（空范围）。记录名是 `start` 标签的名字。诊断：`AS289`（不是两个标签操作数）、`AS290`（标签未在本对象中定义）、`AS291`（操作数是 `extern`）、`AS292`（标签位于不同节）、`AS293`（`end` 在 `start` 之前）、`AS294`（不支持的输出格式，文案点出格式名）。
- 记录布局（小端）：偏移 0 `u64` `start` VMA，偏移 8 `u64` `end` VMA，偏移 16 `u32` 名字在 `.tatum.strtab` 中的偏移，偏移 20 `u32` flags（0；保留）。`.tatum.symtab` 对齐 8、`.tatum.strtab` 对齐 1；两者都是 `PROGBITS`，带 alloc 与只读属性。
- 趟：第一趟为每条记录保留 24 字节并驻留名字，使节大小稳定；第二趟校验标签并填写记录。在 `-f bin` 中地址是最终值（`org 基址 + 段输出偏移 + 标签偏移`）；在对象输出中两个地址字段是标准符号重定位（ELF64 `R_X86_64_64`、COFF AMD64 `ADDR64`），addend 为零。
- 格式范围：仅 `-f bin`、`-f elf64` 与 `-f win64`；`macho64`、`elf32`、`win32`、`macho32` 与 `omf` 在指令分派时报 `AS294`。动态 ELF（`tatum-link -l`）在链接时以 `LK009` 拒绝元数据节。`times` 不能重复 `reflect`（`AS242`）。默认 tatum 方言之外的名字保持共享方言行为（`reflect` 报 `AS121`）。
- 链接：`tatum-link` 按输入顺序合并 `.tatum.symtab` 与 `.tatum.strtab`，把每个源对象的字符串表基址在合并后的字符串表中的值加到该对象记录的 `name_off` 值上，且不在对象间去重字符串。畸形元数据（记录块不是 24 字节的倍数、缺配套字符串表、`name_off` 超出本对象字符串表）报 `LK008`。四个边界符号 `__tatum_symtab_start`、`__tatum_symtab_end`、`__tatum_strtab_start`、`__tatum_strtab_end` 按 ADR-0245 规则合成（仅在被引用且未定义时；缺失节产生地址 0 处的零长度范围；用户定义优先）。ELF64、PE32+ 与 flat binary 中的输出节顺序为 `.text → .rodata/.rdata → .tatum.symtab → .tatum.strtab → .data → .bss`；PE 节头把两个名字都截为 `.tatum.s`。没有 `reflect` 指令时两个节都不产出，所有输出保持字节一致。

### 9.4 符号解析

- 两趟：第一趟计算每条语句的大小并收集符号定义；第二趟求值表达式并写出字节。允许前向引用。
- 数据伪指令的大小只依赖操作数个数与宽度，与表达式的值无关。指令的大小由助记符与操作数形态（寄存器宽度、显式宽度前缀、直接/间接分支）决定；直接分支在自动松弛模式下需要迭代布局，使每条分支在 rel8 与 rel32 之间稳定后再固定符号值（见 9.5）。
- 符号值在第一趟布局稳定后确定，第二趟不再改变任何语句的大小。
- `global name[, ...]` / `extern name[, ...]`：逗号分隔标识符列表；`.name` 形式按 9.1 的引用规则先归属到当前归属基。
  - `global x` 允许写在 `x:` 定义之前（前置声明）；第一趟末校验 `x` 在文件中有定义。
  - `extern` 是文件作用域声明：对符号的引用可以出现在 `extern` 声明之前；声明与引用的顺序无关——绑定与重定位与顺序无关（符号表内的先后顺序仍按声明顺序，extern 依次排在 GLOBAL 组内）。
  - 校验规则（第一趟末统一执行）：(1) `global x` 且 `x` 未定义 → 报 `global symbol 'x' is not defined`；(2) `extern x` 且 `x` 在文件中有定义 → 报错（extern 与定义冲突）；(3) 同一符号同时 `global` 与 `extern` → 报错；(4) 重复 `extern x` / 重复 `global x` → 幂等，允许；(5) 无隐式 extern：未定义且未声明 extern 的符号引用维持 `undefined symbol` 报错。
  - 声明的 extern 即进符号表（SHN_UNDEF），即使从未被引用。
  - 对象格式下 `global` 的符号 binding=GLOBAL，其余标签 LOCAL（COFF 侧对应 `StorageClass`：全局与 extern 为 `EXTERNAL`，本地为 `STATIC`）。flat binary 下默认方言的 `global`/`extern` 报错（`'global' requires an object format …` 风格，与 org 报错一致）；`--syntax=nasm` 下接受无类型声明（ADR-0086），带类型报 `AS253`。
  - 符号类型默认 `STT_NOTYPE`（COFF `Type = 0`）；要标函数/对象用 `type` 指令，见下一条。
- `type name kind`：给符号标类型（ADR-0046），`kind` 取 `function` 或 `object`（大小写不敏感）。一条语句只声明一个符号。
  - 名字操作数按 9.1 的引用规则处理，故 `.name` 形式可用（`type .loop function` 归属到当前归属基）。
  - 可作用于**任意**符号：有定义的非全局标签、`global` 符号、`extern` 符号都可以；可写在定义之前（第一趟末统一校验）。
  - 落点：`function` → ELF `STT_FUNC`、COFF `Type = 0x0020`；`object` → ELF `STT_OBJECT`、COFF `Type = 0`（COFF 的 `IMAGE_SYM_TYPE_*` 是调试符号的基本类型码，
    链接器不读，MSVC 对数据符号同样写 0）。**与 NASM 的刻意差异**：NASM 的 win64 后端拒收 `object`/`data`，本汇编器接受，以便同一份源在 `-felf64` 与 `-f win64` 下都能汇编。
  - 校验：符号既无定义也无 `extern` 声明 → 报 `type symbol 'x' is not defined`；类型词不在词表 → 报 `unknown symbol type '…'; expected 'function' or 'object'`；同一符号重复声明相同类型幂等、不同类型报 `symbol 'x' already has type '…'`。flat binary 下报 `'type' requires an object format (elf64, win64 or macho64)`。
  - 不改变符号大小：`st_size` 仍为 0（ADR-0046 D6）。
  - macho64 下**接受但不产生字节**：`nlist_64` 既没有 size 字段也没有函数/对象类型位（ADR-0047 D7）。
- 表达式级规则（对象格式）：纯常量（数字、同节标签差、`$` 与同节标签之差）无重定位；`sym`、`sym±常量`、`常量±sym` 对 sym 产生重定位，加数 = 常量部分；`$` 作为写入值对节符号产生重定位，类型按写入宽度；同节标签差是唯一消解语境（汇编期可算差）；跨节差、`sym1 + sym2`、`ext1 - ext2`、含符号的乘除等报错（extern 只能 ± 纯常量）。
- elf64 下任何符号引用（含本地标签）都产生重定位，不消解；例外是直接分支的本地短分支照旧松弛（两趟后距离确定 → 直接编码，无重定位），extern 目标固定 near。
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

- `常量 − sym` 语义：加数 = 常量部分，链接结果 = S + addend（符号恒以正号参与；`-sym`、`5 - sym` 均如此），与 NASM 一致，便于交叉核对。
- 格式限制（发射期报错，带行列号）：`-f win64` 拒绝 8/16 位重定位（`COFF (win64) has no 8-bit relocation`）；
  `-f macho64` 拒绝 8/16 位重定位与**全部 32 位绝对寻址**（`dw`/`dd sym`、`mov eax, sym`、`[abs sym]` 都报
  `Mach-O (macho64) has no 32-bit absoluterelocation; use a 64-bit absolute or RIP-relative form`），ADR-0045 D4 / ADR-0047 D5。
- 32 位格式的限制（ADR-0048）：三个格式都**拒收 64 位重定位**（`dq sym` 报 `<格式名> has no 64-bit relocation; use 'dd' or a64-bit output format`）；
  `-f win32` 另外拒收 8/16 位（`COFF (win32) has no 16-bit relocation`）；`-f elf32` 与 `-f macho32` 支持 8/16 位，
  macho32 还**允许** 32 位绝对地址。内部类型到各格式的映射见 [`design-object-files.md`](design-object-files.md) §9。
- OMF 的限制（ADR-0223 / ADR-0224）：16 位节只接受 16 位绝对（`LANG_R_X86_64_16`）与近 `call`/`jmp`（`LANG_R_X86_64_PLT32`）两类重定位；32 位节另外接受 32 位绝对（`LANG_R_X86_64_32`/`32S`，`LOC=9`、M=1）与 32 位自相对（`LANG_R_X86_64_PLT32`，`LOC=9`、M=0）；8 位/64 位字段的符号引用在任何位宽下都报 `OMF (omf) has no N-bit relocation in N-bit mode; use 16-bit fields, 32-bit fields or near call/jmp`（`AS020`）；`bits 64` 配 `-f omf` 报 `format 'omf' requires bits 16 or bits 32`（`AS283`）。
- 带重定位的字段不做值域检查（链接期才知值）；纯常量保持现有值域检查。`float`/`double` 与指令 imm8 等含符号引用一律报错。
- 寻址默认：`-f elf64|win64|macho64`（恒 `bits 64`）下内存操作数默认 RIP-relative（`mov rax, [sym]` 即 `[rel sym]`），`[rel ...]`/ `[abs ...]` 显式覆盖；`bits 32`（flat binary 与三个 32 位格式）保持绝对寻址——i386 没有 RIP-relative，`[sym]` 就是 `disp32`（ADR-0048 D3），绝对地址形式可按 `R_386_32`/`DIR32`/`VANILLA` 重定位。

### 9.5 指令编码

汇编器支持 x86-64 常用整数与浮点子集，操作数顺序为目标在前（`mov dst, src`）。

- 数据传送：`mov`、`movabs`、`lea`、`push`、`pop`。
- 算术/逻辑：`add`、`adc`、`sub`、`sbb`、`and`、`or`、`xor`、`cmp`、`test`、`inc`、`dec`、`neg`、`not`。
- 整数扩展：`movsx`/`movzx`（源宽度由寄存器或内存宽度前缀决定，`movsx` 的 dword 源只支持 64 位目标；`movsxd` 是 `63 /r` 的别名，`gpr64` 形式与 `movsx rax, r/m32` 同字节（ADR-0031 D4），`gpr32` 形式是 SDM 的 `MOVSXD r32, r/m32`、仅长模式（ADR-0167））、`imul`（单、双、三操作数）、`mul`/`div`/`idiv`、`shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr`（计数为 `cl` 或 imm8；`sal` 与 `shl` 同编码，`rcl`/`rcr` 为带进位的循环移位）、`cmovcc`、`setcc`（条件码与 `jcc` 相同）、`xchg`、`bswap`。
- 位操作与转换：`bt`/`bts`/`btr`/`btc`（位索引为寄存器或 imm8，支持 16/32/64 位）、`bsf`/`bsr`、`cbw`/`cwde`/`cdqe`、`cwd`/`cdq`/`cqo`。
- 过程帧：`enter imm16, imm8`（`C8 iw ib`——帧大小 16 位、嵌套层数 8 位，两个立即数的宽度固定、不随模式变化，`bits 16` 与 `bits 64` 字节相同；帧大小接受符号引用与 `-0x8000..0xFFFF`，层数接受 `-0x80..0xFF`，越界报错而不是截断）与 `leave`（`C9`）。两者都是 80186 起，`cpu 8086` 下报 `instruction '...' requires 80186`。
- 无操作数指令：`int3`、`hlt`、`ud2`、`clc`/`stc`/`cmc`、`cld`/`std`、`lahf`/`sahf`、`xlat`/`xlatb`（`D7`，两者同编码：按 `ds:[bx+al]` 取字节到 `al`，无操作数写法固定用 `bx`）。
- 控制转移：`jmp`、`call`、`ret`、`nop`、`int`、`syscall`，以及条件跳转：`jo`/`jno`、`jb`/`jc`/`jnae`、`jae`/`jnb`/`jnc`、`je`/`jz`、`jne`/`jnz`、`jbe`/`jna`、`ja`/`jnbe`、`js`/`jns`、`jp`/`jpe`、`jnp`/`jpo`、`jl`/`jnge`、`jge`/`jnl`、`jle`/`jng`、`jg`/`jnle`。
- 寄存器：8/16/32/64 位通用寄存器，包括高字节寄存器 `ah`/`ch`/`dh`/`bh` 与低字节寄存器 `spl`/`bpl`/`sil`/`dil`；SSE 寄存器 `xmm0`–`xmm15`；AVX 寄存器 `ymm0`–`ymm15`；x87 栈寄存器 `st`（等价 `st(0)`）、`st(0)`–`st(7)` 与 `st0`–`st7`（后两种写法等价，ADR-0031 D4，反汇编文本用 `st0` 形式）；名字大小写不敏感。
- 浮点（SSE 标量）：`movss`/`movsd`、`addss`/`addsd`、`subss`/`subsd`、`mulss`/`mulsd`、`divss`/`divsd`、`sqrtss`/`sqrtsd`、`minss`/`minsd`、`maxss`/`maxsd`、`comiss`/`comisd`、`ucomiss`/`ucomisd`、`roundss`/`roundsd`（第三操作数为 imm8 舍入模式）、`cvtsi2ss`/`cvtsi2sd`、`cvttss2si`/`cvttsd2si`、`cvtss2si`/`cvtsd2si`、`cvtss2sd`/`cvtsd2ss`。
- 浮点（SSE/SSE2 打包）：`movaps`/`movups`/`movapd`/`movupd`、`addps`/`addpd`、`subps`/`subpd`、`mulps`/`mulpd`、`divps`/`divpd`、`sqrtps`/`sqrtpd`、`minps`/`minpd`、`maxps`/`maxpd`、`andps`/`andnps`/`orps`/`xorps`、`andpd`/`andnpd`/`orpd`/`xorpd`、`unpcklps`/`unpckhps`/ `unpcklpd`/`unpckhpd`，以及带 imm8 的比较/洗牌形式 `cmpps`/`cmppd`/`cmpss`/`cmpsd`、`shufps`/`shufpd`，`movmskps`/`movmskpd`（目标为 32 位通用寄存器），以及打包转换 `cvtps2pd`/`cvtpd2ps`/`cvtdq2ps`/`cvtps2dq`/`cvttps2dq`/ `cvtdq2pd`/`cvtpd2dq`/`cvttpd2dq`。内存操作数的浮点/整数宽度由助记符或显式宽度前缀决定。
- 近似倒数（TC-165 / ADR-0117）：`rsqrtps`/`rsqrtss`（`0F 52`）与 `rcpps`/`rcpss`（`0F 53`）为两操作数 SSE 形式，CPU 门控 `sse`；VEX 版 `vrsqrtps`/`vrcpps` 两操作数、`vrsqrtss`/`vrcpss` 三操作数，门控 `avx`。结果是硬件的近似值（精度低于 `sqrtps` 精确形式），与 AVX-512 ER 的 `vrcp14*`/`vrcp28*` 也不是同一指令。
- 谓词比较别名（TC-164 / ADR-0116，TC-166 / ADR-0118 扩为全族）：名字形状是 `cmp<token><type>` 与 `vcmp<token><type>`，`type ∈ {ps, pd, ss, sd}`，等价于对应的 `cmpps`/`cmppd`/`cmpss`/`cmpsd`（VEX 版加 `v` 前缀）加一个 imm8。imm8 是 SDM 的谓词编号：`0=EQ_OQ`、`1=LT_OS`、`2=LE_OS`、`3=UNORD_Q`、`4=NEQ_UQ`、`5=NLT_US`、`6=NLE_US`、`7=ORD_Q`、`8=EQ_UQ`、`9=NGE_US`、`10=NGT_US`、`11=FALSE_OQ`、`12=NEQ_OQ`、`13=GE_OS`、`14=GT_OS`、
  `15=TRUE_UQ`、`16=EQ_OS`、`17=LT_OQ`、`18=LE_OQ`、`19=UNORD_S`、`20=NEQ_US`、`21=NLT_UQ`、`22=NLE_UQ`、`23=ORD_S`、`24=EQ_US`、`25=NGE_UQ`、`26=NGT_UQ`、`27=FALSE_OS`、`28=NEQ_OS`、`29=GE_OQ`、`30=GT_OQ`、`31=TRUE_US`；短名 `eq`/`lt`/`le`/`unord`/ `neq`/`nlt`/`nle`/`ord`/`false`/`true`/`ge`/`gt`/`nge`/`ngt` 依次等价于 `EQ_OQ`/`LT_OS`/`LE_OS`/`UNORD_Q`/`NEQ_UQ`/`NLT_US`/`NLE_US`/`ORD_Q`/
  `FALSE_OQ`/`TRUE_UQ`/`GE_OS`/`GT_OS`/`NGE_US`/`NGT_US`。传统 `cmp` 只接受 8 个短名（立即数 0–7），`vcmp` 接受全部 46 个 token；其中 `eq_oq` 只接受 k 目标（掩码目的）形式，其 VEX 形式与 NASM 一样拒收（ADR-0191）。例如 `cmpeqps xmm0, xmm1` 编 `0F C2 C1 00`、`vcmplt_osps ymm0, ymm1,ymm2` 编 `C5 F4 C2 C2 01`、`vcmpeqps k1, xmm0, xmm1` 编 EVEX 形式 `62 F1 7C 08 C2 C9 00`。别名只在源码层接受，反汇编仍输出基础助记符与 imm8；CPU 门控与基础指令相同（`sse`/`sse2`/`avx`）。
- PCLMULQDQ 别名（TC-169 / ADR-0121）：`pclmul{lq,hq}{lq,hq}dq` 与加 `v` 前缀的 VEX/EVEX 版共 8 个名字，等价于 `pclmulqdq`（或 `vpclmulqdq`）加固定 imm8——名字里首段 `lq`/`hq` 选 imm8 的 bit0、次段选 bit4，即 `lqlq`=`00h`、`hqlq`=`01h`、`lqhq`=`10h`、`hqhq`=`11h`。例如 `pclmulhqhqdq xmm0, xmm1` 编 `66 0F 3A 44 C1 11`、`vpclmulhqhqdq zmm0, zmm1, zmm2` 编 `62 F3 75 48 44 C2 11`。`vpclmulqdq` 的 EVEX 形式覆盖 128/256/512 位（**TC-257 / ADR-0194**）：默认 xmm/ymm 仍走 VEX，源码写 `{evex}` 时选 EVEX（`{evex} vpclmulhqhqdq xmm0, xmm1, xmm2` 编 `62 F3 75 08 44 C2 11`）。别名不接受立即数操作数（`pclmulhqhqdq xmm0, xmm1, 0x11` 报错，与 NASM 相同），反汇编仍输出基础助记符与 imm8；门控随基础指令（`pclmul`/`avx`）。
- 宽度固定与改名别名（TC-227 / ADR-0167）：`movsxb`/`movsxw`/`movzxb`/`movzxw` 等价于 `movsx`/`movzx` 并把**源**宽度固定为 8/16 位，内存源可省略宽度词（`movsxb eax, [ebx]` 编 `67 0F BE 03`、`movsxw eax, bx` 编 `0F BF C3`）；寄存器源必须是同宽 GPR，显式内存宽度与固定宽度冲突时拒绝。`movsx`/`movzx` 的 16 位目的形式（`66 0F BF C3` / `66 0F B7 C3`）自 ADR-0173 起支持：`movsx ax, bx`、`movsxw ax, bx` 都编成 `66 0F BF C3`，裸内存 `movsx ax, [rbx]` 仍要显式宽度词（源可为 byte 或 word）。`salx` 等价于 `shlx`（BMI2），`vbcstnebf16ps` 等价于 `vbcstnebf162ps`（`avxneconvert`），字节、门控与反汇编均与基础指令相同；反汇编仍输出基础助记符。
- FMA 置换与杂项别名（TC-278）：`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` 的 AMD 记法 `123`/`312`/`321` 后缀是**纯改名**（`123`→`213`、`312`→`132`、`321`→`231`），操作数顺序不变，字节与基础名相同（如 `vfmadd312ps xmm0, xmm1, xmm2` 编 `C4 E2 71 98 C2`）；无数字形式（`vfmaddps` 等）属 AMD FMA4（四操作数、VEX map3 + `/is4`），见下一条。杂项纯改名：`brkpt`/`int03`→`int3`、`int01`→`int1`、`ud2a`→`ud2`、`ud2b`→`ud1`、`vldqqu`→`vlddqu`、`vmovqqa`→`vmovdqa`、`vmovqqu`→`vmovdqu`、`vmovntqq`→`vmovntdq`；`nop2`（`66 90`）与 `ud0`/`ud1`（`0F FF`/`0F B9`，另有 `reg,rm` 形式）是独立编码。VEX 旧名 `vldqqu`/`vmovqqa`/`vmovqqu`/`vmovntqq` 只接受 256 位（与 NASM 一致；128 位报 `AS105`，显式窄内存报 `AS120`）；`ud2a`/`ud2b` 同样继承 `ud2`/`ud1` 的 `reg,rm` 形式。别名只在源码层接受，反汇编仍输出基础助记符。
- AMD FMA4 无数字名（TC-280 / ADR-0197）：`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub` 的 `ps`/`pd`/`ss`/`sd` 与 `vfmaddsub`/`vfmsubadd` 的 `ps`/`pd` 共 20 个助记符，是 VEX 0F3A 的四操作数形式，末位寄存器写进尾随 `is4` 字节（`imm8[7:4]`，低 4 位为 0）。四操作数 `dst, src1, src2, src3` 用 NDS（`vvvv=src1`）；三操作数 `dst, src2, src3` 用 NDD（`vvvv=dst`，即 `src1=dst` 的糖衣）。`W` 不是宽度位：W0 时第 3 操作数可为内存（`rm`），W1 时第 4 操作数可为内存；打包形式 `vx` 共享 128/256 位，标量形式固定 `xmm`、内存为 `m32`/`m64`。例如 `vfmaddps xmm0, xmm1, xmm2, xmm3` 编 `C4 E3 71 68 C2 30`、`vfmaddps xmm0, xmm1, xmm2` 编 `C4 E3 79 68 C1 20`。门控新增 `fma4`，仅 `bulldozer`/`piledriver`/`steamroller`/`excavator` 具备；反汇编固定输出四操作数（三操作数源码解码后写成 `dst, dst, ...`）。
- 打包整数（SSE2）：`movdqa`/`movdqu`（xmm 与 xmm/m128）、`movd`/`movq`（xmm 与 32/64 位通用寄存器或内存之间）、`paddb`/`paddw`/`paddd`/`paddq`、`psubb`/`psubw`/`psubd`/ `psubq`、`paddsb`/`paddsw`/`paddusb`/`paddusw`、`psubsb`/ `psubsw`/`psubusb`/`psubusw`、`pmullw`/`pmulhw`/`pmulhuw`/ `pmuludq`/`pmaddwd`/`psadbw`、`pand`/`pandn`/`por`/`pxor`、`pcmpeqb`/`pcmpeqw`/`pcmpeqd`、`pcmpgtb`/`pcmpgtw`/`pcmpgtd`、`punpcklbw`/`punpcklwd`/`punpckldq`/`punpcklqdq` 与 `punpckhbw`/`punpckhwd`/`punpckhdq`/`punpckhqdq`、`packsswb`/`packssdw`/`packuswb`、`pavgb`/`pavgw`、`pminsw`/ `pmaxsw`、`pminub`/`pmaxub`、`psllw`/`pslld`/`psllq`、`psrlw`/`psrld`/`psrlq`、`psraw`/`psrad`（第二操作数为 xmm/m128 或 imm8）、`pslldq`/`psrldq`（第二操作数为 imm8）、`pshufd`/`pshuflw`/`pshufhw`（第三操作数为 imm8）。
- 打包浮点与重复传送（SSE3）：`addsubps`/`addsubpd`、`haddps`/`haddpd`、`hsubps`/`hsubpd`、`movsldup`/`movshdup`/ `movddup`、`lddqu`（仅内存源）、`fisttp`（x87 截断存储整数）、`monitor`/`mwait`。
- 打包整数（SSSE3）：`pshufb`、`phaddw`/`phaddd`/`phaddsw`、`phsubw`/`phsubd`/`phsubsw`、`pmaddubsw`/`pmulhrsw`、`psignb`/`psignw`/`psignd`、`pabsb`/`pabsw`/`pabsd`、`palignr`（第三操作数为 imm8）。
- 打包整数与浮点（SSE4.1）：`blendps`/`blendpd`/`pblendw`、`blendvps`/`blendvpd`/`pblendvb`、`dpps`/`dppd`、`mpsadbw`、`roundps`/`roundpd`（以上立即数形式第三操作数为 imm8）、`extractps`/`insertps`、`pextrb`/`pextrd`/`pextrq`、`pinsrb`/`pinsrd`/`pinsrq`（寄存器形式为 r32/r64，内存形式为 m8/m32/m64）、`movntdqa`（仅内存源）、`packusdw`、`pcmpeqq`、`phminposuw`、`pminsb`/`pminsd`/`pminuw`/`pminud`、`pmaxsb`/`pmaxsd`/`pmaxuw`/`pmaxud`、`pmuldq`/`pmulld`、`pmovsxbw`/`pmovsxbd`/`pmovsxbq`/`pmovsxwd`/`pmovsxwq`/ `pmovsxdq`、`pmovzxbw`/`pmovzxbd`/`pmovzxbq`/`pmovzxwd`/ `pmovzxwq`/`pmovzxdq`、`ptest`。
- SSE4.2：字符串比较 `pcmpestri`/`pcmpestrm`、`pcmpistri`/ `pcmpistrm`（第三操作数为 imm8），以及 64 位元素宽打包比较 `pcmpgtq`（`66 0F 38 37 /r`，两操作数，门控 `sse42`；对应 SDM `PCMPGTQ`，ISA 里没有 MMX 形式，64 位元素也无法用 SSE2 的 `pcmpgtd` 表达）。
- AVX（VEX 编码浮点/传送子集）：`vmovaps`/`vmovapd`/`vmovups`/ `vmovupd`、`vmovdqa`/`vmovdqu`（xmm/ymm 与 xmm/ymm/m128/m256）、`vmovss`/`vmovsd`（两操作数装载/存储，或三操作数寄存器合并形式）、`vmovd`/`vmovq`（xmm 与 r32/r64/m32/m64 之间）、`vmovddup`/ `vmovsldup`/`vmovshdup`、`vmovhlps`/`vmovlhps`（VEX.128 三操作数）、`vmovhpd`/`vmovhps`/`vmovlpd`/`vmovlps`（三操作数载入与两操作数存储）、`vmovntdqa`（仅内存源）、`vmaskmovdqu`、`vldmxcsr`/ `vstmxcsr`（`0F AE /2`、`/3`）、`vmovntps`/`vmovntpd`/`vmovntdq`（仅存储）、`vlddqu`（仅内存源）、`vaddps`/`vaddpd`/`vaddss`/`vaddsd` 等 `vadd`/`vsub`/`vmul`/`vdiv`/`vmin`/`vmax` 的 `ps`/`pd`/`ss`/`sd` 三操作数形式、`vandps`/`vandpd`/`vandnps`/`vandnpd`/`vorps`/`vorpd`/ `vxorps`/`vxorpd`、`vaddsubps`/`vaddsubpd`、`vhaddps`/`vhaddpd`/ `vhsubps`/`vhsubpd`、`vsqrtps`/`vsqrtpd`（两操作数）与 `vsqrtss`/`vsqrtsd`（三操作数）、`vmovmskps`/`vmovmskpd`、`vbroadcastss`/`vbroadcastsd`、`vinsertf128`/`vextractf128`（末位为 imm8）、`vzeroupper`/`vzeroall`、`vptest`。转换：`vcvtps2pd`/`vcvtdq2pd`（扩宽：目标 xmm/ymm 决定 128/256 位形式，寄存器源为 xmm，内存源为半宽 m64/m128）、`vcvtpd2ps`/ `vcvtpd2dq`/`vcvttpd2dq`（收窄：目标恒为 xmm，寄存器源为 xmm/ymm；内存源没有 128/256 位宽度前缀可写，裸内存一律按 256 位处理）、`vcvtdq2ps`/`vcvtps2dq`/`vcvttps2dq`（同宽）、`vcvtss2sd`/`vcvtsd2ss`（三操作数标量）、`vcvtss2si`/`vcvttss2si`/ `vcvtsd2si`/`vcvttsd2si`（目的 r32/r64，源 xmm/m32|m64）、`vcvtsi2ss`/`vcvtsi2sd`（三操作数，整数源为 r32/r64 或 dword/qword 内存）。比较：`vcomiss`/`vucomiss`/`vcomisd`/ `vucomisd`（两操作数标量，设置标志）、`vcmpps`/`vcmppd`/ `vcmpss`/`vcmpsd`（三操作数加末位 imm8 谓词）。洗牌与解包：`vshufps`/`vshufpd`（三操作数加末位 imm8）、`vunpcklps`/ `vunpckhps`/`vunpcklpd`/`vunpckhpd`。位测试：`vtestps`/`vtestpd`。排列与掩码传送：`vperm2f128`（三操作数加末位 imm8）、`vpermilps`/`vpermilpd`（imm8 形式 `dst, src, imm8` 或寄存器控制形式 `dst, controls, data`，按第三操作数是否为立即数选择）、`vmaskmovps`/`vmaskmovpd`（装载形式 `dst, mask, mem`，存储形式 `mem, mask, src`）。128 位与 256 位形式分别使用 xmm 与 ymm；同一条指令内所有向量操作数宽度必须一致，标量形式只接受 xmm。`vmovhlps` 一族、`vmovntdqa`/`vmaskmovdqu` 与 `vldmxcsr`/`vstmxcsr` 固定为 VEX.128；其中 `vmovhlps`/`vmovlhps`/`vmovhpd`/`vmovhps`/ `vmovlpd`/`vmovlps` 的三操作数形式在 `--syntax nasm` 下可省略中位，取目的兼作中位源（ADR-0074 D3）。
- AVX2（VEX 打包整数子集）：`vpadd*`/`vpsub*`（`b`/`w`/`d`/`q` 及饱和变体）、`vpand`/`vpandn`/`vpor`/`vpxor`、`vpcmpeq*`/`vpcmpgt*`、`vpmin*`/`vpmax*`（`ub`/`sw`/`sb`/`sd`/`uw`/`ud`）、`vpavg*`、`vpmullw`/`vpmulhw`/`vpmulhuw`/`vpmuludq`/`vpmaddwd`/`vpsadbw`、`vpunpck*`、`vpacksswb`/`vpackssdw`/`vpackuswb`/`vpackusdw`、`vphadd*`/`vphsub*`、`vpmaddubsw`/`vpmulhrsw`、`vpsign*`、`vpabs*`、`vpshufb`/`vpshufd`/`vpshuflw`/`vpshufhw`、`vpsll*`/`vpsrl*`/`vpsra*`（计数为 xmm/m128 或 imm8）、`vpslldq`/`vpsrldq`、`vpmovsx*`/ `vpmovzx*`、`vpmuldq`/`vpmulld`、`vpcmpeqq`、`vinserti128`/ `vextracti128`（末位为 imm8）、`vperm2i128`（三操作数加末位 imm8）、`vpermps`/`vpermd`（`dst, indices, data`，仅 ymm）、`vpermq`/`vpermpd`（`dst, src, imm8`，仅 ymm，VEX.W=1）、`vpmaskmovd`/`vpmaskmovq`（装载/存储形式同 `vmaskmovps`）。
- AVX-512（EVEX 编码）：算术与位逻辑 `vaddps`/`vaddpd`/`vsubps`/ `vsubpd`/`vmulps`/`vmulpd`/`vpaddd`/`vpsubd`/`vpandd`/`vpord`/ `vpxord`（EVEX.NDS，xmm/ymm/zmm 等宽，要求 avx512f）、掩码传送 `vmovdqu32`（avx512f）/`vmovdqu8`（avx512bw）的装载/存储形式、`vmovdqa32`/`vmovdqa64`（qword 为 W1）与 `vmovdqu16`（avx512bw）/ `vmovdqu64`（W1）的装载/存储形式、广播 `vpbroadcastd`/ `vpbroadcastq`（内存源按 T1S 压缩，另有 xmm 寄存器源与 r32/r64 源形式）、移位立即数 `vpslld`/`vpsrld`（EVEX.NDD：目标在 vvvv、源在 ModRM.rm）及 qword 形式 `vpsllq`/`vpsrlq`/`vpsraq`（EVEX.NDD.W）、变量计数移位 `vpsllvq`/`vpsrlvq`/`vpsravq`（EVEX.NDS.W）、旋转 `vprold`/`vprord`/`vprolq`/`vprorq`（imm8 与变量计数两种形式，qword 为 W1；以上均要求 avx512f，变量计数形式含 `{1to8}`/`{1to16}` 广播形式）、三目逻辑 `vpternlogd`/`vpternlogq`（EVEX.NDS，三操作数加末位 imm8 真值表，qword 为 W1）、洗牌 `vshufi32x4`/`vshufi64x2`（EVEX.NDS，仅 ymm/zmm，三操作数加末位 imm8，qword 为 W1）、排列 `vpermd`/`vpermq`/`vpermps`/ `vpermpd` 的 EVEX 形式（变量计数 NDS 形式仅 ymm/zmm；`vpermq`/ `vpermpd` 另有 imm8 形式；qword 为 W1）、双源排列 `vpermi2d`/ `vpermi2q`/`vpermi2ps`/`vpermi2pd` 与 `vpermt2d`/`vpermt2q`/ `vpermt2ps`/`vpermt2pd`（EVEX.NDS，xmm/ymm/zmm 等宽；qword 为 W1；以上均要求 avx512f，含 `{1to4}`/`{1to8}`/`{1to16}` 广播形式）、算术扩展 `vscalefps`/`vscalefpd`（EVEX.NDS 三操作数）、`vgetexpps`/`vgetexppd` 与 `vrcp14ps`/`vrcp14pd`/`vrsqrt14ps`/ `vrsqrt14pd`（两操作数）、`vgetmantps`/`vgetmantpd`（两操作数加末位 imm8 规格化控制）、`valignd`/`valignq`（EVEX.NDS 三操作数加末位 imm8；以上 qword 形式均为 W1，要求 avx512f，含广播形式）、前导零计数 `vplzcntd`/`vplzcntq` 与冲突检测 `vpconflictd`/ `vpconflictq`（两操作数，qword 为 W1，要求 avx512cd，含广播形式）、掩码目标比较/测试 `vpcmpeqd`/`vpcmpeqq`/`vpcmpgtd`/`vpcmpgtq`/`vptestmd`/`vptestmq`（目的为 k0..k7，编码进 ModRM.reg；`{kN}` 写掩码编码进 aaa，k 目的不允许 `{z}`；其中 `vpcmpgtq` 另有 W0 的 VEX 三操作数形式，见 AVX2 段 `vpcmpgt*`）、转换 `vcvtdq2ps`（等宽）/`vcvtps2pd`（源宽为目标一半，HV 元组 disp8×32）/`vcvtpd2ps`（目标宽为源一半，L2 强制 512 形式）、压缩/扩展 `vcompressps`/`vcompresspd` 与 `vexpandps`/`vexpandpd`（目的可为寄存器或内存，内存形式按 T1S 元素宽度压缩；`{z}` 只允许寄存器目的）、窄化存储 `vpmovdb`/`vpmovdw`/`vpmovqb`/`vpmovqd`/`vpmovqw`（avx512f）与 `vpmovwb`（avx512bw）及饱和变体 `vpmovsdb`/`vpmovsdw`/ `vpmovsqb`/`vpmovsqd`/`vpmovsqw`/`vpmovswb` 与无符号饱和变体 `vpmovusdb`/`vpmovusdw`/`vpmovusqb`/`vpmovusqd`/`vpmovusqw`/ `vpmovuswb`（目的可为寄存器或内存，目的内存宽度随源向量宽度收窄；逐宽度登记 QV/HV/OV 元组的字面值）。掩码寄存器指令（VEX 编码）：`kand`/`kandn`/`kor`/`kxor`/`kxnor`/`kadd`/`knot`/`kshiftl`/ `kshiftr` 的 b/w/d/q 形式、`kunpckbw`/`kunpckwd`/`kunpckdq`、`ktest`/`kortest` 的 b/w/d/q，以及 `kmov` 的 k↔k、k↔m8/m16/m32/m64 与 k↔r32/r64 双向形式；`k` 可作 ModRM.reg、ModRM.rm 与 vvvv 源。扩展要求：KMOV/KAND/KOR/KXOR/KXNOR/KNOT/KSHIFT/KORTEST 的 B→avx512dq、W→avx512f、D/Q→avx512bw；KADD 与 KTEST 的 B/W→avx512dq、D/Q→avx512bw；KUNPCKBW→avx512f、KUNPCKWD/DQ→avx512bw。掩码↔向量传送 `vpmovm2d`/`vpmovm2q`（k→向量，k 源编码进 ModRM.rm）与 `vpmovd2m`/`vpmovq2m`（向量→k，k 目的编码进 ModRM.reg）的 EVEX 形式（D 为 W0、Q 为 W1，LL 随向量操作数宽度，要求 avx512dq）；两族指令不支持任何装饰符，`{k}`/`{z}`/ `{1toN}`/舍入修饰一律报错。AVX-512BW 打包整数（EVEX.NDS，TFV）：`vpaddb/w`、`vpsubb/w`、饱和变体 `vpaddsb/w`/`vpaddusb/w`/`vpsubsb/w`/`vpsubusb/w`、`vpavgb/w`、k 目的 `vpcmpeqb/w`/`vpcmpgtb/w`、`vpmin/max` 的 ub/sb/uw/sw、`vpunpckl/h bw/wd`、`vpacksswb`/`vpackssdw`/ `vpackuswb`/`vpackusdw`、`vpmaddubsw`/`vpmulhrsw`/`vpshufb`（以上要求 avx512bw；`vpunpckl/h dq/qdq` 处理 dword/qword 元素，属 avx512f；`vpackssdw`/`vpackusdw` 与 `vpunpckl/h dq/qdq` 另含 dword/qword 广播形式）；BW 移位 `vpsllw`/`vpsrlw`/`vpsraw` 的立即数（EVEX.NDD）与 `xmm/m128` 计数形式（计数固定 128 位，T16）、变量计数 `vpsllvw`/`vpsrlvw`/`vpsravw`（W1）；掩码↔向量 `vpmovm2b/w` 与 `vpmovb2m/w2m`（opcode 28/29、W0/W1，不支持装饰符）。AVX-512DQ：`vpmullq`、EVEX 位逻辑 `vandps/pd`/`vandnps/pd`/ `vorps/pd`/`vxorps/pd`（ps 为 NP/W0，pd 为 66/W1）、`vfpclassps/pd`（k 目的加末位 imm8；仅寄存器源与普通内存源，内存源按 128 位形式编码）、128 位通道抽取/插入 `vextractf64x2`/`vinsertf64x2`（T16 元组）、打包 `vrangeps/pd`（NDS 三操作数加末位 imm8，含广播）、全宽 W1 转换 `vcvttpd2qq`/`vcvttpd2uqq`/`vcvtpd2qq`/`vcvtpd2uqq`/ `vcvtqq2pd`/`vcvtuqq2pd`（含 m64bcst 广播）；以上要求 avx512dq。标量算术 `vaddss`/`vaddsd`/`vsubss`/`vsubsd`/`vmulss`/`vmulsd`/`vdivss`/`vdivsd`/`vsqrtss`/`vsqrtsd` 的 EVEX 形式（L0 强制，支持掩码/零合并与嵌入式舍入；ss 为 W0、sd 为 W1；内存源按 T1S 元素宽度压缩，ss→T4、sd→T8）。内存 disp8 压缩元组按形式登记：全向量元组（TFV）的 N 随形式宽度（128/256/512 → 16/32/64），固定宽度行使用字面 T2..T64，广播形式按元素大小压缩（dword→T4、qword→T8）；QV/HV/OV/T1S 等按行可确定 N 的元组直接写对应字面 Tn，不引入随 L 变化的元组词；值非 N 倍数时用 disp32。广播形式（`{1toN}`）编码 EVEX.b=1。存储形式（如 `vmovdqu32`、`vpmov*`、`vcompress*`）的掩码 `{kN}` 挂在作为目的的 ModRM.rm 内存操作数上；内存目的不允许 `{z}`。舍入/SAE 装饰符挂在**被舍入的数据**上：一般形式即目的操作数，存储形式（`vcvtps2ph`）的目的在 ModRM.rm、被转换的数据在 ModRM.reg，故 `{sae}` 写成 imm8 之前的独立组或挂在目的上等效，落点由编码器按形式归类。同一助记符的 VEX 与 EVEX 形式按操作数宽度与装饰符自动选择（无装饰符时优先声明在前的非 EVEX 形式），扩展要求按形式独立检查。NASM 方言另有语句级 `{vex}` 前缀（TC-200 / ADR-0143）：写在指令前 `{vex} <instruction>`（`{VEX}` 亦可，重复写幂等），强制只选生成器 `.kind == 0` 的 VEX 形式、跳过 EVEX/legacy 行，VEX 行之间仍按行序首匹配；没有 VEX 形式、后面跟伪指令/语句前缀或单独成句均报 `AS259`。默认方言不识别 `{vex}`，仍报 `AS165`。NASM 对重复 `{vex}` 发冗余前缀 warning 而 tatum 静默接受（已登记偏离）。`{evex}` 与 `{nf}` 自 TC-235 / ADR-0174 起两种方言都识别（见 APX 段），写在语句头或紧邻助记符之后等价；`LATEVEX` 与 `NOEVEX` 仍不实现。
- SHA-512 / SM3 / SM4 扩展（TC-225 / ADR-0165）：`vsha512msg1`（`ymm` 目的 + `xmm` 源）、`vsha512msg2`（`ymm, ymm`）与 `vsha512rnds2`（`ymm, ymm, xmm`）为 VEX.256（pp=`F2`，map `0F38`），门控 `sha512`；`vsm3msg1`/`vsm3msg2`（`xmm, xmm, xmm`）与带 imm8 的 `vsm3rnds2`，VEX.128（`0F38`/`0F3A`，pp=`66`），门控 `sm3`；`vsm4key4`（pp=`F3`）与 `vsm4rnds4`（pp=`F2`）接受等宽的 `xmm`/`ymm` 三操作数，第三操作数可为同宽内存，门控 `sm4`。SHA512 与 SM3 只接受寄存器源；SDM 没有这些指令的 EVEX/zmm 形态。
- Intel RAO-INT（TC-226 / ADR-0166）：`aadd`/`aand`/`aor`/`axor` 以内存为读改写目的、GPR 为源，操作码 `0F 38 FC`，pp 依次为 `NP`/`66`/`F2`/`F3`，门控 `rao-int`；每个助记符有 `m32,r32` 与 `m64,r64` 两个形式（64 位行的 REX.W 显式给出），内存宽度前缀可省略、由源操作数定宽，寄存器不能作目的。
- 未来 ISA 三条（TC-229 / ADR-0169）：`urdmsr`/`uwrmsr` 是 `0F 38 F8` 的非特权 MSR 访问，两个 r64 操作数：`urdmsr` 用 `F2` 前缀、首操作数在 ModRM.rm（`/s`），`uwrmsr` 用 `F3` 前缀、首操作数在 ModRM.reg（`/r`）；门控现有 `x86-64`。vbitrev（AVX-512BMM）是 EVEX map6 的向量按位反转，vbitrev vzx,vzx/mvzx，xmm/ymm/zmm 等宽三档，收 `{k}{z}`、内存源按 TFV 压缩 disp8，门控 `avx512bmm`（双父级 `avx512f,avx512vl`）。三条都只有寄存器-寄存器这一种源形态，NASM 手册另列的 imm/APX 变体不在本仓范围。
- APX 双寄存器栈操作（首批，TC-230 / ADR-0170）：`push2`/`push2p`/`pop2`/`pop2p` 接受两个 r64 操作数，走 EVEX map4（NP，固定 `FF /6` 与 `8F /0`），W 位区分 p 后缀；首操作数编码在 vvvv、次操作数在 ModRM.rm，EVEX.b 固定为 1，门控 `apx`（父级 `x86-64`）。只支持 R0–R15。批次二（TC-231 / ADR-0171）补 `pushp`/`popp` 的单操作数 REX2 形式：`pushp r64` 编为 `D5 <08|reg[3]> <50|reg[2:0]>`、`popp r64` 编为 `D5 <08|reg[3]> <58|reg[2:0]>`，仅 64 位模式、同样门控 `apx`、同样只支持 R0–R15；NASM 的 `pushp rax, rbx`（编成 `push2p`）属双操作数改名，本实现拒收。批次三（TC-232 / ADR-0172）把 EGPR `r16`–`r31` 接入这两路编码：map4 的 vvvv 高位走 P2 bit3、ModRM.rm 的 bit4 走 P0 bit3（非补码），REX2 的 payload 扩到 `18/19`；这些名字只接 r64 写法、只在 `cpu apx` 下可用，且**不能作内存基址或变址**（报 `AS264`）。冒号写法仍暂不收；显式 `{rex2}` 与 EGPR 自动选择见下一条（TC-239）。
- APX 整数提升首批（TC-235 / ADR-0174）：`add` 的 EVEX map4 两操作数形式共 8 行——装载 `gpr8,r8/m8` 与 `gpr16/32/64,r16/32/64/m16/32/64`（`M4:02`/`03`，`66` 与 W 区分宽度）、存储 `m8/16/32/64,gpr8/16/32/64`（`M4:00`/`01` + `/s`），门控 `apx`。这 8 行的 `EVEX.b` 恒 0（不是 ND 形式）。语句级装饰符两条：`{evex}` 强制只选 EVEX 形式（无 EVEX 形式的助记符报 `AS266`），`{nf}` 强制只选带 `NFOK` 行标志的形式并把 `EVEX.aaa` bit2 置 1（不带 `NFOK` 的形式报 `AS265`），且 `{nf}` **隐含** `{evex}`。`EVEX.aaa` 的低两位在 map4 上必须为 0，`{k}`/`{k}{z}` 仍按 `NM` 报 `AS213`。反汇编侧：`aaa` bit2 且形式带 `NFOK` 时渲染 `{nf} add …`，ND=0 的两操作数 map4 形式渲染 `{evex} add …`（否则重编会落回传统行、字节改变）；`aaa` 低两位非 0 仍退回 `db`。**NF 只在 `map == 4` 上解释**——AVX-512 的 `aaa` 是完整三位掩码，按 bit2 当 NF 会让 `{k7}` 的字节解不出来。有意偏离：`push2 {nf}` NASM 静默忽略、本实现报 `AS265`。
- APX 三操作数 ND（TC-236 / ADR-0175）：`add` 再增 8 行 EVEX map4 形式——`add r, r, r/m`（`M4:02`/`03`，8 位用 `02`）与 `add r, m, r`（`M4:00`/`01`，8 位用 `00`），16 位靠 `66`、64 位靠 `W` 区分。三操作数**按操作数个数自选**，不需要装饰符：`vvvv` 恒为第一操作数（ND 的「新数据目的」），`ModRM.reg`/`rm` 依次是第二/第三操作数（`add rax, [rbx], rcx` 时内存占第二操作数、`reg` 给第三）。`EVEX.b` 为 1 表示 ND，**不是广播或舍入**——反汇编遇到 ND 形式的内存操作数不会渲染 `{1toN}`。目的恒为寄存器：`add [rax], rbx, rcx` 报错（NASM 同样拒绝）。带 `NOOPT` 的 APX 形式**不参与** NASM 的可省略操作数规则（`add rax, rbx` 仍编 `48 01 d8`，不会被补成三操作数）。立即数形状见下一条（TC-237）。
- APX add 立即数形状（TC-237 / ADR-0176）：两操作数 `{evex}`/`{nf}` 形式 7 行（`80 /0 ib` 与 `83 /0 ibs`、`81 /0 iz` 的 16/32/64 位），`SEL` 保证不带装饰符时仍走传统编码（`add rax, 1` = `48 83 c0 01`）；三操作数 ND 立即数 7 行（`add rax, rbx, 1` = `62 f4 fc 18 83 c3 01`），编码位置 `vvvv=目的`、`ModRM.reg=/0`、`rm=源寄存器或内存`。`ibs`/`iz` 按值择优：能符号扩展到操作数宽度就取 `83`（`add {evex} rax, 0x7f`、`add ax, bx, -1`），否则取 `81`（`add eax, ebx, 0x80`）；16 位 `0xff` 不当作 `-1`，走 `81`（`62 f4 7d 08 81 c0 ff 00`）。`iz` 的宽度随操作数：16 位 2 字节、32/64 位 4 字节；64 位操作数的 imm32 仍须符号扩展可还原（`AS200`）。反汇编对 `81` 行里放得进 imm8 的值输出 `strict word/dword`，重编字节不变。内存**目的**必须写宽度前缀（`add {evex} qword [rax], 1`），`add {evex} [rax], 1` 报 `AS119`；三操作数的内存**源**可由目的寄存器定宽（`add rax, [rbx], 1`）。
- APX REX2 与 EGPR 自动选择（TC-239 / ADR-0177）：`{rex2}` 是语句级选择装饰符，可写在语句头或紧邻助记符之后（`{rex2} add rax, rbx` 与 `add {rex2} rax, rbx` 同字节），两种方言都接受，只在 `bits 64` 且 `cpu apx` 下可用；它与 `{vex}`/`{evex}`/`{nf}` 互斥（`AS268`）。REX2 不是新形式，而是把同一传统形式的 REX 前缀换成 `D5 payload`（`payload = M0 R4 X4 B4 W R3 X3 B3`），`0x66` 仍在 `D5` 之前，所以 `add` 的全部传统形状（8/16/32/64 位、寄存器/内存/累加器/`ibs`/`iz` 择优）自动可用：`add {rex2} rax, rbx` = `D5 08 01 D8`、`add {rex2} ax, bx` = `66 D5 00 01 D8`、`add {rex2} rax, 0x1234` = `D5 08 05 34 12 00 00`。出现 EGPR（`r16`–`r31`）时自动改走 REX2：`add rax, r16` = `D5 48 01 C0`、`add r16, rax` = `D5 18 01 C0`；这正是本批修掉的静默截断（旧行为发 `r8` 的字节）。只有标了数据行标志 `R2OK` 的形式能命中；本批先标在 `add` 的 11 条传统行上（TC-240 起扩到 `or`/`adc`/`sbb`/`and`/`sub`/`xor`/`cmp`）；其它指令族遇到 EGPR 一律报 `AS269`（`mov rax, r16`、`push r16` 不再静默错码），`{rex2}` 用在无 REX2 形式的助记符上报 `AS267`，非 64 位模式报 `AS270`，high-byte 寄存器仍报 `AS166`。反汇编对通用 REX2 输出 `{rex2} add …`（即使操作数全是 r0–r15 也带装饰符，保证重编字节不变），`M0=1`（0F 映射）与 REX2 的 `push`/`mov` 等留白字节继续退 `db`。
- APX arith 其余成员（TC-240 / ADR-0178）：`or`/`and`/`sub`/`xor`/`adc`/`sbb` 各补 30 条 EVEX map4 形式，与 `add` 同构（两操作数装载/存储、NDD3、NDM、两/三操作数立即数），`cmp` 没有 EVEX 形式（`cmp {evex}` / `cmp {nf}` 报 `AS266`）。NF 能力按指令区分：`or`/`and`/`sub`/`xor` 带 `NFOK`（`or {nf} rax, rbx` = `62 f4 fc 0c 0b c3`），`adc`/`sbb` 不带（`adc {nf} rax, rbx` 报 `AS265`）。`R2OK` 从 `add` 扩到七条 arith 的 11 条传统行：`or {rex2} rax, rbx` = `D5 08 09 D8`、`cmp {rex2} rax, rbx` = `D5 08 39 D8`、`sub rax, r16` = `D5 48 29 C0`；`mov`/`push` 等其它族仍报 `AS269`。组模板的立即数组号用 `{p//8:X}`（`or`=/1、`adc`=/2、`sbb`=/3、`and`=/4、`sub`=/5、`xor`=/6、`cmp`=/7）。
- APX 一元与移位（TC-241 / ADR-0179）：`inc`/`dec`/`neg`/`not` 各补 4 个宽度形状（`FE`/`FF`/`F6`/`F7` 的 `/0`–`/3`），`inc`/`dec`/`neg` 带 `NFOK`，`not` 不带（`not {nf} rax` 报 `AS265`；NASM 静默忽略 `{nf}`）。`shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr` 各补 12 个形状（`cl` 的 `D2`/`D3`、隐式 1 的 `D0`/`D1`、imm8 的 `C0`/`C1`，各 × 8/16/32/64 位），全部带 `NFOK`。32/64 位 `{nf} shift, cl` 本仓发 EVEX（`shl {nf} rax, cl` = `62 f4 fc 0c d3 e0`），NASM 会改发 VEX `shlx`（5 字节），这是刻意偏离。`test {evex}` / `test {nf}` 继续报 `AS266`（无 EVEX 形式）；裸内存 `inc {evex} [rax]` 报 `AS119`（NASM 默认 byte）。
- APX 条件比较/测试（TC-259 / ADR-0196）：`ccmp<cc>` 与 `ctest<cc>` 的助记符是基础名加 SCC 条件后缀，允许 `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g` 与别名 `b/nae`、`ae/nb`、`e`、`ne`、`be/nbe`、`nge/ge`、`le/nle`；裸 `ccmp`/`ctest` 等同 `f`（SCC=0xB），不接受 `p/np/pe/po`。第一个操作数是默认标志值：`{dfv=cf,zf,sf,of}`（任意子集、可空、顺序任意、重复按位或）或 `0..15` 常量（后接逗号），两者等价；它是编码字段，不写进机器操作数。支持 `ccmp rm,reg`（`38`/`39`）、`ccmp reg,rm`（`3A`/`3B`）、`ccmp rm,sbyte`（`83 /7`）、`ccmp rm,imm`（`80 /7`、`81 /7`）、`ctest rm,reg`（`84`/`85`）、`ctest rm,imm`（`F6 /0`、`F7 /0`），8/16/32/64 位，EVEX map4、门控 `apx`。`{evex}` 可写；`{nf}`/`{k}`/`{z}`/`{1toN}` 一律拒绝（SCC 占用这些位）。`{dfv=pf}` 报 `AS271`（APX 的 DFV 只有 OF/SF/ZF/CF，不复制 NASM 的错映射）。EGPR 只支持寄存器形式（`ccmpg {dfv=} r16, r31`）；`[r16]`/`[r31]` 等内存基址/变址仍按既有 APX EVEX 限制报 `AS264`，不在本批。`ctest` 的 `/1` 立即数形式 XED 未定义、NASM 默认选 `/0`，本实现不生成也不解码。
- 浮点/整数传送（SSE/SSE2）：`movlps`/`movhps`/`movhlps`/`movlhps`（SSE）、`movlpd`/`movhpd`（SSE2），以及非临时存储 `movntdq`/`movnti` 与 `maskmovdqu`；`clflush`、`prefetchnta`/ `prefetcht0`/`prefetcht1`/`prefetcht2` 要求内存操作数。
- 内存屏障与等待：`lfence`/`mfence`/`sfence`、`pause`。
- 字符串指令（仅无操作数形式）：`movsb`/`movsw`/`movsd`/`movsq`、`stosb`/`stosw`/`stosd`/`stosq`、`lodsb`/`lodsw`/`lodsd`/`lodsq`、`cmpsb`/`cmpsw`/`cmpsd`/`cmpsq`、`scasb`/`scasw`/`scasd`/`scasq`。宽度由助记符后缀决定：`b` 无前缀，`w` 为 `66`，`d` 无前缀，`q` 为 REX.W。`movsd`/`cmpsd` 带操作数时仍按同名 SSE 指令编码。
- 指令前缀：`rep <insn>`（`F3`）用于 movs/stos/lods；`repe <insn>`（`F3`）与 `repne <insn>`（`F2`）用于 cmps/scas；其他组合报错。`repz`/`repnz` 是 `repe`/`repne` 的别名（同字节，8086 手册即用这对写法），诊断文案统一用规范名 `repe`/`repne`。`lock <insn>`（`F0`）要求目的操作数为内存，且指令限于 `add`/`adc`/`and`/`btc`/`btr`/`bts`/`cmpxchg`/`cmpxchg8b`/ `cmpxchg16b`/`dec`/`inc`/`neg`/`not`/`or`/`sbb`/`sub`/`xadd`/ `xchg`/`xor`。前缀字节写在指令自身的 `66`/REX 之前。
- 原子指令：`xadd r/m, reg`（`0F C0`/`0F C1`）、`cmpxchg r/m, reg`（`0F B0`/`0F B1`）、`cmpxchg8b m64` 与 `cmpxchg16b m128`（`0F C7 /1`，后者带 REX.W）。
- 系统信息（无操作数）：`cpuid`（`0F A2`）、`rdtsc`（`0F 31`）、`rdtscp`（`0F 01 F9`）、`rdpmc`（`0F 33`）、`xgetbv`（`0F 01 D0`）与 `xsetbv`（`0F 01 D1`）。
- 位计数与字节序：`popcnt`（`F3 0F B8`）、`lzcnt`（`F3 0F BD`）、`tzcnt`（`F3 0F BC`）、`crc32`（`F2 0F 38 F0/F1`，目的为 32/64 位通用寄存器）与 `movbe`（`0F 38 F0/F1`）；均支持 16/32/64 位宽度（`crc32` 来源另有字节形式）。
- 随机数：`rdrand`（`0F C7 /6`）与 `rdseed`（`0F C7 /7`），支持 16/32/64 位寄存器目的操作数。
- 端口 I/O：`in al/ax/eax, dx|imm8` 与 `out dx|imm8, al/ax/eax`；累加器只能是 `al`/`ax`/`eax`，端口为 `dx` 或 8 位立即数。
- 系统寄存器与描述符：`rdmsr`/`wrmsr`、`sysenter`/`sysexit`、`swapgs`、`rdpkru`/`wrpkru`、`invd`/`wbinvd`、`clts`、`cli`/`sti`；`sgdt`/`sidt`/`lgdt`/`lidt`（内存操作数，可用 `tword`）、`invlpg`（内存操作数）、`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`（`0F 00 /ext`）与 `smsw`/`lmsw`（`0F 01 /ext`）。
- 浮点（x87）：`fld`/`fst`/`fstp`/`fild`/`fist`/`fistp`，`fadd`/`fsub`/`fsubr`/`fmul`/`fdiv`/`fdivr` 及其 `p` 变体，`fiadd`/`fisub`/`fisubr`/`fimul`/`fidiv`/`fidivr`，`fcom`/`fcomp`/`fcompp`/`fucom`/`fucomp`/`fucompp`，`fcomi`/`fcomip`/`fucomi`/`fucomip`，`fchs`/`fabs`/`fsqrt`/`frndint`/`fprem`/`fprem1`/`fscale`/`fxch`/ `ffree`，常量与超越函数（`fld1`/`fldz`/`fldpi`/`fldl2e`/`fldl2t`/ `fldlg2`/`fldln2`、`f2xm1`/`fyl2x`/`fyl2xp1`/`fsin`/`fcos`/ `fsincos`/`fpatan`），BCD 与整数比较 `fbld`/`fbstp`/`ficom`/ `ficomp`（TC-170 / ADR-0122），以及 `fnstsw`/`fstsw`/`fnstcw`/ `fstcw`/`fldcw`/`finit`/`fninit`/`fclex`/`fnclex`/`fwait`/`fnop`/ `fdecstp`/`fincstp`。x87 内存操作数必须书写宽度前缀（浮点 `dword`/`qword`/`tword`，整数 `word`/`dword`/`qword`），**例外是宽度只有一档的形式**：控制字/状态字五条（`fldcw`/`fnstcw`/ `fnstsw`/`fstsw`/`fstcw`，硬件只有 m16）与 80 位 BCD 两条（`fbld`/`fbstp`，只有 m80），前缀可省略（`fldcw [rax]` = `D9 28`、`fbld [rax]` = `DF 20`；ADR-0054 D7 / TC-069 / ADR-0122 D2）。WAIT 变体（`fstsw`/`fstcw`/`fstenv`/`fsave`）的 `0x9B` 是**独立的 FWAIT 指令**，发在段超越与 `0x67` 之前：`fstcw [eax]` 编 `9B 67 D9 38` 而不是 `67 9B D9 38`（ADR-0122 D3 / BUG-032）。x87 栈寄存器指令另接受**零操作数写法**（与 NASM 3.02 同构）：`fadd`/`fmul`/`fsub`/`fsubr`/`fdiv`/`fdivr` 隐含 `p` 形式的 `st(1), st(0)`（`fadd`=`DE C1`），`fld`/`fst`/`fstp`/`ffree`/`fcomi`/`fcomip`/`fucomi`/`fucomip` 与 8 条 `fcmov*` 隐含 `st(1)`（`fld`=`D9 C1`、`fcomi`=`DB F1`、`fcmovb`=`DA C1`；ADR-0151 / TC-208）。
- SSE 标量/打包指令带有最低扩展要求（`movss`、`addps` 等为 SSE，`movsd`、`addpd`、打包转换与打包整数指令为 SSE2，`roundss`/ `roundsd`/`roundps`/`roundpd`、`blend*`、`pblend*`、`dpps`/`dppd`、`extractps`/`insertps`、`pextr*`/`pinsr*`、`movntdqa`、`mpsadbw`、`packusdw`、`pcmpeqq`、`phminposuw`、`pmins*`/`pmax*`、`pmovsx*`/ `pmovzx*`、`pmuldq`/`pmulld`、`ptest` 为 SSE4.1，`pcmpestri`/ `pcmpestrm`/`pcmpistri`/`pcmpistrm` 与 `crc32` 为 SSE4.2，`addsubps`/`addsubpd`、`haddps`/`haddpd`、`hsubps`/`hsubpd`、`movsldup`/`movshdup`/`movddup`、`lddqu`、`fisttp` 与 `monitor`/ `mwait` 为 SSE3，`pshufb`、`phadd*`/`phsub*`、`pmaddubsw`/ `pmulhrsw`、`psign*`、`pabs*`、`palignr` 为 SSSE3）；`movlps`/`movhps`/`movhlps`/`movlhps` 与 `prefetch*` 为 SSE，`movlpd`/`movhpd`、`movntdq`/`movnti`、`maskmovdqu`、`clflush`、`lfence`/`mfence`/`sfence`、`pause` 为 SSE2。`cmpxchg8b` 要求 CX8，`cmpxchg16b` 要求 CX16，`rdtscp` 要求 RDTSCP，`xgetbv`/`xsetbv` 要求 XSAVE，`popcnt` 要求 POPCNT，`lzcnt` 要求 ABM，`tzcnt` 要求 BMI1，`crc32` 要求 SSE4.2，`movbe` 要求 MOVBE，`rdrand`/`rdseed` 分别要求 RDRAND/RDSEED，`rdpkru`/`wrpkru` 要求 PKU；AVX 浮点/传送形式（`vaddps`、`vmovaps`、`vzeroupper` 等）要求 AVX，本实现把所有 `vp*` 打包整数 VEX 形式（含 128 位）的最低要求统一记为 AVX2。`cpu` 伪指令设置当前允许的扩展，未启用的指令报错；整数、x87、字符串指令以及 `cpuid`/`rdtsc`/`rdpmc` 等基线系统指令不受该检查限制。
- 操作数形态：
  - 立即数：任意汇编期表达式（按 8.3 求值）；
  - 寄存器（通用、xmm/ymm/zmm、掩码 k0..k7；zmm 与 k 寄存器不可作地址寄存器）。xmm/ymm 的 16..31 号寄存器属 AVX-512 专有：出现时即使没有装饰符也强制走 EVEX 形式（与 NASM 一致），只有 VEX 形式的指令（如 `vaddsubps`、`vpand`，后者在 EVEX 里改名 `vpandd/q`）会报 `xmm/ymm 16-31 require an EVEX form`；
  - EVEX 装饰符：寄存器/内存操作数后可跟掩码 `{k1}`..`{k7}` 与可选零合并 `{z}`（必须与掩码同时出现；`{z}` 只允许寄存器目的，内存目的无零合并语义）；内存操作数可跟广播 `{1toN}`（N 为元素个数，N × 元素字节数必须等于向量宽度，如 zmm 的 dword 元素为 `{1to16}`、qword 为 `{1to8}`）；舍入/SAE `{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}`
    与裸 `{sae}`（编码进 EVEX.b 与 LL 位）写在**目的操作数**上，或作为**独立的操作数组**书写（`vaddps zmm1, zmm2, zmm3, {rn-sae}`，与 NASM 写法一致）——两种位置等价。独立组的位置不限最后一段：带立即数的指令 NASM 把它写在 imm8 **之前**（`vcmpps k1, zmm2, zmm3,{sae}, 0`），
    故任一操作数之后都可放置，摘出后挂到目的操作数上，三种写法字节相同（NASM 只收 imm8 之前那一种）。掩码/广播/零合并不能独立成组，必须紧贴现成操作数；一组之内出现第二个独立装饰符组报重复。装饰符只允许出现在其位置上才有语义：掩码与舍入只允许目的操作数，广播只允许 ModRM.rm 的内存操作数，写错位置报错而不是静默忽略。出现装饰符时即使操作数为 xmm/ymm 也强制使用 EVEX 编码。
- 舍入装饰符的**权限由数据行声明、不能互推**：接受 `{rn-sae}`..`{rz-sae}` 的形式标 `ER`，只接受裸 `{sae}` 的标 `SAE`。`vaddps`/`vdivps`/`vsqrtps`/`vcvtps2dq` 属 ER（裸 `{sae}` 报错）；`vmaxps`/`vminps`/`vgetexpps`/`vcvttps2dq` 属 SAE（带舍入模式报错）；`vrangess/sd` 两者都不接受。融合乘加全族（`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` 的 132/213/231 三序，打包与标量）一律属 ER，与 `vaddps` 权限完全同构。打包形式的舍入只在 512 位可用（LL 位被舍入模式占用，128/256 位无空间），且要求源为寄存器（EVEX.b 已被舍入占用，与广播互斥）；标量 `.LIG.` 形式不受宽度限制。
  - 内存：`[base + index*scale + disp]`，`scale` 为 1/2/4/8；另接受 3/5/9（无基址时，见下），`base`/`index`/`disp` 均可省略；`[rel expr]` 表示 RIP 相对寻址，`disp` 在第二趟按指令末尾计算；`[abs expr]` 表示显式绝对寻址（`disp32`，elf64 下对符号产生 `R_X86_64_32S`）。elf64 下内存操作数默认 RIP-relative（`[sym]` 等价 `[rel sym]`），
    `[rel ...]`/`[abs ...]` 显式覆盖；flat binary 保持绝对寻址不变。elf64 下 `[base+sym]`/`[index*scale+sym]`（带基址/变址寄存器的符号位移）报错（见 9.6）。变址可以是向量寄存器（VSIB，用于 `vgather*`/`vscatter*`）：此时向量寄存器只能作变址、不能作基址，也不受"rsp/r12 不能作变址"的限制；索引 bit4 由 `EVEX.V'` 承载，故变址可达 zmm31。gather/scatter 的宽度组合由助记符决定、
    不能自由选取：`dps/dd`、`qpd/qq` 的变址与目的（scatter 为源）同宽；`dpd/dq` 的变址元素是 dword，变址也与目的同宽；`qps/qd` 的变址元素是 qword，变址比目的宽一档（例如 `vgatherqps xmm1{k1}, [rax+ymm2]`、`vgatherqps ymm1{k1},[rax+zmm2]`）。disp8 压缩比例按**数据元素**字节数（`dps`/`dd`/`qps`/`qd` 为 4，`dpd`/`dq`/`qpd`/`qq` 为 8），与变址元素宽度无关。
- 宽度推导：优先由寄存器操作数决定。内存操作数没有寄存器可推导宽度时，若该助记符的内存形式**只有一档宽度**（`setz` 只能 m8、`fldcw` 只能 m16、`fbld` 只能 m80），前缀可省略，宽度由形式确定（ADR-0054 D7 / TC-069 / ADR-0122 D2）；存在多档时必须书写 `byte`/`word`/`dword`/`qword`/`tword` 前缀（`inc [rax]`、`mov [rax], 1`、`fld [rax]`），缺失时报 `operand size required`。浮点助记符可由助记符推导内存宽度；`cvtsi2ss`/`cvtsi2sd` 与 `vcvtsi2ss`/`vcvtsi2sd` 的内存源、以及 x87 的**数值**形式仍必须显式书写宽度前缀。`vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` 的内存源按 256 位处理（无 128/256 位宽度前缀可写）。
- 立即数形式选择：ALU 立即数同时支持 `83 /N ib` 短形式与 `81 /N iz` 宽形式，`imul` 支持 `6B /r ib` 与 `69 /r id`，`push` 支持 `6A ib` 与 `68 iz`。**常量**立即数按值域自动选择：imm8 的判据是「**符号扩展到操作数宽度能还原**」（ADR-0025 D2）——除了 `-128..127`，按补码写的 `0xFFFF`（= -1）、`0xFF80`（= -128）同样放得进那个字节（`push 0xFFFF` → `6A FF`、`add ax, 0xFFFF` → `83 C0 FF`），
  前提是原值落在操作数宽度内：`push 0x10000` 在 `bits 16` 仍报错，不做静默截断。**含符号引用**的立即数一律使用宽形式，不参与值域回退（语句大小与符号值无关，两趟长度稳定）。`strict byte|word|dword|qword` 前缀强制指定立即数编码宽度：`strict byte` 只匹配 1 字节立即数形式（值域在编码阶段检查），`strict dword` 只匹配 4 字节形式，无对应宽度的形式时报错；`strict` 只允许出现在立即数操作数上，单独出现的 `strict` 标识符按普通符号处理。
- `mov reg64, imm`：按值三条路选（ADR-0031 D1、ADR-0032 D1）。①非负且在 `0..0xFFFFFFFF` 内 → **零扩展短形式** `B8+rd id`（5 字节，目标寄存器 r8–r15 加 `REX.B` 成 6 字节）：`mov rax, 0x1234` → `B8 34 12 00 00`、`mov rax, 0xFFFFFFFF` → `B8 FF FF FF FF`（值 = `0xFFFFFFFF`，不是 -1）、`mov r8, 0x1234` → `41 B8 34 12 00 00`。这条编码写的是 **32 位目的寄存器**，零扩展由硬件完成，故**不发 `REX.W`**。②负数且能往返 int32 → `C7 /0 id`（7 字节）：`mov rax, -1` → `48 C7 C0 FF FF FF FF`。③其余（如 `0x100000000`）→ `B8+rd io`（imm64，10 字节）：`mov rax, 0x100000000` → `48 B8 00 00 00 00 01 00 00 00`。三条与 NASM 3.02 逐字节相同。`movabs` 仍是显式写 imm64 的助记符，与 ③ 同字节。
- **64 位操作数的 32 位立即数必须能往返 int32**（ADR-0031 D2）：这些字段按符号扩展写入，`(int64_t)(int32_t)v != v` 时会编出与源码不同的值，因此直接报 `value N out of range for '<mn>': a 64-bit operand takes asign-extended 32-bit immediate`。
  `and rax, 0xFFFFFFFF`（NASM 告警后照编成「与 -1」）在本仓是错误，需要零扩展请写 `mov eax, eax`。含符号引用的立即数在匹配阶段不判值域（两趟长度稳定），由发射阶段兜底。
- 高字节寄存器不能与需要 REX 前缀的寄存器同时出现；`spl`/`bpl`/ `sil`/`dil` 总是带 REX 前缀。
- 直接分支（`jmp`/`jcc`/`call`）的目标是标签或表达式。`call` 固定 rel32；`jmp` 与 `jcc` 在自动松弛模式下从 rel8 开始，目标超出 rel8 范围时升级为 rel32。配置键 `branch-relax`（命令行 `--branch-relax <auto|none>`）选择策略：`auto`（默认，迭代松弛到最短可行形式）或 `none`（不做松弛，固定 rel32）。
- 间接分支：`jmp reg/mem`、`call reg/mem`。
- `ret` 可带可选 imm16；`int` 接受 imm8；`syscall` 与 `nop` 无操作数。
- 16 位模式（`bits 16`）的编码差异：
  - 操作数大小：默认 16 位，16 位操作数不发射 `0x66`；`FIXED` 行用 `o16`/`o32` 声明「该形式是 16 位/32 位操作数」，据此在两种位宽下发出正确的 `0x66`（`cbw` 在 64 位模式是 `66 98`、在 16 位模式是 `98`）。`push imm` 的立即数长度随位宽变化（16 位 `68 iw`、64 位 `68 id`），由 `iz` 形式按模式取宽；NASM 方言的显式 `word`/`dword`/`qword` 声明按操作数尺寸解释（ADR-0214）。
  - **32 位操作数（ADR-0020）**：`bits 16` 下 32 位形式一律先发 `0x66`，判据只有一句——宽度不等于本模式的默认操作数尺寸。覆盖通用寄存器、内存、立即数与 `in`/`out` 的累加器：`mov eax, ebx` → `66 89 D8`、`mov eax, 0x12345678` → `66 B8 78 56 34 12`、`mov dword [bx], 5` → `66 C7 07 05 00 00 00`、`in eax, dx` → `66 ED`；`moffs` 的 32 位累加器形式只加前缀、偏移仍是 16 位（`mov eax, [0x1234]` → `66 A1 34 12`）。
    短编码同样有 32 位版本：`inc eax` → `66 40`、`xchg eax, ebx` → `66 93`、累加器立即数 `add eax, 0x12345678` → `66 05 78 56 34 12`（放得进 imm8 仍走 `83`：`add eax, 1` → `66 83 C0 01`）。`push`/`pop`/`jmp`/`call` 的 r32 与 `dword` 内存形式在 16 位模式可用（`push eax` → `66 50`、`jmp eax` → `66 FF E0`、`jmp dword [bx]` → `66 FF 27`、
    `push dword [bx]` → `66 FF 37`），但它们在 64 位模式**没有编码**（那里的 `50` 是 `push rax`），报 `instruction 'push' is not availablein 64-bit mode`。32 位操作数是 80386 起的能力：`cpu 8086`/`cpu 286` 下报 `32-bit operand of 'mov' requires 80386 or later`。32 位**地址**见下一条（ADR-0023）；`bits 32` 已可编（ADR-0024），它把这批形式变成默认宽度（`push eax` → `50`），残留缺口见 9.6。
  - `far` 只能落在接受远指针的操作数上（`mfar`/`mfarld` 与 `jmp`/`call` 的 `seg:off`）：`mov far word [bx], ax`、`push far word [bx]`、
    `jmp far dword [bx]` 都报 `'far' is only valid for far pointeroperands`（ADR-0020 修正——此前 `far` 会被静默丢掉、编成近形式）。
  - **80386 新增指令（ADR-0021）**：8086/80186/286 没有、由 386 引入的那一批助记符现在都可编，且都要 `cpu 386`（`cpu 286` 报 `requires i386`）。`shld`/`shrd` 的源是中间的寄存器、末位写 `cl` 或 `imm8`：`shld ax, bx, 4` → `0F A4 D8 04`、`shld ax, bx, cl` → `0F A5 D8`、`shld eax, ebx, 4` → `66 0F A4 D8 04`、`shld dword [bx], eax, cl` → `66 0F A5 07`。远指针装载 `lfs`/`lgs`/`lss` 收 `mfarld`（`far` 可省略）：`lfs ax, [bx]` → `0F B4 07`、`lfs eax, [bx]` → `66 0F B4 07`；与 `les`/`lds` 不同，这三条在 `bits 64` 也合法（`lfs rax, [rbx]` → `48 0F B4 03`）。压栈/标志族按「压多少」分工：`pusha`/`popa` 压**模式默认宽度**的寄存器组（`bits 16` → `60`、`bits 32` 也是 `60`，ADR-0024 D4），`pushad`/`popad` 是显式 32 位压栈（`bits 16` → `66 60`、`bits 32` → `60`），两者在 64 位模式都不存在；`pushf`/`popf` 压的是**模式默认宽度**的标志（16 位模式 `9C`、64 位模式也是 `9C`），`pushfw`/`popfw`（`9C` / 64 位模式 `66 9C`）与 `pushfd`/`popfd`（`66 9C`，64 位模式不可用）才是显式宽度；`pushfq`/`popfq` 是显式 64 位别名（`9C`/`9D`，只在 `bits 64` 合法，ADR-0031 D4）。串指令 `insd`/`outsd` → `66 6D`/`66 6F`（64 位模式下不带 `66`，仍是 32 位操作数）。`smsw`/`lmsw`/`str`/ `sldt` 的 32 位形式（`smsw eax` → `66 0F 01 E0`）由 32 位操作数的判据承载，本轮补上断言加以固定。
  - **控制/调试/测试寄存器（ADR-0022）**：`mov` 与 CR/DR/TR 的传送（`0F 20`/`21`/`22`/`23`/`24`/`26`）。GPR 侧恒为**本模式最大的通用寄存器**，位宽由指令隐含而不是由寄存器名给出：`bits 16` 的 `mov eax, cr0` 是 `0F 20 C0`（**没有 `0x66`**），`bits 64` 的 `mov rax, cr0` 也是 `0F 20 C0`（**没有 REX.W**）。名字集按 SDM：
    控制寄存器 `cr0`/`cr2`–`cr4`（长模式另有 `cr8` → `44 0F 20 C0`，编码号 8 靠 REX.R 表达）、调试寄存器 `dr0`–`dr7`、测试寄存器 `tr3`–`tr7`。**没有 16 位形式**（`mov ax, cr0` 报错）也**没有内存形式**（`mov dword [bx], cr0` 报错）；长模式下 GPR 侧必须是 r64（`mov eax, cr0` 报 `instruction 'mov' is not available in 64-bitmode`），
    TR 这一族在长模式整条不存在。`cr1`/`cr5`–`cr7` 与 `tr0`–`tr2` 是 SDM 未定义的编号，本项目**刻意不收**（报 `undefined symbol`）——NASM 会按编号编出来，这是与 NASM 的已知差异，不是缺陷。CR/DR/TR 是 386 起的寄存器，`cpu 8086`/`286` 报 `register 'cr0' requires 80386 or later`；`cr8` 报 `register 'cr8' requires x86-64, ...`。
  - **32 位地址与 `0x67`（ADR-0023）**：地址尺寸由**操作数里的地址寄存器**决定，不由 `bits` 决定——`[eax]` 是 32 位地址、`[bx]` 是 16 位地址、`[rax]` 是 64 位地址；纯位移（`[0x1234]`）与 RIP 相对取模式默认（`bits 16` → 16，`bits 64` → 64）。当地址尺寸不等于模式默认时发 `0x67`，位置在段前缀之后、`0x66` 与 REX 之前：`bits 16` 的 `mov eax, [eax]` → `67 66 8B 00`、`mov ax, [eax]` → `67 8B 00`、`mov eax, [eax+ecx*4]` → `67 66 8B 04 88`、
    `mov eax, es:[eax]` → `26 67 66 8B 00`；`bits 64` 的 `mov rax, [eax]` → `67 48 8B 00`。16 位地址（`[bx]`/`[bp+si]`）与 64 位地址（`[rax]`/`[rax+rcx*4]`）的字节不变。`bits 16` 的 32 位地址是 386 起的能力：`cpu 8086`/`286` 下 `mov ax, [eax]` 报 `32-bit addressing requires 80386 or later`（NASM 不按 CPU 门控地址尺寸，此处刻意更严）。一条 ModRM 只有一种地址尺寸，故 `[bx+eax]` 报
    `address registers in a memoryoperand must have the same size`；`bits 16` 写 `[rax]` 报 `64-bit address register is not available in 16-bit mode`，`bits 64` 写 `[bx]` 报 `16-bit addressing is not available in64-bit mode`。`esp`/`rsp` 不能作比例变址（SIB 的 index 字段值 4 表示「无变址」，`mov eax, [esp*2]` 报错），但 `[eax+esp]` / `[rax+rsp]` 会**把 esp/rsp 换到 base 位**再编（`bits 64` 的
    `mov rax, [rax+rsp]` → `48 8B 04 04`）；`r12` 是 12 号寄存器，作变址合法（`REX.X` 给第 4 位，`mov rax, [rax+r12*2]` → `4A 8B 04 60`）。`[reg*1]` 与 `[reg]` 同义，按基址编（`mov rax, [rax*1]` → `48 8B 00`，不拖 disp32）。**无基址的 `[reg*s]`（s ∈ {2,3,5,9}）改写成 `[reg + reg*(s-1)]`**（ADR-0032 D2）：base 与 index 取同一寄存器，比例降到 s-1（1/2/4/8），于是省掉「无基址 + disp32」的 4 字节——`mov rax, [rax*2]` → `48 8B 04 00`、
    `[rax*3]` → `48 8B 04 40`、`[rax*5]` → `48 8B 04 80`、`[rax*9]` → `48 8B 04 C0`；`[r13*2]` 因 r13 作基址必须带 disp8=0，编成 `4B 8B 44 2D 00`。有基址时 3/5/9 表达不了，报 `address scale 3 cannot be encoded with a base register`；`*4`/`*8` 本身是合法的单变址编码，不改写。`rep`/`lock` 与 `0x67` 的先后在架构上无意义，本仓把语句级前缀（`rep`/`lock`）放在最前：`lock add dword [eax], 1` → `F0 67 66 83 00 01`（NASM 是 `67 F0 66 83 00 01`，仅位次不同）。
  - **操作数即地址（ADR-0126）**：`umonitor`/`movdir64b`/`enqcmd`/ `enqcmds` 的寄存器操作数不是数据而是地址，宽度由地址尺寸前缀选择，与 `0x66` 无关：`bits 64` 的 `umonitor eax` / `umonitor rax` 分别是 `67 F3 0F AE F0` / `F3 0F AE F0`；`bits 32` 的 `umonitor ax` → `67 F3 0F AE F0`。
    `movdir64b`/`enqcmd(s)` 的目的寄存器（地址）与源内存（`m512`，64 字节块）必须用同一种地址尺寸：`movdir64b rax, [rbx]` → `66 0F 38 F8 03`、`movdir64b eax, [ebx]` → `67 66 0F 38 F8 03`；两者不一致（`movdir64b eax, [rbx]` 或 `movdir64b rax, [ebx]`）
    报 `address operands ...`（`AS258`）。长模式没有 16 位寻址，`umonitor ax`/`movdir64b ax, [bx]` 报 `not available in 64-bitmode`（`AS202`）；`r64` 形式只在长模式可用（`AS203`）。`m512` 只接受裸内存（或等宽 64 字节），`movdir64b rax, qword [rbx]` 报宽度不符。
  - **`bits 32` 模式（ADR-0024）**：三个默认值同时换成 32 位——操作数 32、地址 32、无 REX。`mov eax, ebx` → `89 D8`、`mov ax, bx` → `66 89 D8`、`mov [eax], ax` → `66 89 00`、`mov ax, [bx]` → `67 66 8B 07`（16 位地址要 `0x67`）、`mov eax, [eax+ecx*4+8]` → `8B 44 88 08`、`in eax, dx` → `ED`、`mov eax, cr0` → `0F 20 C0`、`smsw eax` → `0F 01 E0`、`movsd` → `A5`（`movsw` → `66 A5`）。`push imm` 的立即数宽度跟模式默认：`push 0x1234` → `68 34 12 00 00`（`68 id`）。`pusha`/ `popa` 压默认宽度（`60`/`61`，与 `pushf` 同一口径），`pushad` 在 `bits 32` 同为 `60`。段超越与段前缀词可用（`mov eax, es:[eax]` → `26 8B 00`）。`les`/`lds` 收 32 位目的寄存器（`les eax, [eax]` → `C4 00`、`les ax, [eax]` → `66 C4 00`），**源可以写显式宽度词**，但必须与目的寄存器一致（ADR-0030 D2：`les eax, dword [eax]` → `C4 00`、`les ax, word [eax]` → `66 C4 00`，`les ax, dword [eax]` 报 `operand size mismatch`），64 位模式里 `C4`/`C5` 是 VEX 前缀故报错。**jcxz 一族**的计数寄存器由助记符固定，与模式默认不一致时发 `0x67`：`bits 32` 的 `jcxz` → `67 E3`、`jecxz` → `E3`；`bits 64` 只有 `jrcxz`（`E3`）与 `jecxz`（`67 E3`），`jcxz` 报 `instruction 'jcxz' is not available in 64-bit mode`；`loop` 一族数默认尺寸的寄存器，不带前缀。**宽度随模式的三处边角**（ADR-0024 §8，TC-025）：绝对地址形式（`A0`–`A3`）的偏移在 `bits 32` 取 4 字节——`mov eax, [0x1234]` → `A1 34 12 00 00`、`mov ax, [0x1234]` → `66 A1 34 12 00 00`、`mov al, [0x1234]` → `A0 34 12 00 00`（长模式不走 `A0`–`A3`，回落 ModRM、字节不变）；远指针的偏移同理——`jmp 0x1234:0x56789ABC` → `EA BC 9A 78 56 34 12`（段仍 2 字节、仍在偏移之后），`bits 64` 的远指针报 `far pointer is not available in 64-bit mode`；远间接 `jmp`/`call far [mem]` 的操作数宽度也随模式——`jmp far [eax]` → `FF 28`（m16:32）、`bits 64` 的 `jmp far [rax]` → `48 FF 28`（m16:64），显式宽度可覆盖（`bits 32` 写 `word` → `66 FF 28`、`bits 16` 写 `dword` → `66 FF 2F`、`bits 64` 写 `dword` → `FF 28`），`qword` 只在 `bits 64` 合法。拒绝项：64 位操作数与 64 位寄存器（`mov rax, rbx`、`mov r8d, eax`、`pmovmskb r12d, xmm0`）、`movsq`、`[rel ...]`、`[rax]`，文案带 `in 32-bit mode`；只支持 flat binary（`-f elf64` 报 `bits 32 requires flat binary output`）。
  - `push`/`pop` 的**内存**操作数宽度也由模式给：`bits 16` 下 `push [bx]` 即 `FF /6`、`pop [bx]` 即 `8F /0`，不发射 `0x66`，与写 `word` 同字节；`bits 64` 下裸内存是 qword 形式（`FF 30`），只有写 `word` 才发 `0x66`（`66 FF 30`）。数据层用「`m64` + `B64`」与「`m16` + `D16`」两个模式门控表达，不新增类型词。
  - 寻址：按 SDM 表 2-2 的 8 种 16 位 rm 形态编码——`bx+si`/`bx+di`/ `bp+si`/`bp+di`/`si`/`di`/`bp`/`bx`；无基址变址时为 `mod=00,rm=110` + disp16 绝对地址。`[bp]` 因为 `mod=00,rm=110` 已被绝对地址占用，一律编成 `mod=01` + `disp8=0`。位移能用 disp8 时优先 disp8（`[bx+si-1]` → `8B 40 FF`），否则 disp16。disp16 是**按位宽解释的无符号 16 位字段**：`[si+0xE876]`、`[si-0x178A]`（同一串字节 `76 E8`）与 `[di+0x8000]`（`00 80`）都合法，只有超出 16 位的值（`[si+0x10000]`）才报 `out of range`。disp8 与立即数不适用此规则——它们按符号扩展语义判宽，`[bx+si+0x80]` 与 `[bx+si-0x80]` 不是同一串字节。非法写法（`[eax]`、`[bx*2]`、`[si+di]`、`[bx+bp]`）各有专门诊断。
  - 短编码与别名（ADR-0012 D1/D4/D5，ADR-0025 D1）：**三个模式**都优先选原生短形式——`inc ax`/`dec ax` 用 `40+r`/`48+r`（1 字节，不是 `FF /0`；长模式是例外，`40` 在那里是 REX 前缀，回落 `66 FF C0`）；`xchg ax, r16` 用 `90+r`（`bits 16` 的 `xchg ax, bx` → `93`、`xchg ax, ax` → `90` 即 `nop`；`bits 32`/`bits 64` 加 `0x66` → `66 93`、`66 90`）；**64 位累加器同走短形式**（ADR-0030 D1：`xchg rax, rbx` → `48 93`、`xchg rax, rax` → `48 90`，比 `87 /r` 少一字节）；`mov al/ax, [disp16]` 与反向用 `A0`–`A3`（`mov ax, [0x1234]` → `A1 34 12`，可与段超越组合 → `26 A1 34 12`）；ALU 与 `test` 的**累加器**立即数用 `04`/`05`、`0C`/`0D`、`14`/`15`、`1C`/`1D`、`24`/`25`、`2C`/`2D`、`34`/`35`、`3C`/`3D` 与 `A8`/`A9`（`add al, 0x12` → `04 12`、`test ax, 0x1234` → `A9 34 12`）。**64 位累加器同样在位**（ADR-0031 D3）：`add rax, 0x1234` → `48 05 34 12 00 00`、`test rax, 0x1234` → `48 A9 34 12 00 00`，比 `81 /N`、`F7 /0` 各少一字节。ax 的累加器形式与 `83 /N + ib` 同长时选 `83`（与 NASM 一致：`add ax, 0x12` → `83 C0 12`），只有立即数放不进 imm8 才用 `05`（`add ax, 0x1234` → `05 34 12`）。`A0`–`A3` 的偏移可以是**常量或符号**（ADR-0016）：16 位模式下偏移恒为 2 字节，第一趟未知按 0、第二趟求真值，两趟长度一致，因此不需要重定位——`mov al, [msg]` → `A0 00 01`，与 `mov al, [0x100]` 同形；符号值超出 disp16 时报 `offset N out of range for the 16-bit absolute address form`。`A0`–`A3` 的**偏移宽度随模式**（ADR-0024 §8.1）：`bits 16` 2 字节、`bits 32` 4 字节（`mov eax, [0x1234]` → `A1 34 12 00 00`），长模式不走 `A0`–`A3`（回落 ModRM）。`0x66` 仍由「宽度 ≠ 模式默认」单点判定：`bits 32` 的 `mov ax, [0x1234]` → `66 A1 34 12 00 00`。移位/循环移位的计数为常量 1 时用 `D0`/`D1`（**三个模式都可用**，宽度随模式：`bits 16` 的 `shl ax, 1` → `D1 E0`、`bits 32` 的 `shl eax, 1` → `D1 E0`、`bits 64` 的 `shl rax, 1` → `48 D1 E0`；计数不是 1 才落回 `C0`/`C1` 的 imm8 形式）。**内存形式没有短编码**（`inc word [bx]` → `FF 07`、`xchg ax, [bx]` → `87 07`、`add word [bx], 0x12` → `83 07 12`）。别名：`retn` ≡ `ret`（`C3` / `C2 iw`）、`loopz` ≡ `loope`（`E1`）、`loopnz` ≡ `loopne`（`E0`）。
  - 分支：`jmp`/`jcc` 的近形式为 rel16，短形式仍为 rel8；`loop`/`loope`/`loopne`/`jcxz` 只有 rel8 形式（`E2`/`E1`/`E0`/`E3`），不参与近分支松弛，位移超出 rel8 时报错。
  - 长条件分支的展开（ADR-0012 D3）：`jcc` 的 rel16 形式（`0F 8x`）是 386 才有的编码，`cpu` 不支持 `i386` 时目标超出 rel8 改发**取反的短跳 + jmp rel16**，共 5 字节：`cpu 8086` 下 `je far_l` → `75 03 E9 <rel16>`（取反成 `jne`，位移 3 跳过紧随的 jmp）、`jne far_l` → `74 03 E9 <rel16>`。目标在 rel8 内仍是 2 字节短分支；`cpu 386` 及以上、以及未设 `cpu` 时仍发 `0F 8x`（字节与展开前一致）。`jmp` 的 rel16 是 8086 原生编码（`E9`），不展开；`loop`/`jcxz` 一族越界仍报 `branch target out of range`。
  - `0F` 映射的能力边界：`0F`/`0F38`/`0F3A` 这些双字节操作码空间自 80286 引入，`cpu 8086`/`cpu 80186` 下整段不可用，报 `requires 80286 or later (0F-prefixed opcodes do not exist on the8086)`；`cpu 286` 起放行 `0F`，
    但按数据行登记的能力位继续挡 386 及以上专有形式（`cpu 286` 下 `movzx` 报 `requires i386`）。`FIXED` 形式（`cpuid`/`rdtsc`/`ud2` 等）没有映射字段，靠数据行的 feature 标注拦截（`cpu 8086` 下 `cpuid` 报 `requires i486`）。手写编码的描述符族（`sgdt`/`lgdt`/`smsw` 等）同样受此门控。
  - 段寄存器：`es`/`cs`/`ss`/`ds`/`fs`/`gs` 可作 `mov` 的段寄存器操作数（`8C`/`8E`）或 `push`/`pop` 的对象（`es`/`cs`/`ss`/`ds` 是 `06`/`0E`/`16`/`1E` 与 `07`/`17`/`1F`；`fs`/`gs` 是 `0F A0`/`0F A8` 与 `0F A1`/`0F A9`）；它们不是通用寄存器，也不能作地址寄存器。`fs`/`gs` 是 82386 起才有的（ADR-0017），`cpu 8086`/`cpu 286` 下任何用到它们的写法都报 `register 'fs' requires 80386 or later`——判据挂在**寄存器**上而不是助记符上，因为 `mov r16/m16, sreg` 一行覆盖全部段寄存器。`8C`（读段寄存器）与 `8E`（写段寄存器）的宽度语义不同（ADR-0018）：
    - `8C` 的方向是「把段选择子**写出**到 `r/m`」，操作数尺寸就是写出宽度，是语义的一部分。`bits 16` 下 16 位写法不发 `0x66`（`mov ax, es` = `8C C0`）；`bits 64` 默认操作数尺寸是 32，16 位写法**必须**发 `66`（`mov ax, es` = `66 8C C0`、`mov word [rax], es` = `66 8C 00`）。裸内存没有宽度操作数时取数据行声明的 `m16`（`mov [rax], es` = `66 8C 00`，与 `mov [rax], ax` = `66 89 00` 同惯例）。`bits 64` 的 32/64 位**寄存器目的**形式已支持（ADR-0018 D3）：`mov eax, es` = `8C C0`、`mov rax, es` = `48 8C C0`（64 位由 `REX.W` 表达）。**内存目的恒写 2 字节**，与写出的寄存器位宽无关（硬件实测，ADR-0018 §1.4）：`66` / `REX.W` 都不改内存侧宽度。因此内存形式只声明 `m16`，`mov dword [rax], es` / `mov qword [rax], es` 报 `operand 1 of 'mov' must be a 2-byte memory operand`——接受它们等于让标注落空（BUG-023 / TC-068）。
    - `8E` 只取源操作数的低 16 位，**位宽不改变编码**，两种模式都是不带 `66` 的 `8E /r`（`mov es, ax` = `8E C0`、`mov es, word [rax]` = `8E 00`）；32/64 位源**已支持**且字节与 16 位源相同（ADR-0018 D4）：`mov es, eax` 与 `mov es, rax` 都是 `8E C0`（后者不发 `REX.W`，取更短的编码）。
  - 移位与循环移位的计数：**常量 1** 使用 8086 唯一的合法编码 `D0`/`D1`（操作数写成 `shl ax, 1`，但**不发射立即数字节**）；计数为 `cl` 用 `D2`/`D3`；其他常量与无法证明为 1 的符号计数用 `C0`/`C1`（属 80186）。数据层用 GPR 立即数后缀 `n1` 表达隐式 1，**三个模式都可用**（ADR-0025 D1）：`D1` 的宽度随模式，`bits 32` 的 `shl eax, 1` → `D1 E0`、`bits 64` 的 `shl rax, 1` → `48 D1 E0`；只有计数不是 1 才落回 `C1` 的 imm8 形式。
  - 段超越前缀：段寄存器写在**方括号外**并紧跟内存操作数——`mov ax, es:[bx]`（`26 8B 07`）、`cs:`/`ss:`/`ds:` 同理（`2E`/ `    36`/`3E`），`fs:`/`gs:` 是 `64`/`65`（ADR-0017：这两个前缀同样是 386 起的，`cpu 8086`/`cpu 286` 下报 `register 'fs' requires 80386 orlater`）。
    前缀字节发在指令最前（`rep`/`lock` 之后、`0x66` 与 `REX` 之前），段前缀与 `0x67` 都在语句级发射，故**手写编码路径**（`sgdt`/`sldt`/`smsw` 等）同样发前缀：`sgdt fs:[bx]` → `64 0F 01 07`，`smsw word [eax]` → `67 0F 01 20`。整条指令最多一个段前缀；`es mov ax, [bx]` 这种「前缀语句」
    写法在默认方言报错，`[es:bx]` 这种「前缀在方括号内」的写法也只在默认方言报错——`--syntax=nasm` 下按 NASM 语义接受（ADR-0084，`[es:di]` 与 `es:[di]` 同字节），段寄存器必须是方括号内首位、整条指令最多一个。仅在 `bits 16` 与 `bits 32` 生效（`bits 32` 的 `mov eax, es:[eax]` → `26 8B 00`）。
  - 段前缀词：内存操作数**由指令隐含**、没有方括号可挂时，段寄存器可以写成与 `rep`/`lock` 同层的**语句首词**——`cs xlatb`（`2E D7`）、`ss lodsb`（`36 AC`）、`cs movsb`（`2E A4`）、`cs movsd`（`2E 66 A5`，段前缀仍在 `0x66` 之前）。只对 `xlat`/`xlatb`、`lods*`、`movs*` 与 `cmps*`（源操作数 `DS:[SI]`）开放；`stos*`/`scas*` 的唯一访问是 `ES:[DI]` 而 ES 不可超越，报 `cannot be overridden`。前缀词与指令必须**同一语句**（不跨行）、不能叠加（`rep cs movsb` 报错），有显式操作数时仍写 `cs:[bx]`（ADR-0013）。
  - 远指针：`jmp <seg>:<off>`、`call <seg>:<off>` 编 `EA`/`9A` + **偏移在前、段在后**（`jmp 0x1234:0x5678` → `EA 78 56 34 12`），冗余的 `jmp far <seg>:<off>` 等价；偏移宽度随模式（`bits 16` 16 位、`bits 32` 32 位：`jmp 0x1234:0x56789ABC` → `EA BC 9A 78 56 34 12`），段恒 16 位且必须是常量、偏移可以是含符号的常量表达式（求值为绝对地址，ADR-0027）；`bits 64` 报 `far pointer is not available in 64-bit mode`（长模式的 `EA` 是 ptr16:64，属另一件事）。`jmp far [mem]` / `call far [mem]` 编 `FF /5`、`FF /3`，`far` 是操作数修饰符（与宽度前缀同级、可任意顺序）；`les r16/r32, mem` 与 `lds r16/r32, mem` 编 `C4 /r`、`C5 /r`，其 `far` 是冗余修饰符。`bits 32` 下 `les eax, [eax]` → `C4 00`、`les ax, [eax]` → `66 C4 00`；64 位模式里 `C4`/`C5` 是 VEX 前缀，故 `les`/`lds` 在那里报 `instruction 'les' is not available in 64-bit mode`。远间接的操作数宽度随模式（m16:16 / m16:32 / m16:64），显式宽度可覆盖：`bits 16` 的 `jmp far word [bx]` 与 `jmp far [bx]` 同为 `FF 2F`、写 `dword` 是 m16:32（`66 FF 2F`）；`bits 32` 的 `jmp far [eax]` 是 `FF 28`、写 `word` 才是 `66 FF 28`；`bits 64` 的 `jmp far [rax]` 是 `48 FF 28`（m16:64），写 `word` 报 `far pointer operand 'word' is not available in 64-bit mode`。`qword` 只在 `bits 64` 合法。
  - 近间接分支：`jmp r16` / `jmp [mem]` 编 `FF /4`，`call r16` / `call [mem]` 编 `FF /2`（`jmp ax` → `FF E0`、`call ax` → `FF D0`、`jmp [bx]` → `FF 27`）。内存形式的**裸写法**按 16 位默认宽度编码，写 `word` 等价，可与段超越组合（`jmp es:[bx]` → `26 FF 27`）。远间接必须写 `far`：`jmp far [bx]` 才是 `FF /5`，`far` 不会被静默丢弃。
  - 描述符类指令的操作数宽度：`sldt`/`str`/`smsw` 的**寄存器**目的宽度随 `0x66` 变化，故在「宽度不等于当前模式的默认宽度」时发射 `0x66`——`bits 64` 下 `sldt ax` 是 `66 0F 00 C0`、`sldt eax` 是 `0F 00 C0`、`sldt rax` 是 `48 0F 00 C0`；`bits 16` 反过来，`sldt ax` 是 `0F 00 C0`、`sldt eax` 是 `66 0F 00 C0`。**内存**形式的宽度由操作码固定为 r/m16，任何位宽下都不发 `0x66`（`sldt word [rax]` → `0F 00 00`）。`lmsw`/`lldt`/`ltr`/`verr`/`verw` 只有 r/m16 一种形式，不涉及前缀。`bits 16` 下没有 r64 形式，`sldt rax`/`str rax`/`smsw rax` 报 `64-bit operand is not available in 16-bit mode`。
- 不支持的助记符报 `unsupported instruction '<name>'`。

### 9.6 本期限制

- 清单（`-l`）含语句级记录 + 符号表 + 交叉引用 + 统计信息（ADR-0028 / ADR-0060，后三节依次追加在语句之后）。统计一节按段给 `size`（字节）与 `stmts`/`insns`/`data`（三列都是「条」）：`stmts` 按**展开后**的语句计、与清单行一一对应，差额是布局类语句（`section`/`org`/`align`/`global`/ `extern`/`type`/`res*`/`bits`/`cpu` 与纯标签行）；`nobits` 段与空段照列。多条语句的宏展开逐条列出；宏体语句**只在输入带 `%line` 标记时**才标出 `; <- 展开链` 并给出源行号，不带标记时行号是 `.pp` 行号（ADR-0063）。交叉引用每处给 **`行:列`**（ADR-0062，列是标识符记号的起始列、1 起），同一行出现两次就记两条；落在宏体内的引用只到行、不带列。
- 展开链给**每层宏的名字与调用点**（ADR-0064 / ADR-0106）：每个宏名后缀 `(文件:行)`，表示**该层被调用的位置**；宏体行沿用调用行号（不做行插值，`__LINE__` 口径），所以同一条语句触发的多层宏位置相同。多轮构造只有 `%rep` 一种，写 `"@<轮次>/<总数>"`（总数在展开前已定，ADR-0106 D2）；手工标记的旧形态 `@<轮次>` 仍被接受（总数未知，原样显示）。`nobits` 段里「有大小、没字节」的行（`res*` 与段内 `align`）在源码后标 `; 占 N 字节`（ADR-0106 D4）。链深超过 8 层以 `...` 结尾。
- 字符串在 `db`/`dw`/`dd`/`dq` 中都支持（三种引号，转义只属于反引号，宽度 > 1 时零填充到元素宽度，ADR-0031 D7 / ADR-0069）；指令操作数中的字符串报错。
- **收窄点**（narrowing site）指字段宽度由编码结构或伪指令固定、而表达式值是 64 位整数的位置，按「值决定字段装什么」还是「值决定选哪个字段」分两族（ADR-0068）。**A 族**是前者：数据伪指令的每个数值项、指令立即数字段、8 位立即数操作数（`pextrb` 一类）、8 位端口号。**B 族**是后者：`imm8` 符号扩展短形式（`83`/`6A`/`6B`）的可行域、`AS200`（64 位操作数取符号扩展 32 位立即数）、`AS201`（负移位计数）、`AS205`（分支目标越界）、`EX011`（移位计数）。表达式本身一律按 64 位整数求值，`bits` 模式不影响求值位宽。
- A 族的默认档（`--number-overflow error`）按元素宽度检查值域，口径是「有符号下界 .. 无符号上界」：`db` 收 `-128..255`、`dw` 收 `-32768..65535`、`dd` 收 `-2147483648..4294967295`；`dq` 不做值域检查（只要字面量能放进 64 位，更宽的报 `AS010`）。越界报 `AS023` 并**拒收**——`%assign ch 'ab'` 求值为 `0x6261` 之后，`db ch` 是错误，不会静默写成 `0x61`。要显式取低位就写 `db ch & 0xFF` 或 `trunc(ch)`；要按字符逐字节写就用字符串 `db 'ab'`。这条与 FR-72 的「立即数不做静默截断」同源。
- `--number-overflow warn`（配置键 `"number-overflow": "warn"`，ADR-0068）把 A 族的越界改成「报 `AS241` 警告 + 按字段宽度取低位 + 照常出产物」：`db 300` 出 `2C`、`mov al, 300` 出 `B0 2C`，退出码仍为 0。字节与 `trunc(...)`／`&` 掩码写法**完全相同**，区别只在于要不要一条警告。B 族不受该档影响，仍报错拒收。该档**不与 NASM 逐字节对齐**：形式选择不受截断影响（`push 0x100000000` 出 `68 00 00 00 00`，NASM 出 `6A 00`）。`AS241` 是 warning，可被 `--suppress AS241` 静默（静默不改变产物）。
- **刻意偏离**：`dq 1 << 64` 报 `EX011`（移位计数 0..63），NASM 按 `& 63` 屏蔽成 `1 << 0` 且不告警。`& 63` 掩盖的是移位计数的 UB 邻域（x86 硬件只取低 5/6 位），与「字段太窄装不下」不是同一类事，故不跟随；`--number-overflow` 也不影响它。
- **APX 立即数的刻意偏离**（TC-237 / ADR-0176）：`add {evex} [rax], 1` 要求显式内存宽度（`AS119`），NASM 缺省 word（`62 f4 7d 08 83 03 01`）；`add al, bl, 0x100`、`add ax, bx, 0x10000`、`add rax, rbx, 0x123456789` 报 `AS023`，`add {evex} rax, 0xFFFFFFFF` 报 `AS200`，NASM 则静默截断或把 `0xFFFFFFFF` 当 `-1`。口径与既有「立即数不做静默截断」一致（FR-72）。
- **REX2 的刻意偏离与留白**（TC-239 / ADR-0177、TC-240 / ADR-0178、TC-242 / ADR-0180、TC-245 / ADR-0183、TC-246 / ADR-0184、TC-247 / ADR-0185、TC-248 / ADR-0186、TC-249 / ADR-0187、TC-250 / ADR-0188、TC-251 / ADR-0189、TC-253 / ADR-0190）：NASM 的 `{rex2}` 覆盖面更大，本仓把 `R2OK` 标在 `add` 与其余七条 `arith`（`or`/`adc`/`sbb`/`and`/`sub`/`xor`/`cmp`）的 11 条传统行，以及 `mov` 的 12 条传统 GPR 行与 `jmp`/`call` 的 `rm64` 各一行上，以及传统 `push`/`pop` 的 8 条行（gpr16/gpr64、m16/m64）上，TC-244 / ADR-0182 再补 `test`/`imul`/`mul`/`div`/`idiv` 的 16 条与 `mov cr/dr` 的 4 条 gpr64 行，TC-245 / ADR-0183 再补 `inc`/`dec`/`neg`/`not` 的 8 条与 `shl`/`shr`/`sar`/`sal`/`rol`/`ror`/`rcl`/`rcr` 的 48 条传统行，TC-246 / ADR-0184 再补 `push imm` 的 `6A`/`68` 两行；TC-247 / ADR-0185 再补 `lea gprW,memg` 一行与 `bt`/`bts`/`btr`/`btc` 的 8 行、`shld`/`shrd` 的 4 行（`R2OK` 形式 102→110→130→186→188→201→**205**）。因此 `mov`（寄存器/内存/全部立即数形状）、`jmp r/m64`、`call r/m64` 接受 `{rex2}` 与 EGPR 自动选择：`{rex2} mov rax, rbx` = `D5 08 89 D8`、`mov rax, r16` = `D5 48 89 C0`、`mov r16, 1` = `D5 10 B8 01 00 00 00`、`jmp r16` = `D5 10 FF E0`、`{rex2} push rax` = `D5 00 50`、`push r16` = `D5 10 50`、`{rex2} push word [rax]` = `66 D5 00 FF 30`；传统 `push`/`pop` 的 REX2 恒 W=0，与 `pushp`/`popp` 的 W=1（`D5 08/18 50`）分属两套编码。`lea`、`bt`/`bts`/`btr`/`btc` 与 `shld`/`shrd` 由 TC-247 / ADR-0185 接受 `{rex2}` 与 EGPR（`{rex2} lea rax, [rbx]` = `D5 08 8D 03`、`lea rax, [r16]` = `D5 18 8D 00`、`bt r16, rax` = `D5 98 A3 C0`、`bt qword [r16], 3` = `D5 98 BA 20 03`、`shld qword [r16], rax, cl` = `D5 98 A5 00`、`shrd r16, rax, cl` = `D5 98 AD C0`）；`push`/`pop` 的段寄存器 fs/gs 由 TC-248 / ADR-0186 接受 `{rex2}`（`{rex2} push fs` = `D5 80 A0`、`{rex2} pop fs` = `D5 80 A1`、`{rex2} push gs` = `D5 80 A8`、`{rex2} pop gs` = `D5 80 A9`），es/cs/ss/ds 在长模式仍拒绝；32 位 EGPR 地址由 TC-249 / ADR-0187 放开（`r16d`–`r31d`，`mov eax, [r16d]` = `67 D5 10 8B 00`，`0x67` 在 `D5` 之前；`mov r16d, eax` = `D5 10 89 C0`）；8/16 位 EGPR 名字由 TC-250 / ADR-0188 放开（`r16w`–`r31w`、`r16b`–`r31b`，`mov r16w, ax` = `66 D5 10 89 C0`、`mov r16b, al` = `D5 10 88 C0`、`push r16w` = `66 D5 10 50`，16 位由 `66` 承载且在 `D5` 之前）；`bt` 族只有 REX2 一条 APX 路径（APX 规范没有它的 EVEX/NF 形状，ADR-0189）；`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的任何组合统一报 `AS268`（TC-253 / ADR-0190）；仍留白：`mov r16, ds` / `mov ds, r16` 与 `{rex2} jmp rel` 按操作数形状诊断拒收（NASM 接受）。反汇编侧同时解 `M0=0` 与 `M0=1`（0F 映射）的 REX2，且 REX2 文本恒带 `{rex2}`；`B8+rd id`（W=0）按 32 位寄存器名渲染（`D5 10 B8 FF FF FF FF` = `{rex2} mov r16d, -0x1`，与 `mov eax, -0x1` 同口径）；`D5 00 50` 解成 `{rex2} push rax`，EGPR 内存基址/变址的 REX2 按 payload 的 B4/X4 解回 r16–r31（`D5 18 8B 00` = `{rex2} mov rax, qword [r16]`、`D5 38 8B 04 60` = `{rex2} mov rax, qword [r16+r20*2]`、`D5 18 8B 45 00` = `{rex2} mov rax, qword [r21]`），`push`/`pop`/`inc`/`shl` 等已标 `R2OK` 的内存形式同样按 EGPR 基址渲染；`push imm` 的 `6A`/`68` 两行由 TC-246 标 `R2OK`（`{rex2} push 1` = `D5 00 6A 01`、`{rex2} push 0x1234` = `D5 00 68 34 12 00 00`，恒 W=0）。`test`/`imul`/`mul`/`div`/`idiv` 与 `mov cr/dr` 的 REX2 行由 TC-244 / ADR-0182 补入（`D5 88 AF C3` = `{rex2} imul rax, rbx`、`D5 80 22 C0` = `{rex2} mov cr0, rax`）；`test` 的 `A8`/`A9` 累加器行仍只走非 REX2（REX2 用 `F6/0`/`F7/0`，与 NASM 一致）。2 操作数 `imul` 立即数沿用既有 `69/iz`（7 字节），NASM 发 `6B/ibs`（4 字节），登记为 `diff`。TC-245 / ADR-0183 让一元与移位族接受 `{rex2}` 与 EGPR 自动选择：`{rex2} inc rax` = `D5 08 FF C0`、`{rex2} inc ax` = `66 D5 00 FF C0`、`inc r16` = `D5 18 FF C0`、`{rex2} neg al` = `D5 00 F6 D8`、`{rex2} shl rax, cl` = `D5 08 D3 E0`、`{rex2} shl rax, 1` = `D5 08 D1 E0`（隐式 1 仍走 `D0`/`D1`）、`shl r16, 2` = `D5 18 C1 E0 02`、`{rex2} rcr ax, cl` = `66 D5 00 D3 D8`；非 REX2 的 `inc rax` = `48 FF C0`、`shl rax, 1` = `48 D1 E0` 不变。反汇编把这批 map0 字节解成带 `{rex2}` 的文本（`D5 18 C1 E0 02` 因 `sal` 与 `shl` 同编码，按行序渲染成 `{rex2} shl r16, 0x2`）。TC-247 / ADR-0185 让 `lea`/`bt` 族/`shld`/`shrd` 同样接受 `{rex2}` 与 EGPR，反汇编解 `D5 18 8D 00` = `{rex2} lea rax, qword [r16]`、`D5 98 A3 00` = `{rex2} bt qword [r16], rax`、`D5 98 A4 00 03` = `{rex2} shld qword [r16], rax, 0x3`。这些差异都是「先保证不发出重编不了的字节」，后续批次按族扩张时再逐条收窄。
- 多字符常量在**数值**位置按小端打包（`'ab'` = `0x6261`，与 NASM 相同）；在 `%assign` 里这样用（**解码后** ≥2 字节）会得到 `PP027` 警告，提示改用 `%define`（字符串宏在数据伪指令里按字符写，与数值截断无关）。单字节字符常量（`'A'`、`'\n'`）**不报**——折成字符码不丢信息，`%define` 之后 `db` 出的字节相同（ADR-0068 D9）。
- 「我确实只要低位」用 `trunc(...)`（ADR-0061）：`db trunc(ch)` 按**元素宽度**取低位并跳过值域检查，写入字节数不变，与 `ch & 0xFF` 同字节。它必须**占满整个操作数**——`trunc(ch) + 1` 报 `AS239`（把运算放进去：`trunc(ch + 1)`）；`trunc` 后没有括号时按普通符号处理（允许同名常量）；`trunc()` / `trunc(a, b)` 报「恰好一个操作数」；字符串操作数报 `AS239`；object 模式下需要重定位的符号也报 `AS239`（截断是编译期断言，最终值由链接器填）。嵌套 `trunc(trunc(x))` 合法，等价截一次。`trunc` 是**逐点**声明，`--number-overflow warn` 下依然静默（两者在数据伪指令上同字节）；但它只覆盖这四个伪指令的数据项——`mov al, trunc(300)` 报 `AS013`，那里只能写 `& 0xFF` 或开 warn 档（ADR-0068 D7）。
- **编码长度**已与 NASM 3.02 对齐两类（ADR-0032）：`mov r64, imm32` 的零扩展短形式（`B8+rd id`，5/6 字节）、无基址 `[reg*s]`（s ∈ {2,3,5,9}）的地址压缩（省 4 字节）。仍保留的差异只有等价编码的两条（`xchg` 的寄存器定向、`rep` 与 `0x66`/`0x67` 的位次，ADR-0030 D3/D4）——字节长度相同，仅编码选择不同。
- 16 位模式（`bits 16`）已覆盖 8086 常用指令、段超越前缀、远指针、近间接分支、32 位操作数与 32 位地址（见 9.5 的 16 位模式小节），ADR-0009 §2(5) 曾把「远指针的符号/重定位」列作缺口：**符号**已由 ADR-0027 支持（偏移侧收符号，`moffs` 的符号偏移见 ADR-0016），**重定位**在当前输出格式下不存在——`elf64` 恒为 `bits 64`，长模式没有 `ptr16:16`/`ptr16:32` 形式，也就没有可重定位的字段。`bits 32` 的边角已由 ADR-0024 §8（TC-025）补齐——`moffs` 的偏移随模式取 4 字节、远指针的 `seg:off32`、`jmp`/`call far [mem]` 的 m16:32 与 m16:64 都已落地（见 9.5 的 `bits 32` 小节）。仍缺的是 `les`/`lds` 的显式 `dword` 前缀（`mfarld` 按 16 位宽度登记，写 `word` 或省略均可，写 `dword` 报 `operand size mismatch`），以及长模式的 `moffs`（`A1` + 8 字节偏移；NASM 在长模式也不用它，启用会改 `bits 64` 的既有字节，属独立取舍）。386 新增指令（`shld`/`shrd`、`pushad`/`popad`、`pushfd`/`popfd`、`lfs`/`lgs`/`lss`、`insd`/`outsd`，ADR-0021）、控制/调试/测试寄存器（`mov eax, cr0` 一类，ADR-0022）、32 位地址（`0x67` + SIB，ADR-0023）与 **`bits 32` 模式本体**（ADR-0024：默认操作数 32、默认地址 32、无 REX、`push imm` 的 `68 id`、
  `pusha`/`popa` 的模式默认宽度）均已落地。8086 短编码形式已按 ADR-0012 D1 落地（`inc ax` → `40`、`xchg ax, bx` → `93`、`mov al, [disp16]` → `A0`–`A3`、ALU 的累加器短形式），ADR-0025 D1 起**三个模式都生效**（见 9.5 的短编码小节；`bits 32`/ `bits 64` 不再退回长一到两字节的通用形式，唯一例外是 `inc`/`dec` 的 `40+r`——长模式那里是 REX 前缀）。**移位/循环移位的计数 1 不属短编码**：`D0`/`D1` 是 8086 上唯一合法的编码（`C0`/`C1` 是 80186 新增，8086/8088 上属未定义编码），因此计数为常量 1 时改用 `D0`/`D1`。`cpu 8086` 已对 186 专有形式报能力缺口（`pusha`/`popa`、`ins*`/`outs*`、`enter`/`leave`、`push imm8`、`C0`/`C1` 的立即数移位、`imul` 三操作数），诊断沿用 `instruction '...' requires 80186, which is not enabled by cpu'8086'`。**`0F` 映射级门控与按引入层级标注的数据行 feature 已把 8086/286/386/486/586/P6 的边界门控到助记符级**（TC-010：`cpu 8086` 下整段 `0F` 不可用、`cpu 286` 起可用但 386 专有形式仍拒）——模式侧已无整段缺口：32 位**操作数**（ADR-0020）、32 位**地址**（ADR-0023）与 **`bits 32` 模式本体**（ADR-0024，含 S5b 的 `moffs`/远指针/ 远间接宽度）都已落地。
- **64 位模式下段寄存器的单字节 `push`/`pop` 已拒绝**（ADR-0014）：`push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/`pop ds` 七条报 `instruction 'push' is not available in 64-bit mode`——64 位只剩 `fs`/`gs` 的 `0F A0`/`0F A8`（ADR-0017 起这两个已支持）。`bits 16` 的七个单字节（`06`/`07`/`0E`/`16`/`17`/`1E`/ `1F`）零变化，`push`/`pop` 的 gpr/mem 形式不受影响。
- **短编码在三个模式下都生效**（ADR-0025 D1，作废原「只在 `bits 16`」的取舍）：`bits 32`/`bits 64` 的 `inc ax` → `66 40`、`xchg ax, cx` → `66 91`、`add al, 1` → `04 01`、`test al, 1` → `A8 01`、`shl eax, 1` → `D1 E0`，与 NASM 逐字节一致；唯一例外是长模式的 `inc`/`dec`（`40` 是 REX 前缀，仍 `66 FF C0`）。`xchg` 的 8 位形式没有短编码，`xchg al, bl` 编 `86 D8`（NASM 编 `86 C3`），两条同语义、同为 2 字节。
- 远指针的偏移可以写符号与表达式（ADR-0027）：求值是**绝对地址**（`org` 参与），不做段基折算——`bits 16` + `org 0x7C00` 的 `jmp 0x1000:target`（`target` 在 `0x7C05`）编 `EA 05 7C 00 10`、`target+4` 编 `EA 09 7C 00 10`，与 NASM 3.02 同字节；宽度只随模式（2/4 字节）、与值无关，越界按第二趟的真实值报 `far pointer offset out of 16-bit range`。要段内偏移就自己减段基（`jmp 0x1000:target-0x10000`）。
- **可重定位远指针**（ADR-0229）：`-f omf` 的 `bits 16`/`bits 32` 还接受 `jmp far <sym>` / `call far <sym>`（单操作数、无冒号），段取自符号；`sym` 可以是本文件标签、`extern` 或 `common` 符号。编码仍是 `EA`/`9A` + 偏移（2/4 字节）+ 选择子（2 字节），偏移字段写「符号偏移 + 加数」、选择子写 0；对象层 16 位节写单条 `LOC=3`、32 位节写单条 `LOC=11`（ADR-0229 D3）。组名作目标报 `AS282`，带宽度前缀（`far dword sym`）报 `AS058`，非 OMF 格式仍按常量边界拒绝。
- 段超越与远指针的**刻意偏离 NASM**（ADR-0009 §3 / ADR-0013 §2 / ADR-0027 D2 / ADR-0031 D5）：默认方言只接受方括号外的 `es:[bx]`（`[es:bx]` 报 `segment override must be written outside the brackets`）；
  nasm 方言按 ADR-0084 也接受方括号内写法，但段寄存器须在首位、整条指令最多一个；**64 位模式只认 `fs:`/`gs:`**（`mov rax, fs:[0x28]` → `64 48 8B 04 2528 00 00 00`），`cs:`/`ds:`/`es:`/`ss:` 报
  `segment override 'ds:' has no effect in 64-bit mode (only fs: and gs:are recognized)`——NASM 照编不误，但 SDM 明确这四个段在长模式被忽略，编出去的前缀看着有用实际无效；有显式操作数时不接受前缀语句 `es mov ax, [bx]`（报错指引写 `es:[bx]`）；
  远指针的**段侧写符号报错**（`far pointer segment must be a constant(0..0xFFFF); a label's value is an address, not a segment selector`），而 NASM 直接拿标签的绝对地址当段基编出字节（`jmp start:0x10`
  → `EA 10 00 05 7C`）。`far` 只接受内存操作数、`<seg>:<off>` 与 OMF 下的单个可重定位符号（ADR-0229），其余写法报 `'far' requires a memory operand or a <segment>:<offset> pointer`。段前缀词另有两处偏离：
  `cs stosb`/`cs scasb` **报错**（NASM 静默编 `2E AA`，但 ES 段不可超越、前缀被硬件忽略）；前缀词**不跨行**（NASM 把前缀当字节，`cs` 独占一行再接下一条指令可编；Tatum 报 `'cs' must be followed by an instruction`，且不会产出裸前缀字节）。
- `xchg` 的**寄存器定向**刻意与 NASM 不同（ADR-0030 D3）：两个操作数都是寄存器时，本仓把**第二个**放进 ModRM.reg（`xchg al, bl` → `86 D8`，NASM 是 `86 C3`）。两者同长同义、iced 解码一致，按「简单优先」保留。同理 `rep`/`lock` 与 `0x66`/`0x67` 的位次也不同（见 §9.2 前缀组：`F3 66 A5` vs NASM 的 `66 F3 A5`），改它要重构前缀发射与重定位调整，收益只是字节序相同，故不做（ADR-0030 D4）。
- 宽度前缀（`byte`/`word`/`dword`/`qword`）默认只接受内存操作数；立即数的宽度由形式与值域决定。唯一例外是 `push imm`：裸宽度是**操作数尺寸**，两个方言一致（ADR-0215）——`push word 0x1234` → `66 68 34 12`、`bits 16` 的 `push dword 1` → `66 6A 01`、`bits 64` 的 `push dword` 报 `AS281`；其他助记符的立即数带宽度前缀仍报 `size prefix requires a memory operand`，寄存器操作数同样拒绝。`strict byte/word/dword/qword` 仍是立即数的**字段宽度**；在 `push imm` 的 `68` 上用来钉住字段，值放得进 `int8` 时靠它才能还原字节（`push strict word 1` → `66 68 01 00`，而 `push word 1` 择优成 `66 6A 01`）。
- 描述符类指令的**刻意偏离 NASM**（ADR-0011 §3；NASM 侧属编码缺陷，实测矩阵见 [`tracking/bug-log.md`](../tracking/bug-log.md) BUG-015）：`smsw ax` 发 `0x66`（`66 0F 01 E0`），而 NASM 3.02 漏发、编出的是 `smsw eax`（iced-x86 反汇编可证）；`sldt rax`/`smsw rax` 保留 REX.W（`48 0F 00 C0`/`48 0F 01 E0`），而 NASM 丢掉 REX.W、静默编成 32 位形式。取舍原则是「字节必须表达源码写的操作数宽度」，与 `far`/`word` 的等价性规则无关。
- 80286 系统指令族**已全部可编**（ADR-0026）：`lar`/`lsl`/`arpl` 由数据表承担，其余 13 条（`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`/`smsw`/`lmsw` 与 `sgdt`/`sidt`/`lgdt`/`lidt`/`invlpg`）走手写编码器——后者的宽度词表达的是**结构字节数**（`sgdt tword [bx]`、`invlpg byte [bx]` 合法，`word`/`dword` 报 `operand size mismatch`）。`lar`/`lsl` 的宽度由目的寄存器决定、**源恒 r/m16**：`lar eax, [eax]` 与 `lar eax, word [eax]` 同为 `0F 02 00`，而 `lar eax, dword [eax]` 与源写 32 位寄存器的 `lar eax, ebx` 报错（NASM 3.02 分别静默忽略宽度词、静默按 r/m16 编码）；`bits 64` 的 `lar rax, bx` 保留 REX.W（`48 0F 02 C3`），NASM 漏发。`arpl` 两个操作数恒 16 位、任何模式不发 `66`（`63 CB`），`bits 64` 报 `not available in 64-bit mode`（`63` 在那里是 `MOVSXD`）。`invlpg` 属 80386，`cpu 286` 现在报 `requires i386`（此前静默编出 `0F 01 3F`，BUG-022）。
- 指令编码覆盖常用整数子集（含 `adc`/`sbb`、`movsx`/`movzx`、`imul`、`mul`/`div`/`idiv`、移位与循环移位、`cmovcc`/`setcc`、`xchg`、`bswap`、`bt`/`bts`/`btr`/`btc`、`bsf`/`bsr`、`cbw`/`cwde`/`cdqe`、`cwd`/`cdq`/`cqo` 与无操作数标志指令）、SSE/SSE2 标量、打包浮点、打包整数、SSE3/SSSE3/SSE4 扩展指令、AVX/AVX2 的 VEX 浮点、传送与打包整数子集、半宽/非临时传送、缓存控制指令、字符串指令与串前缀、原子指令、系统信息指令、位计数/CRC/ 字节序、随机数、端口 I/O、系统寄存器与描述符指令及常用 x87 指令；AMD TBM 位操作 9 条（`blcfill`/`blci`/`blcic`/`blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`）与 LWP 的 `llwpcb`/`slwpcb` 已支持（XOP 编码，ADR-0153）；MMX 已支持（70 个助记符，含 SSE/SSE2 追加的 MMX 形式）。AVX/AVX2 仅覆盖上述子集。AVX-512 已支持 EVEX 首批指令（算术与位逻辑、掩码传送、移位与旋转、掩码目标比较/测试、转换、标量舍入、三目逻辑/洗牌/排列、算术扩展与 CD 计数/冲突检测、传送与广播、压缩/扩展与窄化存储、掩码↔向量传送 `vpmovm2*`/`vpmov*2m`、BW 打包整数与移位、DQ 位逻辑/分类/ 抽取插入/范围/全宽 W1 转换）以及掩码寄存器指令（VEX 编码的 `kand`/`kmov`/`kshift`/`ktest` 等），装饰符 `{k}{z}`/`{1toN}`/`{rn-sae}` 等，xmm/ymm 的 EVEX 形式已按 `avx512vl` 门控（标量 `.LIG.` 形式豁免，见 9.3 节）；收窄转换族 `vcvttpd2udq`/`vcvtpd2udq`/`vcvttpd2dq`/`vcvtpd2dq`/`vcvtpd2ps` 已覆盖 EVEX 的三种宽度、内存与 `{1toN}` 广播形式（含 VEX 收窄行 `vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` 的 128 位内存形式）；DQ 族收窄/加宽（`vcvttps2qq`/`vcvtps2qq`/`vcvttps2uqq`/`vcvtps2uqq`/ `vcvtqq2ps`/`vcvtuqq2ps`）与 `vcvtudq2pd`/`vcvtdq2pd` 同样覆盖三宽度 + 内存 + 广播；`vfpclassps`/`vfpclasspd` 补了 `{1toN}` 广播形式。AVX10.2 饱和截断转换 `vcvttpd2{dqs,qqs,udqs,uqqs}`、`vcvttps2{dqs,qqs,udqs,uqqs}` 与标量 `vcvttss/sd2{sis,usis}` 已覆盖 EVEX MAP5 的三种宽度、收窄/加宽的显式 LL、`{1toN}` 广播与 `{sae}`，AVX-512F 的 `vcvtps2udq`/`vcvttps2udq` 同批补齐（ADR-0148）。gather/scatter 已覆盖 `vgatherdps/dpd/qps/qpd`、`vpgatherdd/dq/qd/qq`、`vscatterdps/dpd/qps/qpd`、`vpscatterdd/dq/qd/qq` 共 16 个助记符的三种宽度（VSIB 变址可以是 xmm/ymm/zmm）；掩码 `{k}` 按 NASM 行为可省略（省略时 `EVEX.aaa=0`，SDM 视为非法编码，本实现取与 NASM 字节一致），`{z}` 一律拒绝。舍入/SAE 已按 SDM 权限分类落地：ER 族（`vaddps/pd`、`vsubps/pd`、`vmulps/pd`、`vdivps/pd`、`vsqrtps/pd`、`vscalefps/pd`、`vcvtps2dq`、`vcvtpd2dq`、`vcvtpd2ps`、`vcvtqq2ps`、`vcvtps2qq` 及标量 `vaddss/sd` 等）、SAE 族（`vmaxps/pd`、`vminps/pd`、`vgetexpps/pd`、`vcvttps2dq`、`vcvttpd2dq`、`vcvtps2pd`、`vexp2ps/pd`、`vrcp28ps/pd`、`vrsqrt28ps/pd` 及其标量形式）、以及两者都不接受的 `vrangess/sd`（带 imm8）。AVX512PF 的 16 个预取助记符（`v(gather|scatter)pf(0|1)(dps|dpd|qps|qpd)`）已支持，单内存操作数、LL 恒 512。数据移动与广播的 EVEX 形式已补：`vmovaps/apd/ups/upd` 的载入与存储、`vmovddup/sldup/shdup`、标量 `vmovss/sd`、`vmovd/q`、`vmovntps/pd/dq`、`vbroadcastss/sd`（SD 最小 256 位）。三条实测约束：这些传送类助记符的 EVEX 形式**没有广播**；`vmovd`/`vmovq`/`vmovnt*` **不接受任何装饰符**；`vmovq xmm, xmm` 的 EVEX 用 W1（VEX 版 W0）。打包整数已补 16 个助记符的 EVEX 形式：`vpabsb/w/d`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw`、`vpsubq`、`vpmuldq`、`vpmuludq`、`vpmulld`、`vpmaxsd/ud`、`vpminsd/ud`。三条实测约束：dword 广播按 T4（disp8×4）、qword 广播按 T8 + W1（`vpmuldq`/`vpmuludq`/ `vpsubq`，disp8×8）；BW 类（`vpabsb/w`、`vpmaddwd`、`vpmull*` 的 word 形式、`vpsadbw`）**没有广播**，内存操作数必须整宽（写 `dword`/`word` 报 `operand size mismatch`）；`vpsadbw` 的 EVEX 形式**没有掩码**（SDM 指令列无 `{k1}{z}`）。洗牌/解包与 dword 变量移位已补：`vpshufd/hw/lw`、`vpslldq/rldq`、`vpsrad`（imm8）、`vpermilps/pd`（imm8 与寄存器控制两形态）、`vshufps/pd`、`vunpcklps/hps/lpd/hpd`，以及 `vpsllvd`/`vpsrlvd`/ `vpsravd`（VEX 128/256 + EVEX + 广播）。四条实测约束：`vpslldq`/`vpsrldq` 的 EVEX **没有掩码**；`vpshufhw/lw` 按字操作、**没有广播**（`vpshufd` 有 `m32bcst`）；`vshufps/pd` 与 `vpermil*` 两种形态都支持广播，但 imm8 必须在末位，缺 imm8 时 NASM 报的 "broadcast not permitted" 实为参数个数错误；立即数移位形式（`vpsll/rl/ra`、`vprol/r`）**允许内存与广播**（Op/En FVI），此前只登记了寄存器形式。半宽源扩展传送已补：`vpmovsx`/`vpmovzx` 的 `bw`/`bd`/`bq`/`wd`/`wq`/`dq` 共 12 个助记符 × 三种宽度（源恒为半个目的宽度：bw/wd/dq 系依次接 xmm/xmm/ymm，bd/bq/wq 系依次接 xmm/xmm/xmm）。三条实测约束：这些形式**没有广播**（源元素宽度与目的不同，广播一份填不满目的）；disp8 压缩按**源元素宽度**取元组（bw/wd/dq 系 T8/T16/T32，bd/wq 系 T4/T8/T16，bq 系 T2/T4/T8），拿目的宽度算会全错；ISA 归属只有 `VPMOVSXBW`/`VPMOVZXBW` 要 `avx512bw`，其余十个（含 `VPMOVSXWD`、`VPMOVSXDQ`）只要 `avx512f`。标量比较的 EVEX 形式已补：`vcomiss`/`vucomiss`/`vcomisd`/`vucomisd` 各一行。要点是**结果仍写 EFLAGS，故没有掩码**，但新增了 `{sae}`（SAE 族而非 ER 族，`{rn-sae}` 一族拒绝），且 `{sae}` 要求寄存器源；标量 `.LIG.` 使 xmm 档次豁免 `avx512vl`。低编号寄存器无装饰符时仍走 VEX，字节不变。为此把 `NM` 旗标的语义从「不接受任何装饰符」收窄为「不接受掩码与广播」，舍入/SAE 交由 `ER`/`SAE` 单独声明。标量转换的 EVEX 形式也已补齐：`vcvtss2sd`、`vcvtsd2ss`、`vcvtss2si`/ `vcvttss2si`/`vcvtsd2si`/`vcvttsd2si`（r32/r64 各一）、`vcvtsi2ss`/ `vcvtsi2sd`（寄存器与内存源各二）。注意这一族**舍入权限不统一**：精度保持或纯截断的形式（`vcvtss2sd`、`vcvttss2si`、`vcvttsd2si`）只收裸 `{sae}`；会丢精度的形式（`vcvtsd2ss`、`vcvtss2si`、`vcvtsd2si`、`vcvtsi2ss`、`vcvtsi2sd`）只收 `{rn,rd,ru,rz}-sae`。掩码只出现在 `vcvtss2sd`/`vcvtsd2ss` 的目的上，其余形式（`NM`）不接受掩码与广播。k 目的的比较形态也已补齐：`vcmpps`/`vcmppd`/`vcmpss`/`vcmpsd` 的 EVEX 形式把结果写进**掩码寄存器**（`k1{k2}`），与同助记符的 VEX 形式仅靠目的类型区分（k 与 xmm），共存不歧义。要点：谓词仍是 `imm8`（低 5 位有效，高 3 位保留但两侧都不校验）；`{k2}` 是**合并掩码**，故 `{z}` 一律拒绝；打包形式有广播（ps→`m32bcst`、pd→ `m64bcst`），标量形式没有；`{sae}` 只在 512 位打包与 `.LIG.` 标量上成立且要求寄存器源。本片顺带放宽了独立装饰符组的位置（见 §9.5 的装饰符条目），因为 NASM 把 `{sae}` 写在 imm8 之前。融合乘加（FMA3）已补：`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub` 与 `vfmaddsub`/`vfmsubadd` 的 132/213/231 三种累加顺序，打包 ps/pd 与标量 ss/sd 共 60 个助记符，VEX 128/256 与 EVEX 三宽度同时登记。四条实测约束：`addsub`/`subadd` 两族**没有标量**；**ss/sd 是 ps/pd 的操作码 +1**（`vfmadd132ps:98` 对 `vfmadd132ss:99`），不能按「同形同码」推；打包形式有广播（`m32bcst`/`m64bcst`），标量没有；全族属 ER（`{rn-sae}` 一族，打包仅 512 位、标量 `.LIG.` 不受限，且要求寄存器源）。低编号寄存器无装饰符时仍走 VEX。修掉一处**跨片门控缺陷**：混合 VEX/EVEX 的助记符此前按首个形式的扩展要求做助记符级前置拦截，且形式匹配遇到能力不足即返回，导致 `cpu avx512f` 下编不出任何 EVEX FMA（`avx512f` 的能力闭包父级是 `avx2`、不含 `fma`）。现改为逐形式检查、记缺口继续试，全部形式试完仍无命中才用最靠前的缺口出诊断。F16C 已补：`vcvtph2ps`（半精度→单精度）与 `vcvtps2ph`（反向，`/s` 存储形式 + 末位 imm8），各有 VEX 与 EVEX 三档宽度。五条约束：源/目的宽度**恒差一档**（`xmm←m64`、`ymm←m128`、`zmm←m256`，存储反向），同宽写法两侧都拒；`hvm` 元组按**窄的一侧**取（载入看源、存储看目的），所以 `[rax+8]` 与 `[rax+16]` 会在不同宽度下落在同一个 disp8 上；两族的强制前缀是 **66 而非 F3**；载入侧**没有广播**，`{sae}` 只属 512 位且要求寄存器源；存储的 512 位 `{sae}` 只支持**寄存器目的**（可与掩码并存），内存目的配舍入报错——本实现比 NASM 严格，因为该组合的字节两侧都不可信（NASM 的 disp8 刻度来自未处理分支、iced-x86 判非法）。`vcvtps2ph` 的舍入由 **imm8 低 2 位**选择（bit2 表示改用 MXCSR），不是 `{rn-sae}` 装饰符，越界立即数按 imm8 原样收。注意本实现**没有 oword/yword 尺寸前缀**：128/256 位内存操作数直接写 `[rax]`，宽度由命中的形式决定。AVX10.1/10.2 转换已补（ADR-0136）：`vcvt2ps2phx`（AVX10.1，双源 PS→PH）与 AVX10.2 的 FP8 转换（`vcvthf82ph`、`vcvtph2hf8(s)`、`vcvtph2bf8(s)`、`vcvt2ph2hf8(s)`、`vcvt2ph2bf8(s)`、`vcvtbiasph2hf8(s)`、`vcvtbiasph2bf8(s)`）及饱和整数转换（`vcvt[tt]ph2ibs/iubs`、`vcvt[tt]ps2ibs/iubs`、`vcvt[tt]bf162ibs/iubs`），共 26 个助记符 / 78 个形式。要点：FP8 与 `vcvt2ps2phx` 只允许掩码；饱和转换仅 512 位寄存器形式的非截断 `vcvt*` 收 `{rn-sae}`、截断 `vcvtt*` 收 `{sae}`，BF16 饱和转换两者都不收；内存源带装饰符照旧拒绝。FP8 收窄/加宽的内存宽度由形式决定，写 `[rax]` 即可。`iced-x86` 1.22 尚不能解码这批字节，逐字节判据是 NASM 3.02 与 SDM 字段表。AVX512-BF16 转换与 AVX-NE-CONVERT 已补（ADR-0137）：`vcvtne2ps2bf16`（双源、三操作数）与 `vcvtneps2bf16`（单源、收窄一半）走 EVEX，接受 `{k}{z}` 与 `{1to4}`/`{1to8}`/`{1to16}` 广播，不接受 ER/SAE；`vcvtneps2bf16` 的 LL 决定源宽度（m128/m256/m512），目的宽度随之是 xmm/xmm/ymm。AVX-NE-CONVERT 六条（`vcvtne{e,o}bf162ps`、`vcvtne{e,o}ph2ps`、`vbcstnebf162ps`、`vbcstnesh2ps`）是 VEX 128/256、源只能内存、无掩码/广播/SAE，VEX 无 disp8 压缩；新增能力键 `avxneconvert`，只挂 `sapphirerapids`。NASM 的专有拼写 `vbcstnebf16ps`（SDM 与 iced-x86 均无）不登记。本批字节 iced-x86 1.22 可解码，逐字节用 NASM 3.02 + iced-x86 双判据。AVX10.2 浮点非转换已补（ADR-0138）：BF16 算术与比较 30 个助记符（`vadd/sub/mul/div/max/minbf16`、`vminmaxbf16`、`vsqrtbf16`、`vscalefbf16`、`vgetexp/getmant/rcp/rsqrt/reduce/rndscalebf16`、`vfpclassbf16`、`vcmpbf16`、
  `vcomisbf16` 与 12 条 BF16 FMA）、`vminmaxps/pd/ph/ss/sd/sh`，以及 `vcomxss/sd/sh` 与 `vucomxss/sd/sh`，共 42 个助记符 / 76 个形式，全部门控 `avx10-2`。要点：BF16 收 `{k}{z}` 与 `{1to8}`/`{1to16}`/ `{1to32}` 广播（`m16bcst`），但不收 ER/SAE；VMINMAX 只收裸 `{sae}`，打包形式仅 512 位可带，标量 `.LIG.` 不限，广播不能与 `{sae}` 同用；VCOMX/VUCOMX 是两操作数、无掩码、可带 `{sae}`，`ss` 用 F3、`sd` 用 F2+W、`sh` 用 F3+M5。16 位广播/标量的 disp8 按 SDM 用 2 字节刻度，NASM 3.02 此处用 4 字节刻度（BUG-042），矩阵因此只覆盖零位移。`iced-x86` 1.22 对这批字节仍为 `(bad)`，判据是 NASM 3.02 + SDM 元组规则。AVX10.2 整数 VNNI 与媒体已补（ADR-0139）：VNNI-INT8 六条（`vpdpbssd/ssds/sud/suds/uud/uuds`）、VNNI-INT16 六条（`vpdpwsud/wsuds/wusd/wusds/wuud/wuuds`）与 `vdpphps` 都是 EVEX、收 `{k}{z}` 与 `m32bcst` 广播（`{1to16}`，`T4`），不收 ER/SAE；`avx10vnniint8` 与 `avx10vnniint16` 相互独立、都以 `avx10-2` 为父。`vmpsadbw` 补三行：VEX 128/256（`avx`/`avx2`，无掩码、无广播、无 disp8 压缩）在前，AVX10.2 的 EVEX（`avx10-2`，收 `{k}{z}`、不收广播）在后；xmm/ymm 无掩码时命中 VEX，与 NASM 的默认选择一致。VEX 形式用 NASM 3.02 + iced-x86 双判据，AVX10.2 EVEX 字节 iced-x86 1.22 仍为 `(bad)`。AVX-512 FP16 遗留非转换已补（ADR-0140）：`vcomish`/`vucomish` 为 `LIG.NM.SAE.NP.M5` 两操作数（`xmm,xmm/m16`，`T2`，无掩码，`{sae}` 可选）；`vreduceph`/`vrndscaleph` 为 `NP.0F3A:56/08` 各两行（`TFV` 与 `m16bcst` `T2`），`vreducesh`/`vrndscalesh` 为 `57/0A` 的 `xmm,xmm,xmm/m16,imm8`（三操作数 NDS，TC-256 / ADR-0193），收 `{k}{z}` 但不收 SAE；`vfcmulcsh`/`vfmulcsh`（共轭 F2 / 非共轭 F3，`MAP6:D7`）与 `vfcmulcph`/`vfmulcph`（`D6`，`m32bcst` `{1to16}`）也收 `{k}{z}`，复数乘的广播单位是 32 位（一对 FP16，`T4`）。NASM 的两操作数简写由既有省略操作数路径补齐，不另设数据行；SDM 允许但 NASM 3.02 无法核验的 `{sae}`/`{er}` 未登记。AVX-512 FP16 遗留非转换第二批已补（ADR-0146）：`vgetexpph`（`SAE.66.M6:42` 的 `TFV` + `m16bcst` `T2`）、`vgetexpsh`（`NDS.LIG.SAE.66.M6:43`，按 SDM 三操作数 `xmm,xmm,xmm/m16`）、`vscalefph`（`NDS.ER.66.M6:2C` 两行）、`vscalefsh`（`NDS.LIG.ER.66.M6:2D`）、`vrcpph`/`vrsqrtph`（`66.M6:4C/4E` 各两行）、`vrcpsh`/`vrsqrtsh`（`LIG.66.M6:4D/4F`）、`vfpclassph`（`NP.0F3A:66` 的 `TFV` + `L0/L1/L2` `BC8/16/32` 广播 `T2`）、`vfpclasssh`（`NP.0F3A:67`）与 `vmovsh`（`NDS.LIG.F3.M5:10` 三操作数寄存器、`LIG.F3.M5:10` load、`LIG.F3.M5:11/s` store），共 11 个助记符 / 20 个形式，全部挂既有 `avx512fp16`。要点：这一族的 `vgetexp*`/`vscalef*`/`vrcp*`/`vrsqrt*` 在 **MAP6**（`P0=F6`），与同族算术的 MAP5 不同；`vgetexpph`/`vgetexpsh` 收 `{sae}`（仅 512/标量），`vscalefph`/`vscalefsh` 收 `{rn,rd,ru,rz}-sae`；`vrcp*`/`vrsqrt*` 按 SDM **不收** `{sae}`（NASM 3.02 标量多给，属其自身扩展）；`vfpclassph/sh` 用 NP 前缀，与 `vfpclassps`/`vfpclasspd` 的 66 不同。`vgetexpsh` 与旧 `vgetexpss`/`vgetexpsd` 的两操作数口径不一致见 §9.6 的补记。AVX-512 FP16 收尾补码已补（ADR-0147）：`vgetmantph`（`SAE.NP.0F3A:26` 的 `TFV` + `m16bcst` `T2`）、`vgetmantsh`（`NDS.LIG.SAE.NP.0F3A:27`，按 SDM 三操作数 `xmm,xmm,xmm/m16,imm8`）、`vcmpph`（`NDS.SAE.NP.0F3A:C2` 的 `TFV` + `m16bcst` `T2`）与 `vcmpsh`（`NDS.LIG.SAE.F3.0F3A:C2`），共 4 个助记符 / 6 个形式，全部挂既有 `avx512fp16`。要点：`vgetmant*` 与打包 `vcmpph` 用 **NP** 前缀，只有标量 `vcmpsh` 用 **F3**；`{sae}` 只登记在 512 位打包行与标量行，广播行不带（与 EVEX.b 互斥；非 512 打包形式带 `{sae}` 按既有 AS224 拒收）。HINT_NOP 保留多字节 NOP 族已补齐 0～63（ADR-0141，TC-206 补前半段、TC-209 收尾）：64 个助记符，每个三行 `r16/m16`（`SSE.66.0F`）、`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），固定 `/reg` 由编号映射得到（`hint_nop0` 为 `0F18 /0`，`1`～`7` 为 `0F18 /1`～`/7`，`8`～`15` 为 `0F19 /0`～`/7`，`16`～`23` 为 `0F1A /0`～`/7`，`24`～`31` 为 `0F1B`，`32`～`39` 为 `0F1C`，`40`～`47` 为 `0F1D`，`48`～`55` 为 `0F1E`，`56`～`63` 为 `0F1F`），全部挂空能力键、xref 记 `a`（SDM 明确 NOP 不发起内存操作）；`0F 18 /0` 与 `prefetchnta`、`0F 18 /1`～`/4`、`/6`、`/7` 与其余 prefetch 行共用编码，反汇编按行序把无 66 的内存形判给 prefetch、寄存器形判给本族；`0F 1F /0` 与 SDM 的多字节 `NOP` 同字节，`nop` 仍只认 `90`。NASM 默认内存操作数为 16 位，32/64 位须写 `dword`/`qword`；生成器为容纳名称里的 `_` 放宽了助记符校验，词法层本就支持。XSAVE64 遗留与 MOVRS/PREFETCH 访存小族已补（ADR-0142）：`xsaveopt64`/`xsavec64`/`xsaves64`/`xrstors64` 是既有 `xsave` 键下多一条 REX.W 的 `m` 形式；`prefetchit0`/`prefetchit1` 挂新键 `prefetchi`，`prefetchrst2` 与 `movrs` 挂新键 `movrs`，三条预取的操作数仍是 `m`（xref `a`）。`movrs` 有四种宽度：8 位用独立 opcode `0F38:8A`，16/32/64 位用 `0F38:8B` 配 `66`/无/`REX.W`；生成器要求 `/r` 的首操作数写纯寄存器类型（`r8,m8` 等），反汇编按类型词显式渲染 `byte`/`word`/`dword`/`qword`。AVX-VNNI 的 VEX 族已补（ADR-0144）：手册 F.1.79～F.1.81 的 16 个助记符（`vpdpbusd`/`vpdpbusds`、`vpdpwssd`/`vpdpwssds`、`vpdpbssd`/`vpdpbssds`、`vpdpbsud`/`vpdpbsuds`、`vpdpbuud`/`vpdpbuuds`、`vpdpwsud`/`vpdpwsuds`、`vpdpwusd`/`vpdpwusds`、`vpdpwuud`/`vpdpwuuds`）各一行 `vx,vx,vx/mvx`，`vx` + VEX.L 同时覆盖 128/256 位；无掩码、无广播、无 ER/SAE。VEX 行排在既有 EVEX 行之后：默认仍得 EVEX 字节，显式 `{vex}`（ADR-0143）才取 VEX；只开 `cpu avxvnni`/`avxvnniint8`/`avxvnniint16` 也会因 EVEX 门控不成立而取 VEX。三键互斥于对应 EVEX 键，基础 VNNI 挂 `avxvnni`，INT8 六条挂 `avxvnniint8`，INT16 六条挂 `avxvnniint16`。零扩展部分向量拷贝已补（ADR-0145）：NASM 手册 F.1.114 的四个形态各一行——`vmovd xmm,xmm`（`EVEX.NM.F3.0F:7E/r`）、`vmovw xmm,xmm`（`EVEX.NM.F3.M5:6E/r`）、`vmovw xmm,r16/m16`（`EVEX.66.M5:6E/r`，加载方向可带 `{k}{z}`）与 `vmovw r16/m16,xmm`（`EVEX.NM.66.M5:7E/s`），全部挂现有 `avx10-2` 键，目的为固定 xmm、元素元组 `T4`/`T2`。向量源靠 pp=F3 与既有 r/m 源的 EVEX(66) 行区分，默认 VEX 短形与 `cpu all` 下高寄存器的 EVEX(66) 字节不变；`vmovd` 与 `vmovw` 的向量-向量、存储三行仍不收掩码与广播；F.1.103 的 `vmovw xmm{k}{z},r16/m16` 已由 ADR-0150 覆盖，存储与向量-向量方向 NASM 均报 `mask not permitted`。AES-NI 与 VAES 已补：传统 `aesenc`/`aesenclast`/`aesdec`/`aesdeclast`/ `aesimc`/`aeskeygenassist` 六条是 **66 前缀的 SSE 形式**（0F38 DC..DF、DB 与 0F3A DF + imm8），要求 `aes`；`vaesenc`/`vaesenclast`/`vaesdec`/ `vaesdeclast` 是 NDS 三操作数的 VEX 128/256 与 EVEX 三宽度，`vaesimc`/`vaeskeygenassist` **只有 VEX.128**（vvvv 为保留值，没有 256 位与 EVEX 形式）。四条实测约束：VAES 是独立的 CPUID 特性，硬件上蕴含 AVX 与 AES-NI，故 `cpu vaes` 同时点亮三位，而 `cpu aes` 只能编传统六条、`cpu avx` 一条 VAES 也编不出；EVEX 形式虽占 4 字节前缀但**不接受任何装饰符**（无 `{k}{z}`/广播/SAE，NASM 报 `mask not permitted`、iced-x86 报不支持 opmask），写成 `does not accept mask or broadcast decorators`；512 位内存源按 **TFV** 压缩 disp8（64 字节刻度，`[rax±64]` 走 disp8、±65 退 disp32）；128/256 位的 EVEX 只能由 `xmm16`–`xmm31`/`ymm16`–`ymm31` 触发，低编号寄存器先命中 VEX 行。与 NASM 的两处既有语法差异同样适用：NASM 收 NDS 两操作数简写（`vaesenc xmm1, xmm2`），本实现要求写全三个操作数；`aeskeygenassist` 的 imm8 越界（如 256）本实现报错，NASM 按字节截断。BMI2 已补：`pdep`/`pext`/`mulx`/`rorx`/`bzhi`/`sarx`/`shlx`/`shrx` 八条，各 32/64 位一形式（**没有 16 位形式**）。两种操作数顺序并存：`pdep`/`pext`/`mulx` 是 `dest, vvvv源, rm源`；`bzhi`/`sarx`/`shlx`/ `shrx` 是 `dest, rm源, vvvv源`——第三操作数进 vvvv、ModRM.rm 因此前移一位，编码规格新增 `NDS3` 角色。四条实测约束：`rorx` 没有 vvvv（保留值），imm8 是**真值**（0..255，`-1` 按 0xFF 收，256 报错），不是移位计数掩码；`bzhi`/`sarx`/`shlx`/`shrx` 四条 NDS3 的强制前缀各不相同（bzhi=NP、sarx=F3、shlx=66、shrx=F2），只有 `pdep`/`mulx` 是 F2、`pext` 是 F3，不能按「同族同前缀」推；三操作数必须等宽；vvvv 位置只收寄存器，内存只能落在 rm（`pdep eax, [rax], ecx` 报错）。`cpu bmi2` 蕴含 `bmi1`（`cpus.dat` 的父级链），反之不成立。BMI1 已补（`tzcnt` 原本就有、以 legacy `F3 0F BC` 形式存在）：`andn`、`bextr`、`blsi`、`blsmsk`、`blsr` 五条 **VEX、LZ、pp=NP**，各 32/64 位一形式。三条易错点：`andn` 是 `dest, vvvv源, rm源`（NDS）；`bextr` 是 `dest, rm源, vvvv源`（NDS3，与 `bzhi` 同族）；`blsi`/ `blsmsk`/`blsr` 是 **NDD**——目的写进 vvvv，ModRM.reg 是固定扩展 `/3`、`/2`、`/1`（三者操作码同为 F3）。`cpu bmi2` 蕴含 `bmi1`，故 `cpu bmi2` 也能编这五条。PCLMULQDQ 已补：`pclmulqdq` 是 legacy `66 0F3A 44` + imm8；`vpclmulqdq` 是 VEX NDS 三操作数 + imm8 的 128/256 两档（`C4 E3 71 44 /r ib`）；512 位 EVEX 形式（`zmm` 目的，`EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`，NASM `62 f3 6d 48 44 cb 11`）由 TC-135 补齐，需 `cpu vpclmulqdq` 与 `avx512f`（Ice Lake 起）。EVEX 行标 `NM`：掩码/归零与广播均被拒，与 NASM 3.02 口径一致。SHA 已补七条：`sha1msg1`/`sha1msg2`/`sha1nexte`/
  `sha256msg1`/`sha256msg2`/`sha256rnds2`（`NP 0F38 C8..CD`）与 `sha1rnds4`（`NP 0F3A CC` + imm8）。整族**没有前缀**（NP）、**没有 VEX/EVEX 形式**、没有 16 位形式；`sha256rnds2` 的隐含 `xmm0` 操作数不在语法层体现（与 NASM 一致，只写两个显式操作数）。ADX 已补：`adcx`（`66 0F38 F6`）与 `adox`（`F3 0F38 F6`）同操作码，**只有 32/64 位两种宽度**——没有 16 位形式，故不像 `popcnt` 那样需要 `F3+66` 的 16 位变体。系统/特权与虚拟化已补（`vmx`、`cet`、`fsgsbase` 三个键）：无操作数的 `sysret`/`clac`/`stac`/`icebp`/`int1`/`vmcall`/`vmlaunch`/`vmresume`/ `vmxoff`/`vmfunc`/`endbr32`/`endbr64`/`saveprevssp`/`setssbsy` 都是**多字节 FIXED 行**（如 `FIXED.F30F1EFA`）；`icebp` 与 `int1` 是同一个操作码 `F1` 的两个名字，两条都收。带操作数的一组：`xsave`/`xsave64`/ `xrstor`/`xrstor64`/`xsaveopt`/`xsavec`/`xsaves`/`xrstors` 是 `0F AE`/ `0F C7` 的 `/N` 形式、操作数用不限宽的 `m`（状态区大小由 XCR0 决定，`xsave64` 只多一个 REX.W）；`rdfsbase`/`rdgsbase`/`wrfsbase`/`wrgsbase` 是 `F3 0F AE /0../3`，r32/r64 两种宽度各一行；`clflushopt`/`clwb`（`66 0F AE /7`、`/6`）的门控粒度借用了 `sse2`（与 `clflush` 同族，差异在 CPUID 位而不在可编码形式）；`prefetchw`/`prefetchwt1`（`0F 0D /1`、`/2`）自 ADR-0044 起各挂独立特征位；VMX 的 `vmread` 目的在 **rm**（`/s`）、`vmwrite` 目的在 **reg**（`/r`）——写反后字节仍合法、只是读写方向相反；CET 的 `rdssp*`/`incssp*` 目的在 rm，`wrss*`/`wruss*` 是 `m,r` 的 `/s` 且 q 变体只差 REX.W。`sysretq` **刻意不登记**：助记符名以 SDM 为准，SYSRET 只有 `sysret` 一个名字（`sysretq` 是 GAS/AT&T 侧的自造名），与 `tr0`/ `cr1`/`cr5` 一类寄存器名同一判据。**NASM 只是逐字节对拍的基线，不是命名标准**——它在整件事里只能作为「改名不会与基线冲突」的旁证。SSE4a 已补（AMD 扩展）：`movntss`/`movntsd`（流式存储）与 `extrq`/`insertq`（位段抽取/插入），四条都是传统 SSE 编码，**没有 VEX/EVEX、没有 16 位形式、没有内存源形式**。`movntss` 只收 `dword` 内存目的、`movntsd` 只收 `qword`（宽度写错报 `operand size mismatch`）。`extrq`/`insertq` 各有两形态：寄存器形式（`extrq xmm1, xmm2`，66/F2 `0F 79`）与双立即数形式（`extrq xmm1, 3, 2`、`insertq xmm1, xmm2, 3, 2`，`0F 78`）。双立即数形式的 ModRM 角色不同：`extrq` 是固定 `/0` + 唯一 xmm 在 rm，`insertq` 是 reg=目的、rm=源——把 `extrq` 写成 `/r` 会编出 `66 0F 78 C9`（xmm1 同时进 reg 与 rm）这类错字节。两个 imm8 按书写顺序紧跟 ModRM，各占 1 字节（编码规格新增 `+ib2` 后缀）；值域 0..255，越界报错（NASM 按字节截断）。xmm8–xmm15 走 REX 扩展，xmm16 起报错（无 EVEX 回退）。`sse4a` 与 `sse4.1`/`sse4.2` 同挂 `sse3`，是**兄弟而非父子**：`cpu sse4.1`/`sse4.2` 编不出这四条，需要 `cpu sse4a` 或 AMD 型号（如 `k10`、`zen4`）。MMX 已补（D6）：`mm0`–`mm7` 是独立寄存器类，覆盖 MMX 原始集与 SSE/SSE2 追加的 MMX 形式（`psadbw`、`pshufw`、`pextrw`/`pinsrw`/ `pmovmskb`、`pavg*`、`pmin*`/`pmax*`、`pmulhuw`、`pmuludq`、`cvtpi2*`/`cvt*p2pi`、`movq2dq`/`movdq2q`），共 70 个助记符。全部是 `NP 0F` 编码：**没有强制前缀、没有 VEX/EVEX**。mm 只有 3 位编码（0..7）、没有 REX 扩展位，但内存基址仍可用 r8–r15（`paddb mm7, [r8]` → `41 0F FC 38`）。`movd`/`movq` 的 GPR 方向是存储形式（`movd eax, mm3` → `0F 7E D8`），64 位 GPR 必须写 `movq`（`movd mm0, rax` 报错；NASM 会把它当 `movq` 收下）。`pextrw`/ `pmovmskb` 的 GPR 在 ModRM.reg、mm 在 rm，`pinsrw` 相反。立即数移位的组号与 xmm 版一致（`psll*` 是 `/6`、`psra*` 是 `/4`、`psrl*` 是 `/2`）。内存操作数固定 64 位，显式 `dword`/`word` 报 `operand size mismatch`。`mm` 与掩码寄存器 `k` 同处「宽度 0 / 编码 0..7」的域，靠寄存器标志区分：`kmovb k1, mm0` 与 `kmovb mm0, k1` 两个方向都报错。门控：MMX 原始集要 `mmx`，`psadbw`/`pshufw`/`pavg*` 等要 `sse`，`pmuludq`/`movq2dq`/ `cvt*pd2pi` 等要 `sse2`。注意 `cpus.dat` 的 `mmx` 是独立键（父级 `-`，不在 sse 台阶上），所以 `cpu sse2` 单独编不出 `paddb mm0, mm1`，要用 `cpu mmx` 或含该位的型号（`core2`、`haswell`、`zen4`）。x87 环境/状态块与条件移动已补（TC-047）：`fldenv`/`fstenv`/`fnstenv`/ `frstor`/`fsave`/`fnsave` 六条是 `X87` 的 `/m` 形式（`D9`/`DD` 的 `/4` 与 `/6`），操作数用**不限宽的 `m`** 而不是 `m16!` 一族——环境块 14/28 字节、状态块 94/108 字节，尺寸随操作数尺寸变化，不是数值宽度，源码也不写宽度前缀（NASM 同样）。`fstenv`/`fsave` 带 WAIT（`9B`），`fn` 开头的是无等待形式。`fcmovb`/`fcmove`/`fcmovbe`/`fcmovu` 与四个 `n` 变体是 `DA`/`DB` + `C0+st(i)`，**条件码在 ModRM 低 3 位**（`C0`=b、`C8`=e、`D0`=be、`D8`=u，`DB` 为取反组），首操作数恒为 `st(0)`。同一批补了 `fxsave`/`fxrstor`/`fxsave64`/`fxrstor64`（`0F AE /0`、`/1`，64 位变体只差 REX.W）与 `ldmxcsr`/`stmxcsr`（`/2`、`/3`），门控用新的 `fxsr` 键（CPUID.01H:EDX.FXSR 与 SSE 位不是一回事：`k6-2` 没有、`athlon` 有）。**顺带修掉一个静默错码**：传统 SSE 行的 `.W.` 就是 REX.W，而 16/32 位模式没有 REX，`build_rex` 会把这一位静默丢掉——`fxsave64 [eax]` 于是编出与 `fxsave [eax]` 相同的字节且不报错。现在这类形式在**匹配阶段**就按模式排除，报 `instruction 'fxsave64' is not available in 32-bit mode`（改动只在 kind=1；VEX/EVEX 的 W 位在 32 位模式下合法，不受影响）。AVX-512 补口（TC-048）：新登记 24 个助记符——广播 `vpbroadcastb`/ `vpbroadcastw`、压缩/扩展 `vpcompressd`/`vpcompressq`/`vpexpandd`/ `vpexpandq`、`vp2intersectd`/`vp2intersectq`、`vpmadd52luq`/ `vpmadd52huq`、`vpmultishiftqb`、`vdbpsadbw`，以及标量算术组 `vscalefss`/`vscalefsd`、`vgetexpss`/`vgetexpsd`、`vreduceps`/`vreducepd`/ `vreducess`/`vreducesd`、`vrndscaleps`/`vrndscalepd`/`vrndscaless`/ `vrndscalesd`。三条结论值得记：① 广播族**先 VEX 后 EVEX**（表序即优先级）——xmm/ymm 目的在 AVX2 就有 5 字节的 VEX 编码，写成 EVEX 会多 1 字节；`vpbroadcastd`/`vpbroadcastq` 原本只有 EVEX 行，这次顺带补了 VEX 行。GPR 源（`…r32`/`…r64`）只有 EVEX 形式。② `vpcompress*` 的目的操作数在 **ModRM.rm**（源在 reg），寄存器形式也一样——`8B C8` 是 `vpcompressd zmm0, zmm1`；`vpexpand*` 相反，是 `/r`。两者元组都按元素缩放（T4/T8），不是 TFV。③ 标量组里 `vscalefss`/`vscalefsd`、`vgetexpss`/`vgetexpsd` 与 `vreduce*`/`vrndscale*` 都是三操作数 NDS（vvvv=op1）。`vgetexpss`/`vgetexpsd` 曾按两操作数（vvvv=1111）登记，与 SDM/NASM 的三操作数写法不符；**2026-12-02 由 ADR-0192 修正为三操作数 NDS，旧两操作数写法改为拒收**。`vreduce*`/`vrndscale*` 的标量形式同样曾按两操作数登记，**2026-12-02 由 ADR-0193 修正为四操作数（目的、源 1、源 2/内存、imm8）**，默认方言的旧三操作数写法改为拒收；NASM 的「目的兼中位」简写保留，展开后 vvvv=目的，字节与 NASM 相同。`vgetmant*`/`vgetexpsh` 的简写 NASM 拒绝，数据行标 `NOOPT` 关闭该展开。`vgetexpsh` 的三操作数口径由 ADR-0146 登记，本批只补 `NOOPT`。`vreduce*`/`vrndscale*` 在 **0F3A** 映射（带 imm8），不是 0F38。`vp2intersectd/q` 的两个 k 目的是 k1 与 k1+1（第二个隐含），数据行只写第一个。**同时修掉一个更早的静默错码**：EVEX 形式此前在 16/32 位模式下照发不误（`bits 32` 下 `vaesenc zmm1, zmm2, zmm3` 编出 `62 …`，而 0x62 在 32 位模式是 BOUND 的操作码，实机必然 #UD）。现在 EVEX 形式在匹配阶段按模式排除，报 `instruction 'vpcompressd' is not available in 32-bit mode`。3DNow! 已补齐（TC-049）：24 条算术 + `femms` + `prefetch`。这一族的编码形状是全库独一份——`0F 0F /r` 的 `0F 0F` 本身不是指令，ModRM 的 reg/rm 是常规的「`mm` 目的 / `mm` 或 `m64` 源」，真正决定做加法还是乘法的是 ModRM（含 SIB/disp）**之后**的那个 imm8（AMD 叫 opcode suffix）：`pfadd mm1, mm2` = `0F 0F CA 9E`、`pfmul mm1, mm2` = `0F 0F CA B4`、`pfadd mm1, qword [rax+8]` = `0F 0F 48 08 9E`。后缀是**编码细节、用户不写**，因此字面上看数据行是 `pfadd mm,mm/m64 3DNOW.9E/r`——这是新加的第十种编码种类（ADR-0043）。`femms` 不属这一族（`0F 0E`，无 ModRM 无后缀），`prefetch` 也不属（AMD 的 `0F 0D /0`，与 `prefetchw` 同组），两者走既有种类。门控统一用 `amd3dnow`——`0F 0D /0` 是 AMD 在 K6-2 一代随 3DNow! 引入的、Intel 至今没有这个编码。同组号的 `/1`（`prefetchw`）与 `/2`（`prefetchwt1`）并不随 3DNow! 提供（Intel 的 Broadwell 起有前者、只有 KNL 有后者），自 ADR-0044 起各挂独立特征位，不再借用 `sse`。`pmulhrw` 是唯一没有 NASM 对拍的一条：NASM 3.02 已不认这个助记符，字节由 iced-x86 回读确认——助记符集合以 AMD APM 为准，NASM 只是逐字节对拍的基线。GFNI 已补三条（TC-051）：`gf2p8mulb`（`66 0F38 CF`）与 `gf2p8affineqb`/`gf2p8affineinvqb`（`66 0F3A CE`/`CF` + imm8），加 `v` 前缀的 VEX 128/256 与 EVEX 三宽度，共 9 行。三条实测约束：① `v` 形式都是**三操作数 NDS**（vvvv 是第一个源），与 NASM 的 `vgf2p8mulb xmm1, xmm2, xmm3` 一致；两条 `affine*` 的 **VEX.W 恒为 1**、`mulb` 恒为 0——这里的 W 是操作码的一部分而不是 REX.W，传统 SSE 形式根本没有该字段，故 `bits 32` 下三条传统形式照常可用。② EVEX 形式**接受 `{k}{z}`**（与 VAES 的 `NM` 相反）、没有广播，内存源按 **TFV** 压缩 disp8（`[rax+64]` 走 disp8、`[rax+65]` 退 disp32）。③ 128/256 位的 EVEX 需要 `avx512vl`，由编码器自动追加，数据行只写 `avx512f`；低编号寄存器不带装饰符时仍先命中 VEX 行（5 字节对 6 字节）。`cpu gfni` 只点亮 GFNI 一位（父级 `avx`），512 位形式另需 `avx512f`。至此 TC-044 建立的「缺口助记符」清点归零（只余刻意不登记的 `sysretq`；`vgetexpss`/`vgetexpsd` 的三操作数写法已由 ADR-0192 收口，`vgetexpsh` 按 ADR-0146 收三操作数）。`cpu` 只能检查已实现指令的扩展要求，未实现的扩展指令仍报 `unsupported instruction`。
- 浮点字面量只作为 `float`/`double` 的初始化原子（可带一元符号）；不支持在表达式中对浮点值做算术。
- elf64 目标文件（P9）限制：跨节标签差、extern 参与的差、`sym1 + sym2`、非 mov 指令立即数引用符号、基址/变址寄存器 + 符号位移、nobits 节内数据伪指令与指令（`resb`/`align` 除外，报 `cannot emit data in nobits section '<name>'`）均报错；`float`/`double` 与指令 imm8 含符号引用报错；不生成 GOT/PLT 节，符号 `st_size` 恒 0（`type` 只标类型不算大小），字符串表不去重；无 common/TLS。相关设计见 [`docs/design-object-files.md`](design-object-files.md)。
- win64 / macho64 目标文件沿用上一条的全部限制，另加各自的信号：COFF 无 8/16 位重定位；Mach-O 无 8/16 位重定位、无 32 位绝对寻址，且节名（`__` 前缀 + 原名）超过 15 字符报错。

### 9.7 TLS 节与 `wrt ..tpoff`（ADR-0283 D4/D5）

- ELF64 目标输出中，`.tdata` 与 `.tbss` 默认带 `SHF_ALLOC | SHF_WRITE | SHF_TLS`（`0x403`），
  默认对齐 8；`.tbss` 为 `nobits`。定义在这两个节中的符号类型为 `STT_TLS`（`LANG_SYM_TLS`）。
- 在 `--syntax=nasm` 且 ELF64 目标输出下，`expr wrt ..tpoff` 生成 `R_X86_64_TPOFF32`（4 字节
  非 PC 字段，加数为符号值），用于本地执行线程局部寻址，如 `mov eax, [fs:sym wrt ..tpoff]`；
  宽度或 PC 相对误用报 `AS256`，非 ELF64 格式（含 ELF32）报 `AS020`。

## 10. 与现有实现的差异

| 现有实现 | 本规范 |
| --- | --- |
| `%` 指令前缀 | `#`，可配置 |
| 行透传与字节恒等 | 全解析 + 语句 IR |
| `%macro` / `%endmacro` | `#macro { }` |
| `%if` / `%else` / `%endif` | `#if (cond) { } #elseif #else` |
| `%ifdef` 一族 | `defined()` / `is_macro()` |
| `%rep` / `%endrep` | `#repeat (n)` / `#for` |
| `%assign` | `#var` + 赋值 |
| `%%name`、`%local` | 显式 `#local`（块作用域） |
| `%rotate`、`%00`、`%?` 等 | **不纳入**（ADR-0049）：`#for` 覆盖 `%rotate` 的主用法；`%00`/`%?` 依赖 `%+` 与 `%imacro`，lang 都没有 |
| `%+` 类记号拼接 | **不纳入**（ADR-0049）：没有通用拼接运算符；标识符合成由作用域受限的 `#ident(...)` / `#sym(...)` 形式提供（ADR-0261，§4.8），它们只拼接标识符与非负整数字面量部件 |
| 字符串宏指令 | **不纳入**（ADR-0049）：宏层没有 `%defstr` / `%strcat` / `%substr` 一族；编译期字符串值与 `+` / `str()` / `hex()` / `strlen()` / `substr()` 内建取代它们（ADR-0261，§4.2.1） |

## 11. 未决事项

本节 lang 前端语法范围内暂无未决事项。转义序列、字符常量、`$`、`align` 与 `res*` 已在第 2.4、4.2.1 与 9.2 节定案。第 10 节表中的对齐项已全部定案：`%rotate`、`%00`、`%?`、字符串宏指令与通用 `%+` 类记号拼接均按 ADR-0049 **不纳入**，依据是该能力在 lang 里已有等价机制（`#for`、`#local`）或缺少前提机制（`%+` 记号拼接、`%imacro` 的大小写不敏感匹配）。标识符合成与编译期字符串由取代 ADR-0244 的 ADR-0261 定案：`#ident(...)` / `#sym(...)`（§4.8）与 `LVAL_STR` 值类型及其运算符与内建（§4.2.1）都是语言的一部分。要重开须新提案并新开 ADR。
