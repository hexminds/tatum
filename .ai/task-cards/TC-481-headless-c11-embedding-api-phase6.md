---
card_id: TC-481
title: Headless C11 embedding API Phase 6 (8086 baseline extras, 186/386 integer forms and per-instruction CPU profile gating)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0288]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-481 Headless C11 Embedding API Phase 6 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–5 (`TC-475` / `TC-477` / `TC-478` /
`TC-479` / `TC-480`):

1. execute the remaining 8086-baseline instructions `LAHF`/`SAHF` and `XLAT`/`XLATB` in all
   modes with no extra profile requirement;
2. execute the 80186/386 integer forms `PUSHA`/`POPA` (`60`/`61`, 16/32-bit only), `PUSH imm`
   (`68`/`6A`), `ENTER`/`LEAVE` (`C8`/`C9`), two-/three-operand `IMUL` (`0F AF`, `69`, `6B`)
   and `MOVZX`/`MOVSX` (`0F B6/B7/BE/BF`);
3. observe per-instruction CPU profile gating: on a profile lacking the required key the step
   raises `#UD` (flat `EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD`; segmented 16-bit vector-6 IVT
   delivery returning `EXEC_ERR_FAULT` / `TATUM_EMBED_EXEC_FAULT`), using the same fault path
   as Phases 4–5, with `i80186` required for the 186 forms and `i386` for the 386 forms;
4. keep `CPUID`'s `i486` gate and all Phase 1–5 behavior byte-identical when the new opcodes
   are not exercised.

Existing Phase 1–5 behavior, `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs,
emitted bytes, Goldens, `TatumOptions` and the `TatumEmbedCpuState` layout stay unchanged.
`FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `LOCK`, `67` address-size override, BCD
adjust, `SALC`, `BOUND`, `LES`/`LDS`, `SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/
`CMPXCHG`/`BSWAP` and protected mode are **out of scope** (ADR-0288 D1).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1.1, §2.8, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0288` (`Proposed` 2026-12-29; this card `Draft`; implementation waits for
  `Accepted` + `Confirmed`).
- Prior ADRs: `ADR-0287` §5 review triggers, D1/D5; `ADR-0286` D4; `ADR-0284` D3; `ADR-0281`
  D1/D5/D6; `ADR-0112`.
- Assembly-time gating keys mirrored by D4: `tools/insns.dat:2144-2167,2384-2389,2518,2525,
  2579-2596,2776-2777,2804-2805`; CPU keys `tools/cpus.dat:50-53,93`.
- Consumer evidence: `tatum-playground/docs/plan/roadmap.md` M3 exit criteria (real-mode PIT
  IRQ0 + keyboard IRQ1 + VGA system example), `tatum-playground/apps/web/src/examples.ts`
  (built-in examples), `tatum-playground` CPU profile selector (8086 / 386 / Pentium / Core 2 /
  x86-64 / AVX2 / APX).

## Change Level and Rationale

