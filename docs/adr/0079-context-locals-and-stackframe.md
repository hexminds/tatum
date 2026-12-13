---
title: "Context-local names and stack-frame directives (`%$`/`%$$`, `%pop name`, `%stacksize`/`%arg`/`%local`)"
adr_id: ADR-0079
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0079 Context-local names and stack-frame directives

- **Status**: Accepted (funnyddq 2026-11-23 chose **TC-115 context stack and stack frame** on the "next card" option; the criterion follows ADR-0074's "byte-identical with nasm 3.02")
- **Date**: 2026-11-23 (TC-115)
- **Impact**: `src/preproc.c` (context structure, `%$` parsing, name shapes in the `%define` family, `%stacksize`/`%arg`/`%local`), `src/preproc.h` (context structure and stack-frame state), `src/diag_codes.def` (`PP090`–`PP096`)
- **Related**: ADR-0077 (preprocessor functions; `%$localsize` is an ordinary context-local macro), ADR-0075/0076 (single-line/multi-line macro engines), ADR-0074 (NASM dialect criterion), ADR-0056 (diagnostic codes), ADR-0039 (multi-error recovery)

## 1. Background

`nasm_macro_matrix` 5.10 (context stack) and 5.11 (stack frame) together have 6 `gap`s, rooted in **contexts having only a name and no namespace at all**:

| Feature | Tatum status (after TC-114) |
| --- | --- |
| `%$name` context-local label | `PP070 unknown directive '%$val'` |
| `%$$name` outer-context name | same as above |
| `%define %$localmac` / `%assign %$x` | `PP008` (name shape not accepted) |
| `%pop name` (name validation) | `PP045 %pop takes no arguments` |
| `%stacksize` / `%arg` / `%local name:type` | `PP070` / `PP008` |

`%push`/`%pop`/`%repl`/`%ifctx` were implemented back in P4, but since local names were entirely unusable, this group of directives could only serve as "labeling for `%ifctx`". After this completion, `%$`/`%$$` become a real scoping mechanism.

## 2. Measured facts (nasm 3.02, `-f bin` bytes + `-E` text + error messages)

All commands were run under `temp/tc115/`; `nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`.

### 2.1 `%$` / `%$$` mean "N `$`s walk up N levels"

Three context levels (`%push a` / `%push b` / `%push c`, numbered 1/2/3):

```
%$x equ 1      →  ..@3.x equ 1
%$$y equ 2     →  ..@2.y equ 2
%$$$z equ 3    →  ..@1.z equ 3
jmp %$l1       →  jmp ..@3.l1
jmp %$$l2      →  jmp ..@2.l2
jmp %$$$l3     →  jmp ..@1.l3
```

- The number comes from the **context creation sequence** (globally monotonically increasing, one-to-one with the number of `%push`, not recycled on pop: push/pop/push yields number 2).
- `%$top` with **no** `%push` reports `` `%$top': context stack is empty ``.
- `%$$x` at only 1 level deep reports `` `x': context stack is only 1 level deep ``;
  that line **leaks to the output verbatim** (NASM does not clean up after detoken failure); Tatum does not replicate this leak, see D2.

### 2.2 `%$name` has a dual identity

```
%define %$v 11 / %push b / %define %$v 22
db %$v, %$$v   →  db 22, 11        (hits the context-local macro)
%$val equ 7    →  ..@1.val equ 7   (no hit → identifier)
db %$val       →  db ..@1.val
```

- **Look up the context-local single-line macro first**; only on a miss treat it as an identifier.
- Local macro names are **case-sensitive**: after `%define %$V 5`, `%$v` is still an identifier (`..@1.v`), and only `%$V` is 5.
- A local macro is "this context's `%define` namespace": `%define`/`%xdefine`/`%idefine`/`%ixdefine`/`%assign`/`%iassign`/`%undef` accept the `%$name` shape (`%defstr`/`%deftok`/`%strcat`-style "string directives" are **not** wired this round; their names still accept only ordinary identifiers; this does not affect matrix criteria and is recorded as a known gap).

### 2.3 `%pop name` is case-insensitive and does not pop on mismatch

```
%push a / %push b / %pop a
→ error: `%pop' in wrong context: b, expected a
→ afterwards db %$x still resolves to ..@2.x (the stack did not move)
```

- The comparison is **case-insensitive** (`%push A` then `%pop a` passes), the opposite of local macro names' case sensitivity—NASM source `nasm_stricmp(p, cstk->name)`.
- An anonymous context displays as `anonymous` in the message.
- The **names of `%push` / `%pop` / `%repl` are all optional**; when the name position is not an identifier it reports `` `%push' expects a context identifier ``; junk after the name only warns
  `trailing garbage after `%push' ignored`.

### 2.4 `%stacksize` is **global state**, independent of `bits`

NASM source (`asm/preproc.c`, `case PP_STACKSIZE`), four models:

| Model | StackSize | StackPointer | ArgOffset (first argument) | LocalOffset |
| --- | --- | --- | --- | --- |
| `flat` | 4 | `ebp` | 8 | 0 |
| `flat64` | 8 | `rbp` | 16 | 0 |
| `small` | 2 | `bp` | 6 | 0 |
| `large` | 2 | `bp` | 4 | 0 |

- **Completely independent of `bits`**: under `bits 16`, `%stacksize flat` is still `(ebp+8)`.
- The state **remains in effect after `%pop`** (measured: after `%pop`, `mov eax,[a]` is still `[(ebp+8)]`), and it can be used without `%push`.
- A missing argument reports `` `%stacksize' missing size parameter ``, and an invalid model reports
  `` `%stacksize' invalid size type `` (both non-fatal).
- `small` → 6 and `large` → 4 **look reversed**, but that is 3.02's measurement and source; copy it as-is. The manual gives no numbers.

### 2.5 `%arg name:type[, …]` defines **global** single-line macros

```
bits 32 ; %stacksize flat
%arg a:word         →  a  ≡ (ebp+8)
%arg bb:dword       →  bb ≡ (ebp+12)
%arg c:byte         →  c  ≡ (ebp+16)
```

- The offset step = `ALIGN(size, StackSize)`: under flat, `word`/`byte` both round up to 4, and `oword` to 16 (after `%arg a:oword`, b is at +24).
- The definition body is `(register±offset)`; when used, `mov eax, [a]` → `mov eax, [(ebp+8)]` (parentheses kept; NASM does not simplify either).
- The defined macro **is global**: still visible after `%pop` (via `define_smacro`, not a `%$` local).
- Multiple can be written on one line (comma-separated), continuing to accumulate within the line.
- `ArgOffset` accumulates across directives; `%stacksize` resets to the model's initial value each time.

### 2.6 `%local name:type[, …]` is a TASM local variable, not a macro-local label

```
%assign %$localsize 8
%stacksize flat
%local t:dword      →  t ≡ (ebp-4)
%local u:word       →  u ≡ (ebp-8)
%local v:byte       →  v ≡ (ebp-12)
```

- Each name's offset = `-(LocalOffset accumulated)`, with the same step `ALIGN(size, StackSize)`; **the offset is unrelated to `%$localsize` before this directive**.
- At the end of the directive, `%$localsize` is **accumulatively assigned** to `total_size + %$localsize` (NASM source `assign_smacro("%$localsize", …)`). Because `%$localsize` is a **context-local macro**, without `%push` it reports `` `%$localsize': context stack is
  empty ``, and when not pre-`%assign`ed the first time it yields `4+` → `expression syntax error`.
- TASM's suffix `= LocalSize` is ignored (`%local t:dword = 4` is synonymous with no `=`).
- `%local` is **homonymous but different in meaning** from Tatum's existing "macro-local label" directive, see D5.

## 3. Decision

### D1 The context structure becomes "name + number + local macro namespace"

`PP.ctx` changes from `char **` to an array of structs:

```c
typedef struct {
    char       *name;    /* NULL = anonymous */
    unsigned long number; /* creation sequence, used by ..@<number>.<name> */
    MacroStore *locals;  /* this context's %define namespace (case-sensitive) */
} PPCtx;
```

`number` comes from a new `PP.ctx_serial` (**separate** from `macro_serial`: the latter is the macro-call serial for `%%label`/`%local`, the former the context serial; mixing them would make `-E` text drift with unrelated macro calls, which does not affect bytes but inflates comparison noise).

### D2 `%$name` resolves at the expansion stage, falling back to an identifier on a miss

Resolution rule: if the MREF token text starts with `$`, count the leading `$`s as k → target context = `ctx[n_ctx - k]` (k = 1 is the top). When unavailable, error per D3.

On a hit (the target context's `locals` has a same-name macro, **case-sensitive**) → expand as an ordinary single-line macro.

On a miss → replace with `TK_IDENT` whose text is `..@<number>.<name>`. This way `%$val equ 7`, `jmp %$lab`, and `%$lab:` share one path, without opening a branch for "line-start `%$name`".

**Do not replicate** NASM's "after a resolution failure, leak the whole line verbatim to the output" behavior (end of 2.1): after an error Tatum discards the line, consistent with other diagnostic paths (ADR-0039 continue within a layer, no cascade between layers).

**Exception for line-start dispatch**: when `exec_line`'s directive dispatch encounters an MREF starting with `$`, it does not count as an "unknown directive" and falls back to the ordinary statement path (otherwise it becomes `PP070` again). When the text is all `$` (i.e. `%$`, `%$$` with no name after), output the literal `%` token, consistent with NASM's `TOKEN_OTHER`.

### D3 Two context errors each get a code

- Empty stack: `PP090`, message `` `%$name': context stack is empty ``.
- Insufficient depth: `PP091`, message `` `%$name': context stack is only N level(s) deep ``.

The `%$` prefix itself is legal (it may be literal output), so the empty check happens only when "there is a name but the stack is empty".

### D4 `%push`/`%pop`/`%repl` allow anonymous; `%pop` validates the name

- `%push` with no argument → anonymous context (`name = NULL`), no longer reporting `PP044`. `PP044`'s meaning narrows to "the argument is not a context identifier".
- `%pop [name]`: without a name, pop directly; with a name, compare **case-insensitively**, and on mismatch report `PP092` (message `` `%pop' in wrong context: <top name>, expected
  <given name> ``, with an anonymous top displaying `anonymous`) and **do not pop** (consistent with NASM,
  otherwise subsequent `%$` would all be misaligned). `PP045`'s meaning narrows to "the argument is not a context identifier".
