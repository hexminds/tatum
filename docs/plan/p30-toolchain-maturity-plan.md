---
title: "Phase P30 Development Plan: Toolchain Maturity & NASM/MASM Gap Closure"
doc_id: PLAN-P30
version: 1.0
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
category: plan
source_of_truth: false
---

# Phase P30 Development Plan: Toolchain Maturity & NASM/MASM Gap Closure

> **Status: Done, with Phase 4 closed by owner decision (2027-01-02).** All Phase 1–3 batches (1A–1C, 2A–2C, 3A–3D) are delivered and carry an Outcome line. Phase 4: `D-02` landed as `ADR-0301`; `D-01` is authorised as full implementation under the L3 decision `ADR-0314` (milestones M1–M6 in [`roadmap.md` §21](../plan/roadmap.md)); `D-03` is recorded as the owner-chosen status quo (C1) — the mirror policy is unchanged and lag stays a warning-level metric.
>
> **Audience**: any human or AI contributor working on the post-P29 toolchain maturity phase. **Authoritative rules**: follow [`AGENTS.md`](../../AGENTS.md) at all times (English for all new code, comments, ADRs, task cards, handoffs, and commits; `Proposed → Accepted` ADR before L2 code; `Confirmed` task card before Yellow-zone code; TDD red-before-green; full Debug/Release `ctest` and pre-commit gates). **Baseline**: `master` at `6609317d` (2026-12-29, Batch 3D implementation commit); this closeout takes `TC-476` (next free `TC-477`; see "Card numbering" in §2); new ADRs take the next available number in `docs/adr/README.md` at drafting time.

---

## 1. Goal and Scope

With P8–P29, Wave 1/2 (`TC-433`–`TC-448`), macOS verification (`TC-449`–`TC-453`), dotted section names (`TC-454`), and the CMake 3.21 floor (`TC-305`) complete, `tatum`'s core x86/x86-64 assembler already covers 4,243 forms / 1,873 mnemonics and passes cross-platform INV-08 byte-identity checks across Windows, Linux, and macOS.

The remaining gaps compared with mature assemblers (NASM, MASM) and production toolchains (GNU binutils, MSVC `link.exe`) concentrate in three areas:

1. **Governance & CI hygiene (L0/L1)**: minor doc drift after `ADR-0270`, residual GCC 15 warnings, wiring `check_arch_docs.py` into T0 gates, parallelizing `unit_python`, and exercising the 3-OS GitHub Actions matrix.
2. **Native `--syntax tatum` ergonomics (L2)**: closing the two pending `Proposed` ADRs (`ADR-0261`, `ADR-0256`) and adding native `#struct` layout directives, controlled compile-time floating-point constant expressions, and native COFF COMDAT section declarations.
3. **`tatum-link`, debug info, and binary tool productionization (L2)**: lightweight declarative linker scripts (P26-M2), PIE / ASLR / `-shared` (DLL & `.so`), `.cfi_*` / `.debug_frame` & Win64 `.pdata`/`.xdata` unwind + multi-format `-g` passthrough, cross-module data/TLS imports, and Mach-O/OMF coverage in `tatum-ar`/`tatum-nm`.

### Non-Goals (Charter §3 Boundary)

The following remain explicitly **out of scope** unless a separate L3 ADR is approved by the owner (see §6):

- Bug-for-bug NASM/MASM compatibility (`charter.md` §3.1; 86 frozen NASM-lenient aliases).
- Historical/vendor instruction families excluded by `ADR-0202` (`charter.md` §3.7).
- General-purpose symbolic/CFG disassembler (`charter.md` §3.3), JIT/host execution (§3.4), OS loader (§3.2), or third-party runtime dependencies (INV-05).
- 16-bit OMF 4 GB segments and LE/LX/PharLap extensions (`ADR-0257`).

---

## 2. Batch Execution Order and Dependencies

