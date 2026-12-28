---
title: Machine-Code Execution Engine Design (Offline Interpretation)
doc_id: DESIGN-EXEC
version: 0.12
status: Draft
owner: funnyddq
last_reviewed: 2026-12-29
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

TC-477 (ADR-0284) adds the Phase 2 embedding features on the same engine: `ExecCpu` gains a `CpuDef *profile` gate (`EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD`) with deterministic `CPUID` (`0F A2`, leaves 0/1/7/`0x80000000`/`0x80000001`), and an opt-in 16-bit segmented real mode (`seg << 4` translation, CS/SS/DS defaults, segment overrides, A20 gate) (§2.2, §6.3).

TC-478 (ADR-0285) adds the Phase 3 embedding features on the same engine: host port I/O hooks (`IN`/`OUT` imm8 and `DX` forms), host trap overrides for `INT n`/`INT3`/64-bit `SYSCALL`, real-mode IVT delivery for `INT`/`INT3`/`IRET` with `STI`/`CLI`, single-vector interrupt injection (`exec_inject_irq`), deterministic `insn_count`/`cycle_count`, halted enforcement in all modes, and an architectural state snapshot (`TatumEmbedCpuState` get/set) (§2.3–§2.6, §6.4).

### 1.2 Explicit non-goals

| Not doing | Reason |
| --- | --- |
| JIT / calling host CPU execution | ADR-0112 §3: cross-platform determinism (INV-08) cannot be guaranteed |
| Vector instructions (MMX/SSE/AVX/VEX/EVEX) | ADR-0112 §2 item 4: phased rollout, integers first |
| System I/O, interrupts, protected mode, paging | No device model: port I/O and traps are host callbacks only (`NULL` rejects the step); Phase 3 adds real-mode IVT delivery (`INT`/`INT3`/`IRET`), `STI`/`CLI`, single-vector IRQ injection and 64-bit `SYSCALL` host traps in `tatum_embed` (ADR-0285, §2.3–§2.4). Vectored `#UD`, PIC/APIC, protected mode and paging remain out of scope |
| Full 32/64-bit address space | `tatum-dbg` images are still only 64 KiB (memory access wraps with low 16 bits); `tatum_embed` can configure a flat `mem_size >= 64 KiB` (default `0x110000`, covering VGA `0xA0000`/`0xB8000`) with strict bounds instead of wrapping (ADR-0281, §2.1); registers retain full width |
| Segmented address translation (default) | Default model stays DOS DEBUG-style flat (CS=DS=ES=SS=0, linear address = offset). Opt-in 16-bit real-mode `seg << 4` translation with A20 is available through `tatum_embed` (ADR-0284, §2.2); protected-mode descriptors/selectors/paging and 32/64-bit segment bases (FS/GS) remain out of scope |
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

### 2.2 Segmented real mode and A20 (TC-477 / ADR-0284)

- Translation is active only when `ExecCpu.segmented` is true (16-bit mode only; `tatum_embed_cpu_create` rejects `segmented != 0` with bits 32/64). `linear = ((uint32_t)seg << 4) + offset16`; when `a20_enabled == 0` the result is masked with `0xFFFFF` (bit 20 forced to 0, wrap at 1 MiB), otherwise 21-bit addresses up to `0x10FFEF` are reachable.
- Segment selection: `CS` for instruction and immediate/displacement fetch bytes (each byte computed from the 16-bit-wrapped `IP`); `SS` for stack accesses (`push`/`pop`/`call`/`ret`); ModRM data operands default to `DS`, except BP-based 16-bit forms (`[BP+SI]`, `[BP+DI]`, `[BP]`, including mod=1/2 displacement forms) which default to `SS`, while direct `[disp16]` (mod=0, rm=6) defaults to `DS`. Segment-override prefixes `26` ES, `2E` CS, `36` SS, `3E` DS before the opcode override the default for that instruction's data accesses; the last prefix wins. Overrides are recognized only in segmented 16-bit mode; flat and 32/64-bit modes keep `EXEC_ERR_UNSUPPORTED`.
- Every fetch/data/stack byte access translates its 16-bit-wrapped offset. `image_ok` compares the translated linear address with `[image_start, image_start + image_len)` and `mem_size`; data/stack bounds compare against `[0, mem_size)`. Failure codes stay `EXEC_ERR_TRUNCATED` / `EXEC_ERR_MEM_RANGE`, and failed steps remain side-effect-free.
- Host memory APIs (`tatum_embed_cpu_mem_read`/`mem_write`, `exec_mem_peek`/`poke`) continue to take linear addresses. `tatum_embed_cpu_set_a20`/`tatum_embed_cpu_a20` toggle and read `a20_enabled` without changing registers or memory; `tatum_embed_cpu_reset` zeroes segments and preserves `profile`/`segmented`/`a20_enabled`.

