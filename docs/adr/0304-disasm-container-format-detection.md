---
title: "Add container-format detection to tatum --disasm (L2)"
adr_id: ADR-0304
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: decision
source_of_truth: true
---

# ADR-0304 Add Container-Format Detection to `tatum --disasm` (L2)

- **Status**: Accepted (2027-01-01; design approved, implemented by `TC-517` on 2027-01-01)
- **Date**: 2027-01-01
- **Scope**: `src/disasm_container.c` / `.h` (new), `src/disasm_cmd.c` / `.h`, `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`, `src/CMakeLists.txt`, `docs/design-disassembler.md` §1/§9, `docs/operations.md`, `tests/disasm/container_formats.py`, `tests/test-cases.cmake`
- **Related**: `matum/.ai/inbox/MATUM-20270101-disasm-container-formats.md`, ADR-0053 (shared instruction tables), ADR-0058 (unrecognized-byte diagnostics), ADR-0221 (Mach-O 64 linking), `docs/design-object-files.md`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.3

## 1. Background and problem

1. `tatum` assembles `-f macho64` / `macho32` / `elf64` / `elf32` / `win64`, and `tatum-link` produces Mach-O, ELF, and PE/COFF executables. `tatum --disasm`, however, treats every input as a flat binary and defaults to 16-bit mode at offset 0.
2. Running `tatum --disasm --color=never <mach-o executable>` decodes the header magic `CF FA ED FE` as 16-bit instructions (`iret`, `cli`, `in ax, dx`, `inc byte [bx]`), making it unusable for verifying code sections of produced executables. The `matum` handoff requested automatic recognition of Mach-O / ELF / PE(COFF) containers.
3. `docs/design-disassembler.md` §1 currently lists "operates only on flat binaries" as a non-goal; that scope boundary must be updated by this ADR before implementation.

## 2. Decision

1. **Keep flat binary as the default and exact backward-compatible path.** When the input does not begin with a recognized container magic, or when the user explicitly requests flat mode (new `--disasm-flat` flag, or explicitly passes `--disasm-bits` / `--base`), decode raw bytes exactly as today (default 16-bit, base 0). No existing `--disasm` golden or fuzz case changes behaviour.
2. **Auto-detect Mach-O (32/64, LE/BE magic), ELF (32/64, LE/BE), and PE/COFF** by magic number when `--disasm` runs without `--disasm-bits`, `--base`, or `--disasm-flat`:
   - derive disassembly width from the container class (`32` / `64`);
   - locate executable code sections (`(__TEXT,__text)` for Mach-O, `SHF_EXECINSTR` for ELF, `.text` / `IMAGE_SCN_CNT_CODE` for COFF/PE) and their virtual addresses;
   - feed each code section's bytes to the existing `disasm_run_bytes()` core with the section virtual address as the starting address, preserving the `address  bytes  text` row format and diagnostic codes.
3. **Symbol labels are an enhancement, not part of the core slice**: if a symbol table exists, function/symbol labels may be emitted in a later slice. Slice 1 (this card) implements magic detection, width derivation, code-section extraction, and virtual addressing only.
4. **Diagnostic contract unchanged**: `--disasm` remains mutually exclusive with `-o` / `--list` / `--emit-asm` / `--dump-tokens` / `-W` / `-w`, stdout/stderr separation and exit codes stay as defined in `src/cli_args.c`, and unrecognized bytes still report `DS001`.
5. The new container reader must be a small, self-contained C module using only the C11 standard library (INV-05), reusing the executable section metadata concepts already present in `src/obj/` and `src/link/` without duplicating object-writer logic.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Always auto-detect containers and ignore `--disasm-bits` | Breaks the existing flat-binary contract and `--disasm-bits` CLI guarantees; fuzz cases synthesize arbitrary bytes that may accidentally match a magic prefix. |
| Shell out to `otool` / `readelf` / `dumpbin` | Adds runtime dependencies and host-specific behaviour, violating INV-05 and INV-08. |
| Emit symbol labels and demangled names in slice 1 | Expands scope into symbol-table formats (Mach-O nlist, ELF symtab, COFF symbol table) and output-format changes; deferred to a separate ADR/card. |

## 4. Complete examples (positive and negative)

**Positive — container input and flat compatibility:**

```sh
# Auto-detect Mach-O / ELF / PE, derive 64-bit mode and code-section VA
tatum --disasm --color=never build/release/bin/tatum-link

# Explicit flat-binary mode keeps the legacy 16-bit-at-0 contract
tatum --disasm --disasm-flat --disasm-bits 32 --base 0x100 flat.bin
```

```c
/* Proposed slice-1 dispatch shape in src/disasm_cmd.c (illustrative) */
if (opts->disasm_flat || opts->disasm_bits_explicit || opts->disasm_base_explicit) {
    return disasm_run_flat(path, opts->disasm_bits, opts->disasm_base, ...);
}
container = container_probe(path);          /* magic -> macho/elf/coff or NONE */
if (container.kind != CONTAINER_NONE) {
    return disasm_run_container(&container, ...);  /* section VA + width */
}
return disasm_run_flat(path, 16, 0, ...);
```

**Negative — behaviour that must not be introduced:**

```sh
tatum --disasm --color=never /tmp/hw_darwin_bin   # BEFORE: decodes CF FA ED FE as `iret` / `cli`
tatum --disasm --disasm-bits 16 <elf64-file>      # WRONG after auto-detection unless explicitly opted into flat mode
```

```text
"tatum --disasm now prints symbol names"          # WRONG in slice 1: symbolication is deferred
"--disasm can write a listing with -o"            # WRONG: existing mutual-exclusion contract unchanged
```

## 5. Consequences

- **Positive**: executable outputs of `tatum` / `tatum-link` can be disassembled directly with virtual addresses matching the linked image; flat-binary users see zero change.
- **Negative**: a flat binary that happens to start with a Mach-O/ELF/PE magic prefix will now be treated as a container unless `--disasm-flat` is passed; this is documented as the explicit escape hatch.
- **Verification**: new golden cases for `macho64`, `elf64`, `win64` code sections (at least one each) plus a magic-prefixed flat binary negative case with `--disasm-flat`; all existing `disasm_*` goldens and `fuzz_smoke` remain green in Debug and Release on all three OSes.

## 6. Review triggers

- Revisit when adding symbol labels / function boundaries, 16-bit COFF/OMF containers, or Mach-O `chained fixups` — each requires its own ADR and card.
- Revisit the `--disasm-flat` default if arbitrary flat blobs with container-like prefixes become a real user complaint.

## 7. Basis

- `matum/.ai/inbox/MATUM-20270101-disasm-container-formats.md` (facts, `otool -tV` comparison, acceptance criteria).
- `src/disasm_cmd.c`, `src/cli_args.c` (`--disasm`, `--disasm-bits`, `--base`), `src/cli_run.c:90-97`.
- `docs/design-disassembler.md` §1 (flat-binary non-goal updated by this ADR), ADR-0053, ADR-0058.
