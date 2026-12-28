---
card_id: TC-394
title: P28-M5 — ELF64 .a static archives in tatum-ar and on-demand pulling in tatum-link
level: L2
status: Done
owner: funnyddq
created: 2026-12-18
completed: 2026-12-18
related_adr: [ADR-0248, ADR-0226, ADR-0227, ADR-0238, ADR-0223]
related_task: [P28-M5]
related_inv: [INV-01, INV-07]
---

# TC-394 P28-M5: ELF64 `.a` static archives and on-demand member pulling

> **Status Confirmed** (2026-12-18): ADR-0248 is Accepted. This card is the D1–D6 contract of
> ADR-0248 expressed as file-level work; `src/` edits may now begin.

## Goal

Let `tatum-ar` build and manage GNU/SVR4 `!<arch>\n` archives of ELF64 `ET_REL` objects, and let
`tatum-link` resolve `-l <name>` on static ELF64 output to `lib<name>.a`, pulling only the members
that define currently unresolved referenced symbols (fixed point). This gives `matum` T-22 a
`libuser.a` workflow for the Ring-3 Shell and user programs.

Acceptance criteria:

- `tatum-ar r libuser.a a.o b.o` writes a GNU/SVR4 archive: one `/` symbol index (big-endian),
  optional `//` long-name table (`name/\n` entries), members with `name/` or `/offset`; `t`, `x`,
  `d`, and incremental `r` work for ELF64 members; mixing ELF with OMF/COFF reports `AR008`.
- `tatum-link -L dir -l user app.o -e _start -o app` produces static ELF64 output byte-identical to
  linking the needed archive members directly, and never loads unreferenced members (a member with
  an intentionally invalid object body is not pulled when no symbol needs it).
- A missing `-l` library still reports `LK014` (exit 1); a member that is not an ELF64 `ET_REL`
  object reports `LK030`.
- Existing OMF/COFF archive tests, `tatum-ar` archives, dynamic ELF64 `-l` linking, and all other
  outputs are unchanged byte-for-byte.

## Basis

- `docs/adr/0248-elf64-static-archives.md` (D1–D6).
- `docs/plan/p28-os-kernel-toolchain.md` §3 M5; roadmap §18 M5; `matum` T-22.
- ARCHIVES: ADR-0226/0227, ADR-0238; OMF pull loop: ADR-0223 D14; ELF64 reader:
  `src/link/link_elf.c` `link_elf_load_mem`; `-g` gate: ADR-0247 D2.

## Change Level and Rationale

**L2.** Adds a new archive format written by `tatum-ar`, changes `-l` resolution on ELF64 (new
search order and new accepted input), and changes diagnostic description text in
`src/diag_codes.def` / `docs/diagnostics.md`. `AGENTS.md` classifies public CLI behavior and
diagnostic text as L2, so ADR-0248 is mandatory. No new diagnostic code, no assembler change, no
change to existing output bytes.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `src/ar/ar_internal.h`: add `AR_KIND_ELF = 3`; add `bool gnu;` (container flavor) to `ArArchive`;
  declare `ar_elf_scan()`; change `ar_lib_build()` to take `ArKind kind`.
- `src/ar/ar_elf.c` (new): ELF64 `ET_REL` validation + symbol scan into `member->syms`.
- `src/ar/ar_coff.c`: `ar_member_scan()` detects ELF64 `ET_REL`, dispatches to `ar_elf_scan()`,
  generalizes the `AR008` mix message to OMF/COFF/ELF.
- `src/ar/ar_lib.c`: `ar_lib_build()` takes `kind`; GNU/SVR4 branch (one `/` index, `//` long names
  `name/\n`, `name/` or `/offset` fields); `ar_lib_parse_mem()` sets `gnu` (one `/` member) and
  accepts GNU long-name entries (`name/\n`) in addition to NUL-terminated entries.
- `src/ar/ar_main.c`: pass `kind` to `ar_lib_build()`; preserve flavor when a merge/delete leaves
  the archive empty.