### 2.3 Port I/O hooks (TC-478 / ADR-0285 D2)

- Whitelist `E4..E7` (`IN`/`OUT` `AL`/`AX`/`EAX`, `imm8` port) and `EC..EF` (`DX` port). `imm8` ports are zero-extended to 16 bits; `DX` ports use the low 16 bits of `DX`. Width is 1 for `AL` forms; for `AX`/`EAX` forms it is 2 in 16-bit mode or with a `66` prefix, otherwise 4. `REX.W` is ignored (no 64-bit port form).
- `exec_set_port_cb` (exposed as `tatum_embed_cpu_set_port_cb`) installs `on_port_in`/`on_port_out` and one `user` pointer atomically. `IN` masks the callback return to the access width into `AL`/`AX`/`EAX` (upper bits preserved); `OUT` passes the accumulator masked to the access width. Flags are unchanged.
- The callback runs after all instruction bytes are validated. A missing callback for the executed direction rejects the step with `EXEC_ERR_UNSUPPORTED` and zero state change. Callbacks are preserved by reset.

### 2.4 Traps, real-mode IVT frame and IRQ injection (TC-478 / ADR-0285 D3/D4)

- `exec_set_trap_cb` (exposed as `tatum_embed_cpu_set_trap_cb`) installs `fn(user, kind, vector)`; kinds are `EXEC_TRAP_INT = 0` (`TATUM_EMBED_TRAP_INT`) and `EXEC_TRAP_SYSCALL = 1` (`TATUM_EMBED_TRAP_SYSCALL`). The callback is consulted for `CD ib` (`INT imm8`, vector = imm8), `CC` (`INT3`, vector 3), and `0F 05` (`SYSCALL`, 64-bit mode only, vector 0), after the instruction bytes are validated. A non-zero return means handled: `IP` advances, no frame, no register or flag change.
- `NULL` or a zero return falls back to default delivery. `INT`/`INT3` in segmented 16-bit mode push 16-bit `FLAGS`, `CS`, `IP` (in that order) on the `SS` stack with 16-bit `SP` wrap, clear `IF` (bit 9) and `TF` (bit 8), and load `IP`/`CS` from the raw linear IVT words at `vector * 4` and `vector * 4 + 2` (not segment-translated). In flat or 32/64-bit modes the step returns `EXEC_ERR_UNSUPPORTED`. `IRET` (`CF`) is segmented 16-bit only: it pops `IP`, `CS`, `FLAGS` (restoring all 16 flag bits) and advances `SP` by 6. `STI`/`CLI` (`FB`/`FA`) set/clear `IF` only in all modes. Unhandled `SYSCALL` (or any mode other than 64-bit) returns `EXEC_ERR_UNSUPPORTED`, and non-64-bit modes never consult the callback.
- Every stack write and IVT read is range-checked before the first write; a bounds failure returns `EXEC_ERR_MEM_RANGE` with full rollback and zero write callbacks. Stack writes use the normal commit-time coalesced write callback.
- `exec_inject_irq(cpu, vector)` (exposed as `tatum_embed_cpu_inject_irq`) delivers one interrupt between instructions in segmented 16-bit mode. It returns `EXEC_ERR_IRQ_MASKED` (`7`, `TATUM_EMBED_EXEC_IRQ_MASKED`, message `interrupt masked by IF=0`) when `IF == 0` with zero state change (a halted CPU stays halted), `-1` for NULL, vector outside `0..255`, wrong mode or re-entry, `EXEC_ERR_MEM_RANGE` with full rollback on bounds failure, and `EXEC_OK` after delivering the frame, clearing `halted` (waking `HLT`), committing write callbacks and restoring `IP`/`CS`/`SP`/`FLAGS`. It never changes `insn_count`/`cycle_count`. Re-entrant `step`/`inject_irq` from callbacks is rejected.
- `EXEC_ERR_HALTED` is now enforced in 32/64-bit modes as well as 16-bit mode (checked before fetch, zero state change).

