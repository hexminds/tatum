---
title: Tatum Documentation Index
doc_id: INDEX

version: 0.83
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: overview
source_of_truth: true
---

# Documentation Index

> **This file is a document map, not a content authority.** The single source of truth for each class of fact is in the "Single source of truth" column below and [`AGENTS.md`](../AGENTS.md) §6 "Single source of truth quick reference". When documents conflict, follow the priority in [`AGENTS.md`](../AGENTS.md) §1.

The document framework is organized for this project: baseline documents use semantic names (the name carries the role), the rest are grouped by purpose into `adr/`, `plan/`, `process/`, `reference/`; the input evidence for decisions (external-source registry, architecture comparisons, encoding-compatibility notes, forensic scripts) is registered centrally in §1.5 "Evidence and forensics", all with `source_of_truth: false`, and conflicts are resolved in favor of the baseline document that cites them. Project-specific documents are registered in their own section; tests and tools are registered by real directory in §1.6 and §1.7, and collaboration runtime in §1.8. The repo-root files `CODE_OF_CONDUCT.md`, `COMMUNITY.md`, `CONTRIBUTING.md`, `SECURITY.md`, `SUPPORT.md` are front-door files for external readers, each with its own authority scope; they are not part of the `docs/` controlled set and are not registered in this index (details of community platforms/rules/decision paths are in `community.md` §1.2, entry navigation in `COMMUNITY.md`); this index and those files do not override each other.

Registration boundary of this index: every document in the `docs/` root is required by [`tests/check_docs.py`](../tools/check_docs.py) to be registered in §1 of this index (including the two generated artifacts in §1.6); `adr/` is covered document by document by [`adr/README.md`](./adr/README.md) and checked by the same script; `comparison/` is covered document by document by [`comparison/README.md`](./comparison/README.md) and cross-checked against this list; `process/`, `plan/`, `reference/`, `onboarding/` are registered document by document in the tables of this section; project-level tracking records live in `tracking/` (evidence-type carriers are registered uniformly in §1.5). Each subdirectory's own list is a **drill-down entry** of this index; cross-checking the two lists reveals missing registrations; a missing drill-down list means that directory is not part of the controlled document set.

## 1. Document map

Reader/contributor role abbreviations: **OWNER** = project owner; **A** = AI Agent; **ARCH** = architect; **D** = developer; **T** = tester; **REV** = reviewer; **SEC** = security reviewer; **DOC** = doc maintainer; **REL** = release/maintenance owner; **CONTRIB** = new contributor. Duties, decision authority and reading paths are in [`roles.md`](./roles.md); external user roles are in [`requirements.md`](./requirements.md) §3.

### 1.1 Baseline documents

| Document | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`AGENTS.md`](../AGENTS.md) | AI collaboration contract: priority, must-dos before every task, red lines, permission and tiering quick reference | Accepted | No (summary, details in `process/`) |
| [`index.md`](./index.md) | This file: document map, reading order, status definitions, frontmatter conventions, maintenance rules | Accepted | **Yes (map)** |
| [`charter.md`](./charter.md) | Vision, what we do, Non-goals, principles, invariants INV-01–08, success metrics, security-boundary summary | Accepted | **Yes (scope and invariants)** |
| [`glossary.md`](./glossary.md) | Unique term definitions and prohibited usages | Accepted | **Yes (terms)** |
| [`requirements.md`](./requirements.md) | 105 FR + 8 NFR, numbering and granularity rules, status definitions | Accepted | **Yes (requirement numbering)** |
| [`technology-selection.md`](./technology-selection.md) | Build/language selection, tool scripts, external cross-check tools, dependency list, deferred items | Accepted | **Yes (selection conclusions)** |
| [`high-level-design.md`](./high-level-design.md) | Module layout, token model, expansion engine, storage, public API and diagnostics | Accepted | **Yes (architecture)** |
| Low-level design (12 parts, listed below) | Translation unit and output contract, language behavior, keywords, macro semantics, instruction tables, object files, pass structure and relaxation reuse, text ownership, disassembly, offline execution engine, dialect/mode dispatch and output/CLI surface (split by topic, not merged into a single file) | Accepted / Draft (see each file) | **Yes (per-topic contracts, except Draft)** |
| [`traceability.md`](./traceability.md) | Full-chain matrix FR/NFR → design → ADR → implementation → test; coverage gaps | Accepted | **Yes (requirement coverage)** |
| [`security-privacy.md`](./security-privacy.md) | Trust boundaries, threat model T-01–T-10, resource limits, filesystem boundary, security gaps | Accepted | **Yes (security and privacy)** |
| [`operations.md`](./operations.md) | Environment requirements, build commands, local limits, release and rollback, backup risks | Accepted | **Yes (build and operations)** |

