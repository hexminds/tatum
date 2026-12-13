---
title: "Standard macro packages (`%use`, capability predicates and six embedded packages)"
adr_id: ADR-0081
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0081 Standard macro packages

- **Status**: Accepted (funnyddq 2026-11-23 chose **TC-117 standard macro packages** from the "next card" options; the criterion follows ADR-0074's "byte-identical to nasm 3.02")
- **Date**: 2026-11-23 (TC-117)
- **Impact**: `src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/lexer.h` / `src/lexer.c` / `src/lang_lexer.c` (embedded package source, `%use`, capability predicates, package-dependent builtin tokens, and the three lexical/expansion gaps exposed by smartalign/vtern), `src/diag_codes.def` (`PP098`–`PP103`)
- **Related**: ADR-0074 (NASM dialect and standard macro package gap), ADR-0078 (capability answer criteria), ADR-0080 (standard macro family), ADR-0054 (evidence-level hierarchy), ADR-0056 (diagnostic codes)

## 1. Background

After TC-116, `nasm_macro_matrix` is **176 cases 166 same / 0 diff / 8 gap / 2 nasm_err**. All 8 remaining cases revolve around `%use`: 5.7's two `%ifusable`/`%ifusing` cases and 7.x's six standard macro packages. The 7.x cases in the matrix currently are only `bits 16 / %use <pkg> / db 1`, which proves only that "the package loads", not that the package's macros really produce the same bytes; this card adds one functional case per package.

NASM 3.02's `%use` is not `%include`: package source is compiled into the binary, `nasm_find_use_package()` looks up the table by a **case-insensitive** name, and a directory given with `-I` does not help. Loading executes the macro-definition text of `macros/*.mac` after preprocessing, and each package loads only once.

## 2. Measured facts (nasm 3.02)

Commands were run under `temp/tc117/`; `nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`. Evidence scripts only read NASM source, without modifying its repository.

### 2.1 `%use` and capability predicates

Source (`asm/preproc.c`):

```c
j = pkg && ((cond == PP_IFUSABLE) | use_loaded[pkg->index]);
```

```c
} else if (!use_loaded[pkg->index]) {
    use_loaded[pkg->index] = true;
    pp_start_stdmac();
    pp_add_stdmac(pkg->macros);
}
```

- `%ifusable <name>` asks "does this version have this package", independent of whether it is loaded; `%ifusing <name>` asks "has this file already `%use`d it".
- The negative and `elif` forms (`%ifnusable`/`%ifnusing`/`%elifusable`/`%elifnusing`) and the function forms (`%isusable()`/`%isnusable()`/`%isusing()`/`%isnusing()`) all hold in 3.02; measured `db %isusable(fp), %isusable(nope), %isusing(fp), %isnusing(fp)` gives `01 00 01 00`.
- The package name may be a bare identifier or a quoted string, case-insensitive (`%use "FP"` then `%ifusing fp` is true); repeated loading has no side effects.
- An unknown package reports `error: unknown `%use' package: `nope'`; trailing tokens are warned as `pp-trailing` and ignored.
- `macros.pl` injects two lines into every package:

  ```text
  %define __?USE_<PKG>?__
  %defalias __USE_<PKG>__ __?USE<PKG>?__
  ```

  The second line's target is **one underscore short**. Measured: after `%use fp`, `%ifdef __?USE_FP?__` is true, `%ifdef __USE_FP__` is false, and `%ifdef __?USEFP?__` is also false. This is NASM's own alias typo; following it avoids silently changing branches.

### 2.2 What the six packages actually depend on

Directly reading `macros/*.mac`:

| Package | Actual contents | Extra dependencies |
| --- | --- | --- |
| `altreg` | `%idefine` for `r0`–`r7`, `r0d/w/b/h/l`, `r8l`–`r31l` | none |
| `fp` | `Inf`/`NaN`/`QNaN`/`SNaN`, `float8/16/32/64/80m/80e/128l/128h`, `bf16` | NASM builtin `__?float*?__` / `__?Infinity?__` tokens |
| `ifunc` | `ilog2`/`ilog2e`/`ilog2w`/`ilog2fw`/`ilog2f`/`ilog2c`/`ilog2cw` | NASM builtin `__?ilog2*?__` tokens |
| `masm` | `segment`/`ends`/`proc`/`endp`/`end`/`st(x)`, `ptr`/`flat`/`offset`/`tbyte`, trailing `default rel` | `__?masm_ptr?__` / `__?masm_flat?__` tokens |
| `smartalign` | `alignmode` (5 modes), overriding `align`, `__?ALIGN_*?__` | `sectalign`, `%[indirect macro name]`, `times`, `%push/%pop` |
| `vtern` | 4-argument `vpternlogd/q` turned into a 3-argument instruction | `%?` call name, local macro `%%imm` |

TC-116 implemented only the **plain** `__?…?__` standard macros, not the three builtin-token kinds `floatize`/`ifunc`/`masm token` (the claim in `docs/comparison/nasm-macro-gap-2026-11.md` §8.2 that "`fp` depends on TC-116's `__?float32?__`" is inaccurate). This card must add them together, otherwise the package loads but the macro bodies silently produce wrong bytes.

### 2.3 The byte criterion for builtin tokens

NASM `asm/floats.c`'s `floatize` converts a float constant into **the integer bit pattern of the target format** before expression evaluation; so Tatum only needs to produce an integer in the preprocessor, and `dd`/`dw`/`db` write the same bytes. Measured (`%use fp`):

```text
db float8(1.5), float8(-2.0)          -> 3c c0
dw float16(1.5), bfloat16(1.5)       -> 00 3e c0 3f
dd float32(1.5), float32(Inf),
   float32(NaN), float32(SNaN)       -> 00 00 c0 3f 00 00 80 7f
                                        00 00 c0 7f 01 00 80 7f
dq float64(1.5), float64(-0.0)       -> 00 00 00 00 00 00 f8 3f
                                        00 00 00 00 00 00 00 80
```

`Inf`/`NaN`/`SNaN` are `__?Infinity?__` / `__?QNaN?__` / `__?SNaN?__` tokens and only make sense in a `floatize` argument position; `dd Inf` fails on both sides.

`ilog2*` on non-powers of two: `ilog2e` errors, `ilog2w`/`ilog2fw`/`ilog2cw` warn `ilog2 argument is not a power of two` but still evaluate; `ilog2f`/`ilog2c` stay silent. Measured `ilog2(8), ilog2e(16), ilog2f(10), ilog2c(10)` gives `3, 4, 3, 4`.

`masm` package measured (32-bit):

```text
mov eax, dword ptr foo        -> a1 00 00 00 00
mov eax, dword ptr flat:foo   -> a1 00 00 00 00
mov eax, offset foo           -> b8 00 00 00 00
```

`ptr` turns the following expression into a memory reference, `flat:` is eaten, and `offset` expands to nothing.

### 2.4 Three prerequisite gaps exposed during implementation

Without fixing these three first, the six packages load but their functional cases fail or hang:

1. `FOO_%[N]`: NASM first glues a `%[...]` adjacent to an identifier/number on either side into a complete name (`FOO_16`) before macro expansion; Tatum originally handled `%[...]` only as a **standalone** token, so smartalign's `__?ALIGN_%[__?BITS?__]BIT_GROUP?__` stopped at a half-expanded name.
2. smartalign's `%assign %$pad (((%1) - (($-$$) % (%1))) % (%1))` needs `$`'s value before assembly. The lexer gives both `$` and `$$` as `TK_IDENT`, and `$$` is a **single** token; the original implementation looked for two `$` as `TK_PUNCT` and could never replace them.
3. `%push`'s produced `..@N.name` is scanned by `lang_lexer` under the Tatum dialect as a zero-length token, the outer pointer does not advance, and it spins forever in place.

There is also a pre-existing deviation: when `%defalias A B` has B undefined, NASM's `%ifdef A` is false; Tatum originally only checked whether the alias entry exists, so the typo alias inside the package was wrongly considered true.

## 3. Decision

### D1 `%use` goes through an embedded package table, not the include path

`PP` gains a table of six packages (name, source lines, load flag). Names are case-insensitive and accept bare identifiers or quoted strings; an unknown package reports the new code `PP099`. Repeated `%use` executes only once. No new `-I` search, and no file override of embedded packages—exactly NASM's behavior.

Package source is embedded in a form equivalent to `macros.pl`'s output: `USE:`/comment lines removed, all `%define`/`%imacro`/`%unimacro` kept, and the two `__?USE…?__` definitions prepended. The source files carry NASM's BSD-2-Clause and copyright header (read-only copy, nothing modified in its repository).

### D2 Loading package source **suppresses output and listing** but executes its side effects

The execution entry is the existing memory-line source of `exec_source()`; temporarily switch `pp->out` to a sink, set `pp->listing` to NULL and turn off `pp->line_markers`, then restore afterwards. Thus `masm.mac`'s trailing `default rel` is swallowed, while `smartalign.mac`'s trailing `alignmode generic` actually executes (it only `%define`s, no output). `__?USE_<PKG>?__` and the erroneous `__USE_<PKG>__` alias are reproduced verbatim per D1.

### D3 Capability predicates decide from the **package table**, not "is the macro defined"

Add four condition parameters `CA_USABLE` / `CA_NUSABLE` / `CA_USING` / `CA_NUSING`, registering 12 names at once (`if/ifn/elif/elifn` × `usable/using`) and 4 functions (`is/isn` × `usable/using`). Semantics strictly follow §2.1's bitwise-or: `usable = present in the package table`, `using = this PP instance's load flag`. Capability probes like `%ifdef` are unaffected (ADR-0078 D1).

### D4 The NASM tokens packages depend on land on preprocessor builtin macros

Tatum has no separate expression-token layer, so `__?float*?__` / `__?ilog2*?__` / `__?Infinity?__` and friends are registered as `MK_BUILTIN` function/object forms: a builtin with `nparams = 1` is routed to a dedicated function after argument expansion in `expand_macro_at()` and before general substitution; a no-argument builtin expands to an opaque marker name recognized only by the float-conversion functions. This way `%ifdef` holds and the assembler need not know new tokens.

### D5 `floatize` produces integer bit patterns

Supports normal values, subnormals, zero, Inf, QNaN and SNaN for `float8`(E4M3), `float16`, `bfloat16`, `float32`, `float64`; converted from `strtod()`'s double bit pattern per IEEE round-to-nearest-even. `float80m/e` and `float128l/h` use double as the source on a best-effort basis (precision beyond 16 bits and exponent ranges outside double are not guaranteed), registered as known deviations in `docs/macro-system.md`. Illegal arguments report `PP101`.

### D6 The four `ilog2` semantics

`ilog2e` reports `PP102` (error) for non-powers of two, `ilog2w` reports `PP103` (warning); both still return `floor(log2)`; `ilog2f` silently returns `floor(log2)`, with 0 returning 0; `ilog2c` silently returns `ceil(log2)`, with 0/1 returning 0. `ilog2fw` reuses `ilog2w`; `ilog2cw` naturally gets warning + ceil from the package source's `w*0 + c` form.

### D7 MASM `ptr`/`flat` rewrite tokens only after the package is loaded

`__?masm_ptr?__` expands to an internal marker; after ordinary expansion and before writing, `exec_line()` rewrites `SIZE ptr NAME` to `[NAME]` (keeping `SIZE`) and deletes `flat:` when `PP.masm_loaded` is true. `offset` is already an empty macro, and `tbyte`/`st(x)` are handled by package source. Without `%use masm` these markers do not exist and the generic path has zero regression. A user-written `default rel` is still unsupported; only the one line inside the package is swallowed.

### D8 New diagnostic codes

| Code | Level | Meaning |
| --- | --- | --- |
| `PP098` | error | `%use` / capability predicate missing a package name |
| `PP099` | error | unknown standard macro package name |
| `PP100` | warning | trailing tokens of `%use` / capability predicate ignored |
| `PP101` | error | float-conversion function argument is not a float constant or special token |
| `PP102` | error | `ilog2e` argument is not a power of two |
| `PP103` | warning | `ilog2w` / `ilog2cw` argument is not a power of two |

### D9 Adjacent `%[...]` is pasted first, then expanded

After fully expanding inside the brackets, `handle_mref_bracket()` checks whether `%[`'s left side and `]`'s right side are adjacent to an identifier/number (no whitespace). If so, the three pieces are concatenated into one name, re-lexed and fully expanded, then scanning resumes from the merged result. The old semantics of standalone `%[...]` are unchanged.

### D10 `$`/`$$` are recognized by text; `$$` is 0 under the bin model

`pp_resolve_here()` accepts both `TK_IDENT`/`TK_PUNCT` and matches `$` and `$$` by `text`; the latter is replaced verbatim with 0, the former with `PP.loc`. `PP.loc` does light bookkeeping (data, `times`, alignment) only for output lines after smartalign is loaded, without moving the assembler's full layout logic into the preprocessor.

### D11 `..@N.name` is scanned whole under both dialects

`lang_lexer` calls `scan_ident()` for sequences starting with `..` followed by a NASM identifier start character; `scan_ident()` switches to the NASM character set in that shape even under the Tatum dialect. Otherwise a zero-length token would hang the lexer loop.

### D12 Aliases follow the target; `%unimacro` inside packages stays silent

`%ifdef` resolves the alias chain through `macro_defined()`, treating a missing target or a cycle as undefined; `%ifdefalias` still looks only at the alias entry itself and is unaffected. `PP.loading_package` is set while package source executes, so `%unmacro`/`%unimacro` do not report `PP026` for "undefined" (NASM does not warn while loading packages), but the deletion side effect still happens.

## 4. Consequences

- Macro matrix 186 cases: **183 same / 0 diff / 0 gap / 3 nasm_err**. All 8 former `gap`s turn `same`; 10 are added (six package functional cases, capability-predicate negative/function forms, package macro-name probe, unknown-package negative), and all 8 gap entries are removed from `EXPECT`.
- Diagnostic codes 473 → 479, call-site coverage **754/754**; `docs/diagnostics.md` regenerated.
- Known deviations (all written into `docs/macro-system.md`):
  1. `float80*`/`float128*` precision and exponent range are limited by the double source;
  2. `%use masm` does not change the backend's default addressing (`default rel` is only swallowed);
  3. the `__USE_<PKG>__` alias points at a nonexistent target, following NASM's typo;
  4. package source does not appear in the preprocessor listing (NASM also hides stdmac as a virtual include).
- Package source belongs to NASM (BSD-2-Clause) and is embedded only in `src/` with the copyright header kept; no file in the NASM repository is modified.
