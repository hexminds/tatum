---
title: APX PUSH2/POP2 family prerequisite plan and first batch of EVEX map4 gap-fill
adr_id: ADR-0170
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0170 APX PUSH2/POP2 family prerequisite plan and first batch of EVEX map4 gap-fill

- **Status** : Accepted (2026-12-02T00:27:19+08:00 the user chose the "APX push2 prerequisite plan"
  via option cards; 2026-12-02T00:51:35+08:00 confirmed "start work on the plan"; 2026-12-02T01:04:33+08:00 the first
  TC-230 implementation completed with full verification passing; this ADR sets the scope and
  batches, and the first batch covers only the four EVEX map4 rows)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/cpus.dat` , `tools/insns.dat` , `tools/xref_access.dat`
  , `tools/regs.dat` , the two generated tables, `tools/gen_insn_tables.py`
  , `src/lang_asm.c` , `src/lang_disasm.c` , `tests/` , `docs/`
- **Related** : ADR-0115 (audit D5: a candidate is not a
  defect), ADR-0054 (evidence hierarchy), ADR-0003 (generated artefacts), ADR-0065 (xref), ADR-0133
  (EVEX map5/6), ADR-0153 (new encoding kind), ADR-0143 (NASM explicit prefix)

## 1. Background and problem

Of the 20 remaining audit candidates, 6 are APX stack operations: `push2` / `pop2` / `push2p` / `pop2p`
  / `pushp` / `popp` . They are the only real instruction family still unimplemented; the other 14
  are NASM default-width inferences or already-judged odd cases / intentional deviations (handled in other batches or registered).

Forensics on 2026-12-01 determined that these 6 are not a 'pure data row' gap-fill: they span two encodings
  (EVEX map4 and REX2) and depend on APX EGPR R16–R31. The user had chosen the three future-ISA instructions
  first; this round re-selected the APX family but asked for a prerequisite plan first, so this ADR
  sets the boundary and batches, with the first batch covering only the lowest-risk four EVEX map4 rows.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement; evidence hierarchy
  per ADR-0054, no hardware measurement, byte contract follows NASM. Probes
  are in `temp/probe_apx*.py` , raw artefacts in `temp/probe-apx/` .

| Source | NASM 3.02 bytes | Encoding |
| --- | --- | --- |
| `push2 rax, rbx` | `62 f4 7c 18 ff f3` | EVEX map4, NP, W0, `FF /6` |
| `push2p rax, rbx` | `62 f4 fc 18 ff f3` | EVEX map4, NP, W1, `FF /6` |
| `pop2 rax, rbx` | `62 f4 7c 18 8f c3` | EVEX map4, NP, W0, `8F /0` |
| `pop2p rax, rbx` | `62 f4 fc 18 8f c3` | EVEX map4, NP, W1, `8F /0` |
| `pushp rax` | `d5 08 50` | REX2 prefix `D5` + payload `08`, opcode `50+reg` |
| `popp rax` | `d5 08 58` | REX2 prefix `D5` + payload `08`, opcode `58+reg` |

Cross-validation (changing only one operand):

- `push2 rbx, rax` = `62 f4 64 18 ff f0` : P1 changes from `7c` to `64`
  , showing **the first operand is in vvvv** (NDD) and the second in ModRM.rm; `push2 rax, rbx` has
  P1=`7c` (vvvv reserved value `1111` → rax), ModRM=`f3` (`/6`, rm=rbx).
- `pop2 rbx, rax` = `62 f4 64 18 8f c0` : isomorphic, `/0` fixed group.
- `push2p` / `pop2p` differ from `push2` / `pop2` only by setting P1's
  W bit from 0 to 1 (`7c` → `fc` ); the map
  is still 4 — **this family needs no map12** , correcting the earlier coarse "map4/map12" description.
- `{evex} push2` bytes match the default; `{rex2} push2` is rejected by NASM.
  `{rex2} pushp` bytes match the default; `{evex} pushp` is rejected. Explicit prefixes
  are optional decoration and are not in the first batch.
- EGPR examples: `push2 r16, r17` = `62 fc 7c 10 ff f1` , `pushp r16` =
  `d5 18 50` , `popp r31` = `d5 19 5f` . The existing EVEX
  prefix generator can already write P0 high bits and
  P2.V' bit4; **what is missing is the r16–r31 names and gating in regs.dat** , not the EVEX fields themselves.
- tatum current state: all six report `AS121` ; `r16` /`r17`/`r31` (including `r16d` /`r16w`)
  are not accepted at the lexer level; `cpus.dat` has no `apx` key; the generator's
  `MAP` and `ENC_EVEX_RE` have no `M4` ; the disassembler's `parse_evex()` explicitly rejects `mm == 4` .

## 3. Design decisions

**D1 — Three batches, first batch only the four EVEX map4 rows.** TC-230 adds the traditional 64-bit GPR (R0–R15) forms of `push2` /
  `pop2` / `push2p` / `pop2p` ; the REX2 path for `pushp` /
  `popp` and EGPR R16–R31 each get separate ADRs/TCs. The first batch closes
  4 audit candidates (20→16) without changing the `AS121` status of `pushp` /`popp`.

**D2 — Four data rows in the first batch, roles NDD + fixed group.** Append to `tools/insns.dat` :

```text
push2    r64,r64   EVEX.LIG.NDD.B1.NP.M4:FF/6    apx
push2p   r64,r64   EVEX.LIG.NDD.B1.W.NP.M4:FF/6  apx
pop2     r64,r64   EVEX.LIG.NDD.B1.NP.M4:8F/0    apx
pop2p    r64,r64   EVEX.LIG.NDD.B1.W.NP.M4:8F/0  apx
```

`NDD` (role=2) puts vvvv as the first operand and ModRM.rm as the
  second, matching the cross-validation in §2; the four appended rows follow
  the existing `push2` /`pop2` forms. `B1` marks `EVEX.b` as hard-wired to
  1; `EVEX.aaa` low two bits must be 0 (NF not enabled).
  The first batch adds no capability key and does not change
  `cpus.dat` (it reuses the `apx` key from the ADR-0170 prerequisite decision).

**D3 — Minimal generator and disassembler changes.** The generator's `MAP` and `ENC_EVEX_RE` need
  `M4` added; the disassembler's `parse_evex()` must stop
  rejecting `mm == 4` and decode the map4 roles.
  No new encoding kind is introduced, and
  `insns.dat` remains the single source of truth.

**D4 — Capability key `apx` appended at the end of `[isa]`.** `cpus.dat` adds the `apx` key; per the generator hard constraint
  the new key goes at the end of `[isa]` to
  avoid reordering subsequent masks. The four data rows carry the
  `apx` key, so they are only available under `cpu apx` .

**D5 — REX2 batch gets a separate encoding kind.** The `D5 <payload> <opc>` of `pushp` /`popp` is neither the existing `FIXED` (opcode varies with
  the register) nor VEX/EVEX/XOP; a separate kind (planned `kind=12` ) is needed to express
  the payload's R'/B bits and the `50+reg` /`58+reg` register encoding, with long-mode `D5` recognition
  in the disassembler. Batch two covers only R0–R15; EGPR is left to batch three.

**D6 — EGPR batch gated via the fifth column of `regs.dat`.** `r16` –`r31` and aliases such as `r16d` /`r16w`/`r16b` are appended to `tools/regs.dat`
  with `apx` in the fifth column; high GPRs must not be silently
  accepted without `cpu apx` . The encoder's EVEX path already has the bit4
  field; the REX2 path is covered by the new kind in D5.

**D7 — Explicit gaps.** Colon forms such as `push2 rax:rbx` are accepted by NASM but `pop2 rax:rbx` = `62 f4 64 18 8f c0`
  differs from the comma form, so their semantics need separate forensics and are
  out of scope; `{evex}` / `{rex2}` explicit prefixes and imm/memory/three-operand negatives are likewise
  left out (negatives only assert rejection). No expansion to other APX instruction families.

## 4. Rejected alternatives and reasons

- **Completing all six at once** : the new REX2 kind, EGPR lexer entries and EVEX map4 would be mixed in one card, so red/green
  phases could not isolate the failing layer; splitting into three batches by encoding mechanism lets the first batch roll back independently.
- **Data rows only** : the generator's `MAP` and the disassembler's `parse_evex()` both hard-code the legal map set; adding only
  data rows would report "unknown map" or fall back to `db` , so both places must change.
- **Expressing REX2 with a `FIXED` prefix** : both the payload and opcode of `pushp rax` and `pushp r17` vary with the
  register; `FIXED` can only emit constant bytes and would spawn a pile of special cases.
- **Adding EGPR names without a capability key** : that would falsely advertise encodability on CPUs without APX, violating INV-01;
  `regs.dat` already has a fifth column, so dropping the gating has no justification.

## 5. Verification (first batch)

- Red phase: first add 4 positive and negative `tc230-*` matrix cases and confirm `AS121` is still reported.
- Green phase byte-for-byte expectations (§2 table): `push2 rax,rbx` , `push2p rax,rbx`
  , `pop2 rax,rbx` , `pop2p rax,rbx` plus `r8/r9` and `rbx/rax` cross-cases.
- Negatives: `push2 rax,[rbx]` , `push2 rax,1` , `push2 rax` , `push2 eax,ebx` ,
  `push2 ax,bx` , `push2` under `bits 32` ; `pushp` /`popp` still report
  `AS121` and must not accidentally match an EVEX row.
- Generated artefacts: `--check` for `gen_insn_tables.py` and `gen_cpu_tables.py` ,
  `tests/check_insn_tables.py` ; audit 20→16 with byte-identical `--check` .
- Full run: 284/284 in both Debug and Release, 0 warnings; the
  three criteria do not regress; documentation gates and `git diff --check` all green.

## 6. Later batches (within this ADR, separate TCs)

1. **Batch two** : the REX2 kind and `pushp` /`popp` (R0–R15), candidates 16→14.
2. **Batch three** : `regs.dat` names for EGPR R16–R31, capability gating, register encoding on both the EVEX
   and REX2 paths, and disassembly rendering; candidate count unchanged (the audit template uses only R0–R15).
