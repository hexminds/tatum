---
card_id: TC-439
title: Enable native tatum incbin and record incbin binary assets in -M dependencies
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: [FR-20]
related_adr: [ADR-0266]
related_task: []
---

# TC-439 Native `tatum` `incbin` and Binary Asset Dependency Tracking (ADR-0266)

## Objective
Implement Accepted `ADR-0266`: enable `incbin "path"[, skip[, count]]` in native `--syntax=tatum` (matching existing NASM `incbin` semantics and diagnostics `AS250`–`AS252`), and record resolved `incbin` binary asset paths in `-M` (and `-MD`) dependency rules for both native `tatum` and `nasm`.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `src/lang_asm.c`: relax the `incbin` dialect gate at lines 397 and 471 from `a->nasm` to `!a->asm86 && !a->masm` (allowing both native `tatum` and `nasm`).
   - `src/lang_asm.h`, `src/lang_asm_internal.h`, `src/lang_asm_data.c`: extract `char *lang_incbin_resolve(const char *src_file, const char *name, const char *const *include_dirs, int n_include_dirs)` (checks relative to `src_file`'s directory first when relative, then literal `name`, then `-I` directories); call it in `asm_incbin`; add optional `LangIr *deps_ir` + `LangPool *deps_pool` recording when assembling (so `-MD` in `TC-440` also captures `incbin` paths automatically); add `void lang_ir_collect_incbin_deps(LangIr *ir, const char *src_file, const char *const *include_dirs, int n_include_dirs, LangPool *pool)` to scan IR statements for `incbin "..."` during `-M`.
   - `src/lang_run.c`: invoke `lang_ir_collect_incbin_deps()` before `lang_build_dep_rule()` in `-M` mode; pass `aopt.deps_ir = &ir` in assemble mode.
   - `src/preproc.c`: when `syntax == TATUM_SYNTAX_NASM` and `emit_dependencies` is active (`-M`), also scan expanded lines for `incbin "<path>"` and call `dep_add()` with the resolved path via `lang_incbin_resolve()`.
   - `tests/unit/test_lang_asm_data.c`: update the obsolete negative assertion for default-dialect `incbin` to positive native `tatum` `incbin` checks (full file, skip/count, `times`, `-I` lookup, and `asm86`/`masm` still rejected).
   - `tests/unit_tests/` (Python black-box CLI tests): add tests verifying native `tatum` `incbin` byte output, native `tatum -M` including `incbin` asset path, and `nasm -M` including `incbin` asset path.
   - `docs/syntax-v0.1.md`, `docs/design-frontends.md`: document `incbin` availability in native `tatum` and `-M` asset dependency tracking.
2. **Approach**: single path-resolution helper `lang_incbin_resolve()` shared between assembly (`asm_incbin`) and dependency collection (`-M`), preventing path-resolution drift.
3. **Compatibility and impact**: native `tatum` now recognizes `incbin` as a data directive (already in `lang_asm_reserved.h` and `theme.c`); NASM `incbin` byte output is unchanged; `-M` gains resolved `incbin` asset paths (fixing ADR-0085 registered deviation).
4. **Rejected alternatives**: (a) adding `#incbin` instead of `incbin` — rejected by ADR-0266 §3; (b) only tracking `incbin` in `-MD` and not `-M` — rejected because ADR-0266 requires both `-M` and `-MD` to track `incbin` assets.
5. **Verification method**: TDD Red tests in `test_lang_asm_data.c` and `unit_tests/` before code edits; Green targeted `test_lang_asm_data` + `unit_python` + `nasm_syntax_matrix`; full Debug & Release `ctest`.

## Allowed Files (Whitelist)
- `src/lang_asm.h`
- `src/lang_asm.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_data.c`
- `src/lang_asm_output.c`
- `src/lang_run.c`
- `src/preproc.c`
- `tests/unit/test_lang_asm_data.c`
- `tests/unit_tests/__init__.py`
- `docs/syntax-v0.1.md`
- `docs/design-frontends.md`

## Acceptance
- [x] Native `--syntax=tatum` assembles `incbin "file"[, skip[, count]]` identically to NASM
- [x] Both `--syntax=tatum -M` and `--syntax=nasm -M` emit resolved `incbin` asset paths in the Make rule
- [x] All existing NASM `incbin` tests and full Debug/Release CTest pass with zero warnings

## Actual Changes / Deviations
- Relaxed `incbin` dialect gate in `src/lang_asm.c` to `!a->asm86 && !a->masm`; added `lang_incbin_resolve()` and `lang_ir_collect_incbin_deps()` in `src/lang_asm_data.c`; initialized `a->deps_ir = NULL` in `src/lang_asm_output.c:asm_init`; wired `src/lang_run.c` and `src/preproc.c` (`preproc_collect_incbin_deps`).
- Updated `tests/unit/test_lang_asm_data.c` and added `test_native_incbin_and_asset_dependencies` in `tests/unit_tests/__init__.py`.
- Deviation: added `src/lang_asm_output.c` (`asm_init` zero-init of `deps_ir`) and placed Python CLI test in `tests/unit_tests/__init__.py` (actual test module path).