```mermaid
flowchart LR
    B1A["1A: Hygiene & GCC warnings (L1)"] --> B1B["1B: T0/T3 gate upgrades (L1)"]
    B1B --> B1C["1C: Push & 3-OS CI check"]
    B1B --> B2A["2A: Close ADR-0261 & ADR-0256 (L2)"]
    B2A --> B2B["2B: Native #struct (L2)"]
    B2B --> B2C["2C: Float expr + COMDAT decl (L2)"]
    B1B --> B3A["3A: Light linker script P26-M2 (L2)"]
    B3A --> B3B["3B: PIE / ASLR / -shared DLL & .so (L2)"]
    B3B --> B3C["3C: CFI/.debug_frame & -g passthrough (L2)"]
    B3C --> B3D["3D: Data/TLS imports & ar/nm Mach-O/OMF (L2)"]
```

**Multi-AI collaboration rule**: Phase 2 (`2A`–`2C`) and Phase 3 (`3A`–`3D`) touch disjoint subsystems (`src/lang_*` vs `src/link/*` + `src/ar/*` + `src/nm/*`) and may be executed in parallel by separate AI sessions after Phase 1 lands, provided each worker claims its `TC-NNN` card and coordinates shared files (`docs/development-status.md`, `docs/adr/README.md`, `src/diag_codes.def`) through `.ai/inbox/` per [`AGENTS.md`](../../AGENTS.md) §6.

> **Card numbering (2026-12-28)**: the card numbers in the batch headings below were provisional when this plan was drafted. `TC-459` and `TC-460` were in fact issued during Batch 1C — the 3-OS CI / sanitizer repair (`TC-459`) and the three memory-safety fixes it surfaced (`TC-460`) — and `TC-461` by this plan sync, so the numbers after Batch 2B are shifted accordingly. Task authorization lives in `tracking/task-cards/` (`AGENTS.md` §6); this plan is `source_of_truth: false`, so the registry wins and the collision is recorded here rather than silently unified.

---

## 3. Phase 1: Housekeeping, Hygiene & CI Verification (L0/L1)

No new ADR required. Each batch ends with one commit upon owner authorization.

### Batch 1A (`TC-455`, L1): Doc Drift & GCC 15 Zero-Warning Cleanup
- **Scope** (file list corrected by the GCC 15.2.0 measurement in `TC-455`; the first draft of this
  plan named `src/lang_vocab.c` and `src/lang_asm_parse.c`, which carry no GCC 15 warning — the
  eight real warnings sit in `src/config.c`, `src/nm/nm_coff.c` and three unit-test files):
  - `docs/design-linker.md` §1/§3/§8/§22: remove the stale "no ordinal imports", "PE import
    libraries are not parsed" and "no ELF32 `.a` pulls" notes superseded by `ADR-0270`
    (`TC-445`–`TC-448`), and state the COMDAT selection rules and ELF GOT relocations that the
    same ADR delivered.
  - `docs/adr/README.md`: align `ADR-0262` status row from `Proposed` to `Accepted` (matching
    `docs/adr/0262-tatum-nm-symbol-inspector.md`).
  - `src/config.c`: bound the comment-delimiter copy with a `"%.*s"` precision (GCC 15
    `-Wformat-truncation`).
  - `src/nm/nm_coff.c`: compute the allocation-overflow guard in `uint64_t` (GCC 15
    `-Wtype-limits`).
  - `tests/unit/test_lang_omf.c`, `tests/unit/test_lang_obj.c`: explicit `(char)` casts for byte
    literals (GCC 15 `-Woverflow`).
  - `tests/unit/test_lang_disasm.c`: grow the round-trip reassembly buffer and assert the
    `snprintf` length (GCC 15 `-Wformat-truncation`, plus a latent truncation in the test).
- **Verification**: Windows MSVC + Ubuntu GCC 15 Debug/Release zero warnings; `python tools/verify.py --docs-only`; full CTest green; zero output-byte change.
- **Outcome (`TC-455`, 2026-12-27)**: delivered — `ADR-0270` doc drift closed, `ADR-0262` index row aligned to `Accepted`, GCC 15.2 / MSVC zero-warning cleanup (10 + 5 → 0), Debug/Release 329/329.

