---
title: Technology Selection
doc_id: TECH
version: 0.45
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
category: overview
source_of_truth: true
---

# Technology Selection

> Records **conclusions** and rationale; the full reasoning of each decision is in `adr/`. This file only states "what we use, why, and what we don't introduce", so that each new session does not have to re-argue from scratch.

## Writing principles: four elements + complete positive/negative examples

Every key technology selection must carry four elements — **background and problem**, **alternatives compared**, **conclusion and rationale**, and **complete positive and negative code examples** — so that the reasoning can be replayed without reopening the original discussion. A one-line table row or a pseudo-code fragment does **not** count as an example: include full fenced code blocks for both the chosen form and the rejected form.

Two fixed write moments prevent drift: (1) in the **same batch** in which an ADR moves `Proposed → Accepted`, write the discussion context into this document (or record `N/A` with a reason for pure license/governance decisions); (2) at **implementation close-out**, backfill final diagnostic wording, boundary differences, and actual regression case paths. `tools/check_docs.py` enforces this for new Accepted technical ADRs (`ADR-0302` onward).

**Decision protocol** (`AGENTS.md` §2): before a technology choice is decided, present the background and repository constraints, illustrate with concrete examples, compare at least two options (including rejected ones) in a pros/cons table, and wait for the user's decision; then record the discussion, the chosen option and the rationale in this document, plus an accepted ADR for normative contracts.

## 1. Build and language

| Item | Choice | Rationale | Alternative / reason rejected |
| --- | --- | --- | --- |
| Implementation language | **C11** (`CMAKE_C_STANDARD 11`, `REQUIRED ON`) | The target domain is byte-level encoding and memory-layout control; C11 is sufficient (`_Static_assert`, anonymous structs) and fully supported by compilers on all three platforms | C++: templates and exceptions bring no benefit to an assembler while adding ABI and compile-time complexity; Rust: ecosystem and toolchain are a burden at this project's scale and incompatible with existing code |
| Build system | **CMake ≥ 3.21** (ADR-0275) | One configuration covers MSVC / GCC / Clang ([`operations.md`](operations.md) §2, [`high-level-design.md`](high-level-design.md) §7) | Hand-written Makefile: cannot be unified on Windows; Meson/Ninja: one more dependency with little benefit |
| Warning level | MSVC `/W4 /utf-8`; GCC/Clang `-Wall -Wextra -Wpedantic` | Zero warnings is a completion condition of [`process/definition-of-done.md`](process/definition-of-done.md) §2 | Lower levels: would mask initialization and sign-conversion problems |

## 2. Tool scripts

| Item | Choice | Rationale |
| --- | --- | --- |
| Generator and check scripts | **Python 3 standard library** (no third-party packages) | Generation/validation needs only text processing and regex; zero install cost, no extra toolchain on Windows |
| Lexer DFA documentation | `tools/gen_lexer_dfa.py` produces JS + SVG + the doc AUTOGEN region | Lets the spec and implementation share one DFA dataset, avoiding drift between diagram and code |
| JS side of differential tests and demo | **Node.js (optional)** | Used for C/JS lexer differential and headless smoke of the web demo (`lexer_dfa_diff`, `web_demo_smoke`); SKIP 77 when absent or too old, not a failure ([`index.md`](index.md) §1.4) |

Scripts must not introduce `pip install` dependencies — INV-05 requires that a fresh clone just runs.

## 3. External cross-check tools (not build dependencies)

| Tool | Purpose | Constraint |
| --- | --- | --- |
| **NASM** | Generate reference bytecode to verify encoding correctness | Version recorded in test comments or [`../tracking/development-log.md`](../tracking/development-log.md) |
| **iced-x86** | Independent decoder to verify encodings are explainable | On conflict with NASM, Intel SDM is authoritative and the difference is recorded |

These two tools are **for verification only** and do not participate in the build; when absent, the relevant tests must report explicitly or skip, never pass silently.

## 4. Dependency list

- **Runtime:** none. The `tatum` product links only the C standard library.
- **Build time:** CMake, a C compiler.
- **Development time:** Python 3, Node.js (optional), NASM / iced-x86 (optional, for cross-checking).

Introducing any new dependency requires a pass over this table with justification; adding a third-party runtime dependency is an L3 change (INV-05).

## 5. Not introduced (yet)

| Candidate | Reason not introduced | Trigger to re-evaluate |
| --- | --- | --- |
| Lexer generator (flex / re2c) | The existing DFA is already generated and documented by Python; a hand-written scanner makes it easier to attach diagnostic locations | When DFA scale grows beyond feasible manual maintenance |
| Unit-test framework (Unity / CMocka) | The existing assert macros + CTest are sufficient and must satisfy INV-05 | When assertion needs exceed what macros can express |
| Multi-platform CI (Windows / macOS) | Landed in `.github/workflows/ci.yml` (`ubuntu-latest`, `windows-latest`, `macos-latest` × `debug`/`release` via Ninja presets + `tools/check_inv08_golden.py`, [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)) | Re-evaluate matrix cost if runner minutes become constrained |
| CI sanitizer / fuzz jobs | Landed in `.github/workflows/sanitizers.yml` (weekly + manual `ubuntu-latest` Clang ASan/UBSan + fuzz corpus replay, [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)) | Re-evaluate adding PR-time sanitizer smoke if corpus grows rapidly |
| macOS arm64 / AArch64 backend | Not introduced: in scope, pending sliced implementation (x86_64 delivered, CI runs x86_64 Mach-O under Rosetta 2; [ADR-0303](adr/0303-macos-arm64-hosted-target-scope.md)) | Re-evaluate when `matum` opens its first arm64 Mach-O integration card or Rosetta 2 is deprecated |

## 6. Version policy

- The software version is maintained in `CMakeLists.txt` at `project(tatum VERSION x.y.z)`, currently `0.1.0`.
- The version is not bumped without user confirmation; a bump is an L2 change and must sync the key figures in [`docs/index.md`](index.md) and [`development-status.md`](development-status.md).
- The external release form is the CPack archive plus `cmake --install` (see `operations.md` §5).

## 7. Full-context selection records (ADR-0302 onward)

### 7.1 Three-layer repository layout — `ADR-0302`

- **Background and problem**: AI runtime state, uncontrolled project audit records, and controlled specs were mixed in `.ai/` and `docs/`; three `docs/` subdirectories held one or two files each.
- **Alternatives compared**: keep `.ai/task-cards/` in place (diverges from four-repo alignment); move active generated artifacts in `docs/web/` to `docs/assets/` (breaks the ADR-0003 generated-artifact contract); leave single-file directories (inconsistent with `matum/docs/reference/`).
- **Conclusion and rationale**: introduce `tracking/` for `task-cards/`, `bug-log.md`, and `development-log.md`; consolidate `docs/external-tools/nasm-bugs.md` → `docs/reference/nasm-bugs.md` (superseding ADR-0203 path only) and `docs/superpowers/plans/*` → `docs/plan/archive/*`; keep `docs/web/` and `docs/img/` untouched. Historical records are not rewritten.
- **Positive example (current layout and generator paths)**:

```python
# tools/gen_ai_index.py
SESSIONS = ROOT / ".ai" / "sessions"
CARDS = ROOT / "tracking" / "task-cards"
bug_log = ROOT / "tracking" / "bug-log.md"
```

```text
tracking/task-cards/INDEX.md          # generated index follows the cards
docs/reference/nasm-bugs.md           # append-only external-tool defect log
docs/plan/archive/                    # exempt from frontmatter gates
docs/web/js/lexer-dfa.js              # active generated artifact: unchanged
```

- **Negative example (retired paths in active code/docs)**:

```python
CARDS = ROOT / ".ai" / "task-cards"    # WRONG: use tracking/task-cards
bug_log = ROOT / ".ai" / "bug-log.md"  # WRONG: use tracking/bug-log.md
```

```text
docs/external-tools/nasm-bugs.md       # WRONG: use docs/reference/nasm-bugs.md
docs/superpowers/plans/                # WRONG: use docs/plan/archive/
```

- **Close-out backfill**: `tools/verify.py --gates-only` 0 failures; `tools/check_docs.py --selftest` 19 classes detected; no compiler warnings (docs-only batch).

### 7.2 macOS arm64 hosted target scope — `ADR-0303`

- **Background and problem**: Apple Silicon is the default `macos-latest` runner architecture; Intel `macos-15-intel` hits Homebrew warnings and missing bottles. `tatum` currently delivers x86_64 only.
- **Alternatives compared**: stay x86_64-only (diverges from `matum` ADR-0054 v0.3); claim arm64 support on Rosetta 2 CI results (false claim, violates INV-01); implement AArch64 inside `matum` (violates `matum` `I-04`).
- **Conclusion and rationale**: include macOS arm64 as an in-scope target pending sliced implementation; distinguish delivered x86_64 from pending AArch64 encoding, Mach-O arm64 relocations, linking, and native CI; coordinate slices with `matum`.
- **Positive example (accurate status table)**:

```markdown
| macOS x86_64 hosted build + ctest | Delivered |
| Mach-O 64/32 x86_64 object + executable | Delivered (ADR-0221) |
| macOS arm64 (Apple Silicon) | In scope, pending sliced implementation (ADR-0303) |
```

- **Negative example (overclaiming)**:

```text
"tatum supports macOS arm64"                  # WRONG: no AArch64 backend exists
"macos-latest CI proves native arm64 bytes"   # WRONG: Rosetta 2 runs x86_64 Mach-O
```

- **Close-out backfill**: documentation-only scope decision; no runtime diagnostics added; regression check is `tools/verify.py --gates-only` plus `check_doc_cpu_names.py` (untouched `syntax-v0.1.md` §9.3 CPU list).

### 7.3 Container-format detection in `--disasm` — `ADR-0304`

- **Background and problem**: `tatum --disasm` decodes any input as a flat binary at 16 bits / offset 0, so the Mach-O magic `CF FA ED FE` of a produced executable is misread as `iret` / `cli` / `in ax, dx` instead of its code section.
- **Alternatives compared**: always auto-detect and ignore `--disasm-bits` (breaks flat contract and fuzz expectations); shell out to `otool`/`readelf`/`dumpbin` (violates INV-05/INV-08); include symbol labels in slice 1 (separate symbol-table formats, deferred).
- **Conclusion and rationale**: keep flat binary as exact default; auto-detect Mach-O / ELF / PE(COFF) by magic when neither `--disasm-bits`, `--base` nor the new `--disasm-flat` is supplied; derive width from container class and decode each executable section at its virtual address using the existing decoder core. Implemented by `TC-517` (2027-01-01).
- **Positive example (container mode and explicit flat escape)**:

