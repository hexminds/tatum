---
card_id: TC-484
title: Headless C11 embedding API Phase 9 (deterministic timing counters, hint/UD2, XCR and legacy syscall entry, FXSAVE/FXRSTOR with per-instruction CPU profile gating)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0291]
related_task: [tatum-playground M3 real-mode system demo and built-in examples on the real WASM engine]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-484 Headless C11 Embedding API Phase 9 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–8 (`TC-475` / `TC-477` / `TC-478` /
`TC-479` / `TC-480` / `TC-481` / `TC-482` / `TC-483`):

1. read deterministic timing counters: `RDTSC` (`0F 31`) returns the pre-step `cycle_count` in
   `EDX:EAX` (gate `i586`); `RDTSCP` (`0F 01 F9`) returns the same pair plus `ECX = 0` (gate
   `rdtscp`); `RDPMC` (`0F 33`) returns `cycle_count` for `ECX = 0` and `insn_count` for
   `ECX = 1` and rejects any other selector with `EXEC_ERR_UNSUPPORTED` (gate `i686`);
2. execute `PAUSE` (`F3 90`) as a no-op hint (gate `sse2`, all modes) and `UD2` (`0F 0B`) as a
   `#UD` delivery through the existing `raise_ud` path (flat `EXEC_ERR_UD` / segmented 16-bit
   vector 6 `EXEC_ERR_FAULT`; gate `i386`);
3. read and validate `XCR0`: `XGETBV` (`0F 01 D0`) returns the profile-derived `XCR0` mask in
   `EDX:EAX` (`0xE7` with no profile), `XSETBV` (`0F 01 D1`) validates `ECX == 0` and a
   supported value and accepts it as a no-op (both gate `xsave`);
4. route `SYSENTER` (`0F 34`) and `SYSEXIT` (`0F 35`) through the existing
   `EXEC_TRAP_SYSCALL` host trap in every mode (gate `i686`; handled advances `IP`, unhandled
   returns `EXEC_ERR_UNSUPPORTED`);
5. save/restore the canonical 512-byte FXSAVE region: `FXSAVE`/`FXSAVE64` (`0F AE /0`) writes
   the deterministic image (`FCW = 0x037F`, `FTW = 0xFF`, `MXCSR = 0x1F80`, `MXCSR_MASK =
   0xFFFF`, all other bytes zero), `FXRSTOR`/`FXRSTOR64` (`0F AE /1`) reads and discards 512
   bytes (both gate `fxsr`, memory operand only);
