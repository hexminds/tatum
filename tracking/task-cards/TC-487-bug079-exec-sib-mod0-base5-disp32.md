---
card_id: TC-487
title: "Fix BUG-079: exec.c decode_modrm misses disp32 for SIB mod=0, base=5"
level: L0
status: Done
owner: funnyddq
created: 2026-12-29
updated: 2026-12-29
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: []
related_bugs: [BUG-079]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-487-bug079-exec-sib-mod0-base5-disp32.md
  - .ai/sessions/SESSION-20261229-28.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
  - .ai/inbox/2026-12-29-bug-exec-sib-mod0-base5-disp32.md
---

# TC-487 — Fix BUG-079: `exec.c` `decode_modrm` misses `disp32` for SIB `mod=0, base=5`

## Goal

Fix the missing `dbytes = 4` displacement fetch in `decode_modrm()` (`src/exec.c`) when
`mod == 0 && rm_low == 4 && (sib & 7) == 5` (SIB `disp32`-only / `[disp32 + index*scale]`
addressing), reported by `tatum-playground` in
`.ai/inbox/2026-12-29-bug-exec-sib-mod0-base5-disp32.md`.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: declare `int dbytes = 0;` before the `if (rm_low == 4)` block in
     `decode_modrm()`, and set `dbytes = 4;` inside `if (mod == 0 && (sib & 7) == 5)`.
   - `tests/unit/test_exec.c`: add unit test cases in `exec32_sib_and_disp32()` /
     `exec64_rex_r_and_sib()` covering:
     - 32-bit flat `mov byte [0xB8000], 0x41` (`C6 04 25 00 80 0B 00 41`) advances `ip` by 8 and
       writes `0x41` at `0xB8000` (using an appropriately sized flat memory buffer or testing
       `[0x2050]` and `0xB8000`).
     - 64-bit SIB `mod=0 base=5` (`[disp32]` and `[disp32 + reg*scale]`) consumes 4 displacement
       bytes and sign-extends `disp32` to 64 bits (verified via `lea` so negative sign-extended
       `disp32` can be asserted directly without allocating a 4 GiB buffer).
   - `tests/unit/test_tatum_embed.c`: add an embedding API regression test for 32-bit flat
     `mov byte [0xB8000], 0x41` verifying `rc == 0`, `rip == 0x1008`, memory at `0xB8000 == 0x41`,
     and the memory-write callback receives `addr = 0xB8000, new_byte = 0x41`.
   - `.ai/bug-log.md`: record `BUG-079` and update status to `Fixed` upon completion.
   - `.ai/inbox/2026-12-29-bug-exec-sib-mod0-base5-disp32.md`: remove after sending receipt to
     `../tatum-playground/.ai/inbox/`.
   - `.ai/sessions/SESSION-20261229-28.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: handoff record and regenerated indexes.
2. **Approach**: minimal one-line semantic fix matching Intel SDM Vol. 2A Table 2-3 (SIB
   `base=5, mod=00` encodes `[scaled index] + disp32` with no base register). Reuse the existing
   `fetch_le` + `sign_extend(d, 4)` path immediately below in `decode_modrm()`.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Fixes broken execution of all 32-bit and 64-bit instructions using SIB `mod=0, base=5`
     addressing (absolute `[disp32]` and `[disp32 + index*scale]`).
   - Previously these silently read `ea = 0` and failed to consume 4 bytes from the instruction
     stream.
4. **Rejected alternatives**:
   - *Separately fetch `disp32` inside the `if (mod == 0 && (sib & 7) == 5)` branch*: duplicates
     the existing `image_ok` / `fetch_le` / `sign_extend` logic already present right below it.
5. **Verification**:
   - TDD red-then-green on `test_exec` and `test_tatum_embed`.
   - Full T3 (`python tools/verify.py --force`: docs gates + Debug/Release CTest).

## Actual Changes

- `src/exec.c`: in `decode_modrm()`, declared `int dbytes = 0;` before `if (rm_low == 4)` and set
  `dbytes = 4;` inside `if (mod == 0 && (sib & 7) == 5)`.
- `tests/unit/test_exec.c`:
  - `exec32_sib_and_disp32()`: added 32-bit flat `mov byte [0xB8000], 0x41`
    (`C6 04 25 00 80 0B 00 41`) and `mov eax, [esi*4 + 0x2000]` (`8B 04 B5 00 20 00 00`).
  - `exec64_rex_r_and_sib()`: added 64-bit `lea rax, [0x12345678]`, `lea rbx, [-0x10]`
    (sign-extended to `0xFFFFFFFFFFFFFFF0`), and `lea rcx, [r8*4 - 0x20]`.
- `tests/unit/test_tatum_embed.c`: added `cpu_sib_mod0_base5_disp32_regression()` verifying
  `tatum_embed_cpu_step()` returns `TATUM_EMBED_EXEC_OK`, advances `rip` from `0x1000` to `0x1008`,
  writes `0x41` to `0xB8000`, emits one write callback `(0xB8000, 0x41)`, and halts on `hlt`.
- `.ai/bug-log.md`: logged `BUG-079` and marked `Fixed`.
- `.ai/inbox/2026-12-29-bug-exec-sib-mod0-base5-disp32.md`: removed after sending receipt to
  `../tatum-playground/.ai/inbox/`.
- `.ai/sessions/SESSION-20261229-28.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: added handoff record and regenerated indexes.

Verification: TDD red (`test_exec` 10 failed, `test_tatum_embed` 4 failed) → green (`exec|tatum_embed`
5/5 passed); full T3 executed via `python tools/verify.py --force`.

## Deviations

None.