```sh
tatum --disasm --color=never build/release/bin/tatum-link
tatum --disasm --disasm-flat --disasm-bits 32 --base 0x100 flat.bin
```

- **Negative example (pre-fix and forbidden changes)**:

```text
# Before: CF FA ED FE decoded as iret / cli / in ax, dx / inc byte [bx]
# Forbidden in slice 1: symbol names in output, -o listing, external binutils dependency
```

```c
/* Forbidden: bypassing existing mutual-exclusion checks in src/cli_args.c */
if (opts->disasm) opts->out_path = path;   /* WRONG: --disasm must not write files */
```

- **Close-out backfill**: implemented in `src/disasm_container.c` (self-contained C11 probe/reader: Mach-O 32/64 LE/BE, ELF 32/64 LE/BE with `SHF_EXECINSTR` + `SHT_NOBITS` skip, PE/COFF with `VirtualSize`/`SizeOfRawData` clamp and `IMAGE_SCN_CNT_CODE`/`IMAGE_SCN_MEM_EXECUTE`), dispatched from `src/disasm_cmd.c`; x86/x64 machine check keeps non-x86 containers on the legacy flat path, malformed/truncated headers also fall back to flat decoding; `--disasm-flat` without `--disasm` reports `CL006` exit 2; regression is `container_formats_e2e` (`tests/disasm/container_formats.py`, objects + linked executables + flat escape + malformed fallback) plus the existing `golden_disasm_*` / `unit_disasm` / `test_lang_disasm` suites in Debug and Release.

### 7.4 Opt-in symbol labels in `--disasm` — `ADR-0305`

- **Background and problem**: `TC-517` / `ADR-0304` decodes Mach-O / ELF / PE(COFF) code sections at their virtual addresses, but without symbol names; comparing a Mach-O executable with `otool -tV` still lacks function labels. `docs/design-disassembler.md` §1 makes byte round-trip the sole core criterion and lists "No symbolication" as a non-goal, so default output must not change.
- **Alternatives compared**: always-on symbolication (breaks round-trip and existing `disasm_*` Goldens); operand substitution such as `jmp _start` (requires instruction-level rewriting and breaks the shared row renderer); shelling out to `otool`/`readelf`/`dumpbin` (violates INV-05/INV-08); new `DS` warnings for bad symbol tables (turns optional metadata into failures and forces diagnostic-code churn).
- **Conclusion and rationale**: add an opt-in `--disasm-symbols` flag (default off, `CL006` exit 2 without `--disasm`); parse Mach-O `LC_SYMTAB`, ELF `SHT_SYMTAB`/`SHT_DYNSYM`, and COFF 18-byte records in a self-contained C11 module; emit plain `ADDR  NAME:` label rows immediately before instructions at symbol addresses, sorted/deduplicated and restricted to executable section VA ranges; skip malformed symbol tables silently. Implemented by `TC-520` (2027-01-02).
- **Positive example (opt-in labels and unchanged default)**:

```sh
tatum --disasm --disasm-symbols --color=never build/release/bin/tatum-link
tatum --disasm --disasm-flat --disasm-symbols --color=never main.bin
```

- **Negative example (forbidden changes)**:

```text
"tatum --disasm now prints symbol names by default"      # WRONG: --disasm-symbols is opt-in
"tatum --disasm --disasm-symbols prints `jmp _start`"    # WRONG: operands stay numeric
"tatum --disasm --disasm-symbols requires otool"         # WRONG: C11 stdlib only (INV-05)
```

```c
/* Forbidden: mutating instruction text or the shared row renderer */
if (sym) fprintf(out, "  ; %s", sym->name);  /* WRONG: round-trip criterion broken */
```

- **Close-out backfill**: implemented in `src/disasm_symbols.c` (self-contained C11 reader for Mach-O `LC_SYMTAB` nlist/nlist_64, ELF `SHT_SYMTAB`/`SHT_DYNSYM` with `st_shndx` base relocation, and COFF 18-byte records + adjacent string table), invoked from `src/disasm_container.c` and rendered as plain `ADDR  NAME:` rows by `src/disasm_cmd.c`; `--disasm-symbols` without `--disasm` reports `CL006` exit 2; malformed symbol tables are ignored without new `DS` codes; `tatum-link` executables carry no symbol table and therefore show no labels in this slice (PE export-directory labels follow in §7.7, `ADR-0308`). Regression is `disasm_symbols_e2e` (`tests/disasm/symbol_labels.py`, including `otool -tV` label comparison on macOS) plus `container_formats_e2e`, `golden_disasm_*`, `unit_disasm`, and `test_lang_disasm` in Debug and Release.

### 7.5 Static Mach-O `-g/--emit-symtab` — `ADR-0306`

- **Background and problem**: `ADR-0247` restricted `tatum-link -g` to static ELF64 and rejected Mach-O with `LK009`; `ADR-0272` emits an all-zero `LC_SYMTAB`/`LC_DYSYMTAB` for static `MH_EXECUTE`, so `tatum-link` Mach-O executables have no symbol table. `ADR-0305` / `TC-520` added `--disasm-symbols` reading native `LC_SYMTAB`, but self-linked Mach-O images show no labels; `ADR-0247` §5 explicitly lists Mach-O as a review trigger.
- **Alternatives compared**: emit `LC_SYMTAB` unconditionally (breaks every Mach-O Golden and `ADR-0272` all-zero assertions); read `.tatum.symtab` reflection metadata in `--disasm-symbols` (not native Mach-O / `otool -tV` compatible); add Mach-O DWARF passthrough in the same slice (separate subsystem with no debug-map writer); support dynamic Mach-O `-g` now (bind opcodes and `__LINKEDIT` interaction); shell out to `otool`/`ld` (INV-05/INV-08).
- **Conclusion and rationale**: widen `-g` / `--emit-symtab` to static Mach-O `MH_EXECUTE` only, reusing `LinkDbgSym` / `link_dbg_sym_add()` from `ADR-0247` with real input symbol names; synthesize native `nlist`/`nlist_64` + string table in `__LINKEDIT` and populate `LC_SYMTAB` / `LC_DYSYMTAB` local/external ranges, recomputing the ad-hoc code signature. Default output stays byte-identical. Implemented by `TC-521` (2027-01-02).
- **Positive example (opt-in native Mach-O symbol table)**:

```sh
tatum -g -f macho64 -o app.o app.asm
tatum-link -g -e _start -o app app.o
tatum --disasm --disasm-symbols --color=never app
otool -tV app   # macOS: same function labels at the same addresses
```

- **Negative example (forbidden changes)**:

```text
"tatum-link now emits LC_SYMTAB for every Mach-O image"   # WRONG: -g is opt-in (ADR-0272 all-zero default)
"tatum-link -g on dynamic ELF/PE links or binary output embeds symbols"  # WRONG: LK009 exit 2
"tatum --disasm-symbols reads .tatum.symtab reflection metadata"   # WRONG: native LC_SYMTAB only
```

```c
/* Forbidden: emitting Mach-O symbols without updating the ad-hoc code signature */
if (img->emit_debug) write_symtab(out);  /* WRONG: sig_off/sig_size must follow __LINKEDIT layout */
```

- **Close-out backfill**: implemented in `src/link/link_main.c` (format gate + `-g` help), `src/link/link_macho.c` (32/64 readers call `link_dbg_sym_add()` with real input symbol names under `emit_debug`), and `src/link/link_macho_out.c` (`build_macho_symtab()` emits `nlist`/`nlist_64` + deduplicated string table in `__LINKEDIT`, populates `LC_SYMTAB`/`LC_DYSYMTAB` local/external ranges, recomputes the ad-hoc code signature; `-g` off keeps all-zero `LC_SYMTAB`/`LC_DYSYMTAB`). `tests/link/debug_passthrough_e2e.py` was synced to the widened format-gate message and OMF/dynamic-Mach-O `LK009` paths. Regression is `macho_symtab_e2e` (`tests/link/macho_symtab_e2e.py`, structure + page hashes + `LK009` negative paths + macOS `otool -l`/`otool -tV`/runtime exit 42/`--disasm-symbols` comparison) plus `macho64_struct`, `macho64_e2e`, `debug_passthrough_e2e`, and `disasm_symbols_e2e` in Debug and Release; `docs/diagnostics.md` has no new codes (625 codes / 1900 call sites after two reused `LK022` call sites).

### 7.6 Dynamic Mach-O `-g/--emit-symtab` — `ADR-0307`

- **Background and problem**: `ADR-0306` widened `-g` / `--emit-symtab` to static Mach-O `MH_EXECUTE` but deferred dynamic Mach-O (`-l <dylib>`, `img->n_imports > 0`) as a review trigger; `src/link/link_main.c` rejected any `-l` with `-g` via `LK009`, so `tatum-link -g -l system` could not emit the native symbol table that `--disasm-symbols`, `otool -tV`, `otool -l` and `nm` read. `compute_layout()` already ordered `__LINKEDIT` as bind data → symbols → strings → signature and `build_signature()` hashed every byte up to `sig_off`; only the option gate and the trailing undefined-symbol range were missing.
- **Alternatives compared**: defined-only nlist without `N_UNDF` entries (incomplete dynamic symbol table, `nm -u` empty, disagrees with `ld64`); widening to dynamic ELF/PE `-g` in the same slice (different symbol models, separate review triggers); synthesizing an indirect symbol table for `__stubs`/`__got` (no consumer under eager `LC_DYLD_INFO_ONLY` binds); gating on `img->n_imports > 0` after input load instead of `-l` (breaks pre-I/O option validation).
- **Conclusion and rationale**: accept `-g` + `-l` for Mach-O output only; reuse `build_macho_symtab()` and `needed_ordinal()` from `ADR-0306`/`ADR-0221`, append one `N_UNDF|N_EXT` entry per import after the external defined group with `n_sect = 0`, `n_desc = (ordinal & 0xFF) << 8`, `n_value = 0`, and fill `iundefsym`/`nundefsym` in `LC_DYSYMTAB` (keeping `iundefsym = 0` when `nundefsym == 0` so static `-g` bytes do not change). Messages become `--emit-symtab is only valid for ELF, PE or Mach-O output` (format gate) and `--emit-symtab is only valid for static ELF or PE output` (`-l` with ELF/PE). Implemented by `TC-522` (2027-01-02).
- **Positive example (opt-in dynamic Mach-O symbol table)**:

```sh
tatum -f macho64 -o app_dyn.o app_dyn.asm
tatum-link -g -l system -e _start -o dyn_app app_dyn.o
tatum --disasm --disasm-symbols --color=never dyn_app
otool -l dyn_app   # macOS: LC_SYMTAB + LC_DYSYMTAB (iundefsym 3, nundefsym 1)
nm -u dyn_app      # macOS: U _exit
```

