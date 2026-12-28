---
title: "Headless C11 embedding API Phase 6: 186/386 integer extensions with per-instruction CPU profile gating (L2)"
adr_id: ADR-0288
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0288 Headless C11 Embedding API Phase 6: 186/386 Integer Extensions with Per-Instruction CPU Profile Gating (L2)

- **Status**: Accepted (2026-12-29; owner approved via "确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `LAHF`/`SAHF`/`XLAT`, `PUSHA`/`POPA`,
  `PUSH imm`, `ENTER`/`LEAVE`, two-/three-operand `IMUL`, `MOVZX`/`MOVSX`, and a shared
  per-instruction CPU profile gate (`i80186` / `i386`, with `CPUID`'s `i486` check folded onto
  it) in `src/exec.c`; unit tests and document sync.
- **Related**: `ADR-0287` §5 review triggers (`MOVZX`/`MOVSX`, two-/three-operand `IMUL`,
  `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT`), `ADR-0284` D3 (mode-baseline profile gate and
  `EXEC_ERR_UD`), `ADR-0286` D4 / `ADR-0287` D1 (`raise_ud`/`raise_fault` real-mode IVT
  delivery), `ADR-0281` D1/D5/D6 (flat memory, write log, commit-only callbacks), `ADR-0112`,
  `TC-480`, `TC-481`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0287` (Phase 5) completed the 8086-baseline integer core: `ADC`/`SBB`, `XCHG`,
one-operand `MUL`/`IMUL`/`DIV`/`IDIV`, conversions/flags, rotates, strings with `REP`/`DF`,
`LOOP*`/`JCXZ` and `RET imm16` (commit `95e9c604`). Its §5 review triggers list the next
integer forms a real-mode system demo (PIT IRQ0, keyboard IRQ1, VGA text/framebuffer) and
teaching programs use: `LAHF`/`SAHF`, `XLAT`, `PUSHA`/`POPA`, `MOVZX`/`MOVSX`,
two-/three-operand `IMUL` (plus the remaining 8086/186/386 groups). The current tree still
rejects all of them:

- `exec_step_core` (`src/exec.c:1303`) has no arm for `9E`/`9F` (SAHF/LAHF), `D7`
  (XLAT/XLATB), `60`/`61` (PUSHA/POPA), `68`/`6A` (PUSH imm), `C8`/`C9` (ENTER/LEAVE) or
  `69`/`6B` (IMUL r, r/m, imm); they fall into `default:` (`src/exec.c:2563`) and return
  `EXEC_ERR_UNSUPPORTED` with zero state change.
- The `0F` escape arm (`src/exec.c:2416`) handles only `CPUID` (`0F A2`), 64-bit `SYSCALL`
  (`0F 05`) and 32/64-bit `Jcc rel32` (`0F 80..8F`); it rejects every other `0F` opcode, and
  in 16-bit mode rejects all of them except `CPUID` (`src/exec.c:2450-2453`). So `0F AF`
  (IMUL r, r/m) and `0F B6/B7/BE/BF` (MOVZX/MOVSX) cannot decode in any mode.
- The CPU profile gate checks only the mode baseline (`i8086`/`i386`/`x86-64`,
  `src/exec.c:1360-1374`) and an inline `i486` check for `CPUID` (`src/exec.c:2420-2428`).
  There is no shared per-instruction gate for 186/386 forms, so without one a 16-bit run on an
  `8086` profile would execute `PUSHA` or `MOVZX` instead of raising `#UD` (`ADR-0284` D3).
- `tools/insns.dat` already carries the assembly-time gating keys this phase must mirror:
  `lahf`/`sahf`/`xlat`/`xlatb` with `-` (baseline), `pusha`/`popa`/`enter`/`leave`/`push imm`/
  `imul r,r/m,imm` with `i80186`, and `movzx`/`movsx`/`imul r,r/m` with `i386`
  (`tools/insns.dat:2144-2167,2384-2389,2518,2525,2579-2596,2776-2777,2804-2805`).

This ADR decides the Phase 6 instruction scope, their execution semantics, and the
per-instruction profile gating mechanism, while keeping earlier phases' behavior unchanged on
paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-481` (`Draft`) on 2026-12-29 with
no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-481`
confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes and a new per-instruction
profile gate (an observable behavior change for profiles that lack the 186/386 keys). The work
is split into three independently testable slices under one ADR and one card. No public header,
`TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option or diagnostic code changes.

### D1 — Three slices; 186/386 integer forms; far transfer and later ISA stay out of scope

- **Slice A — 8086 baseline extras**: `LAHF` (`9F`), `SAHF` (`9E`), `XLAT`/`XLATB` (`D7`).
  Baseline in all modes; no per-instruction gate.
- **Slice B — 186/386 integer forms**: `PUSHA`/`POPA` (`60`/`61`, 16/32-bit only), `PUSH imm`
  (`68 iw/id`, `6A ib`), `ENTER` (`C8 iw ib`), `LEAVE` (`C9`), `IMUL r, r/m, imm` (`69 iw/id`,
  `6B ib`), `MOVZX`/`MOVSX` (`0F B6/B7/BE/BF`), `IMUL r, r/m` (`0F AF`).
- **Slice C — per-instruction CPU profile gating**: shared `gate_feat` helper inside
  `exec_step_core`; `CPU_FEAT_I80186` required for `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9`;
  `CPU_FEAT_I386` required for `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF`; the `CPUID` `i486`
  inline check is refactored onto the same helper.

Not in this ADR (each remains an `ADR-0287` §5 review trigger):

- `FS`/`GS` segment registers (changes `ExecCpu.seg[4]`, `TatumEmbedCpuState.seg[4]` and the
  register index space; needs its own ABI decision).
- Far control transfer (`CALL`/`JMP` far, `RETF`), `INS`/`OUTS`, `LOCK`, `67` address-size
  override, BCD adjust (`AAA`/`AAS`/`AAM`/`AAD`/`DAA`/`DAS`), `SALC`, `BOUND`, `LES`/`LDS`.
- `SETcc`, `CMOVcc`, `BT*`, `BSF`/`BSR`, `SHLD`/`SHRD`, `XADD`, `CMPXCHG`, `BSWAP` and other
  386/486+ integer groups not named in D1.
- Protected mode, other fault delivery, trap hook changes, result-code or snapshot changes.

### D2 — 8086 baseline extras (Slice A)

| Instruction | Opcode | Semantics | Flags |
| --- | --- | --- | --- |
| `LAHF` | `9F` | `AH = SF:ZF:0:AF:0:PF:1:CF` | unchanged |
| `SAHF` | `9E` | `SF`/`ZF`/`AF`/`PF`/`CF` from `AH[7,6,4,2,0]` | `SF`/`ZF`/`AF`/`PF`/`CF` only |
| `XLAT`/`XLATB` | `D7` | `AL = [seg:BX/EBX/RBX + AL]` | unchanged |

Rules:

1. **`LAHF`**: `AH` receives bit 7 `SF`, bit 6 `ZF`, bit 5 `0`, bit 4 `AF`, bit 3 `0`, bit 2
   `PF`, bit 1 `1`, bit 0 `CF` (SDM `LAHF` page). Flags unchanged. Valid in all modes; in
   64-bit mode it is treated as baseline on every x86-64 profile in `tools/cpus.dat` (no
   `LAHF_LM` feature gate).
2. **`SAHF`**: loads `SF`/`ZF`/`AF`/`PF`/`CF` from `AH` bits 7/6/4/2/0; `OF`/`TF`/`IF`/`DF`
   are unchanged (SDM `SAHF` page).
3. **`XLAT`/`XLATB`**: the address register width is the mode address width (`BX` 16-bit,
   `EBX` 32-bit, `RBX` 64-bit); the offset is `(base + zero-extended AL)` masked to that width
   (`16`-bit wrap in 16-bit mode). The default segment is `DS`; segmented 16-bit mode honors a
   segment-override prefix through the existing `md.seg_override` slot (`CS=0`, `DS=1`, `ES=2`,
   `SS=3`); flat and 32/64-bit modes use the computed offset as the linear address. One data
   byte is read (`step_data_bytes += 1`); flags are unchanged. `66` and `REX.W` do not affect
   `XLAT` (no operand width).
4. **Bounds and truncation**: a missing opcode byte returns `EXEC_ERR_TRUNCATED`; an `XLAT`
   read outside `[0, mem_size)` returns `EXEC_ERR_MEM_RANGE` with zero state change.

### D3 — 186/386 integer forms (Slice B)

| Instruction | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `PUSHA`/`POPA` | `60`/`61` | 16/32-bit only; `66` selects 16-bit operand width | unchanged |
| `PUSH imm` | `6A ib`, `68 iw/id` | all modes; sign-extended to the stack slot | unchanged |
| `ENTER` | `C8 iw ib` | all modes; nesting level `imm8 & 31` | unchanged |
| `LEAVE` | `C9` | all modes | unchanged |
| `IMUL r, r/m` | `0F AF /r` | 16/32/64-bit (`md.width`) | `CF`/`OF` set on truncation; `SF`/`ZF`/`AF`/`PF` unchanged |
| `IMUL r, r/m, imm` | `69 iw/id`, `6B ib` | 16/32/64-bit (`md.width`) | same as `IMUL r, r/m` |
| `MOVZX`/`MOVSX` | `0F B6/B7/BE/BF` | dest `md.width` 16/32/64; source 8 or 16 bits | unchanged |

Rules:

1. **`PUSHA`/`POPA`**: 16/32-bit modes only; in 64-bit mode both opcodes return
   `EXEC_ERR_UNSUPPORTED` with zero state change (SDM: not supported in 64-bit mode; NASM 3.02
   rejects `pusha` in `bits 64`). Operand width is `md.width` (2 in 16-bit mode and with `66`
   in 32-bit mode, else 4); stack slot is `md.stack_w`. `PUSHA` pushes `AX`/`EAX`,
   `CX`/`ECX`, `DX`/`EDX`, `BX`/`EBX`, the **original** `SP`/`ESP` (value before the
   instruction), `BP`/`EBP`, `SI`/`ESI`, `DI`/`EDI` in that order; `POPA` pops `DI`, `SI`,
   `BP`, discards the `SP` slot, then `BX`, `DX`, `CX`, `AX`. The stack-pointer register width
   follows the existing push/pop convention (`sp_w = md.bits == 16 ? 2 : 8`), so 16-bit `SP`
   wraps; each instruction transfers `8 × md.stack_w` data bytes and uses the per-step write
   log, so a bounds or capacity failure rolls back every slot.
2. **`PUSH imm`**: `6A` reads one immediate byte; `68` reads 2 bytes when `md.width == 2` and
   4 bytes otherwise (sign-extended to 64 bits in 64-bit mode). The value is sign-extended to
   the stack slot width `md.stack_w` and pushed at `md.stack_w` (`SP -= md.stack_w`). Flags
   unchanged. `66` in 32/64-bit selects a 2-byte immediate and 2-byte slot.
3. **`ENTER`**: `alloc = imm16` (zero-extended), `level = imm8 & 31`. Per SDM `ENTER`:
   push `BP`/`EBP`/`RBP` at `md.stack_w`; `frame_temp = SP` after that push; if `level > 0`,
   for `i = 1 .. level - 1`: `BP = (BP - md.stack_w)` masked to `md.width` and push the
   `md.stack_w`-byte value read at `BP` (segmented 16-bit uses the `SS`-relative stack helper
   with the 16-bit-wrapped offset; other modes use the linear `BP`), then push `frame_temp`;
   set `BP = frame_temp` (at `md.width`) and `SP = SP - alloc` (16-bit wrap). All pushes go
   through `stack_put` at `md.stack_w`; the worst case (`level == 31`) writes
   `(1 + 30 + 1) × 8 = 256` bytes, inside the 4,096-byte write log. Flags unchanged.
4. **`LEAVE`**: `SP := BP` (`BP` read at `md.width`, written to the stack-pointer register at
   the existing `sp_w`), then pop `md.stack_w` bytes from the stack into `BP` at `md.width` and
   `SP += md.stack_w`. Flags unchanged.
5. **`IMUL r, r/m`** (`0F AF /r`): destination `rm.reg` at `md.width` (2/4/8; no 8-bit form)
   receives the signed low half of `r × r/m`. `CF = OF = 1` when the full signed product does
   not fit `md.width` (upper half not the sign extension of the low half); `SF`/`ZF`/`AF`/`PF`
   stay unchanged (SDM `IMUL` page). 64-bit products use the existing portable `mul_s64`
   helper (no `__int128`); 16/32-bit use `int64_t`.
6. **`IMUL r, r/m, imm`** (`69`/`6B`): destination `rm.reg` at `md.width`. `69` reads 2
   immediate bytes when `md.width == 2` and 4 bytes otherwise (sign-extended to 64 bits in
   64-bit mode); `6B` reads one byte sign-extended to `md.width`. The signed product of `r/m`
   and the immediate uses the same truncation flags as rule 5.
7. **`MOVZX`/`MOVSX`** (`0F B6`/`B7`/`BE`/`BF`): destination `rm.reg` at `md.width` (16, 32 or
   `REX.W` 64; `66` selects 16); source width is 1 (`B6`/`BE`) or 2 (`B7`/`BF`) independent of
   `md.width`. The source may be a register (normal 8-bit register-bank rules: `AH`–`BH`
   without `REX`, `R8B`–`R15B` with `REX`) or memory at the source width. `B6`/`B7` zero-extend
   and `BE`/`BF` sign-extend to `md.width`; flags unchanged.
8. **`0F` escape in 16-bit mode**: the 16-bit rejection (`src/exec.c:2450-2453`) is narrowed so
   that `0F AF`, `0F B6`, `0F B7`, `0F BE`, `0F BF` decode in 16-bit mode as well; `CPUID`
   (`0F A2`) keeps its existing path, and `SYSCALL` (`0F 05`, 64-bit only) and `Jcc rel32`
   (`0F 80..8F`, 32/64-bit only) keep their mode restrictions.

### D4 — Per-instruction CPU profile gating (Slice C)

1. **Shared helper**: add a `gate_feat(bit)` macro next to `NEED`/`FETCH8`/`DECODE_RM` inside
   `exec_step_core` (`src/exec.c:1315-1341`): when `cpu->profile != NULL` and
   `!cpu_feat_contains(cpu->profile->feat, bit)`, call `raise_ud(c, snap_ip, &new_ip)`; on
   `EXEC_ERR_FAULT` set `ip = new_ip`; then `goto done`. It reuses the Phase 4/5 fault path
   unchanged: segmented 16-bit mode delivers vector 6 through the IVT and returns
   `EXEC_ERR_FAULT` (frame committed to the write callbacks, `insn_count`/`cycle_count`
   unchanged, trap hook not consulted); flat and 32/64-bit modes return `EXEC_ERR_UD` with zero
   state change; a stack/IVT bounds or write-log failure during delivery returns
   `EXEC_ERR_MEM_RANGE` with full rollback and zero callbacks.
2. **Requirements**: `CPU_FEAT_I80186` for `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9`;
   `CPU_FEAT_I386` for `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF`; `9E`/`9F`/`D7` need only the
   mode baseline already checked at the top of `exec_step_core`. The `CPUID` inline `i486`
   check (`src/exec.c:2420-2428`) is replaced by `gate_feat(CPU_FEAT_I486)` with identical
   observable behavior. The existing keys already model the generations in
   `tools/cpus.dat:50-53,93` (`i80186` parent `i8086`; `i386` parent chain through `i80186`),
   so no `CpuDef`, `tools/cpus.dat` or generated-table change is needed.
3. **Gate timing and precedence**: the gate runs immediately after the opcode byte (and, for
   `0F` forms, the second opcode byte) is fetched and identified, before ModRM/immediate fetch
   and before any operand memory access. Consequently: truncation of the opcode byte itself
   still returns `EXEC_ERR_TRUNCATED`; on a profile lacking the key, ModRM/immediate truncation
   and memory bounds are not reached, so the step returns `#UD`/`EXEC_ERR_UD` (or the delivered
   vector-6 frame) instead; the mode-invalid 64-bit `60`/`61` returns `EXEC_ERR_UNSUPPORTED`
   before the gate.
