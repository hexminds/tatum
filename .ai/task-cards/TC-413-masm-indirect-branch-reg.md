---
card_id: TC-413
title: Fix MASM 32/64-bit indirect register call/jmp misparsed as AS012 (BUG-061)
level: L0
status: Done
owner: funnyddq
created: 2026-12-23
related_adr: [ADR-0162, ADR-0217]
related_task: []
related_inv: [INV-01, INV-08]
---

# TC-413 Fix MASM 32/64-bit indirect register call/jmp misparsed as AS012 (BUG-061)

## Goal
Under `--syntax=masm` in 32-bit and 64-bit modes, `call <gpr>` and `jmp <gpr>` (e.g., `call rax`, `call r11`, `jmp rax`, `jmp r15`, `call eax`, `jmp edi`) assemble to their standard `FF /2` / `FF /4` encodings instead of failing with `AS012: undefined symbol`, while 16-bit `asm86` label resolution (e.g. `jmp K1` in IBM PC 5150 BIOS) remains byte-identical.

## Basis
- Specification clause: Intel SDM Vol. 2 (`CALL r/m16|32|64` = `FF /2`, `JMP r/m16|32|64` = `FF /4`); `docs/charter.md` §5 (`INV-01`, `INV-08`)
- Design section: `docs/design-frontends.md` §2.4 (`--syntax=asm86|masm`)
- Bug log: `.ai/bug-log.md` `BUG-061`

