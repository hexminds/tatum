---
title: "Extend tatum-link -g/--emit-symtab to dynamic Mach-O images (L2)"
adr_id: ADR-0307
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0307 Extend `tatum-link -g/--emit-symtab` to Dynamic Mach-O Images (L2)

- **Status**: Accepted (2027-01-02; design approved by owner, implemented by `TC-522`)
- **Date**: 2027-01-02
- **Scope**: `src/link/link_main.c`, `src/link/link_macho_out.c`, `tests/link/macho_symtab_e2e.py`, `tests/link/debug_passthrough_e2e.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/design-linker.md`, `docs/operations.md`, `docs/high-level-design.md`, `docs/technology-selection.md`, `docs/guide-user-manual.md` (+ `docs/zh-Hans/` mirrors), `docs/adr/README.md`
- **Related**: `ADR-0306` (static Mach-O `-g`; D1 and §7 defer dynamic Mach-O), `ADR-0272` (all-zero `LC_SYMTAB`/`LC_DYSYMTAB` and `LC_DYLD_INFO_ONLY` for Mach-O `MH_EXECUTE`), `ADR-0221` (dynamic Mach-O `__stubs`/`__got` + eager bind opcodes), `ADR-0247` (D1/D2/D3), `ADR-0305` (`--disasm-symbols`), `TC-521`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.6

## 1. Background and problem

1. `ADR-0306` / `TC-521` widened `-g` / `--emit-symtab` to static Mach-O `MH_EXECUTE`
   (`LC_SYMTAB` / `LC_DYSYMTAB`, native `nlist`), but D1 and §7 explicitly defer **dynamic**
   Mach-O (`-l <dylib>`, `img->n_imports > 0`). `src/link/link_main.c:862` rejects `-g` with
   any `-l` via `LK009` (message `--emit-symtab is only valid for static ELF output`), so a
   dynamic Mach-O link with `-g` fails before any input is read.
2. `tatum-link -l system` already produces valid dynamic Mach-O executables (`macho64_e2e`
   fixture `macho64_system_exit.asm`): `__stubs`/`__got` plus eager `LC_DYLD_INFO_ONLY` bind
   opcodes, and an all-zero `LC_SYMTAB`/`LC_DYSYMTAB` (`ADR-0272`). `compute_layout()` already
   places `symoff` after `bind_size`, and `build_signature()` hashes every byte up to `sig_off`,
   so the dynamic layout path for symbols is structurally in place.
3. What is missing for a native dynamic symbol table is (a) the CLI gate and (b) the trailing
   undefined-symbol range: a dynamic image's imports are not represented in the nlist array or
   in `LC_DYSYMTAB` (`iundefsym` / `nundefsym`). Defined symbols are already collected by
   `ADR-0306` D2/D3.

## 2. Decision

### D1. Scope and option gating

- Accept `-g` / `--emit-symtab` for **dynamic Mach-O `MH_EXECUTE`** (`-l <dylib>` given;
  `img->n_imports > 0`) in addition to static Mach-O (`ADR-0306`), static ELF64/ELF32 and
  static PE (`ADR-0247`, `ADR-0282`). Every other `-g` gate stays: OMF, `--target=kex`,
  `-T`/`--script`, `--oformat=binary`, and `-l` with **ELF or PE** output still report `LK009`
  (exit 2).
- `src/link/link_main.c`: narrow `o->emit_debug && o->libs.n > 0` to `fmt != FMT_MACHO` and
  update its message to `"--emit-symtab is only valid for static ELF or PE output"` (the old
  wording named static ELF only); because Mach-O is no longer static-only, the format gate
  message becomes `"--emit-symtab is only valid for ELF, PE or Mach-O output"`. Update the
  `-g` help line to mention native `LC_SYMTAB` for Mach-O.
- Default stays **off**: without `-g`, every dynamic Mach-O byte remains identical, including
  the all-zero `LC_SYMTAB` / `LC_DYSYMTAB` (`ADR-0272`) asserted by `macho64_e2e.check_dynamic`.

### D2. Defined and undefined nlist entries

- Defined symbols are unchanged from `ADR-0306` D3 (`build_macho_symtab()`): locals first,
  `n_type = N_SECT | N_EXT` for external/weak, `n_sect` = 1-based emitted section number,
  `n_desc = 0`, `n_value = image_base + sec->rva + off`, deduplicated string table.
- Undefined external entries are appended **after** the external defined group, one per
  `img->imports[i]`: `n_type = N_UNDF (0x00) | N_EXT (0x01)`, `n_sect = 0` (`NO_SECT`),
  `n_desc = (ordinal & 0xFF) << 8` where `ordinal = needed_ordinal(img, imp->dll)` (1-based
  `LC_LOAD_DYLIB` order, the same helper `make_bind()` uses), `n_value = 0`, `n_strx` into the
  same string table.
- Names use the same filter as defined symbols (non-empty, ≤ 255 bytes, printable ASCII);
  duplicate undefined names keep the first entry. If `needed_ordinal()` returns ≤ 0 the entry
  is skipped silently: `make_bind()` already reports `LK022` for an import without a dylib
  ordinal during `compute_layout()`, so no new diagnostic call site is introduced.