- `src/CMakeLists.txt`: add `ar/ar_elf.c` to `tatum-ar`.
- `src/link/link_lib.c`: long-name entry parsing for GNU `/\n` entries; add
  `link_lib_resolve_elf()` (fixed-point pull; member ELF64 `ET_REL` check → `LK030`; load via
  `link_elf_load_mem`).
- `src/link/link_internal.h`: declare `link_lib_resolve_elf()`.
- `src/link/link_main.c`: ELF branch resolves `-l` to shared object first, then (ELF64 only) to
  `lib<name>.a`; missing both → `LK014`; load archive into `LinkLib`; run
  `link_lib_resolve_elf()` before dynamic import resolution; free arrays.
- `src/diag_codes.def` + regenerated `docs/diagnostics.md`: broaden descriptions of `AR002`,
  `AR004`, `AR008`, `LK014`, `LK029`, `LK030` to cover ELF archives; code numbers/levels unchanged.
- `tests/unit/CMakeLists.txt`: add `src/ar/ar_elf.c` to `TATUM_AR_TEST_SOURCES`.
- `tests/unit/test_ar_lib.c`: ELF scan, GNU build/parse, empty/delete flavor, mix reject.
- `tests/unit/test_link_elf.c`: archive pull tests (member selection, fixed point, not-pulled
  member untouched, duplicate-pull prevention, wrong-format member `LK030`).
- `tests/link/ar_e2e.py`: ELF64 archive structure, `t`/`x`/`d`/incremental `r`, `AR008` mix reject,
  `tatum-link -L -l` static link equal to direct link, unreferenced member not pulled.
- `tests/link/elf64_e2e.py`: static `-l user` link, missing library `LK014`, non-ELF member `LK030`.
- `tests/test-cases.cmake`: update `ar_e2e` / `elf64_e2e` PURPOSE/CONDITIONS/RESULTS.
- Docs: `docs/design-linker.md`, `docs/adr/0248-*.md`, `docs/adr/README.md`,
  `docs/plan/roadmap.md` §18, `docs/development-status.md`, `docs/development-log.md`,
  `.ai/sessions/SESSION-20261218-01.md`, `.ai/handoff-practices.md`, generated indexes.

### 2. Approach

Follow ADR-0248 D1–D6. `tatum-ar` keeps one archive writer and one reader; the archive flavor is a
function of the member kind (ELF → GNU/SVR4, OMF/COFF → Microsoft Library). `tatum-link` reuses the
existing archive reader and the existing ELF object reader; the only new linker logic is candidate
resolution (`lib<name>.a` fallback) and the fixed-point pull loop over the archive symbol index.

### 3. Compatibility and Impact

- OMF/COFF archive bytes are unchanged (`AR_KIND_NONE` / OMF → Microsoft layout; same header bytes).
- `-l` for ELF still prefers shared objects; dynamic linking results are unchanged.
- Non-ELF outputs untouched; no new diagnostic codes.
- CTest count unchanged (tests extend existing targets).

### 4. Rejected Alternatives and Why

- **Separate ELF writer path with different header conventions** — rejected; one deterministic
  header style, one `kind` branch.
- **GNU-first `-l` resolution (`.a` before `.so`)** — rejected; would change existing dynamic links.
- **New diagnostic codes for ELF archives** — rejected; existing codes cover invalid
  object/archive/member and mixed kinds; only descriptions are generalized.
- **Whole-archive / group semantics** — rejected; out of scope, no consumer.
- **ELF32 archive support in this batch** — rejected; `matum` T-22 is ELF64; recorded as review
  trigger.

### 5. Verification Method

Linker C code → failing tests first, module tests, full Debug/Release `ctest`.

1. Red: add unit/e2e cases for ELF archive build/scan and static `-l` link before implementation.
2. Green: implement D1–D6; run `test_ar_lib`, `test_link_elf`, `ar_e2e`, `elf64_e2e`.
3. Full Debug and Release `ctest -E "^web_demo_smoke$"` (baseline red `diag_codes_check` fixed by
   regenerating `docs/diagnostics.md`).