- `%repl [name]`: no argument → rename to anonymous.
- Extra tokens after the name: follow NASM's "warn then ignore", reusing the existing `PP089` "extra arguments ignored" code family? No—`PP089`'s description is bound to `%iffile`. Add `PP093` (warning, "extra tokens after the context name are ignored").

### D5 `%stacksize` / `%arg` / `%local` copy NASM's C implementation verbatim, with no "improvement"

These three are **not standard macros** in NASM but preprocessor built-ins (`case PP_STACKSIZE` / `PP_ARG` / `PP_LOCAL` in `asm/preproc.c`). Tatum likewise makes them built-ins, with semantics per §2.4–2.6, including the seemingly reversed `small`(6) / `large`(4) and "independent of `bits`".

`%local` is **homonymous but different in meaning** from Tatum's existing macro-local label, distinguished by whether there is a `:` after the first name:

- With `:` → TASM local variable (new in this card, NASM semantics).
- Without `:` → keep Tatum's existing macro-local label (`%local a, b`). This is an **intentional deviation** from NASM 3.02: 3.02 reports `` syntax error processing `%local'
  directive `` for `%local foo` (macro-local labels can only use `%%foo`). Tatum's form is already public in `keywords.md` §4.9 and cases outside the matrix, and narrowing it would be a breaking change, out of this card's scope; record it in the deviation table of `docs/comparison/nasm-macro-gap-2026-11.md`.

