---
title: "--report-isa: CLI minimum-ISA audit report for a source file (L2)"
adr_id: ADR-0311
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0311 `--report-isa`: CLI Minimum-ISA Audit Report (L2)

- **Status**: Accepted (2027-01-02; owner approved via "确认，提交"; to be implemented by `TC-531`)
- **Date**: 2027-01-02
- **Scope**: `src/isa_audit.c` (new), `src/isa_audit.h` (new), `src/cli_args.c`, `src/cli_run.c`,
  `src/cli_internal.h`, `src/lang_asm_encode.c`, `src/lang_asm_internal.h`, `src/diag_codes.def`,
  `tests/cli/audit_e2e.py` (new), `tests/test-cases.cmake`, `docs/test-cases.md` (generated),
  `docs/diagnostics.md` (generated), `docs/operations.md`, `docs/high-level-design.md`,
  `docs/technology-selection.md`, `docs/adr/README.md`
- **Related**: `ADR-0310` (`--explain`, the per-instruction slice of the same brainstorm §2.2
  direction; this ADR is the aggregate slice), `ADR-0125` (128-bit `CpuFeat` mask), `ADR-0001`
  (data-table-driven instruction behavior — the audit reads the same `feat` columns the encoder
  gates with), `PLAN-BRAINSTORM-FEATURES` §2.2
- **Technical selection sync**: `docs/technology-selection.md` §7.10 (to be written in the same
  batch this ADR becomes `Accepted`)

## 1. Background and problem

1. The assembler already gates every instruction against the enabled CPU profile: the encoder
   resolves a winning form and tests `cpu_has(a, f->feat | d->feat)` (`lang_asm_encode.c`,
   form-level and def-level gate points). The gate is a `CpuFeat` mask (`ADR-0125`) whose keys
   are the 115 `[isa]` entries of `tools/cpus.dat` with parent-closure semantics.
2. This gate answers "is this instruction allowed by the declared `cpu` directive", not "what
   does the whole file actually require". A developer shipping to older machines has no CLI way
   to learn that 99% of a file needs SSE2 while line 412 quietly uses AVX2 — the assembly
   succeeds against `cpu all` and the `#UD` happens on the target machine.
3. `ADR-0310` shipped the per-instruction slice (`--explain` / `--explain-bytes`) and its §7
  explicitly lists the aggregate minimum-CPU report as a review trigger. The brainstorm memo
   §2.2 names this slice `tatum audit` / `--report-isa`.
4. No CLI surface or internal collector for per-statement ISA requirements exists today; the
   capability data (`insns.dat` `feat` columns, `cpus.dat` model closures in
   `lang_cpu_tables.h`) is already in place.

## 2. Decision

### D1 — CLI surface

- New option `--report-isa` (no argument): runs the normal assembly pipeline on the positional
  input file, records the ISA requirement of every emitted instruction, and prints one audit
  report to stdout. It is a **report-only mode**: no output file is written; combining it with
  `-o` is a `CL` diagnostic. Input reading, `--syntax`, `--define`, `--include`, `--compat`,
  `-l`, `-g` and config handling behave exactly as in assemble mode.
- Mutually exclusive with every other output mode (`--disasm`, `--disasm-flat`, `-E`,
  `--emit-asm`, `--dump-tokens`, `--emit-doc`, `--list`, `-M`/`--MD`/`--MF`, `--explain`,
  `--explain-bytes`) — same exclusion set as `ADR-0310` D1. No short alias; unique-prefix
  matching follows the existing long-option rule.
- New companion option `--target-cpu <name>`: valid only together with `--report-isa`;
  `<name>` must match a `[cpu]` row name or alias in `tools/cpus.dat`. When given, the report
  additionally lists every instruction whose requirement is not contained in the target's
  closure (`violations`). ISA keys are compared only; bit-width consistency (`max_bits`) is
  not validated in this slice (16/32-bit output modes are future work; models with
  `max_bits < 64` are accepted as targets).
- Exit code: 0 when the report is produced, even with violations (report-only tool; an
  exit-code policy for CI gating is a review trigger). Assembly failures keep the existing
  `AS`/`EX`/`PA` diagnostics and rc 2; no report is printed on failure. Usage errors rc 2.

### D2 — Implementation path

- New module `src/isa_audit.c` (+ `isa_audit.h`), wired from `cli_run.c`, following the
  `explain_cmd.c` driver pattern (theme, diagnostics, exit-code handling identical).