`L2`: new whitelist opcodes and execution semantics in the interpreter, plus a per-instruction
CPU profile gate that changes observable behavior for profiles lacking the `i80186`/`i386`
keys (previously `EXEC_ERR_UNSUPPORTED`, now `#UD`/execution). Not `L3`: no charter Non-goal,
invariant or `AGENTS.md` red-line change; no third-party dependency; no CLI, public struct,
result-code or callback change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0288` D1–D5.

1. **Change points and files**

   Slice A — 8086 baseline extras:
   - `src/exec.c`: add arms for `9F` (`LAHF`), `9E` (`SAHF`) and `D7` (`XLAT`/`XLATB`) using
     `bit`/`set_flag`, `reg_get`/`reg_set` (8-bit `AH` via `op_get`/`op_set` or `reg8_*`), and
     `mem_get_seg`/`mem_get` with the mode address width and `md.seg_override`.

   Slice B — 186/386 forms:
   - `src/exec.c`: add arms for `60`/`61` (`PUSHA`/`POPA`, 16/32-bit only), `68`/`6A`
     (`PUSH imm`), `C8` (`ENTER`), `C9` (`LEAVE`), `69`/`6B` (`IMUL r, r/m, imm`); add
     `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF` sub-arms inside the `0F` arm and narrow the
     16-bit rejection so they decode in 16-bit mode.

   Slice C — per-instruction profile gating:
   - `src/exec.c`: add a `gate_feat(bit)` macro next to `NEED`/`FETCH8`/`DECODE_RM` that calls
     `raise_ud(c, snap_ip, &new_ip)` and sets `ip = new_ip` on `EXEC_ERR_FAULT`; place
     `gate_feat(CPU_FEAT_I80186)` on `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9` and
     `gate_feat(CPU_FEAT_I386)` on `0F AF`/`B6`/`B7`/`BE`/`BF`, after the opcode byte(s) are
     fetched and before `DECODE_RM`; replace the inline `CPUID` `i486` check with
     `gate_feat(CPU_FEAT_I486)`.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: Slice A `LAHF`/`SAHF` bit mapping and unaffected flags, `XLAT`
     16/32/64, segment override, bounds; Slice B `PUSHA`/`POPA` order/original SP/wrap/`66`/
     64-bit rejection, `PUSH imm` imm8/imm16/imm32 sign-extension and `66`/64-bit slots,
     `ENTER` levels 0/1/2/31 with allocation and bounds rollback, `LEAVE`, two-/three-operand
     `IMUL` widths/flags/negative operands, `MOVZX`/`MOVSX` widths/byte-register bank/`REX.W`/
     `66`; Slice C gating on `8086`/`i80186`/`386` profiles for every new form, segmented
     vector-6 delivery, flat `EXEC_ERR_UD`, zero state change, truncation/bounds precedence,
     `CPUID` gate unchanged.
   - `tests/unit/test_tatum_embed.c`: public step with `cpu_profile` `"8086"`/`"i80186"`/
     `"386"` (execute vs `TATUM_EMBED_EXEC_UD`/`TATUM_EMBED_EXEC_FAULT`), counters, snapshot
     unchanged, write callbacks for `PUSHA`/`POPA`/`ENTER`.
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `exec_step_core` switch and use `op_get`/`op_set`/`rm_get`/`rm_put`, `reg_get`/`reg_set`,
     `fetch_le`, `decode_modrm`, `stack_get`/`stack_put`, `mem_get`/`mem_get_seg`,
     `width_mask`/`sign_extend`, `mul_s64`, `bit`/`set_flag`, `raise_ud`; no new module, no new
     public field, no new callback, no new result code.
   - Flags: `LAHF`/`SAHF` map only `SF`/`ZF`/`AF`/`PF`/`CF` (LAHF writes the fixed pattern
     `SF:ZF:0:AF:0:PF:1:CF` into `AH`; SAHF leaves `OF`/`TF`/`IF`/`DF` untouched); `XLAT`,
     `PUSHA`/`POPA`, `PUSH imm`, `ENTER`/`LEAVE` and `MOVZX`/`MOVSX` leave all flags unchanged;
     two-/three-operand `IMUL` sets only `CF`/`OF` (`1` when the product does not fit signed in
     `md.width`) and leaves `SF`/`ZF`/`AF`/`PF` unchanged.
   - Stack convention: `PUSHA`/`POPA`/`PUSH imm`/`ENTER`/`LEAVE` use `md.width` for operands
     and `md.stack_w` for stack slots, and the existing `sp_w = md.bits == 16 ? 2 : 8`
     stack-pointer width (16-bit `SP` wraps); `ENTER` pushes through `stack_put` and reads
     nested frames through the `SS`-relative stack helper, worst case 256 bytes.
   - Profile gate: `gate_feat(bit)` runs right after the opcode (and the `0F` second byte) is
     fetched, before ModRM/immediate fetch and before any operand memory access; it reuses
     `raise_ud` so segmented 16-bit mode delivers vector 6 and returns `EXEC_ERR_FAULT`, flat
     and 32/64-bit modes return `EXEC_ERR_UD`, and bounds failures during delivery return
     `EXEC_ERR_MEM_RANGE` with rollback. `profile == NULL` and `"all"` execute every new form.
     The mode-baseline gate at the top of `exec_step_core` is unchanged.

3. **Compatibility and impact**
   - Phase 1–5 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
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
   - Treat 186/386 forms as baseline in every mode: contradicts `ADR-0284` D3 and the
     playground's CPU profile selector; a 16-bit run on an `8086` profile must raise `#UD`,
     mirroring `tools/insns.dat` (A1).
   - Add new `CpuDef` keys instead of reusing `i80186`/`i386`: existing keys already model the
     generations and are in the closure of newer profiles (A2).
   - Gate 186 forms on `i286`: `PUSHA`/`POPA`/`PUSH imm`/`ENTER`/`LEAVE`/`IMUL imm` exist on
     the 80186 (A3).
   - Implement only `ENTER` level 0: SDM defines levels 0..31 and the write log fits the worst
     case (256 bytes) (A4).
   - Include `SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`: not in the `ADR-0287` §5
     trigger list; keep the phase bounded (A5).
   - Add a `LAHF_LM` feature key: every x86-64 profile in `cpus.dat` has `LAHF`/`SAHF` (A6).
   - Decode `XLAT` through `decode_modrm`: `XLAT` has no ModRM byte (A7).
   - Deliver the gate through a new result code or trap kind: reuses the established `#UD`
     contract (A8).

