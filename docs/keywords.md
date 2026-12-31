---
title: Tatum Macro Language Reference
doc_id: KEYWORDS
version: 0.43
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# Tatum Macro Language Reference (M6)

Tatum is a macro assembler for x86 assembly languages. It borrows `%` macro semantics from m4 and NASM and emits plain text for consumption by its own assembly stage. Since ADR-0260 the single `--syntax` selector binds a dialect to its macro/expansion stage: `tatum` (default) expands hygienic `#` directives and assembles in one command, `nasm` runs the `%` preprocessor then assembles in memory, and `masm`/`asm86` run the MASM text preprocessor then assemble. Any dialect's expansion is visible on its own under `-E`.

## 1. Lexical Rules

### 1.1 Directive Prefix

- `%` is the directive prefix. `%name` at the start of a line is a preprocessor directive.
- The prefix can be changed to another single punctuation character with `-p/--prefix` on the command line (see section 7); the rest of this document assumes the default `%`. Changing the prefix affects only meta-tokens at the lexical layer; macro calls remain bare identifiers.
- An in-line `%name` that is not in a directive position is **passed through verbatim** to the output (supporting GAS-style register spellings such as `%eax`).
- `%%` is an escape sequence that emits a single literal `%` and does not trigger any macro expansion.
- `%+` is the token-concatenation operator (see 3.4).
- `%N` (N a number) inside a macro body denotes a reference to the Nth argument (see 3.2).

### 1.2 Comments

Comments are divided along two **independent** dimensions:

| Dimension | Values | Meaning |
| --- | --- | --- |
| Shape | line comment / block comment | A line comment runs to end of line; a block comment is delimited by start and end markers and may span lines |
| Retention | keepable / discardable | A keepable comment appears verbatim in the output; a discardable comment is removed |

The two divisions do not imply each other: **a line comment is not necessarily keepable**, nor is a block comment necessarily discardable. All four combinations (keepable line comment, discardable line comment, keepable block comment, discardable block comment) can be configured through the comment rule table.

Built-in default rule table (four comment representations):

| Shape | Start marker | End marker | Retention |
| --- | --- | --- | --- |
| Line comment | `;` | end of line | keepable |
| Line comment | `;;` | end of line | discardable |
| Block comment | `/*` | `*/` | keepable |
| Block comment | `/**` | `**/` | discardable |

- Line comments cannot span lines. Block comments may span lines, and every `\n` inside a block comment counts toward the source line number.
- When several rules match at the same position: filter first by **retention priority** (discardable by default; `comment-priority`/`--comment-priority` can switch to keepable first), then match by **longest start marker** within the chosen retention class.
- Block comments are **not nested** by default: the first matching end marker terminates the comment. Nesting can be enabled with config key `comment-nesting` or `--comment-nesting on`. When enabled, inner block-comment start markers are pushed onto a nesting stack by longest match and closed by their corresponding end markers (up to 32 levels); an inner level may use a different block-comment rule (such as `/**` with `**/`).
- A comment start marker inside a string does not start a comment (strings take priority). Strings still cannot span lines, and an unterminated string is an error.
- Comments are completely transparent to semantics: comments in directive arguments, macro definition bodies, macro call arguments, and expressions do not participate in semantics; retention affects output only.
- When a discardable block comment is removed, its **internal newlines are preserved** so output line count matches input; if the block comment contains no newline, one space is emitted instead to avoid gluing adjacent tokens.
- Keepable comments are emitted verbatim (see section 8).
- The comment rule table is configured through the `comments` array in the config file (see 7.1); `--comment` on the command line only rewrites the first line-comment rule (see section 7).
- `%dnl` deletes everything from itself to end of line; at the start of a line, the whole line (including the newline) is stripped from output. Inside a `%define` body it likewise truncates the body.

### 1.3 Identifiers

- First character: `A-Z a-z _ . @ # $`
- Subsequent characters: the first-character set plus `0-9 ? ~`
- `$` followed immediately by hexadecimal digits is a `$hex` numeric literal (such as `$ff`); otherwise it may start an identifier.
- Note: when `?`, `~`, and `:` are used as expression operators, whitespace is required if they are adjacent to an identifier (`a?b` is one identifier, not part of a ternary expression).

### 1.4 Numeric Literals

| Form | Base | Example |
| --- | --- | --- |
| Decimal | 10 | `123` |
| `0x`/`0X` | 16 | `0x1F` |
| `0b`/`0B` | 2 | `0b101` |
| `0o`/`0O` | 8 | `0o17` |
| `$` | 16 | `$ff` |

- `_` is allowed as a digit separator: `1_000_000`.
- The lexer collects numeric characters loosely (including letters and `_`); validity and overflow are checked during expression evaluation: invalid numeric characters and values wider than 64 bits are errors.

### 1.5 Strings and Character Constants

