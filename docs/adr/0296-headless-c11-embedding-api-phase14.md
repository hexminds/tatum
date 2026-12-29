---
title: "Headless C11 embedding API Phase 14: VEX 3-byte GPR prefix decoder and BMI1 (ANDN, BEXTR, BLSI, BLSMSK, BLSR) (L2)"
adr_id: ADR-0296
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0296 Headless C11 Embedding API Phase 14: VEX 3-byte GPR prefix decoder and `BMI1` (`ANDN`, `BEXTR`, `BLSI`, `BLSMSK`, `BLSR`) (L2)

- **Status**: Accepted (2026-12-29; owner approved via "批准")
- **Date**: 2026-12-29
- **Scope**: Minimal VEX 3-byte (`C4`) prefix decoder for non-vector GPR instructions and
  `BMI1` execution semantics (`ANDN`, `BEXTR`, `BLSI`, `BLSMSK`, `BLSR`) in `src/exec.c`,
  gated on `CPU_FEAT_BMI1`, plus unit tests and document sync.
- **Related**: `ADR-0295` (Phase 13), `ADR-0292` (Phase 10, `TZCNT`), `ADR-0289` D5
  (`GATE_FEAT`), `ADR-0281`, `TC-493`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0295` (Phase 13) noted that VEX-encoded GPR instructions (`BMI1`/`BMI2`) deserve
their own focused ADR because `src/exec.c` has no VEX prefix decoder yet. `TZCNT` (legacy
`F3 0F BC`, `CPU_FEAT_BMI1`) already landed in Phase 10 (`ADR-0292`). The remaining five
`BMI1` instructions all share the exact same encoding shape:

- 3-byte VEX (`C4`) prefix only (no 2-byte `C5` form exists for map `0F38`)
- `mmmmm == 2` (`0F38` map), `L == 0`, `pp == 0` (`NP`)
- `W0` for 32-bit GPRs, `W1` for 64-bit GPRs (64-bit mode only)
- Gated by the existing `CPU_FEAT_BMI1` key in `tools/cpus.dat`

Adding a minimal VEX3 GPR decoder and these five instructions requires zero public header,
`ExecCpu`, `TatumEmbedCpuState`, result code, CLI, diagnostic, or generated-table changes.

## 2. Decision

All parts are L2: new execution-time prefix decoding, whitelist opcodes, semantics, and
per-instruction CPU profile gating.

### D1 — Minimal VEX 3-byte (`C4`) GPR decoder; other VEX/XOP/EVEX stay out of scope

1. Handle `op == 0xC4` in `exec_step_core` in 32-bit and 64-bit modes only (`md.bits == 16`
   returns `EXEC_ERR_UNSUPPORTED`, zero state change).
2. Reject any combination with legacy prefixes (`md.op66 || md.rex || md.rep || md.lock`)
   with `EXEC_ERR_UNSUPPORTED` before consuming VEX payload bytes.
3. Fetch `b1` and `b2` (`NEED(2)`; missing bytes return `EXEC_ERR_TRUNCATED`).
4. In 32-bit mode, require `(b1 & 0xC0) == 0xC0` (otherwise `C4` is `LES`, returning
   `EXEC_ERR_UNSUPPORTED`). Ignore `R`/`X`/`B`/`vvvv[3]` in 32-bit mode (mask to 0 / 3-bit
   register indices `0..7`, per SDM Vol.2 §2.3.5).
5. Decode fields:
   - `mmmmm = b1 & 0x1F`
   - `vex_w = (b2 >> 7) & 1`
   - `vvvv = ((~b2 >> 3) & 0x0F) & (cpu->bits == 64 ? 0x0F : 0x07)`
   - `vex_l = (b2 >> 2) & 1`
   - `pp = b2 & 3`
   - `md.rex_r = (cpu->bits == 64) ? ((~b1 >> 7) & 1) : 0`
   - `md.rex_x = (cpu->bits == 64) ? ((~b1 >> 6) & 1) : 0`
   - `md.rex_b = (cpu->bits == 64) ? ((~b1 >> 5) & 1) : 0`
6. Reject unsupported VEX encodings (`mmmmm != 2`, `vex_l != 0`, `pp != 0`, or
   `vex_w != 0 && cpu->bits != 64`) with `EXEC_ERR_UNSUPPORTED`.
7. Operand width is `md.width = (cpu->bits == 64 && vex_w) ? 8 : 4`.
8. **Out of scope**: 2-byte VEX (`C5`), `BMI2` (`PDEP`/`PEXT`/`MULX`/`RORX`/`BZHI`/
   `SARX`/`SHLX`/`SHRX`), `XOP`/`TBM`, `EVEX`/`APX`, vector AVX instructions, and `LES`.

### D2 — `BMI1` whitelist and semantics (SDM Vol.2)

All five instructions require `CPU_FEAT_BMI1` (`GATE_FEAT(CPU_FEAT_BMI1)`).

| Instruction | Encoding | Destination / Sources | Result | Flags (SDM Vol.2) |
| --- | --- | --- | --- | --- |
| `ANDN` | `VEX.NDS.L0.NP.0F38 F2 /r` | `reg = (~vvvv) & r/m` | masked to `md.width` | `OF=0, CF=0, SF=msb, ZF=(dst==0)`; `AF`/`PF` unchanged |
| `BEXTR` | `VEX.NDS3.L0.NP.0F38 F7 /r` | `reg = bextr(r/m, vvvv)` | `start=ctrl[7:0], len=ctrl[15:8]` | `OF=0, CF=0, ZF=(dst==0)`; `AF`/`SF`/`PF` unchanged |
| `BLSR` | `VEX.NDD.L0.NP.0F38 F3 /1` | `vvvv = (r/m - 1) & r/m` | masked to `md.width` | `OF=0, CF=(src==0), SF=msb, ZF=(dst==0)`; `AF`/`PF` unchanged |
| `BLSMSK` | `VEX.NDD.L0.NP.0F38 F3 /2` | `vvvv = (r/m - 1) ^ r/m` | masked to `md.width` | `OF=0, CF=(src==0), SF=msb, ZF=0`; `AF`/`PF` unchanged |
| `BLSI` | `VEX.NDD.L0.NP.0F38 F3 /3` | `vvvv = (-r/m) & r/m` | masked to `md.width` | `OF=0, CF=(src!=0), SF=msb, ZF=(dst==0)`; `AF`/`PF` unchanged |

Rules:
1. Fetch the opcode byte (`NEED(1)` -> `EXEC_ERR_TRUNCATED`).
2. For `F2` (`ANDN`) and `F7` (`BEXTR`): run `GATE_FEAT(CPU_FEAT_BMI1)`, then decode ModRM
   (`DECODE_RM()`), read source `r/m` (`md.width`), compute result, write `rm.reg` via
   `reg_set(c, rm.reg, md.width, dst)`.
3. For `F3` (`BLSR`/`BLSMSK`/`BLSI`): use ModRM-first dispatch matching `0F C7`/`0F 01`/
   `0F AE` — fetch the ModRM byte first (`NEED(1)`), check `reg3 = (mb >> 3) & 7` in
   `{1, 2, 3}` (and `!md.rex_r`); reject any other value with `EXEC_ERR_UNSUPPORTED` before
   gating. Then run `GATE_FEAT(CPU_FEAT_BMI1)`, finish ModRM decoding, read `r/m`
   (`md.width`), compute result, write `vvvv` via `reg_set(c, vvvv, md.width, dst)`.
4. Any other opcode byte under `C4` map `0F38` returns `EXEC_ERR_UNSUPPORTED`.
5. `BEXTR` edge cases: if `start >= wbits || len == 0`, `dst = 0`; else let
   `avail = wbits - start`: if `len >= avail`, `dst = src >> start`, else
   `dst = (src >> start) & ((1ULL << len) - 1)`. All shifts stay strictly `< 64` (no C UB).
6. In 64-bit mode, 32-bit `reg_set(..., 4, ...)` follows the existing `src/exec.c`
   convention (consistent with `POPCNT`/`TZCNT`/`LZCNT`/`CRC32`/`MOVBE`). Wait: verify
   whether `exec.c` preserves upper 32 bits in `reg_set` — yes, line 111 masks with
   `~m | (v & m)`, matching every prior phase in this engine.
7. Undefined flags per SDM Vol.2 (`AF`/`PF` on all five; `SF` on `BEXTR`) are left
   unchanged, matching `AND`/`OR`/`XOR`/`TEST` in `src/exec.c`.

### D3 — Public ABI and generated tables

No public header, `TatumEmbedCpuState` field, `ExecCpu` field, result code, CLI option,
diagnostic code, or generated table changes.

## 3. Alternatives considered and rejected

1. **Bundle `BMI1` and `BMI2` in one ADR/card**: rejected — the owner selected Phase 14 as
   VEX3 GPR decoder + `BMI1` only, keeping the diff small and reviewable; `BMI2` can land
   cleanly on top of the same decoder in Phase 15.
2. **Decode `C5` (2-byte VEX) now**: rejected — no `BMI1`/`BMI2` instruction uses `C5`;
   `BMI1` uses `0F38` which only has a 3-byte `C4` form.
3. **Modify `reg_set` to zero-extend 32-bit writes in 64-bit mode**: rejected — that would
   alter existing engine behavior across Phases 1–13 and belongs in its own ADR if ever
   wanted.

## 4. Consequences

### Positive

- Establishes a small, reusable, deterministic VEX3 (`C4`) GPR decoder in `src/exec.c`
  ready for `BMI2` in a subsequent phase.
- Completes the `BMI1` family alongside Phase 10's `TZCNT`.
- Zero ABI or generated-table churn; pure C11 (INV-05/INV-08).

### Negative / Risks

- `C5` (2-byte VEX), `BMI2`, `XOP`/`TBM`, `EVEX`, and vector AVX remain unsupported.
- `reg_set` preserves upper 32 bits on 32-bit writes in 64-bit mode, matching existing
  `src/exec.c` phases rather than hardware zero-extension.

## 5. Review triggers

- Adding `BMI2` (reuses D1's decoder, extends `pp` to `F2`/`F3`/`66` and `mmmmm` to `3` for
  `RORX`).
- Changing `reg_set` 32-bit-in-64-bit upper-half semantics (requires its own ADR).
