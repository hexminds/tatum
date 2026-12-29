---
card_id: TC-498
title: "Report FSGSBASE in CPUID leaf 7 EBX[0] (ADR-0298)"
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0298, ADR-0284]
related_req: [FR-062]
related_inv: [INV-01, INV-03]
---

# TC-498 — Report `FSGSBASE` in `CPUID` leaf 7 `EBX[0]` (`ADR-0298`)

## Goal

Implement `ADR-0298` (Accepted 2026-12-29): map `CPU_FEAT_FSGSBASE` to
`CPUID.(EAX=07H,ECX=0):EBX[0]` in `src/exec.c` so that `cpu excavator` and the ISA level
`cpu fsgsbase` report the architectural FSGSBASE capability bit consistent with `CpuDef.feat`
after `TC-497`, with TDD red-before-green and full Debug/Release verification.

## Basis

- `ADR-0298` (Accepted): D1 mapping `CPU_FEAT_FSGSBASE` → `EBX[0]`, D2 scoped amendment of
  `ADR-0284` §D4 without rewriting the frozen Accepted ADR, D3 boundary stating CPUID
  capability reporting is independent of the execution whitelist, D4 no ABI/generated change.
- Architectural source: Intel SDM Vol.2 Table 3-8 and Intel ISA Extensions Reference Table 1-2
  (`CPUID` leaf 07H subleaf 0 `EBX[0] = FSGSBASE`); AMD APM uses the same bit.
- Current state: `src/exec.c` `cpuid_leaf7` (lines 1178–1261) starts at `EBX[3]` BMI1 and has
  no `EBX[0]` mapping; `tools/cpus.dat` defines `fsgsbase` at bit 47 (parent `x86-64`).
  Only `cpu excavator` and ISA level `cpu fsgsbase` carry the bit today, so no existing
  `check_cpuid` assertion changes. `cpuid_eval` derives leaf 0 max basic leaf dynamically from
  `(l7b | l7c | l7d) != 0 ? 7u : 1u` (line 1300).
- Invariants: INV-01 (spec / implementation / test agreement), INV-03 (data-driven behavior).

## Change Level and Rationale

**L2** (ADR required, provided as `ADR-0298` Accepted): a language-visible `CPUID` result
changes for profiles carrying `fsgsbase`. Yellow zone: implementation may start only after
this card is `Confirmed` (owner approved "起草 ADR-0298 并落地" on 2026-12-29).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/adr/0298-cpuid-fsgsbase-ebx0.md`, `docs/adr/README.md`: new Accepted ADR and index
     registration (`1.281` → `1.282`); already drafted and validated by `check_docs.py` /
     `doc_version.py --check` before coding.
   - `src/exec.c`: add `if (feat_has(p, CPU_FEAT_FSGSBASE)) b |= 1u << 0;` at the top of
     `cpuid_leaf7` (one mapping, before the existing bit 3 BMI1 line).
   - `tests/unit/test_exec.c`: extend `cpuid_leaves_per_profile` with `excavator` leaf 7
     `EBX[0]` and ISA `fsgsbase` leaf 0 (`EAX == 7`) + leaf 7 `EBX[0]` assertions, plus a
     negative guard that `piledriver` leaf 7 `EBX[0]` stays 0.
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerate via
     `python tools/gen_ai_index.py` at close-out.
2. **Approach**: extend the existing deterministic `CpuFeat`-driven `cpuid_leaf7` bit table by
   one line; leaf 0 max basic leaf needs no edit because `cpuid_eval` derives it dynamically.
   No public header, `ExecCpu`, `TatumEmbedCpuState`, result code, CLI, diagnostic,
   `tools/cpus.dat`, or generated-table change.
3. **Compatibility and impact**:
   - `cpu excavator` leaf 7 `EBX` gains bit 0; ISA `fsgsbase` leaf 0 `EAX` becomes 7 and leaf 7
     `EBX` becomes 1. All other named profiles and ISA levels keep identical CPUID results;
     all existing `check_cpuid` exact-register assertions remain valid.
   - Execution boundary per `ADR-0298` D3: the four FSGSBASE instructions
     (`RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE`, 8 forms in `tools/insns.dat`) remain
     assembler-gated only and still raise `EXEC_ERR_UD` in `src/exec.c`, matching AVX2 and
     PCLMULQDQ today.
4. **Rejected alternatives and why**:
   - *Rewrite `ADR-0284` §D4 in place*: rejected — Accepted ADR substantive text is frozen;
     `ADR-0298` records the scoped amendment instead (ADR-0016 precedent).
   - *Remove `fsgsbase` from `excavator`*: rejected — contradicts hardware and GCC `bdver4`
     (`TC-497`), and leaves ISA level `fsgsbase` unreported.
   - *Implement the four FSGSBASE execution instructions here*: rejected — new execution
     semantics (`CR4.FSGSBASE`, segment-base register state) belong in a separate ADR.
5. **Verification method**:
   - `python tools/verify.py --only "test_exec|test_tatum_embed"` — expected bit from Intel SDM
     Vol.2 Table 3-8 (`EBX[0]`) and `ADR-0284` §D4 leaf-0 rule; red phase must fail on the
     new `excavator`/`fsgsbase` assertions before `src/exec.c` is edited.
   - `python tools/verify.py --force` — 8 docs-only gates and full Debug/Release CTest.

## Files Allowed to Change (whitelist)

- `docs/adr/0298-cpuid-fsgsbase-ebx0.md`
- `docs/adr/README.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `.ai/task-cards/TC-498-cpuid-fsgsbase-ebx0.md`
- `.ai/sessions/SESSION-20261229-39.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- Editing `ADR-0284` or any other Accepted ADR in place.
- Adding FSGSBASE instruction execution in `src/exec.c` or modifying `tools/insns.dat` /
  `tools/cpus.dat`.
- Changing public headers, CLI options, diagnostic codes, or Golden files.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` — `cpuid_leaves_per_profile`, adding an
  `excavator` leaf 7 `EBX[0]` assertion, an ISA `fsgsbase` leaf 0 `EAX == 7` + leaf 7
  `EBX[0]` assertion, and a `piledriver` leaf 7 `EBX[0] == 0` guard.
