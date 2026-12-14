---
title: "APX batch eight: REX2 expansion for legacy `push`/`pop`"
adr_id: ADR-0181
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0181 APX batch eight: REX2 expansion for legacy `push`/`pop`

- **Status**: Accepted (2026-12-02T12:55:44+08:00 the user confirmed
  "confirm start work"; the scope comes from item 4 of the gap list in ADR-0180 D5)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`,
  `src/lang_insn_tables.h` (regenerated), `tests/`, `docs/`;
  no change expected to `src/lang_asm.c` / `src/lang_disasm.c`
- **Related**: ADR-0180 D5 (gap list), ADR-0177 (`R2OK` and generic REX2),
  ADR-0171 (kind=12 of `pushp`/`popp`), ADR-0172 (EGPR and `AS264`),
  ADR-0002/0003 (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

ADR-0180 D5 left "REX2 for the legacy `push`/`pop` rows" as a gap: NASM 3.02 encodes
`push r16` as `D5 10 50` and `{rex2} push rax` as `D5 00 50`, while this repo reports `AS269`
and `AS267` for the two, and the disassembler falls back to `db` for `D5 00 50` / `D5 10 50`.

This repo already has `pushp`/`popp` (kind=12 of ADR-0171) going through
`D5 <payload> 50+r`, but their payload is always W=1 (`pushp rax` = `D5 08 50`, `pushp r16`
= `D5 18 50`), which is a **different encoding** from NASM's legacy `push` (W=0). This
batch only opens the existing data rows of legacy `push`/`pop` and does not touch `pushp`/`popp`.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/probe_push_rex2*.asm`, output `temp/probe_push_rex2*.{bin,lst}`.

| Source | Bytes | Note |
| --- | --- | --- |
| `push rax` / `push r8` / `push r15` | `50` / `41 50` / `41 57` | legacy baseline |
| `push r16` / `push r24` | `D5 10 50` / `D5 11 50` | B4 / B3+B4 |
| `pop r16` | `D5 10 58` | |
| `{rex2} push rax` / `{rex2} pop rax` | `D5 00 50` / `D5 00 58` | W=0 |
| `{rex2} push ax` / `{rex2} pop ax` | `66 D5 00 50` / `66 D5 00 58` | D16 |
| `{rex2} push r8` / `{rex2} pop r8` | `D5 01 50` / `D5 01 58` | B3 |
| `{rex2} push r15` / `{rex2} pop r15` | `D5 01 57` / `D5 01 5F` | B3 |
| `{rex2} push qword [rax]` | `D5 00 FF 30` | `FF /6` |
| `{rex2} pop qword [rax]` | `D5 00 8F 00` | `8F /0` |
| `{rex2} push word [rax]` | `66 D5 00 FF 30` | D16 |
| `{rex2} pop word [rax]` | `66 D5 00 8F 00` | D16 |
| `pushp rax` / `pushp r16` | `D5 08 50` / `D5 18 50` | kind=12, W=1 |

This confirms:

- The REX2 payload of legacy `push`/`pop` has **W always 0** (forced by
  D64/D16), and register bits 3/4 enter payload `B3`/`B4` respectively; the
  low 3 bits of the `/o` opcode still take the register number's low 3 bits.
- The boundary with `pushp`/`popp` is exactly payload bit3 (W): W=0 is
  legacy `push`/`pop`, W=1 is `pushp`/`popp`; the two byte spaces do not overlap.
- For the memory forms `FF /6` and `8F /0` the payload varies only with base/index;
  an EGPR base (`push qword [r16]` = `D5 10 FF 30`) still trips the existing `AS264`.
- Immediate forms are out of scope: `{rex2} push 1` =
  `D5 00 6A 01`, `{rex2} push word 1` = `66 D5 00 6A 01`.

## 3. Decisions

**D1 — mark only the 8 legacy rows with `R2OK`, no new forms.**

| Row | Encoding |
| --- | --- |
| `push gpr16` | `GPR.R2OK.NONE:50/o` |
| `push gpr64` | `GPR.R2OK.D64.NONE:50/o` |
| `push m16` | `GPR.R2OK.D16.NONE:FF/6` |
| `push m64` | `GPR.R2OK.D64.B64.NONE:FF/6` |
| `pop gpr16` | `GPR.R2OK.NONE:58/o` |
| `pop gpr64` | `GPR.R2OK.D64.NONE:58/o` |
| `pop m16` | `GPR.R2OK.D16.NONE:8F/0` |
| `pop m64` | `GPR.R2OK.D64.B64.NONE:8F/0` |

`push gpr32`/`m32` and `pop gpr32`/`m32` are `N64` (reachable only outside 64-bit mode) and REX2
exists only in 64-bit mode, so they are not marked. The `FIXED` segment-register rows and the
immediate rows are not marked either. Form count, mnemonic count and capability-key count all stay unchanged.

**D2 — encoding keeps reusing the generic REX2 branch of `emit_gpr_form()`.**
The payload W bit comes from `width == 8 && !f->d64`: all 8 rows carry `D64` or `D16`,
so W=0 matches NASM. The `/o` register number already sits in the low 3 bits of the
opcode and `B3`/`B4` come from `reg->code`; memory rows go through the existing
`emit_modrm()` via `/6` and `/0`. Zero C changes are expected; if the red phase finds the
generic path missing a branch, stop and revise the plan per the task card instead of editing C directly.

