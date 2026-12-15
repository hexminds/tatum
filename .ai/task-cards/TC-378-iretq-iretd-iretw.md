---
card_id: TC-378
title: Add iretw, iretd, and iretq instruction forms to insns.dat
level: L1
status: Completed
owner: funnyddq
created: 2026-12-16
confirmed: 2026-12-16
completed: 2026-12-16
related_adr: [ADR-0001, ADR-0021, ADR-0031]
related_inv: [INV-01, INV-02, INV-03, INV-08]
---

# TC-378: Add `iretw`, `iretd`, and `iretq` Instruction Forms

## Goal

Support `iretq` (`48 CF` in 64-bit mode, rejected in 16/32-bit modes), `iretd` (`66 CF` in 16-bit, `CF` in 32/64-bit), and `iretw` (`CF` in 16-bit, `66 CF` in 32/64-bit) in `tools/insns.dat` so `--syntax=masm -f win64` and `--syntax=nasm`/`tatum` encode `iretq` as `48 CF` while keeping `iret` as `CF`.

## Basis

- User report: `tatum --syntax=masm -f win64` fails with `error[AS121]: unsupported instruction 'iretq'`, while `iret` encodes as 32-bit `CF`.
- `tools/insns.dat` lines 2599, 2602 (`cdqe` `FIXED.m64.4898`, `cqo` `FIXED.m64.4899`) and lines 2783, 2790–2797 (`iret`, `pushf`/`pushfw`/`pushfd`/`pushfq`).
- Intel SDM & NASM/iced-x86 verification: `CF` (`iret`/`iretd` in 32/64-bit), `66 CF` (`iretw`), `48 CF` (`iretq`).

## Change Level & Rationale

L1: Pure Level-1 data rows added to `tools/insns.dat` + regenerated `src/lang_insn_tables.h`, without altering C encoder logic or public CLI contracts.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `tools/insns.dat`: Add `iretw` (`FIXED.o16.CF`), `iretd` (`FIXED.o32.CF`), and `iretq` (`FIXED.m64.48CF`) immediately after `iret` (`FIXED.CF`).
- `src/lang_insn_tables.h`: Regenerate via `python tools/gen_insn_tables.py`.
- `tests/unit/test_lang_asm.c`: Add positive tests for `iretw`/`iretd`/`iretq` in 16/32/64-bit modes and negative tests rejecting `iretq` in 16/32-bit modes.
- `tests/unit_tests.py`: Add `TestMasmSyntax.test_masm_win64_iretq` verifying `--syntax=masm -f win64` emits `CF` for `iret` and `48 CF` for `iretq`.

### 2. Approach

Follow the existing `FIXED.o16`/`FIXED.o32`/`FIXED.m64.48<opc>` pattern used by `pushfw`/`pushfd` and `cdqe`/`cqo`.

### 3. Compatibility & Impact

`iret` (`FIXED.CF`) remains unchanged (`CF`), and existing disassembler matching for `CF` (`iret`), `66 CF` (`iretw`), and `48 CF` (`iretq`) aligns with `iced-x86`.

### 4. Rejected Alternative

Special-casing `iretq` in C code (`lang_asm_*.c`) was rejected as violating INV-03 (ADR-0001: table-driven instruction encoding).

### 5. Verification

1. Add failing tests in `tests/unit/test_lang_asm.c` and `tests/unit_tests.py`; observe `AS121`.
2. Add rows to `tools/insns.dat`, run `python tools/gen_insn_tables.py` and `python tests/check_insn_tables.py`.
3. Cross-check bytes against NASM & `iced-x86`; run `nasm_diff.py`, `iced_check.py`, and full Debug/Release `ctest -E "^web_demo_smoke$"`.

## Whitelist

- `tools/insns.dat`
- `src/lang_insn_tables.h`
- `tools/nasm_unimplemented.dat`
- `src/lang_asm_reserved.h`
- `tests/unit/test_lang_asm.c`
- `tests/unit_tests.py`
- `.ai/task-cards/TC-378-iretq-iretd-iretw.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- Added `iretw` (`FIXED.o16.CF`), `iretd` (`FIXED.o32.CF`), and `iretq` (`FIXED.m64.48CF`) to `tools/insns.dat` and regenerated `src/lang_insn_tables.h` (`1873` mnemonics, `4243` forms).
- Regenerated `tools/nasm_unimplemented.dat` and `src/lang_asm_reserved.h` via `python tools/gen_nasm_unimplemented.py` (`459 missing`) so `nasm_unimplemented_gen` passes.
- Verified Debug & Release `ctest -E "^web_demo_smoke$"` (`308/308` passed, 3 non-Windows E2E skipped).
