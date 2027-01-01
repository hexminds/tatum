---
card_id: TC-532
title: Implement toolchain version identity (ADR-0312)
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0312]
related_task: [matum TC-0366 handoff]
related_inv: [INV-05, INV-07, INV-08]
---

# TC-532 Implement Toolchain Version Identity (ADR-0312)

## Goal
Copy `matum`'s implemented version identity contract: every user-facing binary prints
`<tool> <X.Y.Z>[+g<rev12>][.dirty]` on `-V`/`--version`, `--help` starts with the same
identity line, and `tools/version.py` is the single build-stamp source with a `--check`
gate.

## Basis
- Specification clause: `docs/charter.md` §5 (INV-05, INV-07, INV-08)
- Design section: `docs/high-level-design.md` (`version` module in `tatum_util`),
  `docs/operations.md` §5 (release procedure)
- ADR: ADR-0312 (Accepted)
- Upstream plan item: `matum` `ADR-0082` / `TC-0366` handoff note
- Technical selection sync: `docs/technology-selection.md` §7.11

## Change Level and Rationale
L2 — CLI output contract changes (`--version`, `--help` first line) per INV-07, plus a
new gate; no L3 trigger.

## Design Proposal (implementation orientation only; rationale lives in ADR-0312)
1. **Change points and files**:
   - `tools/version.py` (new) — stamp computation, `--header`, `--check`, `--print`.
   - `CMakeLists.txt` — configure-time generation of
     `${CMAKE_BINARY_DIR}/generated/tatum_version.h`.
   - `src/CMakeLists.txt` — `version.c` in `tatum_util`, generated include dir,
     object dependency, remove per-target `TATUM_VERSION` definitions.
   - `src/version.c` / `src/version.h` (new) — single identity formatter.
   - `src/cli_args.c`, `src/dbg.c`, `src/link/link_main.c`, `src/ar/ar_main.c`,
     `src/nm/nm_main.c` — use `tatum_print_version()` / `tatum_version_identity()`,
     help identity first line, remove fallback macros.
   - `tools/build.py` — refresh header before build; add `version --check` to `DOC_GATES`.
   - `tests/cli/version_e2e.py` (new), `tests/CMakeLists.txt`, `tests/test-cases.cmake`.
2. **Approach**: build stamp embedded at compile time (deterministic per commit+tree);
   git called only from Python; C never invokes git.
3. **Compatibility and impact**: `--version` output gains `+g<rev12>[.dirty]`; `--help`
   first line is now the identity line (description moves to line 2 for `tatum`).
   Existing `golden_cli_version` regex `tatum [0-9]` and `tatum-dbg` banner regex remain
   valid. No byte changes to assembled output.
4. **Rejected alternatives**: runtime git call (INV-05/INV-08 risk), timestamp (non-
   deterministic), manual per-commit literal bump (no provenance); see ADR-0312 §3.
5. **Verification**: new `version_e2e` (five binaries, identity regex, `--help` first
   line, `version.py` modes); release build of all five targets; full ctest.

## Whitelist
`tools/version.py`, `CMakeLists.txt`, `src/CMakeLists.txt`, `src/version.c`,
`src/version.h`, `src/cli_args.c`, `src/dbg.c`, `src/link/link_main.c`,
`src/ar/ar_main.c`, `src/nm/nm_main.c`, `tools/build.py`, `tests/cli/version_e2e.py`,
`tests/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md`,
`docs/operations.md`, `docs/high-level-design.md`, `docs/technology-selection.md`,
`docs/adr/0312-toolchain-version-identity.md`, `docs/adr/README.md`, `docs/zh-Hans/**`,
`CHANGELOG.md`, `tracking/**`, `.ai/**`.

## Actual Changes / Deviations
- Implemented as designed. `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm` accept
  `--version` (the two `tatum` frontends also `-V`); the "immediate exit before invalid
  options" property is verified for `tatum` only, matching its existing golden contract.
- `docs/operations.md` gate count line corrected from the stale 8 to the actual 10
  (adds `version --check` and the already-present `check_copyright`).
- `AGENTS.md` §2 edited in the same round per the separate matum handoff
  (`2027-01-02-matum-tech-selection-rule-in-agents.md`), unrelated to this card.
