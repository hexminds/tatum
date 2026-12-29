---
card_id: TC-497
title: "Attach avx2, fsgsbase and pclmul to the excavator named CPU model row"
status: Done
level: L1
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0284]
related_req: [FR-062]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-497 — Attach `avx2`, `fsgsbase`, `pclmul` to the `excavator` named CPU model row

## Goal

Close the three adjacent hardware-supported omissions recorded in `TC-496` / `SESSION-20261229-37`:
attach the existing `avx2`, `fsgsbase`, and `pclmul` capability keys to the `excavator` named CPU
model row in `tools/cpus.dat`, so assembler CPU gating, generated feature bits, and the existing
execution-engine CPUID mappings agree with AMD Family 15h fourth-generation (Excavator) hardware.

## Basis

- Hardware evidence: GCC x86 Options `-march=bdver4` (= AMD Family 15h fourth generation /
  Excavator) explicitly supersets `BMI, BMI2, TBM, F16C, FMA, FMA4, FSGSBASE, AVX, AVX2, XOP,
  LWP, AES, PCLMUL, CX16, MOVBE, ...` (`bdver1`/`bdver2` already include `PCLMUL`, `bdver3` adds
  `FSGSBASE`, `bdver4` adds `AVX2` and `BMI2`). Real CPUID dumps for Athlon X4 845 (Model 60h)
  and A10-9700 (Model 65h) report `avx2`, `fsgsbase`, `pclmulqdq`, `bmi2`.
- Data source: `tools/cpus.dat` `[isa]` keys `avx2` (line 75, bit 25, parent `bmi1`), `pclmul`
  (line 94, bit 44, parent `aes`), `fsgsbase` (line 97, bit 47, parent `x86-64`); `excavator`
  row at line 233 already has `bmi1`, `aes`, and `x86-64` in its parent closure, so all three
  parent dependencies are satisfied.
- Encoder gating (`tools/insns.dat`): `avx2` gates 151 rows (e.g. `vpaddq ymm` at line 239),
  `fsgsbase` gates 8 rows (e.g. `rdfsbase`/`wrgsbase` at lines 2667–2674), `pclmul` gates 1 row
  (`pclmulqdq` at line 3521).
- Execution-engine CPUID (`src/exec.c`, per `ADR-0284` D3/D4): `CPU_FEAT_PCLMUL` → leaf 1
  `ECX[1]` (line 1146), `CPU_FEAT_AVX2` → leaf 7 subleaf 0 `EBX[5]` (line 1190).
- Expected bytes cross-checked with NASM 3.02 (`nasm -f bin`): `vpaddq ymm0, ymm1, ymm2` =
  `C5 F5 D4 C2`; `rdfsbase rax` = `F3 48 0F AE C0`; `pclmulqdq xmm0, xmm1, 0` =
  `66 0F 3A 44 C1 00`.
- Invariants: INV-01 (spec / implementation / test agreement), INV-02 (generated artifacts
  regenerated only), INV-03 (data-table-driven instruction behavior).

## Change Level and Rationale

**L1** (no ADR required): pure data-row attachment of three existing `[isa]` keys on an existing
named CPU model row. Zero change to `[isa]` key definitions, bit indices, parent DAG, public
headers, CLI contract, diagnostic codes, or generated-artifact contract — same class as
`TC-496` / `TC-495` / `TC-491`. Yellow zone: implementation starts only after this card is
`Confirmed` (owner approved on 2026-12-29 with "continue, add the three adjacent omissions").

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tools/cpus.dat`: append `,avx2,pclmul,fsgsbase` to the `isa` list of the `excavator`
     named CPU model row (one row, three existing tokens; row order kept as `avx2`, `pclmul`,
     `fsgsbase` to mirror the `[isa]` declaration order).
   - `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerate via
     `python tools/gen_cpu_tables.py` (INV-02; never hand-edited).
   - `tests/unit/test_lang_asm_reloc.c`: add three `cpu excavator` assembler acceptance
     assertions (`vpaddq ymm`, `rdfsbase rax`, `pclmulqdq`) plus three negative gating guards
     (`cpu piledriver` for AVX2/FSGSBASE, `cpu x64` for PCLMUL) next to the existing CPU-gating
     assertions.
   - `tests/unit/test_exec.c`: extend `cpuid_leaves_per_profile` with `excavator` CPUID feature
     bit assertions for leaf 1 `ECX[1]` (`PCLMUL`), leaf 7 `EBX[5]` (`AVX2`), and `EBX[8]`
     (`BMI2`, already attached by `TC-496`).
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerate via
     `python tools/gen_ai_index.py` at close-out.
