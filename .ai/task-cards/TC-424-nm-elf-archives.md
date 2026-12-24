---
card_id: TC-424
title: Add ELF archive traversal to tatum-nm
level: L2
status: Done
owner: funnyddq
created: 2026-12-25
related_adr: [ADR-0263]
related_task: []
related_inv: [INV-07]
---

# TC-424 Add ELF archive traversal to tatum-nm

## Goal and basis

Complete ELF `.a` traversal using the proposed contract in ADR-0263. Existing
object-file flags remain available. New flags and other formats are out of scope.
L2 applies because archive headers and errors extend the CLI output contract.

## Design proposal

1. **Files**
   - `src/nm/nm_main.c` and `nm_internal.h` dispatch object and archive inputs.
   - `src/nm/nm_elf.c` separate memory loading from symbol rendering, reusing
     `link_elf_load_mem` for archive members.
   - `src/nm/nm_archive.c` enumerate members using the existing archive reader.
   - `src/CMakeLists.txt` wire the required reader sources and dependencies.
   - `tests/nm/nm_e2e.py` and fixtures cover archive output and errors.
   - Synchronize the CLI reference, object design, requirements and traceability
     where applicable, status, log, handoff and generated indexes.
2. **Approach**
   Detect the archive magic before dispatch. Keep each member's image alive
   through rendering, then free it before visiting the next member. Apply filters
   and sorting per member. Use the header and error rules in ADR-0263.
3. **Compatibility**
   Existing `.o` output, flags and exit codes remain unchanged. Archive output
   is a new public contract. Existing Golden expectations remain intact.
4. **Rejected alternative**
   Extracting members to temporary files introduces filesystem side effects and
   complicates cleanup. Use the memory reader instead.
5. **Verification**
   Extend `nm_e2e` with known ELF fixtures and archive members, including long
   names, duplicate names across members, empty filters and malformed input.
   Derive expected symbol rows from the fixture symbols and header order from
   archive construction. Check stdout, stderr and exit codes. Run full Debug
   and Release CTest and the documentation gates.

## Allowed files

The source, tests and documentation described above, plus this card, ADR-0263,
the ADR index and generated artifacts required by the test registry.

## Acceptance

- [x] Owner confirms ADR-0263 and this card before implementation.
- [x] Archive tests fail before implementation and pass afterward.
- [x] Existing object output remains unchanged.
- [x] Full Debug and Release suites and document gates pass.
- [x] Documentation and handoff are synchronized.

## Actual changes and deviations

Owner confirmed ADR-0263 and the plan. The archive reader enumerates members in
memory, and the shared ELF renderer processes each member independently. Tests
cover long names, duplicate symbols, multiple inputs, empty archives and malformed
members. The initial archive test failed with NM003 before implementation.

The final suite exposed stale diagnostic call-site totals. The generated diagnostic
index was regenerated with the existing codes, and the mirror baseline records
the two changed English design documents.
