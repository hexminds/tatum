---
title: Add macho64 (Mach-O x86-64) object file output
adr_id: ADR-0047
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# ADR-0047 `-f macho64`: Mach-O x86-64 object file output

- **Status**: Accepted (landed 2026-11-19, TC-055)
- **Date**: 2026-11-19
- **Scope**: `src/lang_obj.{c,h}` (third writer), `src/cli.c` (`-f` values), `src/lang_asm.c` (diagnostic for 32-bit absolute addressing), `tests/compare_nasm/` (new comparison script), `docs/design-object-files.md`, `docs/syntax-v0.1.md`; language-visible behavior: a new `-f` value, and some relocations error out under this format
- **Related**: `roadmap` §12 P9 (ELF64 completed in the batches before TC-053, COFF AMD64 see ADR-0045, symbol `type` see ADR-0046); this is the last item of P9

## 1. Background and problem

The `LangObj` IR is format-agnostic, and the first two writers (`bin`/`elf64`, `win64`) have already proven the "just add a writer" path works. Mach-O has four substantive differences from the other two, not something a magic-number swap can paper over:

1. **The header is "header + load commands" rather than "header + section table"**. Sections hang under `LC_SEGMENT_64`, with `nsects` 80-byte section headers immediately following; when there are no symbols, `LC_SYMTAB` is not emitted at all.
2. **Relocations hang on the section**, each 8 bytes: `int32 addr` + a packed `info` (`symnum` low 24 bits, `pcrel` bit24, `length` bits 25–26, `extern` bit27, `type` bits 28–31). Only three types are available: `UNSIGNED`(0), `SIGNED`(1), `BRANCH`(2).
3. **32-bit absolute addressing is entirely unsupported**. `mov eax, sym`, `dd sym`, `dw sym`, `[abs sym]` under `nasm -f macho64` **all** report `Mach-O 64-bit format does not support 32-bit absolute addresses`; ld64 rejects them too (32-bit absolute addresses are unlinkable under the 64-bit image layout).
4. **Section names are two-level "segment + section"**, 16 bytes each; `.text`/`.data`/`.bss`/`.rodata` have recognized mappings, and NASM rejects all other names outright (requiring the two-part `section __DATA,mysec`).

### Measured baseline (`nasm -f macho64`, NASM 3.02)

Three-section case (`call g` / `mov eax,[g+8]` / `mov rbx,[rel g+16]` / `ret` + `dq g` + `rodata`):

| Item | Value |
| --- | --- |
| Header | `magic 0xfeedfacf`, `cputype 0x01000007`, `cpusubtype 3`, `filetype 1` (MH_OBJECT), `flags 0` |
| Load commands | `ncmds 2`: `LC_SEGMENT_64`(0x19, 312) + `LC_SYMTAB`(0x2, 24) |
| Segment | `segname ""`, `vmaddr 0`, `vmsize 0x28` (Σ section sizes), `fileoff 368` (=32+336), `filesize 40` (Σ progbits), `maxprot=initprot=7` |
| Sections | `__text/__TEXT` 20 bytes `flags 0x80000700`, `__data/__DATA` 16 `0x300`, `__const/__TEXT` 4 `0x0` |
| Symbols | `local1`(N_SECT) → `f`(N_SECT\|N_EXT) → `gv`(same) → `g`(N_UNDF\|N_EXT) |
| Relocations | `__text` three entries in **descending** addr order: `0xe SIGNED`, `0x7 SIGNED`, `0x1 BRANCH`; `__data` one `UNSIGNED` (len=3, 8 bytes) |

Four more measured facts: `__text` without relocations has `flags 0x80000400` (missing the `LOC_RELOC|EXT_RELOC` bits); with no symbols at all, `LC_SYMTAB` is **not** emitted; `nasm`'s section `align` field is always 0; a pure `.bss` source also gets a `size 0` `__text`.

## 2. Decision

### D1 The format name is `macho64`

NASM's 32-bit variant is called `macho32`, aliased `macho`. We keep the name `-f macho64`, and `macho`/`macho32` **do not take names**, left for future 32-bit output (P10). `LangAsmFormat` gains `LANG_FMT_MACHO64`, and `cli.c`'s `-f` parsing and error text are synchronized.

### D2 Only `bits 64` is supported

Same policy as win64: `bits 16`/`bits 32` report `format 'macho64' requires bits 64`, with no "assume 64-bit automatically" guessing.

### D3 A single `LC_SEGMENT_64`, with an empty `segname`

The MH_OBJECT convention is a single unnamed segment covering the whole file: `vmaddr = 0`, `vmsize = last section addr + last section size` (including zerofill and inter-section padding), `fileoff = 32 + sizeofcmds`, `filesize = sum of each section's file footprint` (including alignment padding before the first section), `maxprot = initprot = 7`. Section headers immediately follow `LC_SEGMENT_64`, 80 bytes each.

