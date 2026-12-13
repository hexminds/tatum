---
title: "Accepting NASM `global sym:function` under object formats"
adr_id: ADR-0089
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0089 Accepting NASM `global sym:function` under object formats

- **Status**: Accepted (2026-11-24; one of the remaining P16 gaps in ADR-0074 §4.2)
- **Date**: 2026-11-24 (TC-125)
- **Impact**: `src/lang_asm.c`, `src/diag_codes.def`, `tests/unit_tests.py`, `tests/compare_nasm/coff_struct.py`, `tests/compare_nasm/obj32_struct.py` and docs.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0086 (untyped global/extern under bin), ADR-0046 (Tatum's existing `type` directive), ADR-0054 (evidence levels)

## 1. Background

ADR-0086 only relaxed **untyped** `global`/`extern` under `--syntax=nasm -f bin`; typed declarations in object formats are still the gap registered in ADR-0074 §4.2. Currently Tatum reports `AS156` (`global requires a list of symbol names`) for `global foo:function`, while NASM 3.02 under ELF/COFF accepts it as "declaration + symbol type", changing only the type field in the symbol table, not the section bytes.

This gap cannot be checked with the `-f bin` byte matrix: object files themselves differ structurally between the two implementations (timestamps, `.file` symbols, symbol order, see ADR-0045/0047/0048), so the criterion must land on **symbol-table fields and section bytes**.

## 2. Measured facts

### 2.1 Acceptance surface per format (`temp/gsym/alltypes.py`)

| Type word | elf64 / elf32 | win64 / win32 | macho64 / macho32 |
| --- | --- | --- | --- |
| `function` | accepted | accepted | rejected |
| `data` | accepted | rejected | rejected |
| `object` | accepted | rejected | rejected |
| `notype` | accepted | rejected | rejected |
| `weak` / `hidden` etc. | accepted | rejected | rejected |
| unknown word | rejected | rejected | rejected |

The Mach-O backend only recognizes `private_extern` (`macho_deflabel()` in `output/outmacho.c`); other `special` words report `unrecognised symbol type`.

### 2.2 Where it lands in the symbol table

- ELF (`temp/gsym/dump_syms.py`): `function` → `st_info=0x12` (`STB_GLOBAL|STT_FUNC`), `data`/`object` → `0x11` (`STT_OBJECT`), `notype` → `0x10` (`STT_NOTYPE`).
- COFF (`temp/gsym/coff_probe.py`): `function` → `Type=0x0020` (`DT_FCN`), `StorageClass=0x02` (external); `data`/`object` etc. are rejected by NASM, so Tatum's "silently writing 0" cannot be treated as compatible.
- Source basis: `elf_deflabel()` in `output/outelf.c` and `coff_deflabel()` in `output/outcoff.c`. The criterion is still NASM 3.02's measured output; source is only used to explain.

### 2.3 Relationship with the existing `type` directive

Tatum's `type NAME function|object` (ADR-0046) can already write the type into `TypeDecl`, eventually applied by symbol appearance order as `LangObj.syms[].sym_type`. NASM's `global NAME:function` and Tatum's `global NAME` + `type NAME function` are already equivalent in the structural comparison scripts (`coff_struct.py` / `obj32_struct.py`'s existing cases). So this card adds no symbol fields, only a new syntactic entry leading to the same `TypeDecl`.

## 3. Decision

- **D1 Scope**: parse typed declarations only under `--syntax=nasm` **and** `lang_fmt_is_obj(format)`. The default Tatum dialect still reports `AS156`; the `-f bin` branch still reports `AS253` per ADR-0086; neither is touched.
- **D2 Word list narrowed per format**:
  - ELF32/ELF64: `function` → `LANG_SYM_FUNC`; `data`/`object` → `LANG_SYM_OBJECT`; `notype` → `LANG_SYM_NOTYPE`.
  - COFF win32/win64: only `function` → `LANG_SYM_FUNC`.
  - Mach-O: all type words rejected (consistent with NASM), no pretending a landing.
  - `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc`/`private_extern` and unknown words all report the new code `AS255`. NASM accepts some of them under ELF/Mach-O, but Tatum has no bind/visibility model; silently ignoring would change link semantics, so they are registered as `gap`, not silently passing.
- **D3 Syntax**: the symbol lists of `global`/`extern` may be separated by commas **or whitespace**, each item being `name` or `name:type`; a trailing empty colon (`name:`) is treated as untyped (following ADR-0086 D3's criterion). Typed items register both an ordinary declaration and a `TypeDecl`; repeated declarations of the same type are idempotent, different types reuse the `AS160` conflict diagnostic. `extern name:type` and `global name:type` share one parser.
- **D4 Implementation reuse**: do not extend `LangSymType` or change `LangObj`/writers; convert typed declarations into the existing `TypeDecl` and land them via the existing first-pass-end validation and symbol-appearance-order application logic. This way ELF's `st_info` and COFF's `Type` are still produced by ADR-0046's single path.
- **D5 Diagnostics**: add `AS255` (`unsupported special symbol type`), covering unknown words, format-unsupported words and bind/visibility words. `AS156` is still used for "not a list of symbol names", and `AS160` still for type conflicts.
- **D6 Out of scope**: do not change `-f bin` typed declarations; do not implement ELF bind/visibility; do not implement Mach-O `private_extern`; do not touch `wrt ..gotpc`, `-O`, `%pragma`; do not change the default dialect. All of the above are registered as deviations or follow-up gaps, not silently swallowed. An undefined `global foo:function` is still rejected by ADR-0046's existing validation (`AS162` + `AS164`), consistent with ordinary undefined `global foo`; NASM accepts it but Tatum produces no symbol, handled as an existing gap and not expanded by this card.

## 4. Alternatives

- **A Accept in both dialects**: overturns ADR-0074 D3's default-dialect boundary; rejected.
- **B Extend `LangObjSym` for bind/visibility**: one change touching three writers and diagnostic/listing criteria, benefit beyond this card; after registering the gap, open its own card; rejected.
- **C Special-case `global foo:function` by name in the writers**: scatters type semantics across three backends and bypasses ADR-0046's single path; rejected.
- **D Treat it as an ordinary global and ignore `:type`**: would silently drop link semantics in ELF/COFF, the most dangerous kind of `diff`; rejected.

## 5. Negative consequences

- `asm_global_extern()` gains a nasm object-format branch, and the `global` declaration syntax now produces both a declaration and a type; maintainers must use ADR-0086/0089 to distinguish bin from object formats.
- When the same symbol is declared twice with different types, the new `AS255` and `AS160` may report only one of them depending on order; tests cover both orders so at least one error is enough to locate it.
- ELF's `weak`/`hidden` remain a gap: users writing such NASM source get rejected by Tatum, never silently wrong link attributes.

## 6. Review triggers

- The matrix or structural comparison shows a `diff:` for `global sym:type` (both sides succeed but symbol fields differ) → immediately check D2/D4's format gating and application timing.
- Real corpus uses ELF bind/visibility words or Mach-O `private_extern` → reopen option B.
- A later NASM changes a format's type word list → re-measure the D2 table.

## 7. Risks and verification

- Red stage first: the structural comparison scripts change both ends of the type case to `global add:function`; Tatum currently should report `AS156`; unit tests also pin zero change in the default dialect and the bin branch.
- Green stage requires: ELF32/ELF64's `st_info` and COFF's `Type`/`StorageClass` match NASM; Mach-O, unknown words and format-unsupported words are rejected on both sides.
- Regression: Debug/Release CTest, `unit_tests.py`, the three criteria and the seven gates all green; `global-type` is still `nasm_err` in the `-f bin` matrix.