The 12 low-level design documents (topic-based):

- [`language-specification.md`](./language-specification.md), [`syntax-v0.1.md`](./syntax-v0.1.md), [`keywords.md`](./keywords.md), [`macro-system.md`](./macro-system.md)
- [`design-frontends.md`](./design-frontends.md), [`design-insn-tables.md`](./design-insn-tables.md), [`design-object-files.md`](./design-object-files.md), [`design-linker.md`](./design-linker.md), [`design-assembler-passes.md`](./design-assembler-passes.md)
- [`design-text-pool.md`](./design-text-pool.md), [`design-disassembler.md`](./design-disassembler.md), [`design-execution-engine.md`](./design-execution-engine.md)

**Why low-level design is split into several documents**: this project's low-level contracts fall into non-overlapping topics such as language behavior, macro semantics, instruction tables, object files and execution engine; merging them would exceed 5000 lines and every change would conflict. Hence the 12 topic-based documents above, each filename being its topic name; maturity is expressed by each file's frontmatter `status` and does not determine placement.

### 1.2 Supplemental documents (project-specific)

Registered in three groups by responsibility. Grouping changes only presentation, not contract hierarchy; fact authority still follows the "Single source of truth" column.

**Status and history**

| File | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`development-status.md`](./development-status.md) | Milestone snapshot: phase, key facts, latest 5 entries, next steps, open items, key numbers (≤ 24 KB, read on demand; session start reads the auto-generated `.ai/STATUS.md`) | Accepted | **Yes (current state)** |
| [`tracking/development-log.md`](../tracking/development-log.md) | Full development chronicle (append-only, incl. every batch's commits, verification results and open items) | Accepted | **Yes (historical facts)** |
| [`development-plan.md`](./development-plan.md) | **Deprecated**: split guide and section mapping (content moved to `plan/`) | Deprecated | No (guide) |
| [`plan/archive/*.md`](./plan/archive/) | Archived standalone implementation plans (no frontmatter, exempt from controlled gates) | — | No (archived plans) |

**Guides and onboarding**

| File | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`roles.md`](./roles.md) | Internal reader/contributor roles: duties, decision authority, reading paths and role codes | Accepted | **Yes (roles and duties)** |
| [`community.md`](./community.md) | Community platforms, discussion categories, participation rules, decision paths and official channels (GitHub only) | Accepted | **Yes (community rules)** |
| [`guide-onboarding.md`](./guide-onboarding.md) | Newcomer entry page: route, shortest closed loop and ten forbidden zones; detail in `onboarding/` | Accepted | No (guide) |
| [`onboarding/README.md`](./onboarding/README.md) | Onboarding index: license boundary, role routes, four main docs and completion markers | Accepted | No (guide) |
| [`onboarding/environment.md`](./onboarding/environment.md) | Environment setup, first build, first run/test and troubleshooting | Accepted | No (guide) |
| [`onboarding/workflow.md`](./onboarding/workflow.md) | Change tiering, task cards, DoR/DoD, TDD, verification matrix, commit/review and external contribution | Accepted | No (guide) |
| [`onboarding/codebase-tour.md`](./onboarding/codebase-tour.md) | Code map, main pipeline, finding an entry by change type, tracing `mov eax, 60` | Accepted | No (guide) |
| [`onboarding/tutorial-30-days.md`](./onboarding/tutorial-30-days.md) | 30-day daily plan, weekly acceptance and capstone | Accepted | No (guide) |
| [`guide-add-instruction.md`](./guide-add-instruction.md) | Flow, checklists and pitfall library (1–50) for adding an instruction | Accepted | No (guide) |
| [`guide-user-manual.md`](./guide-user-manual.md) | User manual: CLI, macros and meta-statements, pseudo-ops, operands and addressing, output and limits, each with reproducible examples | Draft | No (manual) |
| [`learn/README.md`](./learn/README.md) | Learning center index: progressive hands-on course, module map, prerequisites and skills checklist | Draft | No (guide) |
| [`learn/01-foundations.md`](./learn/01-foundations.md) | Module 1: the four tools, four dialects, eight output formats, first bytes, listing and layout directives | Draft | No (guide) |
| [`learn/02-lang-macros.md`](./learn/02-lang-macros.md) | Module 2: the `#`-directive (native `tatum`) macro language — constants, expressions, variables, macros, imports, conditionals and loops | Draft | No (guide) |
| [`learn/03-preproc-macros.md`](./learn/03-preproc-macros.md) | Module 3: the `%`-directive (NASM-compatible, `--syntax=nasm`) preprocessor — macros, repetition, conditionals, context stack and preprocessor functions | Draft | No (guide) |
| [`learn/04-assembly.md`](./learn/04-assembly.md) | Module 4: statements, data pseudo-ops, labels, operands and addressing, prefixes, instruction families and dialects | Draft | No (guide) |
| [`learn/05-toolchain.md`](./learn/05-toolchain.md) | Module 5: `tatum-dbg`, `tatum-link`, `tatum-ar` — object files, linking, archiving and interactive debug/execution | Draft | No (guide) |

