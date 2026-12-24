---
title: Architecture Review and Remediation Plan
doc_id: PLAN-ARCH-REMEDIATION
version: 0.6
status: Draft
owner: funnyddq
last_reviewed: 2026-12-24
category: plan
source_of_truth: false
---

# Architecture Review and Remediation Plan

> **Status: Draft, in progress.** Batches A (`TC-417`), B (`TC-418`), C (`TC-419`), D (`TC-420`) and E (`TC-421`) are complete (`status: Done`); Batches F–G (`TC-422`–`TC-423`) remain `status: Draft` and await owner confirmation.
> No implementation code may be written until the owner confirms a card (`status: Confirmed`), per
> [`AGENTS.md`](../../AGENTS.md) §2.1 (design proposal before coding) and §4 (permission tiers).
> This batch changes no behaviour, adds no code, and touches no generated artifact.
>
> **Measurement snapshot**: working tree at commit `fa89e23` (2026-12-24). Where this document
> disagrees with a controlled document, the controlled document wins (AGENTS.md §1) — §9 lists the
> two places where this review found them already disagreeing with the code.

## 1. Scope and method

Scope: the five deliverables of this repository (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`,
`tatum-nm`), the shared `tatum_core` library, the build wiring, and the documentation framework.

Method — every number in this document is produced by the scripts in §9, none is estimated:

1. **Include-graph extraction** — each `#include "..."` in `src/` was parsed, grouped into module
   clusters, and compared against the dependency direction declared in
   [`high-level-design.md`](../high-level-design.md) §1.
2. **Function-shape metrics** — brace-matched function extents with line counts and `if`-branch
   counts. Branch count is a complexity proxy, not strict cyclomatic complexity.
3. **Cross-file duplication** — files were comment- and string-stripped, normalised to
   whitespace-collapsed lines, and 8-line shingles were compared across files; a shingle occurring
   in more than one file counts as one duplicated block.
4. **Ownership tracing** — for the register/mnemonic vocabulary, the object-format codecs and the
   interpreter, the definition site of every public symbol was located and its dependents listed.

## 2. Measured baseline

| Item | Measured value |
| --- | --- |
| C sources | 149 files, 85,987 lines, 5.5 MB (`src/`) |
| Largest translation unit | `src/lang_insn_tables.c` — 2,743 KB (generated; 4,243 forms / 1,873 mnemonics) |
| Shared library | `tatum_core` — 67 translation units, linked by all five executables |
| Diagnostic codes | 606 entries in the generated `src/diag_codes_table.h` |
| Test surface | 38 C unit programs, 312 Golden files, 325 CTest cases |
| Documentation | 706 Markdown files / 12.9 MB, of which `docs/zh-Hans/` is 351 files / 6.1 MB |
| Build / test state | `python tools/build.py -c release` exit 0; `ctest` 325/325 passed, 2 expected Windows skips |

## 3. Findings

### F-01 — Two interpreters are maintained side by side in `src/exec.c` (TC-418)

**Evidence.** The 16-bit path (`exec_step16`, lines 309–693) and the 64-bit path
(`exec_step_wide`, lines 897–1268) each carry their own helper layer: `add_flags/sub_flags`
(96–121) against `wadd_flags/wsub_flags` (777–803), `decode_modrm` (208) against `wmodrm` (804),
`mem8/mem16` (61–76) against `wmem_get/wmem_put` (763–775), `rm_read/rm_write` (284–307)
against `wrm_get/wrm_put` (867–895).

**Risk.** Flag semantics (CF/PF/AF/ZF/SF/OF) and ModRM decoding are implemented twice. A defect in
one path is invisible to the other path's tests. This is the most direct threat to INV-01
(specification, implementation and tests describing the same behaviour).

**Recommendation.** One width-parameterised execution core (`width ∈ {16, 32, 64}`) with two thin
entry shims; one flag helper and one ModRM decoder.

### F-02 — Three dependencies contradict the declared layering (TC-419)

**Evidence.** `src/theme.c:13` includes `lang_asm.h` only to classify identifiers for syntax
highlighting (`theme.c:747–753`). `src/lang_exec_expr.c:3` and `src/lang_exec_macro.c:3` include
`lang_asm.h` for `lang_is_register`, `lang_is_segment_register`, `lang_reg_width`,
`lang_reg_class`, `lang_reg_id` and `lang_is_mnemonic`, all defined in
`src/lang_asm_names.c:376–440`. The declared dependency set in `high-level-design.md` §1 lists
neither `theme → lang_asm` nor `lang_exec → lang_asm`.

**Risk.** A presentation module and the compile-time executor both depend on the assembler, so the
assembler's public header has become a de-facto shared vocabulary registry and assembler refactors
ripple into unrelated modules.

**Recommendation.** Extract the register / segment-register / mnemonic vocabulary into a leaf module
(`src/lang_vocab.{h,c}`) that `lang_asm`, `lang_exec` and `theme` all depend on downwards. The
same pass fixes an ownership mismatch: `REGS[]` is generated into `lang_cpu_tables.c:224`
(ADR-0029) while `reg_lookup` sits in `lang_asm_parse.c:352`.

### F-03 — Object-format knowledge is implemented several times over (TC-421)

**Evidence.** 238 duplicated 8-line blocks across 39 files. The same encoding rule appears in two
independent implementations: the OMF variable-length index in `src/ar/ar_omf.c:60–88` and
`src/link/link_omf.c:95–105`; COMDEF communal-length decoding in `ar_omf.c:90–117` and
`link_omf.c:165–180`. ELF section and symbol-table layout exists in both the object writer
(`lang_obj_elf.c:175–296`) and the executable writer (`link_elf_out.c:588–851`). Largest
duplication clusters: `link_elf_dyn ↔ link_macho_dyn` 49 blocks, `codeview ↔ dwarf` 24,
`ar_main ↔ link_main` 20, `lang_run ↔ preproc_dep` 16, `link_bin ↔ link_elf_out / link_pe` 24,
`link_coff ↔ link_omf` 12.

**Risk.** A format fix applied in one place silently misses the other. The NASM / iced-x86
differential harness ([`testing.md`](../testing.md) §1.1) gates the assembler, not the linker and
archiver read/write pairs, so drift there is not caught by the existing gates.

**Recommendation.** Two shared layers: a format **read** layer (record, variable-length index and
relocation decoding) consumed by `link`, `ar` and `nm`; and a format **write** layer that extends
the primitives already centralised in `src/lang_obj_internal.h` to the `link` side.

### F-04 — `tatum-nm` links the PE writer and the merge engine (TC-420)

**Evidence.** `src/CMakeLists.txt:194–205` compiles `link/link_elf.c`, `link/link_merge.c` and
`link/link_pe.c` into `tatum-nm`. ADR-0262 §D1 specifies a read-only symbol inspector; the
implementation drags in unrelated linker machinery.

**Risk.** A read-only listing tool inherits the linker's write and merge dependencies, so linker
changes break `tatum-nm` and the ADR's "thin layer" intent is diluted.

**Recommendation.** Split `link_elf.c` into "parse ET_REL into an object model" and "link / merge
policy"; `tatum-nm` links only the parse half.

### F-05 — Six functions have become review bottlenecks (TC-422)

**Evidence.** `link_main_run` (`link/link_main.c:432`) 658 lines / 126 branches; `cli_parse_args`
(`src/cli_args.c`) 510 / 94; `asm86_stmt` (`lang_asm_directive.c:2246`) 495 / 104;
`emit_gpr_form` (`lang_asm_encode.c`) 490 / 92; `parse_operand` (`lang_asm_parse.c`) 480 / 80;
`parse_mem_flat` (`lang_asm_mem.c`) 477 / 74. `asm86_stmt` additionally multiplexes four dialects
through a linear chain of dialect tests.

**Risk.** Each of these must be read whole to be reviewed; the dialect chain in `asm86_stmt`
makes the smallest dialect change touch the largest function.

**Recommendation.** Split each along an existing seam; for `asm86_stmt`, dispatch per dialect
(`tatum` / `asm86` / `masm`) over a shared prelude.

### F-06 — Two controlled-document statements no longer match the code (TC-417)

**Evidence.** `high-level-design.md` §1 (lang_disasm entry) states that `INSN_FORMS` "has a
`static` copy in each compilation unit and cross-unit pointer subtraction would mismatch", and
keeps the `{evex}` decision in `lang_disasm.c` for that reason. But `src/lang_insn_tables.h:261–263`
declares `extern const InsnForm INSN_FORMS[INSN_FORMS_COUNT]`, defined once in
`src/lang_insn_tables.c`; the pointer subtraction at `lang_disasm.c:79` is therefore safe. The same
section's `lang_exec` dependency set omits `lang_asm` (see F-02).

**Risk.** INV-01 — a reader following the design document concludes a constraint that no longer
exists, and a reader of the code finds the document wrong.

**Recommendation.** Correct both statements in `high-level-design.md` (one +0.1 round) and record
the correction in the development log.

### F-07 — One static library links the whole toolchain together (TC-423)

**Evidence.** `src/CMakeLists.txt:1–69` builds `tatum_core` from 67 translation units; all five
executables link it (`:96`, `:118`, `:152`, `:176`, `:201`).

**Risk.** Every assembler change recompiles and relinks the linker, the archiver and `tatum-nm`.
Static linking pulls only referenced objects, so binary size is not the issue — the compile graph is.

**Recommendation.** Split into `tatum_util` → `tatum_preproc` → `tatum_asm` → per-tool libraries,
so the one-way dependency direction documented in `high-level-design.md` §1 becomes physically
enforced by the build instead of by convention.

### F-08 — Two monolithic test files (TC-423)

**Evidence.** `tests/unit/test_lang_asm.c` is 24,593 lines / 1.1 MB in a single translation unit;
`tests/unit_tests.py` is 6,766 lines mixing unittest classes, bare `cases = [...]` lists, the
Golden runner, the report generator and the stale-temp sweeper.

**Risk.** Review and bisect cost grows linearly; the assembler test file cannot be compiled in
isolation or navigated by topic.

**Recommendation.** Split `test_lang_asm.c` by assembler concern and `unit_tests.py` into a
`tests/unit_tests/` package behind the same `unit_python` CTest name, so the test registry does
not change.

### F-09 — The Chinese mirror has no version-alignment gate (TC-417)

**Evidence.** `docs/zh-Hans/` holds 351 files / 6.1 MB — nearly half the documentation volume.
`tests/check_docs.py:82–85` exempts `zh-Hans` from source-of-truth validation and defers its
integrity to `prepare-docs` plus `check_doc_links`; no check compares a mirrored file's
`version:` / `last_reviewed:` against its English source, although
[`document-versioning.md`](../process/document-versioning.md) §4 requires the mirror to copy them
verbatim.

Measured on 2026-12-24: of **349** mirrored pairs, **132 are aligned, 217 are misaligned**, and 5
English documents have no mirror at all. The drift is systematic rather than incidental — most
mismatched pairs carry the same mirror date (2026-12-01) against newer English sources, which is
what "the mirror is translated batch by batch" looks like when nothing tracks it.

**Risk.** The mirror drifts silently: a translated file can carry a stale version while the English
source has moved on, and no gate reports it. The drift is already 217 pairs wide, so the gate must
be introduced in report mode first — a hard gate would fail the whole tree on day one.

**Recommendation.** Add a mirror version-alignment check to the `check_docs.py` family, register it
as a CTest case, and introduce it in two steps: **report mode** first (print the misaligned pairs
and the count), then a baseline file listing the known-mismatched pairs, so the gate fails only on
pairs outside the baseline. A mirror whose version is *ahead* of its English source is always an
error, because that direction cannot be explained by translation lag.

### F-10 — The derived cross-AI index still describes the pre-TC-415 build layout (TC-417)

**Evidence.** [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) §1 still gives
`tools/build.sh -c debug|release|both --test`, the artifact path `build/bin/<Config>/` and the
requirement that `ctest` be given `-C <Config>`. TC-415 replaced that entry point with
`python tools/build.py` and moved to Ninja single-config trees `build/debug/` and
`build/release/` with flat `bin/` output; `docs/operations.md` §1.6 states that `-C <Config>`
"has no effect under Ninja". A second stale bullet ("`build/bin/tatum.exe` may be an old
Release") points at the same removed layout.

**Risk.** `handoff-practices.md` is the cross-AI "symptom → criterion → source" index. A stale
entry there sends the next agent to a binary path that no longer exists and to a `ctest` flag that
does nothing under Ninja — a wrong-diagnosis trap in the one file whose purpose is to prevent exactly
that.

**Recommendation.** Rewrite both bullets against `docs/operations.md` §1.6 (single source of truth)
in the same batch as F-06 and F-09.

### F-11 — The public options struct is a flat 40-field contract (no card — deferred)

**Evidence.** `include/tatum/tatum.h` defines `TatumOptions` with about 40 flat fields mixing
preprocessor limits, output format, diagnostics policy and debug switches.

**Risk.** Every new option touches the public header; there is no grouping and no ABI marker.

**Recommendation.** Group into sub-structs with an ABI version marker — but this changes the public
API, which is **L2 and requires an ADR plus owner approval**. The header is still "reserved for
library use" and no external consumer links it, so the cost of doing it now exceeds the benefit.
Deferred explicitly; see §7.

## 4. Remediation batches

| Batch | Card | Findings | Level | Scope |
| --- | --- | --- | --- | --- |
| A | [TC-417](../../.ai/task-cards/TC-417-align-docs-and-gates.md) | F-06, F-09, F-10 | L1 | Documentation wording, one new check script, derived-index repair — **Done** |
| B | [TC-418](../../.ai/task-cards/TC-418-unify-exec-interpreter.md) | F-01 | L1 | `src/exec.c` interpreter unification — **Done** |
| C | [TC-419](../../.ai/task-cards/TC-419-extract-lang-vocab-module.md) | F-02 | L1 | New `src/lang_vocab` leaf module — **Done** |
| D | [TC-420](../../.ai/task-cards/TC-420-decouple-tatum-nm-from-link.md) | F-04 | L1 | `link_elf.c` split; `tatum-nm` link set — **Done** |
| E | [TC-421](../../.ai/task-cards/TC-421-share-object-format-codec.md) | F-03 | L1 | Shared format read/write layers — **Done** |
| F | [TC-422](../../.ai/task-cards/TC-422-split-hotspot-functions.md) | F-05 | L1 | Six function splits |
| G | [TC-423](../../.ai/task-cards/TC-423-split-build-and-test-layout.md) | F-07, F-08 | L1 | Build library split, test file split |

All seven cards are internal refactors: no CLI contract, no diagnostic text, no generated artifact and
no emitted byte may change (INV-07, INV-02, INV-08).

## 5. Sequencing

1. **A first.** It is the cheapest batch, it repairs two statements that would otherwise mislead the
   engineers performing B–G, and it adds the mirror gate that protects every later documentation
   edit.
2. **B next.** It carries the highest correctness risk and has the smallest blast radius
   (one file, one behaviour, an existing unit-test program).
3. **C, then D.** C removes the dependency inversions; D depends on the same `link_elf.c` seam and
   benefits from C having fixed the vocabulary ownership first.
4. **E.** The largest batch, split internally into a read side (E1) and a write side (E2). It must
   not overlap with B–D in the same working window because all three touch `src/link/`.
5. **F** can run in parallel with E; it touches `lang_asm*` only.
6. **G last**, because it rewrites the build graph that B–F land in.

## 6. Verification matrix

Every card cites the matching row of the verification matrix in [`AGENTS.md`](../../AGENTS.md) §2.2:

| Batch | Matrix row | Additional checks |
| --- | --- | --- |
| A | "纯文档/注释（不涉生成物与测试）" for the wording fixes; "新增/修改 CTest 用例" for the new mirror gate | `python tests/check_docs.py`, `python tests/gen_test_docs.py --check`, `python tests/doc_version.py --check`, `python tools/check_context_budget.py` |
| B | "编码器/词法/解析器/执行器核心代码" | failing test first, module test, full Debug and Release ctest |
| C | "编码器/词法/解析器/执行器核心代码" | module test, full Debug and Release ctest |
| D | "编码器/词法/解析器/执行器核心代码" | `tatum-nm` Golden, `tatum-link` ctest set |
| E | "编码器/词法/解析器/执行器核心代码" | byte-for-byte comparison of every affected output format against the pre-refactor binaries |
| F | "编码器/词法/解析器/执行器核心代码" | module test, full Debug and Release ctest |
| G | "新增/修改 CTest 用例" (if CTest names change) | full Debug and Release ctest in both trees |

INV-08 (same bytes on Windows / Linux / macOS) applies to B, C, D, E, F and G: each batch must show
byte-identical output on all three platforms before it closes.

## 7. Explicitly out of scope

- **F-11** (public `TatumOptions` grouping) — L2, needs an ADR and owner approval; no consumer
  links the library today.
- **Any change to CLI options, diagnostic codes, diagnostic wording or exit codes** — that is
  language-visible behaviour and needs its own ADR (INV-07).
- **Any change to emitted bytes** — every batch is byte-preserving by construction; a batch that
  cannot preserve bytes must be re-levelled and re-approved.
- **Instruction table content** — `tools/insns.dat` and the generated `lang_insn_tables.c` are
  untouched (ADR-0003, INV-02).
- **Documentation translation** — the new documents are English source only; the Chinese mirror is
  translated in a later batch, consistent with the framework-stage policy in AGENTS.md §1.

## 8. Risks of this remediation itself

- **RISK-05 (documentation and implementation drift)** applies to every batch that edits documents:
  each edited controlled document takes exactly one +0.1 round in the same commit
  (`document-versioning.md` §5).
- **RISK-06 (scope creep)** — the batches are deliberately ordered so that the format-layer work (E)
  does not absorb unrelated changes; a batch that drifts is re-scoped rather than extended.
- **Refactor regressions** are the dominant new risk. Mitigation: every batch is byte-preserving,
  is gated by the existing 325-case ctest suite, and follows the red-phase-first policy in
  [`tdd-policy.md`](../process/tdd-policy.md) for the behaviour-bearing ones (B, C, D, E).
- **No new risk registration is required**: the risks above already exist in
  [`risks.md`](./risks.md) and are not retired by this plan.

## 9. Evidence and reproduction

| Claim | How to reproduce |
| --- | --- |
| Include graph and inversions | Parse `#include "..."` over `src/`; compare with `high-level-design.md` §1 |
| Function shape | Brace-matched extents with line and `if`-branch counts over `src/` |
| Duplication clusters | Strip comments and strings, normalise whitespace, compare 8-line shingles across files |
| Baseline numbers | `python tools/build.py -c release` then `ctest --test-dir build/release` |
| Mirror parity gap | Compare `version:` / `last_reviewed:` of `docs/x.md` and `docs/zh-Hans/x.md` over all 349 mirrored pairs — 132 aligned, 217 misaligned, 5 English files without a mirror; no script does this today |
| Stale derived index | `.ai/handoff-practices.md` §1 against `docs/operations.md` §1.6 |

Related: [`risks.md`](./risks.md) (risk register), [`roadmap.md`](./roadmap.md) (phase plan),
[`high-level-design.md`](../high-level-design.md) §1 (module layout and dependency direction),
[`testing.md`](../testing.md) §1.1 (verification matrix).