- **Capture point**: the encoder. An optional audit collector hangs off the `Asm` context
  (nullable pointer; inactive in every existing path, so absent the option the assembler is
  byte-identical and allocation-free). At the data-row win point in `dispatch_insn()` — where
  the gate `f->feat | d->feat` is already computed for `cpu` gating — a successfully encoded
  emitting statement records `{CpuFeat gate, mnemonic, line, col}`.
  - FIXED forms are data rows and are captured with their own `feat` columns.
  - Hand-written encoder families (`in`/`out`, string instructions, descriptor instructions,
    the 13 remaining 80286 members — `design-insn-tables.md` §5) bypass form matching. They
    are counted into a separate **no-data-row bucket** with mnemonic + source position and no
    ISA keys attributed — the "undecided bucket" rule: never counted as gated, reported
    alongside the gated count.
  - Pseudo-data statements (`db`/`dw`/`dq`/…), directives, alignment padding and macros'
    non-emitting lines record nothing.
- **Aggregation** (in `isa_audit.c`, after assembly):
  - `isa:` — union of all captured gates, rendered as `CPU_FEAT_NAMES` display names
    ascending by bit (same strings as `ADR-0310` D3 `cpu:` line), comma-separated; `none`
    when every gated instruction has a zero gate.
  - `min-profile:` — every `[cpu]` model whose closure contains the union is a candidate;
    report the subset-minimal candidates (candidates whose closure does not strictly contain
    another candidate's closure), one representative per distinct closure (the first table
    row), sorted ascending by name — the generated `CpuDef` carries no year field; `none`
    when no model covers the
    union (possible for cross-vendor orthogonal combinations). This is a pure superset query —
    no new closure algebra is introduced; `cpus.dat`'s "no subtraction" limitation is harmless
    here.
- **Target comparison**: `--target-cpu` resolves the name/alias through the same model table
  the `cpu` directive uses; a violation is a captured instruction with
  `gate ⊄ target_closure`. Violations are listed in source order (line, then column) without
  cap.

### D3 — Output contract (INV-07: stdout layout is a public contract)

Plain text, one labelled block, pinned by Golden files at implementation:

```text
source:      app.asm
statements:  412 gated, 3 no-data-row
isa:         SSE2, AVX2
min-profile: haswell, zen+
target:      core2 (2 violations)
violation:   line 412: vpbroadcastd ymm0, xmm0 — requires AVX2
violation:   line 905: sha1msg1 xmm0, xmm1 — requires SHA
```

- `source:` echoes the input path as given on the command line.
- `statements:` gated count and no-data-row count; `0 gated, 0 no-data-row` is legal (a file
  with only directives) and prints `isa: none`, `min-profile: none`.
- `target:` line omitted when `--target-cpu` is absent; the count in parentheses is the
  number of `violation:` lines that follow.
- Exact wording, spacing and ordering are fixed at implementation and Golden-locked; the
  block ends with the last violation line (or `min-profile:` when no target is given).

### D4 — Diagnostics (new `CL` codes; 100% call-site gate maintained)

New `CL` codes assigned at implementation from the next free block after `CL029`, documented
in `docs/diagnostics.md` the same batch:

- `--target-cpu` without `--report-isa`; `--target-cpu` missing its argument; unknown
  `--target-cpu` name/alias; `--report-isa` combined with another output mode; `-o` combined
  with `--report-isa`.
- Assembly failures reuse existing `AS`/`EX`/`PA` diagnostics unchanged with their real
  source locations; the report is not printed.

### D5 — Compatibility and impact

- Additive CLI only: no existing option, default output, diagnostic, Golden, or generated
  artifact changes. `--show-config` is unaffected (neither option is a config item).
- New CTest case `audit_e2e` (Python black box) registered in `tests/test-cases.cmake`;
  `docs/test-cases.md` regenerated (`--check`). Success paths assert exact stdout; failure
  paths assert stderr code + rc per the "CLI 选项/诊断/退出码" row of the verification
  matrix (`AGENTS.md` §2.2).
- The encoder-core change is a nullable-hook addition; the "编码器核心代码" row applies (red
  test first + module tests + full Debug/Release ctest).
- Golden cases pin at least: an 8086-only file (baseline gates, empty target section), an
  SSE2 file audited against `core2` with one AVX2 outlier, a file exercising the no-data-row
  bucket (`in`, `movsb`), a zero-statement file, and every D4 negative path.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Subcommand style (`tatum audit ...`) | Same reason as `ADR-0310` §3: the CLI contract (`INV-07`) is option-based; a subcommand paradigm is a larger L2 shift. |