### Batch 1B (`TC-456`, L1): T0/T3 Tooling & Gate Upgrades
- **Scope**:
  - `tools/build.py` / `tools/verify.py`: wire `tools/check_arch_docs.py` into `--docs-only` (T0 gates 7 → 8).
  - `tests/unit_tests.py`: add optional worker-pool parallelism (`--jobs`) to reduce `unit_python` (505 cases) tail latency in CTest.
  - Clean leftover `/tmp/tatum-dbg` and `/tmp/tatum-rel` directories on the remote Ubuntu verification host.
- **Verification**: `python tools/verify.py --docs-only` 8/8 OK; `python tools/verify.py` Debug/Release 329/329 green on Windows and Linux.
- **Outcome (`TC-456`, 2026-12-27)**: delivered — `check_arch_docs` wired into the T0 gate set (7 → 8), `unit_python` sharded (505 cases, 14.0 s serial → 3.7 s with 4 shards).

### Batch 1C (Ops): Remote Push & 3-OS GitHub Actions Verification
- **Scope**: With explicit owner push authorization, push `master` to `origin` and verify:
  - `.github/workflows/ci.yml`: `ubuntu-latest`, `windows-latest`, `macos-latest` × `debug`/`release` + `tools/check_inv08_golden.py`.
  - `.github/workflows/sanitizers.yml`: trigger `workflow_dispatch` to confirm Clang ASan/UBSan + corpus replay pass in CI.
- **Outcome (`TC-459` + `TC-460`, 2026-12-28)**: delivered — the 3-OS matrix had **never** been green since `ac55739f` (TC-438) introduced it, and the sanitizer job had never linked. Four CI defects were repaired (the Windows runner's cp1252 stdout, `-static` vs the ASan runtime, the runner image's stale NASM, a non-ASCII comparison case directory), and the three memory-safety defects the repaired sanitizer job then surfaced were fixed (`BUG-070` / `BUG-071` / `BUG-072`). The re-verification is still blocked account-side: the organisation's GitHub Actions spending limit was reached, so no job could start. GCC 15.2 ASan+UBSan on the remote Ubuntu host is the local witness — 37/37 in the sanitizer job's own scope and 329/329 overall.

---

## 4. Phase 2: Native `tatum` Language Completeness (L2 — ADR-Gated)

Every L2 batch requires its ADR to reach `status: Accepted` (owner approval) and a `Confirmed` task card before implementation code is written.

### Batch 2A (`TC-457`, L2): Close Pending `ADR-0261` & Deliver `ADR-0256`
- **`ADR-0261`** (`#ident`/`#sym` identifier synthesis + `LVAL_STR` compile-time strings):
  - Implementation already landed in commit `d57c5dd3`; requires owner promotion `Proposed → Accepted`, doc sync (`syntax-v0.1.md`, `macro-system.md`, `guide-user-manual.md`), and verification of `EX072`–`EX076` test coverage.
- **`ADR-0256`** (9 missing introspection builtins):
  - Tier A: `__FORMAT__`; Tier B: `__SECTION_TYPE__`, `__SECTION_BITS__`, `__ORG__`; Tier C: `__SECTION_SIZE__`, `sym_offset`, `sym_common_size`, `sym_common_align`, `sym_private_extern`.
  - Verify three-tier oscillation guard (`AS238` when Tier C is used in `#if`).
- **Verification**: Unit + black-box tests for every builtin and error path; full Debug/Release CTest + T0 gates.
- **Outcome (`TC-457`, 2026-12-27)**: delivered — `ADR-0256` and `ADR-0261` promoted `Proposed → Accepted`, `ADR-0244` marked `Superseded`, the lang specification doc drift closed (`syntax-v0.1.md` / `macro-system.md` / user manual + the zh-Hans mirrors), and `EX072` / `EX073` / `EX076` given unit coverage.

