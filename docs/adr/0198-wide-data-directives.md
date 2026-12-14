---
title: "Wide data directives dt/do/dy/dz and the reserve directives rest/reso/resy/resz"
adr_id: ADR-0198
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0198 Wide data directives and reserve directives

- **Status**: Accepted (2026-12-03 the user confirmed the "narrow: res* + strings" option)
- **Date**: 2026-12-03
- **Impact**: `src/lang_asm.c`, `src/lang_asm_data.c`,
  `src/lang_asm_internal.h`, `src/preproc_cond.c`, `src/diag_codes.def`,
  `docs/syntax-v0.1.md`, `docs/diagnostics.md` (generated), `tests/`, `docs/`
- **Related**: ADR-0078 (`%ifdirective` name table), ADR-0168 (empty data
  declarations), ADR-0031 D6 (section alignment follows content), ADR-0074 (NASM
  dialect criterion), INV-01/03/04/08, census report §4 "data-width directives"

## 1. Background

The census listed `reso/rest/resy/resz` as 4 data-width gaps; `dt/do/dy/dz` had accepted only
the empty spelling (0 bytes) since ADR-0168 D1, and fell to `AS121` when given an operand. The
first draft of TC-279 assumed that the four wide data directives accept integers and truncate
by width, but the item-by-item measurement of NASM 3.02 on 2026-12-03 came out differently:

| Source | NASM 3.02 | Bytes / diagnostic |
| --- | --- | --- |
| `dt 1` / `dt -1` / `dt $` | rejected | `integer supplied as 80-bit data` |
| `do 1` | rejected | `integer supplied as 128-bit data` |
| `dy 1` / `dz 1` | rejected | `integer supplied as 256/512-bit data` |
| `dt 1.0` | accepted | `00 00 00 00 00 00 00 80 ff 3f` |
| `do 1.0` | accepted | 16 bytes of binary 128-bit float |
| `dy 1.0` / `dz 1.0` | rejected | `no 256/512-bit floating-point format supported` |
| `dt 'abc'` | accepted | `61 62 63` + 7 zeros |
| `do 'abc'` | accepted | `61 62 63` + 13 zeros |
| `rest 3` / `reso 2` | accepted | 30 / 32 zeros |
| `resy 1` / `resz 1` | accepted | 32 / 64 zeros |

The key facts: these four wide data directives **do not accept integers**; `dy/dz` have **no floating-point format**
and accept only strings; the 80/128-bit float initialisers of `dt/do` are the only capability not yet covered.

## 2. Decision

### D1 `rest/reso/resy/resz` share the reserve path with `resb`

`res_width` is extended to 10/16/32/64 and `is_res_directive` is synced, and dispatch
keeps going through `asm_res`, so counting, negative values, overflow, `nobits` and struc
absolute-offset semantics are exactly those of `resb/resw/resd/resq`. An empty count still
reports `AS128` (NASM reports `invalid combination of opcode and operands`; both sides reject).

### D2 `dt/do/dy/dz` keep the empty spelling at 0 bytes

Following ADR-0168 D1: no operand succeeds directly, writing no byte, not raising
`max_align` and not setting `seen_stmt`. Only a non-empty spelling enters `asm_data`.

### D3 Strings are zero-padded to the element width

Reuse the existing string path of `asm_data`: the quoted token is decoded and written byte by byte,
and when the width is > 1 it is zero-padded to a multiple of the element width; an empty string
produces no byte. The same rule applies to `dt/do/dy/dz` (`dt 'abc'` is 10 bytes, `do 'abc'` is 16).

### D4 Integer initialisers are rejected (`AS275`)

When the width is > 8, a non-float operand is first evaluated through the existing expression path: undefined
symbols are still reported by `asm_eval` with the existing diagnostic; once evaluation succeeds **no byte
is written** and the new code `AS275` is reported (the Tatum wording of `integer supplied as N-bit data`).
This matches NASM's rejection surface and avoids emitting bytes for source that NASM does not accept.

