---
title: APX integer promotion family prerequisite plan and first add batch (including NF and {evex} selection)
adr_id: ADR-0174
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: false
---

# ADR-0174 APX integer promotion family prerequisite plan and first `add` batch

- **Status** : Accepted (2026-12-02T08:12:00+08:00 the user chose "do APX NF modelling"
  via option cards, then multi-selected "add all forms" to fix the scope;
  2026-12-02T08:23:00+08:00 confirmed "start work on the plan"); after implementation on 2026-12-02T08:52:00+08:00 D4
  and D5 were revised (0.1→0.2, reasons in the two "revision" paragraphs)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` , `tools/xref_access.dat` , `tools/gen_insn_tables.py`
  , `src/lang_asm.c` , `src/lang_disasm.c` , `src/lang_lex.c` (if decorators
  must pass the lexer), `tests/` , `docs/`
- **Related** : ADR-0170 (APX prerequisite and map4 first batch), ADR-0171
  (REX2), ADR-0172 (EGPR), ADR-0143 (`{vex}` statement-head prefix), ADR-0115 (candidate ≠ defect),
  ADR-0054 (evidence hierarchy), ADR-0002 (row order is semantics), ADR-0003 (generated artefacts)

## 1. Background and problem

`docs/comparison/intelxed-crosscheck-2026-12.md` §3.2 registers one semantic deviation and one to-do: APX reinterprets `EVEX.aaa` as "low
  two bits must be 0, bit2 is **NF** (No Flags)" and `EVEX.b` as **ND**
  (New Data Destination); tatum's current APX support is only the four map4 stack
  rows of ADR-0170, which use the `B1` flag to hold `EVEX.b` **constantly at 1** .

The user asked to "do APX NF modelling". **Forensics determined that NF cannot land on its own** :

1. The 6 existing APX rows in `tools/insns.dat` (`push2`/`pop2`/`push2p`/`pop2p`/`pushp`/`popp`) **write no flags** — push/pop do
   not write EFLAGS, so NF is meaningless for them. With no APX form
   that writes flags, the NF bit has no data row to attach to.
2. NF and ND share the same bytes (`EVEX.aaa` bit2 and `EVEX.b` ); building
   NF necessarily means changing `B1` 's "always 1" to ND semantics — otherwise
   `add {evex} rax, rbx` (`b=0`) cannot be emitted at all. The two are the same batch.
3. Therefore this ADR targets the "APX integer promotion family", with NF landing as one bit within it; the first batch
   selects one mnemonic, `add` , for all shapes, to avoid an unreviewable diff from pushing all eight `$group arith` members at once.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement; evidence hierarchy per ADR-0054,
  no hardware measurement, byte contract follows NASM. Probes in `temp/probe_apx_add.py` .

**Decorators and selectors**

| Source | NASM 3.02 | Note |
| --- | --- | --- |
| `add rax, rbx` | `48 01 d8` | legacy encoding, not pre-empted |
| `add {evex} rax, rbx` | `62 f4 fc 08 03 c3` | explicitly selects EVEX map4 |
| `add {nf} rax, rbx` | `62 f4 fc 0c 03 c3` | `{nf}` **implies** `{evex}` |
| `{nf} add rax, rbx` | `62 f4 fc 0c 03 c3` | prefix and post-mnemonic spellings equivalent |
| `add rax, rbx, rcx` | `62 f4 fc 18 03 d9` | three operands **need no** decorator to select APX |
| `add {rex2} rax, rbx` | `d5 08 01 d8` | REX2, mutually exclusive with `{evex}` |
| `add rax, r16` | `d5 48 01 c0` | an EGPR triggers REX2 automatically, no decorator |

**P2 bit breakdown** (`62 f4 fc 08/0c/18/1c …`): `bit4 = ND` , `bit2 = NF`
  , `bit1:0 = aaa[1:0]` must be 0. Four combinations measured:

| Spelling | P2 | Meaning |
| --- | --- | --- |
| `add {evex} rax, rbx` | `08` | ND=0 NF=0 |
| `add {evex} rax, rbx, rcx` | `18` | ND=1 NF=0 |
| `add {evex} {nf} rax, rbx` | `0c` | ND=0 NF=1 |
| `add {evex} {nf} rax, rbx, rcx` | `1c` | ND=1 NF=1 |

**NF is bound to instruction semantics, not a global switch** : `adc {evex} rax, rbx` = `62 f4 fc 08 13 c3` is encodable, but `adc {evex} {nf} …` is rejected by
  NASM ("instruction not encodable with {evex} prefix") — instructions that read CF
  cannot suppress flag writes; `cmp` /`test` reject `{nf}` likewise. `push2 {nf} rax, rbx` is
  **silently ignored** by NASM (`62 f4 7c 18 ff f3`, `aaa=0` ).

**Width and shapes** (each row changes one operand):

| Source | NASM 3.02 | Note |
| --- | --- | --- |
| `add {evex} al, bl` | `62 f4 7c 08 02 c3` | 8-bit uses `02/00`, pp=00 |
| `add {evex} ax, bx` | `62 f4 7d 08 03 c3` | pp=01 (66) |
| `add {evex} eax, ebx` | `62 f4 7c 08 03 c3` | W=0 |
| `add {evex} rax, rbx` | `62 f4 fc 08 03 c3` | W=1 |
| `add {evex} [rbx], rax` | `62 f4 fc 08 01 03` | store form `01 /r` |
| `add {evex} rax, [rbx]` | `62 f4 fc 08 03 03` | load form `03 /r` |
| `add {evex} rax, 5` | `62 f4 fc 08 83 c0 05` | `83 /0 ib` |
| `add {evex} rax, 0x1234` | `62 f4 fc 08 81 c0 34 12` | `81 /0 iz` |
| `add {evex} [rbx], 5` | `62 f4 7d 08 83 03 05` | bare memory defaults to **dword** (W=0) |
| `add {evex} rax, [rbx+r16*2]` | `62 f4 f8 08 03 04 43` | EGPR index changes P1 bit2 |

**tatum current state (red phase measurements)**

| Spelling | tatum | Diagnostic |
| --- | --- | --- |
| `add {evex} rax, rbx` | rejected | `AS122 decorator must follow an operand` |
| `add {nf} rax, rbx` | rejected | `AS122` |
| `{nf} add rax, rbx` | rejected | `AS165 expected label, directive or instruction` |
| `add rax, rbx, rcx` | rejected | `AS081 instruction 'add' expects 2 operands, got 3` |
| `add {rex2} rax, rbx` | rejected | `AS122` |
| `add rax, r16` | **accepted but wrong bytes**: `4c 01 c0` (= `add rax, r8`) | no diagnostic, silent truncation |

The last row is an **independent defect** (not introduced by this ADR): `regs.dat` already has the EGPR names (ADR-0172), but
  traditional `add` takes only `code & 7` on the REX path, silently encoding `r16` as `r8` . This ADR lists
  it as a must-fix in batch three (§6), and batch one must not leave that path silently passing.

## 3. Design decisions

**D1 — NF is not a standalone item; it lands with the "APX integer promotion family".** The first batch does only all EVEX two-operand shapes of one mnemonic,
  `add` (register/memory/immediate × 8/16/32/64 bits); three-operand NDD and REX2 belong to batches two
  and three. Reason: pushing all eight `$group arith` mnemonics at once makes the diff
  unreadable; `add` covers all shapes and later family members only need copied rows.

**D2 — Add two decorators + one new flag, remove `B1`.**

- `{evex}` : recognised only at the **statement head** (like `{vex}` in
  ADR-0143) or immediately after the mnemonic, case-insensitive, idempotent on repetition,
  **form filtering only** (only EVEX forms may match), emits no bytes itself.
- `{nf}` : same position rules; means "only forms with the `NFOK` flag may match,
  and set `EVEX.aaa` bit2 to 1"; **implies `{evex}`** (§2 measurement), mutually exclusive with `{rex2}` .
- `NFOK` : a data-row flag declaring that the form allows NF;
  a form without `NFOK` receiving `{nf}` reports `AS265` (new diagnostic code), **not following NASM's silent ignore of `push2 {nf}`**
  (see §4). `{evex}` on a mnemonic with no EVEX form reports `AS266`
  ; both place the diagnostic at the decorator's own source position (INV-06).
- `B1` removed: `EVEX.b` is now derived by **role** — when `kind == EVEX && role == NDD` , b=1 (ND), otherwise
  b=0. ADR-0170 D2's "B1 always 1" was a misreading of ND and is corrected here
  (ADR-0170 itself is unchanged; the revision record is in its §6 and this ADR's §7).

**D3 — `aaa`'s low two bits must be 0; NF consumes only bit2.** The encoder writes `aaa = nf ? 4 : 0` on the EVEX path; a mask `{k}` coexisting
  with an APX form reports the existing `AS213` (`NM` was already filled in
  by ADR-0170's first batch). On the disassembly side `aaa & 3 != 0` falls back to `db`
  (TC-234 already implemented), and `aaa & 4` with an `NFOK` form renders `{nf}` .

**D4 — Three operands need a new role.** Existing roles are only 0 (vvvv reserved), 1
  (NDS, vvvv=op1), 2 (NDD, vvvv=op0 and rm=op1), 3 (NDS3,
  vvvv=op2 and rm=op1). The APX three-operand register form
  has vvvv=op0, **reg=op1** , rm=op2; none of the
  four matches, so role=4 (`NDD3`) must be added.

> **Revision (0.2)** : the initial D4 defined role=4/5
>   as "declared in batch one but not
>   used"; implementation landed them together with the
>   data rows, so actual usage now
>   starts in the batch-two ADR (ADR-0175).

**D5 — Data-row placement and row order.** The generator requires forms of the same mnemonic to be consecutive and EVEX rows to follow the
  non-EVEX rows of the same mnemonic; `$group arith` expands as "member × template" interleaved, so `add` 's EVEX rows
  cannot be inserted inside the group — before the group makes `add` non-consecutive with the expanded rows
  ("forms of 'add' must be consecutive"), after the group reports "EVEX form ... must follow the non-EVEX
  form". Therefore `add` is **split out of `$group arith`** (the group definition drops the `add` member), the 11 traditional rows are
  written out explicitly per template, and the EVEX rows follow immediately. The default spelling still hits the
  traditional row (`add rax, rbx` = `48 01 d8` ); only `{evex}` /`{nf}` filtering selects an EVEX row; a
  `SEL` flag further removes EVEX rows from implicit matching, so semantics do not depend on row-order coincidence.

Width **must be written per bucket** : `gprW` /`gprmW` do not work on the EVEX path —
  `gprmW` prevents the disassembler from resolving register width, and `rm64` reports `AS120` on
  an explicit `qword` . Loads use `gpr8,r8/m8` and `gpr16/32/64,r16/32/64/m16/32/64` (`02`/`03`); stores use `m8/16/32/64,gpr8/16/32/64`
  (`00`/`01` + `/s` ), for **8 rows** → forms 3531→**3539**, mnemonics still 1713.

> **Revision (0.2)** : the initial version estimated "placement after the group-expansion block" and "12 rows, forms→3543". During implementation the group expansion's row-order
>   constraint made that placement impossible, so the group was split (cost: `arith` loses a member, `add` 's traditional rows change from
>   template-generated to explicitly written, and form indices after `add` shift by about 2100 lines of diff, semantics unchanged); the row
>   count also dropped from 12 to 8 — the initial version counted three rows for the 16/32/64 buckets, but each
>   needs one load and one store row while 8-bit is no longer split out, a net reduction of 4 rows.

**D6 — Disassembly must round-trip.** Three outputs:

- `ND=0` , `NF=0` : output `{evex} add rax, rbx` (**the `{evex}` must be
  present**, otherwise re-encoding hits the traditional row and changes bytes).
- `NF=1` : output `{nf} add rax, rbx` (`{nf}` implies `{evex}` , not written twice).
- `ND=1` : three operands need no decorator by themselves.

NASM's `ndisasm` outputs only `add rax,rbx` (not round-trippable); this ADR **does not follow** it; the reason is that round-trip
  is an existing hard constraint (ADR-0173 already reworked once because of a broken round trip).

**D7 — `{rex2}` and EGPR auto-selection belong to batch three.** Measurement gives `add {rex2} rax, rbx` = `d5 08 01 d8` , isomorphic to `pushp` 's kind=12 (`InsnForm.opc`
  stores base opcode `01` ); `add rax, r16` 's automatic REX2 is a **behaviour fix**
  , not a new capability, and must fix the silent truncation of
  `r16` as an `add` operand along with it (last row of §2).

**D8 — Explicit gaps.** This ADR does not cover: APX forms of
  `adc` /`sbb`/`cmp`/`test` (different NF semantics, separate batch); `imul` /`shl`/`shr`/`sar`/`inc`/`dec`/`neg`/`not`;
  EVEX.aaa's SCC (`{scc}`) field; the diagnostic for `{evex}`
  and `{vex}` appearing together; colon forms (`add rax:rbx`).

## 4. Rejected alternatives and reasons

- **Only doing the NF bit and decorator, no instructions** : NF has no form to attach to (§1 item
  1), the mechanism spins with nothing to test — zero delivery.
- **Making NF a global decorator without checking `NFOK`** : `adc {evex} {nf}` would be encoded by tatum while NASM rejects
  it, i.e. "looser than NASM", violating INV-01 and the byte criterion.
- **Following NASM's silent ignore of `push2 {nf}`** : `push2` writes no flags and `{nf}` is an invalid intent; silent acceptance
  makes the user think suppression took effect. This ADR chooses to report an error and
  registers it as an **intentional deviation** (matrix label `gap:AS265` ), same policy as existing deviations.
- **Keeping `B1` and adding an `NF` flag** : `add {evex} rax, rbx` needs `b=0` , directly conflicting with `B1` always 1; a
  second `B0` flag would be needed — two flags for one bit, and the
  disassembler could not tell them apart. Role derivation is the only self-consistent solution.
- **Doing all eight `arith` mnemonics at once** : `$group` has no per-member capability bit, `adc` /`sbb`/`cmp` cannot carry `NFOK`
  and must be split into explicit rows; eight × 8 shapes ≈ 64 rows
  is unreviewable in red/green phases and conflicts with the "one commit per batch" rhythm.

## 5. Verification (first batch)

- Red phase: `tc235-*` matrix with 8 positives (`{evex}`/`{nf}` × 8/16/32/64-bit, load/store, `{nf}`
  prefix and suffix spellings) and 4 negatives (`{nf}` on `adc` other than `add`
  , `{nf}` on `push2` , `{evex}` on `lea` , `{evex}` under `bits 32`
  ), confirming current blanket rejection (in practice 7 spellings report `AS122` /`AS165`/`AS081`).
- Green phase byte-for-byte from the §2 table; plus `r8` /`r9`
  and `rsi` /`rdi` cross-cases to verify ModRM and REX bits.
- Disassembly round trips: `62 f4 fc 08 03 c3` → `{evex} add rax, rbx` → `62 f4 fc 08 03 c3`
  ; `62 f4 fc 0c 03 c3` → `{nf} add rax, rbx` → same bytes; `aaa = 1/2/3` still
  fall to `db` (covered by TC-234, may not regress).
- Generated artefacts: `gen_insn_tables.py --check` , `check_insn_tables.py` ; audit snapshot `--check` byte-identical
  (APX `add` is not in the audit template, counts unchanged).
- Full run: 284/284 in both Debug and Release, 0 warnings; no
  regression in the three criteria; documentation gates and `git diff --check` all green.
- Implementation results: `test_lang_asm` 12991→**13026**, `test_lang_disasm` 8099→**8140**, matrix 1343→**1355**
  (1324 byte-identical, 1329 NASM-accepted, 0 mismatches); diagnostic codes 505→**507**,
  call sites 881→**883**; audit 1268/10/599 with byte-identical `--check` .

## 6. Later batches (within this ADR, separate TCs)

1. **Batch two** : role=4/5 landing + `add` three-operand ND forms (including
   the `83 /0` variant of `ra, rb, imm8` ), with three-operand disassembly rendering.
2. **Batch three** : `add {rex2}` and EGPR auto-selection; in the same batch fix `add rax, r16` 's silent truncation
   (it must go REX2, or report an error when unsupported, never emit `r8` 's bytes).
3. **Batch four** : the remaining `arith` members grouped by NF capability — `or`
   /`and`/`sub`/`xor` with `NFOK` , `adc` /`sbb`/`cmp` without; `inc` /`dec`/`neg`/`not`/`shl` etc. evaluated separately.

## 7. Negative consequences

- **Removing `B1` touches an accepted encoding path** : `evexb` changes from "flag-driven" to "role-derived"; the four `push2` /`pop2` rows should keep their
  bytes, but the change lands at `emit_evex_prefix()` call sites — "old code was touched". Mitigation: lock
  the four unchanged bytes as the first regression gate, fixing bytes in the red phase first.
- **Decorator count rises to four** (`{vex}`/`{evex}`/`{nf}`/`{rex2}`, the last in batch three), and the combination semantics
  (`{nf}` implies `{evex}` , `{evex}` mutually exclusive with `{rex2}` ) need
  a clear diagnostic matrix; every extra rule is another error site.
- **Disassembly output disagrees with `ndisasm`** : this ADR makes tatum output `{evex}` while `ndisasm`
  does not; users comparing text will see a difference that
  documentation must attribute (the round-trip constraint is tatum's, not NASM's).
- **One more intentional deviation** : `push2 {nf}` reports an error while NASM silently ignores it; the matrix needs a
  new `deviation` label; the longer the deviation list, the more "byte-identical to NASM" needs qualification.
- **`gprW` width derivation indeed fails on the EVEX path** (confirmed in implementation, see D5 revision): 16/32/64 must be written per width, four rows each for
  load and store. Row count went from an estimated 12 to 8, but the generated-artefact diff grows
  because of group splitting, and review cost sits mainly in the shifted form indices after `add` .

## 8. Relationship to existing ADRs

- **Correction of ADR-0170 D2** : that decision wrote `EVEX.b` as `B1` (always 1); measurement shows `EVEX.b` is ND
  — `add {evex} rax, rbx` has P2 = `0x08` . ADRs are frozen, not edited directly; the `B1` flag
  is replaced by role derivation in D2, and ADR-0170 §6's follow-up item is landed here.
- ADR-0171 (REX2 kind=12) is inherited; batch three only adds data rows and auto-selection for `add` .
- ADR-0172 (EGPR) is inherited; this ADR adds no register names, only fixes truncation on the `add` path.
