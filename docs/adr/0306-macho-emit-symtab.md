---
title: "Extend tatum-link -g/--emit-symtab to static Mach-O images (L2)"
adr_id: ADR-0306
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0306 Extend `tatum-link -g/--emit-symtab` to Static Mach-O Images (L2)

- **Status**: Accepted (2027-01-02; design approved by owner, implemented by `TC-521`)
- **Date**: 2027-01-02
- **Scope**: `src/link/link_main.c`, `src/link/link_macho.c`, `src/link/link_macho_out.c`, `src/link/link_internal.h` (reuse only), `tests/link/macho_symtab_e2e.py` (new), `tests/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/technology-selection.md` §7.5, `docs/operations.md`, `docs/high-level-design.md`, `docs/design-object-files.md` (+ `docs/zh-Hans/` mirrors), `docs/adr/README.md`
- **Related**: `ADR-0247` (§2 D1/D2/D3/D8/D9, §5 review trigger for Mach-O), `ADR-0272` (all-zero `LC_SYMTAB`/`LC_DYSYMTAB` placeholders for static `MH_EXECUTE`), `ADR-0304` / `ADR-0305` (`--disasm --disasm-symbols` reads native `LC_SYMTAB`), `TC-310`, `TC-520`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.5

## 1. Background and problem

1. `ADR-0247` D1 introduced opt-in `-g` / `--emit-symtab` on `tatum-link`, but D2 restricts it to static ELF64 `ET_EXEC`; `src/link/link_main.c:858-862` rejects Mach-O with `LK009` (exit 2).
2. `ADR-0272` made dyld accept static `MH_EXECUTE` images by emitting 24-byte all-zero `LC_SYMTAB` and 80-byte all-zero `LC_DYSYMTAB`, so `tatum-link` Mach-O executables carry **no symbol table** in the default path.
3. `TC-520` / `ADR-0305` added opt-in `--disasm-symbols`, which reads native `LC_SYMTAB`. It shows labels for `tatum -f macho64` objects and clang-linked Mach-O images (verified with `otool -tV`), but `tatum-link -g` cannot produce a Mach-O image that the new feature can inspect.
4. `ADR-0247` §5 explicitly lists "a consumer needs `.symtab` for ... Mach-O → extend D2" as a review trigger. This ADR is that slice, scoped to **native Mach-O symbol-table emission only** (no DWARF passthrough / debug map).
5. Current baseline (`ADR-0282` D8, `TC-465`) extended `-g` to static ELF32 and PE (CodeView) while explicitly keeping Mach-O rejected with `LK009`, because Mach-O's DWARF writer hard-wires section-relative addresses without relocations and its reader drops `__debug_*` sections. That rationale applies to **debug-section passthrough**, not to native `LC_SYMTAB` emission; this ADR partially supersedes `ADR-0282` D8 for static Mach-O symbol tables while leaving Mach-O DWARF passthrough rejected.

## 2. Decision

### D1. Opt-in scope and option gating

- Extend `-g` / `--emit-symtab` to **static Mach-O `MH_EXECUTE`** output (64-bit x86_64 primary; 32-bit i386 uses 12-byte `nlist` when values fit). Default remains **off**: without `-g`, every Mach-O output is byte-for-byte identical to today, including the all-zero `LC_SYMTAB`/`LC_DYSYMTAB` asserted by `macho64_e2e.check_static` (`ADR-0272`).
- Reject with `LK009` (exit 2), reusing the existing diagnostic: `-g` with dynamic Mach-O (`img->n_imports > 0` or `-l` libraries), ELF32, OMF, `--oformat=binary`, or any non-static configuration. The `--emit-symtab` error messages in `src/link/link_main.c:858-862` are updated to mention ELF64 and static Mach-O.
- Mach-O `-g` means **native symbol table emission** only; ELF DWARF `.debug_*` passthrough (`ADR-0247` D4/D5) stays ELF64-only, and Mach-O debug maps / DWARF are a review trigger (§7).

### D2. Reuse `LinkDbgSym` and `link_dbg_sym_add()`

`LinkImage.emit_debug`, `LinkDbgSym` and `link_dbg_sym_add()` (`src/link/link_image.c:305`) already carry a real symbol name, output section, section offset, bind, and type. Under `img->emit_debug`, both Mach-O input readers (`link_macho.c` 32-bit and 64-bit) call `link_dbg_sym_add()` when a symbol is resolved into an output section (`MACHO_N_SECT` with `map[nsect-1].out >= 0`), passing the **real** `sname` from the input string table instead of the synthesized local key `link_sym_local_name()` (`@obj.idx`). STAB entries, `N_INDR`, undefined/absolute symbols, and empty names are excluded; names longer than 255 bytes are skipped. The merge layer and `LinkSym` semantics are untouched.

### D3. Native `nlist` / `nlist_64` synthesis

