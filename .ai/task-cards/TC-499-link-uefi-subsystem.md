---
card_id: TC-499
title: "PE UEFI subsystem values for tatum-link --subsystem (ADR-0299)"
status: Done
level: L2
owner: funnyddq
created: 2026-12-30
related_adr: [ADR-0299, ADR-0219, ADR-0280]
related_task: [matum-NP07]
related_inv: [INV-01, INV-07]
---

# TC-499 — PE UEFI subsystem values for `tatum-link --subsystem` (`ADR-0299`)

## Goal

Let `tatum-link --subsystem` accept the PE UEFI subsystem names `efi_application` (10),
`efi_boot_service_driver` (11) and `efi_runtime_driver` (12), so `matum` NP-07 can link
AMD64 COFF objects into a zero-host-dependency PE32+ `.efi` image with
`--subsystem efi_application -e EfiMain` and no `-l` libraries. `--help` and the linker
manuals list the new names; unknown names keep reporting `LK009` with exit code 2.

## Basis

- Handoff `MATUM-NP07-pe-uefi-subsystem` (`.ai/inbox/`, matum `ADR-0031` / NP-07): needs
  `Subsystem = 10` (`IMAGE_SUBSYSTEM_EFI_APPLICATION`), currently rejected as
  `LK009: unknown subsystem 'efi_application'`.
- Microsoft PE Format, Optional Header "Windows-Specific Fields": subsystem 10/11/12 are
  the EFI application / boot-service driver / runtime driver values; UEFI Specification
  §4.1 requires PE32+ with one of them for x64 UEFI images.
- Current code: `src/link/link_main.c:573-582` maps only `console` → 3 and `windows` → 2 and
  rejects the rest with `LK009`; `link_pe_build` already writes the parameterized
  `Subsystem` field (`src/link/link_pe.c:575`, `:593`). `--reloc` (ADR-0280 D2) already
  builds a `.reloc` table from `ADDR64` (`DIR64`) and clears RELOCS_STRIPPED.
- Invariants: INV-01 (spec / implementation / test agreement), INV-07 (CLI option names and
  exit codes are public contract).

## Change Level and Rationale

