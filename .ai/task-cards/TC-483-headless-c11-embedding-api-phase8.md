---
card_id: TC-483
title: Headless C11 embedding API Phase 8 (LOCK-prefixed atomic forms, CMPXCHG8B/CMPXCHG16B and RDRAND/RDSEED with per-instruction CPU profile gating)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0290]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-483 Headless C11 Embedding API Phase 8 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–7 (`TC-475` / `TC-477` / `TC-478` /
`TC-479` / `TC-480` / `TC-481` / `TC-482`):

1. execute the lockable memory forms with a `LOCK` (`F0`) prefix: the ALU read-modify-write
   forms `ADD`/`ADC`/`AND`/`OR`/`SBB`/`SUB`/`XOR` (r/m ← r and group-1 immediates),
   `INC`/`DEC`/`NEG`/`NOT`, `XCHG` memory form, the memory forms of `BTS`/`BTR`/`BTC`,
   `XADD`, `CMPXCHG` and `CMPXCHG8B`/`CMPXCHG16B`, with single-threaded semantics identical to
   the unlocked form; `F0` on any other opcode or a register destination returns
   `EXEC_ERR_UNSUPPORTED` with zero state change;
2. execute `CMPXCHG8B` (`0F C7 /1`, `m64`, gate `cx8`) and `CMPXCHG16B` (`0F C7 /1` with
   `REX.W`, `m128`, 64-bit mode only, gate `cx16`) with `ZF`-only flag updates and memory
   written only on equality;
3. execute `RDRAND` (`0F C7 /6`) and `RDSEED` (`0F C7 /7`) on `r16`/`r32`/`r64` with
   `CF = 1`, `OF`/`SF`/`ZF`/`AF`/`PF = 0` and a deterministic value derived from the existing
   counters and instruction IP (no new state field, no host RNG);
4. observe per-instruction CPU profile gating: on a profile lacking the required key the step
   raises `#UD` (flat `EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD`; segmented 16-bit vector-6 IVT
   delivery returning `EXEC_ERR_FAULT` / `TATUM_EMBED_EXEC_FAULT`), with `cx8`/`cx16`/`rdrand`/
   `rdseed` matching `tools/insns.dat:1715-1722`;
5. keep all Phase 1–7 behavior byte-identical when the new opcodes/prefix forms are not
   exercised.

