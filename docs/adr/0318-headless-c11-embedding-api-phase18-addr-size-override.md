---
title: "Headless C11 embedding API Phase 18: 0x67 address-size override prefix (L2)"
adr_id: ADR-0318
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0318 Headless C11 Embedding API Phase 18: `0x67` Address-Size Override Prefix (L2)

- **Status**: Accepted (2027-01-02; owner approved via "确认")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) to accept the `0x67`
  address-size override prefix across 16/32/64-bit modes (`decode_modrm`, `moffs` `A0..A3`,
  string instructions `A4..A7`/`AA..AF`, `XLAT` `D7`, `LOOPcc` `E0..E2`, and `JCXZ`/`JECXZ`/
  `JRCXZ` `E3`), with unit tests in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c`, and document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0284` (Phase 2 segmented real mode & CPU gating),
  `ADR-0287` (Phase 5 strings & `LOOPcc`), `ADR-0288` (Phase 6 `XLAT` & `i386` gating),
  `ADR-0316` (Phase 16 `FS:`/`GS:` bases), `ADR-0317` (Phase 17), `TC-548`, INV-01, INV-05,
  INV-07, INV-08.

## 1. Background and problem

`src/exec.c` currently rejects the `0x67` address-size override prefix unconditionally in
32/64-bit modes (`EXEC_ERR_UNSUPPORTED` at the prefix loop) and does not recognize `0x67` in
16-bit mode. As a result, `ExecCpu` cannot execute:

- `jrcxz` / `jecxz` / `loop` with 32-bit `ECX` in 64-bit mode (`67 E3`, `67 E2`) or 16-bit `CX`
  in 32-bit mode.
- 32-bit ModRM/SIB addressing (`[eax+ebx*4+disp]`, EIP-relative `[eip+disp32]`) in 64-bit mode
  or 32-bit addressing in 16-bit mode (common in bootloaders and unreal/real-mode stubs).
- String instructions (`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`), `moffs` (`A0..A3`), and `XLAT`
  using overridden `addr_w`.

`ADR-0317` §3 explicitly deferred `0x67` to its own ADR because it cross-cuts every
addressing path.

### Examples

Positive:

```nasm
bits 64
mov eax, [ebx+ecx*4+8]  ; 67 8B 44 8B 08: 32-bit EA zero-extended to 64 bits
mov eax, [rel foo]      ; (with 67) EIP-relative: (uint32_t)(next_rip + disp32)
a32 jecxz .done         ; 67 E3 xx: tests ECX (not RCX)
a32 loop .again         ; 67 E2 xx: decrements ECX (zero-extends to RCX)
a32 lodsb               ; 67 AC: reads [ESI], increments ESI (zero-extends)
a32 xlatb               ; 67 D7: reads [EBX + AL]
bits 32
a16 mov eax, [bx+si]    ; 67 8B 00: 16-bit ModRM EA
a16 loop .again         ; 67 E2 xx: decrements CX (preserves upper 16 bits of ECX)
bits 16
a32 mov ax, [ebx+4]     ; 67 66? -> 67 8B 43 04 (gated on i386)
```

Negative:

```nasm
bits 16                 ; CPU profile = i8086 / i286 (no i386)
a32 mov ax, [ebx]       ; 67 8B 03 -> EXEC_ERR_UD (or real-mode vector 6)
```

## 2. Decision

All items are L2 (new prefix and addressing semantics in `src/exec.c`). No new public API
field, `TatumEmbedCpuState` field, CLI option, result code, or diagnostic code is added.

### D1 — `StepMode.addr_w` and prefix decoding

Add `int addr_w;` (and `int op67;`) to `StepMode` in `src/exec.c`:

- Default `addr_w`: `2` in 16-bit mode, `4` in 32-bit mode, `8` in 64-bit mode.
- When `0x67` is seen (repeated `0x67` prefixes are idempotent, never toggling back):
  - 16-bit mode: `addr_w = 4`, `op67 = 1` (requires `CPU_FEAT_I386`, gated via `raise_ud`
    before instruction execution when a CPU profile is attached).
  - 32-bit mode: `addr_w = 2`, `op67 = 1`.
  - 64-bit mode: `addr_w = 4`, `op67 = 1`.
- Stack pointer width (`sp_w`), operand width (`md.width`), and instruction fetch pointer
  width remain controlled by `md.bits`, `0x66`, and `REX.W` as before.

### D2 — `decode_modrm` driven by `md->addr_w`

Replace `md->bits == 16` with `md->addr_w == 2` in `decode_modrm`:

- When `md->addr_w == 2` (16-bit mode default, or 32-bit mode with `0x67`):
  - Use the Intel SDM Vol. 2 Table 2-1 16-bit ModRM table (`BX`/`BP`/`SI`/`DI`, `disp16`),
    wrapping `out->addr` to `(uint16_t)(base + d)`.
  - `defseg = SS` for BP-based forms (`rm_low` in `{2, 3, 6}` except `mod == 0 && rm_low == 6`);
    otherwise `DS`. Segment override applies as today.
