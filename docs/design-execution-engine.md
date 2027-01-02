---
title: Machine-Code Execution Engine Design (Offline Interpretation)
doc_id: DESIGN-EXEC
version: 0.40
status: Draft
owner: funnyddq
last_reviewed: 2027-01-03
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

TC-479 (ADR-0286) adds the Phase 4 embedding features on the same engine: integer ALU completion (`AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`, `SHL`/`SHR`/`SAR`, `LEA`, group-1 immediates), `PUSHF`/`POPF`, `INTO`, segment-register `MOV`/`PUSH`/`POP`, and real-mode `#UD` delivery through IVT vector 6 with the new `EXEC_ERR_FAULT` result (§2.7, §6.5).

TC-480 (ADR-0287) adds the Phase 5 embedding features on the same engine: `ADC`/`SBB`/`XCHG`, `MUL`/`IMUL`/`DIV`/`IDIV` with portable 128-bit helpers and `#DE` (`EXEC_ERR_DIVIDE = 9`, real-mode vector-0 delivery via `EXEC_ERR_FAULT`), `CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`, `CLC`/`STC`/`CMC`, rotates (`ROL`/`ROR`/`RCL`/`RCR`), string instructions with `REP`/`REPE`/`REPNE` and `CLD`/`STD`, `LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`JECXZ`/`JRCXZ`, and `RET imm16`; the per-step write log capacity grows from 256 to 4096 bytes (§2.8, §6.6).

TC-481 (ADR-0288) adds the Phase 6 embedding features on the same engine: the 8086-baseline extras `LAHF`/`SAHF`/`XLAT`, the 186/386 integer forms `PUSHA`/`POPA` (16/32-bit only), `PUSH imm`, `ENTER`/`LEAVE`, two-/three-operand `IMUL` and `MOVZX`/`MOVSX`, and a per-instruction CPU profile gate (`i80186` for 186 forms, `i386` for 386 forms, `CPUID`'s `i486` check folded onto the same helper) (§2.9, §6.7).

TC-482 (ADR-0289) adds the Phase 7 embedding features on the same engine: the 386 condition and bit-manipulation forms `SETcc`, `BT`/`BTS`/`BTR`/`BTC`, `BSF`/`BSR` and `SHLD`/`SHRD`, the 486 exchange forms `XADD`/`CMPXCHG`/`BSWAP`, the P6 condition move `CMOVcc`, and per-instruction CPU profile gating (`i386` for `SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `i486` for `XADD`/`CMPXCHG`/`BSWAP`, `i686` for `CMOVcc`) (§2.10, §6.8).

TC-483 (ADR-0290) adds the Phase 8 embedding features on the same engine: the `F0` LOCK prefix accepted on the lockable memory forms already in the whitelist (single-threaded ordering hint with identical results, `EXEC_ERR_UNSUPPORTED` on non-lockable opcodes or register destinations), `CMPXCHG8B`/`CMPXCHG16B` (`0F C7 /1`), `RDRAND`/`RDSEED` (`0F C7 /6`, `/7`) with deterministic values derived from existing counters/IP and always-succeeding flags, and per-instruction CPU profile gating (`cx8`/`cx16`/`rdrand`/`rdseed`) with ModRM-first `0F C7` dispatch (§2.11, §6.9).

TC-484 (ADR-0291) adds the Phase 9 embedding features on the same engine: deterministic timing counters (`RDTSC` `0F 31`, `RDTSCP` `0F 01 F9`, `RDPMC` `0F 33`), hint and undefined-instruction forms (`PAUSE` `F3 90`, `UD2` `0F 0B`), extended control registers (`XGETBV` `0F 01 D0`, `XSETBV` `0F 01 D1`), legacy system entry (`SYSENTER` `0F 34`, `SYSEXIT` `0F 35` via `EXEC_TRAP_SYSCALL` in all modes), canonical 512-byte `FXSAVE`/`FXRSTOR` (`0F AE /0`, `/1`), and per-instruction CPU profile gating (`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`) with ModRM-first `0F 01`/`0F AE` dispatch (§2.12, §6.10). TC-488 (ADR-0292) adds Phase 10: the remaining core `0F AE` members (`LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH` gated on `sse2`, `LDMXCSR`/`STMXCSR` gated on `sse` with canonical `0x00001F80`), `F3 0F` bit-manipulation instructions (`POPCNT` `B8`, `TZCNT` `BC`, `LZCNT` `BD`), and `MOVBE` (`0F 38 F0/F1`) (§6.11). TC-489 (ADR-0293) adds Phase 11: `CLFLUSHOPT`/`CLWB` (`66 0F AE /7`, `/6`, gated on `sse2`), `CRC32` (`F2 0F 38 F0/F1`, Castagnoli `0x82F63B78`, gated on `sse42`), and `ADCX`/`ADOX` (`66/F3 0F 38 F6`, `CF`/`OF` only, gated on `adx`) (§6.12). TC-490 (ADR-0294) adds Phase 12: `ENDBR64`/`ENDBR32` (`F3 0F 1E FA/FB`, gated on `cet`), `SERIALIZE` (`0F 01 E8`, gated on `serialize`), `RDPID` (`F3 0F C7 /7`, returning deterministic `0`, gated on `rdpid`), and bounds-checked `PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1` (`0F 18 /0..3`, `0F 0D /1..2`, gated on `sse`/`prefetchw`/`prefetchwt1`). TC-492 (ADR-0295) adds Phase 13: multi-byte `NOP r/m` (`0F 1F /0`, `CPU_FEAT_I686`, decode-and-skip with no memory access), `CLDEMOTE` (`0F 1C /0`, `cldemote`) and 3DNow! `PREFETCH` (`0F 0D /0`, `amd3dnow`) as bounds-checked 1-byte no-ops, and baseline `WAIT`/`FWAIT` (`9B`). TC-493 (ADR-0296) adds Phase 14: a minimal VEX 3-byte (`C4`) GPR prefix decoder (32/64-bit modes, map `0F38`, `L=0`, `pp=0`) and `BMI1` (`ANDN`/`BEXTR`/`BLSR`/`BLSMSK`/`BLSI`, gated on `bmi1`). TC-494 (ADR-0297) adds Phase 15: VEX3 map `0F3A`/`pp` extension and `BMI2` (`BZHI`/`PEXT`/`PDEP`/`MULX`/`SHLX`/`SARX`/`SHRX`/`RORX`, gated on `bmi2`). TC-546 (ADR-0316) adds Phase 16: 64-bit `fs_base`/`gs_base` registers in `ExecCpu` and `TatumEmbedCpuState` (`struct_size`-compatible append), `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`, 64-bit only, gated on `fsgsbase`), and 64-bit `FS:`/`GS:` (`0x64`/`0x65`) segment-override prefixes. TC-547 (ADR-0317) adds Phase 17: near indirect `CALL r/m` (`FF /2`), `JMP r/m` (`FF /4`), `PUSH r/m` (`FF /6`), `POP r/m` (`8F /0`, post-increment `SP` for memory EA), and 64-bit `MOVSXD` (`0x63`). TC-548 (ADR-0318) adds Phase 18: the idempotent `0x67` address-size override prefix across 16/32/64-bit modes (`StepMode.addr_w`, `decode_modrm`, `moffs` `A0..A3`, `exec_string`, `XLAT`, `LOOPcc`, `JCXZ`/`JECXZ`/`JRCXZ`), with `CPU_FEAT_I386` gating in 16-bit mode and 64 KiB segment-limit enforcement in segmented 16-bit mode. TC-549 (ADR-0319) adds Phase 19: segmented 16-bit real-mode far control flow (`9A` `CALL ptr16:16`, `EA` `JMP ptr16:16`, `FF /3` `CALL m16:16`, `FF /5` `JMP m16:16`, `CB` `RETF`, `CA` `RETF imm16`), keeping flat 16-bit, 32-bit, and 64-bit modes rejected. TC-550 (ADR-0320) adds Phase 20: segmented 16-bit real-mode `LDS`/`LES` (`C5`/`C4`, leaving 32/64-bit `C4` routed to VEX3 unchanged) and `i80186`-gated string port I/O `INS`/`OUTS` (`6C..6F`) with `REP`/`DF`/`0x67` support. TC-551 (ADR-0321) adds Phase 21: 16/32-bit 8086 BCD/decimal adjust (`DAA` `27`, `DAS` `2F`, `AAA` `37`, `AAS` `3F`, `AAM imm8` `D4 ib`, `AAD imm8` `D5 ib`), rejecting 64-bit mode and routing `AAM 0` through `#DE`. TC-552 (ADR-0322) adds Phase 22: 16/32-bit `0x82` (group-1 `r/m8, imm8` alias for `0x80`), 16/32-bit `i80186`-gated `BOUND` (`0x62`, `#BR` vector 5 in segmented 16-bit, `EXEC_ERR_UNSUPPORTED` in flat/32-bit), `INT1`/`ICEBP` (`0xF1`, via `int_deliver` vector 1), and segmented 16-bit `i386`-gated `LSS` (`0F B2`). TC-553 (ADR-0323) adds Phase 23: near `Jcc rel16` (`0F 80..8F` in 16-bit mode gated on `i386` and `66`-prefixed 32-bit mode, masking target IP to `0xFFFF`), `MOVNTI` (`0F C3`, `sse2`-gated, memory-only, rejecting `0x66`/`LOCK`/`REP`), and `UD1`/`UD0` (`0F B9`/`0F FF`, `i80186`-gated, routed through `raise_ud`). TC-565 (ADR-0325) adds Phase 24: segmented 16-bit `i386`-gated `LFS`/`LGS` (`0F B4/B5`, `m16:16` into `seg_cache[4/5].sel` and `fs_base`/`gs_base`), `PUSH`/`POP FS`/`GS` (`0F A0/A1/A8/A9`, with `exec_i_pm_load_seg` checks in PM32), and segmented 16-bit `0x64`/`0x65` `FS:`/`GS:` prefixes using `seg_cache[4/5].sel << 4` in `exec_i_seg_lin`; `SHLD`/`SHRD` (`0F A4/A5/AC/AD`) were already implemented in Phase 7 (`ADR-0289`) and ADR-0325 D1 defers to that rule, including its `CF = 0` convention for the SDM-undefined 16-bit `count > 16` region.

