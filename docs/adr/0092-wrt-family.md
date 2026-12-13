---
title: NASM ELF wrt sibling modifiers (..gotoff/..got/..plt/..sym)
adr_id: ADR-0092
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0092 NASM ELF `wrt ..gotoff` / `..got` / `..plt` / `..sym`

- **Status**: Accepted (2026-11-24; TC-128)
- **Date**: 2026-11-24
- **Impact**: `src/lang_asm.c`, `src/lang_obj.{c,h}`, `tests/unit_tests.py` and documentation. No new diagnostic code (reuses `AS256`).
- **Related**: ADR-0074 (NASM dialect specification and the §4.2 gaps), ADR-0090 (`..gotpc`), ADR-0048 (ELF32 and 32-bit object formats), ADR-0061 (truncation and relocation are mutually exclusive)

## 1. Background

ADR-0090 landed only `wrt ..gotpc`, while the siblings `..gotoff`, `..got`, `..plt` and `..sym` were still registered as gaps and uniformly reported `AS256`. All four appear in real PIC code (`..gotoff` being the most common), so this card completes them against NASM 3.02 measurements, with the criterion still **section bytes + relocation type + symbol + addend** matching NASM, not whole-file bytes.

## 2. Measured facts

Forensics scripts: `temp/wrt2/probe.py`, `probe2.py`, `probe3.py`, `probe4.py`; relocation parsing reuses `temp/gotpc/dump_relocs.py`. All samples use `extern sym`, with the local symbol `loc` defined in `.data`.

### 2.1 Acceptance surface and symbol requirements

| Modifier | ELF32 symbol | ELF64 symbol | ELF32 context | ELF64 context |
| --- | --- | --- | --- | --- |
| `..gotoff` | extern / global / ordinary local | same as left | non-PC, 32-bit field | non-PC, **8-byte** field |
| `..got` | extern / declared `global` | same as left | non-PC, 32-bit field | non-PC 32/64-bit field; PC-relative 32-bit |
| `..plt` | any symbol | extern / declared `global` | PC-relative 32-bit only | PC-relative 32-bit only |
| `..sym` | extern / declared `global` | same as left | non-PC, 1/2/4 bytes | non-PC, 1/2/4/8 bytes |

- An ordinary local symbol (not `global`) is rejected by NASM under `..got`/`..sym` (`unable to find a suitable global symbol`); `..gotoff` accepts it and falls on the section symbol.
- The ELF32 backend accepts ordinary locals under `..plt` (falling on the section symbol), while ELF64 rejects them; this card unifies on the stricter side by requiring extern/`global` (the ELF32 local form is registered as a gap).
- A pure constant (`dd 5 wrt ..sym`) is accepted with the modifier ignored; the left side of `..got`/`..plt` must be a bare symbol; `sym+4` is rejected for ELF64 and accepted for ELF32 `..plt` (gap).
- All four accept only elf32/elf64; other formats and unknown names still report `AS256`.

### 2.2 Relocation types and field conventions

| Modifier | ELF32 | ELF64 |
| --- | --- | --- |
| `..gotoff` | `R_386_GOTOFF` = 9 | `R_X86_64_GOTOFF64` = 25 |
| `..got` | `R_386_GOT32` = 3 | `R_X86_64_GOT32` = 3 / `GOT64` = 27 / `GOTPCREL` = 9 |
| `..plt` | `R_386_PLT32` = 4 | `R_X86_64_PLT32` = 4 |
| `..sym` | `R_386_8/16/32` = 22/20/1 | `R_X86_64_8/16/32/32S/64` = 14/12/10/11/1 |

Field/addend (for REL the addend is in the field; for RELA the field is 0):

