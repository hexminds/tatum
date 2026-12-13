---
title: NASM ELF wrt ..gotpc modifier
adr_id: ADR-0090
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0090 NASM ELF `wrt ..gotpc` modifier

- **Status**: Accepted (2026-11-24; TC-126)
- **Date**: 2026-11-24
- **Impact**: `src/lang_asm.c`, `src/lang_obj.{c,h}`, `src/diag_codes.def`, `tests/unit_tests.py`, `tests/compare_nasm/obj32_struct.py` and documentation.
- **Related**: ADR-0074 (NASM dialect specification and the §4.2 gaps), ADR-0048 (ELF32 / 32-bit object formats), ADR-0054 (forensics levels)

## 1. Background

ADR-0074 §4.2 registered ELF modifiers such as `wrt ..gotpc` as a P16 long-tail gap. Tatum currently treats `wrt` as a stray token at the lexer/expression stage and reports `PA006: unexpected token
'wrt' after expression`; NASM 3.02 accepts it as a PIC relocation
modifier under the ELF output formats. This card covers `..gotpc` only; the sibling modifiers `..gotoff`, `..got`, `..plt` and `..sym` are out of scope and stay registered as gaps.

The object-format criterion is not a whole-file byte-for-byte match (timestamps, `.file` symbols and symbol order differ), but **section bytes + relocation type + symbol + addend** matching NASM.

## 2. Measured facts

### 2.1 Manual semantics (NASM manual §9.10.3)

ELF does not support segment-base references, so `WRT` is repurposed for PIC relocation types; NASM defines five special symbols `..gotpc`, `..gotoff`, `..got`, `..plt` and `..sym`. `wrt ..gotpc` yields "the distance from the start of the current section to the GOT", and the real address still needs `$$` added. `wrt ..plt` applies only in contexts that would already produce a PC-relative relocation (such as `call`/ `jmp`), because ELF has no relocation type that references a PLT entry absolutely.

### 2.2 Format acceptance surface (`temp/gotpc/probe.py`)

| Format | `mov eax, [sym wrt ..gotpc]` | `call sym wrt ..gotpc` |
| --- | --- | --- |
| `elf32` | accepted, emits `R_386_GOTPC` | rejected: `cannot produce PC-relative GOT references` |
| `elf64` | accepted, emits `R_X86_64_GOTPC32` | accepted, emits `R_X86_64_GOTPCREL` |
| `win32` / `win64` / `macho32` / `macho64` / `bin` | rejected: `symbol '..gotpc' not defined` | same as left |

Special symbol names are **case-sensitive**: NASM rejects `..GOTPC` as an undefined symbol.

### 2.3 Relocations and field conventions (`temp/gotpc/dump_relocs.py`)

| Context | Format | Relocation | REL/RELA field and addend |
| --- | --- | --- | --- |
| Non-PC-relative 32-bit field (`dd`, `mov imm`, `mov [abs]`) | ELF32 | `R_386_GOTPC` = 10 | REL; field = expression value + field offset within the section |
| Same as above | ELF64 | `R_X86_64_GOTPC32` = 26 | RELA; field is 0, addend = expression value + field offset within the section |
| `call` / `jmp` target | ELF64 | `R_X86_64_GOTPCREL` = 9 | RELA; field is 0, addend = expression value − 4 |

Measured samples (all with `extern sym`):

- ELF32 `dd sym wrt ..gotpc`: field `00 00 00 00`, relocation GOTPC; `dd sym+4 wrt ..gotpc` gives field `04 00 00 00`.
- ELF64 `dd sym+4 wrt ..gotpc`: addend `4`; `mov eax, sym wrt ..gotpc` at field offset 1 → addend `1`; `lea rax, [sym wrt ..gotpc]` at field offset 3 → addend `3`.
- ELF64 `call sym wrt ..gotpc`: addend `-4`.
- Local symbols defined in this file follow the same formula: for ELF32 `mov eax,[sym wrt ..gotpc]`, with `sym` at section offset 5, the field is written as `6`; for ELF64 the addend equals symbol offset + field offset. The relocation symbol falls on the section symbol per the existing ADR-0074 D3 convention.
- ELF64 `call sym+4 wrt ..gotpc` is rejected by NASM (`invalid access to an external
  symbol`); `call` to a local symbol defined in this file triggers NASM's own panic, and neither is part of
  this card's compatibility surface.
