---
card_id: TC-456
title: Wire check_arch_docs into the T0 gate and add sharded parallelism to unit_python
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: []
related_task: [P30 Batch 1B]
related_inv: [INV-01, INV-05]
---

# TC-456 Wire `check_arch_docs` into the T0 gate and add sharded parallelism to `unit_python`

## Goal
After this card, `python tools/verify.py --docs-only` runs **8** gates (the new one being
`tools/check_arch_docs.py`, which currently only runs by hand), and the slowest CTest case
`unit_python` (505 black-box cases, 14.0 s serially on this host) can run in N parallel
shards — 3.7 s with `--jobs 4`, 2.2 s with `--jobs 8` — with byte-identical case coverage
and identical exit codes. The serial default (`--jobs 1`) keeps today's behaviour.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §3 Batch 1B (owner-committed
  2026-12-27, commit `2ea5c288`), "T0/T3 Tooling & Gate Upgrades".
- Specification clause: INV-01 (the gates that guard the tree must cover the checks the
  repository actually relies on); INV-05 (Python standard library only).
- Design section: `docs/testing.md` §1.1 (verification matrix), `docs/operations.md` §2
  (build and gate commands).
- ADR: none required — L1 tooling change, no language-visible behaviour, no public API or CLI
  contract change, no generated artifact.
- Measured baseline (red phase): `python tools/verify.py --docs-only` runs **7** gates and does
  **not** include `check_arch_docs`; `unit_python` takes **14.0 s** serially (505 tests).

## Change Level and Rationale
L1: internal tooling. The T0 gate list grows by one entry (a gate that already exists and is
already green), and the black-box test runner gains an optional parallelism switch. No product
behaviour, output byte, diagnostic code or CLI contract changes; the CTest case name
`unit_python` and its `tests/test-cases.cmake` description are unchanged.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `tools/build.py`: add `("check_arch_docs", ("tools/check_arch_docs.py",))` to
     `DOC_GATES` (T0 goes 7 → 8) and update the module docstring / `--docs-only` help text.
   - `tools/verify.py`: update the tier docstring and the `--docs-only` help text to 8 gates.
   - `tests/unit_tests/__init__.py`: add `--jobs N` (default 1 = serial), the internal
     `--shard/--shards` pair used by the spawned workers, `flatten_suite()`,
     `shard_suite()`, `run_shard_worker()`, `run_shards()`, `ShardTotals` and a
     `SWEEP_ENABLED` switch that disables the golden-class temp sweep inside workers.
   - `tests/CMakeLists.txt`: pass `--jobs ${TATUM_UNIT_PYTHON_JOBS}` to the `unit_python`
     CTest case; the count is a CMake cache variable (default 4, set it to 1 for the serial
     behaviour).
   - Controlled docs: `docs/operations.md` (T0 gate count, `unit_python` parallelism),
     `docs/testing.md` (§1.1 tooling row), `docs/development-status.md`,
     `docs/development-log.md`, `README.md` / `README.zh-Hans.md` (the commit-gate list must
     not contradict the 8-gate T0 path), `.ai/handoff-practices.md`.
2. **Approach**: sharding, not threads. The parent process splits the flattened case list by
   index (`index % shards == shard`) and runs one child process per shard; every child
   rebuilds the same suite, applies the same `-k` filter and takes the same slice, so the
   union of the shards is exactly the serial suite and the order of the cases is unchanged.
   Children report counters on a machine-readable stdout line (`TATUM_SHARD_RESULT ran fails
   errors skipped expected unexpected`); the parent merges them and prints the summary through
   the existing `print_summary()`, so the CTest log keeps one summary line. Failure details
   are printed by the child on **stderr** (the parent does not capture stderr), which keeps the
   CTest log readable and preserves the unittest failure format.
   Two invariants make the shards independent: (1) the golden class sweeps stale `_temp_*`
   files on `setUpClass`/`tearDownClass`, which would delete a sibling shard's in-flight
   temporary file — workers therefore disable the sweep via `SWEEP_ENABLED`; (2) each worker
   runs in its own scratch working directory, so a product written through a relative path
   stays inside that directory.
   The cases share no mutable state otherwise: inline cases build their own temporary directory
   and run the binary with `cwd=<that directory>`; golden cases use random `_temp_<hex>` names.
