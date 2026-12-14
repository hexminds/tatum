---
title: APX batch six: EVEX forms for unary and shift integer promotion
adr_id: ADR-0179
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0179 APX batch six: EVEX forms for unary and shift integer promotion

- **Status** : Accepted (drafted and confirmed 2026-12-02; authorisation scope = D1–D9 and TC-241)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` , `src/lang_insn_tables.h` (regenerated), `tests/`
  , `docs/` ; no change expected to `src/lang_asm.c`
  / `src/lang_disasm.c` , `tools/gen_insn_tables.py` , or `tools/xref_access.dat`
- **Related** : ADR-0174 (`NFOK`/`SEL`/`{evex}`/`{nf}`), ADR-0175 (EVEX roles), ADR-0176 (`rN/mN!`
  type words and `ibs` /`iz`), ADR-0178 (batch five and NF
  grouping), ADR-0002/0003 (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

After batch five closed, APX's NF/EVEX rows cover only `add` and `arith`
  (`or`/`and`/`sub`/`xor`/`adc`/`sbb`). The unary and shift families still have only legacy encoding:

- `inc {evex} rax` , `neg {evex} rax` , `not {evex} rax`
  , `shl {evex} rax, 1` all report `AS266` ;
- `inc {nf} rax` , `neg {nf} rax` , `shl {nf} rax, 1` likewise report `AS266` ;
- `test {evex} rax, rbx` also reports `AS266` , but NASM 3.02 rejects it too.

Case-by-case measurement with NASM 3.02 `-f bin` (`bits 64`) on 2026-12-02 (probes `temp/probe_b6*.asm`
  , not committed) confirmed: **12 of these 12 mnemonics have EVEX forms, `test` does not** ; `not` has an EVEX form
  but does not accept `{nf}` (NASM silently ignores it). So batch
  six covers "4 unary + 8 shift", with `test` left out.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement. Evidence hierarchy per ADR-0054, bytes
  follow NASM; NASM's cross-instruction substitution (see D6) is not an encoding basis.

**Unary group**

| Source | NASM 3.02 | Shape |
| --- | --- | --- |
| `inc {evex} al` | `62 f4 7c 08 fe c0` | `FE /0` |
| `inc {evex} ax` | `62 f4 7d 08 ff c0` | `FF /0` + `66` |
| `inc {evex} eax` | `62 f4 7c 08 ff c0` | `FF /0` |
| `inc {evex} rax` | `62 f4 fc 08 ff c0` | `FF /0` + W |
| `inc {evex} byte [rax]` | `62 f4 7c 08 fe 00` | `FE /0` memory |
| `inc {evex} qword [rax]` | `62 f4 fc 08 ff 00` | `FF /0` memory |
| `inc {nf} rax` | `62 f4 fc 0c ff c0` | NF=1 |
| `inc {nf} byte [rax]` | `62 f4 7c 0c fe 00` | NF=1 + memory |
| `dec {evex} rax` | `62 f4 fc 08 ff c8` | `FF /1` |
| `dec {evex} byte [rax]` | `62 f4 7c 08 fe 08` | `FE /1` |
| `neg {evex} al` | `62 f4 7c 08 f6 d8` | `F6 /3` |
| `neg {evex} byte [rax]` | `62 f4 7c 08 f6 18` | `F6 /3` memory |
| `neg {evex} rax` | `62 f4 fc 08 f7 d8` | `F7 /3` |
| `neg {evex} qword [rax]` | `62 f4 fc 08 f7 18` | `F7 /3` memory |
| `neg {nf} rax` | `62 f4 fc 0c f7 d8` | NF=1 |
| `neg {nf} qword [rax]` | `62 f4 fc 0c f7 18` | NF=1 + memory |
| `not {evex} al` | `62 f4 7c 08 f6 d0` | `F6 /2` |
| `not {evex} byte [rax]` | `62 f4 7c 08 f6 10` | `F6 /2` memory |
| `not {evex} rax` | `62 f4 fc 08 f7 d0` | `F7 /2` |
| `not {evex} qword [rax]` | `62 f4 fc 08 f7 10` | `F7 /2` memory |
| `not {nf} rax` | `48 f7 d0` (**NASM ignores `{nf}`**) | legacy `F7 /2` |
| `inc {evex} r16` | `62 fc fc 08 ff c0` | EGPR |
| `inc {evex} spl` | `62 f4 7c 08 fe c4` | low8 |

**Shift group** (`/N`: `rol` =0, `ror` =1, `rcl` =2,
  `rcr` =3, `shl` /`sal`=4, `shr` =5, `sar` =7)

| Source | NASM 3.02 | Shape |
| --- | --- | --- |
| `shl {evex} rax, 1` | `62 f4 fc 08 d1 e0` | `D1 /4` |
| `shl {nf} rax, 1` | `62 f4 fc 0c d1 e0` | NF=1 |
| `shl {evex} rax, cl` | `62 f4 fc 08 d3 e0` | `D3 /4` |
| `shl {evex} rax, 0x7f` | `62 f4 fc 08 c1 e0 7f` | `C1 /4 ib` |
| `shl {evex} rax, 0x80` | `62 f4 fc 08 c1 e0 80` | `C1 /4 ib` |
| `shl {nf} rax, 0x7f` | `62 f4 fc 0c c1 e0 7f` | NF=1 + ib |
| `shl {evex} byte [rax], 1` | `62 f4 7c 08 d0 20` | `D0 /4` memory |
| `shl {nf} byte [rax], 1` | `62 f4 7c 0c d0 20` | NF=1 + memory |
| `shl {evex} word [rax], 1` | `62 f4 7d 08 d1 20` | `D1 /4` memory |
| `shl {evex} qword [rax], 1` | `62 f4 fc 08 d1 20` | `D1 /4` memory |
| `shl {nf} al, 1` | `62 f4 7c 0c d0 e0` | NF=1 |
| `shl {nf} ax, 1` | `62 f4 7d 0c d1 e0` | NF=1 |
| `shl {nf} eax, 1` | `62 f4 7c 0c d1 e0` | NF=1 |
| `shl {nf} al, cl` | `62 f4 7c 0c d2 e0` | NF=1 + `D2` |
| `shl {nf} ax, cl` | `62 f4 7d 0c d3 e0` | NF=1 + `D3` |
| `shl {nf} eax, cl` | `C4 E2 71 F7 C0` (**VEX `shlx`**) | NASM cross-instruction substitution |
| `shl {nf} rax, cl` | `C4 E2 F1 F7 C0` (**VEX `shlx`**) | NASM cross-instruction substitution |
| `sal {nf} rax, cl` | `C4 E2 F1 F7 C0` (**VEX `shlx`**) | NASM cross-instruction substitution |
| `shr/sar/rol/ror/rcl/rcr {evex} rax, cl` | `62 f4 fc 08 d3 e8/f8/c0/c8/d0/d8` | `D3 /5,/7,/0,/1,/2,/3` |
| `sal {evex} rax, 1` | `62 f4 fc 08 d1 e0` | same encoding as `shl` |
| `shl {evex} r16, 1` | `62 fc fc 08 d1 e0` | EGPR |
| `shl {evex} r16, cl` | `62 fc fc 08 d3 e0` | EGPR |

**Rejected shapes**

| Source | NASM 3.02 |
| --- | --- |
| `test {evex} rax, rbx` | rejected (`instruction not encodable with {evex} prefix`) |
| `test {nf} rax, rbx` | rejected (`{nf} not available`) |

## 3. Decisions

**D1 — Scope = 12 mnemonics, 112 EVEX forms.** Unary 4 (`inc`/`dec`/`neg`/`not`) with 4 width shapes
  each; shift 8 (`shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr`) with 12 shapes
  each (count `cl` , implicit 1, imm8
  × 8/16/32/64 bits). Form count **3741 → 3853** .

**D2 — NF capability.** `inc` /`dec`/`neg` and all shifts carry `NFOK` ; `not` does
  not — NOT writes no flags, so `{nf}` has nothing to
  suppress. `not {nf}` reports the existing `AS265` (NASM silently ignores `{nf}`
  , registered as a deliberate deviation per the `push2 {nf}` precedent).

**D3 — No new EVEX forms for `test`.** Neither NASM nor SDM has an EVEX form of
  `test` ; `test {evex}` / `test {nf}` continue to report `AS266` .
  `imul` /`mul`/`div`/`idiv` are also out of this batch (see D9).

**D4 — Data layout.**
- `$group incdec {inc:0, dec:1}` : append 4 EVEX templates after the existing
  4 templates (8/16/32/64-bit, `FE /p` and `FF /p` , `NFOK` +`SEL`).
- `$group negnot {neg:3, not:2}` is split into explicit rows: `neg` 2 traditional +
  4 EVEX (`NFOK`+`SEL`), `not` 2 traditional + 4 EVEX (`SEL` only).
- `$group shift4 {shl:4, shr:5, sar:7}` and `$group rot {rol:0, ror:1, rcl:2,
  rcr:3}`: append 12 EVEX templates after the
  existing 6 templates each (all `NFOK` +`SEL`).
- `sal` is not a group macro member (same encoding as `shl` ); append 12 EVEX rows in the same order.
- All EVEX rows follow the traditional rows of the same mnemonic (generator-enforced),
  and count-1 `D0` /`D1` rows precede imm8's `C0` /`C1` rows (NASM selection).

**D5 — 12 shift shapes.** Each shift mnemonic has 4
  widths across three count modes:

| Count mode | 8-bit | 16-bit | 32-bit | 64-bit |
| --- | --- | --- | --- | --- |
| `cl` | `D2 /N` | `D3 /N` + `66` | `D3 /N` | `D3 /N` + W |
| implicit 1 | `D0 /N +n1` | `D1 /N +n1` + `66` | `D1 /N +n1` | `D1 /N +n1` + W |
| imm8 | `C0 /N +ibu` | `C1 /N +ibu` + `66` | `C1 /N +ibu` | `C1 /N +ibu` + W |

Operand types use `r8/m8!` … `r64/m64!` : bare memory must have an
  explicit width (same convention as ADR-0176's `rN/mN!` ), 8-bit included (a
  unary form has one operand, so width cannot be inferred elsewhere).

**D6 — 32/64-bit `{nf} shift, cl` does not follow NASM's VEX substitution.** NASM encodes 8/16-bit `{nf} shift, cl` as EVEX (`D2`/`D3` + NF) but
  32/64-bit as VEX `shlx` (3 bytes, BMI2 required, swapping "suppress flags"
  for "different instruction"). This batch keeps the same EVEX `D3`
  + NF encoding (`shl {nf} rax, cl` = `62 f4 fc 0c d3 e0` ):
  `{nf}` means suppress flags, not cross-instruction substitution; the 8/16-bit NASM
  bytes prove this family's CL form allows NF. The matrix
  labels 32/64-bit CL `{nf}` cases `gap` , not `same` .

**D7 — Three positioning fixes needed at implementation (zero changes originally expected, measurement found
  gaps).** Unary forms are pure data; but shift forms with "rm first, `cl` after"
  exceed the existing EVEX path's "rm is last" assumption, so implementation added three fixes:

1. `tools/gen_insn_tables.py` : EVEX validation skips the trailing `cl` when computing `rm_idx` ; the
   EVEX encoding spec gains `+ibu` /`+n1` suffixes in the same branch as `+ibs` /`+iz`.
2. `src/lang_asm.c` : `emit_evex` uses `rm_last` (skipping the trailing `cl` )
   to locate ModRM.rm; `emit_trailing_imm` writes no byte for `IMM_N1` .
3. `src/lang_disasm.c` : EVEX decoding likewise uses `rm_last` to locate rm (rendering still covers
   `cl` ); the trailing immediate is handled as "n1 → no byte, output 1".

All three reuse the existing `emit_gpr_form` / `roles_of` conventions for `modrm == 2` and `n1` , without
  changing existing form bytes. EGPR is already usable on the EVEX path (`inc {evex} r16`
  follows the same P0 rule as `add {evex} rax, r16` ), so no new code is needed.

**D8 — No new diagnostics.** Reuse `AS265` (`{nf}` on `not` ), `AS266` (`test {evex}`),
  `AS198` (missing width on bare memory such as `inc {evex} [rax]` ),
  `AS201` (shift count `-1` out of range, consistent with existing
  traditional rows). No new codes and no text changes.

**D9 — Gaps.** `test` ; `imul` /`mul`/`div`/`idiv`; REX2 for unary/shift families;
  M0=1 0F map; EGPR memory base/index; bit-string instructions `bt`
  /`bts` — each gets a separate ADR/TC by family.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Mark `not` with `NFOK` too | NOT writes no flags, so the NF bit has no semantics; NASM **silently discards** `{nf}` on `not`, and marking `NFOK` would emit a meaningless NF bit and pretend `{nf}` took effect. |
| Follow NASM in encoding 32/64-bit `{nf} shift, cl` as VEX `shlx` | That is a cross-instruction substitution: it swaps `{nf}`'s "suppress flags" for "use a different BMI2 instruction" and adds an extra capability dependency; this repo's `{nf}` semantics are fixed by ADR-0174 and cannot be rewritten by NASM convenience. |
| Include `test` in this batch | Neither NASM nor SDM has an EVEX form, so there is no byte contract to compare against. |
| Merge with the REX2 expansion | REX2 only changes traditional-row flags, while EVEX data rows have a different impact surface and verification; merging would touch encoder/disassembler and data tables in one batch. |
| Split `$shift4`/`$rot` into explicit rows | Group members have identical capability (all `NFOK`+`SEL`); the group macro naturally guarantees "each member × all templates" consecutively; splitting would duplicate 84 data rows. |
| Don't use `rN/mN!` on unary EVEX rows | A unary form has one operand; bare memory has no width to infer; without `!`, `inc {evex} [rax]` would silently land on 8-bit. |

## 5. Verification

- **Red phase** : fix current state as
  `AS266` for `inc {evex} rax` , `neg {evex} rax` , `not {evex} rax`
  , `shl {evex} rax, 1` , `sal {evex} rax, 1` , `inc {nf} rax` .
- **Green phase byte-for-byte** : all §2 rows identical to NASM; cover unary
  4 × 8/16/32/64-bit and memory, shift 8 × three count modes
  × four widths, EGPR (`inc {evex} r16`, `shl {evex} r16, cl` ), low8.
- **Negatives** : `not {nf}` → `AS265` ; `test {evex}` / `test {nf}`
  → `AS266` ; `inc {evex} [rax]` → `AS198` ; `shl {evex} [rax], 1` → `AS198`
  ; `shl al, -1` → `AS201` (existing behaviour, unchanged by EVEX rows).
- **Round trips** : EVEX text re-encodes byte-identically (including `{evex}` /`{nf}`,
  three count modes, explicit widths); traditional no-decorator bytes unchanged
  (`inc rax` = `48 ff c0` , `shl rax, 1` = `48 d1 e0` ).
- **Gates** : `gen_insn_tables.py --check` , `check_insn_tables.py` , audit
  `--check` (form count 3741 → 3853, report must
  be synced), full Debug/Release CTest, `nasm_syntax_matrix.py` ,
  `iced_check.py` , documentation gates and `git diff --check` .

## 6. Consequences

**Positive**

- The unary and shift families gain APX EVEX support isomorphic to `arith`
  , with `{nf}` correctly distinguished by "whether flags are written" (`not` rejects).
- Data rows are primary, with only three `cl` /`n1` positioning fixes
  on the C side; the disassembler automatically gains decoding from `insns.dat` .
- `sal` shares `shl` 's encoding and is appended by the same template, so the two cannot diverge.

**Negative**

- The generated table gains 112 more forms, and the `INSN_DEFS` and candidate-table diffs keep growing.
- 32/64-bit `{nf} shift, cl` differs from NASM bytes (NASM emits `shlx` ), so the matrix must
  keep a `gap` label; users comparing against NASM output will see a 3/4-byte difference.
- `not {nf}` differs from NASM's "silent ignore" (this repo reports an
  error), to be registered in both `syntax-v0.1.md` §9.7 and the matrix.

## 7. Review triggers

- A later SDM or NASM version confirms the EVEX encoding of 32/64-bit `{nf} shift, cl` , or
  confirms that NF is not allowed on that shape (then change D6 and the matrix label).
- `test` gains an EVEX form.
- Unary/shift families need REX2 or NDD shapes (separate ADR/TC).

## 8. Relationship to existing ADRs

- **ADR-0174** : `NFOK` /`SEL`/`{evex}`/`{nf}` semantics unchanged; this ADR extends
  `NFOK` to unary (except `not` ) and all shifts.
- **ADR-0175** : everything in this batch is EVEX with at most two operands, no new role.
- **ADR-0176** : reuses `rN/mN!` 's "memory must have explicit
  width" semantics; no new immediate suffix in this batch.
- **ADR-0178** : follows batch five's NF grouping; `not`
  joins `adc` /`sbb` in "has EVEX but no NFOK".
- **ADR-0002/0003** : no new encoding kind; generated artefacts are always regenerated.

## 9. Basis

- `docs/adr/0174-apx-integer-nf-add.md` §2/§3
- `docs/adr/0175-apx-add-three-operand-nd.md` §3
- `docs/adr/0176-apx-add-immediate-shapes.md` §3
- NASM 3.02 `-f bin` measurement (probes `temp/probe_b6*.asm` , not committed)
