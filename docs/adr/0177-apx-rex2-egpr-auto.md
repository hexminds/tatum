---
title: "APX batch four: {rex2} and EGPR auto-selection (prefix mode and the R2OK line flag)"
adr_id: ADR-0177
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0177 APX batch four: `{rex2}` and EGPR auto-selection

- **Status** : Accepted (drafted 2026-12-02; same day the user confirmed "confirm,
  start work" via option cards, authorising scope = D1–D8 and TC-238)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` , `tools/gen_insn_tables.py`
  , `src/lang_asm.c` , `src/lang_disasm.c` ,
  generated tables, `tests/` , `docs/`
- **Related** : ADR-0174 (APX integer promotion prerequisite and
  `add` batch one), ADR-0175 (three-operand ND), ADR-0176 (immediate forms),
  ADR-0054 (evidence hierarchy), ADR-0002/0003 (row order and generated artefacts)

## 1. Background and problem

ADR-0174 §6 / ADR-0175 §6 /
  ADR-0176 §6 assign `{rex2}` and
  EGPR auto-selection to batch four.

| Source (`bits 64`) | tatum current state | NASM 3.02 |
| --- | --- | --- |
| `add rax, r16` | silently wrong bytes `4c 01 c0` | `d5 48 01 c0` |
| `add r16, rax` | silently wrong bytes `44 01 c0` | `d5 18 01 c0` |
| `mov rax, r16` | silently wrong bytes `49 89 c0` | rejected by NASM |
| `push r16` | silently wrong bytes `41 50` | rejected by NASM |

The root cause is that the legacy GPR path emits only `code & 7` for ModRM and
  REX has a single extension bit; EGPR's bit4 has nowhere to go. ADR-0172 D7
  intercepts only **memory base/index** (`AS264`); register operands still silently encode into the low 16 registers.

`{rex2}` is currently not recognised at all (reports `AS122` ), and `add {rex2} rax, rbx` is rejected.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement,
  probes `temp/probe_rex2*.asm` (not committed). Evidence hierarchy per ADR-0054,
  no hardware measurement, byte contract follows NASM.

**REX2 prefix format** (`D5 <payload> <opcode...>`): payload bit definition `M0(bit7) R4(6) X4(5) B4(4) W(3) R3(2) X3(1) B3(0)` , aligned
  with REX's `W R X B` in the low 4 bits; `M0=1` means
  the 0F map. The 66 prefix goes **before** `D5` .

**`add`'s REX2 shapes** (all share the opcode with the same legacy form, only the prefix changes):

| Source | NASM 3.02 | Note |
| --- | --- | --- |
| `add {rex2} rax, rbx` | `D5 08 01 D8` | equivalent to `add rax, rbx`'s `48 01 D8` |
| `{rex2} add rax, rbx` | `D5 08 01 D8` | decorator's two positions equivalent |
| `add rax, r16` | `D5 48 01 C0` | EGPR auto-REX2; R4=1 |
| `add r16, rax` | `D5 18 01 C0` | B4=1 |
| `add {rex2} r16, r17` | `D5 58 01 C8` | R4+B4+W |
| `add {rex2} ax, bx` | `66 D5 00 01 D8` | 66 before D5, W=0 |
| `add {rex2} al, bl` | `D5 00 00 D8` | 8-bit uses `00` |
| `add {rex2} ax, 0x1234` | `66 D5 00 05 34 12` | accumulator `05/f+iw` |
| `add {rex2} eax, 0x12345678` | `D5 00 05 78 56 34 12` | accumulator `05/f+id` |
| `add {rex2} rax, 0x1234` | `D5 08 05 34 12 00 00` | accumulator `05/f+id` |
| `add {rex2} rcx, 0x7f` | `D5 08 83 C1 7F` | `83/ibs` selection still applies |
| `add {rex2} rcx, 0x80` | `D5 08 81 C1 80 00 00 00` | doesn't fit imm8, uses `81/iz` |
| `add {rex2} qword [rax], 1` | `D5 08 83 00 01` | memory destination |
| `add {rex2} rax, [rbx]` | `D5 08 03 03` | register destination |
| `add {rex2} rax, [rbx+8]` | `D5 08 03 43 08` | disp8 not compressed |
| `add {rex2} 8-bit memory` | `D5 00 80 00 01` | bare memory follows NASM dialect default |

**Other families and boundaries** (to delimit gaps, not implemented in this batch):

| Source | NASM 3.02 | This batch's policy |
| --- | --- | --- |
| `{rex2} imul rax, rbx` | `D5 88 AF C3` | M0=1 (0F map) → gap, decode falls to `db` |
| `{rex2} mov rax, rbx` | `D5 08 89 D8` | non-`add` family → gap; `mov rax, r16` reports an error |
| `{rex2} push rax` | `D5 00 50` | distinguished from `pushp rax` (`D5 08 50`) by W; not decoded in this batch |
| `add rax, [r16]` | `D5 18 03 00` | EGPR memory still reports `AS264` per ADR-0172 D7 |
| `add {rex2} {evex} rax, rbx` | rejected | report new diagnostic (conflicting decorators) |
| `add {rex2} {nf} rax, rbx` | rejected | `{nf}` implies EVEX, also conflicting |
| `{rex2}` under `bits 32` | rejected | report new diagnostic (64-bit only) |
| `add {rex2} ah, al` | rejected (high byte) | follow existing `AS166` |
| `add {rex2} spl, bpl` | `D5 00 00 EC` | REX2 enables the low-8 new names |

**Byte-policy conflict with ADR-0175 §6 (recorded, old ADR not edited)** : ADR-0175 §6 writes `add rax, r16` 's target as `D5 18 03 C0` (the `03/r` read
  direction). But tatum's existing first choice for `add rax, rbx` is `01/s` (`48 01 D8`),
  and NASM also gives `D5 48 01 C0` for `add rax, r16` . Per ADR-0002 (row order
  is semantics) and ADR-0054 (bytes follow NASM), this ADR adopts `D5 48 01 C0` ;
  the old ADR is frozen and unchanged, the difference is registered here.

