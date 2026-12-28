---
title: Machine-Code Execution Engine Design (Offline Interpretation)
doc_id: DESIGN-EXEC
version: 0.10
status: Draft
owner: funnyddq
last_reviewed: 2026-12-28
category: design
source_of_truth: false
---

# Machine-Code Execution Engine Design (Offline Interpretation)

> This design was authorized by ADR-0112 and corresponds to implementation card TC-159. This file is the single source of truth for the execution engine; ADR-0112 records the scope decision and launch conditions, while this file defines the model, whitelist and acceptance criteria.

## 1. Scope and positioning

### 1.1 What this batch does

Adds **offline interpreted execution** to `tatum-dbg`: single-step (`T`), view and set registers (`R`). The execution engine interprets only the integer instructions on the whitelist in §6 of this file; all other instructions are rejected without changing CPU state.

TC-159 implemented the 16-bit integer subset; TC-160 extends to **32/64-bit integers** and continuous execution with `G`. The register model (§3) has been defined up to 64 bits since TC-159, without overturning the state layout.

TC-475 (ADR-0281) adds the headless C11 embedding surface over this engine (`tatum_embed`): `exec_init_mem` configures flat memory larger than 64 KiB, data and fetch accesses are bounds-checked against `mem_size`, failed steps roll back both CPU state and memory, and optional per-step write callbacks report coalesced byte changes committed only on `EXEC_OK` (§2.1). The flat model below is unchanged; segmented translation, port I/O and interrupts remain out of scope (§1.2).

### 1.2 Explicit non-goals

| Not doing | Reason |
| --- | --- |
| JIT / calling host CPU execution | ADR-0112 §3: cross-platform determinism (INV-08) cannot be guaranteed |
| Vector instructions (MMX/SSE/AVX/VEX/EVEX) | ADR-0112 §2 item 4: phased rollout, integers first |
| System I/O, interrupts, protected mode, paging | Offline debugging needs no outside world; port instructions are always rejected |
| Full 32/64-bit address space | `tatum-dbg` images are still only 64 KiB (memory access wraps with low 16 bits); `tatum_embed` can configure a flat `mem_size >= 64 KiB` (default `0x110000`, covering VGA `0xA0000`/`0xB8000`) with strict bounds instead of wrapping (ADR-0281, §2.1); registers retain full width |
| Segmented address translation | DOS DEBUG-style flat model: CS=DS=ES=SS=0, linear address = offset |
| Floating point / x87 | Same as above, outside the integer subset |

### 1.3 Architectural approach

Add a separate module `src/exec.{h,c}`:

- All mutable state is concentrated in a caller-held `ExecCpu` struct, with **no file-level global state**, preserving `tatum_core`'s reentrancy (ADR-0112 §3 rejects "putting it into existing tatum_core files").
- `src/CMakeLists.txt` adds `exec.c` to the `tatum_core` source list; the `tatum` batch path does not reference this module, and artifact bytes and CLI contract are unchanged (INV-07/INV-08).
- `tatum-dbg`'s `Dbg` struct holds an `ExecCpu`; the `T`/`R` commands are the only entry points.
- Disassembly display reuses `lang_disasm_one()` / `lang_disasm_print_row()`; no second text renderer is written in the execution module.

## 2. Address and memory model

- In `tatum-dbg` the memory is a 64 KiB flat array (`uint8_t mem[0x10000]`), and the index is the linear address. The legacy `exec_init` path keeps `& 0xFFFF` wrap semantics for that 64 KiB window.
- A flat image successfully assembled in `A` mode is copied into memory at the current `org`; reloaded after `O` / `B` switches.
- Initial state: `IP = org`; `SP = 0xFFFE` (32/64-bit: `0xFFFFFFFC` / `0xFFFFFFFFFFFFFFF8`); segment registers all 0; remaining `mem` bytes 0.
- `R SP=...` can change the stack pointer; out-of-bounds writes (address ≥ 0x10000) are rejected with CPU state unchanged.
- 16-bit mode masks the 16-bit `IP` register after each step, not the memory index: `T` wraps `IP` arithmetic at 64 KiB while using the true flat address for fetch and data.
- The stack grows toward lower addresses: `PUSH` decrements by 2 then writes, `POP` reads then increments by 2 (SDM Vol.2 `PUSH`/`POP` Operation section).

