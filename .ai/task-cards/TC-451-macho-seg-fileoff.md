---
card_id: TC-451
title: Align Mach-O LC_SEGMENT[_64].fileoff to maximum section alignment
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: [ADR-0271]
related_task: []
---

# TC-451 Align Mach-O `LC_SEGMENT[_64].fileoff` to maximum section alignment

## Goal
`tatum -f macho64` and `tatum -f macho32` emit valid Mach-O objects accepted by macOS `otool` and `ld64` for every source, eliminating the `filesize field in LC_SEGMENT[_64] greater than vmsize field` rejection.

## Basis
- Specification clause: INV-08 (cross-platform byte identity), `docs/operations.md` §1.3 (macOS).
- Design section: `docs/design-object-files.md` / ADR-0047 D3, ADR-0048 D7.
- ADR: ADR-0271 (must be Accepted before coding).
- Upstream plan item: macOS platform verification (NFR-01 OS dimension).

## Change Level and Rationale
L2: changes the on-disk object-file contract (`LC_SEGMENT[_64].fileoff`, `filesize`, section `offset`), requiring an Accepted ADR (ADR-0271) that revises ADR-0047 D3 and refines ADR-0048 D7.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_obj_macho.c`: compute `max_align` and `seg_fileoff`, use `seg_fileoff` as segment `fileoff` and `foff` start, `filesize = foff - seg_fileoff`.
   - `tests/unit/test_lang_obj.c`: add `macho_segment_invariants()` (`filesize <= vmsize` and `sec_off - fileoff == sec_addr`); update minimal/full-chain `fileoff`/`filesize` expectations for both bitnesses.
   - Controlled docs per ADR-0271: `docs/adr/0047-macho64-output.md` D3, `docs/adr/0048-32bit-object-formats.md` D7, `docs/adr/README.md` ADR-0271 entry.
2. **Approach**: `max_align = max(1, section alignments)`; `seg_fileoff = align_up(hdr_len + sizeofcmds, max_align)`; one shared `macho_write()` path for 64-bit and 32-bit; `vmsize = addr` unchanged.
3. **Compatibility and impact**: section bytes, symbols and relocations unchanged; only segment `fileoff`/`filesize` and section `offset` change when `hdr_len + sizeofcmds` is unaligned. Affected assertions are in `test_lang_obj` and any Mach-O structural comparison; no CLI or diagnostic change.
4. **Rejected alternatives and why**: `vmsize = max(addr, filesize)` hides the error but leaves `sec_addr != sec_off - fileoff` inconsistent (ADR-0271); dropping section alignment breaks ADR-0047 D3 policy.
5. **Verification method**: TDD red on current writer → green after change (`test_lang_obj`); macOS `otool -tv`, `otool -l`, `ld -arch x86_64 -r`, `ld -arch i386 -r`, and `clang` link+run of a `macho64` hello object; full Debug/Release ctest and `python tools/verify.py --docs-only`.

## Acceptance
- `test_lang_obj` passes all invariants for minimal and full-chain `macho64`/`macho32`.
- macOS `otool` and `ld -r` accept minimal `nop` objects for both formats; `clang` links and runs a `macho64` hello image.
- Full Debug/Release ctest and all seven doc gates green.

## TDD Evidence
- Red phase: with `macho_segment_invariants()` added and the writer unchanged, `test_lang_obj` failed 11 checks (minimal and full-chain `macho64`/`macho32`: `filesize > vmsize` and `sec_off - fileoff != sec_addr`); macOS `otool`/`ld -r` rejected minimal `nop` objects with `filesize field in LC_SEGMENT_64 greater than vmsize field`.
- Green phase: after `macho_write()` aligned `fileoff`, `test_lang_obj` reports **725 checks passed**; `otool -tv`, `otool -l`, `ld -arch x86_64 -r` and `ld -arch i386 -r` accept minimal/full objects; `clang` links and runs a `macho64` hello object; `macho64_struct`, `macho32_e2e` and full Debug/Release `ctest` pass.

## Files Allowed to Change
`src/lang_obj_macho.c`, `tests/unit/test_lang_obj.c`, and the controlled docs listed above plus `.ai/bug-log.md`, session handoff, status/log snapshot.

## Actual Changes / Deviations
- `src/lang_obj_macho.c`: `macho_write()` computes `max_align = max(1, section aligns)`, `seg_fileoff = align_up(hdr_len + sizeofcmds, max_align)`, uses it as segment `fileoff` and `foff` start, `filesize = foff - seg_fileoff`; `vmsize = addr` unchanged. Same path for 64-bit and 32-bit.
- `tests/unit/test_lang_obj.c`: added `macho_segment_invariants()` and updated minimal/full-chain `fileoff`/`filesize` expectations.
- Docs: ADR-0047 D3 and ADR-0048 D7 revision notes, `docs/adr/README.md` index, ADR-0271 (Accepted) and its zh-Hans mirror.
