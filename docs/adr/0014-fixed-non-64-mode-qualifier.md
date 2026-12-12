---
title: The FIXED spec gains a "non-64-bit" mode qualifier, closing the silent acceptance of segment-register push/pop
adr_id: ADR-0014
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0014 The FIXED spec gains a "non-64-bit" mode qualifier

- **Status**: Accepted (approved by the user on 2026-11-18; implemented the same day under card TC-014)
- **Date**: 2026-11-18
- **Scope**: `tools/gen_insn_tables.py` (`ENC_FIXED_RE` and field emission), `tools/insns.dat` (7 rows), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (mode-qualifier check), `tests/unit/test_lang_asm.c`, `docs/design-insn-tables.md`, `docs/syntax-v0.1.md` §9.7, `docs/guide-add-instruction.md`
- **Related**: BUG-014, ADR-0001 (data-driven, INV-03), ADR-0010 (capability gating precedent)

## 1. Context and problem

Under `bits 64`, all seven of `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/`pop ds` **assemble to a single byte** (`06`/`07`/`0E`/`16`/`17`/`1E`/`1F`), while NASM 3.02 reports `instruction not supported in 64-bit mode` for all seven. In 64-bit mode only `push fs`/`push gs` (`0F A0`/`0F A8`) and the corresponding `pop` forms are legal, and `fs`/`gs` are not yet registered as registers in Tatum (a 16-bit corner, a separate card).

The root cause is the data layer's expressiveness: the encoding string of the `FIXED` spec recognises only three prefixes (`o16`/`o32`/`m64` in `ENC_FIXED_RE`), of which `m64` means "**only** 64-bit mode"; these seven rows need exactly the **opposite** — "legal everywhere except 64-bit". The `GPR` spec has two mode-qualifier fields, `B16`/`B64`, but: `B16` allows only 16-bit, and once `bits 32` lands (G4) `push es` is legal in 32-bit too, so using `B16` writes down a lie that must be fixed later; `B64` means "64-bit only", the wrong direction.

Measured status quo (`bits 64`, 2026-11-18, `temp/build-v2`):

| Source | Tatum | NASM 3.02 |
| --- | --- | --- |
| `push es` / `pop es` | `06` / `07` | reports `instruction not supported in 64-bit mode` |
| `push cs` | `0E` | as above |
| `push ss` / `pop ss` | `16` / `17` | as above |
| `push ds` / `pop ds` | `1E` / `1F` | as above |

## 2. Decision

**D1 (add an `n64` "non-64-bit" qualifier, in the same family as `B16`/`B64`)**: a `FIXED` encoding string may take one more mode prefix, `n64.`, meaning "selectable when `bits != 64`", that is legal in both 16-bit and 32-bit and rejected in 64-bit. The predicate is `bits != 64` rather than "list 16/32" — the latter would need an edit for every additional bit width, while the former is **structural** (64-bit is the only mode in which these seven are illegal).

The data spells it lowercase, `n64.` (for example `FIXED.n64.06`), matching the existing `FIXED.o16`/`FIXED.m64` style — `FIXED` prefixes are always lowercase, and `n64` is only the name used in prose.

**D2 (decide at emission, next to `only64`, not at match time)**: the `FIXED` spec already has a precedent of this kind — `only64` (`CDQE`/`CQO`/`SWAPGS`) is not "choose one of several forms" but "this row is illegal in some mode", so `emit_insn_form` reports `instruction '%s' is only available in 64-bit mode` directly. `n64` is its mirror image and reports `instruction '%s' is not available in 64-bit mode` at the same place.

Why **not** push it into the match phase alongside `b16`/`b64`: those two are "pick one of two shapes of the same operand signature" (the `iw` and `is` of `push imm`) and must be filtered by mode; here there is no competing form, and skipping at match time would make operand matching fall through to other forms and fail, degrading the diagnostic into **misleading** text such as `operand 1 of 'push' must be …`. An illegal mode means "this row cannot be assembled", not "the operand is wrong".

**D3 (change only these 7 rows, add no 64-bit aliases)**: the seven `insns.dat` rows become `FIXED.n64.06` and so on; `push fs`/`pop fs`/`push gs`/`pop gs` are still missing, but because `fs`/`gs` are absent from `regs.dat`, which is unrelated to this change and not filled in by this card.

**D4 (`n64` is available to `FIXED` only for now)**: `B16`/`B64` had to appear in the `GPR` spec because the immediate length of `push imm` varies with mode and the rows must be split; no second spec currently needs "non-64-bit", so the `GPR`/`VEX`/`EVEX` regexes do not accept `n64`. If a need appears later, it is a regex and documentation change only, with no runtime change.

## 3. Rejected alternatives

| Alternative | Verdict | Reason |
| --- | --- | --- |
| (A) Express "non-64-bit" with the existing `B16` | Rejected | Once `bits 32` lands, `push es` is legal in 32-bit mode and `B16` would reject a legal spelling; that is debt that must be paid later |
| (B) Hard-code a byte table in `enc_fixed_form` (`06`/`07`/… error in 64-bit) | Rejected | Violates INV-03 / ADR-0001: whether an instruction is available must be expressed by the data tables; a new instruction would also require C changes |
| (C) Rewrite the seven rows as fixed-register forms such as `GPR.n64.06/f es` | Rejected | Would require type words for `es`/`cs`/`ss`/`ds` and letting `/f` accept segment registers — a wider change than adding a prefix; and `FIXED` is precisely the home of "opcode built in, no ModRM" forms |
| (D) Error without gating (say "unsupported" uniformly when matching fails) | Rejected | Nothing is expressed in the data layer, so the error would have to come from special-casing code — equivalent to (B) |
| (E) Add `fs`/`gs` in the same pass | Rejected | That requires extending the segment-register set in `regs.dat` and `cpu` gating (a 386 prefix), a different class of change split out under "one card, one module" |
| (F) Put the check in the match phase (skip the form as `b16`/`b64` do) | Rejected | `b16`/`b64` mean "which shape of the same signature", `n64` means "this row is illegal"; skipping would degrade the diagnostic to "wrong operand type", see D2 |

## 4. Impact and compatibility

- `bits 64`: the seven go from "assembled to a single byte" to `instruction 'push' is not available in 64-bit mode` (exact text per measurement in the card).
- `bits 16`: zero byte change (`FIXED.n64.06` and `FIXED.06` are equivalent in 16-bit mode).
- `bits 32`: **not available today** (`bits 32` reports unimplemented); once it lands the seven are naturally allowed, and the assertion is added in the G4 card — this card does not claim "32-bit supported".
- Generated artifacts: `InsnForm` gains one `unsigned char n64;` field, and the generator and `src/lang_insn_tables.h` are regenerated together; `check_insn_tables.py` gains one legal and one illegal sample (`FIXED.n64.06` legal, `GPR.n64.…` illegal).
- Diagnostics: no new text (reusing the existing "match failed" path), but the **affected input** goes from silent to an error, which is language-visible behaviour.

## 5. Verification criteria

1. `test_lang_asm`: 7 negative cases (`bits 64`) + 7 positive cases (`bits 16`, bytes `06`/`07`/`0E`/`16`/`17`/`1E`/`1F`), plus a lock that `push fs`/`push gs` under `bits 64` still report `undefined symbol` (not this gap).
2. Cross-check matrix `nasm_diff_8086`: all cases are `bits 16` and should show zero change (299 cases, `mismatch` 0); no `bits 64` cases are added — the matrix is scoped to the 8086 side by design.
3. `check_insn_tables.py`: the header matches after regeneration; the `gen_insn_tables.py` diff contains only the new field and the seven prefixed rows.
4. Existing `bits 64` Goldens and assertions show zero change (these seven had no Golden coverage before).
5. Full Debug/Release ctest; the four documentation gates; one `+0.1` pass over the controlled documents.

## 6. Implementation order

1. Generator: add the `n64` branch to `ENC_FIXED_RE`, add the field to `InsnForm`, emit it.
2. Add the `n64.` prefix to the seven `insns.dat` rows → regenerate → `check_insn_tables.py`.
3. `lang_asm.c`: add one branch to the mode-qualifier check.
4. Tests and documents; the card is TC-014.
