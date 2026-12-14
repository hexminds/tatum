---
title: NASM `[map]` map file supported under --syntax=nasm
adr_id: ADR-0212
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0212 NASM `[map]` map file under `--syntax=nasm`

- **Status**: Accepted (2026-12-10, the user asked to close the `[map]` gap)
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm.c` (whitelist and dispatch),
  `src/lang_asm_internal.h` (`Asm.map_*`), `src/lang_asm_output.c`
  (`render_map`), `src/lang_asm.h` (`LangAsmOptions`' `map` /
  `map_path_out` / `output_name`), `src/lang_run.c` (writing the map file),
  `src/lang_asm_directive.c` (`asm_map`), `docs/security-privacy.md`
  (files the source may write), `tests/unit/test_lang_asm.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py`,
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **Related**: ADR-0074 (NASM dialect), ADR-0208 (bracket pseudo-instructions),
  ADR-0210/0211 (same batch of gaps), TC-300 (this card)

## 1. Background and problem

`[map]` makes NASM emit a map file at assembly time (section layout and symbol
addresses). tatum has no map artifact, so since TC-294 it is rejected as `AS277` and
logged as a gap. NASM 3.02 measurement (2026-12-10):

| Spelling | NASM behaviour |
| --- | --- |
| `[map]` | Summary map goes to **stdout** |
| `[map all]` | Summary, section detail and symbols go to **stdout** |
| `[map f.map]` | Summary written to the file `f.map` |
| `[map all f.map]` | Full map written to the file |
| a second `[map ...]` | No effect (the first one wins) |
| `[map a b c]` | Accepted, extra tokens ignored |
| `[map "q.map"]` | The name keeps the quotes literally; failing to open is an error |

The map body follows NASM's own text format: `- NASM Map file -`, source and output
files, program origin, section summary (Vstart/Start/Stop/Length/Class/Name), and with
`all` per-section detail plus symbols grouped by section (Real/Virtual/Name).

## 2. Decision

### D1 Bracket form only, and only under `--syntax=nasm`

`map` joins the ADR-0208 whitelist; the bare form gets no new dispatch.

### D2 Forms and which one takes effect

- `[map]`: summary to stdout;
- `[map all]`: full map to stdout;
- `[map <file>]`: summary to a file;
- `[map all <file>]`: full map to a file;
- the first `[map]` wins and later ones are ignored; extra tokens are ignored;
- arguments use the raw token text without stripping quotes (matching measurement).

### D3 Text format

Keep NASM's table skeleton, writing `tatum Map file` on the first line (no false pretence):

```
- tatum Map file --------------------------------------------------------------

Source file:  <source file>
Output file:  <output file or ->

-- Program origin -------------------------------------------------------------

%08X

-- Sections (summary) ---------------------------------------------------------

Vstart            Start             Stop              Length    Class     Name
...(one line per section, Vstart/Start/Stop are org + file offset, Length the size)

-- Sections (detailed) --------------------------------------------------------
(all only, per section: class/length/start/align/follows/vstart/valign/vfollows)

-- Symbols --------------------------------------------------------------------
(all only, grouped by section, Real and Virtual both org + file offset + symbol offset)
```

- `class`: `progbits` / `nobits` (from the section's `LANG_SEC_NOBITS`).
- `align`/`valign`: a number is printed only with an explicit `align=`, else `not defined`;
  `follows`/`vfollows` are unsupported and stay `not defined`.
- Symbols skip UNDEF (`section < 0`) and section symbols (`section_sym`).
- The differences from NASM (first line, missing attributes, virtual-address policy) define this artifact;
  the golden cases follow this document.

### D4 Layering: the assembler emits text, the CLI writes the file

`lang_asm` does no file I/O. `LangAsmOptions` gains:

- `SBuf *map`: when non-NULL, collects the map text (only if `[map]` appears);
- `const char **map_path_out`: when non-NULL, receives the target path, `NULL` = stdout;
- `const char *output_name`: header name of the output file, `NULL` records `-`.

`lang_run.c` calls the existing `outfile_write_text` after the object file and listing
are written; a failure takes the existing output-error path. When the object file is
stdout too the map text follows it (inseparable from the binary as in NASM; documented).

### D5 Security boundary

`[map]` lets the source name a file path to write: a new source-level write capability,
matching NASM. Paths resolve against the working directory and do not move tatum's
permission boundary; `docs/security-privacy.md` records "the source is trusted input, the
map path is the user's responsibility". No delete or overwrite protection, same as object output.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Accept `[map]` but write no file | Silently drops the request; ADR-0208 §3 already rejected "accept as a no-op" |
| Support only the file form and reject `[map]` without a name | NASM accepts it and writes stdout, so rejecting would invent a new rejection difference |
| `fopen` the file inside `lang_asm` | The assembler is a pure function layer; unit tests and library callers want no filesystem side effects |
| Reproduce NASM's first line and every virtual-address field | tatum has no vstart/valign/follows concept, so invented values mislead more than `not defined` |
| Write one map per `[map]` | The measurement shows only the first takes effect; follow it |

## 4. Consequences

**Positive**

- `[map]`/`[map all]` and the file forms work, closing the last bracket gap.
- The map and the listing share layout data, so no second address algorithm appears.

**Negative**

- One new user-visible artifact whose format differs from NASM in stated ways (first line, virtual addresses).
- The source gains file-writing power, so the security document needs an update.
- Object and map on stdout interleave; only the documented order helps.

## 5. Review triggers

- the map has to be diffed byte for byte against NASM, or vstart/valign/follows arrive;
- several `[map]` calls or a sandbox limit on the map path are needed;
- object-format Virtual addresses need independent semantics.

## 6. Grounds

- NASM 3.02 measurement (2026-12-10): the §1 table and the `[map all]` sample output.
- `Section`/`LangObjSym` layout: `src/lang_asm_internal.h`, `src/lang_obj.h`.
- Output entry point: `outfile_write_text` in `lang_run.c` (the listing's path too).
