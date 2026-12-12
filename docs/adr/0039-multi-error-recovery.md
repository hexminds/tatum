---
title: "Multi-error recovery: continue within a layer, do not cascade across layers, and introduce --max-errors"
adr_id: ADR-0039
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0039 Multi-error recovery

- **Status**: Accepted (the user picked "T3 multi-error recovery" on 2026-11-19)
- **Revision**: 0.2 — D5's termination point changed to "skip the relaxation round, **still run pass 2**" (otherwise the most common undefined-symbol errors would only be visible after all pass-1 errors are fixed), and the D2/D5 consequences for the listing and the lexer diff harness were added (2026-11-19 implementation period)
- **Date**: 2026-11-19
- **Scope**: `lang_lexer`, `lang_parser`, `lang_exec`, `lang_asm`, `diag`, `TatumOptions`/CLI; the diagnostics sections of the contract docs [`syntax-v0.1.md`](../syntax-v0.1.md) and [`guide-user-manual.md`](../guide-user-manual.md)

## 1. Background and problem

The `%` prefix preprocessor **already** reports per line: a file with three `%bogus` sites reports three `unknown directive` errors. But the `lang` front end is the opposite — each of the four layers (lexer / parser / execution / assembly) returns at the **first** error, so the user fixes one and recompiles:

```
$ tatum --frontend lang multi.asm     # lines 6/8/11/13 each have an error
multi.asm:6:1: error: unsupported instruction 'bogusinsn'
                                      # ← the other three are not reported
```

Measured, one of each of the four error kinds stops immediately:

| Error layer | Probe | Reported today |
| --- | --- | --- |
| Lexer | two unterminated strings + one `#if` missing a paren | 1 |
| Parser | `#if 1` (missing paren) + `local x 5` | 1 |
| Execution | `#if (B)` undefined + illegal macro parameter `\1` | 1 |
| Assembly | four bad mnemonics / undefined symbols | 1 |

NASM 3.02 reports 5 for the same corpus. The daily-efficiency loss is multiplicative: 10 typos means 10 compiles.

## 2. Decision

### D1 Continue within a layer, do not cascade across layers

Recovery happens only **inside one layer**: that layer reads everything it can, reports every error, then fails as a whole. Between layers it is still "an error upstream means no downstream run".

| Layer | Recovers | Does the next layer still run |
| --- | --- | --- |
| Lexer | Yes | No parse when there are errors |
| Parser | Yes | No execution when there are errors |
| Execution | Yes | No assembly when there are errors |
| Assembly | Yes (pass 1 only) | — |

Rationale: after a parser/execution failure the **structure** of the AST and IR is unreliable (missing statements, missing macro expansions, missing definitions), and running the next layer on it only produces false errors. Every error collected by "continue within a layer" is real.

This decision also closes the analysis draft's open question in §5.1-4 ("does a failed statement advance `sec.size` by its maximum possible length or by 0 bytes"): **across layers nothing cascades, so address drift never happens**. Assembly's internal advance semantics stay as-is — an instruction encodes into a temporary `SBuf`, failure means 0 bytes; `db 1,2,bad` keeps the two already-committed elements (the natural meaning of "bytes already determined").

### D2 Lexer recovery

| Error | Recovery action |
| --- | --- |
| Unknown character (`unexpected character`) | report, skip 1 character, keep scanning |
| Unterminated string | report, truncate at end of line, **emit the token**, continue |
| Unterminated block comment | report, truncate at EOF, end lexing |
| Invalid numeric literal | report, emit a token with value 0, continue |

Key constraint: **recovery must make progress**. Unknown characters and invalid literals both consume input; an unterminated string truncates to end of line (at least eating everything before the newline); a block comment goes straight to EOF.

### D3 Parser recovery: statement-level synchronization

`parse_stmt_list` calls a sync routine after `parse_stmt` fails, jumping to "the start of the next statement" and continuing:

```
sync_stmt: if the current token is ';' / '}' / EOF → return directly (leave it to the loop)
           else skip tokens one by one until ';' / '}' / EOF is met
           if diag_over_limit() → return failure
```

- **`}` is not consumed**: block pairing is still judged by the enclosing `parse_block`, and the sync routine only stops in front of it.
- **The failed statement is dropped whole** and does not enter the AST: this keeps the AST structure always consistent, and `lang_parse`'s return-value semantics are unchanged (any error returns false).
- **One failed statement reports exactly one error**. The sync process no longer produces secondary errors like "missing `;`" — that is NASM-style noise, not what we want.
- Errors before the failed statement are already reported by the inner layers (`parse_block` → `parse_stmt_list`); the outer sync does not report them again.

### D4 Execution recovery

In `exec_list`, when `exec_stmt` fails, skip that statement and continue to the next.

The feasibility precondition is that **the failure paths have already unwound state cleanly**: `call_macro`'s three failure returns (parameter collection, arity check, parameter binding) all `scope_free` + `pop_frame` before returning; `exec_block`'s nested failures return up the call stack layer by layer, and the macro frame is popped uniformly at the end of `call_macro`. So there is no "half-open macro frame" — subsequent statements evaluate on a consistent `mctx` / `loop_depth`.

When a `#repeat` / `#while` / `#for` body errors, the whole statement fails (remaining iterations are not run) and the outer list skips it.

### D5 Assembly recovery: collect the whole first pass, then terminate

`asm_pass` continues to the end of the list inside pass 1. There is a constraint that **must be done in pairs**:

> The relaxation round reruns pass 1 repeatedly. If it "continues" without terminating, the same batch of errors would be reported N times (N = number of relaxation rounds).

