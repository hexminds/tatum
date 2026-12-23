---
title: Foundations — tools, dialects, formats, first bytes
doc_id: LEARN-FOUNDATIONS
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# 1. Foundations

> Goal: be able to answer "which tool do I use, which dialect, which format", and assemble a one-instruction program down to its bytes. All commands are run against the release binaries built in [`operations.md`](../operations.md) §2.

## 1.1 The four tools

tatum is not one program but four, each with one job:

| Tool | Job | When to use it |
| --- | --- | --- |
| `tatum` | Assembler: source → object/raw image | Compile a complete source file (or read stdin) |
| `tatum-dbg` | Interactive assembly front end: assemble/dump/disassemble/**execute** a session | Probe one instruction's bytes, or single-step a 16/32/64-bit integer routine |
| `tatum-link` | Linker: objects → executable/flat image | Join object files, resolve symbols, produce a runnable file |
| `tatum-ar` | Archive tool: create/list/extract object libraries | Bundle objects into a `.lib`/`.a` static library |

Everything else in this course is just these four tools used well.

## 1.2 The four dialects

`tatum` has four *dialects* selected by `--syntax`; each dialect binds one macro/expansion stage (ADR-0260; the default is `tatum`):

| `--syntax` | What it accepts | Macro / expansion stage |
| --- | --- | --- |
| `tatum` | `#` native meta-statements plus already-expanded assembly | Hygienic `#` directives in the executor |
| `nasm` | NASM-compatible assembly with `%` directives | `%` text preprocessor, then in-memory assembly |
| `masm` | MASM-compatible dialect with `MACRO`/`REPT`/`IF` | MASM text preprocessor, then in-memory assembly |
| `asm86` | Frozen ASM86/PCBIOS subset (`SEGMENT AT`, `PROC`, ...) | MASM text preprocessor, then in-memory assembly |

The important mental model: **`%` macros and `#` macros are two separate systems, and `--syntax` chooses which one you get.** `tatum` is an assembler with its own structured `#` macro language; `nasm` is the `%` text macro expander chained to the assembler in one command (or `-E` alone); `masm`/`asm86` use the MASM text preprocessor. The removed frontend flags (`--frontend`, `-a`, `--assemble`) report `CL011` (exit 2).

- `-E` stops after the dialect's macro stage and prints the expanded text — your best tool for learning either macro system, used heavily in modules 2 and 3.
- `--no-preprocess` assembles pre-expanded text directly (`nasm`/`masm`/`asm86`).
- `--emit-asm` (assembling modes) dumps the statement IR as normalized assembly instead of assembling — useful to see what `tatum` produced.

## 1.3 Output formats

`-f` / `--format` chooses the output. There are eight:

| Format | Produces | Bit width required |
| --- | --- | --- |
| `bin` | Flat raw image (default) | any |
| `elf64` | ELF64 `ET_REL` object | 64 |
| `win64` | COFF AMD64 object | 64 |
| `macho64` | Mach-O x86-64 object | 64 |
| `elf32` | ELF32 i386 object | 32 |
| `win32` | COFF i386 object | 32 |
| `macho32` | Mach-O i386 object | 32 |
| `omf` | OMF object | 16 or 32 |

Without `-o`, output is named `<input-stem><ext>` in the current directory — `.bin` for `bin`, `.o` for elf/macho, `.obj` for win. Reading from standard input (`-`) **requires** an explicit `-o` (except `-E`, which writes to stdout).

## 1.4 Your first program

Assemble one instruction and look at the bytes:

```asm
bits 64
mov eax, 60
```

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f bin - -o first.bin
```

`mov eax, 60` assembles to `B8 3C 00 00 00` — opcode `B8` (`mov r32, imm32`), then `60` as a little-endian 32-bit immediate. `first.bin` is 5 bytes.

Note the default code width is **`bits 64`** for `tatum` (unlike `tatum-dbg`, which defaults to `bits 16`). Watch the `66h` operand-size prefix appear when you ask for a 16-bit operand under `bits 64`:

```asm
bits 64
mov ax, 0x1234
```

This emits `66 B8 34 12`. If you want no prefix, switch to `bits 16` first.

## 1.5 Reading stdin, files, and `-o`

```bash
# from a file, default output name
printf 'bits 64\nmov eax, 60\n' > first.asm
tatum --no-config -f bin first.asm        # writes first.bin

# explicit -o
tatum --no-config -f bin -o out.bin first.asm

# stdin (needs -o)
printf 'bits 64\nret\n' | tatum --no-config -f bin - -o ret.bin
```

## 1.6 The listing

`-l` writes a source listing (addresses and bytes alongside source). `-l -` prints it to stdout:

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f bin -l - -o /dev/null -
```

```text
    1  00000000                           bits 64
; section .text
    2  00000000  B8 3C 00 00 00           mov eax, 60

; symbols (0)
; xref (0)
```

The listing is your way to see what the assembler decided, line by line, without a hex dump.

## 1.7 `bits`, `org`, `section`, `cpu`

These state directives set the code width, origin, current section, and CPU restriction (none of them emit bytes):

```asm
bits 32          ; subsequent instructions encode at 32-bit width
org 0x100        ; set the base origin (used by flat bin and $)
section .text    ; place the following into .text
section .data    ; a writable data section
cpu 8086         ; restrict to 8086 instructions; cpu all lifts it
```

- `bits` may switch multiple times in one file; each statement encodes at the width in effect.
- `org` sets the origin base; `$` (current position) is `org + section offset + offset in section`.
- `section` names a section and may carry attributes, e.g. `section .data (progbits, write, align=16)`.
- `cpu` gates the instruction set (`cpu '386'`, `cpu x86-64`, `cpu all`); an instruction outside the restriction is an error.

Authoritative detail: [`syntax-v0.1.md`](../syntax-v0.1.md) §9.3 and [`guide-user-manual.md`](../guide-user-manual.md) §2/§4.

## 1.8 Experiments

1. Assemble `mov eax, 60` under `bits 64`, `bits 32`, and `bits 16` (add `bits 16` and use `mov ax, 60`). Compare the byte lengths and whether `66h` appears.
2. Use `-l -` to confirm the address column moves when you add an `org 0x100`.
3. Run `tatum --help` and `tatum-dbg --version` and identify each tool's defaults (bits, org).
4. Try `-f elf64` on a 16-bit program and read the diagnostic that tells you bits 64 is required.

Next: [02-lang-macros.md](02-lang-macros.md) — the `#`-directive macro system.