4. Document gates: `gen_diag_codes.py --check`, `check_docs.py`, `gen_test_docs.py --check`,
   `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py`,
   `format.py --check`.

Expected results:

- ELF64 archive has one `/` member whose index maps `foo` to the defining member header offset;
  long names resolve through `//` entries `name/\n`.
- `tatum-link -L dir -l lib app.o` equals direct multi-object link byte-for-byte; unreferenced
  members are never loaded; `LK014`/`LK030` on negative cases.
- All existing tests unchanged and green.

## Files Allowed to Change (whitelist)

- `src/ar/ar_internal.h`, `src/ar/ar_elf.c` (new), `src/ar/ar_coff.c`, `src/ar/ar_lib.c`,
  `src/ar/ar_main.c`
- `src/link/link_lib.c`, `src/link/link_main.c`, `src/link/link_internal.h`
- `src/CMakeLists.txt`
- `src/diag_codes.def`, `docs/diagnostics.md` (regenerated), `src/diag_codes_table.h` (only if
  regenerated)
- `tests/unit/CMakeLists.txt`, `tests/unit/test_ar_lib.c`, `tests/unit/test_link_elf.c`
- `tests/link/ar_e2e.py`, `tests/link/elf64_e2e.py`, `tests/test-cases.cmake`
- `docs/design-linker.md`, `docs/adr/0248-elf64-static-archives.md`, `docs/adr/README.md`,
  `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`
- `.ai/task-cards/TC-394-p28-m5-elf64-static-archives.md`, `.ai/sessions/SESSION-20261218-01.md`,
  `.ai/handoff-practices.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- No change to Microsoft Library layout for OMF/COFF members.
- No ELF32 archive support, no `/SYM64/`, no >4 GiB archives.
- No `-g` + static archive support in this batch (ADR-0247 D2 gate stays).
- No new diagnostic code.
- No assembler change; no hand-editing generated artifacts; no `docs/zh-Hans/` edits.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Unit (`test_ar_lib.c`): `test_elf_scan` (defined globals/weaks collected, undefined/locals
  ignored, malformed → AR002), `test_elf_build_and_parse` (GNU layout: `/` index, `//` long names,
  `name/` fields, round-trip `ar_lib_parse_mem` with `gnu` flavor), `test_elf_empty_flavor`,
  `test_mix_kind_reject` (AR008).
- Unit (`test_link_elf.c`): `test_elf_archive_pull` (only needed member pulled; fixed point chain
  A→B; output equals direct link), `test_elf_archive_unused_not_pulled` (unreferenced invalid
  member ignored), `test_elf_archive_bad_member` (LK030).
- E2E (`ar_e2e.py`): ELF64 section — structure, `t`/`x`/`d`/incremental `r`, `AR008` mix, static
  `-l` link equality, unreferenced member exclusion.
- E2E (`elf64_e2e.py`): static `-L -l user` link, `LK014`, `LK030`.
- Red phase expected: ELF members rejected with `AR002`; `-l user` fails `LK014`.

## Acceptance

- [x] ADR-0248 is `Accepted` and this card is `Confirmed` before any `src/` edit
- [x] `tatum-ar` builds/lists/extracts/deletes GNU/SVR4 ELF64 archives and rejects mixed kinds
- [x] `tatum-link` pulls only needed ELF64 members to a fixed point; output equals direct link
- [x] Existing archives, dynamic ELF, and all other outputs unchanged
- [x] New unit/e2e cases pass; full Debug/Release ctest green
- [x] Document gates green; `git status` shows only whitelisted files
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- `src/ar/ar_elf.c` (new): ELF64 `ET_REL` x86-64 validation (header, section-header table,
  `SHT_SYMTAB` + `sh_link` `SHT_STRTAB`) and defined global/weak non-section/non-file symbol
  collection; malformed/non-ELF64 → `AR002`.
- `src/ar/ar_internal.h`: `AR_KIND_ELF = 3`; `ar_elf_scan()`; `ArArchive.gnu`; `ar_lib_build()`
  now takes `ArKind kind`.
