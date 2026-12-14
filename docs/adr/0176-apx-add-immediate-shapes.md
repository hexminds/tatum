---
title: "APX batch three: add immediate forms (trailing ibs/iz immediates on EVEX map4)"
adr_id: ADR-0176
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0176 APX batch three: `add` immediate forms

- **Status** : Accepted (drafted 2026-12-02; same day the user chose "confirm, start work"
  via option cards, authorising scope = this ADR's D1–D6 and the TC-237 card's design)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` , `tools/gen_insn_tables.py` , `src/lang_asm.c`
  , `src/lang_disasm.c` , generated tables, `tests/` , `docs/`
- **Related** : ADR-0175 (batch two and §6 batch
  division), ADR-0174 (`NFOK`/`SEL`/`{evex}`/`{nf}`), ADR-0074 D3 (omissible operands), ADR-0025 D2/D3
  (`ibs`/`iz` value range and width), ADR-0031 D2, ADR-0054 D8
  (`strict` round trip), ADR-0002/0003 (row order and generated artefacts)

## 1. Background and problem

ADR-0175 §6 lists `add` 's immediate forms as **batch three** :

1. Two-operand `{evex}` form: `add {evex} rax, 1` (`62 f4 fc 08 83 c0 01`);
2. Three-operand ND form: `add rax, rbx, 1` (`62 f4 fc 18 83 c3 01`);
3. 8-bit uses `80 /0` , 16/32/64-bit use `83 /0 ibs` and `81 /0 iz` , including `{nf}` combinations.

The reason for separating it from batch two (ADR-0175 D8) is **a different failure cause** : three
  operands only need `role` and the index table, while immediate forms must also touch
  the shared "trailing immediate" path. Forensics confirmed three gaps in the existing mechanism:

1. **EVEX trailing immediate is imm8 only** : `ENC_EVEX_RE` accepts only `+ib` /`+ib2`, and `emit_trailing_imm()` has
   fixed width 1. `81 /0 iz` is 2 bytes on 16-bit operands and
   4 bytes on 32/64-bit; the existing suffix cannot express it.
2. **No "choose by value" form selection** : legacy GPR's `83/ibs` vs `81/iz` picks rows via `insn_imm_selectable()` 's
   `imm8_ext_fits()` ; EVEX rows with `+ib` use the "value range checked at
   emission" branch, so two same-signature rows unconditionally pick the first by row
   order. `add {evex} rax, 0x80` would silently encode `-128` if it landed on `83` .
3. **Disassembly does not take immediate bytes by width** : `render_kind6()` always reads 1 byte for `+ib` and
   renders 1 byte; `81` cannot decode back to `add rax, rbx, 0x1234` .

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement, probes
  `temp/probe_apx_imm.py` , `temp/probe_apx_imm2.py` (not committed). Evidence hierarchy per
  ADR-0054, no hardware measurement, byte contract follows NASM.

**Two-operand `{evex}` immediates**

| Source | NASM 3.02 | Note |
| --- | --- | --- |
| `add {evex} rax, 1` | `62 f4 fc 08 83 c0 01` | `b=0`, `vvvv` reserved, `reg=/0`, `rm=dest` |
| `add {evex} eax, 1` | `62 f4 7c 08 83 c0 01` | W=0, pp=NP |
| `add {evex} ax, 1` | `62 f4 7d 08 83 c0 01` | pp=66 |
| `add {evex} al, 1` | `62 f4 7c 08 80 c0 01` | 8-bit uses `80` |
| `add {evex} rax, 0x7f` | `62 f4 fc 08 83 c0 7f` | fits imm8 → `83` |
| `add {evex} rax, 0x80` | `62 f4 fc 08 81 c0 80 00 00 00` | does not fit → `81` |
| `add {evex} rax, -1` | `62 f4 fc 08 83 c0 ff` | sign-extend recoverable → `83` |
| `add {evex} ax, 0xff` | `62 f4 7d 08 81 c0 ff 00` | `0xff` not treated as `-1`, uses `81` |
| `add {evex} ax, 0x1234` | `62 f4 7d 08 81 c0 34 12` | imm16 |
| `add {nf} rax, 1` | `62 f4 fc 0c 83 c0 01` | `{nf}` implies `{evex}`, only changes `aaa` bit2 |
| `add {nf} rax, 0x1234` | `62 f4 fc 0c 81 c0 34 12` | NF orthogonal to `iz` |
| `add {evex} [rax], 1` | `62 f4 7d 08 83 00 01` | **NASM defaults word** (`66`) |
| `add {evex} qword [rax], 1` | `62 f4 fc 08 83 00 01` | explicit width takes qword |

**Three-operand immediates**

| Source | NASM 3.02 | Position assignment |
| --- | --- | --- |
| `add rax, rbx, 1` | `62 f4 fc 18 83 c3 01` | `vvvv=op0`, `reg=/0`, `rm=op1`, `b=1` |
| `add eax, ebx, 1` | `62 f4 7c 18 83 c3 01` | W=0, pp=NP |
| `add ax, bx, 1` | `62 f4 7d 18 83 c3 01` | pp=66 |
| `add al, bl, 1` | `62 f4 7c 18 80 c3 01` | 8-bit uses `80` |
| `add rax, rbx, 0x12345678` | `62 f4 fc 18 81 c3 78 56 34 12` | `81 /0 iz` |
| `add ax, bx, 0x1234` | `62 f4 7d 18 81 c3 34 12` | imm16 |
| `add al, bl, 0x12` | `62 f4 7c 18 80 c3 12` | 8-bit fixed imm8 |
| `add rax, [rbx], 1` | `62 f4 fc 18 83 03 01` | `rm` is memory |
| `add rax, [rbx+8], 1` | `62 f4 fc 18 83 43 08 01` | disp8 not compressed (tuple default) |
| `add {nf} rax, rbx, 1` | `62 f4 fc 1c 83 c3 01` | `aaa` bit2=1 |
| `add [rax], rbx, 1` | — | **NASM rejects** (destination always a register) |

**Bit breakdown** (`62 f4 fc 18 83 c3 01`): `P0=0xf4` (map4), `P1=0xfc`
  (W=1, `vvvv=1111` inverted gives rax), `P2=0x18` (`b=1`, `V'=1` , `aaa=0` ),
  `ModRM=0xc3` (`mod=11`, `reg=000=/0` , `rm=011=rbx` ), imm8 `01` . The two-operand
  form only changes `P2` to `0x08` (`b=0`), with `vvvv` reserved.