Existing Phase 1–7 behavior, `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs,
emitted bytes, Goldens, `TatumOptions` and the `TatumEmbedCpuState` layout stay unchanged.
Other 586+/P6/SSE+ groups (`RDTSC`/`RDTSCP`/`RDPMC`, `CPUID` leaf extensions, `XGETBV`,
`MOVBE`, `POPCNT`/`LZCNT`, `FCMOVcc`, `SYSENTER`/`SYSEXIT`, `UD2`, `PAUSE`, `FXSR`), remaining
legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67`, BCD adjust, `SALC`,
`BOUND`, `LES`/`LDS`, protected mode), alignment `#GP(0)` delivery and assembler changes
(including `BUG-078`) are **out of scope** (ADR-0290 D1/D6).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1.1, §2.10, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0290` (`Accepted` 2026-12-29, version 0.2; this card `Confirmed`; implementation may
  start).
- Prior ADRs: `ADR-0289` §5 review triggers, D2 rule 4/D5; `ADR-0288` D4; `ADR-0287` D1/D5;
  `ADR-0286` D4; `ADR-0284` D3; `ADR-0281` D1/D5/D6; `ADR-0112`.
- Assembly-time gating keys mirrored by ADR-0290 D5: `tools/insns.dat:1715-1722`
  (`rdrand`/`rdseed` `rdrand`/`rdseed`, `cmpxchg8b` `cx8`, `cmpxchg16b` `cx16`); CPU keys
  `tools/cpus.dat:59-60,73,84` and models `185-230`; `src/lang_cpu_tables.h:82-83,96,107`.
- Assembler `lock` contract mirrored by ADR-0290 D2: `src/lang_asm_names.c:118-148`
  (`lock_allowed_mnemonic`, `AS169`/`AS170`), `src/lang_asm_encode.c:3376-3380` (`F0`
  emission order).
- Consumer evidence: `tatum-playground/docs/plan/roadmap.md` M3 exit criteria and CPU profile
  selector (8086 / 386 / Pentium / Core 2 / x86-64 / AVX2 / APX); built-in examples.

## Change Level and Rationale

`L2`: new whitelist opcodes and execution semantics in the interpreter, new prefix (`F0`)
acceptance in all modes, and per-instruction CPU profile gates that change observable behavior
for profiles lacking the `cx8`/`cx16`/`rdrand`/`rdseed` keys (previously `EXEC_ERR_UNSUPPORTED`,
now `#UD`/execution). Not `L3`: no charter Non-goal, invariant or `AGENTS.md` red-line change;
no third-party dependency; no CLI, public struct, result-code or callback change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0290` D1–D6.

1. **Change points and files**

   Slice A — `LOCK` prefix (`F0`):
   - `src/exec.c`: add `int lock;` to `StepMode`; parse `F0` in the 32/64-bit prefix loop
     (alongside `66`/REX/`F2`/`F3`) and in the 16-bit prefix loop (alongside REP/segment
     overrides); add an opcode-class predicate for the lockable set (`ADD`/`OR`/`ADC`/`SBB`/
     `AND`/`SUB`/`XOR` r/m ← r forms `00/08/10/18/20/28/30`, `01/09/11/19/21/29/31`, group-1
     `80/81/83`, `INC`/`DEC` `FE/FF /0../1`, `NEG`/`NOT` `F6/F7 /2../3`, `XCHG` `86/87`,
     `0F AB/B3/BB`, `0F BA /5../7`, `0F C0/C1`, `0F B0/B1`, `0F C7 /1`); reject `md.lock`
     with a non-lockable opcode right after the opcode bytes (before `DECODE_RM()`); each
     lockable arm requires `rm.mod != 3` when `md.lock` is set.

   Slice B — `CMPXCHG8B`/`CMPXCHG16B`:
   - `src/exec.c`: add a `0F C7` arm inside `case 0x0F` before the 16-bit rejection; fetch the
     ModRM byte, select `/1` (`reg == 1`), run `GATE_FEAT(md.width == 8 ? CPU_FEAT_CX16 :
     CPU_FEAT_CX8)` before decoding SIB/displacement, decode the rest, require `mod != 3`;
     `md.width == 8` uses `RDX:RAX`/`RCX:RBX` on two qwords, otherwise `EDX:EAX`/`ECX:EBX` on
     one 8-byte little-endian value; `ZF = 1` on equality with the replacement written, else
     `ZF = 0` with the memory value loaded into the accumulator pair; bounds-check the 8/16-byte
     read before any state change.

   Slice C — `RDRAND`/`RDSEED`:
   - `src/exec.c`: extend the same `0F C7` arm for `/6` (`GATE_FEAT(CPU_FEAT_RDRAND)`) and `/7`
     (`GATE_FEAT(CPU_FEAT_RDSEED)`) after the ModRM byte, require `mod == 3` and `REX.R` clear,
     compute the SplitMix64-style mixed value from `(snap_ip, insn_count, cycle_count, 0xC7,
     reg)` masked to `md.width`, write `rm.rm` at `md.width`, set `CF = 1` and clear
     `OF`/`SF`/`ZF`/`AF`/`PF`.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: `phase8_lock` (Slice A), `phase8_cmpxchg` (Slice B),
     `phase8_rdrand` (Slice C), `phase8_profile_gating` (all three slices across
     `486dx`/`k5`/`pentium`/`pentium-pro`/`sandybridge`/`ivybridge`/`haswell`/`broadwell`
     profiles, flat and segmented vector-6 delivery, truncation precedence, zero state change).
   - `tests/unit/test_tatum_embed.c`: `cpu_phase8_atomics_public_contract` (public step with
     `cpu_profile` `"486"`/`"pentium"`/`"pentium-pro"`/`"ivybridge"`/`"broadwell"`, result codes
     `TATUM_EMBED_EXEC_UD`/`EXEC_FAULT`/`EXEC_UNSUPPORTED`, counters, snapshot unchanged, write
     callbacks for locked ALU/`XADD`/`CMPXCHG`/`CMPXCHG8B`/`CMPXCHG16B`).
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `case 0x0F` block and use `GATE_FEAT`, `decode_modrm`, `op_get`/`op_set`, `rm_get`/`rm_put`,
     `reg_get`/`reg_set`, `mem_range_ok`/`mem_get`/`mem_put`, `set_flag`/`bit`,
     `width_mask`/`sign_extend`, `fetch_le`; no new module, no new public field, no new
     callback, no new result code.
   - `LOCK`: single-threaded hint only; same results/flags/write-log/callbacks/counters as the
     unlocked form; rejection returns `EXEC_ERR_UNSUPPORTED` with full rollback.
   - `CMPXCHG8B`/`CMPXCHG16B`: memory read before any state change; register pair layout
     `EDX:EAX`/`ECX:EBX` (8-byte) and `RDX:RAX`/`RCX:RBX` (16-byte); 32-bit register writes in
     the 8-byte form follow the engine width-masking convention (upper 32 bits kept in 64-bit
     mode); `step_data_bytes` counts read bytes plus write bytes only on equality.
   - `RDRAND`/`RDSEED`: deterministic value from `(snap_ip, insn_count, cycle_count, 0xC7, reg)`
     per ADR-0290 D4 rule 3; always succeed (`CF = 1`); destination write via `reg_set` at
     `md.width`.
   - `0F C7` dispatch: ModRM byte fetched first, then `/reg` selection and gate, then SIB/disp
     decode; a missing ModRM byte is `EXEC_ERR_TRUNCATED` on every profile (ADR-0290 D4.2).

3. **Compatibility and impact**
   - Phase 1–7 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
     `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` bytes, Goldens and CLI contracts
     stay unchanged; no diagnostic codes change; `src/diag_codes.def` untouched.
   - Behavior changes: lockable memory forms with `F0` and `0F C7 /1,/6,/7` become executable
     under `tatum-dbg` `T`/`G` (previously `DB012`) and under `tatum_embed` with
     `cpu_profile = NULL`/`"all"`; on a profile lacking the required key they return
     `#UD`/`EXEC_ERR_UD` (or vector 6 `EXEC_ERR_FAULT` in segmented 16-bit mode); `F0` at the
     end of the loaded image now returns `EXEC_ERR_TRUNCATED` (previously
     `EXEC_ERR_UNSUPPORTED`); `F0` with a non-lockable opcode or register destination stays
     `EXEC_ERR_UNSUPPORTED`.
   - `include/tatum/tatum_embed.h`, `src/exec.h` and `ExecCpu` are expected to stay unchanged
     (no new result code, no new field, no `TatumEmbedCpuState` change).
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes
     (via `tools/gen_ai_index.py`).
   - Controlled docs bumped once each in the implementation round (see Documents to Sync).
   - `BUG-078` (`bits 16` legacy-SSE `66` prefix emission defect, `src/lang_asm_encode_legacy.c`
     `emit_legacy_modrm`) is a pre-existing assembler defect logged in `.ai/bug-log.md`; Phase 8
     does not touch the assembler, and 16-bit `RDRAND`/`RDSEED` fixtures use NASM-verified bytes
     (`0f c7 f0`/`0f c7 f8`).

