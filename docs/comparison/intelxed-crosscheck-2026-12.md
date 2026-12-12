---
title: Intel XED as a Cross-Verification Source (2026-12)
doc_id: COMPARE-INTELXED
version: 0.4
status: Archived
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# Intel XED as a Cross-Verification Source

> **This document is a comparison and evidence reference, not an authoritative source for behavior.** Where it conflicts with
> [`../design-insn-tables.md`](../design-insn-tables.md) or
> [`../syntax-v0.1.md`](../syntax-v0.1.md), those win;
> landing decisions get their own ADR (ADR-0008).
>
> **The criteria are unchanged**: the three criteria (NASM syntax matrix, macro matrix, corpus) remain byte-for-byte identical
> to NASM 3.02. XED **does not enter the criteria** and serves only as a third kind of corroboration — when NASM's behavior looks
> suspicious, or when we need to tell "is this a NASM quirk or an x86 structural constraint", it is used to adjudicate semantics.

## 0. Conclusions

XED's value to this project concentrates in three places, **none of which involves copying data or changing the architecture**:

1. **Rule-shaped formulation of field reinterpretation**: APX redefines EVEX's b/aaa bits as ND/NF,
   and XED writes the whole chain — "old semantics → new semantics → cleanup action → rejection condition" — using naming rules
   (`EVAPX()`, `APX_EVEX_BYTE3_ENC()`) plus explicit `error` branches, which can be used directly as a check list.
2. **Corner rules of encoding decisions**: ModRM/SIB padding displacement, mandatory SIB, and the REXB/REXB4 landing points for
   r16–r31 are written by XED as "match condition → action" tables, well suited to reverse-checking case coverage.
3. **Full attribute dump on failure**: XED tests print internal fields such as EASZ/EOSZ/MAP/
   DISP_WIDTH/POS_* whenever a round trip disagrees, and this can be borrowed directly to improve this project's audit diagnostics.

Not borrowable: data sharding, the uISA intermediate layer, and the three-tier ICLASS/IFORM/DISASM naming
(reasons in §4.3).

## 1. Source, Version and Read-Only Convention

| Item | Value |
| --- | --- |
| Local checkout | `~/github/intelxed/xed` (read-only reference; not built, not modified) |
| Version | `VERSION` = `v2026.11.29` |
| HEAD | `65b44abb914477fa25fbe78f0dcc6abd4d6586f1` (2026-11-29) |
| License | Apache-2.0 (this project is proprietary; see the red lines in §4.3) |
| Upstream | <https://github.com/intelxed/xed> |

Line numbers in the text are line numbers in that checkout. Upstream drifts; §5 gives content-based grep expressions,
and those are authoritative when re-checking.

## 2. What It Can and Cannot Provide

| Dimension | XED | This project | Borrowable? |
| --- | --- | --- | --- |
| Positioning | Encoding/decoding library (Pin / performance tools), no assembly-syntax parsing | Assembler + disassembler + obj/dbg, NASM dialect | Structure only |
| Instruction data | 100+ directories split by ISA, root table `datafiles/xed-isa.txt` 448KB | Single table `tools/insns.dat`, 4307 lines | **No** |
| Encoding selection | Its own policy, not aiming for identical bytes with any assembler | Must be byte-identical to NASM 3.02 | **No** |
| Operand actions | Seven values `R/W/RW/RCW/CW/CRW/CR` | Five values `r/w/x/a/-` (for checklist annotation) | Not for now (§4.2) |
| Flag semantics | `FLAGS: MUST [...]` + flag-action enum | Not modelled | No |
| APX/EVEX field reinterpretation | Naming rules + explicit error | C branches + data flags | **Borrow the check list** |
| ModRM/SIB corner cases | `xed-modrm-encode.txt` rule table | `emit_modrm()` C branches | **Borrow the supplementary test list** |

## 3. APX Field Reinterpretation Check (2026-12-02)

### 3.1 Check Table

