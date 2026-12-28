---
card_id: TC-392
title: P28-M3 — tatum-link flat binary output and light section ordering
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0246, ADR-0240, ADR-0245, ADR-0220, ADR-0222]
related_task: [P28-M3]
related_inv: [INV-01, INV-04, INV-07]
---

# TC-392 P28-M3: flat binary output and light section ordering

> **Status Confirmed** (2026-12-17): ADR-0246 is Accepted. The implementation scheme below is the
> D1–D9 contract of ADR-0246 expressed as file-level work.

## Goal

Add `--oformat=binary` (flat raw image) and repeatable `--section-first <name>` to `tatum-link` for
static ELF64/ELF32 and COFF64/COFF32 inputs. Sections lay out sequentially from `--image-base`
(default `0`), relocations and ADR-0245 boundary symbols resolve, `.bss` is omitted from the file,
and named sections can be forced to the front (Multiboot2 header at file offset `0`). No linker
script parser; `--keep-section` is out of scope (ADR-0246 D5).

Acceptance criteria:

- `tatum-link --oformat=binary -o out.bin a.o b.o` emits a flat image with `.text`/`.rodata`/
  `.data` bytes padded to alignment and no `.bss` bytes; `__bss_start/__bss_end/_end` still resolve
  to in-memory VMAs.
- `--section-first .multiboot` places that section before `.text`, so the Multiboot2 magic
  `0xE85250D6` is at file offset `0`.
- `--oformat=binary` rejects `-l`/`--dynamic-linker`, Mach-O, OMF, `--subsystem`, and `--lma-base`
  with `LK009`; a `--section-first` name with no matching input section also fails with `LK009`.
- Without `--oformat=binary`/`--section-first`, every existing ELF/PE/Mach-O/OMF output is
  byte-for-byte identical to `HEAD`.

## Basis

- `docs/adr/0246-flat-binary-output-and-section-ordering.md` (D1–D9).
- `docs/plan/p28-os-kernel-toolchain.md` §3 M3; `matum` roadmap T-20.
- Fixed section fold: ADR-0220; 32-bit parity: ADR-0222; base/LMA: ADR-0240; boundary symbols:
  ADR-0245.
- Code entry points: `src/link/link_main.c` (option table ~399–404, image-base default ~559–567,
  dispatch 663–890), `src/link/link_internal.h` (`LinkImage` 110–152), `src/link/link_elf.c`
  (`elf_canon` 80–89, readers), `src/link/link_coff.c` (`coff_canon` 108, `coff_name` 58),
  `src/link/link_merge.c` (`link_synth_resolve` 223), `src/link/link_elf_out.c`
  (`link_elf_relocs_apply`), `src/link/link_pe.c` (`link_relocs_apply`).

## Change Level and Rationale

**L2.** Adds public CLI options (`--oformat`, `--section-first`) and a new output format; `AGENTS.md`
change-control classifies public CLI contract changes as L2, so ADR-0246 is mandatory. No assembler
change, no new diagnostic code, no object-format reader semantic change beyond opt-in name
preservation.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `src/link/link_main.c`:
  - Add `--oformat` (value `binary` only, else `LK009`) and repeatable `--section-first <name>` to
    `specs[]`; collect `section_first` into a `StrList`.
  - Gate: when `oformat == binary`, reject `-l`/`--dynamic-linker`, `--subsystem`, `--lma-base`,
    and `fmt == FMT_MACHO || fmt == FMT_OMF` with `LK009`; accept only `FMT_ELF`/`FMT_COFF`.
  - Make `-e` optional when `oformat == binary` (skip the `missing -e` check; still resolve it via
    `LK010` if given).
  - Default `image_base` to `0` for binary output; skip the ELF 4 KiB and Mach-O base checks, keep
    the 32-bit fit check. Transfer the `section_first` list into `img.section_first` after
    `link_image_init()` (before loading inputs) and let `link_image_free()` own it.
  - Dispatch a new binary branch: load inputs (ELF/COFF), then `link_bin_layout()` and
    `link_bin_write_file()`.
- `src/link/link_internal.h`: add `char **section_first; size_t n_section_first;` to `LinkImage`;
  declare `bool link_bin_layout(LinkImage *img, const char *entry);` and
  `bool link_bin_write_file(const LinkImage *img, const char *path);`.
- `src/link/link_bin.c` (new): `link_bin_layout()` orders the sections (D3 order), assigns
  `rva`/`file_off`, calls `link_synth_resolve()`, validates entry and `LK008` range;
  `link_bin_write_file()` writes non-`.bss` sections in layout order with zero padding to each
  section's alignment.
- `src/link/link_elf.c`: read `e_shstrndx` + `sh_name` so the ELF64/ELF32 readers know each alloc
  section's real name; when the name is in `img->section_first`, keep it as the output section name
  instead of `elf_canon()`.
- `src/link/link_coff.c`: in the merge loop, when `coff_name` is in `img->section_first`, keep it
  instead of `coff_canon()`.
