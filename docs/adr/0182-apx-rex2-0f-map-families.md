---
title: "APX batch nine: REX2 expansion for `test`/`imul`/`mul`/`div`/`idiv` and `mov cr/dr`"
adr_id: ADR-0182
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0182 APX batch nine: the REX2 `M0=1` 0F map and same-family row expansion

- **Status**: Accepted (2026-12-02 the user selected "all 20 rows of the family" and "register the
  two-operand `imul` short selection as diff", then confirmed start; authorisation scope = D1–D7 of this ADR and TC-244)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`,
  `tools/gen_insn_tables.py`, `src/lang_insn_tables.h` (regenerated), `src/lang_disasm.c`, `tests/`, `docs/`
- **Related**: ADR-0180 D5 (gap list), ADR-0177 (`R2OK`, `{rex2}`, generic
  REX2 decoding), ADR-0181 (REX2 for `push`/`pop`), ADR-0172 (EGPR and `AS264`),
  ADR-0002/0003 (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

Batch seven (ADR-0180 D5) left the REX2 of the `M0=1` 0F map together
with `test`/`imul`/`mul`/`div`/`idiv` and `mov cr/dr` as gaps. Current state:

- `{rex2} test rax, rbx`, `{rex2} imul rax, rbx`, `{rex2} mul rax` and the like
  report `AS267`; `test rax, r16`, `imul rax, r16` and `mul r16` report `AS269`;
- `{rex2} mov cr0, rax` reports `AS105` (`mov` already
  has `r2ok` rows, but the `cr/dr` rows are unmarked);
- the disassembler's `parse_rex2()` explicitly rejects
  `payload & 0x80` (M0=1), so `D5 88 AF C3` (`{rex2} imul rax, rbx`)
  and `D5 80 22 C0` (`{rex2} mov cr0, rax`) can only fall back to `db`.

This batch is the per-family expansion of item 1 under "Next steps" in
`development-status.md`; it adds no encoding kind, no new forms and no new diagnostic code.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/probe_rex2_0f*.asm`, output
`temp/probe_rex2_0f*.{bin,lst}` (not committed).

| Source | Bytes | Note |
| --- | --- | --- |
| `{rex2} test rax, rbx` | `D5 08 85 D8` | map0 `85/s` |
| `test rax, r16` | `D5 48 85 C0` | R4 |
| `test r16, rax` | `D5 18 85 C0` | B4 |
| `{rex2} test rax, 1` | `D5 08 F7 C0 01 00 00 00` | uses `F7/0`, not `A9` |
| `{rex2} test al, 1` | `D5 00 F6 C0 01` | uses `F6/0`, not `A8` |
| `{rex2} test ax, 1` | `66 D5 00 F7 C0 01 00` | `iz`, 2 bytes |
| `{rex2} test qword [rax], 1` | `D5 08 F7 00 01 00 00 00` | memory destination |
| `{rex2} imul rax, rbx` | `D5 88 AF C3` | `0F AF/r` with **M0=1** |
| `imul rax, r16` | `D5 98 AF C0` | M0+W+B4 |
| `imul r16, rax` | `D5 C8 AF C0` | M0+W+R4 |
| `{rex2} imul r16, r17` | `D5 D8 AF C1` | M0+W+R4+B4 |
| `{rex2} imul ax, bx` | `66 D5 80 AF C3` | M0, no W |
| `{rex2} imul rax, qword [rbx]` | `D5 88 AF 03` | 0F-map memory source |
| `{rex2} imul rax` | `D5 08 F7 E8` | map0 `F7 /5` |
| `{rex2} imul rax, 1` | `D5 08 6B C0 01` | NASM picks the short `6B/ibs` |
| `{rex2} imul rax, rbx, 1` | `D5 08 6B C3 01` | three-operand short form |
| `{rex2} imul r16, 0x1234` | `D5 58 69 C0 34 12 00 00` | R4+B4+W |
| `{rex2} mul rax` / `mul r16` | `D5 08 F7 E0` / `D5 18 F7 E0` | `F7 /4` |
| `{rex2} div r16` | `D5 18 F7 F0` | `F7 /6` |
| `{rex2} idiv r16` | `D5 18 F7 F8` | `F7 /7` |
| `{rex2} mov cr0, rax` | `D5 80 22 C0` | **M0=1**, W=0 |
| `mov cr0, r16` | `D5 90 22 C0` | M0+B4 |
| `{rex2} mov rax, cr0` | `D5 80 20 C0` | M0 |
| `{rex2} mov r16, cr0` | `D5 90 20 C0` | M0+B4 |
| `{rex2} mov dr0, rax` | `D5 80 23 C0` | `0F 23 /r` |

This confirms:

- With M0=1 the `D5 payload` is followed directly by the **0F-map opcode**, with
  no `0F` byte; the payload W still follows operand width (`mov cr/dr` always W=0).
- The immediate and single-operand forms of `test`/`imul` all live in map0;
  only `imul gprW,gprmW` (`0F AF`) and `mov cr/dr` (`0F 20`–`23`) are M0=1.
- Under REX2 NASM encodes `test rax, imm` / `test al, imm`
  as `F7/0` / `F6/0` rather than the short accumulator
  forms `A9` / `A8`; a non-REX2 `test rax, 1` is still `48 A9 …`.

## 3. Decisions

**D1 — mark only the 20 existing rows with `R2OK`, no new forms.**

| Family | Row | Encoding |
| --- | --- | --- |
| `test` | `gprm8,gpr8` / `gprmW,gprW` | `84/s`, `85/s` |
| `test` | `gprm8,imm` / `gprmW,imm` | `F6/0+ib`, `F7/0+iz` |
| `imul` | `gprm8` / `gprmW` | `F6/5`, `F7/5` |
| `imul` | `gprW,gprmW` | `0F AF/r` (M0=1) |
| `imul` | `gprW,gprmW,imm` (two rows) / `gprW,imm` | `6B/r+ibs`, `69/r+iz` |
| `mul` | `gprm8` / `gprmW` | `F6/4`, `F7/4` |
| `div` | `gprm8` / `gprmW` | `F6/6`, `F7/6` |
| `idiv` | `gprm8` / `gprmW` | `F6/7`, `F7/7` |
| `mov cr/dr` | four `gpr64` rows | `0F 20`–`23` |

The `A8/f+ib` and `A9/f+iw/id` accumulator rows of `test` are **not marked**: under REX2
`F6/0`/`F7/0` take them, matching NASM bytes; existing non-REX2 bytes are unchanged. The four
`gpr32,cr/dr` rows of `mov` are `N64` (unreachable in 64-bit mode) and REX2 exists only in
64-bit mode, so they are not marked. `mov gpr32,tr`/`tr,gpr32` and the r64 form of `tr` do not
exist and are out of scope too. Form count, mnemonic count and capability-key count all stay unchanged.

**D2 — zero encoder changes; the generator relaxes the map0 restriction on `R2OK`.**
The generic REX2 branch of `emit_gpr_form()` already sets payload bit7 per `f->map != 0`
and skips `0x0F` under `rex2`; `/o`, `/N`, `/r`, `/s`, the immediate shapes and the D64/W
rules of `mov cr/dr` are all reused. The validation in `gen_insn_tables.py` that "`R2OK`
allows only `NONE` (map0)" was a guard added in the ADR-0177 era because the disassembler
did not implement M0=1; once D3 of this batch lands that premise disappears, so the
validation is relaxed to allow both the `NONE` and `0F` maps. `src/lang_asm.c` is expected to
change zero lines; if the red phase proves the encoder must change, stop and revise the plan first.

**D3 — the disassembler accepts M0=1.**
`parse_rex2()` drops the "fail immediately on `payload & 0x80`" rule and instead
sets `c->map = 1` with `c->opc = <the first byte after the payload>`; the remaining
REX field synthesis, `ext4_r`/`ext4_x`, the `r2ok` gate and `{rex2}` rendering are
unchanged. M0=1 never hits kind 12 (its shape validation requires a payload without
bit7), so `D5 88/98/C8/D8 AF …` and `D5 80/90 20–23 …` decode into re-encodable text.

**D4 — the accumulator short forms of `test` do not take part in REX2 selection.**
The `A8`/`A9` rows are not marked `R2OK`, so matching for `{rex2}` and EGPR
skips them and falls to `F6/0`/`F7/0`; this matches NASM 3.02's REX2 bytes
and keeps the existing bytes of `test rax, 1` (non-REX2, `48 A9 …`) unchanged.

**D5 — `mov cr/dr` opens only the four `gpr64` rows, with W always 0.**
`GPR.D64` makes payload W=0 and M0=1 supplies the 0F map; `cr`/`dr`
numbers are always 0–7 so `R3`/`R4` never participate, while GPR-side
bits 3/4 enter `B3`/`B4`. `mov cr0, r16` and `mov r16, cr0` therefore
become available, and automatic EGPR selection follows the existing `R2OK` rules.

**D6 — no new diagnostics.**
This batch accepts the families above from `AS267`/`AS269`; EGPR memory base such as
`test r16, [rax]` still reports `AS264`; the immediate and segment-register forms of
`push`/`pop`, and combining `{rex2}` with `{vex}`, stay open. The existing
diagnostics for "no form for `{rex2}`", non-64-bit mode and high-byte registers are unchanged.

**D7 — the short-selection difference of two-operand `imul gprW,imm` is registered as a diff.**
For `imul rax, 1` tatum emits `69/iz` (7 bytes) while NASM emits `6B/ibs` (4 bytes); the
difference is unrelated to this batch's REX2 work and the user has confirmed it is not fixed
here. The matrix registers `{rex2} imul rax, 1` as `diff` and `syntax-v0.1.md` §9.7 states it.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Duplicate a set of REX2 data rows for M0=1 | Same as ADR-0177 D1: same opcode and same ModRM, differing only in the prefix; duplication would change the form count and the generated diff and lose the automatic reuse of row order and width rules. |
| Open only `imul 0F AF` and `mov cr/dr` (6 rows) | The map0 rows of `test`/`mul`/`div`/`idiv` differ by a single flag bit; splitting one family across two batches would make the matrix and docs change repeatedly, and the user has already selected the whole family. |
| Mark `A8`/`A9` of `test` with `R2OK` too | Under REX2 tatum would emit `D5 08 A9 …`, which differs from NASM's `D5 08 F7 C0 …`; the disassembler would also need extra selection logic for the accumulator short form. |
| Mark the `gpr32,cr/dr` rows of `mov` with `R2OK` too | Those four rows are `N64` and unreachable in 64-bit mode, while REX2 exists only in 64-bit mode, so marking them creates no encodable path. |
| Fix the `6B` short selection of two-operand `imul` in this batch | It would change existing non-REX2 bytes (`48 69 C0 …` → `48 6B C0 …`), which is a separate encoding-selection problem; the user has confirmed registering it as a diff. |
| Keep the disassembler rejecting M0=1 | The bytes this repo emits (`D5 88 AF …` / `D5 80 22 …`) would not decode back to re-encodable text, breaking the round-trip constraint of ADR-0174 D6. |
| Keep the generator rejecting `R2OK` + `0F` | That restriction existed because "the disassembler does not implement M0=1"; D3 of this batch supplies it, and keeping the rule would make it impossible to mark `imul 0F AF` and `mov cr/dr`. |

## 5. Consequences

**Positive**

- The legacy forms of `test`/`imul`/`mul`/`div`/`idiv` and
  `mov cr/dr` accept `{rex2}` and automatic EGPR selection, so
  `imul rax, r16`, `mul r16` and `mov cr0, r16` no longer error.
- The encoder changes zero lines; the change is concentrated in 20 data-row flag bits plus one M0 decision in the disassembler.
- The disassembler decodes the 0F-map bytes of
  `D5 <M0> …` into re-encodable text, matching NASM bytes.

**Negative**

- The number of `r2ok` forms of `InsnForm` rises from 110 to 130, widening the generated-table diff.
- With M0=1 decoding open, any `D5 80–FF xx` enters the 0F bucket; the `r2ok` filter bounds
  the impact surface, but fuzz and round-trip cases must still confirm nothing is misidentified.
- The short-selection difference between the two-operand `imul` immediate and NASM
  also exists under REX2 and must be registered in the matrix and in `syntax-v0.1.md` §9.7.
- The `A8`/`A9` rows of `test` stay non-REX2, adding one more row-level exception to
  "which rows may use REX2" that later expansions must remember not to mark casually.

## 6. Review triggers

- A later SDM / NASM version changes the M0 semantics of REX2
  or the form selection of `test` under REX2 (then change D3/D4).
- The `6B` short selection of two-operand `imul` is
  fixed separately (then flip D7's diff to `same`).
- When EGPR memory base (`AS264`) is relaxed, the REX2 byte criterion for the memory forms of these families must be redefined.
- The `gpr32` rows of `mov cr/dr`, or the `tr` family, gain a REX2 path in a future version.

## 7. Basis

- Current state and gaps: ADR-0180 D5, ADR-0177 D6/D8,
  item 1 under "Next steps" in `docs/development-status.md`.
- Existing mechanism: `R2OK` in `tools/insns.dat`,
  `emit_gpr_form()` in `src/lang_asm.c` (M0 and the `0x0F`
  skip), `parse_rex2()` / `render_reg_apx()` in `src/lang_disasm.c`.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/probe_rex2_0f*.asm`, not committed).
