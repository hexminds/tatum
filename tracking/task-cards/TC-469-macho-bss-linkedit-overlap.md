---
card_id: TC-469
title: Fix Mach-O __LINKEDIT vmaddr overlap with __DATA when __bss zerofill is present
level: L0
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-28
related_fr: []
related_adr: []
related_task: [matum TC-0187 inbox handoff]
related_inv: [INV-01]
---

# TC-469 Fix Mach-O `__LINKEDIT` vmaddr overlap with `__DATA` when `__bss` zerofill is present

## Goal
After this card, a `tatum-link` Mach-O executable (64-bit and 32-bit) whose input has a non-empty
`.bss` places `__LINKEDIT.vmaddr` at `__DATA.vmaddr + __DATA.vmsize` (page-aligned, after the
zerofill bytes) while keeping `__LINKEDIT.fileoff` at `__DATA.fileoff + __DATA.filesize`; the
produced image loads and exits normally on macOS 11.7.11 instead of being killed by the kernel
(`SIGKILL`, exit 137).

## Basis
- Incoming handoff: `.ai/inbox/MATUM-TC0187-tatum-macho-bss-linkedit-overlap.md` (matum TC-0187,
  priority high, 2026-12-27), with a reproduced sample and `otool -l` output.
- Specification clause: INV-01 (specification, implementation and tests describe the same
  behavior); `docs/design-linker.md` §14 (fixed segment order `__PAGEZERO → __TEXT → __DATA →
  __LINKEDIT`, page-aligned virtual and file offsets) and §15 (32-bit shares the layout).
- Design section: `docs/design-linker.md` §14 "Mach-O 64 layout, binding and signing".
- ADR: none required — the fix restores the existing layout definition; no contract changes.
- Measured baseline (red phase): `build/release/bin/tatum --syntax=tatum -f macho64` +
  `tatum-link -e _start` on a `_start: syscall exit` source with `section .bss / buf: resb 100`
  emits `__DATA vmaddr 0x100001000 vmsize 0x1000 fileoff 4096 filesize 0`, `__LINKEDIT vmaddr
  0x100001000 vmsize 0x1000 fileoff 4096 filesize 320`; running the image returns 137.

