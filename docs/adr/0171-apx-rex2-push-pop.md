---
title: APX REX2 PUSH/POP gap-fill (ADR-0170 batch two)
adr_id: ADR-0171
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0171 APX REX2 PUSH/POP gap-fill

- **Status** : Accepted (2026-12-02T01:30:17+08:00 the user chose "REX2
  pushp/popp" via option cards; 2026-12-02T01:32:14+08:00 confirmed "start work
  on the plan"; implementation code may be written)
- **Date** : 2026-12-02
- **Affected scope** : `tools/insns.dat` , `tools/gen_insn_tables.py` , `src/lang_asm.c`
  , `src/lang_disasm.c` , generated tables, `tests/` , `docs/`
- **Related** : ADR-0170 (three-batch boundary and the D5 new-kind agreement), ADR-0054 (evidence hierarchy), ADR-0153 (precedent
  for splitting a new encoding kind into batches), ADR-0115 (a candidate is not a defect)

## 1. Background and problem

The first ADR-0170 batch (TC-230, `bfb642a` ) filled the four EVEX map4 rows, reducing audit
  candidates from 20 to 16. The remaining two APX candidates are the single-operand `pushp r64` and
  `popp r64` , which take the REX2 `D5` prefix and cannot be expressed by map4
  forms. This ADR handles only R0–R15; EGPR R16–R31 remains batch three per ADR-0170 D6.

## 2. Forensics (NASM 3.02, `-f bin` , `bits 64` )

Probe `temp/probe_rex2.py` , artefacts `temp/probe-rex2/` .

| Source | Bytes | payload | opcode |
| --- | --- | --- | --- |
| `pushp rax` | `d5 08 50` | `08` | `50` |
| `pushp rbx` | `d5 08 53` | `08` | `53` |
| `pushp r8` | `d5 09 50` | `09` | `50` |
| `pushp r15` | `d5 09 57` | `09` | `57` |
| `popp rax` | `d5 08 58` | `08` | `58` |
| `popp r15` | `d5 09 5f` | `09` | `5f` |

Two encoding formulas follow:

- payload = `0x08 | R` , where `R = (reg & 8) >> 3` : bit3 is W
  (always 1 for 64-bit operands), bit0 is reg's bit3. **This batch accepts only payload `08`/`09`** .
- opcode = `0x50 | (reg & 7)` (`pushp`) / `0x58 | (reg & 7)` (`popp`).

Cross-evidence (not implemented in this batch, only to determine field meaning
  and avoid batch-three rework): `pushp r16` =`d5 18 50`, `pushp r24` =`d5 19
  50`, `popp r31` =`d5 19 5f`, showing payload bit4 is reg's bit4
  (R') and bit3 is always 1. The inverse is `reg = (opc & 7) | ((payload & 1) << 3) | (((payload >> 4) & 1) << 4)` .

Boundary forensics: `{rex2} pushp rax` has the same bytes as the default; `{evex} pushp rax` is rejected. `pushp eax`
  / `pushp ax` / `pushp [rax]` / `pushp 1` / `pushp` are all rejected. Under `bits 32` ,
  `pushp rax` reports "instruction not supported in 32-bit mode". `pushp rax, rbx` is encoded by NASM as
  `62 f4 fc 18 ff f3` (a rename of `push2p` ), and likewise for `popp rax, rbx` ; the audit cases
  contain only the single-operand form, so this ADR does not take that alias.

## 3. Design decisions

**D1 — New encoding kind=12 (`REX2`), single-operand R0–R15 only.** Add encoding template `REX2.<base>/r` (e.g. `REX2.50/r` ) and `kind=12` to
  `tools/gen_insn_tables.py` ; `InsnForm.opc` stores the base opcode `0x50` /`0x58`, and
  the register number comes from the operand. The encoder branch
  only takes effect in 64-bit mode and checks `reg->code < 16` ,
  preventing silent truncation of R16+ to R0–R15 before batch three.

**D2 — Two data rows on the existing `apx` key.**

```text
pushp    r64     REX2.50/r   apx
popp     r64     REX2.58/r   apx
```

Single-operand, pure register, so `xref_access.dat` needs no explicit row. No new capability key,
  no change to `cpus.dat` ; the `cpu apx` gating is inherited from TC-230.

**D3 — Emission order fixed as `D5`, payload, opcode.** The payload follows the §2 formula; `W` is always 1, R
  is bit3 of `reg->code` , and X/B/R'/X'/B' are 0. It does not
  go through `emit_legacy_modrm()` , emits no ModRM/SIB/disp and no `0x66` .

**D4 — Disassembly recognises `D5` with strict payload validation.** In 64-bit mode treat `D5` as a REX2 prefix; accept only payload
  `08` /`09` (bit4=0, reserved bits 0), dispatch kind=12 forms by opcode high
  five bits `0x50` /`0x58`, and render `pushp rN` / `popp rN` . Payload bit4=1
  encodings for R16–R31 fall back to `db` before batch three as undecodable,
  and must not render non-existent register names. Add `render_kind12()` and register it
  in `render_form()` 's switch; do not reuse `render_kind4()` (which goes through ModRM).

**D5 — Negatives and diagnostics.** 32/16-bit modes, `eax` /`ax`, memory, immediates, zero operands and two operands
  are all rejected; the existing two-operand forms of `push2p` /`pop2p` are unaffected.
  `pushp` /`popp` outside `cpu apx` still report `AS083` (requires APX), not `AS121` .

**D6 — Colon aliases and explicit prefixes left out.** `{rex2} pushp rax` has the same bytes as the default and can be a later
  prefix-mechanism case, but this batch does not take it; the two-operand alias belongs to
  the EVEX family and is left out under the same ADR-0170 D7 criterion.

## 4. Rejected alternatives and reasons

- **Reusing `FIXED` (kind=2)** : both payload and opcode vary with the register, so `FIXED` would
  degrade into 16 special cases; moreover `FIXED` does not accept a real register operand.
- **Fitting REX2 into EVEX map4** : `pushp` is a 3-byte `D5 <payload> <opc>` with a completely different prefix
  structure from `62 ...` ; forcing it into EVEX would break the generated-table contract.
- **Also doing R16–R31 in this batch** : the `regs.dat` fifth-column gating and register encoding on both paths belong to
  ADR-0170 D6; mixing them in would prevent red/green phases from isolating the failing layer.
- **Accepting NASM's two-operand `pushp` alias** : it actually encodes `push2p` , a rename rather than
  a REX2 form; accepting it would let one mnemonic span two
  encodings, conflicting with the "one form, one encoding kind" table contract.

## 5. Negative consequences

- Adding a kind requires changes in three places at once: generator, encoder and disassembler; a miss in
  any one surfaces in generated-artefact `--check` or round-trip tests, so the "data rows only" shortcut is unavailable.
- `D5` enters the decode path as a new prefix; if payload validation is loosened, R16–R31
  bytes would be mis-decoded into non-existent register names, so batch two must explicitly reject payload bit4.
- Intentional behavioural divergence from NASM's two-operand alias (tatum reports a wrong-operand-count error); that
  form is outside the audit cases but must be registered as a known deviation.

## 6. Review triggers

- In the audit report `pushp rax` / `popp rax` are no longer candidates and `--check` is consistent.
- When batch three introduces R16–R31, the `< 16` check in D1 and the payload-bit4 rejection in
  D4 must be explicitly replaced by a new ADR, not deleted without a recorded decision.
- If other REX2 instructions are found to need the same encoding, re-evaluate whether to generalise kind=12.

## 7. Verification

- Red phase: first add `tc231-*` matrix positives and negatives plus
  `test_lang_asm.c` / `test_lang_disasm.c` cases and confirm `pushp` /`popp` still fail.
- Green phase byte-for-byte: `pushp rax` =`d5 08 50`, `pushp rbx` =`d5 08
  53`, `pushp r8` =`d5 09 50`, `pushp r15` =`d5 09 57`, `popp rax` =`d5
  08 58`, `popp r15` =`d5 09 5f`; disassembly and re-encode round-trip consistent.
- Negatives: `bits 32` , `eax` /`ax`, memory, immediates, zero/two operands;
  `AS083` outside `cpu apx` ; `d5 18 50` (R16) not decoded yet.
- Gates: `gen_insn_tables.py --check` , `gen_cpu_tables.py --check` , `check_insn_tables.py` , audit report
  `--check` , 284/284 Debug/Release CTest with 0 warnings, no regression
  in the three criteria, documentation gates and `git diff --check` .
