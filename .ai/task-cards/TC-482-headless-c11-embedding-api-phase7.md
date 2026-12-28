---
card_id: TC-482
title: Headless C11 embedding API Phase 7 (386/486/686 bit-manipulation, conditional and exchange integer groups with per-instruction CPU profile gating)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0289]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-482 Headless C11 Embedding API Phase 7 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–6 (`TC-475` / `TC-477` / `TC-478` /
`TC-479` / `TC-480` / `TC-481`):

1. execute the 386 condition and bit-manipulation forms `SETcc` (`0F 90..9F /0`),
   `BT`/`BTS`/`BTR`/`BTC` (`0F A3/AB/B3/BB /r`, `0F BA /4..7 ib`), `BSF`/`BSR`
   (`0F BC/BD /r`) and `SHLD`/`SHRD` (`0F A4/A5/AC/AD /r`);
2. execute the 486 exchange forms `XADD` (`0F C0/C1 /r`), `CMPXCHG` (`0F B0/B1 /r`) and
   `BSWAP` (`0F C8+rd`), and the P6 condition move `CMOVcc` (`0F 40..4F /r`);
3. observe per-instruction CPU profile gating: on a profile lacking the required key the step
   raises `#UD` (flat `EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD`; segmented 16-bit vector-6 IVT
   delivery returning `EXEC_ERR_FAULT` / `TATUM_EMBED_EXEC_FAULT`), with `i386` required for
   `SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `i486` for `XADD`/`CMPXCHG`/`BSWAP` and `i686` for
   `CMOVcc`, using the same gate and fault path as Phases 4–6;
4. keep all Phase 1–6 behavior byte-identical when the new opcodes are not exercised.

Existing Phase 1–6 behavior, `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs,
emitted bytes, Goldens, `TatumOptions` and the `TatumEmbedCpuState` layout stay unchanged.
`LOCK` (`F0`), `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED`, `FS`/`GS`, far `CALL`/`JMP`/`RETF`,
`INS`/`OUTS`, `67` address-size override, BCD adjust, `SALC`, `BOUND`, `LES`/`LDS` and protected
mode are **out of scope** (ADR-0289 D1).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1.1, §2.9, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0289` (`Proposed` 2026-12-29; this card `Draft`; implementation waits for
  `Accepted` + `Confirmed`).
- Prior ADRs: `ADR-0288` D4/§5 review triggers; `ADR-0287` D1/D5; `ADR-0286` D4; `ADR-0284`
  D3; `ADR-0281` D1/D5/D6; `ADR-0112`.
- Assembly-time gating keys mirrored by ADR-0289 D5: `tools/insns.dat:2136-2142` (`xadd`/
  `cmpxchg`/`bswap` `i486`), `2491-2509` (`bt*`/`shld`/`shrd`/`bsf`/`bsr` `i386`), `2884-2892`
  (`$cmovcc` `i686`, `$setcc` `i386`); CPU keys `tools/cpus.dat:50-55,93,190-191`.
- Consumer evidence: `tatum-playground/docs/plan/roadmap.md` M3 exit criteria (real-mode PIT
  IRQ0 + keyboard IRQ1 + VGA system example), `tatum-playground/apps/web/src/examples.ts`
  (built-in examples), `tatum-playground` CPU profile selector (8086 / 386 / Pentium / Core 2 /
  x86-64 / AVX2 / APX).

## Change Level and Rationale

`L2`: new whitelist opcodes and execution semantics in the interpreter, plus per-instruction
CPU profile gates that change observable behavior for profiles lacking the `i386`/`i486`/`i686`
keys (previously `EXEC_ERR_UNSUPPORTED`, now `#UD`/execution). Not `L3`: no charter Non-goal,
invariant or `AGENTS.md` red-line change; no third-party dependency; no CLI, public struct,
result-code or callback change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0289` D1–D6.

1. **Change points and files**

   Slice A — condition materialisation:
   - `src/exec.c`: inside `case 0x0F` before the 16-bit rejection, add `CMOVcc`
     (`cc 0x40..0x4F`, `GATE_FEAT(CPU_FEAT_I686)`, `DECODE_RM`, always read the source, write
     `rm.reg` at `md.width` only when `jcc_taken(cpu, cc & 0x0F)`) and `SETcc` (`cc 0x90..0x9F`,
     `GATE_FEAT(CPU_FEAT_I386)`, `DECODE_RM`, reject `rm.reg != 0`, `rm_put` 1 byte
     `cond ? 1 : 0`).

   Slice B — bit test, scan and double-width shifts:
   - `src/exec.c`: add arms for `0F A3/AB/B3/BB` (`BT`/`BTS`/`BTR`/`BTC r/m, r`), `0F BA`
     (group `/4../7` with `imm8`), `0F BC/BD` (`BSF`/`BSR`) and `0F A4/A5/AC/AD`
     (`SHLD`/`SHRD` imm8/CL), each `GATE_FEAT(CPU_FEAT_I386)` after the second opcode byte;
     add a `shld_shrd` helper for the 2×width concatenation shift (`uint32_t`/`uint64_t`/pair
     of `uint64_t` halves) and a memory-word address adjustment for register-offset `BT*`
     (copy the decoded `ModRM`, replace `addr` with `addr + (signed off >> shift) * md.width`,
     keep `seg`).

   Slice C — exchange and byte swap:
   - `src/exec.c`: add arms for `0F C0/C1` (`XADD`), `0F B0/B1` (`CMPXCHG`) and `0F C8..CF`
     (`BSWAP`), each `GATE_FEAT(CPU_FEAT_I486)`; `XADD` uses `add_flags_carry`, `CMPXCHG` uses
     `sub_flags_carry` and writes memory only on equality, `BSWAP` rejects `md.width == 2` with
     `EXEC_ERR_UNSUPPORTED` before the gate and otherwise byte-reverses at `md.width`.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: `phase7_conditions` (Slice A), `phase7_bitops` (Slice B),
     `phase7_exchange` (Slice C), `phase7_profile_gating` (all three slices across
     `8086`/`386`/`486`/`pentium`/`pentium-pro` profiles, flat and segmented vector-6
     delivery, truncation precedence, zero state change).
   - `tests/unit/test_tatum_embed.c`: `cpu_phase7_bitops_public_contract` (public step with
     `cpu_profile` `"386"`/`"486"`/`"pentium-pro"`, `TATUM_EMBED_EXEC_UD`/`EXEC_FAULT`/
     `EXEC_UNSUPPORTED`, counters, snapshot unchanged, write callbacks for memory forms of
     `SETcc`/`BTS`/`SHLD`/`XADD`/`CMPXCHG`).
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `case 0x0F` block and use `jcc_taken`, `op_get`/`op_set`, `rm_get`/`rm_put`,
     `decode_modrm`, `add_flags_carry`/`sub_flags_carry`, `set_flag`/`bit`,
     `width_mask`/`sign_extend`, `fetch_le`, `reg_get`/`reg_set`, `reg8_get`; no new module,
     no new public field, no new callback, no new result code.
   - Flags: `SETcc`/`CMOVcc`/`BSWAP` leave all flags unchanged; `BT*` sets only `CF`; `BSF`/
     `BSR` set only `ZF` (zero source leaves the destination unchanged); `SHLD`/`SHRD` set
     `CF`/`SF`/`ZF`/`PF` and `OF` only for count 1, leaving `AF` unchanged (count 0 leaves all
     flags unchanged); `XADD` sets the six arithmetic flags as `ADD`; `CMPXCHG` sets the six
     arithmetic flags as `CMP`.
   - Widths: operand width `md.width` (2/4/8; `SETcc` 1, `XADD`/`CMPXCHG` 8-bit opcodes 1);
     destination writes use the existing `op_set`/`rm_put`/`reg_set` width-masking convention
     (32-bit writes in 64-bit mode keep the upper 32 bits, §3/§6.2), unchanged by this card.
   - Gate placement: `GATE_FEAT` runs right after the `0F` second opcode byte is fetched and
     before `DECODE_RM()`/immediate fetch; `BSWAP` with `md.width == 2` returns
     `EXEC_ERR_UNSUPPORTED` before the gate; invalid ModRM extension fields (`SETcc` reg != 0,
     `0F BA` reg outside 4..7, or `REX.R` on either) return `EXEC_ERR_UNSUPPORTED` with zero
     state change after decoding.

3. **Compatibility and impact**
   - Phase 1–6 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
     `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` bytes, Goldens and CLI contracts
     stay unchanged; no diagnostic codes change; `src/diag_codes.def` untouched.
   - Behavior changes: the new opcodes become executable under `tatum-dbg` `T`/`G` (previously
     `DB012`) and under `tatum_embed` with `cpu_profile = NULL`/`"all"`; on a profile lacking
     the required key they return `#UD`/`EXEC_ERR_UD` (or deliver vector 6 and return
     `EXEC_ERR_FAULT` in segmented 16-bit mode) instead of executing.
   - `include/tatum/tatum_embed.h` and `src/exec.h` are expected to stay unchanged (no new
     result code, no `ExecCpu` field, no `TatumEmbedCpuState` change); `ExecCpu` layout stays
     the same.
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes
     (via `tools/gen_ai_index.py`).
   - Controlled docs bumped once each in the implementation round (see Documents to Sync).

