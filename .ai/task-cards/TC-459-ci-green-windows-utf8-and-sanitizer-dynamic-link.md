---
card_id: TC-459
title: Make the 3-OS CI matrix and the sanitizer job green — UTF-8 stdout on the Windows runners and no static link in the sanitizer tree
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-28
related_fr: []
related_adr: [ADR-0268, ADR-0055]
related_task: [P30 Batch 1C]
related_inv: [INV-05, INV-08]
---

# TC-459 Make the 3-OS CI matrix and the sanitizer job green

## Goal
The GitHub Actions `ci` matrix is green on `ubuntu-latest`, `windows-latest` and
`macos-latest` for both `debug` and `release`, and the `sanitizers` job (Clang
ASan + UBSan + fuzz corpus replay) completes instead of failing at link time. Today every
`ci` run since the 3-OS matrix was introduced fails exactly the two Windows jobs, and
the `sanitizers` job fails to link.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §3 Batch 1C (Ops:
  Remote Push & 3-OS GitHub Actions Verification).
- ADR: `ADR-0268` (3-OS CI matrix + sanitizers, Accepted, TC-438); `ADR-0055` D1 (the
  ASan configuration that was validated on MSVC).
- Measured baseline (red phase):
  - `ci` run `52139253271` (head `9a8ee5f8`): `format-check` success, `ubuntu-latest`
    debug+release success, `macos-latest` debug+release success, **`windows-latest`
    debug+release failure** (17 of 329 CTest cases failed).
  - Every one of those 17 failures is the same defect: `UnicodeEncodeError: 'charmap'
    codec can't encode characters` — the Windows runner's stdout encoding is cp1252 while
    15 repository Python scripts print Chinese messages
    (`tests/compare_nasm/{nasm_diff,nasm_macro_matrix,nasm_syntax_matrix,iced_check,macho_struct}.py`,
    `tests/link/{elf32_e2e,omf32_writer,bin_e2e}.py`, `tests/masm/masm_pp_e2e.py`,
    `tests/unit_tests.py`, `tests/unit_tests/__init__.py`, `tests/gen_diag_codes.py`,
    `tools/check_docs.py`, `tools/e2e/nasm_syntax_corpus.py`, `tools/gen_test_docs.py`).
  - `sanitizers` run `52139371825` (head `9a8ee5f8`): the Clang ASan/UBSan build fails at
    link time — `src/CMakeLists.txt` adds `-static` to `tatum`, `tatum-dbg`,
    `tatum-link`, `tatum-ar` and `tatum-nm` on non-MSVC, non-Apple platforms, and a
    statically linked ASan runtime fails with `undefined reference to _DYNAMIC`.
  - The matrix was never green: the `ci` workflow was introduced by `ac55739f` (TC-438,
    2026-12-27) and every run since then fails; the green runs before that belong to the
    earlier single-OS workflow.
- The repository already owns the environment contract this batch needs:
  `tools/env_config.py:sanitized_env()` forces `PYTHONIOENCODING=utf-8`
  (`docs/process/environment-reproducibility.md` §1).

## Change Level and Rationale
L1: build and CI plumbing. No language-visible behaviour, no public API or CLI contract,
no diagnostic code, no emitted-byte change. The default tree keeps its `-static` link
mode; only the explicitly configured sanitizer tree links dynamically.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `.github/workflows/ci.yml`: workflow-level `env: PYTHONIOENCODING: utf-8`, so every
     Python step in every matrix cell gets a UTF-8 stdout — the same contract
     `tools/env_config.py:sanitized_env()` already enforces locally.
   - `CMakeLists.txt`: new cache option `TATUM_STATIC_LINK` (`ON`/`OFF`, default
     `ON`) next to `TATUM_SANITIZE` / `TATUM_FUZZ`, validated with the same
     `MATCHES` guard.
   - `src/CMakeLists.txt`: the five `if(NOT MSVC AND NOT APPLE)` blocks that add
     `-static` become `if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)`.
   - `.github/workflows/sanitizers.yml`: configure with `-DTATUM_STATIC_LINK=OFF`.
   - `.github/workflows/ci.yml` (second round): install the official NASM 3.02 win64 zip
     (SHA-256 pinned) in the Windows cell and prepend it to `PATH`. The runner image ships an
     old NASM that the comparison scripts pick up through `shutil.which("nasm")` without a
     version check, and that NASM cannot write its output object into a temporary directory
     whose name contains non-ASCII characters.
   - `tests/compare_nasm/coff_struct.py` (second round): derive the per-case directory name from
     the case index instead of the (Chinese) case name, matching the convention already used by
     `macho_struct.py` and `obj32_struct.py`.
   - Docs: `docs/high-level-design.md` (standalone-binary link policy),
     `docs/operations.md` (CI environment + sanitizer tree), `docs/development-status.md`,
     `docs/development-log.md`, `.ai/handoff-practices.md`.
