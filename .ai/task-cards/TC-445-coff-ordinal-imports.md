---
task_id: TC-445
title: "ADR-0270 Slice A: COFF short-import ordinal imports and Hint propagation"
status: Done
owner: funnyddq
change_level: L2
adr: ADR-0270
created: 2026-12-27
completed: 2026-12-27
---

# TC-445 — ADR-0270 Slice A: COFF short-import ordinal imports and Hint propagation

## Goal & Traceability
- **ADR**: `ADR-0270` (Accepted, 2026-12-27) — Slice A
- **Scope**: Extend existing `IMPORT_OBJECT_HEADER` short-import handling in `tatum-link` to support `IMPORT_OBJECT_ORDINAL` (`NameType == 0`) by-ordinal PE32/PE32+ imports and preserve the 16-bit `Hint` field for named imports.

## Design Plan
1. **Files & changes**:
   - `src/link/link_internal.h`: add `bool by_ordinal` to `LinkImport`; declare `link_add_import_ordinal()`.
   - `src/link/link_import.c`: add `link_add_import_ordinal()`; skip hint/name allocation in `import_layout()` when `by_ordinal` is true; emit PE32 (`0x80000000 | ord`) / PE32+ (`0x8000000000000000 | ord`) ordinal flag in ILT/IAT inside `link_import_fixup()`.
   - `src/link/link_lib.c`: in `coff_short_import()`, read `Ordinal/Hint` at offset 16; route `name_type == 0` to `link_add_import_ordinal()`, and propagate `hint` for named imports.
   - `tests/unit/test_link_pe.c`: add `test_coff_ordinal_import_pe64()` and `test_coff_ordinal_import_pe32()`.
2. **Approach**: Reuse existing `LinkImport.hint` (16-bit) to hold either the hint (named) or the ordinal (by-ordinal), gated by `by_ordinal`. No extra allocation or table format changes.
3. **Compatibility & impact**: Zero impact on existing named DLL/COFF imports; only enables previously mishandled `NameType == 0` short imports and propagates real `Hint` values.
4. **Rejected alternative**: Formatting ordinal imports as fake `"#N"` strings inside `imp->name` and reparsing in `link_import_fixup()` — rejected as fragile and misleading for diagnostics.
5. **Verification**: `test_link_pe` (PE32+ and PE32 ordinal ILT/IAT flag bits + PE build); full Debug/Release `ctest`.

## Deviations
None.
