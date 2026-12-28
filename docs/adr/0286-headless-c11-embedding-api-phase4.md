---
title: "Headless C11 embedding API Phase 4: real-mode #UD delivery, flag/segment instructions and integer ALU completion (L2)"
adr_id: ADR-0286
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0286 Headless C11 Embedding API Phase 4: Real-Mode `#UD` Delivery, Flag/Segment Instructions and Integer ALU Completion (L2)

- **Status**: Accepted (2026-12-29; owner approved via "1 接受")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for logic/shift/`LEA`/group-1 instructions,
  `PUSHF`/`POPF`/`INTO` and segment-register `MOV`/`PUSH`/`POP`, plus real-mode `#UD` delivery
  through the IVT with a new result code (`src/exec.{h,c}`, `include/tatum/tatum_embed.h`,
  `src/tatum_embed.c`); unit tests and document sync (`docs/design-execution-engine.md` §1.2
  non-goals revisited).
- **Related**: `ADR-0281` (Phase 1; §5 virtual file callback trigger), `ADR-0284` (Phase 2 D3
  profile gating/`#UD`), `ADR-0285` (Phase 3; §5 review triggers hand `#UD` IVT delivery,
  `PUSHF`/`POPF` and `INTO` to a new L2 ADR), `ADR-0112`, `TC-475`, `TC-477`, `TC-478`, `TC-479`,
  INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0281` D1 defined the headless C11 embedding API in phases; `ADR-0284` (Phase 2) and
`ADR-0285` (Phase 3) landed encoding anatomy, CPU-profile gating/`CPUID`, segmented 16-bit real
mode with A20, port I/O hooks, real-mode traps/IVT frames, IRQ injection, counters and the state
snapshot. `tatum-playground` M3 needs two things the execution whitelist still cannot provide:

1. **The instructions teaching programs actually use.** The playground's built-in examples
   (`tatum-playground/apps/web/src/examples.ts`) assemble with `xor`, `and`, `or`, `shl`, `shr`,
   `test`, `lea`, `add r, imm` and `cmp r, imm` (`xor eax, eax`, `and rax, 0x5f`, `shl rdx, 1`,
   `shr ebx, 11`, `test al, 1`, `lea rsi, [rel samples]`, `add rdi, 2`, `cmp rcx, 2000`). The
   engine's integer whitelist has no arm for `08`–`0D`, `20`–`25`, `30`–`35`, `80`/`81`/`83`,
   `84`/`85`, `8D`, `A8`/`A9`, `C0`/`C1`, `D0`–`D3` or `F6`/`F7`, so those examples stop with
   `EXEC_ERR_UNSUPPORTED` on the real WASM engine (the TypeScript mock accepts them). Group 1
   (`80`/`81`/`83`) is also the missing immediate-to-r/m form of `ADD`/`SUB`/`CMP`, whose
   accumulator forms already exist.
2. **Real-mode handler instructions.** A real-mode system demo (PIT IRQ0, keyboard IRQ1, VGA)
   installs IVT entries with `mov es, ax` / `mov ds, ax` / `mov ax, cs` (`8C`/`8E`), brackets
   critical sections with `pushf`/`popf` (`9C`/`9D`), stacks segment registers with
   `push ds`/`pop ds` (`06`–`1F`) and may use `into` (`CE`); none are in the whitelist.
3. **`#UD` as a guest fault.** `ADR-0284` D3 and `ADR-0285` D3 rule 7 return `EXEC_ERR_UD` with
   zero state change and never consult the IVT. A real-mode guest that installs a vector-6
   handler (for example to demonstrate 8086-profile gating of `CPUID`) cannot catch the fault;
   the host can only stop the run. `ADR-0285` §5 explicitly hands `#UD` IVT delivery,
   `PUSHF`/`POPF` and `INTO` to a new L2 ADR.

Current tree facts that constrain the design (2026-12-29, after `0b59bcf1`):

