---
card_id: TC-480
title: Headless C11 embedding API Phase 5 (real-mode arithmetic, rotates, string/REP and loop completion with #DE delivery)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0287]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-480 Headless C11 Embedding API Phase 5 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–4 (`TC-475` / `TC-477` / `TC-478` /
`TC-479`):

1. execute the remaining 8086-baseline arithmetic/flags/conversion instructions
   (`ADC`/`SBB`, `XCHG`, one-operand `MUL`/`IMUL`/`DIV`/`IDIV`, `CBW`/`CWD`/`CWDE`/`CDQ`/
   `CDQE`/`CQO`, `CLC`/`STC`/`CMC`), including `#DE` delivery for `DIV`/`IDIV` faults;
2. execute rotates (`ROL`/`ROR`/`RCL`/`RCR`);
3. execute string instructions (`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`) with `REP`/`REPE`/`REPNE`
   and `CLD`/`STD`, including a 4,096-byte single-instruction write-log bound so a classic
   `rep stosw` VGA text clear fits;
4. execute loop/control instructions (`LOOP`/`LOOPE`/`LOOPNE`, `JCXZ`/`JECXZ`/`JRCXZ`,
   `RET imm16`);
5. observe an undelivered `#DE` in flat/32/64-bit modes through the new
   `TATUM_EMBED_EXEC_DIVIDE = 9`, and in segmented 16-bit mode through vector-0 IVT delivery
   returning the existing `TATUM_EMBED_EXEC_FAULT = 8`.

