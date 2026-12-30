---
card_id: TC-500
title: "Backfill pclmul and fsgsbase across named CPU model rows"
status: Done
level: L1
zone: yellow
created: 2026-12-30
updated: 2026-12-30
owner: funnyddq
related_adr: [ADR-0284]
related_req: [FR-062]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-500 — Backfill `pclmul` and `fsgsbase` across named CPU model rows

## Goal

Close the remaining omissions of the existing `pclmul` and `fsgsbase` capability keys in
`tools/cpus.dat` in one data-only pass, so assembler CPU gating and execution-engine CPUID
mappings agree with hardware for every named CPU row (the `TC-497` / `TC-498` follow-up named
in `SESSION-20261229-39` and `SESSION-20261230-40`).

## Basis

- `pclmul` (PCLMULQDQ, CPUID leaf 1 `ECX[1]`, parent `aes`):
  - Intel: Westmere introduced AES-NI + PCLMULQDQ; every later Intel row carries both
    (`tools/cpus.dat` `haswell`/`broadwell`/`skylake`/`skylake-avx512`/`cascadelake` already
    list `pclmul`; `icelake`/`tigerlake`/`sapphirerapids` imply it through `vpclmulqdq`,
    whose parent is `avx,pclmul`). Clang `__PCLMUL__` is defined for westmere, sandybridge,
    ivybridge, icelake-client, tigerlake, alderlake, raptorlake, skylake-avx512,
    cascadelake, sapphirerapids; kabylake/coffeelake/cometlake share the Skylake client ISA.
  - AMD: Bulldozer/Piledriver/Steamroller/Excavator (Family 15h) and Zen/Zen 2/Zen 3/Zen 4
    (Family 17h/19h) all support PCLMULQDQ (GCC `bdver1`–`bdver4` and `znver1`–`znver4`
    include PCLMUL; LLVM `FeaturePCLMUL` is inherited from `BdVer1Features` and present in
    the Zen feature lists).
- `fsgsbase` (FSGSBASE, CPUID leaf 7 `EBX[0]`, parent `x86-64`):
  - Intel: introduced with Ivy Bridge and present on every later row (kernel `fsgs.html`
    "with the Ivy Bridge CPU generation Intel introduced ..."; LLVM X86.td defines
    `FeatureFSGSBase` for ivybridge onward; clang defines `__FSGSBASE__` for ivybridge,
    haswell, broadwell, skylake, icelake-client, tigerlake, alderlake, raptorlake,
    skylake-avx512, cascadelake, sapphirerapids; kabylake/coffeelake/cometlake share the
    Skylake client ISA).
  - AMD: `AMD Family 15h Models 30h-3Fh BKDG` (`#49125`) §1.5.2 Major Changes states
    "FSGSBASE: Add ability for user code to write FS and GS segments ... Reported by
    CPUID Fn0000_0007_EBX_x0[FSGSBASE]" — Steamroller is the first Family 15h generation
    with it; Excavator already carries the key (`TC-497`). Zen/Zen 2/Zen 3/Zen 4 carry it
    (kernel `fsgs.html` "also supported on AMD Family 17H CPUs"; LLVM `znver1`+).
    Bulldozer/Piledriver do not (LLVM `FeatureFSGSBase` is added only in `BdVer3AdditionalFeatures`).
- Existing state: `pclmul` gates `pclmulqdq` (1 row in `tools/insns.dat`); `fsgsbase` gates
  the four FSGSBASE instructions (8 rows). Execution-engine CPUID already maps
  `CPU_FEAT_PCLMUL` → leaf 1 `ECX[1]` and `CPU_FEAT_FSGSBASE` → leaf 7 `EBX[0]`
  (`src/exec.c`, `ADR-0284` D4; `ADR-0298` D1).
- Invariants: INV-01 (spec / implementation / test agreement), INV-02 (generated artifacts
  regenerated only), INV-03 (data-table-driven instruction behavior).

## Change Level and Rationale

