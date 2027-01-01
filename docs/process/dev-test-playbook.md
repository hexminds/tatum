---
title: Design, Optimization, Review, Development and Testing Playbook
doc_id: DEV-TEST-PLAYBOOK
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: process
source_of_truth: false
---

# Design, Optimization, Review, Development and Testing Playbook

> Operational guide capturing `tatum`'s complete **Design -> Measure & Optimize -> Review -> TDD Develop -> Tiered Testing -> Closeout & Commit** workflow. Authoritative rules remain in [`AGENTS.md`](../../AGENTS.md), [`charter.md`](../charter.md), [`tdd-policy.md`](./tdd-policy.md), [`ai-workflow.md`](./ai-workflow.md), [`definition-of-done.md`](./definition-of-done.md), and [`testing.md`](../testing.md).

## 1. End-to-End Lifecycle

```mermaid
flowchart LR
    S1["1. Measure & Design<br/>Baseline / Level / ADR / 5-part card"] --> S2["2. Pre-Review<br/>ADR Accepted / Whitelist"]
    S2 --> S3["3. Implement (TDD)<br/>Red -> Green -> --only/--fast"]
    S3 --> S4["4. Verify<br/>python tools/verify.py"]
    S4 --> S5["5. Code Review<br/>Invariants / Format / Diff"]
    S5 --> S6["6. Handoff & Gates<br/>Status/Log/Sessions/INDEX + --gates-only"]
    S6 --> S7["7. Commit<br/>Auth + pre-commit & commit-msg"]
    S7 --> S8["8. Push<br/>Auth push (tatum->matum->atalanta)"]
```

Core principles:
- **Measure before proposing**: never assume where the bottleneck is or blindly copy another repo's fixes. Capture real timings on `HEAD` first, isolate the dominant cost, and rank changes by ROI.
- **Contract before code**: L2/L3 changes require an `Accepted` ADR; every yellow/red-zone card requires the 5-part design proposal (`AGENTS.md` §2.1) before writing implementation code.
- **Tiered verification, no repeated full runs**: iterate with targeted `-R` or `--fast`; run full Debug + Release CTest once at closeout.
- **Zero-setup cross-platform entry**: use `python tools/build.py` (Python 3 stdlib only, `INV-05`/`INV-08`) — it clears proxies/`PYTHONPATH`, locates Ninja/CMake/CTest via `vswhere` on Windows, and loads MSVC via `Launch-VsDevShell.ps1`.
- **Same-evidence rule**: optimization claims require matching before/after command outputs on the same build tree and platform.

## 2. Stage 1 — Measure & Analyze (Ground Truth First)

1. **Check repo state and sibling references**: read `.ai/STATUS.md` (auto-generated board, <= 6 KB) + latest `.ai/sessions/` record (`docs/development-status.md` is a milestone snapshot, read on demand); other repos (e.g., `matum`) are strictly read-only.
2. **Capture real baseline timings** before proposing optimizations:
   - Full CTest wall clock and top-N slowest suites (`python tools/build.py --no-build -c release --test`).
   - Individual pre-commit / doc gate timings (`check_docs.py`, `mirror_parity`, `gen_test_docs.py --check`, `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py`, `--boot`).
   - Environment friction (e.g., tools missing on cold `PATH`, stale build trees with older `mtime`).
3. **Identify real vs. non-applicable fixes**: explicitly separate what applies to `tatum` from practices that only fit another repo (e.g., PowerShell 5.1 patches or dual-frontend `SkipCompiler` flags).

## 3. Stage 2 — Design & Plan

1. **Classify change level** (`L0`–`L3`, `change-control.md` §1); when unclear, round up.
2. **Draft ADR first for L2/L3** (`Proposed` status; only a human promotes it to `Accepted`).
3. **Write task card with the mandatory 5-part design proposal** (`AGENTS.md` §2.1):
   1. Files & one-line change summary per file.
   2. Approach (module layer, interfaces, data flow, reuse).
   3. Compatibility & impact (emitted bytes, public API, CLI contract, Golden files).
   4. At least one rejected alternative and why.
   5. Verification method (test names + expected-value source).

## 4. Stage 3 — Review Gates

### 4.1 Pre-code Review (Human Gate)
- Yellow zone and above: wait for task card confirmation before editing implementation files.
- Red zone / L2–L3: wait for `Accepted` ADR and explicit scope approval.

### 4.2 Code Review & Pre-commit Checklist
| # | Check | Verification |
| --- | --- | --- |
| 1 | Whitelist & minimal diff | `git diff --name-only` matches task card whitelist with no unrelated refactors |
| 2 | Table-driven & generated artifacts | No hand-edited generated files (`INV-02`); instruction behavior lives in `.dat` tables (`INV-03`, `INV-04`) |
| 3 | Determinism & diagnostics | Same input emits identical bytes across hosts (`INV-08`); diagnostics carry file/line/col (`INV-06`) |
| 4 | No weakened contracts | No deleted tests, loosened assertions, skipped failures, or altered `EXPECT` labels |
| 5 | Parallel safety | Concurrent runners use unique per-case directories (`f"{idx:04d}-{name}"`), preserve output order, and clean temp dirs in `finally` |
| 6 | Cross-platform & deps | Python 3 stdlib only; no bash-only assumptions on Windows (`INV-05`, `INV-08`) |
| 7 | Doc, format & commit gates | `python tools/verify.py --docs-only`, `tools/format.py --check --staged`, and `.githooks/commit-msg` all exit `0` |

