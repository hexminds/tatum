---
title: The toolchain — tatum-dbg, tatum-link, tatum-ar
doc_id: LEARN-TOOLCHAIN
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-30
category: guide
source_of_truth: false
---

# 5. The toolchain: `tatum-dbg`, `tatum-link`, `tatum-ar`

> Goal: close the loop — probe instructions interactively, turn objects into executables, and manage object archives. This is where the four tools stop being separate and become a workflow.

## 5.1 `tatum-dbg` — interactive assembly and offline execution

`tatum-dbg` is the interactive front end: enter assembly mode, type statements, and each line immediately echoes `address bytes source`. It also runs an **offline interpreted execution engine** (ADR-0112) for a 16/32/64-bit integer subset.

Startup (defaults `bits 16`, `org 0x100`, DOS DEBUG style):

```sh
tatum-dbg               # bits 16, org 0x100
tatum-dbg -b 64         # 64-bit
tatum-dbg -b 32 --org 0x400
```

Commands are typed at the prompt **or piped in** for scripts. A piped session looks like this:

```sh
printf 'a\nmov ax, 0x1234\nint 0x21\n\nd 100 4\nu 100 2\nq\n' | tatum-dbg
```

```text
tatum-dbg 0.1.0 (bits 16, org 0x100)
0100  B8 34 12                 mov ax, 0x1234
0103  CD 21                    int 0x21
0100  B8 34 12 CD                                      .4..
0100  B8 34 12                 mov ax, 0x1234
0103  CD 21                    int 0x21
```

The core commands:

| Command | Meaning |
| --- | --- |
| `A` | Enter assembly mode (blank line returns to command mode) |
| `D [addr [len]]` | Hex dump (16 bytes/line + ASCII) |
| `U [addr [n]]` | Disassemble |
| `W [file]` | Write the flat image (`tatum-dbg.bin` by default) |
| `O [addr]` / `B [16\|32\|64]` | Set/echo origin / bit width |
| `R [reg[=val]]` | Show or read/write a register |
| `T [n]` | Single-step 1–1000 instructions, printing the executed instruction + register summary |
| `G [addr [bp...]]` | Run until `HLT` or a breakpoint |
| `E addr byte...` | Write execution memory |
| `P` / `C` / `M` | Persistent breakpoints / conditional breakpoints / write watchpoints |
| `F [flag[=0\|1]]` | List or set/clear the 9 flags |
| `Q` / `?` | Quit / command table |

Execution is an *offline* interpreter — no real CPU, no OS calls. The 16-bit integer subset is complete; 32/64-bit add REX.W, R8–R15, SIB/disp32 and width-correct stack. Vectors, system I/O and JIT are outside the authorization (they report `DB012`).

```sh
printf 'a\nmov ax, 0x1234\n\nr ax=1234\nt\nq\n' | tatum-dbg
```

```text
AX=1234
0100  B8 34 12                 mov ax, 0x1234
AX=1234 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0103 FLAGS=0000
```

A failing assembly line is **rolled back** (the session keeps the last good state); cross-line forward references are unavailable (same as DOS DEBUG). Authoritative detail: [`tatum-dbg.md`](../reference/tatum-dbg.md).

## 5.2 `tatum-link` — objects into executables

`tatum-link` reads relocatable objects produced by `tatum -f` and produces an executable or a flat image. Usage:

```text
tatum-link [options] object...
  -o <file>          output executable
  -e <symbol>        entry symbol
  -l <name>          library (DLL / shared object / static .lib, repeatable)
  -L <dir>           library search directory
  --subsystem <name> console (default), windows or efi_* (PE only)
  --image-base <addr>  base address (per-format defaults)
  --lma-base <addr>    ELF physical load address
  --dynamic-linker <path>
  --oformat <fmt>    output format; 'binary' = flat raw image
  --section-first <name>  place section first (binary output only)
  -g, --emit-symtab  emit .symtab/.strtab (static 64-bit ELF)
```

End to end — assemble an ELF64 object, then link it into an executable:

```asm
; prog.asm
bits 64
global _start
section .text
_start:
  mov eax, 60
  mov edi, 42
  syscall
```

```sh
tatum --no-config -f elf64 prog.asm -o prog.o   # relocatable object
tatum-link -o prog -e _start prog.o             # ELF64 executable
```

The linker is a cross-linker: on any host it can emit PE32+/PE32, ELF64/ELF32, Mach-O 64/32, and OMF (MZ EXE/`.COM`/PE32). Use `-l kernel32` to import system APIs on PE, `--oformat binary` for a flat image, and `--section-first` to control layout. Authoritative detail: [`design-linker.md`](../design-linker.md).

## 5.3 `tatum-ar` — object archives

`tatum-ar` produces Microsoft Library archives (`!<arch>`) of 16/32-bit OMF members, and also accepts ELF64 `ET_REL` members (one flavor per archive). Four subcommands:

```text
tatum-ar r <archive> <object>...     create if absent, merge if present
tatum-ar d <archive> <member>...     delete named members
tatum-ar t <archive>                 list members, one per line
tatum-ar x <archive> [member...]     extract to the current directory
```

```sh
tatum-ar r libtest.a prog.o   # create/merge
tatum-ar t libtest.a          # prog.o
tatum-ar x libtest.a          # extract prog.o
tatum-ar d libtest.a prog.o   # remove prog.o
```

`r` merges idempotently (same-named members are replaced in place); `d` matches exact names; a missing archive reports `AR004`.

## 5.4 The complete pipeline

Bringing all four tools together for one build:

```sh
# 1. Write and probe the code
printf 'a\nmov ax, 0x1234\n\nq\n' | tatum-dbg      # check the bytes

# 2. Assemble the object
tatum --no-config -f elf64 prog.asm -o prog.o

# 3. Bundle it into a library (optional)
tatum-ar r libhexminds.a prog.o

# 4. Link the final executable
tatum-link -o prog -e _start prog.o
```

## 5.5 Experiments

1. In `tatum-dbg`, single-step (`T`) a loop you assemble with `A`, and watch `IP` advance; set `P` breakpoints and `G` to them.
2. Use `E` to patch a byte in memory, then `D` to confirm the change (remember `E` writes execution memory, not the assembly image).
3. Assemble the same source to `-f elf64` and `-f win64`, and link each; compare the output headers with a hex dump.
4. Create an archive with two objects, `t` to list, `x` to extract, `d` to delete one, and `t` again.
5. Link with `--oformat binary` and `--section-first` to produce a flat image from a multi-section object.

Authoritative detail: [`operations.md`](../operations.md), [`tatum-dbg.md`](../reference/tatum-dbg.md), [`design-linker.md`](../design-linker.md).

This completes the learning path. Return to the [learning center](README.md) for the full course map.