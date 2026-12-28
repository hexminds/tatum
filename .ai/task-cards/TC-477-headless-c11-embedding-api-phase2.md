---
card_id: TC-477
title: Headless C11 embedding API Phase 2 (encoding anatomy, CPU profile gating/CPUID, segmented real mode and A20)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0284]
related_task: [tatum-playground M2 WASM integration]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-477 Headless C11 Embedding API Phase 2 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phase 1 (`TC-475`):

1. obtain byte-span encoding anatomy for one decoded instruction (legacy prefixes, REX/REX2/VEX/
   EVEX/XOP prefix, opcode map bytes, ModRM, SIB, displacement, immediate) via
   `tatum_embed_disasm_anatomy`, partitioning `[0, len)` exactly for known instructions;
2. configure a CPU profile on `TatumEmbedCpuConfig` (`cpu_profile`) so unsupported whitelist
   instructions return `TATUM_EMBED_EXEC_UD` (`#UD`) with no state change, and execute a
   deterministic `CPUID` whose vendor and feature bits derive from `CpuDef.vendor`/`CpuDef.feat`;
3. enable authentic 16-bit real-mode segmentation (`seg << 4` translation with CS/SS/DS defaults
   and segment-override prefixes) and toggle the A20 gate (`a20_enabled`, `set_a20`/`a20`).

Existing Phase 1 flat-mode behavior, `tatum`/`tatum-dbg` CLIs, emitted bytes, Goldens, and
`TatumOptions` ABI stay unchanged. Phase 3 (ports, traps, IRQ, cycles, state snapshot) and IVT
`#UD` delivery are **out of scope**.

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals; `ADR-0269`
  (`struct_size` ABI forward compatibility).
- Design: `docs/design-execution-engine.md` §1–§2.1, §5, §6.2, §7; `docs/design-disassembler.md`;
  `docs/high-level-design.md` §1 (`tatum_embed`).
- ADR: `ADR-0284` (`Accepted` 2026-12-29 by owner approval; this card `Confirmed` by the same
  owner confirmation).
- Prior ADRs: `ADR-0281` (Phase 1; D1 defers Phase 2 here), `ADR-0053`, `ADR-0058`, `ADR-0112`.
- Upstream request: `tatum-playground` M2 (Phase 2 list in `ADR-0281` §1/D1).

## Change Level and Rationale