**Specifications and tools**

| File | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`testing.md`](./testing.md) | Test strategy, directory organization, verification matrix, external cross-check tools and report format | Accepted | **Yes (test strategy)** |
| [`context-map.md`](./context-map.md) | Context-location map: document section → start line → approximate size, for on-demand reading (generated by `tools/gen_context_map.py`) | Accepted | No (navigation) |
| [`c-coding-style.md`](./c-coding-style.md) | C coding style, naming, memory and function-design conventions | Accepted | **Yes (code style)** |
| [`reference/nasm-bugs.md`](reference/nasm-bugs.md) | Bug ledger for NASM and other external tools (append-only, BUG-NNN numbering; ADR-0203, ADR-0302) | Accepted | **Yes (external-tool bugs)** |
| [`design-execution-engine.md`](./design-execution-engine.md) | Offline execution-engine design: 16/32/64 register model, 64 KiB flat memory, integer whitelist, flag semantics, single-step and `R`/`T`/`G` command contract, DB012/DB013 semantics (ADR-0112 authorization, TC-159/160 implementation); §8.1 adds `E`/`P`/`F` and unified `D` data source (ADR-0113 / TC-161); §8.2 adds `C` conditional breakpoints and `M` write-only watchpoints (ADR-0114 / TC-162) | Draft | No (Draft is not binding) |
| [`design-pass-architecture.md`](./design-pass-architecture.md) | Pass-count design rationale: why two passes plus monotonic branch relaxation suffice versus NASM's multi-pass-to-convergence model; NASM multi-pass evidence, single relaxation dimension, the eliminated "EA size changed" dimension (ADR-0163), deferred layout-dependent introspection (ADR-0250), and the convergence guard | Draft | No (Draft is not binding) |

### 1.3 Decisions

| Path | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`adr/README.md`](./adr/README.md) | ADR rules, state machine and full index | Accepted | No (index) |
| [`adr/0000-template.md`](./adr/0000-template.md) | ADR template | Proposed | No |
| From `adr/0001` | All decision records; per-document title, status and supersession in the index | Accepted / Superseded | **Yes (decision rationale)** |

> ADRs are not copied one by one into this table: when adding an ADR, only update [`adr/README.md`](adr/README.md); this table stays one row. [`reference/tatum-dbg.md`](reference/tatum-dbg.md) is a tool manual, see §1.7. Tool paths in historical ADRs and the chronicle are the paths at decision/recording time; the old→new mapping after tool-directory migration is in [`tools/README.md`](../tools/README.md).

### 1.4 Plans and process

