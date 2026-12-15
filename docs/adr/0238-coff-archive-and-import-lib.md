---
title: "COFF .lib static archives and import libraries for tatum-link and tatum-ar (L2)"
adr_id: ADR-0238
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: true
---

# ADR-0238 COFF `.lib` Static Archives and Import Libraries (L2)

- **Status**: Accepted (2026-12-15 user approved)
- **Date**: 2026-12-15
- **Scope**: PE32/PE32+ COFF `.lib` reading in `tatum-link` (`src/link/`) and COFF archive creation/maintenance in `tatum-ar` (`src/ar/`).
- **Predecessors**: ADR-0219 (PE32+), ADR-0222 (PE32), ADR-0225 (OMF `.lib`), ADR-0226 / ADR-0227 (`tatum-ar`).

## 1. Background

In PE32/PE32+ mode, `tatum-link -l <name>` currently searches only `.dll` files (`resolve_dll()`); `tatum-ar` and `tatum-link` static-library pulling only support OMF Microsoft Libraries. To support multi-module `matum` builds, static `.lib` archives, and standard COFF import libraries (such as Windows SDK `.lib` files), both tools need COFF `ar` (`!<arch>\n`) support.

## 2. Decisions

- **D1 — Shared `!<arch>\n` COFF archive reader (`src/link/`)**:
  - Support standard COFF `.lib` archives (`!<arch>\n` magic, 60-byte member headers, `/` 1st/2nd linker member symbol index, `//` longname table).
  - Recognize two member kinds inside a COFF `.lib`:
    1. **COFF object members** (`.obj`): pull on demand using iterative fixed-point resolution against undefined symbols (matching `LK004`/`LK005` semantics).
    2. **COFF short-import members** (`Sig1 = 0x0000`, `Sig2 = 0xFFFF`, `IMPORT_OBJECT_HEADER`): extract `(dll_name, export_name/ordinal, import_type)` and register them into `LinkDll` / `LinkImport` resolution without requiring the `.dll` file at link time.
- **D2 — PE `-l` search order**:
  - In PE mode, when `-l <name>` has an explicit `.lib` suffix (or matches `<dir>/<name>.lib` in `-L` / `$LIB`), load as a COFF `.lib`; otherwise preserve existing `.dll` resolution (`-L` / `SystemRoot/System32` / CWD) so SDK-free `-l kernel32` keeps working unchanged.
- **D3 — `tatum-ar` COFF archive mode (`src/ar/`)**:
  - Detect input member format automatically (`coff` vs `omf`, rejecting mixed OMF+COFF archives with `AR008`).
  - For COFF `.obj` inputs, emit a standard COFF `!<arch>\n` archive with `/` (big-endian 1st linker member, little-endian 2nd linker member) and `//` longname table, preserving `r`/`d`/`t`/`x` subcommands and deterministic byte-identical output (`INV-08`).

## 3. Impact & Compatibility

- Zero impact on OMF linking, OMF `tatum-ar`, or existing SDK-free `-l kernel32` / `-l kernel32.dll` PE linking.
- New behavior is gated behind `TC-374` unit and E2E tests (`test_link_coff_lib`, `ar_coff_e2e`).
