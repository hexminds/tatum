---
card_id: TC-531
title: Implement --report-isa CLI minimum-ISA audit report (ADR-0311)
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0311]
related_task: [PLAN-BRAINSTORM-FEATURES §2.2 aggregate slice]
related_inv: [INV-01, INV-06, INV-07, INV-08]
---

# TC-531 Implement `--report-isa` CLI Minimum-ISA Audit Report (ADR-0311)

## Goal
`tatum --report-isa foo.asm` assembles `foo.asm` and prints one Golden-pinned audit block
(statements gated / no-data-row, ISA union, subset-minimal CPU profiles, optional
`--target-cpu` violations with source lines) instead of writing an output file. Zero output
change for every existing command line.

## Basis
- Specification clause: `docs/charter.md` §5 (INV-07 CLI contract, INV-08 determinism)
- Design section: `docs/high-level-design.md` (new module entry), `docs/design-insn-tables.md` §5 (hand-written families), `docs/operations.md` (CLI reference)
- ADR: ADR-0311 (must be Accepted before implementation code is written)
- Upstream plan item: `docs/plan/feature-brainstorm-differentiators.md` §2.2; follow-on of `ADR-0310` / `TC-527` §7 review trigger
- Technical selection sync: `docs/technology-selection.md` §7.10 (written in the same batch ADR-0311 becomes Accepted)

## Change Level and Rationale
L2 — new CLI options (`--report-isa`, `--target-cpu`) and their stdout contract are public
API surface (INV-07), plus a new `CL` diagnostics block; change-control.md §1 L2 triggers
"public API/CLI contract" and "new diagnostics" both apply. No L3 trigger: charter, red
lines and verification matrix untouched.

## Design Proposal (implementation orientation only; rationale lives in ADR-0311)
1. **Change points and files**:
   - `src/isa_audit.c` (new) — audit driver (`isa_audit_run`: read input, optional preproc
     pass for nasm/masm/asm86 mirroring the embed in-memory path, in-memory flat-binary
     assembly via `lang_run_image_opts`, report rendering) + collector and aggregation.
   - `src/isa_audit.h` (new) — `IsaAuditCollector` + record/report entry points.
   - `src/cli_args.c` — option spec rows `--report-isa`/`--target-cpu`, parse dispatch,
     usage text, mutual-exclusion validation (CL006/CL011 conventions as explain; new
     CL030/CL031).
   - `src/cli_run.c` / `src/cli_internal.h` — `CliArgs` fields, exclude audit mode from
     output-name derivation, dispatch to `isa_audit_run` after the `TatumOptions`
     population.
   - `src/lang_asm.h` — `LangAsmOptions.audit` field (forward-declared collector type).
   - `src/lang_asm.c` — attach the collector to the final `Asm` right before pass 2 so
     records come from the definitive encode round only (relaxation rounds re-encode and
     would duplicate; pass 2 re-encodes every statement once).
   - `src/lang_asm_internal.h` — `Asm.audit` field.
   - `src/lang_asm_encode.c` — `encode_insn` wrapper (begin/commit per statement, hand
     bucket fallback) + gate note at the `emit_insn_form` win point in `enc_insn_db`.
     Statement text is rebuilt by joining statement tokens with deterministic spacing.
   - `src/lang_run.h` / `src/lang_run.c` — `lang_run_image_opts` gains a trailing
     `IsaAuditCollector *audit` parameter (two embed call sites pass NULL).
   - `src/lang_cpu_tables.c` + `tools/gen_cpu_tables.py` — exported model enumeration
     (`cpu_model_count()` / `cpu_model_at()`); declarations emitted into the generated
     header, definitions hand-written in the `.c` (single-definition rule ADR-0029).
   - `src/diag_codes.def` — new `CL030`/`CL031` (usage conditions with no existing-code
     precedent; conflicts and missing-argument reuse CL006/CL011 as explain does).
   - `src/CMakeLists.txt` — add `isa_audit.c` to the `tatum` target sources.
   - `tests/cli/audit_e2e.py` (new) + `tests/test-cases.cmake` — e2e registration.
