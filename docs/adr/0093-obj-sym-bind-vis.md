---
title: Object-format symbol bind/visibility and Mach-O private_extern
adr_id: ADR-0093
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0093 Object-format symbol bind/visibility and Mach-O `private_extern`

- **Status**: Accepted (2026-11-24; one of the remaining substantive P16 gaps in ADR-0074 §4.2)
- **Date**: 2026-11-24 (TC-129)
- **Impact**: `src/lang_asm.c`, `src/lang_obj.{c,h}`, `src/diag_codes.def`, `tests/unit_tests.py`, `tests/compare_nasm/` and documentation.
- **Related**: ADR-0074 (NASM dialect and the byte-for-byte criterion), ADR-0089 (object-format `global sym:type`), ADR-0046 (the `type` directive and the single `TypeDecl` path), ADR-0045/0047/0048 (COFF / Mach-O writers)

## 1. Background

ADR-0089 wired object-format `global sym:type` into `TypeDecl`, but uniformly reported `AS255` for the ELF words `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc` and the Mach-O word `private_extern`, registering them as gaps (ADR-0074 §4.2). These words change the **symbol table's binding, visibility or type**, not section bytes; ignoring them silently would corrupt link semantics (preemption, export, IFUNC resolution) and is the most dangerous kind of `diff`. This card fills that in.

## 2. Measured facts (NASM 3.02, 2026-11-24)

### 2.1 Each symbol allows only one special word

`global foo:weak`, `global foo:hidden` etc. carry only **one** special word. `global
foo:weak+hidden`, `global foo:function:weak`, `global foo:function:hidden`
are all rejected with `expression syntax error` under ELF (rejected at the parse layer). If the same symbol declares two different special words on two lines, NASM reports ``symbol `foo' has inconsistent attributes `weak' and `hidden'``.
Repeated declaration of the same special word is idempotent.

### 2.2 ELF32 / ELF64 placement (`st_info` / `st_other`, measured)

| Word | st_info | st_other | Meaning |
| --- | --- | --- | --- |
| `function` | `0x12` | 0 | `STB_GLOBAL \| STT_FUNC` |
| `data` / `object` | `0x11` | 0 | `STB_GLOBAL \| STT_OBJECT` |
| `notype` | `0x10` | 0 | `STB_GLOBAL \| STT_NOTYPE` |
| `weak` | `0x20` | 0 | `STB_WEAK` (type stays NOTYPE) |
| `hidden` | `0x10` | 2 | `STV_HIDDEN` |
| `protected` | `0x10` | 3 | `STV_PROTECTED` |
| `internal` | `0x10` | 1 | `STV_INTERNAL` |
| `default` | `0x10` | 0 | `STV_DEFAULT` |
| `gnu_ifunc` | `0x1A` | 0 | `STB_GLOBAL \| STT_GNU_IFUNC` (10) |
| `private_extern` | rejected | — | ELF has no such concept |

`extern bar:weak` likewise lands on `st_info = 0x20`, `st_shndx = 0` (a weak undefined symbol).

### 2.3 Mach-O placement

- Only `private_extern` is accepted: a defined symbol gets `n_type = 0x1F` (`N_SECT 0x0E | N_EXT 0x01 | N_PEXT 0x10`).
- An **undefined** `extern bar:private_extern` measures `n_type = 0x01` (`N_UNDF | N_EXT`, **without** `N_PEXT`) — `N_PEXT` is emitted only for defined symbols.
- The other type words (`function`/`data`/`weak`/`hidden`…) give `unrecognised
  symbol type` under Mach-O.

### 2.4 COFF (win32 / win64)

`weak`/`hidden`/`gnu_ifunc`/`private_extern` etc. uniformly give `unrecognised symbol type`; only `function` is usable (already landed in ADR-0089).

## 3. Decision

- **D1 Scope**: parse special words only under `--syntax=nasm` + object formats. The default Tatum dialect still reports `AS156`; `-f bin` still follows ADR-0086 (accepting untyped, `AS253` for typed). Neither is touched.
- **D2 Word list and placement**:
  - ELF32/ELF64: `function`/`data`/`object`/`notype` land in `sym_type` (existing); `weak` → bind `STB_WEAK`; `hidden`/`protected`/`internal`/`default` → visibility; `gnu_ifunc` → `LANG_SYM_IFUNC` (10).
  - COFF: only `function` is accepted; everything else reports `AS255`.
  - Mach-O: only `private_extern` is accepted → set `N_PEXT` on a defined symbol; everything else reports `AS255`.
