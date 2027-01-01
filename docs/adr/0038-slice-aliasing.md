---
title: "Token arrays become slice aliases (AST aliases the lexer vector, IR aliases the AST)"
adr_id: ADR-0038
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# ADR-0038 Token arrays become slice aliases

- **Status**: Accepted (the user picked "P14 front-end memory floor" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: token-array ownership in `lang_ast`, `lang_parser`, `lang_ir`, `lang_exec`, `lang_run`; the contract doc [`design-text-pool.md`](../design-text-pool.md) (merged into the §2 ownership table)

## 1. Background and problem

After ADR-0037 collapsed the **text** into one copy, 200,000 lines still peaks at 131 MB. Staged sampling (Release, `-f bin`, working set / peak):

| Stage | Working set | Peak | Delta note |
| --- | --- | --- | --- |
| Source read | 9 MB | 9 MB | source text 3.3 MB |
| After lexing | 40 MB | 61 MB | 1.15M `LangTok` × 24 B = 27.6 MB live, `realloc` doubling pushes capacity to 2.09 M slots |
| Source text freed | 37 MB | 61 MB | |
| **After parsing** | **102 MB** | **102 MB** | +65 MB: the AST copies each statement's tokens **again** (27.6 MB) + one array per statement (≈22 MB) + statement nodes (≈21 MB) |
| Lexer vector freed | 75 MB | 102 MB | |
| **After execution** | **123 MB** | **123 MB** | +48 MB: the IR copies them again (same "copy + per-statement array") |
| After assembly | 129 MB | 130 MB | symbol table and section bytes add only 6 MB |

Conclusion: **about 100 MB of the 131 MB is the same tokens stored three times** (lexer vector, AST's `raw.v`, IR's `raw.v`), each also carrying a "one `malloc` per statement" array header. Text is already shared; the remaining waste is all in **the token structure itself**.

## 2. Decision

### D1 AST's plain statements alias the lexer vector

The `LANG_STMT_RAW` statements produced by `lang_parse` hold a **contiguous slice** of the lexer vector (statement-boundary tokens are already consumed; label chains sit before the slice). So instead of copying per statement, record `(start index, length)`; ownership of the lexer vector itself transfers to `LangModule`.

- Saves the 27.6 MB copy + ≈22 MB of per-statement arrays;
- Cost: the lexer vector must live until module destruction (the §2.3 lifetime diagram in `design-text-pool.md` is adjusted accordingly: pool and lexer vector share a lifetime).

### D2 The lexer vector does **not** get exact-capacity shrink (measured and rejected)

The original plan was to `realloc` the vector to its exact length at the end of lexing (1.15M tokens would occupy 2.09 M slots, ~22 MB idle). Measured **zero benefit**: the working set only counts pages **actually touched**, and the idle capacity is never written and does not enter WSS (it shows only in commit). Shrinking would instead introduce the observable difference "capacity is no longer monotonic", so it is not done — this note exists so the next session does not re-propose it.

### D3 IR aliases the AST slice

`exec_raw` rewrites tokens via `subst_tokens` (`#const` substitution, macro-parameter substitution). For the vast majority of statements **not a single identifier is replaced**, and the result is token-for-token identical to the input — so just reuse the AST slice without copying.

The test stays "content equivalence" rather than "scan for identifiers": `subst_tokens` already looks at every token, so just set `changed` when a replacement actually happens. When `changed == false`, free the temporary buffer and return the AST slice.

### D4 An `owned` flag expresses "who owns the array"

Aliasing versus owning must be distinguishable at run time, otherwise double free. Each struct gets a boolean `owned`:

| Struct | Field | When true |
| --- | --- | --- |
| `LangStmt.u.raw` | `owned` | Only nodes produced by `lang_parse_stmt_tokens` (macro statement arguments), because their slice points at **the caller's temporary buffer** and must be copied into its own |
| `LangIrStmt` | `owned` | Only statements whose tokens the IR actually rewrote (`changed == true`) |

Module-level RAW statements (D1) and non-rewritten IR statements (D3) are false — their arrays belong to `LangModule.toks`.

### D5 Free order becomes a hard constraint

`LangModule.toks` must be freed after AST and IR. The existing `lang_run_stream` order (IR → module → pool) already satisfies this; `LangIrStmt.owned == false` statements must **not** `free` the array in `lang_ir_free`. This is written into the §2.4 checklist of the contract doc.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Arena the per-statement token arrays (no aliasing) | Saves only the `malloc` header (16 B × 2 per statement ≈ 6 MB); the copies and idle capacity remain; less than a tenth of D1's gain |
| Point the AST directly at the source buffer (slice + length) | Lexing must rescan by length, and the `\0`-terminated assumption is spread across the parser and encoder; ADR-0037 §3 already rejected a same-kind option |
| Convert tokens to IR during parsing (drop one layer) | Macro expansion needs a full AST (a `#macro` body is saved at its definition and can be called repeatedly), so two layers are a semantic requirement |
| Squeeze WSS via `malloc_trim`/arena reclaimers | Does not fix the root cause "the same data stored three times" |

## 4. Consequences

- **Zero output change**: slices and copies have identical token content, order, and `line`/`col`; not a single golden or existing assertion changes.
- Memory (measured, 200,000-line Release): parse 102 → **60 MB**, execute 123 → **67 MB**, peak 130 → **74.3 MB** (`--emit-asm` 128 → 71.0 MB). The staged curve is in the TC-039 entry of [`development-log.md`](../../tracking/development-log.md).
- Code: `parse_raw` changes from "copy per token" to "record two indexes"; `exec_raw` gains a `changed` fast path; the free paths gain two `owned` checks.
- The risk is concentrated in **lifetime**: an alias pointer that outlives `LangModule` is dangling. D5 is a hard constraint; unit tests and `lang_run_stream`'s free order are the only line of defense.
- Speed: parsing and execution each drop one per-token copy + one `malloc` per statement, expected to improve in the same direction.

## 5. Review triggers

- If **incremental parsing** is ever supported (re-parsing only changed statements), the granularity of `LangModule.toks` must be redefined;
- If the IR needs "cross-statement reordering" (e.g. future instruction scheduling or peephole optimization), aliasing breaks — at that point the IR needs an explicit "copy and own" path;
- If the front end is split into library calls and callers may keep a `LangModule`, D5's free order must be written into the public contract.