- **PC-relative memory**: `lea rax, [rel sym wrt ..gotpc]` yields `R_X86_64_GOTPCREL` with field 0 and addend `-4` — the same convention as `call`/`jmp` (`temp/gotpc/probe2.py`).
- **Implicit absolute**: `mov eax, [sym wrt ..gotpc]` and an explicit `[abs ...]` both yield `R_X86_64_GOTPC32`, encoded as absolute disp32 (`8B 04 25 …`), because NASM's implicit default is `abs` (it only emits a `-w+implicit-abs-deprecated` warning).
- **Constants and narrow fields**: `dd 5 wrt ..gotpc` is accepted by NASM with the modifier **silently ignored** (`05 00 00 00`, no relocation); `db`/`dw sym wrt ..gotpc` and `mov rax, sym wrt ..gotpc` are also accepted, but stuff a 32-bit GOTPC relocation into a 1/2/8-byte field — NASM does not validate field width here and produces a broken object.

### 2.4 Source evidence

NASM 3.02 `output/outelf.c` (`temp/gotpc/outelf.c`): for ELF32, `OUT_ADDRESS` performs `addr += s->len` and attaches `R_386_GOTPC` when `wrt == elf_gotpc_sect + 1`; ELF64 takes the same path, attaching `R_X86_64_GOTPC32` and zeroing the field; for ELF64, `OUT_REL4ADR` handles `..gotpc` via `elf_add_gsym_reloc(..., R_X86_64_GOTPCREL,
true)`. The measured output is the criterion; the source only explains the formula.

## 3. Decision

- **D1 Scope**: recognize `wrt
  ..gotpc` only under `--syntax=nasm` **and** `elf32`/`elf64`. The default tatum dialect does not accept `wrt` and still reports `PA006`; for non-ELF formats, nasm
  mode recognizes it and the assembly layer reports `AS256`, a rejection just like NASM's "special symbol not defined", not silently an ordinary expression.
- **D2 Syntax**: `expr wrt ..gotpc` is a postfix modifier whose right side accepts only the lowercase `..gotpc` (matching NASM); `..gotoff`/`..got`/`..plt`/`..sym` and any other word report `AS256` and are registered as gaps. The left-hand expression reuses the existing "at most one symbol reference" evaluation convention (ADR-0074 D3), so constant offsets such as `sym+4` are legal.
- **D3 Context dispatch**:
  - Non-PC-relative 32-bit fields (data directives, instruction immediates, absolute memory disp32, moffs offsets): ELF32 emits `R_386_GOTPC` and writes the addend into the field; ELF64 emits `R_X86_64_GOTPC32`, writes 0 to the field and sets addend = evaluated field + field offset within the section.
  - ELF64 PC-relative contexts (the near-branch target of `call`/`jmp` and a bare `[sym]` under `rel`/`default rel`): emit `R_X86_64_GOTPCREL`, write 0 to the field and set addend = evaluated field − 4; the left side must be a **bare external symbol**; a constant offset or a symbol defined in this file reports `AS256` (NASM reports a syntax error and a panic respectively; we do not reproduce its panic).
  - ELF32 PC-relative contexts report `AS256`, matching NASM's rejection.
  - **Implicit absolute**: under the nasm dialect, a base-less `[sym]` carrying `wrt ..gotpc` does not use "object formats default to rip-relative" and is encoded as NASM's implicit `abs` (otherwise even the opcode would differ); explicit `default rel` and `[rel ...]` still go through GOTPCREL.
  - Pure constant expressions (`dd 5 wrt ..gotpc`) match NASM: ignore the modifier, emit no relocation.