- **Negative example (forbidden changes)**:

```text
"tatum-link -g -l c -o app.elf app.o succeeds"     # WRONG: dynamic ELF keeps LK009 exit 2
"tatum-link -o dyn_app app_dyn.o emits LC_SYMTAB"  # WRONG: -g is opt-in (ADR-0272 all-zero default)
"N_UNDF entries precede external defined symbols"  # WRONG: breaks LC_DYSYMTAB contiguity
```

```c
/* Forbidden: writing undefined entries before the external defined group */
for (import) put_undef();  /* WRONG: locals -> extdefs -> undefs must stay contiguous */
```

- **Close-out backfill**: implemented in `src/link/link_main.c` (gate `fmt != FMT_MACHO`, updated format/lib messages, `-g` help) and `src/link/link_macho_out.c` (`MachLayout.iundefsym`/`nundefsym`, shared `symtab_name_ok()`/`strtab_add()`, `N_UNDF|N_EXT` import entries, `LC_DYSYMTAB` fields 5–6); `tests/link/macho_symtab_e2e.py` gains the `-l system` dynamic case (structure on all hosts, macOS runtime exit 42 + `otool -l`/`otool -tV`/`--disasm-symbols`/`nm -u`), `tests/link/debug_passthrough_e2e.py` drops the dynamic Mach-O negative, and `tests/test-cases.cmake` plus `docs/test-cases.md` are synced. No new diagnostic codes or call sites (`docs/diagnostics.md` unchanged). Regression is `macho_symtab_e2e`, `debug_passthrough_e2e`, `macho64_e2e`, `macho32_e2e` in Debug and Release.

### 7.7 PE export-directory symbol labels — `ADR-0308`

- **Background and problem**: `ADR-0305` D2 explicitly excluded PE export-directory symbolication and §6 made it the first review trigger; `tatum-link -shared --export/--def` (`ADR-0280`) emits PE32+/PE32 DLLs whose only name source is the `.edata` export directory (`PointerToSymbolTable`/`NumberOfSymbols` are zero), so `tatum --disasm --disasm-symbols lib.dll` printed no label rows (verified 2027-01-02: `.edata` at RVA `0x3000`, export `helper` at RVA `0x1006`, zero labels). Stripped external DLLs share the gap.
- **Alternatives compared**: read CodeView `.debug$S` `S_LABEL32` from `tatum-link -g` PE images (different symbol model, debug-only, deferred); reuse the linker export parser in `src/link/link_import.c`/`link_export.c` (layering dependency; `ADR-0305` D2 keeps the symbol reader self-contained); synthesize names for ordinal-only exports (names not present in the image, diverges from `dumpbin /exports`); shell out to `objdump`/`dumpbin` (INV-05/INV-08); read the PE import table (undefined references, not definitions); add `DS` diagnostics for malformed export directories (optional metadata, fail-soft rule of `ADR-0305` D4).
- **Conclusion and rationale**: in `src/disasm_symbols.c`, after the COFF symbol-table reader, add `collect_pe_exports()` for PE32/PE32+ only: read data directory 0 (`0x10b`: optional header + 96, `0x20b`: + 112), translate RVAs through the section table (`VirtualSize`/`VirtualAddress`/`SizeOfRawData`/`PointerToRawData`, raw-data and file bounds checked), iterate `NumberOfNames` entries (`AddressOfNames` → `AddressOfNameOrdinals` index → `AddressOfFunctions`), keep named exports whose `image_base + function_rva` passes `va_in_code`, skip forwarders (`function_rva` inside the export directory range) and ordinal-only exports, reuse `name_ok`/`push_symbol`/`DISASM_SYM_MAX_COUNT`, and merge with COFF symbol-table labels through the existing global sort + `(va, name)` dedup. No new CLI option, diagnostic code, or default-output change. Implemented by `TC-523` (2027-01-02).
- **Positive example (DLL named exports as label rows)**:

```sh
tatum -f win64 -o lib.obj lib.asm
tatum-link -shared --export addone -o lib.dll lib.obj
tatum --disasm --disasm-symbols --color=never lib.dll
```

```text
0000000140001000  addone:
0000000140001000  8D 41 01                lea eax, dword [rcx+0x1]
0000000140001003  C3                      ret
```

- **Negative example (forbidden behaviour)**:

```text
"tatum --disasm-symbols reads the export directory only when no COFF symbols"  # WRONG: union + dedup
"ordinal-only exports are labelled ord_2"                                        # WRONG: no synthetic names
"a forwarder RVA inside .edata becomes a code label"                             # WRONG: filtered
```

```c
/* Forbidden: using an RVA as a file offset (must translate through section table) */
uint32_t fn = rd32(buf + function_rva);  /* WRONG: RVA is not a file offset */
```

- **Close-out backfill**: implemented in `src/disasm_symbols.c` (`pe_rva_to_off()` + `collect_pe_exports()`, invoked from the `DISASM_CONTAINER_PE` branch after `collect_coff()`, plus the header comment); `tests/disasm/symbol_labels.py` gains the PE32+/PE32 DLL export cases, aliased exports and corrupt export-directory fail-soft case; `tests/test-cases.cmake` and `docs/test-cases.md` are synced. No new diagnostic codes or call sites (`docs/diagnostics.md` unchanged). Regression is `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*`, `unit_disasm`, `test_lang_disasm` in Debug and Release.

### 7.8 PE CodeView `S_LABEL32` symbol labels — `ADR-0309`

- **Background and problem**: `ADR-0308` §3 deferred CodeView `.debug$S` `S_LABEL32` labels and §7 registered them as a review trigger. `tatum -f win64 -g` writes `.debug$S` (CodeView 8 signature `4` plus `f3` STRTAB / `f4` FILECHKMS / `f2` LINES / `f1` SYMBOLS subsections, with `S_LABEL32` records holding SECREL offset, 1-based SECTION and a NUL-terminated name) and `tatum-link -g` keeps the section as read-only discardable data (`ADR-0282` D7), applying its SECREL/SECTION relocations. Verified 2027-01-02 on `tatum -f win64 -g` + `tatum-link -g -e _start`: the PE32+ image has `.text` at RVA `0x1000` (section 1), `.debug$S` at RVA `0x2000` size `0xdc` with `S_LABEL32` `_start` (offset 0) and `helper` (offset `0xb`), and zero `PointerToSymbolTable`/`NumberOfSymbols` with no export directory; `tatum --disasm --disasm-symbols` printed no label rows.
- **Alternatives compared**: keep deferring (`tatum-link -g` images are then the only self-linked PE artifact whose function names show nowhere); have the linker fabricate a COFF symbol table (breaks `ADR-0282` D7 bytes and invents symbols); decode COFF object `.debug$S` (the 18-byte symbol table already supplies the same labels); decode `S_GDATA32`/`S_LDATA32` data labels (`va_in_code` filters them); reuse `src/codeview.c` (writer-only helpers, keeps a dependency on the assembler); shell out to `llvm-pdbutil`/`dumpbin`/`objdump` (INV-05/INV-08); add `DS` diagnostics for malformed `.debug$S` (optional debug metadata must stay fail-soft); read `.debug$T`/PDB types (no code addresses).
- **Conclusion and rationale**: in `src/disasm_symbols.c`, after `collect_coff()` and `collect_pe_exports()`, add `collect_pe_codeview()` for PE32/PE32+ only: scan the section table for an 8-byte `.debug$S` name, read raw data clamped to `min(VirtualSize, SizeOfRawData)`, require signature `4`, walk 4-byte aligned subsections `{kind, size}` and only the `0xf1` SYMBOLS payload, walk records `{len:u16, kind:u16, payload}` with total `len + 2` and only `S_LABEL32`
(`0x1105`: `offset:u32` SECREL, `segment:u16` 1-based SECTION, `flags:u8`, name at record
offset 11 — the canonical NASM/LLVM order; `BUG-092` fixed the writer's former flags-first
`u32` order), compute `image_base + section[segment-1].VirtualAddress + offset` with the optional-header magic rules shared via `pe_opt_image_base()`, validate the name with `name_ok`, keep only VAs passing `va_in_code`, reuse `push_symbol`/`DISASM_SYM_MAX_COUNT`, and merge with other sources through the existing global sort + `(va, name)` dedup. No new CLI option, diagnostic code, or default-output change. Implemented by `TC-524` (2027-01-02).
- **Positive example (`-g` PE executable shows CodeView labels)**:

```sh
tatum -f win64 -g -o g.obj g.asm
tatum-link -g -e _start -o g.exe g.obj
tatum --disasm --disasm-symbols --color=never g.exe
```

```text
0000000140001000  _start:
0000000140001000  B8 01 00 00 00           mov eax, 0x1
0000000140001005  E8 01 00 00 00           call 0x14000100b
000000014000100a  C3                       ret
000000014000100b  helper:
000000014000100b  B8 02 00 00 00           mov eax, 0x2
0000000140001010  C3                       ret
```

- **Negative example (forbidden behaviour)**:

```text
"a -g PE image needs a COFF symbol table to show labels"  # WRONG: S_LABEL32 is the source
"S_LABEL32 offset is a file offset"                       # WRONG: SECREL is section-relative
"segment is a 0-based section index"                      # WRONG: SECTION is 1-based
"malformed .debug$S adds a DS diagnostic"                 # WRONG: fail-soft, no new code
```

```c
/* Forbidden: dereferencing a CodeView record past its payload */
const unsigned char *name = payload + len;  /* WRONG: len is attacker-controlled */
```

- **Close-out backfill**: implemented in `src/disasm_symbols.c` (`pe_opt_image_base()` shared by both PE collectors, `collect_cv_symbols()` and `collect_pe_codeview()` invoked from the `DISASM_CONTAINER_PE` branch after `collect_pe_exports()`); `tests/disasm/symbol_labels.py` gains `pe_section()`/`codeview_symbols_offset()` and `check_pe_codeview_labels()` (single `-g` PE executable, no-`.debug$S` control, bad signature and truncated record fail-soft); `tests/test-cases.cmake` and `docs/test-cases.md` are synced. No new diagnostic codes or call sites (`docs/diagnostics.md` unchanged). Regression is `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*`, `unit_disasm`, `test_lang_disasm` in Debug and Release. The multi-object limitation was resolved by `TC-525` (`src/link/link_codeview.c` merges each kept debug section into one conforming stream before layout, `BUG-091` `Fixed`). The `S_LABEL32` layout limitation was resolved by `TC-526`: the writer (`src/codeview.c`) emits the canonical order (`offset`, `segment`, `flags(u8)`, name at record offset 11) and the decoder reads the same layout, so NASM 3.02-produced `.debug$S` records yield label rows too (`BUG-092` `Fixed`).

