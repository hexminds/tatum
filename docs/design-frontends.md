---
title: Output, CLI and Dialects
doc_id: DESIGN-FRONTENDS
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: design
source_of_truth: true
---

# Output, CLI and Dialects

> **Audience**: developers, testers, and maintainers; AI agents as needed (mandatory constraints in `AGENTS.md`).
>
> This document is the normative contract for how tatum is driven and what it emits: the dialect-driven pipeline, the output/CLI surface, and the two listing formats. It states only facts and decisions already made; the option-by-option reference is `keywords.md` §7, and dialect details cite their ADRs.

## 1. Dialect Architecture

Tatum has one execution pipeline bound to `--syntax` (ADR-0260): `--syntax` is the single selector for both the assembly dialect and its macro/expansion stage. `--frontend`, `-a`, and `--assemble` are removed; passing any of them is an unrecognized-option error (`CL011`, exit code 2). Growth of the pipeline is controlled by `TatumOptions.mode`: `TATUM_MODE_ASSEMBLE` (0, default, assemble to an artifact), `TATUM_MODE_PREPROCESS` (1, `-E`, stop after the macro/expansion stage and write text), and `TATUM_MODE_ASSEMBLE_NO_PREPROC` (2, `--no-preprocess`, assemble already-expanded input for the three text-preprocessed dialects).

| `--syntax` | Intended source | Macro / expansion stage | Default pipeline | `-E` output | `-M` dependencies |
| --- | --- | --- | --- | --- | --- |
| `tatum` (default) | native tatum (`.ttm`) | Hygienic `#` expansion (`#macro`, `#const`, `#var`, `#if`, `#for`, `#while`, `#include`, `#import`) | `#` expand → assemble | Expanded pure-assembly text | `#include` / `#import` |
| `nasm` | NASM 3.02 compatible (`.asm`) | NASM `%` text preprocessor (`%define`, `%macro`, `%rep`, `%include`, ...) | `%` preproc → assemble in memory | `%`-expanded text | `%include` |
| `masm` | MASM compatible (`.asm`) | MASM text preprocessor (`MACRO`, `REPT`, `IF`, `INCLUDE`, ...) | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |
| `asm86` | IBM PC 5150 BIOS / ASM86 (`.asm`) | MASM text preprocessor (`pp_set_masm` enabled for both `masm` and `asm86`) | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |

