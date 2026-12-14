---
title: "APX three-operand ND forms (add batch two: role=4/5 and the NOOPT line flag)"
adr_id: ADR-0175
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0175 APX three-operand ND forms (`add` batch two: role=4/5 and the NOOPT line flag)

- **Status** : Accepted (2026-12-02T09:20:00+08:00 drafted; 2026-12-02T09:23:00+08:00 the user confirmed "confirmed, start work" via option cards,
  TC-236 set Confirmed at the same time; the same day at 09:23, after implementation, D5,
  D6 and §7's fallback were revised per measurement — see the two "implementation revision" paragraphs)
- **Date** : 2026-12-02
- **Affected scope (after confirmation)** : `tools/insns.dat` ,
  `tools/gen_insn_tables.py` , `src/lang_insn_tables.h` (regenerated), `src/lang_asm.c`
  , `src/lang_disasm.c` , `tests/unit/test_lang_asm.c` ,
  `tests/unit/test_lang_disasm.c` , `tests/compare_nasm/nasm_syntax_matrix.py` , `docs/`
- **Related** : ADR-0174 (APX `add` first batch, `{evex}` /`{nf}`, `NFOK` /`SEL`),
  ADR-0074 D3 (NASM may omit operands), ADR-0170 (map4), separate ADR (to be
  drafted: immediate shapes), ADR-0002 (row order is semantics), ADR-0003 (generated artefacts)

## 1. Background and problem

ADR-0174 §6 split APX integer promotion into four batches; this ADR is **batch two** : the three-operand ND
  form of `add` . The two-operand form already landed in batch one (`62 f4 fc 08 03
  c3`) uses `EVEX.b = 0` with vvvv reserved; the three-operand form instead has `EVEX.b = 1` and vvvv carries the
  **first operand** (ND = New Data Destination), with ModRM's two positions giving the second and third operands.

The existing role vocabulary has only four values (`0` reserved, `1` NDS, `2` NDD, `3`
  NDS3), none of which expresses "vvvv = op0 and reg = op1 and rm =
  op2" — role=2 expresses `vvvv = op0` , but the encoder fixes `reg` to `op0` (`reg_idx =
  0`), so under three operands it writes `op0` into both vvvv and reg, emitting
  `rax` in two positions. role=3 expresses `vvvv = op2` , `rm = op1` , also the wrong direction.

The second problem is a **silent failure surface** : ADR-0074 D3's "NASM may
  omit operands" rule triggers on "there exists a form with `nops == n + 1`
  and `role != 0` ". Once `add` has a three-operand `role != 0` row, **`add rax, rbx` (two operands) in the nasm dialect would be expanded to `add rax, rax, rbx` and hit the APX three-operand row**
  , emitting `62 f4 fc 18 03 c3` while NASM gives `48 01 d8` . This is not
  "different arguments" but an entirely wrong byte stream, with no diagnostic.

## 2. Upstream basis and measured bytes

Criterion: NASM 3.02 `-f bin` (`bits 64`) byte-for-byte measurement, probe `temp/probe_apx_nd.py` (not committed).
  Evidence hierarchy per ADR-0054, no hardware measurement, byte contract follows NASM.

| Source | NASM 3.02 | Position assignment |
| --- | --- | --- |
| `add rax, rbx, rcx` | `62 f4 fc 18 03 d9` | `vvvv=op0` (rax), `reg=op1` (rbx), `rm=op2` (rcx) |
| `add eax, ebx, ecx` | `62 f4 7c 18 03 d9` | same, no W, pp=NP |
| `add ax, bx, cx` | `62 f4 7d 18 03 d9` | pp=66 |
| `add al, bl, cl` | `62 f4 7c 18 02 d9` | 8-bit uses `02` (`add r8, r/m8`) |
| `add rax, rbx, [rcx]` | `62 f4 fc 18 03 19` | `rm` is memory, `/r` same form |
| `add rax, rbx, [rcx+0x7f]` | `62 f4 fc 18 03 59 7f` | disp8 not compressed (tuple default) |
| `add rax, [rbx], rcx` | `62 f4 fc 18 01 0b` | `rm=op1` (memory), `reg=op2`, `01` (`add r/m, r`) |
| `add al, [rbx], cl` | `62 f4 7c 18 00 0b` | 8-bit uses `00` |
| `add {nf} rax, rbx, rcx` | `62 f4 fc 1c 03 d9` | `aaa` bit2=1, rest same |
| `add {nf} rax, [rbx], rcx` | `62 f4 fc 1c 01 0b` | NF orthogonal to NDM |
| `add {nf} al, bl, cl` | `62 f4 7c 1c 02 d9` | 8-bit NF |
| `add [rax], rbx, rcx` | — | **NASM rejects** (destination must be a register) |
| `add rax, rbx` | `48 01 d8` | legacy encoding, must keep matching it |

**Bit breakdown** (`62 f4 fc 18 03 d9`): `P2 = 0x18` → `b = 1` (ND), `V' = 1` ,
  `aaa = 000` ; `P1 = 0xfc` → `W = 1` , `vvvv = 1111` (inverted gives 0 = rax),
  `pp = NP` . The `{nf}` version has `P2 = 0x1c` , only adding `aaa` bit2.

## 3. Decisions

**D1 — Roles extended to 5, semantics defined as "who goes where".**

| role | name | vvvv | ModRM.reg | ModRM.rm | typical source |
| --- | --- | --- | --- | --- | --- |
| 0 | reserved | — | op0 | op1 (or last) | legacy forms, APX two-operand |
| 1 | NDS | op1 | op0 | after op1 | VEX three-operand |
| 2 | NDD | op0 | op0 | last | `push2`, `vpslld` (imm8) |
| 3 | NDS3 | op2 | op0 | op1 | BMI2 `shlx` class |
| **4** | **NDD3** | **op0** | **op1** | **op2** | **this batch: `add r, r, r/m`** |
| **5** | **NDM** | **op0** | **op2** | **op1** | **this batch: `add r, m, r`** |

role=4 differs from role=2 only in `reg` moving from `op0` to `op1` ; role=5 further moves `rm` one
  position forward from last. The four positions do not overlap, so "one operand into two places" cannot occur.

**D2 — Encoder looks up an index table by role, no subscript arithmetic.** The existing `rm_idx = (role == 3) ? last - 1 : last` and `reg_idx = store ? last : 0` become a static table
  (role → rules for `reg_idx/rm_idx/vvvv_idx` ); role 4 takes `reg_idx = 1`
  , role 5 takes `rm_idx = last - 1, reg_idx = last` . Adding a role
  then changes only the table, not the condition chain,
  and "role==4" does not appear in five different functions.

**D3 — `EVEX.b` derivation extended to roles 4/5.** ADR-0174 D2's criterion is `kind == EVEX && role == NDD && map == M4` ; this batch changes it
  to "role ∈ {NDD, NDD3, NDM} and map4" — all three
  are ND forms and `b` must be 1. AVX-512 NDD group
  forms such as `vprold` are still excluded by `map == M4` .

**D4 — 8 data rows (4 widths × 2 shapes).** Load (role=4): `02` (8-bit) / `03` (16/32/64-bit, width distinguished by `66` and `W` );
  NDM (role=5): `00` / `01` . All carry `EVEX.LIG.NFOK.NM.NP.M4` (16-bit plus `66` , 64-bit
  plus `W` ). **No `SEL`** : this batch's forms are selected by operand count and
  two-operand forms cannot reach them; `SEL` is reserved for two-operand APX rows with the
  same signature. Forms 3539 → **3547** , mnemonics 1713 and capability keys 103 unchanged.

**D5 — New row flag `NOOPT`, and narrowing the omission rule.** ADR-0074 D3's trigger gains `&& !f->noopt` . Reason in §1 item 2:
  without this guard `add rax, rbx` silently emits APX bytes. **It cannot be solved by row order** — the omission
  rule rewrites the operand list *before* matching, so row order does not
  participate; nor by `SEL` — `SEL` means "selected only by a
  decorator", while this batch's forms must be selected **without** a decorator.

*Implementation revision*: the missing-flag fallback was first written as "role != 0 and three operands and
  `op0` is a GPR type", which measurement showed wrongly hits BMI2 — `bzhi` /`sarx`/`shlx`'s `r32,r32/m32,r32` is
  exactly "role=3 + three operands + `op0` is GPR", and they **legitimately rely** on the omission rule
  (`shlx rax, rbx` equals `shlx rax, rax, rbx` in NASM). The fallback becomes "kind == EVEX && map ==
  M4 && role != 0 && operands ≥ 3" — APX-specific, not touching VEX's existing semantics.

**D6 — Disassembly also takes indices from the table, render order is operand order.** *Implementation revision (supplement to the same decision)*: in `render_kind6()` , `bcst = c->evex_b && rm_mem` would
  treat an ND form's memory operand as a broadcast — `add rax, [rbx], rcx` (`62 f4
  fc 18 01 0b`) has `b=1` and memory `rm` , so it requires
  a BC mark on `m64` and the whole thing falls back to a
  5-byte `db` . The criterion becomes `bcst = c->evex_b && rm_mem && !f->evexb` : an ND form's `b`
  means "new data destination", unrelated to broadcast (the same `f->evexb` exclusion already
  applies to `rnd` ). `render_kind6()` 's `reg_idx/rm_idx/vvvv_idx` switch to the same table
  as D2; three operands are rendered position by position, with the `i == rm_idx`
  position rendered as memory/register. **Three operands do not render `{evex}`** : `evexb = 1` already writes "this is an
  ND form" into the bytes and re-encoding selects by three operands, so
  the round trip is self-consistent (ADR-0174 D6's `f->nops <= 2` condition is therefore unchanged).

**D7 — Generator validation tightened by role.**

- role=4: exactly 3 operands, `op1` must be a register type (goes into `ModRM.reg`
  ), `op2` must be an r/m-capable type; no `/s` , no `+ib` .
- role=5: same, but `op1` must be r/m-capable and `op2` must be a register type.
- Both require `map == M4` (ND exists only in APX), otherwise an
  error — preventing roles 4/5 from being misused on VEX rows.

**D8 — Immediate shapes are not in this batch.** `add rax, rbx, 1` (`62 f4 fc 18 83 c3 01`) and the two-operand `add {evex} rax, 1` (`62 f4
  fc 08 83 c0 01`) share the "+ib/+iz encoding path on map4", and `iz`
  needs the immediate width derived from operand width. Mixing them in would produce two
  failure causes in the red phase, preventing layered diagnosis. A separate ADR handles them.

## 4. Rejected alternatives

- **Using role=3 (NDS3) for three operands** : NDS3 is `op2 → vvvv` , `rm = op1` , `reg = op0` ,
  while the measured bytes are `op0 → vvvv` , `reg = op1` , `rm = op2` —
  the opposite direction. Forcing reuse would make `add rax, rbx, rcx` emit bytes with
  `rcx` in vvvv, failing the byte-for-byte criterion on both sides.
- **No `NOOPT`, relying on "add's two-operand rows come first"** : the omission rule rewrites the operand list before matching, so
  `add rax, rbx` becomes three operands (`rax, rax, rbx`), and two-operand rows are skipped on
  count — row order cannot help, and the failure is silent (legal
  bytes with different semantics), explicitly forbidden by INV-04 as an implicit dependency.
- **Splitting `add rax, [rbx], rcx` into "register + memory" two forms** : the `rm` type word already accepts
  both register and memory (`r64/m64` and `m64` were verified
  in batch one), splitting rows only enlarges the diff.
- **Doing `{rex2}` together with this batch** : `add rax, r16, rbx` = `62 e4 fc 18 03 c3` already decodes (vvvv's bit4 goes
  through P2 bit3), but EGPR auto-REX2 is an independent defect
  (`add rax, r16` silently truncates to `r8` ); mixing would
  entangle "three operands" and "EGPR" failures. It stays batch four.

## 5. Verification

- **Red phase** (before code changes): `add rax, rbx, rcx` , `add rax, [rbx], rcx` , `add al, [rbx], cl` each
  report an "too many operands" class diagnostic; `add rax, rbx` is still `48 01 d8`
  . Confirm all three spellings currently fail, not "passing by accident".
- **Green phase** : the 8 shapes in the §2 table byte-identical to
  NASM; the three `{nf}` combinations (role=4, role=5, 8-bit) byte-identical; `add rax, rbx` **regression must still be `48 01 d8`** (the
  only external evidence that `NOOPT` works); the four `push2` /`pop2` rows unchanged.
- **Round trip** : `62 f4 fc 18 03 d9` ⇄ `add rax, rbx, rcx`
  , `62 f4 fc 18 01 0b` ⇄ `add rax, [rbx], rcx` , `62 f4 7c 1c 02 d9`
  ⇄ `{nf} add al, bl, cl` , byte-identical after re-encoding.
- **Four criteria** : syntax matrix (8 new positives + regression `add rax, rbx` +
  negative `add [rax], rbx, rcx` labelled `nasm_err` ), full Debug/Release CTest, audit `--check` ,
  `check_insn_tables.py` ; plus no regression in the macro matrix and corpus.
- **Counter-example guard** : `add [rax], rbx, rcx` must be rejected (NASM rejects it too); role=5 allowing `op1`
  to be memory must not let it through — destination is always a register.
- **Implementation result (2026-12-02T09:23)** : red phase all four spellings report `AS081`
  ("instruction 'add' expects 2 operands, got 3"); green phase all
  8 shapes in §2 and all three `{nf}` combinations byte-identical;
  `add rax, r16, rbx` = `62 e4 fc 18 03 c3` works incidentally (EGPR via vvvv bit4, an
  uncarded windfall of batch four); `add rax, rbx` is `48 01 d8` in both
  dialects (`NOOPT` effective); three round trips close; `test_lang_asm` 13026→**13071**, `test_lang_disasm`
  8140→**8219**; matrix 1355→**1370** (1335 byte-identical, 1340 NASM-accepted, 0 mismatches); forms
  3539→**3547**, mnemonics 1713 / capability keys 103 unchanged; 284/284 in
  both Debug and Release, 0 warnings; audit 1268/10/599 with byte-identical
  `--check` ; macro matrix 186 (183 same), corpus 71/71.

## 6. Later batches

1. **Batch three (separate ADR)** : `add` 's immediate shapes — two-operand `+ib` /`+iz`
   (8-bit `80 /0` , 16/32/64-bit `83 /0` and `81 /0` ) and three-operand `+ib`
   /`+iz` (`83 c3 01` / `81 c3 …` ), including `{nf}` combinations.
2. **Batch four** : `{rex2}` and EGPR auto-selection, including the independent defect of
   `add rax, r16` silently truncating to `r8` (target bytes `d5 18 03 c0` , S-11 measurement).
3. **Batch five** : the remaining `arith` members grouped by
   NF capability (`or`/`and`/`sub`/`xor` with `NFOK` , `adc` /`sbb`/`cmp` without).

## 7. Negative consequences

- Roles grow from 4 to 6, adding an index table each in encoder and disassembler;
  table correctness can only be guaranteed by "every role has at least one data row"
  — this batch has only role 4/5 `add` cases, and role 3 remains the only
  path covering NDS3, so changing the index table must also regress BMI2's `shlx` /`shrx`/`sarx`/`bzhi` rows.
- `NOOPT` is a **negative** flag: forgetting it on a new three-operand GPR form reopens
  the "two operands expanded to three" silent failure surface. Mitigation: the generator **requires `NOOPT`** for APX's
  "map4 + three operands + role != 0" (missing flag is an error); the cost
  is that this fallback covers only APX — non-APX three-operand GPR forms (if any in
  future) still need human judgement, because BMI2's similar shapes **legitimately** rely on the rule.
- Three-operand forms raise `add` 's form count from 19 to 27 and change the audit template's
  candidate count for `add` ; the audit report must be regenerated per process and `--check` verified.
- The new three-operand rendering path means `render_kind6()` 's index table no longer shares the same
  C code as the encoder — both must change together or "encodable but undecodable" results.

## 8. Relationship to existing ADRs

- **ADR-0174** : this ADR lands its §6 batch two; D3 extends its D2 (the role
  set for `b` derivation), and D4's data rows and §2's byte table continue its §2. ADR-0174's
  D4 "role=4/5 declared but unused" is superseded here by "landed together with the data rows".
- **ADR-0074 D3** : this ADR's `NOOPT` **narrows** that rule's trigger
  without changing its semantics (vector forms' omissible-operand behaviour is unchanged).
- **ADR-0002/0003** : new rows still obey "consecutive for one mnemonic"
  and "EVEX after non-EVEX"; generated artefacts are always regenerated, never hand-edited.