- **D3 One special attribute per symbol**: each symbol has at most one special attribute. The same word repeated is idempotent; different words (including a type word crossed with a bind/visibility word) report the new code **`AS257`** `symbol '%s' has inconsistent attributes '%s' and '%s'`. Conflicts between type words (`function` vs `data`) keep the existing **`AS160`**, to avoid changing existing diagnostics.
- **D4 Model extension**: `LangObjSym` gains `bind` (LOCAL/GLOBAL/WEAK, values aligned with `STB_*`), `vis` (DEFAULT/INTERNAL/HIDDEN/PROTECTED, values aligned with `STV_*`) and `private_extern`. `LangSymType` gains `LANG_SYM_IFUNC = 10` (aligned with `STT_GNU_IFUNC`). The `LangObjSym.global` boolean is kept: it still decides the "LOCAL group / non-LOCAL group" ordering and COFF's StorageClass; ELF's `st_info` binding position now reads `bind`. `lang_obj_add_sym()` derives a default bind from `global`, which callers then override per declaration.
- **D5 Ordering and `sh_info`**: `weak`/`gnu_ifunc` can only appear on `global`/`extern` declarations, so their `global` boolean is true and they naturally fall in the non-LOCAL group; the existing algorithm of `sh_info = first
  non-LOCAL symbol` needs no change. ELF's requirement that LOCAL come first is satisfied.
- **D6 Data path unchanged**: special words enter only symbol-table fields, produce no section bytes, change no relocations, and do not change the symbol-region convention of the `-l` listing (the listing reads `LangObjSym.name/global`, and this card does not extend listing output). `gnu_ifunc` is rejected on COFF/Mach-O, so it never reaches the COFF writer that only recognizes `DT_FCN`.

## 4. Alternatives

- **A Special-case by name in the writers**: it scatters bind/visibility semantics across three writers and bypasses the single `TypeDecl` path. Rejected.
- **B Allow one symbol to combine multiple special words**: NASM 3.02 itself rejects this (§2.1), and implementing a superset would only make "the same source fail under NASM but compile under Tatum", violating "error per NASM semantics". Rejected.
- **C Silently ignore bind/visibility**: this would change link semantics (preemption/export), the most dangerous kind of `diff`. Rejected (same reasoning as ADR-0089 D4).
- **D Add an independent subscript array instead of extending `TypeDecl`**: it would require rewriting name lookup and consistency validation, and would fork from the existing decision to "share one path with the `type` directive". Rejected.

## 5. Negative consequences

- `LangObjSym` gains three fields, and each of the three writers' symbol emission changes in one place; `TypeDecl` gains `kind` plus bind/vis/private_extern fields, slightly increasing memory.
- `weak` and `function` cannot be declared together (same as NASM), so users must accept "one special attribute per symbol".
- New `AS257`: when one symbol has two different special words, only one message is reported, and declaration order determines the order in which the two words appear.
- Mach-O undefined symbols' `private_extern` does not set `N_PEXT` (reproducing the NASM measurement), contrary to the intuition of "private external"; this must be stated in the documentation.

## 6. Re-review triggers

- A structural comparison or corpus shows `diff:` for `weak`/`hidden`/`gnu_ifunc`/`private_extern` (both sides succeed but symbol fields differ) → check D2/D4/D5 immediately.
- NASM later supports combined special words or changes the undefined-symbol convention for `N_PEXT` → re-collect evidence.
- Real corpora need bind/visibility reflected in the `-l` listing → open a new card to extend the listing.

## 7. Risks and verification

- Red phase first: unit tests assert `global foo:weak` (ELF) and `global foo:private_extern` (Mach-O) succeed and check the symbol fields; these necessarily fail before the implementation changes (currently `AS255`).
- Green phase requires: ELF32/ELF64 `st_info`/`st_other` match §2.2; Mach-O defined `n_type=0x1F`, undefined `n_type=0x01`; COFF and cross-format words still `AS255`; inconsistent attributes report `AS257`.
- Regression: Debug/Release CTest, `unit_tests.py`, the three criteria and the seven gates all green; existing `global sym:type` cases and the default dialect/bin branches show zero change.