So the termination point goes **after the relaxation loop**: once pass 1 (the first relaxation round) has collected everything, if `diag_error_count()` increased, break out of the relaxation loop immediately, **but still run pass 2 once with this round's layout** to also collect "value / undefined symbol" errors; after pass 2, skip `asm_validate_decls`, global application, and writing, and fail directly.

Pass 2 must still run for information's sake: undefined symbols are the most frequent error, and they only surface during pass-2 evaluation. If everything terminated at the first pass-1 error, the user would have to fix all encoding errors before seeing "symbol undefined" — back to the "fix one, compile once" problem.

`asm_validate_decls` is not run for reliability's sake: it relies on the consistency of `global`/`extern` declarations with the symbol table, but pass-1-failed statements did not enter the symbol table, so validation would report false errors. Likewise, a failed statement does not advance `sec.size` (instructions go through a temporary `SBuf`, failure means 0 bytes), and pass 2 uses `failed_stmt[]` to skip the statements pass 1 already reported, avoiding printing the same error twice.

The listing (`--list`) still renders: successful statements' addresses and bytes are trustworthy, and failed statements' records stay at their initial value (`sec = -1`, no section name or address rendered). **`LstRec.sec`'s initial value must be -1, not 0** — 0 is a legal section number, and taking a section name by 0 when pass 1 has not even built the first section would dereference an empty section table.

Alongside, `asm_validate_decls`'s two loops are changed to accumulate errors rather than return on the first — it runs on the zero-error path, so accumulating changes no existing behavior, but lets "declaration vs definition conflict" report fully in one go.

### D6 `--max-errors`

`Diag` gains `max_errors` and `over_limit`: once the error count reaches the limit, **it still counts but no longer prints**, and appends

```
<input>: error: too many errors (limit 20), stopping
```

Each recovery loop stops when it sees `diag_over_limit()`.

| Location | Meaning |
| --- | --- |
| `TatumOptions.max_errors` | `0` = built-in default; `-1` = unlimited; `N > 0` = the limit |
| Command line | `--max-errors <n>`; `--max-errors 0` maps to `-1` (unlimited) |
| Built-in default | `TATUM_DEFAULT_MAX_ERRORS` = **20** |

Rationale for the default limit: recovery turns "one error per file" into "possibly thousands", and no limit would drown the useful information. 20 is the usual order of magnitude for GCC/Clang-class tools; pass `--max-errors 0` explicitly to see everything.

The limit is only wired into the **lang front end** (`bind_diag` checks `TatumOptions.frontend`). The `%` front end scans and reports line by line, and its line loop does not consult `diag_over_limit()`; a limit there would only "stop printing but keep processing", contradicting the `stopping` wording. Wiring it in needs changes to the `pp_*` line loop, see §5's review triggers.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Cascade across layers (keep executing and assembling even when parsing errors) | After the failed statement is dropped, the AST is missing content, and downstream layers report "not found because it's missing" false errors; the signal-to-noise ratio worsens |
| Advance `sec.size` by the "maximum possible length" of the failed statement | Needs an upper bound per instruction (15 bytes max), addresses disagree with the final output; and after D1 this is simply unnecessary |
| Assembly-layer recovery only (biggest win, smallest change) | One illegal character in the lexer trashes the whole file, the most glaring single point; four layers are a dozen lines each, doing them together is what makes it coherent |
| Append a "this statement ignored" note for failed statements during recovery | Noise: the error line already states the location, an extra note only adds output |
| `setjmp`/`longjmp` for error recovery | Clashes with the existing "return bool and unwind up the stack" style, and bypasses the deterministic cleanup of `scope_free`/`pop_frame` |

## 4. Consequences

- **Diagnostic output change is the point of this decision**, so the "zero output change" acceptance becomes:
  - Bytes, listing, `--emit-asm`, and `--dump-tokens` rendering are **unchanged** for valid input;
  - Only input with **two or more errors** changes from 1 to multiple. Existing failure cases (`tests/golden/fail_cases/`) are all single-error, and `PASS_REGULAR_EXPRESSION` still matches the first, no change needed.
- **Three consequences for concrete harnesses** (added in 0.2):
  - `--dump-tokens`: on a lexing error it no longer "stops at the first site", and the dump shows tokens at and after the error site (`tests/golden/expected/lang_dump_tokens_err.dump` was updated to the new behavior). Valid input's dump is unchanged.
  - `tests/lexer_diff/diff_lexer_dfa.py`: the δ interpreter simulates a pure DFA that stops at the first error, with no recovery layer. Error witnesses now compare only the token prefix "before the error site" + the first diagnostic; the diagnostic-extraction regex also gains `re.MULTILINE` — otherwise `.*$` would jump to the last error.
  - Listing (`--list`): failed statements' records stop at `sec = -1`, no section name or address rendered.
- New optional parameter `EXPECT_ERRORS` (`run_fail.cmake`) asserts by count, paired with four lang front-end multi-error cases (one each of lexer / parser / execution / assembly) and two `--max-errors` cases (`2` and `0`).
- Exit-code semantics are unchanged: any error is non-zero, and the output file is not written (the `outfile` temp-file mechanism is unchanged).
- The risk is concentrated in D5: if the termination point is wrong (e.g. placed inside the relaxation loop), errors are reported N times or swallowed. The criterion is "a file with 3 errors yields exactly 3", pinned by an integration case.

## 5. Review triggers

- If **IDE/LSP integration** is ever done, a "partially successful" AST/IR is needed (for completion and navigation), at which point D1's "no cascade across layers" must be re-evaluated and possibly an "error-tagged AST" introduced;
- If a `--keep-going`-style "write output despite errors" option is introduced, D5's termination point and address-advance semantics must be redesigned;
- If the `%` front end also needs `--max-errors`, `Diag`'s limit semantics must also cover the `pp_*` line loop (which currently has no limit).