4. **Rejected alternatives and why**
   - Treat Phase 7 forms as baseline in every mode: contradicts `ADR-0284` D3 and the
     playground's CPU profile selector; a 16-bit run on an `8086` profile must raise `#UD`,
     mirroring `tools/insns.dat` (A1).
   - Add new `CpuDef` keys instead of reusing `i386`/`i486`/`i686`: existing keys already model
     the generations and are in the closure of newer profiles (A2).
   - Gate `CMOVcc` on `i586`: `CMOVcc` is `i686` in `tools/insns.dat:2885`; `pentium` (`i586`)
     lacks `i686`, `pentium-pro` has it (A3).
   - Gate `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` on `i486`: they exist on the 386 (A4).
   - Mask the memory register bit offset modulo operand size: diverges from SDM `BT` bit-string
     addressing (A5).
   - Reject `SHLD`/`SHRD` counts above the operand size: SDM leaves them undefined, not
     invalid; the 2×width continuation is deterministic (A6).
   - Perform a 32-bit byte swap for 16-bit operand size `BSWAP`: `tools/insns.dat` has only
     `gpr32`/`gpr64` rows and NASM 3.02/tatum reject `bswap ax` (A7).
   - Put the new arms after the 16-bit `0F` rejection: 386+ real-mode code uses 16-bit operand
     size; Phase 6 already narrowed that rejection (A8).
   - Skip the `CMOVcc` source read when the condition is false: real x86 reads the source
     regardless (A10).