- `'...'` and `"..."`: **no escape processing**; the raw text including quotes is preserved; `'a\nb'` is 4 bytes. All three quote forms lack doubling escapes (ADR-0069).
- `` `...` ``: backquoted string, supporting backslash escapes (`\` followed by any character does not terminate the string); see 3.7 for the set.
- In expressions only **single-quoted or backquoted character constants** are allowed: 1–8 bytes, multi-byte constants packed little-endian (`'ab'` = `0x6261`). Double-quoted strings and empty character constants are errors (ADR-0069 D3). **Exception — the native `tatum` macro layer** (ADR-0261): a double-quoted string literal is a compile-time string value there; `+` concatenates, `==`/`!=` compare byte-wise, and `str()` / `hex()` / `strlen()` / `substr()` operate on it. Mixing it with an integer reports `EX074`.

### 1.6 Line Continuation

When a physical line ends with `\` (as the last character on the line), it is joined with the next physical line into one logical line. Whitespace after `\` prevents continuation.

## 2. Expressions

Signed int64 arithmetic (computed internally as uint64, with wrapping and no undefined behavior).

### 2.1 Operators (highest to lowest precedence)

| Precedence | Operators | Notes |
| --- | --- | --- |
| 1 | `+ - ~ !` (unary) | Negation wraps bitwise |
| 2 | `* / %` | C truncation semantics |
| 3 | `+ -` | |
| 4 | `<< >>` | Arithmetic right shift |
| 5 | `< > <= >=` | Result 0/1 |
| 6 | `== !=` | Result 0/1 |
| 7 | `&` | |
| 8 | `^` | |
| 9 | `|` | |
| 10 | `&&` | Both sides evaluated, result 0/1 |
| 11 | `||` | Both sides evaluated, result 0/1 |
| 12 | `?:` | Both sides evaluated |

### 2.2 Semantic Details

- Division/modulo: division by zero is an error; `INT64_MIN / -1` (overflow) is an error.
- Shifts: a count `<0` or `>=64` is an error; `>>` is an arithmetic right shift.
- `&&`, `||`, and `?:` **evaluate both sides** (matching NASM's simple evaluation semantics), so expressions must be pure (they are in this language and have no side effects).
- `%` is both the modulo operator and the directive prefix: an isolated `%` in an expression is recognized as modulo.
- A bare identifier in an expression must be a defined macro (expanded before evaluation); identifiers still present after expansion report "undefined identifier".
- The lang frontend's introspection builtins are documented per tier with applications in [`syntax-v0.1.md`](syntax-v0.1.md) §4.2.2. Tier A (expansion-time, no assembler state): the operand predicates `is_reg`/`is_mem`/`is_imm` (ADR-0243) and `is_label`, plus `op_size` (returns bits), `reg_class`, `reg_id`, `defined`, `is_macro`, `has_isa`, `is_mnemonic`, `is_segment_register` (ADR-0255), and the string constants `__FILE__`, `__LINE__`, `__ARCH__`, `__ENDIAN__`, `__ABI__` (ADR-0250), `__FORMAT__` (ADR-0256). Tier B names (`__BITS__`, `__SECTION__`, `cpu_has`, `__CPU__`, `__SECTION_FLAGS__`, `__SECTION_TYPE__`, `__SECTION_BITS__`, `__ORG__`) evaluate in assembly expressions, and Tier C names (`sym_kind`, `sym_type`, `sym_bind`, `sym_vis`, `sym_global`, `section_of`, `__SECTION_ALIGN__`, `__SECTION_SIZE__`, `sym_offset`, `sym_common_size`, `sym_common_align`, `sym_private_extern`) only inside the zero-byte `#assert (cond, "message")` statement after the final layout. Using a Tier B/C name at expansion time reports `EX069`; Tier C or a string value outside `#assert` reports `EX070`; a failed assertion reports `EX071`.
- The native `tatum` macro layer also has compile-time string values (ADR-0261): a double-quoted string literal is a string value, `+` concatenates two strings, `==`/`!=` compare them byte-wise, and the pure builtins `str(x)`, `hex(n)`, `strlen(s)`, `substr(s, start, len)` operate on strings. Mixing an integer with a string, or using a string where an integer is required, reports `EX074`; see [`syntax-v0.1.md`](syntax-v0.1.md) §4.2.1.
- `reflect start, end` is a bare assembler directive in the default tatum dialect (not a `%` keyword; see ADR-0251 and [`syntax-v0.1.md`](syntax-v0.1.md) §9.3.1). It emits the `.tatum.symtab` / `.tatum.strtab` metadata sections for `-f bin`, `-f elf64` and `-f win64`; `%ifdirective`/`%isdirective()` do not list it (the preprocessor is shared across dialects and unchanged by ADR-0251).

## 3. Single-Line Macro Directives

### 3.1 `%define` / `%idefine`

```
%define NAME[(p1,p2,...)] body
%idefine NAME[(p1,p2,...)] body
```

- **Lazy expansion**: the body is expanded at invocation time.
- The `i` variant: macro name matching is case-insensitive (stored internally under a lowercase key).
- **Invocation form is a bare identifier** (without `%`): `db WIDTH` expands `WIDTH`.
- Macro names are case-sensitive (unless defined with an `i` variant); directive names are case-insensitive.
- The `%define` family and `%macro` family use **separate namespaces**: same-name definitions coexist without overriding each other. At the same name, position disambiguates: a leading name matching a multi-line macro is a macro call; elsewhere it is a single-line expansion.
- Parameter list: inside the body, arguments can be referenced as `%1`..`%N` (`%0` is the argument count), or directly by **formal parameter name** (see 3.2).
- Formal parameter names are case-sensitive and match only bare identifiers; duplicate declarations of the same parameter name are an error.
- `%define NAME()` (empty parameter list) defines a **zero-parameter function-like macro**: invocation must be written `NAME()` and the parentheses are consumed; a bare `NAME` does not expand. This differs from an ordinary parameterless `%define NAME` (no parentheses).
- Function-like macros (with parameters and zero-parameter function-like macros) require an **immediately adjacent `(` with no whitespace**: `AREA(2,3)` is an invocation, while `AREA (2,3)` is kept literally (no error).
- The number of actual arguments must match the definition, otherwise an error is reported.
- Actual arguments are each expanded independently first (m4-style pre-expansion), then substituted into the body.
- Braces `{...}` group arguments: internal commas are not separators and the braces themselves are stripped (`AREA({1,2}, 3)`).
- Comments in the body and anything after `%dnl` are discarded at definition time.
- Redefining a same-name macro: **silent replacement**, with the later definition taking effect (regardless of case-sensitivity form, the storage key decides). This matches NASM; multi-line macro redefinition still warns (see ADR-0040 D2).
- An empty macro body is legal (expands to nothing).

### 3.2 Parameter References

- `%1`..`%N`: all tokens of the Nth actual argument. An N beyond the formal parameter count is an error **at definition time**.
- `%0`: number of actual arguments (numeric literal).
- Formal parameter name: a bare identifier in the body that exactly matches a formal parameter name (case-sensitive) expands to the corresponding argument, equivalent to `%N`. This recognition happens at definition time, so it can be mixed with `%N` and cannot be stolen by a same-name global macro.
- Only `TK_IDENT` tokens participate in formal-name matching: identical text inside string/character constants is left alone, as are tokens in the `%name` form.

```
%define add(a, b) (a + b)
db add(1, 2)            ; → db (1 + 2)
%define mix(p, q) p * %1
db mix(3, 4)            ; → db 3 * 3
```

### 3.3 `%xdefine` / `%ixdefine`

**Expansion at definition time**: the body is fully expanded at the definition point and the result is stored; later macro redefinitions do not affect the stored content.

```
%define a 1
%define  lazy  a + 1    ; db lazy  → 2 + 1
%xdefine eager a + 1    ; db eager → 1 + 1
%define a 2
```

### 3.4 `%+` Token Concatenation

Merges the text of the tokens on the left and right (`%name` restores the `%` prefix); the concatenated text is re-lexed and expanded again. `%+` at the start or end of a line (missing left/right operand) is silently discarded.

```
%define PRE 0x
db PRE %+ ff        ; → db 0xff   (re-lexed as a hex number after concatenation)
%define cat(a,b) %1 %+ %2
db cat(12, 34)      ; → db 1234
```

### 3.5 `%assign` / `%iassign`

**Evaluation at definition time**: the body is expanded and evaluated as an int64 expression, and the value is stored; at invocation it expands to the decimal literal of that value.

```
%assign TOTAL 1 + 2 * 3   ; db TOTAL → 7
%assign ch 'ab'           ; value 25185, with a warning suggesting %define
```

**No string macros**: `%assign` stores only a value; `%assign ch 'ab'` stores 25185 (character constants are packed little-endian in 1..8 bytes) and expands to `db 25185`. At folding time one warning is emitted at the definition point (ADR-0051):

```
test.asm:1: warning: character constant 'ab' folded into 25185 in
             '%assign ch'; use %define for a string macro
```

To emit characters byte by byte, use `%define ch 'ab'` (`db ch` → `61 62`) or write `db 'ab'` directly. Under `%assign`, `db ch` reports a value-range error (ADR-0031 D2), while `dw`/`dd`/`dq ch` produce NASM-identical bytes. Forms used in arithmetic (`'ab' + 1` → 25186) express evaluation intent and are not warned about.

Character constants are limited to 8 bytes (the capacity of `dq`): `'abcdefghi'` reports `character constant too long (max 8 bytes)`; NASM only warns and takes the first 8 bytes here.

### 3.6 `%undef`

```
%undef NAME
```

Deletes a macro definition: same-name definitions are removed from the single-line and multi-line namespaces independently (each namespace first tries an exact match, then a case-insensitive match). All overloads of a multi-line macro with that name are deleted together. When neither namespace contains the macro, processing **continues silently** (matching NASM, see ADR-0040 D3) — a common idiom is "first ensure undefined, then `%ifdef`", where undefined means there is nothing to do.

`%unmacro NAME` deletes only definitions in the **multi-line** namespace (including all overloads with that name) and leaves single-line macros alone; when nothing is found it warns (`multi-line macro 'NAME' is not defined`).

### 3.7 String Constants and Stringification

String constants produced by the following string directives are uniformly written as **backquoted strings**: `\` inside content is written as `\\`, and `` ` `` is written as `` \` ``.

String constant evaluation (decoding) rules:

- Single- and double-quoted strings take their content verbatim with no escape processing.
- Backquoted strings process backslash escapes: `\\`, `\'`, `\"`, `\?`, and backslash+backquote each produce the corresponding character; `\a`(07) `\b`(08) `\e`(1B) `\f`(0C) `\n`(0A) `\r`(0D) `\t`(09) `\v`(0B); octal `\NNN` (1–3 digits, truncated to low 8 bits, `\400` = 0); `\xH`/`\xHH` (1–2 digits); `\uHHHH` (1–4 digits) and `\UHHHHHHHH` (1–8 digits) encoded as UTF-8. Unknown escapes, zero-digit numeric escapes, surrogate code points, and out-of-range code points are errors (NASM passes them silently; this is a deliberate tightening).

Token stringification: render each token from its original text; normalize original whitespace between tokens to a single space, do not keep leading/trailing whitespace, and discard comments and anything after them. `%name` renders as `%` plus the name; `%%` renders as a single `%`.

All string macros are parameterless, case-sensitive single-line macros.

### 3.8 `%defstr`

```
%defstr NAME tokens...
```

Defines a macro expanding to a string constant. At definition time `tokens...` is macro-expanded first, then stringified under the 3.7 rules; an empty token sequence yields the empty string.

```
%define VER 3
%defstr S VER          ; db S → db `3`
%defstr M hello world  ; db M → db `hello world`
```

### 3.9 `%deftok`

```
%deftok NAME string
```

`string` is expanded and decoded to text, then re-lexed into a token sequence as the macro body. The body follows `%define`'s lazy semantics and is expanded at invocation time. An empty string yields an empty body; comments and anything after `%dnl` are discarded.

```
%deftok T `mov eax, 1`   ; db T → db mov eax, 1
%deftok E ""             ; db E, 0 → db 0
```

### 3.10 `%strcat`

```
%strcat NAME string, string, ...
```

At least one argument. Each argument is expanded first and must be exactly one string constant. The decoded contents are concatenated in order and defined as a string constant macro.

### 3.11 `%strlen`

```
%strlen NAME string
```

The argument is expanded first and must be exactly one string constant; the decoded **byte count** is defined as a numeric macro (like `%assign`).

### 3.12 `%substr`

```
%substr NAME string, start, [length]
```

All arguments are expanded first; the first must be one string constant and the rest are expressions. Indices are in **bytes** and 1-based; a negative index counts from the end (`-1` is the last byte).

- A start of 0 or outside `1..byte-count` is an error.
- Length defaults to "to the end"; it must be non-negative and is truncated to the remaining length when too large.

```
%substr A "abcdef", 2      ; db A → db `bcdef`
%substr B "abcdef", -3, 2  ; db B → db `de`
```

### 3.13 `%str`

```
%str(tokens...)
```

An in-line operator: `%str` must be immediately followed by `(` (whitespace may appear inside the parentheses). Tokens inside the parentheses are macro-expanded first, then stringified under the 3.7 rules.

- Parentheses must balance, otherwise `unterminated %str argument list` is reported.
- Without an immediately adjacent `(`, `%str` is passed through as an ordinary in-line `%name`.
- `%str` may only appear in-line; at the start of a line it is an unknown directive error.

```
%define X foo
db %str(X)       ; → db `foo`
db %str(1, 2)    ; → db `1, 2`
db %str()        ; → db ``
```

### 3.14 Preprocessor Functions `%name(...)`

```
%abs(expr)            %eval(expr, ...)      %hex(expr)      %count(args...)
%find(arg, list...)   %findi(arg, list...)  %strlen(str)    %ord(str[,idx[,len]])
%limit(name[,which])  %substr(str,start[,len])               %strcat(s, ...)
%hs2b(hexstr, ...)    %b2hs(str[, sep])     %chr(int, ...)  %num(v[,digits[,base]])
%tok(str)             %sel(n, args...)      %cond(x,y[,z])  %selbits(a16[,a32[,a64]])
%null(args...)        %map(spec, args...)   %env(name[,def...])
%realpath(str)        %pathsearch(str)      %depend(str)
%is...(...)           %str(tokens...)
```

This family from manual section 5.5 is essentially **built-in single-line macros**: they expand to strings from their arguments and can be used anywhere single-line expansion happens. The full convention (defaults, laziness, `%num` digits and base, `%limit` key names, the `%is*()` subset) is documented in [`macro-system.md`](./macro-system.md) §3.10.

Three easiest pitfalls:

- **Only an immediately adjacent `(` with no whitespace is recognized**; without `(` the form is passed through literally. Function names are case-insensitive.
- `%substr()` has a default length of `-1` (to end of string), while the **directive** `%substr` has `1`; `%ord()` in turn defaults to `1`.
- `%count` **does not expand** its arguments (`%count(%count(1,2,3))` is `1`); only `%[...]` indirect references are resolved first.

```
db %eval(1+2*3)          ; → db 7
db %strlen('abcd')       ; → db 4
db %sel(2,10,20,30)      ; → db 20
db %count(%[L])          ; → db 3 (L = a,b,46)
```

Also `%!NAME` takes an environment variable value and inserts it as tokens (`%!` is not a function, but belongs to this layer):

```
db %!PATH, 0             ; missing variable warns PP085 and expands to nothing
```

### 3.15 Predefined Macros `__FILE__` / `__LINE__` / `__COUNTER__`

The preprocessor has three built-in single-line macros using traditional C names:

```
__FILE__     ; current line-source file name, expands to a backquoted string constant
__LINE__     ; current logical line being executed, expands to a decimal value
__COUNTER__  ; counter incremented on each expansion (starting at 0), expands to a decimal value
```

- All three are evaluated dynamically **at expansion time** based on the current position rather than frozen at definition: wrapped in a single-line macro, `__LINE__` still reports the invocation line, and `__COUNTER__` counts once per invocation.
- `__LINE__` inside a multi-line macro body reports the invocation line (body lines execute at the invocation site); `%assign`/`%xdefine` freeze their values at definition time (see 3.3/3.5).
- `__COUNTER__` is incremented only once during pre-expansion of a function-like macro's arguments: in `%define P(x) x + x`, both substitutions of `P(__COUNTER__)` get the same value.
- In a `%include`d file, `__FILE__` is the path actually opened.
- Macro names are case-sensitive: `__file__` is not a predefined macro and is treated as an ordinary identifier.
- They can be deleted with `%undef` or redefined (using the uniform redefinition warning); once deleted or overridden they are not restored.

```
db __LINE__          ; line 1 → db 1
%define L __LINE__
db L                 ; line 3 → db 3 (invocation line, not definition line)
```

### 3.15a Standard Macros `__?…?__` (NASM dialect, ADR-0080)

```
db __?FILE?__          ; backquoted string, same source as __FILE__
db __?LINE?__          ; line of the token (in a macro body = definition site, unlike __LINE__)
db __?BITS?__, __?PASS?__   ; current bit width / pass number (assembly final pass 2, preprocess-only 3)
db __?OUTPUT_FORMAT?__ ; bare identifier bin/elf64/..., not a string
db __?SECT?__          ; token sequence such as [section .text]
db __?NASM_VER?__      ; "3.02" (dialect compatibility level, not tatum's own version)
```

- All 27 names are implemented as **parameterless built-in macros**, case-sensitive; `%ifdef`/`%undef` behave as with other built-ins. For the full list and deliberate deviations, see `macro-system.md` §3.13.
- `__?SECT?__` is updated only by a bare `section NAME`, not by `[section NAME]`.
- There are also three assembler-side standard macros: `struc NAME, base` (the second argument is optional but the comma is required), `alignb N` (pad with zeros), and `sectalign N` (monotonically raise section alignment; `on/off` only toggles a flag).

### 3.16 Miscellaneous Directives `%ifdirective` / `%iffile` / `%note` / `%pragma` / `%line`

```
%ifdirective %define        ; is the name a directive/pseudo-op of this implementation (pseudo-ops use the bare name)
%ifndirective %use
%iffile "inc/a.inc"         ; path exists and is a regular file (does not search include paths)
%ifnfile "nope.bin"
%note message              ; preprocessor listing only; single-line macros in the message are expanded
%pragma ignore anything     ; unconditionally ignored
%pragma preproc sane_empty_expansion
%pragma limit rep 100000    ; rep / macro-levels / include; 0 = unlimited
%line 100+1 "orig.s"        ; change only reported line number and file name, not bytes
```

- `%ifdirective` / `%iffile` both have `%elif…` variants and `%is*()` function forms: `%isdirective(name)`, `%isndirective(name)`, `%isfile("p")`, `%isnfile("p")`.
- Both inspect only the **first token**; quoted strings are decoded before testing (`%ifdirective "%ifndef"` is equivalent to `%ifdirective %ifndef`).
- The `%iffile` argument **must** be a quoted string; extra arguments warn `PP089` and are ignored.
- Unknown namespaces/keys of `%pragma` are **always silent** (the manual explicitly says "not an error").
- `%line n[+m] [file]`: `n` is the line number of this line, each following line adds `m` (default 1); scope is the current file and is restored when `%include` enters a new file.

### 3.17 Context-Local Names and Stack Frames `%$` / `%stacksize` / `%arg` / `%local`

```
%push func
%define %$counter 1      ; local macro on this level (case-sensitive)
db %$counter            ; → db 1
%$loop: dec ax          ; local label → ..@1.loop
jmp %$loop              ; → jmp ..@1.loop
%push inner
db %$$counter           ; one level up (number of $ = level count)
%pop
%pop func                ; name checked, case-insensitively; a mismatch does not pop
```

```
%stacksize flat         ; also flat64 / small / large
%arg  a:dword, b:word   ; a ≡ (ebp+8), b ≡ (ebp+12)
%assign %$localsize 0
%local t:dword          ; t ≡ (ebp-4), and accumulates %$localsize to 4
mov eax, [a]            ; → mov eax, [(ebp+8)]
```

- `%$name` first looks for a local macro on this level; on a miss it is treated as the identifier `..@<context-number>.<name>`.
- Local macro names are case-**sensitive**; `%pop` name comparison is case-**insensitive**, and a mismatch only reports an error without popping.
- `%push` / `%repl` / `%pop` may all omit the name (anonymous context).
- `%local` with a colon is a TASM local variable; without one it is a macro-local label (§4.9).
- All of these affect names only and emit no code such as `enter`/`leave`/`sub esp`.

## 4. Multi-Line Macros and Loops

### 4.1 `%macro` / `%endmacro`

```
%macro name param-count[.nolist]
%macro name min-max[.nolist] [default, ...]
%imacro name ...
%rmacro name ...
%irmacro name ...
    body...
%endmacro
```

- The name must be an identifier; `%macro`/`%rmacro` definitions are case-sensitive and `%imacro`/`%irmacro` definitions are case-insensitive (stored under lowercase keys). All four forms end with `%endmacro`, and lexical block pairing does not distinguish the specific form.
- Parameter declarations:
  - `param-count`: an exact count (non-negative decimal integer); invocations must pass exactly that many arguments.
  - `min-max` (such as `1-3`): an inclusive range of allowed argument counts, also allowing `min == max`.
  - `.nolist`: an optional listing modifier (NASM 3.x), placed after the parameter count or `min-max` and before the default list, as in `%imacro ALIGNZ 1.nolist` and `%macro m 1-2.nolist 5`. Tatum does not produce listings, so it **accepts and ignores** this modifier; matching is case-insensitive. Incorrect placement (such as `1.nolist.nolist`) or misspellings (`1.nolsti`) still report `unexpected token after parameter count` (ADR-0040 D1).
  - Default list: available only with the range form, with `default` entries separated by top-level commas. Missing arguments use defaults in order (by argument position; the kth missing argument takes item `k - min` of the list); missing arguments beyond the list are empty. The number of defaults may not exceed `max - min`.
  - `%N`, `%0`, `%%`, `%00`, `%?`, and `%??` in defaults are resolved against arguments already in place at substitution time. Defaults may therefore refer to earlier arguments or earlier defaults; referencing a not-yet-placed parameter position reports `parameter %N out of range`.
- At definition time, all logical lines between the `%macro`/`%imacro`/`%rmacro`/`%irmacro` line and the matching `%endmacro` are captured as a **lexical block** (same-name nesting is paired by level; all four forms count toward the level). The directive lines at both ends are not part of the body and produce no output.
- The macro definition itself produces no output. Same-name multi-line macros overload by **argument range**:
  - Identical ranges count as redefinition: warn and replace the old definition (legacy behavior).
  - Non-overlapping ranges (such as `1` and `2-3`): both definitions coexist and invocation selects the unique match by actual argument count.
  - Overlapping but non-identical ranges (an existing `1` followed by a new `1-2`): definition reports `overlaps existing definition` and the new definition is discarded; overlap is rejected at definition time so invocation is never ambiguous.
  - Overloads of the same name (ignoring case) must use the same case sensitivity: mixing `%macro` and `%imacro` for one name reports `must agree on case sensitivity`.
  - A same name as a single-line macro does not constitute a redefinition (separate namespace).
- If no overload accepts the actual argument count at invocation: with one definition, use the precise `expects ... argument(s)` diagnostic; with multiple overloads, report `no overload of macro ... accepts ... argument(s)`.
- The body executes line by line at invocation time, so it may contain other directives (`%if`, `%define`, `%include`, `%rotate`, `%rep`, etc.), macro calls, and nested `%macro` definitions.

Invocation form (without parentheses):

```
name arg1, arg2, ...
```

- An invocation must be at the start of a line: the first token is the macro name; it may follow a **label chain** at the start of a line (several consecutive `label:`/`label::` followed by the name). Each label is emitted on its own line at the invocation site, then the body expands; if a label chain is not followed by a multi-line macro, the whole line is processed verbatim as an ordinary line.
- Actual arguments are separated by top-level commas; commas inside `()` and `[]` are not split; braces `{...}` group arguments (internal commas are not split and the braces are stripped), as with single-line macro calls.
- The argument count must fall in the declared range, otherwise an error is reported; arguments may be empty (the second argument of `m 1,` is empty).
- Arguments are substituted into the body as **text** and only expanded further when the body line executes (unlike "argument pre-expansion" for single-line macros).
- A comment at the end of the invocation line is not part of the arguments.

### 4.2 Parameter References

- `%0`: the number of arguments **actually passed** at invocation (including empty arguments).
- `%1`..`%N`: all tokens of the Nth argument; N does not exceed the declared maximum parameter count. Unpassed positions use defaults, or are empty when no default exists.
- An N beyond the maximum parameter count reports an error when expansion reaches that line.
- Parameter references are substituted on **every line** of the body as it executes, so `%rotate` affects subsequent lines.

### 4.3 `%%` Local Labels

- `%%name` immediately adjacent to an identifier inside a macro body expands to a unique local label `..@<number>.<name>`; the number increases per macro invocation starting from 1.
- All `%%name` occurrences in one invocation refer to the same label; different invocations do not collide.
- All iterations of a `%rep` share the same number, so avoid defining duplicate `%%` labels inside the loop body.
- `%%` not followed by an identifier still emits a single `%` under the 1.1 escape rule.

### 4.4 `%rotate`

```
%rotate <expr>
```

- Usable only inside a multi-line macro body; otherwise an error is reported.
- The argument list is first **padded** to the declared maximum parameter count (using defaults or empty values), then rotated left by expr positions; a negative expr is a right rotation, modulo the padded list length.
- Affects `%1`..`%N` on subsequent lines in the same macro context; `%0` is unchanged.
- A `%rep` loop body creates no new macro context, so it can iterate over arguments together with `%rotate`.

### 4.5 `%rep` / `%endrep` / `%exitrep`

```
%rep <expr>
    body...
%endrep
```

- expr is macro-expanded first, then evaluated as int64 under section 2 rules; it must be non-negative, otherwise an error is reported.
- The per-invocation limit is 1000000; exceeding it is an error, preventing long hangs from mistyped input.
- The body is captured as a lexical block (same-name nesting is paired by level) and executed expr times.
- Each body line retains its **original line number**: diagnostics and `--line-markers` inside the loop point to the actual body line, not the `%rep` directive line.
- `%exitrep` immediately ends the current and all remaining iterations of the innermost `%rep`; used outside `%rep` it is an error. If an `%if` is still open inside the loop at exit, the conditional frames are silently discarded with no unterminated error.
- An unclosed `%rep` reports `unterminated %rep block (missing %endrep)` at the end of its line source (file or macro body).
- `%rep` may appear inside a macro body, in which case the loop body remains in that macro's parameter context.

### 4.6 `%rmacro` / `%irmacro`

```
%rmacro name param-count
%irmacro name ...
    body...
%endmacro
```

- Define a **recursive macro**; syntax is identical to `%macro`/`%imacro`.
- `%rmacro`/`%irmacro` allow the body to call itself directly or indirectly; an ordinary `%macro`/`%imacro` that calls itself again during expansion (including indirectly through another macro) reports `recursive invocation of macro '...' (declare with %rmacro)`.
- Recursive calls are still bounded by the shared expansion depth limit (256 levels); exceeding it reports `macro expansion depth exceeds 256`.

```
%rmacro nest 1
    db %1
    %if %1 < 3
        nest (%1 + 1)
    %endif
%endmacro
nest 1          ; → db 1 / db (1 + 1) / db ((1 + 1) + 1)
```

### 4.7 `%exitmacro`

```
%exitmacro
```

- Immediately ends expansion of the **current** multi-line macro: all remaining body lines are skipped, including unfinished `%rep` iterations inside it. Execution continues in the caller's context.
- Affects only the innermost macro invocation; `%exitmacro` in an inner macro does not terminate an outer one.
- Usable only inside a multi-line macro body; otherwise `%exitmacro outside of a macro` is reported.
- If `%exitmacro` is inside an unclosed `%if` branch, the remaining lines are not executed and open conditional blocks in that macro are silently discarded without an unterminated error.
- Anything else on the same line after `%exitmacro` is not processed.

### 4.8 `%?` / `%??` / `%00`

The following tokens have special meaning inside multi-line macro bodies (including defaults):

| Token | Meaning |
| --- | --- |
| `%?` | Name spelling at macro **invocation** |
| `%??` | Name spelling at macro **declaration** |
| `%00` | Prefix `..@<number>.` for this macro's `%%` local labels |

- `%?` and `%??` are always identical for case-sensitive macros; for insensitive macros defined by `%imacro`/`%irmacro`, the invocation spelling may differ:

```
%imacro Show 0
    db %?, %??
%endmacro
Show            ; → db Show, Show
show            ; → db show, Show
```

- `%00` expands to the prefix including the trailing dot, so `%00 %+ name` is equivalent to `%%name` (the number is the same within one invocation):

```
%macro pair 0
%%here:
    db %00 %+ lo
%endmacro
; first invocation → ..@1.here: / db ..@1.lo
```

- `%00` must be written as a standalone token; `%00name` is lexed as one token `%00name` and does not expand — use `%00 %+ name`.
- These tokens expand only inside multi-line macro bodies; at file top level `%?`/`%??`/`%00` are emitted verbatim as ordinary in-line `%name` (byte-for-byte pass-through when the logical line is unchanged).

### 4.9 `%local`

```
%local name1, name2, ...
```

- Declares local identifiers unique to this invocation inside a multi-line macro body. After declaration, each occurrence of the name as a standalone identifier in the body expands to `..@<number>.<name>`, sharing the namespace with `%%name`, so nested or recursive calls cannot collide.
- Valid only inside a multi-line macro body; outside a macro it reports `%local outside of a macro`.
- Names must be identifiers, separated by commas; a missing name, a non-identifier, or a duplicate declaration in one invocation are all errors.
- Declarations affect only body lines executed **after** them (including lines in later `%rep` iterations); default expressions and the declaration line itself do not participate in substitution.
- The `%local` directive line produces no output.

## 5. File Inclusion

### 5.1 `%include`

```
%include "filename"
```

- The argument may be a quoted string constant or a macro expanding to a **single string constant** (the macro name alone occupies the argument position; anything after it is ignored).
- String constants are decoded under the 3.7 rules: single/double-quoted content is verbatim, backquoted strings process escape sequences.
- Search order: **absolute paths** are used directly; relative paths search **the current file's directory** first, then directories given with `-I` (in order). On Windows, absolute paths include drive-letter forms (`C:/...`, `C:\...`) and paths starting with `\`/`/`.
- Nesting is limited to 64 levels; exceeding it is an error.
- The included file's content is emitted at the `%include` directive position (the directive line itself produces no output).

### 5.2 `%pathsearch`

```
%pathsearch macroname "filename"
```

- Searches for the file under the 5.1 order but does **not** include it.
- On success, defines a single-line macro `macroname` (parameterless, case-sensitive) whose expansion is a string constant holding the full path (backquote-encoded). On failure it reports `pathsearch file '...' not found`.
- If a same-name single-line macro already exists, the ordinary redefinition warning is emitted and it is replaced.
- Typical usage:

```
%pathsearch LIB "libdir.inc"
%include LIB            ; include after expanding to the full path
```

### 5.3 `%depend`

```
%depend "filename"
```

- Searches for the file under the 5.1 order and records it as a dependency but does **not** include its content.
- Argument rules match `%include`: a string constant or a macro expanding to a single string constant.
- The file must exist; otherwise `depend file '...' not found` is reported.
- Dependencies are recorded in first-appearance order with deduplication; a file referenced by both `%depend` and `%include` is recorded only once.
- The dependency list is emitted only with `-M`; in ordinary runs the directive line produces no output and does not affect processing.

## 6. Conditional Directives

Conditional directives control which lines participate in output. Directive names are case-insensitive and may be nested arbitrarily.

| Directive | Condition |
| --- | --- |
| `%if <expr>` | Expression is non-zero |
| `%ifdef <name>` | Macro is defined |
| `%ifndef <name>` | Macro is not defined |
| `%ifidn <a>, <b>` | Expanded token sequences on both sides are identical |
| `%ifnidn <a>, <b>` | Expanded token sequences on both sides differ |
| `%ifidni <a>, <b>` | Same as `%ifidn`, ignoring case |
| `%ifnidni <a>, <b>` | Same as `%ifnidn`, ignoring case |
| `%ifnum <arg>` | Expands to a single numeric literal |
| `%ifnnum <arg>` | Does not expand to a single numeric literal |
| `%ifstr <arg>` | Expands to a single string literal |
| `%ifnstr <arg>` | Does not expand to a single string literal |
| `%iftoken <arg>` | Expands to exactly one token |
| `%ifntoken <arg>` | Does not expand to exactly one token |
| `%ifempty <arg>` | Expands to nothing |
| `%ifnempty <arg>` | Expands to something |
| `%ifctx <name>` | Top context name matches |
| `%ifnctx <name>` | Top context name differs or there is no context |
| `%ifenv <name>` | Environment variable exists and its value is non-empty |
| `%ifnenv <name>` | Environment variable missing or its value is empty |
| `%ifmacro <name>` | Multi-line macro is defined |
| `%ifnmacro <name>` | Multi-line macro is not defined |

- `%elif` corresponds one-to-one with its `%if` form (`%elif`, `%elifdef`, `%elifndef`, `%elifidn`, `%elifnidn`, `%elifidni`, `%elifnidni`, `%elifnum`, `%elifnnum`, `%elifstr`, `%elifnstr`, `%eliftoken`, `%elifntoken`, `%elifempty`, `%elifnempty`, `%elifctx`, `%elifnctx`, `%elifenv`, `%elifnenv`, `%elifmacro`, `%elifnmacro`), chaining branches; `%else` and `%endif` close the block.
- Branches are evaluated in written order; the first true branch is active and the rest are skipped. `%elif`/`%else` are evaluated only when no earlier branch matched and the outer context is active.
- An `%if` expression is macro-expanded across the whole line first, then evaluated as int64 under section 2 rules; identifiers remaining after expansion are errors.
- Arguments of `%ifdef`/`%ifndef` are macro names and are not expanded; insensitive macros such as `%idefine` are matched insensitively. Arguments of `%ifctx`/`%ifnctx` are context names, not expanded, and case-sensitive. Arguments of `%ifenv`/`%ifnenv` are environment variable names, not expanded; existence and case rules come from platform `getenv` (Windows case-insensitive, POSIX case-sensitive). Arguments of `%ifmacro`/`%ifnmacro` are macro names, not expanded, and query only the multi-line namespace (including insensitive `%imacro` definitions). All other conditional arguments are macro-expanded first.
- The two arguments of `%ifidn`/`%ifnidn`/`%ifidni`/`%ifnidni` are separated by a top-level comma (commas inside parentheses, brackets, and braces are not split); expanded token kinds and text are compared, whitespace is ignored; invalid arguments or expansion failures are uniformly treated as false.
- Content in a false branch is **not parsed, expanded, or checked for errors**; only conditional directives are recognized to track nesting. Syntax errors, unknown directives, undefined macros, `%error`, `%warning`, and `%fatal` in a false branch therefore do not fire. Conditional directives themselves are an exception: inside a multi-line macro body, conditional lines such as `%elif` first undergo `%N`/`%%` argument substitution and macro expansion, otherwise their conditions could not be evaluated against this invocation's arguments.
- Conditional blocks may not cross file, macro call, or `%rep` boundaries: a line source ending with an open `%if` reports `unterminated conditional block (missing %endif)` located at the line that opened the block.
- `%endif`/`%else`/`%elif` without a matching `%if` is an error; `%elif` or `%else` after `%else` is also an error.
- For `%ifdef`/`%ifndef`/`%ifctx`/`%ifnctx`/`%ifenv`/`%ifnenv`/`%ifmacro`/`%ifnmacro` with invalid arguments, only that argument error is reported and no conditional frame is pushed, avoiding a cascade of unterminated errors at end of line source.
- Lines carrying a conditional directive produce no output; skipped lines produce no output (including blank lines).

### 6.1 User Diagnostics

- `%error <msg>`: counts as an error (exit code 1); `%warning <msg>`: emits a warning only and does not affect the exit code.
- `%fatal <msg>`: counts as an error and **terminates all processing immediately**: source after the current line, nested files, and macro bodies are no longer executed, and open conditional blocks are no longer reported. Exit code 1.
- Macros in the message are expanded first, then rendered with single-space normalization (regardless of `whitespace` mode); an empty message uses `user error` / `user warning` / `user fatal` respectively.

### 6.2 Context Stack

```
%push [name]
%pop
%repl name
```

- `%push`: push a new context; with no name, the empty name is used.
- `%pop`: pop the top context; on an empty stack it reports "without matching %push".
- `%repl`: replace the name of the top context; an empty stack or missing name is an error.
- Context names are case-sensitive; directive names are case-insensitive.
- The context stack is shared across files, `%include`, and macro calls; contexts left unpopped at end of file are not an error.

## 7. Command Line

```
tatum [options] <input>

  -o, --output <file>      Output file (derived from input name by default, see below; "-" means stdout)
  -I, --include <dir>      %include search directory (repeatable)
  -D, --define <name[=v]>  Predefine a macro/constant (default value 1: %define under nasm/masm/asm86; top-level #const under tatum)
  -p, --prefix <char>      Directive prefix character (default '%'; must be a single punctuation character)
      --config <file>      Read the specified JSONC config file
      --no-config          Do not read the default ./tatum.jsonc
      --comment <char>     Start marker of the first line-comment rule (default ';')
      --comment-priority <keep|discard>
                           Prefer keepable or discardable comments on marker conflicts
                           (default discard)
      --comment-nesting <on|off>
                           Whether block comments support nesting (default off)
      --whitespace <normalize|preserve>
                           Normalize whitespace between tokens to one space, or keep original amounts
                           (default preserve)
      --empty-ws <keep|drop>
                           When deleting an empty macro with whitespace on both sides, keep or drop
                           one following space/TAB; leading whitespace is always kept
                           (default keep)
      --max-depth <n>      Macro expansion recursion limit (default 256)
      --max-include <n>    %include nesting limit (default 64)
      --max-rep <n>        %rep per-invocation iteration limit (default 1000000)
      --max-input-bytes <n>
                           max raw bytes per input file (0 = unlimited, default 0)
      --max-line-bytes <n> max bytes per line excluding EOL (0 = unlimited, default 0)
      --max-errors <n>     maximum errors per run (default 20, 0 = unlimited)
      --branch-relax <auto|none>
                           direct-branch displacement strategy (default auto)
      --number-overflow <error|warn>
                           narrowing-point overflow policy (default error:
                           reject; warn: warn and truncate to field width)
      --syntax <tatum|nasm|asm86|masm>
                           Assembly dialect and macro/expansion stage selector (default
                           tatum; nasm is NASM-compatible, asm86 is the frozen
                           ASM86/PCBIOS subset, masm is a basic MASM compatibility
                           dialect; see design-frontends.md §2.3 and §2.4)
      --show-config <default|actual>
                           Print built-in defaults or effective config as JSON
      --color <auto|always|never>
                           Color mode for diagnostics and --disasm (default auto: decide by
                           isatty/TERM/Windows VT on the stream; pipes are always plain text)
      --theme <file>       Read a color theme from <file> (default ./tatum-theme.jsonc when present,
                           independent of tatum.jsonc)
      --no-theme            Do not read the default theme file; use built-in colors
      --show-colors         Print effective colors (JSONC, usable as a template) and exit
      --line-markers        Emit %line source-position markers before output lines
  -M, --dependencies        Emit Make dependency rules instead of artifacts
  -E, --preprocess          Stop after the dialect's macro/expansion stage and write
                           expanded text
      --no-preprocess       Assemble already-expanded input directly (nasm/masm/asm86 only)
      --emit-asm            Assembling modes: dump statement IR as normalized assembly text
                           instead of assembling
      --dump-tokens         Assembling modes: dump the token stream after lexing (debug)
      --emit-doc <html|markdown|json>
                           --syntax=tatum: write an API reference from doc comments
  -l, --list <file>         Write the listing to <file>, '-' means stdout
  -h, --help                Help
  -V, --version             Version
  --                        End option parsing
```

- The default is `--syntax=tatum` in assembling mode (ADR-0260): `tatum a.ttm` expands native `#` directives and produces an artifact. `--frontend`, `-a`, and `--assemble` are removed; passing any of them is an unrecognized-option error (`CL011`, exit code 2). To get expanded text, pass `-E` with the dialect whose expansion you want (`tatum` emits hygienic `#` expansion; `nasm`/`masm`/`asm86` emit text-preprocessor output).
- Without `-o`, the artifact name is derived from the input name and written to the **current directory**: strip the last extension of the input name and append the format suffix — `-f bin` → `.bin`, `elf32`/`elf64`/`macho32`/`macho64` → `.o`, `win32`/`win64`/`omf` → `.obj`. `tatum sub/a.asm` writes `a.bin` in the cwd, not `sub/`. If the derived name equals the input name, "input and output are the same file" is rejected. Standard input (`-`) has no name to derive from and requires an explicit `-o` (`CL021`); `-o -` is an explicit stdout and bypasses derivation. `-E`, `--emit-asm`, `--dump-tokens`, `--disasm`, and `--show-config` do not derive names (they are meant to write to stdout or not write a file).
- `-M` works for all four dialects: dependency rules go to stdout or `-o`. It is mutually exclusive with `-E`, `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc`, `-l`, `-g`, and a non-`bin` `-f` (`CL006`).
- `--color` affects only **human-readable output**: diagnostics (stderr) and `--disasm` lines (stdout). Data outputs — `-o` artifacts, `-l` listings, `-E` expanded text, `--emit-asm`, `--dump-tokens`, `-M` dependencies, and `--show-config` JSON — are always plain text and never contain SGR sequences. When color is off (pipe, redirection, `NO_COLOR`, `TERM=dumb`, console without VT), output is byte-identical to the pre-color behavior. The role table, theme file format, and precedence are documented in `adr/0103-terminal-color-theme.md` and `reference/tatum-dbg.md` §8.
- `--syntax` is the **single selector** for the assembly dialect and its macro/expansion stage (ADR-0260): `nasm` runs the `%` text preprocessor, `masm` and `asm86` run the MASM text preprocessor, and `tatum` runs hygienic `#` expansion; each preprocesses then assembles in one command. `--syntax=nasm -E` yields `%`-expanded text, and `--syntax=nasm --no-preprocess` assembles pre-expanded text directly. The default `tatum` preserves existing semantics; lexical differences and unsupported items of the nasm dialect are documented in `design-frontends.md` §2.3 and ADR-0074.
- Argument parsing follows GNU conventions:
  - Short options may be clustered: `-hV`; an option with an argument may be attached: `-Ifoo`, `-DFOO=1`, or separated: `-I foo`.
  - Long option arguments may be given as `--name=value` or `--name value`.
  - Long options support unambiguous prefix abbreviations (such as `--def=FOO=1`); an ambiguous prefix is an error listing all matches.
  - Options and positional arguments may be interleaved (GNU permutation semantics); after `--` everything is positional.
  - A lone `-` is a positional argument meaning "read source from standard input".
- Passing `=` arguments to a flag-like long option (such as `--help=1`) is a usage error.
- `-o` may be given only once; repeating it is a usage error (exit code 2).
- The `-p/--prefix` argument must be a single printable ASCII punctuation character; multiple characters, letters/digits, whitespace, the comment marker `;`, quotes/backquotes, and identifier characters (`_ . @ $ # ? ~`) are rejected as usage errors (exit code 2). Multiple `-p` options use the last one.
- A custom prefix changes only recognition of directives/meta-tokens in source and output rendering; command-line semantics such as `-D` predefined macros and `%include` search are unchanged, and `--line-markers` still emits `%line`.
- `--comment` follows the same character rules as `--prefix`: a single printable ASCII punctuation character; letters/digits, identifier characters (`_ . @ $ ? ~`), quotes/backquotes, and backslash are rejected; `#` is allowed as a comment marker. `--comment` rewrites only the **start marker of the first line-comment rule** (retention unchanged); if the config has no line-comment rule, a keepable line-comment rule is appended. The first character of every rule's start marker must not equal the directive prefix, otherwise a usage error is reported (exit code 2). Multiple `--comment` options use the last one.
- `--comment-priority` accepts only `keep` or `discard`: `keep` prefers keepable comment rules on conflicts, `discard` prefers discardable ones (default). Invalid values are usage errors (exit code 2). Multiple `--comment-priority` options use the last one.
- `--whitespace` accepts only `normalize` or `preserve`: `preserve` (default) means in-place replacement that keeps the original whitespace bytes (spaces and tabs) between all other tokens when macro text is deleted/replaced; `normalize` means modified lines are re-rendered from tokens with whitespace between adjacent tokens normalized to one space. Invalid values are usage errors (exit code 2). Multiple `--whitespace` options use the last one.
- `--comment-nesting` accepts only `on` or `off`: `on` enables nested block comments; `off` stops at the first end marker (default). Invalid values are usage errors (exit code 2). Multiple `--comment-nesting` options use the last one.
- `--max-depth`/`--max-include`/`--max-rep` accept only positive decimal integers (1–1000000000): macro expansion recursion limit (default 256), `%include` nesting limit (default 64), and `%rep` per-invocation iteration limit (default 1000000), respectively. Invalid values are usage errors (exit code 2). Multiple options of the same name use the last one. The limit is checked as "actual value ≥ limit": with `--max-rep=5`, 5 iterations are allowed and 6 report an error.
- `--max-input-bytes`/`--max-line-bytes` accept non-negative decimal integers (`0` = unlimited, default `0`, `ADR-0301`): per-file raw byte ceiling (`IO008`) and per-line byte ceiling excluding trailing `\r`/`\n` (`IO009`), respectively. Invalid values report `CL003` (exit code 2). Boundary semantics allow `size == limit` and reject `size > limit` (exit code 1). CLI `0` explicitly overrides a non-zero config file value.
- `--max-errors` accepts a decimal number (0–1000000000), default 20, with `0` meaning unlimited: the maximum number of `error` diagnostics emitted in one run; once reached, `too many errors (limit N), stopping` is appended and further collection stops (warnings and notes are unlimited). It applies to native tatum and all assembling modes; the pure text-preprocessor `-E` path reports line by line without checking this limit (ADR-0039 §5 lists "`%` frontend limit integration" as a review trigger). There is no config key; it can only be passed on the command line. Invalid values are usage errors (exit code 2).
- `--show-config default` prints the version's built-in default configuration; `--show-config actual` prints the effective configuration after merging "command line > config file > built-in defaults". Both are JSON on stdout and exit immediately without an input file; the format is identical to the config file syntax and can be fed back as a config. Invalid values are usage errors (exit code 2).
- `--branch-relax` accepts only `auto` or `none` (default `auto`) and applies to assembly (native tatum and the assembly stage of the text-preprocessed dialects): `auto` relaxes direct `jmp`/`jcc` displacements to the shortest feasible form (rel8, upgrading to rel32 if needed); `none` performs no relaxation and always uses rel32. Invalid values are usage errors (exit code 2).
- `--number-overflow` accepts only `error` or `warn` (default `error`) and applies to assembly (ADR-0068). Under `error`, an out-of-range value at a **narrowing point** reports `AS023` and is rejected; under `warn`, family A (fixed field width where truncation is the semantics: data items, immediate fields, 8-bit immediates, 8-bit port numbers) instead reports `AS241`, keeps the low bits of the field width, still emits the artifact, and exits 0, with bytes identical to `trunc(...)`/`&` masking. Family B (value range participates in form selection: feasible range of sign-extended imm8, `AS200`, `AS201`, `AS205`, `EX011`) is unaffected and always an error. Invalid values are usage errors (exit code 2).
- Execution modes and stage flags (ADR-0260 D4):
  - Default (no stage flag): assemble to an artifact. Native tatum (`--syntax=tatum`) expands `#` directives then assembles; `nasm`/`masm`/`asm86` run their text preprocessor then assemble in memory. `-D NAME[=VAL]` binds a top-level `#const` under native tatum (`-D NAME` alone binds 1; invalid names/values report `CL002`).
  - `-E`, `--preprocess`: stop after the dialect's macro/expansion stage and write expanded text (stdout unless `-o`). Valid for all four dialects; for native tatum it emits the hygienic expansion result as pure-assembly text with no `#` directives left. Mutually exclusive (`CL006`) with `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc`, `-g`, a non-`bin` `-f`, and `-M`.
  - `--no-preprocess`: skip the text-preprocessing stage and assemble already-expanded input under `nasm`/`masm`/`asm86`. Rejected with `CL007` under `--syntax=tatum`; `CL006` together with `-E` or `-M`.
  - `-M`, `--dependencies`: emit deduplicated Make dependency rules instead of assembling, for all four dialects (`tatum`: `#include`/`#import`; `nasm`: `%include`; `masm`/`asm86`: `INCLUDE`). Mutually exclusive (`CL006`) with `-E`, `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc`, `-l`, `-g`, and a non-`bin` `-f`. Standard input requires `-o` (`CL008`).
  - `--emit-doc <html|markdown|json>`: valid only under `--syntax=tatum` (`CL007` otherwise); mutually exclusive (`CL006`) with `--emit-asm`/`--dump-tokens`/`-E`/`--no-preprocess`/`-l`/`-M`/a non-`bin` `-f`.

  Native tatum and the text-preprocessed dialects assemble programs as flat binaries by default (data pseudo-ops `db`/`dw`/`dd`/`dq`/`float`/`double` (`db` accepts double-quoted strings, single quotes and backquotes are character constants), `resb`/`resw`/`resd`/`resq` reserving space, `align` alignment, `times` repeating a statement, `$` current position, `$$` current section start, `org`/`section`/`cpu`/`bits` pseudo-ops (`bits 16` emits 16-bit code), labels and symbol resolution, a common x86-64 integer subset, common SSE/SSE2 scalar packed floating point, packed integers, SSE3/SSSE3/SSE4 extensions, AVX/AVX2 VEX floating-point, conversion, comparison, shuffle, permute, masked move and packed integer subsets, string instructions with rep/repe/repne prefixes, lock and atomic instructions, system information instructions, bit count/CRC/byte order, random numbers, port I/O, system registers and descriptor instructions, and x87 floating-point encoding; see `docs/syntax-v0.1.md` section 9). With `--emit-asm`, they instead emit normalized statement IR text (one statement per line, single spaces between tokens) without generating a binary.
- `-l, --list <file>` writes the listing to `<file>`, with **two content classes**: assembling modes produce an **assembly listing** — per-statement line number, address within section, machine-code bytes, and normalized source, plus sections for symbols, cross-references, and statistics, formatted as in `docs/design-frontends.md` §2.1; in the text-preprocesed pipeline (`nasm`/`masm`/`asm86` assembling mode) line numbers point back to the **source file** and carry macro expansion chains (line markers are always enabled internally in the pipeline), while under native tatum they are line numbers of the input text itself. `-E` on `nasm`/`masm`/`asm86` produces a **preprocessor listing** — line numbers, expanded statements, macro expansion chains, and file-switch markers, **without addresses or bytes**, formatted as in §2.2; under `--syntax=tatum`, `-l` with `-E` is mutually exclusive (`CL006`). Preprocessing has no section layout or encoding, so it does not pretend to provide them (ADR-0070). It is mutually exclusive with `--emit-asm`, `--dump-tokens`, and `-M/--dependencies`, and may not point at the same file as `-o`; `-l -` requires exclusive use of stdout, so no artifact may also write stdout (no conflict with default derivation to a file, but a conflict with `-E` or `-o -`).
- Diagnostics go to stderr in the format `file:line:column: error|warning|note: message` (`:column` is omitted when unknown); command-line errors print `tatum: <message>` with a usage summary.
- Errors/warnings occurring in macro expansion/execution bodies and `%rep` iterations carry a backtrace chain: immediately after the diagnostic, notes are emitted frame by frame from inner to outer; notes do not count toward error/warning totals:
  - Multi-line macro: `file:line: note: in macro 'name' invoked from here`
  - Single-line expansion: `file:line: note: in macro 'name' expanded from here`
  - `%rep` body: `file:line: note: in %rep body (iteration N) from here`

  The position is the invocation/execution point of each frame; macro body lines carry the invocation line number.
- Exit codes: 0 success; 1 processing error; 2 command-line usage error or config file error.
- Memory allocation failure is fatal: emit one `tatum: error: out of memory` and terminate immediately with exit code 2.
- Output is first written to a temporary file `<output>.tmp` in the same directory and replaces the target only on success; any error leaves an existing output file intact.
- Input and output being the same file is rejected directly (exit code 1); the source is never truncated.
- `-M`: emits exactly one Make dependency rule `target: deps...` and no expanded text.
  - Dependency sources: main input file, files successfully opened by `%include`, and files referenced by `%depend`; deduplicated in first-appearance order.
  - Dependency target: with `-o`, its value; otherwise the input basename with its extension replaced by `.o` (such as `src/foo.asm` → `foo.o`). Standard input (`-`) without `-o` is a usage error (exit code 2).
  - Dependency writing: with `-o`, also write `<output>.tmp` first and replace atomically; otherwise write stdout.
  - When an error occurs during processing, no dependency rule is emitted and exit code is 1.
  - Backslashes in paths are normalized to `/`; spaces, `#`, non-drive colons, and `$` are escaped under Make rules (`$` → `$$`).

### 7.1 Configuration File

- `--config <file>` reads a specified config file; without it, `tatum.jsonc` in the current directory is attempted, and a missing file silently falls back to built-in defaults; `--no-config` explicitly skips the default file. `--config` and `--no-config` are mutually exclusive.
- A file named by `--config` that does not exist is a usage error (exit code 2); an existing default file that cannot be parsed is likewise an error and does not fall back to built-ins.
- The format is a flat JSONC object: `//` and `/* */` comments, trailing commas, and an optional UTF-8 BOM are supported; `\u` escapes are not. Keys and string values must use double quotes, and booleans only `true`/`false`.
- Supported keys:
  - `"comments"`: comment rule table, an array of rule objects (see below);
  - `"comment"`: legacy key, source-file line-comment marker, a single character; equivalent to configuring one line-comment rule and mutually exclusive with `comments`;
  - `"directive-prefix"`: directive prefix, a single character, default `"%"`;
  - `"line-markers"`: boolean, default `false`, equivalent to command-line `--line-markers`;
  - `"comment-priority"`: string `"keep"` or `"discard"`, default `"discard"`; chooses which retention class wins on marker conflicts, equivalent to `--comment-priority`;
  - `"whitespace"`: string `"normalize"` or `"preserve"`, default `"preserve"`; whether modified lines use single spaces or original whitespace bytes between tokens, equivalent to `--whitespace`;
  - `"empty-ws"`: string `"keep"` or `"drop"`, default `"keep"`; when an empty macro is deleted with space/TAB on both sides, whether to keep or drop the following whitespace, equivalent to `--empty-ws`;
  - `"comment-nesting"`: boolean, default `false`; whether block comments support nesting, equivalent to `--comment-nesting on`;
  - `"max-depth"`: positive integer, default `256`; macro expansion recursion limit, equivalent to `--max-depth`;
  - `"max-include"`: positive integer, default `64`; `%include` nesting limit, equivalent to `--max-include`;
  - `"max-rep"`: positive integer, default `1000000`; `%rep` per-invocation iteration limit, equivalent to `--max-rep`. All three accept 1–1000000000.
  - `"max-input-bytes"`: non-negative integer, default `0` (unlimited); per-file raw byte ceiling, equivalent to `--max-input-bytes` (`ADR-0301`).
  - `"max-line-bytes"`: non-negative integer, default `0` (unlimited); per-line byte ceiling excluding EOL, equivalent to `--max-line-bytes` (`ADR-0301`).
  - `"branch-relax"`: string `"auto"` or `"none"`, default `"auto"`;     direct-branch displacement strategy for assembly, equivalent to `--branch-relax`.
  - `"number-overflow"`: string `"error"` or `"warn"`, default `"error"`;     narrowing-point overflow policy for assembly, equivalent to `--number-overflow` (ADR-0068).
- The `comments` array holds at most 8 rules (empty arrays and trailing commas are allowed). Each rule is an object supporting these keys:
  - `"line"`: line-comment start marker; must not be used by a block-comment rule;
  - `"start"`: block-comment start marker; `"end"` must also be given;
  - `"end"`: block-comment end marker;
  - `"keep"`: boolean retention flag. Line-comment rules default to `true`, block-comment rules to `false`.
  - Each rule must give either `"line"` or `"start"` (mutually exclusive); a `"start"` rule must give `"end"`, and a `"line"` rule must not give `"end"`.
  - Start and end markers are 1–3 printable ASCII punctuation characters with the same restrictions as `--comment` (letters/digits, `_ . @ $ ? ~`, quotes/backquotes, and backslash are rejected; `#` is allowed).
  - Start markers must be unique (within one shape and across shapes), and the first character of any rule's start marker must not equal the directive prefix.
- `"comment"` and `"comments"` are mutually exclusive; the former rewrites the start marker of the first line-comment rule (appending a keepable line comment when none exists).
- Unknown keys, duplicate keys, type errors, invalid character values, missing or mutually exclusive rule keys, duplicate start markers, and start markers equal to the prefix are all errors; the format is `file:line: error: message`, with a `tatum: ` prefix for command line errors, and exit code 2.
- Effective precedence: command line > config file > built-in defaults. Command-line `-p` overrides the config's directive prefix, `--comment` rewrites the first line-comment rule as above, `--comment-priority` overrides `comment-priority`, `--whitespace` overrides `whitespace`, `--comment-nesting` overrides `comment-nesting`, `--max-depth`/`--max-include`/`--max-rep` override `max-depth`/`max-include`/`max-rep`, and `--branch-relax` overrides `branch-relax`; `--line-markers` and the config's `line-markers` combine with logical OR (either true enables markers).

### 7.2 Configuration Output

`tatum --show-config default` emits the built-in defaults and `--show-config actual` emits the effective configuration after merging command line and config file. The output is JSON with fields matching config keys one-to-one: `comments` (comment rule table), `directive-prefix`, `line-markers`, `comment-priority`, `whitespace`, `comment-nesting`, `max-depth`, `max-include`, `max-rep`, `branch-relax`; each comment rule emits `line` (line comment) or `start`/`end` (block comment) plus `keep`. This output can be read back with `--config`. Whenever any configuration item changes, the default config, the actual-config merge logic, this document, and tests must all be updated together.

### 7.3 Usage Error Diagnostic Shapes

Command-line and configuration-file errors are folded into the unified diagnostic system (ADR-0056 D5) with stable error codes (see [`diagnostics.md`](./diagnostics.md)):

- **No file context** (option and usage errors): `tatum: error[CL005]: duplicate
  output option`, followed by a usage summary, exit code 2.
- **With file context** (invalid config file content): `config.jsonc:3: error[CL013]:
  unknown key 'bogus'`. **No `tatum: ` prefix** — like source diagnostics, this is
  "a problem in a particular file" and the location already identifies the subject.
- Exit codes are unchanged: usage and config errors remain `2`, source diagnostics remain `1`.

### 7.4 tatum-link Options

The linker is a separate executable (ADR-0219); its options do not change `tatum`'s CLI:

| Option | Argument | Description |
| --- | --- | --- |
| `-o` | file | Output executable, required |
| `-e` | symbol | Entry symbol, required |
| `-l` | DLL name | Import DLL, repeatable |
| `-L` | directory | DLL search directory, repeatable |
| `--subsystem` | `console`/`windows`/`efi_application`/`efi_boot_service_driver`/`efi_runtime_driver` | PE subsystem, default `console` |
| `--image-base` | address | Image base, default `0x140000000` |
| `-h`/`--help` | — | Help |
| `--version` | — | Version |

## 8. Output Rules

- Lines not modified by macro expansion and containing no discardable comments are emitted **byte-for-byte** (including leading whitespace and comments).
- Modified lines are re-rendered from tokens. Under `preserve` (default), each token is emitted with its original whitespace bytes (spaces and tabs preserved verbatim; in-place replacement: invocation text is deleted/replaced while all other whitespace is untouched); under `normalize`, leading whitespace is kept by original column and whitespace between other tokens is normalized to one space. After an empty macro is deleted, its leading whitespace is merged into the next token; if whitespace exists on both sides, `--empty-ws=keep` (default) keeps both leading and following whitespace while `--empty-ws=drop` keeps only the leading whitespace. Under both modes `%name` renders as `%` plus the name and `%%` as a single `%`.
- Keepable comments are emitted verbatim (including internal whitespace and newlines).
- Discardable line comments are removed. Discardable block comments are removed but internal newlines are preserved so output line count matches input; under normalize mode, one space is emitted when the comment has no internal newline, to avoid gluing adjacent tokens; under preserve mode no extra space is inserted and the original whitespace on both sides is kept.
- Directive lines (`%define`, etc.) produce no output.
- `--line-markers`: whenever the source position of an output line changes (file, line number, or **expansion chain**), emit a leading `%line <line> "<file>"` line; when the source is a macro body or `%rep`, append **one or more** fields — `%line 7 "a.asm" "two"`, `%line 9 "a.asm" "m" "@2" "outer"` (ADR-0063 / ADR-0064). Fields are ordered **inner to outer**: macro names are written as-is and `%rep` frames as `"@<round>"` (`@` is not an identifier character and cannot collide with macro names); the line number comes from the **outermost invocation site**; chains deeper than 8 levels end with `"..."`. `%rep` body lines are located at their actual body line; directive lines emit no markers; returning from a macro body, `%rep`, or `%include` to the original file emits a marker again. The dedup key is "file + line + whole chain", so different macros expanded from one invocation site and different rounds of one `%rep` each get their own marker.
- On Windows, files are read and written in text mode, so `\r\n` and `\n` may be normalized into each other.

## 9. Recursion Protection

- During single-line macro expansion the macro is marked "in progress"; its name in a rescan of its own expansion result does not trigger expansion again (`%define foo foo` emits literal `foo` instead of looping).
- Single-line expansion and multi-line macro/%rep nesting share the recursion depth limit (default 256, adjustable with `max-depth`/`--max-depth`); exceeding it is an error.
- Multi-line macros: an ordinary `%macro`/`%imacro` that calls itself again (directly or indirectly) during expansion reports `recursive invocation of macro`; `%rmacro`/`%irmacro` allow recursion under the same depth limit.

## 10. Current Limitations (M6)

- Block comments are not nested by default (can be enabled with `comment-nesting`/`--comment-nesting on`, up to 32 levels); line comments and strings do not span lines, and unterminated strings and block comments report `unterminated`.
- The comment rule table holds at most 8 rules.
- `%include` nesting limit 64, `%rep` per-invocation limit 1000000, and macro recursion limit 256 are built-in defaults adjustable with `max-include`/`max-rep`/`max-depth` or the corresponding command-line options.
- Defaults are supported only with the `min-max` form.
- `%?`/`%??` expand only inside multi-line macro bodies (including defaults); in a single-line body they are emitted verbatim as ordinary in-line `%name`.
- Undefined identifiers in `%if` expressions are errors, not treated as 0.
- String macro directives process strings byte-wise and are not encoding-aware; `%substr` indices also count bytes rather than characters.
- `%str` may appear only in-line; a line-leading `%str(...)` is an unknown directive error.
- A macro body produced by `%deftok` does not recognize `%N` parameter references (the macro itself has no parameters); `%N` is passed through verbatim as an ordinary `%name`.
