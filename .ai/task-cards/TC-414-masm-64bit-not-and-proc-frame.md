---
card_id: TC-414
title: Fix MASM 64-bit unary NOT truncation (BUG-062) and PROC/LOCAL/USES frame generation (BUG-063)
level: L0
status: Done
owner: funnyddq
created: 2026-12-23
related_adr: [ADR-0162, ADR-0217, ADR-0231]
related_task: []
related_inv: [INV-01, INV-08]
---

# TC-414 Fix MASM 64-bit unary NOT truncation (BUG-062) and PROC/LOCAL/USES frame generation (BUG-063)

## Goal
Eliminate the two sibling 16-bit-assumption bugs discovered during the `BUG-061` audit:
1. Restrict the 16-bit BIOS 8-bit `NOT` truncation (`(~v) & 0xFF`) in `src/lang_asm_eval.c` to `a->bits == 16`, so 32/64-bit MASM `and rax, NOT 7` / `and eax, NOT 3` evaluate full-width bitwise NOT (`-8` / `-4`) and emit `48 83 E0 F8` / `83 E0 FC`.
2. Update 64-bit MASM `PROC`/`LOCAL`/`USES` in `src/lang_asm_parse.c` and `src/lang_asm_masm_proc.c` to use `rbp`, 8-byte slots, REX.W (`0x48`) prologue/epilogue (`mov rbp, rsp`, `sub rsp, imm8/imm32`, `mov rsp, rbp`), and REX.B (`0x41`) for `r8`–`r15` in `USES`.

## Basis
- Specification clause: Intel SDM Vol. 2; `docs/charter.md` §5 (`INV-01`, `INV-08`)
- Design section: `docs/design-frontends.md` §2.4 (`--syntax=asm86|masm`)
- Bug log: `.ai/bug-log.md` `BUG-062`, `BUG-063`