TC-566 (ADR-0326) adds Phase 25 segment-register completion on the same engine: `0x8C`/`0x8E` accept ModRM reg fields 4/5 (FS/GS), with the selector read from `seg_cache[4/5].sel`, `0x8C` register destinations written at `md.width` via `exec_i_op_set` (zero-extended; memory destinations stay `m16`; fixes `BUG-098` and supersedes `ADR-0286` D3 rule 3's fixed 16-bit register write), and `0x8E` syncing `fs_base`/`gs_base` from `seg_cache[4/5].base` after a long-mode descriptor load (segmented 16-bit non-PM loads set `fs_base`/`gs_base = sel << 4`); protected-mode 32-bit `LSS`/`LFS`/`LGS` (`0F B2/B4/B5`, `m16:32` and `66` `m16:16`) read the far pointer with `exec_i_mem_get`, load the descriptor through `exec_i_pm_load_seg`, deliver `#GP`/`#NP`/`#SS` with the selector as error code through `exec_i_pm_raise_exc`, and write the destination register only after the descriptor check passes; 64-bit mode executes `PUSH`/`POP FS`/`GS` (`0F A0/A1/A8/A9`, 8-byte slot, `66` 2-byte slot, LM selector load syncing `fs_base`/`gs_base`) and raises architectural `#UD` via `exec_i_raise_ud` for the invalid `PUSH`/`POP ES`/`CS`/`SS`/`DS` (`06/0E/16/1E`, `07/17/1F`). Flat 32-bit non-PM and 64-bit `LSS`/`LFS`/`LGS` far-pointer forms remain `EXEC_ERR_UNSUPPORTED` (`ADR-0326` "Not in this batch").

[ADR-0324](adr/0324-system-mode-x86-emulation-and-emu-bus.md) (L3, `Accepted` 2027-01-02) authorizes clean-room, pure-C11, deterministic system-mode x86-64 emulation across **M0–M5** (M1 `src/exec.c` modular split + optional Bochs black-box diff; M2 32-bit protected mode & unified exceptions; M3 paging; M4 64-bit long-mode system state; M5 isolated PC chipset/device bus under `src/emu/`). M6 (SoftFloat, x87, MMX, SSE, AVX), GUI backends, JIT, third-party runtime dependencies, and bundled BIOS binaries remain out of scope.

TC-562 delivers the ADR-0324 M5 optional Local APIC as a clean-room xAPIC device (`src/emu/emu_apic_local.*`, hand-derived from Intel SDM Vol. 3 Ch. 12): 16-byte (128-bit) register stride in a caller-mapped 4 KiB MMIO page (default base `0xFEE00000`), SVR enable gating, TPR/PPR priority filtering with in-service masking, EOI, ICR self/destination-field delivery in the single-core model, LVT entries, and a deterministic APIC timer driven only by `emu_bus_tick` cycles. Delivery follows the M5a device convention: the device records pending vectors in IRR and the host injects them. It also adds generic `ExecCpu` MMIO routing (`exec_set_mmio_cb()` consulted at the top of the unified `exec_i_mem_get`/`exec_i_mem_put` accessors, `emu_bus_attach_mmio()` wiring bus MMIO ranges): misses keep the ordinary memory path byte-for-byte unchanged.

TC-563 completes the APIC subsystem with a clean-room 82093AA-compatible I/O APIC (`src/emu/emu_apic_io.*`): indirect `IOREGSEL`/`IOWIN` register access in a caller-mapped 4 KiB MMIO page (default base `0xFEC00000`), `IOAPICID`/`IOAPICVER`/`IOAPICARB`, and 24 redirection entries (`IOREDTBL`) carrying vector, delivery mode, polarity, trigger mode, mask, and physical destination ID (bits 63:56). Input pins (`emu_apic_io_raise_pin`/`lower_pin`) translate through the unmasked, matching-destination entry and forward to the attached Local APIC; level-triggered entries record Remote IRR status and re-assert while set is dropped. Message-based EOI broadcast (level-triggered re-arm loop) and logical destination mode are documented non-goals of the single-core deterministic model.

TC-564 extends the public `exec_inject_irq` embedding API from segmented 16-bit real mode to 32-bit protected mode and 64-bit long mode, closing the delivery outlet for the TC-562/TC-563 APIC subsystem in every system mode. PM/LM injection delivers through the existing M2/M4 IDT machinery (`exec_i_pm_deliver_vec`, LM dispatched internally) with hardware-interrupt semantics (`is_sw_int=false`: gate DPL not checked; IF cleared by interrupt gates, preserved by trap gates); a successful `#DF` escalation is reported as success, a double failure halts the CPU and returns `EXEC_ERR_TRIPLE_FAULT`; the segmented-16-bit and flat-mode paths are byte-for-byte unchanged.

### 1.2 Explicit non-goals

| Not doing | Reason |
| --- | --- |
| JIT / calling host CPU execution | ADR-0112 §3: cross-platform determinism (INV-08) cannot be guaranteed |
| Vector instructions (MMX/SSE/AVX/VEX/EVEX) | ADR-0112 §2 item 4: phased rollout, integers first |
| System I/O, interrupts, protected mode, paging | Baseline `ExecCpu` uses host port/trap callbacks and real-mode IVT delivery (`ADR-0285`–`ADR-0287`). Clean-room protected mode, paging, long-mode system state, and the isolated `src/emu/` PC device bus are authorized and delivered under **M0–M5** per [ADR-0324](adr/0324-system-mode-x86-emulation-and-emu-bus.md) (implemented in TC-554–TC-563, including generic MMIO routing, the xAPIC Local APIC, and the I/O APIC) |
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
- **No partial failed-step state change**: before the first byte of a multi-byte store is written, the full width is range-checked and recorded in the embedded per-step write log (`step_writes`, capacity 4096 bytes per ADR-0287 D3, zero heap allocation). Any non-`EXEC_OK` exit restores the logged `old_byte`s directly and restores `gpr[]`/`seg[]`/`flags`/`ip`/`halted` from the pre-step snapshot, so failed steps are fully side-effect-free.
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
- `exec_inject_irq(cpu, vector)` (exposed as `tatum_embed_cpu_inject_irq`) delivers one interrupt between instructions. In segmented 16-bit mode it uses the real-mode IVT. In 32-bit protected mode and 64-bit long mode (TC-564) it delivers through the M2/M4 IDT machinery with `is_sw_int=false` (hardware interrupts bypass gate DPL, SDM Vol. 3 Ch. 6); IF clearing follows the gate type (interrupt gate 0xE clears, trap gate 0xF preserves). It returns `EXEC_ERR_IRQ_MASKED` (`7`, `TATUM_EMBED_EXEC_IRQ_MASKED`, message `interrupt masked by IF=0`) when `IF == 0` with zero state change (a halted CPU stays halted), `-1` for NULL, vector outside `0..255`, flat (non-PM) mode or re-entry, and `EXEC_OK` after delivering the frame, clearing `halted` (waking `HLT`), committing write callbacks and updating IP/CS/EFLAGS/SP plus segment caches and CPL on privilege transitions. Delivery escalation follows the M2b bounded model: a primary failure re-enters through the `#DF` gate and a successful `#DF` delivery is reported as `EXEC_OK` (a gate frame was entered); if both fail, delivery halts the CPU and the API returns `EXEC_ERR_TRIPLE_FAULT` with the terminal state left in place. It never changes `insn_count`/`cycle_count`. Re-entrant `step`/`inject_irq` from callbacks is rejected.
- `EXEC_ERR_HALTED` is now enforced in 32/64-bit modes as well as 16-bit mode (checked before fetch, zero state change).

### 2.5 Deterministic counters (TC-478 / ADR-0285 D4)

- `ExecCpu.insn_count` counts successful steps; `ExecCpu.cycle_count` approximates cycles deterministically as `1 + data-memory bytes + port accesses` per successful step. Data-memory bytes count ModRM data operands, stack reads/writes, and the 6 stack bytes plus 4 raw IVT bytes of IVT delivery (instruction fetch bytes are not counted). Each executed port access adds 1. `exec_insn_count`/`exec_cycle_count` (exposed as `tatum_embed_cpu_insn_count`/`cycle_count`) return 0 on NULL.
- Failed steps never advance either counter. Reset zeroes both counters.

### 2.6 Architectural state snapshot (TC-478 / ADR-0285 D5)

- `TatumEmbedCpuState` holds `struct_size`, `bits`, `ip`, `flags` (low 16 bits), `gpr[16]` (raw 64-bit slots), `seg[4]`, `halted`, `insn_count` and `cycle_count`. `tatum_embed_cpu_state_init` zeroes the struct and sets `struct_size = sizeof(TatumEmbedCpuState)`.
- `struct_size` follows the config convention: `0` means the current size; a smaller non-zero size reads/writes only that many leading bytes (missing trailing fields read as zero for `set_state` and are not written by `get_state`); larger than `sizeof` is rejected with `-1`.
- `tatum_embed_cpu_set_state` validates `bits == handle bits` and `halted` in `{0, 1}`, masks `ip` to the mode width, copies `gpr`/`seg` raw, and rejects calls during a step/callback (`in_step`) with `-1` and no state change. Memory, profile, segmented mode, A20, callbacks and `initial_sp` are host-owned and untouched by `get_state`/`set_state`; reset preserves callbacks and zeroes counters.

### 2.7 Phase 4 instruction semantics (TC-479 / ADR-0286)

- **Integer ALU completion**: `AND`/`OR`/`XOR` (`08..0D`, `20..25`, `30..35`), `TEST` (`84/85`, `A8/A9`, `F6 /0 /1`, `F7 /0 /1`), `NOT` (`F6 /2`, `F7 /2`), `NEG` (`F6 /3`, `F7 /3`), `SHL`/`SHR`/`SAR` (`C0/C1`, `D0/D1`, `D2/D3` with `/4`, `/5`, `/7`), `LEA` (`8D /r`) and group-1 immediates (`80 /0 /1 /4..7`, `81`, `83`). Logic/test flags clear `CF`/`OF`, derive `SF`/`ZF`/`PF` from the result and leave `AF` unchanged; `NOT` leaves all flags unchanged; `NEG` uses the `SUB 0 - operand` flags with `CF = (operand != 0)`. Shift counts are masked to 5 bits (6 for 64-bit operands); a zero count leaves value and flags untouched (the destination is still accessed), `CF` is the last bit shifted out, `SF`/`ZF`/`PF` follow the result, `AF` is unchanged, and `OF` updates only for count 1 (`SHL`: `MSB(result) ^ CF`; `SHR`: `MSB(original)`; `SAR`: 0). Counts at or above the operand size follow the same per-bit simulation (`SHL`/`SHR` result 0, `SAR` sign fill). `LEA` writes the effective address computed by `decode_modrm` at `md.width` and adds no data bytes. `ADC`/`SBB`, rotates (`/0..3`, `/6`), `F6/F7 /4..7` and the `LEA` register form returned `EXEC_ERR_UNSUPPORTED` with zero state change in this batch (ADC/SBB, rotates `/0..3` and `F6/F7 /4..7` are added by TC-480, §2.8; rotate `/6` and the `LEA` register form remain unsupported).
- **`PUSHF`/`POPF`** (`9C`/`9D`): stack slot is `md.stack_w` (2 in 16-bit mode or with `66`, 4 in 32-bit, 8 in 64-bit); `PUSHF` pushes the 16-bit `FLAGS` zero-extended; `POPF` writes the popped low 16 bits into `FLAGS` (all 16 modeled bits including `IF`/`TF`/`DF`, no privilege checks) and advances `SP` by the slot width. Cycle = `1 + slot`.
- **`INTO`** (`CE`): `OF=0` is a one-byte no-op; in 64-bit mode the opcode is invalid (`EXEC_ERR_UNSUPPORTED`, zero state change); with `OF=1` it behaves like `INT 4` through the shared `int_deliver` helper (trap hook first with `EXEC_TRAP_INT` vector 4, else segmented 16-bit IVT frame with the next `IP`, else unsupported).
- **Segment registers**: `8C /r` (`MOV r/m16, Sreg`) and `8E /r` (`MOV Sreg, r/m16`) always use a 16-bit operand regardless of `66`/`REX.W`; `8C` accepts reg 0..3, `8E` accepts ES/SS/DS (reg 1 CS load is unsupported), and FS/GS/reserved reg fields return `EXEC_ERR_UNSUPPORTED`. (Partially superseded by `ADR-0326` D1/D3: reg fields 4/5 execute as FS/GS, `8C` register destinations are written at operand size, and 64-bit `PUSH`/`POP Sreg` raise `#UD`; see §1.1.) `PUSH ES/CS/SS/DS` (`06/0E/16/1E`) and `POP ES/SS/DS` (`07/17/1F`) exist in 16/32-bit modes only (64-bit returns `EXEC_ERR_UNSUPPORTED`); they push/pop the 16-bit segment value zero-extended to `md.stack_w`, and loading `SS` does not model the one-instruction interrupt shadow. FS/GS forms remain out of scope.
- **Real-mode `#UD` delivery** (`EXEC_ERR_FAULT = 8`, `TATUM_EMBED_EXEC_FAULT`): all `#UD` sites (the mode-baseline profile gate, the `CPUID` `i486` gate, the Phase 6 per-instruction gates, §2.9, and the Phase 7 per-instruction gates, §2.10) route through `raise_ud(c, snap_ip, &new_ip)`. In segmented 16-bit mode the fault is delivered through IVT vector 6 (`FLAGS`/`CS`/faulting instruction start `snap_ip` pushed on the `SS` stack, `IF`/`TF` cleared, `IP`/`CS` loaded from `IVT[6]`), ignoring `IF` and never consulting the trap hook; the step returns `EXEC_ERR_FAULT`, commits the 6 frame bytes to the write callbacks (first-touch order) and leaves `insn_count`/`cycle_count` unchanged. Flat and 32/64-bit modes keep `EXEC_ERR_UD` with zero state change. Stack bounds failure returns `EXEC_ERR_MEM_RANGE` with full rollback and zero callbacks; off-whitelist opcodes and invalid forms never deliver.

### 2.8 Phase 5 instruction semantics (TC-480 / ADR-0287)

- **`ADC`/`SBB`/`XCHG`**: `ADC`/`SBB` use the 0/1 carry/borrow-in for `CF`/`OF`/`SF`/`ZF`/`PF`/`AF` and cover the full `00..05`/`10..15`/`18..1D`/`28..2D`/`38..3D` families plus group-1 `/2` `/3`; `XCHG` covers `86/87` and `90+r` (`90` with `REX.B` set is `XCHG r8..r15, rAX`; `90` without `REX.B` stays `NOP`; flags unchanged).
- **`MUL`/`IMUL`/`DIV`/`IDIV`**: `F6/F7 /4`..`/7` compute the double-width product or divide the implicit `DX:AX`/`EDX:EAX`/`RDX:RAX` pair; `CF=OF` report whether the high half is non-zero (unsigned) or not the sign extension of the low half (signed). 64-bit multiply/divide use portable C11 helpers (`mul_u64`, `mul_s64`, `div_u128_u64`, `div_s128_s64`) with no `__int128`. `#DE` (zero divisor or quotient overflow, including signed overflow) raises fault vector 0 with the faulting instruction start as pushed `IP`; segmented 16-bit mode delivers through the IVT and returns `EXEC_ERR_FAULT`, while flat/32/64-bit modes return `EXEC_ERR_DIVIDE` (`9`, message `divide error (no real-mode IVT delivery)`) with zero state change. Operand-read bounds errors and truncation take precedence over `#DE`.
- **Conversions and flags**: `98`/`99` are `CBW`/`CWD`, `CWDE`/`CDQ` or `CDQE`/`CQO` according to `md.width` (16, 32, or `REX.W` 64; `66` selects the 16-bit form); `CLC`/`STC`/`CMC` (`F8`/`F9`/`F5`) change only `CF`.
- **Rotates**: `C0/C1`, `D0/D1`, `D2/D3` `/0..3` implement `ROL`/`ROR`/`RCL`/`RCR`; the count is masked to 5 bits (6 for 64-bit), then `RCL`/`RCR` reduce it modulo `(operand size + 1)`. A zero count leaves value and flags unchanged (the destination is still accessed); `CF` is the last bit rotated out, `SF`/`ZF`/`AF`/`PF` are unchanged, and `OF` updates only for count 1 (`ROL`/`RCL`: `MSB(result) ^ CF`; `ROR`/`RCR`: `MSB(result) ^ MSB-1(result)`). `/6` and `REX.R` remain unsupported.
- **Strings and `REP`**: `F2`/`F3` prefixes are parsed in all modes (16-bit included; the last prefix wins) and accepted only on `A4..A7`/`AA..AF`; any other opcode returns `EXEC_ERR_UNSUPPORTED` with zero state change. `CLD`/`STD` toggle `DF`; `MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS` use the mode address width (`SI`/`DI`/`CX` 16/32/64), the operand width (`md.width`; byte forms 1), `DS` (or a segmented 16-bit override) as source and `ES` as destination, and advance/retreat by the operand width. Non-`REP` forms execute once regardless of `CX`; `REP` with count 0 performs no memory access; `F3` repeats `CMPS`/`SCAS` while `ZF=1`, `F2` while `ZF=0`, and `MOVS`/`STOS`/`LODS` unconditionally. `CMPS`/`SCAS` set flags per comparison; the other string instructions leave flags unchanged. One `REP` instruction counts as one instruction with cycle count `1 + data bytes`; the write log capacity is 4096 bytes (a `rep stosw` of 4000 bytes fits, 4097+ fails with `EXEC_ERR_UNSUPPORTED` and full rollback).
- **Loops and `RET imm16`**: `E0`/`E1`/`E2` (`LOOPNE`/`LOOPE`/`LOOP`) decrement the mode-width counter without touching flags and branch on `rel8` when the new count is non-zero (and `ZF=0`/`ZF=1` for `E0`/`E1`); `E3` (`JCXZ`/`JECXZ`/`JRCXZ`) branches on `rel8` when the counter is zero without modifying it; `C2` pops the return address at `md.stack_w` and adds the zero-extended `imm16` to `SP`; `RETF` (`CB`/`CA`) stays unsupported.

### 2.9 Phase 6 instruction semantics (TC-481 / ADR-0288)

- **8086 baseline extras**: `LAHF` (`9F`) writes `AH = SF:ZF:0:AF:0:PF:1:CF` (bit 7 `SF`, bit 6 `ZF`, bit 5 `0`, bit 4 `AF`, bit 3 `0`, bit 2 `PF`, bit 1 `1`, bit 0 `CF`), ignoring `REX`; `SAHF` (`9E`) loads `SF`/`ZF`/`AF`/`PF`/`CF` from `AH[7,6,4,2,0]` and leaves `OF`/`TF`/`IF`/`DF` unchanged; `XLAT`/`XLATB` (`D7`) reads `AL = [seg:BX/EBX/RBX + AL]` at the mode address width (16-bit offset wrap, default `DS`, segmented 16-bit honors a segment-override prefix; flat/32/64-bit use the computed offset as linear address) and counts 1 data byte. All three are baseline for every mode (64-bit included; no `LAHF_LM` gate) and leave other flags unchanged.
- **`PUSHA`/`POPA`** (`60`/`61`): 16/32-bit modes only; 64-bit returns `EXEC_ERR_UNSUPPORTED` with zero state change. Operand width `md.width` (2 in 16-bit or with `66`, else 4), stack slot `md.stack_w`, stack-pointer width `sp_w = md.bits == 16 ? 2 : 8` (16-bit wrap). `PUSHA` pushes `AX`/`EAX`, `CX`/`ECX`, `DX`/`EDX`, `BX`/`EBX`, the original `SP`/`ESP` (value before the instruction), `BP`/`EBP`, `SI`/`ESI`, `DI`/`EDI`; `POPA` pops `DI`, `SI`, `BP`, discards the `SP` slot, then `BX`, `DX`, `CX`, `AX`. Flags unchanged; 8 slots (`8 × md.stack_w` data bytes) go through the write log.
- **`PUSH imm`** (`6A ib`, `68 iw/id`): `6A` reads one byte; `68` reads 2 bytes when `md.width == 2` and 4 bytes otherwise (sign-extended to 64 bits in 64-bit mode); the value is sign-extended to `md.stack_w` and pushed at `md.stack_w`. Flags unchanged.
- **`ENTER`/`LEAVE`** (`C8 iw ib` / `C9`): frame width is `md.stack_w` (8 in 64-bit mode, 2 with `66`). `ENTER`: `alloc = imm16`, `level = imm8 & 31`; push `BP`/`EBP`/`RBP`; `frame_temp = SP`; if `level > 0`, repeat `level - 1` times `BP = (BP - md.stack_w)` masked to the frame width and push the `md.stack_w`-byte value at `BP` (via the `SS`-relative stack helper in segmented 16-bit mode), then push `frame_temp`; set `BP = frame_temp`; `SP -= alloc` (16-bit wrap). Worst case `level == 31` writes `(1 + 30 + 1) × 8 = 256` bytes, inside the 4,096-byte log. `LEAVE`: `SP := BP`, pop `md.stack_w` bytes into `BP`, `SP += md.stack_w`. Flags unchanged.
- **Two-/three-operand `IMUL`** (`0F AF /r`, `69 iw/id`, `6B ib`): destination `rm.reg` at `md.width` (2/4/8; no 8-bit form) receives the signed low half of the product; `69` reads 2 immediate bytes when `md.width == 2` and 4 bytes otherwise (sign-extended to 64 bits in 64-bit mode), `6B` reads one byte sign-extended to `md.width`. `CF = OF = 1` when the full signed product does not fit `md.width` (upper half not the sign extension of the low half); `SF`/`ZF`/`AF`/`PF` stay unchanged. 64-bit products use `mul_s64`; 16/32-bit use `int64_t`.
- **`MOVZX`/`MOVSX`** (`0F B6/B7/BE/BF`): destination `rm.reg` at `md.width` (16, 32 or `REX.W` 64; `66` selects 16); source width 1 (`B6`/`BE`) or 2 (`B7`/`BF`) independent of `md.width`; register source follows the normal 8-bit bank rules (`AH`–`BH` without `REX`, `R8B`–`R15B` with `REX`); `B6`/`B7` zero-extend, `BE`/`BF` sign-extend; flags unchanged. The 16-bit `0F` rejection is narrowed so these five opcodes decode in 16-bit mode too.
- **Per-instruction CPU profile gating** (`GATE_FEAT` macro in `exec_step_core`, ADR-0288 D4): `CPU_FEAT_I80186` is required for `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9`; `CPU_FEAT_I386` for `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF`; `9E`/`9F`/`D7` need only the mode baseline. The gate runs immediately after the opcode (and the `0F` second byte) is fetched, before ModRM/immediate fetch and operand memory access: opcode-byte truncation still returns `EXEC_ERR_TRUNCATED`, while on a too-old profile missing ModRM/immediate bytes return `#UD`/`EXEC_ERR_UD` (or the delivered vector-6 frame) instead; the mode-invalid 64-bit `60`/`61` returns `EXEC_ERR_UNSUPPORTED` before the gate. `CPUID`'s `i486` check uses the same macro. With `profile == NULL` or `"all"` no gate applies.

### 2.10 Phase 7 instruction semantics (TC-482 / ADR-0289)

- **Condition materialisation**: `SETcc` (`0F 90..9F /0`) evaluates the SDM `Jcc` condition table from `CF`/`PF`/`ZF`/`SF`/`OF` and writes `cond ? 1 : 0` as one byte to the `r/m8` destination (byte-register bank: `AH`–`BH` without `REX`, `SPL`–`DIL`/`R8B`–`R15B` with `REX`; `66`/`REX.W` do not change the byte operand). A non-`/0` ModRM reg field (including `REX.R`) returns `EXEC_ERR_UNSUPPORTED` after decoding with zero state change. `CMOVcc` (`0F 40..4F /r`) always reads the `r/m` source at `md.width` and writes `rm.reg` only when the condition holds; flags stay unchanged in both forms.
- **Bit test and scan**: `BT`/`BTS`/`BTR`/`BTC` (`0F A3/AB/B3/BB /r`, `0F BA /4..7 ib`) set `CF` to the original bit and (except `BT`) update that bit. The bit index is masked modulo the operand size. For a register destination the bit index is masked; for a memory destination the SDM Vol.1 §3.1.2.5 bit-string rule applies: `delta = (signed bit offset) >> 4/5/6`, the adjusted word address is `addr + delta * md.width` (16-bit modes wrap the offset to 16 bits, segmented translation keeps the segment), and the bit index is the low 4/5/6 bits of the offset. `0F BA` with reg outside `4..7` (including `REX.R`) returns `EXEC_ERR_UNSUPPORTED` after decoding. `BSF`/`BSR` (`0F BC/BD /r`) write the least/most significant set-bit index; a zero source sets `ZF=1` and leaves the destination unchanged; only `ZF` changes.
- **Double-width shifts**: `SHLD` (`0F A4 imm8`, `0F A5 CL`) and `SHRD` (`0F AC imm8`, `0F AD CL`) shift the `2 × md.width` concatenation of destination and source. The count is masked to 5 bits (6 for 64-bit operands); a masked count of 0 accesses the destination (including memory data bytes) but leaves the value and flags unchanged. For `count <= width` the result is the standard concatenation shift with `CF` equal to the last bit shifted out; for 16-bit counts `17..31` the deterministic 2×width continuation yields `SHLD: (src << (count - 16)) & 0xFFFF`, `SHRD: (src >> (count - 16)) & 0xFFFF`, with `CF = 0`. `SF`/`ZF`/`PF` follow the result, `AF` is unchanged, and `OF` updates only for count 1 (`SHLD`: `MSB(result) ^ CF`; `SHRD`: `MSB(original dest) ^ MSB(result)`).
- **Exchange and byte swap**: `XADD` (`0F C0/C1 /r`) computes `sum = dst + src` at width `1`/`md.width`, writes `sum` to the destination and the original destination to `rm.reg`, with the six arithmetic flags as `ADD`. `CMPXCHG` (`0F B0/B1 /r`) compares the accumulator (`AL`/`AX`/`EAX`/`RAX`) with the destination using `CMP` flags; on equality it writes `rm.reg` to the destination, otherwise it writes the destination to the accumulator and leaves memory untouched (no write callback). `BSWAP` (`0F C8..CF`) reverses the bytes of `md.width` (4 or 8); `md.width == 2` (16-bit mode without `66`, or `66` in 32-bit mode) returns `EXEC_ERR_UNSUPPORTED` before the gate; flags are unchanged.
- **Per-instruction CPU profile gating** (ADR-0289 D5): `CPU_FEAT_I386` is required for `SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `CPU_FEAT_I486` for `XADD`/`CMPXCHG`/`BSWAP` and `CPU_FEAT_I686` for `CMOVcc`. The gate runs right after the `0F` second opcode byte is fetched and before `DECODE_RM`/immediate fetch, so on a too-old profile missing ModRM/immediate bytes and memory bounds are not reached and the step returns `#UD`/`EXEC_ERR_UD` (or delivers vector 6 and returns `EXEC_ERR_FAULT` in segmented 16-bit mode); `BSWAP` with `md.width == 2` returns `EXEC_ERR_UNSUPPORTED` before the gate. The gates use the existing `CpuDef` keys: `tools/cpus.dat` models `i486` over `i386` and `i686` over `i586`; note the `pentium` profile lists `cx8` whose parent is `i686`, so its feature closure contains `i686` (the i586-only boundary is exercised with `k5`). With `profile == NULL` or `"all"` no gate applies.

### 2.11 Phase 8 instruction semantics (TC-483 / ADR-0290)

- **`LOCK` prefix (`F0`)**: parsed in the prefix loop in every mode (16/32/64-bit, before or after `66`/`REX`/segment overrides/`F2`/`F3`; repeated `F0` is harmless). It is a single-threaded ordering hint with no atomicity model: a locked instruction produces the same registers, flags, memory bytes, write callbacks, `insn_count` and `cycle_count` as its unlocked form. `F0` is accepted only on the lockable memory forms already in the whitelist (mirroring `lock_allowed_mnemonic` + the AS170 memory-first rule in `src/lang_asm_names.c`): `ADD`/`OR`/`ADC`/`SBB`/`AND`/`SUB`/`XOR` `r/m, r` (`00/01`, `08/09`, `10/11`, `18/19`, `20/21`, `28/29`, `30/31`), group-1 immediates `80/81/83` `/0..6` (not `/7` CMP), `XCHG` `86/87` memory forms, `INC`/`DEC` `FE/FF`, `NEG`/`NOT` `F6/F7` `/2../3`, `0F AB/B3/BB` (not `A3` BT), `0F BA` `/5../7` (not `/4` BT), `0F C0/C1` XADD, `0F B0/B1` CMPXCHG, `0F C7 /1` CMPXCHG8B/16B. `F0` with any other opcode (or `0F` second byte, or sub-opcode such as `/7` CMP, `/0` TEST, `/4` MUL, `/4` BT, `/6` RDRAND, `/7` RDSEED), or with a register destination (`rm.mod == 3`, including `90+r` XCHG forms), returns `EXEC_ERR_UNSUPPORTED` with zero state change; a non-lockable opcode is rejected right after the opcode (or `0F` second) byte is fetched, before `DECODE_RM()`/immediate fetch and before any memory access. A lockable opcode on a too-old profile still runs its own gate first (right after the opcode bytes, before `DECODE_RM()`), so `#UD` wins over the register-destination rejection. `F0` followed by no opcode byte returns `EXEC_ERR_TRUNCATED`. `F0` with `F2`/`F3` is rejected (`EXEC_ERR_UNSUPPORTED`): string opcodes are not lockable and non-string opcodes fail the REP check.
- **`CMPXCHG8B` / `CMPXCHG16B`** (`0F C7 /1`): 64-bit form (`REX.W`, 64-bit mode only) is `CMPXCHG16B` (gate `CPU_FEAT_CX16`); all other modes/widths (16-bit, 32-bit, 64-bit without `REX.W`, or with `66`) are `CMPXCHG8B` (gate `CPU_FEAT_CX8`). The destination must be memory (`rm.mod != 3`; register form returns `EXEC_ERR_UNSUPPORTED` after decoding). `CMPXCHG8B` compares the 32-bit views `EDX:EAX` with the 64-bit memory operand (low dword = `EBX`, high dword = `ECX` on equality); `CMPXCHG16B` compares 64-bit `RDX:RAX` with the 128-bit operand (low qword = `RBX`, high qword = `RCX` on equality). On equality `ZF=1` and the replacement pair is written as one 8/16-byte store (segmented 16-bit mode splits the 16-byte form into two `SS`-relative 8-byte writes with 16-bit offset wrap); on mismatch `ZF=0`, the memory operand is loaded into `EDX:EAX` (32-bit `reg_set(..., 4, ...)` writes keeping the upper 32 bits of `RDX:RAX` for `CMPXCHG8B`; full 64-bit writes for `CMPXCHG16B`), memory is untouched and no write callback is emitted. Only `ZF` changes; `CF`/`PF`/`AF`/`SF`/`OF` stay unchanged. Cycle = `1 + 2 × bytes` (`17` for `CMPXCHG8B`, `33` for `CMPXCHG16B`); the 8/16-byte read is bounds-checked before any change and a range crossing `mem_size` returns `EXEC_ERR_MEM_RANGE` with full rollback.
- **`RDRAND` / `RDSEED`** (`0F C7 /6`, `0F C7 /7`): register destination only (`rm.mod == 3`; memory form returns `EXEC_ERR_UNSUPPORTED` after the gate and full ModRM decode). Always succeeds with `CF=1` and `OF`/`SF`/`ZF`/`AF`/`PF=0`; `TF`/`IF`/`DF` and other unmodeled bits are preserved. The returned value is deterministic and host-independent: `x = snap_ip ^ (insn_count * 0x9E3779B97F4A7C15) ^ (cycle_count << 32) ^ (0xC7 << 8) ^ reg` with `reg = 6` for `RDRAND` and `7` for `RDSEED` (pre-step `insn_count`/`cycle_count`), then `x ^= x >> 30; x *= 0xBF58476D1CE4E5B9; x ^= x >> 27; x *= 0x94D049BB133111EB; x ^= x >> 31`, masked to `md.width` and written with `reg_set(c, rm.rm, md.width, x)` (`REX.B` extended registers supported; 16-bit mode or `66` masks to 16 bits and keeps upper slot bits). Cycle = 1. Gates: `CPU_FEAT_RDRAND` / `CPU_FEAT_RDSEED`.
- **`0F C7` dispatch and gate placement** (ADR-0290 D4.2): the form selector lives in the ModRM reg field, so the `0F C7` arm fetches the ModRM byte first (`NEED(1)`; a missing ModRM byte returns `EXEC_ERR_TRUNCATED` on every profile), computes `reg = ((mb >> 3) & 7) | (REX.R ? 8 : 0)`, rejects any other `/reg` value (including `REX.R` set) with `EXEC_ERR_UNSUPPORTED` right after the ModRM byte before any gate, runs the selected form's `GATE_FEAT`, and only then decodes SIB/displacement and validates `mod`. On a too-old profile missing SIB/displacement or out-of-range operands are therefore not reached (`#UD`/`EXEC_ERR_UD`, or vector-6 `EXEC_ERR_FAULT` in segmented 16-bit mode); on a profile with the required key they return `EXEC_ERR_TRUNCATED`/`EXEC_ERR_MEM_RANGE`. With `profile == NULL` or `"all"` no gate applies.

### 2.12 Phase 9 instruction semantics (TC-484 / ADR-0291)

- **Timing counters (`RDTSC` `0F 31`, `RDTSCP` `0F 01 F9`, `RDPMC` `0F 33`)**: deterministic counter reads using the pre-step snapshot counters (INV-08, time-travel replay safe): `RDTSC` (gate `i586`) writes `EDX:EAX = cycle_count`; `RDTSCP` (gate `rdtscp`) writes `EDX:EAX = cycle_count` and `ECX = 0`; `RDPMC` (gate `i686`) returns `cycle_count` for `ECX == 0`, `insn_count` for `ECX == 1`, and `EXEC_ERR_UNSUPPORTED` for any other selector. All three use 32-bit `reg_set(..., 4, ...)` writes (preserving upper 32 bits in 64-bit mode), leave flags unchanged, and increment `cycle_count` by 1.
- **`PAUSE` (`F3 90`) and `UD2` (`0F 0B`)**: the REP-on-non-string check is relaxed for `op == 0x90 && md.rep == 1 && !md.rex_b`; `PAUSE` gates `CPU_FEAT_SSE2` and executes as a no-op hint in all modes (`F2 90`, `F3 41..4F 90` and `F0 F3 90` stay `EXEC_ERR_UNSUPPORTED`). `UD2` gates `CPU_FEAT_I386` and routes through `raise_ud(c, snap_ip, &new_ip)` (flat `EXEC_ERR_UD` unchanged; segmented 16-bit vector-6 `EXEC_ERR_FAULT` with 6-byte frame).
- **`XGETBV` (`0F 01 D0`), `XSETBV` (`0F 01 D1`), `SYSENTER` (`0F 34`), `SYSEXIT` (`0F 35`)**: `XGETBV` (gate `xsave`) requires `ECX == 0` and writes the profile-derived `XCR0` mask in `EDX:EAX` (bit 0 `x87`, bit 1 `sse`, bit 2 `avx`, bits 5/6/7 `avx512f`; `0xE7` with no profile). `XSETBV` (gate `xsave`) validates `ECX == 0`, bit 0 set, no unsupported bits, AVX requiring SSE, and AVX-512 requiring SSE+AVX, and accepts valid writes as a no-op (invalid requests return `EXEC_ERR_UNSUPPORTED`). `SYSENTER`/`SYSEXIT` (gate `i686`) consult `c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0)` in all modes (non-zero advances `IP`; `NULL`/0 returns `EXEC_ERR_UNSUPPORTED`).
- **`FXSAVE`/`FXSAVE64` (`0F AE /0`) and `FXRSTOR`/`FXRSTOR64` (`0F AE /1`)**: memory operand only (`rm.mod != 3`; gate `fxsr`). `FXSAVE` bounds-checks the full 512-byte range before the first write and writes the canonical deterministic image (`FCW = 0x037F` at offset 0, `FTW = 0xFF` at offset 4, `MXCSR = 0x1F80` at offset 24, `MXCSR_MASK = 0xFFFF` at offset 28, all other bytes zero; `step_data_bytes = 512`, `cycle_count += 513`). `FXRSTOR` bounds-checks, reads and discards 512 bytes (`cycle_count += 513`) with no state change.
- **`0F 01` and `0F AE` ModRM-first dispatch** (ADR-0291 D3.4/D4.1): both arms fetch the ModRM byte before gating (`NEED(1)` -> `EXEC_ERR_TRUNCATED` on every profile); non-Phase-9 forms (`SGDT`/`SIDT`/`SWAPGS`/etc. on `0F 01`, `/2../7` fences/`CLFLUSH`/`LDMXCSR`/`STMXCSR` or `REX.R` on `0F AE`) return `EXEC_ERR_UNSUPPORTED` before any gate. `LOCK` (`F0`) is rejected on every Phase 9 opcode.

## 3. Register model

`ExecCpu` stores general-purpose registers internally at 64-bit width, and read/write width is determined by `bits`:

| bits | GPRs | Instruction pointer | Visible width |
| --- | --- | --- | --- |
| 16 | AX CX DX BX SP BP SI DI | IP | 16 bits; high 16/32 bits ignored |
| 32 | EAX ECX EDX EBX ESP EBP ESI EDI | EIP | 32 bits |
| 64 | RAX RCX RDX RBX RSP RBP RSI RDI + R8–R15 | RIP | 64 bits |

- In 16-bit mode the high-byte registers AH/CH/DH/BH are additionally available (ModRM register number 4–7 with an 8-bit operand).
- Segment registers `CS/DS/ES/SS` are 16 bits each, used only for `R` display, not in address computation.
- `FLAGS` holds the nine flags CF/PF/AF/ZF/SF/TF/IF/DF/OF; arithmetic/logic/shift/rotate instructions change CF/PF/AF/ZF/SF/OF, while control flags TF/IF/DF can be set directly via `R FLAGS=`, with `DF` also changed by `CLD`/`STD` and `IF` by `STI`/`CLI` (§2.8).
- `R` views/sets registers of the corresponding width in 32/64-bit state; TC-159's `T` reports `DB012` at those widths, and execution is available from TC-160 onward (see §6.2).

## 4. Flag semantics

Per SDM Vol.1 §3.4.3 and each instruction page's Flags Affected section:

- `ADD` / `ADC` / `SUB` / `SBB` / `CMP`: compute CF (unsigned carry/borrow, including the 0/1 carry/borrow-in for `ADC`/`SBB`), OF (signed overflow), SF (result's top bit), ZF (all zero), PF (even number of 1 bits in the low 8 bits), AF (low-nibble carry/borrow) by width.
- `INC` / `DEC`: change OF/SF/ZF/AF/PF, **not CF**.
- `MOV` / `XCHG` / `PUSH` / `POP` / `JMP` / `Jcc` / `CALL` / `RET` / `RET imm16` / `LOOP*` / `JCXZ` / `NOP` / `HLT` / `CBW`..`CQO`: no flag changes.
- `AND` / `OR` / `XOR` / `TEST`: `CF=0`, `OF=0`, `SF`/`ZF`/`PF` from the result; `AF` is undefined in the SDM and stays unchanged.
- `NOT`: no flag changes. `NEG`: flags as `SUB 0 - operand`, `CF = (operand != 0)`.
- `SHL` / `SHR` / `SAR`: `CF` = last bit shifted out, `SF`/`ZF`/`PF` from the result, `AF` unchanged; `OF` only for count 1 (`SHL`: `MSB(result) ^ CF`, `SHR`: `MSB(original)`, `SAR`: 0); masked count 0 leaves value and flags unchanged (SDM Vol.2 `SAL`/`SAR`/`SHL`/`SHR` pages).
- `ROL` / `ROR` / `RCL` / `RCR`: `CF` = last bit rotated out, `SF`/`ZF`/`AF`/`PF` unchanged; `OF` only for count 1 (`ROL`/`RCL`: `MSB(result) ^ CF`, `ROR`/`RCR`: `MSB(result) ^ MSB-1(result)`); masked/reduced count 0 leaves value and flags unchanged (§2.8).
- `SHLD` / `SHRD`: `CF` = last bit shifted out, `SF`/`ZF`/`PF` from the result, `AF` unchanged; `OF` only for count 1 (`SHLD`: `MSB(result) ^ CF`, `SHRD`: `MSB(original dest) ^ MSB(result)`); masked count 0 leaves value and flags unchanged (§2.10).
- `BT` / `BTS` / `BTR` / `BTC`: only `CF` changes (`CF` = original bit). `BSF` / `BSR`: only `ZF` changes (zero source sets `ZF=1` and leaves the destination unchanged) (§2.10).
- `SETcc` / `CMOVcc` / `BSWAP`: no flag changes. `XADD`: flags as `ADD` of destination and source. `CMPXCHG`: flags as `CMP` of accumulator and destination (§2.10).
- `CMPXCHG8B` / `CMPXCHG16B`: only `ZF` changes (`ZF=1` on equality, `ZF=0` otherwise); `CF`/`PF`/`AF`/`SF`/`OF` stay unchanged. `RDRAND` / `RDSEED`: `CF=1`, `OF`/`SF`/`ZF`/`AF`/`PF=0`, `TF`/`IF`/`DF` unchanged (§2.11). `LOCK` (`F0`) changes no flags of its own.
- `RDTSC` / `RDTSCP` / `RDPMC` / `PAUSE` / `XGETBV` / `XSETBV` / `SYSENTER` / `SYSEXIT` / `FXSAVE` / `FXRSTOR`: no flag changes (§2.12). `UD2`: unchanged on flat `EXEC_ERR_UD`; clears `IF`/`TF` on segmented 16-bit vector-6 `#UD` delivery.
- `MUL` / `IMUL`: `CF=OF` report overflow of the low half (unsigned: high half non-zero; signed: high half not the sign extension of the low half); `SF`/`ZF`/`AF`/`PF` unchanged. `DIV` / `IDIV`: flags unchanged on success; `#DE` raises vector 0. Two-/three-operand `IMUL` (`0F AF`, `69`, `6B`) follows the same `CF`/`OF` rule for the signed product at `md.width` and leaves `SF`/`ZF`/`AF`/`PF` unchanged (§2.9).
- `LAHF`: no flag changes; writes the fixed pattern `SF:ZF:0:AF:0:PF:1:CF` into `AH`. `SAHF`: loads only `SF`/`ZF`/`AF`/`PF`/`CF` from `AH`; `OF`/`TF`/`IF`/`DF` unchanged.
- `XLAT`/`XLATB`, `PUSHA`/`POPA`, `PUSH imm`, `ENTER`/`LEAVE`, `MOVZX`/`MOVSX`: no flag changes.
- `CLC` / `STC` / `CMC` change only `CF`; `CLD` / `STD` change only `DF`; `STI` / `CLI` change only `IF`.
- `CMPS` / `SCAS`: flags as `SUB` of the compared operands (last comparison under `REP`); `MOVS` / `STOS` / `LODS` leave flags unchanged.
- `LEA`, `PUSHF`, segment-register `MOV`/`PUSH`/`POP`, `INTO` with `OF=0`: no flag changes; `POPF` restores all 16 bits from the stack; `INTO` with `OF=1` clears `IF`/`TF` on IVT delivery like `INT`.
- `Jcc` uses the above flags per the condition table on SDM's `Jcc` page; `JCXZ`/`JECXZ`/`JRCXZ` test the mode-width counter (§2.8).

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
| `ADD` / `ADC` / `SBB` / `SUB` / `CMP` | `00..05`, `10..15`, `18..1D`, `28..2D`, `38..3D` | r/m↔r and accumulator immediate | per §4 (carry/borrow-in for ADC/SBB) |
| `INC` / `DEC` r16 | `40+r` / `48+r` | 16-bit short form only | per §4 (CF unchanged) |
| `INC` / `DEC` r/m8,r/m16 | `FE /0` · `FE /1` · `FF /0` · `FF /1` | ModRM memory forms | per §4 (CF unchanged) |
| `JMP rel8` / `rel16` | `EB cb` / `E9 cw` | signed relative displacement | unchanged |
| `Jcc rel8` | `70..7F cb` | JO/NO/JB/JAE/JZ/JNZ/JBE/JA/JS/JNS/JP/JNP/JL/JGE/JLE/JG | unchanged |
| `CALL rel16` / `RET` | `E8 cw` / `C3` | 16-bit stack | unchanged |
| `PUSH` / `POP` r16 | `50+r` / `58+r` | segment-register forms in §6.5 | unchanged |
| `AND` / `OR` / `XOR` / `TEST` | `08..0D`, `20..25`, `30..35`, `84/85`, `A8/A9`, `F6 /0 /1`, `F7 /0 /1` | r/m↔r, accumulator and r/m immediates | per §4 |
| `NOT` / `NEG` | `F6 /2` · `F7 /2`; `F6 /3` · `F7 /3` | group 3 | unchanged / per §4 |
| `SHL` / `SHR` / `SAR` | `C0/C1`, `D0/D1`, `D2/D3` | `/4`, `/5`, `/7` (rotates in §6.6); count mask 5 bits (6 for 64-bit) | per §4 |
| `LEA r, m` | `8D /r` | memory form only (`mod != 11`) | unchanged |
| Group-1 `ADD`/`OR`/`ADC`/`SBB`/`AND`/`SUB`/`XOR`/`CMP` r/m, imm | `80 /0..7`, `81`, `83` | `/2` ADC and `/3` SBB added in §6.6 | per §4 |
| `PUSHF` / `POPF` | `9C` / `9D` | stack slot 2/4/8 bytes (§2.7) | unchanged / all 16 bits from stack |
| `INTO` | `CE` | 16/32-bit; vector 4 on `OF=1` | per §4 (INT frame) |
| `MOV r/m16, Sreg` · `MOV Sreg, r/m16` | `8C` / `8E` | ES/CS/SS/DS; `8E` CS load unsupported | unchanged |
| `PUSH` / `POP` Sreg | `06/0E/16/1E` / `07/17/1F` | 16/32-bit only; FS/GS out of scope | unchanged |
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `imm8` | `E4`–`E7` | host port hook; width 1/2/4 (§2.3) | unchanged |
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `DX` | `EC`–`EF` | host port hook; port = low 16 bits of `DX` | unchanged |
| `INT imm8` / `INT3` | `CD ib` / `CC` | host trap or real-mode IVT frame (segmented 16-bit) | IF/TF cleared on IVT delivery |
| `IRET` | `CF` | segmented 16-bit only; pops IP/CS/FLAGS | restored from stack |
| `STI` / `CLI` | `FB` / `FA` | all modes; toggles IF only | IF |
| `SYSCALL` | `0F 05` | 64-bit host trap only | unchanged |
| `XCHG` | `86/87`, `90+r` | `90` with `REX.B` is `XCHG r8..r15, rAX`; `90` otherwise `NOP` | unchanged |
| `MUL` / `IMUL` / `DIV` / `IDIV` | `F6/F7` `/4..7` | double-width product / implicit `DX:AX`/`EDX:EAX`/`RDX:RAX` divide | per §4; `#DE` |
| `CBW`/`CWDE`/`CDQE` · `CWD`/`CDQ`/`CQO` | `98` · `99` | operand size via `md.width` (16/32/64) | unchanged |
| `CLC` / `STC` / `CMC` | `F8` / `F9` / `F5` | all modes | only CF |
| `ROL` / `ROR` / `RCL` / `RCR` | `C0/C1`, `D0/D1`, `D2/D3` | `/0..3`; RCL/RCR count modulo size+1 | per §4 |
| `MOVS` / `CMPS` / `STOS` / `LODS` / `SCAS` | `A4..A7`, `AA..AF` | optional `F2`/`F3`; mode address width | per §4 |
| `CLD` / `STD` | `FC` / `FD` | all modes | only DF |
| `LOOP` / `LOOPE` / `LOOPNE` | `E2` / `E1` / `E0` | mode-width counter; `rel8` | unchanged |
| `JCXZ` / `JECXZ` / `JRCXZ` | `E3` | mode-width counter; `rel8` | unchanged |
| `RET imm16` | `C2 iw` | stack slot 2/4/8 bytes; `SP += imm16` | unchanged |
| `LAHF` / `SAHF` | `9F` / `9E` | all modes; `AH = SF:ZF:0:AF:0:PF:1:CF` / load five flags from `AH` | unchanged / SF,ZF,AF,PF,CF |
| `XLAT`/`XLATB` | `D7` | `AL = [seg:BX/EBX/RBX + AL]`; segmented 16-bit honors override | unchanged |
| `PUSHA` / `POPA` | `60` / `61` | 16/32-bit only; 64-bit `EXEC_ERR_UNSUPPORTED`; `66` selects 16-bit | unchanged |
| `PUSH imm` | `6A ib`, `68 iw/id` | 186; sign-extended to the stack slot | unchanged |
| `ENTER` / `LEAVE` | `C8 iw ib` / `C9` | 186; nesting `imm8 & 31`; frame width = stack slot | unchanged |
| `IMUL r, r/m` | `0F AF /r` | 386; signed product, no 8-bit form | per §4 |
| `IMUL r, r/m, imm` | `69 iw/id`, `6B ib` | 186; signed product, no 8-bit form | per §4 |
| `MOVZX` / `MOVSX` | `0F B6/B7/BE/BF` | 386; dest `md.width`, source 8/16 bits | unchanged |
| `SETcc r/m8` | `0F 90..9F /0` | 386; all 16 conditions; non-`/0` unsupported | unchanged |
| `CMOVcc r, r/m` | `0F 40..4F /r` | P6; source always read | unchanged |
| `BT` / `BTS` / `BTR` / `BTC` | `0F A3/AB/B3/BB /r`, `0F BA /4..7 ib` | 386; bit-string memory word displacement | only CF |
| `BSF` / `BSR` | `0F BC/BD /r` | 386; zero source sets ZF, destination unchanged | only ZF |
| `SHLD` / `SHRD` | `0F A4/A5/AC/AD /r` | 386; imm8/CL; count mask 5 bits (6 for 64-bit) | per §4 |
| `XADD` | `0F C0/C1 /r` | 486; `C0` 8-bit, `C1` `md.width` | per §4 (ADD) |
| `CMPXCHG` | `0F B0/B1 /r` | 486; memory written only on equality | per §4 (CMP) |
| `BSWAP` | `0F C8+rd` | 486; 32/64-bit only; width 2 `EXEC_ERR_UNSUPPORTED` | unchanged |
| `LOCK` prefix | `F0` | all modes; lockable memory forms only; non-lockable opcode/register destination `EXEC_ERR_UNSUPPORTED` | unchanged |
| `CMPXCHG8B` / `CMPXCHG16B` | `0F C7 /1` | `cx8` / `cx16` (64-bit `REX.W`); memory only; `EDX:EAX`/`RDX:RAX` vs m64/m128 | only ZF |
| `RDRAND` / `RDSEED` | `0F C7 /6`, `0F C7 /7` | `rdrand`/`rdseed`; register destination only; deterministic value (§2.11) | CF=1, OF/SF/ZF/AF/PF=0 |
| `RDTSC` / `RDTSCP` / `RDPMC` | `0F 31` · `0F 01 F9` · `0F 33` | `i586`/`rdtscp`/`i686`; pre-step `cycle_count`/`insn_count` into `EDX:EAX` (`RDTSCP` `ECX=0`) | unchanged |
| `PAUSE` / `UD2` | `F3 90` · `0F 0B` | `sse2` no-op hint (`!REX.B`) / `i386` `#UD` delivery via `raise_ud` | unchanged / IF,TF on IVT |
| `XGETBV` / `XSETBV` | `0F 01 D0` · `0F 01 D1` | `xsave`; `ECX=0`; profile-derived `XCR0` (`0xE7` with no profile) / validated no-op | unchanged |
| `SYSENTER` / `SYSEXIT` | `0F 34` · `0F 35` | `i686`; `EXEC_TRAP_SYSCALL` host trap in all modes | unchanged |
| `FXSAVE` / `FXRSTOR` | `0F AE /0` · `0F AE /1` | `fxsr`; memory only; canonical 512-byte image / read-and-discard 512 bytes (§2.12) | unchanged |

ModRM memory forms support only the 16-bit addressing table (`[BX+SI]`, `[BX+DI]`, `[BP+SI]`, `[BP+DI]`, `[SI]`, `[DI]`, `[BP]`, `[BX]`), with disp8/disp16 sign-extended; mod=11 is direct register addressing. SIB, REX, prefixes, immediate extension and 32/64-bit addressing are not supported. **(Extended in TC-160: see §6.2; this paragraph describes TC-159's 16-bit subset, retained as a historical record.)**

### 6.1 Source of acceptance for each instruction

The test code annotates the source for each instruction: `MOV`/`ADD`/`SUB`/`CMP`/`INC`/`DEC`/`Jcc`/`CALL`/`RET`/`PUSH`/`POP`/`NOP`/`HLT` all take Operation and Flags Affected from the corresponding SDM Vol.2 instruction page; opcode bytes are additionally compared against NASM 3.02 assembly of the same statements. **No "looks right" expected values**; every immediate and expected flag in the tests is derived by hand from the semantics above, with the derivation written in the test comments.

### 6.2 32/64-bit extension (TC-160)

- **Registers**: `gpr[16]` (AX..DI + R8–R15), with visible width (16/32/64 bits) determined by `bits` and REX.W; `exec_reg_name` provides aliases such as R8D/R8W.
- **Prefixes**: `66` switches operand width (16↔32); `REX 40..4F`'s W/R/X/B extend operand width and register number. `F2`/`F3` REP prefixes are parsed for string instructions (§2.8); `67`, segment overrides, LOCK and REP on other opcodes are not supported. **(Extended: `F0` LOCK is added by TC-483, §2.11 and §6.9.)**
- **Addressing**: mod=00 rm=100 → SIB (scale 1/2/4/8, index=100 means no index); mod=00 rm=101 → 32-bit absolute disp32 (RIP-relative disp32 in 64-bit mode); disp8 sign-extended, disp32 accessed at low 16 bits.
- **Instruction forms**: existing whitelist opcodes extended to 32/64 bits; `B8+r + REX.W` is `movabs r64,imm64`; `0F 80..8F` are `Jcc rel32`; `E8/E9` take rel32 at 32/64 bits; `FF /0 /1` used for 32/64-bit INC/DEC (32-bit short form `40+r` still works; at 64 bits the same byte is a REX prefix).
- **Immediates**: imm32 of ADD/SUB/CMP is sign-extended to 64 bits in 64-bit mode (SDM Vol.2 §2.2.1.6); truncated directly at 32 bits.
- **Stack**: 4 bytes at 32 bits, 8 bytes at 64 bits; `CALL`/`RET` return addresses the same width. Initial values by width: `SP=0xFFFE`, `ESP=0xFFFFFFFC`, `RSP=0xFFFFFFFFFFFFFFF8` (low 16 bits land inside the 64 KiB image).
- **Criteria**: still taken from each SDM Vol.2 instruction page's Operation / Flags Affected, with REX and SIB bit fields from SDM Vol.2 §2.1.5 / §2.1.7; each test comment writes the derivation.

### 6.3 CPU profile gating and `CPUID` (TC-477 / ADR-0284)

- `ExecCpu.profile` (`NULL` = unrestricted) gates each whitelisted step against `CpuDef.feat`: the mode baseline (`i8086` for 16-bit, `i386` for 32-bit, `x86-64` for 64-bit) is required for every instruction; non-baseline instructions check their own key through `GATE_FEAT` (`CPUID` -> `i486`; Phase 6 forms -> `i80186`/`i386`, §6.7; Phase 7 forms -> `i386`/`i486`/`i686`, §6.8; Phase 8 forms -> `cx8`/`cx16`/`rdrand`/`rdseed`, §6.9; matching `tools/insns.dat`). A failed check returns `EXEC_ERR_UD` (`TATUM_EMBED_EXEC_UD = 6`) before any state change (or delivers vector 6 as `EXEC_ERR_FAULT` in segmented 16-bit mode, §2.7); `exec_result_message(EXEC_ERR_UD)` returns `undefined instruction for configured CPU profile`.
- `CPUID` consumes 2 bytes, writes full 32-bit `EAX`/`EBX`/`ECX`/`EDX` from input `EAX`/`ECX` (including 16-bit real mode), and leaves flags unchanged. With no profile every leaf returns zeros. With a profile, leaf 0 returns maximum basic leaf `7` when any leaf-7 feature is present (else `1`) and the vendor string from `CpuDef.vendor` (`GenuineIntel`/`AuthenticAMD`/`TatumGeneric`); leaf 1 returns the deterministic signature `(family << 8) | (model << 4) | stepping` and feature bits; leaf 7 subleaf 0 returns the D4 feature bits (other subleaves zero); `0x80000000` returns `0x80000001`; `0x80000001` returns extended bits; other leaves return zeros (ADR-0284 D4).
- `CpuDef` gains `unsigned char vendor` (`0` generic, `1` intel, `2` amd) emitted from `tools/cpus.dat`; ISA-level entries use `0`. `src/lang_cpu_tables.h`/`.c` are regenerated by `tools/gen_cpu_tables.py`.

### 6.4 Phase 3 instructions (TC-478 / ADR-0285)

- Opcodes and semantics follow SDM Vol.2 pages `IN`, `OUT`, `INT n`, `INT3`, `IRET`, `STI`, `CLI`, `SYSCALL`: `IN`/`OUT` port width is 8/16/32 (no 64-bit form; `REX.W` ignored), `INT`/`INT3` push `FLAGS`/`CS`/`IP` and clear `IF`/`TF` (SDM Vol.1 §6.4), `IRET` restores all 16 flag bits, `SYSCALL` is 64-bit only.
- `IN`/`OUT` exist since 8086 and the trap/flag instructions are baseline per mode; no new `CpuDef` feature key or profile gate is added, and `#UD` profile gating is unchanged (never consults the trap hook).

### 6.5 Phase 4 instructions (TC-479 / ADR-0286)

- Opcodes and semantics follow SDM Vol.2 pages `AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`/`SAL`/`SAR`/`SHL`/`SHR`/`LEA`/`PUSHF`/`POPF`/`INTO`/`MOV`/`PUSH`/`POP`: every form is baseline for all modes, so no new `CpuDef` feature key is added.
- Group-1 `80/81/83` accepts `/0` ADD, `/1` OR, `/4` AND, `/5` SUB, `/6` XOR and `/7` CMP; `ADC` (`/2`) and `SBB` (`/3`) were unsupported in this batch and are added by TC-480 (§6.6). `81` uses a 16-bit immediate at 16-bit width and a 32-bit immediate sign-extended to 64 bits in 64-bit mode; `83` sign-extends its `imm8` and masks to the operand width so flag carry/borrow stays width-correct.
- Shift/rotate opcodes accepted only `/4` SHL, `/5` SHR and `/7` SAR; rotates (`/0..3`), `/6`, and `F6/F7` extensions `/4..7` returned `EXEC_ERR_UNSUPPORTED` with zero state change in this batch (rotates and `F6/F7 /4..7` are added by TC-480, §6.6; `/6` remains unsupported). `LEA` (`8D`) rejects `mod=11` with `EXEC_ERR_UNSUPPORTED`.
- Segment-register instructions map ModRM/opcode numbering (`0=ES, 1=CS, 2=SS, 3=DS`) onto `ExecCpu.seg[]` (`CS=0, DS=1, ES=2, SS=3`); `8C`/`8E` force a 16-bit operand, `8E` rejects reg 1 (CS load) and both reject FS/GS/reserved reg fields; `PUSH`/`POP` Sreg exist in 16/32-bit modes only and `0F A0` (`PUSH FS`) stays unsupported. (Superseded by `ADR-0326` D1/D3 for reg fields 4/5, the `0x8C` register-destination width, and 64-bit `PUSH`/`POP Sreg` `#UD`; see §1.1.)
- Real-mode `#UD` delivery: in segmented 16-bit mode `raise_ud` delivers vector 6 with the faulting instruction start (`snap_ip`, before any prefixes) as the pushed `IP`; the delivered frame is committed and returned as `EXEC_ERR_FAULT` (`8`), while flat/32/64-bit modes keep `EXEC_ERR_UD`. Bounds failure rolls back as `EXEC_ERR_MEM_RANGE`; `#UD` never consults the trap hook.

### 6.6 Phase 5 instructions (TC-480 / ADR-0287)

- Opcodes and semantics follow SDM Vol.2 pages `ADC`/`SBB`/`XCHG`/`MUL`/`IMUL`/`DIV`/`IDIV`/`CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`/`CLC`/`STC`/`CMC`/`ROL`/`ROR`/`RCL`/`RCR`/`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`/`CLD`/`STD`/`LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`RET`; all are baseline for their modes, so no new `CpuDef` feature key is added.
- Group-1 `/2` `/3` (`ADC`/`SBB`) and `F6/F7 /4..7` (`MUL`/`IMUL`/`DIV`/`IDIV`) are accepted; `REX.R` on an opcode-extension group and rotate `/6` remain unsupported with zero state change.
- `#DE` uses the shared `raise_fault(c, 0, snap_ip, ...)` path: segmented 16-bit delivers vector 0 and returns `EXEC_ERR_FAULT`; all other modes return `EXEC_ERR_DIVIDE` (`9`). `exec_result_message(EXEC_ERR_DIVIDE)` returns `divide error (no real-mode IVT delivery)`.
- `F2`/`F3` prefix parsing is mode-wide; non-string opcodes with REP and `F0` LOCK remain unsupported. The write log capacity is 4096 bytes (`EXEC_STEP_WRITE_CAP`).

### 6.7 Phase 6 instructions (TC-481 / ADR-0288)

- Opcodes and semantics follow SDM Vol.2 pages `LAHF`/`SAHF`/`XLAT`/`PUSHA`/`POPA`/`PUSH`/`ENTER`/`LEAVE`/`IMUL`/`MOVZX`/`MOVSX`; `LAHF` is `9F` and `SAHF` is `9E`.
- `LAHF`/`SAHF`/`XLAT` are 8086 baseline in all modes (no extra profile key; 64-bit `LAHF`/`SAHF` assume `LAHF_LM` present, which holds for every x86-64 profile in `tools/cpus.dat`). `PUSHA`/`POPA` exist only in 16/32-bit modes; `60`/`61` in 64-bit mode return `EXEC_ERR_UNSUPPORTED`.
- The 186/386 forms reuse the existing `CpuDef` keys instead of adding new ones: `CPU_FEAT_I80186` for `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9` and `CPU_FEAT_I386` for `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF` (`tools/cpus.dat` already models `i80186` as the parent of `i286`/`i386`). On `8086` profiles every 186/386 form raises `#UD`; on `80186`/`i286` profiles the 186 forms execute and the 386 forms raise `#UD`; `i386` and newer profiles accept all forms.
- Gate placement and precedence: `GATE_FEAT` runs after the opcode (and `0F` second byte) is fetched and before `DECODE_RM`/immediate fetch; missing opcode bytes return `EXEC_ERR_TRUNCATED`, while on a too-old profile missing ModRM/immediate bytes and operand memory bounds are not reached and the step returns `#UD`/`EXEC_ERR_UD` (or delivers vector 6 and returns `EXEC_ERR_FAULT` in segmented 16-bit mode). `CPUID`'s `i486` check uses the same helper.

### 6.8 Phase 7 instructions (TC-482 / ADR-0289)

- Opcodes and semantics follow SDM Vol.2 pages `SETcc`/`CMOVcc`/`BT`/`BTS`/`BTR`/`BTC`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG`/`BSWAP` and SDM Vol.1 §3.1.2.5 for `BT*` memory bit strings.
- The 386/486/686 forms reuse the existing `CpuDef` keys instead of adding new ones: `CPU_FEAT_I386` for `SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `CPU_FEAT_I486` for `XADD`/`CMPXCHG`/`BSWAP` and `CPU_FEAT_I686` for `CMOVcc` (`tools/cpus.dat` already models `i486` over `i386` and `i686` over `i586`). On `8086` profiles every Phase 7 form raises `#UD`; `386` profiles execute the i386 forms and raise `#UD` for the i486/i686 forms; `486` profiles additionally execute `XADD`/`CMPXCHG`/`BSWAP`; `i686` profiles (`pentium-pro` and newer) accept all forms. The `pentium` profile lists `cx8`, whose parent is `i686`, so its feature closure contains `i686`; the i586-only boundary is exercised with `k5`.
- `SETcc` requires a `/0` ModRM reg field and `0F BA` requires `/4..7`; `REX.R` on either makes the reg field invalid and returns `EXEC_ERR_UNSUPPORTED` with zero state change after decoding. `BSWAP` with `md.width == 2` returns `EXEC_ERR_UNSUPPORTED` before the gate. All Phase 7 arms live in the `case 0x0F` block before the 16-bit rejection.
- Gate placement and precedence: `GATE_FEAT` runs after the `0F` second opcode byte is fetched and before `DECODE_RM`/immediate fetch, so on a too-old profile missing ModRM/immediate bytes return `#UD`/`EXEC_ERR_UD` (or deliver vector 6 and return `EXEC_ERR_FAULT` in segmented 16-bit mode), while on a profile with the required key the same bytes return `EXEC_ERR_TRUNCATED`.

### 6.9 Phase 8 instructions (TC-483 / ADR-0290)

- Opcodes and semantics follow SDM Vol.2 pages `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED` and the `LOCK` prefix rules; `LOCK` is a single-threaded ordering hint with no atomicity model (ADR-0290 D2).
- `F0` LOCK is accepted only on the lockable memory forms already in the whitelist (list and rejection rules in §2.11); register destinations and non-lockable opcodes return `EXEC_ERR_UNSUPPORTED` with zero state change.
- `CMPXCHG8B`/`CMPXCHG16B` (`0F C7 /1`) reuse the existing `CpuDef` keys `CPU_FEAT_CX8` / `CPU_FEAT_CX16` (`cx16` over `cx8`); `RDRAND`/`RDSEED` (`0F C7 /6`, `/7`) use `CPU_FEAT_RDRAND` / `CPU_FEAT_RDSEED` (`rdrand` over `xsave`; `rdseed` over `avx2`). On `8086`/`386dx`/`486dx`/`k5` profiles the gated forms raise `#UD` (no `cx8`); `pentium`/`pentium-pro` execute `CMPXCHG8B` but raise `#UD` for `CMPXCHG16B`/`RDRAND`/`RDSEED`; `sandybridge` accepts `CMPXCHG8B`/`CMPXCHG16B` but lacks `rdrand`; `ivybridge`/`haswell` add `rdrand`; `broadwell` accepts all four. With `profile == NULL` or `"all"` no gate applies.
- `0F C7` dispatch fetches the ModRM byte before gating (form selector in the ModRM reg field, §2.11); a missing ModRM byte returns `EXEC_ERR_TRUNCATED` on every profile, other `/reg` values (including `REX.R`) return `EXEC_ERR_UNSUPPORTED` before any gate, and on a profile with the required key missing SIB/displacement returns `EXEC_ERR_TRUNCATED` while a too-old profile returns `#UD`.
- `RDRAND`/`RDSEED` always succeed (`CF=1`, `OF`/`SF`/`ZF`/`AF`/`PF=0`) with the deterministic value from ADR-0290 D4 rule 3 (§2.11); no new result code, CLI option or diagnostic code is added.

### 6.10 Phase 9 instructions (TC-484 / ADR-0291)

- Opcodes and semantics follow SDM Vol.2 pages `RDTSC`/`RDTSCP`/`RDPMC`/`PAUSE`/`UD2`/`XGETBV`/`XSETBV`/`SYSENTER`/`SYSEXIT`/`FXSAVE`/`FXRSTOR` and SDM Vol.1 §10.5 (canonical FXSAVE layout).
- Gates reuse existing `CpuDef` keys: `i586` (`RDTSC`), `rdtscp` (`RDTSCP`), `i686` (`RDPMC`/`SYSENTER`/`SYSEXIT`), `sse2` (`PAUSE`), `i386` (`UD2`), `xsave` (`XGETBV`/`XSETBV`), `fxsr` (`FXSAVE`/`FXRSTOR`). Note the documented `tools/cpus.dat` `fxsr` modeling quirk: only `pentium2` and `athlon` list `fxsr` (mirroring assembler `AS083` gating).
- `0F 01` and `0F AE` fetch the ModRM byte before gating (same ModRM-first rule as `0F C7`, §6.9); non-Phase-9 forms stay `EXEC_ERR_UNSUPPORTED` on every profile, and `F0` LOCK is rejected on every Phase 9 opcode. No new result code, CLI option, callback or diagnostic code is added.

### 6.11 Phase 10 instructions (TC-488 / ADR-0292)

- Extends `0F AE` (ModRM-first) with `LFENCE`/`MFENCE`/`SFENCE` (`mod==3, reg==5..7, rm==0`, gate `sse2`, no-op), `CLFLUSH m` (`mod!=3, reg==7`, gate `sse2`, bounds-checked 1-byte no-op), `LDMXCSR m32` (`mod!=3, reg==2`, gate `sse`, reads and discards 4 bytes) and `STMXCSR m32` (`mod!=3, reg==3`, gate `sse`, writes canonical `0x00001F80`).
- Relaxes top-level `F3 0F` prefix handling strictly for `B8` (`POPCNT`, `popcnt`), `BC` (`TZCNT`, `bmi1`), and `BD` (`LZCNT`, `abm`); `F2 0F *`, missing `F3` on `B8`, and other `F3 0F *` stay `EXEC_ERR_UNSUPPORTED`. Without `F3`, `0F BC`/`0F BD` remain `BSF`/`BSR`.
- Adds `0F 38 F0/F1` (`MOVBE r,m` / `MOVBE m,r`, gate `movbe`, memory operand only, byte-swap 16/32/64-bit, flags unchanged). `LOCK` (`F0`) is rejected on every Phase 10 opcode.

### 6.12 Phase 11 instructions (TC-489 / ADR-0293)

- Extends `0F AE` (ModRM-first) with `CLFLUSHOPT` (`66 0F AE /7`) and `CLWB` (`66 0F AE /6`), both bounds-checked 1-byte no-ops gated on `sse2` (`0F AE /6` without `66` remains `EXEC_ERR_UNSUPPORTED`).
- Relaxes top-level `F2/F3 0F` prefix handling strictly for `0F 38` (`F2 0F 38 F0/F1` `CRC32`, `F3 0F 38 F6` `ADOX`). All other `F2 0F *` and non-Phase-10/11 `F3 0F *` stay `EXEC_ERR_UNSUPPORTED`.
- Adds `CRC32` (`F2 0F 38 F0/F1`, gate `sse42`, 32/64-bit modes, portable C11 Castagnoli loop `0x82F63B78`, flags unchanged; 64-bit `r64` dest zero-extends, 32-bit `r32` dest keeps upper 32 bits in 64-bit mode).
- Adds `ADCX` (`66 0F 38 F6 /r`, `CF` only) and `ADOX` (`F3 0F 38 F6 /r`, `OF` only), gate `adx`, 32/64-bit modes, portable C11 carry-out. `LOCK` (`F0`) is rejected on every Phase 11 opcode.

## 7. Unsupported instructions and diagnostic conventions

- Add `DB012` (error): `T` encounters an off-whitelist instruction, truncated instruction, unsupported prefix or out-of-bounds memory access; during TC-159 it is also used for non-16-bit widths. The message distinguishes the cause.
- Add `DB013` (error): `G` continuous execution exceeds the step cap (1,000,000 instructions) — prevents an infinite loop from hanging the interactive debugger; stopping at a breakpoint or HLT does not count as failure.
- On failure `IP` is unchanged, registers (including flags) and memory unchanged; one diagnostic is printed and control returns to command mode.
- `ExecResult` appends `EXEC_ERR_MEM_RANGE = 5` after the existing values `0..4` (ADR-0281); `exec_result_message(EXEC_ERR_MEM_RANGE)` returns `memory access outside configured flat memory`. `EXEC_ERR_UD = 6` is appended after it (ADR-0284); `exec_result_message(EXEC_ERR_UD)` returns `undefined instruction for configured CPU profile`. `EXEC_ERR_IRQ_MASKED = 7` is appended by ADR-0285; `exec_result_message(EXEC_ERR_IRQ_MASKED)` returns `interrupt masked by IF=0`. `EXEC_ERR_FAULT = 8` is appended by ADR-0286; `exec_result_message(EXEC_ERR_FAULT)` returns `instruction fault delivered through real-mode IVT`; it is the only non-`EXEC_OK` result that commits state (the delivered frame, §2.7). `EXEC_ERR_DIVIDE = 9` is appended by ADR-0287; `exec_result_message(EXEC_ERR_DIVIDE)` returns `divide error (no real-mode IVT delivery)`. The embedding API returns these codes verbatim as `TATUM_EMBED_EXEC_*` (`TATUM_EMBED_EXEC_DIVIDE = 9`).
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
| C unit tests `test_exec` / `test_tatum_embed` | Integer ALU completion (`AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`, shifts, `LEA`, group-1), `PUSHF`/`POPF`, `INTO`, segment `MOV`/`PUSH`/`POP`, real-mode `#UD` delivery and `EXEC_ERR_FAULT` | ADR-0286 D1–D4 + SDM Vol.2 instruction pages + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 5: `ADC`/`SBB`/`XCHG`, `MUL`/`IMUL`/`DIV`/`IDIV` with portable 128-bit helpers and `#DE` (flat + segmented vector 0), `98`/`99`, `CLC`/`STC`/`CMC`, rotates, strings with `REP`/`DF` and 4096-byte write cap, `LOOPcc`/`JCXZ`, `RET imm16` | ADR-0287 D1–D4 + SDM Vol.2 instruction pages + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 6: `LAHF`/`SAHF`/`XLAT`, `PUSHA`/`POPA` (16/32-bit, 64-bit rejection), `PUSH imm`, `ENTER` levels 0/1/2, `LEAVE`, two-/three-operand `IMUL`, `MOVZX`/`MOVSX`, per-instruction profile gating (`i80186`/`i386`) with truncation precedence and segmented vector-6 delivery | ADR-0288 D1–D4 + SDM Vol.2 instruction pages + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 7: `SETcc`/`CMOVcc`, `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `XADD`/`CMPXCHG`/`BSWAP`, per-instruction profile gating (`i386`/`i486`/`i686`) with truncation precedence and segmented vector-6 delivery | ADR-0289 D1–D5 + SDM Vol.2 instruction pages + SDM Vol.1 §3.1.2.5 + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 8: `LOCK` (`F0`) on lockable memory forms with identical results to unlocked forms and rejections, `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED` deterministic values and flags, per-instruction profile gating (`cx8`/`cx16`/`rdrand`/`rdseed`) with ModRM-first `0F C7` dispatch, truncation precedence and segmented vector-6 delivery | ADR-0290 D1–D5 + SDM Vol.2 instruction pages + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 9: `RDTSC`/`RDTSCP`/`RDPMC`, `PAUSE` (`F3 90`), `UD2` (`0F 0B`), `XGETBV`/`XSETBV`, `SYSENTER`/`SYSEXIT` via `EXEC_TRAP_SYSCALL`, `FXSAVE`/`FXRSTOR` canonical 512-byte image/bounds/wrap, per-instruction profile gating (`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`) with ModRM-first `0F 01`/`0F AE` dispatch and segmented vector-6 delivery | ADR-0291 D1–D6 + SDM Vol.1 §10.5 / Vol.2 instruction pages + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 24: `LFS`/`LGS`, `PUSH`/`POP FS`/`GS`, segmented `0x64`/`0x65` prefixes, FS/GS selector round trips, PM32 `#GP` delivery, step rollback, `SHLD`/`SHRD` regression (`ADR-0289` convention in SDM-undefined `count > 16`) | ADR-0325 D2–D4 + ADR-0289 §4 rule 4 + SDM Vol. 2B (`DEST` and all flags undefined for `count > operand size`) + NASM 3.02 byte checks + manual derivation |
| C unit tests `test_exec` / `test_tatum_embed` | Phase 25: `0x8C`/`0x8E` FS/GS slots, `0x8C` register-destination width in 16/32/64-bit modes (`BUG-098`), `0x8E` long-mode base sync and PM32 descriptor load, PM32 `LSS`/`LFS`/`LGS` (`m16:32`/`m16:16`, `#GP`/`#NP`/`#SS`, rollback), 64-bit `PUSH`/`POP FS`/`GS` (8/2-byte slots, LM base sync), 64-bit `PUSH`/`POP Sreg` `#UD` (`EXEC_ERR_UD` and vector-6 delivery) | ADR-0326 D1–D3 + ADR-0018 §1.4 hardware width table + SDM Vol. 2A `MOV`/Vol. 2B `LSS`/`LFS`/`LGS`/`PUSH`/`POP` + NASM 3.02 byte checks + manual derivation |
| Python black-box `unit_tests_dbg.py` | Existing `R`/`T` cases, `G` to HLT, breakpoints and DB013 step cap | Line-by-line stdout + stderr code + rc |
| Regression | Debug/Release full CTest, all `tatum` goldens, diagnostic-code gate | Zero change |

New tests must go red first then green; `tests/test-cases.cmake` and generated docs are synchronized with the new cases.

## 10. Phased plan

1. **TC-159 (landed)**: `src/exec.{h,c}`, 16-bit whitelist, `R`/`T`, DB012.
2. **TC-160 (second batch of this phase)**: 32/64-bit integer subset (REX, SIB, disp32), `G` continuous execution and breakpoints, DB013 step cap; card `tracking/task-cards/TC-160-...`.
3. **TC-475 (landed)**: `exec_init_mem` configurable flat memory, bounds/rollback and commit-only write callbacks for the headless embedding API (ADR-0281, §2.1).
4. **TC-477 (landed)**: encoding anatomy, CPU profile gating/`CPUID`, segmented real mode and A20 (ADR-0284, §2.2, §6.3).
5. **TC-478 (landed)**: embedding Phase 3 — port I/O hooks, trap overrides, real-mode IVT frame/`IRET`/`STI`/`CLI`/`SYSCALL`, `inject_irq`, deterministic counters, halted in all modes and state snapshot (ADR-0285, §2.3–§2.6, §6.4).
6. **TC-479 (landed)**: embedding Phase 4 — integer ALU completion, `PUSHF`/`POPF`, `INTO`, segment-register instructions and real-mode `#UD` delivery (ADR-0286, §2.7, §6.5).
7. **TC-480 (landed)**: embedding Phase 5 — `ADC`/`SBB`/`XCHG`, `MUL`/`IMUL`/`DIV`/`IDIV` with `#DE`, conversions/flags, rotates, string instructions with `REP`/`DF`, `LOOPcc`/`JCXZ` and `RET imm16`; write log capacity 4096 bytes (ADR-0287, §2.8, §6.6).
8. **TC-481 (landed)**: embedding Phase 6 — `LAHF`/`SAHF`/`XLAT`, `PUSHA`/`POPA`, `PUSH imm`, `ENTER`/`LEAVE`, two-/three-operand `IMUL`, `MOVZX`/`MOVSX` and per-instruction CPU profile gating (ADR-0288, §2.9, §6.7).
9. **TC-482 (landed)**: embedding Phase 7 — `SETcc`/`CMOVcc`, `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `XADD`/`CMPXCHG`/`BSWAP` and per-instruction CPU profile gating (`i386`/`i486`/`i686`) (ADR-0289, §2.10, §6.8).
10. **TC-483 (landed)**: embedding Phase 8 — `F0` LOCK prefix on lockable memory forms, `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED` and per-instruction CPU profile gating (`cx8`/`cx16`/`rdrand`/`rdseed`) (ADR-0290, §2.11, §6.9).
11. **TC-484 (landed)**: embedding Phase 9 — deterministic timing (`RDTSC`/`RDTSCP`/`RDPMC`), `PAUSE`/`UD2`, `XGETBV`/`XSETBV`, `SYSENTER`/`SYSEXIT` host trap, canonical 512-byte `FXSAVE`/`FXRSTOR` and per-instruction CPU profile gating (`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`) (ADR-0291, §2.12, §6.10).
12. **TC-488 (landed)**: embedding Phase 10 — `0F AE` fences/`CLFLUSH`/`LDMXCSR`/`STMXCSR`, `F3 0F` `POPCNT`/`TZCNT`/`LZCNT`, `0F 38` `MOVBE`, and per-instruction CPU profile gating (`sse`/`sse2`/`popcnt`/`bmi1`/`abm`/`movbe`) (ADR-0292, §6.11).
13. **TC-489 (landed)**: embedding Phase 11 — `CLFLUSHOPT`/`CLWB` (`66 0F AE /7`, `/6`), `CRC32` (`F2 0F 38 F0/F1`), `ADCX`/`ADOX` (`66/F3 0F 38 F6`), and per-instruction CPU profile gating (`sse2`/`sse42`/`adx`) (ADR-0293, §6.12).
14. **TC-490 (landed)**: embedding Phase 12 — `ENDBR64`/`ENDBR32` (`F3 0F 1E FA/FB`), `SERIALIZE` (`0F 01 E8`), `RDPID` (`F3 0F C7 /7`, returning deterministic `0`), and bounds-checked `PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1` (`0F 18 /0..3`, `0F 0D /1..2`) with per-instruction CPU profile gating (`cet`/`serialize`/`rdpid`/`sse`/`prefetchw`/`prefetchwt1`) (ADR-0294).
15. **TC-492 (landed)**: embedding Phase 13 — multi-byte `NOP r/m` (`0F 1F /0`, decode-and-skip with no memory access), `CLDEMOTE` (`0F 1C /0`) and 3DNow! `PREFETCH` (`0F 0D /0`) as bounds-checked 1-byte no-ops, and baseline `WAIT`/`FWAIT` (`9B`), with per-instruction CPU profile gating (`i686`/`cldemote`/`amd3dnow`) (ADR-0295).
16. **TC-493 (landed)**: embedding Phase 14 — minimal VEX 3-byte (`C4`) GPR prefix decoder (32/64-bit modes, map `0F38`, `L=0`, `pp=0`) and `BMI1` (`ANDN`/`BEXTR`/`BLSR`/`BLSMSK`/`BLSI`, gated on `bmi1`) (ADR-0296).
17. **TC-494 (landed)**: embedding Phase 15 — VEX3 GPR map `0F3A`/`pp` extension and `BMI2` (`BZHI`/`PEXT`/`PDEP`/`MULX`/`SHLX`/`SARX`/`SHRX`/`RORX`, gated on `bmi2`) (ADR-0297).
18. **TC-546 (landed)**: embedding Phase 16 — 64-bit `fs_base`/`gs_base` in `ExecCpu` and `TatumEmbedCpuState`, `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`, 64-bit only, gated on `fsgsbase`), and 64-bit `FS:`/`GS:` (`0x64`/`0x65`) segment overrides (ADR-0316).
19. **TC-547 (landed)**: embedding Phase 17 — near indirect `CALL r/m` (`FF /2`), `JMP r/m` (`FF /4`), `PUSH r/m` (`FF /6`), `POP r/m` (`8F /0`, post-increment `SP` for memory EA), and 64-bit `MOVSXD` (`0x63`) (ADR-0317).
20. **TC-548 (landed)**: embedding Phase 18 — idempotent `0x67` address-size override prefix across 16/32/64-bit modes (`decode_modrm`, `moffs`, strings, `XLAT`, `LOOPcc`, `JCXZ`/`JECXZ`/`JRCXZ`), `i386`-gated in 16-bit mode (ADR-0318).
21. **TC-549 (landed)**: embedding Phase 19 — segmented 16-bit real-mode far control flow (`9A`, `EA`, `FF /3`, `FF /5`, `CB`, `CA`), keeping flat 16-bit, 32-bit, and 64-bit modes unsupported (ADR-0319).
22. **TC-550 (landed)**: embedding Phase 20 — segmented 16-bit real-mode `LDS`/`LES` (`C5`/`C4`, leaving 32/64-bit `C4` routed to VEX3) and `i80186`-gated string port I/O `INS`/`OUTS` (`6C..6F`) with `REP`/`DF`/`0x67` support (ADR-0320).
23. **TC-551 (landed)**: embedding Phase 21 — 16/32-bit 8086 BCD/decimal adjust (`DAA` `27`, `DAS` `2F`, `AAA` `37`, `AAS` `3F`, `AAM imm8` `D4 ib`, `AAD imm8` `D5 ib`), rejecting 64-bit mode and routing `AAM 0` through `#DE` (ADR-0321).
24. **TC-552 (landed)**: embedding Phase 22 — 16/32-bit `0x82` (group-1 `imm8` alias), 16/32-bit `i80186`-gated `BOUND` (`0x62`, `#BR` vector 5 in real mode), `INT1`/`ICEBP` (`0xF1`), and segmented 16-bit `i386`-gated `LSS` (`0F B2`) (ADR-0322).
25. **TC-553 (landed)**: embedding Phase 23 — near `Jcc rel16` (`0F 80..8F` in 16-bit mode and `66`-prefixed 32-bit mode), `MOVNTI` (`0F C3`, `sse2`-gated), and `UD1`/`UD0` (`0F B9`/`0F FF`, via `raise_ud`) (ADR-0323).
26. **TC-565 (landed)**: embedding Phase 24 — segmented 16-bit `LFS`/`LGS` (`0F B4/B5`), `PUSH`/`POP FS`/`GS` (`0F A0/A1/A8/A9`), and `0x64`/`0x65` `FS:`/`GS:` prefixes via `seg_cache[4/5].sel`; `SHLD`/`SHRD` D1 defers to `ADR-0289` (ADR-0325).
27. **TC-566 (landed)**: embedding Phase 25 — `0x8C`/`0x8E` FS/GS selector slots with `0x8C` register-destination operand-size width (`BUG-098`), protected-mode 32-bit `LSS`/`LFS`/`LGS` (`m16:32`, `66` `m16:16`), 64-bit `PUSH`/`POP FS`/`GS` execution and 64-bit `PUSH`/`POP ES`/`CS`/`SS`/`DS` `#UD` (ADR-0326).
28. **Not planned**: vectors, system I/O, JIT, full address space. Starting any requires a new ADR.