2. **Approach**: reuse `lang_cpu_tables.h` closures and `CPU_FEAT_NAMES`; the collector is
   a nullable hook on `Asm` plus a per-statement pending slot (`begin` → `note_gate` from
   the encoder win point → `commit` from the `encode_insn` wrapper records gated or
   hand-bucket). Aggregation and rendering live in `isa_audit.c`; min-profile uses a pure
   superset query over exported model rows, subset-minimal filter, one representative per
   distinct closure (first table row), sorted by name. Audit assembly runs in memory in
   flat-binary mode (`lang_run_image_opts` already pins `TATUM_FORMAT_BIN`); `-f` does not
   affect the report.
3. **Compatibility and impact**: purely additive; no existing bytes, API, diagnostics,
   Golden or generated artifact changes. New public surface: two options + report block +
   `CL030`/`CL031`. New Golden-locked report layout pinned by `audit_e2e`.
4. **Rejected alternatives and why**: see ADR-0311 §3 (subcommand form; decode-own-bytes;
   embedding-API collection; binary audit in this slice; non-zero rc on violations).
5. **Verification method**: `audit_e2e` Golden cases (expected values measured with this
   tree's assembler probes and cross-checked against `insns.dat` `feat` columns and
   `cpus.dat` closures; `--explain cpu:` lines of the same instructions); negative cases
   assert expected codes + rc 2; determinism case (two runs byte-identical);
   assemble-mode byte-identity case.

## Files Allowed to Change (whitelist)
- `src/isa_audit.c` (new)
- `src/isa_audit.h` (new)
- `src/cli_args.c`
- `src/cli_run.c`
- `src/cli_internal.h`
- `src/lang_asm.h`
- `src/lang_asm.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_encode.c`
- `src/lang_run.h`
- `src/lang_run.c`
- `src/lang_cpu_tables.c`
- `src/diag_codes.def`
- `src/CMakeLists.txt`
- `tools/gen_cpu_tables.py`
- `tests/cli/audit_e2e.py` (new)
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated)
- `docs/diagnostics.md` (generated)
- `docs/operations.md`
- `docs/high-level-design.md`
- `docs/technology-selection.md`
- `docs/adr/0311-isa-audit-report.md`
- `docs/adr/README.md`
- `docs/zh-Hans/operations.md` (mirror of the operations.md change)
- `.ai/sessions/` + `.ai` indices (regenerated)

## Explicitly Forbidden
- No changes to existing diagnostics text, exit codes, or `--show-config` Golden.
- No hand edits to generated artifacts (`docs/test-cases.md`, `docs/diagnostics.md`,
  `lang_cpu_tables.h`, `lang_insn_tables.h`) — regenerate only (AGENTS.md §8).
- No data-row additions to `tools/insns.dat` or `tools/cpus.dat` in this card.
- No JSON output, binary audit, or exit-code-on-violation policy (ADR-0311 §5 out of scope).

## Test Plan (fill in before implementation)
- Tests added: `tests/cli/audit_e2e.py` (case numbering assigned at implementation).
- Red-phase command and expected failure: `python tools/verify.py --only audit_e2e` — fails
  with unknown-option/`CL` usage diagnostic because `--report-isa` does not exist yet.
- Failure paths: `--target-cpu` without `--report-isa`; missing argument; unknown model;
  another output mode combined; `-o` combined; assembly failure (existing `AS` code, rc 2,
  no report).

## Acceptance
- [x] Red phase: tests written first and seen failing — `python tools/verify.py --only audit_e2e` failed with `unrecognized option '--report-isa'` (CL011, rc 2) before implementation
- [x] Green phase: `python3 tests/cli/audit_e2e.py --tatum build/debug/bin/tatum` PASS and `ctest -R audit_e2e` PASS in Debug and Release
- [x] Full verification per `AGENTS.md` §2.2 rows "CLI 选项/诊断/退出码" and "编码器核心代码": golden block + stdout/stderr/rc contract, doc sync, full Debug/Release ctest (350 cases; 346 pass, 4 pre-existing local NASM-version failures confirmed identical on a clean tree)
- [x] Generated artifacts regenerated and passing their check scripts (`docs/diagnostics.md`, `docs/test-cases.md`, `lang_cpu_tables.h`, `diag_codes_table.h`)
- [x] Controlled documents bumped; one `+0.1` round each
- [x] ADR approval synced to `docs/technology-selection.md` §7.10 in the same batch; close-out backfilled actual diagnostics (`CL030`/`CL031`, 631 codes / 1925 call sites) and regression case paths (`audit_e2e`)
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings in the new/modified sources

