---
card_id: TC-479
title: Headless C11 embedding API Phase 4 (real-mode #UD delivery, flag/segment instructions and integer ALU completion)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0286]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-479 Headless C11 Embedding API Phase 4 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–3 (`TC-475` / `TC-477` / `TC-478`):

1. execute the integer ALU instructions teaching programs use (`AND`, `OR`, `XOR`, `TEST`,
   `NOT`, `NEG`, `SHL`, `SHR`, `SAR`, `LEA`, and group-1 `80`/`81`/`83` immediates for
   `ADD`/`SUB`/`CMP`/`AND`/`OR`/`XOR`), so the playground's built-in examples run on the real
   WASM engine;
2. execute flag-stack and segment-register instructions needed by real-mode handlers
   (`PUSHF`/`POPF`, `INTO`, `MOV r/m16, Sreg`, `MOV Sreg, r/m16`, `PUSH`/`POP` for
   ES/CS/SS/DS);
3. catch a profile-gated `#UD` through the real-mode IVT in segmented 16-bit mode: vector 6
   frame delivery returning the new `TATUM_EMBED_EXEC_FAULT = 8` (with the faulting `IP`
   pushed, write callbacks delivered and counters unchanged).

Existing Phase 1–3 behavior (assembly, disassembly, anatomy, CPU gating/`CPUID`, segmented
translation/A20, port hooks, traps/IRQ, counters, snapshot), `tatum`/`tatum-dbg` CLIs, emitted
bytes, Goldens and `TatumOptions` ABI stay unchanged when the new opcodes and delivery path are
not exercised. FS/GS segment registers, rotates/`MUL`/`DIV`/`#DE`, protected mode, virtual
`%include`/`incbin` callbacks and memory snapshots are **out of scope** (ADR-0286 D1).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1–§2.2, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0286` (`Accepted` 2026-12-29 by owner approval; this card `Confirmed` by the same
  owner confirmation).
- Prior ADRs: `ADR-0281` D1/D5/D6 and §5 review triggers (virtual file callback deferred),
  `ADR-0284` D3/D5 (`#UD` gating, segmented 16-bit), `ADR-0285` D2–D4 and §5 review triggers
  (`#UD` IVT delivery, `PUSHF`/`POPF`, `INTO`), `ADR-0112`.
- Consumer evidence: `tatum-playground/apps/web/src/examples.ts` (built-in examples use `xor`,
  `and`, `or`, `shl`, `shr`, `test`, `lea`, `add r, imm`, `cmp r, imm`), `tatum-playground/docs/
  plan/roadmap.md` M3 exit criteria (real-mode PIT IRQ0 + keyboard IRQ1 + VGA example).

## Change Level and Rationale

`L2`: an appended public result code (`TATUM_EMBED_EXEC_FAULT = 8`), new whitelist opcodes and
execution semantics in the interpreter, and an explicit amendment of
`docs/design-execution-engine.md` §1.2 non-goals and §10 plan. Not `L3`: no charter Non-goal,
invariant or `AGENTS.md` red-line change; no third-party dependency; no CLI contract change;
no public struct or callback signature change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0286` D1–D5.

1. **Change points and files**

   Slice A — integer ALU completion:
   - `src/exec.c`: whitelist arms for `AND` (`20`–`25`, `80 /4`, `81 /4`, `83 /4`), `OR`
     (`08`–`0D`, `80 /1`, `81 /1`, `83 /1`), `XOR` (`30`–`35`, `80 /6`, `81 /6`, `83 /6`),
     `TEST` (`84`/`85`, `A8`/`A9`, `F6 /0`/`/1`, `F7 /0`/`/1`), `NOT` (`F6 /2`, `F7 /2`),
     `NEG` (`F6 /3`, `F7 /3`), shifts (`C0`/`C1` `/4,/5,/7 ib`, `D0`/`D1` `/4,/5,/7`,
     `D2`/`D3` `/4,/5,/7`), `LEA` (`8D /r`, memory form only), and group-1 `/0` `ADD`, `/5`
     `SUB`, `/7` `CMP` on `80`/`81`/`83`.
   - `src/exec.c`: two static helpers — `logic_flags(c, result, w)` (CF=0, OF=0, SF/ZF/PF per
     result, AF unchanged) and `shift_flags`/shift core (count mask 5/6 bits, count 0 no-op,
     CF last bit out, OF only for count 1, SF/ZF/PF per result, AF unchanged); `NEG` uses
     `sub_flags(c, 0, src, -src, w)` plus CF = (src != 0).
   - `src/exec.h`: no change.

   Slice B — flag-stack, `INTO` and segment-register instructions:
   - `src/exec.c`: arms for `9C`/`9D` (`PUSHF`/`POPF` at `md.stack_w`), `CE` (`INTO`), `8C`
     (`MOV r/m16, Sreg`), `8E` (`MOV Sreg, r/m16`), `06`/`0E`/`16`/`1E` (`PUSH Sreg`),
     `07`/`17`/`1F` (`POP Sreg`). Factor the `CD`/`CC` host-override + IVT-delivery body into a
     shared `int_deliver` helper reused by `INT n`, `INT3` and `INTO` (vector 4, kind
     `EXEC_TRAP_INT`).
   - `src/exec.h`: no change.

   Slice C — real-mode `#UD` delivery:
   - `src/exec.h`: append `EXEC_ERR_FAULT = 8` to `ExecResult`; update the `exec_step` comment
     (failure leaves state unchanged **except** `EXEC_ERR_FAULT`).
   - `src/exec.c`: `raise_ud(c, fault_ip, &new_ip)` helper used at both `EXEC_ERR_UD` sites
     (mode-baseline gate `src/exec.c:983` and `CPUID` arm `src/exec.c:1395`); in segmented
     16-bit mode it calls `ivt_deliver(c, 6, fault_ip, &new_ip)` and sets `r = EXEC_ERR_FAULT`
     with `ip = new_ip`; a `done:` branch for `EXEC_ERR_FAULT` commits the write log
     (`commit_step_writes`) and clears step counters **without** incrementing `insn_count`/
     `cycle_count`; bounds failure returns `EXEC_ERR_MEM_RANGE` through the existing rollback;
     `exec_result_message(EXEC_ERR_FAULT)` returns the new text.
   - `include/tatum/tatum_embed.h`: append `#define TATUM_EMBED_EXEC_FAULT 8`; update the
     `tatum_embed_cpu_step` comment (the fault exception and its state changes).
   - `src/tatum_embed.c`: `EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_FAULT == EXEC_ERR_FAULT);`.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: logic/test/NOT/NEG flags and widths; shift count masking/CF/OF
     rules; `LEA` 16/32/64-bit effective addresses and register-form rejection; group-1
     immediates and rejected reg fields; `PUSHF`/`POPF` widths and flag round-trip; `INTO`
     not-taken/taken/trap-override/flat/64-bit; `8C`/`8E`/`PUSH`/`POP` segment forms and
     rejected reg fields; `#UD` delivery frame layout/order/flag clearing/faulting IP/IF=0/
     flat+32+64-bit unchanged/off-whitelist non-delivery/bounds rollback/trap callback not
     consulted/counters unchanged.
   - `tests/unit/test_tatum_embed.c`: public `TATUM_EMBED_EXEC_FAULT` code and message, write
     callbacks on delivery, reset preservation, existing example instruction sequences, flat
     16-bit `TATUM_EMBED_EXEC_UD` unchanged.
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `exec_step_core` switch and use `op_get`/`op_set`/`rm_get`/`rm_put`, `fetch_le`,
     `decode_modrm`, `stack_get`/`stack_put`, `add_flags`/`sub_flags`, `ivt_deliver` and
     `commit_step_writes`; no new module, no heap allocation, no new `ExecCpu` fields.
   - Flags: logic/test helper and shift helper; undefined flags (AF for logic/test, OF for shift
     counts != 1) stay unchanged; shift counts are masked to 5 bits (6 for 64-bit operands) and
     counts at or above the operand size follow the shift simulation (deterministic extension of
     SDM "undefined" cases).
   - Segment registers: map reg field 0=ES, 1=CS, 2=SS, 3=DS onto `ExecCpu.seg[4]` indices
     ES=2, CS=0, SS=3, DS=1; `8C`/`8E` force a 16-bit operand regardless of `66`/`REX.W`; `8E`
     with CS/FS/GS/reserved and `8C` with FS/GS/reserved return `EXEC_ERR_UNSUPPORTED`.
   - `PUSHF`/`POPF` and `PUSH`/`POP Sreg` reuse `md.stack_w` and the existing SP update pattern;
     `INTO` shares the `INT 4` delivery helper (trap kind `EXEC_TRAP_INT`, vector 4).
   - `#UD` delivery: one `raise_ud` helper at both profile-gate sites; only
     `segmented && bits == 16` delivers; pushed IP is the faulting instruction start
     (`snap_ip`); delivered faults commit frame writes and return `EXEC_ERR_FAULT` without
     counters; all other failures keep the existing rollback path.

3. **Compatibility and impact**
   - Phase 1–3 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
     `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` bytes, Goldens and CLI contracts stay
     unchanged; no diagnostic codes change.
   - Behavior changes: the new opcodes become executable (previously `EXEC_ERR_UNSUPPORTED`,
     also under `tatum-dbg` `T`/`G` where they previously printed `DB012`); a segmented 16-bit
     CPU with a CPU profile now delivers a profile-gated `#UD` to vector 6 and returns
     `TATUM_EMBED_EXEC_FAULT` instead of `TATUM_EMBED_EXEC_UD` (flat 16-bit and 32/64-bit
     unchanged). Existing `DB012` tests use `int 0x21` in flat mode and stay valid.
   - `include/tatum/tatum_embed.h` only gains the `TATUM_EMBED_EXEC_FAULT` macro; `ExecCpu`
     layout and `TatumEmbedCpuState` are unchanged; `ExecResult` appends one value.
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes (via
     `tools/gen_ai_index.py`).
   - Controlled docs bumped once each (see Documents to Sync), including the
     `docs/design-execution-engine.md` §1.2 non-goal amendment and §10 plan; zh-Hans mirrors
     synced or baseline-registered.

4. **Rejected alternatives and why**
   - Deliver all off-whitelist opcodes as `#UD` through the IVT: conflates engine gaps with
     guest faults; `EXEC_ERR_UNSUPPORTED` must stay host-visible (ADR-0286 A1).
   - Reuse `EXEC_ERR_UD` after delivery: breaks the "non-OK leaves state unchanged" invariant
     (A2).
   - Add a `TATUM_EMBED_TRAP_UD` host override: fault-skip semantics need instruction length and
     the result code already exposes the event (A3).
   - Include FS/GS forms: would change `ExecCpu.seg[4]`/`TatumEmbedCpuState.seg[4]` and the
     register index space (A4).
   - Include rotates/`MUL`/`DIV`/`#DE`/string/`XCHG`/`ADC`/`SBB`: not needed by the consumer
     and `#DE` needs a fault source plus delivery rules (A5).
   - Fold the virtual `%include`/`incbin` callback into this card: trigger condition not met;
     separate ADR (A6).
   - Distinct `PUSHFD`/`PUSHFQ` opcodes: operand-size variants of `9C`/`9D` (A7).
   - `INTO` as no-op/host-only: misses vector-4 frame (A8).
   - Model `POP SS`/`MOV SS` shadow: no pending-interrupt latch exists (A9).
   - Count delivered `#UD` as an instruction/cycle step: no instruction completed (A10).

5. **Verification method**
   - **Slice A**: SDM Vol.2 semantics + NASM 3.02 encodings: `xor eax, eax` (`31 C0`) → EAX=0,
     ZF=1, PF=1, CF=0, OF=0; `and rax, 0x5f` (`48 83 E0 5F`) → mask result; `or bx, cx`
     (`09 CB`); `test al, 1` (`A8 01`); `test word [bx], 5` (`F7 07 05 00`); `not byte [bx]`
     (`F6 17`) flags unchanged; `neg word [bx]` (`F7 1F`) with 1 → 0xFFFF, CF=1, OF=0, SF=1;
     `shl word [bx], 1` (`D1 27`); `shl rdx, 1` (`48 D1 E2`); `shr ebx, 11` (`C1 EB 0B`);
     `sar al, 3` (`C0 F8 03`); `shl ax, cl` with CL=16 (masked 0 → flags unchanged); `shl eax,
     33` (masked 1); `lea bx, [bp+si+4]` (`8D 5A 04`) → BX = 0x0004 + BP + SI; `lea rsi, [rel
     x]` (`48 8D 35 ...`) → next-IP + disp32; `8D C0` (register form) →
     `EXEC_ERR_UNSUPPORTED`; `add rdi, 2` (`48 83 C7 02`); `cmp rcx, 2000` (`48 81 F9 D0 07 00
     00`); `80 /2`/`81 /3` → unsupported; cycle counts: `xor eax, eax` = 1, `and [bx], ax` = 5,
     `lea` = 1.
   - **Slice B**: `pushf`/`popf` (16-bit: `9C`/`9D`) push 2 bytes and restore all 16 flag bits;
     32-bit pushes 4 bytes (zero-extended flags); 64-bit `9C`/`9D` push 8 bytes, `66 9C`/`66 9D`
     push 2; `into` with OF=0 → no-op (IP+1, flags unchanged, cycle 1); `into` with OF=1 in
     segmented 16-bit → frame at IVT vector 4 (`0x10`), pushed IP = next instruction, IF/TF
     cleared; `into` with OF=1 flat → `EXEC_ERR_UNSUPPORTED`; `into` 64-bit → unsupported;
     `mov ax, es` (`8C C0`/`66 8C C0`), `mov word [bx], ds` (`8C 1F`), `mov es, ax` (`8E C0`),
     `mov ds, ax` (`8E D8`); `mov ax, fs` (`8C E0`) and `mov cs, ax` (`8E C8`) → unsupported;
     `push es` (`06`) 16-bit → SP-2 with zero-extended ES, 32-bit → SP-4; `pop ds` (`1F`);
     cycle counts: `push es` = 3, `mov ax, ds` = 1.
   - **Slice C**: segmented 16-bit + 8086 profile, `CPUID` (`0F A2`) at 0x100, IVT vector 6 =
     0x2000:0x3000, SS:SP = 0x2000:0xFFF8 → step returns `TATUM_EMBED_EXEC_FAULT`; stack
     `[0xFFF2]=0x0100` (faulting IP), `[0xFFF4]=CS`, `[0xFFF6]=FLAGS`; SP=0xFFF2; CS=0x2000,
     IP=0x3000; IF/TF cleared; write callbacks report 6 bytes; `insn_count`/`cycle_count`
     unchanged; delivery with IF=0 still happens; flat 16-bit + 8086 profile → `EXEC_ERR_UD`
     unchanged; 32-bit + 386 profile → `EXEC_ERR_UD` unchanged; off-whitelist opcode (e.g.
     `0F 0B`) in segmented 16-bit → `EXEC_ERR_UNSUPPORTED` (no delivery); stack/IVT out of range
     → `EXEC_ERR_MEM_RANGE` with rollback and zero callbacks; trap callback not consulted;
     `exec_result_message(EXEC_ERR_FAULT)` exact text; `TATUM_EMBED_EXEC_FAULT == 8`.
   - **Commands**: targeted `python tools/verify.py --only "test_exec|test_tatum_embed"`; full T3
     `python tools/verify.py` (Debug + Release CTest, matrix rows "编码器/词法/解析器/执行器核心代码"
     and "新增/修改 CTest 用例"); `python tools/gen_test_docs.py --check`;
     `python tools/check_arch_docs.py`; `python tools/format.py --check`;
     `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `src/exec.c`
- Slice B: `src/exec.c`
- Slice C: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Tests: `tests/unit/test_exec.c`, `tests/unit/test_tatum_embed.c`, `tests/unit/CMakeLists.txt`
  (only if needed), `tests/test-cases.cmake`, `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-execution-engine.md`, `docs/high-level-design.md` (and their
  `docs/zh-Hans/` mirrors or `tests/zh_hans_mirror_baseline.txt`),
  `docs/adr/0286-headless-c11-embedding-api-phase4.md` (status promotion only),
  `docs/adr/README.md` (ADR-0286 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-479-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0286` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- FS/GS segment registers and forms; rotates; `MUL`/`IMUL`/`DIV`/`IDIV`; `#DE`/other fault
  delivery; `ADC`/`SBB`; `XCHG`; string instructions; `LOOP*`/`JCXZ`; protected-mode
  descriptors/IDT/paging; NMI; `SYSENTER`/`SYSEXIT`/`IRETD`; `SYSCALL` hardware side effects;
  triple-fault/reset modeling; `POP SS`/`MOV SS` interrupt shadow; virtual
  `%include`/`incbin` file callbacks; `TATUM_EMBED_TRAP_*` changes; memory snapshot changes;
  `include/tatum/tatum.h` changes; new CLI options; new diagnostic codes; Emscripten/JS/GUI
  dependencies in `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A ALU, Slice B flag/segment/INTO,
  Slice C `#UD` delivery), run `python tools/verify.py --only "test_exec|test_tatum_embed"`,
  record the failed check counts in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page/table or NASM
  encoding + hand derivation.
- Failure paths: truncated immediates/ModRM; invalid reg fields (`80/81/83` `/2`/`/3`, `F6/F7`
  `/4`–`/7`, `C0`/`C1`/`D0`–`D3` `/0`–`/3`/`/6`, `8C`/`8E` reg 4–7, `8E` reg 1); `LEA` register
  form; `INTO` flat/64-bit; `#UD` stack/IVT bounds rollback; write-log capacity guard; re-entry
  from callbacks.

## Acceptance

- [x] `ADR-0286` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-4 paths verified; `int 0x21` flat-mode
      `DB012` behavior unchanged
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.2 non-goal amendment and
      §10 plan, `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-479`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.12 -> 0.13): §1.2 non-goals amendment, §2 new
      §2.7 Phase 4 semantics, §4 flag semantics additions, §6 whitelist table + §6.5 Phase 4, §7
      result code `EXEC_ERR_FAULT`, §9 verification row, §10 phased plan item and "Not planned"
      renumber
