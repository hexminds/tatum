---
title: "APX batch five: EVEX forms and REX2 expansion for the remaining arith members"
adr_id: ADR-0178
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0178 APX batch five: EVEX forms for the remaining `arith` members

- **Status** : Accepted (drafted and confirmed 2026-12-02; authorisation scope = D1–D9 and TC-240)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` , `src/lang_insn_tables.h` (regenerated), `tests/` ,
  `docs/` ; no change expected to `src/lang_asm.c` / `src/lang_disasm.c`
- **Related** : ADR-0174 (`NFOK`/`SEL`/`{evex}`/`{nf}`), ADR-0175 (NDD3/NDM/`NOOPT`), ADR-0176 (`ibs`/`iz`
  and batch division), ADR-0177 (`R2OK` and prefix replacement), ADR-0002/0003
  (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

ADR-0176 §6 defines batch five as "grouping the remaining `arith` members by NF capability":
  `or` /`and`/`sub`/`xor` with `NFOK` , `adc` /`sbb`/`cmp` without. Currently `add` has 30 APX EVEX
  rows and 11 `R2OK` traditional rows, while the other 7 have only legacy encoding:

- `or {evex} rax, rbx` , `adc {evex} rax, rbx` and 6 others report `AS266` ;
- `{nf}` on the 6 likewise reports `AS266` ;
- `{rex2}` on the 7 reports `AS267` (no `R2OK` form);
- `cmp {evex} rax, rbx` reports `AS266` .

Byte-for-byte re-verification with NASM 3.02 `-f bin` (`bits 64`) on 2026-12-02 showed that ADR-0176
  §6's grouping wording must be tightened: **`cmp` has no EVEX form** , while `adc` /`sbb` have EVEX
  forms but do not accept `{nf}` . So batch five is actually
  "6 EVEX + 7 REX2", with `cmp` getting only the REX2 expansion.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement, probes `temp/probe_b5*.asm`
  (not committed). Evidence hierarchy per ADR-0054, bytes follow NASM.

**Two-operand, three-operand and immediate forms of the six EVEX members**

| Source | NASM 3.02 | Shape |
| --- | --- | --- |
| `or {evex} rax, rbx` | `62 f4 fc 08 0b c3` | `0b/r` |
| `and {evex} rax, rbx` | `62 f4 fc 08 23 c3` | `23/r` |
| `sub {evex} rax, rbx` | `62 f4 fc 08 2b c3` | `2b/r` |
| `xor {evex} rax, rbx` | `62 f4 fc 08 33 c3` | `33/r` |
| `adc {evex} rax, rbx` | `62 f4 fc 08 13 c3` | `13/r` |
| `sbb {evex} rax, rbx` | `62 f4 fc 08 1b c3` | `1b/r` |
| `or rax, rbx, rcx` | `62 f4 fc 18 0b d9` | NDD3, `vvvv=op0` |
| `and rax, rbx, rcx` | `62 f4 fc 18 23 d9` | NDD3 |
| `sub rax, rbx, rcx` | `62 f4 fc 18 2b d9` | NDD3 |
| `xor rax, rbx, rcx` | `62 f4 fc 18 33 d9` | NDD3 |
| `adc rax, rbx, rcx` | `62 f4 fc 18 13 d9` | NDD3 |
| `sbb rax, rbx, rcx` | `62 f4 fc 18 1b d9` | NDD3 |
| `or {evex} rax, 1` | `62 f4 fc 08 83 c8 01` | `83 /1+ibs` |
| `and {evex} rax, 1` | `62 f4 fc 08 83 e0 01` | `83 /4+ibs` |
| `sub {evex} rax, 1` | `62 f4 fc 08 83 e8 01` | `83 /5+ibs` |
| `xor {evex} rax, 1` | `62 f4 fc 08 83 f0 01` | `83 /6+ibs` |
| `adc {evex} rax, 1` | `62 f4 fc 08 83 d0 01` | `83 /2+ibs` |
| `sbb {evex} rax, 1` | `62 f4 fc 08 83 d8 01` | `83 /3+ibs` |

**`{nf}` capability**

| Source | NASM 3.02 |
| --- | --- |
| `or {nf} rax, rbx` | `62 f4 fc 0c 0b c3` |
| `and {nf} rax, rbx` | `62 f4 fc 0c 23 c3` |
| `sub {nf} rax, rbx` | `62 f4 fc 0c 2b c3` |
| `xor {nf} rax, rbx` | `62 f4 fc 0c 33 c3` |
| `or {nf} rax, 1` | `62 f4 fc 0c 83 c8 01` |
| `adc {nf} rax, rbx` | rejected (`{nf} not available`) |
| `sbb {nf} rax, rbx` | rejected (`{nf} not available`) |
| `cmp {nf} rax, rbx` | rejected (`{nf} not available`) |

**REX2**

| Source | NASM 3.02 |
| --- | --- |
| `or {rex2} rax, rbx` | `d5 08 09 d8` |
| `and {rex2} rax, rbx` | `d5 08 21 d8` |
| `sub {rex2} rax, rbx` | `d5 08 29 d8` |
| `xor {rex2} rax, rbx` | `d5 08 31 d8` |
| `adc {rex2} rax, rbx` | `d5 08 11 d8` |
| `sbb {rex2} rax, rbx` | `d5 08 19 d8` |
| `cmp {rex2} rax, rbx` | `d5 08 39 d8` |
| `or rax, r16` | `d5 48 09 c0` |
| `cmp rax, r16` | `d5 48 39 c0` |
| `or {rex2} qword [rax], rbx` | `d5 08 09 18` |
| `or {rex2} rax, [rbx]` | `d5 08 0b 03` |
| `or {rex2} rcx, 0x7f` | `d5 08 83 c9 7f` |
| `or {rex2} rcx, 0x80` | `d5 08 81 c9 80 00 00 00` |
| `or {rex2} ax, bx` | `66 d5 00 09 d8` |

**Rejected shapes**

| Source | NASM 3.02 |
| --- | --- |
| `cmp {evex} rax, rbx` | rejected (`instruction not encodable with {evex} prefix`) |
| `cmp {evex} rax, 1` | rejected (same) |

**Policy difference from ADR-0176 §6** : ADR-0176 §6 puts `cmp` in the "without `NFOK` " group, which reads as
  still within batch five's EVEX scope; measurement shows `cmp {evex}` is rejected by NASM in
  both register and immediate shapes. This ADR therefore narrows batch five to 6 EVEX
  forms and gives `cmp` only the REX2 expansion. ADR-0176 is Accepted and, per AGENTS
  §10, old text is not edited; the difference is registered here and in TC-240.

## 3. Decisions

**D1 — Batch five EVEX scope = 6 forms, 30 shapes each.** `or` /`and`/`sub`/`xor`/`adc`/`sbb` get 30 rows each, with shapes fully
  isomorphic to `add` : 8 two-operand register/memory, 4 three-operand
  NDD3, 4 three-operand NDM, 7 two-operand immediate, 7 three-operand
  immediate. 180 new forms total, form count **3561 → 3741** .

**D2 — NF capability grouping.** The 30 rows of `or` /`and`/`sub`/`xor` carry `NFOK` ; the 30
  rows of `adc` /`sbb` do not. `{nf}` on `adc` /`sbb` reports
  the existing `AS265` (EVEX form exists but flags cannot be suppressed).

**D3 — No new EVEX forms for `cmp`.** `cmp {evex}` / `cmp {nf}` continue to report `AS266` (no
  EVEX form). `cmp` gets only the REX2 expansion.

**D4 — `R2OK` expanded to 7 `arith` members' 11 traditional rows each.** `or` /`adc`/`sbb`/`and`/`sub`/`xor`/`cmp` get 11 rows each, 77 total
  marked `GPR.R2OK.NONE:...` ; no new forms. `{rex2}` and EGPR
  auto-selection follow ADR-0177 D4/D5. Other families not marked `R2OK`
  are unchanged (`mov rax, r16` still `AS269` ).

**D5 — Data layout: split into three blocks, keeping forms of one mnemonic consecutive (INV-04).** The existing `$group arith {or, adc, sbb, and, sub, xor, cmp}` with 11 templates is replaced by:

The existing `$group arith {or, adc, sbb, and, sub, xor, cmp}` with 11 templates is replaced by:

1. `$group arithnf {or:08, and:20, sub:28, xor:30}` + 41 templates (11 traditional +
   30 EVEX, EVEX rows with `NFOK` );
2. `$group arithcc {adc:10, sbb:18}` + 41 templates (11 traditional +
   30 EVEX, EVEX rows without `NFOK` );
3. `cmp` 's 11 traditional rows written explicitly (with `R2OK` ), no EVEX.

Opcodes inside templates use `{p}` / `{p+1}` / `{p+2}` / `{p+3}` ; immediate group numbers must
  use `{p//8:X}` (`or` = `/1` , `adc` = `/2` , `sbb` = `/3` , `and` =
  `/4` , `sub` = `/5` , `xor` = `/6` , `cmp` = `/7` ), **not hard-coded `/0` as for `add`** .

