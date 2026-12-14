---
title: r16 destination forms of movsx / movzx
adr_id: ADR-0173
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0173 r16 destination forms of `movsx` / `movzx`

- **Status** : Accepted (2026-12-02T07:19:04+08:00 drafted, 2026-12-02T07:24:50+08:00 the user confirmed "start work
  on the plan" via option cards; implementation code may be written)
- **Date** : 2026-12-02
- **Affected scope** : `tools/insns.dat` , `src/lang_asm.c` , generated tables, `tests/` , `docs/`
- **Related** : ADR-0115 (a candidate is not a
  defect), ADR-0054 (evidence hierarchy), ADR-0003 (generated artefacts), ADR-0122 (x87
  width words and default-width deviation), ADR-0167 (`movsx` width aliases)

## 1. Background and problem

After TC-230/231/232 the coverage audit has 14 candidates left (accepted by
  NASM, rejected by tatum), of which 4 share a root cause:

| Source | tatum current state |
| --- | --- |
| `movsx ax, bx` | `AS105`: operand 2 of 'movsx' must be a 8-bit general register |
| `movsxw ax, bx` | `AS105`: operand 1 of 'movsxw' must be a 32-bit or 64-bit general register |
| `movzx ax, bx` | `AS105`: operand 2 of 'movzx' must be a 8-bit general register |
| `movzxw ax, bx` | `AS105`: operand 1 of 'movzxw' must be a 32-bit or 64-bit general register |

There are two root causes, both at the data/source layer, not a lack of encoder capability:

1. In `tools/insns.dat` , `movsx` has `gpr16,rm8` , `gpr32,rm16`
   , `gpr64,rm16` but no **`gpr16,rm16`** ; `movzx` is the
   same (`gpr16,rm8`, `gpr32,rm16` , `gpr64,rm16` , missing `gpr16,rm16` ).
2. In the width-alias branch of `src/lang_asm.c` there is a hard-coded rejection (around
   line 8975) whose comment says "movsxw/movzxw 16-bit destination: SDM has no r16,r/m16 form".
   That assertion is **false** : the SDM Vol.2B MOVSX / MOVZX entries explicitly
   list `0F BF /r` = MOVSX r16, r/m16 and `0F B7 /r` = MOVZX r16, r/m16
   (16-bit operand size, selected by the `66` prefix). NASM's manual Appendix F
   lists the same form, which is where the audit template came from.

Under ADR-0054's evidence hierarchy (hardware measurement > manual > reference implementation > decoder), the three-way evidence
  agrees that this is a real form, and therefore a real gap in the ADR-0115 sense.

## 2. Forensics (NASM 3.02, `-f bin` )

Probes `temp/probe_movsx16.py` , `temp/probe_rest14.py` .

| Source | Bytes |
| --- | --- |
| `bits 64` `movsx ax, bx` | `66 0f bf c3` |
| `bits 64` `movzx ax, bx` | `66 0f b7 c3` |
| `bits 64` `movsxw ax, bx` | `66 0f bf c3` |
| `bits 64` `movzxw ax, bx` | `66 0f b7 c3` |
| `bits 64` `movsx ax, bl` | `66 0f be c3` |
| `bits 64` `movsx ax, word [rbx]` | `66 0f bf 03` |
| `bits 64` `movzx ax, word [rbx]` | `66 0f b7 03` |
| `bits 64` `movsx r8w, r9w` | `66 45 0f bf c1` |
| `bits 16` `movsx ax, bx` | `0f bf c3` (no `66`) |
| `bits 32` `movsx ax, bx` | `66 0f bf c3` |
| `bits 64` `movsx ax, [rbx]` | rejected: invalid operand sizes |

The key point: the `66` prefix appears whenever "the mode's default operand size ≠ 16",
  exactly matching the existing `gpr16` rule (`movsx ax, bl` = `66 0f be c3` ); `movsxw` /`movzxw` merely
  fix the **source** width to 2 at the source level, with the same bytes
  as `movsx ax, bx` . Bare memory `movsx ax, [rbx]` is likewise rejected by NASM (both rm8 and
  rm16 sources are possible), so this batch does not need to relax width inference.

## 3. Design decisions

**D1 — Add two data rows, placed next to the existing forms of the same mnemonic.**

```text
movsx       gpr16,rm16        GPR.0F:BF/r              i386
movzx       gpr16,rm16        GPR.0F:B7/r              i386
```

The generator requires forms of the same mnemonic to be consecutive: `movsx` goes after `gpr16,rm8` and
  before `gpr32,rm16` ; `movzx` at the same position. The three destination widths (16/32/64) are thus arranged
  in two sections "8-bit source block + 16-bit source block", with row-order semantics unchanged (INV-04).

**D2 — Remove the hard-coded rejection in `lang_asm.c`.** The premise of that code (no SDM form) is refuted by §2; keeping it
  would make "the table has a form but the assembler rejects it" self-contradictory and would
  keep `movsxw` /`movzxw` failing. After removal `movsxw ax, bx` goes through alias rewriting (source width fixed
  to 2) → the new `gpr16,rm16` row → the same bytes as NASM. The
  other checks in the alias branch (memory-source width rewriting, `AS120` size mismatch) are unchanged.

**D3 — Disassembly should fix itself, but a dedicated round-trip case is required.** Currently `66 0f bf c3` has no `gpr16,rm16` row to match in the first pass
  (strict `width_ok` comparison), so it falls to the second pass (treating `66` as
  a bare prefix), matches `gpr32,rm16` , outputs `movsx eax, bx` — re-encoding gives `0f bf c3` ,
  **a broken round trip** . With the new row the first pass hits with `width_ok(2)` and
  outputs `movsx ax, bx` . This is a defect fixed along the way and
  must enter the round-trip cases (both directions of `66 0F BF C3` and `0F BF C3` ).

**D4 — Bare memory still requires an explicit width word.** `movsx ax, [rbx]` continues to report `AS119` : with `rm16` added there
  are two possible source widths for a 16-bit destination, so `byte`
  /`word` must be explicit. This matches NASM's rejection (invalid operand sizes)
  and introduces no "guess source width from destination width" inference.

**D5 — Audit expected 14→10.** Four candidates close; both-sides-success 1264→1268. No
  new mnemonics or capability keys; forms 3529→3531.

**D6 — Do not touch the three adjacent families.** The remaining candidates split into three groups that this batch does not
  touch: `cvtsi2s*` /`vcvtsi2s*` memory without a width default (same policy question as ADR-0122
  D6's "not following NASM's 32-bit default", needing a separate decision); x87 `fiadd` /`ficom`
  default width (already registered deviation); and four NASM odd cases `bswap ax` / `lea eax,1`
  / `movabs eax,1` / `jmpe` (forensics case by case: the first three are NASM
  relaxations or rewrites, `jmpe` is a real instruction `0F 00 /6` needing separate evaluation).

## 4. Rejected alternatives and reasons

- **Data rows only, keep the assembler rejection** : `movsx ax, bx` would pass while `movsxw ax, bx` is still blocked by
  the hard-coded check; same bytes, one accepted and one rejected — self-contradictory.
- **Remove the hard-coded check only** : `movsxw ax, bx` would degrade into a misleading "operand
  2 must be 8-bit" error; the problem is unsolved.
- **Rewrite `movsx ax, bx` into another equivalent encoding** (e.g. via `xchg` or a 32-bit destination then
  truncate): bytes differ from NASM, breaking the byte-for-byte criterion.
- **Infer memory source width from destination width** (`movsx ax, [rbx]` → word): NASM does not do
  this, and it conflicts with the existing `AS119` explicit-width convention.
- **Merge the four families into one batch** : `cvtsi2s*` would require changing the "default width" policy (in direct conflict
  with ADR-0122 D6); mixing batches would prevent red/green phases from isolating the failing layer.

## 5. Negative consequences

- Form count +2; everything after `first_form` in `lang_insn_tables.h` shifts, so the diff
  size is determined by the generator and must be confirmed with `gen_insn_tables.py --check` .
- `AS119` 's hint text is given by a single `size_hint` value from the "best
  candidate"; after `movsx ax, [rbx]` it will still hint only `add byte` , while `word` is also acceptable.
  Improving the text is L0 and handled separately, not a criterion change in this batch.
- The 16-bit destination forms of `movsx` /`movzx` emit `0x66` in 32/64-bit modes; any existing
  golden covering the 66 form of these mnemonics may change text, which must be checked
  case by case at implementation time rather than by editing the golden to fit.

## 6. Review triggers

- If `movsxd r16, r/m16` (the 16-bit operand form of `63 /r` ) is
  later found to have an encoding, open a separate ADR: `63 /r`
  is `ARPL r/m16, r16` in legacy mode, a different family from this batch.
- If `AS119` changes to enumerate all acceptable width words, the two documentation notes in §5 must be synced.
- If the audit template is upgraded so `movsx ax, bx` no longer appears (TEMPLATE_VERSION
  change), reconfirm the candidate set before deciding whether this batch still holds.

## 7. Verification

- Red phase: first add `tc233-*` matrix positives plus
  `test_lang_asm.c` / `test_lang_disasm.c` cases, confirming the four still
  fail and `66 0F BF C3` still decodes to `movsx eax, bx` .
- Green phase byte-for-byte: all rows of the §2
  table; plus `movsx ax, byte [rbx]` `66 0f be 03` and `movzxw ax, word [rbx]` `66 0f b7 03` .
- Negatives: `movsx ax, [rbx]` (`AS119`), `movsxw ax, bl` (`AS120`), `movsx ax, eax` (width
  mismatch), the `r8w` form under `bits 32` .
- Round trips: `66 0F BF C3` ⇄ `movsx ax, bx` , `0F BF C3`
  ⇄ `movsx eax, bx` , `66 0F B7 C3` ⇄ `movzx ax, bx` .
- Gates: generated artefacts `--check` , audit `--check` (candidates
  14→10), 284/284 Debug/Release CTest with 0 warnings, no regression
  in the three criteria, documentation gates and `git diff --check` .
- Red phase measurements: 8 assembly failures, 16 disassembly failures (two of which
  are broken round trips of `66 0F BF C3` / `66 45 0F BF C1` ), 9 matrix mismatches.
- Green phase measurements: `test_lang_asm` 12949→**12981**, `test_lang_disasm` 8023→**8090**; matrix
  1330→**1340** (1316 `same` , 1320 NASM-accepted, 0 mismatches); audit
  1264/14/599→**1268/10/599** with consistent `--check` ; forms 3529→**3531**, `insns.dat` 4302→**4307**
  lines, mnemonics 1713 and capability keys 103 unchanged;
  diagnostic call sites 882→**881** (one `AS105` call site
  removed, coverage still 100%), diagnostic codes still 505.
- During implementation also flip two old assertions with the same wrong premise: `movzx ax, ax` (NASM encodes
  `66 0F B7 C0` ; same-width extension is meaningless but legal) and `movsxw` /`movzxw ax, bx` (exactly the
  case this ADR fixes). Both comments cite the false premise "SDM has no such form".