| # | XED's formulation (file:line) | This project's corresponding implementation | Conclusion |
| --- | --- | --- | --- |
| 1 | `EVEX.B -> APX.ND`; byte3 = `0b0 ll_d 0b1 f 0b00` (`apx-evex-enc.txt:59-64`) | `InsnForm.evexb` with the comment "EVEX.b is fixed at 1" (`lang_insn_tables.h:69-72`); the four map4 rows marked `B1` (`insns.dat:4302-4305`) | Behavior matches, **semantic naming is off** (see 3.3) |
| 2 | `EVEX.aaa[2] -> APX.NF`; `MASK=0` or `MASK=4`, default error (`apx-evex-dec.txt:36-44`) | The four map4 rows are **not marked `NM`**; the `nomask` check applies only to forms marked NM (`lang_disasm.c:1812`, `lang_asm.c:7742-7744`) | **Mismatch, real defect** (see 3.2) |
| 3 | `EVEXR4_ONE()`: in non-APX mode R4=1 → error (`apx-evex-dec.txt:24-32`) | `parse_evex()` drops the whole instruction to db for `P0.bit3=1` outside map4 (`lang_disasm.c:1466-1471`) | Consistent (this project is stricter) |
| 4 | `EVEX_REXB4_MAP_ENC()`: for MAP=4, P0 = `B4<<3 \| 0b100` (`apx-evex-enc.txt:72-77`) | For map==4 the P0 mask widens to `0xF8`, and rm bit4 goes through `0x08` (ADR-0172 D2) | Consistent |
| 5 | APX uses map4 and map7 (`apx-evex-maps.txt:20-21`); the mode strings for `CCMPB`/`CTESTNZ` are `MAP4` (`apx-f-isa.xed.txt`) | map4 implemented; map7 still degrades to db (`lang_disasm.c`) | Consistent. **Correction**: CCMP/CTEST belong to **map4**, not map7 (ADR-0196); map7 is the reserved space for the MSR-immediate family |
| 6 | `EVAPX_SCC_DFV()`: SCC occupies `EVEX.V4 + aaa`, byte3 = `0b000 d ssss` (`apx-evex-dec.txt:67-70`, `apx-evex-enc.txt:66-69`) | `InsnForm.scc` + the SCC branch in `emit_evex_modrm()`; the disassembler's `parse_evex()` records `dfv/scc` (ADR-0196) | Consistent |
| 7 | `ND` is a per-form bit: the 2-operand form of `ADC` has `ND=0`, the NDD form has `ND=1` (`apx-f-isa.xed.txt:39,103`) | `evexb` is set to 1 only on NDD forms | Behavior matches, naming to be corrected (see 3.3) |

### 3.2 Finding A: map4 Does Not Forbid Mask Decorators (Real Defect)

APX's `aaa` low two bits must be 0, and only bit2 is NF; therefore `{k1}`–`{k7}`
do not exist on APX instructions. XED writes this as a hard rejection inside `EVAPX()`
(`MASK=0` / `MASK=4`, `error` otherwise).

This project's four map4 rows carry no `NM`, so:

```text
# the assembler accepts it
push2 rax{k5}, rbx        → 62 f4 7c 1d ff f3
# the disassembler accepts it too
62 f4 7c 1d ff f3         → push2 rax{k5}, rbx
```

NASM 3.02 reports `error: mask not permitted on this operand` for the same spelling,
so both sides of this project are looser than the criterion. Likewise `aaa=4` (i.e. NF=1) is read as `{k4}`:

```text
62 f4 7c 1c ff f3         → push2 rax{k4}, rbx
```

**Cause**: `nomask` means "this form accepts neither mask nor broadcast", with the comment at
`lang_asm.c:7742-7744`; the four APX rows simply missed the marker. **Fix** (no code change, pure data):

```text
push2    r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:FF/6    apx
push2p   r64,r64  EVEX.LIG.NDD.B1.NM.W.NP.M4:FF/6  apx
pop2     r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:8F/0    apx
pop2p    r64,r64  EVEX.LIG.NDD.B1.NM.W.NP.M4:8F/0  apx
```

`NM` also forbids `{z}` and `{1toN}`, consistent with APX's byte3 rules (bit7 always 0,
no broadcast). Side effect: the `aaa=4` NF=1 encoding will henceforth degrade to db as undecodable —
this project does not model NF yet, and rejecting is more correct than silently treating it as a mask; when NF is
implemented, it should become a dedicated check ("`aaa[2]` allowed, low two bits must be 0") rather than relying on `NM`.

### 3.3 Finding B: `evexb` Is Really ND, Not "b Fixed at 1"

XED's byte3 rules interpret EVEX.b as **ND** (the New-Data-Destination indicator bit);
the comment at `apx-fields.txt:26-27` reads "EVEX.ND bit (3 operands NDD)",
and ND varies per form: the traditional 2-operand form of `ADC` has `ND=0`
(`apx-f-isa.xed.txt:39`) while the NDD form has `ND=1` (same file, `:103`).