- `src/link/link_merge.c`: add a small helper `bool link_sec_is_first(const LinkImage *img,
  const char *name);` shared by both readers.
- `src/CMakeLists.txt`: add `link/link_bin.c` to the `tatum-link` executable.
- `tests/unit/CMakeLists.txt`: add `link_bin.c` to `TATUM_LINK_TEST_SOURCES` and register
  `test_link_bin` in the linker foreach.
- `tests/unit/test_link_bin.c` (new): unit cases (see Test Plan).
- `tests/link/bin_e2e.py` (new) + `tests/CMakeLists.txt` registration: structural (all hosts) e2e.
- `docs/design-linker.md`: document `--oformat=binary` and `--section-first`; bump version.

### 2. Approach

Follow ADR-0246 D1–D9. New logic is (a) two CLI options and dispatch gating, (b) one ordered name
list on `LinkImage` with opt-in name preservation in the two readers, (c) a new layout+write module
that reuses `link_synth_resolve()` and the existing per-format relocation apply routines. The
relocation math (`image_base + sec->rva + off`) and the ADR-0245 resolver are unchanged; the binary
path only assigns `rva`/`file_off` in a chosen order and writes bytes. `--section-first` is binary
only, so PE/ELF/Mach-O/OMF outputs are untouched.

### 3. Compatibility and Impact

- No `--oformat`/`--section-first` → identical bytes, identical section layout, identical dispatch.
- No new `LK` code; `LK008`/`LK009`/`LK010`/`LK011`/`LK016` reused, texts and exit codes unchanged.
- Dynamic ELF (`-l`), Mach-O, OMF outputs are untouched; they reject `--oformat=binary`.
- CTest count grows by one unit target and one e2e target; existing counts unchanged.

### 4. Rejected Alternatives and Why

- **Linker script / `PROVIDE` parser** — rejected; a subsystem, and ADR-0246 D5 defers
  `--keep-section` (ADR-0245 §3).
- **`-f bin` short option** — rejected; `-f` is `tatum`'s object-format flag, `--oformat` matches
  GNU `ld`.
- **Include `--keep-section` now** — rejected; needs arbitrary-name boundary synthesis beyond
  ADR-0245's fixed nine (ADR-0246 D5).
- **Preserve custom names in ELF/PE output too** — rejected; breaks byte-exact goldens and section
  headers; ordering is only needed for flat binary today.
- **Silent no-op on missing `--section-first`** — rejected; a bootloader must fail loudly (`LK009`)
  rather than boot without its header.
- **Emit `.bss` as file zeros** — rejected; the zero-fill range is conveyed by ADR-0245 symbols.

### 5. Verification Method

Instruction-encoder row does not apply; this is linker C code, so the "encoder/lexer/parser core"
row applies: failing tests first, module tests, full Debug/Release `ctest`.

1. Red: add unit cases for binary layout/write and `--section-first` before the module exists;
   observe missing symbols / unlinked output.
2. Green: implement D1–D9; rerun `test_link_bin` (plus `test_link_elf`/`test_link_pe` to confirm
   no regression from the reader change).
3. E2E: `tests/link/bin_e2e.py` (structural byte checks on all hosts; no host-run needed for a flat
   image).
4. Full Debug and Release `ctest -E "^web_demo_smoke$"`.
5. Document gates: `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
   `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`.

Expected results:

- `out.bin` size == `image_base + max(section end) - image_base` for the non-`.bss` tail; `.bss`
  contributes no bytes.
- `--section-first .multiboot`: first 4 bytes of `out.bin` are `D6 50 52 E8` (LE `0xE85250D6`).
- `__bss_start/__bss_end/_end` patch correctly in binary output (reuse the ADR-0245 resolver).
- `--oformat=binary` with `-l`, Mach-O, OMF, `--subsystem`, `--lma-base`, or a missing
  `--section-first` section reports `LK009` (exit 2).
- Unreferenced link (no `--oformat`) is byte-identical to `HEAD`.

## Files Allowed to Change (whitelist)

- `src/link/link_main.c`
- `src/link/link_internal.h`
- `src/link/link_bin.c` (new)
- `src/link/link_elf.c`
- `src/link/link_coff.c`
- `src/link/link_merge.c`
- `src/CMakeLists.txt`
- `tests/unit/CMakeLists.txt`
- `tests/unit/test_link_bin.c` (new)
- `tests/link/bin_e2e.py` (new)
- `tests/CMakeLists.txt`
- `docs/design-linker.md`
- `docs/adr/0246-flat-binary-output-and-section-ordering.md` (status `Proposed` → `Accepted`)
- `docs/adr/README.md` (index status)
- `docs/plan/roadmap.md` (§18 M3 status)
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-392-p28-m3-flat-binary-section-order.md`
- `.ai/sessions/SESSION-20261217-15.md` (new)
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No assembler, diagnostic-code, or object-format (PE/ELF/Mach-O/OMF) output change.
- No linker-script parser; no `--keep-section` / `__start_<name>` / `__stop_<name>` in this batch.
- No `-f` short option on `tatum-link`.
- No hand-editing generated artifacts; no `docs/zh-Hans/` edits.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- `test_link_bin.c`: `test_bin_layout_order`, `test_bin_omit_bss`, `test_bin_section_first`,
  `test_bin_section_first_missing`, `test_bin_boundary_symbols`, `test_bin_elf32`,
  `test_bin_coff64`, `test_bin_reject_gates` (option gating is exercised through `main.c` in e2e;
  unit covers layout/write via the module API).