**D3 — the disassembler reuses the generic REX2 path, no new branch.**
`parse_rex2()` already synthesises the REX fields from the payload;
a non-kind12 `D5` goes into the class-0 legacy bucket and already has
the gate "generic REX2 admits only `f->r2ok`" (ADR-0177 D6).
Payload.B4 for `/o` (ADR-0180 D3) and the D64/D16 rules of `width_ok()`
are in place, so `D5 00 50` → `{rex2} push rax`, `D5 10 50` →
`{rex2} push r16` and `66 D5 00 FF 30` → `{rex2} push word [rax]`. The W=1
decision for kind12 is unchanged, and `D5 08/09` still belong to `pushp`/`popp`.

**D4 — the boundary with `pushp`/`popp` is fixed at payload bit3.**
Legacy `push`/`pop` REX2 is always W=0 and `pushp`/`popp` always W=1. This batch
neither changes the kind=12 recognition condition nor merges the two into a single data row.

**D5 — no new diagnostics.**
`push r16`/`pop r16` move from `AS269` to accepted; `push qword [r16]` still reports `AS264` (EGPR
memory base left open); once the 8 rows are accepted `{rex2} push 1` no longer reports `AS267` and
falls to the existing multi-match diagnostic for a shape mismatch (registered as `gap` per measurement).

**D6 — left open.**
The immediate forms of `push`/`pop` (including the existing `0x66` gap of `push word 1`), the
segment-register rows, EGPR memory base/index (`AS264`), REX2 under 32-bit mode (it does not
exist in hardware), and combining `{rex2}` with `{vex}`. All of these get their own ADR/TC. Added
2026-12-10: the `0x66` gap of `push imm` has already been closed on the **assembly side** by
TC-302 / ADR-0214; the disassembler still does not render the operand size of `push imm`, so the
round-trip gap remains. **Added again 2026-12-10**: the round-trip gap has been closed by ADR-0215 /
TC-303 — the default dialect accepts `push word/dword`, `strict word/qword` is allowed on `push`, and
the disassembler emits the size word for `6A/68` carrying `0x66`, so `66 6A/68` re-encodes byte by byte.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Duplicate a set of `push`/`pop` data rows for REX2 | Same as ADR-0180 §3: same opcode and same immediate shape, so duplicating rows would change the form count and the generated diff and lose the automatic reuse of row order and width rules. |
| Fold legacy `push`/`pop` into kind=12 of `pushp`/`popp` | The payload W bit has opposite meaning in the two (legacy W=0, `pushp` W=1), so a merged form cannot express both; the strict payload validation of kind=12 would also have to be relaxed. |
| Take the immediate forms of `push`/`pop` along in this batch | `push word 1` does not emit `0x66` in this repo and the disassembler does not render `word`, which is an existing round-trip gap; mixing it in would make the red-phase failure layer impossible to localise. |
| Mark `gpr32`/`m32` with `R2OK` as well | Those rows are `N64` and unreachable in 64-bit mode, while REX2 exists only in 64-bit mode, so marking them creates no encodable path. |
| Open segment registers and EGPR memory base together in this batch | It first requires deciding how `FIXED` rows carry the REX2 prefix and how `AS264` is relaxed, which is a separate decision. |

## 5. Consequences

**Positive**

- The register (16/64-bit) and memory (16/64-bit) forms of `push`/`pop`
  accept `{rex2}` and automatic EGPR selection, and `push r16` no longer errors.
- The change is concentrated in 8 flag bits of data rows; the generated-table diff can be checked row by row.
- The disassembler decodes `D5 00/01/10/11 … 50–5F` and
  `D5 00 FF/8F` into re-encodable text, matching NASM bytes.

**Negative**

- The number of forms with `InsnForm`'s `r2ok` set rises from 102 to 110, widening the generated-table diff.
- Generic REX2 decoding accepts some non-canonical payloads (such as meaningless
  X3/R3 bits in `/o` forms) and re-encodes to canonical bytes; this matches the
  existing `/o` behaviour of `mov`, but this batch extends that definition to 16 opcodes.
- The immediate forms, segment registers and EGPR memory base of `push`/`pop` still
  differ from NASM and must be registered in `syntax-v0.1.md` §9.7 and in the matrix labels.

## 6. Review triggers

- A later SDM / NASM version changes the REX2 encoding of legacy `push`/`pop` (then change D1/D2).
- The immediate forms of `push`/`pop`, or the `0x66` gap of `push word 1`, are
  fixed separately (then move them out of D6 and update the matrix
  labels).
  **2026-12-10: the assembly side has been closed by TC-302 / ADR-0214 and disassembler rendering by ADR-0215 / TC-303, so this review trigger is satisfied.**
- When EGPR memory base (`AS264`) is relaxed, the byte criterion for `push [r16]`-style encodings must be redefined.

## 7. Basis

- Current state and gaps: ADR-0180 D5, ADR-0177 D6/D8,
  item 1 under "Next steps" in `docs/development-status.md`.
- Existing mechanism: `R2OK` in
  `tools/insns.dat`, `emit_gpr_form()` in `src/lang_asm.c`,
  `parse_rex2()` / `render_kind4()` in `src/lang_disasm.c`.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/probe_push_rex2*.asm`, not committed).