4. **Rejected alternatives and why**
   - Keep rejecting `F0`: assembler accepts `lock` and validates it (`AS169`/`AS170`); refusing
     all locked forms leaves assembler and executor inconsistent (INV-01) (A1).
   - Accept `F0` before any instruction: would execute `lock nop`/`lock setcc`/`lock add eax,
     ebx` that hardware `#UD`s and the assembler rejects (A2).
   - Deliver `#UD` for invalid `LOCK`: engine reserves `#UD` for profile gating and treats
     invalid encodings as `EXEC_ERR_UNSUPPORTED` (A3).
   - Model lock bits/atomicity: single-threaded deterministic engine, no concurrency (A4).
   - Add new `CpuDef` keys instead of reusing `cx8`/`cx16`/`rdrand`/`rdseed`: existing keys
     match `tools/insns.dat` and the assembler gating (A5).
   - Reject unaligned `CMPXCHG8B`/`CMPXCHG16B`: engine has no `#GP`/alignment fault model (A6).
   - Host RNG/time seed for `RDRAND`/`RDSEED`: violates INV-08 and time-travel replay (A7).
   - Add an `rng_state` field to `ExecCpu`/`TatumEmbedCpuState`: public snapshot ABI change for
     no gain; derived-from-counters is stateless and replay-safe (A8).
   - Gate `0F C7` before ModRM fetch: `/1` vs `/6` vs `/7` is in the ModRM reg field (A9).
   - Treat `66 0F C7 /1` as `CMPXCHG16B` or allow it in 32-bit mode: `CMPXCHG16B` is 64-bit
     only (`AS234`; `SSE.W` row) (A10).
   - Fix `BUG-078` inside Phase 8: separate assembler defect affecting all legacy-SSE rows in
     16-bit mode (A11).