| Path | Content | Status | Single source of truth |
| --- | --- | --- | --- |
| [`plan/roadmap.md`](./plan/roadmap.md) | Phases, task groups, scope boundaries, execution order, acceptance criteria, future outlook | Accepted | **Yes (plan)** |
| [`plan/p28-os-kernel-toolchain.md`](./plan/p28-os-kernel-toolchain.md) | Phase P28 detailed development plan for OS kernel & Ring-3 Shell toolchain enablement (M1–M5, AI handoff ready) | Accepted | **Yes (plan)** |
| [`plan/p29-os-kernel-shell-support.md`](./plan/p29-os-kernel-shell-support.md) | Phase P29 tatum-side support & coordination plan for the joint OS kernel & Ring-3 Shell delivery (M1–M3: reconciliation & receipts, downstream regression guard, gap intake, AI handoff ready) | Accepted | **Yes (plan)** |
| [`plan/p30-toolchain-maturity-plan.md`](./plan/p30-toolchain-maturity-plan.md) | Phase P30 toolchain maturity & NASM/MASM gap-closure plan (Phase 1 hygiene/CI, Phase 2 native `tatum` language, Phase 3 `tatum-link`/debug/tools, Phase 4 L3 decisions, AI handoff ready) | Draft | No (draft plan) |
| [`plan/feature-brainstorm-differentiators.md`](./plan/feature-brainstorm-differentiators.md) | Exploratory brainstorm of differentiating toolchain features (symbol server `tatum-sym`, ISA `explain`/`audit`/`lint`, `#abi` guard, `translate`/`fmt`, `repl`/`patch`/`map`, `lsp`) | Draft | No (discussion memo) |
| [`plan/architecture-remediation-plan.md`](./plan/architecture-remediation-plan.md) | Architecture review results (F-01–F-11: duplicated interpreters, dependency inversions, duplicated format knowledge, oversized functions, documentation drift) and the seven-batch remediation plan with its task-card mapping | Accepted | No (plan of record stays in [`roadmap.md`](./plan/roadmap.md)) |
| [`plan/risks.md`](./plan/risks.md) | Risk register (RISK-01–09), mitigations, review rules | Accepted | **Yes (risks)** |
| [`process/ai-workflow.md`](./process/ai-workflow.md) | Task lifecycle, context-loading matrix, task cards and handoff linkage | Accepted | **Yes (process)** |
| [`process/dev-test-playbook.md`](./process/dev-test-playbook.md) | End-to-end operational guide for design, review, TDD, tiered testing (`--fast`/`-R`/`--docs-only`), and closeout | Accepted | No (playbook; rules stay in `process/*` and `AGENTS.md`) |
| [`process/environment-reproducibility.md`](./process/environment-reproducibility.md) | Cross-machine environment isolation (`tools/env_config.py`), `.tatum.local.example.json`, and `tools/doctor.py` baseline | Accepted | No (guide; rules stay in `operations.md`) |
| [`process/task-card.md`](./process/task-card.md) | Task-card template and authorization-boundary rules | Accepted | No (template) |
| [`process/definition-of-ready.md`](./process/definition-of-ready.md) | Six readiness conditions before work starts and "false-ready" patterns | Accepted | **Yes (readiness criteria)** |
| [`process/definition-of-done.md`](./process/definition-of-done.md) | Three-tier (task/batch/phase) completion checklists and six false-completion patterns | Accepted | **Yes (completion criteria)** |
| [`process/tdd-policy.md`](./process/tdd-policy.md) | Red-phase patterns, applicability and exemptions, gate self-check requirements | Accepted | **Yes (test-first)** |
| [`process/document-versioning.md`](./process/document-versioning.md) | Document-version semantics, bump rules, commit lock | Accepted | **Yes (version rules)** |
| [`process/notification-protocol.md`](./process/notification-protocol.md) | Three notification tiers, question/report formats, silence intervals | Accepted | **Yes (interaction protocol)** |
| [`process/session-handoff.md`](./process/session-handoff.md) | Session-handoff protocol, opening flow, retention policy | Accepted | **Yes (handoff)** |
| [`process/change-control.md`](./process/change-control.md) | Change tiering L0–L3, ADR triggers, sync order | Accepted | **Yes (tiering)** |
| [`process/branching-strategy.md`](./process/branching-strategy.md) | Branch model, commit granularity, push authorization, rollback | Accepted | **Yes (branching)** |

### 1.5 Evidence and forensics

The input evidence for decisions is centralized here; the four carrier types share one rule set: **all `source_of_truth: false`**, conclusions frozen after publication (except errata), landing through new ADR/TCs, numbers are one-off measurements not mixed with the regression numbers in [`development-status.md`](./development-status.md). Temporary analysis drafts either graduate to `comparison/` or are deleted once conclusions form ([`comparison/README.md`](./comparison/README.md) §2).