`L2`: new public header symbols/struct fields (`TatumEmbedAnatomy`,
`tatum_embed_disasm_anatomy`, `TatumEmbedCpuConfig.cpu_profile/segmented/a20_enabled`,
`tatum_embed_cpu_set_a20`/`tatum_embed_cpu_a20`, `TATUM_EMBED_EXEC_UD`), appended internal
`ExecResult` value, execution-time gating semantics, and a new generated `CpuDef.vendor` field.
Not `L3`: no charter Non-goal, invariant, or `AGENTS.md` red-line change; no third-party
dependency; no CLI contract change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0284` D1–D6.

1. **Change points and files**

   Slice A — encoding anatomy:
   - `src/lang_disasm.h`: `LANG_DISASM_ANAT_*` kinds, `LANG_DISASM_ANAT_MAX_FIELDS`,
     `LangDisasmAnatField`, `LangDisasmAnat`, and `lang_disasm_one_anatomy(...)` internal entry.
   - `src/lang_disasm_internal.h`: `Ctx` gains `AnatSpan anat[8]; int n_anat;` plus an anatomy
     record helper (no heap, only recorded when an anatomy request is active).
   - `src/lang_disasm.c`: `lang_disasm_one_anatomy` implementation; `lang_disasm_one` delegates
     with `NULL`; record opcode span start/end around the opcode/escape reads and the trailing
     immediate span from the winning `trial`.
   - `src/lang_disasm_decode.c`: record legacy-prefix and REX spans in `scan_prefixes`, vector/
     REX2 prefix spans in `parse_vex`/`parse_xop`/`parse_evex`/`parse_rex2`, and ModRM/SIB/disp
     spans in `decode_modrm`.
   - `src/lang_disasm_render.c`: no rendering change (only keep span bookkeeping consistent if
     immediate reads occur there).
   - `include/tatum/tatum_embed.h`: `TATUM_EMBED_ANAT_*`, `TATUM_EMBED_ANAT_MAX_FIELDS`,
     `TatumEmbedAnatField`, `TatumEmbedAnatomy`, `tatum_embed_disasm_anatomy`.
   - `src/tatum_embed.c`: anatomy wrapper + compile-time assertions locking `TATUM_EMBED_ANAT_*`
     to `LANG_DISASM_ANAT_*`.

   Slice B — CPU profile gating and `CPUID`:
   - `tools/gen_cpu_tables.py`: emit `unsigned char vendor` in `CpuDef` (0 generic, 1 intel,
     2 amd) from the existing `vendor` column; regenerate `src/lang_cpu_tables.h`/`.c` (INV-02).
   - `src/exec.h`: `EXEC_ERR_UD = 6`; `ExecCpu` gains `const CpuDef *profile; bool segmented;
     bool a20_enabled;`; include `lang_cpu_tables.h`.
   - `src/exec.c`: profile/mode gate, required-feature check (`i8086`/`i386`/`x86-64` baseline
     plus `cpuid` → `i486`), `0F A2` `cpuid` whitelist arm with the D4 leaf/bit mapping,
     `exec_result_message(EXEC_ERR_UD)`.
   - `include/tatum/tatum_embed.h`: `TATUM_EMBED_EXEC_UD 6`; `TatumEmbedCpuConfig` appends
     `cpu_profile`, `segmented`, `a20_enabled`; `tatum_embed_cpu_config_init` sets
     `a20_enabled = 1`.
   - `src/tatum_embed.c`: validate `cpu_profile`/`segmented`/`bits` in `tatum_embed_cpu_create`
     (NULL on unknown profile, `max_bits < bits`, bad `segmented`, or segmented with bits != 16);
     store config on the handle and re-apply after `tatum_embed_cpu_reset`; static assert for
     `TATUM_EMBED_EXEC_UD`.

   Slice C — segmented real mode and A20:
   - `src/exec.h`/`src/exec.c`: 16-bit segmented translation helper (`linear = (seg << 4) +
     offset16`, A20 mask when disabled), segment-override prefix scan (`26/2E/36/3E`, last wins)
     only in segmented mode, CS fetch, SS stack, DS/SS ModRM defaults (`BP`-based → SS, direct
     `[disp16]` → DS), translated `image_ok`/fetch/data/stack bounds; flat and 32/64-bit modes
     unchanged.
   - `include/tatum/tatum_embed.h` + `src/tatum_embed.c`: `tatum_embed_cpu_set_a20`,
     `tatum_embed_cpu_a20`; `reset` preserves profile/segmented/a20.

   Tests and generated docs:
   - `tests/unit/test_lang_disasm.c`: anatomy span cases (legacy+REX, VEX, EVEX, XOP, REX2,
     0F/0F38/0F3A maps, ModRM/SIB/disp8/disp32/imm, x87/3DNow suffix, `/is4`; partition
     invariant; unknown/truncated/prefix-only/unencodable → `n_fields == 0`; `lang_disasm_one`
     output unchanged).
   - `tests/unit/test_exec.c`: profile gate (`8086`/`386dx`/`486dx`/`pentium3`/`haswell`/`zen4`
     and ISA names), `cpuid` → `EXEC_ERR_UD` on pre-486 profiles with full state rollback,
     CPUID leaves 0/1/7/`0x80000000`/`0x80000001` values per profile, no-profile all-zero,
     segmented translation (DS/SS/CS defaults, ES override, `[bp+…]`, `[disp16]`), A20 wrap
     on/off, flat mode unchanged.
   - `tests/unit/test_tatum_embed.c`: `tatum_embed_disasm_anatomy` public contract (arg errors,
     identical text fields to `disasm_one`), config validation NULL cases, CPUID + segmented +
     A20 through the opaque handle, reset preserving config, `mem_read`/`mem_write` linear.
   - `tests/unit/CMakeLists.txt` (only if new link needs), `tests/test-cases.cmake`,
     `docs/test-cases.md` (regenerated via `tests/gen_test_docs.py`).

2. **Approach**
   - Anatomy: single decoder instrumentation in `Ctx` with a fixed inline span array; spans are
     recorded only when requested (`anat != NULL`), and the winning `trial` copy carries them to
     the result. `lang_disasm_one` remains the untouched fast path.
   - Gating: the execution whitelist's decoder stays independent of the disassembler; each arm's
     required feature set is the mode baseline plus explicit non-baseline tags (only `cpuid` →
     `i486`, same key as `tools/insns.dat:2603`). `CpuDef.vendor` is generated from existing
     `tools/cpus.dat` data; CPUID values are computed deterministically from `CpuDef.vendor` and
     `CpuDef.feat` with no new runtime state.
   - Segmentation: an opt-in flag on `ExecCpu` makes `mem_get`/`mem_put`/`fetch_le`/`image_ok`
     translate `(seg << 4) + offset16` through one helper; ModRM decoding carries the effective
     segment index; A20 is a boolean mask applied after translation. Flat mode and 32/64-bit
     paths take the existing code unchanged.

3. **Compatibility and impact**
   - Phase 1 flat behavior, `tatum-dbg` legacy `exec_init`, all CLI output bytes/Goldens, and
     `include/tatum/tatum.h` stay unchanged (INV-07, INV-08).
   - `TatumEmbedCpuConfig` grows by trailing fields under `struct_size` compatibility; older
     callers keep `segmented = 0` (flat) and `cpu_profile = NULL` (no gate).
   - `ExecCpu` layout grows (internal header; consumers rebuild together). `CpuDef` gains a
     `vendor` byte; `src/lang_cpu_tables.h`/`.c` are regenerated.
   - Generated files touched: `src/lang_cpu_tables.h`/`.c` (via `tools/gen_cpu_tables.py`),
     `docs/test-cases.md` (via `tests/gen_test_docs.py`), `.ai` indexes (via
     `tools/gen_ai_index.py`). No `diag_codes.def` change.
   - Controlled docs bumped once each (see Documents to Sync); zh-Hans mirrors synced or
     baseline-registered.

4. **Rejected alternatives and why**
   - Anatomy re-walked in `tatum_embed.c` outside the decoder: duplicates parsing, drifts from
     table-driven decode (D2).
   - Extending `TatumEmbedInsn` in place: breaks Phase 1 struct layout (D2).
   - Gating via disassembler `InsnForm.feat` per step: couples the independent whitelist decoder
     to disasm candidate selection and adds overhead (D3).
   - Per-model CPUID signature columns in `tools/cpus.dat`: larger data/generator change with no
     gating benefit; deterministic synthesis suffices for M2 (D4).
   - Default-on segmentation or segment overrides in flat/32/64-bit modes: changes Phase 1
     behavior and accepts untranslatable prefixes (D5).
   - `#UD` via IVT or port `0x92` A20: depends on Phase 3 trap/port model (D1, D5).