### 7.9 `tatum --explain` CLI encoding anatomy and CPU gate — `ADR-0310`

- **Background and problem**: the byte-level encoding anatomy is already computed by the disassembler (`lang_disasm_one_anatomy()`, span kinds legacy/REX/REX2/VEX/EVEX/XOP/opcode/ModRM/SIB/disp/imm, shipped by `ADR-0284` D2 / `TC-477`) and CPU capability data is in place (128-bit `CpuFeat` mask, `ADR-0125`; 115 `cpus.dat` ISA keys; CPU-profile gating, `TC-478`), but none of it is reachable from the `tatum` CLI — it is library-only via `tatum_embed`. A developer who wants to know why an instruction encodes to its bytes, or which ISA it requires, must write a C program or eyeball `--disasm` output.
- **Alternatives compared**: subcommand style `tatum explain` (the CLI contract `INV-07` is option-based; a subcommand paradigm is a larger shift interacting with unique-prefix matching); render anatomy from encoder internals (duplicates the encode→field mapping; the decoder is the round-trip criterion, see `DS004`); a standalone `tatum-explain` executable (new CMake target and install surface for a mode that shares theme/diag/option plumbing); extending `LangDisasmInsn` with a `CpuFeat` field (re-auditing every existing caller vs a separate out-parameter); file/stdin input (that is the aggregate `tatum audit` slice, own ADR); fail-soft decode like `--disasm` (interactive anatomy with silent fallback prints a wrong report).
- **Conclusion and rationale**: two additive options, `--explain "<text>"` (inline one-instruction assembly, in-memory assembled through the existing pipeline internals with the active `--syntax`; bits from an optional `bits` line, default 16) and `--explain-bytes "<hex>"` (hex tokens, decoded with `--disasm-bits`), mutually exclusive and exclusive with all other output modes. Both converge on one decode-then-render path in a new `src/explain_cmd.c`: decode via the public disassembler API plus a new `lang_disasm_one_gate()` entry (anatomy + `CpuFeat` gate out-param read through the existing `form_def`/`INSN_DEFS` path, no matching-logic change), and render one pinned text block (`text:/bits:/length:/fields:/operands:/cpu:`) Golden-locked per ADR-0310 D3. Bytes-mode decode failure is a strict error, not fail-soft. New `CL` diagnostics cover usage and input failures; text-mode assembly errors reuse existing `AS`/`EX` codes with the pseudo-location `<explain>`. Follow-up slices (shorter encodings, `--lint`, `tatum audit`, JSON output) stay out of scope per ADR-0310 §7. To be implemented by `TC-527`.
- **Positive example (EVEX anatomy with CPU gate)**:

```sh
tatum --disasm-bits 64 --explain "vfmadd231ps zmm2 {k1}{z}, zmm1, [rax+rcx*4+64]{1to16}"
```

```text
text:     vfmadd231ps zmm2{k1}{z}, zmm1, dword [rax+rcx*4+0x40]{1to16}
bits:     64
length:   8 bytes (62 F2 75 D9 B8 54 88 10)
fields:
  evex    @0..3   62 F2 75 D9   P0=F2(R=0 X=0 B=0 R4=0 m=2) P1=75(W=0 v=1 pp=66) P2=D9(z=1 LL=2 b=1 v3=0 k=1)
  opcode  @4      B8            vfmadd231ps, map 0F38, W0
  modrm   @5      54            mod=01 reg=010 rm=100(SIB)
  sib     @6      88            scale=10 index=001 base=000
  disp8   @7      10            0x10 x4 = +0x40
cpu:      AVX-512F, FMA
```

- **Negative example (forbidden behaviour)**:

```text
"explain assembles with --disasm-bits"            # WRONG: text mode follows the assembler
                                                  # bits directive/default; --disasm-bits only
                                                  # applies to --explain-bytes decoding
"explain falls back to '?' rows on garbage"       # WRONG: bytes-mode decode failure is an error
"explain changes --disasm output"                 # WRONG: additive option only
```

- **Close-out backfill**: implemented in `src/explain_cmd.c` (driver: hex parse, in-memory assembly via `tatum_embed_assemble` with `input_name=<explain>`, decode via the new `lang_disasm_one_gate()` in `src/lang_disasm.c`, pinned render block) with `tatum` linking `tatum_embed` (src/CMakeLists.txt); `src/cli_args.c` option specs/usage/validation (CL006 conflicts, `no input file` exempted for explain in `src/cli_config.c`), `src/cli_run.c` dispatch after config merge; `src/lang_cpu_tables.c` gains `cpu_feat_name_at()`. New diagnostics `CL026`-`CL029` (`docs/diagnostics.md` regenerated: 629 codes / 1916 call sites). Text-mode assembly diagnostics reuse `AS`/`EX` codes with the `<explain>` location. Regression is `explain_e2e` (`tests/cli/explain_e2e.py`, 350th CTest case), `golden_disasm_*`, `container_formats_e2e`, `disasm_symbols_e2e`, `debug_passthrough_e2e`, `unit_disasm`, `test_lang_disasm` in Debug and Release. Measured truths pinned in the example: the EVEX probe assembles to 8 bytes with disp8xN compression (`0x10 x4 = +0x40`) and the gate union is `AVX-512F, FMA` (def-level `fma` | form-level `avx512f`); feat display names come from `CPU_FEAT_NAMES` (`AVX`, `XOP`), not `cpus.dat` keys.

### 7.10 `--report-isa` CLI minimum-ISA audit report — `ADR-0311`

- **Background and problem**: the assembler gates every instruction against the enabled CPU profile with the mask `f->feat | d->feat` at the encoder's data-row win point (`lang_asm_encode.c`), and the capability data is in place (128-bit `CpuFeat` mask `ADR-0125`, 115 `cpus.dat` `[isa]` keys with parent closure, `[cpu]` model closures in `lang_cpu_tables.h`). But the gate answers "is this allowed by the declared `cpu` directive", not "what does the whole file actually require": a developer shipping to older machines has no CLI way to learn that a file is 99% SSE2 with one AVX2 outlier at line 412 that will `#UD` on the target. The per-instruction slice `ADR-0310` §7 explicitly names the aggregate report as its follow-up.
- **Alternatives compared**: subcommand style `tatum audit` (same rejection as `ADR-0310` — the `INV-07` CLI contract is option-based); audit by decoding the assembler's own bytes via `lang_disasm_one_gate()` (loses source-line attribution, alignment padding decodes as pseudo-instructions, decoder gate is zero for hand-written families — the encoder's win point carries exactly the gate the assembler enforces, `INV-01`); collecting through the embedding API (`tatum_embed`, an `ADR-0281`-licensed public surface, for a single-file CLI use case); binary (`.obj`/linked) audit in the same slice (needs object symbolization and a padding policy — own slice/ADR); non-zero exit code on violations (CI-gating semantics without a machine-readable report are premature); attributing ISA keys to hand-written families (no data rows — hardcoding in C violates `ADR-0001`).
- **Conclusion and rationale**: one additive report-only mode `--report-isa` (no output file; `-o` rejected) plus a companion `--target-cpu <name>` valid only with it. A nullable audit collector hangs off the `Asm` context; at the data-row win point a successfully encoded emitting statement records `{CpuFeat gate, mnemonic, line, col}`; hand-written families are counted into a separate no-data-row bucket with mnemonic + position and no ISA keys (the undecided-bucket rule). Aggregation renders a Golden-pinned text block: gated/no-data-row counts, ISA union as `CPU_FEAT_NAMES` display names, subset-minimal covering `[cpu]` profiles (pure superset query over the generated closures), and — with a target — violations in source order. Exit code 0 on any report; assembly failures keep existing `AS`/`EX`/`PA` diagnostics and rc 2. New `CL` diagnostics cover usage failures. To be implemented by `TC-531`.
- **Positive example (mixed SSE2/AVX2 file against a core2 target)**:

```sh
tatum --report-isa --target-cpu core2 app.asm
```

```text
source:      app.asm
statements:  412 gated, 3 no-data-row
isa:         SSE2, AVX2
min-profile: haswell, zen+
target:      core2 (2 violations)
violation:   line 412: vpbroadcastd ymm0, xmm0 — requires AVX2
violation:   line 905: sha1msg1 xmm0, xmm1 — requires SHA
```

- **Negative example (forbidden behaviour)**:

```text
"audit writes the output file and prints the report"     # WRONG: report-only mode
"violation lines change the exit code"                   # WRONG: rc 0 on any report
"min-profile lists every covering model"                 # WRONG: subset-minimal only
"string instructions appear in the isa: union"           # WRONG: no-data-row bucket
```

- **Close-out backfill**: implemented in `src/isa_audit.c` (collector, aggregation: ISA union over `f->feat | d->feat`, superset query over generated `cpus.dat` model closures via new `cpu_model_count()`/`cpu_model_at()` from `tools/gen_cpu_tables.py`, subset-minimal filter keeping one representative per distinct closure sorted by name, pinned report block) plus `src/isa_audit_cmd.c` (CLI driver mirroring the embed in-memory pipeline: read input, optional preproc pass, `lang_run_image_opts` with trailing nullable `IsaAuditCollector *audit`, report-only stdout). Encoder hook: `Asm.audit` is NULL in every existing path; pass 2 attaches the collector right before the definitive encode round (`src/lang_asm.c`), `encode_insn()` wraps begin/commit per statement and `enc_insn_db()`'s `emit_insn_form` win point records the gate union, hand-written families land in the no-data-row bucket. CLI wiring in `src/cli_args.c`/`src/cli_run.c`/`src/cli_internal.h` (CL006 conflicts, CL011 missing arg). New diagnostics `CL030` (`--target-cpu` without `--report-isa`) and `CL031` (unknown `--target-cpu` name); `docs/diagnostics.md` regenerated (631 codes / 1925 call sites, 100% coverage). Regression is `audit_e2e` (`tests/cli/audit_e2e.py`, CTest #49: Golden success blocks, violation rows for `--target-cpu core2`, determinism, assemble-mode byte identity, all negative `CL` paths, `--help` listing); measured truths: gated vs no-data-row counts for the probe file (3/1), `isa:` union `SSE, AVX2` reducing to `min-profile: haswell`, SHA carried only by zen4 in `cpus.dat`. Full Debug/Release ctest on the local macOS host: 350 cases, 346 pass, 4 pre-existing NASM version failures (confirmed identical on a clean tree).

### 7.11 Toolchain version identity — `ADR-0312`