### D5 `dt/do` float initialisers are registered as a gap (`AS276`)

`dt/do` need 80/128-bit float bit patterns. The existing `eval_float_bits`
covers only 1/2/4/8 bytes; approximating with `strtod` or `long double` would
produce silent byte differences from NASM in the low bits, and on Windows `long
double` has only 53 bits of precision, violating INV-08. Therefore this round:

- `dt 1.0` / `do 1.0` report `AS276`, write no byte, and are registered as a known gap;
- `dy 1.0` / `dz 1.0` likewise report `AS276` (NASM
  itself has no 256/512-bit float format either);
- arbitrary-precision decimal → 80/128-bit conversion gets its own ADR/TC.

(2026-12-03 addendum: ADR-0199 / TC-281 already closed this gap — a new `src/lang_wide_float.c`
performs the decimal/hex → 80/128-bit conversion exactly, and the float initialisers
of `dt/do` are byte-identical to NASM 3.02; the floats of `dy/dz` still report
`AS276` per this item. The integer rejection surface of this item is unchanged.)

### D6 Section alignment takes the largest power-of-two factor of the element width

ADR-0031 D6's "element width is the natural alignment" would give `sh_addralign = 10`
for the 10-byte `dt`, while the ELF spec requires that field to be 0, 1 or a power of
two. The implementation changes to `width & -width`: `dt` yields 2, `do/dy/dz` yield
16/32/64, and the existing `db/dw/dd/dq` are unchanged. Flat binary bytes are unaffected.

### D7 `%ifdirective` follows the dispatch chain

`ASM_DIR_NAMES` gains `dt/do/dy/dz/rest/reso/resy/resz`; the `%ifdirective` result of these
8 names changes from 0 to 1. The difference table of ADR-0078 D2 drops that row accordingly.

## 3. Consequences

- The 4 census rows `reso/rest/resy/resz` turn `same`; the empty
  and string spellings of `dt/do/dy/dz` are byte-identical.
- `AS275` and `AS276` are added; `docs/diagnostics.md` is regenerated.
- The float initialisers of `dt/do` remain a gap but are now exposed by a dedicated
  diagnostic instead of falling into the "unknown instruction" ambiguity of `AS121`.
- The `%ifdirective` convention changes for 8 names; the difference table of ADR-0078 shrinks.
- Risk: the `%ifdirective` name table and the `asm_body()` dispatch chain still
  need manual syncing; mitigation follows ADR-0078: add one unit test per new name.

## 4. Rejected options

| Option | Why rejected |
| --- | --- |
| Truncate the integers of `dt/do/dy/dz` by width | Contradicts the NASM 3.02 measurement and would emit bytes for source that is rejected (a silent diff) |
| Generate 80/128-bit with `strtod` / `long double` | Windows precision is only 53 bits, so low bytes such as `dt 0.1` differ from NASM, violating INV-08 |
| Implement arbitrary-precision decimal → 80/128-bit this round | It is a new capability needing separate rounding/overflow/digit tests; the user chose to narrow the scope on 2026-12-03, so it becomes its own task |
| Keep reporting `AS121` for the floats of `dt/do` | `dt` can already handle strings, so masking a concrete gap with "unsupported instruction" would mislead |
| Let `dt`'s `sh_addralign` be 10 | ELF requires alignment to be a power of two; 2 is the largest power of two that divides 10 |

## 5. Verification and risks

- Unit tests: `rest/reso/resy/resz` lengths and all-zero content; `dt/do/dy/dz` string zero-padding;
  integer and float rejection; the empty spelling writing 0 bytes; the 8 `%ifdirective` names.
- NASM syntax matrix: `tc279-*` positive cases `same`, integers
  and `dy/dz` floats `nasm_err`, `dt/do` floats `gap:AS276`.
- Generated-artefact and documentation gates: `gen_diag_codes.py --check`,
  `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`.
- Full Debug / Release ctest.