In `src/link/link_macho_out.c`, under `img->emit_debug`, build a symbol array from `img->dbg_syms`:

- Output sections actually emitted by the writer receive 1-based Mach-O section numbers (`__text`, `__const`, `__stubs`, `__data`, `__bss`, `__got` in write order, skipping absent ones); symbols in sections with no Mach-O section number are skipped.
- `n_strx` = offset into the adjacent string table (leading `'\0'`, deduplicated names); `n_type` = `N_SECT (0x0e) | (bind == 0 ? 0 : N_EXT (0x01))`; `n_sect` = mapped section number; `n_desc` = 0; `n_value` = `image_base + sec->rva + off` (64-bit) or truncated to 32 bits for 32-bit output.
- Local symbols (`bind == 0`) precede external/weak symbols (`bind != 0`), matching `ADR-0247` D3 ordering. `LC_SYMTAB` fields are `symoff`, `nsyms`, `stroff`, `strsize`; `LC_DYSYMTAB` sets `ilocalsym = 0`, `nlocalsym`, `iextdefsym`, `nextdefsym` and keeps all other fields zero.
- This layout is directly consumable by both `otool -tV` and `tatum --disasm --disasm-symbols` (`ADR-0305`: `N_SECT`, non-STAB, `n_sect` mapped to executable section VA ranges).

### D4. `__LINKEDIT` layout and code signature

Extend `MachLayout` with `symoff`, `nsyms`, `stroff`, `strsize`, `ilocalsym`, `nlocalsym`, `iextdefsym`, `nextdefsym`. Under `-g`, `__LINKEDIT` is laid out in order as `bind_data` → `nlist` array (8-byte aligned) → string table → 16-byte pad → `LC_CODE_SIGNATURE` blob. `LC_CODE_SIGNATURE`'s `sig_off`/`sig_size` and the ad-hoc signature are recomputed by the existing `build_signature(out, L.sig_off, &sig)` over the full file including the new symbol bytes. `link_filesize` / `link_vmsize` and the `LK022` 32-bit overflow checks cover the new offsets. No new load commands are added; `ncmds` / `sizeofcmds` are unchanged.

### D5. Diagnostics

No new `LK` code. Reuse `LK009` (option gating), `LK018` (malformed input symbol/section), `LK022` (layout overflow or offset mismatch), `LK011` (output write failure).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Emit `LC_SYMTAB` by default for static Mach-O | Breaks every existing Mach-O Golden and the `ADR-0272` all-zero `LC_SYMTAB`/`LC_DYSYMTAB` assertions; opt-in preserves byte-identical default output. |
| Have `--disasm-symbols` read `.tatum.symtab` reflection metadata instead | Only covers `tatum` reflection objects, not native Mach-O tooling (`otool -tV`), and conflates reflection metadata with symbol tables; violates the `ADR-0305` native-container contract. |
| Extend ELF `.debug_*` DWARF passthrough to Mach-O in the same slice | Mach-O has no ELF section headers and `tatum-link` has no Mach-O DWARF debug-map writer; mixing it here would multiply scope and risk. Deferred as a review trigger. |
| Support `-g` on dynamic Mach-O (`n_imports > 0`) now | External defined symbols would interact with bind opcodes and `__LINKEDIT` dyld info layout; static-only keeps the slice verifiable on macOS (ADR-0272 static runtime assertion) and matches `ADR-0247` D2's incremental pattern. |
| Shell out to `otool` / `ld` to synthesize symbols | Violates INV-05 (C11 stdlib + CMake only) and INV-08 (cross-OS identical bytes). |

## 4. Examples

**Positive — opt-in native Mach-O symbol table (static `MH_EXECUTE`):**

```sh
tatum -g -f macho64 -o app.o app.asm
tatum-link -g -e _start -o app app.o
tatum --disasm --disasm-symbols --color=never app
otool -tV app   # macOS: same function labels at the same virtual addresses
```

**Negative — forbidden changes and rejected option combinations:**

```text
"tatum-link emits LC_SYMTAB for every Mach-O image"          # WRONG: -g is opt-in
"tatum-link -g on dynamic Mach-O / ELF32 / binary succeeds"  # WRONG: LK009 exit 2
"tatum --disasm-symbols reads .tatum.symtab reflection"      # WRONG: native LC_SYMTAB only
```

```c
/* Forbidden: emitting Mach-O symbols without updating the ad-hoc code signature */
if (img->emit_debug) write_symtab(out);  /* WRONG: sig_off/sig_size must follow __LINKEDIT */
```

## 5. Compatibility and impact