2. **Approach**: fix both failures at their cause rather than at their symptoms.
   - Encoding: the runner's stdout encoding is a property of the *environment*, and the
     repository already treats `PYTHONIOENCODING=utf-8` as part of that contract
     (`tools/env_config.py`, `docs/process/environment-reproducibility.md`). The CI sets
     the same variable instead of rewriting 15 scripts.
   - Static link: ASan needs a dynamic loader, so `-static` and ASan are mutually
     exclusive. The link mode is a property of the *build tree*, so it becomes an explicit
     cache option whose default keeps today's behaviour; the sanitizer tree turns it off.
3. **Compatibility and impact**: the default `debug` / `release` trees still link the five
   standalone binaries with `-static` on Linux and their emitted bytes are unchanged
   (INV-08 constrains emitted bytes, not the link mode). No CTest case, Golden file or
   diagnostic code changes. The CI matrix gains no new job; the sanitizer job gains one
   cache variable.
4. **Rejected alternatives and why**:
   (a) *Rewrite the 15 scripts to print ASCII* — the Chinese messages are the repository's
       user-facing output convention; deleting them to satisfy a runner's code page is the
       wrong direction.
   (b) *Add `sys.stdout.reconfigure(encoding="utf-8")` to every script* — fixes the same
       class of failure but touches 15 files, needs a shared helper whose import path
       differs under `tests/`, `tests/compare_nasm/`, `tests/link/`, `tests/masm/` and
       `tools/`, and leaves the environment contract implicit.
   (c) *Detect sanitizer flags by matching `CMAKE_C_FLAGS` inside `src/CMakeLists.txt`* —
       it works, but hides a build decision in a string match; an explicit option states it.
   (d) *Drop the standalone binaries from the sanitizer job* — the fuzz corpus replay needs
       the `tatum` binary, so the sanitizer tree must link it dynamically anyway.
   (e) *Amend `ADR-0055` D1 to accept Clang ASan on Linux* — out of scope: that decision
       is about the MSVC-validated configuration; this batch only makes the CI job link.
5. **Verification method**:
   - Default tree unchanged: `python tools/build.py -c both --test` — Debug and Release
     CTest stay 329/329 and the Linux link line keeps `-static`.
   - Sanitizer tree: configure with `-DTATUM_STATIC_LINK=OFF` and confirm the link line
     carries no `-static` and no `_DYNAMIC` error.
   - CI: `gh run list` shows all six `ci` cells green and the `sanitizers` job completing.
   - Docs: `python tools/verify.py --docs-only` (8 gates) and `python tools/format.py --check`.

## Files Allowed to Change
`.github/workflows/ci.yml`, `.github/workflows/sanitizers.yml`, `CMakeLists.txt`,
`src/CMakeLists.txt`, `tests/compare_nasm/coff_struct.py`, `docs/high-level-design.md`,
`docs/zh-Hans/high-level-design.md`, `docs/operations.md`, `docs/zh-Hans/operations.md`,
`docs/development-status.md`, `docs/development-log.md`, `.ai/handoff-practices.md`,
`.ai/bug-log.md`, `.ai/task-cards/TC-459-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`.

## Explicitly Forbidden
- No change to the default tree's `-static` link mode, to the instruction tables, to the
  encoder, or to any diagnostic code.