5. **Verification method**
   - **Slice A**: SDM Vol.1 §8.1.4 (`LOCK`-qualified instructions) + `lock_allowed_mnemonic` +
     NASM 3.02/tatum encodings verified 2026-12-29 (`f0 0f c1 07`, `f0 0f b1 07`, `f0 0f ab 07`,
     `f0 0f ba 37 03`, `f0 0f ba 3f 05`, `f0 83 07 01`, `f0 11 07`, `f0 ff 07`, `f0 fe 0f`,
     `f0 f7 1f`, `f0 f7 17`, `f0 87 07`, `f0 0f c7 0f`; 32/64-bit forms `f0 0f c1 0b`,
     `f0 0f b1 0b`, `f0 0f ab 03`, `f0 0f ba 33 03`, `f0 0f ba 3b 05`, `f0 83 03 01`,
     `f0 11 0b`, `f0 ff 03`, `f0 fe 0b`, `f0 f7 1b`, `f0 f7 13`, `f0 87 03`, `f0 0f c7 0b`,
     `f0 0f b1 51 04`, `f0 48 0f c1 0b`, `f0 48 0f b1 0b`, `f0 48 0f ab 03`,
     `f0 48 0f ba 3b 05`, `f0 48 ff 03`, `f0 48 0f b1 51 08`, `f0 48 0f c7 0b`): locked and
     unlocked forms produce identical state/write callbacks/counters; register destination and
     non-lockable opcode rejections with zero state change; `F0` + REP; `F0` truncation.
   - **Slice B**: SDM Vol.2 `CMPXCHG8B`/`CMPXCHG16B` + NASM encodings (`0f c7 0f`, `0f c7 0b`,
     `f0 0f c7 0b`, `48 0f c7 0b`, `f0 48 0f c7 0b`): equal/mismatch paths, `ZF` only,
     memory write only on equality, 64-bit upper-half preservation for the 8-byte form,
     unaligned addresses accepted, bounds rollback, cycle counts (`1 + read + write`).
   - **Slice C**: SDM Vol.2 `RDRAND`/`RDSEED` + NASM encodings (`66 0f c7 f0`, `0f c7 f0`,
     `48 0f c7 f0`, `66 0f c7 f8`, `0f c7 f8`, `48 0f c7 f8`, and 16-bit `0f c7 f0`/`0f c7 f8`):
     exact derived values per ADR-0290 D4 rule 3, `CF = 1` and `OF`/`SF`/`ZF`/`AF`/`PF = 0`,
     other flags preserved, `REX.B` extended registers, memory form and `REX.R` rejection,
     snapshot restore replay determinism.
   - **Profile gating**: `486dx`/`k5`/`pentium`/`pentium-pro`/`sandybridge`/`ivybridge`/
     `haswell`/`broadwell` profiles per ADR-0290 D5 rule 4; segmented 16-bit vector-6 delivery
     (`EXEC_ERR_FAULT`, counters unchanged); flat `EXEC_ERR_UD` with zero state change;
     truncation/bounds precedence (including the `0F C7` missing-ModRM rule); `profile == NULL`/
     `"all"` executes all forms.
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
  `docs/adr/0290-headless-c11-embedding-api-phase8.md` (status promotion only),
  `docs/adr/README.md` (ADR-0290 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-483-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only), `.ai/bug-log.md` (append-only, if a new defect is
  confirmed)