- Both widths: 64-bit `nlist_64` (16 bytes) and 32-bit `nlist` (12 bytes, `n_value` is 0 for
  undefined entries).

### D3. `LC_DYSYMTAB` ranges

- `MachLayout` gains `iundefsym`, `nundefsym`. Under `-g`: `ilocalsym = 0`, `nlocalsym`,
  `iextdefsym = nlocalsym`, `nextdefsym`; `iundefsym = nlocalsym + nextdefsym` **only when
  `nundefsym > 0`**, otherwise 0 so static `-g` output stays byte-identical to `ADR-0306`; the
  remaining 12 fields stay zero. Without `-g` all 18 fields stay zero (`ADR-0272`).
- No indirect symbol table is synthesized (`indirectsymoff = nindirectsyms = 0`): dynamic
  Mach-O links eagerly through `LC_DYLD_INFO_ONLY` bind opcodes and has no lazy binding or
  indirect-symbol consumer in this toolchain (review trigger in §7).

### D4. Layout, signature and compatibility

- `__LINKEDIT` order is unchanged: bind data → nlist array (8-byte aligned) → string table →
  16-byte pad → ad-hoc `LC_CODE_SIGNATURE`. `compute_layout()` already accounts for
  `bind_size` before `symoff`; no new load commands, `ncmds` / `sizeofcmds` unchanged.
- `build_signature()` hashes the full file up to `sig_off`, so CodeDirectory page hashes cover
  the bind opcodes, the nlist array and the string table; no extra signing work is needed.
- Static Mach-O `-g` output and all non-`-g` output remain byte-identical.

### D5. Diagnostics

- No new diagnostic codes and no new call sites: reuse `LK009` (option gate), `LK022`
  (existing `make_bind` / layout paths) and `LK011` (write failure). `docs/diagnostics.md`
  expects no drift; regenerate only if its `--check` reports a call-site change.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep undefined symbols out (defined-only `N_SECT` entries, `nundefsym = 0`) | A dynamic native symbol table without its imports shows nothing for `nm -u` / `otool -Iv` and disagrees with `ld64` output; the imports list and `needed_ordinal()` already exist, so emitting `N_UNDF` entries costs one loop plus one `LC_DYSYMTAB` pair. |
| Widen the same slice to dynamic ELF and PE `-g` | Different symbol models (`.dynsym` / `.rela.dyn`, PE import descriptors) and separate review triggers; one format class per ADR keeps verification honest on hosts that can actually run the image. |
| Synthesize an indirect symbol table (`indirectsymoff` / `nindirectsyms`) for `__stubs` / `__got` | No consumer in this toolchain: stubs jump through `__got` bound eagerly by `LC_DYLD_INFO_ONLY`; adding an unused table expands layout and validation surface. |
| Emit lazy bind opcodes / export trie so tools show lazy imports | Out of scope; the linker deliberately uses eager binding (`ADR-0221` D3) and no export trie. |
| Gate `-g` on `img->n_imports > 0` after input load instead of on `-l` | Option validation must stay before any file I/O so invalid combinations remain `LK009` exit 2 with no partial output; `-l` is the only source of Mach-O imports. |

## 4. Complete examples (positive and negative)

**Positive — opt-in native symbol table for a dynamic Mach-O executable:**

```sh
tatum -g -f macho64 -o app.o app.asm
tatum-link -g -l system -e _start -o app app.o
tatum --disasm --disasm-symbols --color=never app
otool -l app    # macOS: LC_SYMTAB + LC_DYSYMTAB with nundefsym 1
otool -tV app   # macOS: same labels as --disasm-symbols for __TEXT,__text
```

```text
# nlist_64 tail for `extern _exit` (libSystem ordinal 1):
#   n_type 0x01 (N_UNDF|N_EXT), n_sect 0, n_desc 0x0100, n_value 0
# LC_DYSYMTAB: iundefsym = nlocalsym + nextdefsym, nundefsym = 1
```

**Negative — forbidden changes and combinations that must keep failing:**

```sh
tatum-link -g -l c -o app.elf app.o          # WRONG: dynamic ELF keeps LK009 exit 2
tatum-link -g --oformat=binary -o app.bin app.o   # WRONG: binary keeps LK009 exit 2
tatum-link -l system -e _start -o app app.o  # without -g: LC_SYMTAB/LC_DYSYMTAB stay all zero
```

```c
/* Forbidden: writing undefined entries before the external defined ones */
for (import) put_undef();  /* WRONG: breaks LC_DYSYMTAB locals/extdefs/undefs contiguity */
```

## 5. Compatibility and impact

- **Byte compatibility**: without `-g`, no Mach-O byte changes; static `-g` output unchanged;
  existing `macho64_e2e`, `macho32_e2e`, `macho64_struct`, `macho_symtab_e2e` static checks and
  Goldens stay untouched.
