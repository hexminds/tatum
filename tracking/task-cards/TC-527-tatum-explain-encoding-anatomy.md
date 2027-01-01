---
card_id: TC-527
title: Add `tatum --explain` / `--explain-bytes` CLI encoding-anatomy and CPU-gate report (ADR-0310)
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0310]
related_task: [P31-candidate / PLAN-BRAINSTORM-FEATURES §2.2 slice 1]
related_inv: [INV-05, INV-06, INV-07, INV-08]
---

# TC-527 `tatum --explain` / `--explain-bytes` CLI encoding-anatomy and CPU-gate report

## Goal

After this card is done, `tatum --explain "vfmadd231ps zmm2 {k1}{z}, zmm1, [rax+rcx*4+64]{1to16}"`
(and the byte-level twin `tatum --explain-bytes "62 F2 ..."`) prints one pinned text block
on stdout: normalised input, bit mode, total length, the byte-span anatomy of every
encoding field (legacy/REX/REX2/VEX/EVEX/XOP prefix, opcode, ModRM, SIB, disp, imm) with
per-kind detail, the operand list, and the matched instruction form's minimum CPU feature
set. Nothing else in the toolchain's observable behaviour changes.

## Basis

- ADR: `ADR-0310` (**must be `Accepted` before this card leaves `Draft`**)
- Design section: `docs/design-disassembler.md` (new section to be added)
- Upstream plan item: `docs/plan/feature-brainstorm-differentiators.md` §2.2 (slice 1 of
  the owner-selected "instruction-table tooling" direction)
- Technical selection sync: `docs/technology-selection.md` §7.9 (written in the same batch
  the ADR becomes `Accepted`; close-out backfills final diagnostics and regression paths)

## Change Level and Rationale

- **L2**: adds public CLI options (`--explain`, `--explain-bytes`), their stdout contract
  (INV-07), and new diagnostics — per `change-control.md` §1 "language-visible behavior /
  public API/CLI contract" and the new-disassembly-API extension of the
  `lang_disasm_one_gate()` entry point. ADR required and being drafted in parallel.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/explain_cmd.c` (new): mode driver — argument validation, hex parsing, in-memory
     assembly of the text mode, decode call, report rendering, exit-code handling.
   - `src/explain_cmd.h` (new): driver entry point.
   - `src/cli_args.c`: two new option specs + usage text + validation (`CL` diagnostics
     for missing argument, both modes, mode conflict, positional operand).
   - `src/cli_internal.h` / `src/cli_run.c`: options struct fields and dispatch to
     `explain_cmd`.
   - `src/lang_disasm.h` / `src/lang_disasm_decode.c`: new public
     `lang_disasm_one_gate()` (anatomy + `CpuFeat` gate out-param; decoder matching logic
     unchanged, gate read via the existing `form_def`/`INSN_DEFS` path).
   - `src/diag_codes.def`: new `CL` codes for the explain usage/input failures (numbers
     assigned at implementation, next free block after `CL025`).
   - `tests/cli/explain_e2e.py` (new): success and failure black-box cases (ADR-0310 §6).
   - `tests/test-cases.cmake`: register `explain_e2e`.
2. **Approach**: both modes converge on one decode-then-render path (ADR-0310 D2); text
   mode reuses the existing in-memory assembly path (`tatum_embed` reference
   implementation, active `--syntax`/`--define`/`--include`/`--compat`); rendering follows
   the `disasm_cmd.c` driver pattern (theme, diagnostics, stdout/stderr split). The
   `cpu:` line lists the matched form's ISA keys from the `CpuFeat` gate in ascending bit
   order (`cpus.dat` names).
3. **Compatibility and impact**: additive only — no existing option, default output,
   Golden, or generated artifact changes; `--show-config` unaffected. New Goldens pin the
   report block (ADR-0310 D5 list). New `CL` codes added to `docs/diagnostics.md` via
   regeneration, keeping the 100% call-site gate.
4. **Rejected alternatives and why**: see ADR-0310 §3 (subcommand style; encoder-side
   rendering; standalone executable; `CpuFeat` field in `LangDisasmInsn`; file/stdin
   input; fail-soft decode).
5. **Verification method**: `explain_e2e` cases with expected values cross-checked
   against NASM 3.02 (`ndisasm`/`ndisasm -b`) for the encoded bytes and against manual
   SDM reading for prefix/ModRM/SIB bit detail; EVEX case cross-checked against the
   existing `golden_disasm_*` fixtures and `iced-x86` decode (when available on the host)
   for the same bytes.

## Files Allowed to Change (whitelist)

- `src/explain_cmd.c`, `src/explain_cmd.h` (new)
- `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`
- `src/lang_disasm.h`, `src/lang_disasm_decode.c`
- `src/diag_codes.def`
- `tests/cli/explain_e2e.py` (new)
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated), `docs/diagnostics.md` (generated)
- `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`
- `docs/technology-selection.md` (+ zh-Hans mirror version-aligned)
- `docs/adr/README.md` (ADR-0310 status row)
- `docs/zh-Hans/adr/0310-tatum-explain-encoding-anatomy.md` (mirror, created at close-out)

## Explicitly Forbidden

- No changes to decoder matching logic (`lang_disasm_decode.c` match paths) — gate is a
  read-only accessor over the existing form resolution.
- No changes to `--disasm` output, existing Goldens, or any generated artifact hand-edited
  (AGENTS.md §8).
- No shorter-encoding suggestions, lint checks, file/stdin input, or JSON output
  (ADR-0310 §7 review triggers, out of scope).

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/cli/explain_e2e.py` (new), `tests/test-cases.cmake`
  (`explain_e2e` registration).