6. observe per-instruction CPU profile gating (`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/
   `fxsr`) with `#UD` on a profile lacking the key, matching `tools/insns.dat:1726-1736,2583-
   2584,2604-2611,2660-2663`;
7. keep all Phase 1–8 behavior byte-identical when the new opcodes/prefix forms are not
   exercised (the existing `0F 0B`/`F3 90` negative fixtures are replaced per ADR-0291 D6).

Existing Phase 1–8 behavior, `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs,
emitted bytes, Goldens, `TatumOptions` and the `TatumEmbedCpuState` layout stay unchanged.
P6/SSE4 data instructions (`MOVBE`/`POPCNT`/`LZCNT`/`FCMOVcc`), the other `0F AE` members
(`LDMXCSR`/`STMXCSR`, `LFENCE`/`MFENCE`/`SFENCE`, `CLFLUSH`) and `0F 01` system forms,
`CPUID` leaf extensions, remaining legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`,
`INS`/`OUTS`, `67`, BCD adjust, `SALC`, `BOUND`, `LES`/`LDS`, protected mode), `#GP(0)`
delivery, `tools/cpus.dat` `fxsr` modeling and assembler changes (including `BUG-078`) are
**out of scope** (ADR-0291 D1/D6).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1.1, §1.2, §2.11, §4, §5–§7, §9, §10;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0291` (`Accepted` 2026-12-29, version 0.2; this card `Confirmed`; implementation may
  start).
- Prior ADRs: `ADR-0290` D4.2 (ModRM-first gating) / §5 review triggers; `ADR-0289` D2 rule 4 /
  D5; `ADR-0288` D4; `ADR-0287` D1; `ADR-0286` D4; `ADR-0285` D3; `ADR-0284` D3/D4;
  `ADR-0281` D1/D5/D6; `ADR-0112`.
- Assembly-time gating keys mirrored by ADR-0291 D5: `tools/insns.dat:1726` (`pause` `sse2`),
  `1734` (`rdtscp` `rdtscp`), `1735-1736` (`xgetbv`/`xsetbv` `xsave`), `2583-2584` (`ud2`
  `i386`), `2604` (`rdtsc` `i586`), `2605` (`rdpmc` `i686`), `2610-2611`
  (`sysenter`/`sysexit` `i686`), `2660-2663` (`fxsave`/`fxsave64`/`fxrstor`/`fxrstor64`
  `fxsr`); CPU keys `tools/cpus.dat:54-55,61-63,67,71-72,100` and models `185-240`;
  `src/lang_cpu_tables.h` feature bits.
- Assembler `lock` contract mirrored by ADR-0291 D5 rule 5: `src/lang_asm_names.c:118-148`
  (`lock_allowed_mnemonic` excludes every Phase 9 mnemonic, `AS169`/`AS170`).
- Existing fixtures to replace: `tests/unit/test_exec.c:218`, `:2806` (`0F 0B` used as an
  off-whitelist sample), `:4243`, `:4262` (`F3 90` used as REP-on-non-string).

## Change Level and Rationale

`L2`: new whitelist opcodes and execution semantics in the interpreter, a new `F3 90`
recognition path, a new use of the existing `EXEC_TRAP_SYSCALL` host trap for
`SYSENTER`/`SYSEXIT`, and per-instruction CPU profile gates that change observable behavior for
profiles lacking the `i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr` keys (previously
`EXEC_ERR_UNSUPPORTED`, now `#UD`/execution). Not `L3`: no charter Non-goal, invariant or
`AGENTS.md` red-line change; no third-party dependency; no CLI, public struct, result-code,
trap-kind or callback change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0291` D1–D6.

1. **Change points and files**

   Slice A — timing, hints and `UD2`:
   - `src/exec.c`: add `0B` (`UD2`), `31` (`RDTSC`) and `33` (`RDPMC`) arms in `case 0x0F`
     before the 16-bit rejection; relax the REP check (`src/exec.c:1595-1612`) for exactly
     `op == 0x90 && md.rep == 1 && !md.rex_b`; add the `PAUSE` special case in the
     `0x90..0x97` arm (`GATE_FEAT(CPU_FEAT_SSE2)` then no-op); `UD2` calls
     `raise_ud(c, snap_ip, &new_ip)` and routes `EXEC_ERR_FAULT` back through `done:`.
   - `src/exec.c`: add the `0F 01` arm (ModRM-first) covering `RDTSCP` (`/F9`) and Slice B
     `XGETBV` (`/D0`)/`XSETBV` (`/D1`).

   Slice B — XCR and legacy system entry:
   - `src/exec.c`: extend the same `0F 01` arm with the exact `(reg, rm)` pattern table
     `(2,0)`/`(2,1)`/`(7,1)` and per-form `GATE_FEAT` (`XSAVE`/`RDTSCP`); add `34`
     (`SYSENTER`) and `35` (`SYSEXIT`) arms that gate `CPU_FEAT_I686` and then call
     `c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0)` exactly like `SYSCALL`
     (`src/exec.c:2664-2674`) but in all modes.

   Slice C — `FXSAVE`/`FXRSTOR`:
   - `src/exec.c`: add the `0F AE` arm (ModRM-first): `reg = ((mb >> 3) & 7) | (REX.R ? 8 : 0)`,
     `/0` `FXSAVE`, `/1` `FXRSTOR`, other `/reg` unsupported before the gate; gate
     `CPU_FEAT_FXSR`, decode the rest of the ModRM, require `mod != 3`; bounds-check the
     512-byte range before the first write (flat `mem_range_ok(c, rm.addr, 512)`; segmented
     per translated byte with 16-bit offset wrap); write the canonical image via `mem_put`/
     `mem_put_seg` in 8-byte chunks or a byte loop; `FXRSTOR` reads and discards 512 bytes.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: `phase9_timing` (Slice A `RDTSC`/`RDTSCP`/`RDPMC`/`PAUSE`/
     `UD2`), `phase9_system` (Slice B `XGETBV`/`XSETBV`/`SYSENTER`/`SYSEXIT` + trap hook),
     `phase9_fxsr` (Slice C image, bounds rollback, segmented wrap, register rejection),
     `phase9_profile_gating` (all three slices across `8086`/`386dx`/`486dx`/`k5`/`pentium`/
     `pentium2`/`pentium3`/`pentium4`/`athlon`/`sandybridge`/`icelake`, flat and segmented
     vector-6 delivery, truncation/bounds precedence, zero state change); replace the two
     `0F 0B` and two `F3 90` negative fixtures (ADR-0291 D6).
   - `tests/unit/test_tatum_embed.c`: `cpu_phase9_system_public_contract` (public step with
     `cpu_profile` `"486dx"`/`"k5"`/`"pentium"`/`"pentium4"`/`"pentium2"`/`"sandybridge"`,
     result codes `TATUM_EMBED_EXEC_UD`/`EXEC_FAULT`/`EXEC_UNSUPPORTED`, counters, snapshot
     unchanged, `on_trap` handling `SYSENTER`/`SYSEXIT`, `FXSAVE` write callbacks, `XGETBV`
     `XCR0` values).
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Reuse the single width-parameterized core in `src/exec.c`: new arms live in the existing
     `case 0x0F` block and use `GATE_FEAT`, `raise_ud`, `decode_modrm`, `reg_get`/`reg_set`,
     `mem_range_ok`/`mem_get`/`mem_put`/`mem_get_seg`/`mem_put_seg`, `fetch_le`, `snap_ip`,
     `insn_count`/`cycle_count`; no new module, no new public field, no new callback, no new
     result code, no new trap kind.
   - Timing: TSC = pre-step `cycle_count`; `RDPMC` selector 0 = `cycle_count`, 1 =
     `insn_count`, others unsupported; `RDTSC`/`RDTSCP`/`RDPMC` write 32-bit halves with
     `reg_set(..., 4, ...)` (upper halves preserved in 64-bit mode).
   - `XCR0` mask: bit 0 `x87`, bit 1 `SSE`, bit 2 `AVX`, bits 5/6/7 `AVX512F` from the profile
     keys; `0xE7` with no profile; `XSETBV` validates and accepts as a no-op.
   - `SYSENTER`/`SYSEXIT`: reuse `EXEC_TRAP_SYSCALL` (vector 0) in all modes; non-zero return =
     handled (`IP` advances, no state change); `NULL`/zero = `EXEC_ERR_UNSUPPORTED`.
   - `FXSAVE` image: 512 bytes zero except `0x037F` at offset 0, `0xFF` at offset 4, `0x1F80`
     at offset 24, `0xFFFF` at offset 28; `REX.W` selects the 64-bit layout (same bytes).

3. **Compatibility and impact**
   - Phase 1–8 flat/segmented/anatomy/CPUID/port/trap/IRQ/snapshot behavior and all
     `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` bytes, Goldens and CLI contracts
     stay unchanged; no diagnostic codes change; `src/diag_codes.def` untouched.
   - Behavior changes: `0F 31`/`0F 33`/`0F 34`/`0F 35`/`0F 0B`/`0F 01 D0`/`0F 01 D1`/
     `0F 01 F9`/`0F AE /0`/`0F AE /1` and `F3 90` become executable or gated `#UD` under
     `tatum-dbg` `T`/`G` (previously `DB012`) and `tatum_embed` (`cpu_profile = NULL`/`"all"`);
     `SYSENTER`/`SYSEXIT` now consult the `EXEC_TRAP_SYSCALL` hook in all modes; `F3 41 90` and
     `F2 90` stay `EXEC_ERR_UNSUPPORTED`; other `0F 01`/`0F AE` forms stay unsupported.
   - `include/tatum/tatum_embed.h`, `src/exec.h` and `ExecCpu` are expected to stay unchanged
     (no new result code, no new field, no `TatumEmbedCpuState` change).
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes
     (via `tools/gen_ai_index.py`).
   - Controlled docs bumped once each in the implementation round (see Documents to Sync).
   - `BUG-078` (`bits 16` legacy-SSE `66` prefix emission, `src/lang_asm_encode_legacy.c`
     `emit_legacy_modrm`) is a pre-existing assembler defect; Phase 9 rows are `FIXED` rows
     and unaffected; Phase 9 does not touch the assembler.
   - `tools/cpus.dat` `fxsr` modeling quirk (only `pentium2`/`athlon` list it; the assembler
     rejects `fxsave` under `[cpu pentium4]` with `AS083`) is mirrored, not fixed
     (ADR-0291 D5 rule 4).