The EVEX section's row order mirrors `add` 's 30 rows:

| Section | Shape | Type-word example | Encoding | Rows |
| --- | --- | --- | --- | --- |
| 2op r,r/m | 8-bit | `gpr8,r8/m8` | `{p+2}/r` | 1 |
| 2op r,r/m | 16/32/64 | `gpr16,r16/m16` … | `{p+3}/r` | 3 |
| 2op m,r | 8-bit | `m8,gpr8` | `{p}/s` | 1 |
| 2op m,r | 16/32/64 | `m16,gpr16` … | `{p+1}/s` | 3 |
| 3op NDD3 | 8-bit | `gpr8,r8,r8/m8` | `{p+2}/r` | 1 |
| 3op NDD3 | 16/32/64 | `gpr16,r16,r16/m16` … | `{p+3}/r` | 3 |
| 3op NDM | 8-bit | `gpr8,m8,r8` | `{p}/r` | 1 |
| 3op NDM | 16/32/64 | `gpr16,m16,r16` … | `{p+1}/r` | 3 |
| 2op imm | 8-bit | `r8/m8!,imm8` | `80/{p//8:X}+ib` | 1 |
| 2op imm | 16/32/64 `ibs` | `r16/m16!,imm` … | `83/{p//8:X}+ibs` | 3 |
| 2op imm | 16/32/64 `iz` | `r16/m16!,imm` … | `81/{p//8:X}+iz` | 3 |
| 3op imm | 8-bit | `gpr8,r8/m8,imm8` | `80/{p//8:X}+ib` | 1 |
| 3op imm | 16/32/64 `ibs` | `gpr16,r16/m16,imm` … | `83/{p//8:X}+ibs` | 3 |
| 3op imm | 16/32/64 `iz` | `gpr16,r16/m16,imm` … | `81/{p//8:X}+iz` | 3 |

