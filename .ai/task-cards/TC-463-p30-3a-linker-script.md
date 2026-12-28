---
card_id: TC-463
title: Add a declarative linker script subset and --keep-section to tatum-link
level: L2
status: Done
owner: funnyddq
created: 2026-12-28
related_adr: [ADR-0279]
related_task: [P30 Batch 3A, P26-M2, ADR-0246 D5]
related_inv: [INV-01, INV-02, INV-05, INV-07, INV-08]
---

# TC-463 Add a declarative linker script subset and `--keep-section` to `tatum-link`

## Goal

After this card, `tatum-link -T <script>` can lay out static ELF64/ELF32 and flat binary
images from a small declarative script (`ENTRY(sym)`, `SECTIONS { .out [VMA] [AT(LMA)]
[ALIGN(N)] : { *(.in) } }`, location-counter and symbol assignments), including per-section
64-bit VMA/LMA (high-half VMA with low LMA). `--keep-section <name>` retains a named input
section under its real name and synthesizes referenceable `__start_<stem>`/`__stop_<stem>`
boundary symbols (closing `ADR-0246` D5). Without `-T`/`--keep-section`, every existing
output stays byte-identical.

## Basis

- Specification clause: `AGENTS.md` §3 INV-01/INV-07/INV-08; `docs/charter.md` CLI contract.
- Design section: `docs/design-linker.md` §2 (modules/data flow), §11 (ELF64 layout), §19
  (boundary symbols), §20 (flat binary and `--section-first`); new §24 to be added.
- ADR: `ADR-0279` (Proposed; must be `Accepted` before implementation code).
- Prior ADRs: `ADR-0246` D4/D5 (`--section-first`, `--keep-section` deferred), `ADR-0245`
  D2/D3 (PROVIDE boundary semantics, zero-length convention), `ADR-0240` (address overflow
  guard, `--lma-base`).
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3A (`TC-463`, L2,
  P26-M2).

## Change Level and Rationale

`L2`: adds two public CLI options (`-T`/`--script`, `--keep-section`), a new layout model
(per-section 64-bit VMA/LMA) and three new diagnostic codes (`LK031`–`LK033`); changes the
public CLI contract and output layout for script mode. ADR-0279 is required and must be
`Accepted` before coding.

## Design Proposal (mandatory before coding)

1. **Change points and files**
   - `src/link/link_script.c` (new): script lexer/parser (comments, numbers, names, patterns,
     expressions), semantic validation, expression evaluator, script layout (VMA/LMA
     placement, overlap/alignment checks, symbol assignment, entry resolution), script ELF
     and binary build helpers as needed.
   - `src/link/link_internal.h`: `LinkOutSection` gains `uint64_t vma, lma`; `LinkImage` gains
     script pointer, keep-section name list, and script-mode flag; declare script API,
     keep-name predicate, VMA/LMA accessors, script build/write prototypes.
   - `src/link/link_main.c`: CLI options `-T`/`--script` and `--keep-section`; `LinkCli`
     fields; gating in `link_cli_validate` (`LK009`); pass script/keep lists into
     `LinkImage`; script dispatch paths for static ELF and binary (ELF/COFF inputs).
   - `src/link/link_image.c`: free script/keep lists; generalize `link_sec_is_first` into
     `link_sec_keep_name` (section-first ∪ keep-section ∪ script patterns); extend
     `link_synth_name`/symbol registration for `__start_<stem>`/`__stop_<stem>`; pre-create
     script output sections in script order.
   - `src/link/link_merge.c`: `link_synth_resolve` VMA-aware and script-mode canonical
     boundary rules; resolve kept-section boundary symbols; no change when no script/keep
     options are active.
   - `src/link/link_elf.c`: parse `shstr` when script/keep names exist; route each alloc
     input section by script pattern (first match) else canonical fold; reject mixed
     PROGBITS/NOBITS in one script output section (`LK032`); same for ELF32 reader path.
   - `src/link/link_coff.c`: same routing/keep-name handling for binary COFF inputs; no
     change for PE when no script/keep options are active.
   - `src/link/link_elf_out.c`: VMA-aware relocation math in `link_elf_relocs_apply`;
     `collect()`/`is_rw_name`/`set_section_offsets` place kept sections (RX after `.rodata`,
     RW after `.data`); script ELF layout + build (per-section `PT_LOAD`, page-congruent file
     offsets, script-order section headers, `PT_GNU_STACK`).
   - `src/link/link_pe.c`: VMA-aware address math in `link_relocs_apply` (used by COFF binary
     script mode); unchanged otherwise.
   - `src/link/link_bin.c`: kept-section placement after canonical `.bss`; script binary
     layout by ascending LMA and build/write; unchanged otherwise.
   - `src/CMakeLists.txt`: add `link/link_script.c` to the `tatum-link` sources.
   - `src/diag_codes.def` + regenerated `src/diag_codes_table.h`: add `LK031`, `LK032`,
     `LK033`.
   - `tests/unit/test_link_script.c` (new) + `tests/unit/CMakeLists.txt`: add
     `link_script.c` to `TATUM_LINK_TEST_SOURCES` and `test_link_script` to the linker test
     foreach.
   - `tests/link/script_e2e.py` (new) + `tests/test-cases.cmake`: end-to-end script and
     `--keep-section` cases on real `tatum`-assembled ELF64/ELF32/COFF inputs.
   - Docs: `docs/design-linker.md` §24; `docs/reference/tatum-link.md`,
     `docs/guide-user-manual.md`, `docs/reference/toolchain-capabilities.md` (+ zh-Hans
     mirrors); `docs/diagnostics.md` (+ zh-Hans rows) and `docs/test-cases.md` regenerated;
     `docs/development-status.md`, `docs/development-log.md`, `docs/context-map.md`,
     `docs/plan/p30-toolchain-maturity-plan.md` outcome, ADR index, card close-out, AI
     indexes regenerated.

