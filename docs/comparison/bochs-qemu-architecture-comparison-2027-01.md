---
title: Bochs and QEMU Assembly/Disassembly Architecture Comparison (2027-01)
doc_id: COMPARE-BOCHS-QEMU
version: 0.1
status: Archived
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# Bochs and QEMU Assembly/Disassembly Architecture Comparison

> **This file is a comparative analysis report, not an authoritative source of behavioral fact.** Where it conflicts with [`../design-insn-tables.md`](../design-insn-tables.md), [`../high-level-design.md`](../high-level-design.md), or [`../development-status.md`](../development-status.md), those documents prevail. Any decision that lands from this analysis requires a separate ADR and task card.
>
> **Source provenance (read-only local checkouts)**:
> - Bochs `3.1` (`~/src/bochs-3.1`, LGPL-2.1+)
> - QEMU `11.1.5` (`~/src/qemu-11.1.5`, GPL-2.0)
> - Tatum working tree (`src/lang_asm_encode.c`, `src/lang_disasm_decode.c`, `src/lang_disasm_render.c`, `tools/insns.dat`)
>
> Both external repositories are read-only architectural references; no source code may be copied or translated line-by-line into Tatum.

## 1. Executive Summary

Neither Bochs nor QEMU ships a text-based x86 assembler. As emulators, their x86 instruction pipelines focus on **execution decoding** and **human-readable disassembly**, whereas Tatum is a self-contained assembler/disassembler toolchain driven bidirectionally from a single data source.

| Dimension | Bochs 3.1 | QEMU 11.1.5 | Tatum |
| --- | --- | --- | --- |
| Role | Full-system x86 interpreter | Multi-arch JIT emulator (TCG) | Zero-dependency C11 assembler/disassembler toolchain |
| Text assembler | None (`bx_debug/` only provides debugging and disassembly) | None (only TCG host JIT binary emitter) | Yes (`lang_asm_encode.c`, table-driven match + emit) |
| Execution decoder | In-house table-driven decoder (`cpu/decoder/`) | New SDM-aligned table-driven decoder (`decode-new.*`) | Separate executor (`src/exec.c`) |
| Text disassembler | Reuses CPU decoder (`cpu/decoder/disasm.cc`) | Delegated to Capstone (`disas/capstone.c`) | Reuses assembler instruction table (`lang_disasm_*.c`) |
| Syntax style | Intel and GAS dual styles | x86 via Capstone (defaults to AT&T) | Intel style (symmetric with assembler) |
| Table / code generation | C/C++ preprocessor X-Macros (`.def`) | Hand-written C struct tables (no external generator) | Offline Python generator → checked-in C11 static tables |
| Third-party deps | Core decoder is standalone-capable (`BX_STANDALONE_DECODER`) | Text disassembly depends on Capstone | Zero runtime dependencies (C11 stdlib; Python 3 stdlib for generators/checks) |

## 2. Architecture Breakdown

### 2.1 Bochs 3.1: Decoder and Disassembler Share One X-Macro Table

Key files in `~/src/bochs-3.1/`:

- `cpu/decoder/ia_opcodes.def` and `cpu/decoder/ia_opcodes_evex.def`: define every opcode via `bx_define_opcode(...)` X-Macros, bundling the enum ID, Intel/GAS mnemonics, `/m` and `/r` execution function pointers, `src[4]` operand source descriptors, and `opflags` (e.g., `BX_LOCKABLE`, `BX_PREPARE_EVEX`).
- `cpu/decoder/fetchdecode.h`, `cpu/decoder/fetchdecode32.cc`, `cpu/decoder/fetchdecode64.cc`: a 256-entry `decode32_descriptor[]` function-pointer dispatch table branching into opmaps for `0F`, `0F38`, `0F3A`, `VEX`, `EVEX`, `XOP`, and `x87`.
- `cpu/decoder/disasm.cc`: `disasm()` calls `fetchDecode32`/`fetchDecode64` to populate `bxInstruction_c`, then iterates `BxOpcodesTable[ia_opcode].src[0..3]` and formats with `get_intel_disasm_opcode_name` / `get_gas_disasm_opcode_name`.
- `bx_debug/dbg_main.cc`: provides debugger disassembly commands (`bx_dbg_disassemble_current`, etc.) with no assembler command.

**Key property**: Whatever the CPU executes, the debugger can disassemble using the exact same decode tables. Building with `BX_STANDALONE_DECODER` strips execution pointers to produce a standalone decoder/disassembler.

### 2.2 QEMU 11.1.5: Execution Decoding and Text Disassembly Are Fully Decoupled

Key files in `~/src/qemu-11.1.5/`:

