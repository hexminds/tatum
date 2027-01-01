---
title: Tatum Language Syntax Specification v0.1
doc_id: SYNTAX
version: 1.135
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# Tatum Language Syntax Specification v0.1

> **Audience**: developers, testers, AI agents (mandatory constraints in [`AGENTS.md`](../AGENTS.md)).
>
> Status: Accepted; the lexer (`src/lang_lexer.c`), parser (`src/lang_ast.c`, `src/lang_parser.c`), executor (`src/lang_exec.c`, `src/lang_ir.c`, `src/lang_run.c`), assembler (`src/lang_asm.c`, `src/lang_symbol.c`), instruction encoding for a common x86-64 integer subset, and CLI integration have been implemented.
>
> This document specifies the native `tatum` dialect (`--syntax=tatum`, the default; ADR-0260). `--syntax` also selects the compatible dialects `nasm` (`%` text preprocessor), `masm`, and `asm86` (MASM text preprocessor); see [`docs/design-frontends.md`](design-frontends.md) and [`docs/keywords.md`](keywords.md). Under `tatum`, input is lexed, `#` meta-statements are expanded hygienically, and statements assemble to flat binary by default. `-E/--preprocess` writes the expanded pure-assembly text, and `--emit-asm` outputs normalized statement IR text (a diagnostic dump). `--syntax=nasm|masm|asm86` runs the dialect's text preprocessor before assembly (or alone with `-E`); `--no-preprocess` assembles pre-expanded text.
>
> This document records only decisions that have been made. Undecided items are collected in section 11 and marked `TBD`; implementations must not choose on their own.

## 1. Design Goals

- Modern, concise, human-readable, and not constrained by MASM/NASM traditional syntax.
- Fully parsed statement model: the entire source is lexed and parsed before execution. Give up line pass-through and byte identity.
- Explicit semantics over implicit behavior; consistency across language features.
- No requirement for compatibility with the existing `%` prefix syntax.

## 2. Lexing

### 2.1 Meta-Statements and Macro Calls

- Meta-statements use a configurable prefix, default `#`.
- Macro calls are bare identifiers with no prefix.
- The prefix affects only recognition of meta-statements and does not change macro call spelling.

### 2.2 Statement Boundaries

- A newline ends a statement.
- `;` only separates multiple statements on the same line; `;` is no longer a comment.
- Comments:
  - `//` line comment, running to end of line;
  - `/* ... */` block comment, non-nesting and may span lines.
- Documentation comments (ADR-0253, native `tatum` dialect only): `/** ... */` block and `///` line forms are discarded from the token stream like ordinary comments, but their spans are recorded in a side channel for `--emit-doc`. They do not affect statement boundaries, diagnostics or emitted bytes.
- Comments count as whitespace for lexing: newlines inside a block comment do not end a statement.
- The lexer uses a single depth counter d to decide whether a newline ends a statement: `(` and `[` unconditionally increment d; `)` and `]` decrement d only when d > 0 (d never goes negative and this is not an error; the closing bracket still produces a token). Both bracket kinds **share one** counter, so `(]` cancels out.
- A newline produces a statement-boundary token only when d == 0; `{}` does not participate in the count, so a newline inside a block still ends a statement.

### 2.3 Line Continuation

- Only newlines inside `()` and `[]` **do not** end a statement.
- `{}` is a statement block; newlines inside it still end a statement.
- No backslash continuation; newlines inside `()`/`[]` already cover expression layout needs.

```text
#for (i in 0..
        7) { }          // legal: a newline inside () does not end the statement
```

### 2.4 Identifiers and Literals

- Identifiers: `[A-Za-z_][A-Za-z0-9_]*`, ASCII only.
- Multi-character operators: `..` (range), `...` (variadic suffix), `::` (static namespace qualifier, tokenized as a single `SCOPE` token ahead of single `:`), `<<` `>>` `<=` `>=` `==` `!=` `<>` `&&` `||`, matched longest-first with `...` taking priority over `..`. `=` and `<>` are NASM's "equal / not equal" spellings (ADR-0075 D7), synonymous with `==` `!=`; both expression paths (preprocessor and lang) recognize them and both `--syntax` settings accept them.
- **The `..` boundary (resolved at the lexer layer)**: `..`-prefixed identifiers other than hygienic labels (`..@N.name`) — namely NASM's `..start` and reserved `wrt` names `..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` / `..tpoff` — are scoped to `--syntax=nasm`. In native `tatum` (and other non-NASM dialects), ordinary identifiers cannot start with `@`, so the lexer (`src/lang_lexer.c`) dispatches `lx.nasm ? is_nasm_id_start(lx.p[2]) : lx.p[2] == '@'`. Only `..@` is scanned as a single identifier; every other `..` lexes directly as the range operator, resolving `0..n`, `n..m`, `(a+1)..n`, `0..(n)`, and `0 ..n` purely at the lexer layer with no parser splitting (`src/lang_parser.c` unchanged; TC-502).
- Numeric literals:
  - Decimal, such as `123`;
  - Hex `0x`/`0X`, binary `0b`/`0B`, octal `0o`/`0O`, such as `0x1F`, `0b1010`, `0o17`; at least one valid digit must follow the base prefix, otherwise it is an invalid numeric literal (such as `0x`, `0b2`, `0o8`);
  - Broadcast decorator: a decimal integer may carry a `1toN` suffix (`(t|T)(o|O) digits`, such as `1to16`), collected as a **single** numeric token for AVX-512 decorators such as `{1to16}` to recognize during operand parsing (see 9.5);
  - No `_` separator and no `$` prefix (`$` is the current-position punctuation token);
  - An identifier character immediately after a number (such as `12ab`, `0x1G`, `1_000`) is an invalid numeric literal;
  - Floating-point literal: `decimal-integer [toN broadcast-part] ['.' digits] [e/E [sign] digits]` (the last two groups are optional but at least one must appear; `1.5`, `1e3`, `2.5E-4`, and a fractional/exponent part may follow a broadcast part, as in `1to16.5`); legal in `float`/`double` data pseudo-ops (see 9.2), in `dd`/`dq`/`dt`/`do` initializers under `--syntax=tatum` (ADR-0278 D1), and as a compile-time float value in the `tatum` macro layer (4.2.1/8.3); an error elsewhere.
- String literals (ADR-0069):
  - All three quote forms are byte strings: single `'...'`, double `"..."`, backquoted `` `...` ``. The first two **process no escapes** — `'a\nb'` and `"a\nb"` are both four bytes, and the backslash in `db "C:\path"` is preserved verbatim; backquotes process escapes (next item). None of the three supports doubling escapes: `'it''s'` means "`'it'` followed by `'s'`", with the second string unterminated, a lexical error (same as NASM).
  - Backquote escape set: `\\`, `\'`, `\"`, `\?`, and backslash followed by a backquote; the eight control characters `\a` `\b` `\e` `\f` `\n` `\r` `\t` `\v`; octal `\NNN` (1–3 digits, truncated to low 8 bits, `\400` = 0); `\xH` / `\xHH` (1–2 hex digits); `\uHHHH` (1–4 digits) and `\UHHHHHHHH` (1–8 digits), with code points encoded as 1–4 bytes of UTF-8.
  - Strict exceptions for backquote escapes (NASM passes silently, here an error): unknown escapes (`\q` in a backquoted string), zero-digit numeric escapes (`\x` with no hex digits), surrogate code points (`\uD800`), and code points above `0x10FFFF`.
  - As operands of data pseudo-ops they are emitted byte by byte (see 9.2); in other expression positions they are treated as **multi-byte character constants**: 1..8 bytes packed little-endian into an integer (`'ab'` = 0x6261), with more than 8 bytes reporting `character constant too long (max 8 bytes)`. Character constants accept single quotes and backquotes; double quotes remain for data strings only (ADR-0069 D3).
  - They may not span lines; an unterminated string reports `unterminated string literal`.
  - The lexer preserves raw text (including quotes); decoding happens at evaluation/assembly time. `%strlen` / `%substr` / `%str` / `%deftok` and `db` share one decoder (`src/quote.c`, ADR-0069 D4), so `%strlen` on backquoted `a\x41` and `db` on the same string both count 2 bytes.
  - An empty character constant (`''`, or an empty pair of backquotes) reports `empty character constant`.

### 2.5 Lexical Automaton (Formal DFA)

The lexer (`src/lang_lexer.c`) is equivalent to the following **single-counter deterministic automaton**. The state table and δ transition table in this section are generated from the single source `tools/lexer-dfa.json` (`tools/gen_lexer_dfa.py`); the website demo and differential tests share the same data and never drift.

**Formal definition.** M = (Q, Σ, δ, q₀), where:

- Q is the finite state set (see state table); it also carries an integer **depth counter d** (initially 0), the only unbounded component — `()`/`[]` nesting is unbounded, so M is a one-counter automaton rather than a pure DFA, and a full configuration is (q, d).
- Σ is the input alphabet; transitions are given by **character classes** (see δ table). `\r\n` is treated as a single newline symbol (consuming two characters), a lone `\r` behaves like `\n`; a UTF-8 BOM at the start is skipped.
- In the δ table, **transition array order is dispatch priority** (first match wins within a state); some transitions have ≤1-character lookahead (a decimal point must be followed by a digit to enter the fractional part) — a notational convenience, with an equivalent all-consuming automaton always existing.
- Token emission is Mealy-style: actions attached to transitions (emit `IDENT`/`NUMBER`/…, update d, or report an error). A "no-consume" transition means fall back to START and redispatch the current character.
- Error semantics: emit a diagnostic and **terminate scanning** (exit code 1); already scanned tokens are kept (`--dump-tokens` shows a partial dump); errors for numbers and unterminated strings/block comments are located at token start, invalid characters at the current character.
- Input exhaustion is success and appends an `EOF` token automatically.

**Character classes.** Meanings used in the δ table: `newline` = `\n` or `\r` (`\r\n` consumed as one newline symbol), `ws` = space/tab, `eof` = input exhausted, `any` = any non-eof character, `else` = fallback (including eof, meaning "everything else" when placed last), `other` = a non-eof character in no concrete class; concrete classes: `slash` `/`, `star` `*`, `backslash` `\`, `quote` `'` / `"`, `semi` `;`, `meta` meta-prefix character, `dot` `.`, `lt` `<`, `gt` `>`, `eq` `=`, `bang` `!`, `amp` `&`, `pipe` `|`, `punct_open` `(` / `[`, `punct_close` `)` / `]`, `punct` single-character punctuation/operators (`+-*/%&|^~!<>=?:,.{}()[]$`), `id_start` `[A-Za-z_]`, `id_char` `[A-Za-z0-9_]`, `digit` `0-9`, `digit_nonzero` `1-9`, `digit0` `0`, `hexdig` `[0-9a-fA-F]`, `bindig` `0-1`, `octdig` `0-7`, `xX` `x/X`, `bB` `b/B`, `oO` `o/O`, `tT` `t/T`, `eE` `e/E`, `plusminus` `+/-`.

**Token start (record) and quote memory.** Transitions from START into token-scanning states carry a `record` marker: record the current (line, column) as token start, and emission actions take the raw text from start to current position. The `quote` class is state-dependent: in `STR` it matches the **stored opening quote character** (so `'` in `"a'` is not a closer), while other states match `'` or `"`; the `backtick` class matches a backquote separately and is used only in `START` and `STR_BT`. `\` in single/double-quoted strings follows `any` (an ordinary byte); only `\` in `STR_BT` enters `STR_ESC` and consumes the following character (ADR-0069).

**Diagram.** The full automaton transition graph is in [lexer-dfa.svg](img/lexer-dfa.svg); the interactive demo is in the "Lexical Automaton" section of docs/web/index.html (you can type a source fragment and step character by character).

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
| `COLON` | 冒号后 | op | 已消费一个 ':'：次字符为 ':' 合成 SCOPE 记号，否则回退为单字符 PUNCT |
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
| `START` | `colon` | — | `any` | — | `COLON` | `"::"` |
| `COLON` | `colon` | — | `any` | 发 `SCOPE` | `START` | `"::"` |
| `COLON` | `else` | — | `any` | 发 `PUNCT` 不消费 | `START` | `":"` |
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


## 3. Statements and Blocks

- Blocks must use braces `{}`; no end markers such as `#end`.
- There is no dangling `#else`: `#else` binds to the nearest unmatched `#if`.
- Every `{}` block introduces a lexical scope, which bounds `#local`.
- A normal statement's token range runs to the newline; outside `()`/`[]` grouping, a `;`, the `}` of the enclosing block, or end of input also ends a normal statement. A `;` inside grouping does not end a statement, just like a newline, so a `stmt` argument of a macro call can hand the complete token sequence to the call-site check. A `{` inside a normal statement is a syntax error, and a `}` is not swallowed by a normal statement.
- A newline or `;` is allowed between a block header and `{`, and between a block's `}` and following `#elseif`/`#else`.
- `#assert (cond, "message")` is a zero-byte meta-statement (ADR-0250 D3). It may appear at top level, inside blocks, inside macro bodies (one assertion per expansion, at the call-site position) and in `#import` declaration files. Expansion substitutes `#const`/`#var`/parameter bindings into `cond`; the residual expression is evaluated once after the second pass, when final symbol values and section names exist. `$` and `$$` inside `cond` use the position recorded for the assertion in pass 1. A false condition reports `EX071` with the assertion position and the message; the message must be a double-quoted string (`PA024` otherwise). Because assertions run after layout and emit no bytes, they cannot change instruction sizes and cannot oscillate.

## 4. Definitions

### 4.0 Documentation comments

Documentation comments bind to the next top-level documentable declaration (`#const`, `#var`,
`#expr`, `#macro`, `#struct`, ordinary label) or to an explicit `@target <name>` (`ADR-0253`,
`ADR-0277`). Recognised tags are
`@brief`, `@param <name>[: <class>] <desc>`, `@return <type> <desc>`, `@type <type> <desc>`,
`@clobber`, `@writes`, `@emits`, `@note`, `@see`, `@deprecated`, `@target`, `@author`,
`@version`, `@since`, `@license`, `@copyright`, `@commit`, `@tag`, `@branch`, `@ci`, `@todo`,
`@bug`, `@warning`, `@example`, `@repo`, `@url`, `@issue`, `@pr`, `@workflow` and `@job`. `<class>` is one of
the parameter categories in §4.4; `#expr` result types are `int64`, `bool` or `address` and are
documentation refinements, not a type system. `@param` names/classes are checked against the
declaration (`DC002`), `@return` on a non-`#expr` reports `DC003`, and an unbound comment reports
`DC001`. These are warnings; `--emit-doc` renders the collected model as HTML, Markdown or JSON.

A `#struct` item has kind `"struct"` and lists its source field names and declared type strings in
declaration order (`fields` array in JSON immediately after `params`, `- Fields:` list in Markdown,
`<ul><li>` list in HTML). Fields do not auto-populate `params`; a `@param` tag written on a `#struct`
warns `DC002` and is preserved like any other tag. Non-struct items omit `fields` in JSON and the
field section in Markdown/HTML. Layout offsets, byte sizes and alignment values are **not**
evaluated or rendered by `--emit-doc` (which returns after parsing, §4.9 `align(N)` expressions are
evaluated at execution time); offsets remain available in source as `Name.field` constants.
Doc comments written *inside* `#struct { ... }` braces are not bound to individual fields.

### 4.1 `#const`

```text
#const NAME = expr
```

- Evaluated at definition time and stored as an int64 value.
- Not assignable; assigning to a `#const` is a compile-time error.
- No parameter list; use `#expr` for parameterized values.

### 4.2 `#expr`

```text
#expr NAME(p1: value, p2: tokens) = expr
```

- Evaluated at the call site on every invocation.
- The body uses `=`, not `{}`; `{}` is strictly reserved for statement blocks.
- The expansion result participates in the outer expression as a whole (main expression): `#const padded = align_up(x, 8) * 2` is equivalent to `#const padded = (result of align_up) * 2`.
- **`#expr` calls live only in macro-layer expressions.** Operands of assembler statements (`db`/`dw`/`dd`/`dq` and instructions) are **assembler expressions**; the macro layer only substitutes names and does not expand function calls: `db twice(5)` is passed down verbatim and the assembler reports `AS013: function calls are not
  supported in assembly operands`. To feed it into a data pseudo-op, first land it in a `#const` (`#const v = twice(5)` + `db v`), see §8.2. The one exception is the layout query `sizeof(Name)` (§4.9): it takes a name, not an expression, and is substituted in operand position like a name.
- Long expressions rely on newlines inside `()` for layout.
- Zero-argument calls must be written `NAME()`; a bare `NAME` without `()` is an identifier, not a call.
- The definition must write `()`, with a zero-argument definition written `#expr NAME() = expr`.

#### 4.2.1 Expressions

- Atoms: numbers, strings, identifiers, `$`, calls `NAME(args)`, parenthesized `(expr)`.
- **Dotted qualified names** (ADR-0276): `IDENT ('.' IDENT)+` is one name whose scope key is spelled with the dots (`Name.field`). It resolves to a compile-time constant like any other identifier; an unknown key reports `EX007`. The lexer is unchanged (§4.9).
- `$` means the current position, valued as `org base + section output offset + offset within section`; it can only be evaluated at assembly time (see 9.2) and is an error in execution-time expressions.
- **Compile-time string values** (ADR-0261): a **double-quoted** string literal in a macro-layer expression is a compile-time value of type `LVAL_STR` holding the raw bytes between the quotes. `#const` / `#var` bind it, `#expr` functions and macro `value` parameters return it, `+` concatenates two strings, and `==` / `!=` compare them byte-wise and yield `1` or `0`. There is **no implicit int/string coercion**: arithmetic, bitwise, shift, unary `-` / `~` and the ordering operators (`<`, `<=`, `>`, `>=`) reject a string, mixing an integer with a string in `+`, `==` or `!=` reports `EX074`, and a string in a numeric-only context (`#if` condition, `#for` range, `#repeat` count) reports `EX074` as well. A single-quoted or backquoted string is **not** a compile-time value and reports `EX020`; a character constant still participates with byte values at assembly time (ADR-0069 D3).
- **Compile-time string builtins** (ADR-0261): `str(x)` formats an integer in base-10 decimal (`str(42)` is `"42"`, `str(-1)` is `"-1"`) and returns a string unchanged; `hex(n)` formats an integer as lowercase hexadecimal without a `0x` prefix, using the unsigned two's-complement form for negative values (`hex(255)` is `"ff"`); `strlen(s)` returns the byte length; `substr(s, start, len)` returns the byte slice `[start, start + len)` and reports `EX075` when `start < 0`, `len < 0`, or `start + len > strlen(s)`. A synthesized string longer than 65,536 bytes reports `EX076`.
- **Statement substitution**: a string binding substituted into a normal statement (`db BANNER, 0`) emits one string token that keeps its quotes, so the data directives consume it exactly like a literal string.
- **Compile-time float values** (ADR-0278 D1, `tatum` dialect only): a floating-point literal in a macro-layer expression is a compile-time value of type `LVAL_FLOAT` holding an IEEE-754 binary64 number. `#const`/`#var` bind it, an integer operand is promoted to binary64 when mixed, and `+` `-` `*` `/` compute in binary64 with every intermediate result stored (no extended precision, no `long double`). Division by zero, binary64 overflow and a non-finite literal such as `1e999` report `EX081`; any other operator on a float operand (comparison, `%`, shift, bitwise, logical, unary `~`/`!`) reports `EX074`; a float where an integer is required (`#if` condition, `#for` range, `#repeat` count, `#assert`) reports `EX019`. Substituting a binding into a statement renders it as its canonical decimal literal — 17 significant digits, always containing `.` or an exponent (`1.5`, `4.0`, `1e+20`, `-0.0`), with a negative value split into `-` plus the magnitude — which re-lexes as one float literal. `str(x)` renders a float the same way; `hex()` still requires an integer.
- Call arguments are expressions separated by top-level commas; zero-argument calls are written `NAME()`.
- Unary operators: `+` `-` `~` `!`.
- Binary operators in C-style precedence from low to high:

| Precedence | Operators |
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

- All except unary operators are left-associative.
- There is no ternary operator and no comma operator.
- `defined(name)` and `is_macro(name)` are parsed as ordinary calls: the argument is exactly one identifier. `defined(name)` returns `1` when `name` is a `#const`/`#var`/`#expr` binding; `is_macro(name)` returns `1` when `name` is a macro; otherwise `0`.
- The reserved operand predicates `is_reg(operand)`, `is_mem(operand)`, and `is_imm(operand)` capture their raw operand token slice (up to the matching `)` at delimiter depth zero, balancing nested `()`/`[]`), substitute any parameter/`#const`/`#var` bindings from the current scope, then classify the result with the shared operand classifier. Each returns `1` when the operand matches its category and `0` otherwise. An empty argument or one with a top-level comma is an error (`EX067`).
- **Tier A introspection builtins** (ADR-0250, `--syntax=tatum`) are evaluated at expansion time with no assembler state and emit no bytes. `is_label(operand)` returns `1` for a single non-register identifier (existence is not checked). `op_size(operand)`, `reg_class(operand)`, and `reg_id(operand)` read the generated register table: width **in bits** (`rax`→64, `al`→8, `xmm0`→128; `0` for non-registers, table entries with zero width (mask and MMX), and x87 `st(i)`, which is parsed locally and is not in the generated table; divide by 8 for bytes), class (`1` GPR, `2` vector, `3` x87/MMX, `4` mask, `5` segment, `6` control/debug/test/tile, `0` non-register), and a stable id (`code` plus a class discriminator, `0` for non-registers). All four capture the raw operand slice like an operand predicate; empty arguments and top-level commas report `EX067`.
- `is_mnemonic(operand)` and `is_segment_register(operand)` are Tier A name-shape predicates (ADR-0255) that capture one operand slice like the other query calls. `is_mnemonic` returns `1` when the operand is a single identifier naming an instruction mnemonic in the shared table (case-insensitive, no CPU-capability check, no diagnostic); `is_segment_register` returns `1` for a single identifier naming a segment register. A non-identifier operand yields `0`; empty arguments and top-level commas report `EX067`.
- `__FILE__` and `__LINE__` are call-site builtins with the same semantics as the preprocessor macros: `__LINE__` yields the innermost expansion call-site line, `__FILE__` is a string constant. `__ARCH__` (`"x86"`), `__ENDIAN__` (`"little"`), `__ABI__` (`"win64"`, `"sysv"`, or `"baremetal"` from the output format), and `__FORMAT__` (the active output format's `-f` name: `"bin"`, `"elf64"`, `"win64"`, `"macho64"`, `"elf32"`, `"win32"`, `"macho32"`, or `"omf"`) are immutable string constants. String constants are valid only in `==`/`!=` comparisons; using one as an integer value reports `EX020`. `has_isa("name")` returns `1` when the ISA key exists in `tools/cpus.dat` and is contained in the output-format baseline; mid-file `cpu` directives do not affect it.
- **Tier B assembly-time names** (`__BITS__`, `__SECTION__`, `__CPU__`, `__SECTION_FLAGS__`, `__SECTION_TYPE__`, `__SECTION_BITS__`, `__ORG__`, `cpu_has("name")`) are evaluated where an assembler state exists: `__BITS__` is the current `bits` value (16/32/64), `cpu_has("name")` is `1` when the ISA key exists in `tools/cpus.dat` and is allowed by the current `cpu` directive (unrestricted when no `cpu` directive was given; an unknown key reports `EX028`), `__SECTION__` is the current section name (`".text"` before any section directive), `__CPU__` is the current `cpu` directive's name as a string (`"all"` when unrestricted), and `__SECTION_FLAGS__` is the current section's flag bits in the frontend's canonical ELF64 `SHF_*` vocabulary (`SHF_WRITE`=1, `SHF_ALLOC`=2, `SHF_EXECINSTR`=4), the same value in every output format (writers translate these bits on output; e.g. `.text`=6 = ALLOC|EXECINSTR, `.data`/`.bss`=3 = WRITE|ALLOC, `.rodata`=2 = ALLOC). `__SECTION_TYPE__` is the current section's type in the frontend vocabulary (`0` PROGBITS, `1` NOBITS), `__SECTION_BITS__` is the current section's per-section bits (`16` or `32`, fixed at section creation and distinct from the code-width `__BITS__`), and `__ORG__` is the current org base (the value most recently set by the `org` directive, default `0`). Numeric Tier B names may appear in data and instruction operands and in `#assert`; `__SECTION__` and `__CPU__` are string-valued and may appear only in `#assert` `==`/`!=` comparisons (else `EX070`).
- **Tier C layout-dependent names** (`sym_kind(name)`, `sym_type(name)`, `sym_bind(name)`, `sym_vis(name)`, `sym_global(name)`, `section_of(name)`, `__SECTION_ALIGN__`, `__SECTION_SIZE__`, `sym_offset(name)`, `sym_common_size(name)`, `sym_common_align(name)`, `sym_private_extern(name)`) are evaluated only after the final layout, inside `#assert`. `sym_kind` returns `0` Undefined, `1` Label, `2` Equ, `3` Extern; `section_of` returns the final section name as a string, or `""` for undefined, Equ and Extern symbols. `sym_type` returns the symbol's `LangSymType` (`0` NOTYPE, `1` OBJECT, `2` FUNC, `10` IFUNC), `sym_bind` the *derived* binding (`0` LOCAL, `1` GLOBAL, `2` WEAK), `sym_vis` the visibility (`0` DEFAULT, `1` INTERNAL, `2` HIDDEN, `3` PROTECTED), and `sym_global` `1` when the symbol is in the global/exported group. An undefined name or an `equ` constant returns `0` for all four metadata functions (no symbol record); an `extern` symbol has a record with `global` set, so `sym_global`/`sym_bind` are `1` and `sym_type`/`sym_vis` are `0` unless a `type`/visibility declaration overrides them. `__SECTION_ALIGN__` is the current section's final output alignment (the exact `sh_addralign` the object will carry: `attr_align` for NASM `-f bin`, otherwise `max(attr_align, max_align)`). `__SECTION_SIZE__` is the current section's final size in bytes (the `size` the object writer emits; a NOBITS section's size includes the `resb`/`align` padding). `sym_offset` returns the symbol's final section-relative offset (`0` for undefined names, `equ` constants and extern symbols), `sym_common_size`/`sym_common_align` return the OMF `common` COMDEF size/alignment (`0` for non-common symbols), and `sym_private_extern` returns `1` when the symbol carries the Mach-O private-extern flag (`0` otherwise). Tier C names outside `#assert` report `EX070`. String values participate only in `==`/`!=` and must be compared with another string (else `EX070`).
- Tier B/C names are not available in expansion-time expressions (`#if`, `#const`, `#var`, `#expr`, macro bodies); using one there reports `EX069` ("builtin requires assembly context").
- `#expr` does not support variadics: definition or invocation is an error.

#### 4.2.2 Introspection Builtins Reference

This subsection shows a typical application for each introspection builtin from §4.2.1,
grouped by tier. Semantics, value ranges and error codes are specified in §4.2.1 and are not
repeated here. Every builtin reads state the assembler already holds, so a program that emits
none of them produces byte-identical output (ADR-0250 "zero-inflation").

**Tier A — expansion-time.** Evaluated by the macro expander with no assembler state; usable in
`#if`, `#const`, `#var`, `#expr`, and macro bodies.

`is_reg(op)` / `is_mem(op)` / `is_imm(op)` — classify an operand's shape so a single macro can
specialize per form. `is_reg` and `is_imm` classify syntactically (no context); `is_mem` needs
the current bitness to disambiguate a bare `[disp32]`.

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

`is_label(op)` — `1` for a single non-register identifier (existence is not checked), so a macro
can tell a symbol from a register even before the symbol is defined.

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

`op_size(op)` — register width in bits, `0` for non-registers (and zero-width table entries).
Divide by 8 for bytes.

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

`reg_class(op)` — register class (`1` GPR, `2` vector, `3` x87/MMX, `4` mask, `5` segment,
`6` control/debug/test/tile, `0` non-register). Guards a macro to a register family.

```text
; 场景：向量路径只在 src 是向量寄存器时展开。
#macro xmm_only(reg: value) {
    #if reg_class(reg) == 2
        pxor reg, reg
    #endif
}
```

`reg_id(op)` — stable numeric id (`code` plus a class discriminator, `0` for non-registers) for
comparing two registers without string comparison; meaningful only after an `is_reg` guard.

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

`defined(name)` / `is_macro(name)` — feature probing in `#if` to gate optional code paths.

```text
; 场景：可选功能开关——只有定义了对应常量才展开调试代码。
#const ENABLE_DEBUG = 1
#if defined(ENABLE_DEBUG)
    int3
#endif
```

`__FILE__` / `__LINE__` — call-site provenance. `__FILE__` is a string constant (usable only in
`==`/`!=` comparisons), `__LINE__` is the innermost expansion call-site line.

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

`__ARCH__` / `__ENDIAN__` / `__ABI__` — immutable target/format constants for conditional code
generation. `__ARCH__` is `"x86"`, `__ENDIAN__` is `"little"`, `__ABI__` is `"win64"`, `"sysv"`
or `"baremetal"` derived from the output format.

```text
; 场景：按 ABI 选择调用序列。
#if __ABI__ == "win64"
    ; Windows x64：rcx/rdx/r8/r9
#elif __ABI__ == "sysv"
    ; SysV：rdi/rsi/rdx/rcx/r8/r9
#endif
```

`__FORMAT__` — the active output format's `-f` name as a string constant (`"bin"`, `"elf64"`,
`"win64"`, `"macho64"`, `"elf32"`, `"win32"`, `"macho32"`, or `"omf"`), usable in `==`/`!=`
string comparisons in `#if` and `#assert`.

```text
; 场景：按目标格式分派，bin 格式走裸机引导扇区路径，对象格式走标准段布局。
#if __FORMAT__ == "bin"
    ; 裸机平面输出
#else
    ; 对象文件输出
#endif
```

`has_isa("name")` — `1` when the ISA key exists in `tools/cpus.dat` and is in the output-format
baseline; mid-file `cpu` directives do not affect it.

```text
; 场景：目标格式基线含 AVX2 时才启用优化路径。
#if has_isa("avx2")
    vpaddd ymm0, ymm0, ymm0
#endif
```

`is_mnemonic(name)` — `1` when `name` is one identifier naming an instruction mnemonic in the
shared table (case-insensitive, no CPU-capability check, no diagnostic); `0` for a non-identifier.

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

`is_segment_register(name)` — `1` when `name` is one identifier naming a segment register;
`0` otherwise (including non-identifiers).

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

**Tier B — assembly-time.** Evaluated where an assembler state exists (data/instruction operands,
`equ`, and `#assert`).

`__BITS__` — current `bits` value (16/32/64).

```text
; 场景：断言 64 位模式，并把当前位宽写入数据。
#assert (__BITS__ == 64, "this file requires 64-bit mode")
db __BITS__              ; 汇编期求值为 64
```

`__SECTION__` — current section name as a string (default `".text"`), usable only in `#assert`
`==`/`!=` comparisons.

```text
#assert (__SECTION__ == ".text", "cold code must live in .text")
```

`cpu_has("name")` — `1` when the ISA key exists in `tools/cpus.dat` and is allowed by the
current `cpu` directive (unrestricted when none was given); an unknown key reports `EX028`.

```text
; 场景：断言当前 cpu 指令允许 SSE2（区别于目标基线的 has_isa）。
#assert (cpu_has("sse2"), "sse2 required by the current cpu directive")
```

`__CPU__` — the current `cpu` directive's name as a string (`"all"` when unrestricted), usable
only in `#assert` `==`/`!=` string comparisons.

```text
; 场景：断言当前 cpu 指令是特定型号，防止误用超出目标机型的指令。
#assert (__CPU__ == "8086", "this file targets the 8086 CPU")

; 场景：未给 cpu 指令时 __CPU__ 为 "all"（不受限）。
#assert (__CPU__ == "all", "expected unrestricted cpu")
```