### 2.5 Deterministic counters (TC-478 / ADR-0285 D4)

- `ExecCpu.insn_count` counts successful steps; `ExecCpu.cycle_count` approximates cycles deterministically as `1 + data-memory bytes + port accesses` per successful step. Data-memory bytes count ModRM data operands, stack reads/writes, and the 6 stack bytes plus 4 raw IVT bytes of IVT delivery (instruction fetch bytes are not counted). Each executed port access adds 1. `exec_insn_count`/`exec_cycle_count` (exposed as `tatum_embed_cpu_insn_count`/`cycle_count`) return 0 on NULL.
- Failed steps never advance either counter. Reset zeroes both counters.

### 2.6 Architectural state snapshot (TC-478 / ADR-0285 D5)

- `TatumEmbedCpuState` holds `struct_size`, `bits`, `ip`, `flags` (low 16 bits), `gpr[16]` (raw 64-bit slots), `seg[4]`, `halted`, `insn_count` and `cycle_count`. `tatum_embed_cpu_state_init` zeroes the struct and sets `struct_size = sizeof(TatumEmbedCpuState)`.
- `struct_size` follows the config convention: `0` means the current size; a smaller non-zero size reads/writes only that many leading bytes (missing trailing fields read as zero for `set_state` and are not written by `get_state`); larger than `sizeof` is rejected with `-1`.
- `tatum_embed_cpu_set_state` validates `bits == handle bits` and `halted` in `{0, 1}`, masks `ip` to the mode width, copies `gpr`/`seg` raw, and rejects calls during a step/callback (`in_step`) with `-1` and no state change. Memory, profile, segmented mode, A20, callbacks and `initial_sp` are host-owned and untouched by `get_state`/`set_state`; reset preserves callbacks and zeroes counters.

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
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `imm8` | `E4`–`E7` | host port hook; width 1/2/4 (§2.3) | unchanged |
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `DX` | `EC`–`EF` | host port hook; port = low 16 bits of `DX` | unchanged |
| `INT imm8` / `INT3` | `CD ib` / `CC` | host trap or real-mode IVT frame (segmented 16-bit) | IF/TF cleared on IVT delivery |
| `IRET` | `CF` | segmented 16-bit only; pops IP/CS/FLAGS | restored from stack |
| `STI` / `CLI` | `FB` / `FA` | all modes; toggles IF only | IF |
| `SYSCALL` | `0F 05` | 64-bit host trap only | unchanged |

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

### 6.3 CPU profile gating and `CPUID` (TC-477 / ADR-0284)

- `ExecCpu.profile` (`NULL` = unrestricted) gates each whitelisted step against `CpuDef.feat`: the mode baseline (`i8086` for 16-bit, `i386` for 32-bit, `x86-64` for 64-bit) is required for every instruction, and the only non-baseline whitelist instruction is `CPUID` (`0F A2`) requiring `i486` (matching `tools/insns.dat:2603`). A failed check returns `EXEC_ERR_UD` (`TATUM_EMBED_EXEC_UD = 6`) before any state change; `exec_result_message(EXEC_ERR_UD)` returns `undefined instruction for configured CPU profile`.
- `CPUID` consumes 2 bytes, writes full 32-bit `EAX`/`EBX`/`ECX`/`EDX` from input `EAX`/`ECX` (including 16-bit real mode), and leaves flags unchanged. With no profile every leaf returns zeros. With a profile, leaf 0 returns maximum basic leaf `7` when any leaf-7 feature is present (else `1`) and the vendor string from `CpuDef.vendor` (`GenuineIntel`/`AuthenticAMD`/`TatumGeneric`); leaf 1 returns the deterministic signature `(family << 8) | (model << 4) | stepping` and feature bits; leaf 7 subleaf 0 returns the D4 feature bits (other subleaves zero); `0x80000000` returns `0x80000001`; `0x80000001` returns extended bits; other leaves return zeros (ADR-0284 D4).
- `CpuDef` gains `unsigned char vendor` (`0` generic, `1` intel, `2` amd) emitted from `tools/cpus.dat`; ISA-level entries use `0`. `src/lang_cpu_tables.h`/`.c` are regenerated by `tools/gen_cpu_tables.py`.

