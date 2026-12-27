---
card_id: TC-442
title: Decouple tatum_preproc from tatum_asm by extracting top-level pipeline orchestration
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: []
related_task: []
---

# TC-442 Decouple `tatum_preproc` from `tatum_asm`

## Objective
Remove the reverse build dependency `tatum_preproc → tatum_asm` by extracting the two-stage pipeline orchestration (`run_pipeline`, `dispatch_run`, `tatum_run_file`, `tatum_run_stream`) out of `src/preproc.c` into a dedicated `src/pipeline.c` (linked by `tatum` and library callers), leaving `tatum_preproc` depending only on `tatum_util`.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `src/preproc.h` / `src/preproc_internal.h` / `src/preproc.c`: export internal `preproc_run_stream_into(...)` taking an optional `incbin_resolver` callback (so `preproc.c` no longer `#include "lang_run.h"` or calls `lang_incbin_resolve` directly); move `run_pipeline`, `bind_diag`, `finish_diag`, `dispatch_run`, `tatum_run_file`, `tatum_run_stream` into `src/pipeline.c`.
   - `src/pipeline.c` (new): orchestrates `tatum_preproc` + `tatum_asm` and provides the public `tatum_run_file` / `tatum_run_stream` entry points.
   - `src/CMakeLists.txt`: `tatum_preproc` links `tatum_util` only (no longer `tatum_asm`); add `tatum_pipeline` (or add `pipeline.c` to a thin top-level library `tatum_lib` linking `tatum_preproc` + `tatum_asm`) linked by `tatum` and relevant unit tests.
   - `docs/high-level-design.md`: update the layered dependency diagram and `build layers` / `preproc` / `pipeline` descriptions.
2. **Approach**: pure link-graph and file-boundary refactor; `tatum-dbg` stays linked to `tatum_asm` only, and future tools can link `tatum_preproc` without pulling in the entire assembler/encoder/disassembler.
3. **Compatibility and impact**: zero public API, CLI, diagnostic, or emitted-byte changes (`INV-07`, `INV-08`).
4. **Rejected alternatives**: (a) keeping `tatum_preproc → tatum_asm` — rejected because text expansion is logically upstream of assembly and cannot be reused standalone; (b) merging `tatum_preproc` and `tatum_asm` back into `tatum_core` — rejected as it regresses TC-423.
5. **Verification method**: verify `tatum_preproc` links cleanly without `tatum_asm` in `src/CMakeLists.txt`; run `python tools/check_arch_docs.py`; run full Debug & Release `python tools/verify.py` (329/329 each) and `tools/check_inv08_golden.py`.

## Allowed Files (Whitelist)
- `src/CMakeLists.txt`
- `src/preproc_internal.h`
- `src/preproc.c`
- `src/pipeline.c`
- `tests/CMakeLists.txt`
- `tests/unit/CMakeLists.txt`
- `docs/high-level-design.md`

## Acceptance
- [x] `tatum_preproc` links only `tatum_util` (no dependency on `tatum_asm`)
- [x] `python tools/check_arch_docs.py` passes
- [x] Full Debug & Release CTest (329/329 each) and `format.py --check` pass with zero warnings

## Actual Changes / Deviations
- Extracted `run_stream`, `run_pipeline`, `bind_diag`, `finish_diag`, `dispatch_run`, `tatum_run_file`, and `tatum_run_stream` from `src/preproc.c` into `src/pipeline.c` (`tatum_pipeline` static library).
- Removed `#include "lang_run.h"` from `src/preproc_internal.h` and injected `PreprocIncbinResolver` callback into `preproc_run_stream_into()`.
- Updated `src/CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/unit/CMakeLists.txt`, and `docs/high-level-design.md`; `tatum_preproc` now depends solely on `tatum_util`.
- No deviations.
