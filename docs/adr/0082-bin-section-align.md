---
title: `-f bin` multi-section concatenation aligned the NASM way
adr_id: ADR-0082
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0082 `-f bin` multi-section concatenation aligned the NASM way

- **Status**: Accepted (2026-11-23T19:07:46+08:00; TC-118 was selected by the user from the "next card" options, aiming to eliminate the syntax matrix's only `diff:`—silently wrong bytes are more dangerous than `gap`)
- **Date**: 2026-11-23 (TC-118)
- **Impact**: `src/lang_asm.c` / `src/lang_obj.c` / `src/lang_obj.h` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/`; the deviation register in `docs/adr/0074-nasm-syntax-mode.md` §4 is rewritten accordingly.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0054 (evidence levels), ADR-0031 (section default attribute criterion), ADR-0060 (listing section stats)

## 1. Background

TC-109 pinned one `diff:bin-section-align` in `nasm_syntax_matrix`:

```asm
bits 32
section .text
db 0x11
section .data
db 0xAA
```

NASM 3.02 emits `11 00 00 00 aa`, Tatum emits `11 aa`. Both accept the source, but the artifacts silently differ; this is not "not yet supported" but "already producing wrong bytes", so it takes priority over the remaining 5 `gap`s.

ADR-0074 §4 at the time explicitly said "flat binary's `section align=` is not yet effective" and "when concatenating multiple sections under `-f bin`, NASM aligns sections (default 4) while Tatum packs them tight". This ADR replaces those two: fill it in only under `--syntax=nasm -f bin`; the default Tatum dialect's tight flat-binary semantics stay unchanged.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 compiled on Jun 28 2026; commands like `nasm -f bin -o out.bin case.asm`, read back byte by byte.
- Implementation source: NASM 3.02 tag `output/outbin.c`, read-only verification, its repository unmodified.
- Local script: `temp/tc118/probe_section_align.py` (temporary evidence, not part of the gates).

### 2.2 Facts from the NASM source

`binfmt_init()` creates a default `.text` section before parsing source:

```c
sections = last_section = nasm_zalloc(sizeof(struct Section));
last_section->name = nasm_strdup(".text");
last_section->contents = saa_init(1L);
last_section->flags = TYPE_DEFINED | TYPE_PROGBITS;
```

`bin_secname()` gives only `.data`/`.bss` types to sections created on demand, where `.bss` is `TYPE_NOBITS` with `prev = NULL`; all other new sections are `TYPE_PROGBITS`.

`bin_cleanup()`'s Step 3 computes section start addresses:

```c
if (!(g->flags & ALIGN_DEFINED)) {
    /* Default to an alignment of 4 if unspecified. */
    g->align = 4;
    g->flags |= ALIGN_DEFINED;
}
g->start = ALIGN(pend, g->align);
```

and immediately after it:

```c
/* Ignore zero-length sections. */
if (g->start < pend) continue;
pend = g->start + g->length;
```

`do_output_bin()` writes the file:

```c
if (!(s->flags & TYPE_PROGBITS)) continue;
if (s->length == 0) continue;
nasm_assert(addr <= s->start);
fwritezero(s->start - addr, ofile);
saa_fpwrite(s->contents, ofile);
addr = s->start + s->length;
```

That is: **fill bytes are 0; empty and nobits sections take no file bytes and do not advance the file offset of later sections; the alignment basis is the start address after `org`, not the current output file length.**

### 2.3 Byte-level samples

| Case (starting with `bits 32`) | NASM 3.02 output |
| --- | --- |
| `.text: db 11` → `.data: db AA` | `11 00 00 00 aa` |
| both sections `align=1` | `11 aa` |
| both sections `align=2` | `11 00 aa` |
| both sections `align=4` | `11 00 00 00 aa` |
| both sections `align=8` | `11 00 00 00 00 00 00 00 aa` |
| `.data align=16` (previous section 1 byte) | `11` + 15×`00` + `aa` |
| an empty section inserted in between | same as without |
| `.text: db 1` → `.data: db 2` → `.text: db 3` | `01 03 00 00 02` |
| `.data` written first, `db AA` → `.text` written later, `db 11` | `11 00 00 00 aa` |
| after `org 1`, two sections of 1 byte each | `01 00 00 02` |
| after `org 3`, two sections of 1 byte each | `01 02` |
| `.bss resb 3` between two sections | no bss bytes written, same as the baseline |
| three custom sections of 1 byte each | `01 00 00 00 02 00 00 00 03` |

Additional fact: the `align 16` pseudo-instruction still fills `0x90` inside a section (ADR-0074 D6), separate from this decision's **inter-section zero fill**; an explicit `section .text align=16` only affects that section's own start and is invisible as the first section.

## 3. Decision

- **D1 Scope**: enable NASM section-aligned concatenation only under `--syntax=nasm` with `-f bin`. The default Tatum dialect, object formats and `tatum-dbg` keep their existing bytes.
- **D2 Default section and ordering**: NASM bin mode pre-creates an empty `.text` (progbits) before assembly starts, with the current section being `.text`; later new sections are appended in first-appearance order. `.bss` is marked nobits when created on demand and skipped on output. This card does not support `start=` / `follows=` / `vstart=` or `valign=`; those still get rejected with the existing `AS153`—this is not "silently outputting in the wrong order".
- **D3 Section alignment values**: in NASM bin mode, sections without an explicit `align=` are always 4, no longer inheriting the object format's `.text`=16 / `.data`=8; explicit `align=N` still requires a positive power of two, reusing `AS147` / `AS148`.
- **D4 Concatenation algorithm**: `LangObj` gains two layout fields, `bin_section_align` and `org_base`. Only when the former is true does the writer: initialize the address cursor from `org_base`, skip nobits and zero-length sections one by one, round the cursor up to the section's `align`, write `start - addr` zero bytes, then write the section bytes and advance the cursor by **section size**. When it is false, the existing tight packing stays.
- **D5 Diagnostics**: no new diagnostic codes. The legality of explicit alignment values is still checked by `asm_section()` in the first pass; padding from section alignment belongs to no source statement, enters neither the listing's byte column nor xref, and does not change `; stats`'s `size` (per ADR-0060, a section's `size` remains its in-section size).
- **D6 Boundary with `times`/`$$`**: the existing definition of `$$` is unchanged (for flat binary, the section concatenation start). The new inter-section zero padding does not inject symbol values, so `$` in adjacent sections does not drift as the output layout changes; this card only changes final file bytes, not expression-evaluation criteria.

## 4. Alternatives

- **A Change only the expected bytes in the matrix case**: hides silently wrong bytes and invalidates the criterion; rejected.
- **B Align sections in all dialects and all formats**: would change the Tatum dialect's existing flat-binary artifacts and many goldens, exceeding the `--syntax=nasm` isolation boundary; rejected.
- **C Fully port NASM's `start=` / `follows=` / `vfollows=` grouping and ordering**: source parsing and the diagnostic surface would expand significantly; the current matrix and corpus have no such forms, so D2 explicitly rejects them for now, leaving a separate proposal later.
- **D Insert fill bytes directly in `asm_finalize_obj()`**: would mix "layout" into "IR handoff", and the writer is still the final byte exit, so both could fill again; rejected.

## 5. Risks and verification

- The bin writer must distinguish `size` from `bytes.len`: nobits sections have only `size`, and only advancing the cursor by it makes later sections' alignment basis match NASM's virtual addresses; the actual file still skips nobits bytes.
- Pre-creating `.text` turns "source writes only `.data`" into NASM's `.text` → `.data` order; the empty `.text` takes no bytes, so single-section source artifacts are unchanged, but the listing's section list gains an empty `.text`. This is NASM's initialization behavior; accept it and pin it in unit cases.
- Verification: `nasm_syntax_matrix` deletes the `diff` registration for `bin-section-align` and adds positive cases for explicit alignment, source-file order, `org`, empty sections, and `.bss`; `nasm_macro_matrix` and `nasm_corpus_syntax` do not regress; Debug/Release CTest and `tests/unit_tests.py` all green; the seven documentation gates all green.
