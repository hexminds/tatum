---
card_id: TC-377
title: P24-M8 rom8086 16-bit regression and Phase P24 Windows close-out
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0073]
related_inv: [INV-01, INV-08]
---

# TC-377 P24-M8: `rom8086` 16-Bit Regression & Phase P24 Windows Close-Out

## Goal

1. Cross-check `tatum --syntax=nasm -f bin` against all 14 `matum/tests/rom8086` cases (including Bochs execution) without external `nasm`.
2. Add a 64 KB BIOS `rom8086` flat-binary regression test (`test_rom8086_64k_bios`) to `tests/unit_tests.py` (`TestTimes`).
3. Leave a cross-repo handoff note in `matum/.ai/inbox/TATUM-20261215-rom8086.md` and close out Phase P24 Windows scope (`M5`, `M6`, `M8` complete; `M7` deferred) in EN/ZH docs.

## Basis

- `docs/plan/roadmap.md` §14 (Phase P24 M8)
- `matum/tests/rom8086/test.py` (14/14 PASS verified via `tatum --syntax=nasm -f bin` + Bochs)

## Change Level & Rationale

L0: Adds a Python regression test and updates roadmap/status/log/session docs + cross-repo `.ai/inbox/` note without changing any C code or public contracts.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `tests/unit_tests.py`: Add `test_rom8086_64k_bios` in `TestTimes` testing `bits 16`, `org 0`, `lodsb`, `out 0xE9, al`, `times 0FFF0h - ($ - $$) db 0`, `jmp 0F000h:start`, and `times 65536 - ($ - $$) db 0`.
- `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`: Mark P24 Windows scope complete (`M5`/`M6`/`M8` via `TC-374`/`TC-376`/`TC-377`; `M7` deferred).
- `docs/development-status.md`, `docs/zh-Hans/development-status.md`, `docs/development-log.md`, `docs/zh-Hans/development-log.md`, `.ai/sessions/SESSION-20261215-18.md`: Record `TC-377` and P24 Windows completion.
- `C:\Users\marcv\src\hexminds\matum\.ai\inbox\TATUM-20261215-rom8086.md`: Cross-repo handoff note for `matum`.

### 2. Approach

Reuse `TestTimes._asm()` in `tests/unit_tests.py` (which invokes `tatum --syntax=nasm -f bin`) to assert exact 65536-byte length and `0xEA 00 00 00 F0` reset vector at `0xFFF0`.

### 3. Compatibility & Impact

Zero impact on existing tests, CLI contracts, or generated outputs.

### 4. Rejected Alternative

Copying all 14 `matum` `.mtm` fixtures into `tatum` was rejected because `tatum` tests the assembler layer directly (`rom8086` `.mtm` compilation is owned by `matum`).

### 5. Verification

1. Run `unit_python` (and full Debug/Release `ctest -E "^web_demo_smoke$"`).
2. Run all doc, version, index, and context-budget gates.

## Whitelist

- `tests/unit_tests.py`
- `docs/plan/roadmap.md`
- `docs/zh-Hans/plan/roadmap.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`
- `.ai/task-cards/TC-377-p24-m8-rom8086-closeout.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `C:\Users\marcv\src\hexminds\matum\.ai\inbox\TATUM-20261215-rom8086.md`