Existing Phase 1–4 behavior (assembly, disassembly, anatomy, CPU gating/`CPUID`, segmented
translation/A20, port hooks, traps/IRQ, counters, snapshot, ALU/flag/segment/`#UD` delivery),
`tatum`/`tatum-dbg` CLIs, emitted bytes, Goldens and `TatumOptions` ABI stay unchanged when the
new opcodes and `#DE` path are not exercised. FS/GS, `MOVZX`/`MOVSX`, two-/three-operand
`IMUL`, `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT`, far control transfer, `INS`/`OUTS`, `LOCK`,
`67` address-size override and protected mode are **out of scope** (ADR-0287 D1).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1–§2.7, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0287` (`Proposed` 2026-12-29; this card `Draft`; implementation waits for
  `Accepted` + `Confirmed`).
- Prior ADRs: `ADR-0286` §5 review triggers, `ADR-0285` D3/D4, `ADR-0284` D3/D5,
  `ADR-0281` D1/D5/D6, `ADR-0112`.
- Consumer evidence: `tatum-playground/docs/plan/roadmap.md` M3 exit criteria (real-mode PIT
  IRQ0 + keyboard IRQ1 + VGA system example), `tatum-playground/apps/web/src/examples.ts`
  (built-in examples), `tatum-playground/packages/wasm-bridge/src/mock/asm.ts` (mock assembler
  supports `adc`/`sbb`/`rol`/`ror`/`imul`).

## Change Level and Rationale

`L2`: an appended public result code (`TATUM_EMBED_EXEC_DIVIDE = 9`), new whitelist opcodes and
execution semantics in the interpreter, `#DE` fault delivery, and an internal `ExecCpu` size
change (`EXEC_STEP_WRITE_CAP` 256 -> 4096). Not `L3`: no charter Non-goal, invariant or
`AGENTS.md` red-line change; no third-party dependency; no CLI contract change; no public
struct or callback signature change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0287` D1–D7.

1. **Change points and files**

   Slice A — arithmetic/flags/conversion + `#DE`:
   - `src/exec.c`: extend `add_flags`/`sub_flags` with carry-in variants; add `ADC`/`SBB`
     (`10`–`15`, `18`–`1D`, group-1 `/2` `/3`), `XCHG` (`86`/`87`, `90+r` with `REX.B`),
     `MUL`/`IMUL`/`DIV`/`IDIV` (`F6`/`F7` `/4..7`), `98`/`99` (`CBW`/`CWD`/`CWDE`/`CDQ`/
     `CDQE`/`CQO`), `CLC`/`STC`/`CMC` (`F8`/`F9`/`F5`); add portable 128-by-64 division helper
     and generalized `raise_fault` (vector 6 `#UD` / vector 0 `#DE`); `#DE` check after operand
     read errors; `exec_result_message(EXEC_ERR_DIVIDE)`.
   - `src/exec.h`: append `EXEC_ERR_DIVIDE = 9`; update `exec_step` comment (`EXEC_ERR_FAULT`
     covers delivered `#UD`/`#DE`); no public struct change beyond the internal `ExecCpu`
     `step_writes` capacity.
   - `include/tatum/tatum_embed.h`: append `#define TATUM_EMBED_EXEC_DIVIDE 9`; update
     `tatum_embed_cpu_step` comment.
   - `src/tatum_embed.c`: `EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_DIVIDE == EXEC_ERR_DIVIDE);`.

   Slice B — rotates:
   - `src/exec.c`: add a rotate helper and `/0..3` handling on `C0`/`C1`, `D0`/`D1`, `D2`/`D3`;
     keep `/6` unsupported; no header change.

   Slice C — string/REP/direction flag:
   - `src/exec.c`: add `F2`/`F3` prefix recording in 16-bit and 32/64-bit prefix loops
     (16-bit also keeps segmented-only segment overrides); add `CLD`/`STD` (`FC`/`FD`) and
     string arms (`A4`–`A7`, `AA`–`AF`) with `DF` direction, source `DS`/override and `ES`
     destination, `REP`/`REPE`/`REPNE` loop, bounds/rollback and counter update; reject `REP`
     on non-string opcodes; add `StepMode.rep`.
   - `src/exec.h`: raise `EXEC_STEP_WRITE_CAP` from 256 to 4096; update comments.
   - `docs/design-execution-engine.md`: document the 4,096-byte bound and REP semantics.

   Slice D — loops/control:
   - `src/exec.c`: add `E0`–`E3` (`LOOPNE`/`LOOPE`/`LOOP`/`JCXZ`-`JRCXZ`) and `C2`
     (`RET imm16`); no header change.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: Slice A arithmetic/flags/XCHG/MUL/IMUL/DIV/IDIV/`#DE`/`98`/
     `99`/`CLC`/`STC`/`CMC`; Slice B rotates; Slice C string/REP/DF/prefix/rollback/capacity;
     Slice D loops/`RET imm16`; `#DE` delivery frame vector 0/flat/32/64-bit
     `EXEC_ERR_DIVIDE`/bounds rollback/counters/trap hook not consulted; update existing
     write-log capacity tests from 256 to 4096.
   - `tests/unit/test_tatum_embed.c`: public `TATUM_EMBED_EXEC_DIVIDE == 9`, message text,
     delivered `#DE` returns `TATUM_EMBED_EXEC_FAULT` with write callbacks, REP string program
     through the public handle, state snapshot/counters.
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `exec_step_core` switch and use `op_get`/`op_set`/`rm_get`/`rm_put`, `fetch_le`,
     `decode_modrm`, `stack_get`/`stack_put`, `add_flags`/`sub_flags`/`logic_flags`,
     `ivt_deliver`, `mem_get`/`mem_put`/`mem_get_seg`/`mem_put_seg`, `commit_step_writes`; no
     new module, no new public fields, no new callbacks.
   - Flags: `add_flags_carry`/`sub_flags_carry` for `ADC`/`SBB`; separate rotate helper for
     `ROL`/`ROR`/`RCL`/`RCR` (CF/OF only; `SF`/`ZF`/`AF`/`PF` unchanged); `MUL`/`IMUL` set
     `CF`/`OF` only; `DIV`/`IDIV` leave flags unchanged; undefined flags stay unchanged per
     the engine convention.
   - Division: 64-bit `DIV`/`IDIV` uses a portable 128-by-64 helper built from 64-bit halves
     (no `__int128`); quotient overflow/divisor zero raises `#DE`; memory operand bounds and
     truncation errors take precedence over `#DE`.
   - String/REP: one string helper parameterized by kind/width; address size follows the mode
     (`SI`/`ESI`/`RSI`, `DI`/`EDI`/`RDI`, `CX`/`ECX`/`RCX`), `DF` selects increment/decrement,
     source `DS` (override in segmented 16-bit), destination `ES`; `F3`/`F2` recorded by the
     prefix loop and valid only on string opcodes; `REP` is one instruction for counters with
     data bytes accumulated per iteration.
   - `#DE` delivery: generalize `raise_ud` into `raise_fault(c, vector, fault_ip, &new_ip,
     flat_result)`; segmented 16-bit delivers vector 0 (`EXEC_ERR_FAULT`, commit frame writes,
     no counters, no trap hook); flat/32/64 returns `EXEC_ERR_DIVIDE` with zero state change;
     bounds/capacity failure returns `EXEC_ERR_MEM_RANGE` with rollback.

