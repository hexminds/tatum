---
title: "Extend tatum-link -g/--emit-symtab to PE images with -l DLL imports (L2)"
adr_id: ADR-0315
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0315 Extend `tatum-link -g/--emit-symtab` to PE Images with `-l` DLL Imports (L2)

- **Status**: Accepted (2027-01-02; approved by owner, implementing under `TC-538`)
- **Date**: 2027-01-02
- **Scope**: `src/link/link_main.c`, `tests/link/debug_passthrough_e2e.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/design-linker.md`, `docs/operations.md`, `docs/high-level-design.md`, `docs/technology-selection.md`, `docs/adr/README.md` (+ `docs/zh-Hans/` mirrors)
- **Related**: `ADR-0247` (opt-in `-g` / `--emit-symtab`), `ADR-0282` D7 (PE CodeView `.debug$S`/`.debug$T` passthrough), `ADR-0307` (widened `-g` + `-l` to dynamic Mach-O; §7 review trigger for dynamic ELF/PE `-g`), `ADR-0309` (PE CodeView `S_LABEL32` labels in `--disasm-symbols`), `TC-525` (`link_codeview.c` multi-object merge)
- **Technical selection sync**: to be synced in [`docs/technology-selection.md`](../technology-selection.md) §7 upon acceptance

## 1. Background and problem

1. `ADR-0307` / `TC-522` widened `tatum-link -g/--emit-symtab` with `-l` to dynamic Mach-O
   images while keeping `-l` rejected for ELF and PE (`LK009`, exit `2`) at
   `src/link/link_main.c:860-864`:
   ```c
   if (o->emit_debug && o->libs.n > 0 && fmt != FMT_MACHO) {
       diag_error_c("LK009", "tatum-link", 0,
                    "--emit-symtab is only valid for static ELF or PE output");
       usage_error = true;
   }
   ```
2. Downstream consumer `matum` (Windows hosted link path `write_tatum_batch_many` in
   `src/platform/windows/win_masm.c`) links `-g`-assembled `win64` COFF objects against
   system DLLs (`-l kernel32`). Passing `-g` to `tatum-link` currently fails immediately with
   `LK009`, blocking Windows debug-info forwarding parity with Linux (`matum` `TC-0363` /
   `2209f80`).
3. Code inspection of `tatum-link`'s PE pipeline shows no structural coupling between DLL
   import resolution and CodeView debug passthrough:
   - `src/link/link_coff.c:69-75,621-624,641-654` retains `.debug$S` / `.debug$T` by
     original name with characteristics `0x40000240` (`CNT_INITIALIZED_DATA | MEM_READ |
     LNK_INFO`) and records chunks via `link_cv_chunk_add()`.
   - `src/link/link_codeview.c` merges CodeView 8 streams independently of `.idata`.
   - `src/link/link_import.c` builds `.idata` (descriptors, ILT/IAT, hint/name table, jump
     stubs) independently of `.debug$S`/`.debug$T`.
   - `src/link/link_pe.c:16-19` already defines fixed PE section order placing `.idata`
     before `.debug$S` and `.debug$T`.

## 2. Decision

### D1. Scope and option gating

- Accept `-g` / `--emit-symtab` for **PE32 / PE32+ output with `-l <lib>`** (DLL imports
  and/or static archives), alongside static PE (`ADR-0282` D7), static ELF64/ELF32
  (`ADR-0247`), and static/dynamic Mach-O (`ADR-0306`, `ADR-0307`).
- In `src/link/link_main.c:860-864`, change the gate condition from:
  ```c
  if (o->emit_debug && o->libs.n > 0 && fmt != FMT_MACHO)
  ```
  to:
  ```c
  if (o->emit_debug && o->libs.n > 0 && fmt != FMT_MACHO && fmt != FMT_COFF)
  ```
  and update the diagnostic message to:
  ```c
  "--emit-symtab is only valid for static ELF output"
  ```
- Every other `-g` gate remains unchanged:
  - Dynamic **ELF** (`-l` with ELF output) still reports `LK009` (exit `2`).
  - OMF output, `--target=kex`, `-T`/`--script`, and `--oformat=binary` still report
    `LK009` (exit `2`).
  - Default stays **off**: without `-g`, every PE image (with or without `-l`) stays
    byte-for-byte identical.

### D2. Debug section and import table behavior

- No changes to PE writer layout, `.idata` construction, or CodeView merging logic.
- `.idata` holds import descriptors, ILT/IAT, hint/name table and DLL names as before;
  `.debug$S` / `.debug$T` follow `.idata` in the existing `build_order()` table
  (`src/link/link_pe.c:18-19`).
- `tatum --disasm --disasm-symbols` reads `S_LABEL32` labels from `.debug$S` (`ADR-0309`)
  on the resulting PE image without modification.
- No COFF symbol table (`PointerToSymbolTable` / `NumberOfSymbols`) is synthesized for PE
  images, and no `.edata` / `.idata` entries are fabricated inside `.debug$S`.

### D3. Diagnostics

