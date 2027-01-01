---
card_id: TC-441
title: Add tools/check_arch_docs.py architecture-doc drift gate
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: []
related_task: []
---

# TC-441 Architecture-Doc Drift Gate (`tools/check_arch_docs.py`)

## Objective
Add a lightweight Python 3 stdlib gate `tools/check_arch_docs.py` that mechanically verifies `src/**/*.c`, `src/CMakeLists.txt`, and `docs/high-level-design.md` stay aligned, closing the remaining 5 undocumented `.c` files (`codeview.c`, `disasm_cmd.c`, `dwarf.c`, `lang_wide_float.c`, `preproc_masm.c`).

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `tools/check_arch_docs.py` (new, stdlib): verifies all `src/**/*.c` appear in `src/CMakeLists.txt` and `docs/high-level-design.md`, all executables in `src/CMakeLists.txt` appear in HLD and use flat `${CMAKE_BINARY_DIR}/bin`, and no stale `build/bin/<Config>/` string exists.
   - `docs/high-level-design.md`: document the 5 missing files (`codeview.c`, `disasm_cmd.c`, `dwarf.c`, `lang_wide_float.c`, `preproc_masm.c`).
2. **Approach**: pure static text/filesystem check (zero C build or third-party deps, INV-05).
3. **Compatibility and impact**: zero C source, emitted byte, or CLI contract changes (`INV-07`, `INV-08`).
4. **Rejected alternatives**: (a) parsing CMake via a full AST library — rejected to keep zero external dependencies (INV-05); (b) relying on manual review of HLD — rejected because 5 files drifted even right after Wave 1 manual cleanup.
5. **Verification method**: `python tools/check_arch_docs.py` exits 0 (`105 C files`, `5 executables verified`) and `python tools/verify.py --docs-only` passes.

## Allowed Files (Whitelist)
- `tools/check_arch_docs.py`
- `docs/high-level-design.md`

## Acceptance
- [x] `python tools/check_arch_docs.py` passes (105 C files, 5 executables)
- [x] `python tools/verify.py --docs-only` passes

## Actual Changes / Deviations
- Added `tools/check_arch_docs.py` and documented `codeview.c`, `disasm_cmd.c`, `dwarf.c`, `lang_wide_float.c`, and `preproc_masm.c` in `docs/high-level-design.md`.
- No deviations.
