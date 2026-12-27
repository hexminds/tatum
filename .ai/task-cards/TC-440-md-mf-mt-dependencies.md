---
card_id: TC-440
title: Add -MD, -MF, and -MT compile-and-emit dependency options
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: [FR-20]
related_adr: [ADR-0267]
related_task: []
---

# TC-440 Compile-and-Emit Dependency Flags `-MD` / `-MF` / `-MT` (ADR-0267)

## Objective
Implement Accepted `ADR-0267`: add `-MD` (assemble and emit Makefile `.d` dependency file in one invocation), `-MF <file>` (explicit dependency output path), and `-MT <target>` (explicit Make rule target) across all four `--syntax` dialects while keeping `-M` backward compatible (INV-07).

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `include/tatum/tatum.h`: add `int emit_dep_file;` (`-MD`), `const char *dep_file;` (`-MF`), and `const char *dep_target;` (`-MT`) to `TatumOptions` (zero-initialized defaults preserve full backward compatibility).
   - `src/cli_internal.h`, `src/cli_args.c`, `src/cli_run.c`: normalize single-dash `-MD`, `-MF[<file>]`, `-MT[<target>]` into long options `--MD`, `--MF`, `--MT` before `opt_parser_init` (before `--` sentinel); add usage help lines; validate combinations (`-MF`/`-MT` require `-M` or `-MD` else `CL006`; `-M` + `-MD` mutually exclusive `CL006`; `-MD` incompatible with `-E`, `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc` -> `CL006`; `-MF` cannot equal `-o` or `-l` -> `CL010`/`CL006`; default `-MF` for `-MD` is `<output>.d`, default `-MT` is `<output>`).
   - `src/lang_run.h`, `src/lang_run.c`: support `opt->emit_dep_file`, `opt->dep_file`, `opt->dep_target` (and optional extra preprocessor deps passed from `run_pipeline` via `const char *const *extra_deps, size_t n_extra_deps` or `TatumPragmas`!) so after object output succeeds, `outfile_write_text(dep_path, rule)` writes the `.d` file atomically; on assembly failure, no `.d` file is written. Also honor `dep_file` / `dep_target` in `-M` mode.
   - `src/preproc.c`: in `run_pipeline`, collect `pp` dependencies into a temporary list and forward them to `lang_run_text` when `opt->emit_dep_file` is set, so `nasm`/`masm`/`asm86` `-MD` captures both `%include`/`INCLUDE`/`%depend` AND `incbin` assets; in `-M` mode honor `opt->dep_file` and `opt->dep_target`.
   - `tests/unit_tests/test_cli_modes.py` (or dedicated test methods): Red→Green black-box tests covering `-MD` with default `<output>.d`, `-MD -MF <file> -MT <target>` across `tatum`/`nasm`/`masm` (including `#include`, `%include`, `incbin`), `-M -MF/-MT`, failure atomicity (no `.d` created on assembly error), and invalid combinations (`CL006`).
   - `docs/keywords.md`, `docs/design-frontends.md`, `docs/high-level-design.md`: document `-MD`, `-MF`, `-MT` and updated `TatumOptions` fields.
2. **Approach**: forward preprocessor-stage dependencies from `run_pipeline` into `lang_run_text` via `TatumPragmas` (already passed from `preproc.c` to `lang_run_text` on the stack!), merging them into `ir.deps` before `lang_build_dep_rule` writes the single atomic `.d` file after object emission succeeds.
3. **Compatibility and impact**: `-M` behavior without `-MF`/`-MT` is 100% unchanged (`INV-07`); zero-initialized `TatumOptions` callers are unaffected.
4. **Rejected alternatives**: (a) modifying `opts.c` short-option clustering for `-MD`/`-MF`/`-MT` — rejected because `opts.c` is shared with `tatum-link`/`tatum-ar`/`tatum-nm` and a pre-parse single-dash normalization in `cli_args.c` is localized and zero-risk; (b) writing `.d` during preprocessing before assembly finishes — rejected because ADR-0267 §2.4 requires failure atomicity (no `.d` file written if assembly fails).
5. **Verification method**: TDD Red→Green CLI black-box tests in `unit_python` across `tatum`/`nasm`/`masm` + negative flag tests + failure atomicity; full Debug & Release `ctest`.

## Allowed Files (Whitelist)
- `include/tatum/tatum.h`
- `src/cli_internal.h`
- `src/cli_args.c`
- `src/cli_run.c`
- `src/pragma.h`
- `src/lang_run.h`
- `src/lang_run.c`
- `src/preproc.c`
- `tests/unit_tests/__init__.py`
- `docs/diagnostics.md`
- `docs/keywords.md`
- `docs/design-frontends.md`
- `docs/high-level-design.md`

## Acceptance
- [x] `-MD` emits both object file and `<output>.d` in one invocation across `tatum`, `nasm`, `masm`, `asm86`
- [x] `-MF <file>` and `-MT <target>` work with both `-M` and `-MD`, and reject invalid flag combinations (`CL006`)
- [x] Assembly failure writes neither object nor `.d` file (atomicity)
- [x] Full Debug & Release CTest and doc gates pass with zero warnings

## Actual Changes / Deviations
- Added `emit_dep_file`, `dep_file`, `dep_target` to `TatumOptions` (`include/tatum/tatum.h`) and preprocessor dep forwarding in `src/pragma.h`; normalized `-MD`/`-MF`/`-MT` in `src/cli_args.c` and validated combinations in `src/cli_run.c`; implemented atomic `.d` writing in `src/lang_run.c` and `src/preproc.c`.
- Added `test_md_mf_mt_compile_and_emit_dependencies` in `tests/unit_tests/__init__.py`; regenerated `docs/diagnostics.md` (`tests/gen_diag_codes.py`); updated `docs/high-level-design.md`.
- Deviation: added `src/pragma.h` and generated `docs/diagnostics.md` to whitelist; placed Python CLI test in `tests/unit_tests/__init__.py`.
