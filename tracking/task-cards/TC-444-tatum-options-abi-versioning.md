---
card_id: TC-444
title: Version TatumOptions with struct_size ABI guard and grouped sub-structs (ADR-0269)
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: [ADR-0269]
related_task: []
---

# TC-444 Version `TatumOptions` with `struct_size` ABI Guard and Grouped Sub-Structs (ADR-0269)

## Objective
Implement Accepted `ADR-0269` (closing architecture finding `F-11`): add `size_t struct_size` as the first field of `TatumOptions`, add `tatum_options_init()`, group the 46 flat fields into four cohesive inline sub-structs (`preproc`, `asm_opt`, `output`, `diag`), enforce `struct_size` compatibility in `tatum_run_file`/`tatum_run_stream`, and migrate all in-repo call sites.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `include/tatum/tatum.h`: `#include <stddef.h>`, define `TatumPreprocOptions`, `TatumAsmOptions`, `TatumOutputOptions`, `TatumDiagOptions`, restructure `TatumOptions` with `size_t struct_size` first + `mode` + `syntax` + the 4 sub-structs, and declare `void tatum_options_init(TatumOptions *opt)`.
   - `src/pipeline.c`: implement `tatum_options_init()` and `normalize_options()` (`NULL` -> defaults, `struct_size == 0` -> current version, `0 < struct_size <= sizeof` -> copy prefix over defaults, `struct_size > sizeof` -> report `CL011` and return 1); update `bind_diag`, `finish_diag`, `run_pipeline`, `dispatch_run`, `tatum_run_file`, `tatum_run_stream`.
   - `src/cli_run.c`, `src/lang_exec.c`, `src/lang_run.c`, `src/preproc.c`: migrate field accesses to `opt->preproc.*`, `opt->asm_opt.*`, `opt->output.*`, `opt->diag.*`.
   - `tests/unit/test_diag.c`, `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_obj.c`, `tests/unit/test_lang_asm_common.h`, `tests/fuzz/fuzz_tatum.c`: migrate field accesses and add ABI guard unit tests in `tests/unit/test_diag.c` (`tatum_options_init`, `{0}` zero-size acceptance, smaller truncated `struct_size` acceptance, oversized `struct_size > sizeof` rejection with `CL011`).
   - `docs/high-level-design.md`, `docs/diagnostics.md` (if call-site count changes via `tests/gen_diag_codes.py`), `docs/development-status.md`, `docs/development-log.md`.
2. **Approach**: inline value sub-structs keep stack-allocated `{0}` and `tatum_options_init(&opt)` ergonomics with zero heap allocation; `normalize_options()` runs at `tatum_run_file`/`tatum_run_stream` entry so internal stages always see a full, validated `TatumOptions`.
3. **Compatibility and impact**: source-level C API upgrade authorized by Accepted `ADR-0269`; zero CLI contract, diagnostic-code, or emitted-byte changes (`INV-07`, `INV-08`).
4. **Rejected alternatives**: (a) keeping 46 flat fields — rejected by ADR-0269 §3; (b) opaque heap-allocated options struct — rejected by ADR-0269 §3.
5. **Verification method**: unit tests in `test_diag` covering `tatum_options_init`, `{0}`, smaller `struct_size`, and oversized `struct_size` (`CL011`); touch all `src/**/*.c` & `tests/unit/*.c` (avoiding Chinese-locale MSVC `/showIncludes` miss); full Debug & Release `python tools/verify.py` (329/329 each), `tools/check_inv08_golden.py`, `tools/check_arch_docs.py`, `tools/verify.py --docs-only`.

## Allowed Files (Whitelist)
- `include/tatum/tatum.h`
- `src/pipeline.c`
- `src/cli_run.c`
- `src/lang_exec.c`
- `src/lang_exec_expr.c`
- `src/lang_run.c`
- `src/preproc.c`
- `src/diag_codes_table.h`
- `tests/unit/test_diag.c`
- `tests/unit/test_lang_exec.c`
- `tests/unit/test_lang_obj.c`
- `tests/unit/test_lang_asm_common.h`
- `tests/fuzz/fuzz_tatum.c`
- `docs/high-level-design.md`
- `docs/diagnostics.md`
- `docs/development-status.md`
- `docs/development-log.md`

## Acceptance
- [x] `TatumOptions` starts with `size_t struct_size`, groups fields into `preproc`/`asm_opt`/`output`/`diag`, and exports `tatum_options_init()`
- [x] `test_diag` verifies `tatum_options_init`, `{0}`, smaller `struct_size`, and oversized `struct_size` (`CL011`)
- [x] Full Debug & Release CTest (329/329 each), `check_inv08_golden.py`, `format.py --check`, and doc gates pass with zero warnings

## Actual Changes / Deviations
- Restructured `TatumOptions` in `include/tatum/tatum.h` (`struct_size` + `mode` + `syntax` + `preproc`/`asm_opt`/`output`/`diag`) and exported `tatum_options_init()`.
- Implemented `tatum_options_init()` and `normalize_options()` ABI guard in `src/pipeline.c`.
- Migrated all in-repo callers (`cli_run.c`, `lang_exec.c`, `lang_exec_expr.c`, `lang_run.c`, `preproc.c`, `test_diag.c`, `test_lang_exec.c`, `fuzz_tatum.c`), added ABI boundary tests in `test_diag.c`, and regenerated `docs/diagnostics.md` / `src/diag_codes_table.h`.
- Deviation: added `src/lang_exec_expr.c` (`ex->opt->output.format`) to whitelist.
