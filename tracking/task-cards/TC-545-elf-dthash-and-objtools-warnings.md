---
card_id: TC-545
title: "Fix ELF64 -shared missing DT_HASH (BUG-096) and P31 GCC/Clang warnings"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_inv: [INV-01, INV-08]
related_adr: [ADR-0280, ADR-0283, ADR-0314]
related_bugs: [BUG-096]
whitelist:
  - src/link/link_elf_out.c
  - src/objtools/objst_macho.c
  - src/objtools/objcopy_main.c
  - tests/link/data_import_e2e.py
  - docs/diagnostics.md
  - tracking/bug-log.md
  - tracking/task-cards/TC-545-elf-dthash-and-objtools-warnings.md
---

# TC-545 — Fix ELF64 `-shared` missing `DT_HASH` (`BUG-096`) and P31 GCC/Clang warnings

## Goal

1. Fix `BUG-096`: emit a standard SysV `.hash` (`SHT_HASH`) section and `DT_HASH` dynamic entry in `src/link/link_elf_out.c` whenever an ELF64 dynamic output exports symbols (`img->n_dyn_exports > 0`), so glibc `ld-linux-x86-64.so.2` can resolve exported symbols at runtime.
2. Clean two minor cross-platform compiler warnings surfaced during remote verification of P31 tools:
   - `src/objtools/objst_macho.c`: remove unused `wr_u16_e` (`-Wunused-function` on GCC 15 and AppleClang 11).
   - `src/objtools/objcopy_main.c`: replace `SymOps symops = {0};` with `memset` (`-Wmissing-braces` on AppleClang 11).
3. Pass `LD_LIBRARY_PATH` and include `stderr` in the `data_import_e2e.py` Linux execution assertion.

## Design Plan (`AGENTS.md` §2.1)

1. **Files & changes**:
   - `src/link/link_elf_out.c`: add `ELF_SHT_HASH = 5`, `elf_sysv_hash()` helper, `.hash` allocation + `DT_HASH` tag reservation in `elf_dyn_prepare()`, SysV hash bucket/chain population + `DT_HASH` emission in `link_elf_fixup()`, and `SHT_HASH` section header metadata (`sh_link = dynsym`, `sh_entsize = 4`).
   - `src/objtools/objst_macho.c`: remove dead `wr_u16_e`.
   - `src/objtools/objcopy_main.c`: zero-initialize `symops` with `memset`.
   - `tests/link/data_import_e2e.py`: verify `DT_HASH` / `.hash` structure on `libdata.so`, pass `LD_LIBRARY_PATH=str(tmp)` when running `elf_app` on Linux, and print `stderr` on failure.
2. **Approach**: standard ELF SysV hash (`nbucket = n_dynsym`, `nchain = n_dynsym`), `(h << 4) + c`, folding top nibble `g = h & 0xF0000000u` via `h ^= g >> 24; h &= ~g`. Only emit `.hash` / `DT_HASH` when `img->n_dyn_exports > 0` so non-exporting outputs remain byte-identical.
3. **Compatibility & impact**: adds `.hash` / `DT_HASH` only to ELF64 outputs with dynamic exports (`.so` / exported binaries); static ELF, PE, Mach-O, OMF, and non-exporting PIE/app binaries are byte-identical.
4. **Rejected alternative**: emitting `DT_GNU_HASH` instead of SysV `DT_HASH`. Rejected because SysV `DT_HASH` is simpler, shorter, and supported universally by glibc, musl, BSD dynamic loaders, and `tatum-link`'s own reader (`link_elf_dyn.c`).
5. **Verification**: red test checking `.hash` / `DT_HASH` in `tests/link/data_import_e2e.py` before the C fix, then green on Windows Debug/Release and remote Ubuntu Release (including live `elf_app` execution returning 42).

## DoD

- [x] `BUG-096` logged in `tracking/bug-log.md`.
- [x] Failing `.hash` / `DT_HASH` check confirmed red before fix.
- [x] `src/link/link_elf_out.c` emits valid SysV `.hash` + `DT_HASH`.
- [x] `src/objtools/objst_macho.c` and `src/objtools/objcopy_main.c` warnings fixed.
- [x] Windows Debug `data_import_e2e` / `objcopy_e2e` / `objdump_e2e` / `version_e2e` green.
- [x] Ubuntu Release `data_import_e2e` (including live Linux execution `rc == 42`) green with 0 warnings in `src/objtools/`.
- [x] `docs/diagnostics.md` regenerated, `tracking/bug-log.md` updated to `Fixed`, `gen_ai_index.py` + `verify.py --gates-only` run.

## Actual Changes / Deviations

- Added `".hash"` to `k_order` in `src/link/link_elf_out.c` right after `".dynstr"` (`RW_FIRST` stays `7`).
- Regenerated `docs/diagnostics.md` because the new `LK008` guard (`".hash is too small"`) added one call site (`2007/2007`).
- Full Ubuntu Release CTest ran 352/353 passed (4 host-conditional skips); the sole failure was `diag_codes_check` before regenerating `docs/diagnostics.md`, and `data_import_e2e` passed live under glibc (`rc == 42`).
