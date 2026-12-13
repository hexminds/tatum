---
title: Diagnostic priority when a memory operand lacks an explicit size
adr_id: ADR-0120
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0120 Diagnostic priority when a memory operand lacks an explicit size

- **Status**: Accepted (2026-11-30T07:46:09+08:00; the user chose "fix the diagnostic first and submit together" on the option card, i.e. approved this ADR and TC-168 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `src/lang_asm.c` (the failed-candidate tie-break rule in `enc_insn_db()`), `tests/unit/test_lang_asm.c`; the diagnostic code set is unchanged (still `AS119`/`AS105`)
- **Related**: ADR-0054 §8 (the minimal implementation of diagnostic tiers: report the one closest to the user's typo), ADR-0119 (a probe by-product of this batch), ADR-0002 / INV-04 (row order is semantics)

## 1. Background and problem

The memory operands of `cvtsi2sd` and `cvtsi2ss` **must** carry an explicit width (`m32!` / `m64!` in `insns.dat`, where `!` = fixed source width, not shared); when the width is omitted the assembler should report "explicit size required". What it actually reports is a type error:

| Source (`bits 64`) | tatum current | Expected |
| --- | --- | --- |
| `cvtsi2sd xmm0, [eax]` | `AS105 operand 2 of 'cvtsi2sd' must be a 32-bit general register` | `AS119 operand size required (add dword or qword)` |
| `cvtsi2ss xmm0, [eax]` | same as above (`AS105`) | same as above |
| `vcvtsi2sd xmm0, xmm1, [eax]` | `AS119` (correct) | `AS119` |

The root cause is the failed-candidate selection in `enc_insn_db()`: when every form misses, it picks one to report by "latest mismatch position", judged by `if (pos > best_pos)` — **strictly greater**, so among several candidates at the same position the earliest row wins. `cvtsi2sd`'s row order is

```
cvtsi2sd xmm,r32      ← register-only: a memory operand reports MATCH_KIND at pos 1
cvtsi2sd xmm,r64
cvtsi2sd xmm,m32!     ← accepts memory but needs an explicit width: reports MATCH_NEED_SIZE at pos 1
cvtsi2sd xmm,m64!
```

Both candidates stop at pos 1, so the "register-only" one steals the diagnostic, and the message becomes "must be a 32-bit general register" — even though the same mnemonic clearly has memory forms and all the user has to add is `dword`/`qword`. The VEX form has no such problem: its three-operand forms have no register-only candidate at the same position, so `MATCH_NEED_SIZE` wins naturally, which is why `vcvtsi2sd xmm0, xmm1, [eax]` has always reported correctly — **two shapes of the same instruction family report two different diagnostics**, itself a diagnosability defect (an INV-01-style inconsistency).

## 2. Decisions

- **D1 Only change the tie-break rule, not the row order**: at the same mismatch position, if the current candidate is `MATCH_NEED_SIZE`, the selected candidate is `MATCH_KIND`, and **the mismatched operand is a memory operand**, let `MATCH_NEED_SIZE` win. All other cases keep the original "strictly greater" (`MATCH_WIDTH` still goes through the existing dedicated `width_op` channel and is unaffected).
- **D2 Put the condition in the match layer, not in a specific instruction**: no per-mnemonic special-casing, no reordering of `insns.dat`. Row order is semantics (INV-04); reordering rows to make a diagnostic look nicer is equivalent to changing semantics; per-mnemonic special-casing violates "instruction behaviour is data-table-driven" (INV-03).
- **D3 The diagnostic code set is unchanged**: still reuse `AS119` (size required) and `AS105` (type mismatch); no new code, no change to the message format.
- **D4 Criteria**: unit tests assert that size-less memory operands of `cvtsi2sd`/`cvtsi2ss` report `AS119` with a message containing `dword or qword`; a reverse assertion that a **register** type error such as `cvtsi2sd xmm0, bl` still reports `AS105` (the tie-break only applies to memory operands); the full Debug/Release CTest is green, confirming no existing case depends on the message that changed.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Move the `m32!`/`m64!` rows before `r32`/`r64` | Row order is semantics (INV-04); changing it means re-verifying the selection preference and product bytes of every form of that mnemonic; changing semantics for one message is not worth it |
| Special-case `cvtsi2sd`/`cvtsi2ss` | Violates INV-03; the same shape (register-only plus memory-but-needs-width) will appear again, and special-casing does not scale |
| Always prefer `MATCH_NEED_SIZE` over `MATCH_KIND` | Would affect scenarios where the operand should not be memory at all (e.g. `mov [eax], cr0`), misreporting "wrong category" as "size required" — exactly the reverse-misleading that ADR-0054 §8 avoids |
| Leave it unchanged and register it as a known difference | The VEX shape of the same family reports correctly while the SSE shape reports wrong, and the user cannot fix it by following the hint; it is a pure diagnostic-selection problem with a change smaller than 10 lines |

## 4. Consequences

**Positive**: both the SSE and VEX shapes give the same actionable hint for the same typo; the change is confined to the failed-candidate tie-break, with the encoding path, product bytes and diagnostic code set all unchanged.

**Negative**: `enc_insn_db()`'s failure selection gains one more conditional branch, which must be locked by unit tests to "only applies to memory operands"; the audit report's diagnostic text for these two candidates changes and must be regenerated (the classification counts are unchanged — both remain "NASM accepts, tatum rejects").

**Review triggers**: if the failed-candidate selection is later changed to a scoring scheme or a new match tag is introduced, this rule must be re-expressed.

**Acceptance**: two positive unit cases + one reverse boundary pass; both-configuration CTest green; the audit report regenerated with unchanged classification counts.