### Batch 2B (`TC-458`, L2, `ADR-0276`): Native `#struct` Layout Directive
- **Problem**: `struc` is NASM-only and `STRUCT`/`UNION`/`RECORD` are MASM-only; native `--syntax tatum` users must hand-maintain `#const` offset tables.
- **Design target**:
  - Declarative `#struct Name { field: type, ... }` (with optional `packed` / `align(N)` and nested structs), emitting `Name.field` offset constants and `sizeof(Name)` / `Name.__size__` purely at assembly time.
  - Zero impact on instruction tables or object-file emitters.
- **Verification**: Cross-check computed offsets and sizes against NASM `struc` and MASM `STRUCT`; negative diagnostic tests for cycles, duplicate fields, and invalid alignments.
- **Outcome (`TC-458`, 2026-12-28)**: delivered — definition-time C-style layout (`packed`, `align(N)`, nesting) bound as flattened `Name.field` / `Name.__size__` / `Name.__align__` constants plus `sizeof(Name)`; parser-only dotted qualified names (lexer untouched) with per-token fallback on scope miss; `EX077`–`EX080` and new `src/lang_exec_struct.c`; `test_lang_exec` 741 checks and a 6-case NASM 3.02 `struc` cross-check; Debug/Release CTest 330/330. `--emit-doc` struct field rendering followed in `TC-467` / `ADR-0277`.

### Batch 2C (`TC-462`, L2, `ADR-0278`): Practical Assembly Ergonomics Bundle
- **Scope**:
  1. **Controlled compile-time floating-point constant expressions**: deterministic IEEE-754 `+ - * /` and unary `-` on float literals in data initializers (`dd`/`dq`/`dt`/`do`) and `#const`, preserving INV-08 byte identity across platforms.
  2. **Native `section` COFF COMDAT declaration**: allow `--syntax tatum` `section` directives to emit COFF COMDAT selection attributes (`any`, `nodup`, `same_size`, `exact`, `assoc`, `largest`), completing the assembler side of `ADR-0270`.
- **Verification**: Cross-platform INV-08 golden check on float expressions; `test_lang_obj` + `test_link_coff` round-trip for COMDAT sections.
- **Outcome (`TC-462`, 2026-12-28)**: delivered — deterministic binary64 float constant expressions (`LVAL_FLOAT`, `dd`/`dq`/`dt`/`do`, `AS296`–`AS298`/`EX081`) and native COFF COMDAT section declarations (`comdat=`/`leader=`/`assoc=`, `AS299`/`AS300`); new `link_coff_comdat_e2e` and `float_expr` INV-08 fixture; COMDAT rule 6 (`LARGEST`) was fixed as `BUG-073` in `TC-468`.
- **Dropped candidate (2026-12-28)**: `o16`/`o32` prefix-modifies-instruction was removed from Batch 2C during owner review of `ADR-0278`: `ADR-0168` §4 deferred it and `ADR-0249` D3/§7 closed it behind a NASM-parity / `matum`-request gate, while NASM 3.02 warns `prefix-opsize` on mismatched operand sizes and tatum keeps rejecting `o16 db 1`. Reopening requires a new ADR that revises that scope bound (see `ADR-0278` §1.2 and §3).

---

## 5. Phase 3: `tatum-link`, Debug Info & Binary Tools Productionization (L2 — ADR-Gated)

Addresses the primary product-level gap between `tatum`'s assembler and its surrounding toolchain.

### Batch 3A (`TC-463`, L2, `ADR-0279`, P26-M2): Lightweight Declarative Linker Script
- **Scope**:
  - `-T <script>` supporting a clean, self-contained layout subset for kernels and firmware: `ENTRY(sym)`, `SECTIONS { .out [VMA] [AT(LMA)] [ALIGN(N)] : { *(.in) } }`, location counter `.` symbol assignments, and `--keep-section` (closing `ADR-0246` D5).
  - Applies to ELF64, ELF32, and `--oformat=binary`.
