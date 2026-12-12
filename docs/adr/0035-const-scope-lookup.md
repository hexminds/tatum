---
title: `#const` scope lookup at scale (linear for small scopes, hashing for large ones)
adr_id: ADR-0035
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0035 `#const` scope lookup at scale

- **Status**: Accepted (the user picked "`#const` scope lookup" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: the `Scope` struct and the four `scope_*` functions in `src/lang_exec.c`

## 1. Background and problem

`Scope` is "a parent pointer plus a dynamic array of Bindings":

```c
struct Scope { Scope *parent; Binding *v; size_t n, cap; };
```

`scope_lookup` / `scope_find` walk the parent chain, and every level does a **linear scan of all bindings** (`strcmp` one by one). Macro invocation and expression evaluation both hit it, and the global scope is exactly the case where "all `#const`s and global `%define`s pile into one Scope" — with many constants, every reference scans the whole table.

Measured (Release, `#const C_i = i` × N followed by `dw C_i` × N, the worst case for a linear scan):

| N (constants) | Time | Growth |
| --- | --- | --- |
| 1,000 | 0.019s | — |
| 4,000 | 0.058s | 3.1× (size ×4) |
| 8,000 | 0.174s | 3.0× (×2) |
| 16,000 | 0.713s | 4.1× (×2) |

80 million `strcmp` calls is the order of magnitude here. Double the size, nearly 4× the time — quadratic.

## 2. Decision

### D1 Large scopes get an open-addressing index, small scopes stay linear

`Scope` gains `ScopeSlot *tab` + `nbuckets` (a power of two). The table is **not built unconditionally**:

- `n <= 16` (`SCOPE_MAX_LINEAR`): keep the linear scan. For a scope with three levels and five entries, one hash plus a modulo is no cheaper than a few `strcmp`, and costs an extra `malloc`.
- From the 17th binding the table is built (32 slots), after which everything goes through hashing; it doubles at load factor 0.7.

The key fact: **99% of scopes are macro/expression call frames** (parameters plus local `#const`s, usually 1–5 entries). Giving every frame a table is a pure loss — a `#macro` invoked in a loop would `calloc` + `free` on every call. The global scope is the only one that gets large, and it allocates once.

### D2 Table entries hold "name pointer plus binding index", copying no names

```c
typedef struct { const char *name; uint32_t slot; uint64_t hash; } ScopeSlot;
```

- `name` points at `Binding.name` (the string is owned by the Binding), so the table does not allocate it again;
- `slot` is an index into `v[]`, not a pointer — `v` moves under xrealloc, indexes do not;
- hashing is FNV-1a, the same as the symbol table (`lang_symbol.c`) and cross-references (ADR-0034).

Within a scope **redefinition is not allowed** (`scope_define` rejects duplicates), so once an index entry is written it never needs invalidation or deletion; growth is append-only.

### D3 Lookup still walks the parent chain; each level owns its index

`scope_lookup`'s semantics (nearest binding shadows) are unchanged: it still searches from the current scope up the parent chain, only "how to search" within a level changed. No "flatten the whole parent chain into one table" — that would break `#local`'s fresh names and the macro frames' shadowing semantics, and the payoff only appears with deep nesting.

### D4 Not in this batch

| Item | Why not this batch |
| --- | --- |
| Flattening the parent chain (one lookup per level → one lookup in one table) | Shadowing semantics would need re-deriving, intertwined with `#local` fresh names and recursive macro frames; the payoff only shows with deep nesting (>3 levels) |
| Hashing the macro-name lookups in `MacroDefNode`/`ExprDefNode` | There are usually a few dozen macro definitions, so a linear scan is negligible; only huge macro libraries would need it, and that waits for measurements |
| `decl_find` (`global`/`extern` declaration deduplication in `lang_asm.c`) | Few declarations, and the `global` application in ADR-0033 already moved to sort + binary search |

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Build a table for every Scope unconditionally | Macro frames are 1–5-entry scopes and a `#macro` in a loop is called thousands of times → thousands of `calloc`/`free`, paying back every `strcmp` saved |
| A dedicated hash table just for the global scope | Adds a special path parallel to `Scope`, and `#local`/block scopes would each need their own; D1's hybrid solves it inside one data structure |
| Replace the Binding array with a hash table (dropping the array) | The array order is relied on by `scope_free` and debug output; and small scopes still want a linear scan, where the array is cheaper |

## 4. Consequences

- **Zero output change**: scope resolution results are word-for-word the same (unique per level, nearest shadows), so goldens and unit-test expectations do not change.
- Complexity: per-level lookup drops from O(n) to O(1) amortized in large scopes; small scopes stay O(n) with n ≤ 16.
- Memory: large scopes gain one table (from `32 × 24B`, doubling with the binding count); small scopes gain nothing.
- Side benefit: `subst_tokens` (every token in a macro body looks up a binding) and `binding_as_value`'s lazy resolution go through the same entry point, so they speed up together.

## 5. Review triggers

- If a style appears where "macro frames routinely hold more than 16 bindings" (e.g. a large table defined inside a `#macro`), the threshold needs re-measuring;
- if parent-chain flattening is introduced, D1's threshold and table layout both need re-estimating;
- if `#const` ever allows redefinition (it does not today), the index needs an invalidation mechanism.

## 6. References

- The analysis note's conclusion has been promoted: `docs/comparison/nasm-gap-analysis-2026-11.md` §4.2.
- The measurement script was one-off (`temp/bench_const.py`, not committed; like `tools/bench_assemble.py` it is not in CTest).
- Measurements in the TC-036 entry of `docs/development-log.md`.
