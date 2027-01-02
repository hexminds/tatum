---
title: "Headless C11 embedding API Phase 16: FSGSBASE and 64-bit FS/GS segment bases (L2)"
adr_id: ADR-0316
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0316 Headless C11 Embedding API Phase 16: `FSGSBASE` and 64-Bit `FS`/`GS` Segment Bases (L2)

- **Status**: Accepted (2027-01-02; owner approved via "确认")
- **Date**: 2027-01-02
- **Scope**: Add 64-bit `fs_base` and `gs_base` architectural registers to `ExecCpu` (`src/exec.{h,c}`),
  append them to the versioned `TatumEmbedCpuState` snapshot (`include/tatum/tatum_embed.h`,
  `src/tatum_embed.c`), execute `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`,
  64-bit mode only, gated on `CPU_FEAT_FSGSBASE`), and support `64`/`65` (`FS:`/`GS:`) segment
  override prefixes in 64-bit mode, with unit tests and document sync.
- **Related**: `ADR-0281` (Phase 1), `ADR-0285` (Phase 3, `TatumEmbedCpuState` `struct_size`
  contract), `ADR-0289` D5 (`GATE_FEAT`), `ADR-0291`/`ADR-0292`/`ADR-0293` (`0F AE` dispatch),
  `ADR-0298` (`CPUID` leaf 7 `EBX[0] = FSGSBASE`, whose D3 explicitly deferred execution to a
  separate ADR), `TC-546`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Background and problem

`ADR-0298` aligned `CPUID.(EAX=07H,ECX=0):EBX[0]` with `CPU_FEAT_FSGSBASE` for profiles carrying
`fsgsbase` (`cpu excavator`, `cpu fsgsbase`), while explicitly deferring execution of the four
`FSGSBASE` instructions (`tools/insns.dat` lines 2667–2674) to a separate ADR. Today in
`src/exec.c`:

1. `ExecCpu` has no `fs_base` or `gs_base` storage, and `TatumEmbedCpuState` only exposes the
   16-bit `seg[4]` (`CS`/`DS`/`ES`/`SS`) registers.
2. `F3 0F AE /0..3` (`RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE`) falls through the `0F AE`
   handler instead of executing with `CPU_FEAT_FSGSBASE` gating.
3. In 64-bit mode, `0x64` (`FS:`) and `0x65` (`GS:`) segment-override prefixes are rejected as
   `EXEC_ERR_UNSUPPORTED`, preventing TLS/per-CPU memory-access sequences such as
   `wrfsbase rax; mov rbx, [fs:8]` from running in `tatum-playground` or unit tests.

### Examples

Positive (64-bit `FSGSBASE` with `FS:` override on a profile carrying `fsgsbase`):

```nasm
bits 64
wrfsbase rax          ; F3 48 0F AE D0: fs_base = rax
mov [fs:8], rbx       ; 64 48 89 1C 25 08 00 00 00: store at fs_base + 8
rdfsbase rcx          ; F3 48 0F AE C1: rcx = fs_base
```

Negative (profile lacking `fsgsbase` or non-64-bit mode):

```nasm
bits 64
cpu sandybridge
rdfsbase rax          ; EXEC_ERR_UD (no CPU_FEAT_FSGSBASE)
bits 32
rdfsbase eax          ; EXEC_ERR_UNSUPPORTED (64-bit only)
```

## 2. Decision

All parts are L2: new execution-engine state, whitelist opcodes, 64-bit `FS`/`GS` override
semantics, and an appended field pair on the `struct_size`-versioned `TatumEmbedCpuState`.

### D1 — `fs_base` and `gs_base` state in `ExecCpu` and `TatumEmbedCpuState`

- Add `uint64_t fs_base;` and `uint64_t gs_base;` to `ExecCpu` (`src/exec.h`), initialized to `0`
  by `exec_init_mem` (and therefore by `tatum_embed_cpu_reset`).
- Append `uint64_t fs_base;` and `uint64_t gs_base;` at the end of `TatumEmbedCpuState`
  (`include/tatum/tatum_embed.h`). Existing callers passing a smaller `struct_size` remain
  source- and binary-compatible under the `ADR-0285` D5 prefix-copy rule: trailing fields read
  as `0` on `set_state` and are not written on `get_state`.
- No new public function, CLI option, result code, or diagnostic code is added.

### D2 — `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`)

In the `0F AE` handler (`src/exec.c`), before the existing `FXSAVE`/`FXRSTOR` path:

- Match `md.rep == 1 && mod == 3 && raw_reg >= 0 && raw_reg <= 3`, where
  `raw_reg = (mb >> 3) & 7` (`REX.R` is ignored for this encoding) and
  `rm_idx = (mb & 7) | (md.rex_b ? 8 : 0)`.
- Require 64-bit mode (`md.bits == 64`); in 16-bit and 32-bit modes return `EXEC_ERR_UNSUPPORTED`
  with zero state change.