- No hand edit of a generated artifact (the `.ai` indexes are regenerated).
- No third-party dependency (INV-05).
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: none — the batch changes build and CI plumbing only; the existing
  329-case CTest suite is the regression net.
- Red-phase command and expected failure: the CI runs quoted above (`ci` run
  `52139253271`: 2 Windows cells failed with 17 encoding failures; `sanitizers` run
  `52139371825`: link failed with `undefined reference to _DYNAMIC`).
- Failure paths: the `TATUM_STATIC_LINK` guard must reject an invalid value at configure
  time, and the default tree must still link `-static`.

## Acceptance
- [ ] Red phase recorded (the two CI runs above).
- [ ] Green phase: the CI matrix is green on all six cells and the sanitizer job completes.
- [ ] Full verification per AGENTS.md §2.2 rows "构建与跨平台约定" and "纯文档".
- [ ] Generated artifacts regenerated and passing their check scripts.
- [ ] Controlled documents bumped and this card did only one `+0.1` round per file.
- [ ] Commit message contains a type prefix and a number anchor.
- [ ] No new compiler warnings.

## Documents to Sync
- [ ] `docs/high-level-design.md` (standalone-binary link policy)
- [ ] `docs/operations.md` (CI environment, sanitizer tree)
- [ ] `docs/development-status.md` (snapshot)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `.ai/handoff-practices.md` (CI pitfalls)

## Actual Changes / Deviations

**Round 1 — the two defects that kept the matrix red**

1. `.github/workflows/ci.yml`: workflow-level `env: PYTHONIOENCODING: utf-8`. Measured effect on
   the Windows cells: the 17 `UnicodeEncodeError` failures dropped to 5.
2. `CMakeLists.txt`: new cache option `TATUM_STATIC_LINK` (`ON`/`OFF`, default `ON`), validated
   with the same `MATCHES` guard as `TATUM_SANITIZE` / `TATUM_FUZZ`.
3. `src/CMakeLists.txt`: the five `if(NOT MSVC AND NOT APPLE)` blocks that add `-static` became
   `if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)`.
4. `.github/workflows/sanitizers.yml`: configure with `-DTATUM_STATIC_LINK=OFF`.

**Round 2 — deviation: the Windows failures were not only the encoding defect**

The original design assumed the Windows failures were exactly the 17 encoding failures. The first
run after the encoding fix (`ci` 52140553516, head `5871d345`) showed 5 remaining failures, all
NASM-dependent, with two distinct causes:

