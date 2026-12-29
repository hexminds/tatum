---
card_id: TC-496
title: "Attach bmi2 to the excavator named CPU model row"
status: Done
level: L1
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0297]
related_req: [FR-062]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-496 — Attach `bmi2` to the `excavator` named CPU model row

## Goal

Close the data-row omission recorded in the `bmi2` audit: attach the existing `bmi2` capability
key to the `excavator` named CPU model row in `tools/cpus.dat` so that assembler encoding gating,
execution-engine `BMI2` gating (`ADR-0297`), and `CPUID.(EAX=07H, ECX=0):EBX[8]` all agree with
AMD Family 15h fourth-generation (Excavator) hardware.

## Basis

- Hardware evidence: GCC `-march=bdver4` (= AMD Family 15h 4th generation / Excavator) ISA superset
  explicitly includes `BMI` and `BMI2` (GCC x86 Options; GCC 4.9 Excavator enablement), whereas
  `bdver1`/`bdver2`/`bdver3` (Bulldozer/Piledriver/Steamroller) include `BMI` only. Real CPUID
  dumps for Athlon X4 845 (Family 15h Model 60h, Carrizo) and A10-9700 (Model 65h, Bristol Ridge)
  report `bmi1`, `bmi2`, `avx2`, `movbe`, `rdrand`, `fsgsbase`.
- Data source: `tools/cpus.dat:82` (`bmi2 BMI2 bmi1 ext 32` under `[isa]`);
  `tools/cpus.dat:233` (`excavator` named CPU model row, already carrying parent `bmi1`).
- Execution gate: `src/exec.c:3845`, `3906`, `3930`, `3983` (`GATE_FEAT(CPU_FEAT_BMI2)`), per
  `ADR-0297` (Accepted, Phase 15).
- CPUID mapping: `src/exec.c:1192` (`if (feat_has(p, CPU_FEAT_BMI2)) b |= 1u << 8;`,
  i.e. leaf 7 subleaf 0 `EBX[8]`), per `ADR-0284` D4.
- Invariants: INV-01 (spec / implementation / test agreement), INV-02 (generated artifacts
  regenerated only), INV-03 (data-table-driven instruction behavior).

## Change Level and Rationale

**L1** (no ADR required): pure data-row attachment using an existing `[isa]` key on an existing
named CPU model row. Zero change to `[isa]` key definitions, bit indices, parent DAG, public
headers, CLI contract, diagnostic codes, or generated-artifact contract — identical to the
`TC-495` / `TC-491` precedents. Yellow zone: implementation may not start until this card is
`Confirmed` (owner approved the design proposal on 2026-12-29).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tools/cpus.dat`: append `,bmi2` to the `isa` list of the `excavator` named CPU model row
     (one row, one token).
   - `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerate via
     `python tools/gen_cpu_tables.py` (never hand-edited, INV-02).
   - `tests/unit/test_exec.c`: extend `phase15_profile_gating` with one `excavator` BMI2
     acceptance assertion (`bzhi32`, `C4 E2 70 F5 C2` → `EXEC_OK`), alongside the existing
     `piledriver` BMI1-only and `sandybridge` rejection assertions.
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerate via
     `python tools/gen_ai_index.py` at close-out.
2. **Approach**: append-only capability attachment on an existing model row; no `[isa]` key,
   bit-index, or parent-DAG change, no new CPU model, no C implementation change. Because `bmi2`
   has parent `bmi1` and `excavator` already contains `bmi1` in its closure, the generated
   `CPU_FEAT_BMI2` bit (bit 32) is the only bit added to the `excavator` mask. It propagates
   through the existing `cpu_lookup()` / `feat_has()` path shared by the encoder and `src/exec.c`.
3. **Compatibility and impact**:
   - `excavator` now exposes `CPU_FEAT_BMI2` in both assembler gating and execution gating, and
     `CPUID` leaf 7 subleaf 0 `EBX[8]` becomes set for that profile, matching hardware.
   - Zero change to all other named profiles (including `bulldozer`, `piledriver`,
     `steamroller`, `zen*`), zero change to existing assembly bytes, public headers, CLI
     options, diagnostic codes, or Golden files.