- **CLI contract**: widens the accepted `-g` + `-l` combination to Mach-O output only; the
  remaining `-l` + `-g` rejections (ELF/PE) get `--emit-symtab is only valid for static ELF or
  PE output`, and the format-gate message becomes `--emit-symtab is only valid for ELF, PE or
  Mach-O output`.
  `tests/link/debug_passthrough_e2e.py` drops its dynamic-Mach-O negative case (now a
  positive), keeps the ELF dynamic / OMF / binary / kex negatives and the format-gate message
  assertion. `tests/link/macho_symtab_e2e.py` gains the dynamic case. `tests/test-cases.cmake`
  `PURPOSE` texts for both cases are updated and `docs/test-cases.md` is regenerated.
- **Generated artifacts**: `docs/test-cases.md` (no new CTest name; CTest count unchanged);
  `docs/diagnostics.md` expected unchanged.
- **Cross-platform**: structural assertions run on every host; macOS runtime and `otool`
  comparisons are gated on `sys.platform == "darwin"` (matching `macho64_e2e`).

## 6. Consequences

**Positive**

- `tatum-link -g -l system` yields dynamic Mach-O executables with a native symbol table
  (defined `N_SECT` symbols plus `N_UNDF` imports with library ordinals) consumable by
  `otool -tV`, `otool -l`, `nm`, and `tatum --disasm --disasm-symbols`; closes the first
  review trigger of `ADR-0306` §7 for the 64/32 dynamic path.
- Reuses `LinkDbgSym` / `build_macho_symtab()`, `needed_ordinal()` and `make_bind()`; no new
  diagnostic codes, no external tools, no default-path changes.

**Negative**

- Undefined entries carry only the library ordinal (no weak-import flag, no `N_DYNAMIC_LOOKUP`
  / `N_ARM_THUMB_DEF`-style markers); no indirect symbol table, no STAB ordering, no lazy
  binding.
- Dynamic ELF/PE `-g` and Mach-O DWARF debug maps remain rejected/deferred.

**Verification**

- `macho_symtab_e2e` (`tests/link/macho_symtab_e2e.py`) dynamic section: assemble the dynamic
  fixture, link `-g -l system`, assert `LC_SYMTAB` nlist entries for `_start`/`helper`
  (`N_SECT|N_EXT`, `__TEXT,__text`), `gval` (`__DATA,__data`) and `_exit`
  (`N_UNDF|N_EXT`, `n_sect 0`, `n_desc 0x0100`, `n_value 0`), `LC_DYSYMTAB` ranges, `__LINKEDIT`
  bounds, CodeDirectory page hashes; without `-g` the dynamic image keeps all-zero
  `LC_SYMTAB`/`LC_DYSYMTAB`; on macOS run the image (exit 42) and compare `otool -l` /
  `otool -tV` labels with `--disasm-symbols`.
- Full `python tools/verify.py --force` (9/9 gates, Debug + Release CTest),
  `python tools/format.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/doc_version.py --check`.
- **Actual results (`TC-522`, 2027-01-02)**: red phase `macho_symtab_e2e` failed
  `dynamic link -g failed: LK009`; green phase `macho_symtab_e2e`, `debug_passthrough_e2e`,
  `macho64_e2e`, `macho32_e2e` all pass. On macOS 11.7.11 (x86_64) the `-g -l system` fixture
  reports `LC_SYMTAB` (`symoff 8208`, `nsyms 4`, `stroff 8272`, `strsize 26`) and
  `LC_DYSYMTAB` (`nextdefsym 3`, `iundefsym 3`, `nundefsym 1`), `nm -u` prints `U _exit`, the
  image exits 42, and `otool -tV` / `--disasm-symbols` agree on `_start` at `0x1000003b0` and
  `helper` at `0x1000003bf`. `python tools/verify.py --force`: 9/9 gates OK; Debug CTest 348
  (343 passed, 5 expected SKIPs, 0 failed); Release `build.py -c release --test` 348 (343
  passed, 5 expected SKIPs). `docs/test-cases.md` regenerated (349 cases);
  `docs/diagnostics.md` unchanged (625 codes / 1900 call sites).

## 7. Review triggers

- Revisit D3 when a consumer needs the indirect symbol table (`__stubs` / `__got` section
  `reserved1` indirect indexes) or lazy binding / chained fixups.
- Revisit D2 when weak imports (`N_WEAK_REF`), two-level / weak-definition grouping,
  `N_INDR`, STAB entries, or `N_DYNAMIC_LOOKUP` ordinals are required by `lldb` or `otool`.
- Revisit D1 for dynamic ELF/PE `-g`, Mach-O DWARF debug maps, or a structured `--disasm`
  output mode.

## 8. Basis

- `ADR-0306` D1/D3/§7; `ADR-0272` decision items 2–3; `ADR-0221` D3 (eager bind opcodes);
  `ADR-0247` D1/D2/D3.
- Code: `src/link/link_main.c:463-464,857-868`, `src/link/link_macho_out.c:69-98,248-300,
  305-388,512-544,869-893,951-976`, `src/link/link_macho_dyn.c:651,676`,
  `tests/link/macho_symtab_e2e.py`, `tests/link/debug_passthrough_e2e.py:343-357`,
  `tests/link/macho64_e2e.py:285-303`.
- Owner selection 2027-01-02: continuation after `TC-521` chose "Dynamic Mach-O `-g`".