- **Background and problem**: every user-facing binary (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`) printed the hardcoded `0.1.0` from a CMake compile definition (plus five fallback `#define TATUM_VERSION "0.1.0"` literals), so a copied binary or CI log could not be traced to a source revision. `matum` landed the tri-repo contract first (`matum` `ADR-0082` / `TC-0366`) and asked this repo to adopt it; the owner directed copying the implemented mechanism directly.
- **Alternatives compared**: keeping hardcoded literals with manual per-commit bumps (no provenance, merge conflicts); embedding a build timestamp or hostname (non-deterministic, breaks `INV-08`); calling `git` at runtime from the binaries (runtime dependency and environment dependence, violates `INV-05`); the chosen build-time stamp via `tools/version.py` → generated header (deterministic per commit + tree state, no runtime dependency).
- **Conclusion and rationale**: `<tool> <X.Y.Z>[+g<rev12>][.dirty]` on one stdout line for `-V`/`--version` (exit 0, empty stderr), and `--help` starts with the same identity line. `tools/version.py` reads the version from `CMakeLists.txt`, takes `rev12` from `git rev-parse HEAD` (12 lowercase hex, truncated by our code), `.dirty` from non-empty `git status --porcelain` (only when a revision exists). CMake generates `${CMAKE_BINARY_DIR}/generated/tatum_version.h` at configure time and `tools/build.py` refreshes it before every build (write-only-if-changed); `src/version.c` is the single formatter in `tatum_util`. `--check` aligns `CMakeLists.txt` and `CHANGELOG.md` and HEAD tag `vX.Y.Z`, and is wired into `tools/build.py` `DOC_GATES` (10 gates).
- **Positive example (clean vs dirty worktree, and a second tool)**:

```sh
$ build/release/bin/tatum --version
tatum 0.1.0+g615371ce6e91

$ build/release/bin/tatum --version   # after touching a tracked file and rebuilding
tatum 0.1.0+g615371ce6e91.dirty

$ build/release/bin/tatum-dbg --version
tatum-dbg 0.1.0+g615371ce6e91
```

- **Negative example (forbidden forms)**:

```text
tatum 0.1.0                       # WRONG: git builds must carry +g<rev12>
tatum 0.1.0-dirty                 # WRONG: suffix is +g<rev12>.dirty
tatum 0.1.0+gABCDEF012345         # WRONG: rev12 is lowercase hex
tatum-link 0.1.0                  # WRONG: identity carries the tool's own name
```

- **Close-out backfill**: implemented in `tools/version.py` (`--header`/`--check`/`--print`), `CMakeLists.txt` (configure-time header generation), `src/CMakeLists.txt` (`version.c` in `tatum_util`, generated include dir, object dependency, removed five per-target `TATUM_VERSION` definitions), `src/version.c`/`src/version.h` (formatter), and the five entry files (`src/cli_args.c`, `src/dbg.c`, `src/link/link_main.c`, `src/ar/ar_main.c`, `src/nm/nm_main.c`); `tools/build.py` refreshes the header before each build and runs the `version --check` gate. Regression is `version_e2e` (`tests/cli/version_e2e.py`), plus `golden_cli_version` and `unit_tests_dbg` (identity has no whitespace, so existing regexes stay valid). No new diagnostics. Measured: `--version` prints `tatum 0.1.0+g615371ce6e91.dirty` on a dirty release tree; `version.py --check` prints `OK version CMakeLists.txt=0.1.0 CHANGELOG.md=0.1.0 tag=none`.

### 7.12 `tatum-objdump` and `tatum-objcopy` object tools — `ADR-0314`

- **Background and problem**: the toolchain emits ELF32/ELF64, PE/COFF, Mach-O 32/64, OMF and flat binaries and can already decode containers (`ADR-0304`/`ADR-0305`), list symbols (`tatum-nm`) and list archive members (`tatum-ar t`), but nothing shows section headers, relocations, program/file headers or a section hex dump, and nothing rewrites an object (flat-binary conversion, section and symbol selection, stripping, entry/address edits). Every reader in the tree is lossy by design — `link_elf.c`/`link_macho.c` canonicalise section names, order and flags into `LinkImage`, `disasm_container.c` keeps only executable sections, `tatum-nm` keeps only symbol rows — so reusing an existing reader cannot preserve what an object-rewriting tool must write back.
- **Alternatives compared**: extend `tatum` with `--objdump`/`--objcopy` modes (rejected: different input class, and `tatum`'s option table is the assembler's public `INV-07` contract); reuse `LinkImage` as the rewrite model (rejected: lossy by construction); extend `LangObj` and reuse `lang_obj_*` emitters (rejected for this decision: puts raw-passthrough branches into byte-golden assembler paths, and still lacks program headers, `sh_link`/`sh_info`/`entsize`, note/debug passthrough and arbitrary symbol tables — kept as a review trigger); byte-level in-place table surgery (rejected: every offset shifts after a section add or strip); cross-format object conversion (rejected: needs relocation/symbol/flag translation semantics the charter excludes).
- **Conclusion and rationale**: two standalone option-based executables plus one lossless `Tobj` model in a new leaf subsystem `src/objtools/` (loaders never canonicalise; unknown payloads are carried verbatim with their relocations). `tatum-objdump` is read-only and reuses the shared decoder path (`disasm_container_probe` + `lang_disasm_one` + `lang_disasm_print_row`), so `INV-03` holds and objdump output cannot drift from `tatum --disasm`. `tatum-objcopy` same-format copies must be byte-identical for files this toolchain emits (canonical round-trip invariant), and any construct it cannot reproduce must be preserved verbatim or fail with a diagnostic — never silently dropped. New diagnostic prefixes `OD`/`OC`; exit codes `0`/`1`/`2` per the toolchain contract.
- **Positive example (inspect, and convert an object to flat binary and back)**:

```sh
tatum-objdump -h -t -r build/sample.o
tatum-objcopy -O binary --only-section=.text app.elf64 app.bin
```

```text
build/sample.o:     file format elf64-x86-64
Idx Name          Size     VMA              File off  Algn  Flags
  0 .text         0000002b 0000000000000000 00000040  2**4  AX
SYMBOL TABLE:
0000000000000000 g     F .text  0000002b _start
RELOCATION RECORDS FOR [.text]:
OFFSET           TYPE              VALUE
0000000000000004 R_X86_64_PC32     msg-0x0000000000000004
```

- **Negative example (forbidden behaviour)**:

```text
tatum-objcopy -I elf64 -O win64 a.o b.obj   # WRONG: cross-format conversion is out of scope (OC002)
tatum-objdump -C a.o                        # WRONG: no demangling; operands stay numeric
tatum-objdump -d a.o -o dump.txt            # WRONG: objdump is read-only, writes nothing
tatum-objcopy a.o b.o && cmp a.o b.o        # must be identical; a difference is a defect, not a Golden update
```

- **Close-out backfill**: pending — filled in when `TC-537`…`TC-542` close (measured parse/emit paths, diagnostics added, regression scripts, and which constructs are preserved verbatim).

### 7.13 PE `-g/--emit-symtab` with `-l` DLL imports — `ADR-0315`

- **Background and problem**: `ADR-0307` D1 kept `-g` combined with `-l` rejected (`LK009`, exit `2`) for ELF and PE output. Downstream `matum` links `-g`-assembled `win64` COFF objects against `-l kernel32`, so forwarding `-g` to `tatum-link` on Windows failed immediately with `LK009`. Code inspection showed `link_coff.c` (`coff_kept_debug()` / `link_cv_chunk_add()`), `link_codeview.c`, `link_import.c`, and `link_pe.c` (`build_order()` already orders `.idata` before `.debug$S`/`.debug$T`) have no structural coupling.
- **Alternatives compared**: keeping `ADR-0307` D1 status quo (blocks `matum` Windows `-g` forwarding without any structural blocker); widening simultaneously to dynamic ELF `-g` (different `.dynsym`/`.symtab` model requiring its own ADR); special-casing `-l kernel32` (fragile); synthesizing COFF symbol tables or `IMAGE_DIRECTORY_ENTRY_DEBUG` (out of scope).
- **Conclusion and rationale**: widen `src/link/link_main.c:860-863` from `fmt != FMT_MACHO` to `fmt != FMT_MACHO && fmt != FMT_COFF` and narrow the remaining `LK009` message to `--emit-symtab is only valid for static ELF output`. Default non-`-g` output and existing static `-g` output stay byte-identical; dynamic ELF, OMF, `--target=kex`, `-T`/`--script`, and `--oformat=binary` stay rejected with `LK009`. Implemented by `TC-538` (2027-01-02).
- **Positive example (PE32+ executable with `-l kernel32` and CodeView passthrough)**:

```sh
tatum -g -f win64 -o dbg.obj dbg.asm
tatum-link -g --image-base 0x400000 -e _start --subsystem console -o dbg.exe dbg.obj -l kernel32
tatum --disasm --disasm-symbols --color=never dbg.exe
```

- **Negative example (dynamic ELF stays rejected)**:

```sh
tatum-link -g -l c -o app.elf app.o   # LK009, exit 2: only valid for static ELF output
```

- **Close-out backfill**: implemented in `src/link/link_main.c:860-863`; regression in `tests/link/debug_passthrough_e2e.py` (`check_pe_dyn`, Debug & Release both `PASS`, Windows runtime exit `42`); no new diagnostic codes.

### 7.14 Headless C11 embedding API Phase 16 (`FSGSBASE` & 64-bit `FS`/`GS` bases) — `ADR-0316`

- **Background and problem**: `ADR-0298` aligned `CPUID.(EAX=07H,ECX=0):EBX[0]` with `CPU_FEAT_FSGSBASE` for `cpu excavator` and `cpu fsgsbase` while deferring execution of `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`). `ExecCpu` also lacked `fs_base`/`gs_base` registers and 64-bit `0x64`/`0x65` (`FS:`/`GS:`) segment-override prefixes, blocking TLS/per-CPU snippets in `tatum-embed` consumers.
- **Alternatives compared**: keeping `fs_base`/`gs_base` internal-only (blocks state-snapshot inspection and time-travel debugging); adding separate `get/set_fs_base` functions (duplicates atomic snapshot logic); extending `0x64`/`0x65` to 32-bit mode (no GDT/LDT descriptor bases in `ExecCpu`); omitting `0x64`/`0x65` overrides (makes `WRFSBASE`/`WRGSBASE` unusable for memory addressing).
- **Conclusion and rationale**: add `fs_base`/`gs_base` to `ExecCpu` and append them to the `struct_size`-versioned `TatumEmbedCpuState` (preserving binary compatibility with older callers), dispatch `F3 0F AE /0..3` in 64-bit mode gated on `CPU_FEAT_FSGSBASE`, and apply `0x64`/`0x65` overrides in 64-bit mode (`decode_modrm` and `A0..A3` `moffs`). Implemented by `TC-546` (2027-01-02).
- **Positive example (64-bit `WRFSBASE` + `FS:` override on `excavator`)**:

