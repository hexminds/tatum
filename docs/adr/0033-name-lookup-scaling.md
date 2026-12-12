---
title: "Name lookup at scale (symbol-table growth, sorted binary search for global and relocations)"
adr_id: ADR-0033
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0033 Name lookup at scale

- **Status**: Accepted (the user picked "third tier: architecture and performance" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `src/lang_symbol.h`/`src/lang_symbol.c` (dynamic bucket count), `src/lang_asm.c` (global application and relocation symbol indexes)

## 1. Background and problem

§4.2 of the analysis note measured four paths that go superlinear with size. This document handles two of them, both purely "look something up by name", plus the symbol table's own fixed bucket count:

| Path | Code | Measured |
| --- | --- | --- |
| Symbol table fixed at 1024 buckets, never grows | `lang_symbol.c` | 20,000 labels 0.089s → 160,000 labels **1.22s** (5.4× between rounds) |
| `global` application: linear scan of the symbol order per declaration | `lang_asm.c` `lang_asm_assemble` | 16k symbols + 16k globals **1.22s** (0.39s without globals) |
| Relocation symbol index: linear scan of the whole symbol table per relocation | `lang_asm.c` `asm_reloc_sym_index` | 8k → 16k symbols, 0.12s → 0.39s (2× the size, ≈ 3.2× the time) |

All three are "scan the whole table per item", which is quadratic as soon as the input grows. The fix needs no new abstraction: grow the bucket count exponentially, and sort once then binary search in the other two places — the latter being the same trick this repo already uses for "sort at generation time, then binary search" (`reg_lookup`, ADR-0029).

## 2. Decision

### D1 Symbol-table buckets grow dynamically

`LangSymtab` goes from `LangSymNode *buckets[1024]` to `LangSymNode **buckets; size_t nbuckets;`, starting at 1024; after a `define`, if `n > nbuckets` (load factor 1) the table doubles and rehashes.

- "Load factor 1 plus doubling" rather than a fixed 4096: buckets are separately `malloc`ed nodes, so doubling only re-links the chains and copies no names; an empty table is still 1024 (99% of inputs never need more).
- `lang_symtab_init` failure path: a failed `calloc` calls `diag_oom()`, like the node allocation already in this file.
- The public interface is unchanged (`init`/`free`/`define`/`find`); only struct fields moved, so callers need no edits.

### D2 `global` application becomes "sort, then binary search"

It used to scan `sym_order` linearly for every `global_decls[i]` (O(G·S)). Now the indexes in `sym_order` are sorted by name once (O(S log S)), and each declaration is a binary search (O(G log S)).

The sort happens on a **temporary index array** only; the order of `sym_order` itself is untouched — it decides the order symbols appear in the object file (ADR-0028) and must be preserved.

### D3 Relocation symbol indexes become "sort, then binary search"

`asm_reloc_sym_index` used to scan `obj->syms` linearly per relocation. Now, before the relocation loop in `asm_finalize_obj`, a sorted "name → index" table is built (skipping `section_sym`, the same meaning as the old `continue`), and the loop binary-searches it.

The `section_sym` skip must stay: a section name can collide with a user symbol, section symbols are only referenced through `sec_idx`, and name resolution must hit the user/extern symbol.

### D4 Not in this batch; separate cards

| Item | Why not this batch |
| --- | --- |
| `--list` xref deduplication (`asm_note_ref`) | Needs a `(name, line)` hash set whose key is a pair, and only applies with `-l`, so the payoff is narrower than the three above. The analysis note measured 800,000 lines at 13.6s — worth doing, but it needs its own measurement (and the `--list` goldens have to be checked with it) |
| Merge the relax round with the first pass | Would promote the `Asm` built by the relax round to the final layout: listing records, `asm_validate_decls`, global application and pass 2's size reset all need their semantics re-confirmed. Highest payoff (−21% on branch-free files), highest risk; a card of its own |
| Linear `#const` scope lookup | Lives in `lang_exec.c` (the `%` frontend), a different symbol table from the assembler's |
| Token interning + arena | Touches both the lexer and the IR, needing a full regression; T5 in the analysis note |

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Switch all three to hash tables | Inconsistent with this repo's existing style (`reg_lookup` and `string_lookup` are both sort + binary search); sort + binary search needs no bucket or load-factor management, is less code, and its `strcmp` count is more predictable |
| Give symtab 65536 buckets up front | An empty table would be 512KB, while 99% of inputs have a few dozen symbols; dynamic growth only costs anything on very large files |
| Grow symtab only, leave the other two | The 1.22s on the `global` path has nothing to do with bucket count (it is an O(G·S) nested scan), so it stays |

## 4. Consequences

- **Zero output change**: bytes, symbol order and relocation contents are all identical; not one golden or unit-test expectation needs editing (the only test additions here are a **performance guard** for very large inputs and a correctness test for lookups after symtab growth).
- Time complexity: `global` application O(G·S) → O((S+G) log S); relocation indexes O(R·S) → O((S+R) log S); symbol definition and lookup stay O(1) amortized at load factor 1.
- Memory: symtab gains one pointer array (from `1024 × 8B`), doubling on demand for large files; the temporary sorted tables in the other two places are freed when the function returns.
- As a side effect, `LangSymtab` goes from "a value type containing a big array" to "containing a pointer", so anywhere that `memcpy`/`memset`s the struct must switch to `init`/`free` — this repo has exactly one such place, `asm_init`/`asm_dispose`, adjusted along with it.

## 5. Review triggers

- When inputs routinely exceed a million symbols, `qsort`'s constant on the binary-search tables becomes the bottleneck (then reconsider hashing);
- if parallel assembly is introduced, `LangSymtab`'s mutable bucket array needs a concurrency model;
- if `--list` xrefs move to a hash, D2/D3's sorted tables could share the same small structure.

## 6. References

- Analysis note `temp/analysis/2026-11-19-nasm-gap-analysis.md` §4.2 (a temporary report).
- Baseline script: `tools/bench_assemble.py` (not in CTest; timing verdicts are checked by hand).
- Measurements in the TC-034 entry of `docs/development-log.md`.