- Red-phase command and expected failure:
  `python tools/verify.py --only "test_exec|test_tatum_embed"` — `test_exec` fails on the new
  `EBX[0]` / leaf-0 assertions; the `piledriver` negative guard already passes.
- Failure paths: all existing `check_cpuid` exact-register assertions for `haswell`, `zen4`,
  `bulldozer`, `486dx`, `pentium3`, `k6-2`, `x64` remain unchanged and must pass.

## Acceptance

- [x] `ADR-0298` Accepted and card promoted to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4 / §5).
- [x] Red phase recorded: targeted command fails on the new `excavator` / ISA `fsgsbase` assertions only
      (`test_exec` 3/6174 checks failed at lines 809, 814, 816; `test_tatum_embed` passed).
- [x] Green phase: same command passes 100% (0 failures).
- [x] Full verification per `AGENTS.md` §2.2 (L2 core code: `test_exec`, full Debug/Release T3, 8/8 docs gates —
      Debug 344/344, Release 344/344 with 2 host-conditional skips).
- [x] `.ai` indexes regenerated by `python tools/gen_ai_index.py`.
- [x] No new compiler warnings; no changes outside the whitelist.
- [ ] Commit message contains a type prefix and a number anchor (awaiting owner authorization).

## Documents to Sync

- [x] `docs/adr/0298-cpuid-fsgsbase-ebx0.md` + `docs/adr/README.md` (1.281 → 1.282)
- [x] `ADR-0284` frozen text untouched; `docs/design-execution-engine.md` §10 refers to ADR-0284 D4, no edit needed
- [x] `.ai/STATUS.md` + indexes regenerated (`gen_ai_index.py`); `development-status.md` only at milestone transitions
- [ ] `docs/development-log.md` (append-only)

## Actual Changes / Deviations (fill in when done)

- `docs/adr/0298-cpuid-fsgsbase-ebx0.md`: new Accepted ADR (D1 `EBX[0]` mapping, D2 scoped
  amendment of `ADR-0284` §D4 with frozen text untouched, D3 CPUID vs execution boundary,
  D4 no ABI/generated change); `docs/adr/README.md` version `1.281` → `1.282` and index row.
- `src/exec.c`: added `if (feat_has(p, CPU_FEAT_FSGSBASE)) b |= 1u << 0;` in `cpuid_leaf7`
  (line 1188); leaf-0 max basic leaf derives dynamically in `cpuid_eval` (no edit).
- `tests/unit/test_exec.c`: extended `cpuid_leaves_per_profile` with `excavator` leaf 7
  `EBX[0]`, ISA `fsgsbase` leaf 0 `EAX == 7` + leaf 7 `EBX[0]`, and `piledriver` `EBX[0] == 0`
  guard assertions.
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`; handoff recorded in `.ai/sessions/SESSION-20261229-39.md`.
- TDD evidence: red `python tools/verify.py --only "test_exec|test_tatum_embed"` →
  `test_exec.c:809`/`814`/`816` failed, 3 of 6174 checks; green same command → 2/2 tests
  100% passed. Full T3 (`python tools/verify.py --force`): 8/8 docs gates OK, Debug 344/344,
  Release 344/344 (2 host-conditional skips: `elf32_e2e`, `macho64_e2e`).
- Environment note: parallel Release linking transiently hit `LNK1104` on `bin/tatum-link.exe`
  and `bin/tatum.exe`; `python tools/build.py -c release -j 1 --test` linked single-threaded
  and passed 344/344, after which authoritative `verify.py --force` passed cleanly.
- Deviations: none. Commit not made (awaiting owner authorization).