4. **Profiles**: with `profile == NULL` (legacy `exec_init`/`tatum-dbg` and `tatum_embed`
   `"all"`) no gate applies and every new form executes. On an `i8086` profile in 16-bit mode
   the 186/386 forms raise `#UD`; on `i80186`/`i286` profiles the 186 forms execute and the 386
   forms raise `#UD`; `i386` and newer profiles accept all forms. The mode-baseline check
   (`src/exec.c:1360-1374`) is unchanged and still runs before prefix parsing.

### D5 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens, `include/tatum/tatum.h`, `TatumOptions` and
  `include/tatum/tatum_embed.h` stay unchanged (INV-07, INV-08). No new result code, no new
  diagnostic code (`src/diag_codes.def` untouched), no `ExecCpu` field, no
  `TatumEmbedCpuState` change, no new callback. Implementation is expected to touch
  `src/exec.c` only (no `src/exec.h` change; comments there need no edit).
- Behavior changes: the new opcodes become executable under `tatum-dbg` `T`/`G` (previously
  `DB012`) and under `tatum_embed` with `cpu_profile = NULL`/`"all"`; on a profile lacking the
  required key they return `EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD` (or deliver vector 6 and
  return `TATUM_EMBED_EXEC_FAULT` in segmented 16-bit mode) instead of executing.