### 2.1 Configurable flat memory and per-step write tracking (TC-475 / ADR-0281)

- `exec_init_mem(cpu, bits, org, mem, mem_size)` accepts any `mem_size >= 64 KiB` (legacy `exec_init` delegates to it with `EXEC_MEM_SIZE = 0x10000` and keeps `wrap_64k`). `ExecCpu.image_start` and `image_len` are 64-bit; `exec_load_image` copies up to `min(len, mem_size - image_start)` bytes without wrapping (the public `tatum_embed_cpu_load_image` pre-checks so callers never see silent truncation).
- **Bounds model**: instruction fetch requires bytes inside the loaded image `[image_start, image_start + image_len)` and `< mem_size` (otherwise `EXEC_ERR_TRUNCATED`); data/stack reads and writes require the full width inside `[0, mem_size)` regardless of `image_len` (VGA `0xB8000` and stack RAM outside the image stay reachable), otherwise `EXEC_ERR_MEM_RANGE`.
- **No partial failed-step state change**: before the first byte of a multi-byte store is written, the full width is range-checked and recorded in the embedded per-step write log (`step_writes`, capacity 256 bytes, zero heap allocation). Any non-`EXEC_OK` exit restores the logged `old_byte`s directly and restores `gpr[]`/`seg[]`/`flags`/`ip`/`halted` from the pre-step snapshot, so failed steps are fully side-effect-free.
- **Write callback**: `exec_set_mem_write_cb` (exposed as `tatum_embed_cpu_set_mem_write_cb`) delivers `fn(user, addr, old_byte, new_byte)` only after an `EXEC_OK` step, in first-touch order, one call per changed byte address (repeated writes to the same byte coalesce to the first `old_byte` and latest `new_byte`; `old_byte == new_byte` is suppressed). `exec_load_image`, host memory pokes/writes and disabled callbacks (`NULL`) emit nothing and change no results. Re-entrant `exec_step` from inside the callback returns `EXEC_ERR_UNSUPPORTED` without state change.

## 3. Register model

`ExecCpu` stores general-purpose registers internally at 64-bit width, and read/write width is determined by `bits`:

| bits | GPRs | Instruction pointer | Visible width |
| --- | --- | --- | --- |
| 16 | AX CX DX BX SP BP SI DI | IP | 16 bits; high 16/32 bits ignored |
| 32 | EAX ECX EDX EBX ESP EBP ESI EDI | EIP | 32 bits |
| 64 | RAX RCX RDX RBX RSP RBP RSI RDI + R8–R15 | RIP | 64 bits |

- In 16-bit mode the high-byte registers AH/CH/DH/BH are additionally available (ModRM register number 4–7 with an 8-bit operand).
- Segment registers `CS/DS/ES/SS` are 16 bits each, used only for `R` display, not in address computation.
- `FLAGS` holds the nine flags CF/PF/AF/ZF/SF/TF/IF/DF/OF; in this batch only arithmetic instructions change CF/PF/AF/ZF/SF/OF, and control flags TF/IF/DF can only be set directly via `R FLAGS=`.
- `R` views/sets registers of the corresponding width in 32/64-bit state; TC-159's `T` reports `DB012` at those widths, and execution is available from TC-160 onward (see §6.2).

## 4. Flag semantics

Per SDM Vol.1 §3.4.3 and each instruction page's Flags Affected section:

