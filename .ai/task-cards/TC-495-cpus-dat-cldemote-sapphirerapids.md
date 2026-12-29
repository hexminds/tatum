---
card_id: TC-495
title: "Attach cldemote to the sapphirerapids named CPU model row"
status: Done
level: L1
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0295]
related_req: [FR-001, FR-020]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-495 — Attach `cldemote` to the `sapphirerapids` named CPU model row

## Goal

Close the follow-up recorded in `ADR-0295` ("`cldemote` is an `[isa]` key in `tools/cpus.dat`
without model-row attachments yet"): attach the existing `cldemote` capability key to the
`sapphirerapids` named CPU model row so that assembler encoding gating, execution-engine
`CLDEMOTE` gating, and `CPUID.(EAX=07H, ECX=0):ECX[25]` all agree on that profile.

## Basis

- ADR: `ADR-0295` (Accepted, Phase 13) §Negative / Risks — `cldemote` has no model-row
  attachment; attaching it to specific models is outside that L2 card.
- Data source: `tools/cpus.dat:109` (`cldemote CLDEMOTE - ortho 32` under `[isa]`);
  `tools/cpus.dat` `[cpu]` `sapphirerapids` row.
- Execution gate: `src/exec.c:3258` (`GATE_FEAT(CPU_FEAT_CLDEMOTE)`);
  CPUID mapping `src/exec.c:1236` (`if (feat_has(p, CPU_FEAT_CLDEMOTE)) c |= 1u << 25;`,
  i.e. leaf 7 subleaf 0 `ECX[25]`).
- Precedent: `TC-491` / `ADR-0294` (same class of `tools/cpus.dat` named-model data-row
  attachment for `cet`, `serialize`, `rdpid`).
- External specification: Intel SDM Vol. 2 `CLDEMOTE` instruction page and Intel
  *Architecture Instruction Set Extensions Programming Reference* — CLDEMOTE is indicated by
  `CPUID.(EAX=07H, ECX=0):ECX[25]`; SDM lists Intel Atom Tremont and 4th Generation Intel
  Xeon Scalable (Sapphire Rapids) as supporting processors.
- Invariants: INV-01 (spec / implementation / test agreement), INV-02 (generated artifacts
  regenerated only), INV-03 (data-table-driven instruction behavior).

## Change Level and Rationale

**L1** (no ADR required): pure data-row attachment using an existing `[isa]` key on an existing
named CPU model row. Zero change to `[isa]` key definitions, bit indices, parent DAG, public
headers, CLI contract, diagnostic codes, or generated-artifact contract — identical to the
`TC-491` precedent. Yellow zone: implementation may not start until this card is `Confirmed`.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tools/cpus.dat`: append `,cldemote` to the `isa` list of the `sapphirerapids`
     named CPU model row (one row, one token).
   - `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerate via
     `python tools/gen_cpu_tables.py` (never hand-edited, INV-02).
   - `tests/unit/test_exec.c`: extend `phase13_profile_gating` with one `sapphirerapids`
     acceptance assertion for `0F 1C /0` (`cldemote [rbx]` → `EXEC_OK`), alongside the
     existing `broadwell` rejection and `profile == NULL` acceptance assertions.
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerate via
     `python tools/gen_ai_index.py` at close-out.
2. **Approach**: append-only capability attachment on an existing model row; no bit-index or
   parent-DAG change, no new `[isa]` key, no new CPU model, no C implementation change. The
   generated `CPU_FEAT_CLDEMOTE` bit propagates through the existing `cpu_lookup()` /
   `feat_has()` path used by both the encoder and `src/exec.c`.
3. **Compatibility and impact**:
   - `sapphirerapids` now exposes `CPU_FEAT_CLDEMOTE` in both assembler gating and execution
     gating, and `CPUID` leaf 7 subleaf 0 `ECX[25]` becomes set for that profile, matching
     `src/exec.c:1236`.
   - Zero change to all other named profiles (including `broadwell`, `icelake`, `tigerlake`,
     `alderlake`, `raptorlake`, `zen*`), zero change to existing assembly bytes, public
     headers, CLI options, diagnostic codes, or Golden files.
4. **Rejected alternatives and why**:
   - *Also attaching `cldemote` to `alderlake` / `raptorlake`*: Intel SDM names only Tremont
     Atom and Sapphire Rapids; hybrid-client SKUs report `CPUID.CLDEMOTE` inconsistently
     across core types (e.g. Core i9-13900KS reports 0 on P-cores), so adding these rows
     without per-SKU CPUID evidence would misrepresent the profile.
   - *Adding a new `tremont` named CPU model row*: although SDM lists Tremont Atom, adding
     a new model row introduces new CPUID expectations and a new model count beyond an
     existing-row data attachment; deferred to a separate card if requested.
   - *Changing `src/exec.c` CPUID mapping*: checked `src/exec.c:1236` — `ECX[25]` is the
     correct SDM bit for CLDEMOTE; no code change is warranted.
5. **Verification method**:
   - `python tools/gen_cpu_tables.py --check` (generated tables stay in sync).
   - `test_exec` case `phase13_profile_gating` — expected value derived from Intel SDM
     `CLDEMOTE` / `CPUID.(EAX=07H, ECX=0):ECX[25]` and `ADR-0295`.
   - Full T3 (`python tools/verify.py --force`), matching the `TC-491` close-out basis.

## Files Allowed to Change (whitelist)

- `tools/cpus.dat`
- `src/lang_cpu_tables.h`
- `src/lang_cpu_tables.c`
- `tests/unit/test_exec.c`
- `.ai/task-cards/TC-495-cpus-dat-cldemote-sapphirerapids.md`
- `.ai/sessions/SESSION-YYYYMMDD-NN.md`
- `.ai/STATUS.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/INDEX.md`

## Explicitly Forbidden

- Adding, removing, or renumbering `[isa]` keys, bit indices, or parent DAG edges in
  `tools/cpus.dat`.
- Adding a new named CPU model row (e.g. `tremont`) in this card.
- Hand-editing `src/lang_cpu_tables.h` / `src/lang_cpu_tables.c` or any generated artifact
  (INV-02).
- Changing public headers, CLI options, diagnostic codes, `src/exec.c` CPUID mappings, or
  any Golden file.
- Anything in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` — `phase13_profile_gating`, adding a
  `sapphirerapids` `cldemote [rbx]` (`0F 1C 03`) acceptance assertion.
- Red-phase command and expected failure: `python tools/verify.py --only "test_exec|test_tatum_embed"`
  — `phase13_profile_gating` fails on the new `sapphirerapids` assertion (`EXEC_ERR_UD`
  instead of `EXEC_OK`) before `tools/cpus.dat` is edited.
- Failure paths: existing `broadwell` rejection (`EXEC_ERR_UD`), `profile == NULL`
  acceptance (`EXEC_OK`), and `0F 1C /1` / `REX.R` / `LOCK` / truncation rejections in
  `phase13_cldemote_prefetch` remain unchanged.

## Acceptance

- [x] Card promoted to `Confirmed` before any implementation code is written (AGENTS.md §2 / §4).
- [x] Red phase: `python tools/verify.py --only "test_exec|test_tatum_embed"` — `test_exec`
      failed at `tests/unit/test_exec.c:9374` (`exec_step(&g_cpu) == EXEC_OK`), 1 of 6145 checks failed.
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
- [ ] No English design/specification document change: `ADR-0295` stays Accepted with its
      follow-up now closed by this card; `docs/design-execution-engine.md` §10 needs no edit.

## Actual Changes / Deviations (fill in when done)

- `tools/cpus.dat`: appended `,cldemote` to the `sapphirerapids` named CPU model row.
- `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
  `python tools/gen_cpu_tables.py` (115 features, 62 cpus, 276 registers).
- `tests/unit/test_exec.c`: extended `phase13_profile_gating` with one `sapphirerapids`
  `cldemote [rbx]` (`0F 1C 03`) `EXEC_OK` assertion.
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`; handoff recorded in `.ai/sessions/SESSION-20261229-36.md`.
- TDD evidence: red `python tools/verify.py --only "test_exec|test_tatum_embed"` →
  `test_exec.c:9374` failed, 1 of 6145 checks; green same command → 100% passed.
  Full T3 (`python tools/verify.py --force`): 8 docs-only gates OK, Debug 344/344,
  Release 344/344 (2 host-conditional skips: `elf32_e2e`, `macho64_e2e`).
- Deviations: none. Commit not made (awaiting owner authorization).