The stack-frame state (`StackSize`/`StackPointer`/`ArgOffset`/`LocalOffset`) lives on `PP`, **global**, not entering context frames, equivalent to NASM's static variables.

The macros defined by `%arg`/`%local` are **global** single-line macros (`ms_put`), not context-local macros.

### D6 Diagnostic codes `PP090`–`PP096`

| Code | Level | Meaning |
| --- | --- | --- |
| `PP090` | error | `%$name`'s context stack is empty |
| `PP091` | error | the number of `%$` exceeds the context stack depth |
| `PP092` | error | `%pop`'s context name does not match the top |
| `PP093` | warning | extra tokens after the context name are ignored |
| `PP094` | error | `%stacksize`'s model is missing or invalid |
| `PP095` | error | `%arg`/`%local`'s declaration lacks a name, colon, or type |
| `PP096` | error | `%arg`/`%local`'s type is not a size name (`byte`…`zword`) |
| `PP097` | error | `%local` requires the current context to already have a `%$localsize` in `%assign` form |

(`PP096` is "the type cannot be parsed", separate from `PP095`'s "structural absence": NASM's two messages also differ—`missing size type parameter` vs `invalid size type`. `PP097` is likewise an **intentional deviation**: NASM has "`4+` expression syntax error" there, while Tatum substitutes a clear sentence; moreover Tatum only accepts numeric definitions established by `%assign`, so `%define %$localsize 8` reports this one, whereas NASM would expand then evaluate.)

## 4. Consequences

- 5.10 / 5.11, **6 `gap`s → `same`** (`pop-name`, `ctx-label`, `ctx-outer-label`, `ctx-macro`, `arg`, `local`), plus 11 cases pinning conventions (anonymous `%push`, `%pop` name case, `%$$` three levels, `flat64`, `small`/`large`, `oword` alignment, `%local`'s `%$localsize` accumulation, local macro name case).
- Macro matrix **161 cases 129/13/17/2 → 172 cases 146 same / 13 diff / 11 gap / 2 nasm_err**, `EXPECT` 32 → 26, matching the registrations exactly; 5.10 **12/12**, 5.11 **7/7**.
- Diagnostic codes 464 → **472** (`PP090`–`PP097`), coverage 721 → **738**; `test_directives` 1205 → **1313** checks; CTest **280/280** in both configurations, `unit_tests.py` **268**, all seven documentation gates green.
- Breaking: `%pop` changes from "always errors" to accepting a name; `PP044`/`PP045`'s messages and meanings narrow. The colon-less form of `%local` is unchanged.
- Known boundary: the `..@N.name` identifier produced by a `%$name` miss enters the assembler; if the context never defined that label, the error is at the assembly layer (`AS` codes) rather than the preprocess layer—consistent with NASM, with no extra interception.