All four of this project's forms are NDD, so ND happens to be 1 and the behavior is correct; but the field name
`evexb` and the comment "EVEX.b is fixed at 1" turn "a consequence of NDD" into "a protocol requirement".
The risk lands in the next batch: adding NDS forms (ND=0) would make `emit_evex_prefix()` force b=1
(the `br` computation at `lang_asm.c:7925`), and the disassembler's `f->evexb && !c->evex_b`
(`lang_disasm.c:1730`) would wrongly reject them too.

This round **changes no code** and only registers: when adding APX forms, decide first whether they are NDD or NDS,
use `B1` only for NDD, and give NDS forms a new `ND` flag rather than reusing `B1`.

### 3.4 Items Already Consistent, No Action Needed

- Setting `P0.bit3` outside APX mode: this project drops the instruction to db, XED reports error —
  neither decodes illegal bytes into an instruction.
- APX's two landing points, `EVEX.R4` (P0 bit4, reg bit4) and `EVEX.B4` (P0 bit3,
  rm bit4), agree with the `r5`/`x5` split in `parse_evex()`
  (`lang_disasm.c:1483-1485`).
- `EVEX.W` as an opcode extension (XED's `SKIP_OSZ`) is expressed in this project by the data columns
  `.w=0/1`: different mechanism, identical bytes.

## 4. How to Use It Going Forward

### 4.1 Citation Format

```text
xed@65b44ab datafiles/apx-f/apx-evex-dec.txt:36-44
```

i.e. `xed@<short sha> <relative path>:<line>`. Line numbers are for fast location; the reasoning must state
the rule itself ("`MASK=0`, otherwise error"), never only the line number — a line change upstream invalidates it.

### 4.2 Three Classes of Usable Work

1. **Semantic adjudication**: when NASM's behavior looks suspicious (e.g. `jmpe` has no CPU support, `bswap ax`
   is rewritten), check whether XED includes it and which `ATTRIBUTES` it marks (`UNDOCUMENTED` /
   `NOP` / `LOCKABLE`). XED including it does not mean this project must, but it separates
   "structurally legal encodings" from "NASM's private rewriting".
2. **Supplementary corner tests**: check `datafiles/xed-modrm-encode.txt` rule by rule against this project's
   existing cases, focusing on the disp8=0 padding for `RBP/R13/R21/R29` without displacement, the mandatory SIB for `RSP/R12/R20/
   R28`, mandatory SIB for baseless forms, and r16–r31 as a base.
3. **Diagnostic improvements**: borrow XED tests' practice of dumping internal attributes to add `--dump-attrs`
   to full-audit difference entries, reducing the manual comparison of the 599 "undetermined" rows.

### 4.3 Three Red Lines

1. **Do not copy data rows.** XED is Apache-2.0 and this project is proprietary; copying tables would introduce
   attribution and NOTICE obligations, and XED's encoding selection is not guaranteed to match NASM byte for byte, which conflicts
   directly with the three criteria.
2. **Do not imitate data sharding.** Each XED ISA directory carries its own fields/regs/state-bits/
   evex-dec/evex-enc/cpuid; this project's invariant is that "the forms of one mnemonic must be
   adjacent", which cross-file layouts cannot guarantee, and the generator checks would stop working.
3. **Do not imitate the intermediate layer or the three-tier naming.** `uisa-spine`/`uisa-splitter` exist to share semantics
   across multiple encoding sets, which this project's "data row + kind" already covers; ICLASS/IFORM/DISASM
   exist so a disassembly library can handle cases like `lock` being "another iclass", whereas this project's `lock`
   is a prefix token (`insns.dat` has zero lock rows), and adding that layer would break the matching contract.

## 5. Re-Check Search Expressions

After upstream line numbers drift, locate by content:

```bash
cd ~/github/intelxed/xed
grep -n "APX_EVEX_BYTE3_ENC\|EVAPX()\|EVEXR4_ONE" datafiles/apx-f/apx-evex-*.txt
grep -n "^ND \|^NF \|^EVVSPACE" datafiles/apx-f/apx-fields.txt
grep -n "ND=0\|ND=1" datafiles/apx-f/apx-f-isa.xed.txt | head
```

The corresponding locations on this project's side:

```bash
grep -n "evexb" src/lang_insn_tables.h src/lang_asm.c src/lang_disasm.c
grep -n "^push2\|^pop2\|^pushp\|^popp" tools/insns.dat
```