- **Verification**: Multi-segment VMA/LMA bare-metal kernel link tests, overlap/overflow diagnostics, `elf64_e2e` and `bin_e2e` regression.
- **Outcome (`TC-463`, 2026-12-28)**: delivered — `src/link/link_script.c` adds the ADR-0279 parser/evaluator/layout, `-T`/`--script` and `--keep-section` are wired into `tatum-link`, `LK031`–`LK033` are registered, and `LinkOutSection` carries per-section 64-bit VMA/LMA with address-model-aware relocation and boundary resolution. Unit `test_link_script` (104 checks) and E2E `link_script_e2e` (ELF64/ELF32 multi-segment VMA/LMA, flat binary, keep-section, all negative paths) are green; existing outputs are byte-identical without the new options. `check_insn_tables.py` was also repaired to copy `env_config.py` (a `TC-471` follow-on).

### Batch 3B (`TC-464`, L2, `ADR-0280`): PIE / ASLR & Shared Libraries (`-shared`)
- **Slice 1 (PE/Windows)**:
  - Emit `.reloc` base relocation table (enabling ASLR).
  - Support `-shared` producing DLLs with `.edata` export directory (from `.def` or explicit export list).
- **Slice 2 (ELF64/Linux)**:
  - Support `-shared` (`ET_DYN` `.so`) and `-pie` position-independent executables, building on the `.got` synthesis landed in `ADR-0270`.
- **Verification**: End-to-end Windows test loading a `tatum-link`-built DLL; end-to-end Linux test linking/running a `tatum-link`-built `.so` and PIE executable.
- **Outcome (`TC-464`, 2026-12-29)**: delivered — PE `.reloc` base relocations (ASLR) and `-shared` DLLs with `.edata` exports (`--export`/`--def`/`--soname`, `LK034`/`LK035`), plus ELF64 `ET_DYN` `-shared` `.so` and `-pie` executables with `.rela.dyn` (`RELATIVE`/`R_X86_64_64`/`GLOB_DAT`) and `DT_FLAGS_1/DF_1_PIE`; new `src/link/link_export.c`, unit `test_link_export` 120 checks and E2E `reloc_export_e2e` (Windows DLL load + static PIE structural cases); outputs without the new options stay byte-identical.

### Batch 3C (`TC-465`, L2, `ADR-0282`): Debug & Stack-Unwind Upgrade
- **Slice 1 (Unwind tables)**:
  - Assembler support for core `.cfi_*` directives emitting ELF `.eh_frame`/`.debug_frame`.
  - Linker merging and PE exception-directory emission for Win64 `.pdata`/`.xdata`.
- **Slice 2 (Linker `-g` passthrough)**:
  - Extend `-g` debug line-table passthrough beyond ELF64 (`TC-393`) to PE (CodeView), Mach-O, and ELF32.
- **Verification**: Structural inspection (`test_lang_obj`, `test_link_*`) and host tool checks (`dumpbin`/`objdump`/`llvm-dwarfdump` where available).
- **Outcome (`TC-465`, 2026-12-29)**: delivered — core `.cfi_*` directives emit ELF `.eh_frame` (CIE/FDE, `AS301`) via new `src/lang_asm_cfi.c`, the linker merges `.eh_frame` with CIE dedup (`src/link/link_ehframe.c`), and `-g` debug passthrough now covers ELF32 and PE (CodeView `.debug$S`/`.debug$T`, characteristics `0x40000240`) besides ELF64; new unit `test_lang_asm_cfi` and E2E `eh_frame_e2e`/`debug_passthrough_e2e`; CTest 343. Deviations: implementation landed before the red tests, and `.debug_frame`/`.eh_frame_hdr`/Win64 `.pdata` remain future work.

