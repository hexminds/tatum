---
card_id: TC-475
title: Headless C11 embedding API Phase 1 (tatum_embed target, in-memory asm/disasm, flat-memory ExecCpu and write tracking)
level: L2
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-28
related_adr: [ADR-0281]
related_task: [tatum-playground M1 WASM integration]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-475 Headless C11 Embedding API Phase 1 (`tatum_embed`)

## Goal

A pure C11 consumer (initially `tatum-playground/wasm/` under Emscripten) can link static target `tatum_embed` and include `<tatum/tatum_embed.h>` to:

1. assemble NUL-terminated source in memory to flat binary with `bits` (16/32/64), `org`, `syntax` (`tatum`/`nasm`/`asm86`/`masm`) and optional validated `cpu_profile`, returning original-source-line spans (`line`, `addr`, `byte_offset`, `len`) and structured diagnostics (`level`, `code`, `file`, `line`, `col`, `message`) with no `FILE*` input, temp file, or stderr dependency;
2. disassemble one instruction at `bits` and `base` returning `text`/`len`/`known`/`reason`/`rip_rel`;
3. create and single-step a CPU handle with configurable flat memory (`mem_size >= 64 KiB`, default `0x110000` covering VGA `0xA0000`/`0xB8000`), register/flag/bulk-memory accessors, `halted` state, and per-step coalesced `on_mem_write(user, addr, old_byte, new_byte)` callbacks delivered only on successful steps.

Existing `tatum`/`tatum-dbg` CLIs, output bytes, Goldens, `TatumOptions` ABI, and legacy `exec_init` 64 KiB behavior stay unchanged. Handoff Phases 2 and 3 are **out of scope**.

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals (no JIT, no GUI, no third-party runtime dependency); INV-06 (`file`/`line`/`col` on diagnostics; `col = 0` allowed for unknown per `TatumDiagSink` in `include/tatum/tatum.h`).
- Design: `docs/high-level-design.md` §1; `docs/design-execution-engine.md` §1–§2, §6.2; `docs/design-disassembler.md` (`lang_disasm_one`); ADR-0260 D5 (`syntax` pipeline selection).
- ADR: `ADR-0281` (`Accepted` 2026-12-28 by owner approval; this card `Confirmed` by the same owner confirmation).
- Prior ADRs: `ADR-0052`, `ADR-0053`, `ADR-0058`, `ADR-0056`, `ADR-0095`, `ADR-0112`, `ADR-0269`.
- Upstream request: `tatum-playground` handoff `2026-12-28-tatum-playground-c11-embedding-api.md` §2 (Phase 1); cross-repo reply in `tatum-playground/.ai/inbox/`.

## Change Level and Rationale

`L2`: new public header, new public CMake static target and exported symbols, `EXEC_ERR_MEM_RANGE` appended to internal `ExecResult`, internal refactors in `lang_run.c`/`preproc.c`/`lang_obj.c`. Not `L3`: no charter Non-goal, invariant, or `AGENTS.md` red-line change; no Emscripten/WASM/JS tooling enters `tatum` (Emscripten glue stays in `tatum-playground`).

## Design Proposal (mandatory before coding)

Public types, function signatures, and behavioral rules are specified in `ADR-0281` D2–D6 and are normative here.

