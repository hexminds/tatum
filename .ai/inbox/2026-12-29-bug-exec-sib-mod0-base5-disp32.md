---
title: "Bug report: exec.c decode_modrm misses disp32 for SIB mod=0, base=5 (e.g. C6 04 25)"
from: tatum-playground
to: tatum
date: 2026-12-29
status: Open
severity: High (breaks absolute disp32 memory operands encoded with SIB)
---

# Bug report: `decode_modrm` misses `disp32` for `mod == 0 && rm == 4 && (sib & 7) == 5`

## 1. Summary

In `src/exec.c`, `decode_modrm()` handles the SIB `mod == 0 && (sib & 7) == 5` case by setting `base = 16` (no base register), **without** setting `dbytes = 4` to fetch the required 32-bit displacement.

As a result, any instruction using SIB disp32-only absolute addressing (such as `mov byte [0xB8000], 0x41` encoded as `C6 04 25 00 80 0B 00 41`) executes with `ea = 0`, `disp = 0`, fails to consume the 4-byte displacement, reads the first byte of `disp32` as `imm8`, advances `ip` by only 4 bytes instead of 8, and silently writes `0x00` to address `0x00000000`.

## 2. Location

- File: `src/exec.c`
- Function: `decode_modrm()`
- Lines: `949-970` (as of `tatum` `0eb73035`)

```c
        if (rm_low == 4) {
            ...
            if (mod == 0 && (sib & 7) == 5) {
                base = 16; /* no base */
                /* BUG: dbytes is not set to 4 here */
            }
        } else {
            base = out->rm;
        }

        uint64_t disp = 0;
        int dbytes = 0;
        if (mod == 0 && rm_low == 5) {
            dbytes = 4;
            ...
        } else if (mod == 1) {
            dbytes = 1;
        } else if (mod == 2) {
            dbytes = 4;
        }
```

## 3. Minimal Reproducer (observed via `wasm/smoke.test.ts`)

Assembly (32-bit flat mode, `org = 0x1000`):

```asm
mov byte [0xB8000], 0x41
hlt
```

Assembled bytes (9 bytes):

```text
C6 04 25 00 80 0B 00 41   ; 8 bytes
F4                        ; 1 byte
```

Observed execution (single step from `ip = 0x1000`):

- Pre-step: `ip = 4096 (0x1000)`, bytes = `198, 4, 37, 0` (`C6 04 25 00`)
- `tatum_embed_cpu_step` returns `rc = 0` (`OK`), `halted = 0`, `writes = 0`
- Post-step: `rip = 4100 (0x1004)` (**+4 bytes instead of +8!**)
- Memory at `0xB8000`: `[0, 0, 0, 0]` (expected `[0x41, 0, 0, 0]`)
- Next step attempts to decode `0x80 0x0B 0x00 0x41` and returns `rc = 1`.

## 4. Suggested Fix

Initialize `dbytes = 0;` before the `if (rm_low == 4)` block and set `dbytes = 4;` inside `if (mod == 0 && (sib & 7) == 5)` (or check `(mod == 0 && rm_low == 4 && base == 16)` when setting `dbytes = 4`). Also verify `disp` is zero-extended / sign-extended appropriately per Intel SDM Vol. 2 Table 2-3 (for 32-bit flat mode, `0x000B8000` is identical under both; for 64-bit mode, disp32 is sign-extended to 64 bits).

## 5. Acceptance Criteria

1. In 32-bit flat mode, `mov byte [0xB8000], 0x41` (`C6 04 25 00 80 0B 00 41`) advances `rip` by 8, writes `0x41` to `0xB8000`, and triggers the memory-write callback for `addr = 0xB8000, new_byte = 0x41`.
2. In 64-bit mode, SIB `mod=0 base=5` (`[disp32]` or `[disp32 + reg*scale]`) consumes 4 displacement bytes and sign-extends `disp32` to 64 bits.
