---
title: "8086 target completeness: short encodings, 0F gating and long-branch expansion"
adr_id: ADR-0012
version: 0.10
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0012 8086 target completeness: short encodings, 0F gating and long-branch expansion

- **Status**: Accepted (approved 2026-11-18; TC-009 and TC-010 both implemented and completed the same day)
- **Date**: 2026-11-18
- **Scope**: `tools/insns.dat`, `tools/gen_insn_tables.py`, `src/lang_asm.c`, `src/lang_insn_tables.h` (generated), `tests/unit/test_lang_asm.c`, `tests/golden/`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md` §8
- **Related**: ADR-0001 (three-layer boundary), ADR-0002 (row-order first match), ADR-0003 (generated artifacts), ADR-0010 (186 gating precedent), G3 and G6 in `docs/plan/roadmap.md` §8

## 1. Context and problem

After the "8086 mnemonic list is closed" (only `esc` remained, and NASM does not accept `esc <imm>` either), this round ran a **form-level** cross-check: 286 representative spellings, `bits 16` + `cpu 8086`, compared byte for byte between Tatum and NASM 3.02 (`temp/bios8086/matrix.py`). Result:

| Category | Count | Meaning |
| --- | --- | --- |
| Identical | 210 | — |
| Different length | 53 | Tatum used a longer but semantically equivalent encoding (missing short form) |
| Same length, different bytes | 1 | `xchg al, bl` as `86 D8` vs `86 C3`; both are legal and equivalent |
| Tatum errors | 7 | 5 are `loop` family targets that genuinely exceed rel8 (NASM truncates silently, Tatum is right to error); 1 is `jmp short` (deliberately unsupported); 1 is `loopz`/`loopnz` missing their aliases |
| NASM errors | 2 | `movzx`/`lgdt` allowed by Tatum under `cpu 8086` |

The 53 length differences hide four classes of problem, and one of them is not "long vs short" but **correctness**:

**(1) All 8086 short encodings are missing (25 length differences).**

| Source | Tatum output | NASM / native 8086 |
| --- | --- | --- |
| `inc ax` / `dec ax` | `FF C0` / `FF C8` | `40` / `48` |
| `xchg ax, bx` (including reversed and `xchg ax, ax`) | `87 D8` / `87 C3` / `87 C0` | `93` / `93` / `90` |
| `mov al/ax, [disp16]` and the reverse, with segment override | `8A/8B/88/89 modrm disp16` | `A0`–`A3` + `disp16` |
| `add/adc/sub/sbb/cmp/and/or/xor al, imm8` | `80 /digit ib` | `04/0C/14/1C/24/2C/34/3C ib` |
| The same `ax, imm16` | `81 /digit iw` | `05/0D/15/1D/25/2D/35/3D iw` |
| `test al/ax, imm` | `F6/F7 /0 ib/iz` | `A8/A9 ib/iw` |

**(2) 386 instructions still assemble under `cpu 8086` (correctness).** The `0F` map was introduced by the 80286 and no such encoding exists on an 8086; but the feature column of the 42 `0F` rows in `insns.dat` is `-`, so under `cpu 8086` `movzx ax, al` (`0F B6 C0`), `lgdt [bx]` (`0F 01 17`) and `cpuid` (`0F A2`) all assemble. NASM reports `no instruction for this cpu level` for the first two under `cpu 8086`.

**(3) Long conditional branches use a 386 encoding (correctness, and exposed by item 2 as well). The 8086/286 have no `Jcc rel16` (`0F 8x`). When a target exceeds rel8, Tatum currently emits `0F 8x` directly; under `cpu 8086` those bytes are not a conditional jump on real hardware. NASM instead expands to "inverted short branch + `jmp rel16`": `je far_l` at +200 becomes `75 03 E9 C8 00` (5 bytes).**

**(4) Three alias gaps**: `loopz`, `loopnz` (= `loope`/`loopne`) and `retn` (= `ret`). NASM accepts all of them; `salc` (`D6`) is an undocumented encoding and is not added; `int 3` as `CD 03` versus `int3` as `CC` are two legal choices, `int3` is already supported, and `int 3` is left alone.

This ADR decides only "what counts as complete for the 8086 target, and in what order to fill it in"; the concrete changes live in TC-009 (short encodings + aliases) and TC-010 (0F gating + long-branch expansion).

## 2. Decision

**D1 (short encodings take precedence, 16-bit mode only)**: in 16-bit mode, wherever the 8086 has a dedicated short encoding, the short form is always preferred; the implementation puts the short-form data rows before the long-form ones (ADR-0002 row-order first match), all of them carrying the `B16` mode restriction, so **`bits 64` bytes do not change**. Three reasons:

- The 8086 short forms are not merely "shorter": `40+r`/`90+r`/`A0`–`A3`/accumulator-immediate forms are the canonical spellings of the 8086 era, and real-mode code (BIOS, boot sectors) depends on them for size; saving 1–3 bytes per site is a real difference inside a 512-byte boot sector.
- In `bits 64`, `40`–`4F` are REX prefixes, and the semantics of `90+r` and `A0`–`A3` also change with the bit width (moffs becomes an 8-byte offset). Restricting to `B16` keeps this decision consistent with the existing G-group boundary ("zero byte change in 64-bit mode") and avoids turning "a 16-bit optimisation" into a 64-bit behaviour change.
- Row-order first match is existing semantics (ADR-0002); no selection algorithm and no priority field are added.

**D2 (`0F` map gated uniformly as 80286)**: when `cpu` does not include `i286`, no form with `map == 1` is selectable, and the diagnostic says "0F-prefix instructions require an 80286". This is a **general rule**, not a per-row annotation; the feature column of the 42 `0F` rows in `insns.dat` is separately annotated by introduction tier (386/486/P6 and so on) to let `cpu 286`/`cpu 386` targets gate precisely (that is G6's proper subject; this ADR only gets the 8086 side right first).

Reason: the `0F` map as a whole does not exist on the 8086, so expressing it as "gate by opcode map" is cheaper and harder to get wrong than repeating a feature on every data row; and outside `0F` there are no 8086-illegal 386 instructions (186-only forms such as `bound`/`enter`/`pusha` were gated in TC-003).

**D3 (expand long conditional branches, do not error)**: when `cpu` does not include `i386`, a `jcc` target beyond rel8 is always expanded to `7x 03 E9 <rel16>` (5 bytes, displacement computed from `jmp`'s own position), matching NASM 3.02. Reasons:

- Erroring would turn "a conditional branch crossing 127 bytes" into a hard failure on the 8086 target, yet that shape is common in real-mode code (NASM expands it too, which shows it is established engineering practice).
- The two expanded instructions are semantically equivalent to `Jcc rel16` (skip the `jmp` when the condition is not met), and no new operand type or syntax is needed.
- `jmp rel16` (`E9`) is legal on the 8086 and is the available basis for the expansion.

**D4 (aliases follow NASM, undocumented encodings do not)**: add `loopz`, `loopnz`, `retn` (including `retn imm16`); `salc` (`D6`) is not added (the SDM does not list it); `int 3` stays `CD 03` (`int3` is already `CC`, so both spellings remain available).

**D5 (`moffs` accepts constant offsets only)**: the offset field of `A0`–`A3` is a 16-bit constant. When `[disp]` contains a symbol (`mov al, [msg]`), the `moffs` form does **not** match and the assembler falls back to the ModRM form (keeping the existing relocation capability). Reason: adding a new relocation type for a 16-bit offset is a separate matter (`R_X86_64_16` and the like) beyond "completing the 8086 encodings", and the fallback invalidates no existing source — it only costs one byte.

> **Revised by ADR-0016 (2026-11-18, TC-016)**: `bits 16` forces `-f bin`, so there is no relocation section to write and symbols have definite values on the second pass; `moffs`' offset width is always 16 bits, so both passes agree on length. Hence this item's premise of "needing a new 16-bit relocation type" does not hold for a 16-bit target, and `A0`–`A3` now accept symbolic offsets, saving one byte per site.

## 3. Rejected alternatives

| Alternative | Verdict | Reason |
| --- | --- | --- |
| (A) Add no short forms and keep the status quo | Rejected | The 8086 target's output is 1–3 bytes longer per site than NASM, which hits boot-sector and ROM code directly; and `A0`–`A3` are the SDM's canonical forms, so missing them means the form set is incomplete |
| (B) Error on long conditional branches under 8086 instead of expanding | Rejected | Turns legal code into a hard failure; NASM and other assemblers all expand, and expansion is established engineering practice |
| (C) Give the `jcc` data row an `i386` feature to ban the near form | Rejected | The same row carries both rel8 and rel16 shapes (`BR.jcc:8x:7x`), and a feature is a whole-row attribute — tagging it would remove rel8 as well |
| (D) Annotate 386 instructions row by row only, without general `0F` gating | Rejected | 42 rows plus 13 `FIXED` rows would all need tagging, and one missed row means one leaked 386 instruction; the general rule covers the whole map in one line of code, while row-level features can still be kept for finer gating |
| (E) Change `int 3` to `CC` / support `salc` | Rejected | `CD 03` and `CC` are both legal spellings, so changing it only breaks existing assertions and Goldens; `salc` is undocumented and absent from the SDM, so it is outside the definition of "the 8086 set" |
| (F) Enable the short forms in 64-bit mode too | Rejected | `40`–`4F` are REX in 64-bit mode and the moffs width changes with the mode; enabling them would change 64-bit bytes, beyond the G-group boundary |
| (G) Add a 16-bit relocation for `moffs` | Deferred | It needs a new ELF relocation type and a linker-side convention; fall back per D5 for now and do it together with the "far-pointer symbols/relocations" item |

## 4. Impact and compatibility

- **`bits 16` + default cpu (x86-64)**: the short forms take effect (25 spellings get shorter); long conditional branches still use `0F 8x` (`cpu` includes i386), so **bytes are unchanged**.
- **`bits 16` + `cpu 8086`/`cpu 286`**: the short forms take effect; long conditional branches expand (5 bytes); `0F` instructions change from "assembled as usual" to an error.
- **`bits 64`**: every byte unchanged (D1 is `B16`-scoped, D2 affects only `cpu 8086`, D3 triggers only for cpu < 386).
- **Data layer**: two new type words (`moffs8`/`moffs16`), one fixed register type word (`al`), one encoding-spec class (`MOFFS`), about 30 data rows and about 55 feature annotations; generator and generated artifacts are regenerated in sync.
- **Diagnostics**: three new messages — `moffs` available only under `bits 16`, `0F` requires an 80286, and post-expansion `jcc` overflow (when even rel16 does not fit) still reports `branch target out of range`.
- **Known gaps**: `bits 32` (G4). Full 286/386 gating was completed by G6 (TC-010); `fs`/`gs` were added by ADR-0017 / TC-017; symbolic `moffs` offsets were added by ADR-0016 / TC-016 (see the revision note under D5); `enter` was added by ADR-0019 / TC-019 (the `C8 iw ib` double-immediate form, `i80186`).

## 5. Verification criteria

1. **Basis for judgement**: the 8086 encoding tables in SDM Vol.2; NASM 3.02 for byte-by-byte comparison; iced-x86 1.22.0 disassembling in 16-bit mode to confirm "decoding recovers the spelling the source used".
2. **Cross-check matrix (tracked)**: the 286 cases in `tests/compare_nasm/nasm_diff.py` (CTest: `nasm_diff_8086`) are re-run after the change, and the fixed entries move from `len`/`tatum_err`/`nasm_err` to `same`/`both_err`; `len` should drop from 53 to just the `jmp short` class, `tatum_err` should keep only loop overflows, and `nasm_err` should reach zero. The `EXPECT` table in the script is the single list of "registered differences". **Measured (2026-11-18, after TC-010)**: 299 cases, `same` 275, `bytes` 1, `tatum_err` 8, `both_err` 15, `mismatch` 0 — `len` and `nasm_err` are both at zero, and `tatum_err` retains three deliberately stricter classes: `jmp short`, out-of-range `loop`, and `cs stosb`.
3. **Decode read-back**: `tests/compare_nasm/iced_check.py` (CTest: `iced_check_8086`) disassembles Tatum's output for the same case set with iced-x86, checking length, instruction count, mnemonic and register width — after a short-encoding change this must be fully green, and it catches "the bytes changed but so did the semantics".
3. **Regression**: every `bits 64` Golden and unit assertion keeps its bytes; existing `bits 16` assertions are updated against the target byte table (old and new values listed per site in the card).
4. **Gating matrix**: `cpu 8086` / `cpu 286` / `cpu 386` × (`movzx`, `lgdt`, `cpuid`, long `jcc`, `inc ax`) has an assertion in every cell.
5. The full ctest in Debug/Release, the four documentation gates, and `check_insn_tables.py`.

## 6. Implementation order

1. **TC-009 (L2)**: short encodings + aliases. Mostly data-layer work: the new `MOFFS` spec and the `al`/`moffs*` type words, plus a change to the `/o` opcode-number rule in `emit_gpr_form`. ✅ Done (2026-11-18, commit `8201076`).
2. **TC-010 (L2)**: general `0F` gating + feature annotations + long conditional branch expansion. The dependency on TC-009 is shallow, but it is sequenced after so that "byte changes" and "behaviour changes" each get their own commit. ✅ Done (2026-11-18).
3. After both, update `development-status.md`, `roadmap.md` §8 (G3 complete, G6 partly front-loaded) and `syntax-v0.1.md` §9.6/§9.7. ✅ Done: both the G3 and G6 rows in §8 are marked complete, and G6 was upgraded from "partly front-loaded" to a standalone item.
