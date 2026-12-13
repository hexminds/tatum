---
title: Accepting untyped `global`/`extern` under NASM `-f bin`
adr_id: ADR-0086
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0086 Accepting untyped `global`/`extern` under NASM `-f bin`

- **Status**: Accepted (2026-11-24; after TC-121 closed, `global sym` under `-f bin` followed per ADR-0074 §4.2's priority)
- **Date**: 2026-11-24 (TC-122)
- **Impact**: `src/lang_asm.c`, `src/diag_codes.def`, `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c` and docs.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0054 (evidence levels), ADR-0033 (symbol order and global application), ADR-0003 (artifacts produced by scripts)

## 1. Background

`nasm_syntax_matrix`'s `rel-address` is still `gap:`:

```asm
bits 64
section .text
global f
f:
    mov rax, [rel f]
```

Tatum always reports `AS155` (requires an object format) for `global` under `-f bin`. NASM 3.02's bin backend instead accepts **untyped** `global`/`extern` declarations, just recording them in the map file's label table without producing any bytes; only typed suffixes (`:function` / `:data` / `:global`) error. So this `gap` contains both "Tatum is too strict" and "there should have been no byte difference at all", and is scheduled into P16 per ADR-0074 §4.2.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 compiled on Jun 28 2026; `nasm -f bin` read back byte by byte.
- Source: `bin_deflabel()` in `output/outbin.c`—`special != NULL` reports `binary format does not support any special symbol types`; `..name` (except `..@`) reports `unrecognised special symbol`; `is_global == 2` reports common variables unsupported; everything else only records the label in the map file's label table.
- 13 local probes cover single symbol, multiple symbols, undefined symbols, empty list, extern and various typed forms.

### 2.2 Byte-level samples (`-f bin`)

| Source | NASM 3.02 result |
| --- | --- |
| `global foo` + `foo: db 1` | `01` |
| `global foo, bar` + `foo: db 1` / `bar: db 2` | `01 02` |
| `global foo` + `db 1` (undefined symbol) | `01` |
| `global` (empty arguments) | accepted, no bytes |
| `global foo:` | accepted, no bytes |
| `extern foo` + `db 1` | `01` |
| `global foo:function` (without defining `foo`) | accepted, no bytes |
| `global foo:function` + `foo: db 1` | error `binary format does not support any special symbol types`, with the position on the `foo:` line |
| `global foo:data` / `:global` / `:function 1` + symbol definition | same as above |

In NASM, a typed `global` sets a `special` state attached to the subsequent label definition rather than erroring at the declaration: `bin_deflabel()` only gets `special != NULL` when the label is actually defined.


## 3. Decision

- **D1 Scope**: relax only under `--syntax=nasm` **and** `format == bin`; the default Tatum dialect still reports `AS155` (ADR-0074 D3's default-dialect boundary). The existing path for object formats (elf64/win64/macho64/elf32/win32/macho32) is completely untouched.
- **D2 Accepted range**: `global` / `extern` followed by 0..N comma-separated **bare symbol names**, with no declaration registration, no bytes produced, and no effect on symbol order or listing stats (bin has no exported symbol table anyway). `merge_local_refs()` still attributes `.name` to the current base first, keeping the same name criterion as the object-format path.
- **D3 Typed forms**: at the declaration site, reject the "tokens after `:`" forms (`:function` / `:data` / `:global` / `:function 1`) with the new code `AS253` (`binary output format does not support special symbol types`). This differs from NASM's error position (it errors at the symbol definition), but **any source NASM rejects, Tatum also rejects**, with no silently wrong bytes. The cost is that a source that "declares a type but never defines the symbol" is accepted by NASM but rejected by Tatum—registered as a `gap` (ADR-0074 §4.2's criterion), not pretended to be supported. **`global foo:`'s trailing empty colon is accepted as NASM does**: in the source, `special == NULL` suffices, and the trailing colon does not constitute a type; the precise criterion is "tokens after `:`".
- **D4 Special names**: `..name` (starting with two dots and with a third character other than `@`) reports `AS253` as NASM does; `..@N.name` (a local-reference merge product) is unaffected. The Tatum default dialect already does not accept such names, so no extra gating is needed.
- **D5 Typed declarations in object formats**: NASM accepts `global foo:function` under object formats while Tatum still reports `AS156`—this is **another** gap already registered in ADR-0074 §4.2, not changed by this card, to avoid mixing two things.
- **D6 Diagnostics**: add `AS253`; the wording and call sites of `AS155` / `AS156` are unchanged. The new code is regenerated into the table and docs by `gen_diag_codes.py`, adding only, not changing.
- **D7 Criterion**: `rel-address` turns from `gap` to `same`; add positive cases for single symbol, multiple symbols, undefined, empty arguments, `extern` and negative cases for typed forms (`nasm_err`); corpus and macro matrix do not regress.

## 4. Alternatives

- **A Accept it under bin in both dialects**: changes the Tatum default dialect's language-visible behavior and overturns ADR-0074 D3's boundary; rejected.
- **B Treat it as a no-op without even validating syntax**: that would silently swallow `global foo:function` under bin while NASM explicitly errors—a "silent difference" compatibility gap, the most dangerous kind; rejected.
- **C Also fill the object format's typed declarations along the way**: mixes it into one card with ADR-0074 §4.2's separate gap, doubling the evidence and verification surface; rejected, to be opened as its own card.
- **D Have `global` register into the symbol table under bin**: bin has no exported symbol table; it would only add state and possibly change listing-stat criteria; rejected.

## 5. Negative consequences

- `asm_global_extern()` gains a bin branch; `AS253` and the existing `AS156` overlap in the "typed" semantics, and maintainers must use the ADR to distinguish "bin has no special symbol types" from "the object format's declaration syntax is wrong".
- Empty `global` arguments still error in the Tatum default dialect while the nasm dialect accepts them—the `AS155` / no-op difference between dialects must be explicitly pinned in unit tests to avoid being "unified" later.

## 6. Review triggers

- The matrix or corpus shows a `diff:` for typed `global` under `-f bin` (both sides pass but bytes differ) → immediately check whether D3's criterion has been bypassed.
- A later NASM version adds special symbol type support to the bin backend → reopen D3/D4.
- When the object-format typed `global` gap lands on its own card → re-check whether D5's boundary still holds.

## 7. Risks and verification

- Write the matrix negative case before implementing: `global-type` is registered as `nasm_err`, and the new implementation must still make Tatum reject it (only switching to `AS253`), never become silent acceptance.
- After `rel-address` turns from `gap` to `same`, confirm `[rel f]`'s bytes are unchanged—this card only relaxes declarations, not addressing.
- Regression: Debug/Release CTest, tests/unit_tests.py, the three NASM criterion scripts and the seven documentation gates all green.