- **D4 Implementation reuse**: add internal relocation types `LANG_R_X86_64_GOTPC32` (26) and `LANG_R_X86_64_GOTPCREL` (9); the ELF32 writer maps the former to `R_386_GOTPC`, and the latter never goes through ELF32. Both still pass through the single gateway `reloc_add()` / `reloc_type_supported()`; COFF/Mach-O do not support either type, so the gateway reports `AS256`. No new symbol field, no change to the textual listing format.
- **D5 Diagnostics**: add `AS256` (error), covering non-ELF formats, other `wrt` special symbols, illegal left sides in PC-relative contexts, and any GOTPC relocation that cannot map to the current format. `PA006` is not used instead: `PA006` means the syntax layer does not recognize it, whereas this card lets the nasm dialect recognize the syntax and then has the semantic layer give a locatable rejection reason.
- **D6 Out of scope and deviations**: `..gotoff`/`..got`/`..plt`/`..sym`, `wrt dgroup` (segment-base semantics of the OBJ format), dynamic-linker behavior verification, and generating the GOT section contents themselves. **Field width**: only 32-bit fields are accepted; `db`/`dw sym wrt ..gotpc` and `mov r64, sym wrt ..gotpc` are accepted by NASM but write a broken object with a "narrow field + 32-bit relocation", so this implementation reports `AS256` (registered as an intentional deviation). `-O`, `%pragma`, ELF bind/visibility and Mach-O `private_extern` remain separate gaps.

## 4. Alternatives

- **A Treat `wrt ..gotpc` as an ordinary identifier difference**: it would trigger `AS012 undefined symbol` or, worse, silently wrong bytes. Rejected.
- **B Special-case only `dd sym wrt ..gotpc` and keep rejecting instruction operands**: it would leave the most common gap `mov eax,[sym wrt ..gotpc]`. Rejected.
- **C Disguise GOTPC as a PC32/PLT32 relocation**: the relocation type would be wrong and the link-time semantics completely different, a silent diff. Rejected.
- **D Special-case the source text in the writer**: it bypasses the single gateway `reloc_add()`, and any new emission point is bound to be missed (the same lesson as ADR-0041). Rejected.

## 5. Negative consequences

- The expression layer gains one more modified representation, and `asm_eval_refs`, `expr_has_symbol` plus every relocation emission point must recognize it; missing one may mis-estimate length in the first pass.
- ELF32 and ELF64 differ in field/addend conventions (REL writes the field, RELA writes the addend), so tests must pin both separately, or it is easy to pass on only one format.
- The real link semantics of `..gotpc` depend on the linker constructing the GOT; this card only guarantees that Tatum's object matches NASM on section bytes/relocations, and does not verify the final executable image.

## 6. Re-review triggers

- A structural comparison shows a mismatch in the bytes, relocation type, symbol or addend of `wrt ..gotpc` → stop the release immediately and check the D3 formula.
- Real corpora use `..gotoff`/`..got`/`..plt`/`..sym` → open a new card to extend the D2 word list.
- NASM later changes the GOTPC32/GOTPCREL choice or addend convention → rerun `temp/gotpc/probe.py` and re-collect the D3 table.

## 7. Risks and verification

- Red phase first: the ELF32 structural comparison and the ELF64 unit tests should fail with `PA006` before the implementation changes; pin zero change first with negative cases for the default dialect and `-f bin`.
- Green phase requires: for ELF64, pin the section bytes, relocation type, symbol and addend of `dd`, `mov imm`, `mov [abs]`, `lea`, `[rel ...]` and `call`/`jmp` item by item in unit tests (expected values taken from the `temp/gotpc/*.py` measurements); ELF32 non-PC scenarios additionally go through the section/relocation/symbol structural comparison in `obj32_struct.py`. Non-ELF, other special symbols, ELF32 PC-relative and illegal field widths all report `AS256`.
- Regression: Debug/Release CTest, `unit_tests.py`, the three criteria and the seven gates all green; existing object-format goldens and the `type`/`global sym:type` cases show zero regression.