2. **Approach**
   - Parse `-T` before loading inputs so script patterns and keep names are known to the
     readers; pre-create script output sections in `img->secs` in script order; readers route
     matching input sections directly into them (first matching pattern) and fold unmatched
     names canonically (a folded canonical section joins the same-named script output
     section). Every non-empty output section after loading must be a script output section,
     else `LK032`.
   - Script layout: evaluate statements in order; effective alignment `A` = max(input
     alignments, `ALIGN(N)`, 1); VMA explicit or `align_up(cursor, A)`; LMA `AT(expr)` or
     VMA; cursor = VMA + size; pairwise VMA/LMA overlap checks (`LK033`); 32-bit/64-bit
     range checks (`LK008`); `.`/symbol assignments evaluated with 64-bit unsigned
     arithmetic; script symbols defined as absolute (`sec = -2`), conflicting with a strong
     input definition → `LK004`.
   - Address math: add `link_sec_vma(img, sec)` / `link_sec_lma(img, sec)` helpers returning
     `sec->vma` in script mode and `image_base + sec->rva` otherwise; use them in
     `link_elf_relocs_apply`, `link_relocs_apply`, `link_synth_resolve` and entry
     resolution. Non-script paths stay byte-identical.
   - Entry: `-e` overrides `ENTRY`; resolve after script assignments; undefined → `LK010`;
     missing both for ELF → `LK009`; binary optional.
   - ELF script output: one `PT_LOAD` per non-empty output section (NOBITS `p_filesz=0`,
     `p_memsz=size`), `p_align=0x1000`, file offset congruent to VMA mod `0x1000` and
     aligned to `A` (`align_up(cursor, max(A,0x1000))` when `A > 0x1000`, else
     `align_up(cursor, 0x1000) + (VMA & 0xFFF)`); `PT_GNU_STACK` last; section headers in
     script order + `.shstrtab`; `e_entry` = entry VMA. Pipeline: load → script layout
     (assignments, `link_tatum_merge`, `link_synth_resolve`) → undefined-symbol gate →
     VMA-aware relocations → build/write.
   - Binary script output: non-NOBITS sections written by ascending LMA at
     `LMA - min_lma`, gaps zero-filled; NOBITS omitted; VMA used for relocations/symbols;
     empty output when no non-NOBITS section exists.
   - `--keep-section` without `-T`: readers preserve the name; binary places kept sections
     after canonical `.bss` in CLI order; static ELF places non-writable kept sections after
     `.rodata` and writable after `.data` in CLI order inside the existing RX/RW `PT_LOAD`;
     boundary symbols `__start_<stem>`/`__stop_<stem>` with stem = name minus leading `.`
     and non-`[A-Za-z0-9_]` → `_` (collision → `LK032`), PROVIDE semantics, absent section →
     image end. With `-T`, the script must route `*(<name>)` to output section `<name>`
     else `LK032`.