- **Byte compatibility**: without `-g`, no Mach-O byte changes; all existing `macho64_struct`, `macho64_e2e`, `golden_*`, and `--show-config` Goldens remain untouched.
- **CLI contract**: `-g` / `--emit-symtab` is already a public `tatum-link` option; only its accepted format set widens from static ELF/PE (`ADR-0247`, `ADR-0282`) to include static Mach-O. The format-gate message in `src/link/link_main.c:858` changes from `"--emit-symtab is only valid for ELF or PE output"` to `"--emit-symtab is only valid for ELF, PE or static Mach-O output"`; `tests/link/debug_passthrough_e2e.py:343-346` is updated to assert the new message and to test dynamic Mach-O `-g` (`LK009`) instead of static Mach-O `-g`, while keeping ELF32/PE/binary/dynamic/kex negative coverage. Existing `LK009` negative cases for OMF/binary/dynamic links remain.
- **Generated artifacts**: `docs/test-cases.md` regenerated for the new CTest case; `docs/diagnostics.md` regenerated for two reused `LK022` call sites (32-bit symbol overflow, symbol-table offset mismatch), 1898 → 1900 call sites, no new codes.
- **Cross-platform**: `TC-521` structural assertions run on every host; macOS runtime and `otool -tV` comparisons are gated on `sys.platform == "darwin"` (matching existing `macho64_e2e` host guards).

## 6. Consequences

**Positive**

- `tatum-link -g` produces a Mach-O executable whose function labels appear in `tatum --disasm --disasm-symbols` and `otool -tV` at the same addresses; `ADR-0247` §5's Mach-O review trigger is answered for static `MH_EXECUTE`.
- Reuses `LinkDbgSym` and `link_dbg_sym_add()` from `ADR-0247`; no new diagnostic codes, no external tools, no default-path changes.

**Negative**

- Dynamic Mach-O, OMF, and Mach-O DWARF debug maps remain out of scope (PE/COFF and ELF32 `-g` are already covered by `ADR-0282`).
- One more conditional layout branch in `link_macho_out.c`, checked against macOS dyld and `otool` on a real host.

## 7. Review triggers

- Revisit D1 for dynamic Mach-O (`n_imports > 0`), PE/COFF, or `--oformat=binary` symbol emission.
- Revisit D2/D4 for Mach-O DWARF `.debug_*` passthrough, `N_INDR`/`N_STAB` symbols, or external/weak symbol grouping required by `lldb`.
- Revisit if `tatum --disasm` gains a structured output mode where symbol label rows need a distinct schema.

## 8. Verification

- `macho_symtab_e2e` (`tests/link/macho_symtab_e2e.py`, new CTest): assemble `tatum -f macho64 -g` with `_start`/`helper`/`gval`, link `tatum-link -g -e _start`, parse `LC_SYMTAB`/`LC_DYSYMTAB`/string table/nlist_64 entries and assert names, `N_SECT`, `n_sect`, `n_value` against `__TEXT,__text` and `__DATA,__data` section addresses; assert all `__LINKEDIT` offsets in range and ad-hoc `LC_CODE_SIGNATURE` structure; assert `-g` on dynamic Mach-O (`-l system`), OMF and `--oformat=binary` reports `LK009` exit 2; assert default (no `-g`) `LC_SYMTAB` remains all zero.
- On macOS: run the `-g` executable (expect the fixture's exit code, e.g. 42), compare `otool -tV` labels with `tatum --disasm --disasm-symbols --color=never` output, and check `otool -l` accepts `LC_DYSYMTAB`.
- Full `python tools/verify.py --force` (9/9 gates, Debug + Release CTest), `python tools/format.py --check`, `python tools/doc_version.py --check`, `python tools/gen_test_docs.py --check`.
- **Actual results (`TC-521`)**: `macho_symtab_e2e` green (red phase failed with `LK009` on static Mach-O `-g`); on macOS 11.7.11 (x86_64), `otool -l` reports `LC_SYMTAB` (`nsyms 3`, `symoff 8192`, `stroff 8240`, `strsize 20`) and `LC_DYSYMTAB` (`nextdefsym 3`), the `-g` image exits 42, and `otool -tV` / `tatum --disasm --disasm-symbols` agree on `_start` at `0x100000310` and `helper` at `0x100000321`. `tests/link/debug_passthrough_e2e.py` was synced to the widened format-gate message; `docs/diagnostics.md` regenerated (625 codes, 1900/1900 call sites, no new codes).

## 9. Basis

- `ADR-0247` §2 D1/D2/D3/D8/D9 and §5; `ADR-0282` D8 (Mach-O DWARF passthrough rejection rationale); `ADR-0272` decision items 2–3 and compatibility section; `ADR-0304` §2.3; `ADR-0305` §1/§5; `TC-520` fact clarification that `tatum-link` executables carry no symbol table.
- Code: `src/link/link_main.c:858-862`, `src/link/link_macho.c:628-706`, `src/link/link_image.c:299-320`, `src/link/link_macho_out.c:292-440,609-875`, `src/link/link_internal.h:140-146,280-285`, `tests/link/macho64_e2e.py:233-303`, `src/disasm_symbols.c`.