2op rows carry `SEL` ; 2op imm rows carry `SEL` ; 3op rows do not carry `SEL` ; 3op imm
  rows carry `NOOPT` . `83` comes before `81` . `NFOK` appears only on the 30 rows of the `arithnf` group.

**D6 — Zero encoder changes (expected).** The EVEX path reuses `SEL` /`NFOK`/`NOOPT`/roles 4/5/`ibs`/`iz`; the REX2 path
  reuses ADR-0177's `R2OK` and `D5 payload` . If measurement reveals a
  C-code gap, change the design in the card's "deviations" section
  before touching code; do not expand scope in this card.

**D7 — Zero disassembler changes (expected).** New rows automatically enter the `insns.dat` -driven candidate index;
  `{nf}` is rendered from `aaa` bit2 and `{rex2}` from the
  `r2ok` + REX2 path. Verify round trips case by
  case, focusing on `strict word/dword` immediates and `{nf}` /`{rex2}` text.

**D8 — No new diagnostics.** Reuse `AS265` (`{nf}` with no `NFOK` form), `AS266`
  (no EVEX form), `AS267` –`AS270` (REX2), `AS166` (high-byte), `AS264`
  (EGPR memory). Negatives must pin: `adc {nf}` / `sbb {nf}`
  → `AS265` ; `cmp {evex}` / `cmp {nf}` → `AS266`
  ; `or {rex2} ah, al` → `AS166` ; `or rax, [r16]` → `AS264`
  ; `mov rax, r16` → `AS269` (unchanged in this batch).

**D9 — Gaps.** EVEX for `cmp` ; `test` ; other
  integer-promotion members `inc` /`dec`/`neg`/`not`/`shl`; REX2 for `mov` /`push`/`jmp`,
  M0=1 0F map, EGPR memory base/index —
  each gets a separate ADR/TC by family.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Keep a single `$group arith` and add 30 EVEX templates to all 7 members | `$group` has no per-member capability bit; adding `NFOK` uniformly would make `adc`/`sbb` wrongly accept `{nf}`, not adding it would deprive `or`/`and`/`sub`/`xor` of `{nf}` — both mismatch NASM bytes. |
