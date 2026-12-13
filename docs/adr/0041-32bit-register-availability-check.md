---
title: Move the 16/32-bit register-availability check into the single form-emission entry point
adr_id: ADR-0041
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0041 The 16/32-bit register-availability check moves into the single form-emission entry point

- **Status**: Accepted (the user chose "fix `bits 32` silent mis-encoding" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: the form-emission entry point and `build_rex` in `src/lang_asm.c`; the mode-gating wording in `syntax-v0.1.md` §9.3/§9.6
- **Related**: TC-043; the defect was found while re-running TC-042's fixed cases (those 2 `nasm_reject` entries)

## 1. Background and problem

16-bit and 32-bit modes have no REX prefix, so registers like `r8`–`r15`, `spl`/`bpl`/`sil`/`dil`, and `xmm8`–`xmm15` are **not encodable** in those modes. Tatum already has a predicate:

```c
if (a->bits != 64) {
    for (i…) if (ops[i].kind == OP_REG &&
                 (ops[i].reg->code >= 8 || ops[i].reg->force_rex)) → error
}
```

The problem is that this predicate lives inside `build_rex()`, which is only called on the **GPR encoding path**, and the callers do not pass a consistent operand count:

| Call site | nops passed |
| --- | --- |
| `enc_in_out` | 1 |
| `enc_desc_rm` | 1 |
| `enc_gpr_form` | 1 |
| `emit_branch_form` | 1 |
| `enc_desc_mem` | **0** (passes `NULL`) |

In other words, for every form emitted through the **SSE / MMX / x87 / FIXED encoders**, this check simply never runs. Measured (`bits 32`):

| Source | Now | Should be |
| --- | --- | --- |
| `pmovmskb r12d, xmm0` | silently encodes `66 0F D7 E0` (R12D treated as ESP) | `register 'r12d' is not available in 32-bit mode` |
| `pmovmskb r12d, mm0` | silently encodes `0F D7 E0` | same |
| `pextrw r12d, mm0, 1` | silently encodes `0F C5 C0 01` | same |
| `pextrw r12d, xmm0, 1` | silently encodes `66 0F C5 C0 01` | same |
| `movdqa xmm8, xmm0` | silently encodes `66 0F 6F C0` (treated as xmm0) | `register 'xmm8' is not available in 32-bit mode` |

Contrast: `movd r12d, xmm0` and `pinsrw xmm0, r12d, 1` report the error correctly — those two registers fall in the **rm field**, where `build_rex`'s `nops = 1` happens to cover them. Within the same mnemonic family, "writing to the rm field errors, writing to the reg field silently mis-encodes" is the hardest kind of inconsistency for a user to notice: the output is **valid machine code**, just with a different register as the operand.

Silent mis-encoding is far worse than an error: an error makes the user fix one line; silent mis-encoding hands the user a binary that runs with the wrong result.

## 2. Decision

### D1 Move the check to the `emit_insn_form()` entry point

`emit_insn_form()` is the **only** form-emission entry point (it has a single caller in the whole file: `asm_stmt_inner` → the `return emit_insn_form(...)` inside the match loop). Walking the operands once at its entry covers GPR / SSE / MMX / AVX / x87 / FIXED in one place, with no per-encoder additions.

The spot is after the `n64` determination and the `far` reverse check, before the dispatch on `f->kind` — alongside the two existing "form-level general checks", so readers can find it.

### D2 Reuse the `code >= 8 || force_rex` predicate

No new concept: the predicate shares the **same source** as the one in `build_rex`.

- `code >= 8`: `r8`–`r15`, `r8b`–`r15b`, `xmm8`–`xmm15`, `ymm8`–`zmm31`, and so on;
- `force_rex`: `spl`/`bpl`/`sil`/`dil` (the "new" low-8-bit registers, which need REX so they don't collapse to `ah`/`ch`/`dh`/`bh`);
- In 16-bit mode `ah`–`bh` are `code 4..7` with the `high8` flag, so they are unaffected.

### D3 Delete the old loop in `build_rex`

It is both **incomplete** (callers pass `nops` 1 or 0 depending on their mood) and a duplicate predicate. Keeping it means "who owns this check" has two answers, and the next person has a non-trivial chance of editing the wrong spot. After deletion `build_rex` has the single job of "computing the REX byte".

### D4 Report the error at the operand's own position

The entry loop uses `ops[i].line` / `ops[i].col`, more precise than the statement-level `line`/`col` passed into `build_rex` — the two operands of `pmovmskb r12d, xmm0` sit in different columns.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Add the check to every encoder | Seven encoder kinds × their call sites, and one miss is the same class of silent mis-encoding; moreover `build_rex`'s `nops` has already shown that "relying on call-site diligence" inevitably drifts |
| Change every `nops` in `build_rex` to `ol->n` | Treats the symptom: it only works on paths that call `build_rex`, SSE/MMX/FIXED still go unchecked; and `build_rex`'s responsibilities keep growing |
| Reject by mode at parse time (`parse_operand`) | The parse layer doesn't know which form is ultimately matched; the same `r12d` is legal in `bits 64`, and parse time has no answer to "will this statement actually use it" |
| Add a match-phase filter that skips mode-mismatched candidate forms | It makes "all forms were skipped" degrade into a wrong message like `unsupported instruction`, losing the specific reason "the register is unavailable" (ADR-0020 §8 already hit this "who reports when everything is skipped" trap) |

## 4. Consequences

**Positive**

- The five kinds of silent mis-encoding become errors (table above), with a message identical to the rm-field one;
- The check converges from "7 encoders each handling a slice" to "1 entry handling everything"; new encoder kinds no longer have to think about it.

**Negative / risks**

- No **legal** input is affected: `bits 64` short-circuits the whole check; legal registers in `bits 16`/`bits 32` all satisfy `code < 8` with no `force_rex`. The predicate is a pure data property, independent of the form.
- If an encoding with "code ≥ 8 encodable in 32-bit mode" ever appears (none exists today; EVEX's `zmm16`–`zmm31` are likewise illegal in non-64-bit mode), this check must be relaxed per register class. The trigger condition is recorded here; when it fires, amend this ADR before changing the code.

## 5. Review triggers

- A non-x86 target, or a register naming scheme other than "numbered 0–7", is introduced;
- 32-bit mode supports `xmm8`+ encodings (which need a non-REX extension mechanism, of which there is none today);
- If `build_rex` is ever called from a path other than `emit_insn_form` (e.g. a hand-written whole-encoding fast path), the check point must be re-evaluated — the **single entry point** is this decision's premise.
