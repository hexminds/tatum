---
title: APX EGPR R16–R31 integration (ADR-0170 batch three)
adr_id: ADR-0172
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0172 APX EGPR R16–R31 integration

- **Status** : Accepted (2026-12-02T01:51:08+08:00 the user chose "EGPR R16–R31"
  via option cards; 2026-12-02T02:23:34+08:00 confirmed "start work on the plan";
  2026-12-02T03:05:00+08:00 implementation completed and the "to be written" wording removed)
- **Date** : 2026-12-02
- **Affected scope** : `tools/regs.dat` , `src/lang_asm.c` ,
  `src/lang_disasm.c` , generated tables, `tests/` , `docs/`
- **Related** : ADR-0170 (three-batch boundary and D6), ADR-0171 (the two REX2 rows),
  ADR-0054 (evidence hierarchy), ADR-0003 (generated artefacts), ADR-0115 (a candidate is not a defect)

## 1. Background and problem

TC-230 (four EVEX map4 rows) and TC-231 (two REX2 rows) have both landed,
  reducing audit candidates from 20 to 14. The remaining gap in the APX
  stack family is EGPR R16–R31: `regs.dat` currently has only r0–r15, the encoder explicitly
  rejects high GPRs in two places (`emit_rex2_form()`'s `code < 16` and `render_reg()` 's `code > 15` ),
  and the EVEX map4 P0/P2 extension bits are interpreted only as R0–R15.
  This batch integrates R16–R31 into the existing four map4 and two REX2
  forms per ADR-0170 D6, adding no mnemonics and changing no capability keys.

## 2. Forensics (NASM 3.02, `-f bin` , `bits 64` )

Probe `temp/probe_apx_egpr.py` , artefacts `temp/probe-apx-egpr/` .

| Source | Bytes |
| --- | --- |
| `push2 r16, r17` | `62 fc 7c 10 ff f1` |
| `push2 r17, r16` | `62 fc 74 10 ff f0` |
| `push2 r16, r16` | `62 fc 7c 10 ff f0` |
| `push2 r31, r31` | `62 dc 04 10 ff f7` |
| `push2 rax, r16` | `62 fc 7c 18 ff f0` |
| `push2 r16, rax` | `62 f4 7c 10 ff f0` |
| `push2p r16, r17` | `62 fc fc 10 ff f1` |
| `pop2 r16, r17` | `62 fc 7c 10 8f c1` |
| `pop2p r16, r17` | `62 fc fc 10 8f c1` |
| `pushp r16` | `d5 18 50` |
| `pushp r31` | `d5 19 57` |
| `popp r31` | `d5 19 5f` |

Comparing against the R0–R15 baseline (`push2 rax,rbx`=`62 f4 7c 18 ff f3`) yields:

