---
title: "`moffs` absolute addresses accept symbolic offsets (amending ADR-0012 D5)"
adr_id: ADR-0016
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0016 `moffs` absolute addresses accept symbolic offsets

- **Status**: Accepted (approved by the user on 2026-11-18; implemented the same day under card TC-016)
- **Date**: 2026-11-18
- **Scope**: `src/lang_asm.c` (`match_moffs_desc` and `emit_moffs_form`), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_diff.py`, `docs/syntax-v0.1.md` §9.6
- **Related**: ADR-0012 D5 (amended here), ADR-0012 rejected alternative (G), BUG-016 (the same class of problem for disp16), INV-06

## 1. Context and problem

ADR-0012 D5 rules that the absolute-address forms `A0`–`A3` **accept constant offsets only**: when `[disp]` contains a symbol, `moffs` does not match and the assembler falls back to ModRM. The stated reason was "adding a new relocation type for a 16-bit offset is a separate matter (`R_X86_64_16` and the like), beyond completing the 8086 encodings".

Measured (2026-11-18, `temp/build-v2`, `bits 16` + `org 0x100`):

| Source | Tatum | NASM 3.02 | Difference |
| --- | --- | --- | --- |
| `mov al, [msg]` | `8A 06 00 01` (4B) | `A0 00 01` (3B) | 1 byte |
| `mov ax, [msg]` | `8B 06 00 01` (4B) | `A1 00 01` (3B) | 1 byte |
| `mov [msg], al` | `88 06 00 01` (4B) | `A2 00 01` (3B) | 1 byte |
| `mov [msg], ax` | `89 06 00 01` (4B) | `A3 00 01` (3B) | 1 byte |
| `mov ax, [0x1234]` | `A1 34 12` (3B) | `A1 34 12` (3B) | same |

A constant address takes `moffs`, a symbolic one does not — **every absolute-address site pays one extra byte**. Full ports such as the IBM 5150 BIOS are full of this spelling, and ROM size suffers directly.

D5's reason **does not hold** in the 16-bit case, on three measured grounds:

1. **`bits 16` forces `-f bin`** (`bits 16 requires flat binary output`). Binary output has no relocation section, and symbols have definite values on the second pass, so no relocation type is needed at all. The `R_X86_64_16` D5 worried about has nowhere to land on a 16-bit target.
2. **`moffs`' offset width is fixed**: always 2 bytes in 16-bit mode, independent of the symbol's value, so both passes necessarily agree on length (unlike branch relaxation, which is "short on the first pass, long on the second" and unstable).
3. **`MOFFS` has only the four 16-bit data rows** (`MOFFS.B16.A0`–`A3`), and the row-level `B16` restriction keeps them out of matching entirely under `bits 64`. A 64-bit `mov al, [sym]` measured as ModRM + `R_X86_64_32S` (`8A 04 25 <disp32>`), which this change cannot reach.

## 2. Decision

**D1 (allow symbols, with the mode boundary held by the data rows' `B16` restriction)**: `match_moffs_desc` drops the `op->disp_has_symbol` exclusion; every other condition (no base / no index / no vsib / no rip-relative / has disp) stays. Mode isolation needs no new predicate — it is carried by the `b16` field of the `MOFFS.B16` rows, which are already skipped at match time when `bits != 16`, so the `moffs` form cannot be selected.

**D2 (emission keeps "0 on the first pass, true value and range check on the second")**: `emit_moffs_form` already uses `eval_maybe_symbol()`, which returns 0 for success on `pass == 1` when the expression contains a symbol, fixing the length at 3 bytes; the second pass calls `asm_eval` for the true value and reports the existing text `offset N out of range for the 16-bit absolute address form` when `v < -0x8000 || v > 0xFFFF`. No new branch.

**D3 (the changed failure semantics must be accepted)**: previously "symbol larger than 16 bits" silently fell back to ModRM (one extra byte, but it still assembled); after the change the same spelling errors on the second pass. This is a change **in the right direction**: an 8086 absolute address can only be a 16-bit offset, so exceeding it means the source is wrong, and an error is more useful than quietly switching encodings. This matches how BUG-016 was handled (rejecting negative `disp16` values was the defect then; here a legal spelling is being allowed).

**D4 (the ELF side is untouched)**: 16-bit mode forbids ELF output, so this change touches no `LANG_FMT_ELF64` branch, and the existing 64-bit relocation path is unchanged.

## 3. Rejected alternatives

| Alternative | Verdict | Reason |
| --- | --- | --- |
| (A) Keep D5 and continue falling back to ModRM | Rejected | One extra byte per site, and `A0`–`A3` are the SDM's canonical forms; ROM size is the core metric for an 8086 target |
| (B) Add an ELF relocation type for 16-bit offsets | Rejected | 16-bit mode forces `-f bin`, so there is no ELF output to write; this builds machinery for a problem that does not exist |
| (C) Pick ModRM by constant on the first pass, then upgrade to moffs on the second when a symbol appears | Rejected | Differing lengths between the passes would shift the addresses of every later label — a structural problem; the length must be fixed on the first pass |
| (D) Allow it only when the expression is exactly one symbol, and keep falling back for `[sym+2]` | Rejected | The predicate has no basis: `expr_has_symbol` already covers both shapes, and addition does not change the fact that "the value is determined on the second pass" |

## 4. Impact and compatibility

- **`bits 16`**: the four spellings `mov al/ax, [sym]` and `mov [sym], al/ax` drop from 4 bytes to 3; constant spellings are unchanged.
- **`bits 64`**: zero change (`MOFFS` has no 64-bit rows; measurement goes through `8A 04 25 disp32` + relocation).
- **Diagnostics**: one new **second-pass-only** path — a symbol value beyond 16 bits changes from a silent fallback to `out of range for the 16-bit absolute address form`.
- **Data layer and generator**: zero change (`insns.dat` and the generator are untouched).
- **Cross-check matrix**: if any of the 299 `nasm_diff_8086` cases use "symbolic address + `mov al/ax`", their `same` verdict changes from "bytes differ" to matching; this must be checked and samples added.

## 5. Verification criteria

1. **Positive**: `bits 16` + `org 0x100`, asserting byte for byte the four spellings after `msg: db 1` — `A0 00 01` / `A1 00 01` / `A2 00 01` / `A3 00 01`; matching NASM 3.02.
2. **Segment override combination**: `mov al, es:[msg]` → `26 A0 00 01` (the prefix precedes `moffs`).
3. **Range**: an out-of-range spelling near `bits 16` + `org 0xFFFF` reports the existing text; it works the same under `cpu 8086` (`A0`–`A3` are native 8086 forms, with no capability gating).
4. **Regression**: 64-bit `mov al, [sym]` bytes are unchanged (currently `8A 04 25 <disp32>` + relocation); existing Goldens stay green.
5. **Cross-check**: `nasm_diff_8086` fully green with the `len` class held at 0; `iced_check_8086` read-back of `A0`–`A3` recovers the spelling the source used.

## 6. Implementation order

1. `lang_asm.c`: delete one condition in `match_moffs_desc`; reword the `emit_moffs_form` comment to "symbols read as 0 on the first pass and take their true value on the second".
2. Unit tests: byte assertions for the four spellings + the segment override combination + out of range + zero change in 64-bit.
3. Cross-check and documents: add samples to `nasm_diff.py`, and rewrite the `moffs` entry in `syntax-v0.1.md` §9.6 (removing the "falls back when symbolic" wording).
