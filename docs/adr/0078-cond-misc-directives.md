---
title: "Completing conditional and miscellaneous directives (`%ifdirective`/`%iffile`/`%note`/`%pragma`/`%line`)"
adr_id: ADR-0078
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0078 Completing conditional and miscellaneous directives

- **Status**: Accepted (funnyddq 2026-11-23 chose the `TC-114 conditionals and misc (recommended)` option; the criterion follows ADR-0074's "byte-identical with nasm 3.02". **No breaking changes**: all are new directives or new condition kinds with existing paths untouched; the only semantic change is that `%limit(…, reset)` no longer follows current (see D7))
- **Date**: 2026-11-23 (TC-114)
- **Impact**: `src/preproc.c` (two name tables, 4 new condition kinds + 4 `%is*()`, `%pragma`/`%line`/`%note` handling, the quoted form of `%!`, `%limit` and `%rep` cap fixes), `src/preproc.h` (`PP.sane_empty`, `PP.line_off`/`line_inc`/`line_file`/`cur_path`), `src/diag_codes.def` (`PP086`–`PP089`)
- **Related**: ADR-0077 (preprocessor functions), ADR-0074 (NASM dialect criterion), ADR-0070/0063 (listing and `src_file`/`src_line`, line markers), ADR-0056 (diagnostic codes)

## 1. Background

Of the 24 remaining `gap`s in `nasm_macro_matrix`, 10 across 5.7 / 5.12 / 5.13 / 5.14 are blocked on the same kind of cause: Tatum implements none of these directives, and all fall on `PP070 unknown directive`. They are unrelated to each other, yet share one premise—**the criterion can only come from measurement**, because the manual disagrees with 3.02's actual behavior at some points (see D2, D8).

## 2. Decision

### D1 Scope narrowed: `%ifusable`/`%ifusing` deferred to TC-117

The plan had this card include `%ifusable`/`%isusable`/`%ifusing`/`%isusing`. Measurement rejected it:

- NASM's standard macro package is **compiled into the binary** (there is no `*.mac` in the install directory; with `-I .` pointing at a directory containing `zz.mac`, `%ifusable zz` is still 0), so `%ifusable fp` can only answer 1 from a built-in table.
- Tatum currently has no `%use`. If this card answered 1 first, code the user lets through with `%ifusable fp` would fail on the immediately following `%use fp`—**lying about capability**; if it answered 0, it would differ from NASM in bytes and become a `diff:` in the matrix (a silent difference more dangerous than `gap:`).
- Neither path is acceptable, so these two predicates land together with `%use` in TC-117.

### D2 `%ifdirective` answers **Tatum's capability**, not NASM's table

Manual 5.7.10 defines it as "the preprocessor directives / assembly instructions / pseudo-instructions supported by the current NASM version". For Tatum that means "the names Tatum supports". Copying NASM's table would make `%ifdirective incbin` return 1 while `incbin` then reports `AS121`—exactly the failure mode this directive exists to avoid.

The sync sources of the two tables:

| Table | Sync source |
| --- | --- |
| preprocessor directives (with `%`) | the dispatch chain of `pp_directive_depth()`, `COND_DIRS[]`, the `%macro`/`%imacro`/`%rmacro`/`%irmacro`/`%rep` branches of `exec_line()`, `strip_dnl()`'s `%dnl` |
| assembly pseudo-instructions (bare names) | the `asm_body()` dispatch chain of `lang_asm.c`; `equ` listed separately (it is the second token of `name equ expr`, not in the dispatch chain) |

**Only the first token of the argument is examined**; extra tokens are silently ignored (measured `%ifdirective %define x` → 1, `%ifdirective x %define` → 0, neither warns). Quoted strings are decoded before judging (`%ifdirective "%ifndef"` equals `%ifdirective %ifndef`). The manual mentions a `[db]` bracketed form, **measured not recognized by 3.02** (`%ifdirective [bits]` → 0), so it is not done.

Known differences from NASM 3.02 (an inevitable result of answering from Tatum's table, measured one by one):

| Name | Tatum | NASM 3.02 | Reason |
| --- | --- | --- | --- |
| `align`, `struc`, `endstruc`, `istruc`, `at`, `iend` | 1 | 0 | they are stdmac macros in NASM, not pseudo-instructions |
| `double` | 1 | 0 | NASM's `double` is an alias macro of `dq` |
| `type` | 1 | 0 | NASM's `type` exists only in obj format |
| `times` | 0 | 0 | both sides treat it as a statement prefix, not a pseudo-instruction |
| `incbin`, `sectalign`, `default`, `common`, `absolute`, `static`, `segment`, `import` | 0 | 1 | not implemented in Tatum |
| `%use` | 0 | 1 | Tatum does not implement `%use` (TC-117) |

(`dt`/`do`/`dy`/`dz`/`rest`/`reso`/`resy`/`resz` were originally listed in this table's
"Tatum 0 / NASM 1" row; removed from the difference table after ADR-0198 implemented them.)

### D3 `%iffile` searches only the given path, not the include paths

Manual 5.7.12 states "The include path is *not* searched", and measurement agrees. The argument **must be a quoted string** (all three quote kinds accepted; a bare word reports `%iffile' expects a file name`); extra tokens warn `PP089` then are ignored; a directory does not count as a file (`%iffile "sub/"` → 0).

### D4 `%note` goes only into the listing

Manual 5.12: `%note` writes only one line into the listing, with nothing on the console or error output. Measured: without `-l` there is no output at all; when the message is unquoted, single-line macros are expanded (`%note val is W` → `note: val is 42`).

Tatum's implementation: the message goes through the **same rendering path** as `%error`/`%warning` (macro expansion + `pp_render`), then is appended to `pp->listing`—i.e. the preprocessor listing under `-l` with the `preproc` frontend. When the whole message is exactly one string constant, its text is taken with string semantics (NASM's listing shows `note: plain` rather than `note: "plain"`). The assembly listing (`-l` of the `asm`/`lang` frontends) does not render note lines: that listing is generated statement by statement from the IR by `lang_asm.c`, and there is no channel between PP and it; opening an IR side channel for one decorative output is not worth it. **Recorded as a known deviation**; if it is added later, go through `LangAsmOptions` with a note table.

### D5 `%pragma`'s unknown namespaces are always silently ignored

Manual 5.13 states explicitly "an unknown `%pragma` directive is not an error" (measured: `%pragma nosuchns ns` and `%pragma ignore whatever` both produce no output). This runs counter to Tatum's other convention of "unknown means error", but it is copied—`%pragma`'s role is precisely a **forward-compatible switch surface**.

Implemented namespaces:

| Namespace | Behavior |
| --- | --- |
| `ignore` | unconditionally ignored |
| `preproc` | `sane_empty_expansion` only records, does not change behavior (see below) |
| `limit` | `<key> <value>` sets the current value; keys accept only `rep`/`macro-levels`/`include`, unknown keys silently ignored; a non-decimal-integer value reports `PP088` |
| others (`asm`/`list`/`output`/`debug`/format names…) | accepted and ignored |

`%pragma preproc sane_empty_expansion` in NASM only turns off the historical-compatibility warning about "braceless empty arguments" (measured: the same source, with or without it, is byte-identical, with only one fewer `pp-macro-params-legacy` warning). Tatum's multi-line macro argument splitting (ADR-0076) has only one convention and does not emit that warning either, so this pragma only records.

### D6 `%line n[+m] [file]` only affects reporting

`n` is the line number of the `%line` line **itself**, and each following line adds `m` (default 1); measured `%line 100+2` makes lines 3, 4, 5 report 102/104/106, and `%line 0` is legal (reports 1/2/…). The filename may be a quoted string, and the content after it is ignored (the manual states this). A spelling with only an increment and no base like `+5` errors (`%line' expects a line number` → this implementation's `PP086`).

The implementation is three fields on `PP` (`line_off`/`line_inc`/`line_file`): reported line number = physical line number + `line_off`, with the offset increasing by `line_inc - 1` each line; `pp_do_stream()` clears and restores on entry/exit, so entering a new file via `%include` naturally resets—conditional blocks do not cross files, and `%line`'s scope likewise. Also adds `PP.cur_path`: **`%include`'s relative search still uses the real file path**, not following `%line`'s display name.

One known boundary: the assembly listing (`-l` of the `asm` frontend) shows the new line numbers and filename per `%line` (measured `; source fake.asm` + `8`), but **the `asm` frontend's diagnostic line numbers are still unaffected by `%line`**—that path reports by the intermediate-stream line number, which is BUG-025 (`LangSrcMap` is used only for the listing; the diagnostic exit does not consult the table). Fixing BUG-025 will automatically extend `%line` to diagnostics; this card does not touch it.

### D7 `%limit`'s current/reset are separated, and maximum becomes 4294967295

At TC-113 there was no `%pragma limit`, so `current` and `reset` had the same value. Measured NASM:

```
%pragma limit rep 3
%limit(rep)            → 3
%limit(rep,reset)      → 1000000     ← back to the compile-time default, not the current value
%limit(rep,maximum)    → 4294967295  ← not INT64_MAX
```

Therefore `current` reads the active value, `reset`/`default` both read the compile-time default, and `maximum` becomes `0xffffffff`. `%pragma limit rep 0` means **no cap** (measured `%rep 2` passes), so `%rep`'s check becomes "do not compare when the cap is 0".

### D8 `%!` may be followed by a quoted string; there is no `{}` form

Manual 5.7.13 mentions "when the variable name contains non-identifier characters it must be written as a quoted string", pointing to 5.14.2. Measured: both `%!"TATUM.X"` and `%!'TATUM.X'` are parsed as variable names, while `%!{TATUM.X}` is **output verbatim** and then errors at the expression layer—3.02 has no brace form. So this card lands "`%!` + quoted string", and corrects the `%!{...}` wording in the roadmap/comparison report.

### D9 New diagnostic codes

| Code | Level | Meaning |
| --- | --- | --- |
| `PP086` | error | `%line`'s line number is not a decimal integer |
| `PP087` | error | `%iffile`/`%isnfile`'s argument is not a quoted string |
| `PP088` | error | `%pragma limit`'s value is not a decimal integer |
| `PP089` | warning | `%iffile`/`%isfile`'s extra arguments are ignored |

## 3. Consequences

- In section 5.7 `ifdirective`/`iffile`, 5.12 `note`, 5.13's three `pragma` lines, and 5.14 `line-directive`, **7 cases** turn `same`; `ifusable`/`ifusing` are left to TC-117.
- Macro matrix 155 cases 117 same / 13 diff / 24 gap / 1 nasm_err → **161 cases 129 same / 13 diff / 17 gap / 2 nasm_err**, with 6 new cases pinning conventions (`ifdirective-bare`, `iffile-quotes`, `pragma-limit-enforced`, `pragma-limit-zero`, `pragma-unknown`, `line-inc-name`).
- `%limit(rep,maximum)` changes from `INT64_MAX` to `4294967295`: this is the **only** visible behavior change, and the direction is toward NASM.
- Risk: the name table and the dispatch chain will drift (the two tables are synced by hand). Mitigation: the `%ifdirective` unit tests pin one case per name class, and the report records the sync sources of the two tables.