## Documents to Sync
- [x] `docs/operations.md` (CLI reference: both options, report contract)
- [x] `docs/high-level-design.md` (module list: `isa_audit`)
- [x] `docs/diagnostics.md` (generated; new `CL` codes)
- [x] `docs/test-cases.md` (generated; `audit_e2e`)
- [x] `docs/technology-selection.md` §7.10
- [x] `docs/adr/README.md` (index: ADR-0311)
- [x] `docs/zh-Hans/operations.md` (mirror; version-aligned, translation lags per baseline)
- [x] `docs/development-status.md` (snapshot at milestone boundary only — unchanged this round)
- [x] `tracking/development-log.md` (chronicle entry)

## Actual Changes / Deviations (fill in when done)

- **Implementation**: `src/isa_audit.c/.h` (plural: `src/isa_audit.c` collector + aggregation + render, `src/isa_audit_cmd.c` CLI driver), `src/cli_args.c`/`src/cli_run.c`/`src/cli_internal.h`, `src/lang_asm.h`/`src/lang_asm.c`/`src/lang_asm_internal.h`/`src/lang_asm_encode.c`/`src/lang_asm_output.c`, `src/lang_run.h`/`src/lang_run.c`, `src/tatum_embed.c`, `src/lang_cpu_tables.c` + `tools/gen_cpu_tables.py`, `src/diag_codes.def`, `src/CMakeLists.txt`, `tests/cli/audit_e2e.py` (new), `tests/CMakeLists.txt` + `tests/test-cases.cmake`.
- **Deviations from the design proposal** (proposal amended first, per contract):
  1. ADR-0311 §D2 `min-profile` ordering amended during implementation: `CpuDef` has no
     `year` field, so ordering is by name only (version 0.2 → 0.3; zh mirror re-copied).
  2. Layer split: the collector+aggregation+render stay in `src/isa_audit.c` (added to
     `tatum_asm` so the encoder can call it); the CLI driver moved to new
     `src/isa_audit_cmd.c` (added to `tatum`), because `tatum_asm` is linked into the
     executable and the driver depends on `tatum`-layer diagnostics.
  3. `cpu_model_count()`/`cpu_model_at()`: declared in the generated `lang_cpu_tables.h`
     by `tools/gen_cpu_tables.py` AND defined in `tools/gen_cpu_tables.py`'s emitted
     `.c` body — `src/lang_cpu_tables.c` is itself a generated artifact (hand edits were
     discarded by regeneration, per AGENTS.md §8).
  4. `src/lang_asm_output.c`: `asm_init()` does not zero-init the struct, so the new
     `Asm.audit` field is explicitly set to NULL there (outside the original whitelist;
     fixes the crash the regression run caught in `golden_asm_pipeline`).
  5. `src/tatum_embed.c` + `tests/CMakeLists.txt` and generated artifacts outside the
     original list (`docs/test-cases.md`, `docs/diagnostics.md`, `src/diag_codes_table.h`,
     `src/lang_cpu_tables.h`, `docs/zh-Hans/high-level-design.md` version alignment,
     `docs/zh-Hans/adr/0311` mirror).
- **Red/green evidence**: red `--only audit_e2e` failed with `unrecognized option
  '--report-isa'` (CL011, rc 2); green `audit_e2e` PASS in Debug and Release; full Debug
  ctest 350 cases / 346 pass / 4 pre-existing local NASM-version failures (verified on a
  clean tree via stash); Release `python tools/build.py -c release --test` same failures,
  all environment-related (`unit_python` needs Python 3.10+, NASM comparison cases need
  NASM 3.02). Unresolved: none.