- Gate on `GATE_FEAT(CPU_FEAT_FSGSBASE)` (raises `EXEC_ERR_UD` when the active profile lacks
  `fsgsbase`; truncated ModRM still reports `EXEC_ERR_TRUNCATED` first via `NEED(1)`).
- Operand width is `w = md.rex_w ? 8 : 4` (per SDM Vol.2, `FSGSBASE` operates on `r32` or `r64`,
  matching `tools/insns.dat` lines 2667–2674; no 16-bit form exists).
- Semantics (flags unchanged):
  - `/0` (`RDFSBASE`): `reg_set(cpu, rm_idx, w, c->fs_base);` (`w == 4` zero-extends low 32 bits
    to 64 bits).
  - `/1` (`RDGSBASE`): `reg_set(cpu, rm_idx, w, c->gs_base);`
  - `/2` (`WRFSBASE`): `c->fs_base = reg_get(cpu, rm_idx, w);` (`w == 4` writes zero-extended
    low 32 bits).
  - `/3` (`WRGSBASE`): `c->gs_base = reg_get(cpu, rm_idx, w);`
- `CR4.FSGSBASE` privilege gating and non-canonical-address `#GP` checks remain out of scope
  (matching `ExecCpu`'s unprivileged flat model, which does not model `CR4` or `#GP`).

### D3 — 64-bit `FS:` (`0x64`) and `GS:` (`0x65`) segment-override prefixes

- In the 64-bit prefix loop (`md.bits == 64` inside `md.bits != 16`), accept `0x64` (`FS`,
  `md.seg_override = 4`) and `0x65` (`GS`, `md.seg_override = 5`); last prefix wins.
- In 32-bit mode, `0x64`/`0x65` continue to return `EXEC_ERR_UNSUPPORTED` (unchanged).
- In 64-bit mode, when `md.seg_override` is `4` or `5`, effective linear addresses computed by
  `decode_modrm` and `moffs` (`A0..A3`) add `c->fs_base` or `c->gs_base` (unsigned 64-bit
  wrap), subject to the existing `mem_range_ok` bounds check and write rollback.

### D4 — Snapshot rollback and reset

- `exec_step` snapshots `fs_base`/`gs_base` alongside registers so any failed step restores both
  bases unchanged.
- `tatum_embed_cpu_reset` zeroes both bases.

## 3. Alternatives considered and rejected

1. **Keep `fs_base`/`gs_base` internal-only (no `TatumEmbedCpuState` update)**: rejected —
   callers such as `tatum-playground` need to inspect and restore `FS`/`GS` bases for time-travel
   debugging and TLS setup, and `TatumEmbedCpuState` already has `struct_size` versioning for
   non-breaking appends.
2. **Add separate `tatum_embed_cpu_get/set_fs_base` functions instead of extending
   `TatumEmbedCpuState`**: rejected — duplicates state-snapshot logic and fails to keep
   `get_state`/`set_state` atomic.
3. **Also support `0x64`/`0x65` in 32-bit mode**: rejected — 32-bit mode has no GDT/LDT segment
   descriptor bases in `ExecCpu`, so there is no architecturally valid base to apply.
4. **Do not implement `0x64`/`0x65` overrides yet**: rejected — without them, `WRFSBASE` /
   `WRGSBASE` can only be round-tripped through `RDFSBASE`/`RDGSBASE` and cannot back `[fs:off]`
   TLS accesses in 64-bit programs.

## 4. Consequences

### Positive

- Closes the `ADR-0298` D3 gap: `CPUID` leaf 7 `EBX[0]` and execution semantics now agree for
  `cpu excavator` and `cpu fsgsbase`.
- Enables realistic 64-bit TLS and kernel per-CPU demos (`wrfsbase`/`wrgsbase` + `[fs:...]` /
  `[gs:...]`) in `tatum-embed` consumers.
- Preserves full backwards compatibility with callers using a smaller `TatumEmbedCpuState`
  `struct_size`.

### Negative / Risks

- `CR4.FSGSBASE` and canonical-address `#GP` are not modeled, consistent with the rest of
  `ExecCpu`.
- Slightly larger `ExecCpu` and `TatumEmbedCpuState` structs (+16 bytes each).

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`: `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` at 32-bit (`r32`,
    zero-extension) and 64-bit (`r64`) operand widths, `REX.B` (`r8`–`r15`), flags unchanged,
    `CPU_FEAT_FSGSBASE` gating (`EXEC_ERR_UD` on profiles without `fsgsbase`, pass on
    `fsgsbase`/`excavator`), 16/32-bit rejection, truncation precedence, 64-bit `FS:`/`GS:`
    `[fs:disp]`/`[gs:reg+disp]`/`moffs` read/write and bounds rollback.
  - `tests/unit/test_tatum_embed.c`: `TatumEmbedCpuState` `fs_base`/`gs_base` round-trip,
    older smaller `struct_size` prefix compatibility, reset zeroing, and `wrfsbase` +
    `mov [fs:off]` end-to-end step test.
- Expected values derived from Intel SDM Vol.2 (`RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE`)
  and `tools/insns.dat` lines 2667–2674.
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
