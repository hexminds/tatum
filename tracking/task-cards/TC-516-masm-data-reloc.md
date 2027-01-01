---
card_id: TC-516
title: "Fix BUG-089: MASM data directives drop relocations in object mode"
level: L0
status: Done
owner: funnyddq
created: 2027-01-01
updated: 2027-01-01
related_fr: [FR-008]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0217, ADR-0237]
related_bugs: [BUG-089]
whitelist:
  - src/lang_asm_internal.h
  - src/lang_asm_data.c
  - src/lang_asm_directive.c
  - src/lang_asm_eval.c
  - tests/unit/test_lang_obj.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-516-masm-data-reloc.md
  - .ai/sessions/SESSION-20270101-03.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-516 — Fix BUG-089: MASM data directives drop relocations in object mode

## Goal

Fix `tatum --syntax=masm -f win64` (and other object formats using `asm86_data()` /
`masm_item_emit()`) so that `QWORD <sym>`, `QWORD OFFSET <sym>`, and `dq <sym>` in `.const`
/ `.data` emit `IMAGE_REL_AMD64_ADDR64` relocations (`0x0001`), matching
`--syntax=tatum -f win64`. Originated from cross-repo handoff
`MATUM-TC0349-masm-qword-sym-reloc.md`.

## Design Plan

1. **Changes by file**:
   - `src/lang_asm_internal.h`: declare `emit_data_value()`.
   - `src/lang_asm_data.c`: remove `static` from `emit_data_value()`.
   - `src/lang_asm_directive.c`: in `asm86_data()` and `masm_item_emit()`, emit non-float
     expression operands through `emit_data_value()` instead of `asm_eval()` +
     `emit_value()`.
   - `src/lang_asm_eval.c`: in `asm_eval_refs()` `LANG_EXPR_UNARY`, treat unary `"offset"`
     as a pass-through (same as `"+"`), matching `asm_eval()` line 765 so `OFFSET <sym>`
     preserves its symbol reference for relocation emission.
   - `tests/unit/test_lang_obj.c`: add `test_masm_win64_data_relocs()` verifying win64
     COFF `ADDR64` relocations for `QWORD <sym>`, `QWORD OFFSET <sym>`, and `dq <sym>` in
     `.const` and `.data`.
   - `.ai/bug-log.md`: log `BUG-089` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20270101-03.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Reuse the existing `emit_data_value()` helper in `src/lang_asm_data.c`, which already
     handles `lang_fmt_is_obj(a->format) && a->pass == 2 && expr_has_symbol(a, e)`,
     `eval_write()`, `reloc_add()`, and field-byte output without range checks, and falls
     back to `asm_eval()` + `emit_value()` for pure constants and binary mode.
3. **Compatibility and impact**:
   - Binary mode (`bin`): unchanged — `emit_data_value()` takes the exact same
     `asm_eval()` + `emit_value()` fallback path when `!lang_fmt_is_obj(a->format)`.
   - Object mode (`win64`, `elf64`, etc.) with MASM/ASM86 syntax: data directives
     referencing symbols now emit relocations instead of silently baking raw section offsets.
   - No CLI, public API, or generated-file changes.
4. **Rejected alternatives**:
   - *Duplicate `eval_write()` + `reloc_add()` inside `src/lang_asm_directive.c`*: duplicates
     existing relocation logic in `emit_data_value()` and risks drift on `wrt`, `SEG`,
     `trunc`, and width checks.
   - *Strip `OFFSET` in the MASM parser*: breaks AST fidelity and wouldn't help callers
     already passing `LANG_EXPR_UNARY("offset", ...)` into `asm_eval_refs()`.
5. **Verification**:
   - TDD red-then-green on `test_lang_obj` (`test_masm_win64_data_relocs`).
   - Full Debug and Release CTest (`python tools/build.py -c both --test`).
   - CLI reproduction from `MATUM-TC0349-masm-qword-sym-reloc.md` verifying `.rdata` /
     `.data` have `nrel == 2` and type `IMAGE_REL_AMD64_ADDR64` (`0x0001`).

## Actual Changes

- `src/lang_asm_internal.h`: declared `emit_data_value()`.
- `src/lang_asm_data.c`: removed `static` from `emit_data_value()`.
- `src/lang_asm_directive.c`: routed `asm86_data()` and `masm_item_emit()` expression operands
  through `emit_data_value()` instead of `asm_eval()` + `emit_value()`.
- `src/lang_asm_eval.c`: allowed unary `"offset"` as a pass-through in `asm_eval_refs()`,
  matching `asm_eval()`.
- `tests/unit/test_lang_obj.c`: added `test_masm_win64_data_relocs()` covering `.const`
  `QWORD <sym>`, `.data` `QWORD <sym>`, `.const` `QWORD OFFSET <sym>`, and `.const` `dq <sym>`
  with `win64` COFF `IMAGE_REL_AMD64_ADDR64` (`0x0001`) verification.
- `.ai/bug-log.md`: logged `BUG-089` and marked `Fixed`.
- `.ai/sessions/SESSION-20270101-03.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `python tools/build.py -c debug --test -R "^test_lang_obj$"` failed 8/960 checks
  (`0 != 2` relocations in all 4 cases).
- `python tools/format.py src/lang_asm_internal.h src/lang_asm_data.c src/lang_asm_directive.c src/lang_asm_eval.c tests/unit/test_lang_obj.c`: reformatted `tests/unit/test_lang_obj.c`.
- `python tools/build.py -c both --test`: Debug 345/345 (41.4s), Release 345/345 (31.4s, 2
  Windows skips: `macho64_e2e`, `elf32_e2e`).
- CLI repro matrix against `build/release/bin/tatum.exe`: all 4 MASM variants (`.const QWORD`,
  `.data QWORD`, `.const QWORD OFFSET`, `.const dq`) emit `nrel=2 types=['0x1', '0x1']` and
  zeroed 16-byte raw slots, matching `--syntax=tatum -f win64`.

## Deviations

*(None.)*