## Change Level and Rationale
L0 per `docs/process/change-control.md` §1: bug fixes restoring standard 32/64-bit bitwise `NOT` evaluation and 64-bit `PROC`/`LOCAL`/`USES` code generation under `--syntax=masm`, with zero change to 16-bit `asm86`/BIOS or 16/32-bit `masm` behavior.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_asm_eval.c`: Change `if (a->asm86 && strcmp(e->u.unary.op, "~") == 0 && v >= 0 && v <= 0xFF)` to require `a->bits == 16`.
   - `src/lang_asm_parse.c`: Change `op->base = reg_lookup(a->bits == 32 ? "ebp" : "bp");` to `a->bits == 64 ? "rbp" : (a->bits == 32 ? "ebp" : "bp")`.
   - `src/lang_asm_masm_proc.c`:
     - `align_to_slot()` & `masm_proc_stmt()` slot width: `a->bits == 64 ? 8 : (a->bits == 32 ? 4 : 2)`.
     - `masm_ensure_prologue()`: in 64-bit mode emit `55 48 89 E5` (`push rbp; mov rbp, rsp`), `48 83 EC imm8` or `48 81 EC imm32` (`sub rsp, lb`), and for `USES` emit `41 (0x50 + (code - 8))` when `a->bits == 64 && r->code >= 8 && r->code < 16`.
     - `masm_proc_ret()`: emit `41 (0x58 + (code - 8))` for `r8`–`r15` in `USES`, and in 64-bit mode emit `48 89 EC 5D` (`mov rsp, rbp; pop rbp`).
   - `tests/unit_tests.py`: Add `test_masm_not_unary_32_64_no_8bit_truncation` and `test_masm_proc_local_uses_win64`.
2. **Approach**:
   - Keep 16-bit and 32-bit paths byte-identical to current behavior; only fix the broken `a->bits == 64` (and 32/64-bit `NOT`) branches.
   - Leave `masm_invoke_stmt` untouched (Microsoft `ml64` does not support `INVOKE` on x64).
3. **Compatibility and impact**:
   - Zero impact on `tatum`, `nasm`, 16-bit `asm86` (IBM PC 5150 BIOS ROM), or 16/32-bit `masm` `PROC` tests.
   - Fixes silent miscompilation of `NOT 0..255` in 32/64-bit `masm` and broken 64-bit `PROC`/`LOCAL`/`USES` frames.
4. **Rejected alternatives and why**:
   - *Removing the 8-bit `NOT` rule altogether*: Rejected because 1982 IBM PC 5150 BIOS (`--syntax=asm86`, 16-bit) relies on `NOT 80H` → `7FH` (ADR-0162 D2).
   - *Rejecting `PROC` + `LOCAL` in 64-bit mode*: Rejected because `ml64` supports `PROC` with `LOCAL` and `USES` in x64.
5. **Verification method**:
   - TDD Red phase: run `python tests/unit_tests.py -k "test_masm_not_unary or test_masm_proc_local_uses_win64" -q` and observe both tests failing.
   - Expected bytes derived from Intel SDM Vol. 2:
     - 64-bit `and rax, NOT 7` → `48 83 E0 F8`; 32-bit `and eax, NOT 3` → `83 E0 FC`; 16-bit `and al, NOT 80h` → `24 7F`.
     - 64-bit `PROC USES rbx r12` + `LOCAL x:QWORD` + `mov rax, x` + `ret` → `55 48 89 E5 48 83 EC 08 53 41 54 48 8B 45 F8 41 5C 5B 48 89 EC 5D C3`.
     - 64-bit `LOCAL buf[32]:QWORD` (256 B) → `55 48 89 E5 48 81 EC 00 01 00 00`.
   - TDD Green phase + full Debug & Release `cmake --build` + `ctest` + formatting & doc gates.

## Files Allowed to Change (whitelist)
- `src/lang_asm_eval.c`
- `src/lang_asm_parse.c`
- `src/lang_asm_masm_proc.c`
- `tests/unit_tests.py`
- `.ai/bug-log.md`
- `.ai/task-cards/TC-414-masm-64bit-not-and-proc-frame.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/SESSION-20261223-04.md`
- `.ai/sessions/INDEX.md` (generated)
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Explicitly Forbidden
- Altering 16-bit `asm86` / IBM PC 5150 BIOS behavior
- Adding x64 `INVOKE` calling convention (out of scope for L0 bug fix)
- Committing or pushing without explicit authorization (`AGENTS.md` §8, §9)

## Test Plan (fill in before implementation)
- Tests added: `TestMasmSyntax.test_masm_not_unary_32_64_no_8bit_truncation` and `TestMasmSyntax.test_masm_proc_local_uses_win64` in `tests/unit_tests.py`.
- Red-phase command: `python tests/unit_tests.py -k "test_masm_not_unary or test_masm_proc_local_uses_win64" -q` — expected: 2 failures.

## Acceptance
- [x] Red phase: both new tests seen failing (`test_masm_not_unary_32_64_no_8bit_truncation`: emitted `48 25 F8 00 00 00`; `test_masm_proc_local_uses_win64`: emitted `55 89 E5 83 EC 08 53 67 48 8B 46 F8 5B 89 EC 5D C3`)
- [x] Green phase: both new tests pass with exact SDM bytes (`48 83 E0 F8`, `83 E0 FC`, `24 7F`, `55 48 89 E5 48 83 EC 08 53 41 54 48 8B 45 F8 41 5C 5B 48 89 EC 5D C3`, `48 81 EC 00 01 00 00`)
- [x] Full Debug & Release `cmake --build` and `ctest` pass with zero new warnings (324/324 each, 2 Windows skips)
- [x] `tools/format.py --check` (140 files) and all doc/index/budget gates pass
- [x] `.ai/bug-log.md` (`BUG-062`, `BUG-063`), `development-status.md`, `development-log.md`, handoff, and `.ai/` indexes synced

## Documents to Sync
- [x] `.ai/bug-log.md` (`BUG-062`, `BUG-063`)
- [x] `docs/development-status.md` (+ `docs/zh-Hans/development-status.md` header)
- [x] `docs/development-log.md` (+ `docs/zh-Hans/development-log.md` header)

## Actual Changes / Deviations (fill in when done)
- **Changes**:
  - `src/lang_asm_eval.c`: restricted 8-bit `NOT` mask rule to `a->asm86 && a->bits == 16`.
  - `src/lang_asm_parse.c`: selected `rbp` / `ebp` / `bp` for `MasmFrameVar` base register.
  - `src/lang_asm_masm_proc.c`: updated `align_to_slot()`, `masm_proc_stmt()`, `masm_ensure_prologue()`, and `masm_proc_ret()` for 64-bit slots, `0x48` REX.W prologue/epilogue, and `0x41` REX.B for `r8`–`r15` in `USES`.
  - `tests/unit_tests.py`: added `test_masm_not_unary_32_64_no_8bit_truncation` and `test_masm_proc_local_uses_win64` (Python black-box count 501 → 503).
  - `.ai/bug-log.md` (`BUG-062`, `BUG-063`), `docs/development-status.md` (2.301 → 2.302), `docs/development-log.md` (0.486 → 0.487), zh-Hans headers, `.ai/sessions/SESSION-20261223-04.md`, `.ai/` indexes.
- **Verification**:
  - Red: both tests failed 1/1 with exact silent miscompilation bytes.
  - Green: both tests passed 1/1 with exact SDM bytes.
  - Full Debug & Release `cmake --build` + `ctest -j 8`: 324/324 each (2 Windows skips), 0 warnings; `format.py --check` and all doc/index/budget gates pass.
- **Deviations**: none.