- `docs/design-execution-engine.md` 0.14 -> 0.15: §1.1 Phase 6 paragraph, new §2.9 Phase 6
  semantics, §4 flag rules (`LAHF`/`SAHF`, two-/three-operand `IMUL`), §6 whitelist rows and a
  §6.7 Phase 6 subsection, §9 verification row, §10 phased plan item 8; `docs/high-level-design.md`
  0.71 -> 0.72: the `tatum_embed` bullet mentions Phase 6; `docs/zh-Hans/` mirrors are synced
  in the implementation round; `docs/test-cases.md` is regenerated via `gen_test_docs.py`.
- Verification: unit tests in `tests/unit/test_exec.c` (`LAHF`/`SAHF` bit mapping and
  unaffected flags; `XLAT` in 16/32/64-bit, segment override, bounds; `PUSHA`/`POPA` order,
  original `SP` value, 16-bit wrap, `66`, 64-bit rejection; `PUSH imm` imm8/imm16/imm32
  sign-extension and `66`/64-bit slots; `ENTER` levels 0/1/2/31 with allocation and bounds
  rollback; `LEAVE`; `IMUL` two-/three-operand widths, negative operands, `CF`/`OF` truncation
  and non-truncation, `SF`/`ZF`/`AF`/`PF` unchanged; `MOVZX`/`MOVSX` widths, byte-register bank,
  sign/zero extension, `REX.W`/`66`; profile gating on `8086`/`i80186`/`386` profiles for each
  form, `#UD` delivery in segmented 16-bit mode, flat `EXEC_ERR_UD`, zero state change,
  truncation/bounds precedence, `CPUID` gate unchanged) and `tests/unit/test_tatum_embed.c`
  (public step with `cpu_profile` `"8086"`/`"i80186"`/`"386"`: execution vs
  `TATUM_EMBED_EXEC_UD`/`TATUM_EMBED_EXEC_FAULT`, counters, snapshot unchanged, write callbacks
  for `PUSHA`/`POPA`/`ENTER`). Expected values come from SDM Vol.2 instruction pages, NASM
  3.02 encodings verified 2026-12-29 and hand derivation; targeted command
  `python tools/verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest
  (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Treat 186/386 forms as baseline in every mode (no profile gate) | Contradicts `ADR-0284` D3 and the playground's CPU profile selector: a 16-bit run on an `8086` profile must raise `#UD` for 186/386 instructions, mirroring the assembly-time keys in `tools/insns.dat` (INV-01) |