5. **Verification method**
   - **Slice A**: `test_lang_disasm` cases with hand-derived byte layouts (SDM Vol.2 §2.1–2.3):
     e.g. `F3 0F 10 44 8D 04` → LEGACY_PREFIX `[0,1)`, OPCODE `[1,3)`, MODRM `[3,4)`, SIB `[4,5)`,
     DISP `[5,6)`; `48 8B 05 10 00 00 00` → REX `[0,1)`, OPCODE `[1,2)`, MODRM `[2,3)`,
     DISP `[3,7)`; `C5 F8 58 C1` → VEX `[0,2)`, OPCODE `[2,3)`, MODRM `[3,4)`;
     `62 F1 7C 48 58 C1` → EVEX `[0,4)`, OPCODE `[4,5)`, MODRM `[5,6)`;
     `B8 78 56 34 12` → OPCODE `[0,1)`, IMM `[1,5)`; `D5 18 50` → REX2 `[0,2)`, OPCODE `[2,3)`.
     Invariant checks: fields sorted, contiguous, `sum(len) == out.len`, each kind ≤ 1.
   - **Slice B**: `test_exec` / `test_tatum_embed` cases: profile `8086` rejects `cpuid` with
     `EXEC_ERR_UD` and unchanged IP/regs/flags/memory; `486dx` executes `cpuid` (leaf 0 EAX=1,
     vendor `"GenuineIntel"`; leaf 1 family 4/model 0/stepping 0; EDX bits 0/8/23/24/25/26 for
     `pentium3`-like profiles); `haswell` leaf 1 ECX bits 12/22/23/25/26/28/29, leaf 7 EBX bits
     3/5/8, max basic leaf 7; `zen4` vendor `"AuthenticAMD"`, leaf 1 ECX bits 0/1/9/13/19/20/22/
     23/25/26/27/28/29/30, leaf 7 bits per D4, leaf `0x80000001` EDX LM/SYSCALL and ECX bits
     5/6/11/16/21; unknown leaf → zeros; no profile → zeros. Create-time NULL cases: unknown
     profile, `8086` with bits 32/64, `segmented = 2`, `segmented = 1` with bits 32/64.
     SDM Vol.2 `CPUID` page plus `tools/cpus.dat` feature closures are the expected-value sources.
   - **Slice C**: `test_exec` / `test_tatum_embed`: DS=0x1000 `mov ax, [0x10]` reads linear
     `0x10010`; ES=0xB800 `mov [es:0x0000], ax` writes linear `0xB8000`; `[bp+4]` uses SS,
     `[disp16]` uses DS; CS=0x1000 with IP=0 fetches from linear `0x10000` (image loaded there);
     `seg=0xFFFF, off=0x0010` → A20 on reads `0x100000`, A20 off aliases `0x00000`; toggling A20
     changes no state; flat mode with DS≠0 ignores segments (Phase 1); segment prefix in flat mode
     still `EXEC_ERR_UNSUPPORTED`; failed segmented access rolls back fully. SDM Vol.2 §2.1.5
     16-bit ModRM table and SDM Vol.1 §3.4.3.
   - **Commands**: targeted `python tools/verify.py --only "test_lang_disasm|test_exec|test_tatum_embed"`;
     full T3 `python tools/verify.py` (Debug + Release CTest, matrix rows "编码器/词法/解析器/执行器
     核心代码" and "新增/修改 CTest 用例"); `python tests/check_insn_tables.py`;
     `python tools/gen_test_docs.py --check`; `python tools/check_arch_docs.py`;
     `python tools/format.py --check`; `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `include/tatum/tatum_embed.h`, `src/tatum_embed.c`, `src/lang_disasm.h`,
  `src/lang_disasm_internal.h`, `src/lang_disasm.c`, `src/lang_disasm_decode.c`,
  `src/lang_disasm_render.c`
- Slice B: `tools/gen_cpu_tables.py`, `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c` (via the
  generator only), `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Slice C: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Tests: `tests/unit/test_lang_disasm.c`, `tests/unit/test_exec.c`,
  `tests/unit/test_tatum_embed.c`, `tests/unit/CMakeLists.txt`, `tests/test-cases.cmake`,
  `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-execution-engine.md`, `docs/design-disassembler.md`,
  `docs/high-level-design.md` (and their `docs/zh-Hans/` mirrors or
  `tests/zh_hans_mirror_baseline.txt`), `docs/adr/0284-headless-c11-embedding-api-phase2.md`
  (status promotion only), `docs/adr/README.md` (ADR-0284 status cell only)
- AI records: `.ai/task-cards/TC-477-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0284` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- Phase 3 features (port I/O, `INT`/`SYSCALL` traps, `exec_inject_irq`, cycle/insn counters,
  state snapshot/restore); IVT `#UD` delivery; protected-mode descriptors/paging; 32/64-bit
  segment bases (FS/GS); port `0x92` A20 control; `include/tatum/tatum.h` changes; new CLI
  options; new diagnostic codes; Emscripten/JS/GUI dependencies in `tatum`.
- Hand-editing generated artifacts (`src/lang_cpu_tables.h`/`.c`, `docs/test-cases.md`, `.ai`
  indexes); hand-editing `docs/development-status.md`/`development-log.md` on this daily task
  (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A anatomy spans, Slice B gating/
  CPUID, Slice C segmented/A20), run `python tools/verify.py --only "test_lang_disasm|test_exec|test_tatum_embed"`,
  record the failed check counts in this card and the session, then implement green.
- Cases: anatomy partition/kind coverage and `known = 0` empty fields; gating `EXEC_ERR_UD`
  rollback, CPUID leaf/bit values per profile, create-time NULL validation, reset preservation;
  segmented DS/SS/CS defaults, overrides, A20 wrap, flat-mode unchanged.
- Failure paths: truncated/unknown anatomy, unknown/oversized-profile config, bad `segmented`
  values, pre-486 `cpuid`, out-of-range segmented fetch/data, failed-step rollback.

## Acceptance

- [x] `ADR-0284` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_insn_tables.py` passes (regenerated CPU tables); `check_arch_docs.py` passes;
      `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-anatomy/non-gated/non-segmented paths verified
- [x] Controlled docs bumped once each; zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-477`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`): CPU profile gating/`EXEC_ERR_UD`, `CPUID` leaves,
  segmented real mode/A20, §1.2 non-goal updates, §10 phased plan