1. **Change points and files**
   - `include/tatum/tatum_embed.h` (new): self-contained public header (includes only `<tatum/tatum.h>` and C11 `stdbool`/`stddef`/`stdint`, `extern "C"`), `struct_size` option/config structs + init helpers, `TatumEmbedSpan`/`TatumEmbedDiag`/`TatumEmbedAsmResult`, `TatumEmbedInsn` (`TATUM_EMBED_DISASM_*`), opaque `TatumEmbedCpu` (`TatumEmbedCpuConfig`, `TATUM_EMBED_EXEC_*`, `TATUM_EMBED_REG_*`, `TATUM_EMBED_F_*`), `TatumEmbedMemWriteFn`, and all Phase 1 functions per `ADR-0281`.
   - `src/CMakeLists.txt`: add `add_library(tatum_embed STATIC tatum_embed.c)` with `PUBLIC` link `tatum_pipeline` and `PUBLIC` include `${PROJECT_SOURCE_DIR}/include`, `PRIVATE` include `${CMAKE_CURRENT_SOURCE_DIR}` for internal headers; no changes to other libraries' sources or executables.
   - `src/tatum_embed.c` (new): thin adapter implementing struct-size normalization (accept `0` or `<= sizeof`, reject `> sizeof`), injection-safe preamble (`bits`/`org` plus optional `cpu` formatted from pre-validated canonical `d->name` of `cpu_lookup`/`cpu_isa_lookup`), preproc+lang orchestration for 4 dialects, `Diag` binding with non-NULL collecting sink (line mapping `line <= K → 0`, else `line - K`; sink enforces `max_diags` while counting `n_diags_total`; `Diag.max_errors = 0` internally; restores `diag_bind(prev)` on all exits), disassembly wrapper, and `TatumEmbedCpu` wrapper (owns `ExecCpu` + zeroed heap `mem`, mode-width accessors, bulk bounds-checked memory read/write, reset/load/step/halted, write-callback setter, and compile-time equality assertions for `TATUM_EMBED_DISASM_*`/`TATUM_EMBED_EXEC_*`/`TATUM_EMBED_REG_*`).
   - `src/preproc_internal.h` + `src/preproc.c`: factor `PP` option setup/teardown out of `preproc_run_stream_into` and add `preproc_run_mem_into(const char *src_text, const char *input_name, SBuf *sink_mem, const TatumOptions *opt, int pass, TatumPragmas *pragmas)` feeding a temporary line array into `src_init_lines` and sharing `pp_do_stream`'s context save/restore and `exec_source` call; `sink_mem`-only output, no `FILE*` input or temp files.
   - `src/lang_run.h` + `src/lang_run.c`: extract `lang_run_text`'s assembly core (`lopt`/`aopt` mapping at `src/lang_run.c:249-252,396-420`, `LANG_FMT_BIN`, `LangSrcMap`, `pragmas`) into an internal entry returning `LangRunImage` bytes (via `lang_obj_write_bin_offsets` into `SBuf`, not `outfile_write_binary`) plus an internal mapped-span array (`src_line_of` mapping then `line <= K → omit` else `line - K`; `byte_offset = sec_out_off[sp.sec] + r->b_off` when `len > 0`, else `0`). Refactor `lang_run_image` to call the same core with default options (one loop only); `lang_run_text` file output behavior stays identical. Internal mapped-span struct lives in `src/lang_run.h` (no dependency on public embed header).
   - `src/lang_obj.h` + `src/lang_obj.c`: add `lang_obj_write_bin_offsets(const LangObj *obj, SBuf *out, size_t *sec_out_off)` (`sec_out_off[i]` = byte start in `out` of section `i` bytes, or `SIZE_MAX` if section emits zero bytes; handles `bin_section_align` padding and `nobits`); `lang_obj_write_bin` delegates with `NULL`, output bytes unchanged.
   - `src/exec.h` + `src/exec.c`: add `size_t mem_size`, widen `image_start`/`image_len` to `uint64_t`, add `on_mem_write`/`on_mem_write_user`, inline `step_writes[256]` + `n_step_writes` and `in_step` to `ExecCpu`; append `EXEC_ERR_MEM_RANGE = 5` and `exec_result_message` text; add `bool exec_init_mem(ExecCpu*, int bits, uint64_t org, uint8_t *mem, size_t mem_size)` (`mem_size >= EXEC_MEM_SIZE`, `exec_init` delegates with `EXEC_MEM_SIZE`); make `exec_load_image` honor `mem_size` without `& 0xFFFF` wrap; remove blanket `& 0xFFFF` index masking while keeping 16-bit `IP` wrap; enforce fetch bounds (`image_ok` within loaded range and `< mem_size`, else `EXEC_ERR_TRUNCATED`) and pre-write full-width data bounds `< mem_size` (`EXEC_ERR_MEM_RANGE`, independent of `image_len` so VGA/stack work); `mem_put` returns a failure status on range/log-cap error before touching memory so failed steps leave CPU/memory unchanged; log writes coalesced by address (`old_byte` first, `new_byte` latest) only when `on_mem_write != NULL`, deliver `old_byte != new_byte` on `EXEC_OK` in first-touch order, otherwise restore `old_byte` directly with zero callbacks; re-entrant `exec_step` on `in_step` returns `EXEC_ERR_UNSUPPORTED`; add wide `exec_mem_peek`/`exec_mem_poke`; keep legacy `exec_mem_get`/`exec_mem_set`/`exec_reg_get`/`exec_reg_set` unchanged; update stale 16-bit-only comments.
   - `tests/unit/test_tatum_embed.c` (new) + `tests/unit/test_exec.c` (extended) + `tests/unit/CMakeLists.txt`: register `test_tatum_embed:tatum_embed` in the `foreach` list.
   - `tests/test-cases.cmake` + `docs/test-cases.md` (regenerated via `python tools/gen_test_docs.py`): add `test_tatum_embed` entry and update `test_exec` conditions.
   - `docs/high-level-design.md` (`+0.1`): document `tatum_embed`, `tatum_embed.c`, and `<tatum/tatum_embed.h>` in §1 (`tatum_embed → tatum_pipeline → {tatum_preproc, tatum_asm} → tatum_util`); satisfies `tools/check_arch_docs.py`.
   - `docs/design-execution-engine.md` (`+0.1`): update §1–§2 and §7 for `mem_size`, `EXEC_ERR_MEM_RANGE`, bounds/rollback and write callback semantics (flat model and port/IRQ non-goals unchanged).
   - `docs/adr/0281-headless-c11-embedding-api-phase1.md` + `docs/adr/README.md`: `Proposed → Accepted` only by owner decision (one `+0.1` bump each in promotion commit).
   - `.ai/task-cards/TC-475-*.md`, new `.ai/sessions/SESSION-*.md`, `.ai/handoff-practices.md` (append-only), and `.ai` indexes via `python tools/gen_ai_index.py`.

