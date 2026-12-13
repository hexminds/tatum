---
title: "Standard macros (`__?…?__` builtin macro family, `struc NAME, base`, `alignb`, `sectalign`)"
adr_id: ADR-0080
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0080 Standard macros

- **Status**: Accepted (funnyddq 2026-11-23 chose **TC-116 standard macros** from the "next card" options; the criterion follows ADR-0074's "byte-identical to nasm 3.02")
- **Date**: 2026-11-23 (TC-116)
- **Impact**: `src/preproc.c` (builtin macro family and `section` tracking), `src/macro.h` (`Macro.stdmac`), `src/lang_asm.c` (`struc` second argument, `alignb`, `sectalign`), `src/diag_codes.def` (`AS248`)
- **Related**: ADR-0074 (NASM dialect criterion, the `struc` family), ADR-0078 (the wording of capability builtin answers), ADR-0054 (evidence-level hierarchy), ADR-0056 (diagnostic codes)

## 1. Background

`nasm_macro_matrix` 6.x has 17 cases, only 1 `same`: all 13 `__?…?__` builtin macros are missing (`%ifdef` is false, one byte short on one side), plus 3 `gap` entries (`struc NAME, base`, `alignb`, `sectalign`). This is the **only whole section in P16 that is all `diff`**—`diff` is more dangerous than `gap` because it happens silently to the user.

The description when the card was filed (`docs/comparison/nasm-macro-gap-2026-11.md` §5.7) listed only 13 names; measurement for this card confirmed there are actually **24** (the 13 plus `DATE_NUM`, `TIME_NUM`, `POSIX_TIME`, the 4 UTC variants, `PTR`, `LIST_OPTIONS_DEFAULT`, `NASM_MINOR`/`SUBMINOR`/`PATCHLEVEL`/`VERSION_ID`); `__?DEBUG_FORMAT?__`, `__?NASM_SNAPSHOT?__` and `__?ENDIAN?__` are **also undefined in 3.02 itself**, so they are not added.

## 2. Measured facts (nasm 3.02)

All commands were run under `temp/tc115/`; `nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`.

### 2.1 Values, types and "whether it can go straight into `db`"

| Macro | Value (example) | Token shape |
| --- | --- | --- |
| `__?FILE?__` | `'b2.asm'` | **quoted string** (single quotes); `db` emits the filename bytes |
| `__?LINE?__` | current line number | numeric |
| `__?BITS?__` | 16 / 32 / 64 | numeric |
| `__?PTR?__` | `word` / `dword` / `qword` | **bare identifier**, `db __?PTR?__` emits nothing |
| `__?PASS?__` | 1 (prepare pass) / 2 (final pass) / 3 (`-E`) / 0 (`-M`) | numeric |
| `__?OUTPUT_FORMAT?__` | `bin` | **bare identifier** (not a quoted string! `db __?OUTPUT_FORMAT?__` reports `symbol 'bin' not defined`) |
| `__?SECT?__` | `[section .text]` | **directive token sequence**, not a string |
| `__?DEFAULT?__` | `abs,fs:abs,gs:abs,nobnd` | token sequence |
| `__?LIST_OPTIONS?__` | `''` | empty quoted string |
| `__?LIST_OPTIONS_DEFAULT?__` | `''` | empty quoted string |
| `__?NASM_LIMITS?__` | `'passes','stalled-passes',…` | comma-separated **quoted-string** sequence (9 of them) |
| `__?NASM_VER?__` | `"3.02"` | quoted string (double quotes) |
| `__?NASM_MAJOR?__` | 3 | numeric |
| `__?NASM_MINOR?__` | 2 | numeric |
| `__?NASM_SUBMINOR?__` | 0 | numeric |
| `__?NASM_PATCHLEVEL?__` | 0 | numeric |
| `__?NASM_VERSION_ID?__` | 0x03020000 | numeric |
| `__?DATE?__` | `"2026-11-23"` | quoted string (double quotes), local time |
| `__?DATE_NUM?__` | 20261123 | numeric (`YYYYMMDD`) |
| `__?TIME?__` | `"17:12:38"` | quoted string, local time |
| `__?TIME_NUM?__` | 171238 | numeric (`HHMMSS`, **not** a count of seconds) |
| `__?POSIX_TIME?__` | 1795425158 | numeric (epoch seconds) |
| `__?UTC_DATE?__` and 3 more | same as above, UTC | same as above |

- `__?PASS?__` under `-f bin` has final-pass value **2** (not 1); under `-E` it is 3.
- `__?TIME_NUM?__` = `HH*10000 + MM*100 + SS`. Guessing either "seconds" or "`HHMMSS` as decimal" is wrong; only measurement works (`17:12:38` → 171238).
- **`SOURCE_DATE_EPOCH` has no effect**: `SOURCE_DATE_EPOCH=1000000000 nasm` still yields today's date, so Tatum does not implement reproducible time (doing so would differ from NASM).

### 2.2 `__?LINE?__` inside a macro body is the **definition-site** line number

```
%macro m 0
db __?LINE?__     ; line 3
%endmacro
db __?LINE?__     ; line 5 → 5
m                 ; line 6 → expands to 3
```

`__?LINE?__` and Tatum's existing `__LINE__` are **two distinct semantics**: `__LINE__` takes the call-site line number (`pp->cur_line`), while `__?LINE?__` takes the source line the token sits on. The two cannot share one builtin.

### 2.3 `__?BITS?__` is always 16 under `-E`

`-E` only runs the preprocessor; `[bits 32]` is not "executed", so `globl.bits` stays 16:

```
bits 32
db __?BITS?__      ; nasm -E → 16; nasm -f bin → 32
```

Tatum's preprocessor **always** tracks `[bits]` (`track_bits()`, used by `%selbits()`, ADR-0077 D7), so Tatum's `-E` reports 32. Under `-f bin` the two agree—the criterion is bytes and is unaffected; the `-E` text difference is recorded as a known deviation.

### 2.4 `__?SECT?__` is updated only by the **bare** `section` macro

In standard.mac, `section`/`segment`/`absolute` are all macros, and the macro body does `%define
__?SECT?__ [section %1]`; **the bracket form `[section .rodata]` does not update it**:

```
%ifidn __?SECT?__, [section .text]   ; initially true
section .data
%ifidn __?SECT?__, [section .data]   ; true
[section .rodata]
%ifidn __?SECT?__, [section .rodata] ; false—still .data
```

### 2.5 The rest

- `alignb N` = `resb` padding (filled with 0); `db 1 / alignb 4 / db 2` → `01 00 00 00 02`.
- `sectalign 3` / `sectalign 0` → `error: segment alignment '3' is not power of
  two`; `sectalign on|off` is eaten by the macro; under single-section `-f bin`, `sectalign 16` does not change bytes.
- `struc pt, -40` → `[absolute -40]` + `pt:`; `.x resd 1`/`.y resd 1` → `pt`/`pt.x` = -40, `pt.y` = -36, `pt_size` = 8.

## 3. Decision

### D1 `__?…?__` is always implemented as a **no-argument builtin macro**, alongside `__FILE__`

Reuse `MacroKind = MK_BUILTIN` and add `Macro.stdmac` (borrowing a static name) to tell which one it is. Existing mechanisms such as `%ifdef`/`%undef`/`%aliases` then hold **automatically** without special-casing in conditional evaluation. Names are **case-sensitive** (measured: `%ifdef __?file?__` is false).

### D2 `__?LINE?__` and `__LINE__` are implemented separately

`__?LINE?__` takes **the line number carried by the token** (`calltok->line`); macro-body tokens keep the definition-site line (`tok_clone` already preserves it). `__LINE?__` does not reuse `BUILTIN_LINE`.

### D3 The version family reports the **dialect compatibility level 3.02**, not Tatum's own version

`__?NASM_VER?__` = `"3.02"`, `MAJOR` = 3, `MINOR` = 2, `SUBMINOR` = 0, `PATCHLEVEL` = 0, `VERSION_ID` = 0x03020000.

Rationale: real source code uses `__?NASM_MAJOR?__` to **choose branches** (`%if __?NASM_MAJOR?__ >= 2`). Reporting Tatum's own 0 would make such source silently take the old branch and produce bytes different from NASM—exactly the failure mode this project fears most; reporting 3.02 either agrees or **fails loudly** when an unimplemented feature is used. This does not contradict ADR-0078 D2 (`%ifdirective` answers "what this implementation can do"): that question is "does this directive exist", this one is "under which dialect version to interpret".

Tatum's own version is still given by `--version`.

### D4 `__?NASM_LIMITS?__` reports **Tatum's own** limit names

`'rep','macro-levels','include'`—**the same source** as `%limit`'s `PP_LIMITS[]`, not a copy of NASM's nine names. Copying them would make `%limit('passes')` answer 0 (a capability lie), the opposite of D3's "fail loudly".

### D5 `__?SECT?__` is updated only by a **bare** `section NAME`, defaulting to `[section .text]`

Equivalent to NASM's macro implementation, including the quirk that `[section x]` does not update it. Tatum has no `segment`/`absolute` directive, so `section` is the only update source. Tatum's `section` is a real directive (not a macro), with the tracking point in the preprocessor (next to `track_bits()`).

### D6 `struc NAME, base`: the second argument is an expression, defaulting to 0

`struc NAME` / `struc NAME, <expr>` are accepted; `struc NAME <expr>` (no comma) is still rejected. Member offset = `base + accumulated`, `NAME_size` = `off - base`; `istruc`/`at` use the existing `istruc_base` (it takes `NAME`'s value, which already is base). A non-constant second argument reports `AS244`.

### D7 `alignb` and `sectalign` are implemented as "no extra bytes generated"

- `alignb N[, fill]`: the same validation set as `align`, with fill bytes of 0; inside a `struc` context it only advances the absolute offset (equivalent to NASM's `resb` form).
- `sectalign N`: only updates the current section's alignment (**monotonically increasing**); `on`/`off` just toggle a flag. Under single-section `-f bin` it does not change bytes; multi-section alignment padding is still not done (a `diff` already registered in `docs/comparison`) and is out of scope for this card.
- An illegal alignment (not a power of two) reports the new code `AS248`, with NASM's wording `segment alignment 'N' is not power of two`.

### D8 Diagnostic code `AS248`

| Code | Level | Meaning |
| --- | --- | --- |
| `AS248` | error | the alignment value of `sectalign` is not a power of two (including missing/non-constant) |

`alignb` reuses `align`'s `AS132`–`AS135` (it is align's zero-fill form; "align" in the wording is unambiguous).

## 4. Consequences

- All 13 `diff` and 3 `gap` entries in 6.x turn `same`; the matrix goes **172 cases 146/13/11/2 → 176 cases 166 same / 0 diff / 8 gap / 2 nasm_err** (4 new criterion-pinning cases)—**diff is cleared**, leaving only 5.7's two `%ifusable` cases and 7.x's six macro-package cases (all under TC-117).
- Known deviations (all recorded in `docs/macro-system.md` and the comparison report):
  1. Under `-E`, `__?BITS?__`/`__?PTR?__` reflect `[bits]`, while NASM is always 16;
  2. `__?FILE?__` uses a backtick string (`db` bytes identical, `%defstr` text differs);
  3. Tatum does not support `[default]`, so `__?DEFAULT?__` is always the default string;
  4. `__?NASM_VER?__` is the dialect compatibility level, not Tatum's own version;
  5. `struct`'s `align` (not `alignb`) does not also `sectalign` as NASM does, and multi-section `-f bin` alignment padding is still undone.
- One new diagnostic code → total 472 → 473.