- [x] `docs/design-disassembler.md` (`+0.1`): internal anatomy byte-span contract
- [x] `docs/high-level-design.md` (`+0.1`): `tatum_embed` Phase 2 surface, `CpuDef.vendor`
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0284-*.md` + `docs/adr/README.md` (promotion round only; already Accepted 0.2)
- [x] zh-Hans mirrors of the bumped docs synced or baseline-registered

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0284` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: anatomy byte-span API (new struct/function, internal `Ctx`
  recording), CPU profile gating (`EXEC_ERR_UD`, `cpuid` → `i486`) + deterministic `CPUID`
  (leaves 0/1/7/`0x80000000`/`0x80000001`, `CpuDef.vendor` generated from `tools/cpus.dat`),
  opt-in 16-bit `seg << 4` translation with DS/SS/CS defaults, segment overrides and A20 toggle.
- 2026-12-29 confirmation round: owner accepted `ADR-0284` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`); implementation may start.
- 2026-12-29 implementation round (`Done`):
  - TDD red recorded per slice before implementation: Slice A (anatomy) and Slice B
    (profile gating/CPUID) failed at compile/link with the new public/internal symbols missing;
    Slice C (segmented/A20) built and failed 25 checks in `test_exec` and 21 in
    `test_tatum_embed`. Green: targeted `test_lang_disasm|test_exec|test_tatum_embed` all pass;
    full `python tools/verify.py --force` passes gates 8/8 and Debug + Release CTest
    344/344 (expected Windows skips `macho64_e2e`, `elf32_e2e`); `python tests/check_insn_tables.py`
    passes; `python tools/format.py --check` passes after formatting `src/exec.c`.
  - Slice A: `LangDisasmAnat`/`AnatSpan` recording in `Ctx` (only when `anat != NULL`),
    `lang_disasm_one_anatomy` + `lang_disasm_one` delegation, `tatum_embed_disasm_anatomy`,
    public `TATUM_EMBED_ANAT_*` locked by static asserts; `lang_disasm_one` text unchanged
    (existing disasm cases all pass).
  - Slice B: `tools/gen_cpu_tables.py` emits `CpuDef.vendor` (ISA rows 0), regenerated
    `src/lang_cpu_tables.h`/`.c`; `EXEC_ERR_UD = 6` / `TATUM_EMBED_EXEC_UD = 6` with message
    `undefined instruction for configured CPU profile`; mode-baseline + `cpuid -> i486` gate;
    deterministic `CPUID` leaves 0/1/7/`0x80000000`/`0x80000001`; config fields validated at
    create; reset preserves profile/segmented/a20.
  - Slice C: opt-in 16-bit `seg << 4` translation with A20 mask, CS fetch, SS stack, DS/SS
    ModRM defaults, `26/2E/36/3E` overrides (last wins), translated `image_ok`/per-byte data
    bounds, failed steps roll back (also clears internal `step_err` on failure); flat and
    32/64-bit paths unchanged; `set_a20`/`a20` accessors; host memory APIs stay linear.
  - Docs synced: `design-execution-engine.md` 0.10 -> 0.11, `design-disassembler.md`
    0.29 -> 0.30, `high-level-design.md` 0.67 -> 0.68 (English + zh-Hans mirrors aligned),
    `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated.
  - Deviations: (1) `tests/check_insn_tables.py` (outside the card whitelist) needed its
    synthetic 128-bit mask expectation updated to include the new `CpuDef.vendor` initializer
    (`..., 64, 0}`) because the generator's `ISA_DEFS` rows now carry the fourth field;
    (2) `norm_cpu_config` zeroes fields beyond an older `struct_size` so trailing Phase 2
    fields read as zero per ADR-0284 D3; (3) `lang_disasm_one_anatomy` with invalid arguments
    clears `anat->n_fields`.
  - Awaiting owner commit authorization (no implementation commit yet).
