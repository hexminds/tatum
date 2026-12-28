---
task_id: TC-447
title: "ADR-0270 Slice C: COFF COMDAT selection rules"
status: Done
owner: funnyddq
change_level: L2
adr: ADR-0270
created: 2026-12-27
completed: 2026-12-27
---

# TC-447 — ADR-0270 Slice C: COFF COMDAT selection rules

## Goal & Traceability
- **ADR**: `ADR-0270` (Accepted, 2026-12-27) — Slice C
- **Scope**: Track seen COFF COMDAT leaders in `LinkImage` and enforce `IMAGE_COMDAT_SELECT_*` rules (`NODUPLICATES`, `ANY`, `SAME_SIZE`, `EXACT_MATCH`, `ASSOCIATIVE`, `LARGEST`) inside `src/link/link_coff.c`.

## Design Plan
1. **Files & changes**:
   - `src/link/link_internal.h`: add `LinkComdat` struct (`name`, `sel`, `size`, `data`) and `comdats`/`n_comdats`/`cap_comdats` to `LinkImage`.
   - `src/link/link_image.c`: free `img->comdats` in `link_image_free()`.
   - `src/link/link_coff.c`: parse `aux[12..13]` (`assoc` 1-based section) and `aux[14]` (`Selection`); check `SAME_SIZE(3)` and `EXACT_MATCH(4)` against stored `LinkComdat` (emitting `LK004` on mismatch); handle `LARGEST(6)` by keeping the larger definition and redirecting the leader symbol; propagate drops for `ASSOCIATIVE(5)` in a fixed-point loop.
   - `tests/unit/test_link_coff.c`: add unit tests covering `ANY`, `SAME_SIZE` (match & mismatch `LK004`), `EXACT_MATCH` (match & mismatch `LK004`), `LARGEST`, `ASSOCIATIVE`, and `NODUPLICATES` (`LK004`).
2. **Approach**: Small linear `LinkComdat` table owned by `LinkImage` (freed on `link_image_free`). Single-pass safe: for `LARGEST` when a newer member is strictly larger, keep the new section bytes and update the leader symbol's `(sec, off)` in place instead of rewriting earlier merged offsets.
3. **Compatibility & impact**: Existing `ANY` and `NODUPLICATES` behavior is preserved; `SAME_SIZE`, `EXACT_MATCH`, `ASSOCIATIVE`, and `LARGEST` now enforce COFF spec rules instead of silently dropping.
4. **Rejected alternative**: Buffering all COFF object files in memory until the end of link to do a two-pass COMDAT resolution — rejected as a much larger refactor outside Slice C's scope.
5. **Verification**: `test_link_coff` (all 6 selection modes, positive and negative), full Debug/Release `ctest`.

## Deviations
None.