| A2. Add new `CpuDef` keys (`i186-int`, `i386-int`) instead of reusing `i80186`/`i386` | The existing keys already model the generations and are in the closure of newer profiles; new keys would touch `tools/cpus.dat`, regenerate `src/lang_cpu_tables.{h,c}` and add no capability |
| A3. Gate 186 forms on `CPU_FEAT_I286` | `PUSHA`/`POPA`/`PUSH imm`/`ENTER`/`LEAVE`/`IMUL imm` exist on the 80186; gating on `i286` would reject them on an `80186` profile |
| A4. Implement only `ENTER` nesting level 0 and reject higher levels | SDM defines levels 0..31; the write log already fits the worst case (256 bytes), and a partial whitelist would be a silent gap |
| A5. Include `SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` in this phase | Not in the `ADR-0287` §5 trigger list and not needed by the real-mode demo; keep the phase bounded and testable |
| A6. Add a `LAHF_LM` feature key for 64-bit `LAHF`/`SAHF` | Every x86-64 profile in `tools/cpus.dat` is a modern 64-bit CPU with `LAHF`/`SAHF`; a new key would change `cpus.dat` and generated tables for no observable profile difference |
| A7. Decode `XLAT` through `decode_modrm` | `XLAT` has no ModRM byte; it uses `BX`/`EBX`/`RBX + AL` directly, so `reg_get`/`mem_get_seg` is simpler and avoids a fake ModRM decode |
| A8. Deliver the gate through a new result code or trap kind | Reuses the established `#UD` contract (`EXEC_ERR_UD` vs `EXEC_ERR_FAULT`, `ADR-0286` D4); a new code or trap kind would need host mapping for no consumer need |