3. **Compatibility and impact**: the serial path (`--jobs 1`, the default) is unchanged —
   same case list, same order, same summary, same exit code. The parallel path was measured to
   run the same **505** cases with the same **OK**/**FAILED** verdict and the same exit code as
   the serial run (failure path verified with a stub binary: serial `442 failed, 155 errors`
   vs sharded `222+220 failed, 74+81 errors` — identical totals). The CTest case name,
   description and Golden files are untouched, so `gen_test_docs.py --check` stays valid.
4. **Rejected alternatives and why**: (a) a thread pool inside one process — unittest result
   bookkeeping is not thread-safe and the cases share one `unittest.TestResult`; (b) splitting
   the suite into several CTest cases — that changes the test registry, the test-case index and
   the reporting model (`docs/test-cases.md`), which is a bigger contract change than the
   batch needs; (c) `pytest-xdist` — a new third-party dependency, forbidden by INV-05;
   (d) deleting the golden-class sweep instead of disabling it in workers — the sweep is what
   keeps stale temporary files from accumulating across runs.
5. **Verification method**:
   - Gate: `python tools/verify.py --docs-only` must list **8** gates, all green, and the new
     gate must have teeth: run `tools/check_arch_docs.py` against a scratch copy of the tree
     with one `src/*.c` reference removed from `src/CMakeLists.txt` and confirm it fails.
   - Parallelism: `python tests/unit_tests.py --jobs 4 --tatum build/debug/bin/tatum.exe` must
     report `Ran 505 tests` and `OK`, and the serial run must report the same 505.
   - Regression: full Debug and Release CTest (expect 329/329 on Windows with 2 documented
     SKIPs `macho64_e2e`, `elf32_e2e`), `python tools/format.py --check`,
     `python tools/gen_ai_index.py`, and a Linux run of the same suite on the remote Ubuntu
     host.

## Files Allowed to Change
`tools/build.py`, `tools/verify.py`, `tests/unit_tests/__init__.py`, `tests/CMakeLists.txt`,
`docs/operations.md`, `docs/testing.md`, `docs/development-status.md`, `docs/development-log.md`,
`README.md`, `README.zh-Hans.md`, `.ai/handoff-practices.md`, `.ai/task-cards/TC-456-*`,
`.ai/task-cards/INDEX.md`, `.ai/sessions/*`.

## Explicitly Forbidden
- No new third-party dependency (INV-05); the parallel runner uses the standard library only.
- No change to the CTest case name, the `tests/test-cases.cmake` description, or any Golden file.
- No change to the product sources (the batch is tooling only).
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: none — the batch adds no product test case; the new `--jobs` switch is
  exercised by the existing 505-case suite in both serial and sharded modes, plus the stub-binary
  failure path.
- Red-phase command and expected failure: `python tools/verify.py --docs-only` lists 7 gates and
  does not run `check_arch_docs`; `python tests/unit_tests.py --tatum build/debug/bin/tatum.exe`
  takes 14.0 s (no `--jobs` option exists).
- Failure paths: a shard worker that dies without reporting (bad binary path) must make the
  parent print `parallel run incomplete` and exit 1; a failing case must keep the serial
  counters (verified with a stub binary that always exits 1).

## Acceptance
- [ ] Red phase recorded (7 gates, 14.0 s serial, no `--jobs`).
- [ ] Green phase: `--docs-only` lists 8 gates, all green; `--jobs 4` runs the same 505 cases
      in ≈ 3–5 s with the same verdict and exit code as the serial run.
- [ ] Full verification per AGENTS.md §2.2 row "配置项/默认值" → `python tools/verify.py` Debug +
      Release CTest green, plus the documentation row (`--docs-only`).
- [ ] Generated artifacts: none regenerated (no CTest case added, no diagnostic code added).
- [ ] Controlled documents bumped and this card did only one `+0.1` round per file.
- [ ] Commit message contains a type prefix and a number anchor.
- [ ] No new compiler warnings.

## Documents to Sync
- [ ] `docs/operations.md` (T0 gate count, `unit_python --jobs`)
- [ ] `docs/testing.md` (§1.1 tooling row)
- [ ] `docs/development-status.md` (snapshot)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `README.md` / `README.zh-Hans.md` (commit-gate list wording)
- [ ] `.ai/handoff-practices.md` (parallel-shard pitfalls)

## Actual Changes / Deviations
- `tools/build.py`: `DOC_GATES` gained `("check_arch_docs", ("tools/check_arch_docs.py",))` — the T0
  `--docs-only` tier now runs **8** gates; the module docstring and the `--docs-only` help text say 8.
- `tools/verify.py`: tier docstring and `--docs-only` help text updated to 8 gates.
- `tests/unit_tests/__init__.py`: `--jobs N` (default 1 = serial), internal `--shard/--shards`,
  `flatten_suite()`, `shard_suite()`, `run_shard_worker()`, `run_shards()`, `ShardTotals`,
  `emit_shard_result()`, `_NullStream`, and the `SWEEP_ENABLED` switch that disables the
  golden-class temp sweep inside workers. The parent splits the flattened case list by index
  (`index % shards == shard`), one child process per shard; the child reports its counters on
  stdout (`TATUM_SHARD_RESULT ran fails errors skipped expected unexpected`) and its failure
  details on stderr; the parent merges the counters and prints the summary through the existing
  `print_summary()`. Each worker runs in its own scratch cwd and receives the **absolute**
  `tatum` path; an empty scratch dir is removed afterwards.
- `tests/CMakeLists.txt`: `unit_python` now passes `--jobs ${TATUM_UNIT_PYTHON_JOBS}` (CMake cache
  variable, default 4, set 1 for serial). The case name and its `tests/test-cases.cmake`
  description are unchanged.
- Docs: `docs/operations.md` (v0.65 → 0.66, T0 gate list + `unit_python --jobs`), `docs/testing.md`
  (v0.58 → 0.59, tree entry), `README.md` / `README.zh-Hans.md` (commit-gate wording), 
  `docs/development-status.md` (v2.333 → 2.334), `docs/development-log.md` (v0.517 → 0.518),
  `.ai/handoff-practices.md`.
- **Deviations**:
  1. The card was written **after** the runner change landed. The batch scope comes from the
     owner-approved P30 plan (§3 Batch 1B), so the authorization existed, but the AGENTS.md §2.1
     sequencing (card first) was violated; the remaining scope (T0 wiring, CTest wiring, docs)
     was implemented with the card in place.
  2. The plan's third item was stale — it asked to clean `/tmp/tatum-dbg` and `/tmp/tatum-rel` on
     the remote Ubuntu host, and neither directory exists there any more (checked); the tree used
     for this round's Linux run was removed afterwards.
  3. The shard scratch directories are removed only when empty (relative-path products are rare);
     a non-empty one is left for the OS to reap, because a recursive delete would hit the
     host safe-delete bulk guard (BUG-002).

## Verification Evidence
- Red phase: `python tools/verify.py --docs-only` listed **7** gates and never ran
  `check_arch_docs`; `unit_python` had no `--jobs` switch and took **14.0 s** serially (505 cases).
- Green phase: `--docs-only` lists **8** gates, all green; `--jobs 4` runs the same **505** cases in
  **3.55 s** (`--jobs 8`: 2.2 s) with the same verdict; inside CTest (`-j 16`) the case drops from
  **22.7 s** to **10.1 s**.
- The new gate has teeth: against a scratch copy with one `src/*.c` reference removed from
  `src/CMakeLists.txt`, `tools/check_arch_docs.py` exits 1 with
  `FAIL: src/lang_vocab.c is not listed in src/CMakeLists.txt`.
- Failure path: with a stub binary that always exits 1, the serial run reports
  `442 failed, 155 errors` and two shards report `222+220` / `74+81` — identical totals, exit 1 in
  both modes.
- `python tools/verify.py`: Debug CTest **329/329**, Release CTest **329/329** (2 documented Windows
  SKIPs: `macho64_e2e`, `elf32_e2e`), 0 compiler warnings.
- Remote Ubuntu (GCC 15.2.0): build 0 warnings, ctest **329/329** in 8.76 s (`unit_python` 2.76 s).
- `python tools/verify.py --docs-only`: **8/8** gates green; `python tools/format.py --check`:
  152 files OK; `python tools/doc_version.py --check`: OK; `python tools/gen_ai_index.py`: regenerated.

## Status
Completed 2026-12-27; left uncommitted pending owner §9 authorization.