4. **Rejected alternatives and why**
   - Keep rejecting the opcodes: assembler accepts every mnemonic with profile gating
     (INV-01) (A1).
   - Host clock/RNG for `RDTSC`/`RDTSCP`/`RDPMC`: violates INV-08 and time-travel replay (A2).
   - New `tsc`/`xcr0`/`fpu_state` fields: public snapshot ABI change for no gain (A3).
   - `#GP(0)` for invalid `RDPMC`/`XGETBV`/`XSETBV` selectors or `FXSAVE`/`FXRSTOR` alignment:
     engine has no `#GP` model (A4).
   - MSR/ring model or new trap kind for `SYSENTER`/`SYSEXIT`: no MSR/ring model; new trap
     kind changes the public header (A5).
   - Real x87/SSE state in `FXSAVE`/`FXRSTOR`: vector/FPU state is a non-goal (A6).
   - Other `0F AE` members (`LDMXCSR`/`STMXCSR`, fences, `CLFLUSH`) in Phase 9: separate group
     (A7).
   - Fix `tools/cpus.dat` `fxsr` modeling inside Phase 9: changes assembler gating and
     generated tables; separate data-table card (A8).
   - `F3 41 90`/`F2 90` as `PAUSE`: hardware treats `41 90` as `XCHG r8d, eax`; keep REP
     rejection (A9).
   - Accept `ud2 gprW,gprmW` in the executor: executor decodes `0F 0B` as the two-byte `UD2`
     (A10).
   - Gate `0F 01`/`0F AE` before the ModRM fetch: form selector is in the ModRM reg field
     (A11, same as ADR-0290 D4.2).
   - Full 64-bit `RDX:RAX` writes for `RDTSC`/`RDTSCP` in 64-bit mode: violates the engine
     width-masking convention (A12).

