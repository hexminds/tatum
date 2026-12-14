---
adr_id: ADR-0204
title: Correcting the accounting for the remaining form-audit rejects
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0204 Correcting the accounting for the remaining form-audit rejects

## Status

Accepted (2026-12-03; of "add the 7 rows per §4.2" and "add all 29 rows per §11"
the user chose the former).

## Background

- `docs/comparison/insn-form-gap-audit-2026-12.md` §4.2 has already ruled: accepting 64-bit forms such as
  AMX/TMM in 32-bit mode is NASM being permissive (tatum's `AS234` is correct), and
  `pop cs` is NASM accepting the 8086 shape, out of scope.
- After TC-288 the rerun of `tools/probes/insn_form_census.py` had §11 write, for the 117 `gap_reject` rows,
  "64 permissive + 24 non-goals + 29 later cards".
- The measured grouping is: 64 permissive (excluding `pop cs`), 24 non-goals, 29 remaining.
  The last group is really 4 APX ND aliases + 3 MSR imm32 + 21 AMX 32-bit
  `AS234` + 1 `pop cs`. §11's permissive list names `pop cs` while its count excludes it,
  and it also files the 21 AMX rows already ruled permissive by §4.2 as later cards, which is an internal conflict.

## Decision

1. **Take the existing §4.2 ruling as authoritative**: the 21 AMX 32-bit `AS234` rows and `pop cs`
   stay classified as NASM permissiveness/out of scope; no rows are added and AMX's `B64` gating is not changed.
2. **The real gap this round is only 7 rows**: the four
   `reg64,reg64` ND aliases of `push`/`pushp`/`pop`/`popp`, plus the three
   imm32 forms of `rdmsr`/`urdmsr`/`uwrmsr`.
3. **Correct audit §11**: change the split to "86 permissive (64 + AMX 21 + `pop cs` 1)
   + 24 non-goals + 7 later cards", and rewrite §11's inconsistent wording to agree with §4.2;
   keep the discovery trail in the audit so the counts can be re-derived.
4. **Leave ADR-0196 alone**: that ADR already corrected the XED map7 misreading, and this round's MAP7
   support serves MSR imm32 only, unrelated to the APX `ccmp`/`ctest` map4 work.

## Alternatives and why they were rejected

- **Add all 29 rows as §11 literally says**: that requires removing AMX's `B64` gating and adding `pop cs`,
  directly overturning §4.2 and the established "AMX is 64-bit only" conclusion, with no new evidence that AMX
  executes in 32-bit mode. Rejected.
- **Keep §11 as it stands and explain it in the task card only**: the controlled documents would then contradict each other numerically,
  violating INV-01 (specification, implementation and tests describe the same thing). Rejected.
- **Settle AMX's 32-bit legality first**: the user has explicitly chosen to close per §4.2,
  so no separate read-only investigation is started this round. Rejected.

## Negative consequences

- The planned 29 rows shrink to 7; adding 32-bit AMX or `pop cs` later
  requires a new ADR that overturns §4.2, and cannot be slipped in under this round.
- Audit §11's counts are rewritten, so the "29" quoted in older sessions and handoffs becomes a historical statement;
  this ADR and the chronicle explain its origin.

## Review triggers

- A hardware measurement or explicit SDM text shows AMX executing in 32-bit mode;
- the legality of `pop cs` in 32-bit mode is re-established as a requirement;
- a rerun of the form audit classifies the remaining `gap_reject` rows differently from the numbers here.

## Grounds

- `docs/comparison/insn-form-gap-audit-2026-12.md` §4.2, §11.
- `tools/probes/insn_form_census.py` rerun output:
  `temp/probes/insn_form_census_current.json` (same 10753 / reject 117 /
  diff 20).
- `AGENTS.md` §10 (stop on an inconsistency, record it, wait for a decision).