- When `md->addr_w != 2` (32/64-bit default, or 16-bit mode with `0x67`, or 64-bit mode with
  `0x67`):
  - Use ModRM + SIB + `disp8`/`disp32`.
  - Register width for `base` and `index` is `md->addr_w` (`4` for `addr_w == 4`, `8` for
    `addr_w == 8`).
  - For `mod == 0 && rm_low == 5`:
    - In 64-bit mode (`md->bits == 64`): RIP/EIP-relative (`base = 17`), per Intel SDM Vol. 2
      §2.2.1.6 — when `addr_w == 4`, `(uint32_t)(*ip + disp)` is zero-extended to 64 bits.
    - In 16/32-bit mode (`md->bits != 64`): absolute `disp32` (`base = 16`).
  - When `md->bits == 64` and `addr_w == 4`, compute `ea32 = (uint32_t)(ea + disp)` first,
    then add 64-bit `fs_base`/`gs_base` if `FS:`/`GS:` override is active (per Intel SDM
    Vol. 2 §2.2.1.6).
  - When `md->bits == 32`, wrap `out->addr` to `(uint64_t)(uint32_t)(ea + disp)`.
  - When `md->bits == 16` with `addr_w == 4` (32-bit address in real mode): keep the full
    32-bit `out->addr` (no truncation to 16 bits in `decode_modrm`). In flat mode it indexes
    `mem` directly with normal `mem_size` bounds check; in segmented 16-bit mode, `rm_get`/
    `rm_put` use `out->addr` directly if `addr_w == 4` and reject accesses extending past
    `0xFFFF` with `EXEC_ERR_MEM_RANGE` (preserving the 64 KiB real-mode segment limit).

### D3 — Non-ModRM address-sized instructions

Replace `md.bits`-derived address widths with `md.addr_w` in:

- `A0..A3` (`MOV AL/AX/EAX/RAX, moffs` and reverse): fetch `aw = md.addr_w` bytes. In 64-bit
  mode with `addr_w == 4`, add `fs_base`/`gs_base` after the 32-bit offset.
- `exec_string` (`A4..A7`, `AA..AF`): `SI`/`DI`/`CX` register width and mask use `md->addr_w`.
- `D7` (`XLAT`/`XLATB`): base register (`BX`/`EBX`/`RBX`) and offset wrap use `md.addr_w`.
- `E0..E2` (`LOOPNE`/`LOOPE`/`LOOP`) and `E3` (`JCXZ`/`JECXZ`/`JRCXZ`): loop counter register
  (`CX`/`ECX`/`RCX`) and mask use `md.addr_w`. Note that in 64-bit mode with `addr_w == 4`,
  `reg_set(cpu, EXEC_CX, 4, count)` zero-extends `ECX` into `RCX` (standard x86-64 rule).

### D4 — Interactions and scope boundaries

- `CPU_FEAT_I386` gate for `op67` in 16-bit mode runs through `raise_ud` (so segmented 16-bit
  mode delivers `#UD` vector 6 when the profile lacks `i386`; flat mode returns `EXEC_ERR_UD`).
- `0x67` combined with `0xF0` (`LOCK`), `0x66`, `REX`, `0xF2`/`0xF3`, or `0x64`/`0x65` works
  orthogonally in any prefix order.
- Note on `EXEC_STEP_WRITE_CAP` and rollback: no changes to snapshot or write-log logic.
- VEX (`C4`) remains unaffected (no `0x67` interaction change).

## 3. Alternatives considered and rejected

1. **Support `0x67` only in 64-bit mode (`addr_w = 4`)**: rejected — leaves 32-bit `a16` and
   16-bit `a32` broken while sharing 90% of the exact same `StepMode.addr_w` refactor.
2. **Allow 16-bit segmented mode with `0x67` offsets > `0xFFFF` (unreal mode)**: rejected —
   real-mode segment limits are 64 KiB unless descriptor caches are modeled; flat mode
   already supports linear addresses above 64 KiB via `exec_init_mem`.
3. **Toggle `addr_w` on repeated `0x67` prefixes**: rejected — contradicts Intel SDM Vol. 2
   §2.1.1 (prefixes of the same group are idempotent, not toggling).

## 4. Consequences

### Positive

- Closes the last major legacy prefix gap in `ExecCpu`, unblocking 32-bit-index code in
  64-bit mode, 16-bit ModRM in 32-bit mode, and `a32` real-mode stubs.
- Zero ABI, `TatumEmbedCpuState`, CLI, or diagnostic-code changes.

### Negative / Risks

- `decode_modrm` handles one extra mode combination (`bits == 16 && addr_w == 4` and
  `bits == 64 && addr_w == 4`); mitigated by focused unit tests for every combination.

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase18_addr67_modrm`: 64-bit `a32` ModRM/SIB + zero-extend + EIP-relative + `FS:`/`GS:`
      base added post-truncation; 32-bit `a16` ModRM (`[bx+si]`, `[bp+disp8]`, `[disp16]`);
      16-bit `a32` ModRM/SIB (flat >64 KiB + segmented 64 KiB limit check); repeated `67 67`.
    - `phase18_addr67_non_modrm`: `moffs` (`A0..A3`), `MOVS`/`STOS`/`LODS` (`REP`), `XLAT`,
      `LOOP`/`LOOPE`/`LOOPNE`, `JCXZ`/`JECXZ`/`JRCXZ` across `64->32`, `32->16`, `16->32`.
    - `phase18_addr67_cpu_gate`: 16-bit `0x67` under `i8086`/`i286` raises `EXEC_ERR_UD`
      (and vector-6 `#UD` in segmented mode); succeeds under `i386`.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase18_public_contract`: assemble & step 64-bit `a32` addressing + `jecxz` +
      `loop` end-to-end.
- Expected values derived from Intel SDM Vol. 2 §2.1.1 / §2.1.5 / §2.2.1.6.
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