`__SECTION_FLAGS__` — the current section's flag bits in the canonical ELF64 `SHF_*` vocabulary
(`SHF_WRITE`=1, `SHF_ALLOC`=2, `SHF_EXECINSTR`=4). Usable in assembly expressions and `#assert`.

```text
; 场景：断言当前节可执行（SHF_EXECINSTR 位），防止把代码放进不可执行节。
#assert ((__SECTION_FLAGS__ & 4) != 0, "code must be in an executable section")

; 场景：把当前节的标志位编码进数据，供下游链接脚本区分节属性。
section .data
db (__SECTION_FLAGS__ & 0xFF)
```

`__SECTION_TYPE__` — the current section's type in the frontend vocabulary: `0` PROGBITS,
`1` NOBITS. Usable in assembly expressions and `#assert`.

```text
; 场景：断言当前节是可容纳数据的 PROGBITS，防止把数据写进 NOBITS 节。
section .data
#assert (__SECTION_TYPE__ == 0, ".data must be PROGBITS")

; 场景：断言 .bss 是 NOBITS（只保留空间、不占文件内容）。
section .bss
#assert (__SECTION_TYPE__ == 1, ".bss must be NOBITS")
```

`__SECTION_BITS__` — the current section's per-section bits (`16` or `32`), fixed when the
section is created and distinct from the code-width `__BITS__` (which a later `bits` directive
can change). Usable in assembly expressions and `#assert`.

```text
; 场景：断言当前节确以 16 位宽度建立，与后续代码宽度无关。
bits 16
section .text
#assert (__SECTION_BITS__ == 16, ".text was created under bits 16")
```

`__ORG__` — the current org base (the value most recently set by the `org` directive, default
`0`), meaningful for flat output (`bin`/`omf`). Usable in assembly expressions and `#assert`.

```text
; 场景：断言引导扇区基址，保证标签地址落在预期段。
bits 16
org 0x7C00
#assert (__ORG__ == 0x7C00, "boot sector must be org'd at 0x7C00")
```

**Tier C — layout-time.** Evaluated only after the final layout, inside `#assert`.

`sym_kind(name)` — final symbol kind: `0` Undefined, `1` Label, `2` Equ, `3` Extern.

```text
; 场景：断言入口被真正定义成了标签，而非未定义或 extern。
#assert (sym_kind(_start) == 1, "_start must be a defined label")

; 场景：断言某符号是本地定义而非 extern。
#assert (sym_kind(foo) != 3, "foo must not be extern here")
```

`section_of(name)` — final section name as a string (`""` for undefined/Equ/Extern), usable only
in `#assert` `==`/`!=` comparisons.

```text
; 场景：断言处理函数最终落在 .text 节。
#assert (section_of(handler) == ".text", "handler must be in .text")
```

`sym_type(name)` / `sym_bind(name)` / `sym_vis(name)` / `sym_global(name)` — the final symbol
metadata: `sym_type` returns `0` NOTYPE, `1` OBJECT, `2` FUNC, `10` IFUNC; `sym_bind` returns the
derived binding `0` LOCAL, `1` GLOBAL, `2` WEAK; `sym_vis` returns `0` DEFAULT, `1` INTERNAL,
`2` HIDDEN, `3` PROTECTED; `sym_global` returns `1` when the symbol is in the global/exported
group. Undefined names and `equ` constants return `0` for all four.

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

`__SECTION_ALIGN__` — the current section's final output alignment (the exact `sh_addralign` the
object will carry).

```text
; 场景：断言当前节的最终对齐不低于 16，供后续 128 位访问使用。
section .text
#assert (__SECTION_ALIGN__ >= 16, ".text must be at least 16-byte aligned")
```

`__SECTION_SIZE__` — the current section's final size in bytes, matching the `size` the object
writer emits (a NOBITS section's size includes its `resb`/`align` padding).

```text
; 场景：断言引导加载器首段不超过 510 字节，为分区表留出空间。
section .text
; ...
#assert (__SECTION_SIZE__ <= 510, "boot code must fit in 510 bytes")
```

`sym_offset(name)` — the symbol's final section-relative offset (`0` for undefined names, `equ`
constants and extern symbols).

```text
; 场景：断言入口标签落在节内前 64KB，供 16 位近跳转寻址。
section .text
entry:
    nop
#assert (sym_offset(entry) < 0x10000, "entry must be within the first 64K")
```

`sym_common_size(name)` / `sym_common_align(name)` — the symbol's OMF `common` COMDEF size and
alignment (`0` for non-common symbols).

```text
; 场景：断言 16 位 OMF common 块的大小与对齐按声明落账。
bits 16
common buf 16:4
#assert (sym_common_size(buf) == 16, "buf must be 16 bytes")
#assert (sym_common_align(buf) == 4, "buf must be 4-byte aligned")
```

`sym_private_extern(name)` — `1` when the symbol carries the Mach-O private-extern flag, else `0`.

```text
; 场景：断言导出符号确实标记为 private_extern，避免泄漏到动态符号表。
global _helper:private_extern
_helper:
    ret
#assert (sym_private_extern(_helper) == 1, "_helper must stay private_extern")
```

The `#assert` statement itself is the zero-byte gate for both Tier C names and layout invariants
(§3). Because it runs after layout and emits no bytes, it cannot change instruction sizes or
oscillate.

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

- The `{}` contains a sequence of statements.
- Invocation form is `NAME(args)` in statement position; zero-argument calls are written `NAME()`.
- Recursion is allowed by default and bounded by section 7 limits.
- A `#macro` may not be nested inside a macro body; reaching a nested definition is an error.
- A later macro definition overrides an earlier same-name definition (same as `#expr`).

### 4.4 Parameter Categories

- Parameters may be written `name` or `name: class`.
- Unannotated = `tokens`.
- An annotation is an **invocation-site contract**: checked only at the call site and, once accepted, substituted according to that category's semantics.
- Closed category set:

| Category | Invocation-site check | Substitution semantics |
| --- | --- | --- |
| `tokens` (default) | None | Any token sequence substituted verbatim |
| `ident` | Exactly one identifier | Use the name passed at the call site, without idempotent renaming |
| `value` | One expression | Evaluate at the call site, use by value in the body |
| `stmt` | Exactly one statement | Substitute by statement structure |
| `reg` | Single register name (`ax`/`rax`/`xmm0`/…) | Substitute verbatim, like `tokens` after the check |
| `mem` | Optional segment prefix (`es:`/`cs:`/…) + `[`…`]` spanning the whole slice with non-empty interior | Substitute verbatim, like `tokens` after the check |
| `imm` | Non-empty slice with no `[`/`]`/`,` and no segment prefix | Substitute verbatim, like `tokens` after the check |

```text
#macro counter(name: ident, init: value) {
    name: .word init
}
#macro emit(s: stmt) { s }
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

counter(my_ctr, 0)      // → my_ctr: .word 0
counter([rbp - 8], 0)   // invocation error: expected ident
emit(mov rax, 1)        // → mov rax, 1
emit(mov rax; mov rbx)  // invocation error: expected stmt
```

- `ident` only checks "is an identifier" and preserves call-site context; it does not gensym. Names invented inside the macro are handled by `#local`.
- The only difference between `value` and `tokens` is evaluation: use `tokens` when the raw expression text is needed.
- The operand categories `reg`/`mem`/`imm` are **macro-only**: they are rejected on `#expr` parameters with `PA026`. They are shape checks, not semantic evaluation — a `mem`/`imm` argument may still reference symbols, `$`/`$$`, or parenthesized arithmetic that is only resolved later by the assembler. The accepted slice is substituted verbatim (`LVAL_TOKENS`), exactly like `tokens`. Wrong shapes report `EX064`/`EX065`/`EX066` at the call statement.
- Formal defaults are written `name[: class] = <tokens>` and stored as token sequences. Parameters with defaults must be contiguous at the end of the list, followed only by a variadic. When an argument is omitted, the default is used and processed under that parameter's category semantics (`value` evaluated at the call site, `tokens` substituted verbatim, `reg`/`mem`/`imm` checked by the same classifier at the same call site).
- Macro-call recognition: a normal statement is expanded as a macro call only when it starts with an identifier immediately followed by `(`, the matching `)` is at the end of the statement, and that identifier is not shadowed by any binding; otherwise it stays a normal statement.
- If the last fixed formal parameter is `stmt` with no variadic, that argument swallows all remaining tokens, so `emit(mov rax, 1)` is one argument rather than two.
- A variadic is written `name...`, must be the last parameter, and may carry neither a category annotation nor a default.

### 4.5 `#local`

- `#local a, b` is a static declaration, emits no output, and is processed at macro definition time.
- Valid only inside a `#macro` body; not applicable to `#expr` or `#const`.
- May appear at any statement position in the body (including nested `{}` blocks).
- Scope: from the declaration line to the end of the enclosing `{}` block; the macro body itself is also a block.
- Declare before use: if the same name appears as an identifier before the declaration line, definition reports an error.
- No escape: within the same macro body, a declared name may not appear as an identifier outside that block (before the declaration or after the block ends), otherwise definition reports `local 'tmp' escapes its block`.
- Duplicate declaration of the same name, collision with a formal parameter, or a non-identifier declaration name are all errors.
- Fresh-name granularity: one per macro expansion × per declaration point; it stays the same when the same expansion loops multiple times.
- A fresh name is spelled `..@<expansion-number>.<name>`, with the expansion number starting at 1 and increasing per macro invocation (same spelling as existing `%local`). This spelling is output-only and cannot be referenced directly in source.
- Only identifiers are affected; string contents and token-concatenation results are not.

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
    // tmp cannot appear here, otherwise definition reports escapes its block
}
```

- When the same block executes multiple rounds in a `#for`, the fresh name does not change; defining a label of the same name inside the loop therefore reports an ordinary duplicate definition. That is deterministic behavior, not an omission.

### 4.6 `#var` and Assignment

```text
#var n = 0
#while (n < 8) {
    db n
    n = n + 1
}
```

- `#var NAME = expr` declares a mutable binding.
- Assignment is written `name = expr` and is valid only for `#var`.
- `#const` cannot be assigned.
- Each macro expansion frame owns an independent `#var` instance; modification inside a macro does not affect the caller.
- Redefining `#const`/`#var` in the same scope is an error; an inner block may shadow an outer binding of the same name and the outer binding is restored after the block.

### 4.7 `#import` and Static Namespaces

```text
#import "lib/os.ttm" as os
#const mask = os::MASK
os::emit_pair(1)
```

- `#import "<path>" [as <ident>]` loads another `lang` file as an isolated compile-time module. Paths resolve in the same order as `#include` (absolute path, directory of the importing file, then `-I` directories): an empty, missing, or unreadable path reports `EX056`; nesting shares the `--max-include` limit (`EX057`); trace notes read `imported from '<file>'` (`EX058`). The path must be a double-quoted string (`PA024`); after it only `as <ident>` is allowed (`PA025`).
- Omitting `as` derives the default alias from the filename stem; a stem that is not an ASCII identifier reports `EX059`.
- Canonical identity normalizes `\` to `/`, collapses `.` and `..` segments, and lowercases on Windows; re-importing the same file reuses the cached module without re-executing it (idempotent), and re-binding the same alias to the same module in one scope is a no-op. Importing a file already on the active import stack reports a cycle (`EX060`).
- An imported file runs in its own top scope and must be declaration-only: only meta-statements (`#const`, `#var`, `#expr`, `#macro`, control flow, `#assert`, nested `#import`) and `extern`, `type` raw declarations are allowed; any instruction, data/space directive, label, or state directive reports `EX061`. `#include` inside an imported file is subject to the same guardrail. Allowed declarative statements enter statement IR once and are attributed to the imported file.
- Exports are only the top-scope `#const`, `#expr`, and `#macro` of the imported file; `#var` stays private and nested imports are not transitively re-exported. `alias::NAME` reads an exported `#const` (also inside normal statements, where it substitutes its decimal text), `alias::macro(...)` calls an exported macro, and `alias::expr(...)` evaluates an exported `#expr` in macro-layer expressions; unknown aliases, unknown or non-exported members, chained `a::b::X`, and transitive calls report `EX063`.
- The alias binds in the current lexical scope: a collision in the same scope with an alias, `#const`, `#var`, `#expr`, or `#macro` reports `EX062`; an inner `{}` block may shadow an outer alias.
- Lexical closure: an imported `#macro` or `#expr` executes with the defining file's top scope as the parent of its call frame (`home_scope`), so its free names resolve against its own file's constants, helpers, and nested imports; arguments are still evaluated in the caller's context.

### 4.8 `#ident` and `#sym` (Identifier Synthesis)

```text
#ident(part1, part2, ...)      // hygienic identifier
#sym(part1, part2, ...)        // explicit public identifier
```

- Both forms appear only inside the token stream of a normal assembly statement (label position, operand position, or mnemonic position). Neither is a compile-time expression value: they may not appear in `#const`, `#var`, `#if`, `#expr`, or a `#for` header.
- `#ident(...)` is allowed only inside a `#macro` body; using it at top level reports `EX072`. `#sym(...)` is allowed inside a macro body and at top level, including inside a top-level `#for` loop.
- Parts are comma-separated. Each part is substituted through the current scope (`#const`, `#var`, `#for` loop variables, macro parameters) and must then be exactly one token: an ASCII identifier or a non-negative integer literal (normalized to base-10 digits). The first part must be an identifier. An empty argument list, a non-identifier first part, a part that is neither an identifier nor a non-negative integer, a negative integer, a float, a string, or a multi-token operand reports `EX073`.
- The `#ident(...)` result is spelled `..@<expansion-serial>.<part1><part2>...` and shares `#local`'s hygienic namespace: two calls with equal parts inside the same macro expansion produce the same label, and different expansions always produce different names. The `#sym(...)` result is `<part1><part2>...` with no prefix — a normal user-visible identifier suitable for `global`, `extern`, or an ABI-exported label table.
- A synthesized identifier longer than 255 bytes reports `EX076`. Parts stay identifiers and non-negative integers; string parts are not spliced into identifiers (ADR-0261 D2).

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

### 4.9 `#struct` (Record Layout)

```text
#struct [packed] [align(N)] Name { field: type, field: type, ... }
```

- `#struct` describes a record layout at compile time and binds the result as ordinary
  compile-time constants. It emits no bytes by itself; the assembler keeps receiving plain
  identifiers and numbers.
- `packed` and `align(N)` are optional prefix modifiers and may appear in either order. `packed`
  is read as a modifier only when the next token is an identifier, `align` only when the next token
  is `(`; a struct may therefore itself be named `packed` or `align`. A repeated modifier is a
  syntax error (`PA004`).
- A field is `name: type`. The type is a built-in width — `byte` (1), `word` (2), `dword` (4),
  `qword` (8), `tword` (10), `oword` (16), matched case-insensitively — or the name of another
  `#struct` (case-sensitive). A struct may share its name with a built-in width, but a field-type
  reference resolves to the built-in width first, so such a struct cannot be used as a field type
  and no paths are flattened through it. A nested struct must be defined **before** the struct that
  uses it; a forward reference reports `EX077`. Arrays (`field: dword[4]`) are not part of this
  version.
- The layout follows C and MASM's `STRUCT`:
  - A field is placed at the smallest offset not below the running offset that is a multiple of the
    field's alignment.
  - A built-in width's alignment equals its size; a nested struct's alignment is that struct's
    alignment.
  - The struct's alignment is the maximum of its fields' alignments. `packed` removes all
    inter-field padding and sets the alignment to 1.
  - `align(N)` raises the struct's alignment to `N`; `N` is a compile-time expression and must be
    a positive power of two (`EX080` otherwise). A field whose natural alignment exceeds `N` keeps
    its own alignment, so the struct's alignment is `max(N, natural)`.
  - The size is the running offset rounded up to a multiple of the struct's alignment.
- The layout is computed when the `#struct` statement executes and is flattened into ordinary
  constants in the enclosing scope:
  - `Name.field` — the byte offset of the field.
  - `Name.__size__` — the total size in bytes.
  - `Name.__align__` — the struct's alignment in bytes.
  - For a nested struct used as a field, the fully qualified path is bound as well:
    `Name.field.Inner.g` is the offset of `g` measured from the start of `Name`.
- An empty field list is allowed: the struct has size 0 and alignment 1.
- A field named `__size__` or `__align__` collides with the size/alignment constants when they are
  bound and reports `EX016`.
- `#struct` may appear inside a `#macro` body. The type registration and `sizeof` are global for
  the whole execution (a second expansion defining the same name reports `EX016`), while the
  flattened constants bind in the enclosing scope — the macro frame — and vanish with it, exactly
  like `#const`.
- A struct type defined in an `#import`ed module is usable as a field type. `alias::Name.field` is
  not a supported spelling: only exported constants are reachable through a namespace (`EX063`).
- `sizeof(Name)` is a macro-layer builtin returning the size of the struct `Name`; it is equivalent
  to `Name.__size__`. In operand position it is substituted like a name (§8.2); an unknown struct
  name reports `EX007` and a non-identifier argument reports `EX024`.
- A dotted qualified name `IDENT ('.' IDENT)+` is a single scope key spelled with the dots
  (`Name.field`). It is accepted in macro-layer expressions and in operand position. The lexer is
  unchanged: `.` is already a separate token and a float literal can only follow a number, so
  `IDENT '.' IDENT` is unambiguous. MASM's `base.field` member access is a different, dialect-specific
  form and is not affected. In operand position the whole chain is looked up as one key first; on a
  miss, substitution falls back to the ordinary per-identifier replacement, so a macro parameter
  followed by `.name` substitutes exactly as it did before qualified names existed (§8.2).
- Errors: an unknown field type reports `EX077`, a duplicate field name `EX078`, a struct that
  contains itself `EX079`, an invalid alignment `EX080`. A repeated `#struct Name` reports
  `EX016`.

```text
#struct Point { x: dword, y: dword }
#struct packed Header { magic: byte, len: dword }

mov eax, Point.y        ; 4
mov ecx, sizeof(Point)  ; 8
db Header.len           ; 1 (packed: no padding)
```

## 5. Control Flow

### 5.1 Conditionals

```text
#if (cond) {
    ...
} #elseif (cond) {
    ...
} #else {
    ...
}
```

- Conditions of `#if` and `#elseif` must be parenthesized: `#if (cond)`, `#elseif (cond)`.
- Do not use `#else if`; write `#elseif`.
- `defined(name)` and `is_macro(name)` replace the `#ifdef` / `#ifndef` / `#ifmacro` family.
- Conditions must be `value` expressions.

### 5.2 Loops

```text
#while (cond) { ... }
#repeat (n) { ... }
#for (x in seq) { ... }
```

- The condition of `#while` must be parenthesized.
- The `n` of `#repeat (n)` is evaluated each time execution reaches the statement and must be non-negative.
- The `seq` of `#for` supports three forms:
  - List literal: `[a, b, c]`, with elements as token sequences;
  - Range: `a..b`, with integer elements;
  - `tokens` parameter: split at top-level commas.
- The loop variable gets a new binding on each iteration and shadows an outer name.
- A sequence is not a first-class value: it cannot be stored in a `#const` and exists only as a syntactic form in a `#for` header or parameter.

#### 5.2.1 Ranges

```text
#for (i in 0..8)          { db i }   // 0..7
#for (i in 8..0 step -1)  { db i }   // 8..1
#for (i in 8..-1 step -1) { db i }   // 8..0
#for (i in 0..8 step 2)   { db i }   // 0,2,4,6
```

- `a..b` is a **left-closed, right-open** range: includes `a`, excludes `b`.
- The default step is `+1`; `step n` may specify another.
- `step 0` is an error.
- Ascending requires `i < b`, descending `i > b`; zero iterations when the start does not satisfy the condition.
- `0..7` means 0 through 6; eight elements are written `0..8`.
- The right endpoint may be an expression; compact (`0..n`, `n..m`, `(a+1)..n`), spaced (`0 .. n`, `0.. n`), parenthesized (`0..(n)`), and asymmetric (`0 ..n`) forms are all supported (see §2.4, TC-502).

### 5.3 Jumps

- `#break`: end the innermost loop; an error outside a loop.
- `#continue`: proceed to the next iteration of the innermost loop; an error outside a loop.
- `#return`: return from the current macro with no value; `#return expr` is a syntax error. It may return directly from any nested loop, immediately ending the whole macro and skipping the remaining body statements; an error outside a macro.

## 6. Name Resolution and Hygiene

- Formal parameters are hygienic: references to them inside a macro body do not capture same-name symbols at the call site.
- The parent scope of a macro expansion frame is the global scope: the body can read global `#const`/`#var`/`#expr` bindings and macros but cannot see local bindings of the block at the call site.
- `#for` loop variables and `#var` bindings are isolated per expansion frame.
- Names declared by `#local` get fresh names under §4.5 and are used for labels or symbols emitted as text in the body.
- Undeclared identifiers stay literal and may intentionally define global labels.
- Free names are resolved as follows:
  - Compile-time names (other macros, `#const`, `#expr`) are resolved **at execution time** against the current global environment; later definitions are visible, redefinitions take effect immediately, and mutual recursion is supported;
  - Assembler symbols (such as `printf`, `.data`) go to the symbol table and are resolved globally at assembly time.

```text
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()          // helper exists at execution time, expansion succeeds
```

## 7. Recursion and Limits

- Macros allow recursion by default; no extra modifier is needed.
- Exceeding the expansion depth reports an error whose message must include the call chain, such as `gen_table -> gen_table -> ...`, for diagnosis.
- Limits:

| Item | Default | Config key |
| --- | --- | --- |
| Macro expansion depth | 256 | `max-depth` |
| `#include` / `#import` nesting | 64 | `max-include` |
| Iterations per single loop | 1,000,000 | `max-rep` |

- The per-loop iteration limit constrains the `n` of `#repeat (n)`, the iteration count of `#while`, and the element count of `#for`.

## 8. Execution and Output

### 8.1 Statement IR

- Macro expansion produces **statement IR** with source positions: every normal statement is stored as a token sequence; label and data pseudo-op semantics are in section 9.
- The assembler consumes IR directly with no textual intermediate layer.
- `--emit-asm` is a diagnostic dump: render IR as normalized assembly text, one statement per line with single spaces between tokens, for manual inspection; it is not on the compilation path and makes no byte-identity promise.
- Diagnostics point to original source positions and carry expansion chains: `#macro` call sites are emitted as `EX015` notes (inner to outer) and definition sites as `PP105` notes (outer to inner) in both execution-stage and assembly-stage diagnostics; native `#macro` statements keep their structured expansion chain in the IR (`LangExpNode` / `exp_id`) for diagnostics, listings, and debug line tables, while matching `%line` marks stay authoritative when present (ADR-0242).

### 8.2 Scope and Name Substitution

- Top-level statements execute in global scope; every `{}` block, loop body, and macro body introduces a child scope.
- An identifier in a normal statement is replaced by the text of a compile-time binding (`#const`, `#var`, formal parameter, `#local`) found in the current scope chain; otherwise it stays literal.
- Normal statements do not evaluate expressions or expand `#expr` calls: `db a + 1` only substitutes names (`#const a = 3` gives `db 3 + 1`, with addition done by the assembler), while `db twice(5)` is emitted verbatim and triggers assembler `AS013`. The place for `#expr` is macro-layer expressions (`#const`/`#if`/`#var` values), see §4.2.
- `ident` arguments and `#local` fresh names are substituted by identifier text; `tokens` arguments are spliced as token sequences; `value` arguments are replaced by their decimal text, or by their quoted text when the value is a compile-time string (`LVAL_STR`); `stmt` arguments are substituted as whole statements.
- `#ident(...)` and `#sym(...)` inside a normal statement are replaced by one identifier token (§4.8); they are not compile-time expression values.
- A dotted qualified name (`Name.field`) is one name and is substituted as a whole (§4.9): if the scope holds that key, its value replaces the whole chain. Otherwise substitution falls back to the ordinary per-identifier replacement, so a macro parameter before the dot still substitutes exactly as it did before qualified names existed; the assembler receives the dotted spelling only when none of the chain's identifiers was bound (ADR-0274). The layout query `sizeof(Name)` is substituted the same way and yields the struct's size.

### 8.3 Expression Evaluation

- Integers are signed 64-bit (int64); add/sub/mul wrap as unsigned.
- Division by zero, `INT64_MIN / -1`, and shift counts outside `0..63` are errors.
- `>>` is an arithmetic right shift; `&&` / `||` short-circuit and yield `0` or `1`.
- `$` is not a compile-time value and is an error in execution-time expressions. A double-quoted string literal **is** a compile-time value in the macro layer (`LVAL_STR`, §4.2.1); a single-quoted or backquoted string reports `EX020`, and a string in a numeric-only context reports `EX074`.
- A literal outside the 64-bit range reports `invalid integer literal`.

### 8.4 Limits and Diagnostics

- Macro expansion depth and per-loop iteration count are constrained by `max-depth` and `max-rep`; exceeding them reports an error with the expansion chain.
- `#local` declaration checks are completed at macro definition time; reaching a nested `#macro` inside a macro reports an error.
- **Diagnostics are multi-error**: lexing, parsing, and execution each continue within their layer without cascading across layers (if the previous layer has errors, the next is not entered); the assembler keeps collecting errors in both pass 1 and pass 2. One failing statement reports one error, and recovery itself produces no secondary diagnostics. Lexing and parsing recovery builds on the DFA in §2.5 without changing the DFA itself (which describes only the language "before errors").
- The error-count limit is `--max-errors <n>`, built-in default 20; command-line `0` means unlimited. Once reached, errors are still counted but not printed, and `too many errors (limit N), stopping` is appended. The limit applies only to errors; warnings and notes are emitted normally.
- **Diagnostics carry stable error codes** (ADR-0056): rendered as `file:line:column: error[AS014]: message`; the code is mandatory and there is no codeless form. The code table and per-code meanings are in [`diagnostics.md`](./diagnostics.md). Published codes never change meaning or get reused; deprecation is marked without removing the number.
- There are three fixed levels: `error` counts toward exit status (1 if any), `warning` does not affect exit status, and `note` is an annotation (such as a macro expansion backtrace) and is not counted. The `too many errors` termination message carries `CL016` (triggered by `--max-errors`).
- `warning` and `note` can be suppressed by code or prefix: `--suppress <code-or-prefix>`, environment variable `TATUM_SUPPRESS`, and config key `suppress`, unioned across sources; `error` cannot be suppressed (ADR-0057). Suppression is in-place discard — no output and no counting.
- `warning` can be promoted to `error` with the `-W/-w` family (ADR-0100 / TC-137): specs use a two-digit prefix or five-digit code, **suppression happens before promotion**, `note` is never promoted, and after promotion the code and text stay the same but the diagnostic counts toward exit status and is subject to `--max-errors`. See `design-frontends.md` §2.

## 9. Assembly Statements and Symbol Resolution

The statement IR produced by the executor is consumed by the assembler, which generates flat binary (default) or an ELF64 object (`-f elf64`, see `design-frontends.md` §2) per output format. Each normal statement is classified as follows: strip any leading label prefix chain, then decide by the first token of the statement body.

### 9.1 Labels

- `name:` defines an ordinary label and records it as the ownership base for local labels.
- `.name:` defines a local label with the full name `<owner>.name`; using `.name:` before any ordinary label reports `local label '.name' without preceding non-local label`.
- `..@N.name:` (a `#local` fresh name) is defined directly by its full name without changing the ownership base. This spelling is generated only by the macro system and cannot be written directly in source.
- A name must be an identifier `[A-Za-z_][A-Za-z0-9_]*`. `.`, `$`, `@`, a leading digit, and non-ASCII are not identifier characters and fail earlier in statement parsing (`.:` and `$cs:` both report `expected label, directive or instruction`); the only dot syntax is `.name:`. `_cs`, `cs1`, and `st0` are all legal names — reserved words match the **whole name**, not a prefix.
- **A top-level label name may not be a name that would be preferentially consumed in operand position**:
  - Register names (`ax`/`al`/`rax`/`es`/`cs`/`ss`/`ds`/`fs`/`gs`/`xmm0`/`st`, etc.) report `label name 'ax' is a register`;
  - Size prefix words (`byte`/`word`/`dword`/`qword`/`tword`) report `label name 'byte' is a size specifier`. The reason is that such names **can be defined but can never be referenced**: after `ax: nop`, `jmp ax` encodes `FF E0` (indirect jump through a register); after `byte:`, `jmp byte` reports that a size prefix requires a memory operand. Register matching is case-insensitive (`AX:` also errors), while symbols themselves are case-sensitive (`Foo` and `foo` are two symbols). Mnemonics, pseudo-ops, `far`/`near`/`short`/`strict`/`rel`, the `rep` family, and `lock` **are unrestricted**: they only occupy statement position, and `mov: nop` + `jmp mov` is measured to encode `90 EB FD`, so the label is reachable.
- Local labels are exempt from the previous rule: `.ax` / `.cs` in `.ax:` / `.cs:` are distinct tokens and are not consumed by the register table; measurement confirms they can be defined and referenced normally (ADR-0015).
- A label may occupy a statement alone or prefix a statement (`start: db 1`); several consecutive label prefixes are allowed on one statement, all defined at the current position.
- A label's value is an address: `org base + section's offset in output + offset within section`.
- Duplicate definition of the same full name reports `duplicate symbol`.
- References: identifiers in data pseudo-op operand expressions are looked up by full name; a reference of the form `.name` is first attached to the current ownership base and then looked up. Undefined references report `undefined symbol`.
- Assembler symbols and compile-time names are two namespaces: `#const`/`#var`/formal parameters have already been textually substituted at execution time, so identifiers handed to the assembler are assembler symbols only; `defined()` queries only compile-time bindings, not assembler symbols.

### 9.2 Data Pseudo-Ops

```text
db 1, 2, 0xFF
dw start
dd -1
dq 0x1234
```