- `ADD` / `SUB` / `CMP`: compute CF (unsigned carry/borrow), OF (signed overflow), SF (result's top bit), ZF (all zero), PF (even number of 1 bits in the low 8 bits), AF (low-nibble carry/borrow) by width.
- `INC` / `DEC`: change OF/SF/ZF/AF/PF, **not CF**.
- `MOV` / `PUSH` / `POP` / `JMP` / `Jcc` / `CALL` / `RET` / `NOP` / `HLT`: no flag changes.
- `Jcc` uses the above flags per the condition table on SDM's `Jcc` page; `JCXZ` is not in this batch.

## 5. Single-step semantics

1. Fetch from `IP`, call `lang_disasm_one()` for length and text (display only, not used for execution);
2. The execution module decodes the instruction independently: consult the whitelist first, modify state only on a hit;
3. Success: update `IP` (sequential or branch target), print the next disassembly and register snapshot;
4. Off-whitelist / decode failure / out-of-bounds: report `DB012`, with `IP`, all registers and memory unchanged;
5. `T n` executes n steps continuously, stopping and reporting an error if any step fails; `n` limited to 1–1000.
6. After `HLT` executes, `IP` stops just after the `HLT` and a `halted` message is printed; subsequent `T` does not fetch.

## 6. Instruction whitelist (this batch)

The opcode column is cross-checked bidirectionally against the Opcode tables of the SDM Vol.2 instruction pages and NASM 3.02 assembly output; semantics follow the Operation / Flags Affected sections on the same pages.

| Instruction | Opcode | Notes | Flags |
| --- | --- | --- | --- |
| `NOP` | `90` | — | unchanged |
| `HLT` | `F4` | halt | unchanged |
| `MOV r8, imm8` | `B0+r` / `B4+r` (AH–BH in 16-bit) | — | unchanged |
| `MOV r16, imm16` | `B8+r` | — | unchanged |
| `MOV r/m8, r8` · `MOV r8, r/m8` | `88` / `8A` | ModRM 00/01/10 + 11 | unchanged |
| `MOV r/m16, r16` · `MOV r16, r/m16` | `89` / `8B` | same as above | unchanged |
| `MOV r/m8, imm8` · `MOV r/m16, imm16` | `C6 /0` · `C7 /0` | same as above | unchanged |
| `ADD` / `SUB` / `CMP` | `00/02/04`, `01/03/05`; `28/2A/2C`, `29/2B/2D`; `38/3A/3C`, `39/3B/3D` | r/m↔r and accumulator immediate | per §4 |
| `INC` / `DEC` r16 | `40+r` / `48+r` | 16-bit short form only | per §4 (CF unchanged) |
| `INC` / `DEC` r/m8,r/m16 | `FE /0` · `FE /1` · `FF /0` · `FF /1` | ModRM memory forms | per §4 (CF unchanged) |
| `JMP rel8` / `rel16` | `EB cb` / `E9 cw` | signed relative displacement | unchanged |
| `Jcc rel8` | `70..7F cb` | JO/NO/JB/JAE/JZ/JNZ/JBE/JA/JS/JNS/JP/JNP/JL/JGE/JLE/JG | unchanged |
| `CALL rel16` / `RET` | `E8 cw` / `C3` | 16-bit stack | unchanged |
| `PUSH` / `POP` r16 | `50+r` / `58+r` | segment-register forms not in this batch | unchanged |

ModRM memory forms support only the 16-bit addressing table (`[BX+SI]`, `[BX+DI]`, `[BP+SI]`, `[BP+DI]`, `[SI]`, `[DI]`, `[BP]`, `[BX]`), with disp8/disp16 sign-extended; mod=11 is direct register addressing. SIB, REX, prefixes, immediate extension and 32/64-bit addressing are not supported. **(Extended in TC-160: see §6.2; this paragraph describes TC-159's 16-bit subset, retained as a historical record.)**

### 6.1 Source of acceptance for each instruction

The test code annotates the source for each instruction: `MOV`/`ADD`/`SUB`/`CMP`/`INC`/`DEC`/`Jcc`/`CALL`/`RET`/`PUSH`/`POP`/`NOP`/`HLT` all take Operation and Flags Affected from the corresponding SDM Vol.2 instruction page; opcode bytes are additionally compared against NASM 3.02 assembly of the same statements. **No "looks right" expected values**; every immediate and expected flag in the tests is derived by hand from the semantics above, with the derivation written in the test comments.

### 6.2 32/64-bit extension (TC-160)

- **Registers**: `gpr[16]` (AX..DI + R8–R15), with visible width (16/32/64 bits) determined by `bits` and REX.W; `exec_reg_name` provides aliases such as R8D/R8W.
- **Prefixes**: `66` switches operand width (16↔32); `REX 40..4F`'s W/R/X/B extend operand width and register number. `67`, segment overrides, LOCK and REP are not supported.
- **Addressing**: mod=00 rm=100 → SIB (scale 1/2/4/8, index=100 means no index); mod=00 rm=101 → 32-bit absolute disp32 (RIP-relative disp32 in 64-bit mode); disp8 sign-extended, disp32 accessed at low 16 bits.
- **Instruction forms**: existing whitelist opcodes extended to 32/64 bits; `B8+r + REX.W` is `movabs r64,imm64`; `0F 80..8F` are `Jcc rel32`; `E8/E9` take rel32 at 32/64 bits; `FF /0 /1` used for 32/64-bit INC/DEC (32-bit short form `40+r` still works; at 64 bits the same byte is a REX prefix).
- **Immediates**: imm32 of ADD/SUB/CMP is sign-extended to 64 bits in 64-bit mode (SDM Vol.2 §2.2.1.6); truncated directly at 32 bits.
- **Stack**: 4 bytes at 32 bits, 8 bytes at 64 bits; `CALL`/`RET` return addresses the same width. Initial values by width: `SP=0xFFFE`, `ESP=0xFFFFFFFC`, `RSP=0xFFFFFFFFFFFFFFF8` (low 16 bits land inside the 64 KiB image).
- **Criteria**: still taken from each SDM Vol.2 instruction page's Operation / Flags Affected, with REX and SIB bit fields from SDM Vol.2 §2.1.5 / §2.1.7; each test comment writes the derivation.

## 7. Unsupported instructions and diagnostic conventions

- Add `DB012` (error): `T` encounters an off-whitelist instruction, truncated instruction, unsupported prefix or out-of-bounds memory access; during TC-159 it is also used for non-16-bit widths. The message distinguishes the cause.
- Add `DB013` (error): `G` continuous execution exceeds the step cap (1,000,000 instructions) — prevents an infinite loop from hanging the interactive debugger; stopping at a breakpoint or HLT does not count as failure.
- On failure `IP` is unchanged, registers (including flags) and memory unchanged; one diagnostic is printed and control returns to command mode.
- `ExecResult` appends `EXEC_ERR_MEM_RANGE = 5` after the existing values `0..4` (ADR-0281); `exec_result_message(EXEC_ERR_MEM_RANGE)` returns `memory access outside configured flat memory`. The embedding API returns these codes verbatim as `TATUM_EMBED_EXEC_*`.
- `U` still displays the same bytes per the disassembler's conventions (possibly a valid x86 instruction); the two are not contradictory: `U` answers "what instruction is this", `T` answers "can this engine execute it".

## 8. tatum-dbg command contract

| Command | Semantics |
| --- | --- |
| `R` | Print GPR / IP / segment registers / FLAGS per current `bits` |
| `R AX` | Print a single register (case-insensitive names; AH/CH/DH/BH available in 16-bit) |
| `R AX=1234` | Set a register (hexadecimal, `0x` allowed; out-of-range values report `DB004`) |
| `T [n]` | Single-step 1 or n instructions; after each, print the disassembly line (reusing `U` layout) and a fixed-field summary line `AX=… BX=… CX=… DX=… SP=… BP=… SI=… DI=… IP=… FLAGS=…` (16-bit four-digit uppercase hex) |
| `G [addr [bp ...]]` | Continuous execution: from `addr` (default current IP) to HLT or breakpoint; `bp` is up to 8 hexadecimal breakpoint addresses; on stopping, print location and register summary (from ADR-0113, merged with `P`'s persistent breakpoints) |
| `E addr byte [byte ...]` | Write hexadecimal bytes to execution memory (ADR-0113 / TC-161), see §8.1 |
| `P [addr \| -addr \| *]` | List/add/delete/clear persistent breakpoints (max 8, retained after reassembly) |
| `F [flag[=0\|1]]` | Symbolically list the nine flags or set/clear one (SDM Vol.1 §3.4.3 order) |
| `D [addr [len]]` | From ADR-0113, dump execution memory `d->mem`, with explicit `addr` relaxed to the whole 64 KiB |
| `C [addr expr \| -addr \| *]` | List/add/delete/clear conditional breakpoints (ADR-0114 / TC-162), see §8.2 |
| `M [addr \| -addr \| *]` | List/add/delete/clear write-only watchpoints (ADR-0114 / TC-162), see §8.2 |
| `U [addr [n]]` | Existing disassembly command, unchanged |

### 8.1 Debug command set (ADR-0113)

- `E` parses all bytes into a local array before writing (failures have zero side effects); invalid addresses/bytes report `DB004`, addresses beyond `EXEC_MEM_SIZE` report `DB005`. It does not write `d->image`; the next `A`/`B`/`O` reassembly overwrites it.
- `P` breakpoints are session properties stored in `Dbg.bp[]`; `G`'s explicit breakpoints and persistent breakpoints are merged and deduplicated for the current run, without writing back to the persistent table. The cap follows `DBG_MAX_BREAKPOINTS`.
- `F`'s bit numbers use `EXEC_F_*` from `exec.h`, accessed via `exec_flag_get/set`; `D`'s data source is the same `d->mem` behind `exec_mem_get`.
- `exec_mem_get/set` and `exec_flag_get/set` are thin accessors over `ExecCpu`, changing neither IP, other registers nor execution semantics, preserving ADR-0112's reentrancy constraint.

### 8.2 Conditional breakpoints and write-only watchpoints (ADR-0114 / TC-162)

- `src/exec.{h,c}` has **zero changes**: condition evaluation and watchpoint detection all live in `src/dbg.c`, reusing `exec_reg_index/get`, `exec_flag_get`, `exec_mem_get`.
- `C` entries store `{addr, expr[64]}`, capped at `DBG_MAX_BREAKPOINTS`; expressions are parsed fresh at each `G` address hit, with no cached evaluation result. The syntax is a single comparison `lhs op rhs` (register/flag/`byte[addr]`/immediate, unsigned 64-bit comparison); parse failure reports only `DB004` and does not write to the breakpoint table.
- Hit output is `breakpoint at XXXX (<expr original text>)`; evaluation occurs before instruction execution, so `print_reg_summary()` shows the state after the previous instruction.
- `M` entries take a byte snapshot before and after `exec_step()`, stopping on change and printing `watchpoint at XXXX` (the watched address). Multiple writes within one instruction report only the net change; writing back the original value is undetectable; read watchpoints are not in this batch (requires execution-side access logging, separate ADR).
- `C`/`M` and `P` are all session properties, retained after reassembly; `G`'s three stop-condition categories are checked in the order "address breakpoint → conditional breakpoint → execution → watchpoint".

- Pipe input still prints no prompt (ADR-0052 D6), with line-by-line comparable output.
- Colors still go through the existing theme system; `T`'s disassembly lines are rendered by `lang_disasm_print_row()` with no new layout (ADR-0053 D6).
- Existing `A/D/O/B/W/Q/?/U` output is byte-for-byte unchanged (new commands only extend `R`/`T`/`G`).

## 9. Verification matrix

| Level | Cases | Criteria |
| --- | --- | --- |
| C unit test `test_exec` | Register, memory and flag semantics of each whitelisted instruction class (16/32/64), ModRM/SIB and sign-extended immediates | SDM instruction-page semantics + manual derivation |
| C unit test `test_exec` | Unsupported instructions, truncation, unsupported prefixes and zero side effects on failure paths | CPU snapshot unchanged field by field |
| C unit test `test_tatum_embed` | Embedding API assembly/disassembly wrapper, configurable flat memory (VGA `0xB8000`, bounds rollback) and commit-only coalesced write callbacks | ADR-0281 contract + CLI byte comparison + SDM-derived state |
| Python black-box `unit_tests_dbg.py` | Existing `R`/`T` cases, `G` to HLT, breakpoints and DB013 step cap | Line-by-line stdout + stderr code + rc |
| Regression | Debug/Release full CTest, all `tatum` goldens, diagnostic-code gate | Zero change |

New tests must go red first then green; `tests/test-cases.cmake` and generated docs are synchronized with the new cases.

## 10. Phased plan

1. **TC-159 (landed)**: `src/exec.{h,c}`, 16-bit whitelist, `R`/`T`, DB012.
2. **TC-160 (second batch of this phase)**: 32/64-bit integer subset (REX, SIB, disp32), `G` continuous execution and breakpoints, DB013 step cap; card `.ai/task-cards/TC-160-...`.
3. **TC-475 (landed)**: `exec_init_mem` configurable flat memory, bounds/rollback and commit-only write callbacks for the headless embedding API (ADR-0281, §2.1). Embedding Phases 2 (segmented translation, CPU-profile gating) and 3 (ports, traps, IRQ) need separate L2 ADRs.
4. **Not planned**: vectors, system I/O, JIT, full address space. Starting any requires a new ADR.
