---
title: Tatum User Manual
doc_id: GUIDE-USER
version: 0.64
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
category: guide
source_of_truth: false
---

# Tatum User Manual

> **Nature**: a user-facing collection of features and examples, not a specification. The authority for syntax details is [`syntax-v0.1.md`](./syntax-v0.1.md), for macro semantics [`macro-system.md`](./macro-system.md), and for `%` text-preprocessor keywords [`keywords.md`](./keywords.md). If this manual conflicts with them, the specification wins and the conflict should be reported rather than quietly reconciled.
>
> **Example convention**: every example in this manual can be reproduced as-is with this repository's toolchain. "Output" in a code block always means the bytes under `-f bin` (hexadecimal, uppercase, space-separated), unless `-f elf64` / `-f win64` / `-f macho64` / `-f elf32` / `-f win32` / `-f macho32` / `-f omf` or `--emit-asm` is explicitly written. All examples were run in bulk by `tools/um/um_check.py` (a development-time script, not in CTest), and the output bytes and diagnostics match the text.
>
> **Version correspondence**: Tatum 0.1.0, `insns.dat` 3094 lines (including comments) / 2465 forms / 1205 mnemonics (2026-11-27).

## How to read this book

| If you are | Start here |
| --- | --- |
| Using Tatum for the first time | Chapter 1 → Chapter 2 → Chapter 3, then adapt the examples in Chapters 5 and 6 |
| Writing real-mode programs | Chapter 5 (`org`/`section`/`bits`) plus §6.6–6.7 (segment overrides, far pointers) |
| Writing macros/generating code | All of Chapter 4, especially §4.5 (parameter classes) and §4.6 (`#local`) |
| Producing object files | §5.7, §5.10 and §8.2; debug information in §8.3 |
| Migrating from NASM | The quick difference table in §9.3 |
| Looking up a keyword | Appendix A (complete list of meta-statements, directives, modifiers and preproc directives) |

---

# Chapter 1 Overview

## 1.1 What Tatum is

Tatum is a single-binary assembly tool with **four dialects bound to their macro stage** (ADR-0260):

| `--syntax` | Default? | Macro / expansion stage | Input language | Typical use |
| --- | --- | --- | --- | --- |
| `tatum` | yes | `#` native meta-statements, expanded in the executor | The native language described in this manual | Native tatum source |
| `nasm` | no | `%` text preprocessor, then in-memory assembly | NASM-compatible ([`design-frontends.md`](design-frontends.md) §2.3, ADR-0074) | NASM-style `%macro` source |
| `masm` | no | MASM text preprocessor, then in-memory assembly | Basic MASM-compatible dialect ([`design-frontends.md`](design-frontends.md) §2.4, ADR-0217) | MASM-style `MACRO`/`REPT`/`IF` source |
| `asm86` | no | MASM text preprocessor, then in-memory assembly (same macro stage as `masm`) | Frozen ASM86/PCBIOS subset (ADR-0162) | PC BIOS sources |

Each dialect has exactly one expansion stage, selected by `--syntax`; there is no separate frontend selector (`--frontend`, `-a`, and `--assemble` are removed). `-E/--preprocess` stops after the dialect's macro stage and writes expanded text; `--no-preprocess` assembles pre-expanded text directly (text-preprocessed dialects only). Dialects do not mix: a `#macro` under `--syntax=nasm` is a lexical error (`LX004`), and `%define` under `--syntax=tatum` is rejected (`AS165`, pointing at `#` directives or `--syntax=nasm`).

| Feature | Native `tatum` | `nasm` | `masm` / `asm86` |
| --- | --- | --- | --- |
| Macro definition | `#macro NAME(p) { ... }` | `%macro NAME 1` … `%endmacro` | `NAME MACRO p` … `ENDM` |
| Call | `NAME(expr)` | `NAME arg` | `NAME arg` |
| Parameters | Named, with defaults and variadics | Positional `%1`, `%2`, … | Named, `:REQ`, `:=default`, `:VARARG` |
| Conditionals | `#if (...) { }` / `#elseif` / `#else` | `%if` / `%elif` / `%else` / `%endif` | `IF` / `ELSE` / `ENDIF` |
| Repetition | `#repeat (n) { }`, `#while`, `#for` | `%rep` / `%endrep`, `%if` loops | `REPT n` / `ENDM`, `WHILE` |
| Local labels | `#local a, b` | `%%label` / `%local` | `LOCAL a, b` |
| Text substitution | `#const` / `#var` / `#expr` | `%define`, `%assign`, `%xdefine` | `EQU`, `TEXTEQU`, `CATSTR` |

```bash
tatum boot.asm                     # default: assemble, output boot.bin (derived from input name without -o)
tatum -f elf64 boot.asm            # same, output boot.o
tatum --syntax=nasm boot.asm       # NASM-style %macro source, expand then assemble
tatum -E pre.txt -o out.txt        # macro expansion only, write out.txt
tatum -E pre.txt                   # macro expansion only, write to stdout
tatum --syntax=nasm -E pre.txt     # % preprocessor expansion only
tatum --syntax=nasm --no-preprocess pre.pp -o out.bin   # assemble pre-expanded text
```

## 1.2 The first program

```asm
db "Hi"
```

Output: `48 69`. `db` writes a double-quoted string as its decoded bytes and
does not append NUL.

Change the default output width to a 64-bit instruction and add one more
instruction:

```asm
        mov eax, 1
        ret
```

Output: `B8 01 00 00 00 C3`.

## 1.3 A complete 16-bit boot sector

The following is the skeleton of a real-mode boot sector: locate at `0x7C00`,
switch to 16-bit mode, restrict the CPU, print a line and end with `0xAA55`.

```asm
bits 16
cpu 8086
org 0x7C00

start:
        mov ax, cs
        mov ds, ax
        mov si, msg
.next:
        lodsb
        test al, al
        jz .done
        mov ah, 0x0E
        int 0x10
        jmp .next
.done:
        jmp .done

msg:    db "tatum", 0
        resb 484
        dw 0xAA55
```

The output is 512 bytes: the first 20 bytes are
`8C C8 8E D8 BE 14 7C AC 84 C0 74 06 B4 0E CD 10 EB F5 EB FE`, followed by
`74 61 74 75 6D 00` (`"tatum"`), ending with `55 AA`.

Three points to note; later chapters expand on each:

- `org` must be the **first assembly statement** and gives the whole file a
  base address (here `0x7C00`); symbol value = `org base + section offset in
  output + offset within section`.
- `.next` / `.done` are **local labels** whose full names are `start.next` /
  `start.done`, attached to the nearest preceding normal label.
- Padding to 512 bytes can only use `resb` with a hand-computed constant:
  **the count of `resb` does not accept `$`** (see §5.4). Above, 484 =
  512 − 26 (20 bytes of code + 6 bytes of string) − 2 (signature).

## 1.4 Design stance: explicit over implicit

Tatum is deliberately stricter than NASM in several places; understanding this
avoids many pitfalls:

| Situation | NASM | Tatum |
| --- | --- | --- |
| Memory operand width cannot be inferred | Guesses 32/64-bit | Reports `operand size required`, requiring `byte`/`word`/`dword`/`qword` |
| Segment override spelling | Accepts both `cs:[bx]` and `es mov ax,[bx]` | Default dialect accepts only `es:[bx]` outside the brackets; `--syntax=nasm` also accepts `[es:bx]` |
| Segment prefix for implicit memory access | Treated as a standalone raw byte prefix | Only a statement-head word, never on its own line |
| `loop` target beyond rel8 | Silently truncates displacement | Reports `branch target out of range` |
| Long conditional branch (8086/286) | Expands to `short jump + jmp rel16` | Same expansion to `75 03 E9 <rel16>` (TC-010 / ADR-0012 D2/D3) |

---

# Chapter 2 Command line

## 2.1 Invocation

```text
tatum [options] <input>
```

`<input>` of `-` reads from standard input. Short options can be combined
(`-hV`) and take attached values (`-Ifoo`, `-DFOO=1`); long options support
`--name=value` and unambiguous prefix abbreviations. Arguments after `--` are
not parsed as options.

Exit codes: `0` success; `1` diagnostics (syntax, value range, I/O, etc.); `2`
fatal (command-line usage error or memory allocation failure); `77` reserved
for SKIP by test scripts (not produced by Tatum itself).

Diagnostic lines carry stable codes in the form
`file:line:column: error[AS014]: message`. Codes are a mandatory contract
(ADR-0056 D9); there is no codeless form. Usage errors have no source location
and print `tatum: error[CL005]: message`. See [`diagnostics.md`](./diagnostics.md)
for the code table.

## 2.2 Complete option table

**Output and format**

| Option | Description | Default |
| --- | --- | --- |
| `-o, --output <file>` | Output file; `-` is standard output | Standard output |
| `-f, --format <bin\|elf64\|win64\|macho64\|elf32\|win32\|macho32\|omf>` | Output format for assembling modes | `bin` |
| `-g, --debug-info` | Write debug info into object formats: DWARF 3 for ELF, DWARF 2 for Mach-O, CodeView 8 for win (ADR-0099/0101); `bin` reports `CL006` | Off |
| `-O<n>` | Encoding optimization level (ADR-0213): `-O0`/`-O1`/`-O2`+; the latter two and above are the same as no `-O`; illegal values report `CL022`; short-option spelling only | Full optimization (`-O2`+ level) |
| `-l, --list <file>` | Write a listing; `-` is standard output | Not written |
| `-E, --preprocess` | Stop after the dialect's macro/expansion stage and write expanded text (for `tatum`, pure assembly with no `#` directives) | Off |
| `--no-preprocess` | Assemble pre-expanded text directly (`nasm`/`masm`/`asm86`; `CL007` under `tatum`, `CL006` with `-E`/`-M`) | Off |
| `--emit-asm` | Dump normalized statement IR text only, no binary | Off |
| `--dump-tokens` | Dump the lexical token stream only | Off |
| `--emit-doc <html\|markdown\|json>` | `--syntax=tatum`: scan doc comments and write an API reference instead of assembling (ADR-0253) | Off |
| `-M, --dependencies` | Output Make dependency rules instead of the artifact | Off |
| `--line-markers` | Prefix `-E` output lines with `%line` markers (text-preprocessed dialects) | Off |
| `--color <auto\|always\|never>` | Coloring mode for diagnostics and `--disasm` lines; data output is never colored (ADR-0103) | `auto` (by stream; pipes are always plain text) |
| `--theme <file>` | Read a color theme; independent of `tatum.jsonc`, same format as `tatum-dbg` | `./tatum-theme.jsonc` if present |
| `--no-theme` | Do not read the default theme file | — |
| `--show-colors` | Print the effective colors (JSONC, usable as a config template) and exit | — |

**Dialect and input**