3. **Compatibility and impact**
   - Phase 1–4 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
     `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` bytes, Goldens and CLI contracts
     stay unchanged; no diagnostic codes change.
   - Behavior changes: the new opcodes become executable (previously `EXEC_ERR_UNSUPPORTED`,
     also under `tatum-dbg` `T`/`G` where they printed `DB012`); flat/32/64-bit `#DE` returns
     the new `EXEC_ERR_DIVIDE`; segmented 16-bit `#DE` delivers vector 0 and returns
     `EXEC_ERR_FAULT`; `F2`/`F3` prefixes are accepted only on string opcodes; the write-log
     capacity threshold moves from 256 to 4,096 bytes.
   - `include/tatum/tatum_embed.h` only appends `TATUM_EMBED_EXEC_DIVIDE 9`; `ExecCpu` layout
     is internal and `TatumEmbedCpu` stays opaque; `TatumEmbedCpuState` is unchanged;
     `ExecResult` appends one value.
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes
     (via `tools/gen_ai_index.py`).
   - Controlled docs bumped once each in the implementation round (see Documents to Sync).

4. **Rejected alternatives and why**
   - Include FS/GS now: changes `ExecCpu.seg[4]`/`TatumEmbedCpuState.seg[4]` and the register
     index space (public snapshot ABI); 8086 real-mode demos use ES/CS/SS/DS only (A1).
   - Deliver `#DE` via a new host trap kind: `#UD` established the result-code contract with no
     trap hook; a trap kind needs skip-length logic and a new callback contract (A2).
   - Reuse `EXEC_ERR_FAULT` for flat/32/64-bit `#DE`: that code means delivered/committed;
     flat `#DE` must be distinguishable and leave state unchanged (A3).
   - Keep the 256-byte write cap and reject larger `REP` strings: an 80×25 VGA clear writes
     4,000 bytes and would fail (A4).
   - Include `MOVZX`/`MOVSX`, two-/three-operand `IMUL`, `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT`:
     186/386+ forms not needed by the 8086 demo and need profile gates or new `CpuDef` keys
     (A5).
   - Keep 16-bit prefix parsing free of `F2`/`F3`: real-mode demos use `rep stosw`/`rep movsw`
     (A7).
   - Use `__int128` for 64-bit division: MSVC lacks it (A8).
   - Reuse the shift core for rotates: flag sets and through-CF modulo differ (A9).
   - Count each `REP` iteration as an instruction: `insn_count` counts instructions; data
     bytes already enter `cycle_count` (A10).