2. **Approach**
   - One core per concern, thin adapter: `tatum_preproc` (`preproc_run_mem_into`), `tatum_asm` (lang memory core, `lang_disasm_one`, `exec_*`), linked via `tatum_pipeline` — strictly one-way DAG (`tatum_embed` → `tatum_pipeline` → `tatum_preproc` + `tatum_asm` → `tatum_util`); `tatum_preproc` never references `tatum_asm` symbols.
   - `tatum_embed` public interface exposes only `include/` headers; internal `src/` includes are `PRIVATE` (`src/lang_run.h`, `src/preproc_internal.h` included only inside `src/tatum_embed.c`). Emscripten glue compiling with `-I include/` needs only `<tatum/tatum_embed.h>`; raw `emcc` links archives in order `libtatum_embed.a libtatum_pipeline.a libtatum_preproc.a libtatum_asm.a libtatum_util.a`.
   - Lifetime/concurrency: `TatumEmbedAsmResult` owns heap bytes, spans, and `diags[].file`/`message` strings, freed once by `tatum_embed_asm_result_free` (idempotent on zeroed struct). `LangPool` released last (ADR-0037); `pragmas.deps` freed like `pipeline.c:82-85`; `LangAsmSpans` freed via `lang_asm_spans_free`. No new globals; `Diag` binding restored on every path. `in_step` prevents recursive `step` (read-only accessors inside callback remain allowed).
   - Public CPU register semantics (`tatum_embed.c` accesses `ExecCpu` fields directly, bypassing legacy 16-bit `exec_reg_get`/`exec_reg_set`): GPR `0..7`/`14..21` read masked to `bits` width (`high_byte` on `0..3` → `(gpr >> 8) & 0xFF`), write sets `gpr = value & mask(bits)` (32-bit write zero-extends); `IP` (`12`) reads/writes `ip` masked to `bits` width; `FLAGS` (`13`) is 16-bit; `CS..SS` (`8..11`) are `uint16_t`. Avoids `exec_reg_set`'s `uint16_t` cast on `EXEC_IP` (`src/exec.c:956`) and `exec_reg_get`'s 16-bit GPR mask (`src/exec.c:928`) without changing `tatum-dbg`.

3. **Compatibility and impact**
   - `include/tatum/tatum.h`, `TatumOptions`, `tatum_run_*`, CLI flags, stdout/stderr split, exit codes, instruction bytes, and existing CLI Goldens stay unchanged (INV-07, INV-08). `tatum-dbg` keeps legacy `exec_init` (64 KiB) and legacy accessors; `src/dbg.c` needs no source edit.
   - `ExecCpu` layout/size changes (internal header only; consumers `dbg.c`/`test_exec.c` rebuild together). `EXEC_OK..EXEC_ERR_HALTED` keep values `0..4`; `EXEC_ERR_MEM_RANGE = 5`.
   - Generated files touched: `docs/test-cases.md` (via `tests/gen_test_docs.py`, INV-02) and `.ai` indexes via `tools/gen_ai_index.py`. No `diag_codes.def` or instruction-table changes.
   - Controlled doc bumps: one `+0.1` per doc per commit round (`high-level-design.md`, `design-execution-engine.md`, plus ADR/README at promotion). Do **not** hand-edit `docs/development-status.md` or `docs/development-log.md` (TC-474 daily-task rule).