## 4. Negative consequences

- The whitelist grows by nine instruction groups; `docs/design-execution-engine.md` §2/§4/§6/
  §9/§10 and the unit suites grow with it, and each form must pin flag behavior, bounds and
  rollback.
- Profile gating is a behavior change: scripts that use 186/386 forms now raise `#UD` on an
  `8086` (or `80186`) profile instead of executing, and previously off-whitelist opcodes now
  execute under `tatum-dbg` (INV-01 alignment, not a regression).
- `ENTER` nesting reads stack memory at decreasing `BP` offsets; unusual frame layouts can
  legitimately hit `EXEC_ERR_MEM_RANGE` and roll back the whole instruction.
- `PUSHA`/`POPA` do not exist in 64-bit mode; teaching scripts must not use them there.
- 64-bit `LAHF`/`SAHF` are assumed present on all x86-64 profiles (no `LAHF_LM` gate).

## 5. Review triggers

- `tatum-playground` needs `FS`/`GS` segment registers, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`,
  `LOCK`, `67` address-size override, BCD adjust, `SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/
  `SHLD`/`SHRD`/`XADD`/`CMPXCHG`/`BSWAP` or protected mode -> open a new L2 ADR.
- A consumer needs `PUSHA`/`POPA` in 64-bit mode or needs `ENTER` nesting semantics beyond
  SDM levels 0..31 -> revise this ADR while `Proposed` or open a follow-up ADR.