- `exec_step_core` (`src/exec.c:920`) covers only `NOP`/`HLT`, `MOV` (imm/reg/mem), `ADD`/`SUB`/
  `CMP` (`00`–`05`, `28`–`2D`, `38`–`3D`), `INC`/`DEC` (`40`–`4F`, `FE`/`FF`), `IN`/`OUT`
  (`E4`–`E7`, `EC`–`EF`), `INT`/`INT3`/`IRET`/`STI`/`CLI` (`CD`/`CC`/`CF`/`FA`/`FB`), `JMP`/`Jcc`/
  `CALL`/`RET` (`EB`/`E9`/`0F 80`–`8F`/`70`–`7F`/`E8`/`C3`), `PUSH`/`POP` GPR (`50`–`5F`) and
  `CPUID` (`0F A2`); the switch arms end at `src/exec.c:1053-1525`.
- The CPU-profile gate runs before fetch (`src/exec.c:980-987`) and at the `CPUID` arm
  (`src/exec.c:1395-1396`); both set `EXEC_ERR_UD` and `done:` (`src/exec.c:1531-1549`) rolls
  back every non-OK result before returning.
- `ivt_deliver` (`src/exec.c:396-432`) validates every stack/IVT byte before the first write,
  pushes `FLAGS`/`CS`/`IP` on the `SS` stack, clears `IF`/`TF` and loads `CS:IP` from raw linear
  `vector*4`; `commit_step_writes` (`src/exec.c:891-918`) delivers coalesced change callbacks.
- `decode_modrm` (`src/exec.c:525-645`) computes the effective address without touching data
  memory (16-bit addressing, SIB and 64-bit RIP-relative included); `rm_get`/`rm_put`
  (`src/exec.c:648-665`) handle register/memory forms and segmented translation; `add_flags`/
  `sub_flags` (`src/exec.c:227-245`) compute CF/OF/SF/ZF/PF/AF per width.
- `ExecCpu.seg[4]` holds CS/DS/ES/SS only (`src/exec.h:95`); `TatumEmbedCpuState.seg[4]` mirrors
  it (`include/tatum/tatum_embed.h:298`); there is no FS/GS register anywhere.
- `ExecResult` ends at `EXEC_ERR_IRQ_MASKED = 7` (`src/exec.h:59-68`); `tatum_embed.h` ends at
  `TATUM_EMBED_EXEC_IRQ_MASKED 7` (`include/tatum/tatum_embed.h:37`); `exec_result_message`
  (`src/exec.c:1640-1661`) has texts for 0–7 and `tatum_embed.c:46-53` locks the codes with
  compile-time assertions.
- `docs/design-execution-engine.md` §1.2 says "Vectored `#UD`, PIC/APIC, protected mode and
  paging remain out of scope", and §10 item 6 says starting any "not planned" item requires a
  new ADR.

This ADR decides the Phase 4 whitelist additions, the `#UD` fault-delivery contract and the new
result code, and keeps earlier phases' behavior unchanged on paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-479` (`Draft`) on 2026-12-29 with no
implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-479` confirmed
(`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any implementation code.

## 2. Decision

All parts are L2: an appended public result code, execution-time semantics for new whitelist
opcodes, and an explicit amendment of the execution engine's §1.2 non-goals and §10 plan. The
work is split into three independently testable slices under one ADR and one card.

### D1 — Three slices; FS/GS, rotates/`MUL`/`DIV`, protected mode and virtual file callbacks stay out of scope

- **Slice A — integer ALU completion**: `AND`, `OR`, `XOR`, `TEST`, `NOT`, `NEG`, `SHL`, `SHR`,
  `SAR`, `LEA`, and group-1 (`80`/`81`/`83`) immediate forms for `ADD`, `SUB`, `CMP`, `AND`,
  `OR`, `XOR`.
- **Slice B — flag-stack, `INTO` and segment-register instructions**: `PUSHF`/`POPF`
  (`9C`/`9D`), `INTO` (`CE`), `MOV r/m16, Sreg` (`8C`), `MOV Sreg, r/m16` (`8E`),
  `PUSH ES`/`CS`/`SS`/`DS` (`06`/`0E`/`16`/`1E`), `POP ES`/`SS`/`DS` (`07`/`17`/`1F`).
- **Slice C — real-mode `#UD` delivery**: new `EXEC_ERR_FAULT = 8` (`TATUM_EMBED_EXEC_FAULT = 8`)
  and vector-6 delivery through the real-mode IVT in segmented 16-bit mode.

Not in this ADR:

