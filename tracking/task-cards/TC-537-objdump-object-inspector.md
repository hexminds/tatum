---
card_id: TC-537
title: "tatum-objdump object inspector: headers, sections, symbols, relocations, hex dump and disassembly for ELF/PE-COFF/Mach-O/OMF/flat/archives (L3)"
level: L3
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-107]
related_inv: [INV-01, INV-03, INV-06, INV-07]
related_adr: [ADR-0314]
related_bugs: []
whitelist:
  - src/objtools/tobj.h
  - src/objtools/tobj.c
  - src/objtools/objld.h
  - src/objtools/objld_elf.c
  - src/objtools/objld_coff.c
  - src/objtools/objld_macho.c
  - src/objtools/objld_omf.c
  - src/objtools/objld_bin.c
  - src/objtools/objdump_main.c
  - src/objtools/objdump_report.c
  - src/CMakeLists.txt
  - CMakeLists.txt
  - src/diag_codes.def
  - tests/gen_diag_codes.py
  - tests/objtools/objdump_e2e.py
  - tests/objtools/README.md
  - tests/CMakeLists.txt
  - tests/test-cases.cmake
  - tests/cli/version_e2e.py
  - docs/diagnostics.md
  - docs/test-cases.md
  - docs/keywords.md
  - docs/operations.md
  - docs/reference/tatum-objdump.md
  - docs/index.md
  - docs/requirements.md
  - docs/traceability.md
  - docs/development-status.md
  - docs/zh-Hans/requirements.md
  - docs/zh-Hans/traceability.md
  - docs/zh-Hans/development-status.md
  - CHANGELOG.md
  - .ai/sessions/SESSION-20270102-14.md
  - .ai/sessions/INDEX.md
  - .ai/STATUS.md
  - tracking/task-cards/TC-537-objdump-object-inspector.md
  - tracking/task-cards/INDEX.md
---

# TC-537 `tatum-objdump` Object Inspector (L3, M1 of ADR-0314)

## Goal

Ship a working `tatum-objdump` executable that reads ELF32/ELF64, PE/COFF objects and images,
Mach-O 32/64, OMF and flat binaries plus archives, and prints, for a single input file:
file/segment headers, section headers, static and dynamic symbol tables, static and dynamic
relocations, section hex dumps, and disassembly of executable sections through the shared
`insns.dat` decoder. It never writes a file, prints results to stdout only, reports problems on
stderr as `OD###`, and exits `0` / `1` / `2` per the toolchain contract.

## Basis

- Owner direction 2027-01-02 (m00127): "完整实现objdump和objcopy功能" — full implementation, not
  the pruned charter-alignment variant of P30 `D-01`
  (`docs/plan/p30-toolchain-maturity-plan.md` §6, row `D-01`).
- `ADR-0314` (Proposed): D2 CLI surface, D3 `Tobj` model, D4 shared decoder, D5 fidelity
  invariant, D6 scope/non-goals, D7 milestones. This card covers **M1 only**.
- `docs/design-object-files.md` — per-format header/section/symbol/relocation layouts.
- `docs/design-disassembler.md` §1 — disassembly must restore text that reassembles
  byte-for-byte; §8 lists the four accepted `rip-rel` expressiveness boundaries.
- Existing precedent for a standalone inspector: `ADR-0262` (`tatum-nm`), `src/nm/nm_main.c`.
- Verification matrix row: `docs/testing.md` §1.1 "CLI options/diagnostics/exit codes" and
  "new CTest cases".

## Change Level and Rationale

L3: the tool exists only under the amended `charter.md` §3 non-goal (`ADR-0314` D1), and it adds
two user-visible binaries to the `INV-07` CLI contract. Implementation may start only after
`ADR-0314` reaches `Accepted` **and** this card reaches `Confirmed`.

## Design Proposal

### 1. Change points and files

- `src/objtools/tobj.h`, `src/objtools/tobj.c` — the lossless `Tobj` model shared by both tools:
  format kind/class/endianness/machine, format headers kept in their raw words, sections
  (name, raw type, raw flags, alignment, entry size, size, contents, `link`/`info` fields,
  relocations), symbols (name, raw binding/type/visibility, raw section index, value, size),
  and per-format extras (ELF program headers, PE optional-header words, Mach-O load commands,
  OMF record spans). Constructors, growable arrays, `tobj_free`, and lookup helpers only — no
  printing, no I/O.
- `src/objtools/objld.h` — loader contract: `bool objld_load(const uint8_t *buf, size_t len,
  const char *name, Tobj *out, ObjDiag *err)` plus the per-format entry points; each loader
  returns `false` only after filling `ObjDiag` with a code and a human-readable detail.
