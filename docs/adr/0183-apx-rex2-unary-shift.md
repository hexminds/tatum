---
title: "APX batch ten: REX2 expansion for legacy unary and shift instructions"
adr_id: ADR-0183
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0183 APX batch ten: REX2 expansion for legacy unary and shift instructions

- **Status**: Accepted (2026-12-02 the user confirmed "confirm
  start work"; authorisation scope = D1–D6 of this ADR and TC-245)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`,
  `src/lang_insn_tables.h` (regenerated), `tests/`, `docs/`;
  no change expected to `src/lang_asm.c` / `src/lang_disasm.c`
- **Related**: ADR-0182 D6 / ADR-0181 D6 / ADR-0180 D5 (gap
  list), ADR-0177 (`R2OK` and generic REX2), ADR-0179
  (same-family EVEX shapes), ADR-0172 (EGPR and `AS264`),
  ADR-0002/0003 (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

ADR-0179 added EVEX (APX integer promotion) shapes for `inc`/`dec`/`neg`/`not`
and the eight shifts, but their legacy rows have never been marked `R2OK`. Therefore:

- `{rex2} inc rax` and `{rex2} shl rax, cl` report `AS267`;
- `inc r16`, `shl r16, 2` and `not r16` report `AS269`;
- the disassembler can only fall back to `db` for bytes such as `D5 08 FF C0`.

NASM 3.02 accepts all of these shapes. This batch is the
per-family expansion of item 1 under "Next steps" in
`development-status.md`; it adds no encoding kind, no new forms and no new diagnostic code.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe
`temp/probe_unary_shift_rex2*.asm`, output `*.bin`/`*.lst` (not committed).

| Source | Bytes | Note |
| --- | --- | --- |
| `{rex2} inc rax` / `{rex2} inc ax` / `{rex2} inc al` | `D5 08 FF C0` / `66 D5 00 FF C0` / `D5 00 FE C0` | `FF /0`, `FE /0` |
| `{rex2} inc qword [rax]` | `D5 08 FF 00` | memory destination |
| `inc r16` / `dec r16` | `D5 18 FF C0` / `D5 18 FF C8` | automatic B4 |
| `{rex2} dec eax` | `D5 00 FF C8` | W=0 |
| `{rex2} neg rax` / `{rex2} neg ax` / `{rex2} neg al` | `D5 08 F7 D8` / `66 D5 00 F7 D8` / `D5 00 F6 D8` | `F7/3`, `F6/3` |
| `{rex2} not rax` / `{rex2} not al` | `D5 08 F7 D0` / `D5 00 F6 D0` | `F7/2`, `F6/2` |
| `neg r16` / `not r16` | `D5 18 F7 D8` / `D5 18 F7 D0` | B4 |
| `{rex2} shl rax, cl` | `D5 08 D3 E0` | `D3 /4` |
| `{rex2} shl rax, 1` | `D5 08 D1 E0` | implicit 1 goes through `D1` |
| `{rex2} shl rax, 2` | `D5 08 C1 E0 02` | `C1 /4+ibu` |
| `{rex2} shl ax, cl` / `{rex2} shl al, 1` | `66 D5 00 D3 E0` / `D5 00 D0 E0` | 16/8-bit |
| `{rex2} shl qword [rax], 2` | `D5 08 C1 20 02` | memory destination |
| `{rex2} shr word [rax], 1` | `66 D5 00 D1 28` | `D1 /5` |
| `{rex2} sar dword [rax], cl` | `D5 00 D3 38` | `D3 /7` |
| `shl r16, cl` / `shl r16, 1` / `shr r16, 3` / `sar r16, cl` | `D5 18 D3 E0` / `D5 18 D1 E0` / `D5 18 C1 E8 03` / `D5 18 D3 F8` | automatic EGPR selection |
| `sal r16, 2` | `D5 18 C1 E0 02` | `sal` shares the `shl` encoding |
| `{rex2} rol eax, 2` / `{rex2} ror al, 3` | `D5 00 C1 C0 02` / `D5 00 C0 C8 03` | `C1 /0`, `C0 /1` |
| `{rex2} rcl rax, 1` / `{rex2} rcr ax, cl` | `D5 08 D1 D0` / `66 D5 00 D3 D8` | `D1 /2`, `D3 /3` |
| `{rex2} rcl qword [rax+8], 1` | `D5 08 D1 50 08` | disp8 as-is |
| `{rex2} inc byte [rsp]` | `D5 00 FE 04 24` | SIB |
| `{rex2} dec word [r12]` | `66 D5 01 FF 0C 24` | B3 |

This confirms that these families, like `add`/`mov`, are "the same legacy form with only the
prefix replaced": `0x66` still precedes `D5`, and `D0`/`D1` for implicit 1 are unchanged under REX2.

## 3. Decisions

**D1 — mark 56 existing legacy rows with `R2OK`, no new forms.**

| Family | Rows | Rows |
| --- | --- | --- |
| `inc`/`dec` | 4 | `gprm8` and `gprmW` twice each (`FE /0`, `FE /1`, `FF /0`, `FF /1`) |
| `neg`/`not` | 4 | `gprm8` and `gprmW` twice each (`F6 /3`, `F7 /3`, `F6 /2`, `F7 /2`) |
| `shl`/`shr`/`sar` | 18 | 6 rows each: `cl` (`D2`/`D3`), implicit 1 (`D0`/`D1`), imm8 (`C0`/`C1+ibu`) |
| `sal` | 6 | the same 6 rows as `shl` |
| `rol`/`ror`/`rcl`/`rcr` | 24 | 6 rows each, the same three tiers |

Form count, mnemonic count and capability-key count are all unchanged; the number of forms with `r2ok` set goes from 130 to 186.

**D2 — zero encoder changes.**
The generic REX2 branch of `emit_gpr_form()` already emits W by `width` and R3/R4/B3/B4 by
`reg_field`/`rmop`; these three families all use map0 opcodes, their `/X` group numbers
(`incdec` 0/1, shift 4–7, rotate 0–3) are below 8 and produce no extension bit, `n1` does not
enter the immediate byte, and `ibu` takes the existing immediate path. `src/lang_asm.c` is
expected to change zero lines; if the red phase proves a change is needed, stop and revise the plan first.

**D3 — zero disassembler changes.**
These bytes are all map0 REX2 with `M0=0`, which the generic path of `parse_rex2()` already
decodes; candidate filtering works through `r2ok` and rendering reuses `render_reg_apx()` with
the `{rex2}` prefix. The implicit 1 and `cl` text of `D0`/`D1` come from the existing rendering path.

**D4 — the `40+r` short forms of `inc`/`dec` are not marked.**
`$incdec gpr16` / `gpr32` are `N64` (`40` is a REX prefix in long
mode) and unreachable in 64-bit mode, while REX2 exists only in
64-bit mode; `inc ax` in long mode goes through `FF /0` (`66 D5 00 FF C0`).

**D5 — left open.**
The 0F-map rows of `shld`/`shrd` (`0F A4/A5`) and `bt`/`bts`/`btr`/`btc`, the
immediate and segment-register forms of `push`/`pop`, EGPR as memory
base/index (`AS264`), and combining `{rex2}` with `{vex}`. Each gets a separate ADR/TC.

**D6 — no new diagnostics.**
`{rex2} inc ah` still reports `AS166`; `shift qword [r16], 1` still reports
`AS264`; `{rex2}` under `bits 32` still reports `AS270`; `{rex2} {evex} shl` still
reports `AS268`; and an explicit `{rex2}` under `cpu x86-64` still reports the capability gap.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Mark only the 8 `inc`/`dec`/`neg`/`not` rows and batch the shifts separately | Shifts and the unary family share the same REX2 prefix path; splitting only makes the matrix and docs change repeatedly, and since `shl`/`sal` share an encoding it would be hardest to explain "why `inc` works and `shl` does not". |
| Mark only `cl` or only the imm8 shape | The same mnemonic would get a row-level exception of "some shapes available", and the matrix would need labels split by shape; NASM accepts all shapes, and `R2OK` is a row-level flag, so marking everything is simpler. |
| Mark the `40+r` short forms of `inc`/`dec` with `R2OK` as well | Those two rows are `N64` and unreachable in 64-bit mode; marking them adds no encodable path and only noise to the generated artefacts. |
| Let EVEX forms catch `{rex2}` | `{rex2}` and `{evex}` are mutually exclusive (`AS268`), and the bytes are two different prefixes, so they cannot stand in for each other semantically. |
| Take `shld`/`shrd` or the `bt` family along in this batch | `shld`/`shrd` have both a `cl` and an imm8 trailing operand, and the `bt` family is 0F-map with separate APX shapes; mixing them would make the red-phase failure layer impossible to localise. |
| Duplicate a set of REX2 data rows for these families | Same as ADR-0177 D1: same opcode and same ModRM, differing only in the prefix; duplication would change the form count and the generated diff and lose the automatic reuse of row order and width rules. |

## 5. Consequences

**Positive**

- `inc`/`dec`/`neg`/`not` and the eight shifts (`cl`, implicit 1 and imm8 × 8/16/32/64-bit)
  all accept `{rex2}` and automatic EGPR selection, so `inc r16` and `shl r16, 2` no longer error.
- The change is concentrated in 56 data-row flag bits, with zero changes to the encoder and disassembler.
- The disassembler decodes these `D5` map0 bytes into re-encodable text, matching NASM bytes.

**Negative**

- The number of `r2ok` forms of `InsnForm` rises from 130 to 186, widening the generated-table diff.
- The shift family now has a row-order dependency where "implicit 1 goes through `D0`/`D1`"; a later
  row-order change would alter the selection result for `{rex2} shl rax, 1` (equivalent bytes but one byte longer).
- `sal` and `shl` share an encoding and are marked once each, so both templates must be updated together in later expansions.

## 6. Review triggers

- A later SDM / NASM version changes the encoding of shift implicit
  1 (the `D0`/`D1` vs `C0`/`C1` selection) or the W semantics of REX2.
- `shld`/`shrd` or the `bt` family get their own batch (then update the gap list in D5).
- When EGPR memory base (`AS264`) is relaxed, the REX2 byte criterion for the memory forms of these families must be redefined.
- The `40+r` forms of `inc`/`dec` gain a new encoding path in long mode.

## 7. Basis

- Current state and gaps: ADR-0182 D6, ADR-0181 D6, ADR-0180 D5,
  ADR-0177 D6/D8, item 1 under "Next steps" in `docs/development-status.md`.
- Existing mechanism: `R2OK` in `tools/insns.dat`,
  `emit_gpr_form()` in `src/lang_asm.c`,
  `parse_rex2()` / `render_reg_apx()` in `src/lang_disasm.c`.
- Same-family EVEX shapes: ADR-0179 (TC-241).
- Evidence: NASM 3.02 `-f bin` measurements
  (`temp/probe_unary_shift_rex2*.asm`, not committed).
