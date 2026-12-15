---
card_id: TC-372
title: P23-M3 emit PE32+ Exception Directory for .pdata/.xdata SEH and fix SECTION reloc
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219, ADR-0237]
related_inv: [INV-01, INV-08]
---

# TC-372 P23-M3: PE32+ Exception Directory (`.pdata`/`.xdata` SEH) & `SECTION` Relocation

## Goal

Harden PE32+ / COFF64 linking for Windows x64 SEH and section-relative relocations:
1. Populate PE32+ `DataDirectory[3]` (`IMAGE_DIRECTORY_ENTRY_EXCEPTION`) with `.pdata` RVA and virtual size when `!is32 && pdata && pdata->size > 0`.
2. Mark `.pdata` and `.xdata` sections as read-only initialized data (`0x40000040`) in `fixed_flags()`.
3. Resolve symbol-based `LINK_R_SECTION` relocations to the 1-based output PE section index in `link_relocs_apply()`.
4. Add E2E verification in `tests/link/pe64_e2e.py` using `tatum --syntax=masm -f win64` (`PROC FRAME` / `.PUSHREG` / `.ALLOCSTACK` / `.ENDPROLOG`) + `tatum-link`, checking `DataDirectory[3]` and calling Windows `RtlLookupFunctionEntry` at runtime.

## Basis

- `docs/plan/roadmap.md` §13 (Phase P23 M3)
- `src/link/link_pe.c` (`fixed_flags`, `link_relocs_apply`, `link_pe_write_file`)
- `TC-366` / `ADR-0237` (ML64 `PROC FRAME` / `.pdata` / `.xdata` emission)

## Change Level & Rationale

L0: Aligns PE32+ header DataDirectory[3] and section flags with the PE/COFF specification for existing `.pdata`/`.xdata` sections.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_obj.h`: Add `LANG_R_COFF_ADDR32NB = 1016`.
- `src/lang_obj_coff.c`: Map `LANG_R_COFF_ADDR32NB` to `COFF_REL_AMD64_ADDR32NB` (`0x0003`) / `0x0007` (i386) and patch its 32-bit addend into section bytes.
- `src/lang_asm_internal.h`, `src/lang_asm_masm_proc.c`: Record `PROC FRAME` start/end offsets and `.xdata`/`.pdata` offsets, emit `SizeOfProlog` in `.xdata`, and emit the three `LANG_R_COFF_ADDR32NB` relocations (`BeginAddress`, `EndAddress`, `UnwindInfoAddress`) in `.pdata` on `ENDP`.
- `src/link/link_coff.c`: Keep `.pdata` and `.xdata` distinct in `coff_canon()` instead of folding them into `.data`, and mark both read-only (`0x40000040`) in `out_flags()`.
- `src/link/link_pe.c`: Add `.pdata`/`.xdata` to read-only `fixed_flags()`, write `.pdata` RVA/size to `opt + dd + 8 * 3` for PE32+, and map `LINK_R_SECTION` to the 1-based output section index in `order[]`.
- `tests/link/pe64_e2e.py`: Add an E2E SEH test assembling a `PROC FRAME` function, linking with `-l kernel32`, verifying `DataDirectory[3]` and `.pdata`/`.xdata` flags, and running `RtlLookupFunctionEntry` on Windows.

### 2. Approach

Reuse `build_order()` in `link_pe_write_file()` to locate `.pdata` (mirroring how `.idata` is located) and write `pdata->rva` and `(uint32_t)pdata->size` to `opt + dd + 8 * 3` when `!is32`.

### 3. Compatibility & Impact

Existing PE binaries without `.pdata` are byte-for-byte unchanged; PE32+ binaries with `.pdata` gain valid Exception Directory entries so Windows SEH unwinding works at runtime.

### 4. Rejected Alternative

Hardcoding `.pdata` at a fixed section index was rejected because `.pdata` is optional and may appear at any index in `order[]`.

### 5. Verification

1. Add SEH `DataDirectory[3]` + `RtlLookupFunctionEntry` test to `tests/link/pe64_e2e.py` and confirm it fails before the fix.
2. Apply fix, rebuild Debug/Release `tatum-link`, run `pe64_e2e.py` and Debug/Release `ctest -E "^web_demo_smoke$"`.

## Whitelist

- `src/lang_obj.h`
- `src/lang_obj_coff.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_masm_proc.c`
- `src/link/link_coff.c`
- `src/link/link_pe.c`
- `tests/link/pe64_e2e.py`
- `.ai/task-cards/TC-372-pe64-exception-dir-and-seh.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `src/lang_obj.h`: Added `LANG_R_COFF_ADDR32NB = 1016`.
- `src/lang_obj_coff.c`: Mapped `LANG_R_COFF_ADDR32NB` (`0x0003` / `0x0007`) and patched its 32-bit
  addend into section bytes.
- `src/lang_asm_internal.h`, `src/lang_asm_masm_proc.c`: Recorded `PROC FRAME` start/end offsets and
  `.xdata`/`.pdata` offsets, wrote `SizeOfProlog` in `.xdata`, and emitted the three `ADDR32NB`
  relocations in `.pdata` on `ENDP`.
- `src/link/link_coff.c`, `src/link/link_pe.c`: Preserved `.pdata`/`.xdata` as read-only sections
  (`0x40000040`), wrote PE32+ `DataDirectory[3]` (`IMAGE_DIRECTORY_ENTRY_EXCEPTION`), and mapped
  `LINK_R_SECTION` to the 1-based PE output section index.
- `tests/link/pe64_e2e.py`: Added `PROC FRAME` + `DataDirectory[3]` + runtime
  `RtlLookupFunctionEntry` E2E test.
- Verified: Debug & Release `ctest -E "^web_demo_smoke$"` passed 308/308 (`elf64_e2e`/`macho64_e2e`/
  `elf32_e2e` skipped on Windows).