5. **Verification method**
   - **Slice A**: SDM Vol.2 `RDTSC`/`RDTSCP`/`RDPMC`/`PAUSE`/`UD2` + NASM 3.02/tatum encodings
     verified 2026-12-29 (`0f 31`, `0f 01 f9`, `0f 33`, `f3 90`, `0f 0b`; 16/32/64-bit forms
     identical): TSC = pre-step `cycle_count` split into `EDX:EAX` (e.g. first step at
     `cycle_count = 0` returns `0`; after one 1-cycle step returns `1`); `RDTSCP` `ECX = 0`;
     `RDPMC` `ECX = 0` → `cycle_count`, `ECX = 1` → `insn_count`, other selectors
     `EXEC_ERR_UNSUPPORTED`; `PAUSE` `IP += 2`, no state change; `UD2` flat `EXEC_ERR_UD` with
     zero state change and segmented vector-6 `EXEC_ERR_FAULT` with the 6-byte frame; `F3 41
     90`/`F2 90` unsupported; `F0 F3 90`/`F0 0F 31` unsupported (LOCK predicate).
   - **Slice B**: SDM Vol.2 `XGETBV`/`XSETBV`/`SYSENTER`/`SYSEXIT` + NASM encodings
     (`0f 01 d0`, `0f 01 d1`, `0f 34`, `0f 35`): `XGETBV` `ECX = 0` → `XCR0` (`0x7` on
     `sandybridge`, `0xE7` on `icelake` and with no profile), `ECX != 0` unsupported;
     `XSETBV` valid values (`0x1`, `0x3`, `0x7`, `0xE7` on an `avx512f` profile) accepted as
     no-op, invalid values (`0`, `0x2` AVX without SSE, `0x8`, `0x100`, `ECX != 0`) unsupported
     with zero state change; `SYSENTER`/`SYSEXIT` with a hook returning 1 advance `IP` by 2 with
     no other change and without the hook return `EXEC_ERR_UNSUPPORTED`; other `0F 01` bytes
     (`0f 01 c0` `SGDT`, `0f 01 d8` `SWAPGS`, `mod != 3` `0f 01 00`) unsupported on every
     profile.
   - **Slice C**: SDM Vol.2 `FXSAVE`/`FXRSTOR` + Vol.1 §10.5 layout + NASM encodings
     (`0f ae 07`/`0f ae 0f` 16-bit, `0f ae 03`/`0f ae 0b` 32-bit, `0f ae 03`/`0f ae 0b`/`48 0f
     ae 03`/`48 0f ae 0b` 64-bit): exact 512-byte image (`7F 03` at 0, `FF` at 4, `80 1F 00 00`
     at 24, `FF FF 00 00` at 28, all other bytes zero), `step_data_bytes = 512` and cycle 513,
     bounds crossing `mem_size` → `EXEC_ERR_MEM_RANGE` with full rollback and zero callbacks,
     segmented 16-bit offset wrap, register operand unsupported after the gate, `/2../7`
     unsupported before any gate on every profile, `FXRSTOR` of an all-zero image succeeds with
     no state change.
   - **Profile gating**: `8086`/`386dx`/`486dx`/`k5`/`pentium`/`pentium2`/`pentium3`/
     `pentium4`/`athlon`/`sandybridge`/`icelake` per ADR-0291 D5 rule 3; segmented 16-bit
     vector-6 delivery (`EXEC_ERR_FAULT`, counters unchanged); flat `EXEC_ERR_UD` with zero
     state change; truncation/bounds precedence (including the `0F 01`/`0F AE` missing-ModRM
     rule); `profile == NULL`/`"all"` executes all forms.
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
  `docs/adr/0291-headless-c11-embedding-api-phase9.md` (status promotion only),
  `docs/adr/README.md` (ADR-0291 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-484-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only), `.ai/bug-log.md` (append-only, if a new defect is
  confirmed)

