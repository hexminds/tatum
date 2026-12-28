---
title: "Headless C11 embedding API Phase 5: real-mode arithmetic, rotates, string/REP and loop completion with #DE delivery (L2)"
adr_id: ADR-0287
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0287 Headless C11 Embedding API Phase 5: Real-Mode Arithmetic, Rotates, String/REP and Loop Completion with `#DE` Delivery (L2)

- **Status**: Accepted (2026-12-29; owner approved via "提交 确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `ADC`/`SBB`, `XCHG`, one-operand
  `MUL`/`IMUL`/`DIV`/`IDIV`, `CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`, `CLC`/`STC`/`CMC`,
  rotates, string instructions with `REP`/`REPE`/`REPNE` and `CLD`/`STD`, `LOOP*`/`JCXZ`,
  `RET imm16`, the `EXEC_STEP_WRITE_CAP` increase and real-mode `#DE` delivery with the new
  `EXEC_ERR_DIVIDE` result code (`src/exec.{h,c}`, `include/tatum/tatum_embed.h`,
  `src/tatum_embed.c`); unit tests and document sync.
- **Related**: `ADR-0286` §5 review triggers (rotates, `MUL`/`IMUL`/`DIV`/`IDIV`, `#DE` delivery,
  string instructions, `LOOP*`/`JCXZ`, `XCHG`, `ADC`/`SBB`), `ADR-0285` D3/D4 (real-mode IVT
  delivery, fault commit path, counters), `ADR-0284` D3/D5 (profile gating, segmented 16-bit),
  `ADR-0281` D1/D5/D6 (flat memory, write tracking, commit-only callbacks), `ADR-0112`,
  `TC-479`, `TC-480`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0286` (Phase 4) completed the integer ALU and flag/segment instructions the playground's
built-in examples use, and added real-mode `#UD` delivery through IVT vector 6. Its §5 review
triggers list the remaining 8086 integer instructions a real-mode system demo (PIT IRQ0,
keyboard IRQ1, VGA text/framebuffer) and teaching programs typically need: rotates,
`MUL`/`IMUL`/`DIV`/`IDIV` with `#DE` delivery, string instructions, `LOOP*`/`JCXZ`, `XCHG` and
`ADC`/`SBB`. The current tree (after `330f4c12`) still rejects all of them:

- `exec_step_core` (`src/exec.c:1006`) handles group-1 `80`/`81`/`83` only for `/0 /1 /4..7`
  and explicitly rejects `/2` `ADC` and `/3` `SBB` (`src/exec.c:1345`); `F6`/`F7` accepts only
  `/0..3` and rejects `/4..7` (`src/exec.c:1455`); the shift arm accepts only `/4 /5 /7` and
  rejects rotates (`src/exec.c:1426`); there is no arm for `10..15`, `18..1D`, `86`/`87`,
  `91..97`, `98`/`99`, `A4..A7`, `AA..AF`, `E0..E3`, `C2`, `F5`/`F8`/`F9`, `FC`/`FD`.
- Prefix parsing (`src/exec.c:1079-1139`) rejects `F2`/`F3` in 32/64-bit modes and does not
  parse them at all in 16-bit mode, so `REP`-prefixed string instructions cannot decode.
- `EXEC_STEP_WRITE_CAP` is 256 bytes (`src/exec.h:71`); a classic `rep stosw` clearing the
  80×25 VGA text buffer writes 4,000 bytes and would trip the capacity guard in `mem_put`
  (`src/exec.c:185`) even if string instructions were implemented.
- `ExecResult` ends at `EXEC_ERR_FAULT = 8` (`src/exec.h:68`); `exec_result_message`
  (`src/exec.c:2012`) and `tatum_embed.h:29-38` have no code for an undelivered `#DE`.
  `raise_ud` (`src/exec.c:506`) delivers only vector 6 in segmented 16-bit mode.

This ADR decides the Phase 5 instruction scope, the string/REP execution model, the write-log
capacity adjustment, and `#DE` fault delivery with one appended result code, while keeping
earlier phases' behavior unchanged on paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-480` (`Draft`) on 2026-12-29 with
no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-480`
confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2: an appended public result code, new execution-time semantics for whitelist
opcodes, an internal `ExecCpu` size change, and an amendment of the execution engine design.
The work is split into four independently testable slices under one ADR and one card.

### D1 — Four slices; 8086-baseline integer completion; FS/GS and later-ISA forms stay out of scope

- **Slice A — arithmetic, flags and conversion**: `ADC`/`SBB` (all register/memory/accumulator
  forms and group-1 `/2` `/3`), `XCHG`, one-operand `MUL`/`IMUL`/`DIV`/`IDIV`, `CBW`/`CWD`/
  `CWDE`/`CDQ`/`CDQE`/`CQO`, `CLC`/`STC`/`CMC`.
- **Slice B — rotates**: `ROL`/`ROR`/`RCL`/`RCR` on `C0`/`C1`, `D0`/`D1`, `D2`/`D3` (`/0..3`).
- **Slice C — string instructions and direction flag**: `MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`
  (`A4`–`A7`, `AA`–`AF`) with `REP`/`REPE`/`REPNE` (`F2`/`F3`) and `CLD`/`STD` (`FC`/`FD`).
- **Slice D — loops and near return**: `LOOP`/`LOOPE`/`LOOPNE` (`E0`–`E2`), `JCXZ`/`JECXZ`/
  `JRCXZ` (`E3`) and `RET imm16` (`C2`).
- **`#DE` delivery** is part of Slice A because `DIV`/`IDIV` are its only fault sources here.

Not in this ADR:

- FS/GS segment registers and their forms (`8C`/`8E` reg 4/5, `0F A0`/`A1`/`A8`/`A9`): adding
  them changes `ExecCpu.seg[4]`, `TatumEmbedCpuState.seg[4]` and the register index space;
  real-mode 8086 demos use only ES/CS/SS/DS. Deferred to a separate L2 ADR with an explicit
  ABI decision.
- `MOVZX`/`MOVSX` (`0F B6`/`B7`/`BE`/`BF`), two-/three-operand `IMUL` (`0F AF`, `69`, `6B`),
  `PUSHA`/`POPA` (`60`/`61`), `LAHF`/`SAHF` (`9E`/`9F`), `XLAT` (`D7`): 186/386+ forms not
  needed by the 8086 real-mode demo; adding them would also require per-instruction profile
  gates or new `CpuDef` keys, which this phase does not add.
- Far control transfer (`CALL`/`JMP` far, `RETF`), `INS`/`OUTS`, `LOCK`, `67` address-size
  override, `BOUND`, `ENTER`/`LEAVE`, `SALC`, `HLT` wake changes, protected-mode/IDT/paging,
  NMI, `SYSENTER`/`SYSEXIT`/`IRETD`, `#BP`/`#GP`/other fault delivery.
- `#DE` host interception via the trap callback; no new `TATUM_EMBED_TRAP_*` kind.

Profile gating: every new form is baseline for its mode (`i8086` in 16-bit, `i386` in 32-bit,
`x86-64` in 64-bit): `98`/`99` are `CBW`/`CWD` in 16-bit and `CWDE`/`CDQ`/`CDQE`/`CQO` in
32/64-bit, all baseline for those modes. No new `CpuDef` feature key or per-instruction gate is
added.

### D2 — Arithmetic, flags and conversion (Slice A)

| Group | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `ADC` | `10`/`11`/`12`/`13` r/m↔r; `14` `AL, imm8`; `15` `AX|EAX|RAX, imm`; `80 /2 ib`; `81 /2 iw/id`; `83 /2 ib` | 8/16/32/64 | per `add_flags` with carry-in |
| `SBB` | `18`/`19`/`1A`/`1B` r/m↔r; `1C` `AL, imm8`; `1D` `AX|EAX|RAX, imm`; `80 /3`; `81 /3`; `83 /3` | 8/16/32/64 | per `sub_flags` with borrow-in |
| `XCHG` | `86`/`87` r/m↔r; `90+r` (`91`–`97`, and `90` with `REX.B`) | 8/16/32/64 | unchanged |
| `MUL`/`IMUL` | `F6 /4` `/5` (r/m8); `F7 /4` `/5` (r/m16/32/64) | one-operand | `CF`/`OF` set; `SF`/`ZF`/`AF`/`PF` unchanged |
| `DIV`/`IDIV` | `F6 /6` `/7` (r/m8); `F7 /6` `/7` (r/m16/32/64) | one-operand | unchanged; `#DE` on divisor 0 or quotient overflow |
| `CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO` | `98` / `99` | mode/operand-size variants | unchanged |
| `CLC`/`STC`/`CMC` | `F8` / `F9` / `F5` | all modes | `CF` only |

Rules:

1. **`ADC`/`SBB`**: extend the existing flag helpers with a carry-in variant
   (`add_flags_carry`/`sub_flags_carry`, with the existing `add_flags`/`sub_flags` delegating
   with carry 0 so existing arms are unchanged). `ADC` computes `a + b + CF`, `SBB` computes
   `a - b - CF`; `CF`, `OF`, `SF`, `ZF`, `PF`, `AF` follow the SDM `ADC`/`SBB` pages. `80`/`81`/
   `83` `/2` `/3` join the existing group-1 arm; `/2`/`/3` are no longer rejected.
2. **`XCHG`**: `86`/`87` swap the r/m operand and the reg operand at byte/`md.width` width via
   `rm_get`/`rm_put`/`op_get`/`op_set`; flags unchanged. `91`–`97` swap the accumulator with
   the encoded register at `md.width` (16/32/64 per mode, `66`, `REX.W`); `90` stays `NOP`
   unless `REX.B` is set, in which case it is `XCHG` with R8–R15 (`90` with `REX.W` alone is
   still `NOP`). Memory forms count data bytes for both the read and the write.
3. **`MUL`/`IMUL`**: one-operand forms follow SDM: `F6 /4` `AL * r/m8 -> AX`, `F7 /4`
   `AX/EAX/RAX * r/m -> DX:AX`/`EDX:EAX`/`RDX:RAX`; `/5` is the signed variant. `CF = OF` is
   set when the upper half is non-zero (`MUL`) or not the sign extension of the lower half
   (`IMUL`); `SF`/`ZF`/`AF`/`PF` are undefined in the SDM and stay unchanged. For `F6` the
   implicit accumulator pair is always `AH:AL` regardless of REX; the ModRM r/m byte follows
   the normal 8-bit register rules.
4. **`DIV`/`IDIV`**: `F6 /6`/`/7` divide `AX` by r/m8 into `AL` quotient and `AH` remainder;
   `F7 /6`/`/7` divide `DX:AX`, `EDX:EAX` or `RDX:RAX` by r/m16/32/64. A zero divisor or a
   quotient that does not fit the destination width raises `#DE`; no register, flag or memory
   write is committed. All flags are undefined in the SDM and stay unchanged on success. The
   64-bit forms use a portable 128-by-64 helper built from 64-bit halves in `src/exec.c` (no
   compiler-specific `__int128`, preserving MSVC/GCC/Clang portability, INV-05/INV-08).
   If the memory operand read fails (`EXEC_ERR_MEM_RANGE`) or the instruction bytes are
   truncated, that error takes precedence over `#DE`.
5. **`98`/`99`**: `98` is `CBW` in 16-bit mode, `CWDE` in 32-bit mode and 64-bit mode without
   `REX.W`, and `CDQE` with `REX.W`; `99` is `CWD` in 16-bit mode, `CDQ` in 32-bit mode and
   64-bit mode without `REX.W`, and `CQO` with `REX.W`. They write `AX`, `DX:AX`, `EAX`, `EDX:EAX`,
   `RAX` or `RDX:RAX` from the sign of the narrower accumulator; flags unchanged.
6. **`CLC`/`STC`/`CMC`**: set, clear or toggle `CF` only; no other flag changes.

### D3 — Rotates (Slice B)

| Instruction | Opcodes | Forms |
| --- | --- | --- |
| `ROL`/`ROR`/`RCL`/`RCR` | `C0`/`C1` (`/0..3 ib`), `D0`/`D1` (count 1), `D2`/`D3` (`/0..3`, count `CL`) | 8/16/32/64 |

Rules:

1. **Count masking**: the count is masked to 5 bits (6 bits for 64-bit operands). A masked
   count of 0 leaves the destination value and all flags unchanged (the destination is still
   accessed, so memory data bytes are counted).
2. **`ROL`/`ROR`**: for count > 0, `CF` is the last bit rotated out; `OF` is updated only when
   the masked count is 1 (`ROL`: `MSB(result) XOR CF`; `ROR`: `MSB(result) XOR MSB-1(result)`)
   and is otherwise unchanged; `SF`/`ZF`/`AF`/`PF` are unchanged (SDM `ROL`/`ROR` pages).
3. **`RCL`/`RCR`**: rotate through `CF`. The masked count is reduced modulo
   `(operand size + 1)`; if the reduced count is 0, the destination value and all flags are
   unchanged. For a non-zero reduced count, `CF` is the last bit rotated out; `OF` is updated
   only when the reduced count is 1 (`RCL`: `MSB(result) XOR CF`; `RCR`: `MSB(result) XOR
   MSB-1(result)`) and is otherwise unchanged; `SF`/`ZF`/`AF`/`PF` are unchanged (SDM
   `RCL`/`RCR` pages).
4. **`/6`** (`SAL`-style reserved extension) stays `EXEC_ERR_UNSUPPORTED` with zero state
   change, as do `/0..3` on other opcode groups; the existing `SHL`/`SHR`/`SAR` arms keep their
   current behavior.

### D4 — String instructions, REP prefixes and direction flag (Slice C)

| Instruction | Opcodes | Operation |
| --- | --- | --- |
| `MOVS` | `A4` (byte), `A5` (word/dword/qword) | `[ES:DI] = [DS:SI]` |
| `CMPS` | `A6` (byte), `A7` (word/dword/qword) | flags from `[DS:SI] - [ES:DI]` |
| `STOS` | `AA` (byte), `AB` (word/dword/qword) | `[ES:DI] = AL/AX/EAX/RAX` |
| `LODS` | `AC` (byte), `AD` (word/dword/qword) | `AL/AX/EAX/RAX = [DS:SI]` |
| `SCAS` | `AE` (byte), `AF` (word/dword/qword) | flags from `AL/AX/EAX/RAX - [ES:DI]` |
| `CLD`/`STD` | `FC`/`FD` | clear/set `DF` (bit 10) |

Rules:

1. **Widths and addresses**: byte forms are 8-bit; word forms use `md.width` (16-bit mode
   `2`, 32-bit mode `4` or `66` `2`, 64-bit mode `4`, `66` `2` or `REX.W` `8`). The address
   size is the mode default: `SI`/`DI`/`CX` in 16-bit, `ESI`/`EDI`/`ECX` in 32-bit,
   `RSI`/`RDI`/`RCX` in 64-bit. `67` address-size override remains unsupported.
2. **Direction and addressing**: after each iteration `SI`/`DI` (or 32/64-bit forms) advance
   by the operand size when `DF == 0` and retreat when `DF == 1` (16-bit offsets wrap at
   16 bits). The source segment defaults to `DS` and is overridable by a segment-override
   prefix in segmented 16-bit mode (existing rules, §2.2 of the design); the destination
   segment is always `ES`. In flat and 32/64-bit modes linear addresses are the offsets and
   segment overrides remain unsupported.
3. **Prefixes**: `F3` (`REP`/`REPE`) and `F2` (`REPNE`) are parsed in all modes (16-bit mode
   gains `F2`/`F3` parsing alongside its segmented-only segment overrides; 32/64-bit prefix
   parsing records them instead of rejecting). `67` and `F0` stay unsupported. A `REP` prefix
   on any opcode other than the string instructions above returns `EXEC_ERR_UNSUPPORTED` with
   zero state change; multiple `REP` prefixes use the last one. For `MOVS`/`STOS`/`LODS` both
   `F2` and `F3` repeat unconditionally while the count is non-zero; for `CMPS`/`SCAS`, `F3`
   repeats while `ZF == 1` and `F2` while `ZF == 0`.
4. **Count and termination**: the count is `CX`/`ECX`/`RCX` (address-size width). A zero count
   performs no memory access, leaves flags unchanged and advances `IP`; a non-zero count
   decrements the counter after each iteration (written back to the counter register). `CMPS`
   and `SCAS` update flags on every comparison via `sub_flags`; the final flags reflect the
   last comparison. `MOVS`/`STOS`/`LODS` leave flags unchanged.
5. **Bounds, rollback and cycle model**: every read/write is bounds-checked; a bounds or
   write-log capacity failure returns `EXEC_ERR_MEM_RANGE`/`EXEC_ERR_UNSUPPORTED` with full
   rollback (no writes, no callbacks). A successful `REP` string instruction is one instruction
   (`insn_count` +1); `cycle_count` is `1 + data bytes` where each iteration's source read and
   destination write count as data bytes (and `LODS`/`STOS`/`SCAS`/`CMPS` count their single
   or double memory operand bytes). Write callbacks are delivered per changed byte as usual.
6. **Write-log capacity**: `EXEC_STEP_WRITE_CAP` rises from 256 to 4096 bytes so a classic
   80×25 VGA text clear (`rep stosw`, 4,000 bytes) fits in one step. `ExecCpu` grows
   accordingly (`tatum-dbg`'s stack `Dbg` grows by roughly 60 KiB; `TatumEmbedCpu` is heap
   allocated and opaque, so the public ABI is unchanged). A single instruction that writes
   more than 4,096 bytes still fails through the existing capacity guard with
   `EXEC_ERR_UNSUPPORTED` and full rollback; the bound is documented and tested.

### D5 — Loops and near return (Slice D)

| Instruction | Opcodes | Semantics |
| --- | --- | --- |
| `LOOPNE`/`LOOPE`/`LOOP` | `E0`/`E1`/`E2 cb` | decrement counter (`CX`/`ECX`/`RCX`), no flag change; branch on `rel8` if new count != 0 and (`LOOPE`: `ZF == 1`; `LOOPNE`: `ZF == 0`; `LOOP`: always) |
| `JCXZ`/`JECXZ`/`JRCXZ` | `E3 cb` | branch on `rel8` if the address-size counter is zero; flags unchanged |
| `RET imm16` | `C2 iw` | pop the return address at `md.stack_w` and add `imm16` to `SP` |

Rules:

1. The counter width follows the mode address size (16/32/64 bits); `67` remains unsupported.
   The branch displacement is sign-extended `rel8` and 16-bit `IP` wraps in 16-bit mode.
2. `LOOP*` decrements the counter without changing flags; the branch condition uses the
   existing `ZF` bit. `JCXZ`/`JECXZ`/`JRCXZ` does not modify the counter or flags.
3. `RET imm16` uses the existing `C3` return stack width (`md.stack_w`) and zero-extends the
   16-bit immediate added to `SP`; flags unchanged. `RETF` and far calls remain out of scope.

### D6 — Real-mode `#DE` delivery and `EXEC_ERR_DIVIDE` (Slice A)

Public addition to `<tatum/tatum_embed.h>`:

```c
#define TATUM_EMBED_EXEC_DIVIDE 9
```

Internal addition to `ExecResult` (`src/exec.h`):

```c
EXEC_ERR_DIVIDE = 9 /* divide error (#DE), no real-mode IVT delivery in this mode */
```

Rules:

1. **Fault source**: `DIV`/`IDIV` (`F6`/`F7` `/6`/`/7`) raise `#DE` when the divisor is zero
   or the quotient does not fit the destination width. No register, flag or memory write is
   committed; the faulting `IP` is the instruction start (`snap_ip`).
2. **Segmented 16-bit delivery**: generalize `raise_ud` into a shared `raise_fault(c, vector,
   fault_ip, &new_ip, flat_result)` helper. `#UD` keeps vector 6 and flat result `EXEC_ERR_UD`;
   `#DE` uses vector 0 and flat result `EXEC_ERR_DIVIDE`. In segmented 16-bit mode both deliver
   the IVT frame (`FLAGS`, `CS`, faulting `IP` on the `SS` stack, `IF`/`TF` cleared, `IP`/`CS`
   from raw linear `vector*4`), ignore `IF`, never consult the trap callback, commit frame
   writes to `on_mem_write` and return `EXEC_ERR_FAULT` (`8`) with `insn_count`/`cycle_count`
   unchanged.
3. **No delivery elsewhere**: in flat 16-bit and in 32/64-bit modes `#DE` returns
   `EXEC_ERR_DIVIDE` (`9`, `TATUM_EMBED_EXEC_DIVIDE`) with zero state change; `#UD` behavior
   is unchanged (`EXEC_ERR_UD`).
4. **Bounds and rollback**: stack/IVT bounds or write-log capacity failure during delivery
   returns `EXEC_ERR_MEM_RANGE` with full rollback and zero callbacks, same as `#UD`.
   `EXEC_ERR_FAULT` remains the one documented exception to the non-OK rollback rule.
5. **Result text and locking**: `exec_result_message(EXEC_ERR_DIVIDE)` returns
   `"divide error (no real-mode IVT delivery)"`; `tatum_embed_exec_result_message` delegates.
   `src/tatum_embed.c` appends a compile-time assertion locking
   `TATUM_EMBED_EXEC_DIVIDE == EXEC_ERR_DIVIDE`. `EXEC_ERR_FAULT`'s existing text
   `"instruction fault delivered through real-mode IVT"` covers both `#UD` and `#DE`.
6. **No new trap kind**: the host observes `#DE` through the result code, state accessors and
   write callbacks, mirroring `#UD` (`ADR-0286` D4); `TATUM_EMBED_TRAP_*` is unchanged.

### D7 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens and `include/tatum/tatum.h`/`TatumOptions` stay unchanged
  (INV-07, INV-08). New opcodes become executable under `tatum-dbg` `T`/`G` (previously
  `DB012`); `#DE` in flat mode returns `EXEC_ERR_DIVIDE` and prints its message through the
  existing `DB012` path. No diagnostic codes are added or changed (`src/diag_codes.def`
  untouched).
- `include/tatum/tatum_embed.h` only appends `TATUM_EMBED_EXEC_DIVIDE 9`; no existing
  signature, struct layout or callback contract changes. `ExecCpu` gains no public fields, but
  its internal `step_writes` array grows with `EXEC_STEP_WRITE_CAP` (256 -> 4096); existing
  tests that pin the old capacity threshold are updated. `ExecResult` appends
  `EXEC_ERR_DIVIDE = 9`.
- `docs/design-execution-engine.md` gains Phase 5 semantics (§2.8, §4 flag rules for `ADC`/`SBB`
  and rotates, §6 whitelist rows and a §6.6 Phase 5 subsection, §7 result text, §9 verification
  row, §10 phased plan); `docs/high-level-design.md` mentions Phase 5 in its `tatum_embed`
  bullet; `docs/zh-Hans/` mirrors are synced in the implementation round. No diagnostic codes
  change; `docs/test-cases.md` is regenerated via `gen_test_docs.py`.
- Verification: unit tests in `tests/unit/test_exec.c` (ADC/SBB carry/borrow and all widths,
  group-1 `/2` `/3`, XCHG register/memory/`90+r`/REX.B, MUL/IMUL flags and widths, DIV/IDIV
  quotient/remainder and `#DE` divide-by-zero/quotient-overflow, 64-bit 128-by-64 helper,
  CBW/CWD/CWDE/CDQ/CDQE/CQO, CLC/STC/CMC; rotates count masking/through-CF/OF and unchanged
  SF/ZF/AF/PF; string instructions byte/word/dword/qword, DF=0/1, REP/REPE/REPNE, zero count,
  source segment override and ES destination, bounds/capacity rollback, prefix rejection on
  non-string opcodes, 16-bit `F2`/`F3` parsing; LOOP/LOOPE/LOOPNE, JCXZ/JECXZ/JRCXZ, RET imm16;
  `#DE` delivery frame vector 0/faulting IP/IF/TF cleared/flat and 32/64-bit
  `EXEC_ERR_DIVIDE`/bounds rollback/counters unchanged/trap hook not consulted) and
  `tests/unit/test_tatum_embed.c` (public `TATUM_EMBED_EXEC_DIVIDE = 9`, message text, delivered
  `#DE` returns `TATUM_EMBED_EXEC_FAULT` with write callbacks, REP string program through the
  public handle, state snapshot and counters). Expected values come from SDM Vol.2 instruction
  pages, NASM 3.02 encodings verified 2026-12-29 and hand derivation; targeted
  `python tools/verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest
  (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Include FS/GS segment registers in Phase 5 | Changes `ExecCpu.seg[4]`, `TatumEmbedCpuState.seg[4]` and the register index space (public snapshot ABI); 8086 real-mode demos use only ES/CS/SS/DS; defer to a separate L2 ADR |
| A2. Deliver `#DE` through a new host trap kind instead of a result code | `#UD` established the result-code contract with no trap hook; a trap kind would require skip-length logic and a new callback contract for no consumer need |
| A3. Reuse `EXEC_ERR_FAULT` for undelivered `#DE` in flat/32/64-bit modes | `EXEC_ERR_FAULT` means "delivered through real-mode IVT" and commits state; a flat-mode `#DE` must be distinguishable and leave state unchanged, mirroring `EXEC_ERR_UD` vs `EXEC_ERR_FAULT` |
| A4. Keep `EXEC_STEP_WRITE_CAP` at 256 and reject larger `REP` string operations | A classic 80×25 VGA text clear writes 4,000 bytes; a 256-byte cap would make the M3 real-mode demo fail; raising to 4,096 bytes covers it with a documented bound |
| A5. Include `MOVZX`/`MOVSX`, two-/three-operand `IMUL`, `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT` | 186/386+ forms not needed by the 8086 real-mode demo and would require per-instruction profile gates or new `CpuDef` keys; defer to a later phase |
| A6. Model `#DE` as a host trap callback | Same reasons as A2; faults are observed through result codes and state accessors |
| A7. Keep 16-bit prefix parsing free of `F2`/`F3` and implement `REP` only in 32/64-bit modes | Real-mode 16-bit system demos use `rep stosw`/`rep movsw`; rejecting `F2`/`F3` in 16-bit mode defeats the purpose of Slice C |
| A8. Use compiler `__int128` for 64-bit `DIV`/`IDIV` | MSVC does not support `__int128`; INV-05/INV-08 require a portable pure-C11 implementation |
| A9. Reuse the shift core for rotates | Rotates affect only `CF`/`OF` (not `SF`/`ZF`/`PF`) and `RCL`/`RCR` rotate through `CF` with modulo `(size + 1)` counts; a separate rotate helper is clearer and testable |
| A10. Count each `REP` iteration as a separate instruction | `insn_count` counts executed instructions; `cycle_count` already accounts for data bytes, so one `REP` instruction increments `insn_count` once and `cycle_count` by `1 + data bytes` |

## 4. Negative consequences

- The whitelist grows by four instruction groups; `docs/design-execution-engine.md` §2/§4/§6/§7/
  §9/§10 and the test suite grow with it. Each group must pin flag behavior, bounds and
  rollback.
- `ExecCpu` grows by roughly 60 KiB (`step_writes` 256 -> 4,096 slots); `tatum-dbg`'s stack
  `Dbg` grows accordingly. A single instruction that writes more than 4,096 bytes still fails
  with `EXEC_ERR_UNSUPPORTED` and rolls back; very large `REP` operations need a loop or a
  future dynamic journal.
- `EXEC_ERR_DIVIDE = 9` is a new public result code; consumers must map it in their result
  tables. `#DE` delivery in segmented 16-bit mode shares `EXEC_ERR_FAULT` with `#UD`, so the
  host distinguishes the vector through the IVT handler and state rather than the result code.
- The 64-bit `DIV`/`IDIV` portable helper is a non-trivial algorithm; bugs there can affect
  only 64-bit division and are covered by dedicated unit cases.
- Rotates and string instructions add flag/prefix edge cases (masked counts, `RCL`/`RCR`
  modulo, `REP` zero count, DF, segment overrides) that must be pinned by tests; the
  deterministic conventions for SDM "undefined" cases are engine-defined.
- Previously off-whitelist instructions now execute in `tatum-dbg`; user scripts relying on
  `DB012` for those opcodes change behavior (INV-01 alignment, not a regression).

## 5. Review triggers

- `tatum-playground` needs FS/GS segment registers, `MOVZX`/`MOVSX`, two-/three-operand
  `IMUL`, `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `LOCK`
  or `67` address-size override -> open a new L2 ADR (FS/GS also needs an ABI decision).
- A consumer needs a single instruction to write more than 4,096 bytes (e.g. a full 64 KiB
  `rep stosb`) or needs `REP` beyond the fixed write log -> new ADR for a compact/dynamic
  write journal or a chunked-string contract.
- A consumer needs host interception of `#DE` or delivery of other faults (`#BP`, `#GP`, ...)
  through the IVT -> new ADR adding the trap kind/fault-source contract.
- Protected-mode/IDT interrupt gates, NMI, `SYSENTER`/`SYSEXIT`/`IRETD`, or `SYSCALL`
  hardware side effects are needed -> new L2 ADR.
- The deterministic shift/rotate/string undefined-flag conventions or the cycle model conflict
  with a consumer expectation -> revise this ADR while `Proposed` or open a follow-up ADR
  after `Accepted`.

## 6. Basis and sources

- `ADR-0286` §5 review triggers (rotates, `MUL`/`IMUL`/`DIV`/`IDIV`, `#DE` delivery, string
  instructions, `LOOP*`/`JCXZ`, `XCHG`, `ADC`/`SBB`), D2/D3/D4 (flag, segment and `#UD`
  delivery conventions), D5 (compatibility/verification).
- `ADR-0285` D3/D4 (`ivt_deliver`, `int_deliver`, real-mode IVT frame, counters, rollback),
  `ADR-0284` D3/D5 (profile gating, segmented 16-bit/A20), `ADR-0281` D1/D5/D6 (flat memory,
  write tracking, commit-only callbacks).
- `src/exec.c:178-202,227-297,373-432,446-514,977-1004,1006-1139,1143-1886,1892-1936,2012-2035`
  (`mem_put` capacity guard, flag helpers, segmented memory helpers, `ivt_deliver`/`raise_ud`,
  write commit, step core, prefix parsing, whitelist arms, rollback/counter commit, result
  messages); `src/exec.h:59-121` (`ExecResult`, `EXEC_STEP_WRITE_CAP`, `ExecCpu`).
- `include/tatum/tatum_embed.h:29-38,236-243,296-306` (result codes, `tatum_embed_cpu_step`,
  `TatumEmbedCpuState`); `src/tatum_embed.c:46-56,591-599` (code locks, step/message wrappers).
- `docs/design-execution-engine.md` §1.2, §2, §4, §6, §6.5, §7, §9, §10.
- SDM Vol.2 pages `ADC`/`SBB`/`XCHG`/`MUL`/`IMUL`/`DIV`/`IDIV`/`CBW`/`CWD`/`CWDE`/`CDQ`/
  `CDQE`/`CQO`/`CLC`/`STC`/`CMC`/`ROL`/`ROR`/`RCL`/`RCR`/`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`/
  `CLD`/`STD`/`LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`RET`; SDM Vol.1 §6.4 (real-mode interrupt
  handling).
- NASM 3.02 encodings verified 2026-12-29: 16-bit `66 11 D8` (`adc eax, ebx`), `80 17 05`
  (`adc byte [bx], 5`), `19 C8` (`sbb ax, cx`), `93` (`xchg ax, bx`), `86 07`, `F6 E3`
  (`mul bl`), `F7 EB` (`imul bx`), `F7 F3` (`div bx`), `F6 3F` (`idiv byte [bx]`), `98`/`99`,
  `F8`/`F9`/`F5`, `FC`/`FD`, `D0 C0` (`rol al, 1`), `D3 CB` (`ror bx, cl`), `C0 17 03`
  (`rcl byte [bx], 3`), `66 D1 D8` (`rcr eax, 1`), `A4`/`F3 A5`/`F3 A6`/`F2 AE`/`AB`/`AC`/
  `F3 AB`, `E2 FE`/`E1 FE`/`E0 FE`/`E3 FE`, `C2 04 00`; 64-bit `48 11 D8`, `4D 19 C8`,
  `48 91`, `41 90`, `49 90`, `48 F7 E3`/`EB`/`F3`/`FB`, `48 98`/`48 99`, `48 D1 C0`,
  `48 D3 D8`, `48 A5`, `F3 48 A5`, `F3 48 A7`, `F2 48 AF`, `F3 48 AB`, `E2 FE`..`E3 FE`,
  `C2 08 00`.
- `tatum-playground/docs/plan/roadmap.md` M3 exit criteria (real-mode PIT IRQ0 + keyboard
  IRQ1 + VGA system example), `tatum-playground/apps/web/src/examples.ts` (built-in examples).
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