- `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz`: each operand is 1/2/4/8/10/16/32/64 bytes wide, emitted little-endian.
- `float`/`double`: each operand is 4/8 bytes, emitted as an IEEE-754 bit pattern little-endian. An operand may be a floating-point literal (optionally with unary `+`/`-`), an integer expression (taking its low 32/64 bits as the bit pattern), or an integer bit-pattern literal (such as `float 0x3f800000`); values outside the target width report an error. Floating-point literals are legal here, in `dd`/`dq`/`dt`/`do` under `--syntax=tatum`, and in wide-data initializers (next item).
- **`tatum` float initializers** (ADR-0278 D1): under `--syntax=tatum`, `dd`/`dq` accept a bare float literal with the same bytes as the NASM dialect (`dd 1.5` → `00 00 C0 3F`), and `dd`/`dq`/`dt`/`do` additionally accept a **float constant expression** mixing literals, integers and `+` `-` `*` `/` with parentheses. Expression results are evaluated in binary64 and then converted by integer bit manipulation: `dq` writes the binary64 pattern, `dd` rounds binary64 → binary32 with ties-to-even and reports `AS298` when the value is not representable, and `dt`/`do` widen the binary64 value exactly to the 80-bit x87 and 128-bit binary128 formats (a binary64 always fits both exponent ranges). Diagnostics: `AS296` division by zero, `AS297` unsupported operator or non-numeric operand, `AS298` non-finite or unrepresentable result, `AS137` symbol reference. A bare literal keeps its existing exact path (`dt`/`do` decimal conversion, NASM `dd`/`dq`), `db`/`dw`/`dy`/`dz` still reject floats, and the `nasm`/`masm`/`asm86` dialects are unchanged.
- **Wide-data initializers** (ADR-0198, ADR-0199): `dt`/`do`/`dy`/`dz`, consistent with NASM 3.02, **do not accept integer** operands and report `AS275`. A floating-point initializer for `dt` writes the 80-bit x87 extended bit pattern (explicit integer bit), and `do` writes the 128-bit quadruple-precision pattern (implicit integer bit); decimal and hex literals are rounded exactly with round-half-even; values above the maximum finite value write Inf, underflow writes 0 or a subnormal, and `-0.0` keeps its sign bit. `dy`/`dz` have no 256/512-bit floating format and report `AS276` for floating-point operands. String operands are zero-padded to element width (`dt 'abc'` → 10 bytes, `do 'abc'` → 16 bytes).
- Operands are comma-separated expressions, at least one; they are evaluated as int64 at assembly time under §8.3. Expression atoms allow numbers, identifiers (symbol references), `$`, and multi-byte character constants; quoted tokens (all three quote forms) are emitted **as strings** byte by byte (no appended NUL) and may appear in `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` (next item); in instruction operands they are errors, and in call form an error.
- **Empty declarations** (TC-228 / ADR-0168): a bare `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` line (no operand) matches NASM 3.02 — success, emits 0 bytes, produces no output statement; NASM's `db-empty` warning is not introduced here. Operand forms for `dt`/`do`/`dy`/`dz` follow the previous item (strings allowed; integers rejected; `dt`/`do` floating writes 80/128 bits, `dy`/`dz` floating rejected) and no longer fall to `AS121`.
- **Standalone `o16`/`o32` lines** (TC-228 / ADR-0168): consistent with NASM 3.02, a prefix may occupy a statement on its own; this repo processes each line using the same `want_size_prefix` criterion — emit one `0x66` when 16 bits are requested but current mode is not `bits 16`, or when 32 bits are requested in `bits 16`; otherwise emit 0 bytes. **Not persistent**: the next statement's operand size is unaffected (`o16\nmov eax, 1` encodes `66 b8 01 00 00 00`); multiple prefixes on one line (`o16 o32`) and "prefix modifying an instruction" (`o16 nop`) still follow existing paths and report `AS121`/`PA006`, evaluated separately. A standalone **`o64` line** (TC-398 / ADR-0249) emits `0x48` (REX.W) under `bits 64` and reports `AS185` under `bits 16`/`bits 32`; `a16`/`a32` remain out of scope.
- String operands are emitted verbatim from decoded bytes and may mix with other expressions; an empty string emits no bytes. When width > 1 they are **zero-padded** to a multiple of element width (`dw 'abc'` → `61 62 63 00`, `dd "ab"` → `61 62 00 00`, `dt 'abc'` → 10 bytes), matching NASM (ADR-0031 D7, ADR-0198 D3).
- `$`: current position, valued as `org base + section output offset + offset within section`; within one statement it is evaluated in operand write order.
- `$$`: start address of the current section, valued as `org base + that section's output offset` (offset 0 within the section for object formats). `$ - $$` is therefore always the offset within the section, synonymous with NASM (ADR-0073 D2).
- `times count statement`: repeat **one** statement count times (ADR-0073 D1). The body may be a data pseudo-op (`times 4 db 0`) or an instruction (`times 3 nop`); it may not carry a label, may not be `org`/`section`/`align`/`bits`/`cpu`/`global`/`extern`/`type`, and may not nest `times`. count is a **critical expression**: evaluated during layout (pass 1) and may rely only on literals, `$`, `$$`, and labels already addressed **before** this statement — forward references and undefined symbols report `AS242` naming the symbol, negatives report `AS243`, the limit is shared with `%rep` via `--max-rep`, and `times 0 db 0` is legal (0 bytes). A typical use is fixed-size boot-sector padding: `times 510 - ($ - $$) db 0` followed by `dw 0xAA55` gives exactly 512 bytes, with padding automatically tracking code changes.
- `resb`/`resw`/`resd`/`resq`/`rest`/`reso`/`resy`/`resz count`: reserve count elements of 1/2/4/8/10/16/32/64 bytes, written as zeros in flat binary. count must be a constant determinable in pass 1, may not reference symbols or `$`, and may not be negative. To repeat content by bytes use `times` (previous item); to repeat arbitrary statement blocks use `#repeat`.
- `align n[, fill]`: align the current section's offset to n bytes, with n a positive power of two. Fill bytes default to 0; the second operand may specify them (under `db`'s value range). Alignment affects only the current section and does not change others.
- Value range: an N-bit width accepts values in `[-(2^(N-1)), 2^N - 1]` and writes their low N bits; out of range reports `value out of range`.
- Pseudo-op names are case-insensitive; labels and symbol names are case-sensitive.

### 9.3 `org`, `section`, and `cpu`