## Change Level and Rationale
L0: fixes a defect against the existing Mach-O layout definition (non-overlapping segments).
No public API, CLI option, diagnostic code or generated-artifact contract changes; the emitted
bytes of Mach-O images with zerofill become valid instead of overlapping. No ADR required
(AGENTS.md §5).

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/link/link_macho_out.c`: add `linkedit_vm_off` to `MachLayout`; keep `linkedit_off` as
     the file offset; compute `linkedit_vm_off = has_data ? data_off + data_vmsize :
     text_vmsize`; emit `__LINKEDIT` with `image_base + linkedit_vm_off` as vmaddr and
     `linkedit_off` as fileoff; include `linkedit_vm_off` in the 32-bit overflow guard.
   - `tests/unit/test_link_macho.c`: extend `build_object()` with a `bss_size` parameter and add
     a zerofill layout assertion set in `test_link_static` (segment table of the built image:
     `__DATA.vmsize > __DATA.filesize`, `__LINKEDIT.vmaddr >= __DATA.vmaddr + __DATA.vmsize`,
     `__LINKEDIT.fileoff == __DATA.fileoff + __DATA.filesize`); add a pure-`__bss` layout case
     (`test_bss_only_layout`) for the `data_filesize == 0` branch.
   - `tests/link/macho64_e2e.py` and two new fixtures `tests/link/fixtures/macho64_static_bss.asm`
     (text + `.bss` 100 B) and `tests/link/fixtures/macho64_static_data_bss.asm` (text + `.data`
     8 B + `.bss` 5000 B): `check_common` asserts `__LINKEDIT.vmaddr >= __DATA.vmaddr +
     __DATA.vmsize` when `__DATA` exists and `__LINKEDIT.vmaddr >= __TEXT.vmaddr +
     __TEXT.vmsize`; both fixtures are built, structurally checked and (on macOS) run to exit 42.
   - `tests/test-cases.cmake`: extend the `macho64_e2e` and `test_link_macho` descriptions;
     regenerate `docs/test-cases.md` with `python tests/gen_test_docs.py`.
   - `docs/design-linker.md` §14: one bullet stating the separate file-offset and virtual-offset
     progression across a zerofill `__bss` (INV-01); version 0.29 → 0.30.
   - `docs/plan/p30-toolchain-maturity-plan.md`: no batch-number shift — this card takes the next
     free number `TC-469` beyond the plan's reserved range (`TC-455`–`TC-466`).
   - `docs/development-status.md`, `docs/development-log.md`, `.ai/bug-log.md`,
     `.ai/handoff-practices.md`, session handoff, card/session indexes.
2. **Approach**: `__LINKEDIT` already distinguishes a file offset (`linkedit_off`, consumed by
   `bind_off`, `sig_off`, `link_filesize` and the file-fill path) from a virtual address, but the
   segment command passed the same value to both fields. Splitting the value in `MachLayout`
   keeps every file-offset calculation untouched and only feeds `linkedit_vm_off` into the
   `__LINKEDIT` segment header. `data_vmsize` already includes zerofill bytes (computed from
   `vm`), so the virtual offset advances past `__bss`; `data_filesize` (from `data_file_end`)
   does not, so the file offset stays immediately after the last file-backed byte.
3. **Compatibility and impact**: images without `__bss` (or with zerofill fitting in the same
   page as the file-backed bytes, where `data_vmsize == data_filesize`) are byte-identical;
   images with `data_vmsize > data_filesize` get a different `__LINKEDIT.vmaddr` (the fix). The
   `LC_CODE_SIGNATURE` layout, page hashes, bind opcodes and `LC_MAIN` entry offset are
   unchanged. No ELF/COFF/OMF output is touched; 64-bit and 32-bit share the code path.
4. **Rejected alternatives and why**: (a) rounding `data_filesize` up to `data_vmsize` (write
   zero bytes for `__bss` into the file) would make `__LINKEDIT.fileoff` skip the zerofill and
   changes the file size/signature page set for every zerofill image, and contradicts
   `__bss`'s S_ZEROFILL definition; (b) shifting `data_vmsize` down to `data_filesize` would
   under-report memory for `__bss` and overlap `__bss` with `__LINKEDIT`. Both rejected.
5. **Verification method**: unit red/green in `test_link_macho` (expected values derived by hand
   from page alignment: text 0x1000, data at 0x1000, `__bss` 100 B → data_vmsize 0x1000,
   data_filesize 0 → `__LINKEDIT.vmaddr = base + 0x2000`, fileoff = base-independent 0x1000);
   e2e red/green in `macho64_e2e` (structure + macOS run exit 42); `otool -l` + direct execution
   of the matum probe on macOS 11.7.11; full Debug/Release `ctest`; `python tools/verify.py
   --docs-only`; `python tools/format.py --check`.

## Files Allowed to Change (whitelist)
- `src/link/link_macho_out.c`
- `tests/unit/test_link_macho.c`
- `tests/link/macho64_e2e.py`
- `tests/link/fixtures/macho64_static_bss.asm`
- `tests/link/fixtures/macho64_static_data_bss.asm`
- `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `docs/design-linker.md`
- `docs/plan/p30-toolchain-maturity-plan.md`
- `docs/development-status.md`, `docs/development-log.md`
- `.ai/bug-log.md`, `.ai/handoff-practices.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`, `.ai/sessions/SESSION-20261228-12.md`
- `.ai/inbox/` (delete the processed matum request), and the receipt file in
  `matum/.ai/inbox/` (read-only repo exception in AGENTS.md §6)

## Explicitly Forbidden
- No hand edits to generated artifacts (`docs/test-cases.md`, `.ai/*/INDEX.md` are regenerated).
- No test weakening: existing assertions and expected values stay; only additions.
- No changes to ELF/COFF/OMF layout paths or to the ad-hoc signature algorithm.
- No commit or push without explicit owner authorization (AGENTS.md §9).

