---
title: The nasm dialect — the % text-macro preprocessor
doc_id: LEARN-PREPROC-MACROS
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# 3. The `nasm` dialect: `%` text macros (`--syntax=nasm`)

> Goal: master the NASM-compatible `%`-directive preprocessor. It is a *text* expander: it rewrites source text line by line, and its output is what later gets assembled. It knows nothing about instructions — it only manipulates tokens.

## 3.0 Watching the expansion

`-E` is the single most important flag in this module: it runs only the preprocessor and prints the expanded text. The `%` preprocessor belongs to `--syntax=nasm` (pass the flag on every command in this module).

```bash
printf '%%define W 5\ndb W\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 5
```

Two modes on the `nasm` dialect: `--syntax=nasm -E` expands only, `--syntax=nasm` expands then assembles in memory, and `--syntax=nasm --no-preprocess` assembles already-expanded text. Saving a `%define` under the default `tatum` dialect reports `AS165` (the message points at `--syntax=nasm`).

## 3.1 Single-line macros

```asm
%define  WIDTH 8          ; lazy: body expanded at invocation
%xdefine NOW   WIDTH + 1  ; eager: expanded at definition, frozen
%assign  TOTAL 1 + 2 * 3  ; evaluated to an int64 at definition
```

```bash
printf '%%define a 1\n%%define lazy a + 1\n%%xdefine eager a + 1\n%%define a 2\ndb lazy\ndb eager\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 2 + 1
db 1 + 1
```

`lazy` re-reads `a` at invocation (`2 + 1`); `eager` was frozen at definition (`1 + 1`). `%assign` stores a *number* only: `db %assign`-style output is a decimal literal. `%undef NAME` deletes a macro.

The `i` variants (`%idefine`, `%ixdefine`, `%iassign`, `%imacro`, `%irmacro`) make the *macro name* case-insensitive.

## 3.2 Parameters and `%+`

```asm
%define add(a, b) (a + b)
db add(1, 2)          ; → db (1 + 2)
%define PRE 0x
db PRE %+ ff          ; → db 0xff   (concatenated, then re-lexed)
```

`%0` is the argument count, `%1`..`%N` the positional arguments. `%+` merges the text of the token on its left with the one on its right, then re-lexes and re-expands the result. Braces group arguments: `add({1,2}, 3)`.

## 3.3 Multi-line macros

```asm
%macro pair 2
  db %1, %2
%endmacro
pair 1, 2            ; → db 1, 2
```

- `%%` declares an invocation-local label; each call gets a fresh `..@N.` prefix:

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

- `%rotate N` rotates the positional arguments, enabling a macro to walk its parameter list:

```asm
%macro rot 2
  %rotate 1
  db %1, %2
%endmacro
rot 1, 2            ; → db 2, 1
```

- `%exitmacro` ends the current macro expansion immediately; `%exitrep` ends a `%rep` loop early.

## 3.4 `%rep` — unrolled repetition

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

`%rep` is evaluated at expansion time and simply copies its body `n` times — the classic way to build tables and repeated data.

## 3.5 Conditionals

```asm
%ifdef  SYM       ; defined?
%ifndef SYM       ; not defined?
%ifidn  A, B      ; tokens identical (case-sensitive)
%ifidni A, B      ; tokens identical (case-insensitive)
%ifnum  42        ; is a number
%ifstr  "x"       ; is a string
%ifempty          ; empty argument
%ifdirective %define   ; is a directive of this implementation
%iffile  "inc.inc"     ; file exists (no include-path search)
```

Every `%if` family has `%elif`/`%else` and a matching `%endif`, plus an `%is*()` function form (`%isdirective()`, `%isfile()`, …):

```bash
printf '%%define MODE fast\n%%ifdef MODE\ndb 1\n%%else\ndb 2\n%%endif\n' | tatum --no-config --syntax=nasm -E -
```

```text
db 1
```

## 3.6 Context stack: `%push` / `%pop`

The context stack scopes `%$`-prefixed local names and `%$$`-prefixed context parameters:

```asm
%push outer
%define %$x 7
db %$x            ; → db 7
%pop
```

`%repl` replaces the top context, `%$name` reads the top context's local, `%$$name` reads a context parameter, and `%$label` refers to a label defined in the top context (e.g. `jmp %$top`).

## 3.7 Indirect reference and self-name

`%[...]` fully expands its contents, then uses the result as a macro name:

```asm
%define n bar
%define bar 7
db %[n]                ; → db 7
%define name bar
%define foo_bar 22
db %[foo_%[name]]      ; → db 22
```

`%?`, `%??`, and `%00` are self-referencing tokens inside a macro body: `%?` is the invocation spelling, `%??` the declaration spelling, `%00` the local-label prefix.

## 3.8 String macros and the function family

```asm
%defstr S hello        ; stringify
%deftok T 'db 1'       ; tokenize a string back into source
%strcat C 'foo', 'bar' ; concatenate
%strlen 'abcd'         ; 4
%substr 'hello', 1, 3  ; 'hel'
```

The built-in functions expand to strings and can appear anywhere single-line expansion happens (an immediately adjacent `(` with no whitespace is required). The complete family:

| Purpose | Functions |
| --- | --- |
| Arithmetic | `%abs`, `%eval`, `%hex`, `%num`, `%chr`, `%ord` |
| Selection | `%sel`, `%cond`, `%selbits`, `%count`, `%null` |
| Strings | `%strlen`, `%substr`, `%strcat`, `%str`, `%tok`, `%hs2b`, `%b2hs` |
| Search | `%find`, `%findi`, `%limit` |
| Environment/files | `%env`, `%realpath`, `%pathsearch`, `%depend` |
| Mapping | `%map` |
| Predicates | `%is*()` family (`%isdirective`, `%isfile`, …) |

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

## 3.9 Recursion with `%rmacro`

An ordinary `%macro` may not call itself; `%rmacro`/`%irmacro` declares a recursive macro (bounded by the 256-level expansion depth):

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

## 3.10 File inclusion

`%include "file"` inserts text; `%pathsearch` resolves a name through the `-I` include path and expands to the full path; `%depend` records a dependency.

## 3.11 Predefined macros

`__FILE__`, `__LINE__`, and `__COUNTER__` are evaluated at *expansion time*; the NASM-dialect `__?…?__` family (`__?FILE?__`, `__?LINE?__`, `__?BITS?__`, `__?PASS?__`, `__?OUTPUT_FORMAT?__`, `__?SECT?__`, `__?NASM_VER?__`, …) is available in the `nasm` dialect. There are also assembler-side standard macros `struc`, `alignb`, and `sectalign`.

## 3.12 Experiments

1. Write a `%macro` with `%%` local labels, call it three times, and confirm the `..@N.` numbers increase with `-E`.
2. Build a 8-entry table with `%rep` + `%assign`, then rewrite it with `%rotate`.
3. Use `%ifidn` to select between two code paths based on a macro argument, and confirm with `-E`.
4. Chain `%[...]` three levels deep and predict the result before running it.
5. Combine `%defstr`/`%deftok`/`%strcat` to build an identifier programmatically.

Authoritative detail: [`macro-system.md`](../macro-system.md) and [`keywords.md`](../keywords.md) §3–§6.

Next: [04-assembly.md](04-assembly.md) — instructions, operands, and output formats.