| Write 30 explicit rows for each of the 6 (180 rows total) | Duplicates `add`'s 30 rows and requires deriving opcodes and `/N` by hand 180 times; the group template collects `{p}` and `{p//8:X}` in one place. |
| Add EVEX NF forms to `cmp` | NASM 3.02 rejects both `cmp {evex} rax, rbx` and `cmp {evex} rax, 1`, so there is no byte contract to compare against; SDM's `cmp` also has no EVEX form. |
| Split REX2 expansion into the next card | `add` can already use REX2 while `sub`/`cmp` cannot, making the `arith` family inconsistent; `R2OK` is just a flag on the same batch's rows, so splitting adds another full regression. |
| Add per-member capability bits to `$group` | Both generator and template syntax must change, an extra L2 change; the 6 members only need splitting into two groups by NF capability, at lower cost. |

## 5. Verification

- **Red phase** (before implementation): fix current state
  for `or {evex} rax, rbx` , `adc {evex} rax, rbx` , `cmp {evex} rax, rbx` ,
  `or {nf} rax, rbx` , `or {rex2} rax, rbx` (`AS266` / `AS267` ).
- **Green phase byte-for-byte** : all §2 rows identical to NASM; cover
  6 members × two-operand/NDD3/NDM/immediate, 8/16/32/64 bits, `0x7f` /`0x80` selection,
  four `{nf}` cases, seven `{rex2}` cases, memory and EGPR.
- **Negatives** : `adc {nf}` / `sbb {nf}` → `AS265` ; `cmp {evex}` /
  `cmp {nf}` → `AS266` ; `{rex2}` + `{evex}` → `AS268` ; `{rex2}`
  under `bits 32` → `AS270` ; `or {rex2} ah, al` → `AS166` ; `or rax, [r16]`
  → `AS264` ; `mov rax, r16` → `AS269` (unchanged in this batch).
- **Round trips** : EVEX disassembly text re-encodes byte-identically (including
  `{nf}` , NDD3, NDM, `strict word/dword` ); REX2 text always
  carries `{rex2}` and re-encodes byte-identically; `cmp {rex2}` round trip.
- **Gates** : `gen_insn_tables.py --check` , `check_insn_tables.py` , audit
  `--check` (form count 3561 → 3741, report must
  be synced), full Debug/Release CTest, `nasm_syntax_matrix.py` ,
  `iced_check.py` , documentation gates and `git diff --check` .

## 6. Consequences

**Positive**

- The 6 `arith` members gain APX EVEX support isomorphic to `add`
  ; `{nf}` is correctly distinguished by each instruction's flag read/write semantics.
- The 7 `arith` members have consistent REX2 behaviour; `sub r16, rax` no longer reports `AS267` .
- Data-driven, zero C-code changes, and the disassembler automatically gains decoding from the single data source.

**Negative**

- The generated table is rewritten wholesale (180 new forms) and the audit report figures and generated diff grow.
- `$group arith` must split into three blocks, with row order and comments reorganised; `/N` in templates uses
  `{p//8:X}` , and a mistake is not caught at generation time but only in byte-for-byte comparison.
- After splitting `adc` /`sbb` and `or` /`and`/`sub`/`xor` into two groups, future `arith` members must first
  be judged for NF capability to decide which group; maintainers need to know this rule.

## 7. Review triggers

- A later SDM or NASM version gives `cmp` an EVEX form.
- `$group` templates gain per-member capability bits, allowing the three blocks to be merged.
- Other integer-promotion members (`inc`/`dec`/`neg`/`not`/`shl` etc.) show NF/NDD
  shapes different from `arith` , requiring re-grouping.

## 8. Relationship to existing ADRs

- **ADR-0174** : `NFOK` /`SEL`/`{evex}`/`{nf}` semantics unchanged; this
  ADR only extends `NFOK` to `or` /`and`/`sub`/`xor`.
- **ADR-0175** : NDD3/NDM (roles 4/5) and `NOOPT` semantics
  unchanged; this ADR reuses both shapes across 6 members.
- **ADR-0176** : `ibs` /`iz`, `rN/mN!` type words and `strict` round trip
  unchanged; this ADR lands its §6 batch five and narrows `cmp` .
- **ADR-0177** : `R2OK` and prefix replacement unchanged; this ADR
  extends `R2OK` from `add` to the remaining 7 `arith` members.
- **ADR-0002/0003** : no new encoding kind, no change to row-order semantics; generated artefacts are always regenerated.

## 9. Basis

- `docs/adr/0174-apx-integer-nf-add.md` §2/§3/§6
- `docs/adr/0175-apx-add-three-operand-nd.md` §3
- `docs/adr/0176-apx-add-immediate-shapes.md` §3/§6
- `docs/adr/0177-apx-rex2-egpr-auto.md` §3
- NASM 3.02 `-f bin` measurement (probes not committed)