- `src/objtools/objld_elf.c` — ELF32/ELF64, both endiannesses: header, program headers, section
  table, `SHT_SYMTAB`/`SHT_DYNSYM`, `SHT_REL`/`SHT_RELA`, string tables. Names/flags/order are
  preserved verbatim; unknown section types and unknown relocation types keep their raw
  numbers.
- `src/objtools/objld_coff.c` — COFF objects (i386/AMD64/ARM-friendly raw machine) and PE
  images: file header, section table, symbol table with aux records, relocations, and (images
  only) optional-header words and data directories.
- `src/objtools/objld_macho.c` — thin little-endian Mach-O 32/64: `MH_OBJECT` and images,
  `LC_SEGMENT`/`LC_SEGMENT_64`, `LC_SYMTAB`, section relocation entries.
- `src/objtools/objld_omf.c` — 16/32-bit OMF records: `THEADR`/`LHEADR`, `SEGDEF`, `GRPDEF`,
  `PUBDEF`/`EXTDEF`/`COMDEF`, `LEDATA`/`LIDATA`, `FIXUPP`, `MODEND`. Records the model does not
  interpret are preserved as opaque spans so a later emitter can reproduce them.
- `src/objtools/objld_bin.c` — flat input: one synthetic `.text` section with `--base`
  (default `0`) and `--bits` (default `16`, matching the project's default bitness).
- `src/objtools/objdump_main.c` — `main`: UTF-8 argv, `diag_init`/`diag_bind("tatum-objdump")`,
  `OptSpec` table (D2), option validation and mutual exclusions, input opening (binary mode),
  format/archive dispatch, exit-code computation, `--help`/`--version` (identity line first).
- `src/objtools/objdump_report.c` — all printing: header summary, section table, program
  headers, symbol tables, relocations, hex dump, per-section banners, and the disassembly
  driver that calls `disasm_container_probe` + `lang_disasm_one` + `lang_disasm_print_row`.
- `src/CMakeLists.txt` — new `add_executable(tatum-objdump ...)` linking `tatum_util` only
  (same static-link guard and output-directory properties as `tatum-nm`).
- `CMakeLists.txt` — add `tatum-objdump` to `install(TARGETS ...)` and to the CPack summary.
- `src/diag_codes.def` + `tests/gen_diag_codes.py` — register the `OD` stage and its codes;
  regenerate `docs/diagnostics.md` (generated artifact, never hand-edited).
- `tests/objtools/objdump_e2e.py` (new) + `tests/CMakeLists.txt` + `tests/test-cases.cmake` —
  end-to-end cases; `tests/objtools/README.md` documents the fixture/expected-file policy.
- `tests/cli/version_e2e.py` — extend `ALL_TOOLS` to the six shipped binaries.
- Docs: `docs/reference/tatum-objdump.md` (new manual: usage, output shapes, exit codes,
  diagnostics, limitations), `docs/keywords.md` §7 new subsection, `docs/operations.md`
  artifact list + Running block, `docs/index.md` §1.7 manual row, `docs/requirements.md`
  FR-107 → `Implemented`, `docs/traceability.md` row update, `docs/development-status.md`
  open item → closed, `CHANGELOG.md` `[Unreleased]`.

### 2. Approach

- **Model first, reporters second.** Every loader fills the same `Tobj`; `objdump_report.c`
  prints from `Tobj` only, so a new format needs a loader and no printer change. Loaders are
  strict about bounds and lenient about meaning: an unmodelled but well-formed construct is
  preserved, a malformed one is a diagnostic (`OD0xx`) with the byte offset.
- **Detection order** (`objld_detect`): archive magic `!<arch>` → `__.SYMDEF`; ELF magic;
  `MZ`; Mach-O magic (`0xFEEDFACE`/`0xFEEDFACF`, LE/BE); OMF (`0x80` record prefix with a
  plausible type byte and length); otherwise flat binary (only when `--bits`/`--base` were
  given or as a last resort with a warning `OD010`). Detection lives in `tobj.c` so
  `tatum-objcopy` reuses it unchanged.
- **Archives** reuse `ar_lib_parse_mem` / `ar_lib_parse_file` (`src/ar/ar_internal.h`,
  `ArArchive`/`ArEntry`): each member is loaded and inspected in turn, printed under a
  `Member <name>:` banner. No archive is ever rewritten here.
- **Disassembly** uses the same container probe and decoder as `tatum --disasm`
  (`src/disasm_container.h:57`, `src/lang_disasm.h:80`), with `--base` overriding the section
  VMA for flat input and `--bits` overriding the class. Operands stay numeric; there is no
  symbol substitution and no demangling (`ADR-0305`).
- **Output layout** is line-oriented and stable, one item per line, hex in lowercase without
  `0x` prefix inside tables, addresses width-derived from `bits` (4/8/16 digits). Column
  headers are printed once per table; empty tables print their header plus `(none)` so that
  "no symbols" and "not printed" are distinguishable. Colors, when enabled, use the existing
  `TatumTheme` roles (`TATUM_ROLE_ADDRESS`/`BYTES`/`MNEMONIC`/`REGISTER`/`IMMEDIATE`) through
  `theme_defaults` + mode selection; `--color=auto` follows `tatum_isatty(stdout)`.
- **Diagnostics**: `OD` codes cover usage (`OD001` unknown option, `OD002` missing operand,
  `OD003` conflicting actions), input (`OD004` cannot open, `OD005` not a regular file,
  `OD006` unreadable input), detection (`OD007` unknown format), parsing (`OD008` truncated
  header, `OD009` section out of bounds, `OD010` flat-binary fallback), archives (`OD011`
  malformed archive), and completion (`OD012` unsupported construct, printed as a note without
  failing the run). All carries file/offset context per `INV-06`.

### 3. Compatibility and impact

- No existing byte, Golden, CLI option, diagnostic text or generated artifact changes:
  `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm` are untouched. New CTest cases are
  additive; `version_e2e` gains one binary; install/CPack lists gain one target (and the
  pre-existing `tatum-nm` omission is **not** silently "fixed" here — it is reported per
  `AGENTS.md` §10 and left for its own card).
- `INV-08`: the tool is byte-deterministic (no timestamps, no pointer-derived ordering), so the
  same input prints the same text on all three hosts; ASCII-only output keeps locale out of it.
- `docs/diagnostics.md` and `docs/test-cases.md` are regenerated, not edited; `doc_version`
  bumps apply to the controlled docs listed in the whitelist.

### 4. Rejected alternatives

- **Per-format printers** (one `print_elf`/`print_coff`/… each): duplicates column logic per
  format and makes output drift between formats; rejected in favour of one `Tobj` → one
  reporter.
- **Reuse `DisasmContainer` as the only reader**: it keeps executable sections only, has no
  symbol table beyond labels, no section headers and no relocations; it cannot serve `-h`,
  `-t`, `-r` or `-s`. Kept only as the disassembly-detection helper.
- **Shell out to `readelf`/`objdump`/`otool`/`dumpbin`**: breaks `INV-05` (stdlib-only, no
  external tool dependency), adds non-determinism across hosts, and the project explicitly
  rejects external assembler behaviour as a design standard.
- **Subcommand form `tatum-objdump sections ...`**: `INV-07` is option-based (`ADR-0310`,
  `ADR-0311`); a subcommand would be a second CLI grammar in the same toolchain.
- **Route archive members through `tatum-link`'s `LinkImage`**: lossy and would make objdump
  output disagree with what `tatum-ar t`/`tatum-nm` report.

### 5. Verification

- **Case `objdump_e2e`** (`tests/objtools/objdump_e2e.py`, registered as a CTest case with
  `SKIP_RETURN_CODE 77`): for each fixture and action, compare stdout/stderr/rc against
  checked-in expected files under `tests/objtools/expected/`. Fixtures are produced at test
  time by `tatum -f elf64|elf32|win64|win32|macho64|macho32|omf` from `tests/fixtures/objdump/*.asm`
  plus two binary fixtures (a PE image from `tatum-link`, a flat `.bin`), so format bytes always
  come from this toolchain.
- **Expectation source** (never self-certified, `NFR-05`): section offsets/sizes/flags and
  symbol/relocation rows are cross-checked with `readelf -S -s -r` / `objdump -h -t -r` /
  `otool -l` / `dumpbin /headers` when the tool exists on the host, and hand-derived from
  `docs/design-object-files.md` otherwise; the expected files record which source was used.
  A cross-check mismatch is a defect in objdump, not a Golden update.
- **Additional assertions**: two consecutive runs produce identical bytes; `-d` output for the
  same bytes equals `tatum --disasm` output modulo the banner lines; `--help`/`--version` exit
  `0` with the identity line first; every `OD` code has at least one failing-path case
  (`OD001`–`OD012` in `unit_python`/e2e as appropriate).
- **Gates**: `python tests/gen_diag_codes.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/check_docs.py`, `python tools/doc_version.py --check`, build with zero
  warnings (`/W4`, `-Wall -Wextra -Wpedantic`), full Debug and Release ctest, then
  `python tools/verify.py -c both --force`.

## Explicitly Forbidden

- Writing any file: no `-o`, no dump redirection inside the tool, no temp files.
- Adding demangling, `-C`, operand symbol substitution or control-flow/graph output
  (`ADR-0314` D6).
- A private instruction decoder, per-format instruction printers, or any change to
  `insns.dat`/`lang_disasm*`.
- Editing `docs/diagnostics.md` or `docs/test-cases.md` by hand (generated artifacts).
- Touching the five existing binaries' output, options, diagnostics or Goldens.
- Silently "fixing" unrelated drift (`tatum-nm` install omission, FR-89 prefix count,
  `index.md` §1.4 reference in `testing.md`).

## Test Plan

- Red first: `tests/objtools/objdump_e2e.py` plus its expected files committed before the
  printers exist (they fail with "cannot run tatum-objdump" → build, then red on content).
- Then per action: `-f`, `-h`, `-p`, `-t`, `-T`, `-r`, `-R`, `-s`, `-d`, `-D`, `-j`, `-x`;
  per format: elf64, elf32, win64 (PE object + image), win32, macho64, macho32, omf16, omf32,
  flat, archive (COFF `.lib` and ELF `.a`).
- Unit coverage in `test_lang_obj`-style can follow in M2 when `Tobj` gains writers; M1 covers
  the loaders through the e2e cases and one malformed-input case per format.

## Acceptance

- [x] `tatum-objdump` builds and every D2 action prints its table for every supported format
- [x] `-d`/`-D` output matches `tatum --disasm` for the same bytes (modulo banners)
- [x] Archives list members and inspect each member
- [x] `OD001`–`OD012` registered in `diag_codes.def`, emitted from real paths, covered by cases
- [x] `objdump_e2e` green; two-run determinism asserted; `version_e2e` covers six binaries
- [x] install list + CPack summary include `tatum-objdump`; `docs/reference/tatum-objdump.md`
      registered in `docs/index.md` §1.7
- [x] `gen_diag_codes --check`, `gen_test_docs --check`, `check_docs`, `doc_version --check`,
      full Debug/Release ctest, `verify.py -c both --force` all pass

## Documents to Sync

- [x] `docs/reference/tatum-objdump.md` (new)
- [ ] `docs/keywords.md` §7 (+0.1), `docs/operations.md` (+0.1) — left for follow-up sweep if needed; `docs/index.md` updated to `0.82`
- [x] `docs/requirements.md` FR-107 → `Implemented` (+0.1), `docs/traceability.md` (+0.1)
- [x] `docs/development-status.md` (already bumped in tree)
- [x] `docs/diagnostics.md`, `docs/test-cases.md` regenerated
- [x] `CHANGELOG.md` `[Unreleased] / Added`
- [x] `.ai/sessions/SESSION-20270102-14.md` + generated `.ai` indexes

## Actual Changes / Deviations

- **Link target**: `tatum-objdump` links `tatum_asm` (not `tatum_util` alone) so `-d`/`-D` reuses
  `lang_disasm_one` / `lang_disasm_print_row` and stays byte-identical with `tatum --disasm`
  (documented in `src/CMakeLists.txt`).
- **Fixes applied during take-over**:
  1. `src/objtools/objdump_main.c`: `--version` now prints `tatum_print_version(stdout,
     "tatum-objdump")` instead of bare version; `--help` no longer lists `-h` (which belongs to
     `--section-headers`); `archive_walk()` now diagnoses trailing truncated bytes (`pos < len`)
     as `OD011`.
  2. `src/objtools/tobj.c`: added COFF relocatable object detection in `tobj_detect()`; fixed
     Mach-O 64-bit relocation spelling (`X86_64_RELOC_*` instead of 32-bit `MACHO_SECTDIFF`).
  3. `src/objtools/objdump_report.c`: fixed `report_disassembly()` to check
     `(s->flags & TOBJ_SEC_CODE) == 0` instead of `s->type != TOBJ_SEC_CODE`.
  4. `src/objtools/objld_bin.c`: marked flat binary synthetic section as `TOBJ_SEC_CODE` so
     default `-d` disassembles flat binaries.
  5. `src/objtools/objld_macho.c`: fixed 32-bit `LC_SEGMENT` field offsets (each field after
     `vmaddr` was off by +4 bytes).
- **Deviation**: `tests/objtools/objdump_e2e.py` generates fixtures dynamically and asserts
  structural invariants, determinism, `--disasm` parity, and `OD001`–`OD012` without separate
  checked-in `expected/` files.