- A consumer needs a different `#UD` result code for gated 186/386 forms or host interception
  of `#UD` -> new ADR (`ADR-0286` §5 trigger).
- The engine's `sp_w` stack-pointer convention conflicts with a consumer expectation for
  `PUSHA`/`POPA`/`ENTER`/`LEAVE` under `66` -> revise this ADR while `Proposed` or open a
  follow-up ADR.

## 6. Basis and sources

- `ADR-0287` §5 review triggers (`LAHF`/`SAHF`, `XLAT`, `PUSHA`/`POPA`, `MOVZX`/`MOVSX`,
  two-/three-operand `IMUL`), D1/D5; `ADR-0286` D4 (`raise_ud` vector-6 delivery,
  `EXEC_ERR_FAULT`); `ADR-0284` D3 (mode-baseline gate, `EXEC_ERR_UD`); `ADR-0281` D1/D5/D6
  (flat memory, write log, commit-only callbacks).
- `src/exec.c:103-202` (`width_mask`, `reg_get`/`reg_set`, `op_get`/`op_set`, `mem_get`/
  `mem_put` capacity guard), `269-350` (`mul_u64`/`mul_s64` portable helpers),
  `535-602` (`mem_get_seg`, `stack_get`/`stack_put`), `608-682` (`ivt_deliver`, `raise_fault`,
  `raise_ud`), `739-767` (`fetch_le`, `sign_extend`), `779-920` (`decode_modrm`,
  `rm_get`/`rm_put`), `1303-1446` (`exec_step_core`, baseline gate, prefix parsing),
  `2416-2467` (`0F` arm, CPUID gate, 16-bit rejection), `2531-2562` (PUSH/POP register
  arms), `2572-2617` (`done:` rollback/fault commit, counters).
