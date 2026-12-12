---
title: "Pre-existing encoding/listing cleanups (xchg short form, les explicit width, listing seg:off)"
adr_id: ADR-0030
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0030 Pre-existing encoding/listing cleanups

- **Status**: Accepted (the user picked "miscellaneous small cleanups" from the "next steps" card on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `tools/insns.dat` (the two `xchg` rows), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (`mfarld` width check), listing rendering (`seg:off` format), `tests/unit/test_lang_asm.c`, `tests/golden/expected/*`, `docs/syntax-v0.1.md` §9.7, `docs/requirements.md` (FR-79), `docs/traceability.md`, `docs/design-insn-tables.md`, `development-{status,log}`, `plan/roadmap`
- **Prerequisites**: `docs/plan/roadmap.md` §11 (batch process), `docs/syntax-v0.1.md` §9.7 (deliberate-deviation list), ADR-0025 (short-form selection precedent)

## 1. Background and problem

`development-status.md` had long carried a batch of **logged but unscheduled** small issues in its "open items" list. The user chose to clear them on 2026-11-19. After measuring each one against a Release build and NASM 3.02, the four turned out to be quite different in kind:

| Symptom | Measured | Nature |
| --- | --- | --- |
| `xchg rax, rbx` | Tatum `48 87 D8`, NASM `48 93` | **Real length difference** (3 bytes vs 2 bytes) |
| `les eax, dword [eax]` | Tatum reports `operand size mismatch`, NASM encodes `C4 00` | **Missing spelling** (explicit width rejected) |
| `xchg al, bl` | Tatum `86 D8`, NASM `86 C3` | Equivalent encoding, **same length** |
| `rep movsw` (`bits 32`) | Tatum `F3 66 A5`, NASM `66 F3 A5` | Equivalent prefix order, **same length** |
| Listing `seg:off` | `0x1234: 0x5678` (one extra space after the colon) | Purely cosmetic |

## 2. Decision

### D1 Do: the short form of `xchg r64, rN` (`REX.W + 90+r`)

`90+r` is `xchg eAX, rN`; adding `REX.W` in long mode gives the 64-bit form (`xchg rax, rbx` = `48 93`). The data table only had four rows — `gpr16,ax`/`ax,gpr16` and `gpr32,eax`/`eax,gpr32` — with no 64-bit short form, so it fell back to `87 /r` (3 bytes). Adding the two rows `gpr64,rax` / `rax,gpr64` leaves the predicate untouched (still "one operand must be the accumulator"). **This is a real 1-byte saving**, on the same line as ADR-0025's short-form selection.

### D2 Do: `les`/`lds` accept an explicit width word

`mfarld` (the source of `les`/`lds`) currently records the width as **fixed** 2 and rejects an explicit width word, while NASM accepts `les eax, dword [eax]`. This repo's stated preference is "explicit over implicit" (writing the width word is the recommended style), so rejecting it here is self-contradictory.

The rule: an explicit width word **must agree with the destination register's width** (both denote the far pointer's offset size) — `les eax, dword [eax]` is valid, `les ax, dword [eax]` reports `operand size mismatch`. The check lives at the emit site, which sees both the destination width and the source operand; the match phase looks at one operand at a time and cannot judge agreement.

### D3 Don't: the register direction of `xchg` (`86 D8` vs `86 C3`)

Both are legal encodings of `xchg al, bl`, **the same length and the same meaning**, and iced decodes them identically. Switching to NASM's direction would touch the field assignment of **every** `xchg reg, reg` (row order or an emit-site swap) for nothing but a matching bit. Keeping the deviation on "simplicity first" grounds; it is already logged in `syntax` §9.7.

### D4 Don't: the prefix order of `rep` versus `66`/`67`

`F3 66 A5` and `66 F3 A5` are both legal encodings with identical meaning. Making `66` precede `F3` would require hoisting the size-prefix decision out of the individual emit sites (`emit_gpr_form`, `enc_desc_rm`, `enc_in_out`, …) **up to statement level**, tangled with `body_shift`'s relocation adjustment — surgery on the prefix skeleton for a byte order that is just as valid. Not doing it.

### D5 Do: drop the space after the colon in the listing's `seg:off`

`0x1234: 0x5678` → `0x1234:0x5678`. Purely cosmetic, but it is the only place in the listing that disagrees with the usual spelling (`seg:off`).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Make every `xchg reg, reg` put the first operand in the reg field | Equivalent encodings; touching every direction bit for identical bytes |
| Reorder the `rep` prefix | Would mean restructuring prefix emission and `body_shift` for zero semantic gain |
| Change `mfarld` to `F_MEM_MODE` (width follows the mode) | The width of `les`/`lds` is set by the **destination register**, not by the mode (`les ax, [eax]` in `bits 32` is still m16:16), so making it mode-driven would judge wrongly |
| Also use `xchg`'s 64-bit short form in `bits 32` | `bits 32` has no `r64`; the mode check inside the `gpr64` type word already blocks it, so no extra gating is needed |

## 4. Consequences

**Positive**

- One real length difference gone (`xchg rax, rbx` 3 → 2 bytes);
- Explicit width works again on `les`/`lds`, consistent with "explicit over implicit";
- Listing formatting is uniform;
- The deviation list shrinks by two entries (one fixed, two now state their reason).

**Negative**

- The `insns.dat` change triggers regeneration and a full cross-check (form count +2);
- One listing golden file needs editing (the `seg:off` line);
- The `rep` and `xchg` direction entries are now **justified deviations** rather than TODOs.

## 5. Not covered

- `rep` prefix order (D4).
- `xchg` reg-reg direction (D3).
- Listing statistics (per-section byte counts, instruction counts) — still an optional enhancement, unscheduled.
- Marking macro-expanded statements as "from a macro".

## 6. References

- `tools/insns.dat`: the four `xchg` rows (the `90/o` short form and `/s`, `/r` on `86`/`87`), `les gprW,mfarld`.
- `tools/gen_insn_tables.py`: the `mfarld` type word (`F_MEM_ONLY | F_NOSHARE |
  F_FAR_OK`, `mem_w = 2`).
- `src/lang_asm.c`: `encode_insn`'s prefix group (`rep/lock` → segment override → `0x67` → `0x66`/REX inside the instruction body) and `body_shift`.
- The deviation entries in `docs/syntax-v0.1.md` §9.7.
- The user picking "miscellaneous small cleanups" from the "next steps" card on 2026-11-19.
