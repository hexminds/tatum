---
title: Add 32-bit object file output (elf32 / win32 / macho32)
adr_id: ADR-0048
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# ADR-0048 P10: `-f elf32` / `-f win32` / `-f macho32`

- **Status**: Accepted (D1–D8 confirmed and landed 2026-11-19; D4/D7 revised per measured policy, see D9)
- **Date**: 2026-11-19
- **Scope**: `src/lang_obj.{c,h}` (three new writers), `src/cli.c` (`-f` values), `src/lang_asm.c` (`[sym]`'s RIP-relative determination is narrowed), `tests/compare_nasm/`, `docs/design-object-files.md`, `docs/syntax-v0.1.md`, `docs/guide-user-manual.{md,tex}`; **language-visible behavior**: `[sym]` is no longer RIP-relative under bits 32 (elf64/win64/macho64 unchanged)
- **Related**: `plan/roadmap.md` §12 P10; the three 64-bit writers see ADR-0024 / ADR-0045 / ADR-0047; symbol `type` see ADR-0046

## 1. Background and problem

After P9 closed out, three object formats are complete, but **all accept only `bits 64`**. P10 fills in 32-bit, and the user has already set the scope as **elf32 + win32 + macho32 all three together**, with `bits` and the format **hard-bound** (`-f elf32` accepts only `bits 32`).

The encoding layer is actually already ready: `bits 32`'s default operand/default address, `0x66`/`0x67`, `SIB` bit positions, `push imm`'s `68 id`, and the jcxz family's address size were all closed out by TC-024/025. What's missing now is only "writer + format gating" and **one piece of semantics** (see D3).

### Measured baseline (`nasm 3.02`, same source: `call g` / `mov eax,[g]` / `ret` / `dd g`)

| Item | `-f elf32` | `-f win32` | `-f macho32` |
| --- | --- | --- | --- |
| Output size | 640 | 329 | 313 |
| Header | Ehdr **52**, `EM_386`(3) | `Machine 0x14c` | **28 bytes**, `cputype 7`, `sub 3` |
| Section table entry | Shdr **40** | 40 | `LC_SEGMENT`(0x1) **56 + 68×N** |
| Relocation entry | `Rel` **8** (`sym<<8 \| type`) | 10 (same as 64-bit) | 8 (same as 64-bit) |
| Symbol entry | `Elf32_Sym` **16** | 18 | `nlist` **12** |
| Section `align` | `.text` 16 / `.data` 4 | encoded into `Characteristics` | **always 0** (same as macho64) |

**Relocation types (measured results for the same spelling under the three formats)**

| Spelling | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| `call g` | `R_386_PC32`(2) | `REL32`(0x14) | `VANILLA`(0) + `pcrel=1` + len=2 |
| `mov eax,[g]` | **`R_386_32`(1)** | **`DIR32`(0x6)** | `VANILLA` + `pcrel=0` + len=2 |
| `dd g` | `R_386_32` | `DIR32` | same as above |
| `dw g` | `R_386_16`(20) | **errors** `does not support non-32-bit relocations` | `VANILLA` + len=1 |
| `db g` | `R_386_8`(22) | same error | `VANILLA` + len=0 |
| `bits 16` | **accepted** (produces 16-bit code) | accepted | accepted |

**The most critical one**: 32-bit mode has **no RIP-relative addressing**, so `[g]` is an **absolute** 32-bit address (`R_386_32` / `DIR32` / `pcrel=0`), no longer the 64-bit `PC32`/`SIGNED`. The current `lang_asm.c` unconditionally sets `rip_rel` for "object format + no base + displacement containing a symbol", and this must be narrowed — otherwise the 32-bit output would write `8B 05 …` (disp32 relative) rather than the absolute semantics of `8B 05 …`, and the offset after linking would be wholly misaligned.

## 2. Decision

### D1 Three format names: `elf32` / `win32` / `macho32`

Same names as NASM, `LangAsmFormat` gains `LANG_FMT_ELF32`/`LANG_FMT_WIN32`/`LANG_FMT_MACHO32` (values 4/5/6), `TATUM_FORMAT_*` synchronized. No `--format elf --bits 32`-style combination switch: format and bit-width are one-to-one, and combinations would only turn "which combinations are legal" into a table that must be maintained.

### D2 Only `bits 32` is accepted

`bits 16` and `bits 64` report `format 'elf32' requires bits 32` (same spelling for all three formats, reusing the existing `bits` gate). **Deliberate difference from NASM**: NASM allows `bits 16` mixed into elf32/macho32 (the relocation table is still written at 32-bit width). Copying that would make "two bit-widths in one file" relocation semantics an implicit convention; this project treats "one source = one bit-width", so for 16-bit code use `-f bin`.

### D3 `[sym]` stays absolute addressing under bits 32

`lang_asm.c`'s `rip_rel` determination is narrowed from "object format + no base + contains a symbol" to **additionally require `a->bits == 64`**. This is the only point that changes language-visible behavior:
- The three 64-bit formats' behavior is **completely unchanged** (they are always `bits 64`);
- Under the three 32-bit formats, `[sym]` goes through absolute `disp32`, with relocation mapped per D4.

`[abs sym]` under 32-bit is equivalent to `[sym]` (both absolute), keeping the spelling without erroring.

### D4 Relocation mapping (one table per writer)

| Internal type | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| `R_X86_64_64` (`dq sym`) | **rejected at emission** | same | same |
| `R_X86_64_32`/`32S` | `R_386_32`(1) | `DIR32`(0x6) | `VANILLA` + `pcrel=0` |
| `R_X86_64_PC32` | `R_386_PC32`(2) | `REL32`(0x14) | `VANILLA` + `pcrel=1` |
| `R_X86_64_PLT32` | `R_386_PC32`(2) (i386 has no PLT32 semantic difference) | `REL32`(0x14) | `VANILLA` + `pcrel=1` |
| `R_X86_64_8` / `16` | `R_386_8`(22) / `R_386_16`(20) | **errors at emission** (same as NASM) | `VANILLA` + len=0/1 |

`dq sym` is **rejected** in 32-bit formats (`<fmt> has no 64-bit relocation; use 'dd' or a 64-bit output format`). The first draft wrote "split into two 32-bit relocations", but NASM 3.02 measured under `-f elf32`/`-f win32`/`-f macho32` all **emit only one 32-bit relocation and warn `64-bit unsigned relocation zero-extended from 32 bits`** — it treats `dq`'s high 4 bytes as a zero extension without relocation. Copying that would silently drop the symbol in the high bits; splitting into two would again make "one source two bit-widths" a project-specific implicit convention. Chose the third path: **reject at emission**, turning "cannot be expressed here" into an explicit diagnostic (the same trade-off as D2). Still only adjudicate format support at the single `reloc_add()` gate (the lesson of ADR-0047 D5).

**A symbol inside an absolute address is also a source of `R_X86_64_32`**: `mov eax,[g]` under bits 32 hits the `A0–A3` (moffs) row, and the offset field goes through relocation the same way (NASM measured `a1 00000000` + `R_386_32`). The first draft missed this (`emit_moffs_form` previously only accepted constant offsets), fixed during implementation, otherwise `mov eax,[g]` would report `undefined symbol` under the 32-bit formats.

### D5 8/16-bit relocations: ELF32 and macho32 support, win32 rejects

Consistent with NASM. win32's `IMAGE_REL_I386_*` only has `DIR8/16/32`/`REL32`, but NASM chose to "reject 8/16 wholesale" (`COFF format does not support non-32-bit relocations`), and `link.exe` indeed does not consume `DIR8`. Copy the rejection, wording stays `COFF (win32) has no %d-bit relocation`.

### D6 32-bit absolute addressing is **legal** under macho32

macho64 rejects 32-bit absolute addresses (unlinkable in a 64-bit image, ADR-0047 D5); **in a 32-bit image, 32-bit absolute addresses are the norm**, so macho32 writes `VANILLA`+`pcrel=0` as usual. This difference must be dispatched by format in `reloc_type_supported()`, not the coarse "Mach-O ⇒ reject" rule.

### D7 On-disk structure constants

| | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| Header | 52 (`e_ident` 16 + 13 fields) | 20 (same as 64-bit) | 28 |
| Section | 40 | 40 | `LC_SEGMENT` 56 + 68×N |
| Symbol | 16 (`name/val/size/info/other/shndx`) | 18 (same as 64-bit) | 12 (`strx/type/sect/desc/value`) |
| String table | `.strtab`, `\0`-prefixed | 4-byte length prefix | same as macho64 |
| Other | `.rel.<sec>` separate section: `link`=`.symtab` index, `info`=target section index, `entsize`=8 | `TimeDateStamp = 0` (reproducible) | `flags 0`, `LC_SYMTAB` not emitted when no symbols |

> **Revised by [ADR-0271](0271-macho-seg-fileoff-align.md)**: for `macho32`, `LC_SEGMENT.fileoff` is `align_up(28 + sizeofcmds, max_align)` and `filesize = foff - fileoff` (`vmsize` stays `addr`); the `macho32` row above and the shared `macho_write()` path follow the same rule as `macho64` (ADR-0047 D3 as revised).

ELF32's section order follows **the ELF64 writer's set**: NULL → user sections (IR first-appearance order) → `.rel.<name>` (immediately after the user section) → `.symtab` → `.strtab` → `.shstrtab`. NASM's order differs (`.text`/`.data`/`.shstrtab`/`.symtab`/`.strtab`/`.rel.text`/`.rel.data`), but section indices have no semantics in ELF, so the comparison does not compare indices, only the "section name → content" mapping. `macho32`'s `vmsize` rounds up to 16 per NASM's measurement (`__text` 11 + `__data` 4 → `0x10`) — **not copied**, still written as "last section addr + size", same reason as ADR-0047 D3.

### D8 Reuse the 64-bit writers' existing policy

Section `addr`/`offset` bumped up by `align` and zero-padded (ADR-0047 D3), relocations within a section in ascending `addr` order (ADR-0047 D8), addend not rewritten (ADR-0045 D3), the `type` directive lands `Type`/`st_info` in COFF/ELF and has no landing spot in Mach-O. The three writers' structural difference is only D7's table.

### D9 Three policies added at landing based on measurement

1. **`-f elf32|win32|macho32` defaults to `bits 32`**: `asm_init`'s default bit-width follows the format (32-bit formats 32, others 64). D2 only handles "explicitly writing another bit-width errors out", not the default; if 64 were kept, it would default to emitting a 64-bit instruction stream stuffed into an i386 object.
2. **macho32's pc-relative addend also writes 0** (consistent with macho64). NASM's i386 backend writes the field as `0 − instruction end offset` (`call` 5 bytes → `fb ff ff ff`), and local symbols as the in-section offset. Both link semantics hold (the `S+A` and `S+A−P` conventions), but **this project has no ld real-machine verification**, so it picks the writing consistent with its own macho64, and the comparison script masks the relocation field before comparing bytes. Review in §5 item 4.
3. **COFF still writes an empty symbol + one `STATIC` section symbol per section + aux** (same implementation as win64), NASM writes only the latter. The empty symbol is `IMAGE_SYM_CLASS_NULL`, skipped by the linker as "non-symbol"; kept so win64/win32 share one code path (D8).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| `--format elf --bits 32` combination switch | Format and bit-width are one-to-one, the legal-combination table needs extra maintenance, and it conflicts with the existing `-f` semantics |
| Copy NASM's allowing `bits 16` mixed into elf32 | One source two bit-widths' relocation semantics would become an implicit convention; for 16-bit use `-f bin` |
| Still make `[sym]` RIP-relative under 32-bit | i386 has no such addressing mode, writing it out is necessarily wrong |
| macho32 keeps "Mach-O rejects 32-bit absolute" | Absolute addresses are the norm in a 32-bit image, rejecting them would make half the format unusable |
| Copy NASM's `dq sym` (one relocation + zero-extension warning) | The high 4 bytes silently drop the symbol, and the high address source is unknown after linking |
| `dq sym` split into two 32-bit relocations | The 0/4 addend convention has no ld verification, and it opens the door to "one source two bit-widths"; changed to reject at emission |
| Do one format at a time (elf32 first) | The user already set all three together; the three share one IR and one comparison skeleton, batching would instead wire the same thing three times |
| Three writers each copy the 64-bit implementation | Two same-shape codebases inevitably drift (the same lesson as ADR-0041 "a new emission point is always missed"); COFF/Mach-O changed to share via an `is64` parameter |

## 4. Consequences

- `lang_obj.c`: add `lang_obj_write_elf32()`; COFF and Mach-O each folded into one shared implementation (`coff_write(obj, out, is64)` / `macho_write(obj, out, is64)`), the 32-bit variants only add a few constants and one relocation mapping table — two coexisting codebases will inevitably drift (the ADR-0041 lesson).
- `lang_asm.c`: `rip_rel` determination adds `a->bits == 64`; the `bits` gate expands to four levels; `reloc_type_supported()` gives per-format adjudication for 8/16-bit and "32-bit absolute"; `emit_moffs_form` supports symbol offsets (D4's last paragraph).
- `cli.c`: three `-f` values + `format_name()` + usage/illegal-value text; `lang_run.c` three-way dispatch.
- **Verification**: `tests/compare_nasm/obj32_struct.py`, one CTest covering 4 cases × 3 formats (`obj32_struct`); `test_lang_obj` adds three formats' minimal output, full chain and negative cases (552 → 700 items).
- Docs: `design-object-files.md` gains §9 (32-bit three formats), `syntax-v0.1.md`'s `-f` values and `[sym]` semantics, manual and status synchronized.

## 5. Review triggers

1. When `bits 16` needs to be mixed into a 32-bit format (then "one source two bit-widths" relocation semantics must be redesigned).
2. When GOT/PLT or `SECTDIFF`/`SUBTRACTOR` need to be supported under 32-bit.
3. After real-machine link verification (Linux `ld`, Windows `link.exe`, macOS `ld`), D4's `dq sym` rejection conclusion and D9 item 2's macho32 addend policy must be re-checked.
4. macho32's `dq`/`dd` local symbol references currently point at the real symbol (`extern=1`), NASM uses `extern=0` + section index + field offset. Unify per actual acceptance once ld verification exists.