| Path | Type | Content | Authority | Re-run entry |
| --- | --- | --- | --- | --- |
| [`reference/sources.md`](./reference/sources.md) | Source registry | External-source registry (SDM, NASM, iced-x86, MASM, AMD APM…), key conclusion excerpts, rejection records | No (index) | — |
| [`comparison/README.md`](./comparison/README.md) | Index | Comparison-report archive index: conclusions, publication time, invalidation conditions, landing places and probe locations | No (index) | — |
| `comparison/*.md` | Report | All external comparisons, gap analyses, architecture analyses, encoding-compatibility notes and corpus-acceptance reports; per-doc titles in the index | No (report) | matching scripts in `tools/probes/` |
| `tools/probes/` | Forensic scripts | Re-runnable scripts behind published conclusions (incl. `audit_insn_coverage.py`, `insn_census.py`); not regression gates | No (forensics) | [`tools/probes/README.md`](../tools/probes/README.md) |
| `tools/e2e/` | Manual differential / gate entry | Real NASM corpus end-to-end; `nasm_syntax_corpus.py` invoked by CTest `nasm_corpus_syntax`, `corpus_diff.py` run manually | No (report support) | [`tools/e2e/README.md`](../tools/e2e/README.md) |
| `tools/bios-port/` | Manual verification | IBM 5150 BIOS port verification and difference attribution | No (report support) | scripts in the directory |

**Three-way distinction**: routine regression gates are in `tests/compare_nasm/` (CTest); manual differential of real corpora is in `tools/e2e/` (where `nasm_syntax_corpus.py` is also registered as a CTest); one-off forensics is in `tools/probes/`. Reports always go to `comparison/` with `source_of_truth: false`; real corpus inputs are in `tests/corpus/`.

### 1.6 Tests and quality gates

The single source of truth for test strategy is [`testing.md`](./testing.md); this section only registers entries and how to run them, not the strategy text.

| Path | Type | Entry / check | CTest | Note |
| --- | --- | --- | --- | --- |
| [`tests/AGENTS.md`](../tests/AGENTS.md) | Spec | — | — | Test-code writing conventions |
| `tests/CMakeLists.txt` | Registration | `ctest` | Yes | Top-level test registration; with `TATUM_FUZZ=ON` only `fuzz_short` is registered |
| `tests/unit/` | Unit tests | `ctest -R test_` | Yes | C unit tests and `nasm_macros` ported cases |
| `tests/golden/` | Golden | `ctest -R golden` | Yes | Expected outputs and the `run_case` runner |
| `tests/compare_nasm/` | Differential gate | `ctest -R nasm_diff`, `iced_check` | Yes | NASM/iced-x86 case-by-case differential; SKIP 77 when tools missing |
| `tests/lexer_diff/` | Lexer differential | `ctest -R lexer_dfa_diff` | Yes | C implementation vs JS DFA interpreter witness-by-witness |
| `tests/fuzz/` | fuzz | `ctest -R fuzz_short`, `fuzz_smoke` | Yes | Short-run gate; long runs and corpus growth manual |
| `tests/ubsan/` | sanitizer | manual | No | UBSan probes and reports |
| `tests/manual/` | Manual checks | manual | No | ELF64 cross-platform checks |
| `tests/corpus/` | Test data | — | No | libjpeg-turbo SIMD input corpus (read-only) |
| `tests/report/` | Report template | `test-report` target | No | Templates checked in; generated `index.html` and `cases/` not checked in |
| `tests/test-cases.cmake` | Case registry | hand-maintained | Yes | Manual case registration, coverage checked by `test_docs_sync` |
| `tools/check_docs.py`, `tests/check_insn_tables.py`, `check_lexer_dfa.py`, `check_doc_cpu_names.py` | Gate scripts | `ctest -R check_docs`, `insn_tables_gen`, `lexer_dfa_gen`, `doc_cpu_names` | Yes | Doc framework, instruction tables, DFA and CPU-name consistency |
| `tools/doc_version.py` | Gate script | `--check` / `--bump <file>` | No | Doc-version commit lock; invoked by pre-commit |
| `tools/gen_test_docs.py` | Generator | `--check` | Yes | Generates [`test-cases.md`](test-cases.md); checked by `test_docs_sync` |
| `tests/gen_diag_codes.py` | Generator | `--check` | Yes | Generates [`diagnostics.md`](diagnostics.md); checked by `diag_codes_check` |
| `tests/gen_test_report.py` | Report tool | `cmake --build ... --target test-report` | No | Runs CTest and generates an HTML report |
| `tests/unit_tests.py`, `unit_tests_dbg.py`, `unit_tests_disasm.py` | Black-box tests | `ctest -R unit_python`, `unit_dbg`, `unit_disasm` | Yes | Assertion-style tests of the CLI, `tatum-dbg` and disassembler exits |
| [`test-cases.md`](./test-cases.md) | Generated | `gen_test_docs.py --check` | Yes | Case index; must not be hand-edited |
| [`diagnostics.md`](./diagnostics.md) | Generated | `gen_diag_codes.py --check` | Yes | Diagnostic-code table; must not be hand-edited |

### 1.7 Generators, data sources and dev tools