**Section addresses and file offsets are both bumped up by the section `align`** (`.text`/executable sections 16, others 8). `addr` is the section's offset in address space, `offset` is its offset in the file, and the two use the same alignment value so the mapping within the segment stays consistent; the `align` field stores `log2(align)`, and a zerofill section has `offset = 0`.

> **Revised by [ADR-0271](0271-macho-seg-fileoff-align.md)**: `fileoff` is now `align_up(32 + sizeofcmds, max_align)` (the maximum section alignment) rather than `32 + sizeofcmds`, and `filesize = foff - fileoff`; `vmsize` stays `addr`. This keeps `filesize <= vmsize` and `sec_addr == sec_off - fileoff` when `32 + sizeofcmds` is not aligned. The rest of D3 is unchanged.

**Deliberate difference from NASM**: `nasm -f macho64` writes every section's `align` as 0 and leaves no gap between sections, so `addr`/`offset`/`vmsize`/`filesize` are all smaller. This implementation takes "real alignment + zero padding": the output is friendlier to the linker (ld64 aligns itself anyway), and it is consistent with the existing policy of the elf64/win64 writers. The cost is these four fields cannot be compared against NASM, and the comparison script skips them per D6's policy. Likewise, a pure `.bss` source does **not** get a `size 0` `__text` added (NASM adds one), and an empty source emits only a segment command with `nsects = 0`.

### D4 Section name mapping: four recognized names + everything else falls to `__DATA`

| IR section | Segment | Section | Section type bits |
| --- | --- | --- | --- |
| `.text` | `__TEXT` | `__text` | `S_REGULAR \| PURE_INSTRUCTIONS \| SOME_INSTRUCTIONS` |
| `.data` | `__DATA` | `__data` | `S_REGULAR` |
| `.bss` | `__DATA` | `__bss` | `S_ZEROFILL` (`offset = 0`, not in file bytes) |
| `.rodata` | `__TEXT` | `__const` | `S_REGULAR` |
| other `.foo` | `__DATA` (`__TEXT` if the IR carries `SHF_EXECINSTR`) | `__foo` | per the IR's type and flags |

Extra bits: when a section has relocations, set `LOC_RELOC|EXT_RELOC` (same as NASM); `PURE_INSTRUCTIONS|SOME_INSTRUCTIONS` only for executable sections.

**Deliberate difference from NASM**: NASM requires the two-part `section __DATA,mysec` for unknown names, and reports `unknown section name` for any single name. This implementation maps automatically per the table above — the reason is this project's `section <name>` has only one part, so copying NASM would make custom sections unusable under macho64, breaking "one source across formats". A section name (including the `__` prefix and NUL) over 16 bytes reports `section name '__…' is longer than 15 characters in Mach-O`, with **no silent truncation** (truncation would let two different sections collide on the same name).

### D5 Relocation type mapping; 32-bit absolute addressing errors out

| Internal type | Mach-O type | `pcrel` | `length` |
| --- | --- | --- | --- |
| `R_X86_64_64` | `UNSIGNED`(0) | 0 | 3 (8 bytes) |
| `R_X86_64_PC32` | `SIGNED`(1) | 1 | 2 (4 bytes) |
| `R_X86_64_PLT32` | `BRANCH`(2) | 1 | 2 (4 bytes) |
| `R_X86_64_32` / `32S` / `16` / `8` | none | — | **errors at emission** |

Diagnostic (with line and column):

```text
tatum: a.asm:4:13: error: Mach-O (macho64) has no 32-bit absolute relocation;
use a 64-bit absolute or RIP-relative form
```

Same rationale as ADR-0045 D4: ld64 itself rejects 32-bit absolute addresses (unlinkable in a 64-bit image), so the error is correct; placing it at emission rather than in the writer is to preserve the source location.

**The addend is not rewritten** (same conclusion as COFF, different reason): Mach-O relocations have no explicit addend field, the addend is the value already in the relocated field; the `X86_64_RELOC_SIGNED` semantics is "a 32-bit displacement from the **end of the instruction**", i.e. `S + A − (P + 4)`, consistent with COFF's `REL32`. The measurement confirms it: `mov eax,[g+8]`'s disp field is exactly `08 00 00 00`, not folded by −4.

### D6 Symbol table: `nlist_64`, locals first, no `LC_SYMTAB` when there are no symbols

