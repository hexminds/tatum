---
title: Assembly — instructions, operands, prefixes, output formats
doc_id: LEARN-ASSEMBLY
version: 0.1
status: Draft
owner: funnyddq
last_reviewed: 2026-12-22
category: guide
source_of_truth: false
---

# 4. Assembly — instructions, operands, formats

> Goal: go from mnemonics to exact bytes, control every addressing mode and prefix, and pick the right output format. This is the layer that turns normalized statements into machine code.

## 4.0 Where assembly sits

`tatum`'s pipeline is `preproc` (text) → `lang` (statements + `#` macros) → assembler (encoding). By module 4 you already know how to feed it; this module is about the encoding decisions the assembler makes and how to steer them.

## 4.1 Operands and addressing

The three operand kinds are register, immediate, and memory. Memory operands support base/index/scale/displacement:

```asm
bits 64
mov rax, [rbx + rcx*4 + 8]   ; base rbx, index rcx, scale 4, disp 8
```

```text
48 8B 44 8B 08                ; REX.W + mov r64, r/m64 with SIB (scale 4)
```

Use `-l -` to confirm any encoding decision without a hex dump:

```bash
printf 'bits 64\nmov rax, [rbx + rcx*4 + 8]\n' | tatum --no-config -f bin -l - -o /dev/null -
```

## 4.2 Data and space directives

```asm
section .data
b: db 1, 2, 3                 ; bytes
w: dw 0x1234                  ; word
d: dd 0x12345678              ; dword
q: dq 0x1122334455667788      ; qword
z: resb 4                     ; reserve 4 zero bytes
t: times 5 db 0xAA            ; repeat 5 times
```

```text
01 02 03 | 34 12 | 78 56 34 12 | 88 77 66 55 44 33 22 11 | 00 00 00 00 | AA AA AA AA AA
```

Everything is little-endian; `times n <op>` repeats a data or space operation; `resb`/`resw`/`resd`/`resq` reserve uninitialized space (zero-filled in flat output).

## 4.3 Prefixes: LOCK and REP

```asm
bits 64
lock add dword [rax], 1        ; F0 83 00 01
rep movsb                      ; F3 A4
```

`lock` locks the bus for a read-modify-write on a memory operand; `rep`/`repe`/`repne` repeat the following string instruction (here `movsb`). These are legacy prefixes — one byte before the opcode.

## 4.4 SIMD: VEX and EVEX

```asm
bits 64
vaddps ymm0, ymm1, ymm2              ; C5 F4 58 C2  (VEX)
vaddps zmm0 {k1} {z}, zmm1, zmm2     ; 62 F1 74 C9 58 C2  (EVEX)
```

VEX (2–3 bytes) encodes AVX 256-bit ops; EVEX (4 bytes) adds 512-bit ZMM, opmask registers `{k1}`, and zeroing `{z}`. The assembler selects the encoding automatically; you just pick the register width and mask syntax.

## 4.5 Immediates and `strict`

`add rax, 5` picks the *shortest* encoding — a sign-extended imm8 (`48 83 C0 05`). To force the full width, place `strict byte|word|dword|qword` **before the immediate**:

```asm
bits 64
add rax, 5                ; 48 83 C0 05          (imm8 sign-extended)
add rax, strict dword 5   ; 48 05 05 00 00 00    (imm32)
```

`strict` is allowed only on immediates, and only where a matching-width form exists.

## 4.6 RIP-relative vs absolute memory

Under `bits 64` the default memory model in the tatum dialect uses explicit `[rel …]`/`[abs …]`:

```asm
bits 64
mov rax, [rel myvar]        ; 48 8B 05 <disp32>   RIP-relative
mov rbx, [abs 0x4000]       ; 48 8B 1C 25 00 40 00 00   absolute via SIB
myvar: dq 0
```

`[rel expr]` requests RIP-relative (PC-relative) addressing; `[abs expr]` requests an explicit absolute `disp32`. The NASM dialect additionally supports `default rel` to make all bare memory references RIP-relative.

## 4.7 `bits` and the 16/32/64 width

```asm
bits 32
mov eax, 1
int 0x80
```

```text
B8 01 00 00 00 CD 80
```

`bits` may switch mid-file; each instruction encodes at the width in effect. `cpu` (e.g. `cpu 8086`, `cpu '386'`, `cpu x86-64`, `cpu all`) gates the allowed instruction set.

## 4.8 Output formats

`-f` selects among eight formats (see module 1 §1.3). The important practical rules:

- `bin` (default) is a flat image — used for boot sectors, ROMs, and this course's byte-level examples.
- `elf64`/`win64`/`macho64` produce a *linkable relocatable object* (`ET_REL`, COFF AMD64, Mach-O x86-64) and require `bits 64`.
- `elf32`/`win32`/`macho32` are the 32-bit counterparts, requiring `bits 32`.
- `omf` produces an OMF object and accepts `bits 16` or `bits 32`.

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f elf64 - -o out.o   # relocatable object
```

Add `-g` to emit debug info (DWARF for elf/macho, CodeView for win).

## 4.9 Dialects with `--syntax`

`--syntax <tatum|nasm|asm86|masm>` switches the lexer/syntax dialect (default `tatum`). The practical differences:

| Dialect | What it adds |
| --- | --- |
| `tatum` | Native syntax: `#const` for constants, explicit `[rel …]`/`[abs …]` |
| `nasm` | NASM 3.02 lexing plus `equ`, `section align=`, bare-memory width, `default rel` |
| `asm86`/`masm` | Intel ASM86/MASM subsets, `ptr`-style width (`qword ptr [rbx]`) |

```bash
printf 'COUNT equ 3\ndb COUNT\n' | tatum --no-config --syntax nasm -f bin - -o c.bin
printf 'bits 64\nmov rax, qword ptr [rbx]\n' | tatum --no-config --syntax masm -f bin - -o p.bin
```

Note: NASM keywords `end`/`dup`/`offset`/`short`/`near` are **absent** even in the `nasm` dialect; `equ` is the NASM-dialect spelling of a constant (use `#const` in the default dialect). `asm86`/`masm` add `--compat none|asm86|asm86-v2` and ROM options `--rom-size`/`--rom-fill`/`--rom-checksum` for flat ROM images.

## 4.10 Experiments

1. Assemble `add rax, 5` with and without `strict dword`, and compare the byte counts.
2. Emit `mov rax, [rbx+rcx*8]` and decode the SIB byte by hand against the Intel encoding table.
3. Take the §4.2 data block and re-emit it as `-f elf64`, then inspect the section with `tatum-link` (module 5).
4. Build a 512-byte flat binary with `times`/`resb` and a `0xAA55` trailer (the classic boot-sector shape).
5. Switch `--syntax` between `tatum` and `masm` for the same memory load and confirm the bytes match.

Authoritative detail: [`guide-user-manual.md`](../guide-user-manual.md) §5–§8 and [`keywords.md`](../keywords.md).

Next: [05-toolchain.md](05-toolchain.md) — `tatum-dbg`, `tatum-link`, `tatum-ar`.