4. **Rejected alternatives and why**
   - `tatum_run_stream` + `tmpfile()`/`fmemopen`: `fmemopen` is not C11 (absent on MSVC), `tmpfile` uses host filesystem, and `tatum_run_stream` returns only `int` (no flat bytes or spans).
   - Wrap `lang_run_image` with text prepending only: `lang_run_image` ignores dialect `lopt`/`aopt` and skips text preproc, diverging from CLI for NASM/MASM/ASM86 (INV-01).
   - Expose `LangRunImage`/`SBuf`/`ExecCpu` directly: leaks `src/` headers and freezes the 6 KiB-expanded `ExecCpu` layout into public ABI.
   - Immediate per-byte callback in `mem_put`: leaks writes from failed steps and intermediate values; commit-only coalesced log is exact and reduces WASM→JS traffic.
   - Remove `lineedit.c` from `tatum_util` or use `--whole-archive`: stripping breaks `tatum-dbg`; whole-archive pulls TTY/editor objects into WASM. Normal archive linking already skips unreferenced `lineedit*.o` (verified by link test).
   - Add `EM` diagnostic codes or fold Phase 2/3 in now: rejected per `ADR-0281` A7 and D1 (`-1` return suffices for C-argument misuse; Phase 2/3 need separate ADRs).

5. **Verification method**
   - **Assembly**: `bits ∈ {16,32,64}` × `syntax ∈ {tatum,nasm,asm86,masm}`; expected bytes hand-derived from SDM Vol.2 and NASM 3.02 encodings and cross-checked against `tatum --syntax=<dialect> -f bin` byte-for-byte (INV-01). Fixtures: `org` (`0x7C00`, `0x400000`), labels, `db`/`dw`/`dd`/`dq`, `cpu 8086` gate failure on 386 code, NASM `%define`/`%macro`/`%rep` and multi-section `section .data align=16` zero padding, MASM `DUP`/segment subset, ASM86 `SEGMENT` subset. Check `span.line` = exact caller line (preamble excluded, macro/`%line` mapping matching listing) and `bytes[byte_offset..+len]` equals statement bytes. Diagnostics carry `file` (`"<embed>"` default), `code` (e.g. `AS094`/`AS095`), `level`, `line`/`col`; `rc == 1` on error, `rc == 0` on warnings-only; `max_diags = 2` → `n_diags == 2` and exact `n_diags_total`; captured `stderr` stays 0 bytes.
   - **C API contracts**: `struct_size` `0`/`sizeof` accepted, `sizeof + 8` → `-1` zeroed result; NULL pointers, `bits = 24`, `syntax = 99`, unknown or newline-containing `cpu_profile` → `-1` with zero diagnostics; `asm_options_init` defaults (`bits = 16`, `max_diags = 0` → 20); zeroed/double free safe; pre-bound sentinel `Diag` restored on return.
   - **Disassembly**: `90`, `B8..` (16/32/64), REX.W `mov`, RIP-relative `lea` match direct `lang_disasm_one` fields; unknown/truncated/prefix-only give `known = 0` and matching `TATUM_EMBED_DISASM_*`; `avail = 0`, `bits = 15`, NULL pointers return `0`.
   - **Flat memory & CPU**: `mem_size = 0x200000` (2 MiB), 32-bit flat code at `org = 0x1000` writing/reading VGA `0xB8000` via `C6 05 <disp32> imm8` / `8B 05 <disp32>` → `0xB8000` changes while `0x8000` (`0xB8000 & 0xFFFF`) stays untouched (catches `& 0xFFFF` masking; in Phase 1's flat model 16-bit `EA`/`SP` stay within `0..0xFFFF` because `seg << 4` is Phase 2, so VGA reachability from 16-bit real-mode code is a Phase 2 deliverable); 16-bit `PUSH`/`POP` and `mov [disp16]` within the 64 KiB window on `mem_size > 64 KiB` work without 64 KiB array truncation; 32/64-bit code at `org = 0x400000` (`mem_size = 16 MiB`) runs `mov`/`movabs`/`add`/`sub`/`cmp`/`jcc`/`call`/`ret` matching SDM flags/registers. Register accessors round-trip `eax`/`ax`/`ah` semantics, `IP > 64 KiB` in 32/64-bit, flags and segments; `hlt` → `halted = 1`, next step → `EXEC_ERR_HALTED` (`4`); `reset` clears `halted` and reloads IP while preserving RAM. Fetch past image → `EXEC_ERR_TRUNCATED`; 2-byte data access at `addr = mem_size - 1` → `EXEC_ERR_MEM_RANGE` with memory/registers/flags/IP unchanged; `load_image` overflow → `-1` with memory unchanged. Legacy `test_exec` 64 KiB cases all pass unchanged.
   - **Write tracking**: byte and word stores emit 1 and 2 callbacks with exact `old_byte`/`new_byte`; same-byte rewrite within one step coalesces; `old == new` store emits nothing; failed step emits zero callbacks and memory unchanged; `load_image` and host `mem_write` emit nothing; callback `NULL` path identical results; read-only access inside callback works; re-entrant `step` returns `EXEC_ERR_UNSUPPORTED`.
   - **Commands**: targeted `python tools/verify.py --only "test_tatum_embed|test_exec"`; full T3 `python tools/verify.py` (Debug + Release CTest, matrix row "编码器/词法/解析器/执行器核心代码"); `python tools/check_arch_docs.py`; `python tools/gen_test_docs.py --check`; `python tools/verify.py --gates-only` after doc-only closeout.

## Files Allowed to Change (whitelist)

Implementation whitelist (unlocked: `ADR-0281` `Accepted` and card `Confirmed` on 2026-12-28):
- `include/tatum/tatum_embed.h`, `src/tatum_embed.c` (new)
- `src/CMakeLists.txt`, `src/preproc.c`, `src/preproc_internal.h`, `src/lang_run.c`, `src/lang_run.h`, `src/lang_obj.c`, `src/lang_obj.h`, `src/exec.c`, `src/exec.h`
- `src/lang_asm.c`, `src/lang_asm.h` (only if internal `sec_off` field needed; prefer untouched via listing records in `lang_run.c`)
- `tests/unit/test_tatum_embed.c` (new), `tests/unit/test_exec.c`, `tests/unit/CMakeLists.txt`, `tests/test-cases.cmake`
- `docs/test-cases.md` (only via `python tools/gen_test_docs.py`), `docs/high-level-design.md`, `docs/design-execution-engine.md`
- `docs/adr/0281-headless-c11-embedding-api-phase1.md` (status promotion only), `docs/adr/README.md` (ADR-0281 status cell only)
- `.ai/task-cards/TC-475-headless-c11-embedding-api-phase1.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` / `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`), `.ai/handoff-practices.md` (append-only)
- `.ai/inbox/` and `../tatum-playground/.ai/inbox/` (new cross-repo receipts only; processed `tatum/.ai/inbox/` ticket removal per protocol)