- **EVEX map4** : vvvv's (first operand's) bit4 is at P2 bit3 (V', inverted: this bit flips from 1
  to 0 for `r16` /`r31`); ModRM.rm's (second operand's) bit3 is at P0 bit5 (B3, inverted, flips from 1
  to 0 for `r31` ), and bit4 is at **P0 bit3** (flips from 0 to 1 for `r16`
  /`r31`, combining with the map value 4 in P0's low nibble to form `0x0C` ). P1's low
  4 bits remain `~vvvv & 0xF` , and ModRM.rm's low 3 bits remain the register number's low three bits.
- **REX2** : the payload expands from `0x08 | reg[3]`
  to `0x08 | reg[3] | (reg[4] << 4)` , i.e. `08/09` (R0–15) and
  `18/19` (R16–31); the opcode remains `50|58 + reg[2:0]` .
- **Width** : NASM rejects `push2 r16d,r17d` , `push2 r16w,r17w` , `push2 r16b,r17b` and
  `pushp r16d/w/b` ; this family only accepts r64 names and introduces no
  r16d/r16w/r16b aliases. `{rex2} pushp r16` has the same bytes as the default.

## 3. Design decisions

**D1 — `regs.dat` adds only the r64 names for r16–r31, with `apx` in the fifth column.** Each row looks like `r16 8 16 <apx>` ; `gen_cpu_tables.py` already supports code 0..31, and
  16 new `RegDef` s are added to the generated table. Do not
  add `r16d` /`r16w`/`r16b`: NASM rejects these forms in this family, and adding
  them globally would let other instructions wrongly accept high GPRs. Outside `cpu apx`
  these names are rejected through the existing register-gating path, not silently available.

**D2 — EVEX map4 encoding places the extension bits per measurement.** `emit_evex_prefix()` currently ORs only `p0_ext & 0xF0` ; map4's rm bit4 needs P0 bit3,
  so the mask is widened to `0xF8` ; when computing rm's high
  bits, `emit_evex_modrm()` routes map==4's bit4 through `0x08` while vector rm still uses
  the original `0x40` (no effect on existing AVX-512 forms). vvvv's bit4 is
  already carried by P2 bit3, so no new field is needed. The
  ModRM low 3 bits are already emitted as `code & 7` and are unchanged.

**D3 — REX2 allows high registers.** `emit_rex2_form()` drops the `code < 16` limit,
  adds the bit4 equivalent to the
  payload formula (i.e. `0x10` ), and
  raises the limit to `code <= 31` .
  The disassembler's `parse_rex2()` accepts payloads
  `08/09/18/19` and restores `reg = (opc & 7) | ((payload & 1) << 3) | (((payload >> 4) & 1) << 4)` .

**D4 — Disassembly allows GPR code>15 only in an APX context.** `render_reg()` currently rejects `r->code > 15` outright; add an `apx` flag to
  `RegRef` (default 0), set to 1 only in `render_kind12()` and
  the EVEX map4 GPR rendering path. This keeps `render_reg()` 's
  signature and all existing call sites unchanged, so non-APX instructions
  do not suddenly render r16–r31. `parse_evex()` restores P0 bit3 as
  rm bit4 and P2 bit3 as vvvv bit4 under map4.

**D5 — Gating and negatives.** R16–R31 are available only under `cpu apx` ; `bits 32/16` , non-r64
  aliases, memory/immediates and zero or two operands are still rejected per
  TC-230/TC-231. Bytes such as `d5 18 50` / `62 fc 7c 10 ff f1` are handled by the
  existing capability gating outside `cpu apx` and must not silently encode.

**D6 — Audit counts expected unchanged.** The coverage audit template uses only R0–R15; this batch adds no mnemonics/forms/capability
  keys, so candidates stay at 14 and both-sides-success at 1264; verification focuses on
  matrices, unit tests and round-trips, not on a drop in audit numbers.

**D7 — EGPR as memory base/index rejected at entry (added during implementation).** `regs.dat` is a global name table; after adding `r16` –`r31`, forms like `mov rax, [r16]`
  would be accepted by any memory form, while `emit_modrm()` emits only `code & 7` , silently
  encoding `[rax]` . §6 already lists "EGPR entering memory addressing" as requiring a
  separate ADR, but silent wrong code cannot be left: the unified `dispatch_insn()` entry
  checks OP_MEM base/index (limited to general registers of width 1/2/4/8; VSIB vector indices
  can already reach 31) and reports the new diagnostic `AS264` on a hit.
  This is not a deviation — it is the landing of §6's gap.

## 4. Rejected alternatives and reasons

- **Adding r16d/r16w/r16b aliases** : NASM rejects them in this family, and `regs.dat` is
  global, so adding them would open unintended encoding paths for other instructions.
- **Reusing vector rm's P0 bit6 for GPR bit4** : NASM's measurement shows map4 uses P0
  bit3; copying the vector path would produce different bytes.
- **Allowing code>15 for all GPR rendering** : ordinary EVEX/GPR instructions would decode illegal high registers into
  r16–r31, breaking the round-trip criterion that decoded output can be re-encoded.
- **Folding EGPR into TC-231** : the two paths' encoding bits and register gating are intertwined; mixing them in one
  card would prevent red/green phases from isolating the failing layer and would violate ADR-0170's batching agreement.

## 5. Negative consequences

- Widening `emit_evex_prefix()` 's mask affects all EVEX forms; although bytes are unchanged because existing
  `p0_ext` bit3 is always 0, full byte-comparison and goldens are still required to confirm.
- Adding a `RegRef` field and the `render_reg()` APX branch is a change across
  decode paths; a missed flag leaves R16–R31 undecodable, a wrong flag accepts illegal bytes.
- The generated table adds 16 register definitions and the register count in
  `lang_cpu_tables.h` changes; any documentation figures depending on that count must be synced.

## 6. Review triggers

- If other APX families' EVEX map4 extension bits differ from §2, this D2 special case
  must become a data field declared per form instead of continuing to hard-code `map == 4` .
- If NASM later accepts r16d/r16w/r16b stack operations, D1 needs fresh
  forensics and must state in which forms those aliases are available.
- If EGPR enters memory addressing (base/index=r16–r31), the current `emit_modrm()` takes only `code & 7` and
  a separate ADR must handle the X'/B' bits; D2 must not be reused.

## 7. Verification

- Red phase: first add 11 `tc232-*` matrix positives (all bytes
  in the §2 table) plus `test_lang_asm.c` / `test_lang_disasm.c` cases; measured
  23 assembly failures, 8 disassembly failures and 11 matrix mismatches.
- Green phase byte-for-byte: all rows of the §2 table plus
  the boundaries `pushp r24` , `popp r16` , `push2 rax,r16` and `push2 r16,rax` .
- Negatives: `push2 r16d,r17d` , `pushp r16w` , `bits 32` ,
  R16–R31 under `cpu x86-64` , `push2 [r16]` , `pushp r16, r17` .
- Gates: generated artefacts `--check` , audit `--check` , 284/284 Debug/Release CTest with
  0 warnings, no regression in the three criteria, documentation gates and `git diff --check` .
- Green phase measurements: `test_lang_asm` 12911→**12949**, `test_lang_disasm` 7923→**8023**; matrix
  1319→**1330** (1306 `same` , 0 mismatches); `REGS[]` 212→**228**; diagnostic
  codes 504→**505** (coverage 882/882); audit 1264/14/599 and `--check` unchanged.
  Both full runs showed one golden-write transient each (`golden_define_param`,
  `golden_disasm_unknown_bytes` ); single runs and whole-round reruns were
  284/284, judged a write race under `-j 16` .