### Batch 3D (`TC-466`, L2, `ADR-0283`): Data/TLS Imports & `tatum-ar`/`tatum-nm` Coverage
- **Scope**:
  - `tatum-link`: lift `LK017` for cross-module data imports (PE IAT / ELF GOT data slots) and add static/local-exec TLS support.
  - `tatum-ar`: add Mach-O static archive support (FR-105).
  - `tatum-nm`: add Mach-O `.o` and OMF `.obj` symbol inspection.
- **Verification**: Unit tests + macOS verification for Mach-O archive and `tatum-nm`.
- **Outcome (`TC-466`, 2026-12-29)**: delivered — data imports across dynamic boundaries (PE `__imp_<name>` → `.idata` IAT slot with no code thunk; ELF64 `STT_OBJECT` imports via zeroed `.got` slot + `R_X86_64_GLOB_DAT`; Mach-O `OBJECT` exports via `__got` pointer slot with no `__stubs`), ELF64 static local-exec TLS (`.tdata`/`.tbss` `SHF_TLS`/`STT_TLS`, `wrt ..tpoff` → `R_X86_64_TPOFF32`, linker `PT_TLS`/`TPOFF32`), `tatum-ar` Mach-O 64/32 Darwin/BSD archives (`#1/<len>`, `__.SYMDEF SORTED`, 8-byte alignment, closing FR-105), and `tatum-nm` Mach-O/OMF readers with content-magic archive dispatch (`src/ar/ar_macho.c`, `src/nm/nm_macho.c`, `src/nm/nm_omf.c`); new `data_import_e2e`/`tls_local_exec_e2e`; CTest 345.

---

## 6. Phase 4: Deferred L3 Strategic Decisions (Owner Sign-Off Required)

Not scheduled until the owner explicitly authorizes scope/charter changes:

| ID | Topic | Trade-off | Level | Status |
| --- | --- | --- | --- | --- |
| **D-01** | Object-aware symbolic disassembly (`tatum --disasm <obj>` / `tatum-objdump`) & `tatum-objcopy` | Requires relaxing `charter.md` §3.3; the existing `link_*` readers canonicalise into `LinkImage` and cannot be reused as a rewrite model, so a lossless `Tobj` model is part of the decision | **L3** | **Decided (2027-01-02): full implementation**, `ADR-0314` Proposed; milestones M1–M6 in `roadmap.md` §21 (`TC-537`–`TC-542`) |
| **D-02** | Configurable hard input-size / line-length ceiling (`security-privacy.md` §2.1 T-02) | Option A chosen: opt-in `--max-input-bytes` / `--max-line-bytes` with default `0` (unlimited) | **L2** | `ADR-0301` Accepted (`TC-513`) |
| **D-03** | `docs/zh-Hans/` mirror parity policy | Currently mirror lag is tracked against `tests/zh_hans_mirror_baseline.txt` and reported as warnings | **L2** | **Decided (2027-01-02): status quo (C1)** — policy unchanged; the owner accepts warning-level mirror lag, no gate change |

---

## 7. Handoff & Tracking Checklist (For Any AI Picking Up a Batch)

1. Read [`AGENTS.md`](../../AGENTS.md), [`docs/development-status.md`](../development-status.md), the latest `.ai/sessions/` handoff, and this plan.
2. For L2 batches, draft the `Proposed` ADR under `docs/adr/`, register it in `docs/adr/README.md`, and wait for owner `Accepted` sign-off before writing implementation code.
3. Create the batch's task card `tracking/task-cards/TC-NNN-*.md` with all 5 required design-plan sections (`AGENTS.md` §2.1) and wait for `Confirmed` before editing code.
4. Run the required verification matrix (`python tools/verify.py --docs-only`, `python tools/verify.py`, `python tools/format.py --check`, `python tools/gen_ai_index.py`) and record a handoff under `.ai/sessions/`.
5. Update `docs/development-status.md` and `tracking/development-log.md`; commit only when authorized per `AGENTS.md` §9.