- No new diagnostic codes and no new call sites; reuse `LK009` (option gate).
- The message on `src/link/link_main.c:862` changes from
  `"--emit-symtab is only valid for static ELF or PE output"` to
  `"--emit-symtab is only valid for static ELF output"`.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep PE `-g` + `-l` rejected (`ADR-0307` D1 status quo) | Blocks `matum` Windows `-g` forwarding even though `link_coff.c`, `link_codeview.c`, `link_import.c` and `link_pe.c` already separate `.debug$S`/`.debug$T` from `.idata` cleanly. |
| Widen the same ADR to dynamic ELF `-g` | ELF dynamic images use a distinct symbol model (`.dynsym` / `.rela.dyn` / `.symtab` interaction) not yet designed or verified; one format class per ADR matches `ADR-0307` §3. |
| Gate `-g` + `-l` specifically on `-l kernel32` or system DLL names | Fragile special-casing; PE import descriptors work identically for any DLL or static `.lib` archive. |
| Synthesize a COFF symbol table (`PointerToSymbolTable`) or import records inside `.debug$S` | Out of scope; `ADR-0282` D7 and `ADR-0309` D3 deliberately keep PE debug output limited to CodeView passthrough sections. |

## 4. Complete examples (positive and negative)

**Positive — PE32+ executable importing `kernel32.dll` with CodeView passthrough:**

```sh
tatum --syntax=masm -f win64 -g -o dbg.obj dbg.asm
tatum-link -g --image-base 0x400000 -e matum_start --subsystem console -o dbg.exe dbg.obj -l kernel32
tatum --disasm --disasm-symbols --color=never dbg.exe
```

Expected:
- `tatum-link` exits `0`.
- `dbg.exe` contains both `.idata` (non-zero Import Directory / IAT data directories) and
  `.debug$S` (CodeView 8 signature `4`).
- On Windows, `dbg.exe` runs with the expected exit code.
- Without `-g`, `dbg.exe` contains `.idata` and no `.debug$S`/`.debug$T` (byte-identical to
  existing output).

**Negative — combinations that must keep failing:**

```sh
tatum-link -g -l c -o app.elf app.o             # LK009, exit 2: "only valid for static ELF output"
tatum-link -g --oformat=binary -o app.bin app.o # LK009, exit 2
tatum-link --target=kex --image-base=0x400000 -g -o app.kex app.obj  # LK009, exit 2
```

## 5. Compatibility and impact

- **Byte compatibility**: all non-`-g` output (PE, ELF, Mach-O, OMF, flat binary) and all
  existing static `-g` output stay byte-for-byte identical.
- **CLI contract**: widens accepted `-g` + `-l` to include PE (`FMT_COFF`); narrows the
  remaining `LK009` message at `src/link/link_main.c:862` to `"--emit-symtab is only valid
  for static ELF output"`.
- **Tests**: update `tests/link/debug_passthrough_e2e.py` (update the dynamic ELF assertion
  message and add a PE `-g` + `-l kernel32` positive check with structural assertions on
  `.idata` + `.debug$S` and a Windows-host execution check). Update
  `tests/test-cases.cmake` `PURPOSE` if needed and regenerate `docs/test-cases.md`.
- **Documentation**: update `docs/design-linker.md`, `docs/operations.md`,
  `docs/high-level-design.md`, `docs/technology-selection.md`, `docs/adr/README.md` (and
  `docs/zh-Hans/` mirrors when accepted).

## 6. Consequences

**Positive**

- Unblocks `matum` Windows `-g` forwarding in `write_tatum_batch_many()`.
- Minimal, surgical change (one condition + one diagnostic string) reusing existing
  `link_coff.c`, `link_codeview.c`, `link_import.c`, and `link_pe.c` machinery.
- Closes the PE portion of the `ADR-0307` §7 review trigger.

**Negative**

- Does **not** emit a `.pdb` file, a PE Debug Directory entry (`IMAGE_DIRECTORY_ENTRY_DEBUG`),
  or a COFF symbol table; consumers that only read PDBs or `PointerToSymbolTable` will still
  see no symbols.
- Does **not** lift the dynamic ELF `-g` + `-l` restriction (still deferred).
- Does **not** record import thunks / IAT slots as synthetic CodeView `S_LABEL32` symbols.

## 7. Review triggers

- Revisit when a Windows debugger consumer requires a `IMAGE_DIRECTORY_ENTRY_DEBUG` directory
  entry or standalone `.pdb` output alongside `.debug$S`/`.debug$T`.
- Revisit when dynamic ELF `-g` (`-l` with ELF output) is requested.
- Revisit if any multi-object PE `-g` + `-l` link exhibits relocation or section-ordering
  conflicts between `.idata` and `.debug$S`/`.debug$T` (e.g. `SECREL`/`SECTION` fixups).

## 8. Basis

- Handoff: `MATUM-20270102-pe-debug-lk009-and-io003.md` (2027-01-02; receipt filed at
  `matum/.ai/inbox/TATUM-20270102-pe-debug-lk009-and-io003-receipt.md`).
- Code: `src/link/link_main.c:860-864`, `src/link/link_coff.c:69-75,621-624,641-654`,
  `src/link/link_pe.c:16-19,608-611`, `tests/link/debug_passthrough_e2e.py:477-480`.
- Prior ADRs: `ADR-0247`, `ADR-0282` D7, `ADR-0307` D1/§3/§7, `ADR-0309`.