2. **Approach**: append-only capability attachment on an existing model row; no `[isa]` key,
   bit-index, parent-DAG, or C implementation change. All three parent dependencies are already
   in `excavator`'s closure, so the generated `excavator` mask gains exactly bits 25 (`AVX2`),
   44 (`PCLMUL`), and 47 (`FSGSBASE`) in word 0. Propagation uses the existing `cpu_lookup()` /
   `feat_has()` / `cpu_has()` paths shared by the encoder and execution engine.
3. **Compatibility and impact**:
   - `excavator` permits AVX2 integer/256-bit, FSGSBASE, and PCLMULQDQ forms in the assembler,
     and its CPUID leaf 1 `ECX[1]` and leaf 7 `EBX[5]` become set, matching hardware.
   - Zero change to all other named profiles (including `bulldozer`, `piledriver`,
     `steamroller`, `x64`, `haswell`, `zen*`), zero change to existing assembly bytes, public
     headers, CLI options, diagnostic codes, or Golden files.
   - **Known pre-existing gap left out of scope**: `src/exec.c` `cpuid_leaf7` does not map
     `CPU_FEAT_FSGSBASE` to `EBX[0]`, and the execution engine does not implement FSGSBASE /
     AVX2 / PCLMULQDQ instruction execution. Filling the `CPU_FEAT_FSGSBASE` CPUID mapping would
     change CPUID output for every profile carrying `fsgsbase` (L2, needs ADR), so it is recorded
     as a separate follow-up rather than folded into this L1 data-row card.
4. **Rejected alternatives and why**:
   - *Also attaching `pclmul` to `piledriver` / `steamroller`*: GCC `bdver2`/`bdver3` include
     `PCLMUL`, so this looks like a real adjacent omission, but those rows are outside the
     audited `excavator` scope and would require their own evidence card and test matrix.
   - *Adding `CPU_FEAT_FSGSBASE` → `CPUID.(EAX=07H,ECX=0):EBX[0]` in `src/exec.c`*: architecturally
     correct, but it is an L2 language-visible behavior change affecting all `fsgsbase` profiles
     and would need an ADR; deferred.
   - *Adding an `avx2` execution path in `src/exec.c`*: unrelated to the CPU-profile data-row
     omission; out of scope.
5. **Verification method**:
   - `python tools/gen_cpu_tables.py --check` (generated tables stay in sync).
   - `test_lang_asm_reloc.c` CPU-gating assertions: expected bytes from NASM 3.02 and VEX/SSE
     encoding rules; negative guards confirm the gate still rejects unsupported profiles.
   - `test_exec.c` `cpuid_leaves_per_profile`: expected bit positions from the architectural
     CPUID bit definitions (`CPUID.(EAX=01H):ECX[1]` for PCLMULQDQ;
     `CPUID.(EAX=07H,ECX=0):EBX[5]` for AVX2; `EBX[8]` for BMI2), not copied from generated
     register values.
   - Full T3 (`python tools/verify.py --force`), matching the `TC-496` close-out basis.

## Files Allowed to Change (whitelist)