5. **Verification method**
   - **Slice A**: SDM Vol.2 `SETcc`/`CMOVcc` pages + NASM 3.02 encodings verified 2026-12-29
     (`0f 90 c0`, `0f 94 07`, `0f 95 c4`, `0f 44 c3`, `0f 45 0c`, `0f 94 c0`, `0f 95 03`,
     `0f 44 c3`, `0f 45 4e 04`, `0f 94 c0`, `41 0f 95 c0`, `48 0f 44 c3`, `0f 45 03`): all 16
     condition codes with flag combinations, byte register bank (`AH` vs `SPL`/`R8B`), memory
     destination/source bounds, false-condition `CMOVcc` still reading memory, `66`/`REX.W`
     widths, non-`/0` `SETcc` rejection.
   - **Slice B**: SDM Vol.2 `BT`/`BTS`/`BTR`/`BTC`/`BSF`/`BSR`/`SHLD`/`SHRD` pages + SDM Vol.1
     §3.1.2.5 + NASM encodings (`0f a3 c8`, `0f ab 07`, `0f b3 f2`, `0f ba f9 05`,
     `0f ba e0 03`, `0f bc c3`, `0f bd 14`, `0f a4 d8 03`, `0f ad d8`, `0f ab 03`,
     `0f b1`-unrelated forms, `48 0f a3 c8`, `48 0f ab 03`, `48 0f b3 f2`, `48 0f ba f9 05`,
     `48 0f bc c3`, `0f bd 16`, `48 0f a4 d8 03`, `48 0f ad d8`): bit index masking, memory
     word displacement for register offsets (positive and negative, 16/32/64-bit), immediate
     forms without displacement, zero-source `BSF`/`BSR`, count 0/1/masked/above-width
     `SHLD`/`SHRD`, flags, bounds rollback.
   - **Slice C**: SDM Vol.2 `XADD`/`CMPXCHG`/`BSWAP` pages + NASM encodings (`0f c0 d8`,
     `0f c1 d8`, `0f c1 0f`, `0f c1 0b`, `0f b0 d8`, `0f b1 d8`, `0f b1 17`, `0f b1 13`,
     `0f c8`, `66 0f c8`, `48 0f c8`, `41 0f c8`, `0f c8`, `48 0f c1 d8`, `48 0f c1 0b`,
     `44 0f b0 c0`, `48 0f b1 d8`, `48 0f b1 13`): `XADD` order and flags, `CMPXCHG` equal /
     not-equal paths and memory write only on equality, `BSWAP` 32/64 and 16-bit operand
     rejection.
   - **Profile gating**: `8086`/`386`/`486`/`pentium`/`pentium-pro` profiles for each form;
     segmented 16-bit `#UD` delivery (vector 6 frame, `EXEC_ERR_FAULT`, counters unchanged,
     trap hook not consulted); flat `EXEC_ERR_UD` with zero state change; truncation/bounds
     precedence (gate before ModRM/immediate); `profile == NULL`/`"all"` executes all forms.
   - **Commands**: targeted `python tools/verify.py --only "test_exec|test_tatum_embed"`;
     full T3 `python tools/verify.py` (Debug + Release CTest, matrix rows "编码器/词法/解析器/
     执行器核心代码" and "新增/修改 CTest 用例"); `python tools/gen_test_docs.py --check`;
     `python tools/check_arch_docs.py`; `python tools/format.py --check`;
     `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `src/exec.c`
- Slice B: `src/exec.c`
- Slice C: `src/exec.c`
- Tests: `tests/unit/test_exec.c`, `tests/unit/test_tatum_embed.c`,
  `tests/unit/CMakeLists.txt` (only if needed), `tests/test-cases.cmake`,
  `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-execution-engine.md`, `docs/high-level-design.md` (and their
  `docs/zh-Hans/` mirrors or `tests/zh_hans_mirror_baseline.txt`),
  `docs/adr/0289-headless-c11-embedding-api-phase7.md` (status promotion only),
  `docs/adr/README.md` (ADR-0289 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-482-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0289` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- `LOCK` (`F0`); `CMPXCHG8B`/`CMPXCHG16B`; `RDRAND`/`RDSEED`; `FS`/`GS`; far `CALL`/`JMP`/`RETF`;
  `INS`/`OUTS`; `67` address-size override; BCD adjust (`AAA`/`AAS`/`AAM`/`AAD`/`DAA`/`DAS`);
  `SALC`; `BOUND`; `LES`/`LDS`; protected mode; `#BP`/`#GP`/other fault delivery; `#UD` trap
  hook; changing the 32-bit-write width-masking convention; virtual `%include`/`incbin` file
  callbacks; `TATUM_EMBED_TRAP_*` changes; memory snapshot changes; `include/tatum/tatum.h`
  changes; new CLI options; new diagnostic codes; new result codes; Emscripten/JS/GUI
  dependencies in `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A `phase7_conditions`, Slice B
  `phase7_bitops`, Slice C `phase7_exchange`, then `phase7_profile_gating` and the public
  `cpu_phase7_bitops_public_contract`), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check
  counts in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page or NASM
  encoding + hand derivation.
- Failure paths: truncated second opcode/ModRM/immediate; `SETcc` non-`/0` and `0F BA` reg
  outside 4..7; `BSWAP` 16-bit operand size; `BT*` memory word displacement out of range;
  `CMOVcc` memory source out of range with false condition; `SHLD`/`SHRD` memory write bounds
  rollback; gated forms on too-old profiles with truncation/bounds precedence; segmented `#UD`
  delivery bounds rollback; re-entry from callbacks.

## Acceptance

- [x] `ADR-0289` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-7 paths verified
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.1/§2.10/§4/§6.8/§9/§10,
      `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-482`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.15 -> 0.16): §1.1 Phase 7 paragraph, §2.10
      Phase 7 semantics, §4 flag rules, §6 whitelist rows + §6.8 Phase 7, §9 verification row,
      §10 phased plan item 9 and "Not planned" renumber