- `disas/meson.build`: retains legacy binutils-style disassemblers for several non-x86 architectures (Alpha, MIPS, RISC-V, SPARC, m68k, SH4, etc.), with **no in-house x86 text disassembler**.
- `disas/capstone.c`: delegates x86 disassembly to **Capstone** (sets `CS_OPT_SYNTAX_ATT` by default and enables `CS_OPT_SKIPDATA` to emit `.byte` for unknown bytes).
- `target/i386/tcg/decode-new.h` and `target/i386/tcg/decode-new.c.inc` (3,177 lines): the new-style table-driven decoder introduced by Paolo Bonzini (2022+), modeled directly on Intel SDM operand coding:
  - `X86OpType` (`E/G/I/J/M/V/W/...`, plus a few custom entries such as `EM`, `WM`, `I_unsigned`, `nop`).
  - `X86OpSize` (`b/w/d/q/v/z/dq/qq/x/y/...`).
  - Hierarchical table lookup starting from `opcodes_root[256]`, feeding `emit.c.inc` to emit TCG IR.
- `tcg/x86_64/tcg-target.c.inc` (4,599 lines): the TCG host JIT backend emits raw x86-64 machine-code bytes for the host CPU only. It performs no assembly-text parsing and does not target 16/32-bit modes or the full x86 ISA.

**Key property**: QEMU avoids maintaining an in-house x86 text disassembler across many guest architectures by outsourcing to Capstone, while keeping execution decoding compact and closely aligned with the Intel SDM.

### 2.3 Tatum: Single-Source-of-Truth Bidirectional Tables

Key files in Tatum:

- `tools/insns.dat` (3,240 lines / 2,558 forms / 1,270 mnemonics at snapshot time, per [`../design-insn-tables.md`](../design-insn-tables.md)), `tools/regs.dat`, and `tools/xref_access.dat` → offline Python generators → checked-in C11 static tables (`src/lang_insn_tables.h` / `.c`).
- `src/lang_asm_encode.c` (3,440 lines): binary-searches the mnemonic table, applies table-order first match (with generator checks enforcing narrow immediates before wide ones for identical signatures), tracks the deepest mismatch for diagnostics, and emits bytes through 9 encoding classes (`VEX`, `EVEX`, `SSE`, `FIXED`, `X87`, `GPR`, `BR`, `FAR`, `MOFFS`).
- `src/lang_disasm_decode.c` (958 lines) and `src/lang_disasm_render.c` (1,727 lines): reuse the same `InsnForm` table, build a runtime `(class, map, opc)` bucket index preserving table order (ADR-0053), decode instructions, and render re-assemblable Intel-syntax text.

## 3. Trade-Off Analysis

| Aspect | Bochs 3.1 | QEMU 11.1.5 | Tatum |
| --- | --- | --- | --- |
| **Strengths** | 1. Execution decoder and disassembler are strictly unified<br>2. Direct 256-entry array + function-pointer dispatch is fast<br>3. Native Intel and GAS syntax output<br>4. Broad ISA coverage (x87, AVX-512, AMX edge cases) | 1. `decode-new` vocabulary maps cleanly to the Intel SDM<br>2. Outsourcing text disassembly to Capstone minimizes maintenance across architectures<br>3. Decoupled from TCG backend emitters | 1. Assembler and disassembler share one source of truth, supporting strict round-trip verification<br>2. Zero runtime dependencies; portable C11<br>3. Build-time Python generator validates role rules, immediate ordering, and xref completeness<br>4. Far richer error diagnostics than emulators |
| **Weaknesses** | 1. No assembler<br>2. Huge X-Macro `.def` and opmap files (~700 KB across `ia_opcodes*.def`) are hard to read and tightly coupled<br>3. Disassembler output is not constrained by re-assemblability | 1. No text assembler<br>2. Execution decoding and text disassembly can drift in coverage or behavior<br>3. External Capstone dependency conflicts with zero-dependency goals | 1. Fixed `InsnForm` fields are more rigid than bytecode/SDM tables (new prefixes or decorators require L3 C changes)<br>2. Runtime bucket index build (`index_build`) on first disassemble instead of compile-time multi-level dispatch tables<br>3. Intel syntax only (no GAS/AT&T output yet) |

## 4. Takeaways for Tatum

**Worth referencing**:

1. **QEMU `decode-new` as an SDM cross-check**: its compact `X86OpType` / `X86OpSize` vocabulary makes it easy to spot-check missing forms and 16/32/64-bit operand-size rules (`v`, `z`, `d64`, `f64`) in read-only comparisons.
2. **Bochs's multi-level dispatch and error taxonomy**: compile-time multi-level opcode tables and fine-grained decode errors (`BX_DECODE_OK`, `BX_EVEX_*`) illustrate a clear path if Tatum's disassembler ever needs higher throughput without adding runtime dependencies.

**Not to copy**:

1. **Do not outsource disassembly to Capstone** (QEMU's path): doing so would break Tatum's zero-dependency constraint and single-source-of-truth round-trip symmetry.
2. **Do not adopt giant X-Macro `.def` files** (Bochs's path): Tatum's `insns.dat` + Python generator + `check_insn_tables.py` gate offers better readability, stronger static validation, and cleaner cross-platform builds.