**NASM's silent truncation (tatum does not follow)**

| Source | NASM 3.02 | tatum existing policy |
| --- | --- | --- |
| `add ax, bx, 0x10000` | `62 f4 7d 18 83 c3 00` (truncated to 0) | `AS023` value-range error |
| `add al, bl, 0x100` | `62 f4 7c 18 80 c3 00` (truncated to 0) | `AS023` |
| `add rax, rbx, 0x123456789` | `81 c3 89 67 45 23` (truncated to low 32 bits) | `AS200`/`AS023` |
| `add {evex} rax, 0xFFFFFFFF` | `62 f4 fc 08 83 c0 ff` (treated as `-1`) | `AS200` (64-bit immediate must be sign-extension recoverable) |

## 3. Decisions

**D1 — Two-operand immediate rows: `role=0` + `SEL` + `NFOK` + `NM`, 7 rows.** `80 /0+ib` (8-bit), `83 /0+ibs` and `81 /0+iz` (16/32/64-bit). `SEL`
  is required: without `{evex}` /`{nf}` `add rax, 1` must keep
  the legacy encoding `48 83 c0 01` ; `NFOK` lets
  `{nf}` hit; `NM` guarantees no mask. 16-bit
  adds `66` , 64-bit adds `W` .

**D2 — Three-operand immediate rows: `role=2` (NDD) + `NOOPT`, 7 rows.** No new role: role 2's index rules are `vvvv=op0` ,
  `rm=last non-immediate` , `reg=first operand` ; the immediate row fixes the first `{offs}`
  as `/0` (`ext != 0xFF`) and `reg` takes `ext` , so
  the four positions land exactly at `vvvv=op0` , `reg=/0` , `rm=op1`
  — matching measurement (`62 f4 fc 18 83 c3 01`). `NOOPT`
  is generator-enforced (ADR-0175 D5): without it the nasm dialect's omissible-operand rule
  would expand `add rax, 1` into `add rax, rax, 1` and silently emit APX bytes.

**D3 — EVEX trailing immediate accepts `+ibs` and `+iz`, semantics by `imm` code.** The generator records `+ibs` /`+iz` on EVEX rows
  as `imm = IMM_CODES[...]` , `ib = 1` ; `+ib` /`+ib2` keep
  the status quo (`imm = 0`). Encoder side:

- **Selection** (`insn_imm_selectable`): when `f->imm == ibs` , decide with `imm8_ext_fits(v, imm_target_width(a, gw))` ; on failure
  yield to the later `81/iz` row; `iz` is always selectable. Symbol references
  take 0 in the first pass per existing rules (stable two-pass length).
- **Emission** (`emit_trailing_imm`): `ibs` writes 1 byte, out of range reports `AS023` ;
  `iz` writes `gw == 2 ? 2 : 4` bytes, value range judged as 16/32-bit; a 64-bit operand's imm32
  still requires `(int32_t)v == v` , otherwise `AS200` (same policy as the GPR path).
- `f->ibw` stays 1 on these rows, no new field; the semantic difference is carried by `f->imm` .

