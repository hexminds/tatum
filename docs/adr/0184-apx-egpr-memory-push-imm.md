---
title: "APX batch eleven: EGPR memory base/index and `push` immediates"
adr_id: ADR-0184
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0184 APX batch eleven: EGPR memory base/index and `push` immediates

- **Status**: Accepted (2026-12-02 the user asked to "continue per ADR-0183 D5 with EGPR
  memory base and push/pop immediate support"; authorisation scope = D1–D6 of this ADR and TC-246)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`,
  `src/lang_insn_tables.h` (regenerated), `src/lang_asm.c`, `src/lang_disasm.c`, `tests/`,
  `docs/`; this changes the assembler and disassembler (unlike the pure data-row work of TC-245)
- **Related**: ADR-0183 D5 (gap list), ADR-0177 (generic REX2), ADR-0172
  D7 (the old `AS264` restriction), ADR-0180 D3/D4, ADR-0002 (row order),
  ADR-0032 D2 (`[reg*s]` address compression), ADR-0054 (evidence hierarchy)

## 1. Background and problem

ADR-0172 D7 rules that an EGPR (r16–r31) cannot serve as a memory base/index, and the
encoding entry rejects it uniformly with `AS264`; ADR-0181 D6 / ADR-0182 D6 / ADR-0183
D5 kept "EGPR memory base/index" and "`push`/`pop` immediates" open. Current behaviour:

- `{rex2} mov rax, [r16]`,
  `inc qword [r16]` and `shl qword [r16], 1` report `AS264`;
- `{rex2} push 1` reports `AS105` (no matching form);
- the disassembler can only fall back to `db` for bytes such as `D5 18 8B 00`.

NASM 3.02 accepts all of them. Following the gap list in ADR-0183 D5, this batch
opens EGPR base/index for the **legacy GPR forms already marked `R2OK`** and marks the
two `push imm` rows `R2OK`; it adds no forms, no encoding kinds and no diagnostic codes.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/egpr_probe_*.asm` (not committed). Payload bit order:
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`.

| Source | Bytes | Note |
| --- | --- | --- |
| `{rex2} mov rax, [r16]` | `D5 18 8B 00` | B4=1 |
| `{rex2} mov rax, [r17]` | `D5 18 8B 01` | B3=1 |
| `{rex2} mov rax, [r20]` | `D5 18 8B 04 24` | base low 3 bits = 4, SIB |
| `{rex2} mov rax, [r21]` | `D5 18 8B 45 00` | base low 3 bits = 5, forced disp8=0 |
| `{rex2} mov rax, [r16+8]` | `D5 18 8B 40 08` | disp8 |
| `{rex2} mov rax, [r16+r17*2]` | `D5 38 8B 04 48` | B4+X4 |
| `{rex2} mov rax, [r16+r20*2]` | `D5 38 8B 04 60` | index low 3 bits = 4 and X4 |
| `{rex2} mov rax, [rbx+r16*2]` | `D5 28 8B 04 43` | X4 only |
| `{rex2} mov rax, [r16+r21*4+0x1234]` | `D5 38 8B 84 A8 34 12 00 00` | disp32 |
| `{rex2} mov [r16], rax` | `D5 18 89 00` | store |
| `{rex2} mov qword [r16], 1` | `D5 18 C7 00 01 00 00 00` | memory immediate |
| `{rex2} inc qword [r16]` | `D5 18 FF 00` | TC-245 family |
| `{rex2} shl qword [r16], 1` | `D5 18 D1 20` | implicit 1 |
| `{rex2} push qword [r16]` | `D5 10 FF 30` | D64: W=0 |
| `{rex2} pop qword [r16]` | `D5 10 8F 00` | D64 |
| `{rex2} imul rax, [r16]` | `D5 98 AF 00` | M0=1 0F map with B4 |
| `{rex2} test [r16], rax` | `D5 18 85 00` | map0 |
| `{rex2} mov rax, [r16*2]` | `D5 38 8B 04 00` | `[reg*2]` compressed into base+index |
| `{rex2} mov rax, [r16*4]` | `D5 28 8B 04 85 00 00 00 00` | no-base SIB with disp32 |
| `{rex2} mov rax, [r31]` | `D5 19 8B 07` | B3+B4 |
| `{rex2} push 1` / `push {rex2} 1` | `D5 00 6A 01` | W=0 |
| `{rex2} push 0x7f` | `D5 00 6A 7F` | ibs |
| `{rex2} push 0x80` | `D5 00 68 80 00 00 00` | iz |
| `{rex2} push 0x1234` | `D5 00 68 34 12 00 00` | iz |
| `{rex2} push 0xffffffff` | `D5 00 6A FF` | ibs (sign extension round-trips) |
| `lea rax, [r16]` | `D5 18 8D 00` | **left open by this batch** (`lea` is not marked `R2OK`) |

Conclusion: an EGPR base/index is "the same legacy form with the REX2 prefix"; the low 3
bits still live in ModRM/SIB and bit4 goes into the payload; the existing `[reg*s]` address
compression (ADR-0032 D2) and the forced disp8 when the base's low 3 bits = 5 are reused unchanged.

## 3. Decisions

**D1 — EGPR memory base/index is opened only for legacy GPR forms marked `R2OK`.**
No data row changes; the entry interception of `AS264` is deleted and the `r2ok` filter in the
matching phase takes over. A memory EGPR is still rejected at form level with `AS264` (that
form has no B4/X4 to carry bit4), and a register EGPR that misses an `R2OK` form reports
`AS269`. Forms not marked `R2OK`, such as `lea`, `shld`/`shrd` and the `bt` family, are still rejected.

**D2 — encoding: B4/X4 enter the payload.**
`mem_analyze()`'s `rex_b`/`rex_x` still mean bit3 only; the payload gains
`0x10` (base bit4) and `0x20` (index bit4). ModRM/SIB only write the low 3 bits
and `emit_modrm()` is unchanged. r20/r28 (low 3 bits = 4) may serve as an index:
the `code == 4` rejection covers only rsp/r12, following the existing criterion.

**D3 — the trigger condition extends to memory base/index.**
REX2 is used when `{rex2}` is present, or any operand is an EGPR register, or the memory
base/index is an EGPR. At matching time a memory EGPR admits only forms of "kind 4 (GPR) and
`r2ok`"; EVEX/VEX/SSE forms have no EGPR base encoding bit and must be skipped rather than
silently truncated. The APX capability gate for an EGPR memory operand reuses `reg_cpu_allows()` (`AS085`).

**D4 — mark the two `push imm` rows `R2OK`.**
`push imm GPR.NONE:6A/n+ibs` and `push imm GPR.NONE:68/n+iz`. W=0: the `ibs` row derives
width 0, the `iz` row gets 4 from `imm_target_width()` (bits 64), and neither triggers
REX.W. `pop` has no immediate form so it is unchanged, and the segment-register rows stay open.

**D5 — the disassembler decodes B4/X4.**
`parse_rex2()` records payload bit4 as memory base bit4 and bit5 as index bit4;
`decode_modrm()` adds those two bits to the base and index in both the SIB and no-SIB
cases, and when the index field's low 3 bits = 4 it uses X4 to decide whether the index is
an EGPR. `render_mem()` renders r16–r31 with `render_reg_apx()` in a REX2 context. Forms that
are not `r2ok` still fall back to `db` via candidate filtering; `mod=00 rm=101 + B4` and SIB
base=101 + B4 are rejected outright so that a bit which cannot be re-encoded is never dropped.

**D6 — left open.**
The EGPR memory forms of `lea`, `shld`/`shrd` and `bt`/`bts`/`btr`/`btc`;
the segment registers of `push`/`pop` and `pop` immediates (which do not
exist); 32-bit EGPR addresses under `0x67` (the data table has no `r16d`-style
name); and combining `{rex2}` with `{vex}`/`{evex}`. Each gets a separate ADR/TC.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Support only EGPR base and not EGPR index | NASM uses the same B4/X4 bits for both; splitting would make `[r16+r17*2]` an error while `[r16]` works, and the matrix would need labels split by bit. |
| Let EVEX catch EGPR memory | An EVEX memory base has only 3 bits (VSIB's V' extends vector indexes only) and cannot express GPR bit4. |
| Mark `lea` `R2OK` as well | REX2 support for `lea` is a separate trade-off (ADR-0180 D4) and would widen this batch's verification surface; this batch does only the two items named by D5. |
| Add REX2-specific data rows for `push imm` | Same as ADR-0177 D1: same opcode and same immediate, differing only in the prefix; duplication would change the form count and lose row-order reuse. |
| Keep the disassembler falling back to `db` for B4/X4 | The assembler already emits these bytes, and falling back to `db` breaks the "output can be re-encoded" round-trip criterion. |

## 5. Consequences

**Positive**

- Every family already marked `R2OK` — `mov`/arith/`test`/`imul`/unary
  and shifts/`push`/`pop` — accepts an EGPR base/index and `{rex2} push imm`;
- the assembler gains only two payload bits and one EGPR
  detection, and the disassembler only two bits plus one rendering dispatch;
- the disassembler decodes the `D5` EGPR memory bytes into re-encodable text.

**Negative**

- "EGPR memory is available only for `R2OK` forms" is a row-level rule, so
  `lea rax, [r16]` still reports `AS269` and the expansion must continue family by family;
- `AS264` is no longer emitted at the entry but rejects memory EGPR at form
  level (`lea rax, [r16]` and the like); the diagnostic semantics are unchanged;
- the disassembler must additionally refuse combinations such as `mod=00 rm=101 + B4` that cannot be re-encoded.

## 6. Review triggers

- A later SDM/NASM version changes the B4/X4 semantics of REX2 or the EGPR index rules;
- `lea`/`shld`/`shrd`/`bt` families get their own batch;
- 32-bit EGPR addresses under `0x67` gain register-name support;
- the semantics or emission site of `AS264` change again;

## 7. Basis

- Gaps: ADR-0183 D5, ADR-0182 D6, ADR-0181 D6, ADR-0177 D8.
- Old restriction: ADR-0172 D7 (`AS264`).
- Mechanism: `mem_analyze()` / `emit_gpr_form()`
  in `src/lang_asm.c`, `parse_rex2()` /
  `decode_modrm()` / `render_mem()` in `src/lang_disasm.c`.
- Address compression: ADR-0032 D2.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/egpr_probe_*.asm`, not committed).