5. **Verification method**
   - **Slice A**: SDM Vol.2 `LAHF`/`SAHF`/`XLAT` pages + NASM 3.02 (`9f` `lahf`, `9e` `sahf`,
     `d7` `xlatb`, `26 d7` `es xlatb`): `LAHF` pattern for each flag combination, `SAHF` loads
     only five flags, `XLAT` 16/32/64 with `BX`/`EBX`/`RBX` + `AL`, `AL` wrap in 16-bit,
     segmented `DS`/override, out-of-range `EXEC_ERR_MEM_RANGE`.
   - **Slice B**: SDM Vol.2 pages + NASM 3.02 (`60`/`61`, `66 60`/`66 61`, `6a 7f`,
     `68 34 12`, `68 78 56 34 12`, `c8 10 00 00`, `c8 10 00 02`, `c9`, `0f b6 c3`, `0f b7 c3`,
     `0f be c3`, `0f bf c3`, `0f b6 07`, `0f be 47 04`, `0f af c3`, `6b c3 03`, `69 c3 34 12`,
     `69 c3 78 56 34 12`, `48 0f b6 c3`, `0f b6 c3`, `48 0f b7 c3`, `48 0f be c3`, `48 0f bf c3`,
     `41 0f b6 c0`, `49 0f b6 c0`, `41 0f be c0`, `48 0f af c3`, `0f af c3`, `48 6b c3 03`,
     `48 69 c3 78 56 34 12`, `69 03 78 56 34 12`; NASM rejects `pusha` in `bits 64`): stack
     order and original `SP`, 16-bit wrap, `66` widths, `ENTER` level 0/1/2/31, `LEAVE`,
     `IMUL` truncation/non-truncation flags, `MOVZX`/`MOVSX` sign/zero extension and byte
     register bank.
   - **Slice C**: gating on `8086`/`i80186`/`i286`/`386` profiles for each form; segmented
     16-bit `#UD` delivery (vector 6 frame, `EXEC_ERR_FAULT`, counters unchanged, trap hook not
     consulted); flat `EXEC_ERR_UD` with zero state change; truncation/bounds precedence;
     `CPUID` `i486` gate unchanged; `profile == NULL`/`"all"` executes all forms.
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
  `docs/adr/0288-headless-c11-embedding-api-phase6.md` (status promotion only),
  `docs/adr/README.md` (ADR-0288 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-481-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0288` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- `FS`/`GS`; far `CALL`/`JMP`/`RETF`; `INS`/`OUTS`; `LOCK`; `67` address-size override; BCD
  adjust (`AAA`/`AAS`/`AAM`/`AAD`/`DAA`/`DAS`); `SALC`; `BOUND`; `LES`/`LDS`; `SETcc`/`CMOVcc`/
  `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG`/`BSWAP`; protected mode; `#BP`/`#GP`/other
  fault delivery; `#UD` trap hook; `PUSHA`/`POPA` in 64-bit mode; `ENTER` nesting beyond SDM
  levels 0..31; virtual `%include`/`incbin` file callbacks; `TATUM_EMBED_TRAP_*` changes;
  memory snapshot changes; `include/tatum/tatum.h` changes; new CLI options; new diagnostic
  codes; new result codes; Emscripten/JS/GUI dependencies in `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A `LAHF`/`SAHF`/`XLAT`, Slice B
  `PUSHA`/`POPA`/`PUSH imm`/`ENTER`/`LEAVE`/`IMUL`/`MOVZX`/`MOVSX`, Slice C gating), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check
  counts in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page or NASM
  encoding + hand derivation.
- Failure paths: truncated opcode/ModRM/immediate; `XLAT` memory bounds; `PUSHA`/`POPA`/
  `ENTER`/`PUSH imm` stack bounds and write-log rollback; 64-bit `60`/`61`; gated forms on
  `8086`/`i80186` profiles with truncation/bounds precedence; segmented `#UD` delivery bounds
  rollback; re-entry from callbacks.

## Acceptance

- [x] `ADR-0288` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-6 paths verified
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.1/§2.9/§4/§6.7/§9/§10,
      `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-481`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9) — implementation commit pending
      owner authorization