**D4 — Memory destination requires explicit width (new `rN/mN!` type words).** A two-operand row's destination can be a register or memory; use
  4 new type words `r8/m8!` , `r16/m16!` , `r32/m32!` , `r64/m64!` (fixed
  width + `F_MEM_REQ` ). The memory branch of `match_gpr_desc()` gains a
  check: missing width with `OPF_MEM_REQ` on the type returns `MATCH_NEED_SIZE` (that
  flag previously only took effect in the vector branch). Thus `add {evex} [rax], 1`
  reports `AS119 operand size required` instead of silently encoding on one of the 8/16/32/64-bit
  rows. Three-operand rows get width from the destination register and the
  memory source may omit width (`add rax, [rbx], 1`), matching NASM.

**D5 — Disassembly takes immediate bytes by `imm` code and keeps `strict`.** `render_kind6()` 's trailing immediate width becomes: `ibs` → 1; `iz` →
  `pp == 66 ? 2 : 4` ; otherwise → 1. The generator's `imm_short_flag()` extends from "kind 4
  only" to kind 6 (same kind, same `ibs` value, compatible operand types),
  so small values in an `81` row render `strict word/dword` on disassembly and
  re-encoding will not select `83` (ADR-0054 D8 round-trip constraint). `strict` width
  checking for kind 6's `iz` uses "2 bytes for 16-bit operands,
  4 otherwise" (`imm_code_width(iz)` is fixed 4): otherwise `add ax, bx, strict word 0x7f` matches neither `iz`
  (4) nor `ibs` (1), and the disassembled text cannot re-encode. GPR's
  `81/iz` has the same gap (`add word [rax], strict word 0x7f`
  still reports an error), out of scope, kept as-is and registered.

**D6 — Row order and shape table.** Two-operand 7 rows and three-operand 7 rows must be adjacent to `add` 's
  other forms with `83` before `81` (invariant INV-04). Forms 3547 → **3561** .

| Row | Type words | Encoding | flags |
| --- | --- | --- | --- |
| 2op 8 | `r8/m8!,imm` | `80/0+ib` | `EVEX.LIG.NFOK.SEL.NM.NP.M4` |
| 2op 16 ibs | `r16/m16!,imm` | `83/0+ibs` | `…66…` |
| 2op 32 ibs | `r32/m32!,imm` | `83/0+ibs` | `…NP…` |
| 2op 64 ibs | `r64/m64!,imm` | `83/0+ibs` | `…W…` |
| 2op 16 iz | `r16/m16!,imm` | `81/0+iz` | `…66…` |
| 2op 32 iz | `r32/m32!,imm` | `81/0+iz` | `…NP…` |
| 2op 64 iz | `r64/m64!,imm` | `81/0+iz` | `…W…` |
| 3op 8 | `gpr8,r8/m8,imm` | `80/0+ib` | `EVEX.LIG.NDD.NFOK.NOOPT.NM.NP.M4` |
| 3op 16 ibs | `gpr16,r16/m16,imm` | `83/0+ibs` | `…66…` |
| 3op 32 ibs | `gpr32,r32/m32,imm` | `83/0+ibs` | `…NP…` |
| 3op 64 ibs | `gpr64,r64/m64,imm` | `83/0+ibs` | `…W…` |
| 3op 16 iz | `gpr16,r16/m16,imm` | `81/0+iz` | `…66…` |
| 3op 32 iz | `gpr32,r32/m32,imm` | `81/0+iz` | `…NP…` |
| 3op 64 iz | `gpr64,r64/m64,imm` | `81/0+iz` | `…W…` |

## 4. Rejected alternatives

- **Keeping `+ib` and writing `+ib` on the `81` row too** : `iz` 's byte width is not 1, both disassembly
  and emission need width; and same-signature rows cannot be chosen by value.
- **Splitting fixed widths with `+iw`/`+id`** : `81 /0` 's immediate width follows the **operand width** — 2 bytes at 16-bit,
  4 bytes at 32/64-bit; splitting into two fixed-width groups disconnects from `iz` semantics and
  adds an encoding on the 16-bit row that cannot be cross-selected with the original.
- **Splitting two-operand register/memory into separate rows** : rows go from 7 to 14 and the `ibs` selection would be
  duplicated on the 8-bit and `iz` rows; one `rN/mN!` type word expressing both "register or
  memory" and "memory must have explicit width" is closer to the existing `m32!` notation.
- **Following NASM's bare-memory word default** : requires an asymmetric rule "only the 16-bit row catches bare
  memory", contrary to tatum's `AS198` /`AS119` explicit-width principle; the repo's existing `add [rax], 1` reports
  an error in the default dialect and byte in the nasm dialect, also
  inconsistent. Unify on explicit width by existing principle, registered as a deviation.
