---
card_id: TC-491
title: "Add cet, serialize and rdpid to named CPU model rows and sync design-execution-engine.md §10"
level: L1
status: Done
owner: funnyddq
created: 2026-12-29
updated: 2026-12-29
related_fr: [FR-001, FR-020]
related_inv: [INV-01, INV-02, INV-03, INV-08]
related_adr: [ADR-0294]
related_bugs: []
whitelist:
  - tools/cpus.dat
  - src/lang_cpu_tables.h
  - src/lang_cpu_tables.c
  - tests/unit/test_exec.c
  - docs/design-execution-engine.md
  - docs/zh-Hans/design-execution-engine.md
  - .ai/task-cards/TC-491-cpus-dat-cet-serialize-rdpid.md
  - .ai/sessions/SESSION-20261229-32.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-491 — Add `cet`, `serialize` and `rdpid` to named CPU model rows and sync `design-execution-engine.md` §10

## Goal

Close the two follow-up items spotted after `TC-490` / `ADR-0294` (Phase 12):

1. `cet`, `serialize`, and `rdpid` exist as `[isa]` keys in `tools/cpus.dat` but are not yet
   listed on any named Intel/AMD model row.
2. `docs/design-execution-engine.md` §10 (Phased plan) is missing the `TC-490 (landed)` entry.

## Design Plan

1. **Changes by file**:
   - `tools/cpus.dat`: add `rdpid` to `icelake`, `tigerlake`, `alderlake`, `raptorlake`,
     `sapphirerapids`, `zen2`, `zen3`, `zen4`; add `cet` to `tigerlake`, `alderlake`,
     `raptorlake`, `sapphirerapids`, `zen3`, `zen4`; add `serialize` to `alderlake`,
     `raptorlake`, `sapphirerapids`.
   - `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerate via
     `python tools/gen_cpu_tables.py` (never hand-edited, INV-02).
   - `tests/unit/test_exec.c`: extend `phase12_profile_gating` to assert `rdpid`/`cet`/
     `serialize` accept/reject boundaries on `icelake`, `tigerlake`, `alderlake`, `zen2`,
     `zen3`, and `zen4`.
   - `docs/design-execution-engine.md`: add `TC-490 (landed)` to §10 and bump
     `version: 0.21 -> 0.22`.
2. **Approach**: pure data-row update using the existing `[isa]` keys (zero bit-index or
   parent-DAG changes).
3. **Compatibility and impact**:
   - Named modern CPU profiles now accurately expose `CPU_FEAT_RDPID`, `CPU_FEAT_CET`, and
     `CPU_FEAT_SERIALIZE` in both assembler and execution-engine gating.
   - Zero change to `broadwell` or older profiles, public headers, CLI options, or diagnostic
     codes.
4. **Rejected alternatives**:
   - *Splitting `cet` into `cet-ss` and `cet-ibt`*: would add new `[isa]` keys (L2 scope);
     out of scope for this L1 data-row cleanup.
   - *Adding `serialize` to `zen4`*: AMD Zen 4 does not implement `SERIALIZE`
     (`CPUID.07H.0:EDX[14]`).
5. **Verification**:
   - `python tools/gen_cpu_tables.py --check`.
   - `test_exec` (`phase12_profile_gating`) and full T3 (`python tools/verify.py --force`).

## Actual Changes

- `tools/cpus.dat`: added `rdpid` to `icelake`, `tigerlake`, `alderlake`, `raptorlake`,
  `sapphirerapids`, `zen2`, `zen3`, `zen4`; added `cet` to `tigerlake`, `alderlake`,
  `raptorlake`, `sapphirerapids`, `zen3`, `zen4`; added `serialize` to `alderlake`,
  `raptorlake`, `sapphirerapids`.
- `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
  `python tools/gen_cpu_tables.py` (115 features, 62 cpus, 276 registers).
- `tests/unit/test_exec.c`: updated `check_cpuid("zen4", 64, 7, 0, ...)` ECX from `0x5f42` to
  `0x405f42` (bit 22 `RDPID`), and extended `phase12_profile_gating` to verify `icelake`,
  `tigerlake`, `alderlake`, `zen2`, `zen3`, and `zen4`.
- `docs/design-execution-engine.md` (`0.21 -> 0.22`) &
  `docs/zh-Hans/design-execution-engine.md` (`0.21 -> 0.22`): added `TC-490 (landed)` to §10
  (and synced `TC-488`/`TC-489` in the zh-Hans §10 mirror).
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`.

Verification: `gen_cpu_tables.py --check` OK; full T3 (`python tools/verify.py --force`) green
(Debug 344/344, Release 344/344, 2 platform-skipped: `macho64_e2e`, `elf32_e2e`).

## Deviations

None.
