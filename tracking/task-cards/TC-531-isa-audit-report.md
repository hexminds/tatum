---
card_id: TC-531
title: Implement --report-isa CLI minimum-ISA audit report (ADR-0311)
level: L2
status: Confirmed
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
   - `src/isa_audit.c` (new) — audit collector, aggregation (ISA union, subset-minimal
     profiles via generated model closures), report rendering, target comparison.
   - `src/isa_audit.h` (new) — collector struct + `isa_audit_*` entry points.
   - `src/cli_args.c` — option spec rows for `--report-isa` and `--target-cpu`.
   - `src/cli_run.c` / `src/cli_internal.h` — mode wiring, mutual-exclusion checks, drive
     the audit report (explain_cmd driver pattern).
   - `src/lang_asm_encode.c` / `src/lang_asm_internal.h` — nullable audit collector on the
     `Asm` context; record `{gate, mn, line, col}` at the data-row win point in
     `dispatch_insn()`; hand-written families counted into the no-data-row bucket.
   - `src/diag_codes.def` — new `CL` codes from the next free block after `CL029`.
   - `tests/cli/audit_e2e.py` (new) + `tests/test-cases.cmake` — e2e registration.
2. **Approach**: reuse `lang_cpu_tables.h` closures and `CPU_FEAT_NAMES`; reuse the existing
   assembly pipeline unchanged (report-only: no output write); the collector is a nullable
   hook inactive in all existing paths. Aggregation and rendering live in `isa_audit.c`, not
   in the encoder.
3. **Compatibility and impact**: purely additive; no existing bytes, API, diagnostics,
   Golden or generated artifact changes. New public surface: two options + report block +
   new `CL` codes. New Golden files pin the report layout.
4. **Rejected alternatives and why**: see ADR-0311 §3 (subcommand form; decode-own-bytes;
   embedding-API collection; binary audit in this slice; non-zero rc on violations).
5. **Verification method**: `audit_e2e` Golden cases (expected values: manual derivation
   from `insns.dat` `feat` columns and `cpus.dat` closures; cross-checked with
   `--explain cpu:` output of the same instructions); negative cases assert new `CL` codes +
   rc 2; determinism case (two runs byte-identical); assemble-mode byte-identity case.

## Files Allowed to Change (whitelist)
- `src/isa_audit.c` (new)
- `src/isa_audit.h` (new)
- `src/cli_args.c`
- `src/cli_run.c`
- `src/cli_internal.h`
- `src/lang_asm_encode.c`
- `src/lang_asm_internal.h`
- `src/diag_codes.def`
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
- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: the relevant tests all green after implementation (record command + pass count)
- [ ] Full verification run per `AGENTS.md` §2.2 rows "CLI 选项/诊断/退出码" (Golden +
      stdout/stderr/rc contract + doc sync) and "编码器核心代码" (failing test first +
      module tests + full Debug/Release ctest)
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] ADR approval synced to `docs/technology-selection.md` §7.10 in the same batch;
      close-out backfilled actual diagnostics and regression case paths
- [ ] Commit message contains a type prefix and a number anchor
- [ ] No new compiler warnings

## Documents to Sync
- [ ] `docs/operations.md` (CLI reference: both options, report contract)
- [ ] `docs/high-level-design.md` (module list: `isa_audit`)
- [ ] `docs/diagnostics.md` (generated; new `CL` codes)
- [ ] `docs/test-cases.md` (generated; `audit_e2e`)
- [ ] `docs/technology-selection.md` §7.10
- [ ] `docs/adr/README.md` (index: ADR-0311)
- [ ] `docs/zh-Hans/operations.md` (mirror)
- [ ] `docs/development-status.md` (snapshot at milestone boundary only)
- [ ] `tracking/development-log.md` (chronicle entry)

## Actual Changes / Deviations (fill in when done)
(none yet)