### 6.4 Phase 3 instructions (TC-478 / ADR-0285)

- Opcodes and semantics follow SDM Vol.2 pages `IN`, `OUT`, `INT n`, `INT3`, `IRET`, `STI`, `CLI`, `SYSCALL`: `IN`/`OUT` port width is 8/16/32 (no 64-bit form; `REX.W` ignored), `INT`/`INT3` push `FLAGS`/`CS`/`IP` and clear `IF`/`TF` (SDM Vol.1 §6.4), `IRET` restores all 16 flag bits, `SYSCALL` is 64-bit only.
- `IN`/`OUT` exist since 8086 and the trap/flag instructions are baseline per mode; no new `CpuDef` feature key or profile gate is added, and `#UD` profile gating is unchanged (never consults the trap hook).

## 7. Unsupported instructions and diagnostic conventions

- Add `DB012` (error): `T` encounters an off-whitelist instruction, truncated instruction, unsupported prefix or out-of-bounds memory access; during TC-159 it is also used for non-16-bit widths. The message distinguishes the cause.
- Add `DB013` (error): `G` continuous execution exceeds the step cap (1,000,000 instructions) — prevents an infinite loop from hanging the interactive debugger; stopping at a breakpoint or HLT does not count as failure.
- On failure `IP` is unchanged, registers (including flags) and memory unchanged; one diagnostic is printed and control returns to command mode.
- `ExecResult` appends `EXEC_ERR_MEM_RANGE = 5` after the existing values `0..4` (ADR-0281); `exec_result_message(EXEC_ERR_MEM_RANGE)` returns `memory access outside configured flat memory`. `EXEC_ERR_UD = 6` is appended after it (ADR-0284); `exec_result_message(EXEC_ERR_UD)` returns `undefined instruction for configured CPU profile`. `EXEC_ERR_IRQ_MASKED = 7` is appended by ADR-0285; `exec_result_message(EXEC_ERR_IRQ_MASKED)` returns `interrupt masked by IF=0`. The embedding API returns these codes verbatim as `TATUM_EMBED_EXEC_*`.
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
| C unit tests `test_exec` / `test_tatum_embed` | CPU profile gate/`EXEC_ERR_UD` rollback, `CPUID` leaves per profile, segmented real-mode defaults/overrides/A20, public anatomy spans | ADR-0284 D2–D5 + SDM Vol.2 `CPUID`/ModRM tables + `tools/cpus.dat` closures |
| C unit tests `test_exec` / `test_tatum_embed` | Port I/O hooks and width/rejection, trap override and IVT frame/`IRET`/`STI`/`CLI`/`SYSCALL`, `inject_irq` masked/wake/rollback, halted in all modes, deterministic counters, state snapshot and `struct_size` prefixes | ADR-0285 D2–D5 + SDM Vol.1 §6.4 / Vol.2 instruction pages + manual derivation |
| Python black-box `unit_tests_dbg.py` | Existing `R`/`T` cases, `G` to HLT, breakpoints and DB013 step cap | Line-by-line stdout + stderr code + rc |
| Regression | Debug/Release full CTest, all `tatum` goldens, diagnostic-code gate | Zero change |

New tests must go red first then green; `tests/test-cases.cmake` and generated docs are synchronized with the new cases.

## 10. Phased plan

1. **TC-159 (landed)**: `src/exec.{h,c}`, 16-bit whitelist, `R`/`T`, DB012.
2. **TC-160 (second batch of this phase)**: 32/64-bit integer subset (REX, SIB, disp32), `G` continuous execution and breakpoints, DB013 step cap; card `.ai/task-cards/TC-160-...`.
3. **TC-475 (landed)**: `exec_init_mem` configurable flat memory, bounds/rollback and commit-only write callbacks for the headless embedding API (ADR-0281, §2.1).
4. **TC-477 (landed)**: encoding anatomy, CPU profile gating/`CPUID`, segmented real mode and A20 (ADR-0284, §2.2, §6.3).
5. **TC-478 (landed)**: embedding Phase 3 — port I/O hooks, trap overrides, real-mode IVT frame/`IRET`/`STI`/`CLI`/`SYSCALL`, `inject_irq`, deterministic counters, halted in all modes and state snapshot (ADR-0285, §2.3–§2.6, §6.4).
6. **Not planned**: vectors, system I/O, JIT, full address space. Starting any requires a new ADR.