**L1** (no ADR required): pure data-row attachment of two existing `[isa]` keys on existing
named CPU model rows. Zero change to `[isa]` key definitions, bit indices, parent DAG, public
headers, CLI contract, diagnostic codes, or generated-artifact contract — same class as
`TC-496` / `TC-497`. Yellow zone: implementation starts only after this card is `Confirmed` (owner approved
"批准全量回填" via AskUserQuestion on 2026-12-30).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tools/cpus.dat`: append the missing existing tokens at the end of the `isa` column of
     each named CPU row (23 rows, 33 token additions):
     - `pclmul` only: `bulldozer`, `piledriver`, `westmere`, `sandybridge` (4 rows).
     - `pclmul` + `fsgsbase`: `ivybridge`, `kabylake`, `coffeelake`, `cometlake`,
       `alderlake`, `raptorlake`, `steamroller`, `zen`, `zen2`, `zen3` (10 rows).
     - `fsgsbase` only: `haswell`, `broadwell`, `skylake`, `icelake`, `tigerlake`,
       `skylake-avx512`, `cascadelake`, `sapphirerapids`, `zen4` (9 rows).
     - `icelake` / `tigerlake` / `sapphirerapids` already imply `pclmul` via `vpclmulqdq`;
       `excavator` already carries both and stays unchanged.
   - `src/lang_cpu_tables.c`, `src/lang_cpu_tables.h`: regenerate with
     `python tools/gen_cpu_tables.py` (never hand-edit).
   - `tests/unit/test_exec.c`: update exact CPUID expectations affected by the new bits
     (`haswell` leaf 7 `EBX` `0x128` → `0x129`, `zen4` leaf 7 `EBX` `0xf02f0128` →
     `0xf02f0129`, `bulldozer` leaf 1 `ECX` `0x1ed82201` → `0x1ed82203`) and add targeted
     per-profile checks (`steamroller` has `FSGSBASE` + `PCLMUL`, `piledriver` has `PCLMUL`
     but not `FSGSBASE`, `zen` has both, `ivybridge` has both, `westmere` has `PCLMUL` but
     not `FSGSBASE`).
   - `tests/unit/test_lang_asm_reloc.c`: extend the `TC-497` profile-gating block with the
     new accept/reject pairs (`pclmulqdq` / `rdfsbase` under `piledriver`, `steamroller`,
     `bulldozer`, `zen`, `westmere`, `ivybridge`).
   - `.ai/task-cards/TC-500-cpus-dat-pclmul-fsgsbase-backfill.md`,
     `.ai/sessions/SESSION-20261230-41.md`, `.ai/STATUS.md`,
     `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`.
2. **Approach**: keep `[isa]` untouched (no key or bit-index change, no reordering); only
   append existing tokens to model `isa` lists so the generator recomputes the 128-bit
   closure masks. No C encoder/decoder change, no new execution semantics.
3. **Compatibility and impact**:
   - Assembler CPU gating changes only for the named rows listed above: PCLMULQDQ families
     become assembler-acceptable on Intel Westmere+ and AMD Family 15h/Zen rows; the four
     FSGSBASE instructions become assembler-acceptable on Intel Ivy Bridge+ and AMD
     Steamroller/Zen rows. Existing instruction bytes, default `cpu` behavior, ISA-level
     `cpu pclmul`/`cpu fsgsbase` behavior, and all rows not listed stay identical.
   - Execution-engine CPUID changes only in the bits backed by the new tokens (leaf 1
     `ECX[1]` for `pclmul`, leaf 7 `EBX[0]` for `fsgsbase`); no leaf-7-presence change except
     none (all `fsgsbase` recipients already have AVX2 or other leaf 7 keys; `pclmul` is
     leaf 1 only). Execution whitelist stays unchanged: FSGSBASE and PCLMULQDQ keep raising
     `EXEC_ERR_UD` per `ADR-0298` D3.
   - No Golden, public header, CLI, diagnostic, or controlled-document change is expected
     (`docs/syntax-v0.1.md` lists CPU names, not per-model feature sets).
4. **Rejected alternatives and why**:
   - *Only touch `bulldozer`/`piledriver`/`steamroller` as named in the previous handoff*:
     rejected — leaves the same known omissions on `westmere`–`raptorlake` and
     `zen`–`zen4`, guaranteeing another round of piecemeal fixes.
   - *Attach keys only where a single live CPUID dump was taken*: rejected — dump evidence
     exists only for a few SKUs (e.g. `excavator`), while the BKDG, Intel SDM, and both
     GCC/LLVM model tables agree on the generation-level facts used above.
   - *Add `pclmul` to `knl`*: rejected for this card — `knl` currently has no `aes` token,
     and `pclmul`'s parent is `aes`, so adding it would implicitly change `aes` gating; KNL
     needs its own row audit first (deferred follow-up).
   - *Add `pclmul`/`fsgsbase` to `[isa]` or change parent DAG*: rejected — keys already
     exist; changing definitions would renumber masks and affect unrelated rows.
5. **Verification method**:
   - Red phase: add the new unit assertions first, run
     `python tools/verify.py --only "test_exec|test_lang_asm"` and record failures on the
     new profile/CPUID assertions (expected bytes from `tools/insns.dat` and existing
     TC-497 cases: `pclmulqdq xmm0, xmm1, 0` = `66 0F 3A 44 C1 00`, `rdfsbase rax` =
     `F3 48 0F AE C0`; CPUID bit positions from `src/exec.c` `ADR-0284` D4 / `ADR-0298` D1).
   - Green phase: `python tools/gen_cpu_tables.py`, rerun the same targeted command, then
     `python tools/verify.py --force` for 8 docs-only gates + full Debug/Release CTest.
   - Also run `python tools/check_insn_tables.py` and `python tools/format.py --check`.

## Files Allowed to Change (whitelist)

- `tools/cpus.dat`
- `src/lang_cpu_tables.c`
- `src/lang_cpu_tables.h`
- `tests/unit/test_exec.c`
- `tests/unit/test_lang_asm_reloc.c`
- `.ai/task-cards/TC-500-cpus-dat-pclmul-fsgsbase-backfill.md`
- `.ai/sessions/SESSION-20261230-41.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- Editing `[isa]` key definitions, parent DAG, or key order.
- Hand-editing `src/lang_cpu_tables.c` / `src/lang_cpu_tables.h`.
- Adding `pclmul`/`fsgsbase` to `knl` or any row not listed in the design proposal.
- Implementing FSGSBASE or PCLMULQDQ execution, changing `ADR-0284`/`ADR-0298`, or
  touching public headers, CLI, diagnostics, or Golden files.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` `cpuid_leaves_per_profile` exact values +
  per-profile assertions; `tests/unit/test_lang_asm_reloc.c` profile-gating block around
  the `TC-497` cases (accept `pclmulqdq` on `bulldozer`/`piledriver`/`steamroller`/`zen`,
  accept `rdfsbase` on `steamroller`/`zen`/`ivybridge`, keep `rdfsbase` rejected on
  `piledriver`/`westmere`, keep `pclmulqdq` rejected on `x64`).
- Red-phase command and expected failure:
  `python tools/verify.py --only "test_exec|test_lang_asm"` — `test_exec` fails on the
  changed exact CPUID registers and new profile checks; `test_lang_asm` fails on the new
  accept cases before the data update.
- Failure paths: unchanged rows (`piledriver` FSGSBASE rejection, `x64` PCLMUL rejection,
  `sandybridge` FSGSBASE rejection, `k6-2`, `486dx`) must keep their current behavior.

## Acceptance

- [x] Card set to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4).
- [x] Red phase recorded: targeted command fails on the new assertions only (`test_lang_asm_reloc`
      18/13857 checks failed on the new `pclmulqdq`/`rdfsbase` accept cases; `test_exec` failed
      on the changed exact CPUID values and new profile checks; negative guards passed).
- [x] Green phase: same command passes 6/6 tests, 0 failures.
- [x] `src/lang_cpu_tables.c` / `.h` regenerated with `python tools/gen_cpu_tables.py` and
      `tests/check_insn_tables.py` passes (`both .c/.h match, 18 invalid rows rejected, 12 valid
      rows accepted`).
- [x] Full verification per `AGENTS.md` §2.2 (full Debug/Release T3, 8/8 docs gates).
- [x] `.ai` indexes regenerated by `python tools/gen_ai_index.py`.
- [x] No new compiler warnings; no changes outside the whitelist.
- [ ] Commit message contains a type prefix and a number anchor (awaiting owner authorization).

## Documents to Sync

- [x] `tools/cpus.dat` is the data source; no controlled-document edit expected.
- [x] `.ai/STATUS.md` + indexes regenerated (`gen_ai_index.py`); `development-status.md` only at milestone transitions
- [ ] `docs/development-log.md` (append-only; only if a milestone entry is warranted)

## Actual Changes / Deviations (fill in when done)

- `tools/cpus.dat`: 23 named CPU rows gained 33 existing tokens (14 `pclmul`, 19 `fsgsbase`) —
  `westmere`/`sandybridge` + `pclmul`; `ivybridge`/`kabylake`/`coffeelake`/`cometlake`/
  `alderlake`/`raptorlake`/`steamroller`/`zen`/`zen2`/`zen3` + both; `haswell`/`broadwell`/
  `skylake`/`icelake`/`tigerlake`/`skylake-avx512`/`cascadelake`/`sapphirerapids`/`zen4` +
  `fsgsbase`; `bulldozer`/`piledriver` + `pclmul`. `[isa]` untouched.
- `src/lang_cpu_tables.c`: regenerated via `python tools/gen_cpu_tables.py` (115 features, 62
  cpus, 276 registers); `src/lang_cpu_tables.h` unchanged.
- `tests/unit/test_exec.c`: exact CPUID updates (`haswell` leaf 7 `EBX` `0x128`→`0x129`, `zen4`
  `EBX` `0xf02f0128`→`0xf02f0129`, `bulldozer` leaf 1 `ECX` `0x1ed82201`→`0x1ed82203`) and
  per-profile `steamroller`/`piledriver`/`zen`/`westmere`/`ivybridge` bit checks.
- `tests/unit/test_lang_asm_reloc.c`: TC-500 profile-gating block (11 `pclmulqdq` accepts, 7
  `rdfsbase` accepts, 4 `rdfsbase` rejects).
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md` regenerated; handoff in
  `.ai/sessions/SESSION-20261230-41.md`; `.ai/handoff-practices.md` gained two §2 bullets
  (`format.py` scope, red-phase replay method).
- Verification: red `python tools/verify.py --only "test_exec|test_lang_asm"` → 2/6 failed
  (`test_lang_asm_reloc` 18/13857, `test_exec` exact CPUID + profile checks); green same command
  6/6 passed; `python tests/check_insn_tables.py` OK; full T3 `python tools/verify.py --force`
  → 8/8 docs gates, Debug 345/345 (2 host skips); Release `python tools/build.py -c release
  -j 4 --test` → 345/345 (same 2 skips).
- Deviations: none. Commit not made (awaiting owner authorization).
