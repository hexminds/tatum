---
card_id: TC-436
title: Replace linear string/mnemonic alias scans with ASCII binary search
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: []
related_task: []
---

# TC-436 Vocabulary Binary Lookup for String and Rename Alias Tables

## Objective
Replace the per-instruction linear `strcasecmp` scans in `string_lookup` (20 entries, called before `insn_db_lookup` on every mnemonic) and `rename_alias_lookup` (75 entries, called on non-string non-ccmp mnemonics) with binary search over ASCII case-insensitively sorted tables.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `src/lang_vocab.c`: sort `STR_INSNS` (20 unique keys) and `RENAME_ALIASES` (75 unique keys, verified via script before edit) by ASCII case-insensitive key; add a shared ASCII-only case-insensitive comparator `ascii_strcasecmp` (no locale dependence, reusing the folding pattern of `reg_name_cmp`); binary-search `STR_INSNS` and `RENAME_ALIASES`; guard `mn == NULL` in `string_lookup` as `rename_alias_lookup` already does.
   - `tests/unit/test_theme.c`: add `vocab_binary_lookup()` test covering all 20 string instruction mnemonics (lower + mixed case, expected opcode/size flags), a cross-section sample of rename aliases from start/middle/end of the sorted table plus mixed-case forms and exact `base`/`vec_w` fields, miss cases (`""`, `NULL`, near-miss names like `"movsbx"`, `"vfmadd321psx"`), and repeated consecutive lookups.
   - `docs/high-level-design.md`: in `lang_vocab` bullet note binary lookup for string and rename alias tables (single shared version bump relative to HEAD).
2. **Approach**: keep tables as plain `static const` C arrays (zero runtime init, zero malloc, thread-safe const reads, INV-05 compliant); only sort declaration order in source since all keys are unique (no first-match semantics applies to unique lookup keys; INV-04 `INSN_FORMS` order untouched).
3. **Compatibility and impact**: returned pointers reference the same `static const` elements (`STR_INSNS[i]` / `RENAME_ALIASES[i]`), so callers comparing `->base`/`->mn` strings or fields see identical values. Only pointer identity relative to *table index* changes (callers use fields, not index offsets — verified by grepping callers: `string_lookup` callers read fields only, `rename_alias_lookup` callers read fields only). Emitted bytes unchanged (`INV-08`).
4. **Rejected alternatives**: (a) sorted pointer-index arrays like `REG_NAME_ORDER` — rejected because 75 extra indices add maintenance surface when keys are unique and can simply be sorted in place; (b) runtime lazy `qsort` on first call — rejected because lazy mutable static flags are not thread-safe without `call_once`.
5. **Verification method**: Python sort-order assertion on `STR_INSNS` and `RENAME_ALIASES` after edit (must be strictly increasing by ASCII-folded key); unit `test_theme` `vocab_binary_lookup`; full Debug & Release CTest including the 15,205-check assembler suites and NASM byte-diff matrices proving byte-identical encoding.

## Allowed Files (Whitelist)
- `src/lang_vocab.c`
- `tests/unit/test_theme.c`
- `docs/high-level-design.md`

## Test Plan
- Unit `test_theme` exercises lookup correctness across boundaries and mixed case; Python static check proves strict ASCII order of both arrays.
- Matrix row: local internal refactor -> module test + full Debug/Release ctest (`test_theme` 166 -> 180+ checks).

## Acceptance
- [x] Python sortedness check on `STR_INSNS` (20 keys) and `RENAME_ALIASES` (75 keys) passes
- [x] `test_theme` check count increases (166 → 290 checks) and passes in Debug and Release
- [x] Full Debug & Release CTest pass (329/329 each) with no byte diffs; `python tools/format.py --check` clean

## Actual Changes / Deviations
- Sorted `STR_INSNS` and `RENAME_ALIASES` in strict ASCII lowercase order in `src/lang_vocab.c`, unified `ascii_strcasecmp`, and switched `string_lookup` and `rename_alias_lookup` to binary search.
- Added `vocab_binary_lookup()` in `tests/unit/test_theme.c` (166 → 290 checks) and noted binary lookup in `docs/high-level-design.md`.
- No deviations.
