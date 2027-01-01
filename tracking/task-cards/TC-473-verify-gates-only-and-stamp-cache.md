---
card_id: TC-473
title: Eliminate redundant full test runs via --gates-only and .verify_stamp.json cache
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-28
related_fr: []
related_adr: []
related_task: [matum TC-0197, atalanta TC-059]
---

# TC-473 Eliminate Redundant Full Test Runs (`--gates-only` + `.verify_stamp.json`)

## Goal

Eliminate redundant full Debug+Release CTest runs during closeout by adding `--gates-only`, `--force`, and a deterministic code-fingerprint stamp (`.verify_stamp.json`) to `tools/verify.py`, and documenting the two-phase closeout workflow across `AGENTS.md` and `docs/process/dev-test-playbook.md`.

## Design Proposal (5 Elements)

1. **Change points and files**:
   - `tools/verify.py`: add `--gates-only` (runs all 8 fast doc/mirror/index/budget/architecture gates, dedicated to post-Handoff closeout) and `--force` (bypasses `.verify_stamp.json`); run doc gates first on default T3, compute a deterministic SHA-256 code/test fingerprint (`HEAD` + `sys.platform` + all non-doc modified/untracked files), write `.verify_stamp.json` after T3 passes, and emit an explicit `[SKIP]` banner when a subsequent T3 call matches the stamped fingerprint.
   - `.gitignore`: ignore `/.verify_stamp.json`.
   - `AGENTS.md`: document `--gates-only`, `--force`, and the explicit two-phase closeout rule (freeze code → single T3 run → Handoff docs → `--gates-only` or stamp `[SKIP]`, no redundant full runs).
   - `docs/process/dev-test-playbook.md`
- `docs/zh-Hans/process/dev-test-playbook.md`: update §6 and §7 with `--gates-only`, `--force`, and `.verify_stamp.json` behavior.
   - `docs/development-status.md`, `docs/development-log.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/SESSION-20261228-17.md`, `.ai/sessions/INDEX.md`, `.ai/handoff-practices.md`: closeout status, log, handoff, and indexes.
2. **Approach**:
   - Keep `--docs-only`, `--only`, `--fast`, `-c/--config`, `--no-build`, `-j`, and `--test-jobs` fully backward-compatible.
   - Only `.verify_stamp.json`, `.ai/**`, `docs/site/**`, and `*.md` are excluded from the code/test fingerprint; all C/H/dat/CMake/Python/test/config files contribute to the SHA-256 digest.
   - Always run the 8 fast doc gates on every T3 or `--gates-only` call; stamp reuse only skips redundant Debug+Release build and CTest when `config == "both"` (default T3), not `--no-build`, and not `--force`.
3. **Compatibility and impact**:
   - Zero impact on assembler/linker/disassembler output bytes, generated tables, or CTest assertions.
   - `.verify_stamp.json` is gitignored and local-only.
4. **Rejected alternatives and why**:
   - **Documenting the rule without a stamp**: rejected because AI agents still tend to re-run `python tools/verify.py` after updating `development-status.md` and session notes; a deterministic stamp with explicit `[SKIP]` prevents wasted reruns automatically.
   - **Skipping doc gates on stamp hit**: rejected because Handoff edits modify `.md` and `.ai/` files that must always be checked by `check_docs`, `doc_version`, `gen_ai_index`, and `check_context_budget`.
5. **Verification method**:
   - Run `python tools/verify.py` (T3) → runs 8 doc gates + Debug & Release CTest, writes `.verify_stamp.json`, exits `0`.
   - Edit Handoff docs (`.md` / `.ai/`), re-run `python tools/verify.py` → runs 8 doc gates, prints `[SKIP]`, exits `0` without re-running CTest.
   - Run `python tools/verify.py --gates-only` → runs 8 doc gates and exits `0`.

## Files Allowed to Change (Whitelist)

- `tools/verify.py`
- `.gitignore`
- `AGENTS.md`
- `docs/process/dev-test-playbook.md`
- `docs/zh-Hans/process/dev-test-playbook.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-473-verify-gates-only-and-stamp-cache.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261228-17.md`
- `.ai/sessions/INDEX.md`
- `.ai/handoff-practices.md`

## Acceptance

- [x] `tools/verify.py` supports `--gates-only`, `--force`, and `.verify_stamp.json` caching with explicit `[SKIP]` output
- [x] `.gitignore` ignores `/.verify_stamp.json`
- [x] `AGENTS.md` (0.22→0.23), `docs/process/dev-test-playbook.md` (0.4→0.5), and `docs/zh-Hans/process/dev-test-playbook.md` (aligned 0.5) updated
- [x] Unit-checked `_is_doc_only_path` (fixed `.lstrip("./")` -> `.removeprefix("./")`) and `_compute_code_fingerprint`
- [ ] Full T3 `python tools/verify.py` blocked by 2 pre-existing baseline failures (`insn_tables_gen` -> `BUG-076`, `unit_python/test_pass_cli_replace_existing` -> `BUG-077`; 330/332 executed passed, 2 skipped; stamp correctly NOT written on failure)
- [x] `python tools/verify.py --gates-only` passes 8/8 gates (exit `0`, ~2.0s) after all Handoff edits