## Explicitly Forbidden

- Implementation code before `ADR-0291` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- P6/SSE4 data instructions (`MOVBE`/`POPCNT`/`LZCNT`/`FCMOVcc`); other `0F AE` members
  (`LDMXCSR`/`STMXCSR`, `LFENCE`/`MFENCE`/`SFENCE`, `CLFLUSH`); other `0F 01` system forms
  (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/`SWAPGS`); `CPUID` leaf extensions;
  remaining legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size
  override, BCD adjust `AAA`/`AAS`/`AAM`/`AAD`/`DAA`/`DAS`, `SALC`, `BOUND`, `LES`/`LDS`,
  protected mode); alignment/`#GP(0)` or other fault delivery; `#UD` trap hook; MSR/ring
  model; changing the 32-bit-write width-masking convention; `tools/cpus.dat` changes;
  assembler changes (`tools/insns.dat`, `src/lang_asm_encode_legacy.c`, `BUG-078`);
  `TATUM_EMBED_TRAP_*` changes; memory snapshot changes; `include/tatum/tatum.h` changes; new
  CLI options; new diagnostic codes; new result codes; Emscripten/JS/GUI dependencies in
  `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A `phase9_timing`, Slice B
  `phase9_system`, Slice C `phase9_fxsr`, then `phase9_profile_gating` and the public
  `cpu_phase9_system_public_contract`), replace the four existing fixtures that use `0F 0B`/
  `F3 90` as unsupported samples (ADR-0291 D6), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check counts
  in this card and the session, then implement green.
- Cases: see Design Proposal item 5; every expected value annotated with SDM page or NASM
  encoding + hand derivation.
- Failure paths: `F0` on `PAUSE`/`RDTSC`/`RDTSCP`/`XGETBV`/`FXSAVE`; `F2 90`/`F3 41 90`; `UD2`
  flat and segmented delivery; `RDPMC` bad selector; `XGETBV`/`XSETBV` bad `ECX`/value; `0F 01`
  and `0F AE` other forms and missing ModRM on too-old and modern profiles; `FXSAVE`/`FXRSTOR`
  register operand, 512-byte range crossing `mem_size` with rollback, segmented wrap; gated
  forms on too-old profiles with truncation/bounds precedence; segmented `#UD` delivery bounds
  rollback; re-entry from callbacks.