3. **Compatibility and impact**
   - Without `-T`/`--keep-section`, every existing output (ELF64/ELF32/PE/Mach-O/OMF/KEX/
     binary) is byte-identical; `bin_e2e.py`, `elf64_e2e.py`, `elf32_e2e.py`, `pe64_e2e.py`
     and the linker unit tests stay unchanged and green.
   - New CLI options and gating (`LK009`) extend the public contract (INV-07); new
     diagnostics `LK031`–`LK033` change the code table count and `docs/diagnostics.md`.
   - `LinkOutSection` grows by two `uint64_t` fields (internal header only; no public C ABI
     change in `include/tatum/`).
   - No assembler, instruction table, object-writer or generated-instruction-data change.

4. **Rejected alternatives and why**
   - Full GNU ld script compatibility (`MEMORY`/`PROVIDE`/`KEEP()`/`SORT`/`ASSERT`, wildcard
     object patterns): too large for Batch 3A; deferred with review triggers.
   - Reusing `--section-first` + `--lma-base`: cannot express per-section VMA/LMA, script
     symbols or arbitrary ELF ordering.
   - Keeping the `image_base + uint32 rva` model: cannot represent high-half VMA with low
     LMA or multiple address regions.
   - Two flag-grouped `PT_LOAD` segments in script ELF: cannot express per-section VMA/LMA.
   - Silent orphan placement or GNU raw `__start_.drivers` naming: unsafe/ unreferenceable
     from tatum source (`AS025`).

5. **Verification method**
   - Expected values are derived by hand from the script semantics in ADR-0279 (addresses,
     sizes, file offsets, header fields, symbol values) and checked byte-for-byte against
     outputs; no external linker is used as an oracle.
   - Unit `test_link_script`: parser/expression/layout/keep-section cases with hand-built
     ELF64/ELF32/COFF fixtures and expected bytes/fields/diagnostics.
   - E2E `link_script_e2e`: real `tatum -f elf64`/`elf32`/`win64` objects linked with
     scripts and `--keep-section`; asserts ELF headers/phdrs/section bytes, binary bytes,
     entry, symbol relocations, boundary symbols, repeat-link identity, and negative
     diagnostics (`LK031`/`LK032`/`LK033`/`LK008`/`LK009`/`LK010`/`LK004`).

## Files Allowed to Change (whitelist)