```nasm
bits 64
wrfsbase rax          ; F3 48 0F AE D0: fs_base = rax
mov [fs:8], rbx       ; 64 48 89 1C 25 08 00 00 00: store at fs_base + 8
rdfsbase rcx          ; F3 48 0F AE C1: rcx = fs_base
```

- **Negative example (profile without `fsgsbase` or non-64-bit mode)**:

```nasm
bits 64
cpu sandybridge
rdfsbase rax          ; EXEC_ERR_UD (no CPU_FEAT_FSGSBASE)
bits 32
rdfsbase eax          ; EXEC_ERR_UNSUPPORTED (64-bit only)
```

- **Close-out backfill**: implemented in `include/tatum/tatum_embed.h`, `src/exec.{h,c}`, and `src/tatum_embed.c`; unit tests in `tests/unit/test_exec.c` (`phase16_*`, 6439 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase16_public_contract`, 1505 checks); no new diagnostic codes or CLI options.

### 7.15 Headless C11 embedding API Phase 17 (indirect `CALL`/`JMP`, `PUSH`/`POP r/m`, `MOVSXD`) — `ADR-0317`

- **Background and problem**: After `ADR-0316` (Phase 16), `ExecCpu` still lacked five ubiquitous integer/control-flow/stack encodings: `FF /2` (`CALL r/m`), `FF /4` (`JMP r/m`), `FF /6` (`PUSH r/m`), `8F /0` (`POP r/m`), and 64-bit `0x63` (`MOVSXD`), blocking function pointers, jump tables, direct memory stack operations, and signed 32-to-64-bit index extensions.
- **Alternatives compared**: bundling far `CALL`/`JMP`/`RET` (`FF /3`, `FF /5`, `EA`, `9A`, `CB`, `CA`) — rejected because segmented `CS` updates belong in a separate ADR; single-decode `8F /0` before incrementing `SP` — rejected because it violates Intel SDM Vol. 2 `POP` semantics for `pop [rsp]`; bundling `0x67` address-size override — rejected because it cross-cuts ModRM, string ops, `LOOP*`, and `XLAT`.
- **Conclusion and rationale**: extend `case 0xFF` (only for `op == 0xFF`, keeping `FE` at `/0..1`) with `/2`, `/4`, `/6` reading target/source before updating `SP`; add `case 0x8F` (`/0` only) with ModRM-length validation first, `SP` increment before writeback, and memory-operand re-decode; add `case 0x63` (`MOVSXD`, 64-bit mode only) covering `REX.W=1`, default `r32, r/m32`, and `66` `r16, r/m16`. Reject `LOCK` (`F0`) on all five opcodes and keep `FF /3 /5 /7`, `8F /1..7`, and 16/32-bit `0x63` as `EXEC_ERR_UNSUPPORTED`. Implemented by `TC-547` (2027-01-02).
- **Positive example (64-bit indirect call/jump, memory stack, and `MOVSXD`)**:

```nasm
bits 64
call rax              ; FF D0: push next RIP, jump to rax
jmp qword [rsi*8+rbx] ; FF 24 F3: jump to target read from table
push qword [rbp-8]    ; FF 75 F8: push memory operand (reads before SP -= 8)
pop qword [rsp]       ; 8F 04 24: pop value, SP += 8, then store at [new RSP]
movsxd rax, ecx       ; 48 63 C1: sign-extend ecx to 64-bit rax
```

- **Negative example (far indirect, `LOCK`, or 32-bit `ARPL`)**:

```nasm
bits 64
call far [rax]        ; FF /3 -> EXEC_ERR_UNSUPPORTED
lock push qword [rbx] ; F0 FF /6 -> EXEC_ERR_UNSUPPORTED
bits 32
arpl ax, bx           ; 63 -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase17_*`, 6558 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase17_public_contract`, 1526 checks); no new diagnostic codes or CLI options.

### 7.16 Headless C11 embedding API Phase 18 (`0x67` address-size override prefix) — `ADR-0318`

- **Background and problem**: `ExecCpu` unconditionally rejected `0x67` in 32/64-bit modes and ignored it in 16-bit mode, blocking 32-bit ModRM/SIB addressing in 64-bit mode, `a16` ModRM/looping in 32-bit mode, and `a32` real-mode addressing stubs.
- **Alternatives compared**: supporting `0x67` only in 64-bit mode — rejected because `a16`/`a32` share the same `StepMode.addr_w` refactor; unreal-mode >64 KiB offsets in segmented 16-bit mode — rejected because real-mode segment limits are 64 KiB; toggling `addr_w` on repeated `0x67` — rejected because Intel SDM Vol. 2 §2.1.1 specifies prefix idempotency.
- **Conclusion and rationale**: add `StepMode.addr_w` (default `2`/`4`/`8`) and `op67` with idempotent `0x67` override (`16→4` gated on `CPU_FEAT_I386`, `32→2`, `64→4`), dispatch `decode_modrm` on `md->addr_w == 2`, keep EIP-relative addressing and post-truncation `FS:`/`GS:` bases in 64-bit mode, enforce the 64 KiB segment limit for `addr_w == 4` in segmented 16-bit mode, and switch `moffs`, `exec_string`, `XLAT`, `LOOPcc`, and `JCXZ`/`JECXZ`/`JRCXZ` to `addr_w`. Implemented by `TC-548` (2027-01-02).
- **Positive example (`0x67` across 64/32/16-bit modes)**:

```nasm
bits 64
mov eax, [ebx+ecx*4+8]  ; 67 8B 44 8B 08: 32-bit EA zero-extended to 64 bits
a32 jecxz .done         ; 67 E3 xx: tests ECX (not RCX)
a32 loop .again         ; 67 E2 xx: decrements ECX (zero-extends to RCX)
bits 32
a16 mov eax, [bx+si]    ; 67 8B 00: 16-bit ModRM EA
```

- **Negative example (16-bit `0x67` on `i8086`/`i286`)**:

```nasm
bits 16                 ; profile = i8086 / i286 (no i386)
a32 mov ax, [ebx]       ; 67 8B 03 -> EXEC_ERR_UD (or real-mode vector 6)
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase18_addr67_*`, 6621 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase18_public_contract`, 1540 checks); no new diagnostic codes or CLI options.

### 7.17 Headless C11 embedding API Phase 19 (real-mode far `CALL`/`JMP`/`RET`) — `ADR-0319`

- **Background and problem**: After `ADR-0317`/`ADR-0318`, `ExecCpu` still rejected real-mode far control flow (`9A`, `EA`, `FF /3`, `FF /5`, `CB`, `CA`), blocking cross-segment calls, jumps, and returns in segmented 16-bit bootloaders and DOS/BIOS stubs.
- **Alternatives compared**: allowing far ops in flat 16-bit mode — rejected because flat mode ignores `CS` for fetch; modeling protected-mode descriptors/call gates — rejected as a §1.2 non-goal; bundling `0x66` `m16:32` far ops — rejected as out of scope for real-mode 16:16 control flow.
- **Conclusion and rationale**: accept `9A`/`EA`/`FF /3`/`FF /5`/`CB`/`CA` only when `c->segmented && md.bits == 16`, pushing old `CS` then return `IP` on the `SS` stack for far calls, rejecting `mod == 3` and `LOCK` on `FF /3` and `FF /5`, enforcing the 64 KiB segment limit for `addr_w == 4`, and keeping flat 16-bit, 32-bit, and 64-bit modes at `EXEC_ERR_UNSUPPORTED`. Implemented by `TC-549` (2027-01-02).
- **Positive example (segmented 16-bit real mode)**:

```nasm
bits 16
call 0x2000:0x0010      ; 9A 10 00 00 20: push CS, push IP, CS:IP = 2000:0010
jmp far [bx]            ; FF 2F: load off16/seg16 from DS:BX, jump
retf                    ; CB: pop IP, pop CS
```

- **Negative example (flat / 64-bit / register operand)**:

```nasm
bits 64
retf                    ; CB -> EXEC_ERR_UNSUPPORTED
bits 16                 ; segmented = 0 (flat mode)
jmp 0x1000:0x0000       ; EA -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase19_far_*`, 6701 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase19_public_contract`, 1561 checks); no new diagnostic codes or CLI options.

### 7.18 Headless C11 embedding API Phase 20 (real-mode `LDS`/`LES` and `INS`/`OUTS`) — `ADR-0320`

- **Background and problem**: After `ADR-0319`, `ExecCpu` still rejected real-mode far pointer loads (`C5` `LDS`, 16-bit `C4` `LES`) and string port I/O (`6C..6F` `INS`/`OUTS`), which are common in bootloaders, DOS, and BIOS code.
- **Alternatives compared**: allowing `LDS`/`LES` in flat 16-bit mode — rejected because flat mode ignores `DS`/`ES` for data translation; skipping `i80186` gating on `INS`/`OUTS` — rejected because `INS`/`OUTS` were introduced on the 80186 (`ADR-0288`); bundling `LFS`/`LGS`/`LSS` (`0F B2/B4/B5`) — rejected because `FS`/`GS` selectors are not modeled in 16/32-bit modes.
- **Conclusion and rationale**: accept `C5`/`C4` only when `c->segmented && md.bits == 16` (routing 32/64-bit `C4` to the existing VEX3 decoder unchanged), and add `6C..6F` to the `md.rep != 0` allowlist gated on `CPU_FEAT_I80186` reusing `on_port_in`/`on_port_out`, `md.addr_w`, `EXEC_F_DF`, and `step_port_accesses`. To be implemented by `TC-550` (2027-01-02).
- **Positive example (segmented 16-bit real mode)**:

```nasm
bits 16
lds si, [bx]            ; C5 37: SI = [DS:BX], DS = [DS:BX+2]
les di, [bx]            ; C4 3F: DI = [DS:BX], ES = [DS:BX+2]
rep insb                ; F3 6C: read CX bytes from port DX to ES:DI
rep outsw               ; F3 6F: write CX words from DS:SI to port DX
```

- **Negative example (flat 16-bit / register operand / 32-bit `LDS`)**:

```nasm
bits 16                 ; segmented = 0 (flat mode)
lds si, [bx]            ; C5 -> EXEC_ERR_UNSUPPORTED
bits 16                 ; segmented = 1
les ax, bx              ; C4 with mod == 3 -> EXEC_ERR_UNSUPPORTED
bits 32
lds esi, [ebx]          ; C5 -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase20_lds_les`, `phase20_ins_outs`, 6766 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase20_public_contract`, 1585 checks); no new diagnostic codes or CLI options.

### 7.19 Headless C11 embedding API Phase 21 (8086 BCD/decimal adjust) — `ADR-0321`

- **Background and problem**: After `ADR-0320`, `ExecCpu` still rejected the six classic 8086 BCD/decimal adjust instructions (`DAA` `0x27`, `DAS` `0x2F`, `AAA` `0x37`, `AAS` `0x3F`, `AAM imm8` `0xD4 ib`, `AAD imm8` `0xD5 ib`).
- **Alternatives compared**: restricting `AAM`/`AAD` to `imm8 == 0x0A` — rejected because Intel SDM Vol. 2 specifies the general `imm8` base; permitting the opcodes in 64-bit mode — rejected because they are invalid (`#UD`) in 64-bit mode; bundling undocumented `SALC` (`0xD6`) — rejected as outside Intel SDM Vol. 2.
- **Conclusion and rationale**: implement exact Intel SDM Vol. 2 pseudocode in 16/32-bit modes only (`md.bits != 64`), rejecting 64-bit mode and `LOCK`/`REP`, preserving upper bits above `AL`/`AX`, and routing `AAM 0` through `raise_fault(c, 0, snap_ip, &ip, EXEC_ERR_DIVIDE)`. To be implemented by `TC-551` (2027-01-02).
- **Positive example (16/32-bit modes)**:

```nasm
bits 16
add al, 0x09
aaa                     ; 37: adjust ASCII sum
daa                     ; 27: adjust packed BCD sum
aam 10                  ; D4 0A: AH = AL / 10, AL = AL % 10
aad 10                  ; D5 0A: AL = (AL + AH * 10) & 0xFF, AH = 0
```

- **Negative example (64-bit mode)**:

```nasm
bits 64
daa                     ; 27 -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase21_daa_das`, `phase21_aaa_aas`, `phase21_aam_aad`, `phase21_bcd_rejections`, 6853 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase21_public_contract`, 1601 checks); no new diagnostic codes or CLI options.

### 7.20 Headless C11 embedding API Phase 22 (legacy 16/32-bit integer completion and real-mode `LSS`) — `ADR-0322`

- **Background and problem**: After `ADR-0321`, 233 of 256 single-byte opcodes were handled in `src/exec.c`; excluding prefixes, x87 escapes (`D8..DF`), and undocumented `SALC` (`D6`), only `0x62` (`BOUND`), `0x82` (group-1 `r/m8, imm8` alias), and `0xF1` (`INT1`/`ICEBP`) remained. Real-mode `LDS`/`LES` landed in Phase 20, leaving `LSS` (`0F B2`) missing for the existing `SS` segment slot.
- **Alternatives compared**: adding `EXEC_ERR_BOUND = 10` to `ExecResult`/`TatumEmbedExecResult` — rejected to keep the public enum and ABI surface unchanged (matching Phases 19–21); bundling `LFS`/`LGS` (`0F B4`/`0F B5`) — rejected because `ExecCpu.seg[4]` has no `FS`/`GS` 16-bit selector slots; bundling undocumented `SALC` (`0xD6`) — rejected as outside Intel SDM Vol. 2.
- **Conclusion and rationale**: implement `0x82` (sharing `0x80` and `LOCK` rules in 16/32-bit modes), `0x62` (`BOUND`, 16/32-bit, `i80186`-gated, `#BR` vector 5 in segmented 16-bit via `raise_fault`, `EXEC_ERR_UNSUPPORTED` in flat/32-bit), `0xF1` (`INT1`/`ICEBP` via `int_deliver(c, 1, &ip)`), and `0x0F B2` (`LSS`, segmented 16-bit only, `i386`-gated, loading `SS` slot 3). To be implemented by `TC-552` (2027-01-02).
- **Positive example (16/32-bit and segmented real mode)**:

```nasm
bits 16
db 0x82, 0xC0, 0x05     ; alias for add al, 5
bound ax, [bx]          ; 62 07: no-op when lower <= ax <= upper (signed)
db 0xF1                 ; INT1 -> trap hook vector 1 or real-mode IVT[1]
lss sp, [bx]            ; 0F B2 27: SP = [DS:BX], SS = [DS:BX+2]
```

- **Negative example (64-bit mode / register operand)**:

```nasm
bits 64
db 0x82, 0xC0, 0x05     ; 82 -> EXEC_ERR_UNSUPPORTED
db 0x62, 0x07           ; 62 -> EXEC_ERR_UNSUPPORTED
bits 16
lss sp, ax              ; register operand -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase22_group1_82`, `phase22_bound`, `phase22_int1`, `phase22_lss`, 6928 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase22_public_contract`, 1618 checks); no new diagnostic codes, `ExecResult` values, or CLI options.

### 7.21 Headless C11 embedding API Phase 23 (near `Jcc rel16`, `MOVNTI`, and `UD0`/`UD1`) — `ADR-0323`

- **Background and problem**: After `ADR-0322` (Phase 22), three small two-byte `0F` integer/control-flow gaps remained in `src/exec.c`: `0F 80..8F` was unconditionally rejected in 16-bit mode and fetched `rel32` under `66` in 32-bit mode; `0F C3` (`MOVNTI`) was missing; and `0F B9`/`0F FF` (`UD1`/`UD0`) were rejected as unsupported instead of raising `#UD`.
- **Alternatives compared**: requiring ModRM byte fetch on `UD0`/`UD1` — rejected because bare `0F B9`/`0F FF` are valid encodings in `tools/insns.dat` and Intel SDM Vol. 2 raises `#UD` without memory access; allowing `66` to select `rel16` on near `Jcc` in 64-bit mode — rejected per SDM; skipping `CPU_FEAT_SSE2` gating on `MOVNTI` — rejected to match SDM and `tools/insns.dat`.
- **Conclusion and rationale**: move `0F 80..8F` above the `md.bits == 16` rejection (`i386`-gated in 16-bit mode, fetching signed `rel16` masked to `0xFFFF` when `md.bits != 64 && md.width == 2`), add `0F C3` (`MOVNTI`, `sse2`-gated, memory-only, rejecting `0x66`/`LOCK`/`REP`), and route `0F B9`/`0F FF` (`UD1`/`UD0`, `i80186`-gated) through `raise_ud(c, snap_ip, &nip)`. To be implemented by `TC-553` (2027-01-02).
- **Positive example (16/64-bit modes)**:

```nasm
bits 16
jz near .target         ; 0F 84 xx xx: Jcc rel16 (i386-gated)
movnti [bx], eax        ; 0F C3 07: store EAX to [DS:BX] (SSE2)
ud1                     ; 0F B9: raises #UD
ud0                     ; 0F FF: raises #UD

bits 64
movnti [rdi], rax       ; 48 0F C3 07: store RAX to [RDI] (SSE2)
```

- **Negative example (`i8086` / register operand / `0x66` conflict / `LOCK`)**:

```nasm
bits 16
cpu 8086
jz near .target         ; 0F 84 xx xx -> EXEC_ERR_UD (no i386)

bits 32
movnti eax, ebx         ; 0F C3 C3 (mod == 3) -> EXEC_ERR_UNSUPPORTED
db 0x66, 0x0F, 0xC3, 0x03 ; mandatory-prefix conflict -> EXEC_ERR_UNSUPPORTED
lock movnti [ebx], eax  ; F0 0F C3 03 -> EXEC_ERR_UNSUPPORTED
```

- **Close-out backfill**: implemented in `src/exec.c`; unit tests in `tests/unit/test_exec.c` (`phase23_jcc_rel16`, `phase23_movnti`, `phase23_ud0_ud1`, 6990 checks) and `tests/unit/test_tatum_embed.c` (`cpu_phase23_public_contract`, 1634 checks); no new diagnostic codes, `ExecResult` values, or CLI options.

### 7.22 System-mode x86-64 emulation scope (M0–M5) and isolated PC device bus — `ADR-0324`

- **Background and problem**: After `ADR-0323` (Phase 23 / `TC-553`), `src/exec.c` reached 4,984 lines while `docs/design-execution-engine.md` §1.2 still excluded protected mode, paging, long-mode system state, and PC chipset devices. Validating 32-bit protected-mode and 64-bit long-mode kernels deterministically without external emulators requires an L3 scope boundary that preserves Apache-2.0 licensing, pure C11 zero-dependency builds (`INV-05`), and cross-platform determinism (`INV-08`).
- **Alternatives compared**: porting Bochs C++ directly (rejected: LGPL-2.1+ vs Apache-2.0, C++/GUI dependencies violate `INV-05`, global mutable state breaks reentrancy and `step_writes` rollback); porting QEMU CPU/TCG (rejected: GPL-2.0, TCG/JIT violates `INV-08`, GLib/QOM violates `INV-05`, lazy flags/`setjmp` complicate atomic rollback); putting PC devices inside `src/exec.c` (rejected: bloats `tatum_core` and breaks CPU-only embedding); pulling M6 (x87/SSE/AVX SoftFloat) into the initial scope (rejected: 8–16+ weeks of orthogonal work).
- **Conclusion and rationale**: approve clean-room pure-C11 system-mode emulation across **M0–M5** (M1 module split + optional Bochs black-box diff; M2 32-bit protected mode & unified exceptions; M3 paging 32/PAE/4-level; M4 64-bit long-mode system state; M5 isolated PC chipset/bus under `src/emu/` as a separate CMake target `tatum_emu`). Normative truth is the Intel SDM; local Bochs and QEMU sources are read-only reference only (never copied). M6 (x87/SSE/AVX) stays deferred. To be tracked starting with `TC-554` (M1, 2027-01-02).
- **Positive example (pure C11 device bus callback contract, no global state)**:

```c
typedef struct EmuDevOps {
    uint32_t (*read)(void *user, uint64_t addr, int width);
    void (*write)(void *user, uint64_t addr, int width, uint32_t val);
    void (*tick)(void *user, uint64_t cycles);
    void (*reset)(void *user);
} EmuDevOps;

/* Wired into ExecCpu through existing port/mem/IRQ hooks. */
```

- **Negative example (forbidden copyleft/JIT/global coupling)**:

```c
/* WRONG: copying LGPL/GPL code, using host clocks, or adding JIT/GLib */
#include <glib.h>
#include <time.h>
static ExecCpu g_cpu;   /* breaks reentrancy & INV-08 */
```

- **Close-out backfill**: pending M0–M5 implementation (`ADR-0324` accepted 2027-01-02; M1 task card `TC-554` drafted).

### 7.23 Headless C11 embedding API Phase 24 (`SHLD`/`SHRD`, `LFS`/`LGS`, `PUSH`/`POP FS/GS`, segmented `0x64`/`0x65`) — `ADR-0325`