| Path | Type | Entry / input→output | Check / note |
| --- | --- | --- | --- |
| `tools/*.dat` | Data sources | `insns.dat`, `cpus.dat`, `regs.dat`, `xref_access.dat` | Read by generators; checked by `check_insn_tables` |
| `tools/lexer-dfa.json` | Data source | Lexer DFA definition | Read by `gen_lexer_dfa.py` |
| `tools/gen_insn_tables.py` | Generator | `insns.dat` → `src/lang_insn_tables.h` | `tests/check_insn_tables.py` |
| `tools/gen_cpu_tables.py` | Generator | `cpus.dat` → `src/lang_cpu_tables.h` | `tests/check_insn_tables.py` |
| `tools/gen_lexer_dfa.py` | Generator | `lexer-dfa.json` → `docs/web/js/lexer-dfa.js`, `tests/lexer_diff/corpus.json`, `docs/img/lexer-dfa.svg`, [`syntax-v0.1.md`](syntax-v0.1.md) §2.5 | `tests/check_lexer_dfa.py` |
| `tools/gen_nasm_unimplemented.py` | Generator | NASM `x86/insns.dat` + `insns.dat` → `tools/nasm_unimplemented.dat`, `src/lang_asm_reserved.h` | `--check` self-test + CTest `nasm_unimplemented_gen` (SKIP 77 without NASM source); not repeated in §1.6, this is the sole entry |
| `tools/nasm_unimplemented.dat` | Data source (generated) | Mnemonics NASM knows but tatum's tables lack, one per line | Generated by `gen_nasm_unimplemented.py`, must not be hand-edited |
| `src/lang_asm_reserved.h` | Generated | C name array of the reserved table (sorted, case-insensitive binary search) | `gen_nasm_unimplemented.py --check`; must not be hand-edited |
| `tools/gen_nasm_use_pkgs.py` | Generator | NASM `macros/*.mac` → `src/nasm_use_pkgs.h` | Compare after regeneration; no dedicated `--check` yet |
| `tools/gen_vscode_grammar.py` | Generator | `insns.dat` + `nasm_unimplemented.dat` → `editors/vscode/syntaxes/tatum.tmLanguage.json` | `--check` self-test; generated artifact must not be hand-edited |
| `editors/vscode/syntaxes/tatum.tmLanguage.json` | Generated | TextMate grammar for `.ttm` syntax highlighting | Generated by `gen_vscode_grammar.py`; must not be hand-edited |
| `tools/build.py` | Build | Unified cross-platform build entry | manual |
| `tools/docs/check_doc_links.py` | Doc tool | Checks relative and site links | manual |
| `tools/docs/render_web_diagrams.py` | Doc tool | Renders inline diagrams | manual |
| `tools/diag/list_extensions.py` | Inspection | Lists instruction extensions | manual |
| `tools/diag/` | Diagnostics | Development-time diagnostic scripts | manual |
| `tools/bench/` | Benchmarks | Assembly, disassembly, memory and preprocessing benchmarks | manual, not in CTest |
| `tools/um/` | Manual validation | User-manual example checks | manual |
| [`reference/tatum-dbg.md`](./reference/tatum-dbg.md) | Tool manual | `tatum-dbg` startup options, command table, echo and rollback, dumps, exit codes, known limits (decisions in ADR-0052) | Draft |
| [`reference/tatum-nm.md`](./reference/tatum-nm.md) | Tool manual | `tatum-nm` options, type-letter mapping, output format, sorting, examples, exit codes, known limits (decisions in ADR-0262) | Draft |
| [`reference/tatum-objdump.md`](./reference/tatum-objdump.md) | Tool manual | `tatum-objdump` options, supported formats, output layout, disassembly parity, exit codes and `OD` diagnostics (decisions in ADR-0314) | Accepted |
| [`reference/tatum-objcopy.md`](./reference/tatum-objcopy.md) | Tool manual | `tatum-objcopy` options, supported formats, fidelity contract, symbol/address/PE header edits, exit codes and `OC` diagnostics (decisions in ADR-0314) | Accepted |
| [`reference/tatum-link.md`](./reference/tatum-link.md) | Tool manual | `tatum-link` options, input→output matrix, library resolution, examples, exit codes, known limits (design in `design-linker.md`) | Draft |
| [`reference/tatum-ar.md`](./reference/tatum-ar.md) | Tool manual | `tatum-ar` subcommands `r`/`q`/`s`/`d`/`t`/`x`, archive layout, examples, exit codes, known limits (decisions in ADR-0226/0227/0254) | Draft |
| [`reference/toolchain-capabilities.md`](./reference/toolchain-capabilities.md) | Capability overview | Toolchain capability-retention status: historical arc, per-path detail, closed paths and the default chain (supplement to the per-tool manuals) | Accepted |