- FS/GS segment registers and their forms (`8C`/`8E` reg field 4/5, `0F A0`/`A1`/`A8`/`A9`):
  `ExecCpu.seg[4]` and `TatumEmbedCpuState.seg[4]` model only CS/DS/ES/SS; adding two segment
  registers would change the public snapshot layout and the register index space.
- Rotates (`ROL`/`ROR`/`RCL`/`RCR`), `MUL`/`IMUL`/`DIV`/`IDIV` and `#DE` delivery, `ADC`/`SBB`,
  `XCHG`, `BT*`/`BSF`/`BSR`, string instructions, `LOOP*`/`JCXZ`.
- Protected-mode descriptors/IDT/paging, NMI, `SYSENTER`/`SYSEXIT`/`IRETD`, `SYSCALL` hardware
  side effects, triple-fault/reset modeling for recursive faults, `POP SS`/`MOV SS` interrupt
  shadows.
- Virtual `%include`/`incbin` file-read callback (`ADR-0281` §5 trigger): no consumer need has
  arisen (the playground examples are self-contained); it remains a review trigger for a
  separate L2 ADR.
- Memory snapshot, multi-CPU stepping and callback abort status (`ADR-0285` §5 triggers
  unchanged).

### D2 — Integer ALU completion (Slice A)

Whitelist additions (SDM Vol.2 pages `AND`, `OR`, `XOR`, `TEST`, `NOT`, `NEG`,
`SAL`/`SHL`/`SHR`/`SAR`, `LEA`, `ADD`/`SUB`/`CMP`; NASM 3.02 encodings):

| Group | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `AND` | `20`/`21`/`22`/`23` r/m↔r; `24` `AL, imm8`; `25` `AX|EAX|RAX, imm`; `80 /4 ib`; `81 /4 iw/id`; `83 /4 ib` | 8/16/32/64 | CF=0, OF=0, SF/ZF/PF per result; AF unchanged |
| `OR` | `08`/`09`/`0A`/`0B` r/m↔r; `0C` `AL, imm8`; `0D` `AX|EAX|RAX, imm`; `80 /1`; `81 /1`; `83 /1` | 8/16/32/64 | same as `AND` |
| `XOR` | `30`/`31`/`32`/`33` r/m↔r; `34` `AL, imm8`; `35` `AX|EAX|RAX, imm`; `80 /6`; `81 /6`; `83 /6` | 8/16/32/64 | same as `AND` |
| `TEST` | `84` r/m8,r8; `85` r/m,r; `A8` `AL, imm8`; `A9` `AX|EAX|RAX, imm`; `F6 /0` and `/1 ib`; `F7 /0` and `/1 iw/id` | 8/16/32/64 | same as `AND` |
| `NOT` | `F6 /2`; `F7 /2` | 8/16/32/64 | unchanged |
| `NEG` | `F6 /3`; `F7 /3` | 8/16/32/64 | CF = (operand != 0); OF/SF/ZF/AF/PF as `0 - operand` |
| `SHL`/`SHR`/`SAR` | `C0 /4,/5,/7 ib` (r/m8); `C1 /4,/5,/7 ib` (r/m16/32/64); `D0`/`D1` (count 1); `D2`/`D3` (count `CL`) with `/4` `SHL`, `/5` `SHR`, `/7` `SAR` | 8/16/32/64 | per rule 4 |
| `LEA` | `8D /r` (memory ModRM form only) | dest 16/32/64 | unchanged |
| group 1 | `80 /0` `ADD`, `/5` `SUB`, `/7` `CMP` (`r/m8, imm8`); `81 /0,/5,/7` (`r/m16/32/64, imm16/32`); `83 /0,/5,/7` (`r/m16/32/64, imm8` sign-extended) | 8/16/32/64 | per `add_flags`/`sub_flags` |

Rules:

1. **Width and immediates**: `81` and `F7` take `imm16` at width 2, `imm32` at width 4 and
   `imm32` sign-extended to 64 bits at width 8 (SDM Vol.2 §2.2.1.6); `83` takes `imm8`
   sign-extended to the operand width; `80`/`C0`/`C1`/`F6` take `imm8`. `66` and `REX.W` select
   the width exactly as in §6.2; 32-bit operand-size override in 16-bit mode stays unsupported
   (existing prefix rule).