## 5. Stage 4 — Develop & Optimize (TDD + Small Steps)

- **Correctness / bug-fix tasks**: follow strict TDD Red -> Green -> Refactor (`tdd-policy.md`), recording real Red failure output before fixing.
- **Performance / tooling optimizations**:
  - Attack the dominant measured bottleneck first (subprocess loops, serial matrix runners, redundant rebuilds).
  - Verify parallel execution does not introduce race conditions (e.g., duplicate case names sharing a temp directory).
  - Preserve deterministic stdout/exit codes and existing CLI flags.

## 6. Stage 5 — Tiered Verification Matrix

| Tier | Command | What it runs | When to use |
| --- | --- | --- | --- |
| **T0 Docs-only** | `python tools/verify.py --docs-only` | All 8 doc, mirror parity, test-doc, version, index, context-budget, and architecture gates (no CMake) | Pure doc/process/session changes |
| **T0+ Gates-only** | `python tools/verify.py --gates-only` | Same 8 fast gates without triggering CMake/CTest | Post-Handoff closeout after T3 already passed (mixed code+doc workspace) |
| **T1 Targeted** | `python tools/verify.py --only <regex>` | Builds and runs matching CTest entries (`build.py -t <target> -R <regex>` for single-target build) | TDD Red/Green loop |
| **T2 Fast** | `python tools/verify.py --fast` | Builds + CTest excluding the 5 heaviest suites (`nasm_syntax_matrix`, `web_demo_smoke`, `lexer_dfa_diff`, `nasm_macro_matrix`, `insn_tables_gen`) | Mid-task cross-module check |
| **T3 Closeout** | `python tools/verify.py` | 8 doc gates + full Debug and Release builds + all registered CTest suites (writes `.verify_stamp.json`; subsequent calls with unchanged code/test fingerprint print `[SKIP]`; pass `--force` to re-run) | Once per code/table card when code is frozen |
| **Re-run only** | `python tools/verify.py --no-build --only <regex>` | Skips configure/build and runs CTest directly | Debugging a single test failure |

> Use `-j <n>` for build parallelism (default 6) and `--test-jobs <n>` for CTest parallelism (default 16, or `CTEST_PARALLEL_LEVEL`).
> Remember: `SKIP 77` is neither a pass nor a failure — verify platform/dependency skips explicitly.

## 7. Stage 6 — Two-Phase Closeout & Commit

1. **Phase 1 (code freeze & single full T3)**: once code/tests/tables are frozen, run `python tools/verify.py` **once** (runs 8 doc gates + Debug & Release CTest and stamps `.verify_stamp.json`). Record the measured numbers.
2. **Phase 2 (Handoff docs & fast gate re-check — never re-run full CTest)**:
   - Bump modified controlled docs once with `python tools/doc_version.py --bump <file>` (never double-bump before commit).
   - Update the task card and write `.ai/sessions/SESSION-YYYYMMDD-XX.md` (daily L0/L1/L2 tasks do **not** manually edit `docs/development-status.md` or `tracking/development-log.md`; update `development-status.md` only on milestone transitions).
   - Regenerate `.ai/` indexes and `.ai/STATUS.md` with `python tools/gen_ai_index.py`.
   - Confirm `python tools/verify.py --gates-only` exits `0` (re-running `python tools/verify.py` with unchanged code also re-runs the 8 gates and prints `[SKIP]` via `.verify_stamp.json`; optional cue: `python tools/notify.py --type done`).
3. Wait for explicit commit authorization (`AGENTS.md` §9); commit with `<type>(<scope>): <anchor> <summary>` in English (enforced by `.githooks/commit-msg`), using PowerShell single-quoted here-strings `@'...'@` so backticks are preserved; never use `--no-verify`.
4. **Push (red zone)**: push only with explicit owner authorization; when coordinating cross-repo changes across the native stack, always push bottom-up in order **`tatum` -> `matum` -> `atalanta`** and rebuild `build/release` + `build/debug` so downstream `doctor.py` probes stay green.

## 8. Worked Reference: TC-428 Optimization Results (2026-12-26, Windows Release)

| Item | Root cause found by measuring | Before | After | Speedup |
| --- | --- | --- | --- | --- |
| `tools/doc_version.py --check` | 355 per-file `git show HEAD:<rel>` calls | 12.51 s | 0.12 s (0.30 s w/ 4 edits) | 104× |
| `nasm_syntax_matrix.py` (2278 cases) | Serial subprocess loop + leaked temp dir + duplicate-name collision risk (`avx10-mask`) | 56.37 s | 8.13 s | 6.9× |
| `nasm_macro_matrix.py` (186 cases) | Serial subprocess loop + duplicate-name risk (`stdmac-file`, `stdmac-output-format`) | 11.11 s | 0.72 s | 15.4× |
| `python tools/build.py --docs-only` | Dominated by `doc_version.py` | 14.73 s | 1.97 s | 7.5× |
| `python tools/build.py --no-build -c release --fast` | New T2 fast tier (excludes 5 heaviest suites) | — | 13.68 s (324 pass) | — |
| Full Release CTest (329 suites) | Tail dominated by `nasm_syntax_matrix` (99.96%) | 56.39 s | 19.00 s (329/329) | 3.0× |