- `..gotoff`: field = expression value (**no field offset added**, unlike `..gotpc`).
- `..got`: field = expression value (always 0 for a bare symbol).
- `..plt`: field = expression value − 4.
- `..sym`: field = expression value; for ELF64, `[abs]`/`lea` use `32S`, and `mov imm` and `dd` use `32`.
- The `..gotoff` of a locally defined symbol follows the ADR-0074 D3 section-symbol rewrite (add the symbol's section offset to the field); `..got`/`..plt`/`..sym` are **not rewritten**, and the relocation targets the symbol itself.

## 3. Decision

- **D1 Entry point**: `wrt` parsing is still enabled only in the nasm dialect; `nasm_wrt_check` expands from recognizing only `..gotpc` to a whitelist of five special symbols, restricted to elf32/elf64, with case-sensitive names, and unknown names report `AS256`.
- **D2 `..gotoff`**: ELF32 accepts only 32-bit non-PC fields → `R_386_GOTOFF`; ELF64 accepts only 8-byte non-PC fields → `R_X86_64_GOTOFF64`; PC-relative is always rejected. The ELF32 `dq` form (NASM squeezing a 32-bit relocation into an 8-byte field) is rejected per ADR-0048 D4 and registered as a gap.
- **D3 `..got`**: the left side must be a bare symbol (coefficient 1, constant 0), and the symbol may be extern or declared `global` in this file; ordinary locals are rejected. ELF32 accepts only 32-bit non-PC fields → `R_386_GOT32`, with PC-relative rejected. ELF64 uses `GOT32` for 32-bit non-PC, `GOT64` for 64-bit non-PC, and `GOTPCREL` for PC-relative (addend = value − 4).
- **D4 `..plt`**: accepts only PC-relative 32-bit fields (`call`/`jmp`, rip-relative memory); ELF32 → `R_386_PLT32`, ELF64 → `R_X86_64_PLT32`; addend = value − 4. The symbol must be extern or declared `global`; non-PC contexts report `AS256` (ELF has no absolute PLT relocation).
- **D5 `..sym`**: accepts only non-PC absolute fields and forces the relocation to target the **symbol itself** (bypassing the section-symbol rewrite); widths 1/2/4/8 use the corresponding RELA/REL type, and ELF64's 32-bit signed displacement contexts use `32S`. ELF32's 8-byte field is rejected per ADR-0048 D4.
- **D6 Field width**: any under- or over-width combination (`db sym wrt ..gotoff`, `dq sym wrt ..gotoff`, `mov r64, sym wrt ..plt`, etc.) uniformly reports `AS256`, rather than degrading into a broken "narrow field + wide relocation" object.
- **D7 Internal types**: add `GOT32=3`, `GOT64=27`, `GOTOFF64=25`, plus staging types used only by ELF32, `LANG_R_ELF32_PLT32` / `LANG_R_ELF32_GOTOFF` (to avoid clashing with ELF64's 4/9 numbers), which the ELF32 writer maps to 4/9; `reloc_type_supported` is the sole support gateway.

## 4. Intentional deviations from NASM

1. ELF32 `dd sym+4 wrt ..sym`: NASM writes 0 to the REL field (dropping the constant), so the link result is wrong; this implementation writes 4 (S + 4) — byte-different but semantically correct — and registers it as a deviation.
2. ELF32 `..plt` accepts ordinary locals and the `sym+4` form: this implementation uniformly requires extern/`global` and a bare symbol, reports `AS256`, and registers it as a gap.
3. ELF32 `dq` with `..gotoff`/`..sym`: NASM writes a 32-bit relocation + 8-byte field; this implementation rejects it per ADR-0048 D4 and registers it as a gap.
4. ELF64 `..gotoff` recognizes only 8-byte fields and `..got` only 4/8-byte fields: this matches NASM measurements and is not a deviation.

## 5. Verification

- `tests/unit_tests.py` adds `TestWrtFamily`: asserts `.text` bytes and relocation offset/type/symbol/addend item by item; the rejection surface covers format, case, width, PC-relative, ordinary locals and constants.
- Comparison with NASM: the existing `nasm_diff_elf32/64` matrices are unchanged; new cases are checked manually with `dump_relocs` (relocations do not enter the byte comparison).
- Full Debug/Release CTest, the three criteria, and the seven gates.

## 6. Alternatives considered and rejected

- **Also rewrite `..got`/`..sym` to section symbols**: this loses the intent of "force a symbol-level relocation", and the linker can no longer do symbol interposition/replacement. Rejected.
- **Relax to non-ELF formats**: COFF/Mach-O have no corresponding types, and silently degrading to an ordinary relocation would fabricate false compatibility. Rejected.
- **Reproduce NASM's ELF32 `..sym` constant-dropping defect**: the bytes would match but the artifact would be wrong, so per the `.ai/bug-log.md` attribution rule we do not reproduce it and register a deviation.