- `tools/cpus.dat`
- `src/lang_cpu_tables.h`
- `src/lang_cpu_tables.c`
- `tests/unit/test_lang_asm_reloc.c`
- `tests/unit/test_exec.c`
- `.ai/task-cards/TC-497-cpus-dat-excavator-avx2-fsgsbase-pclmul.md`
- `.ai/sessions/SESSION-20261229-38.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- Adding, removing, or renumbering `[isa]` keys, bit indices, or parent DAG edges in
  `tools/cpus.dat`.
- Modifying any CPU model row other than `excavator` (including `pclmul` on
  `piledriver`/`steamroller`).
- Hand-editing `src/lang_cpu_tables.h` / `src/lang_cpu_tables.c` or any generated artifact
  (INV-02).
- Changing `src/exec.c`, public headers, CLI options, diagnostic codes, `tools/insns.dat`, or
  any Golden file.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified:
  - `tests/unit/test_lang_asm_reloc.c` (CPU-gating section near line 13188): three `cpu excavator`
    `asm_ok` assertions (`vpaddq ymm0, ymm1, ymm2` = `C5 F5 D4 C2`; `rdfsbase rax` =
    `F3 48 0F AE C0`; `pclmulqdq xmm0, xmm1, 0` = `66 0F 3A 44 C1 00`) and three negative
    guards (`cpu piledriver` → `AVX2`, `cpu piledriver` → `FSGSBASE`, `cpu x64` → `PCLMUL`).
  - `tests/unit/test_exec.c` (`cpuid_leaves_per_profile`, near line 793): `excavator` leaf 1
    `ECX[1]` and leaf 7 `EBX[5]` / `EBX[8]` bit assertions.
- Red-phase command and expected failure: `python tools/verify.py --only "test_exec|test_tatum_embed|test_lang_asm_reloc"`
  — each `cpu excavator` positive assertion and the `excavator` CPUID bit assertions fail before
  `tools/cpus.dat` is edited; negative guards already pass.
- Failure paths: existing `cpu haswell\nprefetchw` / `cpu knl\nprefetchwt1` guards and all
  other `test_lang_asm_reloc` / `test_exec` assertions remain unchanged.

## Acceptance

- [x] Card promoted to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4).
- [x] Red phase recorded: targeted command fails on the new `excavator` assertions only
      (`test_exec` 2/6157 checks failed; `test_lang_asm_reloc` 3/13828 checks failed;
      `test_tatum_embed` passed).
- [x] Green phase: same command passes 100% (0 failures) after data-row update and regeneration.
- [x] Full verification per `AGENTS.md` §2.2 (data-row / executioner row: `gen_cpu_tables.py --check`,
      `test_exec`, `test_lang_asm_reloc`, full Debug/Release T3 — Debug 344/344, Release 344/344).
- [x] Generated artifacts regenerated by `tools/gen_cpu_tables.py` and passing `--check`.
- [x] `.ai` indexes regenerated by `python tools/gen_ai_index.py`.
- [x] No new compiler warnings; no changes outside the whitelist.
- [ ] Commit message contains a type prefix and a number anchor (awaiting owner authorization).

## Documents to Sync

- [x] `.ai/STATUS.md` + indexes regenerated (`gen_ai_index.py`); `development-status.md` only at milestone transitions
- [ ] `docs/development-log.md` (append-only)
- [x] No English design/specification document change: `ADR-0284` stays Accepted with its CPUID
      bit mapping unchanged; `docs/design-execution-engine.md` needs no edit.

## Actual Changes / Deviations (fill in when done)

- `tools/cpus.dat`: appended `,avx2,pclmul,fsgsbase` to the `excavator` named CPU model row
  (line 233), completing the four-way attachment together with `bmi2` from `TC-496`.
- `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
  `python tools/gen_cpu_tables.py` (115 features, 62 cpus, 276 registers); `excavator` mask
  `0x00440803F1FFFFFF` → `0x00449803F3FFFFFF` (exactly bits 25 `AVX2`, 44 `PCLMUL`,
  47 `FSGSBASE` added; `.h` unchanged).
- `tests/unit/test_lang_asm_reloc.c`: added three `cpu excavator` byte assertions
  (`vpaddq ymm0, ymm1, ymm2` = `C5 F5 D4 C2`, `rdfsbase rax` = `F3 48 0F AE C0`,
  `pclmulqdq xmm0, xmm1, 0` = `66 0F 3A 44 C1 00`, cross-checked with NASM 3.02) plus three
  negative gating guards (`cpu piledriver` → `AVX2` / `FSGSBASE`, `cpu x64` → `PCLMUL`).
- `tests/unit/test_exec.c`: extended `cpuid_leaves_per_profile` with `excavator` CPUID bit
  assertions (leaf 1 `ECX[1]` PCLMUL, leaf 7 `EBX[5]` AVX2, `EBX[8]` BMI2).
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`; handoff recorded in `.ai/sessions/SESSION-20261229-38.md`.
- TDD evidence: red `python tools/verify.py --only "test_exec|test_tatum_embed|test_lang_asm_reloc"`
  → `test_exec.c:801`/`803` failed (2/6157 checks) and `test_lang_asm_reloc` 3/13828 checks
  failed; green same command → 3/3 tests 100% passed. Full T3 (`python tools/verify.py --force`):
  8/8 docs-only gates OK, Debug 344/344, Release 344/344 (2 host-conditional skips:
  `elf32_e2e`, `macho64_e2e`).
- Deviations: none. Pre-existing gaps left for separate cards: `CPU_FEAT_FSGSBASE` is not mapped
  in `src/exec.c` `cpuid_leaf7` (`EBX[0]`), and `piledriver`/`steamroller` lack `pclmul`/
  `fsgsbase`. Commit not made (awaiting owner authorization).
