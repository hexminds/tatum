---
title: "Headless C11 embedding API Phase 23: near Jcc rel16, MOVNTI, and UD0/UD1 (L2)"
adr_id: ADR-0323
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0323 Headless C11 Embedding API Phase 23: Near `Jcc rel16`, `MOVNTI`, and `UD0`/`UD1` (L2)

- **Status**: Accepted (2027-01-02; owner approved via "批准")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with near 16-bit conditional
  jumps `0F 80..8F` (`Jcc rel16` in 16-bit mode and `66`-prefixed 32-bit mode), non-temporal
  integer store `0F C3` (`MOVNTI m32/m64, r32/r64`, `sse2`-gated), and architectural undefined
  opcodes `0F B9` (`UD1`) / `0F FF` (`UD0`) routed through `raise_ud`, with unit tests in
  `tests/unit/test_exec.c` and `tests/unit/test_tatum_embed.c` and document sync in
  `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0286` (Phase 4 `#UD` delivery), `ADR-0291`
  (Phase 9 `UD2`), `ADR-0322` (Phase 22), `TC-553`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

After `ADR-0322` (Phase 22), three small, high-value two-byte `0F` integer/control-flow gaps
remain in `src/exec.c`:

1. `0F 80..8F` (`Jcc rel16`): `src/exec.c` unconditionally rejects `0F 80..8F` when
   `md.bits == 16`, and still fetches a 4-byte `rel32` when `66` selects 16-bit operand size
   in 32-bit mode.
2. `0F C3` (`MOVNTI m32/m64, r32/r64`): standard `SSE2` integer store instruction commonly
   emitted in memory-copy and low-level runtime stubs, with no vector state involved.
3. `0F B9` (`UD1`) and `0F FF` (`UD0`): explicitly documented alongside `UD2` (`0F 0B`) in
   Intel SDM Vol. 2 and `tools/insns.dat` as deterministic `#UD` traps.

## 6. Examples

Positive:

```nasm
bits 16
jz near .target         ; 0F 84 xx xx: Jcc rel16 (i386-gated in 16-bit mode)
movnti [bx], eax        ; 0F C3 07: store 32-bit EAX to [DS:BX] (SSE2)
ud1                     ; 0F B9: raises #UD (real-mode IVT[6] or EXEC_ERR_UD)
ud0                     ; 0F FF: raises #UD (real-mode IVT[6] or EXEC_ERR_UD)

bits 64
movnti [rdi], rax       ; 48 0F C3 07: store 64-bit RAX to [RDI] (SSE2)
```

Negative:

```nasm
bits 16
cpu 8086
jz near .target         ; 0F 84 xx xx -> EXEC_ERR_UD (no CPU_FEAT_I386)

bits 32
movnti eax, ebx         ; 0F C3 C3 (mod == 3) -> EXEC_ERR_UNSUPPORTED
db 0x66, 0x0F, 0xC3, 0x03 ; mandatory-prefix conflict -> EXEC_ERR_UNSUPPORTED
lock movnti [ebx], eax  ; F0 0F C3 03 -> EXEC_ERR_UNSUPPORTED
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, `ExecResult` code, CLI option, or diagnostic code is added.

### D1 — `0F 80..8F` (`Jcc rel16` in 16-bit mode and `66`-prefixed 32-bit mode)

- Move `0F 80..8F` handling above the `md.bits == 16` rejection.
- In 16-bit mode: gate with `GATE_FEAT(CPU_FEAT_I386)`.
- Width rule (Intel SDM Vol. 2 `Jcc`):
  - `md.bits == 64`: always fetch 4-byte signed `rel32` (unchanged; `66` ignored).
  - `md.bits != 64 && md.width == 2`: fetch 2-byte signed `rel16`; when taken, compute
    `ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 2)) & 0xFFFFu` (truncating to 16
    bits per SDM Vol. 2 in both 16-bit mode and `66`-prefixed 32-bit mode).
  - `md.bits == 32 && md.width == 4`: fetch 4-byte signed `rel32` (unchanged).
- `LOCK` and `REP` remain rejected (`EXEC_ERR_UNSUPPORTED`). Flags unchanged.

### D2 — `0F C3` (`MOVNTI m32/m64, r32/r64`)

- Profile gate: `GATE_FEAT(CPU_FEAT_SSE2)`.
- Rejects `LOCK`, `REP`, and `0x66` (`EXEC_ERR_UNSUPPORTED`).
- Memory operand only (`rm.mod == 3` returns `EXEC_ERR_UNSUPPORTED`).
- Store width: `w = (md.bits == 64 && md.rex_w) ? 8 : 4`.
- In segmented 16-bit mode with `rm.addr_w == 4`, checks `rm.addr > 0x10000u - (uint32_t)w`
  -> `EXEC_ERR_MEM_RANGE`.
- Writes `reg_get(c, rm.reg, w)` to memory via existing `mem_put_seg`/`mem_put` helpers with
  full bounds check and write-log tracking.
- Flags unchanged. Non-temporal caching hint is a deterministic no-op in offline execution.

### D3 — `0F B9` (`UD1`) and `0F FF` (`UD0`)

- Rejects `LOCK` and `REP` (`EXEC_ERR_UNSUPPORTED`).
- Profile gate: `GATE_FEAT(CPU_FEAT_I80186)` (matching `tools/insns.dat` lines 2586–2589;
  when the profile is older, `#UD` is raised anyway).