| Option | Description | Default |
| --- | --- | --- |
| `--syntax <tatum\|nasm\|asm86\|masm>` | Assembly language dialect and its macro/expansion stage (ADR-0260): `nasm` is NASM-compatible ([`design-frontends.md`](design-frontends.md) §2.3, ADR-0074), `asm86` is the frozen ASM86/PCBIOS subset with the MASM text preprocessor (ADR-0162), `masm` is a basic MASM-compatible dialect with the MASM text preprocessor ([`design-frontends.md`](design-frontends.md) §2.4, ADR-0217; includes ADR-0218's simplified `.MODEL tiny\|small` segments; full work in ADR-0231) | `tatum` |
| `-I, --include <dir>` | Append an include search directory (`%include` under `nasm`, `INCLUDE` under `masm`/`asm86`, `#include`/`#import` under `tatum`; repeatable) | None |
| `-D, --define <name[=v]>` | `nasm` text preprocessor: predefine a macro; native `tatum`: bind a top-level `#const` (repeatable; value defaults to `1`) | None |
| `-p, --prefix <char>` | Directive prefix char for the `%` text preprocessor (it has no effect under `tatum`) | `%` |
| `--config <file>` | Load a configuration file | `./tatum.jsonc` |
| `--no-config` | Do not load the default configuration file | — |
| `--show-config <default\|actual>` | Print built-in defaults or effective configuration (JSON) | — |

**Lexing and expansion (mainly affects text-preprocessed dialects)**

| Option | Description | Default |
| --- | --- | --- |
| `--comment <char>` | Line comment character | `;` |
| `--comment-priority <keep\|discard>` | Which wins when a comment conflicts with a delimiter | `discard` |
| `--comment-nesting <on\|off>` | Whether block comments nest | `off` |
| `--whitespace <normalize\|preserve>` | Collapse or preserve whitespace between tokens | `preserve` |
| `--empty-ws <keep\|drop>` | Keep or drop whitespace after an empty expansion | `keep` |
| `--max-depth <n>` | Macro expansion recursion limit | `256` |
| `--max-include <n>` | `%include` nesting limit | `64` |
| `--max-rep <n>` | Iteration limit for a single loop | `1000000` |
| `--max-errors <n>` | Maximum errors per assembly/expansion run (`0` = unlimited; the pure text-preprocessor `-E` loop is not capped) | `20` |
| `--read-buffer <n>` | preproc read buffer bytes: `0` uses the original `fgets` line path, `n > 0` uses ring-buffer streaming (doubling when full); upper bound 16777216 (ADR-0096) | `0` |
| `--suppress <code\|prefix>` | Suppress warnings and notes (e.g. `AS014`, `PP`; repeatable and comma-separable; errors cannot be suppressed) | None |
| `--show-suppressed` | Add a `note[CL020]` at the end stating how many diagnostics were dropped and their codes | Off |
| `-Werror` / `-w+error` | Promote all warnings to errors (exit 1, no output); `-Wno-error` / `-w-error` cancels (ADR-0100) | Off |
| `-Werror=<code\|prefix>` / `-w+error=<code\|prefix>` | Promote warnings by code or two-letter prefix; `-Wno-error=<code\|prefix>` cancels that spec | None |
| `-Wno-<code\|prefix>` / `-w-<code\|prefix>` | Alias of `--suppress`, disabling warnings/notes | None |
| `--branch-relax <auto\|none>` | Whether branches relax to the shortest form | `auto` |

**Information**

| Option | Description |
| --- | --- |
| `-h, --help` | Help |
| `-V, --version` | Version |

## 2.3 Common combinations

**Assemble to a file with a listing**

```bash
tatum --no-config -f bin -l boot.lst -o boot.bin boot.asm
```

The listing and `-o` cannot name the same file (reports `--list and --output must be different
files`) nor both go to stdout (reports `listing and output cannot both go to stdout`).

**Assemble from standard input**

```bash
echo 'db 1, 2, 3' | tatum --no-config -f bin - -o out.bin
```

**Produce an ELF64 object file**

```bash
tatum --no-config -f elf64 -o m.o m.asm
```

`-f elf64` requires an assembling mode, otherwise it reports
`tatum: error[CL006]: --format=elf64 and --preprocess (-E) are mutually exclusive`;
it is mutually exclusive with `--emit-asm`, `-M`, and `--dump-tokens` (reports `CL006`).
The same rule applies to all seven object formats, with `elf64` replaced by the
corresponding format name in the message.

**Produce a COFF (win64) object file**

```bash
tatum --no-config -f win64 -o m.obj m.asm
```

The output is COFF AMD64, consumable directly by `link.exe` / `lld-link`. Three
restrictions differ from ELF64: ① only the 64-bit interpretation exists;
`bits 16`/`bits 32` reports `format 'win64' requires bits 64`; ② no 8/16-bit
relocations exist, so `db`/`dw` referencing a symbol reports
`COFF (win64) has no 8-bit relocation` (similarly for 16 bits); ③ the symbol
table contains no timestamp or `.file` symbol, so assembling the same source
twice gives identical bytes (reproducible).

**Produce a Mach-O (macho64) object file**

```bash
tatum --no-config -f macho64 -o m.o m.asm
```

The output is Mach-O x86-64 `MH_OBJECT`, consumable directly by `ld64` /
`ld -arch x86_64` (Apple platforms). Four points: ① likewise only `bits 64` is
accepted, with `format 'macho64' requires bits 64`; ② neither 8/16-bit
relocations nor **any 32-bit absolute addressing** exists — `dd sym`,
`mov eax, sym` and `[abs sym]` all report `Mach-O (macho64) has no 32-bit absolute relocation; use a 64-bit
absolute or RIP-relative form`; use `mov rax, sym` or `[sym]`
(RIP-relative) instead; ③ section names map to the two-part form
(`.text`→`__text/__TEXT`, `.data`→`__data/__DATA`, `.bss`→`__bss/__DATA`,
`.rodata`→ `__const/__TEXT`), other names become `__<original name>` and land
in `__TEXT` (executable) or `__DATA`, and names over 15 characters report an
error rather than being truncated; ④ the `type` directive produces no bytes in
this format (`nlist_64` has no type bits).

**Object file with debug information**

```bash
tatum --no-config -f elf64  -g -o m.o   m.asm
tatum --no-config -f macho64 -g -o m.o   m.asm
tatum --no-config -f win64  -g -o m.obj m.asm
```

`-g` / `--debug-info` works for all six object formats: ELF writes DWARF 3,
Mach-O DWARF 2, win CodeView 8; `-f bin` reports `CL006`. See §8.3.

**Produce 32-bit object files (elf32 / win32 / macho32)**

```bash
tatum --no-config -f elf32  -o m32.o   m.asm   # ELF32 i386
tatum --no-config -f win32  -o m32.obj m.asm   # COFF i386
tatum --no-config -f macho32 -o m32.mo  m.asm   # Mach-O i386
```

The three values correspond to i386 ELF32 `ET_REL`, COFF (`Machine 0x14c`)
and Mach-O `MH_OBJECT` (`cputype 7`). Five points: ① bit width is bound to the
format, only `bits 32` is accepted and **the default is also 32**; writing
`bits 16`/`bits 64` reports `format 'elf32' requires bits 32`; ② 32-bit has no
RIP-relative addressing, so `[sym]` is absolute `disp32` (`mov eax, [sym]`
encodes as `A1` plus the absolute offset) and `[abs sym]` is equivalent; ③
`dq sym` cannot be expressed — it reports
`elf32 has no 64-bit relocation; use 'dd' or a 64-bit output format`; use
`-f elf64` for 64-bit addresses; ④ `-f win32` has no 8/16-bit relocations
(`db`/`dw` referencing a symbol reports `COFF (win32) has no 16-bit relocation`),
while `-f elf32` and `-f macho32` support them; ⑤ the `type` directive sets
symbol type bits in ELF32/COFF and produces no bytes in macho32.

**Produce and link a 16-bit DOS object (omf)**

```bash
tatum -f omf -o app.obj app.asm          # 16-bit OMF object
tatum-link -o app.exe app.obj            # MZ EXE (default)
tatum-link -o app.com app.obj            # .COM (single section)
```

`-f omf` accepts only 16-bit mode and **defaults to 16**; `bits 32`/`bits 64`
reports `AS283`. OMF supports only 16-bit absolute, near `call`/`jmp` and
segment-base relocations; `mov eax, sym`, `dq sym`, etc. report `AS020`. Under
`--syntax nasm`, `SEG sym` obtains a segment value (`mov ax, seg data`,
`dw seg data`), the field must be 16 bits and other widths report `AS020`; the
MZ header carries a segment-base relocation table, and a `.COM` containing a
segment-base fixup reports `LK028`. In the same dialect,
`group dgroup .data .bss` declares a group (ADR-0223 D9): `mov ax, dgroup`
takes the group's segment value, 16-bit offsets of group members are relative
to the group, and `seg sym` points at the group; the linker automatically
reorders members into a contiguous block (non-group sections may move as a
whole), so section order need not be hand-managed. Also in that dialect,
`common name size[:align]` declares a common symbol (ADR-0223 D11): the linker
takes the maximum size and strictest alignment among declarations and places
it in the `.common` section (merged into the single group if the image has one,
D12), with a real definition taking precedence; `size` must be divisible by
`align` or `AS285` is reported, and a `.COM` with common symbols reports
`LK028`. When reading OMF, `tatum-link` merges same-named segments by name,
aligns MZ output to paragraphs (16 bytes) and synthesizes a 4 KiB stack after
the image; `.COM` requires exactly one section and the file is the load image
(DOS loads at `0x100`), with absolute 16-bit addresses automatically offset by
`0x100`. OMF cannot be mixed with 32/64-bit objects (`LK013`) and does not
accept `--subsystem`/`--dynamic-linker`/`--image-base`/`-l` (`LK009`).

**See what the assembler actually consumed**

```bash
tatum --no-config --emit-asm m.asm      # statement IR text
tatum --no-config --dump-tokens m.asm   # token stream
```

`--emit-asm` is most useful after macro expansion — it shows the statements
the assembler really consumed. Example (the fresh `#local` names are visible
here):

```text
jne ..@1.done
..@1.done :
jne ..@2.done
..@2.done :
```

`--dump-tokens` shows the raw lexical tokens:

```text
1:1 IDENT "db"
1:4 NUMBER "1"
1:5 NEWLINE "\n"
2:1 EOF ""
```

## 2.4 Configuration file

By default `tatum.jsonc` in the working directory is read (JSONC: comments
allowed). `--no-config` skips it, `--show-config actual` prints effective
values and `--show-config default` prints built-in defaults. Command-line
options take precedence over the configuration file.

```bash
tatum --show-config actual
```

`debug-info` (boolean) corresponds to `-g`, with the command line overriding
the file. Warning promotion has only command-line `-W/-w` and the public API
field, **there is no configuration key**; the `suppress` key corresponding to
`--suppress` can be used together with `-Wno-<spec>`, and suppression always
runs before promotion (ADR-0100 D6).

---

# Chapter 3 Source files and statement rules

## 3.1 Statement boundaries

- **A newline ends a statement.**
- **`;` is a statement separator, not a comment character** (the most common
  mistake when migrating from MASM/NASM).

```asm
db 1; db 2; db 3
```

Output: `01 02 03`.

## 3.2 Comments

Only two comment forms exist: `//` to end of line and `/* ... */` block
comments (non-nesting, spanning lines).

```asm
// line comment
db 1   /* block comment */ , 2
/* multiline
   block comment */ db 3
```

Output: `01 02 03`. Newlines inside block comments **do not** end a statement.

The native `tatum` dialect also recognises documentation comments `/** ... */` and `///` (ADR-0253). They
still produce no tokens or bytes, but `tatum --emit-doc html file.asm` collects them into an API
page with parameter names/classes, `#expr` result types and `#struct` declarations (field names
and declared types from source, without byte offsets or sizes; ADR-0277). Offsets are available
to assembly code as `Name.field` constants. Run
`tatum --emit-doc json file.asm` for the machine-readable model; `-o` writes to a file instead of
standard output. Text-preprocessed dialects (`nasm`/`masm`/`asm86`) keep their own configurable comment rules and are unaffected.

## 3.3 Line continuation

There is no backslash continuation. Only newlines inside `()` and `[]` do not
end a statement:

```asm
dw (1 +
    2)
db 3
```

Output: `03 00 03`. `{}` is a statement block; newlines inside it **still** end
statements.

## 3.4 Case sensitivity

| Object | Rule |
| --- | --- |
| Directive names (`db`/`org`/`section`…) | Insensitive (`DB`, `Db` both work) |
| Meta-statement names (`#const`/`#macro`…) | Insensitive |
| Register names (`rax`/`EAX`/`es`…) | Insensitive |
| Labels and symbol names | **Sensitive** (`Start` ≠ `start`) |
| Macro names and `#expr` names | Sensitive |

## 3.5 Identifiers and literals

**Identifiers**: `[A-Za-z_][A-Za-z0-9_]*`, ASCII only.

**Numbers**

| Form | Example | Notes |
| --- | --- | --- |
| Decimal | `123` | — |
| Hexadecimal | `0x1F` | At least one hex digit required |
| Binary | `0b1010` | Same |
| Octal | `0o17` | Same |
| Floating point | `1.5`, `1e3`, `2.5E-4` | Legal only in `float`/`double` |

`_` separators are unsupported, as is the `$` prefix (`$` is "current
position"), and suffixes such as `12h`. A base prefix followed by an illegal
character reports `invalid numeric literal` (`0x`, `0b2`, `0o8`, `12ab`).

**Characters and strings**

| Form | Example | Purpose |
| --- | --- | --- |
| Single quotes | `'A'`, `'\n'` | Single-byte character constants, used as integers in expressions |
| Double quotes | `"abc"` | Byte strings, **only** as an operand of `db` |

Escapes: `\\`, `\'`, `\"`, `\n`, `\r`, `\t`, `\0`, `\xHH`.

```asm
db 0x1F, 0b1010, 0o17, 100
db 'A', '\n'
dw 0x1234
```

Output: `1F 0A 0F 64 41 0A 34 12`.

## 3.6 Meta-statement prefix

Meta-statements begin with `#`; macro calls are bare identifiers **without** a
prefix. `#` is fixed for the native `tatum` dialect: `-p` only changes the `%`
text preprocessor's prefix (used with `--syntax=nasm`, defaults to `%`) and has no
effect on `tatum`:

```asm
#const N = 3        // meta-statement
#macro emit(x) { db x }
emit(1)             // macro call
```

---

# Chapter 4 Macros and meta-statements

## 4.1 Overview

The native `tatum` dialect has 14 meta-statements (beginning with `#`; `-p` has no
effect on them):

| Meta-statement | Class | In one sentence |
| --- | --- | --- |
| `#const NAME = expr` | Definition | Compile-time constant, evaluated at definition, not assignable |
| `#var NAME = expr` | Definition | Mutable binding, assignable, evaluated on each use |
| `#expr NAME(params) = expr` | Definition | Parameterized compile-time function, evaluated at the call site |
| `#macro NAME(params) { ... }` | Definition | Statement-level macro expanding to a sequence of statements |
| `#local a, b` | Definition | Declares label names inside a macro body that are fresh on every expansion |
| `#if (cond) { }` | Control | Condition; parentheses are mandatory |
| `#elseif (cond) { }` | Control | Else-if; written `#elseif`, not `#else if` |
| `#else { }` | Control | Otherwise |
| `#while (cond) { }` | Loop | Repeat while the condition is true |
| `#repeat (n) { }` | Loop | Repeat n times |
| `#for (x in seq) { }` | Loop | Iterate over a list or integer range, optionally with `step` |
| `#break` | Jump | End the innermost loop |
| `#continue` | Jump | Go to the next iteration of the innermost loop |
| `#return` | Jump | End the current macro immediately (no value) |

Two built-in query functions (used with ordinary call syntax): `defined(name)`
and `is_macro(name)`, returning `1` or `0`.

**Absent**: `#include` (the native `tatum` dialect has no file inclusion),
`#ifdef`/`#ifndef` (use `defined()`), `#define` (use `#const`/`#expr`),
`#rotate` (use `#for` over the arguments), token-pasting markers such as
`%00`/`%?` (`#local` already supplies fresh names and lang has no token-pasting
operator), the ternary operator, the comma operator, and the two-word
`#else if`. The reasons for these choices are in ADR-0049.

## 4.2 `#const`

```text
#const NAME = expr
```

- Evaluated at definition and stored as int64; not assignable (assignment is a
  compile-time error).
- No parameter list; use `#expr` for parameterization.
- Redefinition in the same scope is an error; an inner block may shadow an
  outer name of the same spelling.

```asm
#const SIZE = 4
db SIZE
```

Output: `04`. Constants can be fully evaluated at definition time:

```asm
#const W = 2
#const BYTES = (W * 4 + 3) & ~3
db BYTES
```

Output: `08` (`(2*4+3) & ~3` = 11 & ~3 = 8).

## 4.3 `#var` and assignment

```text
#var NAME = expr
NAME = expr          // assignment, legal only for #var
```

- Each macro expansion frame owns its `#var` instances; modifying one inside a
  macro does not affect the caller.
- Assignment is legal only for `#var`; assigning to `#const` is an error.

```asm
#var n = 0
#while (n < 3) {
    db n
    n = n + 1
}
```

Output: `00 01 02`.

## 4.4 `#expr`

```text
#expr NAME(p1: value, p2: tokens) = expr
```

- Evaluated at each call site; the body uses `=` and **not** `{}` (`{}` is
  strictly reserved for statement blocks).
- A zero-parameter definition is written `#expr NAME() = expr` and the call
  must also write `NAME()`; a bare `NAME` is an identifier, not a call.
- Variadic parameters are unsupported.

```asm
#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
#const PADDED = align_up(5, 4)
#const DOUBLE = align_up(9, 8) * 2
db PADDED, DOUBLE
```

Output: `08 20` (8 and 32).

Zero parameters and whole-expression expansion:

```asm
#expr two() = 1 + 1
#const T = two()
db T
```

Output: `02`.

**Limitation: `#expr` cannot appear in an operand of an assembly statement.**
Operands of assembly statements are evaluated by the assembler itself as
"assembly-time expressions" and do not go through macro expansion, so this is
wrong:

```asm
#expr two() = 1 + 1
db two()
```

It reports `error: function calls are not supported in assembly operands`. The
correct form is to land in `#const` first:

```asm
#expr two() = 1 + 1
#const T = two()
db T
```

## 4.5 `#macro`

```text
#macro NAME(p1, p2: ident, body: stmt) {
    ...
}
```

- The contents of `{}` are a sequence of statements; a call is written
  `NAME(args)` in **statement position**.
- A zero-argument call is written `NAME()`.
- Recursion is allowed by default, bounded by a limit (see §4.12).
- `#macro` definitions may not nest inside a macro body; a later definition
  overrides an earlier one of the same name.

```asm
#macro counter(name: ident, init: value) {
    name: db init
}
counter(a, 7)
db a
```

Output: `07 00`. `name: ident` writes `a` into the macro body as a label name,
and `db a` references its value 0 (immediately following).

### 4.5.1 Parameter classes

A parameter is written `name` or `name: class`; unmarked means `tokens`. A
class is a **call-site contract**: it is checked only at the call site and,
once satisfied, substitution follows that class's semantics.

| Class | Call-site check | Substitution semantics |
| --- | --- | --- |
| `tokens` (default) | No check | Any token sequence substituted verbatim |
| `ident` | Exactly one identifier | Uses the name given at the call site, without renaming |
| `value` | One expression | Evaluated at the call site and used by value |
| `stmt` | Exactly one statement | Substituted as a statement structure |

```asm
#macro counter(name: ident, init: value) { name: db init }
counter(my_ctr, 0)      // → my_ctr: db 0
counter([rbp - 8], 0)   // error at the call site
```

The second line reports `error: parameter 'name' expects an identifier` with
`note: in expansion of #macro 'counter'`.

A `stmt` argument swallows all remaining tokens, so `emit(mov eax, 1)` is one
argument rather than two:

```asm
#macro emit(s: stmt) { s }
emit(mov ax, 1)
```

Output: `66 B8 01 00` (`mov ax, 1` carries `0x66` under `bits 64`).

The default `tokens` class performs no validation and is suited to
"substitute verbatim" macros; also use it when you need the expression text
rather than its evaluated result:

```asm
#macro load(dst, src) {
    mov dst, src
}
load(eax, ebx)
```

Output: `89 D8`.

The `value` class evaluates **at the call site**, so the macro body receives a
number:

```asm
#macro store(slot: value, n: value) {
    mov dword [slot], n
}
store(0x20, 6 * 7)
```

Output: `C7 04 25 20 00 00 00 2A 00 00 00` (`6 * 7` already reduced to `0x2A`).

### 4.5.2 Default values and variadics

A formal default is written `name[: class] = <tokens>`, must be at the tail of
the list and contiguous; a variadic is written `name...`, must be the last
formal and cannot carry both a class and a default.

```asm
#macro pad(n: value = 2) {
    resb n
}
pad()
pad(4)
```

Output: `00 00 00 00 00 00` (2 + 4 zero bytes; `resb` writes zeros in flat
binary).

```asm
#macro bytes(first: value, rest...) {
    db first
    db rest
}
bytes(1, 2, 3, 4)
```

Output: `01 02 03 04`.

## 4.6 `#local`

`#local` solves "expanding a macro twice collides on label names": it declares
a label name that is **different on every expansion**, spelled
`..@<expansion number>.<name>` and not directly referenceable from the source
program.

```asm
#macro ret_zero() {
    cmp eax, 0
    #local done
    jne done
    xor eax, eax
done:
}
ret_zero()
ret_zero()
```

Output: `83 F8 00 75 02 31 C0` twice (7 bytes per expansion). With
`--emit-asm` you can see the fresh names really differ:

```text
jne ..@1.done
..@1.done :
jne ..@2.done
..@2.done :
```

Rules:

- Only inside a `#macro` body (not `#expr`/`#const`), and may appear at any
  statement position, including nested blocks.
- Scope runs from the declaration to the end of the **containing `{}` block**
  (the macro body is itself a block).
- Declare before use; it must **not escape** — if the same identifier appears
  outside the block, definition reports `local 'tmp' escapes its block`.
- Fresh-name granularity is "per expansion × per declaration point"; multiple
  loop iterations within one expansion **keep the same name**, so using the
  same `#local` to define a label inside a loop body reports an ordinary
  duplicate-definition error.
- Duplicate declaration of the same name, a name equal to a formal parameter,
  and non-identifier names are all errors.

```asm
#macro gen() {
    #local tmp
tmp: nop
}
gen()
jmp tmp
```

This reports `error: undefined symbol 'tmp'` — the fresh name cannot be
referenced outside the macro (which is exactly how it avoids collisions).

## 4.7 Conditionals

```text
#if (cond) { ... } #elseif (cond) { ... } #else { ... }
```

- Conditions of `#if` / `#elseif` **must be parenthesized**.
- There is no `#else if`; write `#elseif`, and `#else` binds to the nearest
  unpaired `#if`.
- `defined(name)` returns 1 when `name` is a `#const`/`#var`/`#expr` binding.
- `is_macro(name)` returns 1 when `name` is a macro.

```asm
#macro kind(x: value) {
    #if (x == 0) {
        db 0x00
    } #elseif (x < 10) {
        db 0x01
    } #else {
        db 0xFF
    }
}
kind(0)
kind(5)
kind(99)
```

Output: `00 01 FF`.

```asm
#const FLAG = 1
#macro emit(x) { db x }
#if (defined(FLAG)) { db 0x11 }
#if (is_macro(emit)) { db 0x22 }
```

Output: `11 22`.

## 4.8 Loops

### `#while`

The condition must be parenthesized and is evaluated each iteration.

```asm
#var n = 0
#while (n < 3) { db n; n = n + 1 }
```

Output: `00 01 02`.

### `#repeat`

```asm
#repeat (3) {
    db 0xAA
}
```

Output: `AA AA AA`. `n` is evaluated when the statement is reached and must be
non-negative.

### `#for`

Three sequence forms: a list literal `[a, b, c]`, an integer range `a..b`, and
a `tokens` parameter.

```asm
#for (i in 0..8 step 2) {
    db i
}
```

Output: `00 02 04 06`. The range is **half-open**: `0..8` gives 0..7; to emit
8 values write `0..8`.

```asm
#for (r in [ax, bx, cx]) {
    push r
}
```

Output: `66 50 66 53 66 51` (`push ax`/`push bx`/`push cx` each carry `0x66`
under `bits 64`).

Range rules:

| Spelling | Iterated values |
| --- | --- |
| `0..8` | 0,1,2,3,4,5,6,7 |
| `8..0 step -1` | 8,7,…,1 |
| `8..-1 step -1` | 8,7,…,0 |
| `0..8 step 2` | 0,2,4,6 |

`step 0` is an error; if the start does not satisfy the direction condition
there are zero iterations. The loop variable creates a fresh binding each
iteration and shadows an outer name of the same spelling.

## 4.9 Jumps

```asm
#for (i in 0..8) {
    #if (i == 3) { #break }
    db i
}
```

Output: `00 01 02`.

```asm
#for (i in 0..6) {
    #if (i % 2 == 0) { #continue }
    db i
}
```

Output: `01 03 05`.

`#return` ends the entire macro immediately and can return directly from any
nested loop:

```asm
#macro first_three() {
    #for (i in 0..10) {
        #if (i == 3) { #return }
        db i
    }
}
first_three()
db 0xEE
```

Output: `00 01 02 EE`.

`#break`/`#continue` outside a loop and `#return` outside a macro are errors;
`#return expr` is a syntax error (`#return` carries no value).

## 4.10 Scope and hygiene

- Formal parameters are **hygienic**: a reference to a formal inside the macro
  body cannot capture a same-named symbol at the call site.
- The parent scope of a macro expansion frame is **global**: the macro body can
  read global `#const`/`#var`/`#expr` and macros, but cannot see local bindings
  of the block containing the call.
- `#for` loop variables and `#var` are isolated per expansion frame.
- Undeclared identifiers stay literal, allowing deliberate global labels.
- Compile-time names (other macros, `#const`, `#expr`) are resolved **at
  execution time**, so later definitions are visible, redefinitions take
  effect immediately and mutual recursion is supported:

```asm
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()
```

Output: `01`.

Assembly symbols (labels, `extern` declarations) go to the assembler's symbol
table and are resolved globally at assembly time, independent of macro
execution order.

## 4.11 Expressions

Atoms: numbers, strings, identifiers, `$`, calls `NAME(args)` and `(expr)`.

Unary: `+` `-` `~` `!`. Binary precedence (low → high, all left-associative
except unary):

| Level | Operators |
| --- | --- |
| 1 | `\|\|` |
| 2 | `&&` |
| 3 | `\|` |
| 4 | `^` |
| 5 | `&` |
| 6 | `==` `!=` |
| 7 | `<` `<=` `>` `>=` |
| 8 | `<<` `>>` |
| 9 | `+` `-` |
| 10 | `*` `/` `%` |

Evaluation rules: integers are int64; addition, subtraction and multiplication
wrap unsigned; `>>` is an **arithmetic** right shift; `&&`/`||` short-circuit
and yield 0/1; division by zero, `INT64_MIN / -1` and shift counts outside
0..63 all report errors.

**`$` is not a compile-time value**: it can only be evaluated at assembly time
(operands of `db`/`dw`, instruction displacements) and reports an error when
used in execution-time expressions such as `#const`/`#if`.

**Compile-time strings** (ADR-0261): a double-quoted string literal is a
compile-time value. `#const`/`#var` bind it, `#expr` functions and macro `value`
parameters return it, `+` concatenates two strings, and `==`/`!=` compare them
byte-wise. There is no implicit int/string conversion — mixing an integer with a
string, or using a string where an integer is required (`#if` condition, `#for`
range, `#repeat` count), reports `EX074`. The string builtins are `str(x)`
(decimal text), `hex(n)` (lowercase hexadecimal without `0x`), `strlen(s)` (byte
length) and `substr(s, start, len)` (byte slice; out of range reports `EX075`).
A single-quoted or backquoted string is not a compile-time value and reports
`EX020`.

## 4.12 Recursion and limits

Recursion is allowed by default; exceeding a limit reports an error with the
call chain (`gen_table -> gen_table -> ...`).

| Item | Default | Configuration key / option |
| --- | --- | --- |
| Macro expansion depth | 256 | `max-depth` / `--max-depth` |
| `#include` nesting | 64 | `max-include` / `--max-include` |
| Iterations per single loop | 1000000 | `max-rep` / `--max-rep` |
| preproc read chunk size | 0 (line-by-line) | `read-buffer` / `--read-buffer` |

With `read-buffer > 0`, a full ring buffer without a newline doubles in size;
each `%include` source file holds its own buffer. Both read modes must produce
byte-identical output for the same source. Sources containing NUL bytes are out
of scope: the line path's `fgets`/`strlen` truncates at NUL while the ring path
processes bytes, so the two are not guaranteed to agree (ADR-0096 D5).

```asm
#macro countdown(n: value) {
    #if (n == 0) {
        db 0
    } #else {
        db n
        countdown(n - 1)
    }
}
countdown(3)
```

Output: `03 02 01 00`.

---

# Chapter 5 Assembly statements

An assembly statement has the form:

```text
[label: ...] [directive | instruction | macro call]
```

The leading chain of label prefixes is stripped first, then the first token of
the statement body determines what the statement is.

## 4.13 Identifier synthesis

`#ident(...)` and `#sym(...)` build a name out of parts at the point where a
statement needs one:

```text
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
}
```

- `#ident(...)` is hygienic: the result is spelled `..@<expansion-number>.<parts>`
  and shares `#local`'s namespace, so two calls in one expansion produce the same
  label and two expansions never collide. It may only be used inside a `#macro`
  body (else `EX072`).
- `#sym(...)` is the explicit public form: the result is the bare `<parts>`
  spelling, suitable for `global` / `extern`. It may also be used at top level.
- Parts are substituted through the current scope and must each be one
  identifier or one non-negative integer; the first part must be an identifier.
  Anything else reports `EX073`, and a name longer than 255 bytes reports `EX076`.

## 5.1 Labels

| Spelling | Description |
| --- | --- |
| `name:` | Normal label, also the attachment base for local labels |
| `.name:` | Local label with full name `<base>.name` |
| `..@N.name:` | `#local` fresh name generated by the macro system, not writable in source |

```asm
start:  mov eax, 1
.loop:  dec eax
        jnz .loop
again:  ret
```

Output: `B8 01 00 00 00 FF C8 75 FC C3` (`jnz .loop` = `75 FC`, jumping −4).

Points to note:

- A label may occupy a statement by itself or act as a statement prefix;
  **one statement may have several consecutive label prefixes**, all defined at
  the current position:

  ```asm
  a: b: db 0xAA
  ```

  Output: `AA`.

- Using `.name:` before any normal label reports
  `local label '.name' without preceding non-local label`.
- A label's value is an address: `org base + section offset in output + offset
  within section`.
- Redefining the same full name reports `duplicate symbol`; referencing an
  undefined symbol reports `undefined symbol`.
- A **reference** in the `.name` form is attached to the current base before
  lookup.

## 5.2 Data: `db` / `dw` / `dd` / `dq`

| Directive | Width per operand | Range |
| --- | --- | --- |
| `db` | 1 byte | −128 … 255 |
| `dw` | 2 bytes | −32768 … 65535 |
| `dd` | 4 bytes | −2³¹ … 2³²−1 |
| `dq` | 8 bytes | Full int64 range |

```asm
db 1, 2, 0xFF
db "AB", 0x21
dw 0x1234, 0x5678
dd -1
dq 0x1122334455667788
```

Output: `01 02 FF 41 42 21 34 12 78 56 FF FF FF FF 88 77 66 55 44 33 22 11`.

Out-of-range values report an error:

```asm
db 256
```

Reports `error: value 256 out of range for db`.

Strings are legal only in `db` (written byte by byte, with no appended NUL; an
empty string produces no bytes) and are errors in other widths or instruction
operands.

`$` is the current position and is evaluated **one operand at a time** in the
order operands are written within the same statement:

```asm
db 1
dw $, $ + 1
```

Output: `01 01 00 04 00` — when the first `$` is evaluated the offset is 1;
when the second `$` is evaluated the preceding `dw`'s 2 bytes are already
counted (offset 3), so `$ + 1` = 4.

## 5.3 Floating point: `float` / `double`

```asm
float 1.5
double -2.5
float 0x3f800000
```

Output: `00 00 C0 3F` `00 00 00 00 00 00 04 C0` `00 00 80 3F` — `1.5f`,
`−2.5d` and `1.0f` written as an integer bit pattern. Operands may be floating
literals (with optional unary `+`/`-`), integer expressions (taking the low
32/64 bits as a bit pattern), or integer bit-pattern literals.

## 5.4 Reserved space: `resb` / `resw` / `resd` / `resq`

```asm
db 0xAA
resb 3
db 0xBB
resw 1
```

Output: `AA 00 00 00 BB 00 00` (zeros in flat binary). All four widths share
the same spelling and semantics:

```asm
resb 1
resw 1
resd 1
resq 1
db 0xFF
```

Output: `00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 FF` (1+2+4+8 = 15 zero
bytes followed by `FF`).

The count must be a **pure constant determinable in pass one**: no symbols, no
`$`, and not negative. Use `#repeat` for repeated statements:

```asm
#repeat (2) { resb 2 }
```

## 5.5 Alignment: `align n[, fill]`

```asm
db 1
align 4
db 2
align 8, 0xCC
db 3
```

Output: `01 00 00 00 02 CC CC CC 03` — the first pad adds 3 zeros to reach
offset 4, the second adds 3 `0xCC` bytes to reach offset 8. `n` must be a
positive power of two; alignment affects only the **current section**.

## 5.6 `org`

```text
org expr
```

- Must be the **first assembly statement** (no preceding label, data,
  `section` or other output-producing statement); at most one; the expression
  contains only constants (no symbols and no `$`).
- `cpu` produces no output and may appear before `org`.
- The expression contains only constants: `org base + 0x100` is illegal,
  `org 0x7C00` is legal.

```asm
bits 16
org 0x7C00
here: jmp here
dw here
```

Output: `EB FE 00 7C` (`jmp here` is a short jump to itself; `dw here` writes
0x7C00).

With object formats (`-f elf64` / `-f win64` / `-f macho64` / `-f omf`) it
reports `org requires flat binary output`.

## 5.7 `section`

```text
section name                 // switch section, create if absent
section name(attrs)          // object formats only: declare attributes on first appearance
```

- The default section is `.text`; switching itself produces no bytes.
- **Flat binary**: sections are concatenated in **first-appearance** order,
  statements within a section stay in order, and there is **no padding between
  sections**.

```asm
org 0x100
section .text
start: db 0xAA
section .data
msg: db "hi"
section .text
      dw msg
```

Output: `AA 03 01 68 69` — `.text` appears first (3 bytes: `AA` and `dw msg`),
`.data` after (2 bytes); `msg` is `0x100 + 3 = 0x103`, so `dw msg` is `03 01`.

- **Object formats (elf64/win64/macho64)**: symbol values are **section-relative
  offsets** (addresses are the linker's job), and section attributes are
  declared as `section .data(write, align=16)`:

  ```asm
  section .text
  entry: ret
  section .data(write, align=16)
  value: dq 0
  ```

  The listing confirms the attributes were recorded:

  ```text
  ; section .text
      3  00000000                           section .text
      4  00000000  C3                       entry: ret
  ; section .data
      5  00000000                           section .data (write, align = 16)
      6  00000000  00 00 00 00 00 00 00 00  value: dq 0
  ```

- Attribute table: type `progbits` (default, has file content) / `nobits`
  (size only), mutually exclusive; flags `exec`/`write`/`alloc`; `align=N`
  (positive power of two, default 1). Recognized defaults: `.text` =
  exec+alloc, `.data` = write+alloc, `.bss` = nobits+write+alloc, other section
  names = alloc+progbits.
- Attributes may be declared only on first appearance; writing them again
  reports `section '<name>' attributes already declared`.
- Under flat binary, attributes report
  `section attributes require an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`.

## 5.8 `bits`

```text
bits 16 | bits 64
```

Produces no bytes, can switch multiple times, each statement is encoded at the
then-current width, and the default is `bits 64`.

```asm
bits 16
mov ax, bx
bits 64
mov rax, rbx
```

Output: `89 D8 48 89 D8`.

| Item | `bits 64` (default) | `bits 32` | `bits 16` |
| --- | --- | --- | --- |
| Default operand | 32-bit (`0x66` for 16-bit) | 32-bit (`0x66` for 16-bit) | 16-bit (no `0x66`) |
| Default address | 64-bit | 32-bit (`0x67` for 16-bit addresses) | 16-bit (`0x67` for 32-bit addresses) |
| Memory base/index | 64-bit registers such as `rax`, scale/SIB allowed | 32-bit registers such as `eax`, scale/SIB allowed | `bx`/`bp`/`si`/`di` combinations, no SIB or scale |
| Near branch | rel32 | rel32 | rel16 (short branches still rel8) |
| REX | Yes | No | No |
| Segment override / segment prefix word | Unsupported | Supported | Supported |
| Available encodings | REX, VEX, EVEX | VEX, EVEX (no 64-bit registers, no `[rel]`) | No 64-bit registers, no `[rel]` |

Bit width is bound to the output format (ADR-0048 D2): `bits 16` supports flat
binary and `-f omf` (under `-f elf64` it reports
`bits 16 requires flat binary output`, other object formats report
`format '…' requires bits 64/32` respectively); `bits 32` supports flat binary
and `-f elf32|win32|macho32` (for `-f elf64` it reports
`bits 32 requires flat binary output`, for `-f win64|macho64`
`format 'win64' requires bits 64`, for `-f omf` `AS283`); `bits 64` supports
flat binary and `-f elf64|win64|macho64` (for the three 32-bit formats it
reports `format 'elf32' requires bits 32`, for `-f omf` `AS283`). The default
width of the three 32-bit formats is 32 and that of `-f omf` is 16. Remaining
gaps of `bits 32`: far pointers `seg:off32` and the m16:32 form of
`jmp`/`call far [mem]`.

## 5.9 `cpu`

```text
cpu <model|isa|all>
```

Sets which capabilities subsequent instructions may use; produces no bytes;
may appear multiple times and affects only following statements; names are
case-insensitive and `-`, `_`, `.` are ignored when comparing (`sse4.1` ≡
`sse41`).

```asm
bits 16
cpu 286
movzx ax, al
```

Output: `0F B6 C0` (286 has the `0F` map).

```asm
bits 16
cpu 8086
shl ax, 2
```

Reports `error: instruction 'shl' requires 80186, which is not enabled by
cpu '8086'` (the `C1` form appeared on 186; the count-1 `D1` form belongs to
8086).

Model names are constrained by bit width: under `bits 64`, `cpu 386` reports
`cpu '386' cannot execute 64-bit code`; `cpu all` removes the restriction.
Names are resolved first against `[cpu]` model names then `[isa]` feature keys;
the data source is `tools/cpus.dat` (which generates `src/lang_cpu_tables.h`
via `tools/gen_cpu_tables.py`).

> **Known boundary**: `cpu 8086` currently gates only 186-specific forms
> (`pusha`/`ins*`/`leave`/`shl ax, 2`/three-operand `imul`, etc.); the `0F` map
> (`movzx`/`cmovcc`/`cpuid`) and the 286/386 boundary are not yet gated, see
> §9.2.

## 5.10 `global` / `extern` / `type`

```text
global name[, ...]
extern name[, ...]
```

- Effective only with object formats (`-f elf64` / `-f win64`); under flat
  binary it reports `'global' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`.
- `global` may appear before the definition (forward declaration) but must be
  satisfied by the end of pass one or it reports
  `global symbol 'x' is not defined`.
- `extern` is a file-scope declaration and references may appear before it;
  conflicting definitions, and declaring a symbol both `global` and `extern`,
  are errors; repeated declarations are idempotent.
- No implicit externs: an undefined and undeclared symbol stays
  `undefined symbol`.

```asm
global entry
extern puts
section .text
entry: call puts
```

Listing:

```text
    1  00000000                           global entry
    2  00000000                           extern puts
; section .text
    3  00000000                           section .text
    4  00000000  E8 00 00 00 00           entry: call puts
```

The 4-byte displacement of `call puts` is left as zero and handed to
relocation (`R_X86_64_PLT32`).

### `common name size[:align]`

Effective only with `--syntax nasm` plus `-f omf` (ADR-0223 D11); other
dialects/formats report `AS285`. Declares a common symbol for the linker to
allocate:

```asm
bits 16
section .text
common buf 16:2
start:
    mov ax, seg buf
    mov ds, ax
    mov dx, buf
```

- `size` must be a constant in `1..65535`; `align` defaults to 1, must be a
  power of two and must divide `size` (NASM silently truncates on
  non-divisibility, this assembler reports `AS285`).
- `common` implies global; another `global`/`extern` of the same name reports
  `AS285`, and a same-named label reports `SY001` as a duplicate definition.
- `tatum-link` merges common declarations of the same name across modules to
  the maximum `size` and strictest `align`, with a real definition taking
  precedence; remaining common symbols go into `.common` with their alignment.
  If the image has only one group, `.common` is merged into it (typical
  DGROUP) and `mov ax, dgroup` lets 16-bit offsets access common variables
  directly; with no group or multiple groups `.common` stands alone and needs
  `mov ax, seg buf` to load its segment.
- A `.COM` with common symbols reports `LK028` because the extra `.common`
  section violates the single-section constraint.

### `type name kind`

Marks a symbol's type, affecting only the object file's symbol table
(ADR-0046):

```text
type add function
type counter object
```

| `kind` | ELF64 | COFF (win64) | Mach-O (macho64) |
| --- | --- | --- | --- |
| `function` | `STT_FUNC` | `Type = 0x0020` | No representation |
| `object` | `STT_OBJECT` | `Type = 0` | No representation |
| Omitted | `STT_NOTYPE` | `Type = 0` | No representation |

Mach-O's `nlist_64` / `nlist` have neither a size field nor function/object type
bits, so `type` under `-f macho64` / `-f macho32` is **accepted but produces no
bytes** (ADR-0047 D7); among the three 32-bit formats, ELF32 and COFF have the
same representations as their 64-bit counterparts (`STT_*` / `Type = 0x0020`).

- One symbol per statement; `kind` is case-insensitive.
- Any symbol may be marked: local labels, `global` symbols and `extern`
  symbols; it may appear before the definition (checked at end of pass one).
  The `.name` form is expanded against its base (`type .loop function` →
  `base.loop`).
- A symbol with neither definition nor `extern` declaration reports
  `type symbol 'x' is not defined`; an unknown type word reports
  `unknown symbol type '…'; expected 'function' or 'object'`; two types for one
  symbol report `symbol 'x' already has type '…'`. Under flat binary it reports
  `'type' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`.
- **Does not change symbol size**: `st_size` remains 0.
- Difference from NASM: NASM's win64 backend does not accept
  `object`/`data`, while this assembler accepts them and writes `Type = 0`, so
  the same source can be assembled for both `-f elf64` and `-f win64`.

```asm
global add
type add function
section .text
add: ret
```

`readelf -s` shows that symbol as `FUNC` (binding is decided by `global`).

## 5.11 Symbol resolution and `$`

- Two passes: pass one computes each statement's size and collects symbol
  definitions; pass two evaluates and writes bytes. Forward references are
  allowed.

```asm
dw later
later: db 1
dw $
```

Output: `02 00 01 03 00` — `later` = 2 (the forward reference is resolved in
pass two), `$` = 3.

- The size of data directives depends only on operand count and width, not on
  expression values; instruction size depends on mnemonic and operand shape;
  direct branches iterate to a fixed point under automatic relaxation.
- With object formats any symbol reference produces a relocation (including
  local labels), except local short branches and fixed-near `extern` targets.
  Fields carrying relocations are not range-checked.

---

# Chapter 6 Operands and addressing

## 6.1 Registers

| Class | Names |
| --- | --- |
| 8-bit | `al` `cl` `dl` `bl` `ah` `ch` `dh` `bh` `spl` `bpl` `sil` `dil` `r8b`–`r15b` |
| 16-bit | `ax` `cx` `dx` `bx` `sp` `bp` `si` `di` `r8w`–`r15w` |
| 32-bit | `eax` `ecx` `edx` `ebx` `esp` `ebp` `esi` `edi` `r8d`–`r15d` |
| 64-bit | `rax` `rcx` `rdx` `rbx` `rsp` `rbp` `rsi` `rdi` `r8`–`r15` |
| Segment registers | `es` `cs` `ss` `ds` (may be operands of `mov`/`push`/`pop` under `bits 16`) |
| Vector | `xmm0`–`xmm15`, `ymm0`–`ymm15`, `zmm0`–`zmm31` |
| Mask | `k0`–`k7` |
| x87 | `st` (= `st(0)`), `st(0)`–`st(7)` |

Names are case-insensitive. High-byte registers (`ah`/`ch`/`dh`/`bh`) cannot
appear together with a register requiring REX; `spl`/`bpl`/`sil`/`dil` always
carry REX.

## 6.2 Memory operands

**64-bit mode**: `[base + index*scale + disp]`, where `scale` is 1/2/4/8 and
all three parts are optional.

```asm
mov eax, [rbx + 8]
mov eax, [rbx + rcx*4 + 16]
mov eax, [rsp]
mov eax, [0x1000]
```

Output: `8B 43 08` `8B 44 8B 10` `8B 04 24` `8B 04 25 00 10 00 00`.

- `[rel expr]`: RIP-relative; `[abs expr]`: explicitly absolute (`disp32`).
- In flat binary symbol addresses are absolute; in object formats the default
  is RIP-relative (`[sym]` is equivalent to `[rel sym]`).
- In object formats `[base+sym]`/`[index*scale+sym]` report an error (a symbol
  displacement together with a register cannot be relocated).

**16-bit mode** (`bits 16`): only the eight rm forms of SDM Table 2-2 exist —
`bx+si`, `bx+di`, `bp+si`, `bp+di`, `si`, `di`, `bp`, `bx`; without a
base/index the form is `mod=00,rm=110` plus a disp16 absolute address.

```asm
bits 16
mov ax, [bx+si]
mov ax, [bp+di+4]
mov ax, [bx-1]
mov ax, [0x1234]
```

Output: `8B 00` `8B 43 04` `8B 47 FF` `A1 34 12` (the last uses the 8086
`A0`–`A3` short form).

Illegal combinations have dedicated diagnostics, for example:

```asm
bits 16
mov ax, [eax]
```

Reports `error: address register must be bx, bp, si or di in 16-bit mode`.
The same applies to `[bx*2]`, `[si+di]` and `[bx+bp]`.

## 6.3 Width prefixes

When a memory operand has no register from which width can be inferred, write
`byte`/`word`/`dword`/`qword` (x87 also has `tword`).

```asm
mov byte [rax], 1
inc word [rax]
```

Output: `C6 00 01` `66 FF 00`.

```asm
inc [rax]
```

Reports `error: operand size required for 'inc' (add byte/word/dword/qword)`.

> A width prefix is **accepted only on a memory operand**. `push word 0x1234`
> reports `size prefix requires a memory operand` — an immediate's width is
> decided by its form and value range and cannot be forced with a prefix
> (NASM accepts this here).

## 6.4 Immediates and `strict`

Constant immediates automatically choose short/wide forms by value range
(`-128..127` uses `83 /N ib`, otherwise `81 /N iz`); immediates **containing a
symbol reference** always use the wide form (to keep pass-one and pass-two
lengths stable).

`strict byte|word|dword|qword` is written **before the immediate operand** to
force the encoding width:

```asm
add rax, 5
add rax, strict byte 5
add rax, strict dword 5
```

Output: `48 83 C0 05` `48 83 C0 05` `48 81 C0 05 00 00 00` — the first
automatically chose the short form, the second forces short, the third forces
wide.

`strict` is allowed only on immediates: `strict byte rax` reports an error;
`strict 5` reports an error; a form without a matching width reports an error
(`add rax, strict word 5`).

`mov reg64, imm` is a sign-extended imm32; use `movabs` for a full 64-bit
immediate.

## 6.5 Branches and relaxation

Direct branch targets are labels or expressions. `call` is fixed rel32;
`jmp`/`jcc` start at rel8 in `auto` mode and upgrade to rel32 only when the
target is out of range.

```asm
jmp near_label
db 0x90, 0x90
near_label:
```

Output: `EB 02 90 90` (rel8, jumping 2 bytes).

```bash
tatum --no-config --branch-relax none -o out.bin in.asm
```

The same source then produces `E9 02 00 00 00 90 90` (fixed rel32).

`loop`/`loope`/`loopne`/`jcxz`/`jecxz`/`jrcxz` have only rel8 forms, do not
participate in relaxation, and report `branch target out of range` when out of
range.

## 6.6 Prefix words: `rep` / `lock` / segment prefixes

A prefix word is written at the **start of the statement**, in the **same
statement** as the instruction (never on a separate line), and prefixes cannot
be stacked.

```asm
rep movsb
lock inc dword [rax]
repe cmpsb
```

Output: `F3 A4` `F0 FF 00` `F3 A6`.

Available prefix words: `rep`, `repe`/`repz`, `repne`/`repnz`, `lock`, plus the
four segment register names (segment prefix words, only under `bits 16`).

### Segment overrides

The segment register is written **outside the brackets**, immediately next to
the memory operand:

```asm
bits 16
mov ax, es:[bx]
mov al, cs:[bx]
```

Output: `26 8B 07` `2E 8A 07`.

- The default dialect accepts only the outside-the-brackets form; `[es:bx]`
  reports `segment override must be written outside the brackets`.
- Under `--syntax=nasm` NASM's inside-the-brackets form is also accepted
  (`[es:bx]` and `es:[bx]` give identical bytes, ADR-0084); the segment register
  must be first inside the brackets.
- At most one segment override per instruction.
- The "prefix statement" spelling `es mov ax, [bx]` reports an error — a
  deliberate deviation to avoid two ways of writing the same thing.

### Segment prefix words (implicit memory access)

For `xlat`/`lods*`/`movs*`/`cmps*`, whose source operand is implicit
(`DS:[SI]` or `DS:[BX+AL]`), there are no brackets to attach an override to,
so the segment register may be the **first word of the statement**:

```asm
bits 16
cs xlatb
ss lodsb
cs movsb
```

Output: `2E D7` `36 AC` `2E A4`.

- Allowed only on `xlat`/`xlatb`, `lods*`, `movs*` and `cmps*`.
- `stos*`/`scas*` are rejected: their only memory access is `ES:[DI]` and ES
  cannot be overridden:

  ```asm
  bits 16
  cs stosb
  ```

  Reports `error: the ES segment of 'stosb' cannot be overridden: its only
  memory access is ES:[DI]`.

- With an explicit operand, still write `cs:[bx]`, not a prefix word.

## 6.7 Far pointers and near-indirect branches (`bits 16`)

```asm
bits 16
jmp 0x1234:0x5678
call 0x1234:0x5678
jmp far [bx]
call far [bx]
les ax, [bx]
lds ax, [bx]
jmp ax
call ax
jmp [bx]
```

Output: `EA 78 56 34 12` `9A 78 56 34 12` `FF 2F` `FF 1F` `C4 07` `C5 07` `FF E0` `FF D0` `FF 27`.

- A far pointer's byte order is **off16 first, then seg16**; `seg` must be a
  16-bit constant, while `off` may be an expression containing symbols
  (evaluated as an absolute address with `org` participating, ADR-0027):
  `jmp 0x1000:target` with `org 0x7C00` and `target` at `0x7C05` gives
  `EA 05 7C 00 10`. A symbol on the segment side reports
  `far pointer segment must be a constant`.
- `far` in `jmp far <seg>:<off>` is redundant but allowed.
- `jmp far [mem]` = `FF /5` and `call far [mem]` = `FF /3`; **far indirect
  requires `far`**, which is never silently dropped.
- Near-indirect: `jmp r16/mem` = `FF /4`, `call r16/mem` = `FF /2`; bare memory
  is encoded with the 16-bit default width, `word` is equivalent, and segment
  overrides may be combined (`jmp es:[bx]` = `26 FF 27`).
- At 16 bits a far pointer is only m16:16 and the `dword` prefix is an error;
  under `bits 32`, `les eax, [eax]` = `C4 00` and `les ax, [eax]` = `66 C4 00`.
- `jmp far [mem]` under `bits 32`/`bits 64` (m16:32 / m16:64) is not yet
  implemented and reports `'far' is only valid for far pointer operands`.

## 6.8 EVEX decorators

Decorators attach to operands and are position-sensitive: masks and rounding
are allowed only on the destination operand, broadcasts only on a memory
operand in ModRM.rm.

```asm
cpu avx512f
vmovdqu32 zmm0{k1}{z}, [rax]
vaddps zmm1, zmm2, dword [rax]{1to16}
vaddss xmm1{rn-sae}, xmm2, xmm3
vaddps zmm1{k1}{z}, zmm2, zmm3
```

Output: `62 F1 7E C9 6F 00` `62 F1 6C 58 58 08` `62 F1 6E 18 58 CB` `62 F1 6C C9 58 CB`.

| Decorator | Position | Description |
| --- | --- | --- |
| `{k1}`–`{k7}` | Destination operand | Write mask, encoded in `EVEX.aaa` |
| `{z}` | Destination operand (immediately after mask) | Zeroing, not allowed with k0 destination |
| `{1toN}` | Memory operand in ModRM.rm | Broadcast, N must match vector/element width |
| `{sae}` | Destination operand | Only forms accepting SAE may use it |
| `{rn-sae}`…`{rz-sae}` | Destination operand | Rounding mode, only forms accepting ER may use it |

A wrong position reports an error rather than being silently ignored; a count
mismatch has its own diagnostic:

```asm
cpu avx512f
vaddps zmm1, zmm2, dword [rax]{1to8}
```

Reports `error: invalid broadcast count '{1to8}' for 'vaddps' (vector width
64, element 4 bytes)`.

**Permissions are not interchangeable**: `vaddps`/`vdivps`/`vsqrtps` are ER
(rounding allowed, bare `{sae}` reports an error); `vmaxps`/`vminps`/
`vgetexpps` are SAE (only bare `{sae}`); `vrangess`/`vrangesd` accept neither.
When a decorator is present, EVEX encoding is forced even for xmm/ymm operands.

## 6.9 VSIB: gather / scatter

The index position may hold a vector register (VSIB) for `vgather*`/
`vscatter*`; in that case the vector register can only be an index, never a
base.

```asm
cpu skylake-avx512
vgatherdps zmm1{k1}, [rax+zmm2]
```

Output: `62 F2 7D 49 92 0C 10`.

Width combinations are fixed by the mnemonic, not freely choosable:
`dps/dd` and `qpd/qq` have indices matching the destination (source for
scatter) width; `dpd/dq` use dword index elements; `qps/qd` index widths are one
step wider than the destination. The `{k}` mask may be omitted (omission gives
`EVEX.aaa=0`, byte-identical to NASM though SDM treats it as illegal), and
`{z}` is always rejected.

---

# Chapter 7 Instruction inventory

## 7.1 Coverage scale

| Metric | Value |
| --- | --- |
| `tools/insns.dat` data lines | 3094 lines (including comments) |
| Encoding forms | 2465 |
| Mnemonics | 1205 |

The instruction table is the single data source: `tools/gen_insn_tables.py`
generates `src/lang_insn_tables.h`, and new instructions change only the data
file. `tools/insns.dat` is authoritative for the complete form table; this
chapter only provides a per-family index.

## 7.2 Condition codes

`jcc`, `setcc` and `cmovcc` share one set of condition codes:

| Condition | Alias | Meaning |
| --- | --- | --- |
| `o` / `no` | — | Overflow / no overflow |
| `b` | `c`, `nae` | Below (unsigned) |
| `ae` | `nb`, `nc` | Above or equal |
| `e` | `z` | Equal |
| `ne` | `nz` | Not equal |
| `be` | `na` | Below or equal (unsigned) |
| `a` | `nbe` | Above (unsigned) |
| `s` / `ns` | — | Sign bit 1 / 0 |
| `p` | `pe` | Parity even |
| `np` | `po` | Parity odd |
| `l` | `nge` | Less (signed) |
| `ge` | `nl` | Greater or equal |
| `le` | `ng` | Less or equal (signed) |
| `g` | `nle` | Greater (signed) |

## 7.3 Per-family index

| Family | Description and representative mnemonics |
| --- | --- |
| Data movement | `mov`, `movabs`, `lea`, `push`, `pop`, `xchg`, `bswap`, `movsx`/`movzx`, `cmovcc`, `setcc` |
| Arithmetic/logic | `add`/`adc`/`sub`/`sbb`, `and`/`or`/`xor`, `cmp`/`test`, `inc`/`dec`/`neg`/`not`, `imul`/`mul`/`div`/`idiv` |
| Shifts/rotates | `shl`/`sal`/`shr`/`sar`, `rol`/`ror`/`rcl`/`rcr` |
| Bit operations | `bt`/`bts`/`btr`/`btc`, `bsf`/`bsr`, `popcnt`, `lzcnt`/`tzcnt` |
| Conversions | `cbw`/`cwde`/`cdqe`, `cwd`/`cdq`/`cqo` |
| Control transfer | `jmp`/`call`/`ret` (`retn`)/`nop`/`int`/`int3`/`syscall`, `jcc`, `loop`/`loope` (`loopz`)/`loopne` (`loopnz`)/`jcxz`/`jecxz`/`jrcxz` |
| String operations | `movs*`/`cmps*`/`stos*`/`lods*`/`scas*`/`ins*`/`outs*`/`xlat`/`xlatb`, with `rep`/`repe`/`repne` |
| Flags and system | `clc`/`stc`/`cmc`, `cld`/`std`, `lahf`/`sahf`, `hlt`/`ud2`, `cpuid`/`rdtsc`/`rdmsr`/`wrmsr`, `lgdt`/`lidt`/`sgdt`/`sidt`, `sldt`/`str`/`smsw`/`lmsw`/`lldt`/`ltr`/`verr`/`verw` |
| x87 | `fld`/`fst`/`fstp`/`fild`/`fistp`/`fisttp`, `fadd`/`fsub`/`fmul`/`fdiv` family, `fcom`/`fucom` family, `fxch`, `fldz`/`fld1`, `fstsw`/`fnstsw` |
| MMX | 70 mnemonics (`paddb` family, `pmullw`, `pack*`, `pshufw`, etc., including MMX forms added by SSE/SSE2) |
| SSE / SSE2 | scalar FP `addss`/`addsd` etc., packed FP `addps`/`addpd` etc., packed integer `padd*`/`psub*`/`pcmpeq*`/`punpck*` etc., `movaps`/`movups`/`movdqa`/`movdqu` |
| SSE3 / SSSE3 / SSE4 | `haddps`/`movsldup`/`lddqu`, `pshufb`/`phadd*`/`pmaddubsw`/`palignr`, `blend*`/`dpps`/`roundps`/`pmovsx*`/`pmovzx*`/`ptest`/`pcmpistri` |
| AVX / AVX2 | three-operand forms such as `vaddps`, `vmovdqu`/`vmovnt*`, `vperm2f128`/`vpermilps`/`vmaskmovps`, `vpadd*`/`vpshufb`/`vpmaskmovd` |
| AVX-512 (EVEX) | `vaddps`/`vpaddd`/`vpxord`, `vmovdqu8/16/32/64`, `vpbroadcastd/q`, `vpslld`/`vprold`/`vpsllvq`, `vpternlogd/q`, `vshufi32x4`, `vpermi2d`/`vpermt2d`, `vscalefps`/`vgetexpps`/`vrcp14ps`, `vplzcntd`/`vpconflictd`, `vcompressps`/`vexpandps`, `vpmovdb` family |
| AVX-512 mask registers | `kand`/`kandn`/`kor`/`kxor`/`kxnor`/`kadd`/`knot`/`kshiftl`/`kshiftr`/`kunpck*`/`ktest`/`kortest`/`kmov` |
| gather / scatter | `vgatherdps`/`vgatherdpd`/`vgatherqps`/`vgatherqpd`, `vpgatherdd`/`dq`/`qd`/`qq`, `vscatter*`, `vpscatter*`, 16 prefetch forms of AVX512PF |
| Other | bit count/CRC/byte order (`crc32`/`bswap`), random numbers (`rdrand`/`rdseed`), port I/O (`in`/`out`/`ins*`/`outs*`), cache control (`prefetch*`/`clflush`/`clflushopt`) |

**Stance**: this is a "common subset", not the full instruction set. AVX-512
covers the first EVEX batch and the main BW/DQ/CD/ER/PF/VL families; 3DNow! has
no data rows; all six object formats (ELF/COFF/Mach-O at 32/64 bits) are
supported, see Chapter 8.

---

# Chapter 8 Output

## 8.1 Flat binary (default)

```bash
tatum --no-config -f bin -o out.bin in.asm
```

- Sections are concatenated in first-appearance order, statements within a
  section stay in order, and there is no padding between sections.
- Address = `org base + section offset in output + offset within section`;
  `resb` writes zeros.
- Without `-o`, output goes to standard output (binary mode on Windows).

## 8.2 ELF64 object files

```bash
tatum --no-config -f elf64 -o m.o m.asm
```

- Produces ELF64 ET_REL; symbol values are section-relative offsets and
  addresses are the linker's decision.
- Section attributes, `global`/`extern` and relocations are meaningful here.
- Memory operands default to RIP-relative; `[rel ...]`/`[abs ...]` can
  override explicitly.
- Flat-only features other than `org`, `bits 16`, `global`/`extern` report
  errors.

Write form → relocation type:

| Write form | Relocation | Addend |
| --- | --- | --- |
| `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | `off` |
| `mov r64, sym` | `R_X86_64_64` (forces movabs form) | 0 |
| `mov r32, sym` | `R_X86_64_32` | 0 |
| Direct `call`/`jmp`/`jcc sym` | `R_X86_64_PLT32` | `disp − 4` |
| Memory `[sym+off]` (default RIP-relative) | `R_X86_64_PC32` | `off − 4` |
| `[abs sym]` | `R_X86_64_32S` | 0 |
| `$` written into data/immediate | Relocation against the section symbol | Section-relative offset |

`constant − sym` means "the symbol always participates with a positive sign"
(link result = S + addend), matching NASM.

## 8.3 Debug information (`-g`)

`-g` / `--debug-info` makes assembling modes attach debug information to
object files. The configuration key has the same name (boolean) and the
command line overrides it; **without `-g` object bytes are unchanged**
(ADR-0099 / ADR-0101).

| Format | Debug information | Main sections |
| --- | --- | --- |
| `-f elf32`, `-f elf64` | DWARF 3 | `.debug_info`, `.debug_abbrev`, `.debug_line`, `.debug_aranges` and corresponding relocation sections |
| `-f macho32`, `-f macho64` | DWARF 2 | `__debug_abbrev`, `__debug_info`, `__debug_line`, `__debug_str` in the `__DWARF` segment; section flags `0x02000000` |
| `-f win32`, `-f win64` | CodeView 8 | `.debug$S` (signature 4 + f3/f4/f2/f1 subsections) and `.debug$T` (signature 4 + `LF_ARGLIST` / `LF_PROCEDURE`); section flags `0x42100040` |

All three families give CU/compiland records the source file and code address
range, and the line table maps every byte-producing statement to a source
line. Coordinates come from `LangAsmSpans` + `LangSrcMap`: in a two-stage flow
with `--line-markers` they point back to the original source line, otherwise
to the input line fed to the assembler. For DWARF (ELF and Mach-O), the CU
`DW_AT_name` and the single `file_names` entry also follow the `%line` marker
that governs the first byte-producing `.text` statement, falling back to the
input path when no marker applies; markers naming several files still share
that one entry. CodeView keeps the input path. ELF address fields go through
relocations; Mach-O writes section-relative offsets with `nreloc=0`, uses
`DW_FORM_strp` for strings and emits no `__debug_aranges`; win symbol records
are `S_OBJNAME` / `S_COMPILE2` / `S_LABEL32`. These are all **semantic
cross-checks** (producers and absolute paths differ; byte-identical output to
NASM is not promised).

Limits: local variables and type DIEs and `.debug_frame` are out of scope;
`-f bin` reports `CL006`, as do `-E` / `--emit-asm` / `--dump-tokens`
(`--debug-info requires
an assembling mode`).

### 8.3.1 Unwind information (`.cfi_*`, ADR-0282)

Under `--syntax=nasm` with an ELF object format (`-f elf32`/`-f elf64`), the core
call-frame directives emit an ELF `.eh_frame` section:

| Directive | Meaning |
| --- | --- |
| `.cfi_startproc` / `.cfi_endproc` | Open / close a frame; each frame produces one FDE |
| `.cfi_def_cfa <reg>, <off>` | Define CFA = register + offset |
| `.cfi_def_cfa_register <reg>` | Change only the CFA register |
| `.cfi_def_cfa_offset <off>` | Change only the CFA offset |
| `.cfi_offset <reg>, <off>` | Record a saved register at `CFA + off` (multiple of the data alignment) |
| `.cfi_register <reg>, <reg>` | Record a register saved in another register |
| `.cfi_restore <reg>` | Restore a register to its CIE rule |
| `.cfi_remember_state` / `.cfi_restore_state` | Push / pop the rule set |

```sh
cat > f.asm <<'EOF'
bits 64
section .text
global _start
_start:
.cfi_startproc
push rbp
.cfi_def_cfa_offset 16
.cfi_offset rbp, -16
mov rbp, rsp
.cfi_def_cfa_register rbp
pop rbp
ret
.cfi_endproc
EOF
tatum --syntax nasm -f elf64 -o f.o f.asm
tatum-link -o app -e _start f.o
```

The section is alloc, read-only and 8-byte aligned; `tatum-link` merges the
`.eh_frame` inputs of all objects, deduplicates identical CIEs and rewrites the
FDE CIE pointers. Directives outside a frame, an unclosed frame at end of input,
a non-ELF format, unsupported `.cfi_*` names (`.cfi_lsda`, `.cfi_personality`,
…) and malformed operands report `AS301`. `.debug_frame`, `.eh_frame_hdr`,
personality and LSDA are not produced, and `.cfi_*` is rejected outside the NASM
dialect.

## 8.4 Listing

```bash
tatum --no-config -f bin -l out.lst -o out.bin in.asm
```

```text
; tatum listing for in.asm
; format bin
    1  0000                           bits 16
    2  7C00                           org 0x7C00
; section .text
    3  7C00                           section .text
    4  7C00  B8 34 12                 start: mov ax, 0x1234
    5  7C03  00 7C                    dw start

; symbols (1)
name              value  sec    line
start             7C00   .text  3

; xref (1)
symbol            refs
start             5:4 A

; stats (1 section)
name              size  stmts  insns   data
.text             0005      3      1      1
; total           0005      5      1      1
```

- Two header lines (file name, format) and a `; section <name>` marker when the
  section changes.
- Line numbers are right-aligned in 5 columns; the address column = base +
  concatenation offset + section offset, with width by the file's final bit
  width (`bits 16` 4 hex digits, `bits 64` 8).
- Machine code is uppercase hex with single spaces, at most 8 bytes per line
  with continuation; `res*` in `nobits` sections is left blank.
- The source column is normalized token text (`mov dx, msg`, `[bp+si]`).
- Blank lines and comments produce no records; macro expansions are recorded
  one by one with source positions. **To see real source line numbers and macro
  names, add `--line-markers` to the preprocessing step**:

  ```bash
  tatum --syntax=nasm --line-markers -o x.pp a.asm && tatum --no-preprocess -f bin -l x.lst -o x.bin x.pp
  ```

  With markers the header gains ` (source a.asm)` and line numbers refer to
  the **source file** (macro-body statements take the call-site line, the same
  criterion as `__LINE__`); statements in macro bodies and `%rep` show the full
  **expansion chain** after the source column: `; <- %m <- @2 <- %outer` reads
  "from `m`, in iteration 2 of `outer`", `%rep` uses `@<iteration>`, and chain
  depth is capped at 8 (longer chains end with `...`). Without markers, line
  numbers refer to the preprocessed `.pp` file — once macros expand in a
  two-stage flow, `.pp` line numbers no longer match the source.

- After the statements come the **symbol table** and **cross-reference**
  sections (ADR-0028): the symbol table is in definition order with `value`
  using the same algorithm and width as the address column; cross-references
  list only referenced symbols, each reference as **`line:column access flag`**
  (ADR-0062 / ADR-0065, column is the 1-based starting column of the identifier
  token), sorted by `(line, column)` — the same line twice gives two entries
  (`db msg - msg` → `4:8 A, 4:14 A`). Four access flags: `R` read, `W` write,
  `RW` read-modify-write (`add [msg], 1`), `A` address taken without memory
  access (`lea rax, [msg]`, `mov eax, msg`, `dq msg`, jump targets); `W` means
  "the instruction does not read this value". An empty table keeps one line
  `; symbols (0)` / `; xref (0)`.

- Finally the **statistics** section (ADR-0060): per section `size` (bytes) and
  `stmts`/`insns`/`data` (all "counts"), with a final `; total` line.
  `stmts` counts post-expansion statements and corresponds one-to-one with
  listing lines — subtracting `insns` and `data` leaves layout statements
  (`section`/`org`/`align`/`global`/`extern`/`type`/`res*`/`bits`/`cpu` and bare
  label lines). `align` counts as layout (it writes padding bytes but is not an
  instruction), and `nobits` and empty sections are listed too.

Limits: the expansion chain gives only names and `%rep` iteration numbers, not
each level's own call-site position (only the outermost line number) or the
total `%rep` count; cross-references inside macro bodies have a line but no
column (the column is in the expanded text and has no source meaning) —
`msg 5:8, 9` means "one reference outside a macro with a column, one inside
with only a line", sorted by source line number; cross-references do not
distinguish read/write (this language has no writable symbols).

## 8.5 Diagnostic dumps

`--emit-asm` renders statement IR as normalized text (one statement per line)
and `--dump-tokens` outputs the lexical token stream. Neither produces a
binary, and both are mutually exclusive with `-f elf64` and `-l`. Their purpose
is to show exactly what the assembler receives after macro expansion.

---

# Chapter 9 Diagnostics and limitations

## 9.1 Diagnostic format

```text
in.asm:4:9: error: undefined symbol 'msg'
```

`file:line:column: level: message`. Macro-expansion errors add an expansion
chain (as a note) pointing at the original source location rather than the
virtual expanded location.

An assembling run reports **multiple** errors: the lexical, execution and
assembly layers each continue within themselves without cascading across
layers, and the assembler continues collecting errors in both passes; one
failing statement produces one diagnostic. The default limit is 20;
`--max-errors <n>` changes it and `--max-errors 0` means unlimited; on reaching
the limit the tool adds `too many errors (limit N), stopping` and stops
collecting. The pure text-preprocessor `-E` path is not subject to this limit (it scans and reports
line by line).

**Suppression by code**: `warning` and `note` can be disabled by code or
prefix — `--suppress AS014`, `--suppress PP` (repeatable, comma-separated
values). The environment variable `TATUM_SUPPRESS` and the configuration key
`"suppress": [...]` are equivalent; the three sources form a **union**
(environment → configuration → command line, additive only, with no
`--unsuppress`). `error` **cannot be suppressed**: `--suppress PP071` reports
`error[CL017]` and exits 2 rather than silently doing nothing. Suppression
**drops in place** — neither output nor counted; to see the effective table,
inspect the `suppress` key of `--show-config actual` (ADR-0057).

**Visible but not counted**: with `--show-suppressed`, a summary is appended at
the end stating how many diagnostics were dropped and which codes:

```console
$ tatum --suppress PP072 --show-suppressed a.s -o a.bin
tatum: note[CL020]: suppressed 1 diagnostic: PP072 x1
```

Counts are broken down by **codes actually hit** (writing `--suppress PP` still
reports `PP071 x3, PP072 x12` rather than `PP x15`) in first-hit order; more
than 32 different codes end with `+N more codes`. This summary is **not
affected by suppression** (it is emitted even with `--suppress CL`), otherwise
the self-check would be disabled by the mechanism it checks. The exit code is
unchanged (ADR-0059).

**No per-file suppression**: `--suppress` applies to the whole run, and Tatum
compiles one file per run, so it is already "this file" granularity; for
different rules per file, invoke the tool separately with the appropriate
suppression arguments (ADR-0059 D1).

**Warning promotion (`-W/-w` family, ADR-0100)**: `warning` can be promoted to
`error` by code or two-character prefix; the level is rewritten before
counting, with code and text unchanged; promoted diagnostics count toward exit
code 1, are subject to `--max-errors`, and **produce no output file**:

```console
$ tatum --no-config -E -Werror warn.s
warn.s:1:1: error[PP072]: hello
```

`-Werror` / `-w+error` promote all warnings and `-Wno-error` / `-w-error`
cancels; `-Werror=<code\|prefix>` / `-w+error=<code\|prefix>` promote by spec
and `-Wno-error=<code\|prefix>` / `-w-error=<code\|prefix>` cancel that
spec's override. Exact codes take precedence over two-character prefixes and,
at the same level, later writes override earlier ones. `-Wno-<code\|prefix>` /
`-w-<code\|prefix>` are aliases of `--suppress` using the same three-source
union; **suppression runs before promotion**, so suppressed codes are never
promoted to errors. `note` is never promoted and `error` cannot be suppressed.
Specs use only Tatum's 11 two-character prefixes or five-digit codes (NASM's
`user` / `pp-*` semantic classes are not copied); pure-enable (`-WPP072`),
unregistered specs and specs pointing only at errors/notes report `CL023` and
exit 2. This family has short-option spellings only, **no configuration key**,
and does not accept `--disasm` (that combination reports `CL006`).

Common diagnostics (original text, for searching):

| Message fragment | Meaning |
| --- | --- |
| `operand size required for '<mn>'` | Missing width prefix on a memory operand |
| `size prefix requires a memory operand` | Width/`strict` prefix placed on a non-memory/non-immediate position |
| `value N out of range for db` | Data value out of range |
| `undefined symbol` | Symbol not defined |
| `duplicate symbol` | Same full name defined twice |
| `local label '.x' without preceding non-local label` | Local label before a normal label |
| `org must be the first assembly statement` | `org` in the wrong position |
| `requires 80186, which is not enabled by cpu '8086'` | `cpu` gating |
| `instruction '...' requires SSE4.1, which is not enabled by cpu '...'` | Feature gating |
| `branch target out of range` | rel8-only branch such as `loop`/`jcxz` out of range |
| `instruction '...' is not available in N-bit mode` | Form's mode gate blocked it (`les` in `bits 32`, `pusha` in `bits 64`) |
| `far pointer segment must be a constant` | Symbol on the segment side of a far pointer (offset side may use one) |
| `segment override must be written outside the brackets` | Segment override inside the brackets |
| `'global' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)` | `global`/`extern` in flat binary |
| `section attributes require an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)` | Section attributes in flat binary |
| `COFF (win64) has no 8-bit relocation` | 8/16-bit field with a symbol under win64 |
| `Mach-O (macho64) has no 32-bit absolute relocation` | `dd sym` / `mov eax, sym` / `[abs sym]` under macho64 |
| `format 'win64' requires bits 64` | Non-64-bit mode with `-f win64` |
| `format 'macho64' requires bits 64` | Non-64-bit mode with `-f macho64` |
| `format 'elf32' requires bits 32` | 32-bit format with `bits 16`/`bits 64` (same pattern for all three formats) |
| `elf32 has no 64-bit relocation` | `dq sym` in a 32-bit format (same pattern for win32/macho32) |
| `COFF (win32) has no 16-bit relocation` | `db`/`dw` referencing a symbol under win32 |
| `format 'omf' requires bits 16 or bits 32` | `-f omf` with `bits 64` (`AS283`) |
| `OMF (omf) has no N-bit relocation in N-bit mode; use 16-bit fields, 32-bit fields or near call/jmp` | 8/64-bit fields or unsupported symbol references under `-f omf` (`AS020`) |
| `'SEG' requires a 16-bit field` | `SEG` on `dd`/`dq` or a 32/64-bit immediate field under `-f omf` (`AS020`) |
| `SEG requires an absolute segment or 16-bit OMF output` | `SEG` on a relocatable symbol under `--syntax nasm` but not `-f omf` (`AS282`) |
| `group is only supported with --syntax nasm and -f omf` | `group` in another dialect or output format (`AS284`) |
| `group member 'x' is not a defined segment` | A `group` member that is not a previously seen section (`AS284`) |
| `--debug-info requires an object format (not bin)` | `-g` with `-f bin` or a non-assembling mode (`CL006`) |
| `invalid optimization level '...'` | Illegal `-O` value: non-numeric, negative, empty or `-Oz` (`CL022`) |
| `warning '...' is enabled by default; use -Wno-... to disable it` | `-W/-w` pure enable (`CL023`); illegal specs and specs pointing only at errors/notes use the same code |

## 9.2 Known limitations

**Mode-side gaps**:

- Symbols and relocations in far pointers are not implemented (far pointers
  must be constants).
- `bits 32` `moffs` still uses a form other than a 32-bit offset:
  `mov eax, [0x1234]` goes through ModRM absolute addressing (7 bytes) instead
  of `A1 id` (5 bytes), with identical semantics.
- `bits 32` far-pointer immediates have only `seg:off16`; `seg:off32` and the
  m16:32 form of `jmp`/`call far [mem]` are not implemented.
- `les`/`lds` far-pointer memory operands are registered at 16-bit width;
  writing `word` or omitting it is fine, and `dword` reports
  `operand size mismatch`.
- The only mnemonic in the 8086 inventory with no writable form is `esc`.

**Deliberate deviations** (not defects):

| Spelling | NASM | Tatum | Reason |
| --- | --- | --- | --- |
| `push word 0x1234` | Accepted | Error | Immediate width is decided by form and value range |
| `[es:bx]` | Accepted | Error in default dialect (accepted in nasm dialect) | Only one way to write a segment override |
| `es mov ax, [bx]` | Accepted | Error | No two ways for the same thing |
| `cs stosb` | Silently encodes `2E AA` | Error | ES cannot be overridden; the prefix is ignored by hardware |
| `cs` on its own line | Emits a bare prefix byte | Error | Prefix words do not span lines |
| `loop` beyond rel8 | Silently truncates | Error | Truncation is a silent mis-encoding |
| `smsw ax` | Omits `0x66` | Emits `0x66` | Bytes must express the width written in source |
| `sldt rax` | Drops REX.W | Keeps REX.W | Same |

## 9.3 NASM difference quick reference

| Topic | NASM | Tatum |
| --- | --- | --- |
| Comments | `;` | `//` and `/* */`; `;` is a statement separator |
| Constants | `equ` | `#const` |
| Macros | `%macro`/`%endmacro` | `#macro NAME() { }` |
| Conditionals | `%if`/`%endif` | `#if () { }` (both prefix and block differ) |
| Repetition | `%rep`/`%endrep` | `#repeat (n) { }` |
| `DUP` | `db 4 dup(0)` | `resb 4` (or `#repeat`) |
| `$` padding | `times 510-($-$$) db 0` | Also supported (`times` + `$`/`$$`, ADR-0073); the count of `resb` must still be constant |
| Sections | `section .text` | Same spelling and meaning (`segment` is not an alias) |
| `org` position | May follow code (back-computed) | Must be the first assembly statement |
| `short`/`near` hints | Supported | Unsupported (automatic relaxation) |
| Segment overrides | `cs:[bx]`, `es mov`, prefix on its own line | Default dialect only `es:[bx]` (nasm dialect also accepts `[es:bx]`), or a prefix word for implicit access |
| Abbreviated memory sizes | May be omitted | Must write `byte`/`word`/`dword`/`qword` |
| 8086 short encodings | Also selected in 64-bit mode | Only in `bits 16` (64-bit bytes unchanged) |

---

# Chapter 10 Text-preprocessed dialects: nasm, masm, asm86

## 10.1 When to use them

Under `--syntax=nasm` the `%` text preprocessor runs in one command before
assembly (or alone with `-E`); `--syntax=masm` and `--syntax=asm86` run the
MASM text preprocessor (`MACRO`/`REPT`/`IF`/`INCLUDE`) the same way. The
default `--syntax=tatum` has no text preprocessor. The `%` preprocessor does
only text substitution and generation; it does not understand assembly
statements: its output is text, and no machine code is produced unless it is
assembled by the same command or fed back with `--no-preprocess`.

- Generating configuration/table/code text for other tools (`--syntax=nasm -E`);
- Processing legacy `%` or MASM macro scripts.

Use `--syntax=nasm` for `%`-macro source (or `--syntax=masm`/`asm86` for those
dialects); use `-E` for expanded text only and `--no-preprocess` to assemble
already-expanded text. Saving a `%`-macro source under the default `tatum`
dialect reports `AS165` at the first `%define` (the message points at `#`
directives or `--syntax=nasm`), while a `#macro` under `--syntax=nasm` reports
`LX004` — the wrong-dialect symptoms.

## 10.2 Minimal example

```text
%define WIDTH 8
db WIDTH
%assign n 1
db n
%rep 3
db 0xAA
%endrep
```

Output (text):

```text
db 8
db 1
db 0xAA
db 0xAA
db 0xAA
```

```text
%macro pair 2
    %1 %2
%endmacro
pair mov, eax
%if 1
db 1
%endif
```

Output:

```text
    mov eax
db 1
```

## 10.3 Directive overview

**Single-line macros**

| Directive | Purpose |
| --- | --- |
| `%define` / `%idefine` | Define a single-line macro (`i` version is case-insensitive) |
| `%xdefine` / `%ixdefine` | Expand at definition time and save the result |
| `%assign` / `%iassign` | Define a numeric single-line macro |
| `%undef` | Delete a single-line macro |
| `%unmacro` | Delete a multi-line macro |
| `%+` | Token concatenation |
| `%?` / `%??` / `%00` | Built-in tokens for macro name, argument count, etc. |

**Strings and tokens**

`%defstr` (number to string), `%deftok` (string to token), `%strcat`,
`%strlen`, `%substr` and `%str`.

**Multi-line macros**

| Directive | Purpose |
| --- | --- |
| `%macro` / `%imacro` / `%rmacro` / `%irmacro` | Define a multi-line macro (including recursive versions) |
| `%endmacro` | End a multi-line macro definition |
| `%rotate` | Rotate arguments |
| `%exitmacro` | Exit early from within a macro |
| `%local` | Local labels inside a macro |
| `%%label` | A label spelling unique to each expansion |

**Loops and conditionals**

| Directive | Purpose |
| --- | --- |
| `%rep` / `%endrep` / `%exitrep` | Repeat block |
| `%if` / `%elif` / `%else` / `%endif` | Conditional block |
| `%ifdef` / `%ifndef` / `%ifmacro` / `%ifnmacro` | Test existence |
| `%ifidn` / `%ifidni` / `%ifnidn` / `%ifnidni` | Test token identity |
| `%ifempty` / `%ifnempty` | Test emptiness |
| `%ifnum` / `%ifnnum`, `%ifstr` / `%ifnstr`, `%iftoken` / `%ifntoken` | Test type |
| `%ifenv` / `%ifnenv`, `%ifctx` / `%ifnctx` | Test environment variables and context |

`%elif` has a corresponding `%elifxxx` form for each `%ifxxx` above.

**Files and context**

| Directive | Purpose |
| --- | --- |
| `%include` | Include a file (`-I` appends search directories) |
| `%pathsearch` | Search for a file and define a macro |
| `%depend` | Record a dependency (used with `-M`) |
| `%push` / `%pop` | Context stack |
| `%error` / `%warning` / `%fatal` | User diagnostics |
| `%dnl` | Discard the rest of this line |

**Predefined macros**: `__FILE__`, `__LINE__` and `__COUNTER__`.

For full semantics see [`macro-system.md`](./macro-system.md), and for
per-directive syntax and boundaries see [`keywords.md`](./keywords.md).

---

# Chapter 11 Companion tools

## 11.1 BIOS porter

`tools/bios-port/masm2tatum.py` translates the IBM 5150 MASM source
`temp/PCBIOS.ASM` into native tatum source to validate 8086 capability
coverage.

```bash
python tools/bios-port/masm2tatum.py temp/PCBIOS.ASM -o temp/pcbios.asm
```

It performs three kinds of rewriting: segment fields → absolute offsets
(`word [0x42]`), segment overrides → the outside-the-brackets form, and
`XLAT CS:table` → `cs xlatb`.

## 11.2 ROM verification

`tools/bios-port/verify_rom.py` compares the output byte by byte with the
original ROM and reports semantic, encoding, structural and length
differences; `tools/bios-port/cmp_rom.py` gives a per-instruction comparison
table.

## 11.3 External cross-checks

| Tool | Purpose |
| --- | --- |
| `tests/compare_nasm/nasm_diff.py` | 8086 cross-check matrix, comparing bytes case by case with NASM |
| `tests/compare_nasm/iced_check.py` | Disassembles Tatum output with iced-x86 and checks "length sum", "mnemonic" and "registers not downgraded" |

Both SKIP (exit 77) when dependencies are missing and do not block other
tests.

## 11.4 Linking executables (tatum-link)

`tatum-link` dispatches by the magic and bit width of the input object files:
COFF AMD64/I386 → Windows PE32+/PE32 (ADR-0219 / ADR-0222), ELF64/ELF32 ET_REL
→ Linux x86-64/x86 ET_EXEC (ADR-0220 / ADR-0222), Mach-O 64/32 MH_OBJECT →
macOS MH_EXECUTE (ADR-0221 / ADR-0222). All forms produce fixed-base programs
with no CRT; one link may not mix the three formats (`LK013`) nor mix 32-bit
and 64-bit objects (`LK023`).

```sh
# PE32+: undefined symbols resolved from the export table of a DLL given with -l, generating IAT and FF 25 stubs
tatum -f win64 -o app.obj app.asm
tatum-link -o app.exe -e start -l kernel32 app.obj

# PE32: same flow, 4-byte IAT slots and FF 25 absolute-address stubs
tatum -f win32 -o app32.obj app32.asm
tatum-link -o app32.exe -e start -l kernel32 app32.obj

# ELF64 static: no -l, output has no interpreter and no .dynamic
tatum -f elf64 -o app.o app.asm
tatum-link -o app -e _start app.o

# ELF32 static: default base 0x08048000, no interpreter
tatum -f elf32 -o app32.o app32.asm
tatum-link -o app32 -e _start app32.o

# ELF64 dynamic: function imports resolved from glibc's .dynsym, generating .plt/.got.plt/.rela.plt
tatum-link -o app -e _start -l c app.o
./app

# ELF32 dynamic: .rel.plt + DT_PLTREL=DT_REL, default interpreter /lib/ld-linux.so.2
tatum-link -o app32 -e _start -l c app32.o
./app32

# Mach-O 64 static: exits via direct syscall, output carries an ad-hoc signature
tatum -f macho64 -o app.o app.asm
tatum-link -o app -e _start app.o
./app

# Mach-O 32 static: same structure; modern macOS does not run i386, used only for structural verification
tatum -f macho32 -o app32.o app32.asm
tatum-link -o app32 -e _start app32.o

# Mach-O 64 dynamic: function imports resolved from /usr/lib/libSystem.B.dylib
# (on macOS 11+ where the dylib is not on disk, from the SDK libSystem.B.tbd stub)
tatum-link -o app -e _start -l system app.o
./app
```

| Option | Description |
| --- | --- |
| `-o <file>` | Output executable (required) |
| `-e <symbol>` | Entry symbol (required) |
| `-l <name>` | PE: import DLL; ELF: shared library name; Mach-O: dylib name. Repeatable |
| `-L <dir>` | Library search directory, repeatable |
| `--subsystem <name>` | PE subsystem: `console` (default, 3), `windows` (2), `efi_application` (10), `efi_boot_service_driver` (11), `efi_runtime_driver` (12); unknown names and ELF/Mach-O/OMF report `LK009` |
| `--image-base <addr>` | Image base; 64-bit defaults PE `0x140000000`, ELF `0x400000`, Mach-O `0x100000000`; 32-bit defaults PE `0x400000`, ELF `0x08048000`, Mach-O `0x1000`; an ELF image whose base plus image size exceeds the width reports `LK008` |
| `--lma-base <addr>` | ELF static only: physical load address of `PT_LOAD` segments (`p_paddr = addr + segment offset`), `p_vaddr` unchanged; reports `LK009` for non-ELF output or with `-l`, `LK008` on overflow |
| `--dynamic-linker <path>` | ELF interpreter, 64-bit default `/lib64/ld-linux-x86-64.so.2`, 32-bit default `/lib/ld-linux.so.2`; reports `LK009` for Mach-O |
| `-T`, `--script <file>` | Declarative linker script subset (`ENTRY`, `SECTIONS`, per-section VMA/LMA, `AT`, `ALIGN`, expressions); static ELF64/ELF32 or ELF/COFF `--oformat=binary` only |
| `--keep-section <name>` | Keep a named input section under its real name and synthesize `__start_<stem>`/`__stop_<stem>` boundary symbols; repeatable |
| `-shared` | PE32/PE32+: DLL with `IMAGE_FILE_DLL` and `.edata` exports (implies `--reloc`); ELF64: `ET_DYN` shared object with exported `.dynsym` |
| `-pie` | ELF64 only: `ET_DYN` position-independent executable, `-e` required |
| `--reloc` | PE only: `.reloc` base relocation table (ASLR) and clear `IMAGE_FILE_RELOCS_STRIPPED` |
| `--export <name>` | Export a symbol; repeatable; PE DLL or ELF64 `-shared` (ELF exports all global/weak definitions when omitted) |
| `--def <file>` | PE DLL exports from an MSVC `.def` subset (`LIBRARY`, `EXPORTS`, `name[=internal][ @ordinal][ DATA]`) with `-shared` |
| `--soname <name>` | ELF64 `-shared`/`-pie` only: `DT_SONAME` (defaults to the output basename for `-shared`) |
| `-g`, `--emit-symtab` | Debug passthrough: `.symtab`/`.strtab` + `.debug_*` for static ELF64/ELF32, `.debug$S`/`.debug$T` for static PE32+/PE32; native `LC_SYMTAB`/`LC_DYSYMTAB` symbol table (defined + `N_UNDF` import entries) for static and dynamic (`-l`) Mach-O; rejected for dynamic ELF/PE links, OMF, KEX and binary output (`LK009`) |

ELF shared-library search order: `-L` directories → `/lib64` → `/usr/lib64` →
`/lib` → `/usr/lib` for 64-bit, or `/lib/i386-linux-gnu` →
`/usr/lib/i386-linux-gnu` → `/lib32` → `/usr/lib32` → `/lib` →
`/usr/lib` for 32-bit; candidate names include `lib<name>.so` and
`.so.6`/`.so.1` variants, filtered by target ELF class with
non-ELF files (such as linker scripts) skipped. Dynamic linking uses eager
binding; functions and GOT-only ELF64 data imports are supported, while direct
data references and TLS symbols report `LK017`, and GOT-family relocations report
`LK016`.

Mach-O dylib search: `-l system` (or `System`/`libSystem`) resolves to
`/usr/lib/libSystem.B.dylib`; if that path is not a file on disk (macOS 11+),
`tatum-link` falls back to `libSystem.B.tbd` under `$SDKROOT/usr/lib`, the
Command Line Tools/Xcode SDKs, or a `-L` directory, and reads exports from that
TAPI text stub (the recorded load name stays `/usr/lib/libSystem.B.dylib`). Other
names search `-L` first, then `/usr/lib`, `/usr/local/lib` and
`/System/Library/Frameworks`. Dynamic linking uses eager binding; functions and
`OBJECT` data exports are supported (`__got` pointer slot, no `__stubs`), while
TLS symbols report `LK017`; both forms write
`LC_LOAD_DYLINKER`, `LC_MAIN`, `LC_BUILD_VERSION`, an empty
`LC_DYLD_INFO_ONLY`/`LC_DYSYMTAB`/`LC_SYMTAB` set and an ad-hoc signature (a
static image also records `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib` so macOS
`dyld` accepts `LC_MAIN`).

Data imports and local-exec TLS: PE `__imp_<name>` resolves to the IAT slot VA
without a `.text` thunk; ELF64 imports an `OBJECT` symbol only when every
reference is `GOTPCREL` (zeroed `.got` slot + `R_X86_64_GLOB_DAT` in `.rela.dyn`);
Mach-O imports `OBJECT` exports through `__got`. ELF64 local-exec TLS uses
`.tdata`/`.tbss` (marked `SHF_TLS`/`STT_TLS`) and `expr wrt ..tpoff`
(`R_X86_64_TPOFF32`), emitting `PT_TLS`; `-shared`/`-pie` rejects it with
`LK035`. `tatum-ar` also packs Mach-O 64/32 objects into Darwin/BSD archives
(`__.SYMDEF SORTED` index, `#1/<len>` long names), and `tatum-nm` lists ELF,
COFF, Mach-O and OMF objects plus their archives, dispatching by content magic.

Exit codes: `0` success, `1` link error, `2` usage error; diagnostics use the
`LK` prefix and go to stderr. CRT, copy
relocations, symbol versions, lazy binding and 16-bit are unsupported; `-g`
passes debug info through for static ELF64/ELF32 and PE32+/PE32 and ELF
`.eh_frame` from `.cfi_*` is merged (Mach-O `-g` is rejected with `LK009`);
PE ASLR
(`--reloc`), PE DLL exports (`-shared`, `--export`, `--def`) and ELF64
`-shared`/`-pie` are supported as described in the option table (no
`DT_HASH`/`DT_GNU_HASH`, no version scripts; unsupported relocations report
`LK035`, bad export definitions `LK034`); Mach-O lazy binding, `chained fixups`
and arm64 belong to later phases in ADR-0219 D5. 32-bit Mach-O is structural
verification only — modern macOS provides no i386 runtime.

---

# Appendix A Keyword and macro inventory

## A.1 lang meta-statements (16)

| Meta-statement | Class |
| --- | --- |
| `#const` | Definition |
| `#var` | Definition |
| `#expr` | Definition |
| `#macro` | Definition |
| `#local` | Definition |
| `#ident` / `#sym` | Identifier synthesis |
| `#if` / `#elseif` / `#else` | Conditional |
| `#while` / `#repeat` / `#for` | Loop |
| `#break` / `#continue` / `#return` | Jump |

Built-in queries: `defined(name)` and `is_macro(name)`. `#for` header keywords:
`in` and `step`.

## A.2 lang directives

| Directive | Purpose |
| --- | --- |
| `db` / `dw` / `dd` / `dq` | Integer data, 1/2/4/8 bytes |
| `float` / `double` | IEEE-754 data, 4/8 bytes |
| `resb` / `resw` / `resd` / `resq` | Reserved space |
| `align` | Alignment within a section (optional fill byte) |
| `org` | Start address (must be the first assembly statement) |
| `section` | Switch section / declare section attributes |
| `bits` | Bit width 16 / 64 |
| `cpu` | Capability ceiling |
| `global` / `extern` | Symbol binding (object formats only) |
| `type` | Symbol type: `function` / `object` (object formats only) |

## A.3 Modifiers and prefix words

| Token | Position | Purpose |
| --- | --- | --- |
| `byte` `word` `dword` `qword` `tword` | Before a memory operand | Explicit width |
| `strict byte\|word\|dword\|qword` | Before an immediate | Force immediate encoding width |
| `far` | Before a memory operand / `<seg>:<off>` | Far pointer |
| `rel` / `abs` | Inside brackets | RIP-relative / explicit absolute |
| `rep` `repe` `repz` `repne` `repnz` `lock` | Statement head | Prefix words |
| `es` `cs` `ss` `ds` | Outside brackets (also inside for nasm) or statement head | Segment override / segment prefix word |

## A.4 Reserved register names

`al cl dl bl ah ch dh bh spl bpl sil dil`, `ax cx dx bx sp bp si di`,
`eax ecx edx ebx esp ebp esi edi`, `rax rcx rdx rbx rsp rbp rsi rdi`,
`r8`–`r15` (including `b`/`w`/`d` suffixes), `es cs ss ds`, `xmm0`–`xmm15`,
`ymm0`–`ymm15`, `zmm0`–`zmm31`, `k0`–`k7`, `st`/`st(0)`–`st(7)`.

## A.5 Keywords currently **unsupported**

| Spelling | Status |
| --- | --- |
| `segment` / `ends` / `assume` / `group` | Absent (`segment .text` is parsed as a local label) |
| `.code` / `.data` / `.model` (MASM simplified segments) | Absent (leading `.` triggers a "dot-start" syntax error) |
| `end` / `equ` / `dup` / `offset` / `ptr` / `short` / `near` | Absent |
| `include` (native tatum) | Absent |

## A.6 preproc directives

See the four tables in §10.3; the full keyword set is also in
[`keywords.md`](./keywords.md).

---

# Appendix B Example index

| Topic | Location |
| --- | --- |
| Minimal program, boot sector | 1.2, 1.3 |
| Statement separation, comments, continuation | 3.1, 3.2, 3.3 |
| Literals | 3.5 |
| Constants, variables, parameterized functions | 4.2, 4.3, 4.4 |
| Macros, parameter classes, defaults, variadics | 4.5 |
| `#local` collision avoidance | 4.6 |
| Conditionals, three loops, jumps | 4.7, 4.8, 4.9 |
| Hygiene and resolution timing | 4.10 |
| Labels, data, floating point, `resb`, `align` | 5.1–5.5 |
| `org` / `section` / `bits` / `cpu` / `global` | 5.6–5.10 |
| Forward references and `$` | 5.11 |
| Memory addressing (64/16-bit) | 6.2 |
| Width prefixes, `strict` | 6.3, 6.4 |
| Branch relaxation | 6.5 |
| Prefix words, segment overrides, segment prefix words | 6.6 |
| Far pointers, near-indirect | 6.7 |
| Decorators, VSIB | 6.8, 6.9 |
| Output formats, debug information and listings | 8.1–8.5 |
| Text-preprocessed dialects (`--syntax=nasm\|masm\|asm86`) | 10.2 |
