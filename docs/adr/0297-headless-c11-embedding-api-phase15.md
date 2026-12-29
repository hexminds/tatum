---
title: "Headless C11 embedding API Phase 15: VEX3 GPR map 0F3A/pp extension and BMI2 (BZHI, MULX, PDEP, PEXT, RORX, SARX, SHLX, SHRX) (L2)"
adr_id: ADR-0297
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0297 Headless C11 Embedding API Phase 15: VEX3 GPR `0F3A`/`pp` extension and `BMI2` (`BZHI`, `MULX`, `PDEP`, `PEXT`, `RORX`, `SARX`, `SHLX`, `SHRX`) (L2)

- **Status**: Accepted (2026-12-29; owner approved via "批准")
- **Date**: 2026-12-29
- **Scope**: Extend the existing `case 0xC4:` VEX 3-byte GPR prefix decoder in `src/exec.c`
  to support `mmmmm == 3` (`0F3A`) and `pp` values `1`/`2`/`3` (`66`/`F3`/`F2`), and add
  all eight `BMI2` instructions (`BZHI`, `MULX`, `PDEP`, `PEXT`, `RORX`, `SARX`, `SHLX`,
  `SHRX`) gated on `CPU_FEAT_BMI2`, plus unit tests and document sync.
- **Related**: `ADR-0296` (Phase 14, VEX3 `C4` GPR decoder + `BMI1`), `ADR-0289` D5
  (`GATE_FEAT`), `ADR-0287` (`mul_u64`), `ADR-0281`, `TC-494`, INV-01, INV-02, INV-05,
  INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0296` (Phase 14) introduced the minimal VEX 3-byte (`C4`) GPR prefix decoder in
`src/exec.c` restricted to `mmmmm == 2` (`0F38`) and `pp == 0` (`NP`) for `BMI1`. The
remaining VEX-encoded GPR bit-manipulation family in the x86 ISA is `BMI2`, whose eight
instructions are all present in `tools/insns.dat` (lines 3590–3605) and gated by the
existing `CPU_FEAT_BMI2` key in `tools/cpus.dat`:

- `BZHI`, `PDEP`, `PEXT`, `MULX`, `SARX`, `SHLX`, `SHRX` use `mmmmm == 2` (`0F38`) with
  `pp` values `0` (`NP`), `1` (`66`), `2` (`F3`), or `3` (`F2`).
- `RORX` uses `mmmmm == 3` (`0F3A`), `pp == 3` (`F2`), reserved `vvvv == 1111b`, and an
  `imm8` rotate count.

Adding `BMI2` requires zero public header, `ExecCpu`, `TatumEmbedCpuState`, result code,
CLI, diagnostic, or generated-table changes.

## 2. Decision

All parts are L2: new execution-time VEX3 map/`pp` decoding, whitelist opcodes, semantics,
and per-instruction CPU profile gating.

### D1 — Extend `case 0xC4:` VEX3 GPR prefix decoder for `0F3A` and `pp` `0..3`

1. Keep existing Phase 14 guards: 32/64-bit modes only (`md.bits == 16` returns
   `EXEC_ERR_UNSUPPORTED`), reject legacy prefixes combined with `C4`
   (`md.op66 || md.rex || md.rep || md.lock`), reject 32-bit `LES`
   (`cpu->bits != 64 && (b1 & 0xC0) != 0xC0`), reject `vex_l != 0`, and reject
   `vex_w != 0 && cpu->bits != 64`.
2. Widen the map guard from `mmmmm != 2` to `mmmmm != 2 && mmmmm != 3`.
3. Remove the top-level `pp != 0` rejection and enforce the exact valid `pp` per opcode:
   - `mmmmm == 2` (`0F38`):
     - `F2` (`ANDN`, `BMI1`): `pp == 0` only.
     - `F3` (`BLSR`/`BLSMSK`/`BLSI`, `BMI1`): `pp == 0` only (ModRM-first preserved).
     - `F5` (`BMI2`): `pp == 0` (`BZHI`), `pp == 2` (`PEXT`), `pp == 3` (`PDEP`); `pp == 1`
       returns `EXEC_ERR_UNSUPPORTED`.
     - `F6` (`BMI2`): `pp == 3` (`MULX`) only; other `pp` return `EXEC_ERR_UNSUPPORTED`.
     - `F7`: `pp == 0` (`BEXTR`, `BMI1`); `pp == 1` (`SHLX`, `BMI2`), `pp == 2` (`SARX`,
       `BMI2`), `pp == 3` (`SHRX`, `BMI2`).
   - `mmmmm == 3` (`0F3A`):
     - `F0` (`RORX`, `BMI2`): `pp == 3` (`F2`) and raw `vvvv == 1111b` (i.e. inverted
       `((~b2 >> 3) & 0x0F) == 0`); any other `pp`, opcode, or non-zero inverted `vvvv`
       returns `EXEC_ERR_UNSUPPORTED` before gating.
4. **Out of scope**: 2-byte VEX (`C5`), `XOP`/`TBM`, `EVEX`/`APX`, vector AVX, and `LES`.

### D2 — `BMI2` whitelist and semantics (SDM Vol.2)

All eight instructions require `CPU_FEAT_BMI2` (`GATE_FEAT(CPU_FEAT_BMI2)`).

| Instruction | Encoding | Destination / Sources | Result | Flags (SDM Vol.2) |
| --- | --- | --- | --- | --- |
| `BZHI` | `VEX.NDS3.L0.NP.0F38 F5 /r` | `reg = bzhi(r/m, vvvv)` | `index = vvvv[7:0]`; if `index >= wbits`, `dst = src`, `CF = 1`; else `dst = src & ((1ULL << index) - 1)`, `CF = 0` (`index == 0` -> `0`) | `OF=0, CF=(index>=wbits), SF=msb, ZF=(dst==0)`; `AF`/`PF` unchanged |
| `PDEP` | `VEX.NDS.L0.F2.0F38 F5 /r` | `reg = pdep(vvvv, r/m)` | deposit contiguous low bits of `vvvv` into positions where `r/m` has 1s; other bits 0 | none affected |
| `PEXT` | `VEX.NDS.L0.F3.0F38 F5 /r` | `reg = pext(vvvv, r/m)` | extract bits of `vvvv` where `r/m` has 1s into contiguous low bits of `dst`; upper bits 0 | none affected |
| `MULX` | `VEX.NDS.L0.F2.0F38 F6 /r` | `reg:vvvv = (EDX\|RDX) * r/m` | unsigned double-width product; reuse `mul_u64` for 64-bit; write `lo` to `vvvv` then `hi` to `reg` (if `reg == vvvv`, `hi` wins) | none affected |
| `SHLX` | `VEX.NDS3.L0.66.0F38 F7 /r` | `reg = r/m << (vvvv & cmask)` | `cmask = (md.width == 8) ? 63 : 31`, masked to `md.width` | none affected |
| `SARX` | `VEX.NDS3.L0.F3.0F38 F7 /r` | `reg = (signed)r/m >> (vvvv & cmask)` | arithmetic shift right preserving sign bit of `md.width`; no UB for `cnt == 0` | none affected |
| `SHRX` | `VEX.NDS3.L0.F2.0F38 F7 /r` | `reg = r/m >> (vvvv & cmask)` | logical shift right masked to `md.width` | none affected |
| `RORX` | `VEX.L0.F2.0F3A F0 /r ib` | `reg = ror(r/m, imm8 & cmask)` | rotate right by `cnt = imm8 & cmask`; `cnt == 0` returns `src & mask` | none affected |

Rules:
1. Run `GATE_FEAT(CPU_FEAT_BMI2)` immediately after validating `(mmmmm, pp, vop)` (and
   `vvvv == 1111b` for `RORX`), before `DECODE_RM()` / `imm8` fetch / operand memory access.
2. For `RORX`, fetch `imm8` (`NEED(1)`) after `DECODE_RM()` and before `rm_get` (or after
   `rm_get` — wait: fetch `imm8` before `rm_get` so truncation takes precedence over
   memory bounds, matching other immediate forms in `src/exec.c`).
3. `PDEP` and `PEXT` use portable C11 loops over `wbits` bits with shift amounts strictly
   `< wbits` (no compiler intrinsics, no UB, INV-05/INV-08).
4. `SARX` performs sign extension explicitly via `uint64_t` arithmetic/fill (no
   implementation-defined signed right shift, INV-08).
5. `MULX` writes `vvvv` first, then `rm.reg`, matching SDM Vol.2 Vol.2B `MULX` when both
   destination operands name the same register.
6. In 64-bit mode, 32-bit `reg_set(..., 4, ...)` follows the existing `src/exec.c`
   convention (consistent with `ADR-0296` D2 rule 6 and Phases 1–14).
7. Undefined flags per SDM Vol.2 (`AF`/`PF` on `BZHI`) are left unchanged, matching
   `BMI1` in `src/exec.c`.

### D3 — Public ABI and generated tables

No public header, `TatumEmbedCpuState` field, `ExecCpu` field, result code, CLI option,
diagnostic code, or generated table changes.

## 3. Alternatives considered and rejected

1. **Use compiler intrinsics / host BMI2 instructions (`_pdep_u64`, etc.)**: rejected —
   violates INV-05 (C11 stdlib only) and INV-08 (cross-platform determinism).
2. **Add `C5` (2-byte VEX) or `XOP`/`TBM` in the same ADR**: rejected — neither is used by
   `BMI2`; keeping the scope focused makes review and verification clean.
3. **Modify `reg_set` to zero-extend 32-bit writes in 64-bit mode**: rejected — would
   alter Phases 1–14 behavior and belongs in its own ADR if ever wanted.

## 4. Consequences

### Positive

- Completes the full `BMI2` family on top of `ADR-0296`'s VEX3 GPR decoder.
- Extends the VEX3 decoder cleanly to map `0F3A` and all four `pp` values (`NP`/`66`/`F3`/`F2`).
- Zero ABI or generated-table churn; pure portable C11 (INV-05/INV-08).

### Negative / Risks

- `C5` (2-byte VEX), `XOP`/`TBM`, `EVEX`, and vector AVX remain unsupported.
- `reg_set` preserves upper 32 bits on 32-bit writes in 64-bit mode, matching existing
  `src/exec.c` phases rather than hardware zero-extension.

## 5. Review triggers

- Adding another VEX3 GPR family (e.g. `FMA` is vector-only, so next would likely be a
  non-VEX extension or `C5`/vector support under a new ADR).
- Changing `reg_set` 32-bit-in-64-bit upper-half semantics (requires its own ADR).