> Forensic tools `tools/probes/`, `tools/e2e/`, `tools/bios-port/` are grouped in §1.5, not repeated here.

### 1.8 Collaboration runtime

| Path | Purpose | Lifetime / authority |
| --- | --- | --- |
| [`.ai/README.md`](../.ai/README.md) | Storage rules for task cards, handoff records and the bug ledger | long-term; rule |
| `tracking/task-cards/` | Each task card (authorization before implementation, archived when done) | per task; **Yes (authorization scope)** |
| `.ai/sessions/` | Session handoff records (written at the end of each round) | per round; **Yes (per-round facts)** |
| [`tracking/bug-log.md`](../tracking/bug-log.md) | Bug ledger: symptom / root cause / fix / verification / lesson (this repo's code) | append-only; **Yes (defect records)** |
| [`.ai/handoff-practices.md`](../.ai/handoff-practices.md) | Cross-AI handoff points: a "symptom → criterion → authoritative source" index of practical pitfalls, synced each handoff | long-term; **No (derived index, authority in each source)** |
| `.github/ISSUE_TEMPLATE/` | Issue Forms: bug and doc issue templates; `config.yml` closes blank issues and routes to Discussions/security | long-term; consistent with [`community.md`](community.md) |
| `.githooks/pre-commit` | Runs `check_docs`, `gen_test_docs --check`, `doc_version --check` before commit | local hook; enable with `git config core.hooksPath .githooks` |

### 1.9 File placement quick reference

| What you want to add | Where |
| --- | --- |
| Contracts, specs, designs | `docs/` §1.1 (baseline) or §1.2 |
| Decision rationale | `docs/adr/`, and update [`adr/README.md`](adr/README.md) |
| Plans, processes | `docs/plan/`, `docs/process/` |
| Comparison reports with external implementations | `docs/comparison/`; forensic scripts in `tools/probes/` |
| Defects of external tools themselves | `docs/reference/<tool>-bugs.md` (ADR-0302 supersedes ADR-0203 path) |
| Repeatable regression cases | `tests/`, register CTest and update `test-cases.cmake` |
| Generators, data sources, manual tools | `tools/` |
| Per-round collaboration facts | `.ai/` |

## 2. Reading order

| You are | Read in this order |
| --- | --- |
| **AI new session (any task)** | [`AGENTS.md`](../AGENTS.md) → [`.ai/STATUS.md`](../.ai/STATUS.md) (auto board) → `.ai/sessions/INDEX.md` and the latest one → [`context-map.md`](./context-map.md) to locate → task-relevant sections ([`process/ai-workflow.md`](process/ai-workflow.md) §3); [`development-status.md`](./development-status.md) on demand (milestone snapshot) |
| New contributor (first time) | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → this file → [`development-status.md`](./development-status.md) → the first task card |
| New developer | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → this file → [`charter.md`](./charter.md) → [`glossary.md`](./glossary.md) → [`requirements.md`](./requirements.md) → [`high-level-design.md`](./high-level-design.md) → [`process/ai-workflow.md`](process/ai-workflow.md) |
| Tester | [`roles.md`](./roles.md) → [`testing.md`](./testing.md) → [`test-cases.md`](./test-cases.md) → [`requirements.md`](./requirements.md) → [`traceability.md`](./traceability.md) → [`guide-add-instruction.md`](./guide-add-instruction.md) when instructions are involved |
| Architect | [`roles.md`](./roles.md) → [`charter.md`](./charter.md) → [`high-level-design.md`](./high-level-design.md) → the 06-group design docs → [`adr/README.md`](./adr/README.md) → [`traceability.md`](./traceability.md) |
| Reviewer / auditor | [`AGENTS.md`](../AGENTS.md) §8 (red lines) → this file §1 → [`roles.md`](./roles.md) → [`traceability.md`](./traceability.md) → the relevant batch in [`../tracking/development-log.md`](../tracking/development-log.md) → [`adr/README.md`](./adr/README.md) |
| Security reviewer | [`roles.md`](./roles.md) → [`security-privacy.md`](./security-privacy.md) §2 → §8 → [`operations.md`](./operations.md) → [`testing.md`](./testing.md) |
| Doc maintainer | [`roles.md`](./roles.md) → this file → [`glossary.md`](./glossary.md) → [`process/document-versioning.md`](process/document-versioning.md) → `tools/check_docs.py` |
| Release / maintenance | [`roles.md`](./roles.md) → [`process/branching-strategy.md`](process/branching-strategy.md) → [`process/document-versioning.md`](process/document-versioning.md) → [`operations.md`](./operations.md) |
| New instruction / encoding batch | [`AGENTS.md`](../AGENTS.md) §2–§3 → [`design-insn-tables.md`](./design-insn-tables.md) §2 → [`guide-add-instruction.md`](./guide-add-instruction.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) §9 |
| Language and macro behavior | [`language-specification.md`](./language-specification.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) → [`macro-system.md`](./macro-system.md) → [`keywords.md`](./keywords.md) |

## 3. Document status

| Status | Meaning |
| --- | --- |
| `Draft` | Content formed, awaiting confirmation; not finally binding, **must not** be marked `source_of_truth: true` |
| `Accepted` | Currently valid and binding; substantive changes must follow [`process/change-control.md`](process/change-control.md) |
| `Archived` | A frozen forensic snapshot (e.g. a `comparison/` report); kept for history, not rewritten with implementation, not currently binding; conclusions land through new ADR/TCs |
| `Deprecated` | No longer applicable, kept for history, must point to its replacement at the top of the body |

ADRs additionally have `Proposed` / `Superseded` / `Rejected`, see [`adr/README.md`](adr/README.md) §2; ADRs do not use `Archived` (they have `Superseded`/`Deprecated`).

**Retroactive note**: this file and the documents marked `Accepted` in `process/` and `adr/` were compiled retroactively on 2026-11-15 from existing implementation and existing specs; they are not new decisions, and their content can be traced in [`AGENTS.md`](../AGENTS.md), [`../tracking/development-log.md`](../tracking/development-log.md) or design documents.

## 4. Frontmatter conventions

[`AGENTS.md`](../AGENTS.md) and `docs/**/*.md` (except `plan/archive/`) must carry:

```yaml
---
title: ...
doc_id: ...        # globally unique; ADRs use adr_id
version: 0.1       # minor +0.1
status: Draft | Accepted | Archived | Deprecated
owner: funnyddq
last_reviewed: YYYY-MM-DD
source_of_truth: true | false
---
```

Rules:

1. `doc_id` is globally unique; ADRs use `adr_id: ADR-0001` consistent with the filename.
2. When substantive content of an `Accepted` document changes, **simultaneously** update `version` (+0.1) and `last_reviewed`.
3. Generated artifacts ([`test-cases.md`](test-cases.md)) have frontmatter emitted by the generator and **must not be hand-edited**; changing the header format requires editing `tools/gen_test_docs.py`.
4. Template files ([`adr/0000-template.md`](adr/0000-template.md)) have placeholder `doc_id` skipped from uniqueness checks.
5. New supplemental documents are registered directly in §1.2.
6. Criterion for `source_of_truth: true`: the issue has **one decisive source in the whole repo**, and the status is `Accepted` or `Deprecated`. `Draft` / `Archived` are always `false`, raised to `true` on promotion to `Accepted`. `tools/check_docs.py` enforces this constraint.

## 5. Maintenance rules

1. New document: register a row in §1 of this file and complete the frontmatter.
2. New ADR: update the [`adr/README.md`](adr/README.md) index, number incremented in four digits, never reused.
3. Deprecated document: mark `Deprecated` and point to its replacement, **do not delete**.
4. Runtime numbers (case counts, form counts, check-item counts) are maintained only in [`development-status.md`](development-status.md) and must be measured by commands ([`AGENTS.md`](../AGENTS.md) §6).
5. The document map is maintained only in this file; other documents do not duplicate lists, they link to this file.
6. After every change, follow the verification matrix in [`testing.md`](testing.md) §1.1: for a pure doc change run `python tools/check_docs.py` and the relevant doc checks, do not rerun the build.
7. Before commit, `.githooks/pre-commit` automatically runs the doc gates; the hook is local config, run `git config core.hooksPath .githooks` once after cloning to enable it. Rule details are in [`process/document-versioning.md`](process/document-versioning.md).
8. Prose is not wrapped to column width: newly written or rewritten paragraphs stay one physical line each; when a line break is unavoidable, break only after punctuation, never in mid-sentence (Markdown renders a single newline as a space).