## Change Level and Rationale
L0 per `docs/process/change-control.md` §1: bug fix restoring standard x86-32 / x86-64 indirect `call`/`jmp` register operand recognition under `--syntax=masm` without changing CLI, public API, instruction tables, or 16-bit `asm86` behavior.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_asm_internal.h`: Update `asm86_indirect_jump_reg` signature to `bool asm86_indirect_jump_reg(int bits, const char *name);`.
   - `src/lang_asm_symbol.c`: Implement `asm86_indirect_jump_reg(int bits, const char *name)` using `reg_lookup(name)` (`RegDef` single source of truth): reject `NULL` or `r->sreg`; accept `r->width == 2 && r->code < 8` in 16-bit mode, `(r->width == 2 || r->width == 4) && r->code < 8` in 32-bit mode, and `r->width == 2 || r->width == 4 || r->width == 8` in 64-bit mode.
   - `src/lang_asm_parse.c`: Pass `a->bits` to `asm86_indirect_jump_reg(a->bits, v[i].text)` and require single-token operand (`i + 1 == n`) before letting it fall through to `reg_lookup()` (so multi-token expressions stay expressions).
   - `tests/unit_tests.py`: Add `test_masm_indirect_branch_reg_win64_and_win32` covering `call rax` (`FF D0`), `call r11` (`41 FF D3`), `call qword ptr [rax]` (`FF 10`), `jmp rax` (`FF E0`), `jmp r15` (`41 FF E7`), `jmp K1` label in 64-bit & 16-bit, and 32-bit `call eax` (`FF D0`) / `jmp edi` (`FF E7`).
2. **Approach**:
   - Reuse `reg_lookup()` and `RegDef` (`width`, `code`, `sreg`) from `src/lang_cpu_tables.h` instead of maintaining a duplicate hardcoded string array.
   - Because `k0`–`k7`, `mm0`–`mm7`, `cr*`, `dr*`, `tmm*` all have `width == 0`, and `xmm*`/`ymm*`/`zmm*` have `width >= 16`, they are automatically excluded, preserving `JMP K1` label semantics in both 16-bit `asm86` and 32/64-bit `masm`.
   - In 64-bit mode, allowing `width == 4` through to `reg_lookup()` means invalid `call eax` produces a proper operand-mismatch error from the encoder instead of a misleading `AS012: undefined symbol 'eax'`.
3. **Compatibility and impact**:
   - Zero impact on `tatum` and `nasm` dialects.
   - 16-bit `asm86` (`bits == 16`) accepts the exact same 8 registers (`ax..di`) as before; IBM PC 5150 BIOS ROM output is byte-identical.
   - Fixes `matum` function-pointer regression (6 tests).
4. **Rejected alternatives and why**:
   - *Adding 24 more register strings to the hardcoded array in `asm86_indirect_jump_reg()`*: Rejected because it duplicates `REGS[]` and would still miss APX `r16`–`r31` or leak 64-bit register names into 16-bit `asm86` mode.
   - *Disabling the `a->asm86_branch` short-circuit completely for `a->masm`*: Rejected because in MASM, labels named `K1` (or `K0`–`K7`) in `jmp K1` would then collide with AVX-512 opmask registers.
5. **Verification method**:
   - TDD Red phase: run `python tests/unit_tests.py -k test_masm_indirect_branch_reg -q` and observe `AS012: undefined symbol 'rax'`.
   - Expected bytes derived from Intel SDM Vol. 2 (`FF /2` modrm `11 010 rrr`, `FF /4` modrm `11 100 rrr`): `call rax` = `FF D0`, `call r11` = `41 FF D3`, `call qword ptr [rax]` = `FF 10`, `jmp rax` = `FF E0`, `jmp r15` = `41 FF E7`, 32-bit `call eax` = `FF D0`, `jmp edi` = `FF E7`.
   - TDD Green phase + full Debug & Release `cmake --build` + `ctest` + formatting & doc gates.

## Files Allowed to Change (whitelist)
- `src/lang_asm_internal.h`
- `src/lang_asm_symbol.c`
- `src/lang_asm_parse.c`
- `tests/unit_tests.py`
- `.ai/bug-log.md`
- `.ai/task-cards/TC-413-masm-indirect-branch-reg.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/SESSION-20261223-03.md`
- `.ai/sessions/INDEX.md` (generated)
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Explicitly Forbidden
- Touching unrelated `a->asm86` / `masm_proc` paths (those are audited separately and reported to the user)
- Changing instruction tables (`tools/insns.dat` / `src/lang_insn_tables.*`)
- Committing or pushing without explicit authorization (`AGENTS.md` §8, §9)

## Test Plan (fill in before implementation)
- Tests added: `TestMasmDialect.test_masm_indirect_branch_reg_win64_and_win32` in `tests/unit_tests.py`.
- Red-phase command: `python tests/unit_tests.py -k test_masm_indirect_branch_reg -q` — expected failure: rc != 0 with `AS012: undefined symbol 'rax'`.
- Failure/boundary paths: `jmp K1` label in 64-bit & 16-bit (not confused with AVX-512 `k1`), `call eax` in 64-bit (rejected as invalid operand, NOT `AS012`).

## Acceptance
- [x] Red phase: test written first and seen failing with `AS012` (`python tests/unit_tests.py -k test_masm_indirect_branch_reg -q`: 1 failed, `AS012: undefined symbol 'rax'/'r11'/'r15'`)
- [x] Green phase: test passes with exact SDM bytes (`python tests/unit_tests.py -k test_masm_indirect_branch_reg -q`: 1 OK; `FF D0`, `41 FF D3`, `FF 10`, `FF E0`, `41 FF E7`, 32-bit `FF D0`, `FF E7`)
- [x] Full Debug & Release `cmake --build` and `ctest` pass with zero new warnings (`AGENTS.md` §2.2 core parser row: 324/324 each, 2 Windows skips)
- [x] `tools/format.py --check` passes (140 files)
- [x] `.ai/bug-log.md` (`BUG-061`), `development-status.md`, `development-log.md`, handoff, and `.ai/` indexes synced

## Documents to Sync
- [x] `.ai/bug-log.md` (`BUG-061`)
- [x] `docs/development-status.md` (+ `docs/zh-Hans/development-status.md` header)
- [x] `docs/development-log.md` (+ `docs/zh-Hans/development-log.md` header)

## Actual Changes / Deviations (fill in when done)
- **Changes**:
  - `src/lang_asm_internal.h`, `src/lang_asm_symbol.c`, `src/lang_asm_parse.c`: updated `asm86_indirect_jump_reg(int bits, const char *name)` to query `reg_lookup()` filtered by `!r->sreg` and mode bit-width (`16`/`32`/`64`), requiring `i + 1 == n` at the call site.
  - `tests/unit_tests.py`: added `TestMasmSyntax.test_masm_indirect_branch_reg_win64_and_win32` (Python black-box count 500 → 501).
  - `.ai/bug-log.md` (`BUG-061`), `docs/development-status.md` (2.300 → 2.301), `docs/development-log.md` (0.485 → 0.486), zh-Hans headers, `.ai/sessions/SESSION-20261223-03.md`, `.ai/` indexes.
- **Verification**:
  - Red: `python tests/unit_tests.py -k test_masm_indirect_branch_reg -q` -> FAILED (1 failed, `AS012: undefined symbol 'rax'/'r11'/'r15'`).
  - Green: `python tests/unit_tests.py -k test_masm_indirect_branch_reg -q` -> Ran 1 tests, OK.
  - Full Debug & Release `cmake --build` + `ctest -j 8`: 324/324 passed in each config (2 expected Windows skips: `macho64_e2e`, `elf32_e2e`), 0 warnings.
  - Pre-commit gates (`check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py`, `check_context_budget.py --boot`, `format.py --check`): all passed.
- **Deviations**: none. Sibling `a->asm86` / 16-bit-ternary audit findings (`lang_asm_parse.c:938`, `lang_asm_masm_proc.c`, `lang_asm_eval.c:831`) were reported separately to the user rather than mixed into this L0 card.
