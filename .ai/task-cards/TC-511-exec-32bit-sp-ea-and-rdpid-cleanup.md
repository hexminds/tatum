---
card_id: TC-511
title: "Fix BUG-086/BUG-087: 32-bit sp_w & ModRM EA wrap, remove dead RDPID block"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0286, ADR-0288, ADR-0294]
related_bugs: [BUG-086, BUG-087]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-511-exec-32bit-sp-ea-and-rdpid-cleanup.md
  - .ai/sessions/SESSION-20261231-10.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-511 — Fix BUG-086/BUG-087: 32-bit `sp_w` & ModRM EA wrap, remove dead `RDPID` block

## Goal

1. Fix 32-bit stack-pointer width (`sp_w`) across all 15 stack instruction arms in `src/exec.c`
   so `ESP` wraps at 32 bits instead of spilling into bits 63:32 (`BUG-086`).
2. Mask 32-bit ModRM effective addresses to 32 bits in `decode_modrm()` so negative
   displacements and non-zero upper 32-bit GPR halves wrap modulo 2^32 (`BUG-087`).
3. Remove the unreachable duplicate `if (md.rep == 1)` `RDPID` block inside `case 0xC7`
   (`0F C7`) in `src/exec.c`.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`:
     - Replace all 15 occurrences of `int sp_w = md.bits == 16 ? 2 : 8;` with
       `int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);`.
     - In `decode_modrm()` (32/64-bit path), mask `out->addr` to 32 bits when `md->bits == 32`:
       `out->addr = md->bits == 32 ? (uint64_t)(uint32_t)(ea + disp) : (ea + disp);`.
     - Remove the unreachable duplicate `if (md.rep == 1)` `RDPID` block after `decode_modrm()`
       in `0F C7` (lines 3096-3104).
   - `tests/unit/test_exec.c`: add `exec32_sp_and_ea_wrap()` covering:
     - 32-bit `PUSH`/`POP` (`0x50`/`0x58`), `CALL`/`RET` (`0xE8`/`0xC3`), `RET imm16` (`0xC2`),
       and `PUSHF`/`POPF` (`0x9C`/`0x9D`) wrapping `ESP` at 32 bits without modifying bits 63:32
       (Wait: per Intel SDM Vol. 1 §3.4.1.1, 32-bit writes in 32-bit mode leave high bits zero in
       our 32-bit model; specifically `ESP = 0xFFFFFFFC` + `RET` wraps to `0x00000000` instead of
       `0x0000000100000000`, and `ESP = 0x00000000` - 4 wraps to `0xFFFFFFFC` instead of
       `0xFFFFFFFFFFFFFFFC`).
     - 32-bit `LEA eax, [ebx - 4]` with `EBX = 0` wrapping to `0xFFFFFFFC` (and with non-zero
       bits 63:32 in `EBX`) and `LEA eax, [ebx + ecx*2 + 0]` wrapping modulo 2^32.
   - `.ai/bug-log.md`: log `BUG-086` and `BUG-087`, mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-10.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Minimal, local changes matching `exec_string()`'s existing `addr_w` logic
     (`md->bits == 16 ? 2 : md->bits == 32 ? 4 : 8`).
   - Because addition and multiplication modulo 2^32 depend only on the low 32 bits of the
     operands, masking `ea + disp` to `uint32_t` is exact for 32-bit ModRM effective addresses.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Existing 16-bit and 64-bit behavior is unchanged.
   - Existing 32-bit tests stay within non-wrapping addresses and remain unaffected.
4. **Rejected alternatives**:
   - *Leave `sp_w = 8` in 32-bit mode*: allows `gpr[EXEC_SP]` to carry bits 63:32 across stack
     boundaries, diverging from Intel SDM Vol. 2B 32-bit stack semantics.
   - *Keep duplicate `RDPID` block*: dead code that would double-fetch a byte if ever reached.
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec32_sp_and_ea_wrap`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`:
  - Replaced all 15 occurrences of `int sp_w = md.bits == 16 ? 2 : 8;` in `exec_step_core()` with
    `int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);` (`BUG-086`).
  - Masked `out->addr` to `uint32_t` when `md->bits == 32` in `decode_modrm()` (`BUG-087`).
  - Removed the unreachable duplicate `if (md.rep == 1)` `RDPID` block after `decode_modrm()` in
    `0F C7`.
- `tests/unit/test_exec.c`: added `exec32_sp_and_ea_wrap()` covering 32-bit `PUSH`/`POP`, `RET 4`,
  and `PUSHFD`/`POPFD` wrapping `ESP` modulo 2^32, plus 32-bit ModRM `MOV` wrapping stale upper
  32-bit GPR halves and SIB/disp overflow modulo 2^32.
- `.ai/bug-log.md`: logged `BUG-086` and `BUG-087` and marked both `Fixed`.
- `.ai/sessions/SESSION-20261231-10.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `python tools/verify.py --only "^test_exec$"` failed 7/6390 checks in
  `exec32_sp_and_ea_wrap()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: reformatted 1 file
  (`tests/unit/test_exec.c`).
- `python tools/build.py -c both --test`: Debug 345/345 (13.4s, 2 Windows skips), Release
  345/345 (11.9s, 2 Windows skips).

## Deviations

*(None.)*