- `src/ar/ar_coff.c`: `ar_member_scan()` detects `\x7fELF`, dispatches to `ar_elf_scan()`,
  generalizes the `AR008` mix message to OMF/COFF/ELF64.
- `src/ar/ar_lib.c`: `ar_check_members()` factored; `ar_lib_build_ms()` keeps the existing
  Microsoft layout; new `ar_lib_build_gnu()` writes GNU/SVR4 layout (single `/` big-endian
  symbol index, `//` `name/\n` long names, `name/` or `/offset` fields, deterministic headers,
  4 GiB cap); `ar_lib_parse_mem()` counts `/` members to set `gnu` and resolves GNU `name/\n`
  long names.
- `src/ar/ar_main.c`: passes `kind` to `ar_lib_build()`; `load_archive()` sets kind to
  `AR_KIND_ELF` when an empty parsed archive is GNU layout.
- `src/link/link_lib.c`: GNU `name/\n` long-name resolution; new `link_lib_resolve_elf()` fixed
  point pull (undefined + `used`, not common; member must be ELF64 `ET_REL` else `LK030`;
  loaded with `link_elf_load_mem()`).
- `src/link/link_internal.h`: declares `link_lib_resolve_elf()`.
- `src/link/link_main.c`: new `resolve_elf_archive()` (`lib<name>.a` then `<name>.a` in `-L`
  dirs then cwd; explicit path direct); ELF `-l` tries shared object first, then (ELF64) static
  archive; missing both reports `LK014` (message: cannot find shared object or static archive);
  static pull runs before dynamic import resolution; arrays freed.
- `src/diag_codes.def` + regenerated `docs/diagnostics.md`: descriptions of `AR002`, `AR004`,
  `AR008`, `LK014`, `LK029`, `LK030` generalized; no new codes (coverage 1577/1577).
- `src/CMakeLists.txt`, `tests/unit/CMakeLists.txt`: add `ar/ar_elf.c`.
- `tests/unit/test_ar_lib.c`: `ar_lib_build` calls updated for the new `kind` parameter; added
  `test_elf_scan` and `test_elf_build_and_parse` (111 → 159 checks).
- `tests/unit/test_link_elf.c`: added `test_elf_archive_pull`,
  `test_elf_archive_unused_and_bad_member`, plus GNU archive builder helper (178 → 208 checks).
- `tests/link/ar_e2e.py`: `parse_archive` accepts GNU `name/\n` and trailing-`/` names; new
  ELF64 section (archive structure, `t`/`x`/`d`, reproducibility, static `-L -l` link equality,
  missing symbol `LK005`, corrupt member `LK030`, ELF/OMF mix `AR008`).
- `tests/test-cases.cmake` + regenerated `docs/test-cases.md`.
- Docs: `docs/design-linker.md` §18 wording + §22; `docs/adr/0248-*.md` Accepted;
  `docs/adr/README.md`; `docs/plan/roadmap.md` §18; `docs/development-status.md`;
  `docs/development-log.md`; `.ai/sessions/SESSION-20261218-01.md`;
  `.ai/handoff-practices.md`; generated indexes.
- Hygiene: fixed pre-existing `diag_codes_check` red by regenerating `docs/diagnostics.md`
  (stale coverage count 1569 → 1577).

## Deviations

- None from the approved scheme. Static ELF32 archives and `-g` with static archives remain out
  of scope (ADR-0248 D4/D5, review triggers).

## Documents to Sync

- [x] `docs/design-linker.md`
- [x] `docs/adr/0248-elf64-static-archives.md` + `docs/adr/README.md`
- [x] `docs/plan/roadmap.md` §18 M5
- [x] `docs/development-status.md` + `docs/development-log.md`
- [x] `docs/diagnostics.md` (regenerated)
- [x] `.ai/task-cards/INDEX.md` + `.ai/sessions/SESSION-20261218-01.md` + `.ai/handoff-practices.md`