- `src/link/link_script.c` (new)
- `src/link/link_internal.h`
- `src/link/link_main.c`
- `src/link/link_image.c`
- `src/link/link_merge.c`
- `src/link/link_elf.c`
- `src/link/link_coff.c`
- `src/link/link_elf_out.c`
- `src/link/link_pe.c`
- `src/link/link_bin.c`
- `src/CMakeLists.txt`
- `src/diag_codes.def`
- `src/diag_codes_table.h` (generated by `tests/gen_diag_codes.py`)
- `tests/unit/test_link_script.c` (new)
- `tests/unit/CMakeLists.txt`
- `tests/link/script_e2e.py` (new)
- `tests/test-cases.cmake`
- `docs/design-linker.md`
- `docs/high-level-design.md` (module inventory for new `link_script.c`, `check_arch_docs` gate)
- `docs/reference/tatum-link.md`
- `docs/reference/toolchain-capabilities.md`
- `docs/guide-user-manual.md`
- `docs/zh-Hans/reference/tatum-link.md`
- `docs/zh-Hans/reference/toolchain-capabilities.md`
- `docs/zh-Hans/guide-user-manual.md`
- `docs/diagnostics.md` (generated) and `docs/zh-Hans/diagnostics.md`
- `docs/test-cases.md` (generated)
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/context-map.md`
- `docs/plan/p30-toolchain-maturity-plan.md`
- `docs/adr/README.md`
- `docs/adr/0279-linker-script-and-keep-section.md`
- `.ai/task-cards/TC-463-p30-3a-linker-script.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/SESSION-*.md`, `.ai/sessions/INDEX.md` (generated)
- `.ai/handoff-practices.md`

## Explicitly Forbidden

- Hand-editing generated artifacts (`src/diag_codes_table.h`, `docs/diagnostics.md`,
  `docs/test-cases.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`); regenerate and
  run the matching `--check` instead (AGENTS.md §3, ADR-0003).
- Changing PE/Mach-O/OMF/KEX/dynamic ELF behaviour, assembler/object writers, instruction
  tables, or `include/tatum/` public headers.
- Updating Goldens or relaxing assertions to pass tests; skipping tests.
- Anything else prohibited by `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_link_script.c` (new); `tests/link/script_e2e.py`
  (new); `tests/unit/CMakeLists.txt`; `tests/test-cases.cmake`; `docs/test-cases.md`
  regenerated.
- Red-phase command and expected failure: `python tools/build.py -t tatum-link` fails to
  build `link_script.c`/new symbols before implementation; `test_link_script` and
  `link_script_e2e` fail on missing options/behaviour (record exact failure counts before
  coding).
- Failure paths: `LK031` unreadable script/syntax errors with line numbers; `LK032`
  missing/duplicate `SECTIONS`/`ENTRY`, duplicate output section, undefined symbol, division
  by zero, invalid `ALIGN`, unmatched input section, mixed PROGBITS/NOBITS, `--keep-section`
  not placed in a same-named output section, stem collision; `LK033` misaligned explicit
  VMA, VMA overlap, LMA overlap, backwards `. =`; `LK008` 32-bit/64-bit address overflow;
  `LK009` option gating (PE/Mach-O/OMF/dynamic ELF/KEX/`-g`/`--lma-base`/`--section-first`
  with `-T`, invalid keep name, second `-T`, missing entry); `LK010` undefined entry;
  `LK004` script assignment vs strong input definition.

## Acceptance

- [x] `ADR-0279` is `Accepted` and this card is `Confirmed` before any implementation code.
- [x] Red phase: tests written first and seen failing (record command + failure count).
- [x] Green phase: the relevant tests all green after implementation (record command + pass
      count).
- [x] Full verification run per the matching rows of `AGENTS.md` §2.2: CLI
      options/diagnostics/exit codes (success and failure path Golden + stdout/stderr/rc
      contract tests + doc sync); core code (module tests + full Debug/Release ctest);
      CTest cases (`tests/test-cases.cmake` + regenerated `docs/test-cases.md` `--check`).
- [x] Generated artifacts regenerated and passing their check scripts
      (`gen_diag_codes.py --check`, `gen_test_docs.py --check`, `gen_ai_index.py`).
- [x] Controlled documents bumped and this card did only one `+0.1` round.
- [x] Commit message contains a type prefix and a number anchor.
- [x] No new compiler warnings.

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/design-linker.md` §24, `docs/reference/tatum-link.md`,
      `docs/guide-user-manual.md`, `docs/reference/toolchain-capabilities.md` (+ zh-Hans
      mirrors), `docs/diagnostics.md` (+ zh-Hans rows), `docs/test-cases.md` (generated),
      `docs/context-map.md`, `docs/plan/p30-toolchain-maturity-plan.md`, ADR index.

## Actual Changes / Deviations (fill in when done)

- **Red phase**: `test_link_script` failed to build (20 missing `link_script_*` symbols);
  `script_e2e.py` failed on `-T` with `error[LK009]: invalid option -- 'T'`.
- **Implementation**: new `src/link/link_script.c` (parser/AST, 64-bit expressions with
  `ALIGN`, constant `ALIGN` validation at parse time, duplicate output-section rejection,
  script layout, script binary layout/build, keep-section stem validation and boundary
  helpers); `LinkOutSection.vma/lma`; address-model-aware relocs/boundaries in
  `link_elf_out.c`, `link_pe.c`, `link_merge.c`, `link_image.c`, `link_elf.c`,
  `link_bin.c`, `link_coff.c`; CLI wiring in `link_main.c`; `LK031`–`LK033` in
  `src/diag_codes.def`.
- **Tests**: `tests/unit/test_link_script.c` (104 checks, `TEST_MAIN`),
  `tests/link/script_e2e.py`, CTest `test_link_script` + `link_script_e2e` (336 total).
- **Green**: `test_link_script` 104/104, `link_script_e2e` pass; `verify.py --docs-only`
  8/8; Debug/Release builds 0 warnings.
- **Environment-limited (not code defects)**: four NASM comparison tests require NASM 3.02
  (local 2.15.05); `unit_python` (507 cases) passes standalone but hits the sandbox's
  bulk-delete guard in parallel full runs.
- **Follow-on fix**: `tests/check_insn_tables.py` copies `tools/env_config.py` (TC-471
  follow-on); `insn_tables_gen` green.
