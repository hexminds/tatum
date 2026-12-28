---
title: "Headless C11 embedding API Phase 7: 386/486/686 bit-manipulation, conditional and exchange integer groups (L2)"
adr_id: ADR-0289
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0289 Headless C11 Embedding API Phase 7: 386/486/686 Bit-Manipulation, Conditional and Exchange Integer Groups (L2)

- **Status**: Accepted (2026-12-29; owner approved via "确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `SETcc`, `CMOVcc`, `BT`/`BTS`/`BTR`/`BTC`,
  `BSF`/`BSR`, `SHLD`/`SHRD`, `XADD`, `CMPXCHG` and `BSWAP` in `src/exec.c`, their per-instruction
  CPU profile gating (`i386` / `i486` / `i686`), unit tests and document sync.
- **Related**: `ADR-0288` §5 review triggers (`SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/
  `XADD`/`CMPXCHG`/`BSWAP`), `ADR-0288` D4 (`GATE_FEAT`, `#UD` delivery, gate precedence),
  `ADR-0287` D1/D5, `ADR-0286` D4, `ADR-0284` D3, `ADR-0281` D1/D5/D6, `ADR-0112`,
  `TC-481`, `TC-482`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0288` (Phase 6) landed the 8086-baseline extras and the 186/386 integer forms, and its §5
review triggers list the remaining 386/486/686 integer groups a consumer may need:
`SETcc`/`CMOVcc`, `BT*`, `BSF`/`BSR`, `SHLD`/`SHRD`, `XADD`, `CMPXCHG` and `BSWAP`. The current
tree still rejects all of them:

- `exec_step_core`'s `case 0x0F` arm (`src/exec.c:2476-2548`) handles only `CPUID` (`0F A2`),
  64-bit `SYSCALL` (`0F 05`), 32/64-bit `Jcc rel32` (`0F 80..8F`), `IMUL r, r/m` (`0F AF`) and
  `MOVZX`/`MOVSX` (`0F B6/B7/BE/BF`). `SETcc` (`0F 90..9F`), `CMOVcc` (`0F 40..4F`),
  `BT`/`BTS`/`BTR`/`BTC` (`0F A3/AB/B3/BB`, `0F BA /4..7`), `BSF`/`BSR` (`0F BC/BD`),
  `SHLD`/`SHRD` (`0F A4/A5/AC/AD`), `XADD` (`0F C0/C1`), `CMPXCHG` (`0F B0/B1`) and `BSWAP`
  (`0F C8..CF`) fall through to `EXEC_ERR_UNSUPPORTED` with zero state change.
- The 16-bit rejection (`src/exec.c:2531-2534`) runs after the Phase 6 sub-arms, so any new arm
  placed after it would not decode in 16-bit real mode, even though every Phase 7 form is valid
  in 16-bit mode with a 16-bit operand size (386+ real-mode code uses them).
- The condition-code evaluator already exists as `jcc_taken` (`src/exec.c:479-518`), and the
  shared per-instruction gate `GATE_FEAT` (`src/exec.c:1361-1373`) from `ADR-0288` D4 is ready
  to carry the `i386`/`i486`/`i686` keys; no new mechanism is needed.
- `tools/insns.dat` already carries the assembly-time gating keys this phase must mirror:
  `setcc`/`bt`/`bts`/`btr`/`btc`/`shld`/`shrd`/`bsf`/`bsr` with `i386`, `xadd`/`cmpxchg`/`bswap`
  with `i486`, and `cmovcc` with `i686` (`tools/insns.dat:2136-2142,2491-2509,2884-2892`).

This ADR decides the Phase 7 instruction scope, their execution semantics (including the
SDM-undefined cases, which get deterministic engine conventions) and their profile gating, while
keeping earlier phases' behavior unchanged on paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-482` (`Draft`) on 2026-12-29 with
no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-482`
confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes and per-instruction profile
gates for profiles lacking the `i386`/`i486`/`i686` keys (previously `EXEC_ERR_UNSUPPORTED`, now
`#UD`/execution). The work is split into three independently testable slices under one ADR and
one card. No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option or
diagnostic code changes.

### D1 — Three slices; `LOCK`, far transfer and later ISA stay out of scope

- **Slice A — condition materialisation**: `SETcc` (`0F 90..9F /0`, `r8/m8`) and `CMOVcc`
  (`0F 40..4F /r`, `r16/32/64, r/m16/32/64`). Gates: `CPU_FEAT_I386` for `SETcc`,
  `CPU_FEAT_I686` for `CMOVcc`.
- **Slice B — bit test, scan and double-width shifts**: `BT`/`BTS`/`BTR`/`BTC`
  (`0F A3/AB/B3/BB /r`, `0F BA /4..7 ib`), `BSF`/`BSR` (`0F BC/BD /r`) and `SHLD`/`SHRD`
  (`0F A4/A5/AC/AD /r` with `imm8`/`CL`). Gate: `CPU_FEAT_I386`.
- **Slice C — exchange and byte swap**: `XADD` (`0F C0/C1 /r`), `CMPXCHG` (`0F B0/B1 /r`) and
  `BSWAP` (`0F C8+rd`). Gate: `CPU_FEAT_I486`.

Not in this ADR (each remains an `ADR-0288` §5 review trigger):

- `LOCK`-prefixed (`F0`) atomic forms of `XADD`/`CMPXCHG`/`BTS`/`BTR`/`BTC`; `F0` stays
  `EXEC_ERR_UNSUPPORTED`.
- `CMPXCHG8B`/`CMPXCHG16B`, `XADD`/`CMPXCHG` 64-bit `LOCK` behaviour, `RDRAND`/`RDSEED`, `CPUID`
  leaf extensions and other 586+ integer groups not named in D1.
- `FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size override, BCD adjust,
  `SALC`, `BOUND`, `LES`/`LDS`, protected mode, other fault delivery and trap-hook changes.

### D2 — Slice A: `SETcc` and `CMOVcc`

| Instruction | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `SETcc` | `0F 90..9F /0` | `r8/m8`; condition `cc = opcode & 0x0F` | unchanged |
| `CMOVcc` | `0F 40..4F /r` | `r16/32/64, r/m16/32/64`; condition `cc = opcode & 0x0F` | unchanged |

Rules:

1. **Condition codes** reuse `jcc_taken(c, cc & 0x0F)` (`src/exec.c:479-518`): the 16 SDM
   condition codes (`O`/`NO`/`B`/`AE`/`E`/`NE`/`BE`/`A`/`S`/`NS`/`P`/`NP`/`L`/`GE`/`LE`/`G`)
   are identical for `Jcc`, `SETcc` and `CMOVcc`.
2. **`SETcc`**: ModRM `/0` only. After `DECODE_RM()`, the register field must be 0 and `REX.R`
   must be clear (`rm.reg != 0` → `EXEC_ERR_UNSUPPORTED`, zero state change; NASM 3.02/tatum
   reject non-`/0` encodings). The byte destination is written through `rm_put(c, &rm, 1,
   md.rex, cond ? 1 : 0)`, so 8-bit register-bank rules apply (`AH`–`BH` without `REX`,
   `SPL`–`DIL`/`R8B`–`R15B` with `REX`); a memory destination writes one byte through the write
   log. Flags are unchanged; `66`/`REX.W` do not affect `SETcc` (no operand width).
3. **`CMOVcc`**: destination `rm.reg` at `md.width` (2/4/8: 16-bit mode or `66` → 2, 32-bit
   default 4, `REX.W` 8). The source `rm_get(c, &rm, md.width, md.rex)` is **always read** before
   the condition is evaluated (SDM: the source is read regardless of the condition; a bad
   memory operand faults even when the condition is false), so the data bytes are counted and
   an out-of-range memory source returns `EXEC_ERR_MEM_RANGE` with full rollback. When
   `jcc_taken` is true the destination is written via `op_set(c, rm.reg, md.width, md.rex,
   src)`; otherwise the destination is unchanged. Flags are unchanged.
4. **Width-masking convention**: destination writes use the existing `op_set`/`rm_put`
   width-masking rules (`src/exec.c:112-147`): a 32-bit destination write in 64-bit mode keeps
   the upper 32 bits of the 64-bit register slot, the engine-wide convention established in
   `§6.2` and pinned by `tests/unit/test_exec.c` ("upper bits kept"). Phase 7 does not change
   that rule for any instruction.
5. **Bounds and truncation**: missing ModRM bytes return `EXEC_ERR_TRUNCATED`; on a profile
   with the required key, `SETcc` memory writes and `CMOVcc` memory reads are bounds-checked by
   `mem_put`/`mem_get` (`EXEC_ERR_MEM_RANGE`, rollback). Gate precedence is D5 rule 2.

### D3 — Slice B: bit test, bit scan and double-width shifts

| Instruction | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `BT`/`BTS`/`BTR`/`BTC` | `0F A3/AB/B3/BB /r`, `0F BA /4..7 ib` | `r/m16/32/64, r16/32/64`; `r/m16/32/64, imm8` | `CF` ← selected bit; other flags unchanged |
| `BSF`/`BSR` | `0F BC/BD /r` | `r16/32/64, r/m16/32/64` | `ZF` ← (source == 0); other flags unchanged |
| `SHLD`/`SHRD` | `0F A4/A5/AC/AD /r` | `r/m16/32/64, r16/32/64, imm8` (`A4`/`AC`) or `CL` (`A5`/`AD`) | `CF`, `SF`, `ZF`, `PF`, `OF` (count 1); `AF` unchanged |

Rules:

1. **`BT`/`BTS`/`BTR`/`BTC` register-offset forms** (`0F A3` BT, `0F AB` BTS, `0F B3` BTR,
   `0F BB` BTC): operand width `md.width` (2/4/8). `off = op_get(c, rm.reg, md.width, md.rex)`
   is the unsigned bit offset at operand width.
   - **Register destination** (`mod == 3`): `bitidx = off & (md.width * 8 - 1)`; the selected
     bit of `rm_get(c, &rm, md.width, md.rex)` is read into `CF`; for `BTS`/`BTR`/`BTC` the
     selected bit is set/cleared/inverted and written back through `rm_put` at `md.width`.
   - **Memory destination**: SDM Vol.2 `BT` bit-string addressing (Vol.1 §3.1.2.5 "Bit Offset"):
     the signed bit offset selects a word displaced from the effective address,
     `word_delta = arithmetic_shift_right(sign_extend(off, md.width), log2(md.width * 8))`
     (shift counts 4/5/6 for 16/32/64-bit operands), `addr = rm.addr + word_delta * md.width`
     and `bitidx = off & (md.width * 8 - 1)`. The adjusted word address is formed by copying
     the decoded `ModRM` and replacing `addr` (segment and 16-bit wrap preserved), then read
     (and for `BTS`/`BTR`/`BTC` written) through `rm_get`/`rm_put` at `md.width`. A word that
     falls outside `[0, mem_size)` returns `EXEC_ERR_MEM_RANGE` with full rollback.
   - `BTS`/`BTR`/`BTC` write `md.width` bytes for memory destinations (fits the write log); `BT`
     only reads. `CF` is always updated from the selected bit before modification; `OF`/`SF`/
     `ZF`/`AF`/`PF` are SDM-undefined and stay unchanged (engine convention, §4).
2. **`BT`/`BTS`/`BTR`/`BTC` immediate forms** (`0F BA /4` BT, `/5` BTS, `/6` BTR, `/7` BTC):
   ModRM reg field must be `4..7` with `REX.R` clear, else `EXEC_ERR_UNSUPPORTED` with zero
   state change. `imm8` is fetched after the ModRM byte (`NEED(1)`); `bitidx = imm8 & (md.width
   * 8 - 1)`; no address displacement is applied (the bit always lies inside the addressed
   operand). `CF` and the write rules are as in rule 1.
3. **`BSF`/`BSR`** (`0F BC`/`0F BD`): `src = rm_get(c, &rm, md.width, md.rex)`.
   - `src == 0`: `ZF = 1`, destination unchanged (SDM leaves the destination undefined;
     engine convention = unchanged, matching real hardware's common behaviour).
   - `src != 0`: `ZF = 0`, destination `rm.reg` receives the zero-based index of the least
     (`BSF`) or most (`BSR`) significant set bit (`0 .. md.width * 8 - 1`).
   - Only `ZF` is modified; `CF`/`OF`/`SF`/`AF`/`PF` are SDM-undefined and stay unchanged.
4. **`SHLD`/`SHRD`** (`0F A4` SHLD imm8, `0F A5` SHLD CL, `0F AC` SHRD imm8, `0F AD` SHRD CL):
   destination `r/m` at `md.width` (2/4/8), source `rm.reg` at `md.width`, count from `imm8`
   or `CL` (`reg_get(c, EXEC_CX, 1) & 0xFF`), masked to 5 bits (6 bits for 64-bit operands).
   - **Count 0**: destination is read (memory form counts data bytes) but not written; value
     and flags are unchanged (same convention as the Phase 4 shift arms, `src/exec.c:1874-1883`).
   - **Count 1..width**: the operation is the 2×width-bit concatenation shift —
     `SHLD`: `wide = ((2w) dest << width) | src`, `result = (wide << count) >> width` (truncated
     to `md.width`); `SHRD`: `wide = ((2w) src << width) | dest`, `result = (wide >> count) &
     mask`. `CF` is the last bit shifted out (`SHLD`: bit `width - count` of the original
     destination; `SHRD`: bit `count - 1` of the original destination). `SF`/`ZF`/`PF` follow
     the result; `AF` is unchanged; `OF` is updated only when `count == 1` (`SHLD`: `MSB(result)
     ^ CF`; `SHRD`: `MSB(original dest) ^ MSB(result)`), matching the `shift_flags` convention
     (`src/exec.c:386-418`).
   - **Counts above the operand size** (only possible for 16-bit operands, masked count
     17..31): the same 2×width concatenation formula gives a deterministic continuation
     (`SHLD`: `result = (src << (count - 16)) & 0xFFFF`, `CF = 0`; `SHRD`: `result = (src >>
     (count - 16)) & 0xFFFF`, `CF = 0`); SDM leaves these counts undefined, the engine defines
     them instead of rejecting (INV-01, §4 convention). 32-bit (5-bit mask) and 64-bit (6-bit
     mask) counts never exceed the operand width.
   - Implementation note: the 2×width shift uses `uint32_t` (16-bit), `uint64_t` (32-bit) and
     a pair of `uint64_t` halves (64-bit); no `__int128` (INV-05).
   - Destination writes go through `rm_put` at `md.width`; memory forms write `md.width` bytes.

### D4 — Slice C: `XADD`, `CMPXCHG` and `BSWAP`

| Instruction | Opcodes | Forms | Flags |
| --- | --- | --- | --- |
| `XADD` | `0F C0 /r` (8-bit), `0F C1 /r` | `r/m8, r8`; `r/m16/32/64, r16/32/64` | `CF`/`PF`/`AF`/`ZF`/`SF`/`OF` as `ADD` |
| `CMPXCHG` | `0F B0 /r` (8-bit), `0F B1 /r` | `r/m8, r8`; `r/m16/32/64, r16/32/64` | `CF`/`PF`/`AF`/`ZF`/`SF`/`OF` as `CMP` |
| `BSWAP` | `0F C8+rd` | `r32` (`0F C8+rd`), `r64` (`REX.W`); 16-bit operand size rejected | unchanged |

Rules:

1. **`XADD`**: `w = 1` for `0F C0`, else `md.width`. `dst = rm_get(c, &rm, w, md.rex)`,
   `src = op_get(c, rm.reg, w, md.rex)`; `sum = (dst + src)` masked to `w`; flags via
   `add_flags_carry(c, dst, src, w, 0)`; `rm_put(c, &rm, w, md.rex, sum)` and
   `op_set(c, rm.reg, w, md.rex, dst)` (SDM order: temporary sum into destination, original
   destination into the register source). The 8-bit form follows the register-bank rules
   (`AH`–`BH` without `REX`, `SPL`–`DIL`/`R8B`–`R15B` with `REX`). A memory destination writes
   `w` bytes through the write log; a register destination is two register writes.
2. **`CMPXCHG`**: `w = 1` for `0F B0`, else `md.width`. `acc = op_get(c, 0, w, md.rex)`
   (`AL`/`AX`/`EAX`/`RAX`), `dst = rm_get(c, &rm, w, md.rex)`, `src = op_get(c, rm.reg, w,
   md.rex)`. Flags are set from `acc - dst` through `sub_flags_carry(c, acc, dst, w, 0)`
   (so `ZF = (acc == dst)`). If `acc == dst` the destination receives `src` via `rm_put(c, &rm,
   w, md.rex, src)`; otherwise the accumulator receives `dst` via `op_set(c, 0, w, md.rex, dst)`
   and the destination is unchanged. Memory destinations are only written on equality (no
   write log entries and no write callbacks on mismatch).
3. **`BSWAP`** (`cc` in `0xC8..0xCF`): no ModRM byte; register index `(cc & 7) | (md.rex_b ? 8
   : 0)`. Operand size is `md.width`; `md.width == 2` returns `EXEC_ERR_UNSUPPORTED` with zero
   state change (SDM leaves a 16-bit `BSWAP` result undefined; `tools/insns.dat:2141-2142` has
   only `gpr32`/`gpr64` rows and NASM 3.02/tatum reject `bswap ax` in `bits 16`/`bits 32`).
   `md.width == 4` reverses the four bytes of the 32-bit value; `md.width == 8` (`REX.W`)
   reverses the eight bytes of the 64-bit value; the result is written with `reg_set(c, r,
   md.width, v)` (width-masking convention, D2 rule 4). Flags are unchanged.

### D5 — `0F` escape routing and per-instruction profile gating

1. **Routing**: all Phase 7 arms live inside the existing `case 0x0F` block (`src/exec.c:2476`)
   and are placed **before** the 16-bit rejection (`src/exec.c:2531-2534`), like the Phase 6
   arms, so every Phase 7 form decodes in 16-bit mode too (386+ real-mode code uses 16-bit
   operand size). Existing arms (`CPUID`, `SYSCALL`, `IMUL`, `MOVZX`/`MOVSX`, `Jcc rel32`)
   keep their order and precedence; `0F` opcodes outside Phases 6–7 still return
   `EXEC_ERR_UNSUPPORTED`. No Phase 7 form is invalid in 64-bit mode (only the 16-bit operand
   size `BSWAP` is rejected, rule 3 above).
2. **Gate placement and precedence** (same contract as `ADR-0288` D4 rule 3): `GATE_FEAT` runs
   immediately after the `0F` second opcode byte is fetched, before `DECODE_RM()`/immediate
   fetch and before any operand memory access. Consequently: a missing second opcode byte still
   returns `EXEC_ERR_TRUNCATED`; on a profile lacking the required key, missing ModRM/immediate
   bytes and memory bounds are not reached and the step returns `#UD`/`EXEC_ERR_UD` (or
   delivers vector 6 and returns `EXEC_ERR_FAULT` in segmented 16-bit mode, `ADR-0286` D4);
   `BSWAP` with `md.width == 2` returns `EXEC_ERR_UNSUPPORTED` before the gate.
3. **Requirements**: `CPU_FEAT_I386` for `SETcc` (`0F 90..9F`), `BT`/`BTS`/`BTR`/`BTC`
   (`0F A3/AB/B3/BB`, `0F BA`), `BSF`/`BSR` (`0F BC/BD`) and `SHLD`/`SHRD`
   (`0F A4/A5/AC/AD`); `CPU_FEAT_I486` for `XADD` (`0F C0/C1`), `CMPXCHG` (`0F B0/B1`) and
   `BSWAP` (`0F C8..CF`); `CPU_FEAT_I686` for `CMOVcc` (`0F 40..4F`). The keys already exist
   and chain in `tools/cpus.dat:52-55` (`i686` → `i586` → `i486` → `i386`) and
   `src/lang_cpu_tables.h:75-78`; no `CpuDef`, `tools/cpus.dat` or generated-table change is
   needed.
4. **Profiles**: with `profile == NULL` (legacy `exec_init`/`tatum-dbg` and `tatum_embed`
   `"all"`) no gate applies and every Phase 7 form executes. On an `8086` profile in 16-bit
   mode all Phase 7 forms raise `#UD`; on `386` the `i386` forms execute and the `i486`/`i686`
   forms raise `#UD`; on `486`/`pentium` (`i586`) the `i386`/`i486` forms execute and `CMOVcc`
   raises `#UD`; on `pentium-pro` and newer (`i686` in the closure) all forms execute. The
   mode-baseline gate at the top of `exec_step_core` (`src/exec.c:1392-1407`) is unchanged.

### D6 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens, `include/tatum/tatum.h`, `TatumOptions` and
  `include/tatum/tatum_embed.h` stay unchanged (INV-07, INV-08). No new result code, no new
  diagnostic code (`src/diag_codes.def` untouched), no `ExecCpu` field, no
  `TatumEmbedCpuState` change, no new callback. Implementation is expected to touch
  `src/exec.c` only (no `src/exec.h` change).
- Behavior changes: the Phase 7 opcodes become executable under `tatum-dbg` `T`/`G` (previously
  `DB012`) and under `tatum_embed` with `cpu_profile = NULL`/`"all"`; on a profile lacking the
  required key they return `EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD` (or deliver vector 6 and
  return `TATUM_EMBED_EXEC_FAULT` in segmented 16-bit mode) instead of `EXEC_ERR_UNSUPPORTED`.
- `docs/design-execution-engine.md` 0.15 -> 0.16: §1.1 Phase 7 paragraph, new §2.10 Phase 7
  semantics, §4 flag rules (`SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG`/
  `BSWAP`), §6 whitelist rows and a §6.8 Phase 7 subsection, §9 verification row, §10 phased
  plan item 9 (renumber "Not planned" to 10); `docs/high-level-design.md` 0.72 -> 0.73: the
  `tatum_embed` bullet mentions Phase 7; `docs/zh-Hans/` mirrors are synced in the
  implementation round; `docs/test-cases.md` is regenerated via `gen_test_docs.py`.
- Verification: unit tests in `tests/unit/test_exec.c` (`phase7_conditions`,
  `phase7_bitops`, `phase7_exchange`, `phase7_profile_gating`) and `tests/unit/test_tatum_embed.c`
  (`cpu_phase7_bitops_public_contract`) with the expected values in §6; targeted command
  `python tools/verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest
  (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Treat the Phase 7 forms as baseline in every mode (no profile gate) | Contradicts `ADR-0284` D3 and the playground's CPU profile selector: a 16-bit run on an `8086` profile must raise `#UD` for 386/486/686 instructions, mirroring the assembly-time keys in `tools/insns.dat` (INV-01) |
| A2. Add new `CpuDef` keys (`i386-bitops`, `i486-xadd`, `i686-cmov`) instead of reusing `i386`/`i486`/`i686` | The existing keys already model the generations and are in the closure of newer profiles; new keys would touch `tools/cpus.dat`, regenerate `src/lang_cpu_tables.{h,c}` and add no capability |
| A3. Gate `CMOVcc` on `i586` (Pentium) | `CMOVcc` is a P6 (`i686`) instruction; `tools/insns.dat:2885` marks `$cmovcc` as `i686`, and `tools/cpus.dat:190-191` shows `pentium` (`i586`) without `i686` while `pentium-pro` has it |
| A4. Gate `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` on `i486` | They exist on the 80386; `tools/insns.dat:2491-2509` marks them `i386` |
| A5. Mask the register bit offset modulo operand size for memory operands too | Diverges from SDM `BT` bit-string addressing (Vol.1 §3.1.2.5) and real x86; the signed word displacement costs one arithmetic shift and keeps assembly and execution aligned (INV-01) |
| A6. Return `EXEC_ERR_UNSUPPORTED` for `SHLD`/`SHRD` counts above the operand size | SDM leaves those counts undefined, not invalid; the existing engine convention (`shift_flags`, §4) defines deterministic results for undefined counts, and the 2×width concatenation formula extends naturally |
| A7. Make 16-bit operand size `BSWAP` perform a 32-bit byte swap | `tools/insns.dat:2141-2142` has only `gpr32`/`gpr64` rows, and NASM 3.02/tatum reject `bswap ax` in `bits 16`/`bits 32`; rejecting keeps the assembler and the executor aligned |
| A8. Place the new arms after the 16-bit `0F` rejection (32/64-bit only) | 386+ instructions are valid in real mode with 16-bit operand size and the real-mode system demo needs them; Phase 6 already narrowed that rejection for its forms |
| A9. Deliver the gates through a new result code or trap kind | Reuses the established `#UD` contract (`ADR-0286` D4 / `ADR-0288` D4); a new code or trap kind would need host mapping for no consumer need |
| A10. Skip the `CMOVcc` source read when the condition is false | Real x86 reads the source regardless of the condition (a bad memory operand faults); reading first gives deterministic bounds behaviour and matches SDM |

## 4. Negative consequences

- The whitelist grows by twelve instruction groups; `docs/design-execution-engine.md` §2/§4/
  §6/§9/§10 and the unit suites grow with it, and each form must pin flag behavior, bounds and
  rollback.
- Profile gating is a behavior change: scripts that use Phase 7 forms now raise `#UD` on an
  `8086` (or too-old) profile instead of `EXEC_ERR_UNSUPPORTED`, and previously off-whitelist
  opcodes now execute under `tatum-dbg` (INV-01 alignment, not a regression).
- SDM-undefined behavior gets engine-defined deterministic conventions: `BSF`/`BSR` with a
  zero source leave the destination unchanged; `BT*` other flags and `BSF`/`BSR` flags other
  than `ZF` stay unchanged; `SHLD`/`SHRD` counts above 16 bits use the 2×width continuation;
  `BSWAP` with a 16-bit operand size is rejected. Consumers relying on hardware-specific
  undefined bits may observe differences.
- `CMOVcc` always reads its source; `BTS`/`BTR`/`BTC`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG` memory
  forms write `md.width` bytes through the write log (fits the 4,096-byte capacity; no change
  needed).
- 32-bit destination writes in 64-bit mode keep the upper 32 bits (existing engine convention,
  §3/§6.2), unlike x86's zero-extension; Phase 7 follows the convention and does not change it.

## 5. Review triggers

- A consumer needs `LOCK`-prefixed (`F0`) `XADD`/`CMPXCHG`/`BTS`/`BTR`/`BTC`, `CMPXCHG8B`/
  `CMPXCHG16B`, `RDRAND`/`RDSEED` or other 586+ integer groups -> open a new L2 ADR.
- A consumer needs 32-bit writes in 64-bit mode to zero-extend into the 64-bit register ->
  engine-wide semantics ADR (applies to every phase, not only Phase 7).
- A consumer needs `FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size override,
  BCD adjust, `SALC`, `BOUND`, `LES`/`LDS` or protected mode -> open a new L2 ADR (`ADR-0288`
  §5 trigger).
- A consumer expects hardware-specific undefined results (`BSF`/`BSR` zero source, `SHLD`/
  `SHRD` count > size, `BT*`/`BSF`/`BSR` undefined flags) or a different `#UD` delivery for
  gated forms -> revise this ADR while `Proposed` or open a follow-up ADR.

## 6. Basis and sources

- `ADR-0288` §5 review triggers (`SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/
  `CMPXCHG`/`BSWAP`), D4 (`GATE_FEAT` placement and precedence, `#UD` delivery); `ADR-0286`
  D4 (`raise_ud`, `EXEC_ERR_FAULT`); `ADR-0284` D3 (mode-baseline gate, `EXEC_ERR_UD`);
  `ADR-0287` D1/D5; `ADR-0281` D1/D5/D6 (flat memory, write log, commit-only callbacks).
- `src/exec.c:103-147` (`width_mask`, `reg_get`/`reg_set`, `reg8_get`/`reg8_set`, `op_get`/
  `op_set`), `228-268` (`add_flags_carry`/`sub_flags_carry`), `386-474` (`shift_flags`,
  `rotate_flags`), `479-518` (`jcc_taken`), `797-917` (`decode_modrm`), `920-938` (`rm_get`/
  `rm_put`), `1321-1373` (`exec_step_core`, `NEED`/`FETCH8`/`DECODE_RM`/`GATE_FEAT`),
  `1392-1407` (mode-baseline gate), `1842-1887` (shift/rotate arms, count 0 convention),
  `2476-2548` (`0F` arm, 16-bit rejection), `2785` (`done:` rollback/fault commit).
- `src/exec.h:59-70,92-122` (`ExecResult`, `ExecCpu`); `include/tatum/tatum_embed.h:29-39,224`
  (result codes, `tatum_embed_cpu_create`); `src/lang_cpu_tables.h:75-78` (`CPU_FEAT_I386`/
  `I486`/`I586`/`I686`).
- `tools/cpus.dat:50-55,93,190-191` (`i8086`/`i286`/`i386`/`i486`/`i586`/`i686`/`i80186` keys,
  `pentium` vs `pentium-pro` models); `tools/insns.dat:2136-2142` (`xadd`/`cmpxchg`/`bswap`
  `i486`), `2491-2509` (`bt*`/`shld`/`shrd`/`bsf`/`bsr` `i386`), `2884-2892` (`$cmovcc`
  `i686`, `$setcc` `i386`).
- `docs/design-execution-engine.md` §1.1, §2.9, §4, §6, §6.7, §9, §10;
  `docs/high-level-design.md:56`.
- SDM Vol.2 pages `SETcc`/`CMOVcc`/`BT`/`BTS`/`BTR`/`BTC`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/
  `CMPXCHG`/`BSWAP`; SDM Vol.1 §3.1.2.5 (Bit Offset), §3.4.3 (flags).
- NASM 3.02 encodings verified 2026-12-29 with `build/debug/bin/tatum.exe` (byte-identical to
  NASM for these forms) — 16-bit: `0f 90 c0` (`seto al`), `0f 94 07` (`setz byte [bx]`),
  `0f 95 c4` (`setnz ah`), `0f 44 c3` (`cmovz ax, bx`), `0f 45 0c` (`cmovnz cx, [si]`),
  `0f a3 c8` (`bt ax, cx`), `0f ab 07` (`bts word [bx], ax`), `0f b3 f2` (`btr dx, si`),
  `0f ba f9 05` (`btc cx, 5`), `0f ba e0 03` (`bt ax, 3`), `0f bc c3` (`bsf ax, bx`),
  `0f bd 14` (`bsr dx, [si]`), `0f a4 d8 03` (`shld ax, bx, 3`), `0f ad d8` (`shrd ax, bx, cl`),
  `0f c0 d8` (`xadd al, bl`), `0f c1 d8` (`xadd ax, bx`), `0f c1 0f` (`xadd [bx], cx`),
  `0f b0 d8` (`cmpxchg al, bl`), `0f b1 d8` (`cmpxchg ax, bx`), `0f b1 17`
  (`cmpxchg [bx], dx`), `66 0f c8` (`bswap eax`); 32-bit: `0f 94 c0`, `0f 95 03`
  (`setnz byte [ebx]`), `0f 44 c3` (`cmovz eax, ebx`), `0f 45 4e 04`
  (`cmovnz ecx, [esi+4]`), `0f a3 c8` (`bt eax, ecx`), `0f ab 03` (`bts dword [ebx], eax`),
  `0f b3 f2` (`btr edx, esi`), `0f ba f9 05` (`btc ecx, 5`), `0f bc c3` (`bsf eax, ebx`),
  `0f bd 16` (`bsr edx, [esi]`), `0f a4 d8 03` (`shld eax, ebx, 3`), `0f ad d8`
  (`shrd eax, ebx, cl`), `0f c0 d8`, `0f c1 d8` (`xadd eax, ebx`), `0f c1 0b`
  (`xadd [ebx], ecx`), `0f b0 d8`, `0f b1 d8` (`cmpxchg eax, ebx`), `0f b1 13`
  (`cmpxchg [ebx], edx`), `0f c8` (`bswap eax`); 64-bit: `0f 94 c0`, `41 0f 95 c0`
  (`setnz r8b`), `48 0f 44 c3` (`cmovz rax, rbx`), `0f 45 03` (`cmovnz eax, dword [rbx]`),
  `48 0f a3 c8` (`bt rax, rcx`), `48 0f ab 03` (`bts qword [rbx], rax`), `48 0f b3 f2`
  (`btr rdx, rsi`), `48 0f ba f9 05` (`btc rcx, 5`), `48 0f bc c3` (`bsf rax, rbx`),
  `0f bd 16` (`bsr edx, [rsi]`), `48 0f a4 d8 03` (`shld rax, rbx, 3`), `48 0f ad d8`
  (`shrd rax, rbx, cl`), `0f c0 d8`, `48 0f c1 d8` (`xadd rax, rbx`), `48 0f c1 0b`
  (`xadd [rbx], rcx`), `44 0f b0 c0` (`cmpxchg al, r8b`), `48 0f b1 d8` (`cmpxchg rax, rbx`),
  `48 0f b1 13` (`cmpxchg [rbx], rdx`), `48 0f c8` (`bswap rax`), `0f c8` (`bswap eax`),
  `41 0f c8` (`bswap r8d`); tatum/NASM reject `bswap ax` in `bits 16` and `bits 32`
  ("operand 1 of 'bswap' must be a 32-bit general register").
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