- Calls `raise_ud(c, snap_ip, &nip)` immediately after fetching `0F B9` / `0F FF`, handling
  both bare (`0F B9` / `0F FF`) and ModRM (`0F B9 /r` / `0F FF /r`) encodings without
  touching memory and pushing `snap_ip` in segmented 16-bit real mode (`EXEC_ERR_FAULT`), or
  returning `EXEC_ERR_UD` with zero state change in flat/32/64-bit modes.
- Matches the existing `UD2` (`0F 0B`) dispatch pattern in `src/exec.c`.

## 3. Alternatives considered and rejected

1. **Require ModRM byte fetch on `UD0`/`UD1`**: rejected — bare `0F B9` and `0F FF` are valid
   encodings in `tools/insns.dat` (`FIXED.0FB9`/`FIXED.0FFF`), and Intel SDM Vol. 2 raises
   `#UD` without accessing memory or advancing `IP`.
2. **Allow `66 0F 80..8F` to select `rel16` in 64-bit mode**: rejected — in 64-bit mode,
   near `Jcc` uses `rel32` (not `rel16`).
3. **Skip `SSE2` gate on `MOVNTI`**: rejected — `MOVNTI` is gated on `sse2` in both Intel
   SDM Vol. 2 and `tools/insns.dat`.

## 4. Consequences

### Positive

- Unblocks real-mode and `a16`/`o16` 32-bit `Jcc rel16` stubs, `MOVNTI` memory-copy stubs,
  and `UD0`/`UD1` trap paths with zero ABI changes.

### Risks

- `66 0F 80..8F` in 32-bit mode changes from silently fetching `rel32` to the SDM-compliant
  `rel16` masked to `0xFFFF`. Covered by targeted unit tests.

## 5. Verification plan

- TDD red-before-green unit tests in `tests/unit/test_exec.c`:
  - `phase23_jcc_rel16` (16-bit flat/segmented taken & not-taken, `i8086` `#UD`, 32-bit
    `66 0F 80..8F` truncation to `0xFFFF`, 64-bit `0F 80..8F` still `rel32`).
  - `phase23_movnti` (32-bit `m32,r32`, 64-bit `m64,r64`, segmented 16-bit `m32,r32`,
    `0x66`/`mod==3`/`LOCK`/`REP` rejections, `sse2` gate, bounds check).
  - `phase23_ud0_ud1` (`0F B9`/`0F FF` flat `EXEC_ERR_UD`, segmented 16-bit vector-6
    `EXEC_ERR_FAULT` pushing `snap_ip`, `LOCK`/`REP` rejections).
- Public embedding contract tests in `tests/unit/test_tatum_embed.c`
  (`cpu_phase23_public_contract`).
- Windows Debug/Release builds and tests + `python tools/verify.py --gates-only`.
