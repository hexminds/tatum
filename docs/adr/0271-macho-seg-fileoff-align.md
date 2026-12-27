---
title: "Align Mach-O LC_SEGMENT[_64].fileoff to maximum section alignment"
adr_id: ADR-0271
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0271 Align Mach-O `LC_SEGMENT[_64].fileoff` to maximum section alignment

## Context

`macho_write()` (`src/lang_obj_macho.c`) writes a single unnamed `LC_SEGMENT[_64]` covering the whole `MH_OBJECT` file (ADR-0047 D3, ADR-0048 D7). Currently:

- `fileoff = hdr_len + sizeofcmds` (32 + load commands, or 28 + load commands for 32-bit);
- `filesize = foff - (hdr_len + sizeofcmds)`, where `foff` starts at `hdr_len + sizeofcmds` and each section is aligned up by its `align`;
- `vmsize = addr`, where `addr` starts at 0 and each section is aligned up by the same `align`.

When `hdr_len + sizeofcmds` is not a multiple of the maximum section `align`, the leading alignment gap is added to `filesize` but not to `vmsize`, yielding `filesize > vmsize`. On macOS 11.7.11 / AppleClang 11.0.3 this is rejected by `otool` (`filesize field in LC_SEGMENT_64 greater than vmsize field`) and `ld -r`. Even a minimal `nop` source under `-f macho64` produces `vmsize = 1`, `filesize = 9`; `-f macho32` shows the same defect (previously recorded as BUG-027 on the pre-rebase line). It also breaks the intended segment mapping invariant `sec_addr[i] == sec_off[i] - segment.fileoff`.

## Decision

1. Compute `max_align = max(1, align of every emitted section)` before laying out the file.
2. Compute `seg_fileoff = align_up(hdr_len + sizeofcmds, max_align)`.
3. Use `seg_fileoff` both as the segment command's `fileoff` and as the starting value of `foff` for section offsets; write `filesize = foff - seg_fileoff`.
4. Keep `vmsize = addr` and all section `addr` values unchanged.
5. One implementation in `macho_write()` covers both `macho64` and `macho32`.

This makes `filesize <= vmsize` hold for every input and restores `sec_addr[i] == sec_off[i] - fileoff` (for sources without a preceding ZEROFILL section).

This decision revises ADR-0047 D3 (`fileoff` and `filesize` wording) and refines ADR-0048 D7.

## Alternatives considered

- **`vmsize = max(addr, filesize)`, leaving `fileoff` unchanged**: suppresses the `otool`/`ld64` error with the smallest edit, but `sec_addr[i]` still differs from `sec_off[i] - fileoff` by the leading padding, so the segment's virtual-to-file mapping remains self-inconsistent. Rejected.
- **Remove section alignment (NASM's `align = 0` policy)**: would reduce all four fields but changes the documented "real alignment + zero padding" policy (ADR-0047 D3) and worsens linker friendliness. Rejected.

## Compatibility and impact

- Section contents, symbol tables, relocation entries and CLI behavior are unchanged. Only `LC_SEGMENT[_64].fileoff`, `filesize` and each section's `offset` change when `hdr_len + sizeofcmds` is not already `max_align`-aligned.
- Affected tests: `tests/unit/test_lang_obj.c` segment-field assertions (`test_macho64_writer_*`, `test_macho32_writer_*`), `macho64_struct`, `macho32_struct` and any golden comparing raw Mach-O object offsets. Test updates assert the invariant rather than masking it.
- Cross-platform byte identity (INV-08) is preserved: the formula depends only on header/command sizes and section alignments, identical on Windows/Linux/macOS.

## Verification

- TDD: add `macho_segment_invariants()` asserting `filesize <= vmsize` and `sec_off[i] - fileoff == sec_addr[i]` for minimal and full-chain `macho64`/`macho32` objects; red phase must fail on the current writer, green phase must pass.
- macOS real host: `otool -tv`, `otool -l` and `ld -arch x86_64 -r` / `ld -arch i386 -r` accept minimal and full objects; `clang` links and runs a `macho64` hello object.
- Full Debug and Release Ninja builds with zero warnings, complete `ctest`, and `python tools/verify.py --docs-only` all green.