- **Adding role 6 for "immediate three operands"** : role 2 + `/0` already gives the identical four
  positions; a new role only adds index branches in encoder and disassembler.
- **Splitting the `{nf}` two-operand rows into a separate set** : `{nf}` is just `aaa` bit2, orthogonal
  to encoding width; one row with `NFOK` suffices.

## 5. Verification

- **Red phase** (before code changes): `add {evex} rax, 1` , `add {nf} rax, 1` ,
  `add rax, rbx, 1` , `add rax, [rbx], 1` , `add al, bl, 0x12` all rejected; `add rax, 1` is
  still `48 83 c0 01` and `add rax, rbx` is still `48 01 d8` .
- **Green phase** : both tables in §2 byte-identical; `0x7f` /`0x80`/`-1`/`0xff`
  selection boundaries; three `{nf}` combinations; three operands and memory source;
  `add rax, rbx` must not become APX in either dialect (`NOOPT` effective).
- **Round trips** : `62 f4 fc 08 83 c0 01` ⇄ `{evex} add rax, 0x1`
  , `62 f4 fc 0c 81 c0 34 12` ⇄ `{nf} add rax, 0x1234` , `62 f4 fc 18 83 c3 01`
  ⇄ `add rax, rbx, 0x1` , `62 f4 7d 18 81 c3 34 12` ⇄ `add ax, bx, 0x1234`
  , `62 f4 7d 18 81 c3 7f 00` ⇄ `add ax, bx, strict word 0x7f` ,
  `81` small value → `strict word/dword`
  with unchanged bytes on re-encode.
- **Negatives** : `add {evex} [rax], 1` reports `AS119` (missing
  width); `add [rax], rbx, 1` rejected; `add ax, bx, 0x10000` reports `AS023` ;
  `add rax, rbx, 0x123456789` reports `AS200` /`AS023`; `{nf}` on an
  unsupported form still reports the existing diagnostic.
- **Regression** : existing VEX/EVEX `+ib` rows (`vpslld`/`vcmpps` etc.) keep bytes and
  disassembly; BMI2 omissible operands do not regress; full Debug/Release CTest, byte-comparison matrix,
  audit `--check` , `check_insn_tables.py` , macro matrix and corpus all green.

## 6. Later batches

1. **Batch four** : `{rex2}` and EGPR auto-selection, including the independent defect
   of `add rax, r16` silently truncating to `r8` (ADR-0175 §6 item 2).
2. **Batch five** : the remaining `arith` members grouped by
   NF capability (`or`/`and`/`sub`/`xor` with `NFOK` , `adc` /`sbb`/`cmp` without).

## 7. Negative consequences

- **Two more immediate suffixes in the generator** : `+ibs` /`+iz` coexist with `+ib` on kind 6; new
  rows must write both `imm` and `ib` correctly; omitting `imm` falls back
  to the "imm8 always 1 byte" behaviour, exposed only on 16-bit/large-value cases.
- **The `imm` field changes from kind-4-only to shared kind 4/6** : comments and `insn_imm_selectable` 's branch must be synced,
  or future EVEX immediate rows will hit the same spot.
- **4 new type words** (`rN/mN!`): total type words 91 → **95** , `docs/high-level-design.md` and
  generator comments must be synced; `match_gpr_desc()` 's `OPF_MEM_REQ` is new behaviour.
- **Inconsistent with NASM's bare-memory default** : `add {evex} [rax], 1` encodes word in NASM and errors in
  tatum; this is **intentional tightening** , to enter `syntax-v0.1.md` §9.7's deviation
  list with a `deviation` label on the corresponding matrix entry.
- **GPR's 16-bit `81/iz` + `strict word` gap remains** : this batch only fixes kind 6's `strict`
  width criterion; existing spellings like `add word [rax], strict word 0x7f` still error (except the
  `add ax` accumulator form). Fixing it changes GPR's `iz` criterion, a
  separate behaviour change, registered here and not mixed in.
- **Form count 3547 → 3561** : `add` 's candidate count changes, the
  audit report must be regenerated and `--check` byte-identical.

## 8. Relationship to existing ADRs

- **ADR-0175** : this ADR lands its §6 batch three; D2's role 2 reuses
  its §3 D1 position rules, and the D5 `NOOPT` continues to be generator-enforced.
- **ADR-0174** : `SEL` /`NFOK`/`{evex}`/`{nf}` semantics unchanged; §2's `add {evex} rax, 5`
  row is only truly landed in this ADR.
- **ADR-0074 D3** : the omissible-operand rule is unchanged; three-operand rows exit that rule via `NOOPT` .
- **ADR-0025 D2/D3, ADR-0031 D2** : `ibs` /`iz` value range and "64-bit immediate
  must be sign-extension recoverable" are reused, with no new policy.
- **ADR-0054 D8** : `strict` round trip is extended to `81/iz` rows.