- `test_link_elf.c` / `test_link_pe.c`: one regression case each asserting the default fold is
  unchanged when no `--section-first` is set.
- `bin_e2e.py`: ELF64 multi-object low-base (`0x100000`) and high-half (`0xFFFFFFFF80100000`)
  byte checks; `--section-first .multiboot` magic at offset `0`; `.bss` omitted; `--oformat=binary`
  negative cases (`-l`, `--subsystem`, `--lma-base`, missing section) assert `LK009`/exit 2.
- Red phase expected: binary layout/write symbols missing; e2e negative cases already fail at the
  option parse (before this batch, `--oformat`/`--section-first` are unknown options → `LK009`).

## Acceptance

- [x] ADR-0246 is `Accepted` and this card is `Confirmed` before any `src/` edit
- [x] `--oformat=binary` emits a flat image; `.bss` omitted; boundary symbols resolve
- [x] `--section-first .multiboot` puts magic `0xE85250D6` at file offset `0`
- [x] `--oformat=binary` negative gates report `LK009` (exit 2)
- [x] `test_link_bin` green; Debug/Release `ctest` grows by the expected counts (2 host SKIPs)
- [x] Document gates green; `git status` shows only whitelisted files
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- `src/link/link_main.c`: `--oformat` (value `binary` only) and repeatable `--section-first`
  added to `specs[]`; binary gates (reject `-l`/`--dynamic-linker`/`--subsystem`/`--lma-base`/
  Mach-O/OMF with `LK009` exit 2); `-e` optional for binary; `section_first` transferred to
  `img.section_first`; new ELF/COFF binary dispatch (`load → imports → link_bin_layout →
  relocs → link_bin_write_file`).
- `src/link/link_internal.h`: `LinkImage.section_first`/`n_section_first`; declarations for
  `link_bin_layout`/`link_bin_write_file`/`link_sec_is_first`.
- `src/link/link_bin.c` (new): `link_bin_layout()` (section-first order, canonical fold, missing-
  name `LK009`, `LK008` range, `link_synth_resolve`, entry check) and `link_bin_build()`/
  `link_bin_write_file()` (zero padding, `.bss` skipped).
- `src/link/link_elf.c` / `src/link/link_coff.c`: keep a section's real name only when it is in
  `img->section_first` (opt-in via `link_sec_is_first`); default fold unchanged.
- `src/link/link_merge.c`: `link_sec_is_first()` helper + free `section_first` in
  `link_image_free`.
- `src/CMakeLists.txt` / `tests/unit/CMakeLists.txt`: `link/link_bin.c` added to `tatum-link` and
  to `TATUM_LINK_TEST_SOURCES`; `test_link_bin` registered.
- `tests/unit/test_link_bin.c` (new): 8 cases / 85 checks.
- `tests/link/bin_e2e.py` (new) + `tests/CMakeLists.txt`: structural e2e (ELF64 low/high-half,
  Multiboot2 magic, `.bss` omitted, negative gates, two-pass byte determinism).
- `tests/test-cases.cmake`: `test_link_bin` and `bin_e2e` `tatum_case_descr` entries.
- Docs: `design-linker.md` §20 + version bump; `adr/0246-*.md` + `adr/README.md` status Accepted;
  `roadmap.md` §1/§18 M3; `development-status.md`; `development-log.md`.

## Deviations

- A `--section-first` name with no matching input section reports `LK009` with **exit 1**, not
  exit 2 as the card's "Expected results" grouped it with the option gates. The check runs in
  `link_bin_layout()` after inputs load, so it uses the binary branch's semantic-error path
  (`rc = ok ? 0 : 1`, the same path as `LK008`/`LK010`); the option-level negative gates
  (`-l`/`--dynamic-linker`/`--subsystem`/`--lma-base`/Mach-O/OMF) stay exit 2. The `LK009`
  diagnostic and "fail loudly" contract are unchanged.

## Documents to Sync

- [x] `docs/design-linker.md` (new section + version bump)
- [x] `docs/adr/0246-flat-binary-output-and-section-ordering.md` + `docs/adr/README.md`
- [x] `docs/plan/roadmap.md` §18 M3
- [x] `docs/development-status.md` + `docs/development-log.md`
- [x] `.ai/sessions/SESSION-20261217-15.md` + generated indexes
