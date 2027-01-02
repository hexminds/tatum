---
title: "Headless C11 embedding API Phase 21: 8086 BCD/decimal adjust (L2)"
adr_id: ADR-0321
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0321 Headless C11 Embedding API Phase 21: 8086 BCD/Decimal Adjust (L2)

- **Status**: Accepted (2027-01-02; owner approved via "批准")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with the six 8086 BCD / decimal
  adjust instructions in 16/32-bit modes: `DAA` (`0x27`), `DAS` (`0x2F`), `AAA` (`0x37`),
  `AAS` (`0x3F`), `AAM imm8` (`0xD4 ib`), and `AAD imm8` (`0xD5 ib`), rejecting 64-bit mode
  per Intel SDM Vol. 2, with unit tests in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c` and document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0287` (Phase 5 `#DE` delivery), `ADR-0320`
  (Phase 20), `TC-551`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

Legacy 16-bit DOS/BIOS routines and 32-bit arithmetic compatibility tests still use the six
8086 BCD/ASCII adjustment instructions (`DAA`, `DAS`, `AAA`, `AAS`, `AAM`, `AAD`). Currently
`src/exec.c` rejects all six with `EXEC_ERR_UNSUPPORTED`.

### Examples

Positive (16/32-bit modes):

```nasm
bits 16
mov ax, 0x0905          ; AL=05, AH=09
add al, 0x09            ; AL=0E
aaa                     ; 37: AX = 0x0A04, AF = CF = 1
mov al, 0x25
add al, 0x47            ; AL=6C
daa                     ; 27: AL = 0x72, AF = 1, CF = 0
mov al, 0x2F
aam 10                  ; D4 0A: AH = 4, AL = 7 (47 / 10)
mov ax, 0x0407
aad 10                  ; D5 0A: AX = 0x002F (4 * 10 + 7)
```

Negative:

