---
adr_id: ADR-0205
title: Encoding support for VEX MAP7 and the MSR imm32 forms
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0205 Encoding support for VEX MAP7 and the MSR imm32 forms

## Status

Accepted (2026-12-03; the user chose to add rows under ADR-0204's seven-row scope).

## Background

- Three imm32 forms in NASM 3.02's `x86/insns.dat` use VEX MAP7:
  `rdmsr r64,imm32` (`vex+.128.f2.m7.w0 f6 /0 id`, `LONG`),
  `urdmsr r64,imm32` (`f2.m7.w0 f8 /0 id`),
  `uwrmsr imm32,r64` (`f3.m7.w0 f8 /0 id`).
- The tatum generator registers only the VEX maps `0F/0F38/0F3A/M5/M6`, and `+id` is XOP-only;
  the disassembler's `parse_vex()` accepts only maps 1/2/3/5/6. All three fall to `AS081`/`AS105`.
- `uwrmsr` puts the immediate in the **first** operand, while the generator and the encoder/disassembler all assume
  a trailing immediate (located as `nops - ib`).

## Decision

1. **MAP7 becomes the sixth VEX map**: `MAP` in `tools/gen_insn_tables.py`
   gains `M7: 7` and `ENC_RE` accepts `M7`; `parse_vex()` accepts `map == 7`;
   the generated-table comment follows. The encoder's `emit_vex_prefix()` keeps using `map & 0x1F` unchanged.
2. **VEX opens up `+id`**: the immediate suffix of `ENC_RE` allows `+id` alongside `+ib/+ib2`;
   the generator check is relaxed from "XOP only" to "XOP or VEX MAP7", and the `ibw=4`
   path reuses XOP's imm32 range check.
3. **Add an `imm_lead` flag**: used only for VEX MAP7 `+id` forms whose first operand is
   `imm32`. The generator uses it to point `ModRM.rm` at the last operand;
   `emit_trailing_imm()` takes the immediate from index 0; `render_vex()` prints the immediate
   before the register, so `uwrmsr 0x12345678, rax` round-trips.
4. **APX ND aliases as data rows + ASMONLY**: the `reg64,reg64` forms of `push`/`pushp`/`pop`/`popp`
   reuse the EVEX map4 `NDD` encoding of the existing `push2`/`push2p`/`pop2`/`pop2p`
   without changing the encoding path; because an alias must follow the other forms of its mnemonic
   and therefore sits before the `push2` family in the table, they are marked `ASMONLY` and stay out of the disassembly index,
   so the same bytes still disassemble as the canonical `push2`/`push2p`/`pop2`/`pop2p`.
5. **Reuse capability keys**: the APX aliases carry `apx`; the three MSR imm32 rows carry `x86-64`
   (`rdmsr` additionally gets `B64` to restrict it to long mode). No new ISA key is added — there is no CPUID
   evidence for a separate key, and a new key would make the default configuration reject these forms.

## Alternatives and why they were rejected

- **Handle `uwrmsr` with a general operand-swapping mechanism**: covers more future forms, but requires changing
  the matcher, encoder and disassembler's shared paths in three places, larger than one data row. Rejected.
- **Call `uwrmsr imm32,r64` NASM permissiveness and add only the other two**: ADR-0204 has fixed
  this round's scope at seven rows, and missing one would put a reject back into the audit. Rejected.
- **Add an `msrimm` capability key**: semantically more accurate, but there is no model evidence;
  a new key must be appended at the end of `[isa]` and attached to no model, so the default configuration would not see the new forms. Rejected.

## Negative consequences

- `InsnForm` gains two fields (`imm_lead`, `no_disasm`) and `FLAGS` gains two
  bits, so the generator and the C side must be synced; missing one place causes silent misalignment (which is why
  generated artefacts use C99 designated initializers only).
- `ASMONLY` only solves the table-order problem of these four rows; if an alias must later take part in disassembly,
  it has to be re-reviewed rather than having the flag simply dropped.
- `imm_lead` is currently valid only for VEX MAP7 +id; if EVEX later gains a leading
  immediate, it needs a re-review rather than straightforward reuse.

## Review triggers

- A second instruction family starts using VEX MAP7;
- EVEX or legacy SSE needs a leading immediate;
- NASM changes `uwrmsr`'s operand order or `rdmsr`'s mode gating.

## Grounds

- `~/github/netwide-assembler/nasm/x86/insns.dat` lines 459, 467, 470,
  916, 918, 925 and 927.
- `docs/comparison/insn-form-gap-audit-2026-12.md` §11 and ADR-0204.
- `docs/design-insn-tables.md` §4.1 (VEX map numbers); `AGENTS.md` §2.1
  (settle the design before writing code).
