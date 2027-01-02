---
card_id: TC-544
title: "P31 M6: tatum-objcopy manual, install/CPack/version-identity, and P30/P31 closure"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-107, FR-108]
related_inv: [INV-01, INV-02, INV-06, INV-07, INV-08]
related_adr: [ADR-0314]
related_bugs: []
whitelist:
  - CMakeLists.txt
  - tests/cli/version_e2e.py
  - docs/reference/tatum-objcopy.md
  - docs/index.md
  - docs/requirements.md
  - docs/traceability.md
  - docs/plan/roadmap.md
  - docs/plan/p30-toolchain-maturity-plan.md
  - docs/development-status.md
  - CHANGELOG.md
  - docs/zh-Hans/index.md
  - docs/zh-Hans/requirements.md
  - docs/zh-Hans/traceability.md
  - docs/zh-Hans/plan/roadmap.md
  - docs/zh-Hans/development-status.md
---

# TC-544 — P31 M6: Documentation, Install/CPack/Version Identity & Closure

## Goal

Complete milestone M6 of `ADR-0314` D7:
1. Wire `tatum-objcopy` into CMake install, CPack summary, and `version_e2e.py` (seven binaries).
2. Add the `tatum-objcopy` command manual (`docs/reference/tatum-objcopy.md`) and register it in `docs/index.md`.
3. Update `docs/requirements.md` (`FR-108`), `docs/traceability.md` (`FR-108`), `docs/plan/roadmap.md` (P31 §21 M1–M6), `docs/plan/p30-toolchain-maturity-plan.md` (`D-01`), `docs/development-status.md`, and `CHANGELOG.md`, keeping matching `docs/zh-Hans/` mirror headers aligned.
4. Run full verification (`python tools/verify.py -c both --force`) and record measured counts.

> Note on card numbering: `ADR-0314` D7 listed `TC-542` as a placeholder for M6; `TC-542` landed M4 and `TC-543` landed M5, so M6 takes `TC-544`.

## Design Proposal (AGENTS.md §2.1)

1. **Changes and files**:
   - `CMakeLists.txt`: add `tatum-objcopy` to `install(TARGETS ...)` and `CPACK_PACKAGE_DESCRIPTION_SUMMARY`; update the stale 5-tool comment on line 59.
   - `tests/cli/version_e2e.py`: add `tatum-objcopy` to `ALL_TOOLS` (7 binaries) and update docstring.
   - `docs/reference/tatum-objcopy.md`: new command manual matching `src/objtools/objcopy_main.c` (`usage()`, `print_info()`) and `OC001`–`OC012`.
   - `docs/index.md`: register `reference/tatum-objcopy.md` in §1.7 (bump version).
   - `docs/requirements.md`: mark `FR-108` `Implemented (TC-540–TC-544)` (bump version).
   - `docs/traceability.md`: mark `FR-108` `Implemented`, `ADR-0314` `Accepted`, pointing to `src/objtools/` and `objcopy_e2e` / `objcopy_fidelity_e2e` (bump version).
   - `docs/plan/roadmap.md`: update P31 status row and §21 M1–M6 table to completed with actual card numbers `TC-537`, `TC-540`–`TC-544` (bump version).
   - `docs/plan/p30-toolchain-maturity-plan.md`: mark `D-01` `ADR-0314` Accepted / delivered via P31 M1–M6 (`TC-537`, `TC-540`–`TC-544`) (bump version).
   - `docs/development-status.md`: update P31 status, `tatum-objdump`/`tatum-objcopy` rows, executable count (7), and measured CTest/diag/doc numbers after running `verify.py` (bump version).
   - `CHANGELOG.md`: add `tatum-objcopy` entry and update version-identity binary count from six to seven.
   - `docs/zh-Hans/{index,requirements,traceability,plan/roadmap,development-status}.md`: copy updated `version:` / `last_reviewed:` frontmatter from English sources only (per `AGENTS.md` §1).

2. **Approach**:
   - Follow the exact pattern used for `tatum-objdump` (`TC-537`) and `tatum-nm` (`ADR-0262`): no C code changes needed because `src/objtools/objcopy_main.c` already calls `tatum_print_version(stdout, "tatum-objcopy")` for `--version` and `--help`.
   - Verify all documented option names and diagnostic codes directly against `src/objtools/objcopy_main.c` and `src/diag_codes.def` (`INV-01`).

3. **Compatibility and impact**:
   - Adds `tatum-objcopy` to the install/CPack package and `version_e2e` coverage.
   - No changes to runtime behavior, emitted bytes, CLI flags, or existing Goldens.

4. **Rejected alternatives and reasons**:
   - *Leave `tatum-objcopy` out of `version_e2e.py`*: rejected per `ADR-0314` §6 ("`version_e2e` extended to seven binaries") and `ADR-0312` (every user-facing binary must carry the shared version identity).
   - *Defer `docs/reference/tatum-objcopy.md` to a follow-up*: rejected because `ADR-0314` D7 puts both tool manuals and requirements/roadmap closure in M6.

5. **Verification**:
   - `python tools/verify.py -c both --force` (includes `check_docs`, `doc_version --check`, `gen_test_docs --check`, `gen_diag_codes --check`, `version_e2e`, `objdump_e2e`, `objcopy_e2e`, and full Debug + Release CTest).

## Deviation Log

- None.