- [x] `docs/high-level-design.md` (`+0.1`, 0.72 -> 0.73): `tatum_embed` Phase 7 surface
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0289-*.md` + `docs/adr/README.md` (promotion round only; already `Accepted` 0.2)
- [x] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md`,
      `docs/zh-Hans/high-level-design.md`)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0289` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: three slices (A condition materialisation `SETcc`/`CMOVcc`;
  B bit test/scan/double-width shifts `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`; C exchange and byte
  swap `XADD`/`CMPXCHG`/`BSWAP`); gates `i386`/`i486`/`i686` reusing existing `CpuDef` keys;
  `LOCK`, `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED`, `FS`/`GS`, far transfer, `67`, BCD
  adjust and protected mode deferred (ADR-0289 D1/§5).
- 2026-12-29 confirmation round: owner accepted `ADR-0289` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`) via "确认"; implementation may start.
- 2026-12-29 implementation round (session `SESSION-20261229-21`):
  - Red per slice: Slice A `phase7_conditions` -> `550 of 3043 checks failed`; Slice B
    `phase7_bitops` -> `129 of 3207 checks failed`; Slice C `phase7_exchange` -> `85 of 3313
    checks failed`; then green after the corresponding arms in `src/exec.c` (all Phase 7 arms
    placed in `case 0x0F` before the 16-bit rejection; `shld_shrd_flags` helper added next to
    the existing flag helpers).
  - `phase7_profile_gating` and `cpu_phase7_bitops_public_contract` added after Slice C green
    (card ordering: "then"); both green on first run.
  - Existing `failure_keeps_state` fixture used `{0x0F, 0x90}` as an off-whitelist opcode; since
    `0F 90` is now `SETcc`, the fixture bytes were changed to `{0x0F, 0x0B}` (UD2) to keep
    exercising the off-whitelist failure path.
  - `tools/cpus.dat` `pentium` profile lists `cx8` whose parent is `i686`, so its feature
    closure contains `i686` and `CMOVcc` is allowed there (consistent with assembler
    `cpu_has`); the i586-only boundary is exercised with `k5`. No `cpus.dat` change.
  - Test expectation fixes during green: 64-bit `48 0F 94 C0` is 4 bytes (`IP = 0x104`);
    memory `XADD`/`CMPXCHG` cycle counts include read+write data bytes (9 for 32-bit XADD,
    5 for 32-bit CMPXCHG mismatch); 32-bit CMPXCHG mismatch `AF=1`; 32-bit CMOVcc memory
    source encoding uses `0F 45 0E` (no SIB).
  - Phase 7 cases live inside the existing `test_exec` / `test_tatum_embed` CTest entries; no
    new CTest case IDs were added (`tests/unit/CMakeLists.txt` untouched).
  - `docs/zh-Hans/high-level-design.md` has no build-layers bullet; only the embed bullet and
    version were synced.
