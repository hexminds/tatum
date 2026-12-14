---
title: "APX batch seventeen: conflict diagnostics for `{rex2}` against `{vex}`/`{evex}`/`{nf}` (closing a gap)"
adr_id: ADR-0190
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0190 APX batch seventeen: conflict diagnostics for `{rex2}` against `{vex}`/`{evex}`/`{nf}` (closing a gap)

- **Status**: Accepted (2026-12-02 the user asked to "go ahead"; scope =
  D1–D4 of this ADR and TC-253; supersedes the "combining `{rex2}` with
  `{vex}`/`{evex}`" gaps in ADR-0183 D5, ADR-0185 D5, ADR-0187 D4 and ADR-0188 D4)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `src/lang_asm.c`, `src/diag_codes.def`
  (`docs/diagnostics.md` regenerated), `tests/`, `docs/`; **unchanged**:
  `tools/insns.dat`, `tools/regs.dat` and any generated table
- **Related**: ADR-0177 D3 (`{rex2}` is mutually exclusive with
  `{evex}`/`{nf}`), ADR-0143 (`{vex}`), ADR-0174 (`{evex}`/`{nf}`),
  ADR-0183 D5, ADR-0185 D5, ADR-0187 D4, ADR-0188 D4, ADR-0115
  (why acceptance-surface differences are recorded one by one)

## 1. Background and problem

`{rex2}` and `{vex}`/`{evex}`/`{nf}` are all statement-level encoding-selection decorators and are semantically
mutually exclusive: REX2 is the APX legacy-form prefix, VEX/EVEX is the other encoding prefix, and one instruction
cannot take both paths. But the current implementation splits the conflict check across two places with an
inconsistent order, so the same class of mistake lands on a different diagnostic depending on how it is spelled:

| Source (`bits 64`, `--syntax nasm`) | Before | Expected |
| --- | --- | --- |
| `{rex2} {vex} add eax, ebx` | `AS259` (no VEX form) | `AS268` conflict |
| `{rex2} {vex} add rax, rbx` | `AS259` | `AS268` conflict |
| `{vex} {rex2} add rax, rbx` | `AS259` | `AS268` conflict |
| `{vex} vaddps {rex2} xmm0, xmm1, xmm2` | `AS267` (no REX2 form) | `AS268` conflict |
| `{evex} {rex2} add rax, rbx` | `AS268` (text names only `{evex}`/`{nf}`) | `AS268` conflict |
| `{rex2} {nf} add rax, rbx` | `AS268` | `AS268` conflict |

`AS259` and `AS267` describe "this mnemonic has no such encoding form", which is unrelated
to what the user actually got wrong (two prefixes that exclude each other); the missing
`{vex}` also leaves the `AS268` text covering only half of the decorators. The gap lists in
ADR-0183/0185/0187/0188 recorded this combination as "open another ADR/TC", and it was never closed.

## 2. Evidence

**NASM 3.02 (`-f bin`, `bits 64`)** reports `instruction has conflicting
prefixes` for all six spellings above (there is a second error about the
missing form, but the first one already classifies it as a conflict).

**This repo measured before the change** (`tatum --syntax nasm`, `bits 64`) is the
table in §1: three `AS259`, one `AS267`, two `AS268` (whose text lacks `{vex}`).

Two points follow from this:

1. A conflict is a relation **between decorators** and does not depend on whether the mnemonic
  has a given form — so the judgement must precede the form check for "has a VEX/REX2 form";
2. `{vex}` can be written at the head of a statement but can also appear outside that head
  channel (for example the `{rex2}` in `vaddps {rex2}` follows the mnemonic and is recorded
  during operand parsing), so both flags are reliable only after operand parsing has finished.

## 3. Decision

**D1 — Move the conflict check after operand parsing and before instruction
dispatch.** `encode_insn()` judges uniformly after `parse_operands()` returns:

```
if (enc_rex2 && (force_vex || enc_evex)) -> AS268, reject
```

`{nf}` already implies `enc_evex`, so no separate test is needed. This way the statement-head
spelling and the post-mnemonic spelling (`add {rex2} …`, `vaddps {rex2} …`) share one path,
and the order of `{rex2}` (`{vex} {rex2}` or `{rex2} {vex}`) does not change the result either.

**D2 — Delete the old AS268 branch in `enc_insn_db()`.** The conflict is already intercepted by D1, so
the inner branch is unreachable; keeping it would let the two judgements fork again. The `{rex2}` block in
`enc_insn_db()` keeps only three checks: "64-bit only", "requires the R2OK same-operand form" and "APX capability".

**D3 — Add `{vex}` to the `AS268` text.** Change `'{rex2}' cannot
be combined with '{evex}' or '{nf}'` to `'{rex2}' cannot be
combined with '{vex}', '{evex}' or '{nf}'`; the description in
`src/diag_codes.def` becomes "`{rex2}` cannot be used together with
`{vex}`, `{evex}` or `{nf}`", and `docs/diagnostics.md` is regenerated.

**D4 — Close the gap.** The "combining `{rex2}` with `{vex}`/`{evex}`" items in ADR-0183
D5, ADR-0185 D5, ADR-0187 D4 and ADR-0188 D4 are superseded by this ADR: this is not an
acceptance surface waiting to be implemented but a **permanent conflict** rule. The gap
lists in `syntax-v0.1.md` §9.7 and `design-insn-tables.md` are rewritten accordingly.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Add a uniform check at the top of `enc_insn_db()`, keeping the current structure | Does not cover the hand-written encoder and string-instruction paths; `enc_insn_db()` is only called from database dispatch, so the conflict verdict is missed whenever an instruction is implemented another way. |
| Judge only inside the statement-head prefix loop | A `{rex2}` after the mnemonic (`add {rex2} …`) is recorded during operand parsing and is invisible at the head stage, so `{vex} vaddps {rex2} …` would be missed. |
| Let the `{rex2}` plus `{vex}` combination fall into the "missing form" diagnostics (`AS259`/`AS267`) | The diagnostic points at the wrong place; both are legal decorators and the user got the combination wrong, not the form, which violates the spirit of INV-06 that a diagnostic names the real cause. |
| Accept the combination and pick one prefix ourselves | There is no architectural basis; the two encoding paths differ semantically, and silently choosing one emits bytes the user did not ask for (violating the "never silent" rule). |
| Keep the old `{evex}`/`{nf}` text and add `{vex}` only on the new path | The same code would read differently per path, which INV-01 cannot close; the user-visible `AS268` text must exist as a single string. |

## 5. Consequences

**Positive**

- All six spellings now report `AS268`, and the diagnostic points at a "decorator conflict" rather than a "missing form";
- The judgement point moves from "inside database dispatch" to "before dispatch", covering
  every instruction implementation path (database, hand-written, string instructions);
- The four gaps in the older ADRs close at once, so the `syntax`
  / `design` / `status` wording agrees with the implementation;
- No generated table, data row or encoding byte changes; the regression surface is the diagnostic branch only.

**Negative**

- The `AS268` text and the `docs/diagnostics.md` change are user-visible
  interface changes, so Golden and the docs need syncing (done in this batch);
- The judgement relies on side-effect flags from operand parsing (`enc_rex2`/`enc_evex`); if
  decorator parsing later moves out of `parse_operands()`, the judgement point must be re-confirmed;
- The conflict check precedes the "`{rex2}` is 64-bit only" check: under
  `bits 32`, writing `{rex2} {vex}` together now reports `AS268` rather
  than `AS270`, which is deliberate (the conflict is more fundamental).

## 6. Review triggers

- Decorator parsing moves out of `parse_operands()` or becomes a pre-scan;
- A later NASM / SDM version allows REX2 and VEX/EVEX to coexist on one instruction;
- `AS268` is given a new conflict partner (for example `{xop}`) or its text needs extending;
- A caller appears that needs to distinguish "conflict" from "missing form".

## 7. Grounds

- Status quo: `encode_insn()` (after operand parsing) and `enc_insn_db()`
  (the old AS268 branch) in `src/lang_asm.c`; AS268 in `src/diag_codes.def`.
- Evidence: NASM 3.02 `-f bin` (`temp/tc253/*.asm`, not committed) reports `instruction has
  conflicting prefixes` for all six spellings; the pre-change repo diagnostics are the table in §1.
- Objects closed: ADR-0183 D5, ADR-0185 D5, ADR-0187 D4, ADR-0188 D4.