## 3. Decisions

**D1 — REX2 is a prefix replacement, no new data forms.** REX2 shares opcode, ModRM and immediate shapes with REX, only the prefix
  byte changes. Therefore do not copy `add` 's 11 traditional rows and do
  not add an encoding kind; the form count stays 3561. The selection
  rule only decides "which prefix", it does not compete on row order.

**D2 — New row flag `R2OK`, marking only `add`'s 11 traditional GPR rows.** `GPR.R2OK.NONE:...` is written by the generator into `InsnForm.r2ok` . `{rex2}`
  or EGPR is reachable only on `r2ok` forms; unmarked forms never
  accept REX2 (D7 reports an error). This is consistent with INV-03:
  which forms support REX2 is still declared by the data table.

**D3 — New statement-level selection decorator `{rex2}`.** Same channel as `{evex}` /`{nf}` (`head_prefix_at` gains bit 8); both positions
  (statement head, right after mnemonic) and both dialects accepted, with disassembly output
  re-encodable in the default dialect. **Mutually exclusive** with `{evex}` (including `{nf}` );
  available only in `bits 64` ; explicit `{rex2}` requires the `cpu apx` capability.

**D4 — Form selection rules.**
- `enc_rex2` : only allows `r2ok` forms with a matching `nops` ; no such form reports a new diagnostic.
- EGPR present (a GPR operand with `code >= 16` ) and no explicit `{evex}` /`{nf}`: skip
  all "neither EVEX nor `r2ok` " forms so the same-signature `r2ok` traditional row catches
  it; EVEX three-operand forms may still match (EGPR goes through map4's P0/P2 extension bits).
- No decorator, no EGPR: behaviour and bytes completely unchanged (`add rax, rbx` is still `48 01 D8` ).
- If decorator filtering leaves same-arity forms but none usable, an explicit error
  is required, not the silent zero-byte path of `expect_nops` (same class as BUG-021).

**D5 — Encoding: REX replaced by the D5 payload.** `emit_gpr_form()` when
  `enc_rex2 || EGPR present` :
1. still uses `build_rex()` for high-byte validation and W determination but does not emit `0x40|…` ;
2. the 66 prefix is still emitted before `D5` ;
3. payload takes bits from `reg_field` , `rm` and `MemEnc` per `W/R4/R3/X4/X3/B4/B3` ;
4. REX2's presence is equivalent to REX being "required", so high-byte operands always report `AS166` ;
5. EGPR supports only `width == 8` (`regs.dat` registers only r64 names for r16–r31).

**D6 — Disassembly decodes general REX2 and only accepts `r2ok` forms.**
- `parse_rex2()` extends from "only 08/09/18/19 + 50–5F" to the general
  payload: synthesises `c->rex = 0x40 | W/R3/X3/B3` , `c->ext4_r/ext4_x` carry R4/B4, reusing existing `decode_modrm()` ;
  this batch accepts only `M0 == 0` (0F map is a gap).
- Bucket classification: general REX2 goes to class 0 (legacy bucket); opcode `50–5F` with payload
  W=1 and all other extension bits 0 goes to class 4 (`pushp`/`popp` kind 12).
- Candidate filtering: under REX2 only `r2ok` forms and kind 12 may participate; memory
  operands with `B4/X4` (EGPR base/index) fall straight to `db` , no unre-encodable text.
- Rendering: `render_reg_or_mem()` uses `render_reg_apx()` when `c->rex2` ; kind 4's REX2
  text **always carries a `{rex2} ` prefix** (even if all operands are r0–r15), guaranteeing byte-stable re-encoding;
  kind 12's `pushp` /`popp` carries no decorator (its semantics are REX2).
- `render_kind12()` gains payload shape validation to avoid
  mis-rendering `D5 00 50` (REX2 `push rax` ) as `pushp` .

**D7 — Non-`add` EGPR always reports an error, no more silent truncation.** `mov rax, r16` , `push r16` , `jmp r16` and other forms not marked `R2OK` receiving
  a GPR `code >= 16` report a new diagnostic ("APX REX2 form required"), never
  emitting `r8` 's bytes. REX2 support for those families is left to
  later ADRs; they are not added to `R2OK` in this batch. `add rax, r16`
  goes REX2 automatically (D4/D5) and is the only new EGPR positive case.

**D8 — Diagnostics and gaps.**
- Four new diagnostic codes: `{rex2}` has no matching form, `{rex2}` conflicts with `{evex}` /`{nf}`,
  `{rex2}` not in 64-bit mode, EGPR has no REX2 form (numbering continues from `AS267` ).
- Gaps: REX2 with M0/0F map, EGPR as memory base/index (still `AS264` ),
  REX2 for `mov` /`push`/`jmp` families, and combined semantics of `{rex2}` with `{vex}` .

## 4. Rejected alternatives and reasons

- **Adding 11 REX2 data rows for `add` (new kind)** : REX2 differs from REX only in prefix; copied rows would
  change form count, audit counts and generated-table diff, and every shape (accumulator, `ibs`
  /`iz` selection, memory) would need re-alignment; prefix replacement reuses these rules automatically.
- **Making `R2OK` global (all GPR forms)** : `mov` /`push`/`jmp`'s REX2 shapes need extra opcode+rd
  and branch handling, beyond batch four; a row flag first
  limits the capability to `add` , expanding by family later.
- **Keep legacy encoding on EGPR (warning only)** : would emit `r8` 's bytes,
  silent wrong code explicitly forbidden by INV-01.
- **Disassembly not outputting `{rex2}` (following ndisasm)** : `D5 08 01 D8` would re-encode as
  `48 01 D8` , breaking ADR-0174 D6's round-trip constraint.

## 5. Negative consequences

- `InsnForm` gains an `r2ok` field and the generated table is rewritten wholesale; every form's initialiser line
  changes, so the generated diff is large (semantically only `add` 's 11 rows are set to 1).
- `emit_gpr_form()` is a shared path; the prefix branch affects the **decision** for all kind 4 forms (actual
  emission changes only under `enc_rex2` /EGPR); full regression is needed to confirm zero change to existing bytes.
- With `parse_rex2()` widened, previously-`db` `D5 xx yy` in 64-bit mode enters
  candidates; `r2ok` filtering and the `M0=0` limit control the surface,
  but fuzz/round-trip cases are still needed to confirm no mis-decode.
- Always outputting `{rex2}` makes disassembly text one decorator longer than NASM's; a
  necessary cost of the round-trip constraint, to be registered in `syntax-v0.1.md` §9.7.

## 6. Verification

- **Red phase** : fix current state for `add {rex2} rax, rbx` (`AS122`), `add rax, r16` (silent
  wrong bytes `4c 01 c0` ), `mov rax, r16` / `push r16` (silent wrong bytes).
- **Green phase byte-for-byte** : all `add` rows in §2
  identical to NASM; plus boundaries `add {rex2} r8, r9` , `add {rex2} [r8], rbx`
  , `add {rex2} rcx, strict ...` ; `add rax, rbx` still `48 01 D8` .
- **Negatives** : `{rex2}` + `{evex}` /`{nf}`,
  `{rex2}` under `bits 32` , `add {rex2} ah, al` (`AS166`), `add rax, [r16]`
  (`AS264`), `mov rax, r16` / `push r16` (new EGPR diagnostic).
- **Round trips** : `D5 08 01 D8` ⇄ `{rex2} add rax, rbx`
  , `D5 48 01 C0` ⇄ `{rex2} add rax, r16` , `66 D5 00 05 34 12`
  ⇄ `{rex2} add ax, 0x1234` , `D5 08 83 C1 7F` ⇄ `{rex2} add rcx, 0x7f`
  , byte-stable on re-encode; `D5 00 50` /
  `D5 88 AF C3` still fall to `db` .
- **Gates** : generator `--check` , `check_insn_tables.py` , audit `--check`
  (form count unchanged), full Debug/Release CTest, 0 warnings, no regression
  in the three criteria, documentation gates and `git diff --check` .
- **Post-measurement backfill** : `test_lang_asm` / `test_lang_disasm` / matrix case
  counts, total diagnostic codes and covered call sites.

## 7. Relationship to existing ADRs

- **ADR-0174 §6 / ADR-0175 §6 / ADR-0176 §6** : this ADR lands their
  batch four; `{evex}` /`{nf}`/`NFOK`/`SEL`/`NOOPT` semantics unchanged.
- **ADR-0172** : REX2 payload bit definition and EGPR
  gating reused; D7's `AS264` still intercepts EGPR memory base/index.
- **ADR-0171** : kind 12 (`pushp`/`popp`) keeps its original path; this batch only widens
  the decode entry from "fixed payload" to "general REX2 + kind 12 shape validation".
- **ADR-0002/0003** : no new forms, no row-order change; generated artefacts are always regenerated.