**Strict macro isolation**: under `--syntax=tatum`, `%`-prefixed directives are rejected with `AS165` (the message points at native `#` directives or `--syntax=nasm`); under `--syntax=nasm`, `--syntax=masm`, and `--syntax=asm86`, tatum-native `#` meta-directives are disabled in the lexer (`meta_enabled = 0`, so `#` follows that dialect's ordinary lexical rule and never executes hygiene metaprogramming). `%line` position markers remain available to the assembler under text-preprocessed dialects.

### 1.1 Entry points and dispatch

`tatum_run_file()` and `tatum_run_stream()` are the single library entry points. Both latch the input and then dispatch in `src/preproc.c` (`dispatch_run()`) on `opt->mode` and `opt->syntax`:

- `syntax == TATUM_SYNTAX_TATUM`: `TATUM_MODE_PREPROCESS` → `lang_run_stream()` with the IR text renderer (`-E`); `TATUM_MODE_ASSEMBLE` → `lang_run_stream()`.
- `syntax == NASM | MASM | ASM86`: `TATUM_MODE_PREPROCESS` → `run_stream()` (with the MASM preprocessor enabled for `MASM` and `ASM86`); `TATUM_MODE_ASSEMBLE` → `run_pipeline()` (in-memory `run_stream_into()` → `lang_run_text()`); `TATUM_MODE_ASSEMBLE_NO_PREPROC` → `lang_run_stream()`.
- `-M`/`--dependencies` takes the text-preprocessor path for the three text dialects (dependency tracing) and the `lang_run_stream()` path for `tatum`.

### 1.2 The text-preprocessor pipeline

`run_pipeline()` chains the two stages for `nasm`/`masm`/`asm86` through an in-memory `SBuf` — there is no intermediate file (ADR-0071 D3, retained by ADR-0260):

1. **Preprocess** in `TATUM_MODE_PREPROCESS` with line markers forced on (`emit_line_markers = 1`, ADR-0071 D4), so the later assembly listing and symbol table keep source line numbers. Listing, dependency, `--emit-asm`, and `--dump-tokens` output are cleared for this stage.
2. **Assemble** the expanded text with `lang_run_text()`, passing the original input name so diagnostics and the listing header stay in the user's terms.

The `%pragma` state (ADR-0094 D6) crosses the two stages through a `TatumPragmas` on the stack — both stages run in the same process, so no global is needed.

### 1.3 Defaults

A zero-initialized `TatumOptions` (`mode = 0`, `syntax = 0`) means "assemble native tatum source": the library default and the CLI default now agree (`--syntax=tatum`, assembling mode). The `TATUM_MODE_*` constants replace the former `TATUM_FRONTEND_*` constants.

## 2. Output and CLI

- Native tatum (`--syntax=tatum`, the default) assembles programs as flat binary by default (`-o` specifies the output file; without `-o` the artifact name is derived, see `keywords.md` §7). It supports AST-level `#include "<path>"` (double-quoted path resolved relative to the including file then `-I` directories, bounded by `--max-include`, non-idempotent, per ADR-0241 D1), isolated declaration-only `#import "<path>" [as <alias>]` modules with `alias::NAME` / `alias::macro(...)` static namespaces (§4.7, ADR-0241 D3), and `-M`/`--dependencies` to emit deduplicated Makefile dependency rules including both `#include` and `#import` paths (mutually exclusive with `--emit-asm`/`--dump-tokens`/`-l`; stdin requires `-o`, per ADR-0241 D2). `-D NAME[=VAL]` binds a top-level `#const` value under native tatum (`-D NAME` alone binds 1, later `-D` wins, invalid names/values report `CL002`). `-E`/`--preprocess` emits the hygienically expanded pure-assembly text (the same IR renderer as `--emit-asm`; no `#` directives remain). The text-preprocessed dialects (`nasm`/`masm`/`asm86`) preprocess then assemble in one command; `-E` emits their expanded text and `--no-preprocess` assembles already-expanded input (`CL007` under `--syntax=tatum`; `CL006` together with `-E` or `-M`).
- `-f, --format <bin|elf64|win64|macho64|elf32|win32|macho32|omf>`: output format for assembling modes, default bin. The seven formats other than `bin` produce relocatable object files (ELF64 `ET_REL` / COFF AMD64 / Mach-O x86-64 `MH_OBJECT`, i386 ELF32 / COFF / Mach-O, and 16-bit OMF, see ADR-0024, ADR-0045, ADR-0047, ADR-0048, ADR-0223), are rejected with `-E` (`tatum: --format=<format> and --preprocess (-E) are mutually exclusive`), are mutually exclusive with `--emit-asm` (`tatum: --format=<format> and --emit-asm
  are mutually exclusive`), and invalid values report `tatum: invalid format '<value>' (expected 'bin', 'elf64', 'win64', 'macho64', 'elf32', 'win32', 'macho32' or 'omf')`. Object files are likewise written through
  `-o` or stdout (binary mode on Windows).
- `-O<n>`: encoding-selection level (ADR-0213 / ADR-0091), orthogonal to `--syntax`. Three levels: `-O0` does not shrink sign-extended imm8 (except explicit `byte`/`strict`), `mov r64` only uses movabs, `jmp` is always near while `jcc` still chooses short/near by rel8 fit; `-O1` shrinks imm8, `mov r64` still only movabs, and both `jmp` and `jcc` are always near; `-O2`/`-O3`/`-O10`/`-Ox` (including leading zeros, `+` signs, and overflowing decimal values) are byte-identical to no `-O`. Explicit `byte`/`short`/`near` take precedence over the level; `--branch-relax none` forces all near for all three levels. Only "invalid value" (non-numeric, negative, empty, uppercase `X`, `-Oz`) reports `tatum: error[CL022]: ...` and exits 2. Repeated options use the last one; `-O` has only a short form, no long alias, and no config key.
- `-g, --debug-info`: emit debug info for all object formats (ADR-0099 / ADR-0101):
  - `-f elf32`/`-f elf64`: **DWARF 3**, appending `.debug_info`, `.debug_abbrev`, `.debug_line`, `.debug_aranges` and corresponding relocation sections; `.debug_aranges` low_pc carries a relocation, high_pc is a constant, and padding after the header brings the first entry to an 8-byte boundary (also for 32-bit, ADR-0102);
  - `-f macho32`/`-f macho64`: **DWARF 2** (TC-138), with `__debug_abbrev`/`__debug_info`/`__debug_line`/`__debug_str` in the `__DWARF` segment, strings using `DW_FORM_strp`, addresses as section offsets without relocations, section flags `0x02000000` (measured with NASM 3.02, no `__debug_aranges`);
  - `-f win32`/`-f win64`: **CodeView 8** (TC-139 / TC-141), with `.debug$S` (sig=4, subsections f3 STRTAB / f4 FILECHKSMS / f2 LINES / f1 SYMBOLS, each padded 0–3 bytes to a 4-byte boundary) and `.debug$T` (sig=4, `LF_ARGLIST` + `LF_PROCEDURE`, the latter with 12 bytes of data and arglist index `0x1000`), section flags `0x42100040`; f2 uses a C13 line block (`NameIndex` + `BlockSize`
    + first entry absolute address, remaining entries section-relative increments), with address fields using `SECREL` and section-number fields `SECTION`; the first COFF symbol is `.file` (class 103) plus aux with `-g`, and **no all-zero first symbol without `-g` either** (ADR-0102). CU/compiland records carry source file and code address range; the line table maps every byte-producing statement to a source line (coordinates from `LangAsmSpans` + `LangSrcMap`, or input lines directly without `%line`); for DWARF (ELF/Mach-O) the single CU `DW_AT_name` and `file_names` entry use the file carried by the `%line` marker governing the first byte-producing `.text` statement (falling back to the input path when no marker applies; markers naming several files still share this one entry), while CodeView keeps the input path; verification is semantic comparison rather than byte-for-byte (producer/absolute paths differ). Real consumers have been verified (ADR-0102 §6): `llvm-symbolizer` gives source lines for ELF32/ELF64 and win32/win64 linked artifacts, with Windows linking done by MSVC `link.exe /DEBUG` rc=0. Without `-g`, object bytes are unchanged (the only necessary change on Windows is removal of the all-zero first symbol); the config key is `debug-info` (boolean, overridden by the CLI). Combined with `-f bin` and `-E`/`--emit-asm`/`--dump-tokens`, it reports `tatum: error[CL006]: ...`. For native `lang` `#macro` expansions without a matching `%line` mark, the line-table row for a macro-body statement resolves to the **outermost call line** in user code (ADR-0242 D4); `%line` marks still win when present. Local-variable/type DIEs and `.debug_frame` are out of scope.
- `-Werror` / `-w+error`: promote all `warning`s to `error` (exit 1, no artifact); `-Wno-error` / `-w-error` cancels promotion (ADR-0100 / TC-137). `-Werror=<code-or-prefix>` / `-w+error=<code-or-prefix>` promotes only the specified spec, and `-Wno-error=<code-or-prefix>` / `-w-error=<code-or-prefix>` cancels it; an exact code overrides a two-digit prefix, and later same-level writes override earlier ones. `-Wno-<code-or-prefix>` / `-w-<code-or-prefix>` is an alias of `--suppress`, still using the three-source union. Only short-option spellings are supported (no long alias). Tatum has no warning disabled by default, so pure enable (`-WPP072`, `-w+PP072`) reports `tatum: error[CL023]: ...` and exits 2; unregistered specs and specs pointing only to errors/notes likewise report `CL023`. Unlike NASM's semantic classes (`user`, `pp-*`, …), specs use only the 11 two-digit prefixes or five-digit codes; promotion exists only in the CLI and public `TatumOptions` fields, with no config key, and does not apply to `--disasm` (combination reports `CL006`).
- `--syntax <tatum|nasm|asm86|masm>`: assembly **dialect** and macro/expansion stage selector, default `tatum` (ADR-0074, ADR-0162, ADR-0217, ADR-0260). `--syntax=nasm -E` yields `%`-expanded text, `--syntax=nasm` means "macro expansion + NASM-syntax assembly", and `--syntax=masm|asm86` runs the MASM text preprocessor. Invalid values report `tatum: error[CL001]: invalid syntax '<value>' (expected 'tatum', 'nasm', 'asm86' or 'masm')`. See §2.3 and §2.4 for value differences.
- **Source extensions** (ADR-0259): `.asm` (NASM-dialect-compatible) and `.ttm` (tatum-native, may use `#` directives) are the two canonical source extensions; the legacy `.tasm` extension is removed. The dialect is never selected by extension (ADR-0259, ADR-0260): both `.asm` and `.ttm` use the `--syntax` dialect in effect (default `tatum`), and `-E`/`--no-preprocess` keep their explicit meaning. When the input basename ends in `.ttm` (case-insensitive) and `--syntax=nasm` or `--syntax=masm` is in effect, tatum emits `warning[CL025]` (".ttm source with --syntax=<nasm|masm>: tatum '#' directives may not assemble under a NASM/MASM dialect") but still compiles with exit code 0. The warning is skipped for standard input (`-`, where there is no file name to judge) and never fires for `.asm` inputs or the `tatum`/`asm86` dialects.
- `--emit-asm` remains a diagnostic dump: it emits normalized statement IR text and generates no binary (mutually exclusive with `-E`, `--no-preprocess`, and `-M`). `-E` under native tatum uses the same IR text renderer for the expanded assembly text.
- `-l, --list <file>`: write the listing to `<file>`, with `-` meaning stdout. Content falls into two classes: assembling modes produce an **assembly listing** (§2.1), and `-E` on a text-preprocessed dialect (`nasm`/`masm`/`asm86`) produces a **preprocessor listing** (§2.2). Under `--syntax=tatum`, `-l` with `-E` is mutually exclusive (`CL006`). It is mutually exclusive with `--emit-asm` / `--dump-tokens` / `-M` (reporting `tatum: --list and --emit-asm are
  mutually exclusive` / `... --dump-tokens ...` / `... --dependencies ...`),
  the listing and `-o` may not point to the same file (`tatum: --list and --output must be different
  files`, also rejected when the target does not yet exist), and they may not both be stdout (`tatum: listing and output cannot both go to stdout`). The listing is written after the binary; if binary writing fails, no listing is written.

### 2.1 Listing Format

A listing is plain text with platform line endings (CRLF on Windows), UTF-8, consisting of a header, section markers, per-statement records, and trailing symbol table and cross-reference sections:

```text
; tatum listing for <input filename> (source <source filename>)
; format <bin|elf64|win64|macho64|elf32|win32|macho32|omf>
; source <source filename>
; section <section name>
<line>  <address>  <machine-code bytes>        <source>  ; <- %<macro>

; symbols (<n>)
name              value  sec    line
<symbol>           <address>  <section>  <definition line>

; xref (<m>)
symbol            refs
<symbol>           <reference positions + access marks, ascending, deduplicated, comma-separated>
```

- **Header** has two lines: input filename and output format. The filename is the path exactly as given on the command line. When the input carries `%line` position markers (below), the first line appends ` (source <source filename>)`; with multiple sources (`%include`), the first is named and later `; source <filename>` markers show switch points. Under **pipeline mode** (`--syntax=nasm|masm|asm86`, assembling mode), the input name handed to the assembly stage is the source file itself, so `(source ...)` and `for ...` repeat the same path and the suffix is omitted (ADR-0071 D8).
- **Section marker** `; section <name>` is emitted when the current section changes for a statement; it is not emitted before statements such as `org`, `cpu`, and `bits` that have not yet entered any section.
- The **line-number column** is the starting line of the statement in the source file, right-aligned to 5 columns. Without `%line` markers, the "source file" is the **assembler input** (the preprocessor output `.pp` in a two-stage flow), and the line number is that file's line.
- The **address column** = `org` base + file concatenation offset (flat binary) or 0 (elf64, addresses are section offsets) + offset within section; column width uses the final bit width of the file (4 hex digits for `bits 16`, 8 for `bits 64`), widening naturally when needed. Width is consistent within one listing.
- The **machine-code column** shows uppercase two-digit hex bytes separated by single spaces (`BA 0C 01`), at most 8 per line; statements longer than 8 bytes continue on subsequent lines with empty line/address columns and bytes starting at the same column. `res*` statements in `nobits` sections emit no bytes and leave this column empty.
- The **source column** is formed by joining the statement's tokens with single spaces (same normalized text as `--emit-asm`), except no space before commas, colons, dots, `)`, `]`, and no space after `(` or `[`: `mov dx, msg`, `section .text`, `[bp+si]`.
- Blank lines and comments produce no records; statements from macro expansion are recorded in expansion order with their source positions. Statements from a macro body or `%rep` append `  ; <- <expansion chain>` **after the source column** (ADR-0063 / ADR-0064), without participating in column alignment: `; <- %m <- @2 <- %outer` reads "from `m`, which was in round 2 of `outer`". Native `lang` `#macro` expansions without a matching `%line` chain use the same inner-to-outer form with `#<name> (<call file>:<call line>)`, e.g. `; <- #inner (a.ttm:6) <- #outer (a.ttm:9)` (ADR-0242 D3). The chain runs **inner to outer**, `@<n>` is the `%rep` round, and the line number is the outermost call site. Chain depth is capped at 8 with `...` suffix.
- **`%line <line> "<file>" ["<macro>"...]` in the input is a position directive**: it produces no statement and is not counted, only redirecting positions of subsequent statements to the indicated source line (and column). This is exactly the shape of the preprocessor `--line-markers` output, so **that output can be fed directly to `--syntax=nasm --no-preprocess`** (or `masm`/`asm86`); a malformed form reports `AS240` (trailing fields must be macro names or `"@<round>"`, with rounds from 1). To get a listing with **both** source line numbers, expansion chains, and addresses/bytes, first emit an intermediate with `--line-markers` and then assemble: `tatum --syntax=nasm -E --line-markers -o x.pp a.asm && tatum --syntax=nasm --no-preprocess -l x.lst x.pp`; if only line numbers and chains are needed, add `-l` directly to a text-preprocessed `-E` run (§2.2).
- **Symbol table** (`; symbols (<n>)`, ADR-0028) lists symbols of this file in **definition order**, with local labels shown by full name (`main.loop`); `value` uses **the same algorithm and width as the address column** (`org` + section concatenation offset + section offset), `sec` is the section name, and `line` the definition line. Under elf64, NULL and section symbols are skipped. The name column width is max(longest name, 16).
- **Cross-reference** (`; xref (<m>)`) lists only **referenced** symbols, sorted by first reference position, with positions ascending and deduplicated; a definition line does not count as a reference. Each position is written `line:column` (column is identifier start, 1-based), followed by an **access mark** (ADR-0065): `R` read, `W` write, `RW` read-modify-write, `A` address taken without memory access: `msg 5:14 R, 6:10 W, 7:15 RW, 8:13 A`. When a reference lies in a macro body, **only the line is written, no column** — the column is in expanded text with no source meaning (`msg 9 R`); two references with different access at the same call-site line are both listed. Positions sort by **mapped source coordinates** (ADR-0064 D6, missing column as 0), and at the same position by `R` < `W` < `RW` < `A`, so line 9 inside a macro follows line 5 outside: `msg 5:8 A, 9 R`. The two sections are separate instead of merged because reference counts vary in length and would break fixed-column alignment.
- **Meaning of access marks** (ADR-0065 D2/D6): a mark describes the role of **the symbol as written in source** in that use, not an implicit operand — `[rsi]`/`[rdi]` of string instructions, the stack, `rdx:rax` of `mul`/`div`, and the x87 stack top are not listed. `W` applies only to destinations where "the instruction does not read this value" (`mov [m], r`, `pop [m]`, `setcc [m]`); arithmetic/logic/shift/bit-test destinations read the old value and are `RW` (`add [m], 1`). `lea rax, [m]`, symbols in immediates (`mov eax, m`, `dq m`), and branch/call targets are all `A`: they take an address without accessing memory.
- Both sections come **after statement records**, each starting with a blank line; an empty table prints only `; symbols (0)` / `; xref (0)` with no empty header.

### 2.2 Preprocessor Listing Format

The `-l` output of `-E` on a text-preprocessed dialect (`--syntax=nasm|masm|asm86 -E`) is a **preprocessor listing** (ADR-0070). It describes only preprocessor facts: **no section addresses, no machine-code bytes, no symbols or cross-references** — those exist only after assembly, and we do not pretend to provide them.

```text
; tatum preprocessed listing for <input filename>
; text preprocessor
; file <current file>
<line>  <expanded statement>  ; <expansion chain>
```

- **Header** has two lines: `; tatum preprocessed listing for <input filename>` and `; text preprocessor`. The second line is the sole marker distinguishing the two listing classes (§2.1 is an assembly listing with `; format ...`); downstream scripts should branch on it, not guess by file name.
- **File marker** `; file <path>` is emitted when the source file changes: after `%include` line numbers restart at 1, and the line-number column alone cannot identify which file. It is emitted once entering `%include` and once returning to the main file, from the same source as `--line-markers`' `%line ... "<file>"`.
- The **line-number column** is the line in the **source file**, right-aligned to 5 columns, separated from leading whitespace by two spaces.
- The **statement column** is the expanded text **already rendered by `--whitespace` / `--empty-ws`**, with its leading whitespace preserved verbatim; the listing does not normalize again.
- The **expansion chain** is appended only when the statement is inside a macro or `%rep` expansion: `  ; "m" "@2"`, same shape as `--line-markers` trailing fields (innermost first, `@<n>` is the round; the shape notes at the end of §2.1 apply). **The listing does not dedup** — two rounds of the same line in `%rep` are two lines (`@1` / `@2`), while `--line-markers` dedups by "file + line + whole chain"; the two have different jobs.
- **Blank lines are not listed**: a listing lists statements. Line numbers may therefore skip and repeat due to expansion; repetition is correct behavior.
- The listing has **no** `; symbols` / `; xref` / `; stats` sections and leaves no empty sections.

For a listing with addresses and bytes, omit `-E` (§2.1); if the source itself is preprocessor output, run `tatum --syntax=nasm --no-preprocess -l x.lst x.pp`.

### 2.3 Dialect Switch `--syntax=nasm`

The goal of the nasm dialect is to assemble **unmodified NASM source** directly, judged by artifacts being **byte-for-byte identical** to `nasm -f bin|elf32|elf64`, not merely "it assembles" (ADR-0074 D4). The default dialect `tatum` has its **language-layer** behavior unchanged in every respect. **The `%` preprocessor belongs to `--syntax=nasm`** (ADR-0260 D2): it does not run under `--syntax=tatum`, which has no `%` directives (`AS165`), nor under `masm`/`asm86`, which use the MASM text preprocessor, so TC-111's alignment of single-line macro mechanisms and string directives with NASM (`%[...]`, `%?`/`%??`/`%*?`/`%*??`, `%,`, `%defalias` family, `%clear`, `%idefstr`/`%ideftok`, `%strcat`/`%substr` argument splitting and length conventions, `=`/`<>` comparisons) is observable under `--syntax=nasm` (breaking parts recorded in ADR-0075 §4). TC-113 added the 26 preprocessor functions of manual 5.5 and the `%is*()` predicate family (conventions in [`macro-system.md`](macro-system.md) §3.10), plus `%define` formal declaration modifiers `&`/`&&`/`!` and greedy `a+` (ADR-0077).

| Item | Tatum (default) | nasm |
| --- | --- | --- |
| `;` | Same-line statement separator | Line comment to end of line |
| Comments | `;`, `//`, `/* */` | `;`, `//`, `/* */` (the latter two are a deliberate superset) |
| Identifiers | `[A-Za-z_][A-Za-z0-9_]*` | Additionally `.` `@` `?` `$` `#` `~` and non-ASCII bytes |
| Numbers | `0x` / `0b` / `0o` prefixes | Prefix `0<letter>`, `$` prefix, suffix letters, `_` separators (`readnum` convention) |
| Local labels | Require a preceding non-local label (`AS003`) | Allow isolated `.name` (attached to a synthesized ownership base) |
| Bare memory | Requires a size prefix | Defaults to byte; `push`/`jmp` etc. use mode-default width |
| Immediate size declaration | Only `strict` family; `push imm` exception where bare width is **operand size** (ADR-0215) | `byte`/`word`/… only constrains form selection (`add eax, dword 1` still emits `83 C0 01`); for `push imm` the declaration is likewise **operand size** (ADR-0214/ADR-0215) |
| Branch distance | Automatic relaxation | Also recognizes `short`/`near` forced distance (`near` does not participate in relaxation) |
| Integer data pseudo-ops | Floating literals report `AS011` | `db`/`dw`/`dd`/`dq` accept floating literals and write float bit patterns at that width (`dd 1.5` → `00 00 C0 3F`) |
| `align` fill | Missing second argument is an error | Defaults to `0x90` (NASM's `ALIGN` macro default `nop`) |

Under the nasm dialect, `equ`, `section .name align=N`, and parentheses used only for grouping (`[(eax) + 8]`, `(eax - 1) * 1` equivalent to the unparenthesized form) follow NASM semantics; a register multiplied by a scale (even `* 1`) yields its base bit under NASM's NOTBASE rule, so `[eax*1 + esi]` encodes with base=esi and index=eax. `dword` inside parentheses is an **address-size** declaration (`[dword rdi - 2]` forces disp32) and is unrelated to operand width. Segment overrides may also be written inside brackets (`[es:di]` and `es:[di]` are the same bytes, ADR-0084); the segment register must be first inside the brackets and an instruction has at most one override.

`struc`/`endstruc`/`istruc`/`at`/`iend` follow NASM standard-macro semantics: members are absolute offsets (`NAME.member`), `endstruc` defines `NAME_size` and returns to the **named section on entry**, and `istruc`/`at`/`iend` zero-fill by member offsets. These names do not enter the symbol table (Tatum has no absolute segments; `equ` constants carry them), and section bytes are unaffected; `struc` accepts only one name and does not nest (`AS246`), with rationale in ADR-0074 §4.4.

The alignment of the macro layer (manual chapter 5) is not in the table: after `%substr` took NASM conventions, `%[...]`/self-name/conditional comma/alias families are byte-identical to NASM (sections 5.3 and 5.4 of `tests/compare_nasm/nasm_macro_matrix.py`); multi-line macro `MIN+` greedy, `MIN-*` unbounded, `%{A:B}` ranges, `%+N`/`%-N` condition codes, and `%unimacro` are also aligned (section 5.6, ADR-0076), with remaining gaps driven by ADR-0075 §6 and roadmap §12 P16.

Under the NASM dialect `db`/`dw` accept floating literals (TC-123 / ADR-0087; TC-124 / ADR-0088): `db` writes bit patterns with exp4/mant3 (bias 7) and `dw` with exp5/mant10 (bias 15), saturating to Inf on overflow; the default dialect still reports `AS011`. Rounding is round-half-even (ties-to-even, carry only when the retained bit is odd); the upper midpoint (such as `dw 65520.0`) does not carry and clamps to the maximum finite value, and only strictly greater values write Inf. Midpoint values are byte-identical to NASM.

Under the NASM dialect `incbin "file"[, skip[, count]]` writes bytes of an external file verbatim into the current section (TC-121 / ADR-0085): skip/count must be layout-time evaluable and non-negative, count is clamped to remaining file length, and the path is searched literally first and then in `-I` directories. The default dialect still reports `AS121`. Embedded files do not enter the `-M` dependency list (registered deviation).

Under the NASM dialect with `-f bin`, `global`/`extern` followed by a possibly empty list of bare symbol names is accepted and emits no bytes (TC-122 / ADR-0086); special symbol types such as `:function` report `AS253`. The default dialect is unchanged.

Mnemonics recognized by NASM but not yet in tatum's instruction table are no longer silently swallowed as label-less labels (TC-273): no-operand forms such as `fptan`, `encls`, and `xtest` report `AS121` with source position, following the same path as other unimplemented instructions with operands. Colon definitions (`fptan:`), ordinary labels, and `name equ expr` are unaffected. The reserved table is generated by `tools/gen_nasm_unimplemented.py` from the difference between NASM's `x86/insns.dat` and `tools/insns.dat` (`src/lang_asm_reserved.h` and `tools/nasm_unimplemented.dat`), regenerated when NASM sources change; the corresponding CTest is skipped when NASM sources are missing.

Under NASM dialect object formats, `global`/`extern` symbol lists may write each item as `name:type`, separated by commas or whitespace, with a trailing empty colon treated as untyped (TC-125 / ADR-0089):

- ELF32/ELF64 accept `function` / `data` / `object` / `notype`, landing as `STT_FUNC` / `STT_OBJECT` / `STT_NOTYPE`; `data` and `object` are synonymous.
- COFF win32/win64 accept only `function`, writing `Type = 0x0020`; other type words report `AS255`, matching NASM's rejection.
- Mach-O accepts only `private_extern` (setting `N_PEXT` on a defined symbol); other words report `AS255`.
- This shares one type-declaration path with Tatum's `type NAME KIND` (§2); two different types on one symbol still report `AS160`, while the same type is idempotent. The default dialect still reports `AS156`.

The same `name:special-word` position also accepts symbol binding and visibility (TC-129 / ADR-0093), with only one special word per symbol:

- ELF32/ELF64: `weak` → `STB_WEAK` (type remains NOTYPE); `hidden` / `protected` / `internal` / `default` → `st_other` visibility 2/3/1/0; `gnu_ifunc` → `STT_GNU_IFUNC` (`st_info=0x1A`). `extern bar:weak` likewise lands as a weak undefined symbol (`st_shndx=0`).
- Mach-O: `private_extern` sets `N_PEXT` only on **defined** symbols (`n_type=0x1F`); an undefined `extern bar:private_extern` remains `N_UNDF|N_EXT` (`0x01`), reproducing NASM 3.02 measurements.
- Declaring two different special words on one symbol (including crossing type with bind/visibility) reports `AS257`; the same value repeated is idempotent. COFF and cross-format words still report `AS255`.

Under NASM dialect ELF object formats, expressions may carry the suffix modifier `expr wrt ..gotpc` (TC-126 / ADR-0090), producing the same GOT-relative relocations as NASM:

- **Non-PC-relative 32-bit fields** (`dd`, `mov eax, sym`, `[abs sym]`, moffs offsets): ELF32 emits `R_386_GOTPC` and writes "expression value + field's section offset" into the field; ELF64 emits `R_X86_64_GOTPC32`, zeroing the field and putting the same value into the RELA addend.
- **PC-relative contexts** (`call`/`jmp` targets and `[rel sym]` or bare `[sym]` under `default rel`): ELF64 emits `R_X86_64_GOTPCREL` with addend = expression value − 4, and the left side must be a bare external symbol (a constant offset or a symbol defined in this file reports `AS256`); ELF32 reports `AS256`.
- A baseless `[sym]` with this modifier under the nasm dialect encodes per NASM's implicit `abs` (unlike Tatum object formats' default rip-relative); an explicit `rel` still goes GOTPCREL.
- Only 32-bit fields are accepted: `db`/`dw` and `mov r64, sym wrt ..gotpc` report `AS256` — NASM would emit bad objects with "narrow field + 32-bit relocation", a deliberate deviation.
- Special symbol names are **case-sensitive**; other targets report `AS256`, non-ELF output formats likewise report `AS256`, and the default dialect still reports `PA006`.

The other four PIC modifiers of the same family (TC-128 / ADR-0092) have also been completed per NASM 3.02 measurements:

- `..gotoff`: non-PC-relative fields. ELF32 accepts only 32-bit fields → `R_386_GOTOFF`, with field and addend = expression value; ELF64 accepts only 8-byte fields → `R_X86_64_GOTOFF64`, field zeroed and RELA addend = expression value. Symbols defined in this file (not `global`) are rewritten to section symbols under existing rules, with the addend increased by the symbol's section offset.
- `..got`: the left side must be a bare symbol (coefficient 1), either `extern` or declared `global` in this file; an ordinary local reports `AS256`. ELF32 accepts only 32-bit non-PC fields → `R_386_GOT32`; ELF64 accepts 32-bit non-PC → `R_X86_64_GOT32`, 64-bit non-PC → `R_X86_64_GOT64`, and PC-relative 32-bit → `R_X86_64_GOTPCREL` (addend − 4).
- `..plt`: accepts only PC-relative 32-bit fields (`call`/`jmp`, rip-relative memory). ELF32 → `R_386_PLT32`, ELF64 → `R_X86_64_PLT32`, addend = value − 4; non-PC contexts report `AS256`.
- `..sym`: accepts only non-PC absolute fields and forces the relocation to target the symbol itself (not a rewritten section symbol). 1/2/4/8-byte fields use the corresponding absolute types; ELF64's 32-bit signed displacement contexts (`[abs]`/`lea`) use `R_X86_64_32S`; ELF32 rejects 8-byte fields per ADR-0048 D4 and reports `AS256`.
- Any width-under/over combination reports `AS256` and never degrades into a "narrow field + wide relocation" bad object; a pure-constant left side is accepted and the modifier ignored, with no relocation.
- Deliberate deviations from NASM: ELF32 `dd sym+4 wrt ..sym` in this implementation keeps the constant 4 (NASM's REL field writes 0 and loses the constant); ELF32 `..plt` rejects both ordinary locals and `sym+4` uniformly with `AS256` (NASM accepts them and lands on a section symbol, registered as a gap).

A further `wrt` special, `..tpoff`, is a Tatum extension (NASM 3.02 has no local-exec special; TC-466 / ADR-0283 D5). Under `--syntax=nasm` with ELF64 object output it accepts only a 32-bit non-PC-relative field (for example `mov eax, [fs:sym wrt ..tpoff]`) and emits `R_X86_64_TPOFF32` with the symbol value as addend; a width or PC-relative misuse reports `AS256`, and any output format other than ELF64 (including ELF32) reports `AS020`.

Under NASM dialect OMF output (`-f omf`), `SEG sym` takes the paragraph value of the symbol's section (TC-312 / ADR-0223 D7, TC-325 / ADR-0230):

- A relocatable segment or undefined external symbol produces a segment-base relocation: the patched field is written 0, and `FIXUPP` uses `LOC=2` (`M=1`, `FRAME=TARGET`, no Target Displacement); a target defined in this file uses `FIXDAT=0x54` pointing to `SEGDEF`, and an external symbol `0x56` pointing to `EXTDEF`. The linker converts it to `LINK_R_SEG16`, and the MZ header writes a relocation table entry.
- A 16-bit field (`dw`, `mov r16, ...`) always writes `LOC=2`; a 4-byte field in a 32-bit section (`dd seg sym`, `mov eax, seg sym`) writes `LOC=13` (`M=1`, `P=1`, field 0), which the linker converts to `LINK_R_BASE32` and PE32 flat model writes as 0.
- Group names and 4-byte fields outside 16-bit sections, and 8/64-bit fields, report `AS020`. Under 32-bit OMF, NASM 3.02 still writes `LOC=2` for 4-byte fields with a zero-extension warning — a registered difference.
- Absolute segments (`SEGMENT AT`) still return a paragraph constant; non-OMF output can evaluate only absolute segments, otherwise `AS282`.
- Parsed only under `--syntax nasm`; default and `masm` dialects keep their `SEG` behavior.

Under NASM dialect 16-bit OMF output, `group <name> <sec>...` declares a segment group (TC-313 / ADR-0223 D9):

- Members must be sections that have already appeared; section names may carry a leading dot; a section may belong to only one group, and a group name may not collide with a symbol, section, or another group. Non-`--syntax nasm` + `-f omf`, unknown/duplicate members, and duplicate group names all report `AS284`.
- A group name may serve as a 16-bit segment value: `mov r16, dgroup` / `dw dgroup` produce a segment-base relocation (`FRAME=TARGET`, `FIXDAT=0x55` pointing to `GRPDEF`, field written 0); other contexts such as a memory base report `AS282`.
- A 16-bit offset of a symbol in a group uses the group as frame (`FRAME=group`, `FIXDAT=0x14`), while the target remains the section; `SEG` of a symbol in a group points to the group like a bare group name (`0x55`).
- The `PUBDEF` group field for a global symbol in a group writes the group index; with no group it writes 0.

Under NASM dialect ELF object output, the core `.cfi_*` call-frame directives are accepted (TC-465 / ADR-0282 D2/D3, `src/lang_asm_cfi.c`): `.cfi_startproc`/`.cfi_endproc`, `.cfi_def_cfa`, `.cfi_def_cfa_register`, `.cfi_def_cfa_offset`, `.cfi_offset`, `.cfi_register`, `.cfi_restore`, `.cfi_remember_state` and `.cfi_restore_state`.

- NASM lexes the leading dot as its own token, so the dispatcher recognizes `.` + `cfi_*` before local-label parsing; the directive never creates a `.member` label. Names are matched case-insensitively.
- Each frame emits one FDE and each ABI one CIE in the alloc `.eh_frame` section (version 1, augmentation `zR`, data alignment -8/-4, return-address register 16/8, `R` = pcrel|sdata4; FDE `initial_location` carries a PC32 relocation, CIE pointers are backward offsets). `.eh_frame` is padded to 8 bytes at object finalization.
- Only ELF32/ELF64 object formats are valid; other formats, directives outside a frame, an unclosed frame at end of input, a nested `.cfi_startproc`, unsupported `.cfi_*` names (`.cfi_lsda`, `.cfi_personality`, `.cfi_escape`, …) and malformed operands report `AS301`. Non-NASM dialects keep their existing diagnostics (`AS165` under `tatum`). `.debug_frame` and `.eh_frame_hdr` are not produced; the linker merges `.eh_frame` inputs (see `design-linker.md` §26).

`%pragma` (NASM manual 5.13) is processed by the preprocessor: three namespaces have real effects — `ignore`, `preproc` (`sane_empty_expansion`), and `limit` (`rep`/`macro-levels`/`include`); other namespaces and unknown subdirectives are silent (ADR-0078 D5). The only one that changes artifacts is the Mach-O format facility (TC-130 / ADR-0094):

- `%pragma macho subsections_via_symbols` under `-f macho32`/`-f macho64` sets header `flags` to `MH_SUBSECTIONS_VIA_SYMBOLS` (`0x2000`) and **turns off short-branch selection**: all `jmp`/`jcc` (forward and backward) use near forms `E9 rel32` / `0F 8x rel32`; explicit `short`/`near`, `call`, and the `loop`/`jcxz` family are unaffected, and immediate selection (`add eax, 1` → `83 C0 01`) is also unaffected. Repeating it is idempotent.
- The namespace must match the current format (`macho` covers macho32/macho64, `macho32` only works under macho32); namespace and subdirective are case-insensitive. Under non-Mach-O formats it is silently accepted with no effect (branches stay short). It is orthogonal to `--syntax`: writing it in the default dialect also takes effect, and sources without it produce zero byte changes in any dialect.
- Extra arguments report `PP104`; a namespace without a subdirective is silent (NASM 3.02 crashes here). `%pragma macho no_dead_strip <sym>` reports `cannot parse contents after symbol` for any symbol under 3.02; this implementation silently ignores it (registered gap).

**Not yet supported (reporting errors per NASM semantics)**: none. (`db`/`dw` floats, object-format `global sym:type`, `wrt ..gotpc`, `wrt ..gotoff/..got/..plt/..sym/..tpoff`, `-O`, ELF bind/visibility, Mach-O `private_extern`, and `%pragma` format facilities are all complete and have been removed from this list.)

Coverage (measured at TC-126 closeout on 2026-11-24): of the 71 independently assemblable files in the ingested libjpeg-turbo SIMD corpus, **all 71 are byte-for-byte identical to NASM**; of 117 NASM spelling comparisons, NASM considers 97 valid and Tatum is **byte-identical on 95**, with the remaining 2 registered as `gap:` (nested `struc`, 64-bit `es:` segment prefix), and no `diff`.

### 2.4 Dialect Switches `--syntax=asm86|masm`

`asm86` is a **frozen subset** introduced by ADR-0162 for IBM 5150 BIOS: it accepts only `SEGMENT AT` absolute segments, `PROC`/`LABEL`/numeric `EQU`/`ORG`/`ASSUME`/`DB`–`DQ`/`END`, forces 16 bits, and allows only `-f bin`; assembly constructs outside the whitelist report their existing diagnostics (`AS121`/`AS165`/`PA006`, etc.) and do not change with masm extensions. Since ADR-0260 D2, `asm86` runs the **same MASM text preprocessor** as `masm` (`MACRO`, `REPT`, `IF`, `INCLUDE`, conditional assembly), so `-E` and `-M` work symmetrically for both dialects; the IBM 5150 BIOS ROM regression outputs stay byte-identical.

`masm` is a separate dialect from ADR-0217, inheriting asm86 lexing, expressions, and absolute-segment semantics, with the following first batch:

| Item | masm behavior |
| --- | --- |
| Symbol names | Labels, `EQU`, and segment names are ASCII case-insensitive (also effective in asm86); duplicate definitions differing only in case report `SY001` |
| Width | `-f bin` defaults to 16 bits; `.8086`/`.186`/`.286` switch to 16, `.386`/`.486`/`.586`/`.686` to 32; `bits 16\|32\|64` is available as a Tatum extension. Only `-f bin` is allowed in this batch (`CL006`) |
| Declarations | `PUBLIC name[, …]`, `EXTRN/EXTERN name[:type][, …]` accepted, emit no bytes |
| Alignment | `ALIGN n` (positive power of two), `EVEN`; pad `0x00` under bin |
| Listing/title | `TITLE`, `SUBTITLE`, `PAGE`, `ECHO`, `NAME` accepted, emit no bytes |
| Block comments | `COMMENT <delimiter>` swallows from that line until the next occurrence of the delimiter |
| Data | `n DUP(?)`, `n DUP(initializer-list)`; nested `n DUP(m DUP(...))` supported (TC-329), expanded as "outer repetition × inner list" |
| Operators | `SEG sym` (absolute segments only, returns paragraph value), `TYPE` (data width 1/2/4/8; `NEAR` code label 0xFFFE, `FAR` 0xFFFD), `LENGTH` (outer `DUP` count of first initializer, 1 without `DUP`), `SIZE = TYPE × LENGTH` |
| Position | `$` is the current offset within the segment |
| End | `END [start]` accepts and ignores `start` |

The second batch (ADR-0218) added simplified segment models, supporting only `.MODEL tiny` / `.MODEL small`:

| Item | masm behavior |
| --- | --- |
| `.MODEL tiny\|small [, language-type]` | May appear only once and before any code/data; language type accepted and ignored; `compact`/`medium`/`large`/`huge` report `AS282` |
| `.CODE [name]` | `_TEXT`; with `name` under small reports `AS282` |
| `.DATA` | tiny: `_TEXT`; small: `_DATA` |
| `.DATA?` | tiny: `_TEXT`; small: `_BSS`; only uninitialized data allowed (`?`/`n DUP(?)`), otherwise `AS282` |
| `.CONST` | tiny: `_TEXT`; small: `CONST` |
| `.STACK [n]` | Default 1024 bytes; tiny only records the size, small creates a `STACK` segment; neither emits file bytes; negative reports `AS263` |
| `.FARDATA [name]` | small: `FAR_DATA` / `FAR_DATA_<name>`; tiny reports `AS282`; `.FARDATA?` unimplemented, reports `AS282` |

The third batch (ADR-0231 B1/B2) added redefinable equivalences and anonymous labels:

| Item | masm behavior |
| --- | --- |
| `name = expr` | Redefinable numeric equivalence: the same name may be assigned multiple times, valued at that statement (forward reference reports `AS012`); shares the constant table with `name EQU expr` but does not require uniqueness |
| `@@:` | Anonymous label, may repeat any number of times in source order |
| `@F` / `@B` | Refer to the **next**/**previous** `@@`; with no corresponding label report `AS012` (`undefined symbol '@F'`) |

B1 also unified diagnostics for reserved MASM pseudo-ops: statement heads such as `OPTION`, `EXTERNDEF`, and `INCLUDELIB`, plus isolated `ENDM`/`ENDS`/`ENDIF`/`ELSE`/`ELSEIF`, uniformly report `AS282` instead of falling into the generic instruction path with unrelated diagnostics such as `AS067`.

The fourth batch (ADR-0231 B3) added the **MASM preprocessor**: it handles MASM textual substitution semantics at the preprocessing layer, before lexing/parsing, so statements after macro expansion still go through the same encoding path.

| Item | masm behavior |
| --- | --- |
| Macro definition | `name MACRO [p1[:REQ][:=<default>]], …` … `ENDM`; `p:VARARG` only as the last formal |
| Formal substitution | By **name** (case-insensitive); `&` is a concatenation operator when adjacent to a formal (`mov &reg&x, v`); `!` escapes the next character; text in `<>` is taken literally (commas inside do not split arguments) |
| `LOCAL` | `LOCAL a, b` in a macro body generates a unique `@@L<number>_<name>` per invocation (`?` is a numeric prefix in tatum lexing and cannot be a local name) |
| `EXITM` | Immediately ends the owning macro or repeat block |
| Repeat blocks | `REPT n` / `REPEAT n`, `IRP var,<a,b>`, `IRPC var,<abc>`, `WHILE expr` … `ENDM`; `WHILE` reevaluates the condition each round, with the iteration limit shared with `--max-rep` |
| Conditional assembly | `IF`/`IFE`/`IFDEF`/`IFNDEF`/`IFB`/`IFNB`/`IFIDN`/`IFIDNI` with `ELSE`, the `ELSEIF` family, and `ENDIF`, arbitrarily nestable |
| Conditional expressions | Constant expressions: `+ - * / MOD SHL SHR`, relations `EQ NE LT LE GT GE` (true = -1), `NOT AND OR XOR`; literals support `0FFh`/`1010b`/`777o`/`10d` and the `0x` prefix |
| Symbol visibility | `IFDEF` recognizes `EQU`/`=`/textual equivalences and macro definitions recorded at this layer |
| Textual equivalence | `name EQU <text>`, `name TEXTEQU <text>`, `CATSTR`, `SUBSTR`, `SIZESTR`, `INSTR`; bare arguments expand textual equivalences first, those in `<>` do not |
| Inclusion | `INCLUDE file`, `INCLUDE <file>`, `INCLUDE "file"`, with the same search order as `%include` |
| Other | `PURGE name[, …]` deletes macros and equivalences; `.ERR`/`.ERRE`/`.ERRNZ`/`.ERRDEF`/`.ERRNDEF`/`.ERRB`/`.ERRNB`/`.ERRIDN`/`.ERRIDNI`/`.ERR1`/`.ERR2` report `AS286` conditionally |

MASM preprocessor constructs use three codes: `AS287` (pairing, signature, and position of `MACRO`/`ENDM`/`REPT`/`IF`), `AS288` (conditional expression is not constant), and `AS286` (`.ERR` family triggered, message from source). Known gaps: the `%` expansion operator, `IFDEF` cannot see code labels (MASM knows labels only in the assembly pass), `OPTION` semantics, and HLL items (`.IF`/`.WHILE`/`.REPEAT` high-level sugar) — the last two still report `AS282`, with the gap list registered in ADR-0231 §4 review triggers.

The fifth batch (ADR-0231 B4, landed item by item) extends types and structures. **Nested `DUP`** is supported (TC-329): `db 2 DUP(3 DUP(4))` expands to six `04` bytes and `db 2 DUP(1, 2 DUP(2))` to `01 02 02 01 02 02`; counts are layout-time constants, `LENGTH`/`SIZE` still take the outermost count, and nesting is capped at 32 (exceeding reports `AS282`).

**Wide data pseudo-ops and floating literals** (TC-330): `DF` 6 bytes (fword), `DT` 10, `DO` 16, `DY` 32, `DZ` 64, with integer initializers written as an int64 value in width bytes (positive high bytes 0, negative 0xFF — two's-complement sign extension, `DT -1` → `FF`×10). `DD`/`DQ` accept floating literals and write IEEE single/double bit patterns little-endian (`DD 1.5` → `00 00 C0 3F`, `DQ 1.5` → `00 00 00 00 00 00 F8 3F`); `DT`/`DO` accept floating literals in x87 80-bit / 128-bit patterns (`DT 1.5` → `00 00 00 00 00 00 00 C0 FF 3F`). `DB`/`DW`/`DF`/`DY`/`DZ` have no corresponding float format and still report floating literals as integer expressions with `AS011`.

**Structures and types** (TC-331): `name STRUCT [fields…] name ENDS` lays out fields in order; `STRUC` is synonymous with `STRUCT`; `UNION` fields share an offset and the size is the maximum; `RECORD` (`name RECORD f:w[=init], …`) packs from the most significant bit down, with total width ≤ 32 giving size 1/2/4; `TYPEDEF` (`PTR BYTE/WORD/DWORD/FWORD/QWORD/TBYTE`, `NEAR`/`FAR`, or an alias to an existing type name). Instantiation `p Point <initializers…>` writes bytes by field layout; field names are recorded as `type.field` offset constants, and `var.field` takes the field offset based on the variable's associated type plus the variable address. Unary operators `MASK`/`WIDTH` are added (RECORD fields only).

**Public variables** (TC-332): `COMM [[NEAR|FAR]] [langtype] label:type[:count][, …]` reserves uninitialized space; `type` is a built-in scalar or a structure/`TYPEDEF` name, and `count` is a constant expression (default 1). `NEAR` is the default distance, language-type prefixes (`C`/`BASIC`/`FORTRAN`/`PASCAL`/`SYSCALL`/`STDCALL`) are accepted and ignored, and `FAR` still reports `AS282`. Tiny model lands in `_TEXT` (uninitialized bytes written as `0x00`), small in `_BSS` (not in file bytes); `TYPE`/`LENGTH`/`SIZE` and structure member access `p.field` work.

`-f bin` layout is deterministic: section order is fixed `_TEXT → _DATA → CONST → _BSS →
STACK → FAR_DATA*`, with same roles in appearance order; each section starts on a 16-byte boundary with base advancing from 0 (`base = align16(cursor)`). Simplified segments are all treated as absolute segments, symbol values remain section offsets, and `SEG` returns the paragraph base. No PSP/EXE header is inserted and no automatic `ORG 100h`; the tiny COM prefix is decided by an explicit user `ORG`. `.DATA?`/`.STACK` emit no initialized bytes, and holes in the file are filled with `--rom-fill` (default `0x00`). Simplified segments and explicit `SEGMENT AT` are mutually exclusive.

After base assignment, numeric `EQU`s become visible (before pass-2 encoding): `@code` = `_TEXT` paragraph value; `@data` = `DGROUP` = paragraph value of `_TEXT` under tiny or `_DATA` under small; `@stack` = paragraph value of `_TEXT` under tiny or `STACK` under small; `@CodeSize` = `@DataSize` = 0. `ASSUME` remains ignored per ADR-0217, and users must load `DS` themselves.

Constructs outside the whitelist (
`PROC` formal parameters/`LOCAL`/`USES`/`INVOKE`, non-`AT` `SEGMENT`,
`GROUP`/`DGROUP` pseudo-ops, far models, and object formats) uniformly report `AS282` with source position.
`--compat=asm86|asm86-v2` and `--rom-size/--rom-fill/--rom-checksum` also work for
`masm`.

## 3. tatum-nm symbol inspector CLI (ADR-0262 / TC-416)

`tatum-nm` is a standalone, read-only symbol inspector that lists ELF64/ELF32 relocatable objects and GNU/SVR4 archives. Its CLI, output, and exit-code contract is public and covered by INV-07 (ADR-0262, ADR-0263). Further flags remain deferred.

```text
Usage: tatum-nm [options] <file>...
  -S, --print-size        add a size column
  -g, --extern-only       global/external symbols only
  -u, --undefined-only    undefined symbols only
  -n, --numeric-sort      sort by address
  -h, --help              show this help
      --version           show version
```

- **Options** (ADR-0262 §D3): `-S`/`--print-size` appends a size column, `-g`/`--extern-only` keeps only global/weak symbols (binding 1/2), `-u`/`--undefined-only` keeps only undefined symbols, `-n`/`--numeric-sort` orders by ascending address with undefined symbols last (the default is by name, byte-wise). `-h`/`--help` and `--version` print to stdout and exit 0 without reading inputs; multiple input files are listed in command-line order.
- **Output**: `<address> [<size>] <type> <name>`, one symbol per line, to stdout (binary mode on Windows so LF is not rewritten to CRLF). Address and size are zero-padded hexadecimal, 16 digits for ELF64 and 8 for ELF32; undefined symbols print a blank (space-aligned) address and omit the size column under `-S`.
- **Type letters** (ADR-0262 §D4): `T`/`t` text, `D`/`d` data, `B`/`b` bss, `R`/`r` read-only data, `A`/`a` absolute, `U` undefined, `W`/`V` weak, `?` unsupported — local binding lowers the letter, global keeps it uppercase, weak is `W` for `.text` and `V` otherwise.
- **Diagnostics and exit codes**: `NM001` usage errors (bad option or no input file; exit 2), `NM002` cannot open input, `NM003` not an ELF object, `NM004` unsupported ELF class (exit 1); success exits 0. Archive and ELF reader errors retain their reader diagnostic codes. Diagnostics go to stderr with the offending path where applicable.
- **Archives** (ADR-0263) print `member-name:` before each member's symbols in archive order. With multiple input files, headers use `archive-path:member-name:`. Sorting and filtering apply per member. Archive and ELF reader diagnostics also go to stderr and cause exit 1.

## 4. Static KEX linker target

`tatum-link --target=kex --image-base=<address> -e <entry> -o <file> <object>...`
links AMD64 COFF objects into a static KEX v2 executable. The base must be
4 KiB aligned in the user address range. Libraries, dynamic options, binary
output and debug output are rejected. Invalid options exit 2 and link failures
exit 1. The KEX layout is specified in `design-linker.md` §23 and ADR-0264.