**L2** (ADR required, provided as `ADR-0299`): the `--subsystem` argument vocabulary is part
of the `tatum-link` CLI contract (AGENTS.md §4 red zone: public CLI contract changes need
confirmation before implementation). `ADR-0299` is
`Accepted` and this card is `Confirmed` (owner approved via AskUserQuestion "批准并落地" on
2026-12-30).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/adr/0299-pe-uefi-subsystem.md`, `docs/adr/README.md`: new ADR (D1 name table,
     D2 help/manual sync, D3 `--reloc` stays orthogonal, D4 out of scope) and index row
     (`1.282` → `1.283`).
   - `src/link/link_main.c`: replace the two-branch `--subsystem` if-chain with one static
     `{name, value}` table covering `console` (3), `windows` (2), `efi_application` (10),
     `efi_boot_service_driver` (11), `efi_runtime_driver` (12); unknown names keep the same
     `LK009` error and exit 2; extend the `usage()` `--subsystem` line with the new names.
   - `src/link/link_internal.h`: update the `link_pe_build` comment (`subsystem` values
     2, 3, 10–12).
   - `tests/link/uefi_e2e.py`: new host-independent e2e script (assemble `win64` COFF with
     `tatum -f win64`, link, parse PE headers; no execution assertions).
   - `tests/CMakeLists.txt`, `tests/test-cases.cmake`: register `uefi_e2e` with a
     `tatum_case_descr()` entry; regenerate `docs/test-cases.md` via `tests/gen_test_docs.py`.
   - `docs/reference/tatum-link.md` (§1 table, §3.3, examples), `docs/keywords.md` §7.4,
     `docs/guide-user-manual.md` §11.4 table, `docs/learn/05-toolchain.md` §5.2 help snippet,
     `docs/reference/toolchain-capabilities.md` §5.2, `docs/design-linker.md` §4,
     `docs/traceability.md` FR-104 test list: state the five names and the `--reloc` note.
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerate via
     `python tools/gen_ai_index.py` at close-out.
2. **Approach**: a module-local `static const struct { const char *name; uint16_t code; }`
   table in `link_main.c` is searched by `strcmp`; on a hit `o->subsystem = code`, on a miss
   the existing `LK009` diagnostic fires. `link_pe_build` is untouched; PE32 and PE32+ both
   accept the names. `--reloc` stays an explicit flag (no implicit enablement).
3. **Compatibility and impact**:
   - Existing outputs are byte-identical: `console` still maps to 3 (default), `windows` to
     2; no default, image base, relocation policy or diagnostic change. Only `--subsystem`
     arguments that previously failed with `LK009` now succeed for the three new names, and
     the `--help` text gains lines.
   - The zero-import PE32+ path (no `-l`) already writes no `.idata` and zero import/IAT
     data-directory entries; the new test locks that behavior so it cannot regress.
4. **Rejected alternatives and why**:
   - *Only `efi_application`*: the PE spec defines 10/11/12 as one family; one table entry
     each, avoiding a second CLI-contract ADR later.
   - *Numeric `--subsystem 10`*: the option is name-based; bare numbers accept undefined
     values and turn typos into valid headers.
   - *Imply `--reloc` for EFI subsystems*: hidden per-subsystem behavior change; explicit
     `--reloc` keeps one uniform PE rule (ADR-0280 D2) and is documented for UEFI images.
   - *EFI-specific default image base*: UEFI does not mandate a preferred `ImageBase`;
     `--image-base` already overrides the default.
5. **Verification method**:
   - `tests/link/uefi_e2e.py` (CTest `uefi_e2e`): expected values from the PE Format spec
     (subsystem 10/11/12, `Characteristics` `0x0023`/`0x0022`, data directory indices 1/5/12)
     and hand-computed fixture bytes (`mov rax, imm64; ret`); assertions as in ADR-0299 §5.
   - Red phase: register the test and run `python tools/verify.py --only uefi_e2e` before the
     `link_main.c` edit — fails on `LK009` / exit 2 for `efi_application`.
   - Green: same command passes; then full `python tools/verify.py --force`.

## Files Allowed to Change (whitelist)

- `docs/adr/0299-pe-uefi-subsystem.md`
- `docs/adr/README.md`
- `src/link/link_main.c`
- `src/link/link_internal.h`
- `tests/link/uefi_e2e.py`
- `tests/CMakeLists.txt`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated)
- `docs/reference/tatum-link.md`
- `docs/keywords.md`
- `docs/guide-user-manual.md`
- `docs/learn/05-toolchain.md`
- `docs/reference/toolchain-capabilities.md`
- `docs/design-linker.md`
- `docs/traceability.md`
- `.ai/task-cards/TC-499-link-uefi-subsystem.md`
- `.ai/sessions/SESSION-20261230-40.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`
- `.ai/inbox/MATUM-NP07-pe-uefi-subsystem.md` (delete after completion)
- `matum/.ai/inbox/` receipt note (new file only, other repo read-only otherwise)

## Explicitly Forbidden

- Changing `src/link/link_pe.c`, `link_import.c`, `link_coff.c` or relocation behavior.
- Changing the default subsystem, default image base, or any diagnostic code/message other
  than the existing `LK009` path.
- Supporting numeric `--subsystem` values, `.efi` suffix inference or UEFI import libraries.
- Editing any Accepted ADR in place, or hand-editing `docs/test-cases.md`.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: new `tests/link/uefi_e2e.py` registered as CTest `uefi_e2e` in
  `tests/CMakeLists.txt` with a `tatum_case_descr()` entry in `tests/test-cases.cmake`.
- Red-phase command and expected failure: `python tools/verify.py --only uefi_e2e` — the
  `efi_application` link fails with exit code 2 / `LK009: unknown subsystem
  'efi_application'`.
- Failure paths: unknown subsystem name (`efi_unknown`) reports `LK009` exit 2;
  `--subsystem efi_application` with an ELF64 input reports `LK009` exit 2; default stays
  3 and `windows` stays 2.

## Acceptance

- [x] `ADR-0299` Accepted and card promoted to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4 / §5).
- [x] Red phase: `tests/link/uefi_e2e.py --tatum build/debug/bin/tatum.exe --link build/debug/bin/tatum-link.exe` failed at `efi_application` with exit code 2 and `LK009: unknown subsystem 'efi_application'` (1 assertion failure, first subsystem case).
- [x] Green phase: same script after the `link_main.c` table change printed `uefi_e2e: PASS` (rc 0); CTest `uefi_e2e` passed in Debug and Release.
- [x] Full verification per `AGENTS.md` §2.2 (CLI option row: success/failure paths, rc/stderr contract, doc sync): `python tools/verify.py --force` passed 8/8 docs gates + Debug **345/345**; `python tools/build.py -c release -j 4 --test` passed Release **345/345** (2 host-conditional skips: `elf32_e2e`, `macho64_e2e`).
- [x] Generated artifacts regenerated and passing their check scripts (`docs/test-cases.md` via `tools/gen_test_docs.py`, 346 cases; `.ai` indexes via `gen_ai_index.py`).
- [x] Controlled documents bumped once this round: `docs/adr/README.md` 1.282→1.283, `docs/reference/tatum-link.md` 0.6→0.7, `docs/keywords.md` 0.41→0.42, `docs/guide-user-manual.md` 0.61→0.62, `docs/learn/05-toolchain.md` 0.1→0.2, `docs/reference/toolchain-capabilities.md` 0.4→0.5, `docs/design-linker.md` 0.35→0.36, `docs/traceability.md` 0.85→0.86 (+ matching `docs/zh-Hans/` mirrors).
- [x] Commit message contains a type prefix and a number anchor: committed as `ab658883` (`feat(link): TC-499 add PE UEFI subsystem values to tatum-link --subsystem`).
- [x] No new compiler warnings from touched files (pre-existing C4244 warnings in untouched `src/link/link_script.c` appear on clean rebuilds).
- [x] Handoff receipt written to `matum/.ai/inbox/` and incoming note removed from `.ai/inbox/`.

## Documents to Sync

- [x] `docs/reference/tatum-link.md` (§1, §3.3, examples) and `docs/zh-Hans/reference/tatum-link.md`
- [x] `docs/keywords.md` §7.4, `docs/guide-user-manual.md` §11.4, `docs/learn/05-toolchain.md` §5.2, `docs/reference/toolchain-capabilities.md` §5.2 (+ zh-Hans mirrors)
- [x] `docs/design-linker.md` §4, `docs/traceability.md` FR-104 (+ zh-Hans mirrors)
- [x] `docs/adr/README.md` + `docs/adr/0299-pe-uefi-subsystem.md`
- [x] `docs/test-cases.md` (regenerated)
- [x] `.ai/STATUS.md` + indexes regenerated (`gen_ai_index.py`); `development-status.md` only at milestone transitions
- [x] `docs/development-log.md` not updated (daily L2 task; milestone snapshot untouched)

## Actual Changes / Deviations (fill in when done)

- `docs/adr/0299-pe-uefi-subsystem.md`: new Accepted ADR (D1 five-name table, D2 help/manual
  sync, D3 `--reloc` stays orthogonal, D4 out of scope); `docs/adr/README.md` 1.282 → 1.283
  with index row status `Accepted`.
- `src/link/link_main.c`: `--subsystem` parsing replaced by one static `{name, code}` table
  (`console` 3 / `windows` 2 / `efi_application` 10 / `efi_boot_service_driver` 11 /
  `efi_runtime_driver` 12); unknown names keep `LK009` and exit 2; `usage()` lists the new
  names on two lines. `src/link/link_internal.h`: `link_pe_build` comment updated.
- `tests/link/uefi_e2e.py`: new host-independent e2e (assembled `win64` COFF, no `-l`; PE32+
  header fields, zero import/IAT dirs, no `.idata`/`.reloc`, RELOCS_STRIPPED, `.text`
  `48 B8 imm64 C3` bytes; legacy `console`/`windows`/default; `--reloc` DIR64 block
  `001000000c00000002a00000`; negatives `efi_unknown` and ELF64 + `efi_application` → `LK009`
  exit 2). Registered in `tests/CMakeLists.txt` and `tests/test-cases.cmake`; `docs/test-cases.md`
  regenerated (346 cases).
- Docs: `docs/reference/tatum-link.md` 0.6→0.7, `docs/keywords.md` 0.41→0.42,
  `docs/guide-user-manual.md` 0.61→0.62, `docs/learn/05-toolchain.md` 0.1→0.2,
  `docs/reference/toolchain-capabilities.md` 0.4→0.5, `docs/design-linker.md` 0.35→0.36,
  `docs/traceability.md` 0.85→0.86; the seven `docs/zh-Hans/` mirrors updated in step and
  aligned to the same version/date.
- `.ai/handoff-practices.md`: added one §5 bullet on the `--subsystem` name table, zero-import
  PE path and `--reloc` orthogonality; `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md` regenerated; handoff written to `.ai/sessions/SESSION-20261230-40.md`.
- Handoff protocol: incoming `.ai/inbox/MATUM-NP07-pe-uefi-subsystem.md` deleted; receipt note
  added to `matum/.ai/inbox/` (matum otherwise untouched).
- Verification: red phase `tests/link/uefi_e2e.py` failed at `efi_application` (rc 2, `LK009`);
  green phase same script `uefi_e2e: PASS`; `python tools/verify.py --force` 8/8 docs gates and
  Debug 345/345; `python tools/build.py -c release -j 4 --test` Release 345/345 (2 host
  skips). Pre-existing C4244 warnings in untouched `src/link/link_script.c` appear during
  clean rebuilds (flagged by MSVC 14.52), not introduced by this card.
- Deviations from the design proposal: none. Committed as `ab658883`; receipt added to
  `matum/.ai/inbox/TATUM-TC-499-pe-uefi-subsystem-receipt.md` and the incoming note deleted.
