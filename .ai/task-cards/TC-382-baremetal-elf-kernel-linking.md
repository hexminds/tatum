---
card_id: TC-382
title: Bare-metal ELF kernel linking — address overflow guard and `--lma-base` VMA/LMA split
level: L2
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0220, ADR-0222, ADR-0240]
related_task: [P26-M1]
related_inv: [INV-01, INV-07]
---

# TC-382: Bare-metal ELF kernel linking — address overflow guard and `--lma-base` VMA/LMA split

## Goal

Make `tatum-link` usable for bare-metal / high-half ELF kernel images:

1. A base whose `image_base + image_end` exceeds the ELF width is rejected with `LK008` instead of
   silently wrapping a `PT_LOAD` `p_vaddr` to 0.
2. A new `--lma-base <address>` option (ELF static output only) writes `p_paddr = lma_base +
   offset` for every `PT_LOAD` segment while `p_vaddr` stays `image_base + offset`, so a
   bootloader can load the file at physical memory while the kernel runs at its high-half VMA.
3. High-half `--image-base` (already working) is locked by regression tests.

## Basis

- Downstream request: `matum/documents/plan/roadmap.md` T-19 ② ("high-half/bare-metal base,
  VMA/LMA separation or light linker script, standard elf64 kernel linking").
- Audit probes (2026-12-17, Release build):
  - `tatum --syntax=nasm -f elf64` + `tatum-link --image-base 0xFFFFFFFF80100000 -e _start`
    yields `e_entry=0xFFFFFFFF801000f0`, `PT_LOAD p_vaddr=0xFFFFFFFF80100000`, high-half
    `sh_addr`, no `PT_INTERP`/`PT_DYNAMIC`.
  - `--image-base 0xFFFFFFFFFFFFF000` with `.data` links rc 0 but writes the second `PT_LOAD`
    with `p_vaddr = 0` (`image_base + rw_start` wrapped).
  - Every `p_paddr` equals `p_vaddr` (`src/link/link_elf_out.c` `put_ph`), so VMA and LMA cannot
    differ.
- Existing code: `src/link/link_elf_out.c` `set_section_offsets` / `link_elf_layout` / `put_ph` /
  `link_elf_build`; `src/link/link_main.c` option parsing and per-format validation.

## Change Level and Rationale

L2: new public CLI option (`--lma-base`) and changed address-overflow behaviour in ELF output.
ADR-0240 required and must be Accepted before coding.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/link/link_internal.h`: add `uint64_t lma_base; bool has_lma;` to `LinkImage`.
- `src/link/link_merge.c`: `link_image_init()` sets `lma_base = image_base`, `has_lma = false`.
- `src/link/link_elf_out.c`: in `link_elf_layout()` reject `image_base + image_end` (and, with
  `has_lma`, `lma_base + image_end`) exceeding the width limit (32-bit `0xFFFFFFFF`, 64-bit
  `UINT64_MAX`) with `LK008`; in `link_elf_build()` write `p_paddr = (has_lma ? lma_base :
  image_base) + offset` for `PT_LOAD` program headers (RX offset 0 / RW offset `rw_start`), other
  headers unchanged.
- `src/link/link_main.c`: accept `--lma-base <address>` (`parse_u64`), validate ELF-only and
  static-only (`LK009`, exit 2), set the two `LinkImage` fields, extend `usage()`.
- `tests/unit/test_link_elf.c`: add `test_high_half_base`, `test_base_overflow`,
  `test_lma_split` (ELF64 + ELF32 coverage for overflow and LMA).
- `tests/link/elf64_e2e.py`: run the structural assertions on every host (move the `sys.platform`
  gate so only executing the produced binaries and the glibc dynamic part stay Linux-only); add
  CLI checks for high-half `--image-base`, `--lma-base` `p_paddr`, and `LK009` rejections
  (non-ELF / dynamic / bad number) plus the `LK008` wrap rejection.
- `tests/test-cases.cmake`: update the `elf64_e2e` description (structure on all hosts, runtime
  on Linux); regenerate `docs/test-cases.md`.
- Docs: `docs/design-linker.md` §11/§8, `docs/guide-user-manual.md` and
  `docs/zh-Hans/guide-user-manual.md` option table, `docs/adr/README.md` row, EN/ZH roadmap
  (new P26 phase), status, log; `docs/diagnostics.md` regenerated (new call sites reuse
  LK008/LK009).

### 2. Approach

- Overflow check is unsigned-safe: `limit - end < image_base` (no addition can wrap).
  `image_end` is `rw ? rw_mem_end : rx_end` from the existing `set_section_offsets()` outputs.
- `lma_base` defaults to `image_base` with `has_lma == false`, so outputs without the option are
  byte-identical to today.
- `put_ph` / `put_ph32` / `put_ph_any` gain an explicit `paddr` argument; only `PT_LOAD` call
  sites pass the LMA, all others pass the same value as before.
- CLI validation happens in the existing per-format validation block of `link_main.c`: reject
  `--lma-base` when `fmt != FMT_ELF` (message "--lma-base is only valid for ELF output") and
  when ELF has `-l` (`libs.n > 0`, message "--lma-base is only valid for static ELF output").
  Both exit 2 with `LK009`, matching `--subsystem`/`--dynamic-linker` convention.

### 3. Compatibility & Impact

- Existing outputs: unchanged when `--lma-base` is absent (`p_paddr = p_vaddr`, all ELF unit and
  E2E expectations hold).
- `--image-base` near the width limit: previously silently wrapped, now `LK008`. No test depended
  on the wrap.
- New CLI option; `--help` text extended. PE/Mach-O/OMF paths untouched (option rejected for
  them with `LK009`).
- No new diagnostic codes; `docs/diagnostics.md` call-site counts are regenerated.

### 4. Rejected Alternative

A linker script (`--script`/`-T`) was rejected for this batch: it needs a parser and input
section-name retention (ADR-0220 folds sections by flags), while the stated need is one VMA and
one LMA. Details in ADR-0240 §3.

### 5. Verification

1. Red phase (TDD): add `test_base_overflow` and `test_lma_split` to `test_link_elf.c` first;
   before the fix the overflow case links successfully (no `LK008`) and `p_paddr` equals
   `p_vaddr`. Record the failing output.
2. Expected values: ELF64 program header layout derived from `p_offset == offset` (file 0 / next
   0x1000 page) and the chosen bases (`image_base = 0xFFFFFFFF80100000`, `lma_base = 0x100000`):
   RX `p_vaddr=0xFFFFFFFF80100000`, `p_paddr=0x100000`; RW `p_vaddr=0xFFFFFFFF80101000`,
   `p_paddr=0x101000`; ELF32 equivalent with 32-bit bases.
3. Run `test_link_elf` (Debug/Release), `elf64_e2e` on Windows (structural + CLI checks), then
   full Debug/Release `ctest -E "^web_demo_smoke$"` plus all eight doc/data gates.

## Whitelist

- `src/link/link_internal.h`
- `src/link/link_merge.c`
- `src/link/link_elf_out.c`
- `src/link/link_main.c`
- `tests/unit/test_link_elf.c`
- `tests/link/elf64_e2e.py`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (regenerated)
- `docs/diagnostics.md` (regenerated)
- `docs/adr/0240-baremetal-elf-kernel-linking.md`
- `docs/adr/README.md`
- `docs/design-linker.md`
- `docs/guide-user-manual.md`
- `docs/zh-Hans/guide-user-manual.md`
- `docs/plan/roadmap.md`
- `docs/zh-Hans/plan/roadmap.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`
- `.ai/task-cards/TC-382-baremetal-elf-kernel-linking.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261217-05.md`
- `.ai/sessions/INDEX.md`
- `.ai/handoff-practices.md`

## Non-goals

- Linker script / custom section names / custom section ordering (P26-M2, ADR-0240 §5).
- Per-segment independent LMA, `--lma-base` for dynamic ELF or non-ELF formats.
- Changing the fixed R+X / R+W layout, `PT_GNU_STACK`, or entry handling.
- Changing PE, Mach-O, OMF paths or any assembler behavior.

## Test Plan

- Tests added/modified:
  - `tests/unit/test_link_elf.c`: `test_high_half_base` (green lockdown),
    `test_base_overflow` (ELF64 + ELF32 `LK008`), `test_lma_split` (ELF64 + ELF32 `p_paddr`).
  - `tests/link/elf64_e2e.py`: all-host structural section; new CLI checks.
- Red-phase command and expected failure:
  `build/bin/Debug/test_link_elf.exe` — `test_base_overflow` fails (link succeeds, no `LK008`);
  `test_lma_split` fails (`p_paddr` equals `p_vaddr`).
- Failure paths: base wrap 64-bit / 32-bit (`LK008`); `--lma-base` with PE/OMF (`LK009` exit 2);
  `--lma-base` with `-l` (`LK009` exit 2); invalid `--lma-base` value (`LK009` exit 2); LMA
  overflow (`LK008` exit 1).

## Acceptance

- [x] Red phase recorded (command + failure)
- [x] Green phase recorded (command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 row "CLI option / diagnostic" + "C source change":
      module tests + full Debug/Release ctest
- [x] Generated artifacts regenerated and `--check` passes
- [x] Controlled documents bumped once (`+0.1`)
- [x] Commit message has type prefix and number anchor (`91d4e7a`)
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/development-status.md` + `docs/zh-Hans/development-status.md`
- [x] `docs/development-log.md` + `docs/zh-Hans/development-log.md`
- [x] `docs/plan/roadmap.md` + `docs/zh-Hans/plan/roadmap.md` (new P26 phase)
- [x] `docs/adr/README.md` row; `docs/design-linker.md`; EN/ZH user manual option table
- [x] `.ai/handoff-practices.md` new practice (if any); session record

## Actual Changes & Deviations

- `src/link/link_internal.h`: `LinkImage` gained `uint64_t lma_base; bool has_lma;`.
- `src/link/link_merge.c`: `link_image_init()` sets `lma_base = image_base` (and `has_lma`
  defaults to `false`), so default output is byte-identical to before.
- `src/link/link_elf_out.c`:
  - `link_elf_layout()` rejects `image_base + image_end` and (when `has_lma`) `lma_base +
    image_end` overflow using unsigned-safe `base > limit - image_end`
    (`limit = bits == 32 ? 0xFFFFFFFF : UINT64_MAX`) with `LK008`.
  - `put_ph` / `put_ph32` / `put_ph_any` take an explicit `paddr`; `link_elf_build()` writes
    `PT_LOAD p_paddr = (has_lma ? lma_base : image_base) + offset` (offset 0 / `rw_start`);
    non-`PT_LOAD` headers keep `p_paddr = p_vaddr`.
- `src/link/link_main.c`: `--lma-base <address>` (`parse_u64`), rejected with `LK009` exit 2
  for non-ELF output, for ELF with `-l` (`libs.n > 0`), and for invalid values; `usage()`
  extended. Fix for base wrap in `link_elf_layout()` is the only change to existing behaviour.
- `tests/unit/test_link_elf.c`: added `add_data_section()`, `test_base_overflow()`,
  `test_lma_split()` (plus existing high-half lock); checks 78 → **117**.
  Red: `test_base_overflow` `4 of 78 checks failed` → `78 checks passed`;
  `test_lma_split` `8 of 117 checks failed` → `117 checks passed` (Debug and Release).
- `tests/link/elf64_e2e.py`: structural + CLI assertions moved out of the Linux gate (only
  execution and glibc `-l c` stay Linux-only); added high-half default `p_paddr`, `--lma-base`
  split, wrap/LMA `LK008`, invalid/`-l`/PE `LK009`. Windows run: `elf64_e2e: PASS`.
- `tests/test-cases.cmake` updated; `docs/test-cases.md` regenerated (310 cases).
- `docs/diagnostics.md` + `src/diag_codes_table.h` regenerated: 568 codes, call sites 1501 →
  **1506** (100%).
- Docs: `docs/design-linker.md` 0.18 → 0.19 (§11 bare-metal paragraph, §8 known limitation);
  EN/ZH user manual 0.47 → 0.48 (`--lma-base` row, `--image-base` overflow note);
  `docs/adr/README.md` 1.203 → 1.204 (ADR-0240 row); EN/ZH roadmap 0.177 → 0.178 (P26 phase
  M1 complete, M2 not started); EN/ZH status 2.264 → 2.265 (ZH snapshot 24,449 B ≤ 24 KB);
  EN/ZH dev log 0.453 → 0.454; `.ai/handoff-practices.md` §5 bullet added; session
  `SESSION-20261217-05.md`.
- Deviations: none from the approved design. During implementation an unused `find_sec()`
  helper was added by mistake and removed before final build; the first roadmap edit said
  `ctest 309/309` and was corrected to `-E "^web_demo_smoke$" 308/308` (the registered count
  stays 309 including `web_demo_smoke`).
