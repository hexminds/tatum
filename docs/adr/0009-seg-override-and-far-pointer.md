---
title: Syntax and encoding boundaries for 16-bit segment overrides and far pointers
adr_id: ADR-0009
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0009 Syntax and encoding boundaries for 16-bit segment overrides and far pointers

- **Status**: Accepted (confirmed by funnyddq on 2026-11-18, landed with TC-002)
- **Date**: 2026-11-18
- **Scope**: `src/lang_asm.c`, `src/lang_asm.h`, `tools/insns.dat`, `tools/gen_insn_tables.py`, `src/lang_insn_tables.h` (generated), `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`
- **Related**: FR-65 (`bits 16` and 8086 support), `docs/plan/roadmap.md` §8 G2, ADR-0001 (three-layer boundary), ADR-0002 (first-match order)

## 1. Background and problem

`bits 16` already supported the eight 16-bit rm shapes of SDM table 2-2, rel16 branches and segment-register operands (`mov ax, es`, `push ds`), but explicitly did not support two spellings common in 8086 code (`syntax-v0.1.md` §9.7 listed them as gaps, roadmap G2 pending):

1. **Segment override prefixes**: `es:[bx]`, `ss:[bp]` — needing the segment prefix byte (`26`/`2E`/`36`/`3E`) emitted first in the instruction.
2. **Far pointers**: `jmp 0x1234:0x5678`, `call far [bx]`, `les`/`lds` — needing `:` inside the operand, the `far` modifier and six encodings `EA`/`9A`/`FF /5`/`FF /3`/`C4`/`C5`.

The difficulty was not encoding (the table 2-2 path was in place) but **syntactic ownership**: `:` was only used for statement labels, `far` was not a keyword, and the address expression inside `[...]` had no segment dimension. Three routes all lead to the same bytes, but any syntax change is language-visible behaviour (L2), so the boundary had to be fixed first.

## 2. Decision

**(1) Write segment overrides as `es:[bx]` (prefix outside the brackets)**, consistent with the existing roadmap wording. Rules:

- Only `es`/`cs`/`ss`/`ds` (`tools/regs.dat` currently has those four; `fs`/`gs` are out of scope for this batch, see §2(5)).
- A memory operand `[...]` must follow immediately; without one (`es mov ax, bx`) it is an error, not NASM's "prefix statement" semantics.
- Only one segment prefix is allowed; a repeat (`es ds:[bx]`) is an error.
- Only effective under `bits 16`; under `bits 64` a segment override is a hard error, never silently dropped (only `fs`/`gs` mean anything in 64-bit mode, and they are not defined yet).

**(2) Write far-pointer immediates as `jmp <seg>:<off>` / `call <seg>:<off>`**, and also accept the redundant `jmp far <seg>:<off>` (NASM 3.02 emits identical bytes for both, see §6).

- `seg` and `off` must be 16-bit constants (`0..0xFFFF`); symbols, expressions and registers are all errors. Reason: bin output has no relocations, and elf64's 64-bit mode does not accept `EA`/`9A`, so decidability outranks expressiveness.
- Encode as `EA`/`9A` with **off16 first, seg16 after** (NASM measured `ea 78 56 34 12` for `jmp 0x1234:0x5678`).
- On the data side, add the type word `ptr1616` and the encoding spec `FAR.<opcode>` (semantics fixed: opcode + off16 + seg16, with exactly one `ptr1616` operand).

**(3) Write far indirect jumps as `jmp far [mem]` / `call far [mem]`** (`FF /5`, `FF /3`):

- `far` is an **operand modifier**, on the same footing as `strict` and `byte/word/dword/qword`, allowed only before a memory operand; applying it to a non-memory operand other than an immediate is an error.
- On the data side, add the type word `mfar` (`m16:16`, 4 bytes, memory only, width prefix omissible).

**(4) `les` / `lds` go through GPR specs**: `les r16, mfar` → `GPR.NONE:C4/r`, `lds r16, mfar` → `GPR.NONE:C5/r`; in 16-bit mode the GPR path emits no `0x66` (the existing check in `lang_asm.c`), and in 32-bit mode the GPR path will add `66` naturally. Gate `i8086`, the same family as `push`/`pop`.

**(5) Non-goals of this batch (written into `syntax-v0.1.md` §9.7, not left silent)**:

- `fs`/`gs` segment prefixes (`regs.dat` does not define them; they only mean anything in 64-bit mode).
- Symbols and relocations in far pointers (`jmp 0x1234:label`, the elf64 case).
- Far pointers with 32-bit segment offsets (depends on `bits 32`, part of G4).
- Combining `moffs` forms (`A0`–`A3`) with segment prefixes (`mov al, es:[0x1234]` currently goes through ModRM's disp16 absolute form; once G3 implements moffs it applies through the same prefix path).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Write overrides as `[es:bx]` (Intel/MASM style, favoured by NASM) | `:` would enter the lexer domain of address expressions and need special-casing before term parsing, with a larger ambiguity surface against VSIB (`[rax+xmm2]`) and scaled index (`[es:bx*2]`); it also contradicts the roadmap wording. NASM 3.02 accepts both, so differential runs are unaffected |
| Write overrides as a prefix statement `es mov ax, [bx]` (NASM also allows it) | A prefix is cross-statement semantics "applies to the next instruction", and after macro expansion and `%rep` "the next" is undecidable; it conflicts with "explicit over implicit" |
| Reuse GPR's immediate suffix for far pointers (for example a new `ifar`) | GPR's immediate suffix appends one value whose width follows the operand, which cannot express "two independent 16-bit values, off before seg" in order and range |
| Hand-write `les`/`lds`/far jumps in `lang_asm.c` (as with `in`/`out` and the string instructions) | Violates INV-03 (instruction behaviour is data-driven); the E batch (2026-11-18) already argued the maintenance cost and width-sensitivity defects of hand-written paths (BUG-012) |
| Allow symbols in far pointers and defer to the linker | bin output has no relocations; elf64's 64-bit mode does not accept `EA`/`9A`. Allowing it would only produce undecidable behaviour such as "input other than a 16-bit constant silently becomes 0 later" |
| Silently drop segment prefixes under `bits 64` | Produces bytes that contradict the source (`es` is ineffective for general data access in 64-bit mode), a silent error more dangerous than an error message |

## 4. Consequences

**Positive**

- All three instruction paths are data-driven; the new `FAR` spec serves only `jmp`/`call`, about 30 lines of emitter.
- A segment override only inserts one byte in the prefix region and never touches `mem_analyze`'s mod/rm computation, so the existing eight 16-bit addressing shapes carry no risk.
- Every error path is decidable: segment/offset out of range, missing memory operand, repeated prefix, non-16-bit mode, `far` on a non-memory operand — one negative case each.

**Negative and costs**

- Two deliberate deviations from NASM: the "prefix statement" form is not accepted, and far pointers take no symbols. Both are written into `syntax-v0.1.md` §9.7 so users do not misjudge them by NASM habit.
- Encoding specs go from seven kinds to eight; `design-insn-tables.md` §2/§3 and the legality rules in `check_insn_tables.py` must follow.
- `Operand` gains `seg` and far-pointer fields, `parse_operand` gains one segment-prefix branch and one far-pointer branch, and `lang_asm.h` plus the unit tests follow.

## 5. Review triggers

- `fs`/`gs` segment prefixes are needed (deciding 64-bit segment-prefix semantics at the same time).
- Symbols/relocations are needed in far pointers (which also requires defining the elf64 representation).
- `bits 32` lands (G4): the combination of segment-offset width and the `67` prefix must be re-checked.
- A third class of instruction needs "two immediate parts" (a sign the `FAR` spec should be generalised).

## 6. Basis

Measured with NASM 3.02 (`nasm -v` → `NASM version 3.02 compiled on Jun 28 2026`), `bits 16`, `-f bin`, cross-checked by disassembling with `ndisasm -b16`:

| Source | Bytes |
| --- | --- |
| `mov ax, [es:bx]` | `26 8B 07` |
| `mov ax, es:[bx]` | `26 8B 07` (same as the row above) |
| `mov ax, [cs:si]` | `2E 8B 04` |
| `mov ax, [ss:bp]` | `36 8B 46 00` |
| `mov ax, [ds:di]` | `3E 8B 05` |
| `mov ax, [es:bx+si+4]` | `26 8B 40 04` |
| `mov ax, [ds:bp]` | `3E 8B 46 00` |
| `es mov ax, bx` | `26 89 D8` (explicitly unsupported by this ADR) |
| `jmp 0x1234:0x5678` | `EA 78 56 34 12` |
| `jmp far 0x1234:0x5678` | `EA 78 56 34 12` (redundant but equivalent) |
| `call 0x1234:0x5678` | `9A 78 56 34 12` |
| `jmp far [bx]` | `FF 2F` |
| `call far [bx]` | `FF 1F` |
| `jmp far [es:bx+si+8]` | `26 FF 68 08` |
| `les ax, [bx]` | `C4 07` |
| `lds ax, [bx]` | `C5 07` |
| `les dx, [es:di+0x10]` | `26 C4 55 10` |

Other basis:

- `docs/syntax-v0.1.md` §9.7 (current gap table), `docs/plan/roadmap.md` §8 G2.
- `docs/design-insn-tables.md` §2 (seven encoding specs), §3 (three-layer boundary).
- FR-65 acceptance: 16-bit addressing encoded per SDM table 2-2, near branches as rel16.
- Existing code: the 16-bit branch of `mem_analyze` (the eight table 2-2 shapes, the `[bp]` special case), `emit_modrm`, the GPR/legacy prefix region, and the `GPR`/`BR` spec parsing in `insns.dat`.
- The user on 2026-11-18 chose "G2 opens TC-002 (design first, code after)".