- `src/exec.h:59-70,92-122` (`ExecResult`, `ExecCpu`), `72` (`EXEC_STEP_WRITE_CAP`);
  `include/tatum/tatum_embed.h:29-39,224` (result codes, `tatum_embed_cpu_create`).
- `tools/cpus.dat:50-53,93,179-184` (`i8086`/`i286`/`i386`/`i486`/`i80186` keys and models);
  `src/lang_cpu_tables.h:73-76,116` (`CPU_FEAT_I8086`/`I386`/`I486`/`I80186`).
- `tools/insns.dat:2144-2167,2384-2389,2518,2525,2579-2596,2776-2777,2804-2805` (assembly-time
  gating keys mirrored by D4).
- `docs/design-execution-engine.md` §1.1, §2.8, §4, §6, §6.6, §9, §10;
  `docs/high-level-design.md:56`.
- SDM Vol.2 pages `LAHF`/`SAHF`/`XLAT`/`PUSHA`/`POPA`/`PUSH`/`ENTER`/`LEAVE`/`IMUL`/`MOVZX`/
  `MOVSX`; SDM Vol.1 §3.4.3 (flags).
- NASM 3.02 encodings verified 2026-12-29 — 16-bit: `9f`/`9e` (`lahf`/`sahf`), `d7` (`xlatb`),
  `26 d7` (`es xlatb`), `60`/`61`, `6a 7f` (`push byte 0x7f`), `68 34 12` (`push word 0x1234`),
  `c8 10 00 00` (`enter 0x10, 0`), `c9`, `0f b6 c3`/`0f b7 c3`/`0f be c3`/`0f bf c3`,
  `0f b6 07`, `0f be 47 04`, `0f af c3`, `6b c3 03`, `69 c3 34 12`, `6b 07 05`; 32-bit:
  `60`/`61`, `66 60`/`66 61`, `6a 7f`, `68 78 56 34 12`, `c8 10 00 02`, `c9`, `0f b6 c3`/
  `0f b7 c3`/`0f be c3`/`0f bf c3`, `0f af c3`, `6b c3 03`, `69 c3 78 56 34 12`; 64-bit:
  `9f`/`9e`/`d7`, `6a 7f`, `68 78 56 34 12`, `c8 10 00 00`, `c9`, `48 0f b6 c3`/`0f b6 c3`,
  `48 0f b7 c3`/`0f b7 c3`, `48 0f be c3`/`0f be c3`, `48 0f bf c3`/`0f bf c3`, `41 0f b6 c0`
  (`movzx eax, r8b`), `49 0f b6 c0` (`movzx rax, r8b`), `41 0f be c0` (`movsx eax, r8b`),
  `48 0f af c3`/`0f af c3`, `48 6b c3 03`, `48 69 c3 78 56 34 12`, `69 03 78 56 34 12`
  (`imul eax, dword [rbx], 0x12345678`); NASM rejects `pusha` in `bits 64` ("instruction not
  supported in 64-bit mode").
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