## Explicitly Forbidden

- Implementation code before `ADR-0290` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- Other 586+/P6/SSE+ groups (`RDTSC`/`RDTSCP`/`RDPMC`, `CPUID` leaf extensions, `XGETBV`,
  `MOVBE`, `POPCNT`/`LZCNT`, `FCMOVcc`, `SYSENTER`/`SYSEXIT`, `UD2`, `PAUSE`, `FXSR`);
  remaining legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size
  override, BCD adjust `AAA`/`AAS`/`AAM`/`AAD`/`DAA`/`DAS`, `SALC`, `BOUND`, `LES`/`LDS`,
  protected mode); alignment `#GP(0)` or other fault delivery; `#UD` trap hook; changing the
  32-bit-write width-masking convention; assembler changes (`tools/insns.dat`,
  `src/lang_asm_encode_legacy.c`, `BUG-078`); virtual `%include`/`incbin` file callbacks;
  `TATUM_EMBED_TRAP_*` changes; memory snapshot changes; `include/tatum/tatum.h` changes; new
  CLI options; new diagnostic codes; new result codes; Emscripten/JS/GUI dependencies in
  `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A `phase8_lock`, Slice B
  `phase8_cmpxchg`, Slice C `phase8_rdrand`, then `phase8_profile_gating` and the public
  `cpu_phase8_atomics_public_contract`), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check
  counts in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page or NASM
  encoding + hand derivation (including the ADR-0290 D4 rule 3 mix formula for `RDRAND`/
  `RDSEED`).
- Failure paths: `F0` + non-lockable opcode; `F0` + register destination; `F0` truncation;
  `0F C7` missing ModRM on too-old and modern profiles; `0F C7` unsupported `/reg`; memory
  form of `RDRAND`/`RDSEED`; register form of `CMPXCHG8B`; `CMPXCHG8B`/`CMPXCHG16B` read/write
  out of range with rollback; gated forms on too-old profiles with truncation/bounds
  precedence; segmented `#UD` delivery bounds rollback; re-entry from callbacks.

## Acceptance

- [x] `ADR-0290` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-8 paths verified
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.1/§2.11/§4/§6.9/§9/§10,
      `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-483`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.16 -> 0.17): §1.1 Phase 8 paragraph, §2.11
      Phase 8 semantics, §4 flag rules, §6 whitelist rows + §6.9 Phase 8, §9 verification row,
      §10 phased plan item 10 and "Not planned" renumber