```nasm
bits 64
daa                     ; 27 -> EXEC_ERR_UNSUPPORTED (invalid in 64-bit mode)
bits 16
aam 0                   ; D4 00 -> #DE (EXEC_ERR_DIVIDE or real-mode IVT vector 0)
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, CLI option, result code, or diagnostic code is added.

### D1 — Mode boundary and prefixes

- All six opcodes (`0x27`, `0x2F`, `0x37`, `0x3F`, `0xD4`, `0xD5`) are valid only in 16-bit and
  32-bit modes (`md.bits != 64`) and reject `LOCK`/`REP` (`EXEC_ERR_UNSUPPORTED`).
- In 64-bit mode all six return `EXEC_ERR_UNSUPPORTED` with zero state change (per Intel SDM
  Vol. 2: invalid in 64-bit mode).
- All six are baseline `i8086` (no new `CpuDef` feature key). Upper bits of `RAX`/`EAX` above
  the modified `AL`/`AX` register are preserved.

### D2 — `DAA` (`0x27`) and `DAS` (`0x2F`)

Exact Intel SDM Vol. 2 pseudocode using `old_al = AL`, `old_cf = CF`, `old_af = AF`:

- **`DAA`**:
  - `CF = 0` initially.
  - If `((old_al & 0x0F) > 9) || old_af`: `AL = (old_al + 6) & 0xFF`,
    `CF = old_cf || (old_al + 6 > 0xFF)`, `AF = 1`; else `AF = 0`.
  - If `(old_al > 0x99) || old_cf`: `AL = (AL + 0x60) & 0xFF`, `CF = 1`.
  - Update `SF`, `ZF`, `PF` from final 8-bit `AL`. (`OF` unchanged / undefined.)
- **`DAS`**:
  - `CF = 0` initially.
  - If `((old_al & 0x0F) > 9) || old_af`: `AL = (old_al - 6) & 0xFF`,
    `CF = old_cf || (old_al < 6)`, `AF = 1`; else `AF = 0`.
  - If `(old_al > 0x99) || old_cf`: `AL = (AL - 0x60) & 0xFF`, `CF = 1`.
  - Update `SF`, `ZF`, `PF` from final 8-bit `AL`. (`OF` unchanged / undefined.)

### D3 — `AAA` (`0x37`) and `AAS` (`0x3F`)

Exact Intel SDM Vol. 2 pseudocode:

- **`AAA`**:
  - If `((AL & 0x0F) > 9) || AF`: `AX = (AX + 0x0106) & 0xFFFF`, `AF = 1`, `CF = 1`;
    else `AF = 0`, `CF = 0`.
  - `AL = AL & 0x0F`. (`OF`, `SF`, `ZF`, `PF` unchanged / undefined.)
- **`AAS`**:
  - If `((AL & 0x0F) > 9) || AF`: `AX = (AX - 0x0106) & 0xFFFF`, `AF = 1`, `CF = 1`;
    else `AF = 0`, `CF = 0`.
  - `AL = AL & 0x0F`. (`OF`, `SF`, `ZF`, `PF` unchanged / undefined.)

### D4 — `AAM imm8` (`0xD4 ib`) and `AAD imm8` (`0xD5 ib`)

- Fetch `imm8` via `NEED(1)` / `FETCH8(imm8)`.
- **`AAM imm8`**:
  - If `imm8 == 0`: deliver `#DE` through the existing `raise_fault(c, 0, snap_ip, &ip,
    EXEC_ERR_DIVIDE)` helper (flat/32-bit returns `EXEC_ERR_DIVIDE` with rollback; segmented
    16-bit delivers IVT vector 0 and returns `EXEC_ERR_FAULT`).
  - Else: `AH = AL / imm8`, `AL = AL % imm8`; update `SF`, `ZF`, `PF` from 8-bit `AL`.
    (`OF`, `AF`, `CF` unchanged / undefined.)
- **`AAD imm8`**:
  - `temp = (AL + (AH * imm8)) & 0xFF`, `AL = temp`, `AH = 0`; update `SF`, `ZF`, `PF` from
    8-bit `AL`. (`OF`, `AF`, `CF` unchanged / undefined.)

## 3. Alternatives considered and rejected

1. **Restrict `AAM`/`AAD` to `imm8 == 0x0A` only**: rejected — Intel SDM Vol. 2 specifies the
   general `imm8` base form (used by assemblers and base-conversion routines).
2. **Allow the six opcodes in 64-bit mode**: rejected — invalid (`#UD`) in 64-bit mode per
   Intel SDM Vol. 2.
3. **Also bundle `SALC` (`0xD6`)**: rejected — undocumented opcode outside Intel SDM Vol. 2.

## 4. Consequences

### Positive

- Completes the classic 8086 integer/BCD instruction coverage in `tatum_embed`.
- Zero ABI, `TatumEmbedCpuState`, CLI, or diagnostic-code changes.

### Negative / Risks

- Undefined flags (`OF` on `DAA`/`DAS`; `OF`/`SF`/`ZF`/`PF` on `AAA`/`AAS`; `OF`/`AF`/`CF` on
  `AAM`/`AAD`) are left unchanged for determinism (INV-08), which may differ from specific
  silicon revisions.

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase21_daa_das`: carry/aux-carry edge cases (low nibble `>9`, `AF=1`, `old_al > 0x99`,
      `CF=1`, wraparound), `SF`/`ZF`/`PF`, upper-bit preservation.
    - `phase21_aaa_aas`: adjust and non-adjust branches, `AX` carry/borrow, `AL` high-nibble
      masking, `AF`/`CF`.
    - `phase21_aam_aad`: base 10 and non-10 bases (e.g. 16, 8), `AAM 0` `#DE` (flat
      `EXEC_ERR_DIVIDE` rollback and segmented 16-bit IVT vector 0 `EXEC_ERR_FAULT`),
      truncation rollback, `SF`/`ZF`/`PF`.
    - `phase21_bcd_rejections`: all six opcodes rejected in 64-bit mode with zero state change.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase21_public_contract`: 16-bit `add/aaa`, `add/daa`, `aam 10`, `aad 10` end-to-end
      via the public embedding API.
- Expected values derived from Intel SDM Vol. 2 (`DAA`, `DAS`, `AAA`, `AAS`, `AAM`, `AAD`).
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