2. **Logic/test flags**: CF = 0, OF = 0, SF/ZF/PF from the result, AF unchanged (the SDM marks AF
   undefined; the engine leaves undefined flags unchanged, a deterministic convention). `NOT`
   changes no flags.
3. **`NEG`**: CF = 1 when the operand is non-zero, else 0; OF/SF/ZF/AF/PF computed as
   `SUB 0 - operand` through the existing `sub_flags` helper.
4. **Shifts**: the count is the immediate or `CL` value masked to 5 bits (6 bits for 64-bit
   operands). Masked count 0 leaves flags and the destination value unchanged (the destination
   is still accessed, so memory data bytes are counted). For count > 0: CF is the last bit
   shifted out; SF/ZF/PF from the result; AF unchanged; OF is updated only when the masked count
   is 1 (`SHL`: OF = MSB(result) XOR CF; `SHR`: OF = MSB(original); `SAR`: OF = 0) and is
   otherwise left unchanged. Counts at or above the operand size follow the same simulation
   (result 0 for `SHL`/`SHR`, sign fill for `SAR`, CF = last bit shifted out); this is the
   engine's deterministic extension of the SDM "undefined" cases. Only `/4`, `/5` and `/7` are
   whitelisted; `/0` `ROL`, `/1` `ROR`, `/2` `RCL`, `/3` `RCR` and `/6` stay
   `EXEC_ERR_UNSUPPORTED`.
5. **`LEA`**: the ModRM operand must be a memory form (`mod != 3`; register form returns
   `EXEC_ERR_UNSUPPORTED`). It writes the effective address computed by `decode_modrm` into the
   destination register at `md.width` with no memory access and no flag change: in 16-bit mode
   the value is the 16-bit offset (no segment translation); in 64-bit mode `[rel ...]` uses the
   next-instruction RIP base. `LEA` adds no data bytes to `cycle_count` (cost 1).
6. **Operands and failures**: register/memory access, segmented translation, write logging and
   rollback reuse `rm_get`/`rm_put`. Invalid group reg fields (`80`/`81`/`83` `/2` `ADC`, `/3`
   `SBB`; `F6`/`F7` `/4`–`/7`; `C0`/`C1`/`D0`–`D3` `/0`–`/3`, `/6`) return
   `EXEC_ERR_UNSUPPORTED` with zero state change.
7. **Profile gating**: all forms exist since 8086 and need only the mode baseline
   (`i8086`/`i386`/`x86-64`); no new `CpuDef` feature key or per-instruction profile gate is
   added.

### D3 — Flag-stack, `INTO` and segment-register instructions (Slice B)

Whitelist additions (SDM Vol.2 `PUSHF`/`POPF`, `INTO`, `MOV`, `PUSH`, `POP`; SDM Vol.1 §6.4):

| Opcode | Instruction | Modes |
| --- | --- | --- |
| `9C` / `9D` | `PUSHF`/`POPF` (operand-size variants `PUSHFD`/`PUSHFQ`, `POPFD`/`POPFQ`) | 16/32/64 |
| `CE` | `INTO` | 16/32 (64-bit unsupported) |
| `8C /r` | `MOV r/m16, Sreg` (reg field 0=ES, 1=CS, 2=SS, 3=DS; 4–7 unsupported) | 16/32/64 |
| `8E /r` | `MOV Sreg, r/m16` (reg field 0=ES, 2=SS, 3=DS; 1=CS and 4–7 unsupported) | 16/32/64 |
| `06` / `0E` / `16` / `1E` | `PUSH ES`/`CS`/`SS`/`DS` | 16/32 (64-bit unsupported) |
| `07` / `17` / `1F` | `POP ES`/`SS`/`DS` | 16/32 (64-bit unsupported) |

Rules:

1. **`PUSHF`/`POPF`**: use the stack slot width `md.stack_w` (2 in 16-bit mode; 4 in 32-bit
   mode, 2 with `66`; 8 in 64-bit mode, 2 with `66`). `PUSHF` pushes the 16-bit `FLAGS`
   zero-extended to the slot width; `POPF` writes the popped low 16 bits into `FLAGS` (all 16
   modeled bits including `IF`/`TF`/`DF`, no privilege checks) and advances `SP` by the slot
   width. No other register or flag changes; the stack bytes count as data bytes as usual.