## Documents to Sync

- [ ] `docs/design-execution-engine.md` (`+0.1`, 0.14 -> 0.15): §1.1 Phase 6 paragraph, §2.9
      Phase 6 semantics, §4 `LAHF`/`SAHF` and two-/three-operand `IMUL` flags, §6 whitelist
      rows + §6.7 Phase 6, §9 verification row, §10 phased plan item and "Not planned" renumber
- [ ] `docs/high-level-design.md` (`+0.1`, 0.71 -> 0.72): `tatum_embed` Phase 6 surface
- [ ] `docs/test-cases.md` (regenerated only)
- [ ] `docs/adr/0288-*.md` + `docs/adr/README.md` (promotion round only)
- [ ] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md`,
      `docs/zh-Hans/high-level-design.md`)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0288` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: three slices (A 8086 baseline extras `LAHF`/`SAHF`/`XLAT`;
  B 186/386 forms `PUSHA`/`POPA`, `PUSH imm`, `ENTER`/`LEAVE`, two-/three-operand `IMUL`,
  `MOVZX`/`MOVSX`; C per-instruction CPU profile gate `gate_feat` with `i80186`/`i386` keys and
  `CPUID` `i486` folded onto it); `FS`/`GS`, far control transfer, `INS`/`OUTS`, `LOCK`, `67`,
  BCD adjust and later ISA groups deferred (ADR-0288 D1/§5).
- 2026-12-29 confirmation round: owner accepted `ADR-0288` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`) via "确认"; implementation may start.
- 2026-12-29 implementation round (`src/exec.c`, `tests/unit/test_exec.c`,
  `tests/unit/test_tatum_embed.c`, `tests/test-cases.cmake`, `docs/test-cases.md`,
  `docs/design-execution-engine.md` 0.14 -> 0.15, `docs/high-level-design.md` 0.71 -> 0.72,
  both `docs/zh-Hans/` mirrors, `.ai` records):
  - Slice A red `32` of `1914` checks failed -> green after adding `9F`/`9E`/`D7` arms
    (`LAHF`/`SAHF`/`XLAT`; `LAHF` ignores `REX`).
  - Slice B red `177` checks failed -> green after adding `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9`
    arms, `0F AF`/`B6`/`B7`/`BE`/`BF` sub-arms, the `imul_prod` helper (`mul_s64` for 64-bit)
    and narrowing the 16-bit `0F` rejection.
  - Slice C red `54` checks failed -> green after adding the `GATE_FEAT` macro, gating
    `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9` on `CPU_FEAT_I80186` and
    `0F AF`/`B6`/`B7`/`BE`/`BF` on `CPU_FEAT_I386`, and folding `CPUID`'s `i486` check onto it.
  - Deviations: (1) `ENTER`/`LEAVE` frame width uses `md.stack_w` (8 in 64-bit mode) rather
    than `md.width` (which defaults to 4 without `REX.W`); the ADR D3 wording "frame width
    `md.stack_w`" already matches, and `PUSHA`/`POPA` use `md.width` only because they are
    16/32-bit-only; (2) the public `tatum_embed` write callback suppresses bytes whose value
    is unchanged, so the `PUSHA` callback count in the embed test is 9 rather than 16 (test
    expectation only, no code change); (3) Phase 6 cases were added to the existing
    `test_exec`/`test_tatum_embed` CTest entries (PURPOSE strings updated) rather than as new
    CTest cases, so no new `tests/test-cases.cmake` entries were added; (4) `docs/zh-Hans/
    high-level-design.md` has no build-layers bullet to mirror, only the embed bullet was
    synced.
  - Verification: targeted `python tools/verify.py --only "test_exec|test_tatum_embed"` green
    (`test_exec` 2261 checks passed, `test_tatum_embed` 896 checks passed);
    `python tools/gen_test_docs.py --check` OK;
    `python tools/verify.py --docs-only` failed=0; full `python tools/verify.py --force`
    (gates + Debug/Release build + CTest) recorded in `SESSION-20261229-19.md`.