- `org expr`: set the start address (default 0). It must be the first assembly statement in the program (no labels, data, `section`, or other output-producing statements before it) and may appear at most once; the expression contains only constants (no symbols or `$`). `cpu` emits no output and may appear before `org`. **Empty `org`** (TC-228 / ADR-0168) is an exception: NASM 3.02 treats it as a warning about a multi-line macro not taking 0 arguments, equivalent to an empty statement; this repo likewise accepts it, emits 0 bytes, sets no origin, does not mark "org used", is not subject to the first-statement rule, and does not check output format.
- Under object formats (`-f elf64` / `-f win64`), `org` reports `org requires flat binary output` (relocatable section addresses are decided by the linker, and addresses within sections start at 0); symbol values under object formats are offsets within their section (under flat binary they remain `org base + section output offset + offset within section`).
- `section name` / `section .name`: switch to the current section, creating it if absent. The default section is `.text`. A section switch itself emits no bytes. Section names accept internal dots (ADR-0274 / TC-454) following the grammar `^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$` (max 255 bytes; no consecutive or trailing dots), so layered names such as `.text.boot`, `.data.ro_after_init`, `.bss.stack`, and `.rodata.str1.1` are valid. This applies to all assembly dialects; a malformed name reports AS295, while a missing name still reports AS149 and trailing tokens after a valid name still report AS153.
- `cpu name`: set the CPU capabilities allowed for subsequent instructions from this statement onward; emits no bytes. With no `cpu`, there is no restriction; later `cpu` overrides earlier settings and affects only subsequent statements. Names are case-insensitive and ignore `-`, `_`, and `.` when compared (so `sse4.1` and `sse41` are equivalent).
  - Name resolution: first look in the `[cpu]` table by model name or alias, then in `[isa]` keys. Instruction-set level names (such as `sse4.1`, `avx2`, `x86-64`) have no mode upper bound and may be used across modes; model names are constrained by `max_bits` (below).
  - Instruction-set levels (`[isa]`, accumulated along `parent` chains, with higher levels including lower ones): `cx8`, `cx16`, `sse`, `sse2`, `sse3`, `ssse3`, `sse4.1`, `sse4.2`, `rdtscp`, `popcnt`, `movbe`, `abm`, `avx`, `xsave`, `rdrand`, `bmi1`, `avx2`, `rdseed`, `pku`, `avx512f`; orthogonal extensions (not on that chain, requiring explicit model enablement): `amd3dnow` (3DNow!), `sse4a`, `fma`, `fma4` (AMD FMA4), `f16c`, `bmi2`, `adx`, `aes`, `pclmul` (PCLMULQDQ), `sha` (SHA), `fsgsbase` (FSGSBASE), `vmx` (VMX), `cet` (CET), `fxsr` (FXSAVE/FXRSTOR; Intel's CPUID.01H:EDX.FXSR and SSE bits differ, and the K6/Athlon generation must be able to distinguish them), `avx512cd`, `avx512bw`, `avx512dq`, `avx512vl`, `avx512er`, `avx512pf`, `avx512ifma` (IFMA), `avx512vbmi` (VBMI), `avx512vp2intersect` (VP2INTERSECT), `avx512vbmi2` (VBMI2, `CPUID.(EAX=7,ECX=0):ECX[6]`), `avx512bitalg` (BITALG, `CPUID.(EAX=7,ECX=0):ECX[12]`), `avx512vpopcntdq` (VPOPCNTDQ, `CPUID.(EAX=7,ECX=0):ECX[14]`), `avx512vnni` (VNNI, `CPUID.(EAX=7,ECX=0):ECX[11]`), `gfni` (GFNI, Galois-field affine transforms and multiply, `CPUID.(EAX=7,ECX=0):ECX[8]`), `vpclmulqdq` (VPCLMULQDQ, `CPUID.(EAX=7,ECX=0):EBX[10]`, starting with Ice Lake; the 512-bit EVEX form additionally needs `avx512f`), `prefetchw` (PREFETCHW, `CPUID.80000001H:ECX[8]`), `prefetchwt1` (PREFETCHWT1, `CPUID.(EAX=7,ECX=0):ECX[0]`, currently only `knl` has it), `rdpid` (RDPID, `CPUID.(EAX=7,ECX=0):ECX[22]`), `cldemote` (CLDEMOTE, `CPUID.(EAX=7,ECX=0):ECX[25]`), `movdir` (MOVDIRI/MOVDIR64B, `CPUID.(EAX=7,ECX=0):ECX[27]` and `ECX[28]`), `ptwrite` (PTWRITE, `CPUID.(EAX=14H,ECX=0):EBX[4]`), `uintr` (UINTR/SENDUIPI, `CPUID.(EAX=7,ECX=0):EDX[5]`), `waitpkg` (WAITPKG/UMONITOR/UMWAIT/TPAUSE, `CPUID.(EAX=7,ECX=0):ECX[5]`), `enqcmd` (ENQCMD/ENQCMDS, `CPUID.(EAX=7,ECX=0):ECX[29]`), `avx512fp16` (AVX-512 FP16, `CPUID.(EAX=7,ECX=0):EDX[23]`), `avx512bf16` (AVX-512 BF16, `CPUID.(EAX=7,ECX=1):EAX[5]`), `avx10-1` (AVX10.1, `CPUID.(EAX=24H,ECX=0):EBX[7:0] ≥ 1`), `avx10-2` (AVX10.2, version ≥ 2; parent includes `avx10-1`), `avxneconvert` (AVX-NE-CONVERT, `CPUID.(EAX=7,ECX=1):EDX[5]`, parent `avx`), `avx10vnniint8` (AVX10.2 VNNI-INT8, `CPUID.(EAX=7,ECX=1):EDX[4]`, parent `avx10-2`), `avx10vnniint16` (AVX10.2 VNNI-INT16, `CPUID.(EAX=7,ECX=1):EDX[10]`, parent `avx10-2`), `lkgs` (LKGS, `CPUID.(EAX=7,ECX=0):ECX[18]`), `prefetchi` (PREFETCHI, NASM manual's PREFETCHIT0/1 feature flag), `movrs` (MOVRS, NASM manual's MOVRS/PREFETCHRST2 feature flag), `avxvnni` (AVX-VNNI VEX form, `CPUID.(EAX=7,ECX=1):EAX[4]`, parent `avx`), `avxvnniint8` (AVX-VNNI-INT8 VEX form, `CPUID.(EAX=7,ECX=1):EDX[4]`, parent `avx`), `avxvnniint16` (AVX-VNNI-INT16 VEX form, `CPUID.(EAX=7,ECX=1):EDX[10]`, parent `avx`), `tbm` (TBM, `CPUID 8000_0001H:ECX[21]`), `lwp` (LWP, `CPUID 8000_0001H:ECX[15]`), `xop` (XOP, `CPUID 8000_0001H:ECX[11]`), `kl` (Key Locker, `CPUID.07H:ECX[23]`), `aeskle` (AESKLE, `CPUID.19H:EBX[0]`, parent `kl`), `widekl` (WIDE_KL, `CPUID.19H:EBX[2]`, parent `aeskle`), `amx-tile` (AMX-TILE, tile configuration and tilezero/tileloadd etc., parent `-`), `amx-int8` (AMX-INT8, parent `amx-tile`), `amx-bf16` (AMX-BF16, parent `amx-tile`), `amx-fp16` (AMX-FP16, parent `amx-tile`), `amx-fp8` (AMX-FP8, parent `amx-tile`), `amx-transpose` (AMX-TRANSPOSE, parent `amx-tile`), `amx-movrs` (AMX-MOVRS, parent `amx-tile`), `amx-complex` (AMX-COMPLEX, parent `amx-tile`), `amx-tf32` (AMX-TF32, parent `amx-tile`), `amx-avx512` (AMX-AVX512, parents `amx-tile` and `avx512f`), `sha512` (SHA-512 extension, `CPUID.(EAX=7,ECX=1):EAX[0]`, parent `avx`), `sm3` (SM3, `CPUID.(EAX=7,ECX=1):EAX[1]`, parent `avx`), `sm4` (SM4, `CPUID.(EAX=7,ECX=1):EAX[2]`, parent `avx`), `rao-int` (RAO-INT, `CPUID.(EAX=7,ECX=1):EAX[3]`, parent `i686`), `avx512bmm` (AVX-512BMM, the vbitrev instruction in manual F.1.115, `CPUID.(EAX=7,ECX=1):EAX[6]`, dual parents `avx512f,avx512vl`), `apx` (APX stack-operation family: EVEX map4 push2/pop2 and REX2 pushp/popp, including EGPR r16–r31, parent `x86-64`). There are also low-level keys `x87`, `mmx`, `i8086`, `i80186`, `i286`, `i386`, `i486`, `i586`, `i686`, usable individually. `avx5124fmaps` (AVX512-4FMAPS, `CPUID.(EAX=7,ECX=0):EDX[2]`) and `avx5124vnniw` (AVX512-4VNNIW, `CPUID.(EAX=7,ECX=0):EDX[3]`) are separate bits with parent `avx512f`. On the system/virtualization side there are nine more keys — `invpcid`, `serialize`, `wbnoinvd`, `svm`, `sgx`, `sev` (parent `svm`), `clzero`, `monitorx`, `rdpru` — each gated independently by its corresponding CPUID bit; `svm` and `vmx` cannot substitute for each other. `i80186` denotes the integer instructions added by the 186 (no-operand instructions, pushing an 8-bit immediate, immediate shifts, three-operand multiply, etc.), and `i286` and higher keys **include** it through the `parent` chain — `cpu 286` can encode these instructions, `cpu 8086` cannot; for the concrete list and diagnostics see 9.6.
  - `vaes` (VAES) and `avx10-1` are the only two keys with **two parents**: VAES hardware implies both AVX and AES-NI, so `cpu vaes` lights three bits; `avx10-1` provides AVX-512 instruction sets at 128/256 bits with parents `avx512f,avx512vl`, and `avx10-2` in turn takes `avx10-1` as parent. Key IDs use `-`, and on a `cpu` line `avx10.1`/`avx10.2` are equivalent to `avx10-1`/`avx10-2` (comparison ignores `.`/`-`/`_`). Hardware support for 512-bit AVX10 is optional; this implementation approximates it as "key present means 512 bits usable".
  - x86-64 baseline: `x86-64`, `x64`, `generic64`, `baseline` (including SSE2).
  - CPU models: the `[cpu]` table has 62 entries — 59 actual models plus the three x86-64 baseline names above; some models have aliases (such as `386`, `p4`, `athlon64`).
    - 16-bit: `8086`, `8088`, `80186`, `80188`, `80286`.
    - 32-bit: `386dx`, `386sx`, `486dx`, `486sx`, `486dx2`, `486dx4`, `pentium`, `pentium-pro`, `pentium-mmx`, `pentium2`, `pentium3`, `pentium4`, `pentium-m`, `am386`, `am486`, `am5x86`, `k5`, `k6`, `k6-2`, `k6-3`, `athlon`, `athlon-xp`.
    - 64-bit: `prescott`, `core`, `core2`, `penryn`, `nehalem`, `westmere`, `sandybridge`, `ivybridge`, `haswell`, `broadwell`, `skylake`, `kabylake`, `coffeelake`, `icelake`, `cometlake`, `tigerlake`, `alderlake`, `raptorlake`, `skylake-avx512`, `cascadelake`, `sapphirerapids`, `knl` (Xeon Phi x200, alias `xeon-phi-x200`), `k8`, `k10`, `bulldozer`, `piledriver`, `steamroller`, `excavator`, `zen`, `zen2`, `zen3`, `zen4`.
    - Among these, the canonical names of `386dx`, `386sx`, `486dx`, `486sx`, `486dx2`, `486dx4` start with a digit and contain letters, so the lexer treats them as numeric literals and reports `invalid numeric literal`; a `cpu` directive must use alphabetic aliases: `i386dx`, `i386sx`, `i486dx`, `i486sx`, `i486dx2`, `i486dx4`.
  - Mode restrictions: a model's executable widths must cover the current `bits` (next item): under `bits 64`, a model whose `max_bits` is below 64 (the 16/32-bit models above) reports `cpu '...' cannot execute 64-bit code`; under `bits 16`, models with `max_bits` 16 (`8086`/`8088`/`80186`/`80188`/`80286`) may be used.
  - `data_bus` and `addr_bus` are informational only and do not gate capabilities (386SX and 386DX have identical instruction encoding).
  - `cpu all`: remove restrictions.
  - An instruction whose required extension is not in the current capability set reports an error, for example `instruction 'roundss' requires SSE4.1, which is not enabled by cpu 'x86-64'`. A data row may register a form as requiring **multiple** extensions (`feat` column written `a+b`, see `vaes+avx512f` in `tools/insns.dat`); the diagnostic then lists all gaps as a bit sequence: `instruction 'vaesenc' requires AVX-512F and VAES, which is not
    enabled by cpu 'vaes'`. When the form matches but capabilities are insufficient, the capability gap takes priority and does not degrade into "operand must be xmm/ymm".
  - AVX-512VL: when an EVEX form's effective vector length is below 512 bits (xmm/ymm), hardware requires `avx512vl`; therefore even if a data row registers only `avx512f`/`avx512bw`/`avx512dq`, such forms additionally require `avx512vl`, otherwise `instruction 'vaddps' requires AVX-512VL, which is not enabled by cpu 'avx512f'`. Two exceptions: 512-bit (zmm) forms do not need `avx512vl`; scalar forms with LL ignored (`.LIG.` in data rows, such as `vaddss xmm1{rz-sae}, xmm2, xmm3`) belong only to `avx512f`. Inputs with no decorator and a VEX equivalent (such as `vaddps xmm1,
    xmm2, xmm3`) hit the VEX form and are unaffected. `avx512vl` itself includes
    `avx512f` but not `avx512bw`/`avx512dq`; when BW/DQ and VL are both needed, use a model name such as `skylake-avx512`.
  - Data sources: the `[isa]` and `[cpu]` tables in `tools/cpus.dat` (keys, display names, parent keys, categories, minimum width; and models, aliases, vendors, years, maximum width, data bus, address bus, ISA key lists); `tools/gen_cpu_tables.py` generates `src/lang_cpu_tables.h`. The capability mask is 128 bits (two 64-bit words) and `[isa]` is limited to 128 keys. Extensions for instructions migrated to the mode database (see `tools/insns.dat`) are registered with instruction data. Adding a model or adjusting an extension requires only editing data files and regenerating.
- Flat binary output: sections are concatenated in first-appearance order, statements within a section in order, with no alignment padding between sections.
- Section attributes (`-f elf64` only): `section name(exec, write, alloc,
  progbits|nobits, align=N)`, with a comma-separated attribute list inside parentheses — type `progbits` (default, has file contents) | `nobits` (no file contents, size only), mutually exclusive and an error if both appear; flags `exec`, `write`, `alloc` (boolean, independently overriding defaults); and `align=N` (N a positive power of two, defaulting to the section's natural alignment, next item).
- Recognized defaults: exact spelling `.text`→exec+alloc (natural alignment 16), `.data`→write+alloc, `.bss`→nobits+write+alloc (natural alignment 8), `.rodata`→alloc (natural alignment 8), `.tdata`→progbits+write+alloc+TLS (natural alignment 8), `.tbss`→nobits+write+alloc+TLS (natural alignment 8); all other section names default uniformly to alloc/progbits/noexec/nowrite/align=1. **Natural alignment is also raised by content**: `db`/`dw`/`dd`/`dq` and `float`/`double` raise the current section to 1/2/4/8 respectively (ADR-0031 D6), so after writing a `dq` in `.data`, alignment is at least 8. Explicit attributes override independently. The implicit default section when `section` is never written is `.text`, using its recognized defaults.
- **TLS sections (ADR-0283 D4)**: under ELF64 object output, `.tdata` and `.tbss` carry SHF_TLS (0x403 with `write`/`alloc`) and symbols defined in them get STT_TLS; `.tbss` is `nobits`. Under `--syntax=nasm` with ELF64 object output, `expr wrt ..tpoff` emits R_X86_64_TPOFF32 (4-byte non-PC field, symbol value as addend) for local-exec thread-local addressing such as `mov eax, [fs:sym wrt ..tpoff]`; a width/PC-relative misuse reports AS256, and any format other than ELF64 (including ELF32) reports AS020.
- Attributes may be declared only when a section first appears; writing attributes when reopening an existing section reports `section '<name>' attributes already declared` (to prevent silent override); reopening without attributes is a pure switch.
- **COFF COMDAT declarations** (ADR-0278 D2; `--syntax=tatum` with `-f win64`/`-f win32` only): the attribute list also accepts `comdat=<selection>`, `leader=<symbol>`, and `assoc=<section>`. Selections are `nodup` (1), `any` (2), `same_size` (3), `exact` (4), `assoc` (5), and `largest` (6), matched case-insensitively. Selections 1–4 and 6 require `leader=` naming a label that is defined in the same section and declared `global`; the writer ORs `IMAGE_SCN_LNK_COMDAT` into the section flags and fills the section-symbol aux fields `Number` (0) and `Selection` (1–6), leaving the leader a normal external symbol. `comdat=assoc` requires `assoc=` naming an already declared, non-`assoc` COMDAT section and rejects `leader=`; it only records the 1-based associated section number in `Number` (the linker copies that section's liveness). Any violation — unknown selection, missing/undefined/non-global leader, missing/self/unknown/non-COMDAT association, or `assoc=` on another selection — reports `AS300` at the `section` line; using these attributes outside `--syntax=tatum` or outside COFF output reports `AS299`; repeating an attribute reports `AS148`. Sections without these attributes keep byte-identical COFF output, and `src/link/` is unchanged (the existing COFF COMDAT reader applies selections 1–6).
- `resb` family in a `nobits` section writes no file bytes and only increases section size; in a `progbits` section it writes zeros (same as current flat binary behavior); `align` padding bytes likewise write no file bytes in `nobits`. For `align n` inside a section under elf64, `sh_addralign` takes max(attribute `align=N`, in-section `align` directive value, natural alignment of content), while fill bytes are still written in the file.
- Writing section attributes under flat binary reports `section attributes require elf64 output`.
- `bits 16|32|64`: set the code width for subsequent instructions from this statement; emits no bytes, default `bits 64`. A file may switch multiple times, and each statement is encoded at the width in effect:
  - `bits 64` (default): default operand 32 bits, 16-bit operands get `0x66`; memory operands use 64-bit base/index (`[rax+rbx*2+8]`, with scale and SIB); near branches/calls are rel32; REX and all VEX/EVEX encodings are available.
  - `bits 16`: default operand 16 bits, with **no** `0x66` for 16-bit operands; memory operands use 16-bit combination-register encoding (`[bx+si]`, `[bp+di+4]`, absolute `[0x1234]` disp16), with no SIB and no scaled index; near branches/calls are rel16. 32/64-bit registers and 64-bit-only encodings (`cdqe`/`cqo`/`swapgs`, `movsq`) report errors, and `[rel ...]` is unavailable.
  - `bits 32` (ADR-0024): default operand 32 bits, default address 32 bits, no REX (`mov eax, ebx` = `89 D8`); 16-bit operands get `0x66` and 16-bit addresses `0x67` (`mov ax, [bx]` = `67 66 8B 07`); near branches/calls are rel32; segment overrides and segment-prefix words are usable; 64-bit operands, REX registers (`r8d`…, `xmm8`…, `spl`/`bpl`/`sil`/`dil`), and `[rel ...]` report errors with text containing `in 32-bit mode` or `in 16-bit mode`. Register availability is identical for all forms and operand positions — writing in ModRM.rm or ModRM.reg is equally rejected (ADR-0041).
  - Width and output format are strictly coupled (ADR-0048 D2 / ADR-0223 / ADR-0224): `bits 16` supports flat binary and `-f omf` (`-f elf64` reports `bits 16 requires flat binary output`, other object formats `format '...' requires bits 64|32`); `bits 32` supports flat binary, `-f elf32|win32|macho32`, and `-f omf` (`-f elf64` reports `bits 32 requires flat binary output`, `-f win64|macho64` reports `format 'win64' requires bits 64`); `bits 64` supports only flat binary and `-f elf64|win64|macho64` (the three 32-bit formats report `format 'elf32' requires bits 32`, and `-f omf` reports `format 'omf' requires bits 16 or bits 32`). The default width of the three 32-bit formats is **32**, and `-f omf` defaults to 16, so `bits 32`/`bits 16` need not be explicit; one `-f omf` module may mix 16/32-bit sections, expressed per section by the P bit in SEGDEF, and multiple `bits` directives in one section use the last one.

### 9.3.1 `reflect start, end`

- `reflect start, end` (default tatum dialect only, ADR-0251) is a bare directive: it appends one fixed 24-byte record to the read-only allocatable section `.tatum.symtab` and the label name to the companion NUL-terminated, per-object deduplicated section `.tatum.strtab`. It never switches or writes into the current section.
- Operands are label names under the §9.1 label reference rules (`.name` locals resolve against the current ownership base); exactly two operands are required. Both labels must be defined in this object and lie in the same section; `end` is one past the last byte of the range and `start == end` (empty range) is allowed. The record name is the `start` label's name. Diagnostics: `AS289` (not two label operands), `AS290` (label not defined in this object), `AS291` (operand is `extern`), `AS292` (labels in different sections), `AS293` (`end` precedes `start`), `AS294` (unsupported output format, message names the format).
- Record layout (little-endian): offset 0 `u64` `start` VMA, offset 8 `u64` `end` VMA, offset 16 `u32` offset of the name in `.tatum.strtab`, offset 20 `u32` flags (0; reserved). `.tatum.symtab` has alignment 8 and `.tatum.strtab` alignment 1; both are `PROGBITS` with alloc and read-only attributes.
- Passes: pass 1 reserves 24 bytes per record and interns the name so section sizes are stable; pass 2 validates the labels and fills the record. In `-f bin` the addresses are final (`org base + section output offset + label offset`); in object output the two address fields are standard symbol relocations (ELF64 `R_X86_64_64`, COFF AMD64 `ADDR64`) and carry zero addends.
- Format scope: `-f bin`, `-f elf64` and `-f win64` only; `macho64`, `elf32`, `win32`, `macho32` and `omf` report `AS294` at directive dispatch. Dynamic ELF (`tatum-link -l`) rejects a metadata section at link time with `LK009`. `times` cannot repeat `reflect` (`AS242`). Names outside the default tatum dialect keep the shared dialect behavior (`AS121` for `reflect`).
- Linking: `tatum-link` merges `.tatum.symtab` and `.tatum.strtab` in input order, adds each source object's string-table base in the merged string table to that object's record `name_off` values, and does not deduplicate strings across objects. Malformed metadata (record block not a multiple of 24 bytes, missing companion string table, `name_off` outside the object's string table) reports `LK008`. The four boundary symbols `__tatum_symtab_start`, `__tatum_symtab_end`, `__tatum_strtab_start` and `__tatum_strtab_end` are synthesized under the ADR-0245 rules (only when referenced and not defined; a missing section yields a zero-length range at address 0; user definitions win). Output section order is `.text → .rodata/.rdata → .tatum.symtab → .tatum.strtab → .data → .bss` in ELF64, PE32+ and flat binary; PE section headers truncate both names to `.tatum.s`. With no `reflect` directive neither section is emitted and every output stays byte-identical.

### 9.4 Symbol Resolution

- Two passes: pass 1 computes each statement's size and collects symbol definitions; pass 2 evaluates expressions and writes bytes. Forward references are allowed.
- A data pseudo-op's size depends only on operand count and width, not expression values. An instruction's size is determined by mnemonic and operand shape (register width, explicit size prefix, direct/indirect branch); direct branches need iterative layout under automatic relaxation so each branch stabilizes between rel8 and rel32 before symbol values are fixed (see 9.5).
- Symbol values are determined after pass 1 layout stabilizes and pass 2 changes no statement sizes.
- `global name[, ...]` / `extern name[, ...]`: comma-separated identifier lists; `.name` is first attached to the current ownership base per 9.1.
  - `global x` may appear before the definition of `x:` (forward declaration); at end of pass 1 it is checked that `x` is defined in the file.
  - `extern` is a file-scope declaration: references to a symbol may appear before the `extern` directive; declaration and reference order is irrelevant — binding and relocation do not depend on order (the symbol table's internal order still follows declaration order, with externs placed sequentially in the GLOBAL group).
  - Validation rules (all applied at end of pass 1): (1) `global x` with `x` undefined → `global symbol 'x' is not defined`; (2) `extern x` with `x` defined in the file → error (extern conflicts with definition); (3) the same symbol both `global` and `extern` → error; (4) repeated `extern x` / repeated `global x` → idempotent and allowed; (5) no implicit extern: a reference to an undefined symbol not declared extern still reports `undefined symbol`.
  - A declared extern enters the symbol table (SHN_UNDEF) even if never referenced.
  - Under object formats, `global` symbols have binding=GLOBAL and other labels LOCAL (COFF `StorageClass`: global and extern are `EXTERNAL`, local is `STATIC`). Under flat binary, `global`/`extern` in the default dialect reports an error (`'global' requires an object format …` style, consistent with `org` errors); under `--syntax=nasm`, untyped declarations are accepted (ADR-0086) and typed ones report `AS253`.
  - Symbol type defaults to `STT_NOTYPE` (COFF `Type = 0`); use `type` for function/object, next item.
- `type name kind`: mark a symbol's type (ADR-0046), with `kind` = `function` or `object` (case-insensitive). One statement declares one symbol.
  - Name operands follow 9.1 reference rules, so `.name` is allowed (`type .loop function` attaches to the current ownership base).
  - It may apply to **any** symbol: a defined non-global label, a `global` symbol, or an `extern` symbol; it may appear before the definition (validated uniformly at end of pass 1).
  - Landing: `function` → ELF `STT_FUNC`, COFF `Type = 0x0020`; `object` → ELF `STT_OBJECT`, COFF `Type = 0` (COFF's `IMAGE_SYM_TYPE_*` are basic type codes for debug symbols, not read by the linker, and MSVC likewise writes 0 for data symbols). **Deliberate difference from NASM**: NASM's win64 backend rejects `object`/`data`, while this assembler accepts them so the same source assembles under both `-f
    elf64` and `-f win64`.
  - Checks: a symbol with neither definition nor `extern` reports `type symbol 'x' is not defined`; an unknown type word reports `unknown symbol type '…'; expected 'function' or 'object'`; repeating the same type on one symbol is idempotent, while a different type reports `symbol 'x' already has type '…'`. Under flat binary it reports `'type' requires an object format (elf64, win64 or macho64)`.
  - It does not change symbol size: `st_size` remains 0 (ADR-0046 D6).
  - Under macho64 it is **accepted but emits no bytes**: `nlist_64` has neither a size field nor function/object type bits (ADR-0047 D7).
- Expression-level rules (object formats): pure constants (numbers, differences of labels in the same section, `$` minus a same-section label) produce no relocation; `sym`, `sym±constant`, `constant±sym` produce a relocation against sym with addend = constant part; `$` as a written value produces a relocation against the section symbol with type by write width; same-section label differences are the only resolved context (computable at assembly time); cross-section differences, `sym1 + sym2`, `ext1 - ext2`, and multiplication/division involving symbols are errors (externs may only be ± a pure constant).
- Under elf64 any symbol reference (including local labels) produces a relocation and is not resolved; the exception is local short branches, which still relax (distance known after two passes → direct encoding, no relocation), with extern targets fixed to near.
- Write shape → relocation type table (addend is the value written into the field):

  | Write shape | Relocation | Addend |
  | --- | --- | --- |
  | `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | off |
  | `mov r64, sym` (64-bit target immediate) | `R_X86_64_64` (forces movabs form, not C7 imm32sx) | 0 |
  | `mov r32, sym` | `R_X86_64_32` | 0 |
  | Direct `call`/`jmp`/`jcc sym` (near branch with symbol reference; local labels also) | `R_X86_64_PLT32` | `disp field value − 4` |
  | Memory `[sym+off]` (default RIP-relative) | `R_X86_64_PC32` | `off − 4` |
  | `[abs sym]` (explicit absolute) | `R_X86_64_32S` | 0 |
  | `$` written to data/immediate | Relocation against section symbol (SECTION symbol), type by width | offset within section (field value) |

- `constant − sym` semantics: addend = constant part and link result = S + addend (the symbol always participates with a plus sign, including `-sym` and `5 - sym`), matching NASM for cross-checking.
- Format restrictions (reported at emission with line/column): `-f win64` rejects 8/16-bit relocations (`COFF (win64) has no 8-bit relocation`); `-f macho64` rejects 8/16-bit relocations and **all 32-bit absolute addressing** (`dw`/`dd sym`, `mov eax, sym`, `[abs sym]` all report `Mach-O (macho64) has no 32-bit absolute
  relocation; use a 64-bit absolute or RIP-relative form`), ADR-0045
  D4 / ADR-0047 D5.
- Restrictions of 32-bit formats (ADR-0048): all three **reject 64-bit relocations** (`dq sym` reports `<format> has no 64-bit relocation; use 'dd' or a
  64-bit output format`); `-f win32` additionally rejects 8/16-bit (
  `COFF (win32) has no 16-bit relocation`); `-f elf32` and `-f macho32` support 8/16-bit, and macho32 also **allows** 32-bit absolute addresses. Mapping of internal types to each format is in [`design-object-files.md`](design-object-files.md) §9.
- OMF restrictions (ADR-0223 / ADR-0224): 16-bit sections accept only 16-bit absolute (`LANG_R_X86_64_16`) and near `call`/`jmp` (`LANG_R_X86_64_PLT32`) relocations; 32-bit sections additionally accept 32-bit absolute (`LANG_R_X86_64_32`/`32S`, `LOC=9`, M=1) and 32-bit self-relative (`LANG_R_X86_64_PLT32`, `LOC=9`, M=0); symbol references in 8/64-bit fields at any width report `OMF (omf) has no N-bit relocation in N-bit mode; use 16-bit fields, 32-bit fields or near call/jmp` (`AS020`); `bits 64` with `-f omf` reports `format 'omf' requires bits 16 or bits 32` (`AS283`).
- Fields carrying relocations skip value-range checking (the value is known only at link time); pure constants keep the existing checks. `float`/`double` and instruction imm8 with symbol references are always errors.
- Addressing defaults: under `-f elf64|win64|macho64` (always `bits 64`) memory operands default to RIP-relative (`mov rax, [sym]` means `[rel sym]`), with `[rel ...]`/`[abs ...]` as explicit overrides; `bits 32` (flat binary and the three 32-bit formats) keeps absolute addressing — i386 has no RIP-relative, so `[sym]` is `disp32` (ADR-0048 D3), and absolute address forms may relocate as `R_386_32`/`DIR32`/`VANILLA`.

### 9.5 Instruction Encoding

The assembler supports common x86-64 integer and floating subsets, with destination-first operand order (`mov dst, src`).

- Data transfer: `mov`, `movabs`, `lea`, `push`, `pop`.
- Arithmetic/logic: `add`, `adc`, `sub`, `sbb`, `and`, `or`, `xor`, `cmp`, `test`, `inc`, `dec`, `neg`, `not`.
- Integer extension: `movsx`/`movzx` (source width decided by register or memory size prefix; a dword source for `movsx` supports only a 64-bit destination; `movsxd` is an alias of `63 /r`, with the `gpr64` form byte-identical to `movsx rax, r/m32` (ADR-0031 D4) and the `gpr32` form being SDM's `MOVSXD r32, r/m32`, long mode only (ADR-0167)), `imul` (one, two, and three operands), `mul`/`div`/`idiv`, `shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr` (count in `cl` or imm8; `sal` shares `shl` encoding, `rcl`/`rcr` rotate through carry), `cmovcc`, `setcc` (same condition codes as `jcc`), `xchg`, `bswap`.
- Bit operations and conversion: `bt`/`bts`/`btr`/`btc` (bit index in a register or imm8, 16/32/64-bit supported), `bsf`/`bsr`, `cbw`/`cwde`/`cdqe`, `cwd`/`cdq`/`cqo`.
- Procedure frames: `enter imm16, imm8` (`C8 iw ib` — frame size 16 bits, nesting level 8 bits, both immediates fixed-width regardless of mode, and `bits 16` and `bits 64` bytes are identical; frame size accepts symbol references and `-0x8000..0xFFFF`, level accepts `-0x80..0xFF`, with out-of-range reporting rather than truncation) and `leave` (`C9`). Both exist from the 80186 onward and report `instruction '...' requires 80186` under `cpu 8086`.
- No-operand instructions: `int3`, `hlt`, `ud2`, `clc`/`stc`/`cmc`, `cld`/`std`, `lahf`/`sahf`, `xlat`/`xlatb` (`D7`, same encoding: load a byte from `ds:[bx+al]` into `al`, with the no-operand form always using `bx`).
- Control transfer: `jmp`, `call`, `ret`, `nop`, `int`, `syscall`, and conditional jumps `jo`/`jno`, `jb`/`jc`/`jnae`, `jae`/`jnb`/`jnc`, `je`/`jz`, `jne`/`jnz`, `jbe`/`jna`, `ja`/`jnbe`, `js`/`jns`, `jp`/`jpe`, `jnp`/`jpo`, `jl`/`jnge`, `jge`/`jnl`, `jle`/`jng`, `jg`/`jnle`.
- Registers: 8/16/32/64-bit GPRs including high-byte `ah`/`ch`/`dh`/`bh` and low-byte `spl`/`bpl`/`sil`/`dil`; SSE `xmm0`–`xmm15`; AVX `ymm0`–`ymm15`; x87 stack `st` (equivalent `st(0)`), `st(0)`–`st(7)`, and `st0`–`st7` (the latter two spellings are equivalent, ADR-0031 D4; disassembly text uses `st0`). Names are case-insensitive.
- Floating point (SSE scalar): `movss`/`movsd`, `addss`/`addsd`, `subss`/`subsd`, `mulss`/`mulsd`, `divss`/`divsd`, `sqrtss`/`sqrtsd`, `minss`/`minsd`, `maxss`/`maxsd`, `comiss`/`comisd`, `ucomiss`/`ucomisd`, `roundss`/`roundsd` (third operand is an imm8 rounding mode), `cvtsi2ss`/`cvtsi2sd`, `cvttss2si`/`cvttsd2si`, `cvtss2si`/`cvtsd2si`, `cvtss2sd`/`cvtsd2ss`.
- Floating point (SSE/SSE2 packed): `movaps`/`movups`/`movapd`/`movupd`, `addps`/`addpd`, `subps`/`subpd`, `mulps`/`mulpd`, `divps`/`divpd`, `sqrtps`/`sqrtpd`, `minps`/`minpd`, `maxps`/`maxpd`, `andps`/`andnps`/`orps`/`xorps`, `andpd`/`andnpd`/`orpd`/`xorpd`, `unpcklps`/`unpckhps`/ `unpcklpd`/`unpckhpd`, plus imm8 compare/shuffle forms `cmpps`/`cmppd`/`cmpss`/`cmpsd`, `shufps`/`shufpd`, `movmskps`/`movmskpd` (destination is a 32-bit GPR), and packed conversions `cvtps2pd`/`cvtpd2ps`/`cvtdq2ps`/`cvtps2dq`/`cvttps2dq`/ `cvtdq2pd`/`cvtpd2dq`/`cvttpd2dq`. Memory-operand float/integer width is decided by mnemonic or explicit size prefix.
- Approximate reciprocals (TC-165 / ADR-0117): `rsqrtps`/`rsqrtss` (`0F 52`) and `rcpps`/`rcpss` (`0F 53`) are two-operand SSE forms gated by `sse`; VEX `vrsqrtps`/`vrcpps` are two-operand and `vrsqrtss`/`vrcpss` three-operand, gated by `avx`. Results are hardware approximations (less precise than exact `sqrtps`) and are distinct from AVX-512 ER's `vrcp14*`/`vrcp28*`.
- Predicate comparison aliases (TC-164 / ADR-0116, expanded to the full family by TC-166 / ADR-0118): names have the shape `cmp<token><type>` and `vcmp<token><type>` with `type ∈ {ps, pd, ss, sd}`, equivalent to the corresponding `cmpps`/`cmppd`/`cmpss`/`cmpsd` (VEX form with `v` prefix) plus an imm8. imm8 is the SDM predicate number: `0=EQ_OQ`, `1=LT_OS`, `2=LE_OS`, `3=UNORD_Q`, `4=NEQ_UQ`, `5=NLT_US`, `6=NLE_US`, `7=ORD_Q`, `8=EQ_UQ`, `9=NGE_US`, `10=NGT_US`, `11=FALSE_OQ`, `12=NEQ_OQ`, `13=GE_OS`, `14=GT_OS`, `15=TRUE_UQ`, `16=EQ_OS`, `17=LT_OQ`, `18=LE_OQ`, `19=UNORD_S`, `20=NEQ_US`, `21=NLT_UQ`, `22=NLE_UQ`, `23=ORD_S`, `24=EQ_US`, `25=NGE_UQ`, `26=NGT_UQ`, `27=FALSE_OS`, `28=NEQ_OS`, `29=GE_OQ`, `30=GT_OQ`, `31=TRUE_US`; the short names `eq`/`lt`/`le`/`unord`/ `neq`/`nlt`/`nle`/`ord`/`false`/`true`/`ge`/`gt`/`nge`/`ngt` map in order to `EQ_OQ`/`LT_OS`/`LE_OS`/`UNORD_Q`/`NEQ_UQ`/`NLT_US`/`NLE_US`/`ORD_Q`/ `FALSE_OQ`/`TRUE_UQ`/`GE_OS`/`GT_OS`/`NGE_US`/`NGT_US`. Traditional `cmp` accepts only eight short names (immediates 0–7), while `vcmp` accepts all 46 tokens; `eq_oq` accepts only a k-destination (masked destination) form, and its VEX form is rejected just as in NASM (ADR-0191). For example `cmpeqps xmm0, xmm1` encodes `0F C2 C1 00`, `vcmplt_osps ymm0, ymm1,
  ymm2` encodes `C5 F4 C2 C2 01`, and `vcmpeqps k1, xmm0, xmm1` encodes EVEX
  `62 F1 7C 08 C2 C9 00`. Aliases are accepted only in source; disassembly still emits the base mnemonic and imm8; CPU gating matches the base instruction (`sse`/`sse2`/`avx`).
- PCLMULQDQ aliases (TC-169 / ADR-0121): `pclmul{lq,hq}{lq,hq}dq` plus the eight VEX/EVEX names with a `v` prefix are equivalent to `pclmulqdq` (or `vpclmulqdq`) with a fixed imm8 — the first `lq`/`hq` segment selects imm8 bit0 and the second bit4, so `lqlq`=`00h`, `hqlq`=`01h`, `lqhq`=`10h`, `hqhq`=`11h`. For example `pclmulhqhqdq xmm0, xmm1` encodes `66 0F 3A 44 C1 11` and `vpclmulhqhqdq zmm0, zmm1, zmm2` encodes `62 F3 75 48 44 C2 11`. The EVEX form of `vpclmulqdq` covers 128/256/512 bits (**TC-257 / ADR-0194**): default xmm/ymm still use VEX, and source `{evex}` selects EVEX (`{evex} vpclmulhqhqdq xmm0, xmm1, xmm2` encodes `62 F3 75 08 44 C2 11`). Aliases do not accept an immediate operand (`pclmulhqhqdq xmm0, xmm1, 0x11` errors, as in NASM); disassembly still emits the base mnemonic and imm8; gating follows the base instruction (`pclmul`/`avx`).
- Fixed-width and renaming aliases (TC-227 / ADR-0167): `movsxb`/`movsxw`/`movzxb`/`movzxw` are equivalent to `movsx`/`movzx` with the **source** width fixed to 8/16 bits, and a memory source may omit the width word (`movsxb eax, [ebx]` encodes `67 0F BE 03`, `movsxw eax, bx` encodes `0F BF C3`); register sources must be same-width GPRs, and an explicit memory width conflicting with the fixed width is rejected. The 16-bit destination forms of `movsx`/`movzx` (`66 0F BF C3` / `66 0F B7 C3`) have been supported since ADR-0173: `movsx ax, bx` and `movsxw ax, bx` both encode `66 0F BF C3`, while bare memory `movsx ax, [rbx]` still needs an explicit width word (source may be byte or word). `salx` is equivalent to `shlx` (BMI2) and `vbcstnebf16ps` to `vbcstnebf162ps` (`avxneconvert`), with identical bytes, gating, and disassembly to the base instructions; disassembly still emits the base mnemonic.
- FMA permutations and miscellaneous aliases (TC-278): the AMD `123`/`312`/`321` suffixes on `vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` are **pure renames** (`123`→`213`, `312`→`132`, `321`→`231`) with operand order unchanged and bytes identical to the base name (for example `vfmadd312ps xmm0, xmm1, xmm2` encodes `C4 E2 71 98 C2`); numberless forms (`vfmaddps` etc.) are AMD FMA4 (four operands, VEX map3 + `/is4`), see next item. Miscellaneous pure renames: `brkpt`/`int03`→`int3`, `int01`→`int1`, `ud2a`→`ud2`, `ud2b`→`ud1`, `vldqqu`→`vlddqu`, `vmovqqa`→`vmovdqa`, `vmovqqu`→`vmovdqu`, `vmovntqq`→`vmovntdq`; `nop2` (`66 90`) and `ud0`/`ud1` (`0F FF`/`0F B9`, also with `reg,rm` forms) are separate encodings. The VEX legacy names `vldqqu`/`vmovqqa`/`vmovqqu`/`vmovntqq` accept only 256 bits (as in NASM; 128 bits reports `AS105` and explicit narrow memory `AS120`); `ud2a`/`ud2b` likewise inherit `ud2`/`ud1`'s `reg,rm` forms. Aliases are accepted only in source; disassembly still emits the base mnemonic.
- AMD FMA4 numberless names (TC-280 / ADR-0197): 20 mnemonics — the `ps`/`pd`/`ss`/`sd` forms of `vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub` and the `ps`/`pd` forms of `vfmaddsub`/`vfmsubadd` — are VEX 0F3A four-operand forms whose last register is written into the trailing `is4` byte (`imm8[7:4]`, low 4 bits zero). Four operands `dst, src1, src2, src3` use NDS (`vvvv=src1`); three operands `dst, src2, src3` use NDD (`vvvv=dst`, i.e. sugar for `src1=dst`). `W` is not a width bit: with W0 the third operand may be memory (`rm`) and with W1 the fourth may be memory; packed `vx` forms share 128/256 bits and scalar forms are fixed to `xmm` with `m32`/`m64` memory. For example `vfmaddps xmm0, xmm1, xmm2, xmm3` encodes `C4 E3 71 68 C2 30` and `vfmaddps xmm0, xmm1, xmm2` encodes `C4 E3 79 68 C1 20`. The new gate is `fma4`, present only on `bulldozer`/`piledriver`/`steamroller`/`excavator`; disassembly always emits four operands (a three-operand source decodes as `dst, dst, ...`).
- Packed integers (SSE2): `movdqa`/`movdqu` (xmm and xmm/m128), `movd`/`movq` (between xmm and 32/64-bit GPR or memory), `paddb`/`paddw`/`paddd`/`paddq`, `psubb`/`psubw`/`psubd`/ `psubq`, `paddsb`/`paddsw`/`paddusb`/`paddusw`, `psubsb`/ `psubsw`/`psubusb`/`psubusw`, `pmullw`/`pmulhw`/`pmulhuw`/ `pmuludq`/`pmaddwd`/`psadbw`, `pand`/`pandn`/`por`/`pxor`, `pcmpeqb`/`pcmpeqw`/`pcmpeqd`, `pcmpgtb`/`pcmpgtw`/`pcmpgtd`, `punpcklbw`/`punpcklwd`/`punpckldq`/`punpcklqdq` and `punpckhbw`/`punpckhwd`/`punpckhdq`/`punpckhqdq`, `packsswb`/`packssdw`/`packuswb`, `pavgb`/`pavgw`, `pminsw`/ `pmaxsw`, `pminub`/`pmaxub`, `psllw`/`pslld`/`psllq`, `psrlw`/`psrld`/`psrlq`, `psraw`/`psrad` (second operand xmm/m128 or imm8), `pslldq`/`psrldq` (second operand imm8), `pshufd`/`pshuflw`/`pshufhw` (third operand imm8).
- Packed float and duplicate moves (SSE3): `addsubps`/`addsubpd`, `haddps`/`haddpd`, `hsubps`/`hsubpd`, `movsldup`/`movshdup`/ `movddup`, `lddqu` (memory source only), `fisttp` (x87 truncating store to integer), `monitor`/`mwait`.
- Packed integers (SSSE3): `pshufb`, `phaddw`/`phaddd`/`phaddsw`, `phsubw`/`phsubd`/`phsubsw`, `pmaddubsw`/`pmulhrsw`, `psignb`/`psignw`/`psignd`, `pabsb`/`pabsw`/`pabsd`, `palignr` (third operand imm8).
- Packed integers and floats (SSE4.1): `blendps`/`blendpd`/`pblendw`, `blendvps`/`blendvpd`/`pblendvb`, `dpps`/`dppd`, `mpsadbw`, `roundps`/`roundpd` (third operand imm8 for the immediate forms above), `extractps`/`insertps`, `pextrb`/`pextrd`/`pextrq`, `pinsrb`/`pinsrd`/`pinsrq` (register forms r32/r64, memory forms m8/m32/m64), `movntdqa` (memory source only), `packusdw`, `pcmpeqq`, `phminposuw`, `pminsb`/`pminsd`/`pminuw`/`pminud`, `pmaxsb`/`pmaxsd`/`pmaxuw`/`pmaxud`, `pmuldq`/`pmulld`, `pmovsxbw`/`pmovsxbd`/`pmovsxbq`/`pmovsxwd`/`pmovsxwq`/ `pmovsxdq`, `pmovzxbw`/`pmovzxbd`/`pmovzxbq`/`pmovzxwd`/ `pmovzxwq`/`pmovzxdq`, `ptest`.
- SSE4.2: string compares `pcmpestri`/`pcmpestrm`, `pcmpistri`/ `pcmpistrm` (third operand imm8), and 64-bit element packed compare `pcmpgtq` (`66 0F 38 37 /r`, two operands, gated by `sse42`; corresponding to SDM `PCMPGTQ`, with no MMX form in the ISA and no way to express 64-bit elements via SSE2 `pcmpgtd`).
- AVX (VEX-encoded float/move subset): `vmovaps`/`vmovapd`/`vmovups`/ `vmovupd`, `vmovdqa`/`vmovdqu` (xmm/ymm and xmm/ymm/m128/m256), `vmovss`/`vmovsd` (two-operand load/store or three-operand register merge), `vmovd`/`vmovq` (between xmm and r32/r64/m32/m64), `vmovddup`/ `vmovsldup`/`vmovshdup`, `vmovhlps`/`vmovlhps` (VEX.128 three-operand), `vmovhpd`/`vmovhps`/`vmovlpd`/`vmovlps` (three-operand load and two-operand store), `vmovntdqa` (memory source only), `vmaskmovdqu`, `vldmxcsr`/ `vstmxcsr` (`0F AE /2`, `/3`), `vmovntps`/`vmovntpd`/`vmovntdq` (store only), `vlddqu` (memory source only), and the `ps`/`pd`/`ss`/`sd` three-operand forms of `vadd`/`vsub`/`vmul`/`vdiv`/`vmin`/`vmax` such as `vaddps`/`vaddpd`/`vaddss`/`vaddsd`, `vandps`/`vandpd`/`vandnps`/`vandnpd`/`vorps`/`vorpd`/ `vxorps`/`vxorpd`, `vaddsubps`/`vaddsubpd`, `vhaddps`/`vhaddpd`/ `vhsubps`/`vhsubpd`, `vsqrtps`/`vsqrtpd` (two operands) and `vsqrtss`/`vsqrtsd` (three), `vmovmskps`/`vmovmskpd`, `vbroadcastss`/`vbroadcastsd`, `vinsertf128`/`vextractf128` (last operand imm8), `vzeroupper`/`vzeroall`, `vptest`. Conversions: `vcvtps2pd`/`vcvtdq2pd` (widening: destination xmm/ymm decides 128/256-bit form, register source xmm, memory source half-width m64/m128), `vcvtpd2ps`/ `vcvtpd2dq`/`vcvttpd2dq` (narrowing: destination always xmm, register source xmm/ymm; no 128/256-bit width prefix for memory sources, bare memory always treated as 256 bits), `vcvtdq2ps`/`vcvtps2dq`/`vcvttps2dq` (same width), `vcvtss2sd`/`vcvtsd2ss` (three-operand scalar), `vcvtss2si`/`vcvttss2si`/ `vcvtsd2si`/`vcvttsd2si` (destination r32/r64, source xmm/m32|m64), `vcvtsi2ss`/`vcvtsi2sd` (three operands, integer source r32/r64 or dword/qword memory). Comparisons: `vcomiss`/`vucomiss`/`vcomisd`/ `vucomisd` (two-operand scalar, sets flags), `vcmpps`/`vcmppd`/ `vcmpss`/`vcmpsd` (three operands plus trailing imm8 predicate). Shuffles and unpacks: `vshufps`/`vshufpd` (three operands plus trailing imm8), `vunpcklps`/ `vunpckhps`/`vunpcklpd`/`vunpckhpd`. Bit tests: `vtestps`/`vtestpd`. Permutes and masked moves: `vperm2f128` (three operands plus trailing imm8), `vpermilps`/`vpermilpd` (imm8 form `dst, src, imm8` or register-control form `dst, controls, data`, chosen by whether the third operand is immediate), `vmaskmovps`/`vmaskmovpd` (load form `dst, mask, mem`, store form `mem, mask, src`). 128-bit and 256-bit forms use xmm and ymm respectively; all vector operands in one instruction must have the same width, and scalar forms accept only xmm. The `vmovhlps` family, `vmovntdqa`/`vmaskmovdqu`, and `vldmxcsr`/`vstmxcsr` are fixed to VEX.128; among them the three-operand forms of `vmovhlps`/`vmovlhps`/`vmovhpd`/`vmovhps`/ `vmovlpd`/`vmovlps` may omit the middle operand under `--syntax nasm`, taking the destination as the middle source too (ADR-0074 D3).
- AVX2 (VEX packed integer subset): `vpadd*`/`vpsub*` (`b`/`w`/`d`/`q` and saturating variants), `vpand`/`vpandn`/`vpor`/`vpxor`, `vpcmpeq*`/`vpcmpgt*`, `vpmin*`/`vpmax*` (`ub`/`sw`/`sb`/`sd`/`uw`/`ud`), `vpavg*`, `vpmullw`/`vpmulhw`/`vpmulhuw`/`vpmuludq`/`vpmaddwd`/`vpsadbw`, `vpunpck*`, `vpacksswb`/`vpackssdw`/`vpackuswb`/`vpackusdw`, `vphadd*`/`vphsub*`, `vpmaddubsw`/`vpmulhrsw`, `vpsign*`, `vpabs*`, `vpshufb`/`vpshufd`/`vpshuflw`/`vpshufhw`, `vpsll*`/`vpsrl*`/`vpsra*` (count in xmm/m128 or imm8), `vpslldq`/`vpsrldq`, `vpmovsx*`/ `vpmovzx*`, `vpmuldq`/`vpmulld`, `vpcmpeqq`, `vinserti128`/ `vextracti128` (last operand imm8), `vperm2i128` (three operands plus trailing imm8), `vpermps`/`vpermd` (`dst, indices, data`, ymm only), `vpermq`/`vpermpd` (`dst, src, imm8`, ymm only, VEX.W=1), `vpmaskmovd`/`vpmaskmovq` (load/store forms same as `vmaskmovps`).
- AVX-512 (EVEX encoding): arithmetic and bit logic `vaddps`/`vaddpd`/`vsubps`/ `vsubpd`/`vmulps`/`vmulpd`/`vpaddd`/`vpsubd`/`vpandd`/`vpord`/ `vpxord` (EVEX.NDS, equal-width xmm/ymm/zmm, requires avx512f); masked moves `vmovdqu32` (avx512f)/`vmovdqu8` (avx512bw) load/store forms, `vmovdqa32`/`vmovdqa64` (qword is W1) and `vmovdqu16` (avx512bw)/ `vmovdqu64` (W1) load/store forms; broadcasts `vpbroadcastd`/ `vpbroadcastq` (memory source compressed by T1S, plus xmm register source and r32/r64 source forms); immediate shifts `vpslld`/`vpsrld` (EVEX.NDD: destination in vvvv, source in ModRM.rm) and qword forms `vpsllq`/`vpsrlq`/`vpsraq` (EVEX.NDD.W); variable-count shifts `vpsllvq`/`vpsrlvq`/`vpsravq` (EVEX.NDS.W); rotations `vprold`/`vprord`/`vprolq`/`vprorq` (imm8 and variable-count forms, qword is W1; all above require avx512f, with variable-count forms including `{1to8}`/`{1to16}` broadcast forms); ternary logic `vpternlogd`/`vpternlogq` (EVEX.NDS, three operands plus trailing imm8 truth table, qword is W1); shuffles `vshufi32x4`/`vshufi64x2` (EVEX.NDS, ymm/zmm only, three operands plus trailing imm8, qword is W1); permutations `vpermd`/`vpermq`/`vpermps`/ `vpermpd` EVEX forms (variable-count NDS forms ymm/zmm only; `vpermq`/ `vpermpd` also have imm8 forms; qword is W1); two-source permutations `vpermi2d`/ `vpermi2q`/`vpermi2ps`/`vpermi2pd` and `vpermt2d`/`vpermt2q`/ `vpermt2ps`/`vpermt2pd` (EVEX.NDS, equal-width xmm/ymm/zmm; qword is W1; all above require avx512f and include `{1to4}`/`{1to8}`/`{1to16}` broadcast forms); arithmetic extensions `vscalefps`/`vscalefpd` (EVEX.NDS three operands), `vgetexpps`/`vgetexppd` and `vrcp14ps`/`vrcp14pd`/`vrsqrt14ps`/ `vrsqrt14pd` (two operands), `vgetmantps`/`vgetmantpd` (two operands plus trailing imm8 normalization control), `valignd`/`valignq` (EVEX.NDS three operands plus trailing imm8; all qword forms above are W1, require avx512f, and include broadcast forms); leading-zero count `vplzcntd`/`vplzcntq` and conflict detection `vpconflictd`/ `vpconflictq` (two operands, qword is W1, require avx512cd, include broadcast forms); mask-destination compares/tests `vpcmpeqd`/`vpcmpeqq`/`vpcmpgtd`/`vpcmpgtq`/`vptestmd`/`vptestmq` (destination k0..k7 encoded in ModRM.reg; `{kN}` write mask encoded in aaa, and k destinations disallow `{z}`; `vpcmpgtq` also has a W0 VEX three-operand form, see AVX2 section `vpcmpgt*`); conversions `vcvtdq2ps` (same width)/`vcvtps2pd` (source half destination width, HV tuple disp8×32)/`vcvtpd2ps` (destination half source width, L2 forces 512 form); compress/expand `vcompressps`/`vcompresspd` and `vexpandps`/`vexpandpd` (destination may be register or memory, memory forms compressed by T1S element width; `{z}` only for register destinations); narrowing stores `vpmovdb`/`vpmovdw`/`vpmovqb`/`vpmovqd`/`vpmovqw` (avx512f) and `vpmovwb` (avx512bw) plus saturating variants `vpmovsdb`/`vpmovsdw`/ `vpmovsqb`/`vpmovsqd`/`vpmovsqw`/`vpmovswb` and unsigned saturating variants `vpmovusdb`/`vpmovusdw`/`vpmovusqb`/`vpmovusqd`/`vpmovusqw`/ `vpmovuswb` (destination may be register or memory, memory destination width narrows with source vector width; QV/HV/OV tuple literals registered per width). Mask-register instructions (VEX encoding): `kand`/`kandn`/`kor`/`kxor`/`kxnor`/`kadd`/`knot`/`kshiftl`/ `kshiftr` in b/w/d/q forms, `kunpckbw`/`kunpckwd`/`kunpckdq`, `ktest`/`kortest` in b/w/d/q, and `kmov` bidirectional k↔k, k↔m8/m16/m32/m64, and k↔r32/r64 forms; `k` may appear in ModRM.reg, ModRM.rm, and as a vvvv source. Extension requirements: KMOV/KAND/KOR/KXOR/KXNOR/KNOT/KSHIFT/KORTEST B→avx512dq, W→avx512f, D/Q→avx512bw; KADD and KTEST B/W→avx512dq, D/Q→avx512bw; KUNPCKBW→avx512f, KUNPCKWD/DQ→avx512bw. Mask↔vector moves `vpmovm2d`/`vpmovm2q` (k→vector, k source encoded in ModRM.rm) and `vpmovd2m`/`vpmovq2m` (vector→k, k destination encoded in ModRM.reg) in EVEX form (D is W0, Q W1, LL follows vector operand width, requires avx512dq); neither family supports any decorator — `{k}`/`{z}`/ `{1toN}`/rounding modifiers all report errors. AVX-512BW packed integers (EVEX.NDS, TFV): `vpaddb/w`, `vpsubb/w`, saturating variants `vpaddsb/w`/`vpaddusb/w`/`vpsubsb/w`/`vpsubusb/w`, `vpavgb/w`, k-destination `vpcmpeqb/w`/`vpcmpgtb/w`, `vpmin/max` in ub/sb/uw/sw, `vpunpckl/h bw/wd`, `vpacksswb`/`vpackssdw`/ `vpackuswb`/`vpackusdw`, `vpmaddubsw`/`vpmulhrsw`/`vpshufb` (all above require avx512bw; `vpunpckl/h dq/qdq` handle dword/qword elements and belong to avx512f; `vpackssdw`/`vpackusdw` and `vpunpckl/h dq/qdq` also include dword/qword broadcast forms); BW shifts `vpsllw`/`vpsrlw`/`vpsraw` immediate forms (EVEX.NDD) and `xmm/m128` count forms (count fixed 128-bit, T16), variable counts `vpsllvw`/`vpsrlvw`/`vpsravw` (W1); mask↔vector `vpmovm2b/w` and `vpmovb2m/w2m` (opcodes 28/29, W0/W1, no decorators). AVX-512DQ: `vpmullq`, EVEX bit logic `vandps/pd`/`vandnps/pd`/ `vorps/pd`/`vxorps/pd` (ps is NP/W0, pd is 66/W1), `vfpclassps/pd` (k destination plus trailing imm8; register sources and ordinary memory sources only, memory source encoded as 128-bit form), 128-bit lane extract/insert `vextractf64x2`/`vinsertf64x2` (T16 tuple), packed `vrangeps/pd` (NDS three operands plus trailing imm8, includes broadcast), full-width W1 conversions `vcvttpd2qq`/`vcvttpd2uqq`/`vcvtpd2qq`/`vcvtpd2uqq`/ `vcvtqq2pd`/`vcvtuqq2pd` (including m64bcst broadcast); all above require avx512dq. Scalar arithmetic `vaddss`/`vaddsd`/`vsubss`/`vsubsd`/`vmulss`/`vmulsd`/`vdivss`/`vdivsd`/`vsqrtss`/`vsqrtsd` EVEX forms (L0 forced, support mask/zeroing and embedded rounding; ss is W0, sd W1; memory sources compressed by T1S element width, ss→T4, sd→T8). Memory disp8 compression tuples are registered per form: full-vector tuples (TFV) have N by form width (128/256/512 → 16/32/64), fixed-width rows use literal T2..T64, and broadcast forms compress by element size (dword→T4, qword→T8); QV/HV/OV/T1S and other tuples with a determinable N per row write the corresponding literal Tn, with no width-varying tuple words; when a value is not a multiple of N, disp32 is used. Broadcast forms (`{1toN}`) encode EVEX.b=1. For store forms (such as `vmovdqu32`, `vpmov*`, `vcompress*`), the mask `{kN}` attaches to the ModRM.rm memory operand serving as destination; memory destinations disallow `{z}`. Rounding/SAE decorators attach to **the data being rounded**: generally the destination operand; for store forms (`vcvtps2ph`) the destination is in ModRM.rm and the data being converted in ModRM.reg, so `{sae}` written as a standalone group before imm8 or attached to the destination is equivalent, with placement classified by the encoder per form. VEX and EVEX forms of the same mnemonic are selected automatically by operand width and decorators (with no decorator, an earlier-declared non-EVEX form is preferred), and extension requirements are checked per form. The NASM dialect additionally has a statement-level `{vex}` prefix (TC-200 / ADR-0143): written before the instruction as `{vex} <instruction>` (`{VEX}` also works, repetition idempotent), forcing selection of only VEX forms with generator `.kind == 0` and skipping EVEX/legacy rows, with VEX rows still matched first by row order; no VEX form, a following pseudo-op/statement prefix, or a standalone occurrence reports `AS259`. The default dialect does not recognize `{vex}` and still reports `AS165`. NASM emits a redundant-prefix warning for repeated `{vex}` while tatum silently accepts it (registered deviation). `{evex}` and `{nf}` are recognized in both dialects since TC-235 / ADR-0174 (see APX section), with statement head or immediately after mnemonic equivalent; `LATEVEX` and `NOEVEX` remain unimplemented.
- SHA-512 / SM3 / SM4 extensions (TC-225 / ADR-0165): `vsha512msg1` (`ymm` destination + `xmm` source), `vsha512msg2` (`ymm, ymm`), and `vsha512rnds2` (`ymm, ymm, xmm`) are VEX.256 (pp=`F2`, map `0F38`), gated by `sha512`; `vsm3msg1`/`vsm3msg2` (`xmm, xmm, xmm`) and `vsm3rnds2` with an imm8 are VEX.128 (`0F38`/`0F3A`, pp=`66`), gated by `sm3`; `vsm4key4` (pp=`F3`) and `vsm4rnds4` (pp=`F2`) accept equal-width `xmm`/`ymm` three-operand forms, with the third operand allowed to be same-width memory, gated by `sm4`. SHA512 and SM3 accept register sources only; the SDM defines no EVEX/zmm forms for these instructions.
- Intel RAO-INT (TC-226 / ADR-0166): `aadd`/`aand`/`aor`/`axor` use memory as the read-modify-write destination and a GPR as the source, with opcode `0F 38 FC` and pp values `NP`/`66`/`F2`/`F3` respectively, gated by `rao-int`; each mnemonic has `m32,r32` and `m64,r64` forms (REX.W is explicit on the 64-bit rows), the memory width prefix may be omitted with width inferred from the source operand, and a register cannot be the destination.
- Three future ISA items (TC-229 / ADR-0169): `urdmsr`/`uwrmsr` are unprivileged MSR accesses at `0F 38 F8`, with two r64 operands: `urdmsr` uses the `F2` prefix with the first operand in ModRM.rm (`/s`), and `uwrmsr` uses `F3` with the first operand in ModRM.reg (`/r`); gated by existing `x86-64`. vbitrev (AVX-512BMM) is a vector bitwise reversal in EVEX map6, `vbitrev vzx,vzx/mvzx`, with equal-width xmm/ymm/zmm tiers, accepting `{k}{z}`, with memory sources compressed by TFV for disp8, gated by `avx512bmm` (dual parents `avx512f,avx512vl`). All three have only register-register source forms; the imm/APX variants listed separately in the NASM manual are out of scope.
- APX dual-register stack operations (first batch, TC-230 / ADR-0170): `push2`/`push2p`/`pop2`/`pop2p` accept two r64 operands via EVEX map4 (NP, fixed `FF /6` and `8F /0`), with W distinguishing the p suffix; the first operand is encoded in vvvv, the second in ModRM.rm, EVEX.b is fixed to 1, and gating is `apx` (parent `x86-64`). Only R0–R15 are supported. Batch two (TC-231 / ADR-0171) added single-operand REX2 forms of `pushp`/`popp`: `pushp r64` encodes as `D5 <08|reg[3]> <50|reg[2:0]>` and `popp r64` as `D5 <08|reg[3]> <58|reg[2:0]>`, 64-bit mode only, likewise gated by `apx` and likewise only R0–R15; NASM's `pushp rax, rbx` (encoded as `push2p`) is a two-operand rename and is rejected here. Batch three (TC-232 / ADR-0172) wired EGPR `r16`–`r31` into both encodings: map4's high vvvv bit goes through P2 bit3 and ModRM.rm's bit4 through P0 bit3 (non-complement), and the REX2 payload expands to `18/19`; these names accept only r64 spelling, are available only under `cpu apx`, and **cannot serve as a memory base or index** (reports `AS264`). Colon spelling is still not accepted; see the next item for explicit `{rex2}` and automatic EGPR selection (TC-239).
- APX integer promotion first batch (TC-235 / ADR-0174): eight EVEX map4 two-operand rows for `add` — load `gpr8,r8/m8` and `gpr16/32/64,r16/32/64/m16/32/64` (`M4:02`/`03`, with `66` and W distinguishing widths), store `m8/16/32/64,gpr8/16/32/64` (`M4:00`/`01` + `/s`), gated by `apx`. For these eight rows `EVEX.b` is always 0 (not ND form). Two statement-level decorators: `{evex}` forces selection of EVEX forms only (a mnemonic with no EVEX form reports `AS266`), and `{nf}` forces selection of forms with the `NFOK` row flag and sets `EVEX.aaa` bit2 (forms without `NFOK` report `AS265`), with `{nf}` **implying** `{evex}`. The low two bits of `EVEX.aaa` must be 0 on map4, and `{k}`/`{k}{z}` still reports `AS213` per `NM`. On the disassembly side: with `aaa` bit2 set and the form carrying `NFOK`, render `{nf} add …`; two-operand map4 forms with ND=0 render `{evex} add …` (otherwise re-encoding would fall back to legacy rows and change bytes); non-zero low `aaa` bits still fall back to `db`. **NF is interpreted only when `map == 4`** — AVX-512's `aaa` is a full three-bit mask, and treating bit2 as NF would make `{k7}` undecodable. Deliberate deviation: NASM silently ignores `push2 {nf}` while this implementation reports `AS265`.
- APX three-operand ND (TC-236 / ADR-0175): eight more EVEX map4 rows for `add` — `add r, r, r/m` (`M4:02`/`03`, using `02` for 8 bits) and `add r, m, r` (`M4:00`/`01`, using `00` for 8 bits), with 16 bits distinguished by `66` and 64 bits by W. Three-operand forms are selected **by operand count** with no decorator needed: `vvvv` is always the first operand (ND's "new data destination") and `ModRM.reg`/`rm` are the second/third operands (`add rax, [rbx], rcx` has memory in the second operand and `reg` giving the third). `EVEX.b` = 1 means ND, **not broadcast or rounding** — disassembly of a memory operand in an ND form does not render `{1toN}`. The destination is always a register: `add [rax], rbx, rcx` errors (NASM also rejects it). APX forms marked `NOOPT` **do not participate** in NASM's operand-elision rule (`add rax, rbx` still encodes `48 01 d8` and is never padded to three operands). Immediate shapes are in the next item (TC-237).
- APX add immediate shapes (TC-237 / ADR-0176): seven rows for two-operand `{evex}`/`{nf}` forms (`80 /0 ib`, `83 /0 ibs`, and `81 /0 iz` at 16/32/64 bits), with `SEL` ensuring undecorated input still uses legacy encoding (`add rax, 1` = `48 83 c0 01`); seven rows for three-operand ND immediates (`add rax, rbx, 1` = `62 f4 fc 18 83 c3 01`), encoded with `vvvv=destination`, `ModRM.reg=/0`, and `rm=source register or memory`. `ibs`/`iz` select by value: if sign-extension to operand width round-trips, use `83` (`add {evex} rax, 0x7f`, `add ax, bx, -1`), otherwise `81` (`add eax, ebx, 0x80`); 16-bit `0xff` is not treated as -1 and uses `81` (`62 f4 7d 08 81 c0 ff 00`). `iz` width follows the operand: 2 bytes at 16 bits, 4 at 32/64 bits; a 64-bit operand's imm32 must still round-trip through int32 (`AS200`). Disassembly outputs `strict word/dword` for values in `81` rows that fit in imm8 so re-encoding is stable. A memory **destination** must carry an explicit width prefix (`add {evex} qword [rax], 1`), and `add {evex} [rax], 1` reports `AS119`; a three-operand memory **source** can take its width from the destination register (`add rax, [rbx], 1`).
- APX REX2 and automatic EGPR selection (TC-239 / ADR-0177): `{rex2}` is a statement-level selection decorator, writable at statement head or immediately after the mnemonic (`{rex2} add rax, rbx` and `add {rex2} rax, rbx` are the same bytes), accepted in both dialects, available only under `bits 64` and `cpu apx`; it is mutually exclusive with `{vex}`/`{evex}`/`{nf}` (`AS268`). REX2 is not a new form but replaces the REX prefix of the same legacy form with `D5 payload` (`payload = M0 R4 X4 B4 W R3 X3 B3`); `0x66` still precedes `D5`, so all legacy shapes of `add` (8/16/32/64 bits, register/memory/accumulator/`ibs`/`iz` selection) are automatically available: `add {rex2} rax, rbx` = `D5 08 01 D8`, `add {rex2} ax, bx` = `66 D5 00 01 D8`, `add {rex2} rax, 0x1234` = `D5 08 05 34 12 00 00`. When an EGPR (`r16`–`r31`) appears, encoding automatically switches to REX2: `add rax, r16` = `D5 48 01 C0` and `add r16, rax` = `D5 18 01 C0` — this fixes the silent truncation that previously emitted `r8` bytes. Only forms marked with data-row flag `R2OK` can match; this batch marks the 11 legacy rows of `add` (extended from TC-240 to `or`/`adc`/`sbb`/`and`/`sub`/`xor`/`cmp`); other instruction families encountering EGPR always report `AS269` (`mov rax, r16`, `push r16` no longer silently mis-encode); `{rex2}` on a mnemonic with no REX2 form reports `AS267`, non-64-bit mode `AS270`, and high-byte registers still `AS166`. Disassembly emits `{rex2} add …` for general REX2 (even when all operands are r0–r15, the decorator is retained so re-encoding is stable); `M0=1` (0F map) and REX2 `push`/`mov` and other blank spots continue to fall back to `db`.
- Remaining APX arith members (TC-240 / ADR-0178): `or`/`and`/`sub`/`xor`/`adc`/`sbb` each gain 30 EVEX map4 rows isomorphic to `add` (two-operand load/store, NDD3, NDM, two/three-operand immediates); `cmp` has no EVEX form (`cmp {evex}` / `cmp {nf}` report `AS266`). NF capability is per instruction: `or`/`and`/`sub`/`xor` carry `NFOK` (`or {nf} rax, rbx` = `62 f4 fc 0c 0b c3`) while `adc`/`sbb` do not (`adc {nf} rax, rbx` reports `AS265`). `R2OK` expands from `add` to the 11 legacy rows of all seven arith instructions: `or {rex2} rax, rbx` = `D5 08 09 D8`, `cmp {rex2} rax, rbx` = `D5 08 39 D8`, `sub rax, r16` = `D5 48 29 C0`; other families such as `mov`/`push` still report `AS269`. The group template's immediate opcode uses `{p//8:X}` (`or`=/1, `adc`=/2, `sbb`=/3, `and`=/4, `sub`=/5, `xor`=/6, `cmp`=/7).
- APX unary and shifts (TC-241 / ADR-0179): `inc`/`dec`/`neg`/`not` each gain four width shapes (`FE`/`FF`/`F6`/`F7` `/0`–`/3`), with `NFOK` on `inc`/`dec`/`neg` but not `not` (`not {nf} rax` reports `AS265`; NASM silently ignores `{nf}`). `shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr` each gain 12 shapes (`D2`/`D3` for `cl`, `D0`/`D1` for implicit 1, `C0`/`C1` for imm8, each × 8/16/32/64 bits), all with `NFOK`. 32/64-bit `{nf} shift, cl` in this repo emits EVEX (`shl {nf} rax, cl` = `62 f4 fc 0c d3 e0`), while NASM emits VEX `shlx` (5 bytes) — a deliberate deviation. `test {evex}` / `test {nf}` still report `AS266` (no EVEX form), and bare memory `inc {evex} [rax]` reports `AS119` (NASM defaults to byte).
- APX conditional compare/test (TC-259 / ADR-0196): `ccmp<cc>` and `ctest<cc>` mnemonics are the base name plus an SCC condition suffix, allowing `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g` and aliases `b/nae`, `ae/nb`, `e`, `ne`, `be/nbe`, `nge/ge`, `le/nle`; bare `ccmp`/`ctest` are equivalent to `f` (SCC=0xB), and `p/np/pe/po` are not accepted. The first operand is the default flag value: `{dfv=cf,zf,sf,of}` (any subset, possibly empty, any order, duplicates ORed) or a `0..15` constant (followed by a comma), with the two equivalent; it is an encoding field, not a machine operand. Supported forms: `ccmp rm,reg` (`38`/`39`), `ccmp reg,rm` (`3A`/`3B`), `ccmp rm,sbyte` (`83 /7`), `ccmp rm,imm` (`80 /7`, `81 /7`), `ctest rm,reg` (`84`/`85`), and `ctest rm,imm` (`F6 /0`, `F7 /0`), in 8/16/32/64 bits, EVEX map4, gated by `apx`. `{evex}` may be written; `{nf}`/`{k}`/`{z}`/`{1toN}` are uniformly rejected (SCC occupies those bits). `{dfv=pf}` reports `AS271` (APX DFV has only OF/SF/ZF/CF and does not copy NASM's mis-mapping). EGPR supports only register forms (`ccmpg {dfv=} r16, r31`); memory base/index with `[r16]`/`[r31]` still reports `AS264` under existing APX EVEX restrictions and is out of this batch. `ctest`'s `/1` immediate form is undefined in XED and NASM defaults to `/0`; this implementation neither generates nor decodes it.
- Float/integer moves (SSE/SSE2): `movlps`/`movhps`/`movhlps`/`movlhps` (SSE), `movlpd`/`movhpd` (SSE2), and non-temporal stores `movntdq`/`movnti` and `maskmovdqu`; `clflush` and `prefetchnta`/ `prefetcht0`/`prefetcht1`/`prefetcht2` require a memory operand.
- Memory barriers and waits: `lfence`/`mfence`/`sfence`, `pause`.
- String instructions (no-operand forms only): `movsb`/`movsw`/`movsd`/`movsq`, `stosb`/`stosw`/`stosd`/`stosq`, `lodsb`/`lodsw`/`lodsd`/`lodsq`, `cmpsb`/`cmpsw`/`cmpsd`/`cmpsq`, `scasb`/`scasw`/`scasd`/`scasq`. Width comes from the mnemonic suffix: `b` no prefix, `w` `66`, `d` no prefix, `q` REX.W. `movsd`/`cmpsd` with operands still encode as the same-name SSE instructions.
- Instruction prefixes: `rep <insn>` (`F3`) for movs/stos/lods; `repe <insn>` (`F3`) and `repne <insn>` (`F2`) for cmps/scas; other combinations are errors. `repz`/`repnz` are aliases of `repe`/`repne` (same bytes; the 8086 manual uses this pair), and diagnostic text uniformly uses the canonical names `repe`/`repne`. `lock <insn>` (`F0`) requires a memory destination and is limited to `add`/`adc`/`and`/`btc`/`btr`/`bts`/`cmpxchg`/`cmpxchg8b`/ `cmpxchg16b`/`dec`/`inc`/`neg`/`not`/`or`/`sbb`/`sub`/`xadd`/ `xchg`/`xor`. Prefix bytes are written before the instruction's own `66`/REX.
- Atomic instructions: `xadd r/m, reg` (`0F C0`/`0F C1`), `cmpxchg r/m, reg` (`0F B0`/`0F B1`), `cmpxchg8b m64` and `cmpxchg16b m128` (`0F C7 /1`, the latter with REX.W).
- System information (no operands): `cpuid` (`0F A2`), `rdtsc` (`0F 31`), `rdtscp` (`0F 01 F9`), `rdpmc` (`0F 33`), `xgetbv` (`0F 01 D0`), and `xsetbv` (`0F 01 D1`).
- Bit count and byte order: `popcnt` (`F3 0F B8`), `lzcnt` (`F3 0F BD`), `tzcnt` (`F3 0F BC`), `crc32` (`F2 0F 38 F0/F1`, destination a 32/64-bit GPR), and `movbe` (`0F 38 F0/F1`); all support 16/32/64-bit widths (`crc32` also has a byte source form).
- Random numbers: `rdrand` (`0F C7 /6`) and `rdseed` (`0F C7 /7`), supporting 16/32/64-bit register destinations.
- Port I/O: `in al/ax/eax, dx|imm8` and `out dx|imm8, al/ax/eax`; the accumulator may only be `al`/`ax`/`eax`, and the port `dx` or an 8-bit immediate.
- System registers and descriptors: `rdmsr`/`wrmsr`, `sysenter`/`sysexit`, `swapgs`, `rdpkru`/`wrpkru`, `invd`/`wbinvd`, `clts`, `cli`/`sti`; `sgdt`/`sidt`/`lgdt`/`lidt` (memory operands, may use `tword`), `invlpg` (memory operand), `sldt`/`str`/`lldt`/`ltr`/`verr`/`verw` (`0F 00 /ext`), and `smsw`/`lmsw` (`0F 01 /ext`).
- Floating point (x87): `fld`/`fst`/`fstp`/`fild`/`fist`/`fistp`, `fadd`/`fsub`/`fsubr`/`fmul`/`fdiv`/`fdivr` and their `p` variants, `fiadd`/`fisub`/`fisubr`/`fimul`/`fidiv`/`fidivr`, `fcom`/`fcomp`/`fcompp`/`fucom`/`fucomp`/`fucompp`, `fcomi`/`fcomip`/`fucomi`/`fucomip`, `fchs`/`fabs`/`fsqrt`/`frndint`/`fprem`/`fprem1`/`fscale`/`fxch`/ `ffree`, constants and transcendental functions (`fld1`/`fldz`/`fldpi`/`fldl2e`/`fldl2t`/ `fldlg2`/`fldln2`, `f2xm1`/`fyl2x`/`fyl2xp1`/`fsin`/`fcos`/ `fsincos`/`fpatan`), BCD and integer compares `fbld`/`fbstp`/`ficom`/ `ficomp` (TC-170 / ADR-0122), and `fnstsw`/`fstsw`/`fnstcw`/ `fstcw`/`fldcw`/`finit`/`fninit`/`fclex`/`fnclex`/`fwait`/`fnop`/ `fdecstp`/`fincstp`. x87 memory operands require a size prefix (float `dword`/`qword`/`tword`, integer `word`/`dword`/`qword`), **except forms with only one width**: the five control/status-word instructions (`fldcw`/`fnstcw`/ `fnstsw`/`fstsw`/`fstcw`, hardware only m16) and the two 80-bit BCD instructions (`fbld`/`fbstp`, only m80), where the prefix may be omitted (`fldcw [rax]` = `D9 28`, `fbld [rax]` = `DF 20`; ADR-0054 D7 / TC-069 / ADR-0122 D2). The `0x9B` of WAIT variants (`fstsw`/`fstcw`/`fstenv`/`fsave`) is a **separate FWAIT instruction** emitted before segment overrides and `0x67`: `fstcw [eax]` encodes `9B 67 D9 38` rather than `67 9B D9 38` (ADR-0122 D3 / BUG-032). x87 stack-register instructions additionally accept **zero-operand spelling** (isomorphic with NASM 3.02): `fadd`/`fmul`/`fsub`/`fsubr`/`fdiv`/`fdivr` imply the `p` form's `st(1), st(0)` (`fadd`=`DE C1`), while `fld`/`fst`/`fstp`/`ffree`/`fcomi`/`fcomip`/`fucomi`/`fucomip` and the eight `fcmov*` imply `st(1)` (`fld`=`D9 C1`, `fcomi`=`DB F1`, `fcmovb`=`DA C1`; ADR-0151 / TC-208).
- SSE scalar/packed instructions carry minimum extension requirements (`movss`, `addps`, etc. SSE; `movsd`, `addpd`, packed conversions, and packed integer instructions SSE2; `roundss`/ `roundsd`/`roundps`/`roundpd`, `blend*`, `pblend*`, `dpps`/`dppd`, `extractps`/`insertps`, `pextr*`/`pinsr*`, `movntdqa`, `mpsadbw`, `packusdw`, `pcmpeqq`, `phminposuw`, `pmins*`/`pmax*`, `pmovsx*`/ `pmovzx*`, `pmuldq`/`pmulld`, `ptest` SSE4.1; `pcmpestri`/ `pcmpestrm`/`pcmpistri`/`pcmpistrm` and `crc32` SSE4.2; `addsubps`/`addsubpd`, `haddps`/`haddpd`, `hsubps`/`hsubpd`, `movsldup`/`movshdup`/`movddup`, `lddqu`, `fisttp`, and `monitor`/ `mwait` SSE3; `pshufb`, `phadd*`/`phsub*`, `pmaddubsw`/ `pmulhrsw`, `psign*`, `pabs*`, `palignr` SSSE3); `movlps`/`movhps`/`movhlps`/`movlhps` and `prefetch*` are SSE, while `movlpd`/`movhpd`, `movntdq`/`movnti`, `maskmovdqu`, `clflush`, `lfence`/`mfence`/`sfence`, and `pause` are SSE2. `cmpxchg8b` requires CX8, `cmpxchg16b` CX16, `rdtscp` RDTSCP, `xgetbv`/`xsetbv` XSAVE, `popcnt` POPCNT, `lzcnt` ABM, `tzcnt` BMI1, `crc32` SSE4.2, `movbe` MOVBE, `rdrand`/`rdseed` RDRAND/RDSEED, and `rdpkru`/`wrpkru` PKU; AVX float/move forms (`vaddps`, `vmovaps`, `vzeroupper`, etc.) require AVX, and this implementation uniformly records the minimum requirement of all `vp*` packed-integer VEX forms (including 128-bit) as AVX2. The `cpu` directive sets currently allowed extensions and reports an error for disabled instructions; integer, x87, and string instructions and baseline system instructions such as `cpuid`/`rdtsc`/`rdpmc` are exempt.
- Operand shapes:
  - Immediate: any assembly-time expression (evaluated under 8.3);
  - Registers (GPR, xmm/ymm/zmm, mask k0..k7; zmm and k registers cannot be address registers). xmm/ymm registers 16..31 are AVX-512-only: their presence forces EVEX even with no decorator (as in NASM), and instructions with only VEX forms (such as `vaddsubps` and `vpand`, the latter renamed `vpandd/q` in EVEX) report `xmm/ymm 16-31 require an EVEX form`;
  - EVEX decorators: register/memory operands may carry masks `{k1}`..`{k7}` and optional zeroing `{z}` (which must accompany a mask and is allowed only on register destinations, since memory destinations have no zeroing semantics); memory operands may carry broadcast `{1toN}` (N element count, N × element bytes must equal vector width, such as `{1to16}` for dword elements in zmm and `{1to8}` for qword); rounding/SAE `{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}` and bare `{sae}` (encoded in EVEX.b and LL bits) are written **on the destination operand**, or as a **standalone operand group** (`vaddps zmm1, zmm2, zmm3, {rn-sae}`, matching NASM), with the two positions equivalent. A standalone group need not be the last segment: NASM writes it before imm8 for instructions with an immediate (`vcmpps k1, zmm2, zmm3,
    {sae}, 0`), so it may be placed after any operand and is extracted and attached to the destination;
    all three spellings produce identical bytes (NASM accepts only the pre-imm8 position). Masks/broadcast/zeroing cannot stand alone and must hug an existing operand; a second standalone decorator group in one group reports a duplicate. Decorators have semantics only in their proper positions: masks and rounding only on the destination, broadcast only on the ModRM.rm memory operand, with wrong placements reported rather than silently ignored. A decorator forces EVEX even for xmm/ymm operands.
  - Rounding decorator **permissions are declared by data rows and cannot be inferred**: forms accepting `{rn-sae}`..`{rz-sae}` are marked `ER` and forms accepting only bare `{sae}` are marked `SAE`. `vaddps`/`vdivps`/`vsqrtps`/`vcvtps2dq` are ER (bare `{sae}` errors); `vmaxps`/`vminps`/`vgetexpps`/`vcvttps2dq` are SAE (a rounding mode errors); `vrangess/sd` accept neither. The entire fused-multiply-add family (`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` in all 132/213/231 orders, packed and scalar) is ER, completely isomorphic to `vaddps`. Packed rounding is available only at 512 bits (LL bits are consumed by rounding mode and there is no space at 128/256 bits) and requires a register source (EVEX.b is consumed by rounding, excluding broadcast); scalar `.LIG.` forms have no width restriction.
  - Memory: `[base + index*scale + disp]`, with `scale` 1/2/4/8; 3/5/9 are also accepted (with no base, below), and `base`/`index`/`disp` may all be omitted; `[rel expr]` means RIP-relative addressing with disp computed at pass 2 from instruction end; `[abs expr]` means explicit absolute addressing (`disp32`, producing `R_X86_64_32S` for symbols under elf64). Under elf64 memory operands default to RIP-relative (`[sym]` = `[rel sym]`) with explicit `[rel ...]`/`[abs ...]` overrides; flat binary keeps absolute addressing. Under elf64 `[base+sym]`/`[index*scale+sym]` (symbol displacement with a base/index register) reports an error (see 9.6). The index may be a vector register (VSIB, for `vgather*`/`vscatter*`): the vector register can only be an index, never a base, and is not subject to the "rsp/r12 cannot be an index" restriction; index bit4 is carried by `EVEX.V'`, so indices may reach zmm31. Gather/scatter width combinations are fixed by the mnemonic, not freely chosen: `dps/dd` and `qpd/qq` have index and destination (source for scatter) of the same width; `dpd/dq` have dword index elements and the index also matches destination width; `qps/qd` have qword index elements and the index is one width tier above the destination (such as `vgatherqps xmm1{k1}, [rax+ymm2]` and `vgatherqps ymm1{k1},
    [rax+zmm2]`). disp8 compression scale is by **data element** bytes (`dps`/`dd`/
    `qps`/`qd` = 4, `dpd`/`dq`/`qpd`/`qq` = 8), independent of index element width.
- Width inference: prefer the register operand. When a memory operand has no register to infer width from, if that mnemonic's memory form has **only one width** (`setz` only m8, `fldcw` only m16, `fbld` only m80), the prefix may be omitted and width determined by the form (ADR-0054 D7 / TC-069 / ADR-0122 D2); with multiple widths, a `byte`/`word`/`dword`/`qword`/`tword` prefix is mandatory (`inc [rax]`, `mov [rax], 1`, `fld [rax]`), and its absence reports `operand size required`. Float mnemonics can infer memory width from the mnemonic; the memory sources of `cvtsi2ss`/`cvtsi2sd` and `vcvtsi2ss`/`vcvtsi2sd`, and x87 **numeric** forms, still require an explicit width prefix. The memory sources of `vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` are treated as 256 bits (no 128/256-bit width prefix exists for them).
- Immediate form selection: ALU immediates support both `83 /N ib` short and `81 /N iz` wide forms, `imul` supports `6B /r ib` and `69 /r id`, and `push` supports `6A ib` and `68 iz`. **Constant** immediates are selected by value range: the imm8 criterion is "**sign-extension to operand width can round-trip**" (ADR-0025 D2) — besides `-128..127`, two's-complement spellings `0xFFFF` (= -1) and `0xFF80` (= -128) also fit in that byte (`push 0xFFFF` → `6A FF`, `add ax, 0xFFFF` → `83 C0 FF`), provided the original value is within the operand width: `push 0x10000` still errors under `bits 16`, with no silent truncation. Immediates **containing symbol references** always use the wide form and do not participate in value-range fallback (statement size is independent of symbol value, so two-pass lengths are stable). `strict byte|word|dword|
  qword` prefixes force an immediate encoding width: `strict byte` matches only 1-byte immediate forms (value range checked at encoding), `strict dword` only 4-byte forms, with an error when no form has that width; `strict` is allowed only on an immediate operand, and a standalone `strict` identifier is treated as an ordinary symbol.
- `mov reg64, imm`: three paths by value (ADR-0031 D1, ADR-0032 D1). ① Non-negative and within `0..0xFFFFFFFF` → **zero-extended short form** `B8+rd id` (5 bytes, 6 with `REX.B` for r8–r15): `mov rax, 0x1234` → `B8 34 12 00 00`, `mov rax, 0xFFFFFFFF` → `B8 FF FF FF FF` (value = `0xFFFFFFFF`, not -1), `mov r8, 0x1234` → `41 B8 34 12 00 00`. This encoding writes the **32-bit destination register** and zero-extension is done by hardware, so **no `REX.W`** is emitted. ② Negative and round-trippable through int32 → `C7 /0 id` (7 bytes): `mov rax, -1` → `48 C7 C0 FF FF FF FF`. ③ Everything else (such as `0x100000000`) → `B8+rd io` (imm64, 10 bytes): `mov rax, 0x100000000` → `48 B8 00 00 00 00 01 00 00 00`. All three are byte-identical to NASM 3.02. `movabs` remains the mnemonic for explicit imm64 and shares path ③.
- **A 32-bit immediate for a 64-bit operand must round-trip through int32** (ADR-0031 D2): these fields are written sign-extended, and `(int64_t)(int32_t)v != v` would encode a different value than the source, so it directly reports `value N out of range for '<mn>': a 64-bit operand takes a
  sign-extended 32-bit immediate`. `and rax, 0xFFFFFFFF` (which NASM warns and emits as "and with -1") is an error here; to zero-extend, write `mov eax, eax`. Immediates with symbol references skip value-range checks at match time (two-pass length stability) and are caught at emission.
- High-byte registers cannot appear together with registers requiring a REX prefix; `spl`/`bpl`/`sil`/`dil` always carry a REX prefix.
- Direct branches (`jmp`/`jcc`/`call`) target labels or expressions. `call` is fixed rel32; `jmp` and `jcc` start at rel8 under automatic relaxation and upgrade to rel32 when the target is out of rel8 range. Config key `branch-relax` (command-line `--branch-relax <auto|none>`) selects policy: `auto` (default, iterative relaxation to shortest feasible form) or `none` (no relaxation, fixed rel32).
- Indirect branches: `jmp reg/mem` and `call reg/mem`.
- `ret` may take an optional imm16; `int` takes imm8; `syscall` and `nop` have no operands.
- 16-bit mode (`bits 16`) encoding differences:
  - Operand size: default 16 bits, and 16-bit operands emit no `0x66`; `FIXED` rows use `o16`/`o32` to declare "this form has 16/32-bit operands", emitting the right `0x66` under either width (`cbw` is `66 98` in 64-bit mode and `98` in 16-bit mode). `push imm` immediate length follows mode (16-bit `68 iw`, 64-bit `68 id`), taken by the `iz` form per mode; NASM dialect's explicit `word`/`dword`/`qword` declarations are interpreted as operand size (ADR-0214).
  - **32-bit operands** (ADR-0020): under `bits 16`, 32-bit forms always emit `0x66` first, by the single rule "width differs from this mode's default operand size". This covers GPRs, memory, immediates, and the accumulator of `in`/`out`: `mov eax, ebx` → `66 89 D8`, `mov eax, 0x12345678` → `66 B8 78 56 34 12`, `mov dword [bx], 5` → `66 C7 07 05 00 00 00`, `in eax, dx` → `66 ED`; the 32-bit accumulator form of `moffs` adds only the prefix while the offset remains 16-bit (`mov eax, [0x1234]` → `66 A1 34 12`). Short encodings also have 32-bit versions: `inc eax` → `66 40`, `xchg eax, ebx` → `66 93`, and accumulator immediate `add eax, 0x12345678` → `66 05 78 56 34 12` (when imm8 fits it still uses `83`: `add eax, 1` → `66 83 C0 01`). `push`/`pop`/`jmp`/`call` r32 and `dword` memory forms are available in 16-bit mode (`push eax` → `66 50`, `jmp eax` → `66 FF E0`, `jmp dword [bx]` → `66 FF 27`, `push dword [bx]` → `66 FF 37`) but have **no encoding in 64-bit mode** (there `50` is `push rax`), reporting `instruction 'push' is not available
    in 64-bit mode`. 32-bit operands are an 80386-or-later capability: `cpu 8086`/`cpu 286`
    report `32-bit operand of 'mov' requires 80386 or later`. 32-bit **addresses** are in the next item (ADR-0023); `bits 32` can already encode them (ADR-0024), turning these forms into default width (`push eax` → `50`), with remaining gaps in 9.6.
  - `far` may only land on operands accepting far pointers (`mfar`/`mfarld` and `seg:off` of `jmp`/`call`): `mov far word [bx], ax`, `push far word [bx]`, and `jmp far dword [bx]` all report `'far' is only valid for far pointer
    operands` (ADR-0020 correction — previously `far` was silently dropped and encoded as a near form).
  - **80386-new instructions** (ADR-0021): mnemonics absent from 8086/80186/286 and introduced by 386 are all encodable and require `cpu 386` (`cpu 286` reports `requires i386`). `shld`/`shrd` take the middle source register and end with `cl` or `imm8`: `shld ax, bx, 4` → `0F A4 D8 04`, `shld ax, bx, cl` → `0F A5 D8`, `shld eax, ebx, 4` → `66 0F A4 D8 04`, `shld dword [bx], eax, cl` → `66 0F A5 07`. Far-pointer loads `lfs`/`lgs`/`lss` take `mfarld` (`far` may be omitted): `lfs ax, [bx]` → `0F B4 07`, `lfs eax, [bx]` → `66 0F B4 07`; unlike `les`/`lds`, these three are also legal in `bits 64` (`lfs rax, [rbx]` → `48 0F B4 03`). Push/flag families divide by "how much is pushed": `pusha`/`popa` push the register set at **mode-default width** (`bits 16` → `60`, `bits 32` also `60`, ADR-0024 D4), while `pushad`/`popad` explicitly push 32 bits (`bits 16` → `66 60`, `bits 32` → `60`); neither exists in 64-bit mode. `pushf`/`popf` push flags at **mode-default width** (16-bit mode `9C`, 64-bit mode also `9C`), while `pushfw`/`popfw` (`9C` / `66 9C` in 64-bit mode) and `pushfd`/`popfd` (`66 9C`, unavailable in 64-bit mode) are explicit widths; `pushfq`/`popfq` are explicit 64-bit aliases (`9C`/`9D`, legal only in `bits 64`, ADR-0031 D4). String instructions `insd`/`outsd` → `66 6D`/`66 6F` (no `66` in 64-bit mode, still 32-bit operands). The 32-bit forms of `smsw`/`lmsw`/`str`/ `sldt` (`smsw eax` → `66 0F 01 E0`) are carried by the 32-bit operand criterion and are now pinned by assertions.
  - **Control/debug/test registers** (ADR-0022): `mov` transfers with CR/DR/TR (`0F 20`/`21`/`22`/`23`/`24`/`26`). The GPR side is always the **largest GPR of the current mode** and width is implied by the instruction rather than the register name: in `bits 16`, `mov eax, cr0` is `0F 20 C0` (**no `0x66`**), and in `bits 64`, `mov rax, cr0` is also `0F 20 C0` (**no REX.W**). The name set follows SDM: control registers `cr0`/`cr2`–`cr4` (long mode also `cr8` → `44 0F 20 C0`, with encoding number 8 expressed via REX.R), debug registers `dr0`–`dr7`, and test registers `tr3`–`tr7`. **There are no 16-bit forms** (`mov ax, cr0` errors) and **no memory forms** (`mov dword [bx], cr0` errors); in long mode the GPR side must be r64 (`mov eax, cr0` reports `instruction 'mov' is not available in 64-bit
    mode`), and the entire TR family does not exist in long mode. `cr1`/`cr5`–`cr7` and
    `tr0`–`tr2` are SDM-undefined numbers that this project **deliberately rejects** (reporting `undefined symbol`) — NASM encodes them by number, a known difference, not a defect. CR/DR/TR are 386-or-later registers, so `cpu 8086`/`286` report `register 'cr0' requires 80386 or later`, and `cr8` reports `register 'cr8' requires x86-64, ...`.
  - **32-bit addresses and `0x67`** (ADR-0023): address size is decided by **the address registers in the operand**, not by `bits` — `[eax]` is a 32-bit address, `[bx]` a 16-bit address, `[rax]` a 64-bit address; pure displacement (`[0x1234]`) and RIP-relative use the mode default (`bits 16` → 16, `bits 64` → 64). When address size differs from mode default, emit `0x67`, positioned after segment prefixes and before `0x66` and REX: under `bits 16`, `mov eax, [eax]` → `67 66 8B 00`, `mov ax, [eax]` → `67 8B 00`, `mov eax, [eax+ecx*4]` → `67 66 8B 04 88`, `mov eax, es:[eax]` → `26 67 66 8B 00`; under `bits 64`, `mov rax, [eax]` → `67 48 8B 00`. Bytes for 16-bit addresses (`[bx]`/`[bp+si]`) and 64-bit addresses (`[rax]`/`[rax+rcx*4]`) are unchanged. A 32-bit address under `bits 16` is 386-or-later: `cpu 8086`/`286` make `mov ax, [eax]` report `32-bit addressing requires 80386 or later` (NASM does not CPU-gate address size, so this is deliberately stricter). One ModRM has only one address size, so `[bx+eax]` reports `address registers in a memory
    operand must have the same size`; `[rax]` under `bits 16` reports
    `64-bit address register is not available in 16-bit mode`, and `[bx]` under `bits 64` reports `16-bit addressing is not available in
    64-bit mode`. `esp`/`rsp` cannot be a scaled index (SIB index value 4
    means "no index", so `mov eax, [esp*2]` errors), but `[eax+esp]` / `[rax+rsp]` **move esp/rsp into the base slot** before encoding (`mov rax, [rax+rsp]` under `bits 64` → `48 8B 04 04`); `r12` is register 12 and is legal as an index (`REX.X` supplies bit 4, `mov rax, [rax+r12*2]` → `4A 8B 04 60`). `[reg*1]` is synonymous with `[reg]` and encodes as a base (`mov rax, [rax*1]` → `48 8B 00`, with no forced disp32). **A baseless `[reg*s]` (s ∈ {2,3,5,9}) is rewritten as `[reg + reg*(s-1)]`** (ADR-0032 D2): base and index take the same register with scale reduced to s-1 (1/2/4/8), saving the 4 bytes of "no base + disp32" — `mov rax, [rax*2]` → `48 8B 04 00`, `[rax*3]` → `48 8B 04 40`, `[rax*5]` → `48 8B 04 80`, `[rax*9]` → `48 8B 04 C0`; `[r13*2]` requires disp8=0 when r13 is a base and encodes `4B 8B 44 2D 00`. With a base, 3/5/9 cannot be expressed and reports `address scale 3 cannot be encoded with a base register`; `*4`/`*8` are already legal single-index encodings and are not rewritten. The order of `rep`/`lock` and `0x67` is architecturally irrelevant, so this repo puts statement-level prefixes (`rep`/`lock`) first: `lock add dword [eax], 1` → `F0 67 66 83 00 01` (NASM emits `67 F0 66 83 00 01`, differing only in order).
  - **Operand-as-address** (ADR-0126): the register operands of `umonitor`/`movdir64b`/`enqcmd`/ `enqcmds` are addresses rather than data, with width chosen by the address-size prefix and independent of `0x66`: under `bits 64`, `umonitor eax` / `umonitor rax` are `67 F3 0F AE F0` / `F3 0F AE F0`; under `bits 32`, `umonitor ax` → `67 F3 0F AE F0`. The destination register (address) and source memory (`m512`, a 64-byte block) of `movdir64b`/`enqcmd(s)` must use the same address size: `movdir64b rax, [rbx]` → `66 0F 38 F8 03`, `movdir64b eax, [ebx]` → `67 66 0F 38 F8 03`; mismatches (`movdir64b eax, [rbx]` or `movdir64b rax, [ebx]`) report `address operands ...` (`AS258`). Long mode has no 16-bit addressing, so `umonitor ax`/`movdir64b ax, [bx]` report `not available in 64-bit
    mode` (`AS202`); the `r64` form is long-mode only (`AS203`). `m512`
    accepts only bare memory (or an equivalent 64-byte width); `movdir64b rax, qword [rbx]` reports a width mismatch.
  - **`bits 32` mode** (ADR-0024): three defaults switch to 32 bits at once — operand 32, address 32, no REX. `mov eax, ebx` → `89 D8`, `mov ax, bx` → `66 89 D8`, `mov [eax], ax` → `66 89 00`, `mov ax, [bx]` → `67 66 8B 07` (16-bit address needs `0x67`), `mov eax, [eax+ecx*4+8]` → `8B 44 88 08`, `in eax, dx` → `ED`, `mov eax, cr0` → `0F 20 C0`, `smsw eax` → `0F 01 E0`, `movsd` → `A5` (`movsw` → `66 A5`). `push imm` immediate width follows the mode default: `push 0x1234` → `68 34 12 00 00` (`68 id`). `pusha`/ `popa` push default width (`60`/`61`, same criterion as `pushf`), and `pushad` is also `60` in `bits 32`. Segment overrides and segment-prefix words work (`mov eax, es:[eax]` → `26 8B 00`). `les`/`lds` take 32-bit destination registers (`les eax, [eax]` → `C4 00`, `les ax, [eax]` → `66 C4 00`), and the **source may carry an explicit width word** but it must agree with the destination register (ADR-0030 D2: `les eax, dword [eax]` → `C4 00`, `les ax, word [eax]` → `66 C4 00`, while `les ax, dword [eax]` reports `operand size mismatch`); in 64-bit mode `C4`/`C5` are VEX prefixes so these error. The **jcxz family**'s counter register is fixed by the mnemonic and emits `0x67` when inconsistent with mode default: under `bits 32`, `jcxz` → `67 E3` and `jecxz` → `E3`; in `bits 64` only `jrcxz` (`E3`) and `jecxz` (`67 E3`) exist, while `jcxz` reports `instruction 'jcxz' is not available in 64-bit mode`; the `loop` family counts the default-size register with no prefix. **Three width-follows-mode corners** (ADR-0024 §8, TC-025): absolute-address forms (`A0`–`A3`) take a 4-byte offset under `bits 32` — `mov eax, [0x1234]` → `A1 34 12 00 00`, `mov ax, [0x1234]` → `66 A1 34 12 00 00`, `mov al, [0x1234]` → `A0 34 12 00 00` (long mode does not use `A0`–`A3` and falls back to ModRM with unchanged bytes); far-pointer offsets likewise — `jmp 0x1234:0x56789ABC` → `EA BC 9A 78 56 34 12` (the segment remains 2 bytes and follows the offset), while a far pointer under `bits 64` reports `far pointer is not available in 64-bit mode`; the operand width of far-indirect `jmp`/`call far [mem]` also follows the mode — `jmp far [eax]` → `FF 28` (m16:32) and `jmp far [rax]` under `bits 64` → `48 FF 28` (m16:64), with explicit widths overriding (`word` under `bits 32` → `66 FF 28`, `dword` under `bits 16` → `66 FF 2F`, `dword` under `bits 64` → `FF 28`), and `qword` legal only in `bits 64`. Rejections: 64-bit operands and 64-bit registers (`mov rax, rbx`, `mov r8d, eax`, `pmovmskb r12d, xmm0`), `movsq`, `[rel ...]`, and `[rax]`, with text containing `in 32-bit mode`; only flat binary is supported (`-f elf64` reports `bits 32 requires flat binary output`).
  - The **memory** operand width of `push`/`pop` also comes from the mode: under `bits 16`, `push [bx]` is `FF /6` and `pop [bx]` `8F /0` with no `0x66`, identical to writing `word`; under `bits 64`, bare memory is the qword form (`FF 30`) and only `word` emits `0x66` (`66 FF 30`). The data layer expresses this with the two mode gates "`m64` + `B64`" and "`m16` + `D16`", without new type words.
  - Addressing: encode the eight 16-bit rm forms of SDM table 2-2 — `bx+si`/`bx+di`/ `bp+si`/`bp+di`/`si`/`di`/`bp`/`bx`; with no base or index, use `mod=00,rm=110` + disp16 absolute address. `[bp]` always encodes as `mod=01` + `disp8=0` because `mod=00,rm=110` is taken by absolute addressing. disp8 is preferred when it fits (`[bx+si-1]` → `8B 40 FF`), otherwise disp16. disp16 is an **unsigned 16-bit field interpreted by bit width**: `[si+0xE876]`, `[si-0x178A]` (the same byte string `76 E8`) and `[di+0x8000]` (`00 80`) are all legal, and only values beyond 16 bits (`[si+0x10000]`) report `out of range`. disp8 and immediates do not follow this rule — they are checked under sign-extension semantics, so `[bx+si+0x80]` and `[bx+si-0x80]` are different byte strings. Illegal forms (`[eax]`, `[bx*2]`, `[si+di]`, `[bx+bp]`) have dedicated diagnostics.
  - Short encodings and aliases (ADR-0012 D1/D4/D5, ADR-0025 D1): **all three modes** prefer native short forms — `inc ax`/`dec ax` use `40+r`/`48+r` (1 byte, not `FF /0`; long mode is the exception where `40` is a REX prefix and falls back to `66 FF C0`); `xchg ax, r16` uses `90+r` (`xchg ax, bx` under `bits 16` → `93`, `xchg ax, ax` → `90` = `nop`, while `bits 32`/`bits 64` add `0x66` → `66 93`/`66 90`); **64-bit accumulators use short forms too** (ADR-0030 D1: `xchg rax, rbx` → `48 93`, `xchg rax, rax` → `48 90`, one byte less than `87 /r`); `mov al/ax, [disp16]` and the reverse use `A0`–`A3` (`mov ax, [0x1234]` → `A1 34 12`, combinable with a segment override → `26 A1 34 12`); ALU and `test` **accumulator** immediates use `04`/`05`, `0C`/`0D`, `14`/`15`, `1C`/`1D`, `24`/`25`, `2C`/`2D`, `34`/`35`, `3C`/`3D`, and `A8`/`A9` (`add al, 0x12` → `04 12`, `test ax, 0x1234` → `A9 34 12`). **64-bit accumulators are included** (ADR-0031 D3): `add rax, 0x1234` → `48 05 34 12 00 00`, `test rax, 0x1234` → `48 A9 34 12 00 00`, each one byte less than `81 /N` and `F7 /0`. When ax's accumulator form ties `83 /N + ib` in length, choose `83` (as in NASM: `add ax, 0x12` → `83 C0 12`), using `05` only when the immediate cannot fit imm8 (`add ax, 0x1234` → `05 34 12`). The offset of `A0`–`A3` may be **a constant or a symbol** (ADR-0016): in 16-bit mode the offset is always 2 bytes, unknown in pass 1 treated as 0 and resolved in pass 2, so lengths agree and no relocation is needed — `mov al, [msg]` → `A0 00 01`, identical in shape to `mov al, [0x100]`; a symbol value beyond disp16 reports `offset N out of range for the 16-bit absolute address form`. The **offset width of `A0`–`A3` follows mode** (ADR-0024 §8.1): 2 bytes under `bits 16`, 4 under `bits 32` (`mov eax, [0x1234]` → `A1 34 12 00 00`), with long mode not using `A0`–`A3` (falling back to ModRM). `0x66` is still decided solely by "width ≠ mode default": `mov ax, [0x1234]` under `bits 32` → `66 A1 34 12 00 00`. Shift/rotate counts of constant 1 use `D0`/`D1` (**legal in all three modes**, with width following mode: `shl ax, 1` under `bits 16` → `D1 E0`, `shl eax, 1` under `bits 32` → `D1 E0`, `shl rax, 1` under `bits 64` → `48 D1 E0`; only counts other than 1 fall back to `C0`/`C1` imm8). **Memory forms have no short encoding** (`inc word [bx]` → `FF 07`, `xchg ax, [bx]` → `87 07`, `add word [bx], 0x12` → `83 07 12`). Aliases: `retn` ≡ `ret` (`C3` / `C2 iw`), `loopz` ≡ `loope` (`E1`), and `loopnz` ≡ `loopne` (`E0`).
  - Branches: near forms of `jmp`/`jcc` are rel16 while short forms remain rel8; `loop`/`loope`/`loopne`/`jcxz` have only rel8 forms (`E2`/`E1`/`E0`/`E3`), do not participate in near-branch relaxation, and report an error when displacement exceeds rel8.
  - Expansion of long conditional branches (ADR-0012 D3): the rel16 form of `jcc` (`0F 8x`) is 386-only; when `cpu` does not support `i386`, an out-of-rel8 target is encoded as an **inverted short jump + jmp rel16**, 5 bytes total: under `cpu 8086`, `je far_l` → `75 03 E9 <rel16>` (inverted to `jne`, displacement 3 skipping the following jmp) and `jne far_l` → `74 03 E9 <rel16>`. A target within rel8 remains a 2-byte short branch; with `cpu 386` or higher, or no `cpu`, `0F 8x` is still emitted (unchanged bytes). The rel16 form of `jmp` is a native 8086 encoding (`E9`) and is not expanded; out-of-range `loop`/`jcxz` still reports `branch target out of range`.
  - Capability boundary of the `0F` map: the two-byte opcode spaces `0F`/`0F38`/`0F3A` were introduced with the 80286 and are entirely unavailable under `cpu 8086`/`cpu 80186`, reporting `requires 80286 or later (0F-prefixed opcodes do not exist on the
    8086)`; `cpu 286` enables `0F` but data-row capability bits still block 386-and-later-only forms (`movzx` under `cpu 286` reports `requires i386`). `FIXED` forms (`cpuid`/`rdtsc`/`ud2`, etc.) have no map field and are blocked by data-row feature annotations (`cpuid` under `cpu 8086` reports `requires i486`). Hand-written descriptor-family encodings (`sgdt`/`lgdt`/`smsw`, etc.) are gated the same way.
  - Segment registers: `es`/`cs`/`ss`/`ds`/`fs`/`gs` may be segment-register operands of `mov` (`8C`/`8E`) or targets of `push`/`pop` (`es`/`cs`/`ss`/`ds` are `06`/`0E`/`16`/`1E` and `07`/`17`/`1F`; `fs`/`gs` are `0F A0`/`0F A8` and `0F A1`/`0F A9`); they are not GPRs and cannot be address registers. `fs`/`gs` exist only from 82386 onward (ADR-0017): any use under `cpu 8086`/`cpu 286` reports `register 'fs' requires 80386 or later`; the criterion hangs on the **register**, not the mnemonic, because `mov r16/m16, sreg` covers all segment registers in one row. `8C` (read segment register) and `8E` (write segment register) have different width semantics (ADR-0018):
    - `8C` means "write the segment selector **out** to `r/m`", and operand size is the outgoing width, part of the semantics. Under `bits 16`, a 16-bit spelling emits no `0x66` (`mov ax, es` = `8C C0`); under `bits 64`, where the default operand size is 32, the 16-bit spelling **must** emit `66` (`mov ax, es` = `66 8C C0`, `mov word [rax], es` = `66 8C 00`). Bare memory with no width operand takes the data row's declared `m16` (`mov [rax], es` = `66 8C 00`, consistent with `mov [rax], ax` = `66 89 00`). The 32/64-bit **register destination** forms under `bits 64` are supported (ADR-0018 D3): `mov eax, es` = `8C C0` and `mov rax, es` = `48 8C C0` (64 bits expressed by `REX.W`). The **memory destination always writes 2 bytes** regardless of the outgoing register width (hardware measured, ADR-0018 §1.4), so neither `66` nor `REX.W` changes the memory-side width. For this reason memory forms declare only `m16`, and `mov dword [rax], es` / `mov qword [rax], es` report `operand 1 of 'mov' must be a 2-byte memory operand` — accepting them would make the annotation meaningless (BUG-023 / TC-068).
    - `8E` takes only the low 16 bits of the source and **width does not change the encoding**, with `8E /r` without `66` in both modes (`mov es, ax` = `8E C0`, `mov es, word [rax]` = `8E 00`); 32/64-bit sources **are supported** with bytes identical to 16-bit sources (ADR-0018 D4): both `mov es, eax` and `mov es, rax` are `8E C0` (the latter emits no `REX.W` and takes the shorter encoding).
  - Shift/rotate counts: a **constant 1** uses the only legal 8086 encoding `D0`/`D1` (written as `shl ax, 1` but with **no immediate byte emitted**); a count of `cl` uses `D2`/`D3`; other constants and symbolic counts not provably 1 use `C0`/`C1` (an 80186 feature). The data layer expresses implicit 1 with a GPR immediate suffix `n1`, available in **all three modes** (ADR-0025 D1): `D1` width follows mode, with `shl eax, 1` under `bits 32` → `D1 E0` and `shl rax, 1` under `bits 64` → `48 D1 E0`; only counts other than 1 fall back to `C1` imm8.
  - Segment overrides: the segment register is written **outside the brackets** immediately before the memory operand — `mov ax, es:[bx]` (`26 8B 07`), likewise `cs:`/`ss:`/`ds:` (`2E`/ `36`/`3E`) and `fs:`/`gs:` (`64`/`65`, ADR-0017: these two prefixes also start at 386 and report `register 'fs' requires 80386 or
    later` under `cpu 8086`/`cpu 286`). The prefix byte is emitted at the very front of the instruction (after `rep`/`lock` and before `0x66` and
    `REX`); since segment prefixes and `0x67` are emitted at statement level, **hand-written encoding paths** (`sgdt`/`sldt`/`smsw`, etc.) also emit prefixes: `sgdt fs:[bx]` → `64 0F 01 07`, `smsw word [eax]` → `67 0F 01 20`. At most one segment prefix per instruction; the "prefix statement" spelling `es mov ax, [bx]` is an error in the default dialect, as is "prefix inside brackets" `[es:bx]`, which is accepted under `--syntax=nasm` per NASM semantics (ADR-0084, with `[es:di]` and `es:[di]` the same bytes), requiring the segment register first inside the brackets and at most one. Effective only under `bits 16` and `bits 32` (`mov eax, es:[eax]` under `bits 32` → `26 8B 00`).
  - Segment-prefix words: when the memory operand is **implied by the instruction** and there are no brackets to attach to, the segment register may be a **statement-head word** at the same level as `rep`/`lock` — `cs xlatb` (`2E D7`), `ss lodsb` (`36 AC`), `cs movsb` (`2E A4`), `cs movsd` (`2E 66 A5`, with the segment prefix still before `0x66`). Open only to `xlat`/`xlatb`, `lods*`, `movs*`, and `cmps*` (source operand `DS:[SI]`); `stos*`/`scas*` have their sole access at `ES:[DI]` and ES cannot be overridden, reporting `cannot be overridden`. The prefix word and instruction must be in the **same statement** (not across lines) and cannot stack (`rep cs movsb` errors); with explicit operands still write `cs:[bx]` (ADR-0013).
  - Far pointers: `jmp <seg>:<off>` and `call <seg>:<off>` encode `EA`/`9A` with **offset first, segment second** (`jmp 0x1234:0x5678` → `EA 78 56 34 12`); a redundant `jmp far <seg>:<off>` is equivalent. Offset width follows mode (`bits 16` 16 bits, `bits 32` 32 bits: `jmp 0x1234:0x56789ABC` → `EA BC 9A 78 56 34 12`), while the segment is always 16 bits and must be a constant and the offset may be a constant expression containing symbols (evaluated as an absolute address, ADR-0027); `bits 64` reports `far pointer is not available in 64-bit mode` (long mode's `EA` is ptr16:64, a different thing). `jmp far [mem]` / `call far [mem]` encode `FF /5` and `FF /3`; `far` is an operand modifier (same level as a width prefix and in any order). `les r16/r32, mem` and `lds r16/r32, mem` encode `C4 /r` and `C5 /r`, with their `far` redundant. Under `bits 32`, `les eax, [eax]` → `C4 00` and `les ax, [eax]` → `66 C4 00`; in 64-bit mode `C4`/`C5` are VEX prefixes, so `les`/`lds` report `instruction 'les' is not available in 64-bit mode`. Far-indirect operand width follows mode (m16:16 / m16:32 / m16:64) with explicit width overrides: under `bits 16`, `jmp far word [bx]` and `jmp far [bx]` are both `FF 2F`, while `dword` is m16:32 (`66 FF 2F`); under `bits 32`, `jmp far [eax]` is `FF 28` and only `word` gives `66 FF 28`; under `bits 64`, `jmp far [rax]` is `48 FF 28` (m16:64), and `word` reports `far pointer operand 'word' is not available in 64-bit mode`. `qword` is legal only in `bits 64`.
  - Near-indirect branches: `jmp r16` / `jmp [mem]` encode `FF /4`, and `call r16` / `call [mem]` `FF /2` (`jmp ax` → `FF E0`, `call ax` → `FF D0`, `jmp [bx]` → `FF 27`). The **bare memory form** encodes at the 16-bit default width, `word` is equivalent, and it can combine with a segment override (`jmp es:[bx]` → `26 FF 27`). Far-indirect must write `far`: only `jmp far [bx]` is `FF /5`, and `far` is never silently dropped.
  - Operand width of descriptor instructions: the **register** destination width of `sldt`/`str`/`smsw` varies with `0x66`, so `0x66` is emitted when "width differs from current mode default" — under `bits 64`, `sldt ax` is `66 0F 00 C0`, `sldt eax` is `0F 00 C0`, and `sldt rax` is `48 0F 00 C0`; under `bits 16` it is reversed, with `sldt ax` `0F 00 C0` and `sldt eax` `66 0F 00 C0`. The **memory** form's width is fixed by opcode to r/m16 and emits no `0x66` at any width (`sldt word [rax]` → `0F 00 00`). `lmsw`/`lldt`/`ltr`/`verr`/`verw` have only the r/m16 form and do not involve prefixes. There is no r64 form under `bits 16`, so `sldt rax`/`str rax`/`smsw rax` report `64-bit operand is not available in 16-bit mode`.
- Unsupported mnemonics report `unsupported instruction '<name>'`.

### 9.6 Current Limitations

- The listing (`-l`) contains statement records + symbol table + cross-references + statistics (ADR-0028 / ADR-0060, the last three appended after statements in that order). The statistics section gives `size` (bytes) and `stmts`/`insns`/`data` per section (all three are "counts"): `stmts` counts **expanded** statements and corresponds one-to-one with listing lines, with differences being layout statements (`section`/`org`/`align`/`global`/ `extern`/`type`/`res*`/`bits`/`cpu` and pure label lines); `nobits` and empty sections are listed too. Multiple statements from macro expansion are listed individually; macro-body statements are marked with `; <- expansion chain` and given source line numbers **only when the input carries `%line` markers**, otherwise line numbers are `.pp` line numbers (ADR-0063). Each cross-reference gives **`line:column`** (ADR-0062, column is identifier token start, 1-based), with two occurrences on one line recorded as two entries and references inside a macro body recorded only by line with no column.
- Expansion chains give **each macro's name and call site** (ADR-0064 / ADR-0106): each macro name is suffixed with `(file:line)` meaning **where that level was invoked**; macro body lines carry the invocation line number (no line interpolation, `__LINE__` convention), so multiple macro levels triggered by one statement have the same position. The only multi-round construct is `%rep`, written `"@<round>/<total>"` (total known before expansion, ADR-0106 D2); the legacy hand-marked form `@<round>` is still accepted (total unknown, displayed as-is). Lines in `nobits` sections that "have size but no bytes" (`res*` and in-section `align`) are marked after the source with `; occupies N bytes` (ADR-0106 D4). Chains deeper than 8 end with `...`.
- Strings are supported in `db`/`dw`/`dd`/`dq` (all three quote forms, escapes only in backquotes, zero-padded to element width when width > 1, ADR-0031 D7 / ADR-0069); strings in instruction operands are errors.
- A **narrowing site** is a position where field width is fixed by encoding structure or pseudo-op while the expression value is a 64-bit integer, split by "value decides what goes in the field" versus "value decides which field is selected" into two families (ADR-0068). **Family A** is the former: each numeric item of a data pseudo-op, instruction immediate fields, 8-bit immediate operands (`pextrb` etc.), and 8-bit port numbers. **Family B** is the latter: the feasible domain of `imm8` sign-extended short forms (`83`/`6A`/`6B`), `AS200` (64-bit operand taking a sign-extended 32-bit immediate), `AS201` (negative shift count), `AS205` (branch target out of range), and `EX011` (shift count). Expressions are always evaluated as 64-bit integers and `bits` mode does not affect evaluation width.
- Family A's default setting (`--number-overflow error`) checks value range by element width under the rule "signed lower bound .. unsigned upper bound": `db` accepts `-128..255`, `dw` `-32768..65535`, `dd` `-2147483648..4294967295`; `dq` performs no range check (as long as the literal fits 64 bits, wider reports `AS010`). Out of range reports `AS023` and is **rejected** — after `%assign ch 'ab'` evaluates to `0x6261`, `db ch` is an error and is never silently written as `0x61`. To take the low bits explicitly, write `db ch & 0xFF` or `trunc(ch)`; to write characters byte by byte, use the string `db 'ab'`. This shares the "no silent immediate truncation" principle with FR-72.
- `--number-overflow warn` (config key `"number-overflow": "warn"`, ADR-0068) changes family A overflow into "report `AS241` warning + take low bits by field width + still emit artifact": `db 300` emits `2C`, `mov al, 300` emits `B0 2C`, and exit status stays 0. Bytes are **exactly the same** as `trunc(...)`/`&` masking, with the only difference being whether a warning is emitted. Family B is unaffected and still reports and rejects. This setting is **not byte-identical to NASM**: form selection is unaffected by truncation (`push 0x100000000` emits `68 00 00 00 00`, NASM emits `6A 00`). `AS241` is a warning and can be silenced with `--suppress AS241` (silencing does not change artifacts).
- **Deliberate deviation**: `dq 1 << 64` reports `EX011` (shift count 0..63), while NASM masks with `& 63` to `1 << 0` without warning. `& 63` masks the UB neighborhood of shift counts (x86 hardware takes only the low 5/6 bits), which is a different category from "field too narrow to hold a value", so we do not follow it, and `--number-overflow` does not affect it either.
- **Deliberate APX immediate deviations** (TC-237 / ADR-0176): `add {evex} [rax], 1` requires an explicit memory width (`AS119`), while NASM defaults to word (`62 f4 7d 08 83 03 01`); `add al, bl, 0x100`, `add ax, bx, 0x10000`, and `add rax, rbx, 0x123456789` report `AS023`, and `add {evex} rax, 0xFFFFFFFF` reports `AS200`, where NASM silently truncates or treats `0xFFFFFFFF` as `-1`. The criterion matches the existing "no silent immediate truncation" rule (FR-72).
- **Deliberate REX2 deviations and remaining gaps** (TC-239 / ADR-0177, TC-240 / ADR-0178, TC-242 / ADR-0180, TC-245 / ADR-0183, TC-246 / ADR-0184, TC-247 / ADR-0185, TC-248 / ADR-0186, TC-249 / ADR-0187, TC-250 / ADR-0188, TC-251 / ADR-0189, TC-253 / ADR-0190): NASM's `{rex2}` coverage is larger. This repo marks `R2OK` on the 11 legacy rows of `add` and the other seven `arith` instructions (`or`/`adc`/`sbb`/`and`/`sub`/`xor`/`cmp`), the 12 legacy GPR rows of `mov` and one `rm64` row each of `jmp`/`call`, and eight legacy `push`/`pop` rows (gpr16/gpr64, m16/m64); TC-244 / ADR-0182 adds 16 rows of `test`/`imul`/`mul`/`div`/`idiv` and four gpr64 rows of `mov cr/dr`; TC-245 / ADR-0183 adds eight rows of `inc`/`dec`/`neg`/`not` and 48 legacy rows of `shl`/`shr`/`sar`/`sal`/`rol`/`ror`/`rcl`/`rcr`; TC-246 / ADR-0184 adds the `6A`/`68` rows of `push imm`; TC-247 / ADR-0185 adds one row of `lea gprW,memg`, eight rows of `bt`/`bts`/`btr`/`btc`, and four rows of `shld`/`shrd` (`R2OK` form count 102→110→130→186→188→201→**205**). Therefore `mov` (register/memory/all immediate shapes), `jmp r/m64`, and `call r/m64` accept `{rex2}` and automatic EGPR selection: `{rex2} mov rax, rbx` = `D5 08 89 D8`, `mov rax, r16` = `D5 48 89 C0`, `mov r16, 1` = `D5 10 B8 01 00 00 00`, `jmp r16` = `D5 10 FF E0`, `{rex2} push rax` = `D5 00 50`, `push r16` = `D5 10 50`, and `{rex2} push word [rax]` = `66 D5 00 FF 30`. REX2 for legacy `push`/`pop` always has W=0, separate from `pushp`/`popp`'s W=1 (`D5 08/18 50`). `lea`, `bt`/`bts`/`btr`/`btc`, and `shld`/`shrd` accept `{rex2}` and EGPR via TC-247 / ADR-0185 (`{rex2} lea rax, [rbx]` = `D5 08 8D 03`, `lea rax, [r16]` = `D5 18 8D 00`, `bt r16, rax` = `D5 98 A3 C0`, `bt qword [r16], 3` = `D5 98 BA 20 03`, `shld qword [r16], rax, cl` = `D5 98 A5 00`, `shrd r16, rax, cl` = `D5 98 AD C0`); segment registers fs/gs of `push`/`pop` accept `{rex2}` via TC-248 / ADR-0186 (`{rex2} push fs` = `D5 80 A0`, `{rex2} pop fs` = `D5 80 A1`, `{rex2} push gs` = `D5 80 A8`, `{rex2} pop gs` = `D5 80 A9`), while es/cs/ss/ds remain rejected in long mode; 32-bit EGPR addresses were opened by TC-249 / ADR-0187 (`r16d`–`r31d`, `mov eax, [r16d]` = `67 D5 10 8B 00`, with `0x67` before `D5`, and `mov r16d, eax` = `D5 10 89 C0`); 8/16-bit EGPR names were opened by TC-250 / ADR-0188 (`r16w`–`r31w`, `r16b`–`r31b`, `mov r16w, ax` = `66 D5 10 89 C0`, `mov r16b, al` = `D5 10 88 C0`, `push r16w` = `66 D5 10 50`, with 16 bits carried by `66` before `D5`); the `bt` family has only one APX path via REX2 (the APX spec has no EVEX/NF shapes for it, ADR-0189); any combination of `{rex2}` with `{vex}`/`{evex}`/`{nf}` reports `AS268` (TC-253 / ADR-0190); still blank: `mov r16, ds` / `mov ds, r16` and `{rex2} jmp rel` are rejected by operand-shape diagnostics (NASM accepts them). On the disassembly side, REX2 with `M0=0` and `M0=1` (0F map) is decoded and REX2 text always carries `{rex2}`; `B8+rd id` (W=0) renders with a 32-bit register name (`D5 10 B8 FF FF FF FF` = `{rex2} mov r16d, -0x1`, same criterion as `mov eax, -0x1`); `D5 00 50` decodes as `{rex2} push rax`; REX2 with EGPR memory base/index decodes back to r16–r31 from payload B4/X4 (`D5 18 8B 00` = `{rex2} mov rax, qword [r16]`, `D5 38 8B 04 60` = `{rex2} mov rax, qword [r16+r20*2]`, and `D5 18 8B 45 00` = `{rex2} mov rax, qword [r21]`), and `push`/`pop`/`inc`/`shl` and other `R2OK`-marked memory forms likewise render with EGPR bases; the `6A`/`68` rows of `push imm` were marked `R2OK` by TC-246 (`{rex2} push 1` = `D5 00 6A 01`, `{rex2} push 0x1234` = `D5 00 68 34 12 00 00`, always W=0). REX2 rows for `test`/`imul`/`mul`/`div`/`idiv` and `mov cr/dr` were added by TC-244 / ADR-0182 (`D5 88 AF C3` = `{rex2} imul rax, rbx`, `D5 80 22 C0` = `{rex2} mov cr0, rax`); `test`'s `A8`/`A9` accumulator rows still use only non-REX2 (REX2 uses `F6/0`/`F7/0`, as in NASM). The 2-operand `imul` immediate still uses the existing `69/iz` (7 bytes), while NASM emits `6B/ibs` (4 bytes), registered as a `diff`. TC-245 / ADR-0183 made unary and shift families accept `{rex2}` and automatic EGPR selection: `{rex2} inc rax` = `D5 08 FF C0`, `{rex2} inc ax` = `66 D5 00 FF C0`, `inc r16` = `D5 18 FF C0`, `{rex2} neg al` = `D5 00 F6 D8`, `{rex2} shl rax, cl` = `D5 08 D3 E0`, `{rex2} shl rax, 1` = `D5 08 D1 E0` (implicit 1 still uses `D0`/`D1`), `shl r16, 2` = `D5 18 C1 E0 02`, and `{rex2} rcr ax, cl` = `66 D5 00 D3 D8`; non-REX2 `inc rax` = `48 FF C0` and `shl rax, 1` = `48 D1 E0` are unchanged. Disassembly renders these map0 bytes with `{rex2}` (`D5 18 C1 E0 02` is rendered `{rex2} shl r16, 0x2` because `sal` and `shl` share encoding and row order selects `shl`). TC-247 / ADR-0185 made `lea`/the `bt` family/`shld`/`shrd` likewise accept `{rex2}` and EGPR, with disassembly decoding `D5 18 8D 00` = `{rex2} lea rax, qword [r16]`, `D5 98 A3 00` = `{rex2} bt qword [r16], rax`, and `D5 98 A4 00 03` = `{rex2} shld qword [r16], rax, 0x3`. All these deviations follow the principle "first ensure we never emit bytes that cannot be re-encoded", and later batches narrow them family by family.
- Multi-byte character constants are packed little-endian in **numeric** positions (`'ab'` = `0x6261`, same as NASM); using one this way in `%assign` (with decoded length ≥2 bytes) produces a `PP027` warning suggesting `%define` (a string macro writes characters in data pseudo-ops, unrelated to numeric truncation). Single-byte character constants (`'A'`, `'\n'`) **do not warn** — folding to a character code loses no information and, after `%define`, `db` emits the same bytes (ADR-0068 D9).
- "I really want only the low bits" uses `trunc(...)` (ADR-0061): `db trunc(ch)` takes low bits by **element width** and skips value-range checking, writing the same number of bytes and producing the same bytes as `ch & 0xFF`. It must **fill the whole operand** — `trunc(ch) + 1` reports `AS239` (put the operation inside: `trunc(ch + 1)`); `trunc` without following parentheses is treated as an ordinary symbol (allowing a same-name constant); `trunc()` / `trunc(a, b)` report "exactly one operand"; a string operand reports `AS239`; and a symbol requiring relocation in object mode also reports `AS239` (truncation is a compile-time assertion and the final value is filled by the linker). Nested `trunc(trunc(x))` is legal and equivalent to truncating once. `trunc` is **point-wise** and stays silent under `--number-overflow warn` (the two are byte-identical on data pseudo-ops), but it covers only data items of those four pseudo-ops — `mov al, trunc(300)` reports `AS013`, where only `& 0xFF` or the warn setting applies (ADR-0068 D7).
- **Encoding lengths** have been aligned with NASM 3.02 in two classes (ADR-0032): the zero-extended short form of `mov r64, imm32` (`B8+rd id`, 5/6 bytes) and baseless `[reg*s]` address compression (s ∈ {2,3,5,9}, saving 4 bytes). The remaining differences are only two equivalent-encoding cases (`xchg` register direction and the order of `rep` with `0x66`/`0x67`, ADR-0030 D3/D4) — same byte lengths, different encoding choices.
- 16-bit mode (`bits 16`) covers common 8086 instructions, segment overrides, far pointers, near-indirect branches, 32-bit operands, and 32-bit addresses (see the 16-bit-mode subsection of 9.5). ADR-0009 §2(5) once listed "far pointer symbols/relocations" as a gap: **symbols** are supported by ADR-0027 (symbols on the offset side, and symbolic offsets of `moffs` per ADR-0016), while **relocations** do not exist under current output formats — `elf64` is always `bits 64`, long mode has no `ptr16:16`/`ptr16:32` forms, so there is no relocatable field. `bits 32` corners are covered by ADR-0024 §8 (TC-025) — `moffs` offsets of 4 bytes, far-pointer `seg:off32`, and m16:32/m16:64 for `jmp`/`call far [mem]` have all landed (see the `bits 32` subsection of 9.5). Still missing are the explicit `dword` prefix for `les`/`lds` (`mfarld` is registered at 16-bit width, so `word` or omission works while `dword` reports `operand size mismatch`) and long-mode `moffs` (`A1` + 8-byte offset; NASM also does not use it in long mode, and enabling it would change existing `bits 64` bytes, a separate trade-off). The 386-new instructions (`shld`/`shrd`, `pushad`/`popad`, `pushfd`/`popfd`, `lfs`/`lgs`/`lss`, `insd`/`outsd`, ADR-0021), control/debug/test registers (`mov eax, cr0` etc., ADR-0022), 32-bit addresses (`0x67` + SIB, ADR-0023), and **`bits 32` mode itself** (ADR-0024: 32-bit default operand, 32-bit default address, no REX, `push imm` `68 id`, mode-default width of `pusha`/`popa`) have all landed. 8086 short encodings follow ADR-0012 D1 (`inc ax` → `40`, `xchg ax, bx` → `93`, `mov al, [disp16]` → `A0`–`A3`, ALU accumulator short forms), effective in **all three modes** since ADR-0025 D1 (see the short-encoding subsection of 9.5; `bits 32`/`bits 64` no longer fall back to the longer generic forms, with the sole exception of `inc`/`dec`'s `40+r`, where long mode uses a REX prefix). **Shift/rotate count 1 is not a short encoding**: `D0`/`D1` are the only legal encodings on the 8086 (`C0`/`C1` were added by the 80186 and are undefined on 8086/8088), so a constant count of 1 uses `D0`/`D1`. `cpu 8086` reports capability gaps for 186-only forms (`pusha`/`popa`, `ins*`/`outs*`, `enter`/`leave`, `push imm8`, `C0`/`C1` immediate shifts, three-operand `imul`), with text such as `instruction '...' requires 80186, which is not enabled by cpu
  '8086'`. **`0F` map-level gating and data-row feature annotations by introduction tier have gated the 8086/286/386/486/586/P6 boundaries at mnemonic level** (TC-010: under `cpu 8086` the whole `0F` map is unusable, and under `cpu 286` it is available but 386-only forms remain rejected) — there is no whole-section gap left on the mode side: 32-bit **operands** (ADR-0020), 32-bit **addresses** (ADR-0023), and **`bits 32` mode itself** (ADR-0024, including S5b `moffs`/far pointers/far-indirect widths) have all landed.
- **Single-byte `push`/`pop` of segment registers in 64-bit mode are rejected** (ADR-0014): `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/`pop ds` all report `instruction 'push' is not available in 64-bit mode` — in 64 bits only `fs`/`gs` remain via `0F A0`/`0F A8` (supported since ADR-0017). The seven single-byte forms under `bits 16` (`06`/`07`/`0E`/`16`/`17`/`1E`/ `1F`) are unchanged, and gpr/mem forms of `push`/`pop` are unaffected.
- **Short encodings work in all three modes** (ADR-0025 D1, superseding the earlier "only `bits 16`" choice): under `bits 32`/`bits 64`, `inc ax` → `66 40`, `xchg ax, cx` → `66 91`, `add al, 1` → `04 01`, `test al, 1` → `A8 01`, and `shl eax, 1` → `D1 E0`, all byte-identical to NASM; the only exception is `inc`/`dec` in long mode (`40` is a REX prefix, so still `66 FF C0`). The 8-bit form of `xchg` has no short encoding: `xchg al, bl` encodes `86 D8` while NASM encodes `86 C3`; the two are same-semantics, both 2 bytes.
- Far-pointer offsets may be symbols and expressions (ADR-0027): evaluation is an **absolute address** (`org` participates) with no segment-base folding — with `bits 16` + `org 0x7C00`, `jmp 0x1000:target` (`target` at `0x7C05`) encodes `EA 05 7C 00 10` and `target+4` `EA 09 7C 00 10`, byte-identical to NASM 3.02; width follows only mode (2/4 bytes), not value, and out-of-range values report `far pointer offset out of 16-bit range` using the pass-2 real value. To get an offset within the segment, subtract the segment base yourself (`jmp 0x1000:target-0x10000`).
- **Relocatable far pointers** (ADR-0229): under `-f omf` with `bits 16`/`bits 32`, `jmp far <sym>` / `call far <sym>` (single operand, no colon) are also accepted, taking the segment from the symbol; `sym` may be a label in this file, `extern`, or `common`. Encoding remains `EA`/`9A` + offset (2/4 bytes) + selector (2 bytes), with the offset field written "symbol offset + addend" and the selector 0; at object level a 16-bit section writes one `LOC=3` and a 32-bit section one `LOC=11` (ADR-0229 D3). A group name as target reports `AS282`, a width prefix (`far dword sym`) reports `AS058`, and non-OMF formats still reject by the constant boundary.
- Segment overrides and far pointers **deliberately deviate from NASM** (ADR-0009 §3 / ADR-0013 §2 / ADR-0027 D2 / ADR-0031 D5): the default dialect accepts only `es:[bx]` outside the brackets (`[es:bx]` reports `segment override must be written outside the brackets`); the nasm dialect also accepts the inside-brackets form per ADR-0084, but the segment register must be first and at most one is allowed; **in 64-bit mode only `fs:`/`gs:` are recognized** (`mov rax, fs:[0x28]` → `64 48 8B 04 25
  28 00 00 00`), while `cs:`/`ds:`/`es:`/`ss:` report
  `segment override 'ds:' has no effect in 64-bit mode (only fs: and gs:
  are recognized)` — NASM happily encodes them, but SDM states these four segments are ignored in long mode, so the emitted prefixes look meaningful but are not; with explicit operands the prefix-statement form `es mov ax, [bx]` is rejected (guidance points to `es:[bx]`); writing a **symbol in the segment side of a far pointer errors** (`far pointer segment must be a constant
  (0..0xFFFF); a label's value is an address, not a segment selector`),
  whereas NASM directly uses a label's absolute address as segment base (`jmp start:0x10` → `EA 10 00 05 7C`). `far` accepts only a memory operand, `<seg>:<off>`, and a single relocatable symbol under OMF (ADR-0229); other forms report `'far' requires a memory operand or a <segment>:<offset> pointer`. Two more deviations for prefix words: `cs stosb`/`cs scasb` **error** (NASM silently emits `2E AA`, but the ES segment cannot be overridden and the prefix is ignored by hardware), and prefix words **do not cross lines** (NASM treats them as bytes, so `cs` alone on a line followed by another instruction can encode; Tatum reports `'cs' must be followed by an instruction` and never outputs bare prefix bytes).
- `xchg`'s **register direction** deliberately differs from NASM (ADR-0030 D3): when both operands are registers, this repo puts the **second** operand in ModRM.reg (`xchg al, bl` → `86 D8`, NASM `86 C3`). Both are same-length and same-semantics with identical iced decoding, and we keep the "simpler first" choice. The same applies to the order of `rep`/`lock` versus `0x66`/`0x67` (see §9.2 prefix group: `F3 66 A5` versus NASM's `66 F3 A5`); changing it would require restructuring prefix emission and relocation adjustment for only byte-order sameness, so we do not (ADR-0030 D4).
- Width prefixes (`byte`/`word`/`dword`/`qword`) by default accept only memory operands; immediate width is decided by form and value range. The sole exception is `push imm`, where a bare width is **operand size**, identical in both dialects (ADR-0215) — `push word 0x1234` → `66 68 34 12`, `push dword 1` under `bits 16` → `66 6A 01`, and `push dword` under `bits 64` reports `AS281`; width prefixes on immediates of other mnemonics still report `size prefix requires a memory operand`, and register operands are rejected too. `strict byte/word/dword/qword` remain the immediate's **field width**; used on `push imm`'s `68` they pin the field, which is the only way to recover bytes when the value fits int8 (`push strict word 1` → `66 68 01 00`, while `push word 1` selects `66 6A 01`).
- Descriptor instructions **deliberately deviate from NASM** (ADR-0011 §3; NASM side is an encoding defect, measured matrix in [`tracking/bug-log.md`](../tracking/bug-log.md) BUG-015): `smsw ax` emits `0x66` (`66 0F 01 E0`) while NASM 3.02 omits it and encodes `smsw eax` (provable by iced-x86 disassembly); `sldt rax`/`smsw rax` retain `REX.W` (`48 0F 00 C0`/`48 0F 01 E0`) while NASM drops it and silently encodes the 32-bit form. The guiding principle is "bytes must express the operand width written in source", independent of the equivalence rules for `far`/`word`.
- The 80286 system-instruction family **is fully encodable** (ADR-0026): `lar`/`lsl`/`arpl` are carried by the data table, while the other 13 (`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`/`smsw`/`lmsw` and `sgdt`/`sidt`/`lgdt`/`lidt`/`invlpg`) use hand-written encoders — for the latter, width words express **structure byte count** (`sgdt tword [bx]` and `invlpg byte [bx]` are legal while `word`/`dword` report `operand size mismatch`). The width of `lar`/`lsl` is decided by the destination register while the **source is always r/m16**: `lar eax, [eax]` and `lar eax, word [eax]` are both `0F 02 00`, while `lar eax, dword [eax]` and `lar eax, ebx` with a 32-bit source register report errors (NASM 3.02 silently ignores the width word and silently encodes r/m16 respectively); `lar rax, bx` under `bits 64` retains `REX.W` (`48 0F 02 C3`), which NASM omits. `arpl` always has 16-bit operands and emits no `66` in any mode (`63 CB`), and reports `not available in 64-bit mode` under `bits 64` (where `63` is `MOVSXD`). `invlpg` is an 80386 instruction and `cpu 286` now reports `requires i386` (it previously silently emitted `0F 01 3F`, BUG-022).
- Instruction encoding covers the common integer subset (including `adc`/`sbb`, `movsx`/`movzx`, `imul`, `mul`/`div`/`idiv`, shifts/rotates, `cmovcc`/`setcc`, `xchg`, `bswap`, `bt`/`bts`/`btr`/`btc`, `bsf`/`bsr`, `cbw`/`cwde`/`cdqe`, `cwd`/`cdq`/`cqo`, and no-operand flag instructions), SSE/SSE2 scalar, packed float, packed integer, SSE3/SSSE3/SSE4 extensions, AVX/AVX2 VEX float, move, and packed integer subsets, half-width/non-temporal moves, cache-control instructions, string instructions and prefixes, atomic instructions, system information instructions, bit count/CRC/byte order, random numbers, port I/O, system registers and descriptor instructions, and common x87 instructions; AMD TBM's nine bit operations (`blcfill`/`blci`/`blcic`/`blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`) and LWP's `llwpcb`/`slwpcb` are supported (XOP encoding, ADR-0153); MMX is supported (70 mnemonics including MMX forms added by SSE/SSE2). AVX/AVX2 covers only the subset above. AVX-512 supports the first EVEX batch (arithmetic and bit logic, masked moves, shifts and rotates, mask-destination compares/tests, conversions, scalar rounding, ternary logic/shuffles/permutes, arithmetic extensions and CD count/conflict detection, moves and broadcasts, compress/expand and narrowing stores, mask↔vector moves `vpmovm2*`/`vpmov*2m`, BW packed integers and shifts, DQ bit logic/classification/extract-insert/range/full-width W1 conversions) plus mask-register instructions (VEX-encoded `kand`/`kmov`/`kshift`/`ktest`, etc.), decorators `{k}{z}`/`{1toN}`/`{rn-sae}`, and EVEX forms of xmm/ymm gated by `avx512vl` (scalar `.LIG.` forms exempt, see 9.3); the narrowing conversion family `vcvttpd2udq`/`vcvtpd2udq`/`vcvttpd2dq`/`vcvtpd2dq`/`vcvtpd2ps` covers all three EVEX widths, memory, and `{1toN}` broadcast forms (including the 128-bit memory form of VEX narrowing rows `vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq`); the DQ family narrowing/widening (`vcvttps2qq`/`vcvtps2qq`/`vcvttps2uqq`/`vcvtps2uqq`/ `vcvtqq2ps`/`vcvtuqq2ps`) and `vcvtudq2pd`/`vcvtdq2pd` likewise cover three widths + memory + broadcast, and `vfpclassps`/`vfpclasspd` gained `{1toN}` broadcast. AVX10.2 saturating truncation conversions `vcvttpd2{dqs,qqs,udqs,uqqs}`, `vcvttps2{dqs,qqs,udqs,uqqs}`, and scalar `vcvttss/sd2{sis,usis}` cover EVEX MAP5's three widths, explicit LL for narrowing/widening, `{1toN}` broadcast, and `{sae}`, with AVX-512F's `vcvtps2udq`/`vcvttps2udq` completed in the same batch (ADR-0148). Gather/scatter covers `vgatherdps/dpd/qps/qpd`, `vpgatherdd/dq/qd/qq`, `vscatterdps/dpd/qps/qpd`, and `vpscatterdd/dq/qd/qq` — 16 mnemonics in three widths (VSIB indices may be xmm/ymm/zmm); mask `{k}` may be omitted per NASM behavior (with `EVEX.aaa=0`, illegal per SDM but byte-identical to NASM), while `{z}` is always rejected. Rounding/SAE is implemented by SDM permission classes: ER family (`vaddps/pd`, `vsubps/pd`, `vmulps/pd`, `vdivps/pd`, `vsqrtps/pd`, `vscalefps/pd`, `vcvtps2dq`, `vcvtpd2dq`, `vcvtpd2ps`, `vcvtqq2ps`, `vcvtps2qq`, and scalar `vaddss/sd` etc.), SAE family (`vmaxps/pd`, `vminps/pd`, `vgetexpps/pd`, `vcvttps2dq`, `vcvttpd2dq`, `vcvtps2pd`, `vexp2ps/pd`, `vrcp28ps/pd`, `vrsqrt28ps/pd`, and scalar forms), and `vrangess/sd` accepting neither (with imm8). AVX512PF's 16 prefetch mnemonics (`v(gather|scatter)pf(0|1)(dps|dpd|qps|qpd)`) are supported with a single memory operand and LL always 512. EVEX forms for data movement and broadcast were added: loads/stores of `vmovaps/apd/ups/upd`, `vmovddup/sldup/shdup`, scalar `vmovss/sd`, `vmovd/q`, `vmovntps/pd/dq`, and `vbroadcastss/sd` (SD minimum 256 bits). Three measured constraints: these move mnemonics' EVEX forms have **no broadcast**; `vmovd`/`vmovq`/`vmovnt*` **accept no decorators**; `vmovq xmm, xmm` uses W1 in EVEX (W0 in VEX). EVEX forms of 16 packed-integer mnemonics were added: `vpabsb/w/d`, `vpmaddwd`, `vpmullw/hw/huw`, `vpsadbw`, `vpsubq`, `vpmuldq`, `vpmuludq`, `vpmulld`, `vpmaxsd/ud`, and `vpminsd/ud`. Three measured constraints: dword broadcast uses T4 (disp8×4) and qword broadcast T8 + W1 (`vpmuldq`/`vpmuludq`/ `vpsubq`, disp8×8); BW-class forms (`vpabsb/w`, `vpmaddwd`, word forms of `vpmull*`, `vpsadbw`) have **no broadcast** and memory operands must be full width (writing `dword`/`word` reports `operand size mismatch`); EVEX `vpsadbw` has **no mask** (SDM instruction row has no `{k1}{z}`). Shuffle/unpack and dword variable shifts were added: `vpshufd/hw/lw`, `vpslldq/rldq`, `vpsrad` (imm8), `vpermilps/pd` (imm8 and register-control forms), `vshufps/pd`, `vunpcklps/hps/lpd/hpd`, and `vpsllvd`/`vpsrlvd`/ `vpsravd` (VEX 128/256 + EVEX + broadcast). Four measured constraints: EVEX `vpslldq`/`vpsrldq` have **no mask**; `vpshufhw/lw` operate by word and have **no broadcast** (`vpshufd` has `m32bcst`); `vshufps/pd` and `vpermil*` support broadcast in both forms but imm8 must be last, and NASM's "broadcast not permitted" with no imm8 is actually an argument-count error; immediate-shift forms (`vpsll/rl/ra`, `vprol/r`) **allow memory and broadcast** (Op/En FVI) where previously only register forms were registered. Half-width source-extension moves were added: 12 mnemonics of `vpmovsx`/`vpmovzx` in `bw`/`bd`/`bq`/`wd`/`wq`/`dq` × three widths (source is always half destination width: bw/wd/dq land on xmm/xmm/ymm in that order and bd/bq/wq on xmm/xmm/xmm). Three measured constraints: these forms have **no broadcast** (source element width differs from destination, so one broadcast cannot fill the destination); disp8 compression uses **source element width** for tuples (bw/wd/dq → T8/T16/T32, bd/wq → T4/T8/T16, bq → T2/T4/T8), and using destination width would be entirely wrong; among ISA keys only `VPMOVSXBW`/`VPMOVZXBW` require `avx512bw`, the other ten (including `VPMOVSXWD`, `VPMOVSXDQ`) require only `avx512f`. EVEX forms of scalar compares were added: one row each of `vcomiss`/`vucomiss`/`vcomisd`/`vucomisd`. The point is that **results still go to EFLAGS so there is no mask**, but `{sae}` was added (SAE family, not ER, so `{rn-sae}` family is rejected) and `{sae}` requires a register source; scalar `.LIG.` exempts the xmm tier from `avx512vl`. Low-numbered registers still use VEX with no decorator and bytes are unchanged. The meaning of the `NM` flag was accordingly narrowed from "accepts no decorators" to "accepts no mask or broadcast", leaving rounding/SAE to separate `ER`/`SAE` declarations. EVEX forms of scalar conversions were also completed: `vcvtss2sd`, `vcvtsd2ss`, `vcvtss2si`/ `vcvttss2si`/`vcvtsd2si`/`vcvttsd2si` (one each for r32/r64), and `vcvtsi2ss`/ `vcvtsi2sd` (two each for register and memory sources). Note this family's **rounding permissions are not uniform**: precision-preserving or pure-truncation forms (`vcvtss2sd`, `vcvttss2si`, `vcvttsd2si`) accept only bare `{sae}`; precision-losing forms (`vcvtsd2ss`, `vcvtss2si`, `vcvtsd2si`, `vcvtsi2ss`, `vcvtsi2sd`) accept only `{rn,rd,ru,rz}-sae`. Masks appear only on destinations of `vcvtss2sd`/`vcvtsd2ss`; other forms (`NM`) accept neither masks nor broadcasts. K-destination compare forms were also completed: EVEX forms of `vcmpps`/`vcmppd`/`vcmpss`/`vcmpsd` write results into **mask registers** (`k1{k2}`), distinguished from VEX forms of the same mnemonic only by destination type (k versus xmm), so the two coexist unambiguously. Points: predicates are still `imm8` (low 5 bits effective, upper 3 reserved but unchecked on both sides); `{k2}` is a **merging mask** so `{z}` is always rejected; packed forms have broadcast (ps→`m32bcst`, pd→`m64bcst`) while scalar forms do not; `{sae}` works only on 512-bit packed and `.LIG.` scalar forms and requires a register source. This slice also relaxed the position of standalone decorator groups (see the decorator item in §9.5) because NASM writes `{sae}` before imm8. FMA3 was added: `vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub` and `vfmaddsub`/`vfmsubadd` in the three accumulation orders 132/213/231, with packed ps/pd and scalar ss/sd, 60 mnemonics total, registered for VEX 128/256 and EVEX three widths simultaneously. Four measured constraints: the `addsub`/`subadd` families have **no scalar**; **ss/sd are the ps/pd opcodes +1** (`vfmadd132ps:98` versus `vfmadd132ss:99`) and cannot be inferred as "same form, same code"; packed forms have broadcast (`m32bcst`/`m64bcst`) while scalar forms do not; the whole family is ER (`{rn-sae}` family, packed only at 512 bits, scalar `.LIG.` unrestricted, requiring register sources). Low-numbered registers still use VEX with no decorator. One **cross-slice gating defect** was fixed: mixed VEX/EVEX mnemonics previously did mnemonic-level pre-blocking by the first form's extension requirement and form matching returned at the first capability failure, so no EVEX FMA could encode under `cpu avx512f` (the capability closure parent of `avx512f` is `avx2`, not including `fma`). It now checks per form, records the gap, and continues trying; only after all forms fail does the earliest gap produce the diagnostic. F16C was added: `vcvtph2ps` (half→single) and `vcvtps2ph` (reverse, `/s` store form plus trailing imm8), each with VEX and EVEX three widths. Five constraints: source/destination widths **always differ by one tier** (`xmm←m64`, `ymm←m128`, `zmm←m256`, reverse for stores),
  same-width spellings are rejected on both sides; the `hvm` tuple uses the **narrower side** (source on load, destination on store), so `[rax+8]` and `[rax+16]` land on the same disp8 at different widths; the mandatory prefix of both families is **66, not F3**; the load side has **no broadcast** and `{sae}` belongs only to 512 bits with a register source; 512-bit `{sae}` on stores supports only **register destinations** (which may coexist with a mask), while memory destinations with rounding report an error — stricter than NASM because bytes for that combination are untrustworthy on both sides (NASM's disp8 scale comes from an unprocessed branch and iced-x86 calls it illegal). Rounding of `vcvtps2ph` is chosen by **imm8 bits 1:0** (bit2 means use MXCSR), not by a `{rn-sae}` decorator, and out-of-range immediates are accepted as raw imm8. Note this implementation has **no oword/yword size prefixes**: 128/256-bit memory operands are written directly as `[rax]`, with width determined by the matched form. AVX10.1/10.2 conversions were added (ADR-0136): `vcvt2ps2phx` (AVX10.1, two-source PS→PH) and AVX10.2 FP8 conversions (`vcvthf82ph`, `vcvtph2hf8(s)`, `vcvtph2bf8(s)`, `vcvt2ph2hf8(s)`, `vcvt2ph2bf8(s)`, `vcvtbiasph2hf8(s)`, `vcvtbiasph2bf8(s)`) plus saturating integer conversions (`vcvt[tt]ph2ibs/iubs`, `vcvt[tt]ps2ibs/iubs`, `vcvt[tt]bf162ibs/iubs`), 26 mnemonics / 78 forms. Points: FP8 and `vcvt2ps2phx` allow only masks; among saturating conversions only 512-bit register-form non-truncating `vcvt*` accept `{rn-sae}` and truncating `vcvtt*` accept `{sae}`, while BF16 saturating conversions accept neither; memory sources with decorators are still rejected. FP8 narrowing/widening memory width is decided by the form, so `[rax]` suffices. `iced-x86` 1.22 cannot decode these bytes yet, so the byte criterion is NASM 3.02 plus SDM field tables. AVX512-BF16 conversions and AVX-NE-CONVERT were added (ADR-0137): `vcvtne2ps2bf16` (two-source, three operands) and `vcvtneps2bf16` (single-source, narrowing by half) use EVEX and accept `{k}{z}` and `{1to4}`/`{1to8}`/`{1to16}` broadcasts but not ER/SAE; `vcvtneps2bf16`'s LL decides source width (m128/m256/m512) and destination width follows as xmm/xmm/ymm. The six AVX-NE-CONVERT instructions (`vcvtne{e,o}bf162ps`, `vcvtne{e,o}ph2ps`, `vbcstnebf162ps`, `vbcstnesh2ps`) are VEX 128/256 with memory-only sources and no mask/broadcast/SAE, with no VEX disp8 compression; the new capability key `avxneconvert` is attached only to `sapphirerapids`. NASM's proprietary spelling `vbcstnebf16ps` (absent from SDM and iced-x86) is not registered. These bytes are decodable by iced-x86 1.22, with byte criteria from NASM 3.02 plus iced-x86. AVX10.2 non-conversion float was added (ADR-0138): 30 BF16 arithmetic/comparison mnemonics (`vadd/sub/mul/div/max/minbf16`, `vminmaxbf16`, `vsqrtbf16`, `vscalefbf16`, `vgetexp/getmant/rcp/rsqrt/reduce/rndscalebf16`, `vfpclassbf16`, `vcmpbf16`, `vcomisbf16`, and 12 BF16 FMA), `vminmaxps/pd/ph/ss/sd/sh`, and `vcomxss/sd/sh` with `vucomxss/sd/sh`, 42 mnemonics / 76 forms, all gated by `avx10-2`. Points: BF16 accepts `{k}{z}` and `{1to8}`/`{1to16}`/ `{1to32}` broadcasts (`m16bcst`) but not ER/SAE; VMINMAX accepts only bare `{sae}`, with packed forms at 512 bits only and scalar `.LIG.` unrestricted, and broadcast cannot combine with `{sae}`; VCOMX/VUCOMX are two-operand, without masks, and may carry `{sae}`, with `ss` using F3, `sd` F2+W, and `sh` F3+M5. The disp8 scale for 16-bit broadcast/scalar is 2 bytes per SDM, while NASM 3.02 uses 4 (BUG-042), so the matrix covers only zero displacement. `iced-x86` 1.22 still reports `(bad)` for these bytes, with criteria from NASM 3.02 plus SDM tuple rules. AVX10.2 integer VNNI and media were added (ADR-0139): six VNNI-INT8 (`vpdpbssd/ssds/sud/suds/uud/uuds`), six VNNI-INT16 (`vpdpwsud/wsuds/wusd/wusds/wuud/wuuds`), and `vdpphps` are EVEX, accept `{k}{z}` and `m32bcst` broadcast (`{1to16}`, `T4`), and do not accept ER/SAE; `avx10vnniint8` and `avx10vnniint16` are independent and both have `avx10-2` as parent. `vmpsadbw` gained three rows: VEX 128/256 (`avx`/`avx2`, no mask, no broadcast, no disp8 compression) first and AVX10.2 EVEX (`avx10-2`, accepts `{k}{z}`, no broadcast) after; xmm/ymm without masks hit VEX, matching NASM's default. VEX rows use NASM 3.02 + iced-x86 double criteria, and iced-x86 1.22 still reports `(bad)` for AVX10.2 EVEX bytes. AVX-512 FP16 legacy non-conversion was added (ADR-0140): `vcomish`/`vucomish` are `LIG.NM.SAE.NP.M5` two-operand (`xmm,xmm/m16`, `T2`, no mask, optional `{sae}`); `vreduceph`/`vrndscaleph` have two rows each (`TFV` and `m16bcst` `T2` at `NP.0F3A:56/08`), and `vreducesh`/`vrndscalesh` are `xmm,xmm,xmm/m16,imm8` at `57/0A` (three-operand NDS, TC-256 / ADR-0193), accepting `{k}{z}` but not SAE; `vfcmulcsh`/`vfmulcsh` (conjugate F2 / non-conjugate F3, `MAP6:D7`) and `vfcmulcph`/`vfmulcph` (`D6`, `m32bcst` `{1to16}`) also accept `{k}{z}`, with complex multiply's broadcast unit 32 bits (a pair of FP16s, `T4`). NASM's two-operand shorthand is covered by the existing operand-elision path with no extra data rows; `{sae}`/`{er}` allowed by SDM but unverifiable with NASM 3.02 is not registered. The second batch of AVX-512 FP16 legacy non-conversion was added (ADR-0146): `vgetexpph` (`SAE.66.M6:42` `TFV` + `m16bcst` `T2`), `vgetexpsh` (`NDS.LIG.SAE.66.M6:43`, three operands `xmm,xmm,xmm/m16` per SDM), `vscalefph` (`NDS.ER.66.M6:2C`, two rows), `vscalefsh` (`NDS.LIG.ER.66.M6:2D`), `vrcpph`/`vrsqrtph` (`66.M6:4C/4E`, two rows each), `vrcpsh`/`vrsqrtsh` (`LIG.66.M6:4D/4F`), `vfpclassph` (`NP.0F3A:66` `TFV` + `L0/L1/L2` `BC8/16/32` broadcast `T2`), `vfpclasssh` (`NP.0F3A:67`), and `vmovsh` (`NDS.LIG.F3.M5:10` three-operand register, `LIG.F3.M5:10` load, and `LIG.F3.M5:11/s` store) — 11 mnemonics / 20 forms, all on existing `avx512fp16`. Points: this family's `vgetexp*`/`vscalef*`/`vrcp*`/`vrsqrt*` are in **MAP6** (`P0=F6`) unlike same-family arithmetic in MAP5; `vgetexpph`/`vgetexpsh` accept `{sae}` (512/scalar only) and `vscalefph`/`vscalefsh` accept `{rn,rd,ru,rz}-sae`; `vrcp*`/`vrsqrt*` per SDM **do not accept** `{sae}` (NASM 3.02 grants it for scalars as its own extension); `vfpclassph/sh` use NP while `vfpclassps`/`vfpclasspd` use 66. The inconsistency between `vgetexpsh` and the older `vgetexpss`/`vgetexpsd` two-operand convention is noted in §9.6. The AVX-512 FP16 closing codes were added (ADR-0147): `vgetmantph` (`SAE.NP.0F3A:26` `TFV` + `m16bcst` `T2`), `vgetmantsh` (`NDS.LIG.SAE.NP.0F3A:27`, three operands `xmm,xmm,xmm/m16,imm8` per SDM), `vcmpph` (`NDS.SAE.NP.0F3A:C2` `TFV` + `m16bcst` `T2`), and `vcmpsh` (`NDS.LIG.SAE.F3.0F3A:C2`) — four mnemonics / six forms, all on existing `avx512fp16`. Points: `vgetmant*` and packed `vcmpph` use **NP** while only scalar `vcmpsh` uses **F3**; `{sae}` is registered only on 512-bit packed rows and scalar rows, not broadcast rows (mutually exclusive with EVEX.b; non-512 packed forms with `{sae}` are rejected per existing AS224). The HINT_NOP multi-byte NOP family was completed for 0–63 (ADR-0141, first half by TC-206 and closeout by TC-209): 64 mnemonics, each with three rows `r16/m16` (`SSE.66.0F`), `r32/m32` (`SSE.NP.0F`), and `r64/m64` (`SSE.W.NP.0F`), with fixed `/reg` derived from number (`hint_nop0` is `0F18 /0`, `1`–`7` are `0F18 /1`–`/7`, `8`–`15` `0F19 /0`–`/7`, `16`–`23` `0F1A`, `24`–`31` `0F1B`, `32`–`39` `0F1C`, `40`–`47` `0F1D`, `48`–`55` `0F1E`, and `56`–`63` `0F1F`), all on an empty capability key and with xref `a` (SDM states NOP does not initiate a memory operation); `0F 18 /0` shares encoding with `prefetchnta` and `0F 18 /1`–`/4`, `/6`, `/7` with the other prefetch rows, with disassembly assigning no-66 memory forms to prefetch and register forms to this family by row order; `0F 1F /0` shares bytes with SDM's multi-byte `NOP`, while `nop` still accepts only `90`. NASM defaults memory operands to 16 bits and requires `dword`/`qword` for 32/64 bits; the generator relaxed mnemonic validation to allow `_` in names and the lexer already supports it. The XSAVE64 legacy and MOVRS/PREFETCH access micro-family were added (ADR-0142): `xsaveopt64`/`xsavec64`/`xsaves64`/`xrstors64` are `m` forms with one more `REX.W` under the existing `xsave` key; `prefetchit0`/`prefetchit1` use new key `prefetchi`, and `prefetchrst2` and `movrs` new key `movrs`, with the three prefetch operands still `m` (
  xref `a`). `movrs` has four widths: 8 bits uses opcode `0F38:8A`, and 16/32/64 bits use `0F38:8B` with `66`/none/`REX.W`; the generator requires `/r`'s first operand to be a pure register type (`r8,m8`, etc.) and disassembly explicitly renders `byte`/`word`/`dword`/`qword` from the type word. The AVX-VNNI VEX family was added (ADR-0144): 16 mnemonics from manual F.1.79–F.1.81 (`vpdpbusd`/`vpdpbusds`, `vpdpwssd`/`vpdpwssds`, `vpdpbssd`/`vpdpbssds`, `vpdpbsud`/`vpdpbsuds`, `vpdpbuud`/`vpdpbuuds`, `vpdpwsud`/`vpdpwsuds`, `vpdpwusd`/`vpdpwusds`, `vpdpwuud`/`vpdpwuuds`) each with one `vx,vx,vx/mvx` row, with `vx` + VEX.L covering 128/256 bits; no mask, no broadcast, and no ER/SAE. VEX rows come after existing EVEX rows: the default still yields EVEX bytes and only explicit `{vex}` (ADR-0143) takes VEX; enabling only `cpu avxvnni`/`avxvnniint8`/`avxvnniint16` also yields VEX because EVEX gating fails. The three keys are mutually exclusive with their corresponding EVEX keys: base VNNI on `avxvnni`, the six INT8 on `avxvnniint8`, and the six INT16 on `avxvnniint16`. Zero-extension partial-vector copies were added (ADR-0145): one row each of the four forms from NASM manual F.1.114 — `vmovd xmm,xmm` (`EVEX.NM.F3.0F:7E/r`), `vmovw xmm,xmm` (`EVEX.NM.F3.M5:6E/r`), `vmovw xmm,r16/m16` (`EVEX.66.M5:6E/r`, with load direction allowing `{k}{z}`), and `vmovw r16/m16,xmm` (`EVEX.NM.66.M5:7E/s`) — all on existing `avx10-2`, with fixed xmm destination and element tuples `T4`/`T2`. Vector sources are distinguished by pp=F3 from the existing EVEX(66) r/m source rows; default VEX short forms and EVEX(66) bytes for high registers under `cpu all` are unchanged; the three vector-vector and store rows of `vmovd`/`vmovw` still reject masks and broadcast, and F.1.103's `vmovw xmm{k}{z},r16/m16` is covered by ADR-0150 while NASM reports `mask not permitted` for store and vector-vector directions. AES-NI and VAES were added: legacy `aesenc`/`aesenclast`/`aesdec`/`aesdeclast`/ `aesimc`/`aeskeygenassist` are **SSE forms with 66 prefix** (0F38 DC..DF, DB, and 0F3A DF + imm8) requiring `aes`; `vaesenc`/`vaesenclast`/`vaesdec`/ `vaesdeclast` are NDS three-operand VEX 128/256 and EVEX three widths, while `vaesimc`/`vaeskeygenassist` are **VEX.128 only** (vvvv reserved, with no 256-bit or EVEX form). Four measured constraints: VAES is an independent CPUID feature that hardware-wise implies AVX and AES-NI, so `cpu vaes` lights three bits while `cpu aes` encodes only the legacy six and `cpu avx` encodes no VAES at all; EVEX forms despite a 4-byte prefix **accept no decorators** (no `{k}{z}`/broadcast/SAE; NASM reports `mask not permitted` and iced-x86 reports unsupported opmask), with text `does not accept mask or broadcast decorators`; 512-bit memory sources compress disp8 by **TFV** (64-byte scale, `[rax±64]` disp8 and ±65 disp32); and 128/256-bit EVEX can only be triggered by `xmm16`–`xmm31`/`ymm16`–`ymm31`, since low-numbered registers hit VEX rows first. Two existing syntax differences from NASM also apply: NASM accepts NDS two-operand shorthand (`vaesenc xmm1, xmm2`) while this implementation requires all three operands; and out-of-range imm8 for `aeskeygenassist` (such as 256) errors here while NASM truncates by byte. BMI2 was added: `pdep`/`pext`/`mulx`/`rorx`/`bzhi`/`sarx`/`shlx`/`shrx`, each with one 32/64-bit form (**no 16-bit form**). Two operand orders coexist: `pdep`/`pext`/`mulx` are `dest, vvvv-source, rm-source`, while `bzhi`/`sarx`/`shlx`/ `shrx` are `dest, rm-source, vvvv-source` — the third operand goes to vvvv and ModRM.rm shifts forward one position, expressed by new `NDS3` role. Four measured constraints: `rorx` has no vvvv (reserved value) and its imm8 is a **true value** (0..255, `-1` accepted as 0xFF, 256 errors), not a shift-count mask; the mandatory prefixes of the four `NDS3` instructions differ (`bzhi`=NP, `sarx`=F3, `shlx`=66, `shrx`=F2) while only `pdep`/`mulx` are F2 and `pext` F3, so "same family, same prefix" cannot be inferred; three operands must be equal width; and the vvvv position accepts only registers, with memory landing only in rm (`pdep eax, [rax], ecx` errors). `cpu bmi2` implies `bmi1` (parent chain in `cpus.dat`), not vice versa. BMI1 was added (`tzcnt` already existed as legacy `F3 0F BC`): `andn`, `bextr`, `blsi`, `blsmsk`, and `blsr` are **VEX, LZ, pp=NP**, each with one 32/64-bit form. Three easy mistakes: `andn` is `dest, vvvv-source, rm-source` (NDS); `bextr` is `dest, rm-source, vvvv-source` (NDS3, same family as `bzhi`); and `blsi`/ `blsmsk`/`blsr` are **NDD** — the destination goes to vvvv and ModRM.reg holds fixed extensions `/3`, `/2`, `/1` (all three share opcode F3). `cpu bmi2` implies `bmi1`, so `cpu bmi2` can also encode these five. PCLMULQDQ was added: `pclmulqdq` is legacy `66 0F3A 44` + imm8; `vpclmulqdq` is VEX NDS three operands + imm8 in 128/256 tiers (`C4 E3 71 44 /r ib`); and the 512-bit EVEX form (`zmm` destination, `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`, NASM `62 f3 6d 48 44 cb 11`) was completed by TC-135, requiring `cpu vpclmulqdq` and `avx512f` (Ice Lake onward). The EVEX row is marked `NM`: masks/zeroing and broadcast are rejected, matching NASM 3.02. SHA was added with seven instructions: `sha1msg1`/`sha1msg2`/`sha1nexte`/`sha256msg1`/ `sha256msg2`/`sha256rnds2` (`NP 0F38 C8..CD`) and `sha1rnds4` (`NP 0F3A CC` + imm8). The family has **no prefix** (NP), **no VEX/EVEX form**, and no 16-bit form; `sha256rnds2`'s implicit `xmm0` operand is not expressed syntactically (as in NASM, only two explicit operands are written). ADX was added: `adcx` (`66 0F38 F6`) and `adox` (`F3 0F38 F6`) share an opcode and have **only 32/64-bit widths** — no 16-bit form, so unlike `popcnt` there is no `F3+66` 16-bit variant. System/privileged and virtualization were added (three keys `vmx`, `cet`, `fsgsbase`): no-operand `sysret`/`clac`/`stac`/`icebp`/`int1`/`vmcall`/`vmlaunch`/`vmresume`/ `vmxoff`/`vmfunc`/`endbr32`/`endbr64`/`saveprevssp`/`setssbsy` are all **multi-byte `FIXED` rows** (such as `FIXED.F30F1EFA`); `icebp` and `int1` are two names for opcode `F1` and both are accepted. Operand forms: `xsave`/`xsave64`/ `xrstor`/`xrstor64`/`xsaveopt`/`xsavec`/`xsaves`/`xrstors` are `/N` forms of `0F AE`/ `0F C7` with an unbounded `m` operand (state-area size decided by XCR0, with `xsave64` only adding REX.W); `rdfsbase`/`rdgsbase`/`wrfsbase`/`wrgsbase` are `F3 0F AE /0../3` with one row each for r32/r64; `clflushopt`/`clwb` (`66 0F AE /7`, `/6`) borrow `sse2` as gating granularity (same family as `clflush`, differing in CPUID bit rather than encodable form); `prefetchw`/`prefetchwt1` (`0F 0D /1`, `/2`) have had independent feature bits since ADR-0044; VMX's `vmread` destination is in **rm** (`/s`) and `vmwrite`'s in **reg** (`/r`) — writing them backwards still yields legal bytes but reverses read/write direction; CET's `rdssp*`/`incssp*` destinations are in rm and `wrss*`/`wruss*` are `m,r` with `/s` where the q variant differs only by REX.W. `sysretq` **is retired** (TC-398 / ADR-0249): the temporary `48 0F 07` spelling added by P28-M1 / TC-390 is replaced by the `o64` prefix — under `bits 64`, `o64 sysret` emits `48 0F 07` while bare `sysret` stays `0F 07` in every mode, and `sysretq` reports `AS121` again (restoring the TC-046 SDM-only naming convention). The `o64` prefix maps to REX.W (`0x48`) and is legal only in 64-bit long mode (`AS185` under `bits 16`/`bits 32`); the `O64OK` form flag limits it to explicitly marked FIXED forms so residual REX.W is not misread (`48 90` still disassembles to `xchg rax, rax`, not `o64 nop`). NASM 3.02 emits the same `48 0F 07` for `o64 sysret`; **NASM is only a byte-comparison baseline, not a naming standard.** SSE4a was added (AMD extension): `movntss`/`movntsd` (streaming stores) and `extrq`/`insertq` (bitfield extract/insert), all four legacy SSE encodings with **no VEX/EVEX, no 16-bit form, and no memory-source form**. `movntss` accepts only a `dword` memory destination and `movntsd` only `qword` (wrong width reports `operand size mismatch`). `extrq`/`insertq` each have two forms: register form (`extrq xmm1, xmm2`, 66/F2 `0F 79`) and dual-immediate form (`extrq xmm1, 3, 2`, `insertq xmm1, xmm2, 3, 2`, `0F 78`). The dual-immediate form has different ModRM roles: `extrq` is fixed `/0` with the only xmm in rm while `insertq` has reg=destination and rm=source — writing `extrq` as `/r` would emit wrong bytes like `66 0F 78 C9` (xmm1 in both reg and rm). The two imm8 bytes follow ModRM in written order, one byte each (new `+ib2` suffix in encoding spec), with range 0..255 and out-of-range error (NASM truncates by byte). xmm8–xmm15 use REX extension and xmm16+ errors (no EVEX fallback). `sse4a` hangs from `sse3` like `sse4.1`/`sse4.2`, as a **sibling, not parent/child**: `cpu sse4.1`/`sse4.2` cannot encode these four, requiring `cpu sse4a` or an AMD model such as `k10`/`zen4`. MMX was added (D6): `mm0`–`mm7` are an independent register class covering the original MMX set and MMX forms added by SSE/SSE2 (`psadbw`, `pshufw`, `pextrw`/`pinsrw`/ `pmovmskb`, `pavg*`, `pmin*`/`pmax*`, `pmulhuw`, `pmuludq`, `cvtpi2*`/`cvt*p2pi`, `movq2dq`/`movdq2q`), 70 mnemonics total. All are `NP 0F` encoded with **no mandatory prefix and no VEX/EVEX**. mm has only 3 encoding bits (0..7) and no REX extension, but memory bases may still use r8–r15 (`paddb mm7, [r8]` → `41 0F FC 38`). The GPR direction of `movd`/`movq` is the store form (`movd eax, mm3` → `0F 7E D8`), and a 64-bit GPR must use `movq` (`movd mm0, rax` errors; NASM accepts it as `movq`). The GPR of `pextrw`/`pmovmskb` is in ModRM.reg with mm in rm, and `pinsrw` is the reverse. Immediate shift group numbers match the xmm versions (`psll*` `/6`, `psra*` `/4`, `psrl*` `/2`). Memory operands are fixed 64 bits and explicit `dword`/`word` reports `operand size mismatch`. `mm` and mask register `k` share the "width 0 / encoding 0..7" domain, distinguished by register flags: both directions of `kmovb k1, mm0` and `kmovb mm0, k1` report errors. Gating: the original MMX set needs `mmx`, while `psadbw`/`pshufw`/`pavg*` need `sse` and `pmuludq`/`movq2dq`/ `cvt*pd2pi` need `sse2`. Note `mmx` in `cpus.dat` is an independent key (parent `-`, not on the sse ladder), so `cpu sse2` alone cannot encode `paddb mm0, mm1`; use `cpu mmx` or a model containing that bit (`core2`, `haswell`, `zen4`). x87 environment/status blocks and conditional moves were added (TC-047): the six `fldenv`/`fstenv`/`fnstenv`/ `frstor`/`fsave`/`fnsave` are `/m` forms of `X87` (`D9`/`DD` `/4` and `/6`), with an **unbounded `m`** operand rather than the `m16!` family — environment blocks are 14/28 bytes and status blocks 94/108 bytes, with size varying by operand size rather than numeric width and no source size prefix (as in NASM). `fstenv`/`fsave` carry WAIT (`9B`), and `fn`-prefixed forms are no-wait. `fcmovb`/`fcmove`/`fcmovbe`/`fcmovu` and the four `n` variants are `DA`/`DB` + `C0+st(i)`, with **condition codes in ModRM's low 3 bits** (`C0`=b, `C8`=e, `D0`=be, `D8`=u, with `DB` the inverted group) and the first operand always `st(0)`. The same batch added `fxsave`/`fxrstor`/`fxsave64`/`fxrstor64` (`0F AE /0`, `/1`, with 64-bit variants differing only by REX.W) and `ldmxcsr`/`stmxcsr` (`/2`, `/3`), gated by new key `fxsr` (CPUID.01H:EDX.FXSR is not the same as the SSE bit: `k6-2` lacks it and `athlon` has it). **One silent mis-encoding was also fixed**: the `.W.` of legacy SSE rows is REX.W, but 16/32-bit modes have no REX and `build_rex` silently dropped this bit — `fxsave64 [eax]` thus emitted the same bytes as `fxsave [eax]` with no error. Such forms are now excluded by mode at **match time**, reporting `instruction 'fxsave64' is not available in 32-bit mode` (the change is only in kind=1; VEX/EVEX W bits are legal in 32-bit mode and unaffected). AVX-512 gaps were filled (TC-048): 24 new mnemonics — broadcasts `vpbroadcastb`/ `vpbroadcastw`, compress/expand `vpcompressd`/`vpcompressq`/`vpexpandd`/ `vpexpandq`, `vp2intersectd`/`vp2intersectq`, `vpmadd52luq`/ `vpmadd52huq`, `vpmultishiftqb`, `vdbpsadbw`, and the scalar arithmetic group `vscalefss`/`vscalefsd`, `vgetexpss`/`vgetexpsd`, `vreduceps`/`vreducepd`/ `vreducess`/`vreducesd`, `vrndscaleps`/`vrndscalepd`/`vrndscaless`/ `vrndscalesd`. Three conclusions worth noting: ① the broadcast family is **VEX first then EVEX** (table order is priority) — xmm/ymm destinations already have a 5-byte VEX encoding in AVX2 and writing EVEX costs one byte more; `vpbroadcastd`/`vpbroadcastq` previously had only EVEX rows and now gained VEX rows as well. GPR sources (`…r32`/`…r64`) have only EVEX forms. ② The destination operand of `vpcompress*` is in **ModRM.rm** (source in reg), including register forms — `8B C8` is `vpcompressd zmm0, zmm1`; `vpexpand*` is the opposite, `/r`. Both use element scaling for tuples (T4/T8), not TFV. ③ In the scalar group, `vscalefss`/`vscalefsd`, `vgetexpss`/`vgetexpsd`, and `vreduce*`/`vrndscale*` are all three-operand NDS (vvvv=op1). `vgetexpss`/`vgetexpsd` were once registered as two operands (vvvv=1111), inconsistent with SDM/NASM three-operand spelling; **ADR-0192 corrected them to three-operand NDS on 2026-12-02 and the old two-operand spelling is now rejected**. The scalar forms of `vreduce*`/`vrndscale*` were likewise once registered with two operands, and **ADR-0193 corrected them to four operands (destination, source 1, source 2/memory, imm8) on 2026-12-02**, with the default dialect's old three-operand spelling rejected; NASM's "destination doubles as middle operand" shorthand is retained and expands to vvvv=destination with bytes identical to NASM. NASM rejects shorthand for `vgetmant*`/`vgetexpsh`, so data rows mark `NOOPT` to disable the expansion; `vgetexpsh`'s three-operand convention comes from ADR-0146 and this batch only adds `NOOPT`. `vreduce*`/`vrndscale*` are in the **0F3A** map (with imm8), not 0F38. `vp2intersectd/q` write two k destinations as k1 and k1+1 (the second implicit), with data rows naming only the first. **Another earlier silent mis-encoding was also fixed**: EVEX forms previously emitted even in 16/32-bit modes (`vaesenc zmm1, zmm2, zmm3` under `bits 32` emitted `62 …`, but 0x62 is BOUND's opcode in 32-bit mode and would inevitably #UD on real hardware). EVEX forms are now excluded by mode at match time, reporting `instruction 'vpcompressd' is not available in 32-bit mode`. 3DNow! was completed (TC-049): 24 arithmetic instructions + `femms` + `prefetch`. This family has a unique encoding shape in the whole library — in `0F 0F /r`, the `0F 0F` itself is not an instruction; ModRM reg/rm are the usual "`mm` destination / `mm` or `m64` source", and what decides add versus multiply is the imm8 **after** ModRM (including SIB/disp), called the opcode suffix by AMD: `pfadd mm1, mm2` = `0F 0F CA 9E`, `pfmul mm1, mm2` = `0F 0F CA B4`, `pfadd mm1, qword [rax+8]` = `0F 0F 48 08 9E`. The suffix is an **encoding detail the user does not write**, so data rows literally read `pfadd mm,mm/m64 3DNOW.9E/r` — a newly added tenth encoding kind (ADR-0043). `femms` is not in this family (`0F 0E`, no ModRM or suffix), and neither is `prefetch` (AMD's `0F 0D /0`, same group as `prefetchw`); both use existing kinds. Gating uniformly uses `amd3dnow` — `0F 0D /0` was introduced by AMD with 3DNow! in the K6-2 generation and Intel has no such encoding. `/1` (`prefetchw`) and `/2` (`prefetchwt1`) in the same group do not come with 3DNow! (Intel has the former from Broadwell and only KNL has the latter); since ADR-0044 they each have independent feature bits rather than borrowing `sse`. `pmulhrw` is the only instruction without a NASM byte comparison: NASM 3.02 no longer recognizes the mnemonic and bytes were confirmed by reading back with iced-x86 — the mnemonic set follows AMD APM and NASM is only a byte-comparison baseline. GFNI was added with three instructions (TC-051): `gf2p8mulb` (`66 0F38 CF`) and `gf2p8affineqb`/`gf2p8affineinvqb` (`66 0F3A CE`/`CF` + imm8), plus `v`-prefixed VEX 128/256 and EVEX three widths, nine rows total. Three measured constraints: ① `v` forms are all **three-operand NDS** (vvvv is the first source), matching NASM's `vgf2p8mulb xmm1, xmm2, xmm3`; VEX.W is **always 1** for the two `affine*` forms and 0 for `mulb` — here W is part of the opcode rather than REX.W, and legacy SSE forms have no such field, so all three legacy forms still work under `bits 32`. ② EVEX forms **accept `{k}{z}`** (opposite to VAES's `NM`) and have no broadcast, with memory sources compressed by **TFV** for disp8 (`[rax+64]` disp8 and `[rax+65]` disp32). ③ 128/256-bit EVEX needs `avx512vl`, appended automatically by the encoder with data rows listing only `avx512f`; low-numbered registers with no decorator still hit VEX rows first (5 bytes versus 6). `cpu gfni` lights only the GFNI bit (parent `avx`), and 512-bit forms additionally need `avx512f`. At this point the "unimplemented mnemonic" inventory established by TC-044 is zero (leaving only the deliberately unregistered `sysretq`; `vgetexpss`/`vgetexpsd` three-operand spelling was closed by ADR-0192 and `vgetexpsh` takes three operands per ADR-0146). `cpu` can check extension requirements only for implemented instructions; unimplemented extended instructions still report `unsupported instruction`.
- Floating literals serve only as initialization atoms for `float`/`double` (optionally with a unary sign); arithmetic on float values in expressions is unsupported.
- elf64 object file (P9) restrictions: cross-section label differences, differences involving externs, `sym1 + sym2`, symbol references in immediates of non-mov instructions, base/index registers plus symbol displacement, data pseudo-ops and instructions in `nobits` sections (except `resb`/`align`, which report `cannot emit data in nobits section '<name>'`) are all errors; `float`/`double` and instruction imm8 with symbol references report errors; no GOT/PLT sections are generated, symbol `st_size` is always 0 (`type` marks type only, not size), and string tables are not deduplicated; no common, and TLS is limited to ELF64 local-exec (`.tdata`/`.tbss`, `STT_TLS`, `wrt ..tpoff` → `R_X86_64_TPOFF32`; ADR-0283 D4/D5). Related design is in [`docs/design-object-files.md`](design-object-files.md).
- win64 / macho64 object files inherit all restrictions of the previous item, adding their own: COFF has no 8/16-bit relocations; Mach-O has no 8/16-bit relocations and no 32-bit absolute addressing, and reports an error when a section name (`__` prefix plus original name) exceeds 15 characters.

## 10. Differences from the Current Implementation

| Current implementation | This specification |
| --- | --- |
| `%` directive prefix | `#`, configurable |
| Line pass-through and byte identity | Full parsing + statement IR |
| `%macro` / `%endmacro` | `#macro { }` |
| `%if` / `%else` / `%endif` | `#if (cond) { } #elseif #else` |
| `%ifdef` family | `defined()` / `is_macro()` |
| `%rep` / `%endrep` | `#repeat (n)` / `#for` |
| `%assign` | `#var` + assignment |
| `%%name`, `%local` | Explicit `#local` (block scope) |
| `%rotate`, `%00`, `%?` etc. | **Not included** (ADR-0049): `#for` covers `%rotate`'s main use; `%00`/`%?` depend on `%+` and `%imacro`, which lang lacks |
| `%+`-class token pasting | **Not included** (ADR-0049): there is no general pasting operator; identifier synthesis is provided by the scoped `#ident(...)` / `#sym(...)` forms (ADR-0261, §4.8), which splice only identifier and non-negative-integer parts |
| String macro directives | **Not included** (ADR-0049): the macro layer has no `%defstr` / `%strcat` / `%substr` family; compile-time string values and the `+` / `str()` / `hex()` / `strlen()` / `substr()` builtins replace them (ADR-0261, §4.2.1) |

## 11. Open Questions

There are no open questions within the native `tatum` syntax scope of this specification. Escape sequences, character constants, `$`, `align`, and `res*` are settled in sections 2.4, 4.2.1, and 9.2. The alignment items in the section 10 table are all settled: `%rotate`, `%00`, `%?`, string macro directives, and general `%+`-class token pasting are **not included** per ADR-0049, because the capability either has an equivalent mechanism in lang (`#for`, `#local`) or lacks a prerequisite mechanism (`%+` token concatenation and `%imacro`'s case-insensitive matching). Identifier synthesis and compile-time strings are settled by ADR-0261, which superseded ADR-0244: `#ident(...)` / `#sym(...)` (§4.8) and the `LVAL_STR` value type with its operators and builtins (§4.2.1) are part of the language. Reopening requires a new proposal and a new ADR.