2. **`INTO`**: in 16/32-bit modes, when `OF == 0` it is a one-byte no-op (`IP` advances, flags
   unchanged, `EXEC_OK`); when `OF == 1` it behaves exactly like `INT 4`: the trap callback is
   consulted with kind `TATUM_EMBED_TRAP_INT`, vector 4 (non-zero return advances `IP` past
   `CE`), otherwise segmented 16-bit mode delivers the IVT frame with the next `IP`, otherwise
   the step returns `EXEC_ERR_UNSUPPORTED` with zero state change. In 64-bit mode `CE` is
   invalid and returns `EXEC_ERR_UNSUPPORTED`.
3. **`MOV r/m16, Sreg` (`8C`) and `MOV Sreg, r/m16` (`8E`)**: the operand width is fixed at 16
   bits regardless of `66`/`REX.W`; the ModRM reg field selects the segment register
   (0=ES, 1=CS, 2=SS, 3=DS). `8C` writes the 16-bit segment value to the r/m16 destination
   (memory: 2 bytes at the ModRM EA; register: low 16 bits replaced, upper bits preserved per
   the engine's existing 16-bit GPR write rule). `8E` reads 16 bits (memory or register) and
   writes them into the segment register; no selector validation or descriptor load occurs in
   real mode, and loading `SS` does not model the one-instruction interrupt shadow. `8E` with
   reg field 1 (CS), `8C`/`8E` with reg fields 4–7 (FS/GS and reserved) return
   `EXEC_ERR_UNSUPPORTED` with zero state change. Flags unchanged.
4. **`PUSH Sreg`/`POP Sreg`**: 16/32-bit modes only. `PUSH` stores the 16-bit segment value
   zero-extended to `md.stack_w` and decrements `SP`; `POP` reads `md.stack_w` bytes, loads the
   low 16 bits into the segment register and increments `SP`. `0F` is a prefix/escape in the
   engine, not `POP CS` (no `POP CS` form). In 64-bit mode these opcodes return
   `EXEC_ERR_UNSUPPORTED`.
5. **Segment index mapping**: follows `ExecCpu.seg[4]`: CS=0, DS=1, ES=2, SS=3 (the same order
   as public `TATUM_EMBED_REG_CS`..`TATUM_EMBED_REG_SS` = 8..11).
6. **Profile gating**: all forms are 8086 baseline per mode; no new `CpuDef` feature key or
   per-instruction profile gate is added (FS/GS forms are excluded in D1).

### D4 — Real-mode `#UD` fault delivery (Slice C)

Public addition to `<tatum/tatum_embed.h>`:

```c
#define TATUM_EMBED_EXEC_FAULT 8
```

No new functions, callbacks, trap kinds or struct fields.

Rules:

1. **Scope of delivery**: only `EXEC_ERR_UD` raised by the CPU-profile gate (mode baseline or
   per-instruction gate, e.g. `CPUID` on a pre-486 profile) is delivered. `EXEC_ERR_UNSUPPORTED`
   (off-whitelist opcode, invalid ModRM reg field, invalid mode form), `EXEC_ERR_TRUNCATED`,
   `EXEC_ERR_BITS` and `EXEC_ERR_MEM_RANGE` remain host-visible failures with zero state change
   and never touch the IVT: engine whitelist gaps are not guest faults.
2. **Segmented 16-bit delivery**: when `segmented != 0 && bits == 16`, a profile-gated `#UD`
   performs the same real-mode IVT delivery as `INT`/`inject_irq` (`ivt_deliver`): push 16-bit
   `FLAGS`, `CS` and the **faulting** `IP` (the instruction start, not advanced) on the `SS`
   stack, decrement `SP` by 6 (16-bit wrap), clear `IF`/`TF`, load `CS:IP` from raw linear
   `0x18`/`0x1A` (vector 6). The step returns `TATUM_EMBED_EXEC_FAULT` (`= 8`, locked to
   `EXEC_ERR_FAULT = 8`). `#UD` is a fault, so delivery ignores `IF`; a halted CPU never reaches
   the gate (`EXEC_ERR_HALTED` is checked before fetch).
3. **No delivery elsewhere**: in flat 16-bit and in 32/64-bit modes a profile-gated `#UD` keeps
   returning `EXEC_ERR_UD` with zero state change (Phase 2 behavior preserved). The trap
   callback is not consulted for `#UD` (no new trap kind); the host observes faults through the
   result code, the state accessors and the write callbacks.
4. **Commit and rollback**: frame writes go through the per-step write log and are delivered to
   `on_mem_write` callbacks (coalesced, changed bytes only) before `exec_step` returns
   `TATUM_EMBED_EXEC_FAULT`. Frame/IVT bounds or write-log capacity failure returns
   `EXEC_ERR_MEM_RANGE` with full rollback (no writes, no callbacks). `TATUM_EMBED_EXEC_FAULT`
   is the one documented exception to the "non-OK result leaves state unchanged" rule; the
   `tatum_embed_cpu_step` and `exec_step` comments are updated to say so.
5. **Counters**: `TATUM_EMBED_EXEC_FAULT` does not advance `insn_count` or `cycle_count` (no
   instruction completed; consistent with `inject_irq`); `step_data_bytes`/`step_port_accesses`
   are cleared like any other step.
6. **No recursive-fault modeling**: if the vector-6 handler faults again, the next step simply
   delivers again; triple-fault reset is not modeled and the host decides when to stop.
7. **Result text**: `exec_result_message(EXEC_ERR_FAULT)` returns
   `"instruction fault delivered through real-mode IVT"`; `tatum_embed_exec_result_message`
   delegates to it. `TATUM_EMBED_EXEC_FAULT` is locked to `EXEC_ERR_FAULT` by a compile-time
   assertion in `src/tatum_embed.c` (same pattern as `IRQ_MASKED`). The state snapshot layout is
   unchanged.

### D5 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens and `include/tatum/tatum.h`/`TatumOptions` stay unchanged
  (INV-07, INV-08). `tatum-dbg` uses legacy flat `exec_init` with no profile, so `#UD` delivery
  never triggers there; opcodes added to the whitelist become executable under `T`/`G`
  (previously `DB012`), which is the intended INV-01 alignment between whitelist and tests.
  `int 0x21` stays `EXEC_ERR_UNSUPPORTED` in flat mode, so the existing `DB012` cases hold.
- Behavior change: a segmented 16-bit CPU with a CPU profile now delivers a profile-gated `#UD`
  to vector 6 and returns `TATUM_EMBED_EXEC_FAULT` instead of `TATUM_EMBED_EXEC_UD`; flat
  16-bit and 32/64-bit `#UD` behavior is unchanged. No existing test exercises segmented mode
  with a profile gate, so the change is additive for the suite.
- `include/tatum/tatum_embed.h` only appends `TATUM_EMBED_EXEC_FAULT 8`; no existing signature,
  struct layout or callback contract changes. `ExecCpu` gains no fields; `ExecResult` appends
  `EXEC_ERR_FAULT = 8`.
- `docs/design-execution-engine.md` §1.2 is amended: "Vectored `#UD`" becomes "real-mode `#UD`
  delivery through the IVT (ADR-0286); other faults (`#DE`, `#GP`, ...), PIC/APIC, protected
  mode and paging remain out of scope". §4 gains the logic/shift flag rules, §6 gains the new
  whitelist rows and a §6.5 Phase 4 subsection, §7 appends the `EXEC_ERR_FAULT` text, §9 gains
  a verification row and §10 gains the Phase 4 entry. No diagnostic codes are added or changed
  (`src/diag_codes.def` untouched); `docs/high-level-design.md` mentions Phase 4 in its
  `tatum_embed` bullet; `docs/zh-Hans/` mirrors are synced in the implementation round.
- Verification: unit tests in `tests/unit/test_exec.c` (logic/test/NOT/NEG flags and widths,
  shift count masking/CF/OF rules, `LEA` effective addresses in 16/32/64-bit and register-form
  rejection, group-1 immediates and rejected reg fields; `PUSHF`/`POPF` widths and flag
  round-trip, `INTO` taken/not-taken/trap-override/flat/64-bit, `8C`/`8E`/`PUSH`/`POP` segment
  forms and rejected reg fields; `#UD` delivery frame layout/order/flag clearing/faulting-IP
  value/IF=0 delivery/flat and 32/64-bit unchanged/off-whitelist non-delivery/bounds rollback/
  trap callback not consulted/counter unchanged) and `tests/unit/test_tatum_embed.c` (public
  result code, write-callback delivery, message text, reset preservation, existing examples'
  instruction sequences). Expected values come from SDM Vol.2 instruction pages, SDM Vol.1
  §6.4 real-mode interrupt handling, NASM 3.02 encodings verified 2026-12-29 and hand
  derivation; targeted `verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release
  CTest (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Deliver every off-whitelist/unsupported opcode as `#UD` through the IVT | Conflates engine gaps with guest faults: an `x86-64` guest would "handle" an SSE opcode via a vector-6 handler while the interpreter still cannot execute it; `EXEC_ERR_UNSUPPORTED` stays host-visible so missing engine coverage is never masked |
| A2. Reuse `EXEC_ERR_UD` after delivering the frame | Breaks the "non-OK result leaves IP/registers/flags/memory unchanged" contract that rollback and the host rely on; a separate `EXEC_ERR_FAULT` makes delivery observable and keeps every other failure a pure rollback |
| A3. Add a `TATUM_EMBED_TRAP_UD` host override kind | Host "handling" a fault would have to skip the faulting instruction (length-dependent), and a fault's saved IP is the faulting instruction; the result code, state accessors and write callbacks already expose the event without a new callback contract |
| A4. Include FS/GS segment forms now | Requires growing `ExecCpu.seg[4]` and the public `TatumEmbedCpuState.seg[4]`/register indices (ABI change) for no current consumer need; CS/DS/ES/SS cover real-mode IVT handlers |
| A5. Include rotates, `MUL`/`DIV`, `#DE` delivery, string ops, `XCHG`, `ADC`/`SBB` in the same phase | Not needed by the playground examples or the M3 real-mode demo; `#DE` would also need a fault source (divide instructions) and delivery rules beyond `#UD`, enlarging the risk surface |
| A6. Fold the virtual `%include`/`incbin` file-read callback into this ADR | `ADR-0281` §5 makes it conditional on a consumer need; no consumer uses includes yet, and mixing assembly-side file I/O into an execution-phase ADR weakens cohesion and reviewability |
| A7. Model `PUSHFD`/`PUSHFQ` as distinct mnemonics with separate opcodes | They are operand-size variants of `9C`/`9D`; the existing width model (`66`/`REX.W`/mode) already selects 2/4/8 bytes |
| A8. Treat `INTO` as a no-op or host-only trap | Misses the real-mode vector-4 frame on overflow; reusing the `INT 4` path matches SDM and keeps `INT`/`INTO` behavior identical |
| A9. Model the `POP SS`/`MOV SS` interrupt shadow | The engine has no pending-interrupt latch (ADR-0285 C1); an injectable IRQ is accepted immediately after `STI`, so a one-instruction shadow would be unobservable and untestable |
| A10. Count `#UD` delivery as an instruction/cycle step | No instruction completed; leaving both counters unchanged matches `inject_irq` and avoids inventing a cost for a fault |

## 4. Negative consequences

- The whitelist grows by roughly twenty opcode groups; `docs/design-execution-engine.md` §6,
  §4 and §9 and the test suite grow with it. Each group must pin flag behavior and rollback.
- `EXEC_ERR_FAULT` is a non-OK result that changes CPU state and memory, an explicit exception
  to the rollback rule that every consumer (and `tatum-dbg`'s error path) must know about; the
  header and design doc must state it in the same place as the invariant.
- A guest whose vector-6 entry is uninitialized (0:0) can loop on the fault; without
  triple-fault modeling the host must bound steps or stop on `TATUM_EMBED_EXEC_FAULT`.
- The shift flag rules for counts at or above the operand size and the "undefined flags stay
  unchanged" convention are engine-defined rather than hardware-exact; tests pin them, but a
  future timing/flag accuracy pass may revisit them.
- Previously off-whitelist instructions now execute in `tatum-dbg`; any user script relying on
  `DB012` for those opcodes changes behavior (INV-01 alignment, not a regression).
- FS/GS, rotates, `MUL`/`DIV` and string operations remain unsupported, so real-world DOS
  programs still need a further phase; this ADR narrows the gap to teaching and demo programs.

## 5. Review triggers

- `tatum-playground` needs FS/GS segment registers, rotates, `MUL`/`IMUL`/`DIV`/`IDIV`, `#DE`
  delivery, string instructions, `LOOP*`/`JCXZ`, `XCHG` or `ADC`/`SBB` → open a new L2 ADR.
- A consumer needs to intercept or skip `#UD` in the host (e.g. to emulate an instruction), or
  needs other faults (`#DE`, `#GP`, `#BP`) delivered through the IVT → new ADR adding the trap
  kind/fault-source contract.
- A consumer needs virtual `%include`/`incbin` file loading inside WASM → separate L2 ADR
  adding a caller-supplied file-read callback (`ADR-0281` §5 trigger).
- Protected-mode/IDT interrupt gates, NMI, `SYSENTER`/`SYSEXIT`/`IRETD`, or `SYSCALL` hardware
  side effects are needed → new L2 ADR.
- The `#UD` delivery semantics (faulting IP, no counters, no trap hook) force awkward host glue
  or conflict with a triple-fault expectation → revise this ADR while `Proposed`.

## 6. Basis and sources

- `ADR-0281` D1 (phase plan), D5/D6 (flat memory, write tracking, commit-only coalesced write
  callbacks), §5 review triggers (virtual file callback).
- `ADR-0284` D3 (CPU-profile gating and `EXEC_ERR_UD`), D5 (segmented 16-bit translation),
  §5 review triggers (`#UD` delivery deferred).
- `ADR-0285` D2–D4 (port/trap/IRQ contracts, `ivt_deliver`, counters, snapshot), §5 review
  triggers (`#UD` IVT delivery, `PUSHF`/`POPF`, `INTO`).
- `src/exec.c:227-245,396-432,525-665,891-918,920-1049,1053-1525,1531-1564,1640-1661`
  (flag helpers, `ivt_deliver`, `decode_modrm`/`rm_get`/`rm_put`, write commit, step core,
  whitelist arms, rollback/counter commit, result messages); `src/exec.h:59-68,84-120`
  (`ExecResult`, `ExecCpu`).
- `include/tatum/tatum_embed.h:29-37,236-239,292-302` (result codes, `tatum_embed_cpu_step`,
  `TatumEmbedCpuState`); `src/tatum_embed.c:46-53,590-599` (code locks, step wrapper, message).
- `docs/design-execution-engine.md` §1.2 (non-goals to amend), §2, §4 (flag semantics), §6/§6.2/
  §6.3/§6.4 (whitelist), §7 (result codes), §9 (verification matrix), §10 (phased plan).
- `tatum-playground/apps/web/src/examples.ts` (built-in examples using `xor`/`and`/`or`/`shl`/
  `shr`/`test`/`lea`/`add imm`/`cmp imm`), `docs/plan/roadmap.md` M3 exit criteria (real-mode
  PIT IRQ0 + keyboard IRQ1 + VGA system example).
- SDM Vol.2 pages `AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`/`SAL`/`SHL`/`SHR`/`SAR`/`LEA`/`ADD`/`SUB`/
  `CMP`/`PUSHF`/`POPF`/`INTO`/`MOV`/`PUSH`/`POP`; SDM Vol.1 §6.4 (real-mode interrupt handling);
  NASM 3.02 encodings (`31 C0`, `48 83 E0 5F`, `48 D1 E2`, `C1 EB 0B`, `A8 01`, `48 83 C7 02`,
  `48 81 F9 D0 07 00 00`, `F7 D8`/`66 F7 D8`, `F7 D0`, `9C`/`9D`/`66 9C`/`66 9D`, `06`/`1F`,
  `8C C0`/`66 8C C0`/`8E C0`/`8E D8`, `CE`, `8C 1F`, `8D 5A 04`, `0C 01`, `81 E3 FF 00`,
  `81 37 34 12`, `F6 07 05`, `F7 07 05 00`, `D1 27`, `25 00 FF`, `09 CB`, `33 14`, `F6 17`,
  `F7 1F`).
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