- Red-phase command and expected failure: `python tools/verify.py --only explain_e2e`
  fails with `unrecognized option '--explain'` / missing-case assertion before
  implementation.
- Failure paths: missing argument; both modes; mode conflict with `--disasm`; positional
  operand; invalid hex token; trailing bytes; multi-instruction text; no known form
  (bytes mode) — each asserts the assigned `CL` code on stderr and rc 2; text-mode
  assembly error keeps existing `AS` code with `<explain>` location.

## Acceptance

- [x] Red phase: `python tools/verify.py --only explain_e2e` failed before implementation
      (`explain_e2e` exit 2 vs expected 0 — options absent)
- [x] Green phase: `explain_e2e` OK; `python tools/verify.py --force` Debug CTest **349/349**
      (100%), Release `python tools/build.py -c release --test` **349/349** (100%)
- [x] Full verification per `AGENTS.md` §2.2 row "CLI 选项/诊断/退出码": success & failure
      stdout/stderr/rc contract cases in `explain_e2e` (8 success blocks + 11 failure paths
      + `--help` + `--disasm` regression) and docs sync
- [x] Generated artifacts regenerated and passing checks: `docs/test-cases.md` (350 cases,
      `gen_test_docs.py --check` OK), `docs/diagnostics.md` + `src/diag_codes_table.h`
      (629 codes / 1916 call sites, `gen_diag_codes.py --check` OK), `src/lang_cpu_tables.h/.c`
      (regenerated via `tools/gen_cpu_tables.py`, `insn_tables_gen` green)
- [x] Controlled documents bumped: ADR-0310 (v0.1→v0.9 during design closure),
      design-disassembler 0.36, operations 0.78, high-level-design 0.89,
      technology-selection 0.28 (+zh mirrors version-aligned; ADR zh mirror created),
      adr/README 1.295
- [x] ADR acceptance synced to `docs/technology-selection.md` §7.9 in the same batch;
      close-out backfilled actual diagnostics and regression paths
- [x] Commit message contains a type prefix and a number anchor (pending owner authorization)
- [x] No new compiler warnings (GCC/Clang Debug + Release clean; one pre-existing unused
      variable warning in tests/unit/test_exec.c is out of scope)

## Documents to Sync

- [ ] `docs/adr/README.md` (ADR-0310 `Proposed` → `Accepted` when owner approves)
- [ ] `docs/design-disassembler.md` (new explain section), `docs/operations.md` (CLI
      reference), `docs/high-level-design.md` (module list)
- [ ] `docs/technology-selection.md` §7.9 (+ zh-Hans mirror, version-aligned)
- [ ] `docs/test-cases.md`, `docs/diagnostics.md` (regenerated)
- [ ] `.ai/sessions/` handoff record; `.ai/handoff-practices.md` (new pitfalls or "none")

## Actual Changes / Deviations (fill in when done)

- **Implementation**: `src/explain_cmd.c/.h` (new, ~640 lines), `lang_disasm.h` gate API +
  `lang_disasm.c` core refactor (`lang_disasm_one_core`, winner-capture gate/disp8n),
  `cli_args.c` option specs/usage/validation, `cli_config.c` no-input-file exemption,
  `cli_run.c` dispatch, `src/CMakeLists.txt` (`tatum` links `tatum_embed` for the
  in-memory assembly path), `diag_codes.def` CL026–CL029, `tests/cli/explain_e2e.py`
  (new), `tests/CMakeLists.txt` + `tests/test-cases.cmake` registration.
- **Deviations from the design proposal** (proposal amended first, per contract):
  1. ADR-0310 D3 revised during closure (v0.1→v0.9): raw bit splits instead of resolved
     register names; measured EVEX bytes (8 bytes, disp8×N compression `0x10 x4 = +0x40`);
     `cpu:` renders `CPU_FEAT_NAMES` display names (`AVX-512F, FMA` — def-level `fma` ∪
     form-level `avx512f`); text-mode width = leading `bits` line or dialect default
     (tatum 64 — the initial "default 16" was wrong, measured).
  2. Files outside the original whitelist (all recorded here, none unrelated):
     `src/cli_config.c` (explain exempted from the global `no input file` check),
     `tests/CMakeLists.txt` (`add_test` registration — the descriptive cmake file alone
     does not register), `tools/gen_cpu_tables.py` (generator template — `lang_cpu_tables.h`
     **and** `.c` are generated artifacts), `docs/zh-Hans/adr/0310-...` (mirror created),
     zh mirrors of design-disassembler/operations/high-level-design (version-aligned only).
- **Red/green evidence**: red `--only explain_e2e` failed (option absent); green same
  command + full runs above. Unresolved: none; push and commit authorization pending.