- **Background and problem**: After `ADR-0323` (Phase 23 / `TC-553`) and the M2 descriptor-cache work under `ADR-0324`, the Phase 24 gap audit of pure-integer legacy rows in `tools/insns.dat` against `case 0x0F:` in `src/exec.c` found two coherent integer/segment families still unsupported: `0F B4/B5` `LFS`/`LGS`, `0F A0/A8` `PUSH FS/GS`, and `0F A1/A9` `POP FS/GS`, plus 16-bit segmented `0x64`/`0x65` `FS:`/`GS:` prefixes needed to make loaded FS/GS selectors affect linear addresses. The initial draft also listed `SHLD`/`SHRD` (`0F A4/A5/AC/AD`), but that was a false negative from scanning `case 0x0F:` as a single switch: `SHLD`/`SHRD` were already implemented under `ADR-0289` §4 rule 4 (`src/exec.c:1961`, `src/exec_alu.c:287`).
- **Alternatives compared**: bundling `LAR`/`LSL`/`CLTS`/`INVD`/`WBINVD` (rejected — couples the integer gap batch to M2 descriptor internals and privilege checks; owner chose Option A); hint NOPs/CET (rejected — low value / new SSP state); replacing `ADR-0289`'s `CF = 0` continuation with a bit-loop `CF = 1` for 16-bit `SHLD`/`SHRD` `count > 16` (rejected by owner decision "(a)" — Intel SDM Vol. 2B leaves `DEST` and all flags undefined there, so both values are project-specific conventions and changing the shipped rule adds churn without specification gain); extending `ExecCpu.seg[4]` to `seg[6]` plus `fs_sel`/`gs_sel` (rejected — ABI churn and step-snapshot risk).
- **Conclusion and rationale**: `ADR-0325` D1 defers to `ADR-0289` (no `SHLD`/`SHRD` code or test change); implement D2–D4 by loading segment selectors into existing `seg_cache[4/5].sel` (already snapshotted per step) and reusing `exec_i_pm_load_seg`/`exec_i_stack_put`/`exec_i_stack_get` for protected-mode checks and atomic rollback. No public API field, `ExecResult` code, CLI option, diagnostic code, or generated artifact changes. To be implemented by `TC-565` (2027-01-03).
- **Positive example (segmented 16-bit and 32-bit modes)**:

```nasm
bits 16
shld ax, bx, 4          ; 0F A4 C3 04: double-precision left shift
lfs bx, [0x0120]        ; 0F B4 1E 20 01: BX = off16, FS = sel16, fs_base = sel16 << 4
push fs                 ; 0F A0: push 2-byte FS selector
mov ax, [fs:0x0010]     ; 64 A1 10 00: linear = (FS << 4) + 0x10 (A20 applied)

bits 32
shld eax, ebx, 8        ; 0F A4 C3 08
push gs                 ; 0F A8: push 2-byte GS selector zero-extended to 4 bytes
```

- **Negative example (`i8086` / 64-bit / `LOCK`)**:

```nasm
bits 16
cpu 8086
shld ax, bx, 1          ; EXEC_ERR_UD (no CPU_FEAT_I386)
push fs                 ; EXEC_ERR_UD (no CPU_FEAT_I386)

bits 64
lfs rbx, [rdi]          ; EXEC_ERR_UNSUPPORTED (64-bit #UD out of scope)
lock shld ax, bx, 1     ; EXEC_ERR_UNSUPPORTED (LOCK not allowed)
```

- **Close-out backfill**: `TC-565` landed 2027-01-03 with D2 (`LFS`/`LGS`), D3 (`PUSH`/`POP FS/GS`), D4 (segmented 16-bit `0x64`/`0x65`) in `src/exec.c` and `src/exec_core.c`; D1 deferred to `ADR-0289` with no `src/exec_alu.c` change. Diagnostics: no new codes; existing `EXEC_ERR_UNSUPPORTED` / `EXEC_ERR_MEM_RANGE` / real-mode IVT `#UD` (`EXEC_ERR_FAULT`) / PM32 `#GP` (`EXEC_ERR_FAULT` + error code) paths reused. Regression: `tests/unit/test_exec.c` (`phase24_*` + updated `ADR-0286` `PUSH FS` expectation) and `tests/unit/test_tatum_embed.c` (`cpu_phase24_public_contract`), full Debug/Release CTest and `tools/verify.py`; the 4 host NASM 2.15.05 failures are pre-existing (TC-531). SDM note recorded in `ADR-0325` §2 D1: for `count > operand size`, `SHLD`/`SHRD` leave `DEST` and all flags undefined, so `CF = 0` (`ADR-0289`) is a project convention rather than an SDM requirement.

### 7.24 Headless C11 embedding API Phase 25 (FS/GS selector moves, PM32 `LFS`/`LGS`/`LSS`, 64-bit segment-register stack semantics) — `ADR-0326`

- **Background and problem**: After `ADR-0325` / `TC-565` (Phase 24) the segment-register family in `ExecCpu` still had three gaps: `0x8C`/`0x8E` rejected reg fields 4/5 (FS/GS) even though `seg_cache[4/5].sel` is the architectural selector source; `LSS`/`LFS`/`LGS` (`0F B2/B4/B5`) ran only in segmented 16-bit real mode although `exec_i_pm_load_seg`/`exec_i_pm_raise_exc` already supply the protected-mode descriptor checks and exception delivery; and 64-bit segment-stack opcodes deviated from the SDM. Phase 24's "Not in this batch" note claimed `PUSH`/`POP FS/GS` and `LFS`/`LGS` were invalid in 64-bit mode — both are in fact valid (SDM Vol. 2; NASM 3.02 assembles them under `bits 64`); the opcodes that are invalid in 64-bit mode are `PUSH ES/CS/SS/DS` (`06/0E/16/1E`) and `POP ES/SS/DS` (`07/17/1F`). In addition, the `0x8C` register-destination width was wrong (`BUG-098`): the executor always wrote 2 bytes, contradicting the `ADR-0018` §1.4 hardware measurement (`8C C0` → 32-bit zero-extended, `48 8C C0` → 64-bit zero-extended, memory destination always 2 bytes) and the assembler's own `GPR.NONE:8C/s` widths (`INV-01`).
- **Alternatives compared**: keeping `ADR-0286` D3 rule 3's fixed 16-bit `0x8C` register write while adding FS/GS slots (rejected — contradicts SDM, `ADR-0018` §1.4 and the assembler widths, leaving `BUG-098` open); converting 64-bit `0F A0/A1/A8/A9` to `#UD` per the erroneous Phase 24 note (rejected — architecturally wrong, breaks FS/GS save/restore in 64-bit code); adding 64-bit `LFS`/`LGS`/`LSS` (`m16:32`/`m16:64`) in this batch (rejected — outside the owner-selected scope, needs 64-bit far-pointer memory shapes); routing PM32 `LFS`/`LGS`/`LSS` memory operands through segment-cache translation (rejected — the engine's PM32 data path is flat by design; separate change).
- **Conclusion and rationale**: `ADR-0326` D1 extends `0x8C`/`0x8E` to reg fields 0..5 and writes `0x8C` register destinations at `md.width` via `exec_i_op_set` (zero-extended; 2-byte memory destination kept), fixing `BUG-098` and partially superseding `ADR-0286` D3 rule 3; D2 allows PM32 `LSS`/`LFS`/`LGS` (`66` selects `m16:16`) reading the far pointer with `exec_i_mem_get` and loading the selector through `exec_i_pm_load_seg` + `exec_i_pm_raise_exc` (destination register written only after the selector check passes); D3 executes 64-bit `PUSH`/`POP FS/GS` (8-byte slot, `66` → 2-byte slot; LM selector load syncs `fs_base`/`gs_base`) and raises `#UD` via `exec_i_raise_ud` for 64-bit `06/07/0E/16/17/1E/1F`. No public API field, `ExecResult` code, CLI option, diagnostic code, or generated artifact changes. To be implemented by `TC-566` (2027-01-03).
- **Positive example (32-bit protected mode and 64-bit long mode)**:

```nasm
bits 32
mov eax, es             ; 8C C0: EAX = ES selector zero-extended to 32 bits (BUG-098 fix)
mov fs, eax             ; 8E E0: PM32 descriptor load through exec_i_pm_load_seg
lfs eax, [ebx]          ; 0F B4 03: PM32 m16:32 — offset at [ebx], selector at [ebx+4]
lss esp, [ebx]          ; 0F B2 23: SS descriptor checks (#SS/#NP/#GP)

bits 64
mov rax, fs             ; 48 8C E0: RAX = selector zero-extended to 64 bits
push fs                 ; 0F A0: 8-byte stack slot (66 -> 2-byte slot)
pop gs                  ; 0F A9: selector in low 16 bits, loads GS descriptor
```

- **Negative example (rejections and architectural `#UD`)**:

```nasm
bits 32
mov cs, ax              ; 8E C8: EXEC_ERR_UNSUPPORTED (CS load out of this batch)

bits 64
push es                 ; 06: architectural #UD (EXEC_ERR_UD in flat 64-bit, vector-6 frame with IDT)
pop ds                  ; 1F: architectural #UD
lss rsp, [rbx]          ; 0F B2: valid in 64-bit mode but unimplemented -> EXEC_ERR_UNSUPPORTED
lock push fs            ; F0 0F A0: EXEC_ERR_UNSUPPORTED (LOCK rejected)
```

- **Close-out backfill**: `TC-566` landed 2027-01-03 with D1 (`0x8C`/`0x8E` FS/GS slots; `0x8C` register destinations written via `exec_i_op_set` at `md.width`, memory destinations stay `m16`; `0x8E` long-mode `fs_base`/`gs_base` sync; fixes `BUG-098`), D2 (PM32 `LSS`/`LFS`/`LGS` via `exec_i_mem_get` + `exec_i_pm_load_seg` + `exec_i_pm_raise_exc`, destination register written after the descriptor check), and D3 (64-bit `PUSH`/`POP FS`/`GS` with 8/2-byte slots and LM base sync; 64-bit `06/07/0E/16/17/1E/1F` `#UD` through `exec_i_raise_ud`) in `src/exec.c`. Diagnostics: no new codes; reused `EXEC_ERR_UNSUPPORTED`, `EXEC_ERR_MEM_RANGE`, `EXEC_ERR_UD`, `EXEC_ERR_GP`/`NP`/`SS`, and PM/LM IDT `#GP` delivery (`EXEC_ERR_FAULT`). Regression: `tests/unit/test_exec.c` (`phase25_mov_sreg_fsgs_width`, `phase25_pm32_lss_lfs_lgs`, `phase25_seg_stack_64` + updated `ADR-0286`/`ADR-0325` expectations) and `tests/unit/test_tatum_embed.c` (`cpu_phase25_public_contract`); red `test_exec` 98/7599, `test_tatum_embed` 12/1711; green 7599/7599 and 1711/1711; full Debug/Release CTest and `tools/verify.py`.
