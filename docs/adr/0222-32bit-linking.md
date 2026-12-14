---
title: tatum-link 32-bit three-format linking (PE32 / ELF32 / Mach-O 32) (L2)
adr_id: ADR-0222
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0222 `tatum-link` 32-bit three-format linking (L2)

- **Status**: Accepted (2026-12-10, work started per ADR-0219 D5 stage 4 and the user's
  instruction to "develop according to the original plan").
- **Impact**: `tatum-link`'s input/output contract, the `src/link/` core code,
  the `LK` diagnostic codes, the linker verification matrix and the docs; `tatum` / `tatum-dbg` are untouched.
- **Prerequisites**: ADR-0219 (linker scope and staging), ADR-0048 (32-bit object
  files), ADR-0220 (ELF64), ADR-0221 (Mach-O 64).

## 1. Background

ADR-0219 D5 stage 4 requires completing the three 32-bit formats. The repository already has 32-bit relocatable
object writers (`-f win32` / `elf32` / `macho32`), but `tatum-link`'s
reading, merging, layout and writing accept 64-bit input only and produce 64-bit executable
files only. This ADR defines the 32-bit chain's contract; 16-bit still follows ADR-0219 D5 stage 5
and waits for a separate object-format ADR.

## 2. Decision

### D1 Width model and mixing

- `LinkImage` gains a `bits` field (0 undetermined, 32, 64). The first input sets it from the magic and
  the class field; every later input must agree, or the new diagnostic `LK023` is reported.
- Both 32- and 64-bit input are allowed within one format, but a single link command produces one width.
- 32-bit and 64-bit objects **must not** be linked together, and no automatic conversion or reassembly happens.

### D2 PE32 (COFF i386 → PE32)

- Input: `IMAGE_FILE_MACHINE_I386` (`0x014C`) COFF objects; relocations accept
  `DIR32` (`0x0006`), `DIR32NB` (`0x0007`), `REL32` (`0x0014`),
  `SECTION` (`0x000A`) and `SECREL` (`0x000B`).
- Output: PE32 optional-header magic `0x10B`, optional header `0xE0`, `BaseOfData`,
  32-bit `ImageBase`, data directories starting at `+96`; default base `0x400000`.
- Imports: ILT/IAT slots and the terminator are 4 bytes each; the `hint/name` RVA is written as 4 bytes;
  the `.text` stub is `FF 25 <IAT absolute VA>` (`jmp dword ptr [abs32]`, 6 bytes).
- Characteristics: `EXECUTABLE | 32BIT_MACHINE | RELOCS_STRIPPED` (`0x0103`).

### D3 ELF32 (ELF32 ET_REL i386 → ET_EXEC)

- Input: `ELFCLASS32`, `ELFDATA2LSB`, `ET_REL`, `EM_386`; 40-byte section headers,
  16-byte symbols. Relocations accept `SHT_REL` (implicit addend, read from the field)
  and `SHT_RELA` (explicit addend); types accept `R_386_32`, `R_386_PC32`,
  `R_386_PLT32`, `R_386_16` and `R_386_8`, while the GOT family still reports `LK016`.
- Output: ELF32 `ET_EXEC`, `EM_386`, 52-byte header, 32-byte program header,
  40-byte section header; default base `0x08048000`, default interpreter
  `/lib/ld-linux.so.2`; `PT_LOAD` virtual address = base + file offset.
- Dynamic: `.rel.plt` (`SHT_REL`, 8-byte entries), `DT_PLTREL = DT_REL`,
  `R_386_JMP_SLOT` (7), 16-byte `.dynsym`, 8-byte `.dynamic`,
  4-byte `.got.plt` slots (the first 3 reserved); the PLT stub is
  `FF 25 <GOT slot absolute VA>`; immediate binding (`DT_BIND_NOW` + `DF_BIND_NOW`).
- The library search path appends the i386 directories (`/lib/i386-linux-gnu`,
  `/usr/lib/i386-linux-gnu` and so on), and the command-line `-L` still takes precedence.

### D4 Mach-O 32 (MH_OBJECT i386 → MH_EXECUTE)

- Input: `MH_MAGIC` (`0xFEEDFACE`), `CPU_TYPE_I386` (7),
  `MH_OBJECT`; `LC_SEGMENT` (56-byte command, 68-byte section header), 12-byte
  `nlist`; relocations are the generic `VANILLA(0)`, with semantics decided by `pcrel` and `length`
  (absolute 32/16/8 and PC-relative 32).
- Output: 32-bit `MH_EXECUTE`, with the same segment order as 64-bit; default base `0x1000`
  (`__PAGEZERO` covers `0..0x1000`); `LC_MAIN`'s `entryoff` is a file
  offset; 4-byte `__got` slots, `__stubs` as `FF 25 <GOT slot absolute VA>`;
  the binding opcodes and ad-hoc signature follow ADR-0221's format.
- macOS 10.15 no longer runs i386 executables, so 32-bit artifacts get **structural verification
  only** with no run assertion; the structural tests run on every host.

### D5 Diagnostics

- New `LK023`: one link command mixes 32-bit and 64-bit object files.
- The wording of `LK003`, `LK012` and `LK018` changes from "AMD64 / ELF64 / Mach-O 64
  only" to accepting the matching 32-bit forms, with the error still pointing at the unrecognised machine or class.
- The other `LK` codes keep their semantics; exit codes remain `0` success, `1` link error,
  `2` usage error.

### D6 Verification

- Unit tests: extend the existing `test_link_coff`, `test_link_pe`, `test_link_elf` and
  `test_link_macho`, covering 32-bit reading, relocation, layout, header fields, import
  slot widths and reproducibility.
- Structural end-to-end: `pe32_e2e.py`, `elf32_e2e.py` and `macho32_e2e.py` parse
  the headers and the import/dynamic structures; all hosts run them.
- Run end-to-end: PE32 runs on Windows x64 (WOW64), asserting exit code 42;
  static ELF32 runs on x86-64 Linux (with IA32 compatibility enabled), and the dynamic part runs only when
  a 32-bit glibc and interpreter are found; a non-host or a missing runtime returns 77.
  A SKIP does not count as a pass.
- Each stage runs the full Debug/Release ctest per the "encoder/core code" row of `AGENTS.md` §2.2,
  and updates `test-cases.md` and the doc gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| A separate `tatum-link32` executable | Splits the CLI and the symbol-merging core, violating the single-tool contract |
| Zero-extend 32-bit input into the 64-bit chain | Changes byte semantics and the address space, so no valid 32-bit artifact can be produced |
| PE32 only, defer ELF32/Mach-O 32 | Fails ADR-0219 D5 stage 4's "three formats" scope |
| ELF32 with RELA and 24-byte dynsym | The i386 ABI uses REL and 16-byte symbols, and glibc does not accept the alternative |
| A run assertion for 32-bit Mach-O | Modern macOS has no i386 runtime, so the assertion cannot be executed |
| A relocation table and ASLR for PE32 | A fixed base suffices for v1, and `.reloc` significantly enlarges the scope |

## 4. Consequences and review

- **Positive**: a 32-bit loop on all three platforms; the width model is reused by later 16-bit linking.
- **Negative**: each format gains a width branch, raising the test and layout code volume;
  ELF32 dynamic linking depends on the host's i386 runtime; Mach-O 32 gets structural verification only.
- **Review triggers**: 32-bit PIE/relocations, GOT data imports, 32-bit ARM,
  or macOS restoring an i386 runtime.