## Test Plan (fill in before implementation)
- Tests added/modified: `test_link_macho` (`test_link_static` zerofill assertions +
  `test_bss_only_layout`), `macho64_e2e.py` (`check_common` segment invariants + two bss
  fixtures).
- Red-phase command and expected failure: `python tools/verify.py --only test_link_macho` and
  `python tools/verify.py --only macho64_e2e`; before the fix the unit segment assertions fail
  (`__LINKEDIT.vmaddr == __DATA.vmaddr` instead of `>= vmaddr + vmsize`) and `macho64_e2e`
  fails the same invariant plus the macOS run exits 137 instead of 42.
- Failure paths: no new diagnostics; overflow guard keeps `LK022` behavior.

## Acceptance
- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: relevant tests all green after implementation (record command + pass count)
- [ ] Full verification run per AGENTS.md §2.2 row "Core encoder/lexer/parser/executor code":
      failing test first + module tests + full Debug/Release ctest
- [ ] Generated artifacts regenerated and passing their check scripts (`gen_test_docs.py
      --check`, `gen_ai_index.py`)
- [ ] Controlled documents bumped once this round
- [ ] No new compiler warnings
- [ ] Commit message contains type prefix and card anchor (pending owner authorization)

## Documents to Sync
- [ ] `docs/design-linker.md` §14
- [ ] `docs/development-status.md` (snapshot), `docs/development-log.md` (chronicle entry)
- [ ] `.ai/bug-log.md` (BUG-074), `.ai/handoff-practices.md`, session handoff
- [ ] `docs/plan/p30-toolchain-maturity-plan.md` (no card-number shift needed)

## Actual Changes / Deviations (fill in when done)
- `src/link/link_macho_out.c`: `MachLayout` gains `linkedit_vm_off`; `compute_layout()` sets it to
  `has_data ? data_off + data_vmsize : text_vmsize` while `linkedit_off` stays the file offset;
  the `__LINKEDIT` segment command emits `image_base + linkedit_vm_off` as vmaddr and
  `linkedit_off` as fileoff; the 32-bit overflow guard also checks `linkedit_vm_off`.
- `tests/unit/test_link_macho.c`: added `find_segment`, `set_bss_size`, `build_bss_only_object`
  and `test_bss_layout` (the `__data` 5000 B `__bss` case plus the `__bss`-only case);
  `test_link_macho` now reports 132 checks (was 61). Red: 2 of 132 failed on the untouched
  writer (`link.vmaddr >= data.vmaddr + data.vmsize` in both cases).
- `tests/link/macho64_e2e.py`: `check_common` asserts `__LINKEDIT` vmaddr page alignment,
  non-overlap with `__TEXT`/`__DATA` vmsize and fileoff = `__DATA.fileoff + __DATA.filesize`;
  fixtures `macho64_static_bss.asm` and `macho64_static_data_bss.asm` added and run to exit 42
  on macOS. Red: `__LINKEDIT vmaddr overlaps __DATA`.
- `tests/test-cases.cmake`: `test_link_macho` (132 checks) and `macho64_e2e` descriptions
  updated; `docs/test-cases.md` regenerated (330 cases).
- `docs/design-linker.md` §14: zerofill layout bullet, version 0.29 → 0.30.
- `docs/plan/p30-toolchain-maturity-plan.md`: no batch-number shift — this card uses `TC-469`
  (next free number beyond the plan's reserved `TC-455`–`TC-466` range); version 0.4 unchanged.
- `docs/development-status.md` (v2.348), `docs/development-log.md` (v0.530), `.ai/bug-log.md`
  (BUG-074), `.ai/handoff-practices.md`, handoff `SESSION-20261228-12.md`, indexes regenerated.
- Deviations: (1) this card uses `TC-469`, a number beyond the plan's reserved `TC-455`–`TC-466`
  range (the plan's reserved numbers had been taken by later batches by the time this fix
  landed); (2) the 32-bit Mach-O path is covered only by
  the shared code path and the existing `macho32_e2e` structural check — no 32-bit `__bss`
  fixture was added; (3) local host `nasm` is 2.15.05, so the NASM differential tests require
  `NASM_EXE=/tmp/tatum_nasm302/install/bin/nasm` (3.02) to pass.