- `nlist_64` is 16 bytes: `n_strx u32`, `n_type u8`, `n_sect u8`, `n_desc u16`, `n_value u64`;
- `n_type`: local definition `N_SECT`(0x0e), global definition `N_SECT|N_EXT`(0x0f), undefined `N_UNDF|N_EXT`(0x01); `n_sect` is the 1-based section number, 0 for undefined;
- Order: **local definitions → global definitions → undefined** (NASM's measured grouping is exactly this, the same reason as ELF's "LOCAL contiguous first");
- `n_desc` always 0 (same as NASM; library ordinal left to link time);
- The string table starts with `\0`, appends symbol names in order, no deduplication (consistent with the ELF writer's status quo);
- **When there are no symbols at all, `LC_SYMTAB` is not emitted** (same as NASM).

The `st_size` counterpart in Mach-O: `nlist_64` has no size field, so functions/objects declared by the `type` directive have **no landing spot** on the Mach-O side, accepted but producing no byte difference (see D7).

### D7 The `type` directive has no effect on macho64

Mach-O's symbol table has no "function/object" type bit (that concept exists only in COFF `Type` and ELF `st_info`). `type` under `-f macho64` does **not error**, it just produces no bytes — the same trade-off as `object` writing 0 under `-f win64`: one source must compile across formats, and attributes a format cannot express are silently degraded, recorded in the docs.

### D8 Relocations within a section are written in ascending `addr` order

NASM's measured `__text` relocations are **descending** (`0xe`, `0x7`, `0x1`, i.e. the reverse of creation order). This implementation performs one **stable** sort on each section's relocations in the writer (insertion sort, multiple entries at the same `offset` keep their emission order), written to disk in ascending `r_address` order.

The reason for ascending order has two practical benefits: first, it matches the look of the elf64/win64 writers (their order is address order), and second, an address-ordered relocation table means manual checks and line-by-line `otool -rv` comparison never need to jump back and forth. The order difference from NASM does not affect link semantics (the relocation table is a set), and the comparison script compares as sets.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Format name `macho` | Opposite of NASM (`macho` is 32-bit), leaving no name for future 32-bit output |
| Unknown section names error out like NASM | This project's `section <name>` has only one part, so erroring would make custom sections unusable under macho64, breaking cross-format |
| Truncate section names over 16 bytes | Two different sections would collide on the same name, a silent mislink |
| Write 32-bit absolute relocations as `UNSIGNED` + `length 2` | ld64 rejects (`32-bit absolute addressing is not supported`), so the output would be a wasted file |
| Rewrite the addend as `field − 4` (copy ELF) | `SIGNED`'s semantics is "from the end of the instruction", so subtracting 4 would shift the whole displacement by 4 bytes |
| Emit multiple `LC_SEGMENT_64`, one per section | The MH_OBJECT convention is a single unnamed segment; more commands only make the output harder to compare, with zero benefit |
| Use `LC_DYSYMTAB` to mark the local symbol range | MH_OBJECT does not require it, and NASM does not emit it; one more command just widens the failure surface |
| Copy NASM's section `align` (always 0, no inter-section gap) | The three writers' alignment policies would fork; and the output declares "16-byte-aligned code" as 1-byte-aligned, so the linker must still rearrange, pushing the responsibility downstream |
| Relocations in NASM's creation order (measured as descending) | Opposite of the elf64/win64 look, requiring jumping back and forth to check the relocation table; the order has no link-semantics effect, and switching to ascending costs nothing |

## 4. Consequences

- `lang_obj.c` gains ~300 lines of `lang_obj_write_macho64()`; the `LangObj` IR is untouched (section name mapping is done inside the writer, not in the IR — IR section names are a language-level concept).
- `lang_asm.c` gains one emission-time diagnostic (32-bit absolute addressing), sharing the same call site as ADR-0045 D4's 8/16-bit diagnostic, dispatching the text by format.
- `cli.c`'s `-f` gains a value; `lang_run.c`'s writer dispatch gains one branch.
- **Verification policy**: no whole-file byte-for-byte comparison — D3's alignment policy and D8's relocation order are two deliberate differences, so `vmsize`/`filesize`/`addr`/`offset`/`align` are all out of alignment. A new `tests/compare_nasm/macho_struct.py` compares five groups of facts: header fields (`magic` through `sizeofcmds`), the single unnamed segment's `vmaddr`/`maxprot`/`initprot`, each section's `(sectname, segname, size, flags, bytes)`, the relocation **set** `(section, in-section offset, pcrel, length, extern, type, target symbol name)`, and the symbol **set** `(name, n_type, section, in-section value = n_value − section addr)`.
- Docs: `design-object-files.md` gains §8 (Mach-O); `syntax-v0.1.md`'s `-f` values and "32-bit absolute addressing is unavailable under macho64".
- **Not done**: no `macho32`, no `LC_DYSYMTAB`/`LC_BUILD_VERSION`/`LC_UUID`, no `X86_64_RELOC_GOT*`/`SUBTRACTOR`/`SIGNED_1/2/4`, no dyld semantics like `@rpath`.

## 5. Review triggers

1. When `macho32` or link-time symbols (the local/external ranges of `LC_DYSYMTAB`) need to be produced.
2. When a runtime actually needs to be linked on macOS (no ld64 locally, only structural comparison; once real-machine verification exists, D5's addend conclusion must be re-checked).
3. When NASM's `macho64` output structure changes (the baseline version in `reference/sources.md` is upgraded).
