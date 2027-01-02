---
card_id: TC-538
title: "Extend tatum-link -g/--emit-symtab to PE images with -l DLL imports (L2)"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_inv: [INV-01, INV-07]
related_adr: [ADR-0315]
related_bugs: []
whitelist:
  - src/link/link_main.c
  - tests/link/debug_passthrough_e2e.py
  - tests/test-cases.cmake
  - docs/test-cases.md
  - docs/adr/0315-pe-dyn-emit-symtab.md
  - docs/adr/README.md
  - docs/design-linker.md
  - docs/operations.md
  - docs/high-level-design.md
  - docs/technology-selection.md
  - docs/zh-Hans/design-linker.md
  - docs/zh-Hans/operations.md
  - docs/zh-Hans/high-level-design.md
  - docs/zh-Hans/technology-selection.md
  - tracking/task-cards/TC-538-pe-dyn-emit-symtab.md
  - tracking/task-cards/INDEX.md
  - .ai/STATUS.md
---

# TC-538 — Extend `tatum-link -g/--emit-symtab` to PE Images with `-l` DLL Imports (L2)

> **Status**: `Confirmed` — `ADR-0315` approved (`Accepted`) by owner on 2027-01-02.

## Goal

Allow `tatum-link -g` / `--emit-symtab` when linking PE32/PE32+ images with `-l` (e.g.
`-l kernel32`), unblocking `matum`'s Windows `-g` forwarding path while keeping dynamic ELF,
OMF, `--target=kex`, `-T`/`--script`, and `--oformat=binary` gated with `LK009`.

## Design Proposal (`AGENTS.md` §2.1)

1. **Files & changes** (one sentence per file):
   - `src/link/link_main.c`: widen the `-g` + `-l` check at lines 860–864 to allow `FMT_COFF`
     alongside `FMT_MACHO`, and narrow the `LK009` message to `"--emit-symtab is only valid
     for static ELF output"`.
   - `tests/link/debug_passthrough_e2e.py`: update the dynamic ELF negative assertion string
     (`"only valid for static ELF output"`) and add a PE `-g` + `-l kernel32` test verifying
     `.idata` + `.debug$S` presence (and execution on Windows host).
   - `tests/test-cases.cmake` + `docs/test-cases.md`: update `debug_passthrough_e2e` `PURPOSE`
     and regenerate `docs/test-cases.md`.
   - `docs/adr/0315-pe-dyn-emit-symtab.md` + `docs/adr/README.md`: accept and register
     `ADR-0315`.
   - `docs/design-linker.md`, `docs/operations.md`, `docs/high-level-design.md`,
     `docs/technology-selection.md` (+ `docs/zh-Hans/` mirrors): document the widened PE `-g`
     + `-l` support and updated `LK009` message.
2. **Approach**:
   - Reuse the existing PE CodeView passthrough (`link_coff.c` `coff_kept_debug()` /
     `link_cv_chunk_add()`), `link_codeview.c` merge pass, `link_import.c` `.idata` builder,
     and `link_pe.c` `build_order()` (which already orders `.idata` before `.debug$S` and
     `.debug$T`). No new data structures or linker passes.
3. **Compatibility & impact**:
   - Widens the CLI contract for PE `-g` + `-l` only (`LK009` message changes on the ELF
     dynamic rejection path); no changes to default (non-`-g`) bytes or existing static `-g`
     bytes.
   - Only `tests/link/debug_passthrough_e2e.py` asserts the old `"only valid for static ELF
     or PE output"` message.
4. **Rejected alternatives & rationale**:
   - Keep `ADR-0307` D1 status quo (rejected: blocks `matum` Windows `-g` forwarding with no
     structural blocker in `link_coff.c` / `link_pe.c`).
   - Widen simultaneously to dynamic ELF `-g` (rejected: distinct `.dynsym`/`.symtab` model
     requiring its own ADR and host verification).
   - Special-case `-l kernel32` (rejected: fragile; `.idata` handling is generic across DLLs).
   - Synthesize COFF symbol tables or `IMAGE_DIRECTORY_ENTRY_DEBUG` (rejected: out of scope;
     belongs to a separate ADR if ever needed by a consumer).
5. **Verification**:
   - Red phase first: run `debug_passthrough_e2e` with the new PE `-g` + `-l kernel32` case
     expecting failure on `LK009`.
   - Green phase: rebuild Debug + Release, run `debug_passthrough_e2e` (structural check on
     `.idata` + `.debug$S` CodeView signature `4`, plus Windows runtime check if on Windows),
     verify `tatum-link` exits `0` and `tatum --disasm --disasm-symbols` emits labels.
   - Gates: `python tools/format.py src/link/link_main.c`, `python tools/gen_test_docs.py
     --check`, `python tools/verify.py` (with `TEMP`/`TMP` pointed inside workspace `temp/`
     on this Windows host).

## Definition of Done

- [x] `ADR-0315` approved (`Accepted`) and registered in `docs/adr/README.md`.
- [x] `TC-538` confirmed (`Confirmed`).
- [x] Failing test added and observed red before editing `src/link/link_main.c`.
- [x] `src/link/link_main.c` updated; `debug_passthrough_e2e` passes (Debug & Release, including Windows execution exit 42).
- [x] `docs/test-cases.md` regenerated and `--check` clean; controlled docs updated.
- [x] Debug & Release builds and `format.py` clean.
- [x] Follow-up receipt sent to `matum/.ai/inbox/`.

## Deviations

(None yet — draft.)