| Audit by decoding the assembler's own bytes (`lang_disasm_one_gate`) | Loses source-line attribution, padding bytes decode as pseudo-instructions, and the decoder gate is zero for hand-written families; the encoder's win point carries exactly the gate the assembler enforces (`INV-01` — one behavior, one description). |
| Collect through the embedding API (`tatum_embed` in-memory asm) | This slice is a single-file CLI report; internal capture avoids expanding the public embedding surface, which `ADR-0281` licenses separately. |
| Include binary (`.obj` / linked) audit in this slice | Needs object symbolization and a padding policy — its own slice and ADR; review trigger below. |
| Non-zero exit code on violations | An exit-code policy is CI-gating semantics; without a machine-readable report (`--json`) a non-zero rc is premature. Review trigger. |
| Attribute ISA keys to hand-written families in this slice | The families have no data rows; attributing keys by hand hardcodes behavior in C against `ADR-0001`. The undecided-bucket rule keeps the report honest until rows exist. |

## 4. Complete examples (positive and negative)

**Positive** — see D3 for the exact block; `--report-isa` with `--target-cpu core2` on a
mixed SSE2/AVX2 file.

**Positive** — audit-only file, no target:

```sh
tatum --report-isa boot8086.asm
```

prints `source:`/`statements:`/`isa:`/`min-profile:` lines and no `target:` line.

**Negative** — inputs and usages that must fail with a `CL` code and rc 2:

```text
tatum --report-isa                          # missing input file (existing rule)
tatum --target-cpu haswell foo.asm          # --target-cpu without --report-isa
tatum --report-isa --target-cpu foo.asm     # missing --target-cpu argument
tatum --report-isa --target-cpu nosuch foo.asm  # unknown model name/alias
tatum --report-isa --disasm foo.asm         # two output modes
tatum --report-isa -o out.bin foo.asm       # report-only mode rejects -o
tatum --report-isa broken.asm               # AS diagnostic, rc 2, no report
```

```text
"audit writes the output file and prints the report"     # WRONG: report-only
"violation lines change the exit code"                   # WRONG: rc 0 on any report
"min-profile lists every covering model"                 # WRONG: subset-minimal only
"string instructions appear in the isa: union"           # WRONG: no-data-row bucket
```

## 5. Consequences

**Positive**

- The §2.2 differentiator direction gets its aggregate slice on top of shipped data
  infrastructure; the report shape extends `ADR-0310`'s groundwork without re-licensing the
  CLI surface.
- The no-data-row bucket doubles as a live coverage probe: growth of that count is a signal
  to add data rows, consistent with the coverage-card discipline.

**Negative**

- One new module and a nullable hook in the encoder hot path; the hook is inactive in every
  existing path but the encoder core is touched (wider verification row applies).
- The report layout is a new user-visible surface to Golden-maintain.
- Out of scope, each a review trigger: machine-readable (`--json`) output, binary/object
  audit, exit-code-on-violation policy, per-function/per-section breakdown, shorter-
  equivalent-encoding suggestions, and attribution of ISA keys to hand-written families.

## 6. Verification

- `audit_e2e` (`tests/cli/audit_e2e.py`): D5 Golden success paths with exact stdout; every
  D4 negative case asserting the new `CL` code on stderr and rc 2; one case proving a normal
  assemble of the same source is byte-identical with the option absent; one case proving the
  report is byte-identical across two runs (determinism).
- Red phase: the new e2e fails on missing `--report-isa` before implementation.
- Full `python tools/verify.py` (9/9 gates, Debug + Release CTest) and
  `python tools/format.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/doc_version.py --check` at close-out.

## 7. Review triggers

- Revisit when adding `--json` output, binary/object audit, an exit-code policy for
  violations, per-section breakdown, or hand-written-family data rows (no-data-row bucket
  changes).
- Revisit if `cpus.dat` closure semantics change (subtraction expressiveness) or model-table
  lookup moves out of `lang_cpu_tables`.

## 8. Basis

- Code: `src/lang_asm_encode.c:2557` (def-level gate point), `src/lang_asm_encode.c:2682`
  (form-level gate point), `src/lang_asm_internal.h:1122-1125` (`cpu_has`/`cpu_allows` API),
  `src/lang_cpu_tables.h` (generated closures, `ADR-0125` mask), `src/cli_args.c` (option
  spec table), `src/explain_cmd.c` (driver pattern from `ADR-0310`/`TC-527`).
- Data: `tools/cpus.dat` header (closure rules, alias namespace, `max_bits` constraint),
  `tools/insns.dat` `feat` columns.
- Docs: `docs/design-insn-tables.md` §5 (hand-written families list), `ADR-0310` §3/§7
  (alternative rejection precedent, review trigger naming this slice),
  `docs/plan/feature-brainstorm-differentiators.md` §2.2 (candidate source, non-binding).
- Owner selection 2027-01-02: default orientation confirmed ("按默认取向起草 ADR 和任务卡")
  — `--report-isa` option form, source audit first, binary audit deferred.