- [x] `docs/high-level-design.md` (`+0.1`, 0.69 -> 0.70): `tatum_embed` Phase 4 surface and
      result code
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0286-*.md` + `docs/adr/README.md` (promotion round only — already promoted in the
      previous session; no change in this round)
- [x] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md` 0.13,
      `docs/zh-Hans/high-level-design.md` 0.70)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0286` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: three slices (A integer ALU completion; B `PUSHF`/`POPF`/
  `INTO`/segment-register `MOV`/`PUSH`/`POP` for ES/CS/SS/DS; C real-mode `#UD` delivery to
  vector 6 returning `TATUM_EMBED_EXEC_FAULT = 8` with faulting IP, committed write callbacks
  and unchanged counters); FS/GS, rotates/`MUL`/`DIV`/`#DE`, protected mode and virtual
  `%include`/`incbin` callbacks deferred (ADR-0286 D1/§5).
- 2026-12-29 confirmation round: owner accepted `ADR-0286` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`); implementation may start.
- 2026-12-29 implementation round (Slice A–C, red-then-green per slice):
  - Slice A red: `python tools/verify.py --only "test_exec"` -> `135 of 1026 checks failed`
    (three new test functions: `phase4_alu_logic_test_not_neg`, `phase4_alu_shifts`,
    `phase4_alu_lea_and_group1`); green after adding `logic_flags`, `shift_flags` and the new
    whitelist arms -> `1026 checks passed`.
  - Slice B red: `122 of 1197 checks failed` (`phase4_flags_into_and_segments`); green after
    adding `int_deliver`, `seg_slot` and the `9C/9D/CE/8C/8E/06/0E/16/1E/07/17/1F` arms ->
    `1197 checks passed`.
  - Slice C red: compile failed on undeclared `EXEC_ERR_FAULT` (6 sites in `test_exec.c`) and
    `TATUM_EMBED_EXEC_FAULT` (4 sites in `test_tatum_embed.c`); green after `raise_ud`, the
    `done:` `EXEC_ERR_FAULT` commit branch, result message, header macro and embed static
    assert -> `test_exec` 1267 checks, `test_tatum_embed` 677 checks.
  - Deviations:
    1. Card test plan said `shl ax, cl` with `CL=16` is "masked 0"; the SDM/ADR 5-bit count
       mask keeps 16 (16 & 0x1F == 16). Tests use `CL=32` for the masked-zero no-op and keep
       `CL=16` as a count == operand-size deterministic-extension case (result 0, CF = original
       bit 0).
    2. `#UD` write callbacks report 6 bytes only when the 6 stack bytes all change (commit
       suppresses `old == new` bytes); tests prefill the stack slot with `0xFF`. Callback order
       is first-touch (`SP-2` FLAGS, `SP-4` CS, `SP-6` IP), not ascending address.
    3. `INTO` segmented test uses a zero-returning trap callback to pin that the hook is
       consulted before IVT delivery; `#UD` delivery tests pin that the hook is not consulted.
    4. `test_tatum_embed` public examples use raw NASM-verified encodings rather than
       `tatum_embed_assemble`, keeping the runtime contract isolated from assembly.
    5. No changes to `docs/adr/0286-*.md` / `docs/adr/README.md` (already `Accepted`/indexed).