Draft round whitelist (this session): `docs/adr/0281-headless-c11-embedding-api-phase1.md`, `docs/adr/README.md`, `.ai/task-cards/TC-475-headless-c11-embedding-api-phase1.md`, `.ai/sessions/SESSION-20261228-19.md`, generated `.ai` indexes, `.ai/handoff-practices.md`, new receipt in `tatum-playground/.ai/inbox/`, and removal of processed `tatum/.ai/inbox/2026-12-28-tatum-playground-c11-embedding-api.md`.

## Explicitly Forbidden

- Implementation code before `ADR-0281` is `Accepted` and this card is `Confirmed`; self-promoting ADR/card status; committing/pushing without owner authorization (`AGENTS.md` §8–§9).
- Adding Emscripten/Node/JS/GUI or third-party runtime dependencies to `tatum`; modifying `include/tatum/tatum.h` (`TatumOptions`), `src/dbg.c`, `tools/insns.dat`, or instruction encodings.
- Implementing Phase 2/3 here; `--whole-archive`; hand-editing `docs/test-cases.md` or `.ai` indexes; hand-editing `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_tatum_embed.c` (`test_tatum_embed:tatum_embed`) and `tests/unit/test_exec.c`; cases described in Verification method above.
- TDD red phase (card is `Confirmed` and `ADR-0281` is `Accepted`): first add public/internal headers, CMake target, stub `src/tatum_embed.c` (functions return `-1`/`0`/`NULL`) and stub `exec_init_mem` (returns `false`), and write the new test cases in `tests/unit/test_tatum_embed.c` and `tests/unit/test_exec.c`. Run `python tools/verify.py --only "test_tatum_embed|test_exec"` and confirm both executables build and **fail assertions** (record exact command and failed check counts here and in session) before writing implementation.
- Failure paths: invalid `struct_size`/NULL/bad `bits`/bad `syntax`/newline `cpu_profile`, `AS094`/`AS095`/`cpu` gate failures, `max_diags` truncation, `EXEC_ERR_TRUNCATED`, `EXEC_ERR_MEM_RANGE` straddling boundary, `load_image` overflow, `EXEC_ERR_HALTED`, re-entrant `step`, failed-step rollback with zero callbacks.

