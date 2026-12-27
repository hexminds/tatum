---
title: "tatum-link Wave 2 upgrades: MSVC COFF import libs, ELF GOT relocs, ELF32 .a, and COMDAT selection (L2)"
adr_id: ADR-0270
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0270 `tatum-link` Wave 2 Upgrades: MSVC `.lib` Import Libs, ELF GOT, ELF32 `.a`, and COMDAT Selection (L2)

- **Status**: Accepted (2026-12-27; owner-authorized)
- **Date**: 2026-12-27
- **Scope**: `src/link/` (`link_lib.c`, `link_import.c`, `link_coff.c`, `link_elf.c`, `link_elf_out.c`, `link_main.c`), `docs/design-linker.md`, linker unit & e2e tests.
- **Related**: `ADR-0219` (`tatum-link`), `ADR-0238` (COFF `.lib` archives), `ADR-0248` (ELF64 `.a` archives), `ADR-0257` (linker non-goals).

## 1. Background and problem

`tatum-link` currently lags behind the assembler in four practical static/dynamic linking gaps documented in `docs/design-linker.md` §8:
1. **MSVC standard COFF import libraries (`.lib`)**: `tatum-link` reads DLL export tables directly and cannot consume MSVC short-format COFF import library members (`IMPORT_OBJECT_HEADER`, `Sig1=0, Sig2=0xFFFF`) or ordinal imports.
2. **ELF GOT-family relocations**: the assembler supports `wrt ..gotpc`/`..gotoff`/`..got`/`..plt`, but `link_elf.c` explicitly rejects GOT relocations with `LK016`, preventing self-contained PIC linking.
3. **ELF32 `.a` static library pulls**: `-l` static `.a` fallback and on-demand member pulling currently cover ELF64 only; 32-bit ELF targets only search `.so`.
4. **COFF COMDAT selection rules**: `link_coff.c` deduplicates COMDAT sections by symbol name only without checking `IMAGE_COMDAT_SELECT_*` (`NODUPLICATES`, `ANY`, `SAME_SIZE`, `EXACT_MATCH`, `ASSOCIATIVE`, `LARGEST`).

## 2. Decision (Proposed)

Deliver these four capabilities as orthogonal, independently testable slices under `tatum-link`:
1. **Slice A (MSVC `.lib` import members)**: recognize short-format `IMPORT_OBJECT_HEADER` members in `link_lib.c`/`link_import.c` (by-name and by-ordinal imports) and synthesize PE import descriptors/IAT entries without requiring the host DLL at link time.
2. **Slice B (ELF32 `.a` static archives)**: extend `link_lib.c` and `ar_elf.c` to support ELF32 ET_REL archive members symmetrically with ELF64 (ADR-0248).
3. **Slice C (COFF COMDAT selection)**: parse the section-symbol auxiliary `Selection` byte in `link_coff.c` and enforce `NODUPLICATES` (`LK004`), `ANY`, `SAME_SIZE` (size check), `EXACT_MATCH` (byte check), `LARGEST` (pick largest), and `ASSOCIATIVE`.
4. **Slice D (ELF GOT relocations)**: synthesize `.got` entries in `link_elf_out.c` for `R_X86_64_GOTPCREL` / `GOTPCRELX` / `REX_GOTPCRELX` / `GOTPC32` / `GOTOFF64` instead of rejecting with `LK016`.

## 3. Alternatives and rejection reasons

- **Alternative A: Defer all linker gaps and rely on external `lld`/`link.exe`/`ld`**. Rejected because `tatum-link` is an explicit first-class deliverable (ADR-0219) used by `matum` and `atalanta` for zero-external-toolchain builds.
- **Alternative B: Bundle linker scripts and PIE/`-shared` into this ADR**. Rejected to keep scope bounded; linker scripts, PIE, DLL/SO output, and TLS belong in Wave 3 ADRs.

## 4. Negative consequences

- Expands `tatum-link` code surface and test matrix; existing `LK016` negative assertions for GOT relocations in `test_link_elf` will be replaced by positive GOT layout/relocation assertions when Slice D lands.

## 5. Review triggers

- Promote to `Accepted` (in whole or per slice A–D) when owner prioritizes `tatum-link` Wave 2 work.
- Revisit if `matum` requires PE `.reloc`/ASLR or DLL exports earlier than Slice D.