5. **Verification method**
   - **Slice A**: SDM Vol.2 semantics + NASM 3.02 encodings: `stc; adc eax, 0` → EAX = 1,
     CF=0; `adc byte [bx], 5` (`80 17 05`); `sbb ax, cx` (`19 C8`); `xchg ax, bx` (`93`),
     `xchg byte [bx], al` (`86 07`), `xchg rax, rcx` (`48 91`), `xchg r8d, eax` (`41 90`);
     `mul bl` (`F6 E3`), `imul bx` (`F7 EB`), `div bx` (`F7 F3`), `idiv byte [bx]` (`F6 3F`);
     `cbw`/`cwd` (`98`/`99`), `cwde`/`cdq` (`98`/`99` 32-bit), `cdqe`/`cqo` (`48 98`/`48 99`);
     `clc`/`stc`/`cmc` (`F8`/`F9`/`F5`); divide-by-zero and quotient-overflow `#DE`; 64-bit
     `DIV`/`IDIV` cases; `#DE` delivery vector 0 frame/faulting IP/IF/TF cleared/flat and
     32/64-bit `EXEC_ERR_DIVIDE`/bounds rollback/counters unchanged/trap hook not consulted.
   - **Slice B**: SDM `ROL`/`ROR`/`RCL`/`RCR` pages + NASM (`D0 C0`, `D3 CB`, `C0 17 03`,
     `66 D1 D8`, `48 D1 C0`, `48 D3 D8`): masked count 0 no-op; count 1 OF rules; count > 1 OF
     unchanged; `SF`/`ZF`/`AF`/`PF` unchanged; `RCL`/`RCR` through `CF` and modulo
     `(size + 1)`; `/6` remains unsupported.
   - **Slice C**: SDM string pages + NASM (`A4`, `F3 A5`, `F3 A6`, `F2 AE`, `AB`, `AC`,
     `F3 AB`, `48 A5`, `F3 48 A5`, `F3 48 A7`, `F2 48 AF`, `F3 48 AB`): byte/word/dword/qword,
     `DF=0/1`, `REP`/`REPE`/`REPNE`, zero count, `CLD`/`STD` (`FC`/`FD`), source segment
     override and `ES` destination, 16-bit `F2`/`F3` parsing, prefix rejection on non-string
     opcodes, bounds/capacity rollback, cycle/data-byte counts; 4,096-byte VGA clear
     (`rep stosw` with 2,000 words) succeeds and 4,097+ bytes fail with rollback.
   - **Slice D**: SDM `LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`RET` pages + NASM (`E2 FE`, `E1 FE`,
     `E0 FE`, `E3 FE`, `C2 04 00`, `C2 08 00`): counter widths 16/32/64, branch/no-branch,
     flags unchanged, 16-bit IP wrap, `RET imm16` stack adjustment.
   - **Commands**: targeted `python tools/verify.py --only "test_exec|test_tatum_embed"`;
     full T3 `python tools/verify.py` (Debug + Release CTest, matrix rows "编码器/词法/解析器/
     执行器核心代码" and "新增/修改 CTest 用例"); `python tools/gen_test_docs.py --check`;
     `python tools/check_arch_docs.py`; `python tools/format.py --check`;
     `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Slice B: `src/exec.c`
- Slice C: `src/exec.h`, `src/exec.c`
- Slice D: `src/exec.c`
- Tests: `tests/unit/test_exec.c`, `tests/unit/test_tatum_embed.c`,
  `tests/unit/CMakeLists.txt` (only if needed), `tests/test-cases.cmake`,
  `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-execution-engine.md`, `docs/high-level-design.md` (and their
  `docs/zh-Hans/` mirrors or `tests/zh_hans_mirror_baseline.txt`),
  `docs/adr/0287-headless-c11-embedding-api-phase5.md` (status promotion only),
  `docs/adr/README.md` (ADR-0287 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-480-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0287` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- FS/GS segment registers; `MOVZX`/`MOVSX`; two-/three-operand `IMUL`; `PUSHA`/`POPA`;
  `LAHF`/`SAHF`; `XLAT`; far `CALL`/`JMP`/`RETF`; `INS`/`OUTS`; `LOCK`; `67` address-size
  override; `#BP`/`#GP`/other fault delivery; `#DE` trap hook; protected-mode
  descriptors/IDT/paging; NMI; `SYSENTER`/`SYSEXIT`/`IRETD`; `SYSCALL` hardware side effects;
  triple-fault/reset modeling; `POP SS`/`MOV SS` interrupt shadow; virtual
  `%include`/`incbin` file callbacks; `TATUM_EMBED_TRAP_*` changes; memory snapshot changes;
  `include/tatum/tatum.h` changes; new CLI options; new diagnostic codes; Emscripten/JS/GUI
  dependencies in `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A arithmetic/`#DE`, Slice B
  rotates, Slice C string/REP, Slice D loops/`RET`), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check
  counts in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page/table or
  NASM encoding + hand derivation.