- [x] `docs/high-level-design.md` (`+0.1`, 0.73 -> 0.74): `tatum_embed` Phase 8 surface
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0290-*.md` + `docs/adr/README.md` (promotion round only; already `Accepted` 0.2)
- [x] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md`,
      `docs/zh-Hans/high-level-design.md`)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0290` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: three slices (A `LOCK` prefix validation on lockable memory
  forms; B `CMPXCHG8B`/`CMPXCHG16B`; C `RDRAND`/`RDSEED` with deterministic values derived
  from existing counters/IP); gates `cx8`/`cx16`/`rdrand`/`rdseed` reusing existing `CpuDef`
  keys; other 586+/P6/SSE+ groups and remaining legacy groups deferred (ADR-0290 D1/§5).
  `0F C7` dispatch fetches the ModRM byte before gating (ADR-0290 D4.2, deviation from the
  Phase 6/7 gate-before-ModRM precedence). Pre-existing assembler defect `BUG-078` (`bits 16`
  legacy-SSE `66` prefix emission inverted for `rdrand`/`rdseed`/`movbe` and other
  `SSE.66`/`SSE.NP` rows) confirmed during scoping with NASM 3.02, logged in `.ai/bug-log.md`,
  out of Phase 8 scope.
- 2026-12-29 confirmation round: owner accepted `ADR-0290` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`) via "确认"; implementation may start.
- 2026-12-29 implementation round (session `SESSION-20261229-23`):
  - Red phase: after adding all four `test_exec` cases and the public embed case,
    `test_exec` failed `429 of 4234 checks`, `test_tatum_embed` failed `55 of 1325 checks`
    (targeted `python tools/verify.py --only "test_exec|test_tatum_embed"`).
  - Green: `src/exec.c` only (no header, CLI, diagnostic, result-code or `tatum_embed.c`
    change): `StepMode.lock`, `lock_opcode_allowed`/`lock_0f_allowed` predicates checked after
    the opcode byte (and `0F` second byte), `F0` parsed in both prefix loops, memory-destination
    `rm.mod != 3` checks in the lockable arms (`00..3D` ALU, `08/09/20/21/30/31`, group-1
    `80/81/83` excluding `/7`, `86/87`, `F6/F7` only `/2../3`, `FE/FF`, `0F AB/B3/BB`,
    `0F BA /5../7`, `0F C0/C1`, `0F B0/B1`, `0F C7 /1`), and the `0F C7` arm with
    ModRM-first form selection, per-form `GATE_FEAT` (`cx8`/`cx16`/`rdrand`/`rdseed`),
    `CMPXCHG8B`/`CMPXCHG16B` (segmented 16-bit 16-byte split with offset wrap) and the
    deterministic `RDRAND`/`RDSEED` mix. No `tools/insns.dat`, `tools/cpus.dat` or
    `src/lang_asm_names.c` change.
  - Green result: `test_exec` 4477 checks, `test_tatum_embed` 1337 checks, both pass.
  - Test expectation fixes during green: locked vs unlocked `IP` differs by the 1-byte prefix
    so `phase8_lock_pair` compares registers/flags/counters/write log/memory but not `IP`;
    `CMPXCHG8B` writes `ECX:EBX` with `EBX` at the lower address (low dword = replacement
    low); `RDRAND`/`RDSEED` are 3-byte instructions (`IP = 0x103`, 64-bit `0x104`) and the
    second `RDRAND` at `0x103` with `insn_count = cycle_count = 1` yields `0xC7BEA3A1`;
    public `tatum_embed_cpu_reg_set` masks to the mode width (16-bit fixtures use 16-bit
    halves, zero upper halves for `CMPXCHG8B`); the public write callback only reports bytes
    whose value changed (16-bit `lock xadd` `{5,0}` -> `{8,0}` emits one callback).
  - `0F C7` missing ModRM is `EXEC_ERR_TRUNCATED` on every profile; `/reg` outside `{1,6,7}`
    (including `REX.R`) is `EXEC_ERR_UNSUPPORTED` before the gate; gate precedes
    SIB/displacement decode (deviation from the Phase 6/7 gate-before-ModRM precedence is the
    planned ADR-0290 D4.2 rule).
  - Phase 8 cases live inside the existing `test_exec` / `test_tatum_embed` CTest entries; no
    new CTest case IDs (`tests/unit/CMakeLists.txt` untouched).