- The runner image ships an old NASM (Strawberry Perl's `C:\Strawberry\c\bin\nasm.EXE`) and the
  comparison scripts discover NASM through `shutil.which("nasm")` without a version check, so
  the differential cases compared against NASM 2.x instead of the 3.02 baseline the `EXPECT` tags
  assume.
- With NASM 3.02 installed, one case still failed (`win64_coff_struct`): its per-case directory
  name is derived from the Chinese case name, and NASM on Windows writes through the ANSI code
  page, which is cp1252 on the runner. The ASCII-only path is the precondition, not the NASM
  version.

Accepted resolution: install the official NASM 3.02 win64 zip (SHA-256 pinned) in the Windows cell
and prepend it to `PATH`, and derive `coff_struct.py`'s per-case directory name from the case
index — the convention `macho_struct.py` and `obj32_struct.py` already follow, with the same
rationale in their comments. The rejected alternative was to make the comparison scripts refuse a
non-3.02 NASM or skip on a non-ASCII locale: that silently downgrades the Windows cells to SKIP
and loses the differential coverage the matrix exists to provide. `tests/compare_nasm/coff_struct.py`
was added to the whitelist for this reason; the acceptance criteria are unchanged.

**Out of scope discovered by the round: three memory-safety defects**

With the link error fixed, the sanitizer job finally runs the C suite and reports three genuine
memory-safety defects that the link error had been hiding. They are reproduced, root-caused and
handed to the next card (see "Handover" below); this card does not fix them, because the fixes
touch product code and need their own design and card.

## Handover: three memory-safety defects found by the sanitizer job

Reproduced on the remote Ubuntu host (26.04.1, GCC 15.2.0) with `-fsanitize=address`; the remote
has no clang, so the CI job stays the only Clang witness.

| # | Site | ASan report | Trigger | Root cause |
| --- | --- | --- | --- | --- |
| A | `src/lang_asm_data.c:317` `check_nobits_write` | heap-buffer-overflow, 4-byte read 96 bytes before the section array | `bits 64` + a standalone `o64` (`tests/unit/test_lang_asm_reloc.c:12662`) | `a->cur == -1` (no section entered yet) still indexes `a->secs[a->cur]`; the only call site that can see `cur == -1` is the standalone `o64` path (`src/lang_asm.c:349`), which calls `check_nobits_write` before `sec_current()` |
| B | `src/macro.c:272` `remove_key` + `src/preproc_directive.c:375` `handle_undefalias` | heap-use-after-free in `strcmp` | `%undefalias NAME` | the directive passes `m->name` — the name buffer owned by the macro that `ms_remove` frees — so the next bucket comparison reads freed memory |
| C | `tests/unit/test_link_bin.c:525` | stack-buffer-overflow, 25-byte read from a 24-byte buffer | the malformed-input case of the reflect-metadata test | the case passes `len = 25` for a 24-byte stack buffer to exercise the "record length is not a multiple of 24" path, but `link_section_append` copies `len` bytes eagerly |

The three defects are recorded as `BUG-070`, `BUG-071` and `BUG-072` in `.ai/bug-log.md`.

## Verification Evidence

- Windows local: `python tools/build.py -c both --test` → Debug **329/329**, Release **329/329**
  (2 documented Windows SKIPs: `macho64_e2e`, `elf32_e2e`).
- Remote Ubuntu 26.04.1 / GCC 15.2.0: `TATUM_STATIC_LINK=BAD` → configure fails with
  `TATUM_STATIC_LINK 只支持 ON / OFF，收到：BAD`; the default tree keeps `-static` in the link
  line (`LINK_FLAGS = -static` for `tatum`, `tatum-dbg`, `tatum-link`); the `TATUM_STATIC_LINK=OFF`
  tree has no `-static` and passes 329/329 in 9.63 s.
- `ci` run `52140553516` (head `5871d345`): `format-check` green, `ubuntu-latest` and `macos-latest`
  debug+release green, `windows-latest` debug+release red with 5 remaining NASM-dependent failures
  (the encoding defect was gone: 17 → 5).
- `ci` run `52141555376` (head `5bf1468c`): `format-check`, `ubuntu-latest` and `macos-latest` green;
  `windows-latest` debug+release red with **1** failing case out of 329 (`win64_coff_struct`, the
  non-ASCII case directory). `nasm_macro_matrix` and `nasm_syntax_matrix` turned green once NASM
  3.02 was installed.
- `sanitizers` run `52140573747` (head `5871d345`): the link error is gone; the ASan/UBSan tree
  builds and runs, 34 of 37 CTest cases pass, and the 3 failures are the memory-safety defects
  listed under "Handover".
- `python tools/verify.py --docs-only`: **8/8**; `python tools/format.py --check`: OK;
  `python tools/doc_version.py --check`: OK.

## Open Blocker — the final verification run could not start any job

`ci` run `52142351782` (head `e5114542`, the commit that carries the `win64_coff_struct` fix) and
its rerun attempt both failed **before any step ran**: all seven jobs finished in 1–8 seconds with
zero steps, and `gh run view --log-failed` returns `log not found`. The check-run annotations carry
the reason:

> The job was not started because recent account payments have failed or your spending limit needs
> to be increased. Please check the 'Billing & plans' section in your settings

A `workflow_dispatch` of `sanitizers.yml` on the same commit failed the same way, so this is an
account-level block (the organisation's GitHub Actions spending limit), not a defect in the
workflow or in the tree. The `win64_coff_struct` fix is therefore **committed, pushed and locally
verified, but not yet re-verified by CI**: once the spending limit is raised, re-run
`gh run rerun 52142351782 --failed` (or push a new commit) to close the matrix.

Because of this, the card stays `Confirmed` (not `Done`): the "CI matrix green" acceptance item
is blocked on an account-level condition outside the repository.