## Acceptance

- [~] Red phase: not captured (took over uncommitted WIP with implementation + tests); first observed `python tools/verify.py --only "test_tatum_embed|test_exec"` failed 6/173 checks at `test_tatum_embed.c:141-144` (MASM/ASM86 `org 0x100` fixture assumed 3 bytes; CLI `-f bin` emits 0x100 zero gap + `B8 05 00`) — expectation fixed, `byte_offset = 0x100`
- [x] Green phase: targeted 2/2 (`test_exec`, `test_tatum_embed`); full Debug and Release CTest each 337/337 (expected Windows skips: `macho64_e2e`, `elf32_e2e`)
- [x] Full verification `python tools/verify.py --force`: Debug + Release 337/337, no new warnings from changed files; BUG-076/BUG-077 passed after clean rebuild (bug-log status untouched)
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`; `.ai` indexes regenerated
- [x] `check_arch_docs.py` and `verify.py --gates-only` pass (8/8 gates, budgets within caps)
- [x] `test_tatum_embed` links `tatum_embed` only (public `include/` headers), no `main`/`cli`/`dbg`/lineedit symbols; CLI Goldens unchanged
- [x] Controlled docs bumped once (`high-level-design.md` 0.64, `design-execution-engine.md` 0.10 + zh-Hans mirror, ADR README/ADR-0281 promotion); `development-status.md`/`development-log.md` not hand-edited
- [x] Card `Done`, close-out receipt in `tatum-playground/.ai/inbox/`, session `SESSION-20261228-20` cites `TC-475`
- [ ] Commit `<type>(<scope>): TC-475 ...` — awaiting owner authorization (not committed, not pushed)

## Documents to Sync

- [x] `docs/high-level-design.md` (`+0.1`) and `docs/design-execution-engine.md` (`+0.1`)
- [x] `docs/adr/0281-headless-c11-embedding-api-phase1.md` and `docs/adr/README.md` (owner promotion, one `+0.1` bump each)
- [x] `docs/test-cases.md` (regenerated, exempt from manual version bump)
- [x] `docs/development-status.md` / `docs/development-log.md` — intentionally not hand-edited (TC-474 / `AGENTS.md` §9)

## Actual Changes / Deviations (fill in when done)

2026-12-28 draft round: wrote `ADR-0281` (`Proposed`, `0.1`) and this `Draft` card from the `tatum-playground` handoff (header path, opaque handle, `byte_offset` spans, `line = 0`, commit-only callbacks, flat Phase 1, Phases 2/3 separate ADRs).

2026-12-28 completion (`ADR-0281` 0.2 Accepted, card Confirmed; took over uncommitted WIP):
- Delivered: `include/tatum/tatum_embed.h`, `src/tatum_embed.c`, `tatum_embed` CMake target; `preproc_run_mem_into`, `lang_run_image_opts`, `lang_obj_write_bin_offsets`, `LangAsmSpan.sec_off`; `ExecCpu` configurable flat memory / bounds / rollback / write tracking; `test_tatum_embed.c` + `test_exec.c`; `test-cases.cmake` + `docs/test-cases.md`; `high-level-design.md` 0.64; `design-execution-engine.md` 0.10 (+ zh-Hans mirror 0.10); `.ai` indexes.
- Deviations: (1) `ExecCpu.wrap_64k` preserves legacy `exec_init`/`tatum-dbg` 64 KiB wrap while `exec_init_mem`/embed use strict bounds (documented §2/§2.1); (2) `LangAsmSpan.sec_off` internal field added; (3) zh-Hans mirror updated outside original whitelist (mirror-parity gate); (4) MASM/ASM86 fixture expectation corrected to CLI byte-match (INV-01); (5) clean Debug/Release rebuild needed for stale objects after header layout changes, then 337/337 both.
- Review ticket `.ai/inbox/2026-12-28-tatum-playground-adr0281-review.md` answered in receipt (`code[8]` fits all ≤5-char codes; state snapshot/restore deferred to a future L2 ADR; Phase 2/3 separate ADRs); removed from `.ai/inbox/` after processing.
