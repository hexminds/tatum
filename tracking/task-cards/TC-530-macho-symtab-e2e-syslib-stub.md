---
card_id: TC-530
title: "Fix macho_symtab_e2e on non-macOS hosts by synthesizing a minimal libSystem.B.tbd stub"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-105]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0307]
related_bugs: []
whitelist:
  - tests/link/macho_symtab_e2e.py
  - tracking/task-cards/INDEX.md
  - .ai/sessions/SESSION-20270102-07.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-530 Fix `macho_symtab_e2e` on Non-macOS Hosts (libSystem TAPI Stub)

## Goal

`tests/link/macho_symtab_e2e.py` passes its dynamic `-l system` structural assertions on
Windows/Linux (no `/usr/lib/libSystem.B.dylib` and no SDK `libSystem.B.tbd`) instead of
failing `dynamic link -g failed: system: error[LK019]: cannot find dynamic library`.
macOS behavior is unchanged (the real dylib / SDK stub is searched before `-L`).

## Basis

- Specification clause: `docs/charter.md` §5 INV-01 / INV-08; `docs/operations.md` §1.1.
- Design section: `docs/design-linker.md` §10 shared-library search — `-l system` falls
  back to `libSystem.B.tbd` in `$SDKROOT`, SDK dirs, then each `-L` path.
- ADR: `ADR-0306`, `ADR-0307`; precedent: `TC-518` (synthesize `kernel32.dll` for
  `data_import_e2e` on non-Windows hosts).
- Found while running the Windows full CTest for TC-528: the test's structure block is
  documented as running on all hosts, but the dynamic link had only ever run on macOS.

## Change Level and Rationale

L0: test-fixture host-dependency fix; no product code, CLI, diagnostic or format change.

## Design Proposal (mandatory before coding)

1. **Change points and files**: `tests/link/macho_symtab_e2e.py` only — add a
   `SYSTEM_TBD` constant (TAPI v4 stub exporting `_exit`, install-name
   `/usr/lib/libSystem.B.dylib`), write it to `<work>/syslibs/libSystem.B.tbd`, and pass
   `-L <work>/syslibs` to the two dynamic link commands.
2. **Approach**: unconditional stub + `-L`; on macOS the real dylib or SDK TBD is searched
   first so the stub is ignored there.
3. **Compatibility and impact**: test-only; macOS assertions unchanged.
4. **Rejected alternative**: skip the dynamic block on non-macOS — the structural
   assertions are host-independent and losing them on Windows/Linux would shrink coverage.
5. **Verification**: run `macho_symtab_e2e` on Windows (previously failed with `LK019`,
   now passes); full CTest Debug/Release.

## Acceptance

- [x] `macho_symtab_e2e` passes on Windows (all structural blocks ok).
- [x] Full CTest Debug/Release green.