## Acceptance

- [x] `ADR-0291` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-Phase-9 paths verified
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.1/§2.12/§4/§6.10/§9/
      §10, `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-484`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.17 -> 0.18): §1.1 Phase 9 paragraph, §2.12
      Phase 9 semantics, §4 flag rules, §6 whitelist rows + §6.10 Phase 9, §9 verification row,
      §10 phased plan item 11 and "Not planned" renumber
- [x] `docs/high-level-design.md` (`+0.1`, 0.74 -> 0.75): `tatum_embed` Phase 9 surface
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0291-*.md` + `docs/adr/README.md` (promotion round only)
- [x] zh-Hans mirrors of the bumped docs synced (`docs/zh-Hans/design-execution-engine.md`,
      `docs/zh-Hans/high-level-design.md`) or baseline-checked

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0291` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: three slices (A deterministic timing `RDTSC`/`RDTSCP`/`RDPMC`,
  `PAUSE`, `UD2`; B `XGETBV`/`XSETBV` and `SYSENTER`/`SYSEXIT` via the existing
  `EXEC_TRAP_SYSCALL` host trap; C `FXSAVE`/`FXRSTOR` canonical 512-byte image); gates
  `i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr` reusing existing `CpuDef` keys;
  `0F 01`/`0F AE` fetch the ModRM byte before gating (ADR-0291 D3.4/D4.1, same deviation as
  ADR-0290 D4.2); `XSETBV` validated no-op; `tools/cpus.dat` `fxsr` modeling quirk documented
  and not fixed; existing `0F 0B`/`F3 90` negative fixtures must be replaced in the
  implementation round (ADR-0291 D6). P6/SSE4 data instructions, other `0F AE`/`0F 01` forms
  and remaining legacy groups deferred (ADR-0291 D1/§5).
- 2026-12-29 confirmation round: owner accepted `ADR-0291` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`) via "确认"; implementation may start.
- 2026-12-29 implementation round (`SESSION-20261229-25`):
  - Red phase: replaced the 4 existing `0F 0B`/`F3 90` fixtures in `tests/unit/test_exec.c`
    and added `phase9_timing`, `phase9_system`, `phase9_fxsr`, `phase9_profile_gating` plus
    `cpu_phase9_system_public_contract` in `tests/unit/test_tatum_embed.c`; red run failed
    233/5328 checks in `test_exec` and 5/1354 checks in `test_tatum_embed`.
  - Green phase: implemented `exec_xcr0_mask`, `F3 90` PAUSE REP relaxation + `0x90` arm,
    and `case 0x0F` arms for `0B` (`UD2`), `31` (`RDTSC`), `33` (`RDPMC`), `34`/`35`
    (`SYSENTER`/`SYSEXIT`), `01` (`XGETBV`/`XSETBV`/`RDTSCP`), `AE` (`FXSAVE`/`FXRSTOR`)
    in `src/exec.c` with zero public-header changes and zero deviations from `ADR-0291`.
  - Verified: `python tools/verify.py --force` green (8/8 docs gates, Debug 344/344 CTest
    with 2 platform-skipped, Release 344/344 CTest with 2 platform-skipped); synced
    `docs/design-execution-engine.md` (0.17 -> 0.18), `docs/high-level-design.md`
    (0.74 -> 0.75), `tests/test-cases.cmake`, `docs/test-cases.md`, and `.ai` indexes.
