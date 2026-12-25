---
card_id: TC-426
title: Add COFF object inspection to tatum-nm
level: L2
status: Done
owner: funnyddq
created: 2026-12-25
related_adr: [ADR-0265]
related_task: []
related_inv: [INV-05, INV-06, INV-07, INV-08]
---

# TC-426 Add COFF object inspection

## Goal and basis

Extend the read-only inspector to standard i386 and AMD64 COFF objects under
the proposed contract in ADR-0265. ADR-0262 D2 reserves COFF for a later phase.
This is L2 because accepted inputs and CLI output extend the public contract.
Implementation requires owner acceptance of ADR-0265 and confirmation of this
card.

## Design proposal

1. **Change points and files**
   - src/nm/nm_coff.c reads original COFF records and section flags with bounds
     checks and produces a symbol view.
   - src/nm/nm_elf.c and src/nm/nm_internal.h share rendering and filtering while
     preserving ELF loading.
   - src/nm/nm_archive.c dispatches standalone COFF objects and preserves
     existing archive handling.
   - src/CMakeLists.txt adds the reader to the nm target.
   - tests/nm/nm_e2e.py adds COFF fixtures and contract checks.
   - Sync the CLI reference, object design, status, log, handoff and indexes.
2. **Approach** Read standard COFF headers, section records and symbol records
   directly. Reuse objfmt little-endian primitives and share bounded COFF name
   decoding with the linker if extraction preserves linker behavior. Preserve
   original local names and validate auxiliary counts. Classify symbols by
   section flags and storage class following ADR-0265. Do not process relocations
   or modify inputs.
3. **Compatibility** Existing ELF and archive output and options stay unchanged.
   COFF adds a public input and output contract. No new flags or generated formats.
4. **Rejected alternative** The linker's merged image renames locals and coalesces
   sections, so it cannot preserve the original listing.
5. **Verification** Extend nm_e2e with independently constructed COFF records
   and expected rows, covering both widths, long names, filters, common and
   weak symbols, malformed tables and unsupported inputs. Run full Debug and
   Release CTest, formatting and documentation checks.

## Files allowed to change

- src/nm/nm_coff.c, src/nm/nm_elf.c, src/nm/nm_internal.h, src/nm/nm_archive.c
- src/link/link_coff.c and src/objfmt/objfmt.h, src/objfmt/objfmt.c only if
  needed for shared bounded COFF name decoding
- src/CMakeLists.txt, tests/nm/nm_e2e.py
- docs/reference/tatum-nm.md, docs/design-object-files.md
- docs/diagnostics.md through tests/gen_diag_codes.py and
  tests/zh_hans_mirror_baseline.txt if needed for version parity
- src/diag_codes.def and the generated src/diag_codes_table.h for the approved
  NM003 description update
- docs/development-status.md, docs/development-log.md, this card,
  ADR-0265 and docs/adr/README.md
- .ai/sessions/, .ai/task-cards/INDEX.md and .ai/handoff-practices.md

## Explicitly forbidden

- Changes to ELF listing semantics, archive support or existing CLI options.
- Hand editing generated artifacts or weakening existing tests.

## Test plan

Add failing nm_e2e assertions before implementation. Record the command and
failure count, then the passing command and counts. Check malformed symbol
counts and string offsets, unsupported input and mixed input exit behavior.

## Acceptance

- [x] Owner accepts ADR-0265 and confirms this card.
- [x] New tests fail before implementation and pass afterward.
- [x] Full Debug and Release suites and CLI contract checks pass.
- [x] Documentation, formatting and generated artifact gates pass.

## Actual changes and deviations

Owner accepted ADR-0265 and confirmed this card. The red command
`python tests/nm/nm_e2e.py --tatum build/debug/bin/tatum.exe --nm build/debug/bin/tatum-nm.exe`
failed at the first i386 fixture with NM003 (one failing test invocation).

The same command passed after implementation. Windows Debug and Release each
ran 329 CTest cases with zero failures and two expected skips. Tests also
assemble real Win32 and Win64 objects and check their original names.

The owner approved adding src/diag_codes.def to the whitelist. The NM003
description now covers COFF as well as ELF. The diagnostic artifacts were
regenerated. The diagnostic code and runtime messages stayed unchanged.