4. **Rejected alternatives and why**:
   - *Also attaching `avx2` / `fsgsbase` / `pclmul` to `excavator` in this card*: these are
     separate hardware-supported omissions, but each enables an independent instruction family
     and CPUID bit; bundling them would widen the change beyond the audited `bmi2` attachment.
     Deferred to a separate card if requested. (`movbe` and `rdrand` are already implied by
     `excavator`'s `bmi1` parent closure and need no row token.)
   - *Attaching `bmi2` to `bulldozer` / `piledriver` / `steamroller`*: those Family 15h
     generations have `BMI` (BMI1) only; GCC `bdver1`–`bdver3` do not enable `BMI2`. Adding it
     would falsely permit unsupported instructions.
   - *Changing `src/exec.c` CPUID mapping*: checked `src/exec.c:1192` — `EBX[8]` is the correct
     architectural bit for BMI2; no code change is warranted.
5. **Verification method**:
   - `python tools/gen_cpu_tables.py --check` (generated tables stay in sync).
   - `test_exec` case `phase15_profile_gating` — expected value derived from GCC `bdver4` ISA
     superset, real Excavator CPUID flags (`bmi2` = `CPUID.(EAX=7,ECX=0):EBX[8]`), and
     `ADR-0297`.
   - Full T3 (`python tools/verify.py --force`), matching the `TC-495` close-out basis.

## Files Allowed to Change (whitelist)

- `tools/cpus.dat`
- `src/lang_cpu_tables.h`
- `src/lang_cpu_tables.c`
- `tests/unit/test_exec.c`
- `.ai/task-cards/TC-496-cpus-dat-bmi2-excavator.md`
- `.ai/sessions/SESSION-20261229-37.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- Adding, removing, or renumbering `[isa]` keys, bit indices, or parent DAG edges in
  `tools/cpus.dat`.
- Adding or modifying other CPU model rows (including `avx2`/`fsgsbase`/`pclmul` on
  `excavator`, or `bmi2` on `bulldozer`/`piledriver`/`steamroller`) in this card.
- Hand-editing `src/lang_cpu_tables.h` / `src/lang_cpu_tables.c` or any generated artifact
  (INV-02).
- Changing public headers, CLI options, diagnostic codes, `src/exec.c` CPUID mappings, or
  any Golden file.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` — `phase15_profile_gating`, adding one
  `excavator` `bzhi32` (`C4 E2 70 F5 C2`) `EXEC_OK` acceptance assertion.
- Red-phase command and expected failure: `python tools/verify.py --only "test_exec|test_tatum_embed"`
  — `phase15_profile_gating` fails on the new `excavator` assertion (`EXEC_ERR_UD` instead of
  `EXEC_OK`) before `tools/cpus.dat` is edited.
- Failure paths: existing `sandybridge` rejection (`EXEC_ERR_UD`), `piledriver` BMI1-only
  rejection (`EXEC_ERR_UD`), `rorx_vvvv` pre-gate `EXEC_ERR_UNSUPPORTED`, and `haswell` /
  `zen` acceptance assertions remain unchanged.

## Acceptance

- [x] Card promoted to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4).
- [x] Red phase: `python tools/verify.py --only "test_exec|test_tatum_embed"` — `test_exec`
      failed at `tests/unit/test_exec.c:9961` (`exec_step(&g_cpu) == EXEC_OK`), 1 of 6147 checks
      failed; `test_tatum_embed` passed.
- [x] Green phase: same command — `test_exec` and `test_tatum_embed` both 100% passed (0 failures).
- [x] Full verification per `AGENTS.md` §2.2 (data-row / executioner row: `gen_cpu_tables.py --check`,
      `test_exec`, full Debug/Release T3 — Debug 344/344, Release 344/344).
- [x] Generated artifacts regenerated by `tools/gen_cpu_tables.py` and passing `--check`.
- [x] `.ai` indexes regenerated by `python tools/gen_ai_index.py`.
- [x] No new compiler warnings; no changes outside the whitelist.
- [ ] Commit message contains a type prefix and a number anchor (awaiting owner authorization).

## Documents to Sync

- [ ] `docs/development-status.md` (chronicle row for the close-out session)
- [ ] `docs/development-log.md` (append-only chronicle entry)
- [ ] No English design/specification document change: `ADR-0297` stays Accepted with its
      `CPU_FEAT_BMI2` gate unchanged; `docs/design-execution-engine.md` §6.12 / §10 need no edit.

## Actual Changes / Deviations (fill in when done)

- `tools/cpus.dat`: appended `,bmi2` to the `excavator` named CPU model row.
- `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
  `python tools/gen_cpu_tables.py` (115 features, 62 cpus, 276 registers); `excavator` mask
  `0x00440802F1FFFFFF` → `0x00440803F1FFFFFF` (only `CPU_FEAT_BMI2`, bit 32, added).
- `tests/unit/test_exec.c`: extended `phase15_profile_gating` with one `excavator` `bzhi32`
  (`C4 E2 70 F5 C2`) `EXEC_OK` acceptance assertion.
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`; handoff recorded in `.ai/sessions/SESSION-20261229-37.md`.
- TDD evidence: red `python tools/verify.py --only "test_exec|test_tatum_embed"` →
  `test_exec.c:9961` failed, 1 of 6147 checks; green same command → 100% passed.
  Full T3 (`python tools/verify.py --force`): 8 docs-only gates OK, Debug 344/344,
  Release 344/344 (2 host-conditional skips: `elf32_e2e`, `macho64_e2e`).
- Deviations: none. Commit not made (awaiting owner authorization).