- Failure paths: truncated immediates/ModRM; invalid reg field (`C0`/`C1`/`D0`–`D3` `/6`
  stays unsupported); `REP` on non-string opcode; `F0`/`67` prefixes; zero divisor and
  quotient overflow `#DE`; memory operand bounds before `#DE`; `#DE` stack/IVT bounds
  rollback; write-log capacity guard at 4,096 bytes and rollback; re-entry from callbacks.

## Acceptance

- [x] `ADR-0287` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-5 paths verified; existing capacity tests
      updated to the new 4,096-byte bound
- [x] Controlled docs bumped once each (`design-execution-engine.md` §2.8/§4/§6.6/§7/§9/§10,
      `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-480`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.13 -> 0.14): §2.8 Phase 5 semantics, §4
      `ADC`/`SBB` and rotate flags, §6 whitelist rows + §6.6 Phase 5, §7 `EXEC_ERR_DIVIDE`,
      §9 verification row, §10 phased plan item and "Not planned" renumber
- [x] `docs/high-level-design.md` (`+0.1`, 0.70 -> 0.71): `tatum_embed` Phase 5 surface and
      result code
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0287-*.md` + `docs/adr/README.md` (promotion round only)
- [x] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md`,
      `docs/zh-Hans/high-level-design.md`)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0287` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: four slices (A arithmetic/flags/conversion + `#DE`; B
  rotates; C string/REP/DF + 4,096-byte write cap; D loops/`RET imm16`); `EXEC_ERR_DIVIDE = 9`
  / `TATUM_EMBED_EXEC_DIVIDE = 9` for undelivered `#DE`; segmented 16-bit `#DE` delivers
  vector 0 and returns `EXEC_ERR_FAULT`; FS/GS, `MOVZX`/`MOVSX`, two-/three-operand `IMUL`,
  `PUSHA`/`POPA`, `LAHF`/`SAHF`, `XLAT`, far control transfer, `INS`/`OUTS`, `LOCK`, `67` and
  protected mode deferred (ADR-0287 D1/§5).
- 2026-12-29 confirmation round: owner accepted `ADR-0287` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`) via "提交 确认"; implementation may start.
- 2026-12-29 implementation round (TDD red -> green per slice, `python tools/verify.py --only
  "test_exec|test_tatum_embed"`):
  - Slice A red: `test_exec` / `test_tatum_embed` build failed because `EXEC_ERR_DIVIDE` /
    `TATUM_EMBED_EXEC_DIVIDE` were undeclared; green after implementing carry-in flags,
    `ADC`/`SBB`/`XCHG`, `MUL`/`IMUL`/`DIV`/`IDIV` + portable 128-bit helpers, generalized
    `raise_fault`, `98`/`99`, `CLC`/`STC`/`CMC`.
  - Slice B red: `test_exec` 38 of 1777 checks failed; green after the rotate helper and
    `/0..3` handling.
  - Slice C red: `test_exec` 199 of 1777 and `test_tatum_embed` 13 of 760 checks failed; green
    after `F2`/`F3` prefix parsing, string helper with `REP`, `CLD`/`STD`, and
    `EXEC_STEP_WRITE_CAP = 4096`.
  - Slice D red: `test_exec` 60 of 1869 checks failed; green after `E0`–`E3` and `C2`.
  - Deviations: (1) no pre-existing 256-byte capacity test existed, so the 4,096 bound is
    pinned by the new Slice C tests instead of updating an old test; (2) existing Phase 4
    rejection tests for rotates `/0..3`, group-1 `/2` `/3` and `F6/F7 /4..7` were converted to
    positive Phase 5 coverage, while `REX.R` and `/6` negatives remain; (3) `98`/`99` follow
    `md.width` so `66` selects the 16-bit form; (4) `90+r` uses `md.rex_b` and `48 90` stays
    `NOP`; (5) NASM confirmed `15`/`1D` accumulator-immediate encodings were tested with
    `adc eax, 0x12345678` (`15 78 56 34 12`) because NASM shortens some immediates to `83`.
