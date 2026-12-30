---
card_id: TC-501
title: "Audit the knl named CPU model row and attach eight existing ISA keys"
status: Done
level: L1
zone: yellow
created: 2026-12-30
updated: 2026-12-31
owner: funnyddq
related_adr: [ADR-0284, ADR-0298]
related_req: [FR-16, FR-20]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-501 — Audit the `knl` named CPU model row

## Goal

Complete the `knl` named CPU model row audit explicitly deferred by `TC-500` ("Knl needs its
own row audit first"), attaching the eight existing `[isa]` capability keys that Knights
Landing hardware supports but the row currently omits: `aes`, `pclmul`, `fma`, `f16c`,
`bmi2`, `rdseed`, `adx`, `fsgsbase`. Assembler CPU gating and execution-engine CPUID /
feature gating then agree with hardware on `cpu knl`.

## Basis

- Deferral origin: `TC-500` Design Proposal §4 rejected adding `pclmul` alone to `knl` because
  `pclmul`'s parent is `aes` and `knl` lacked `aes`; `SESSION-20261230-41` names the `knl`
  row audit as the next follow-up.
- Hardware / compiler feature evidence (local LLVM Clang 23.1.4,
  `clang -target x86_64-unknown-linux-gnu -march=knl -dM -E -x c -`):
  - Defines `__AES__`, `__PCLMUL__`, `__FMA__`, `__F16C__`, `__BMI2__`, `__RDSEED__`,
    `__ADX__`, `__FSGSBASE__` (plus `__AVX2__`, `__AVX512F__`, `__AVX512CD__`, `__BMI__`,
    `__MOVBE__`, `__POPCNT__`, `__RDRND__`, `__XSAVE__`, `__LZCNT__`, `__PRFCHW__`).
  - Does **not** define `__SHA__`, `__AVX512BW__`, `__AVX512DQ__`, `__AVX512VL__`,
    `__VAES__`, `__CET__`, `__SERIALIZE__`, `__CLDEMOTE__` — those stay off `knl`.
- LLVM source corroboration: `X86TargetParser.cpp` KNL feature set is documented as
  "Knights Landing has feature parity with Broadwell" plus AVX512F/CD/ER/PF/PREFETCHWT1;
  `X86.td` `KNLFeatures` adds `FeatureAVX512, FeatureERI, FeatureCDI, FeaturePFI,
  FeaturePREFETCHWT1, FeatureADX, FeatureRDSEED, FeatureMOVBE, FeatureBMI, FeatureBMI2,
  FeatureFMA` over `IVBFeatures` (which carry AES, PCLMUL, RDRAND, F16C, FSGSBase).
- Parent-closure audit over `tools/cpus.dat` `[isa]`:
  - `knl` already lists `avx2` (parent chain `bmi1 → rdrand → xsave → avx → abm → movbe →
    popcnt → rdtscp → sse42 → … → sse2`), so `sse`–`sse42`, `popcnt`, `movbe`, `abm`, `avx`,
    `xsave`, `rdrand`, `bmi1` are already in its closure. Only the eight orthogonal keys
    above are genuinely missing.
  - Script-verified closure delta of appending `aes,pclmul,fma,f16c,bmi2,rdseed,adx,fsgsbase`:
    `added = {adx, aes, bmi2, f16c, fma, fsgsbase, pclmul, rdseed}` (8 keys), `removed = {}`.
    Notably `sha` (child of `aes`, not a parent) and `vaes` are **not** added.
- Existing implementation hooks (zero C logic change required):
  - CPUID (`src/exec.c` `cpuid_leaf1` / `cpuid_leaf7`): `pclmul` → leaf 1 `ECX[1]`, `fma` →
    `ECX[12]`, `aes` → `ECX[25]`, `f16c` → `ECX[29]`; `fsgsbase` → leaf 7 `EBX[0]` (`ADR-0298`),
    `bmi2` → `EBX[8]`, `rdseed` → `EBX[18]`, `adx` → `EBX[19]`.
  - Execution gates (`GATE_FEAT`): `RDSEED` (`0F C7 /7` with `48` prefix = `48 0F C7 F8`),
    `ADX` (`adcx`), `BMI2` (`mulx`) are implemented in `src/exec.c`; FSGSBASE / PCLMULQDQ
    execution stay outside the whitelist (`EXEC_ERR_UD` per `ADR-0298` D3) and are only
    assembler/CPUID-tested here.
- Invariants: INV-01 (spec / implementation / test agreement), INV-02 (generated artifacts
  regenerated only), INV-03 (data-table-driven instruction behavior).

## Change Level and Rationale

**L1** (no ADR required): pure data-row attachment of eight existing `[isa]` keys on one
existing named CPU model row. Zero change to `[isa]` key definitions, bit indices, parent
DAG, model count, public headers, CLI contract, diagnostic codes, or generated-artifact
contract — identical in class to `TC-495` / `TC-500`. Yellow zone: this card is set to
`Confirmed` under the session's auto permission mode ("Tool approvals will be handled
automatically", "decide and continue") acting on the owner's "继续开发" instruction that
follows `SESSION-20261230-41`'s explicitly named next task. Commit is **not** authorized
(`AGENTS.md` §9) and will be left to the owner.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tools/cpus.dat`: append `,aes,pclmul,fma,f16c,bmi2,rdseed,adx,fsgsbase` to the `isa`
     list of the `knl` row only (line 218, 8 token additions).
   - `src/lang_cpu_tables.c`: regenerate with `python tools/gen_cpu_tables.py` (INV-02;
     `src/lang_cpu_tables.h` expected unchanged — 115 features, 62 cpus).
   - `tests/unit/test_exec.c`:
     - `cpuid_leaves_per_profile`: add exact `check_cpuid("knl", ...)` expectations derived
       from `src/exec.c` bit rules and the script-verified closure:
       leaf 0 `EAX=7` (`GenuineIntel`); leaf 1 `EAX=0x6f0, EBX=0, ECX=0x7ed83203,
       EDX=0x7800101`; leaf 7 subleaf 0 `EAX=0, EBX=0x1c0d0129, ECX=0, EDX=0`; leaf 7
       subleaf 1 all zero; ext `0x80000001` `ECX=0x20, EDX=0x20000800`.
     - `phase12_profile_gating` (after the existing `knl` `prefetchwt1` block): add
       `rdseed rax` (`48 0F C7 F8`) on `knl` → `EXEC_OK` and `CF == 1`, and on `haswell`
       (no `rdseed` token) → `EXEC_ERR_UD` as a cross-profile negative guard.
   - `tests/unit/test_lang_asm_reloc.c` (immediately after the `TC-500` block): add a
     `TC-501` block for `cpu knl` with exact expected bytes cross-checked against clang
     integrated assembler (`-march=knl`):
     - accepts: `aesenc xmm0, xmm1` (`66 0F 38 DC C1`), `pclmulqdq xmm0, xmm1, 0`
       (`66 0F 3A 44 C1 00`), `vfmadd132ps xmm0, xmm1, xmm2` (`C4 E2 71 98 C2`),
       `vcvtps2ph xmm0, xmm1, 0` (`C4 E3 79 1D C8 00`), `mulx rax, rbx, rcx`
       (`C4 E2 E3 F6 C1`), `rdseed rax` (`48 0F C7 F8`), `adcx rax, rbx`
       (`66 48 0F 38 F6 C3`), `rdfsbase rax` (`F3 48 0F AE C0`).
     - negative guards on `knl`: `sha256rnds2 xmm0, xmm1` rejected (`"requires SHA"`),
       `vpbroadcastb zmm0, xmm1` rejected (`"AVX-512BW"`).
   - `.ai/task-cards/TC-501-cpus-dat-knl-row-audit.md`,
     `.ai/sessions/SESSION-20261230-42.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`, and (if a reusable lesson is added) `.ai/handoff-practices.md`.
2. **Approach**: append-only token attachment on the `knl` row; the existing generator
   recomputes the closure mask and `src/exec.c` consumes `CPU_FEAT_*` bits unchanged. TDD:
   write all test assertions first and capture the red run before touching `tools/cpus.dat`.
3. **Compatibility and impact**:
   - Only the `knl` profile changes: assembler now accepts the eight instruction families
     on `cpu knl`, and its CPUID leaf 1 `ECX` / leaf 7 `EBX` gain the corresponding bits.
     Execution of implemented gated instructions (e.g. `rdseed`, `adcx`, `mulx`) is enabled
     on `knl`, matching the CPUID bits the profile now reports (INV-01).
   - All other 61 model rows, ISA-level profiles (`cpu_isa_lookup`), `[isa]` masks, default
     `cpu` behavior, existing Golden files, public headers, CLI options, and diagnostics
     are unchanged. `docs/syntax-v0.1.md` lists CPU names only, not per-model features.
4. **Rejected alternatives and why**:
   - *Only attach `aes` + `pclmul` (the literal TC-500 deferral mention)*: rejected — leaves
     the rest of the same `knl` audit incomplete (`fma`, `f16c`, `bmi2`, `rdseed`, `adx`,
     `fsgsbase` have identical Broadwell-parity hardware evidence), repeating the piecemeal
     pattern `TC-500` explicitly moved away from.
   - *Attach `sha` or `avx512bw`/`dq`/`vl` alongside*: rejected — clang `-march=knl` and
     Intel Xeon Phi x200 specs confirm KNL lacks SHA-NI, AVX512BW/DQ/VL, VAES, and CET.
   - *Change `[isa]` parents (e.g. make `pclmul` parentless or rewire `avx2`)*: rejected —
     parent DAG edges define global feature implication for every model and would alter
     unrelated masks; unnecessary because appending `aes` + `pclmul` satisfies the DAG.
   - *Add a `knm` (Knights Mill) model row in the same card*: rejected — new model rows
     expand CPU count and scope; deferred to a future card if requested.
5. **Verification method**:
   - Red phase: `python tools/verify.py --only "test_exec|test_lang_asm"` with tests updated
     and `tools/cpus.dat` at `HEAD` — expect failures only on the new `knl` assertions.
   - Green phase: update `tools/cpus.dat`, run `python tools/gen_cpu_tables.py`, rerun the
     same targeted command, `python tools/check_insn_tables.py`,
     `python tools/gen_cpu_tables.py --check` (or idempotency check), and
     `python tools/format.py --check` on modified `tests/` excluded per practice — run
     `format.py --check` only on managed `src/**` files.
   - Full T3 `python tools/verify.py --force` (8 docs gates + full Debug CTest) and Release
     `python tools/build.py -c release -j 4 --test`.

## Files Allowed to Change (whitelist)

- `tools/cpus.dat`
- `src/lang_cpu_tables.c`
- `src/lang_cpu_tables.h`
- `tests/unit/test_exec.c`
- `tests/unit/test_lang_asm_reloc.c`
- `.ai/task-cards/TC-501-cpus-dat-knl-row-audit.md`
- `.ai/sessions/SESSION-20261230-42.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`
- `.ai/handoff-practices.md`

## Explicitly Forbidden

- Editing `[isa]` key definitions, bit indices, parent DAG, or row order.
- Hand-editing `src/lang_cpu_tables.c` / `.h` (INV-02).
- Touching any model row other than `knl`, or adding a new CPU model row (`knm`).
- Changing `src/exec.c`, public headers, CLI options, diagnostics, or Golden files.
- Committing without explicit owner authorization (`AGENTS.md` §9), or anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` `cpuid_leaves_per_profile` (`knl` exact
  CPUID registers) + `phase12_profile_gating` (`knl` `rdseed rax` OK/CF, `haswell` `rdseed
  rax` UD); `tests/unit/test_lang_asm_reloc.c` TC-501 `cpu knl` block (8 `asm_ok` exact-byte
  cases + 2 `asm_fail_msg` negative guards).
- Red-phase command and expected failure:
  `python tools/verify.py --only "test_exec|test_lang_asm"` — `test_exec` fails on the new
  `knl` CPUID values and `rdseed` `EXEC_OK` check; `test_lang_asm_reloc` fails on the 8 new
  `asm_ok` cases (and/or SHA/BW message checks), while the 2 negative guards already pass.
- Failure paths: `knl` still rejects `sha256rnds2` (`SHA`) and `vpbroadcastb zmm` (`AVX-512BW`);
  `haswell` still raises `EXEC_ERR_UD` on `rdseed rax`; non-`knl` profiles unchanged.

## Acceptance

- [x] Card set to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4;
      auto permission mode, no AskUserQuestion).
- [x] Red phase recorded: targeted run fails only on the new `knl` assertions.
- [x] Green phase: same command passes all selected tests.
- [x] `src/lang_cpu_tables.c` regenerated via `tools/gen_cpu_tables.py`; `tests/check_insn_tables.py` passes.
- [x] Full verification per `AGENTS.md` §2.2 (full Debug T3 + Release CTest, docs gates green).
- [x] `.ai` indexes regenerated by `python tools/gen_ai_index.py`.
- [x] No new compiler warnings; no changes outside the whitelist.
- [x] Commit message contains a type prefix and a number anchor (committed as `7364c279`).

## Documents to Sync

- [x] `tools/cpus.dat` is the data source; no English controlled-document edit expected.
- [x] `.ai/STATUS.md` + indexes regenerated (`gen_ai_index.py`); `development-status.md` only at milestone transitions.
- [x] `.ai/handoff-practices.md` unchanged (no new reusable lesson; backup/swap red-phase replay and parallel Golden `IO004` transient already recorded).

## Actual Changes / Deviations (fill in when done)

- `tools/cpus.dat`: appended `aes,pclmul,fma,f16c,bmi2,rdseed,adx,fsgsbase` to the `knl` row (8 tokens).
- `src/lang_cpu_tables.c`: regenerated (115 features, 62 cpus, 276 registers); `.h` unchanged.
- `tests/unit/test_exec.c`: exact `knl` CPUID leaf 0/1/7/ext registers in `cpuid_leaves_per_profile`; `knl` `rdseed rax` `EXEC_OK` + `CF==1` and `haswell` `EXEC_ERR_UD` in `phase12_profile_gating`.
- `tests/unit/test_lang_asm_reloc.c`: TC-501 `cpu knl` block (8 `asm_ok` exact-byte cases + 2 `asm_fail_msg` guards).
- `.ai/task-cards/TC-501-cpus-dat-knl-row-audit.md`, `.ai/sessions/SESSION-20261230-42.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`.
- Red phase: `test_exec` 4/6251 checks failed, `test_lang_asm_reloc` 8/13887 checks failed (only new `knl` assertions); green phase: 6/6 targeted tests passed; full T3 Debug 345/345 (8 docs gates OK); Release 345/345 (first run had the known transient `golden_cli_replace_existing` `IO004`, solo + rerun passed).
- Deviations: card's verification section wrote `tools/check_insn_tables.py`; actual path is `tests/check_insn_tables.py` (passed). No design-proposal deviation. Committed as `7364c279` after owner authorization.
