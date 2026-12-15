---
card_id: TC-376
title: P24-M6 COFF64 COMDAT selection and large-frame SEH unwind codes
level: L1
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219, ADR-0237]
related_inv: [INV-01, INV-08]
---

# TC-376 P24-M6: COFF64 COMDAT Selection & Large-Frame SEH Unwind Codes

## Goal

1. Support COFF `IMAGE_SCN_LNK_COMDAT` (`0x00001000`) section deduplication (`ANY` / `SAME_SIZE` / `EXACT_MATCH` / `LARGEST` vs `NODUPLICATES` `LK004`) in `src/link/link_coff.c`.
2. Support `.ALLOCSTACK > 128` (`UWOP_ALLOC_LARGE`), `.SAVEREG` (`UWOP_SAVE_NONVOL` / `UWOP_SAVE_NONVOL_FAR`), and `.SETFRAME` (`UWOP_SET_FPREG` + `FrameRegister`/`FrameOffset`) in `src/lang_asm_internal.h` and `src/lang_asm_masm_proc.c`.
3. Check the PE 96-section limit against the actual emitted section count `n` in `src/link/link_pe.c`.

## Basis

- `docs/plan/roadmap.md` §14 (Phase P24 M6)
- `src/link/link_coff.c` (previously rejected `COFF_SEC_COMDAT` with `LK008`)
- `src/lang_asm_masm_proc.c` (`masm_seh_stmt` previously skipped `sz > 128`, `.SAVEREG`, and `.SETFRAME`)

## Change Level & Rationale

L1: Extends internal COFF section deduplication and MASM SEH unwind-code emission without altering public CLI or existing object/binary bytes.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/link/link_coff.c`: Defer section appending until after scanning symbol-table COMDAT selection (`Selection` in section aux symbol + leader symbol), dropping duplicate COMDAT sections (`cs[i].dropped = true`) while letting `NODUPLICATES` hit `LK004`.
- `src/link/link_pe.c`: Check `n > 96` after `build_order()` rather than `img->n_secs > 96`.
- `src/lang_asm_internal.h`, `src/lang_asm_masm_proc.c`: Add `seh_frame_reg`/`seh_frame_off` to `MasmFrameState` and emit `UWOP_ALLOC_LARGE`, `UWOP_SAVE_NONVOL[_FAR]`, and `UWOP_SET_FPREG`.
- `tests/unit/test_link_coff.c`, `tests/link/pe64_e2e.py`: Add COMDAT unit tests and large-frame `PROC FRAME` E2E test.

### 2. Approach

Reuse `CSection.dropped` in `link_coff.c` (which already skips symbols and relocations of dropped sections) and `masm_frame.seh_codes[]` in `lang_asm_masm_proc.c`.

### 3. Compatibility & Impact

Non-COMDAT COFF objects and small-frame `PROC FRAME` outputs are byte-for-byte unchanged.

### 4. Rejected Alternative

Merging COMDAT sections in `link_merge.c` after loading was rejected because `link_coff_load_mem()` already appends section bytes and registers symbols eagerly.

### 5. Verification

1. Add failing COMDAT test (`test_link_coff.c`) and large-frame SEH E2E (`pe64_e2e.py`), observe failures.
2. Implement changes, run `test_link_coff`, `pe64_e2e.py`, and full Debug/Release `ctest -E "^web_demo_smoke$"`.

## Whitelist

- `src/link/link_coff.c`
- `src/link/link_pe.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_masm_proc.c`
- `tests/unit/test_link_coff.c`
- `tests/link/pe64_e2e.py`
- `docs/diagnostics.md`
- `src/diag_codes_table.h`
- `.ai/task-cards/TC-376-coff64-comdat-and-large-seh.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- Implemented per design scheme across `src/link/link_coff.c`, `src/link/link_pe.c`, `src/lang_asm_internal.h`, `src/lang_asm_masm_proc.c`, `tests/unit/test_link_coff.c`, and `tests/link/pe64_e2e.py`.
- Added `AS282` diagnostic call sites in `src/lang_asm_masm_proc.c`, which required regenerating `docs/diagnostics.md` and `src/diag_codes_table.h` via `python tests/gen_diag_codes.py` (`568` codes / `1497/1497` coverage).
- Verified Debug & Release `ctest -E "^web_demo_smoke$"` (`308/308` passed, 3 non-Windows E2E skipped).
