---
title: Current Development Status
doc_id: STATUS
version: 2.311
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-24
category: overview
source_of_truth: true
---

# Current Development Status

> **Snapshot date: 2026-12-24**. This file is a **snapshot of current state** and keeps only facts that are still valid; it is rewritten in full after each batch completes. The complete history lives in [`development-log.md`](./development-log.md) (append-only, **never read whole**; locate with `grep -n '^## '`); for document navigation see [`context-map.md`](./context-map.md); the document map is maintained only by [`index.md`](./index.md).
>
> **Session-start reading (P0)**: **first run** `python tools/check_context_budget.py --boot` (estimates loaded tokens; exit code 1 above 20,000 — if over the limit, report the number to the user first) → all of this file → the latest record under `.ai/sessions/` (check [`INDEX.md`](../.ai/sessions/INDEX.md) first) → use `context-map.md` to locate task-relevant sections → read only 1–3 sections. Never read whole: `development-log.md`, `adr/README.md`, `test-cases.md`, `tools/insns.dat`, `src/lang_*tables.h`, and any generated artifact (for `adr/README.md`, read only the §3 master table to locate entries; digests live in `adr/digests/` volumes); a single `Read` never exceeds 150 lines.

## Current Phase: P29 complete (M1–M3) — joint OS kernel & Ring-3 Shell delivery (tatum-side support); P28 complete; `tatum-nm` Phase 1 delivered (TC-416 / ADR-0262)

- **Completed**: P8 instruction tables; P9/P10 object files (`elf64`/`win64`/`macho64`/`elf32`/ `win32`/`macho32`); P12 disassembler; P13 alignment; P15 `tatum-dbg`; P18 debugging; P19/P20 coverage/audit; P23–P25 `matum` self-hosting (TC-369, TC-371–TC-381; P24 M7 deferred); P26-M1 bare-metal ELF (TC-382 / ADR-0240); P27-M1–M5 `lang` frontend (TC-384–TC-388 / ADR-0241–0243; M4 closed by ADR-0244); P28-M1–M5 `sysretq`, boundary symbols, flat binary, ELF64 `.symtab`/DWARF, ELF64 `.a` (TC-390–TC-394 / ADR-0245–0248); P29-M1–M3 cross-repo receipts, downstream-consumption guard, gap-intake protocol (TC-395–TC-397). Also: `tatum-link`/ `tatum-ar` (ADR-0226/0227), MASM B1–B6 (ADR-0231/0236/0237), OMF (ADR-0223/0225), `tatum-nm` Phase 1 (TC-416 / ADR-0262).
- **Not started**: none in P28; P26-M2 was folded into P28-M3 (ADR-0240 §5 trigger, now complete); the EVEX/NF shapes of the `bt` family were confirmed not to exist (ADR-0189).
- **Deferred**: the `o16`/`o32` prefix-modifies-instruction work stays deferred (ADR-0168 §4); the `o64` standalone prefix was delivered by TC-398 / ADR-0249 (2026-12-18), replacing the temporary `sysretq` alias and restoring the SDM-only naming rule.
- **Next phase**: None committed — P29 (M1–M3, `TC-395`–`TC-397`) is complete; next active items: `tatum-nm` Phase 2 (`.a` traversal and remaining flags) and `matum` gap intake via §3.3. In the architecture remediation plan (11 findings, 7 batches, `TC-417`–`TC-423`), Batches A (`TC-417`) through F (`TC-422`) are complete; Batch G (`TC-423`) remains `Draft` awaiting owner confirmation — see [`plan/architecture-remediation-plan.md`](plan/architecture-remediation-plan.md).

| Date | Card | Content |
| --- | --- | --- |
| 2026-12-24 | TC-422 (Batch F) | Split the six oversized functions into named static helpers along existing seams (L1, finding F-05), bytes and diagnostics unchanged: `asm86_stmt` dispatches per dialect family (name directives, MASM segment words, MASM other words, shared tail); `link_main_run` gains a CLI carrier with parse/validate and one runner per pipeline; `cli_parse_args` splits into short/long option groups and a post-scan validator; `parse_operand` splits into prefix/memory/register/far-pointer/immediate cases; `parse_mem_flat` into term split, register-term and finish helpers; `emit_gpr_form` into width, movabs, prefix/opcode and immediate helpers; new per-dialect precedence cases in `test_lang_asm` (15075 -> 15205 checks); Debug/Release ctest 326/326 |
| 2026-12-24 | TC-421 (Batch E) | Share the object-format read/write primitives in new leaf module `src/objfmt` (L1, finding F-03): little-endian byte-array and `SBuf` writers, OMF variable-length index and COMDEF communal-number decoders; `ar_omf`/`ar_coff`/`ar_elf`/`ar_lib`, `link_image`/`link_omf`/`link_macho_out` and `lang_obj_*` use them instead of local copies, diagnostics unchanged (each caller maps the decoder status to its own code and wording); `test_link_omf` 601 -> 626 checks, `test_ar_lib` 159 -> 165 checks; Debug/Release ctest 326/326; output bytes unchanged (existing unit and end-to-end byte assertions pass) |
| 2026-12-24 | TC-420 (Batch D) | Decouple `tatum-nm` from the linker merge policy and PE writer (L1, finding F-04): extracted the shared object-image primitives and little-endian read/write helpers from `link_merge.c`/`link_pe.c` into new `src/link/link_image.c`; `tatum-nm` now links `link_elf.c`, `link_image.c` and `opts.c` only; `nm_e2e` adds a build-graph assertion on the target source list; output unchanged; Debug/Release ctest 326/326 |
| 2026-12-24 | TC-419 (Batch C) | Extract the shared register/mnemonic vocabulary into the leaf module `src/lang_vocab.{h,c}` (L1, finding F-02): moved `reg_lookup` and the `lang_is_*`/`lang_reg_*` predicates plus the alias/string name tables out of `lang_asm_names.c`/`lang_asm_parse.c`; `lang_asm_names.c` keeps statement prefixes; `theme.c`, `lang_exec_expr.c` and `lang_exec_macro.c` include `lang_vocab.h` instead of `lang_asm.h`; `lang_asm.h` re-exports the vocabulary; `test_theme` 162 -> 166, `test_lang_exec` 385 -> 539 checks; Debug/Release ctest 326/326 |
| 2026-12-24 | TC-418 (Batch B) | Unify the 16-bit and 64/32-bit interpreters in `src/exec.c` into one width-parameterised core (L1, finding F-01): single `exec_step_core`, one flag helper pair, one ModRM decoder (16-bit table + 32/64-bit SIB/disp/RIP-rel), one operand/memory access layer; removed the parallel `exec_step16`/`exec_step_wide` paths (1458 -> 935 lines); fixed `BUG-064` (wide-path 8-bit `MOV`/`C6` stores wrote operand-width bytes instead of 1); `test_exec` 164 -> 248 checks; 500k-iteration differential run vs old code (with BUG-064 corrected) 0 mismatches; Debug/Release ctest 326/326 |
| 2026-12-24 | TC-417 (Batch A) | Align docs with code and add zh-Hans mirror version gate (L1): corrected the `INSN_FORMS` per-unit `static` copy rationale and `lang_exec → lang_asm` dependency in `high-level-design.md` §1; `tests/check_docs.py --mirror-parity` compares mirror `version`/`last_reviewed` with the English source (mirror ahead always error, known-behind in `tests/zh_hans_mirror_baseline.txt`, missing mirror warning only), CTest `mirror_parity`, selftest cases; measured baseline 349 pairs, 129 aligned, 220 behind, 0 ahead, 5 missing |
| 2026-12-24 | TC-416 / ADR-0262 | `tatum-nm` Phase 1 (L3): fifth toolchain component — read-only ELF64/ELF32 `.o` symbol-table listing reusing the `link_elf.c` read path (thin type-map/filter/sort/print layer in `src/nm/`); `-S`/`-g`/`-u`/`-n` flags, GNU `nm`-compatible type letters (ADR-0262 §D4), `NM001`–`NM004`; `nm_e2e` golden test; Debug/Release ctest 325/325 |
| 2026-12-24 | TC-417–TC-423 | Architecture review + remediation plan (L1 planning batch, no code): 11 findings — duplicated 16/64-bit interpreters in `src/exec.c`, three dependency inversions (`theme`/`lang_exec` → `lang_asm`), object-format knowledge duplicated across `link`/`ar`/`lang_obj`, `tatum-nm` linking the PE writer, six oversized functions, one monolithic build library, two monolithic test files, no zh-Hans mirror version gate (217 of 349 mirrored pairs misaligned), stale derived index; plan in [`plan/architecture-remediation-plan.md`](plan/architecture-remediation-plan.md), 7 cards `Draft`; release ctest 325/325 |
| 2026-12-23 | TC-415 | Unify cross-platform Ninja `CMakePresets.json` (`debug`→`build/debug`, `release`→`build/release`) and flat `${CMAKE_BINARY_DIR}/bin` output for all four deliverables (cross-repo handoff from `matum`); `python tools/build.py` & `unit_tests.py` updated; `build-release/` removed; Debug/Release ctest 324/324; `call rax` win64 exit 0 |
| 2026-12-23 | TC-414 | Fix `BUG-062`/`BUG-063` (L0): restrict MASM 8-bit `NOT` truncation to `bits == 16` (`and rax, NOT 7` → `48 83 E0 F8`); fix 64-bit MASM `PROC`/`LOCAL`/`USES` (`rbp`, 8-byte slots, REX.W prologue/epilogue, REX.B `r8`–`r15`); `unit_python` 503; Debug/Release ctest 324/324 |

## Status Highlights (basis for planning)

- **Instruction data**: `tools/insns.dat` 4947 lines / 4243 forms / 1873 mnemonics; `cpus.dat` has 115 `[isa]` keys with a 128-bit capability mask (two words, 128-key ceiling, append-only at the end). Only `x87` and `avx512vl` still lack a `feat` data row. **Coverage gaps must be checked against both the data table and the hand-written dispatch table**: `insn_db_lookup()` consults the table before the hand-written dispatch, so registering in both places shadows the hand-written implementation (ADR-0026 §6).
- **Still handled by the hand-written encoder**: `in`/`out`, descriptor instructions (sgdt/sidt/lgdt/lidt/invlpg, sldt/str/lldt/ltr/verr/verw, smsw/lmsw), string instructions (movs/stos/lods/cmps/scas in b/w/d/q), and the remaining 13 members of the 80286 family. The E-batch assessment concluded that none of the three categories should migrate for now (`design-insn-tables.md` §5).
- **Modes and gating**: `bits 16`/`bits 32`/`bits 64` are all usable, and 8086 / 286 / 386 capability gating is closed at mnemonic level; the 16/32-bit corners have no substantive gaps, and relocation does not exist under the current output formats. A shift count of 1 encoded as `D0`/`D1` is not a gap. Two **equivalent encodings** are deliberately not done (`xchg` register directions, `rep` with the `0x66` bit order), see `syntax-v0.1.md` §9.6.
- **Encoding coverage**: AVX-512 F/BW/DQ/CD/ER/PF and VL gating, and mask/broadcast/rounding decorator permissions, are all verified against the SDM; 13 encoding specifications including VEX/EVEX/REX2/XOP. The disassembler has landed legacy mappings, VEX, and EVEX, with **4** residual text-expressiveness boundaries, all rip-rel (`design-disassembler.md` §8).
- **Dialects and modes**: one pipeline bound to `--syntax` (ADR-0260): `tatum` (default; `#` hygiene + assembler/disassembler), `nasm` (`%` text preprocessor), `masm` and `asm86` (shared MASM text preprocessor); `-E` stops after expansion and `--no-preprocess` assembles pre-expanded text; `--frontend`/`-a`/`--assemble` are removed. Native `tatum` doc comments feed `--emit-doc` (ADR-0253). Diagnostics cover **606 codes with 1667/1667 call sites (100%) carrying a code**, a hard gate.
- **Artifacts**: `tatum` (batch), `tatum-dbg` (interactive front end: `A/D/O/B/W/Q/?`, `R/T/G/E/P/F/C/M/U`), `tatum-link` (linking), `tatum-ar` (archiving: `r` create/merge, `d` delete, `t`/`x`), and `tatum-nm` (read-only ELF64/ELF32 `.o` symbol listing, `-S`/`-g`/`-u`/`-n`).

## Next Steps (recommended order)

1. **Form-level audit closed (Accepted, 2026-12-03)**: all real gaps among 337 candidates gone (final same 10784 / reject 86 / diff 20 / nasm_fail 156); the 86 are NASM-lenient aliases with frozen three-way evidence in `docs/comparison/insn-form-gap-audit-2026-12.md` §1/§11 and ADR-0123/0204/0206. **No open items; do not re-review or fill codes for these 86** (filling AMX 32-bit needs a new ADR overturning §4.2).
2. **REX2 expansion landed**: `R2OK` forms across arithmetic/mov/jmp/call/push/pop/test/imul/div, `mov cr/dr`, unary/shift, `push imm`, `lea`, `shld`/`shrd`/`bt`; EGPR memory, 32-bit addressing, and 8/16-bit names opened (ADR-0184…0188); `{rex2}` vs `{vex}`/`{evex}`/`{nf}` unified as `AS268` (ADR-0190). Details in `development-log.md`.
3. **The `bt` family has no EVEX/NF shapes**: the APX specification Rev 7.0 §3.1.5 promotion list does not include this family; ADR-0189 closes the blank, and the `bt` family is REX2-only (ADR-0185).
4. **The 10 remaining P20 candidates are characterized**: TC-252 judged each one as either an intentional deviation or out of scope, recorded in ADR-0074 §4.2 and locked by the `gap:` labels on the `tc252-*` matrix rows; filling any of them later requires a new ADR/TC with byte-level criteria.
5. **Maintainability**: there are no known equal-length gaps on the instruction-set side; the 4 residual disassembler expressiveness boundaries (all rip-rel) are no longer treated as work items. `lang_asm.c`, `preproc.c`, `lang_obj.c`, `lang_disasm.c`, `lang_exec.c`, and `cli.c` have been split by responsibility (TC-260–TC-265), the duplicated scanners in `config`/`theme` are merged (TC-266), and this round's extraction of the allocator, the UTF-8 encoder, and the two large files has landed (TC-267–TC-270).
6. **16-bit DOS linking (ADR-0219 D5 stage 5)**: `-f omf` and the MZ EXE/`.COM` linking batches 1–8 are landed (ADR-0223 D7–D14: segment base and MZ relocation, `group`/`GRPDEF`, group reordering, `COMDEF`, unique-group common folding, `LIDATA`, Microsoft Library on-demand pulls); the 32-bit OMF writer (ADR-0224) and linker read-in → PE32 (ADR-0225) are both in place; archiving is produced by the standalone tool `tatum-ar` (ADR-0226).
7. **Source formatting is now enforced**: `.clang-format` and `.clang-tidy` live in the repo, `tools/format.py` is the single entry point (`--check`, `--check --staged`, `--tidy`), the pre-commit hook checks only staged C/H files, and `ci.yml` runs the full sweep on a pinned clang-format 23.1.4. Five files are excluded by design: the four generated headers (`diag_codes_table.h`, `lang_cpu_tables.h`, `lang_insn_tables.h`, `lang_asm_reserved.h`) and `nasm_use_pkgs.h`, which embeds NASM `macros/*.mac` verbatim. Rules: `c-coding-style.md` §5, §9.

## Open Items and Known Issues (unclosed items only)

| Item | Current state | Where it went |
| --- | --- | --- |
| 16-bit OMF extensions | `-f omf` with MZ/COM, `SEG`/groups/`COMDEF`/`LIDATA`/library on-demand pulls are in place (ADR-0223); the 32-bit OMF writer (ADR-0224), linker read-in → PE32 (ADR-0225), the archiver `tatum-ar` (ADR-0226/0227), far pointers `LOC=3/11` (ADR-0229), and 32-bit segment base `LOC=13` (ADR-0230) are in place; still not done (non-goals per ADR-0257): 4 GByte segments, group-base `LOC=13`, `LOC=5/6` loader resolution, LE/LX/PharLap; and Mach-O archive members (FR-105); `u`/`q`/`s` and COFF/ELF members are done (ADR-0254/0238/0248) | ADR-0257 (non-goals), ADR-0224/0225/0226/0227/0229/0230/0238/0248/0254 review triggers |
| Optional listing (`-l`) enhancements | Full expansion chains, `%rep` rounds, and `nobits` `res*`/`align` length display are all landed per ADR-0063/0064/0106 | `syntax-v0.1.md` §9.6 |
| E2/E3 migration (if restarted) | Requires dropping the "diagnostics unchanged" premise and updating 6 assertions in step | `design-insn-tables.md` §5 |
| Merging GPR and memory on the EVEX side of `vmovq` | No length difference (the EVEX prefix is a fixed 4 bytes); only the W bit differs | ADR-0042 D4 explicitly declines |
| Memory safety | ASan / UBSan (traps + line attribution) / coverage-guided fuzz (ADR-0105 / TC-145) / structured mutation (TC-148's `LLVMFuzzerCustomMutator`, with TC-149 verifying takeover) / stress baselines are all in place. **Real gaps**: fuzz inputs and ASan cannot be active in the same tree (the local LLVM only has dynamic ASan, and mixing them makes libFuzzer crash spuriously; corpora must be replayed in the ASan tree, see `operations.md`); no leak detection (Windows ASan has no LSan); no input-size ceiling (T-02) | `security-privacy.md` §2; ADR-0055 §6, ADR-0105 §7.2 |
| No hard ceiling on file size / line length | Stress baselines give numbers only, not ceilings; imposing a ceiling would change a config option and the CLI contract (red zone) | `security-privacy.md` §2.1 |
| `tatum-dbg` terminal coverage | Windows Terminal, the legacy conhost main path, the Linux real-terminal checklist 1–13, and the legacy conhost second-terminal same-sequence runs all have receipts (2026-12-05 user receipt "AB both work normally": coloring, line editing, Chinese deletion, paste queuing, history, exit restoration, 6 items + checklist 4/9/10/11–13 normal; terminal name/version not provided); the `auto` fallback / `DB010` / `CL024` real-terminal branches have no test environment (user receipt "C has no test environment", deterministic probe byte evidence still stands) | `operations.md` §3; ADR-0108/0109 |
| Unsupported NASM-dialect items | All recorded one by one per ADR-0074 §4.2: narrow-field `wrt` (`AS256`), 64-bit `[es:…]` (`AS056`), and 10 audit candidates; all 11 bracket pseudo-instructions are supported (TC-294/297/298/299/300); `-O0`/`-O1` are supported per ADR-0213 (TC-301); explicit `word`/`dword`/`qword` sizes for `push imm` are supported per ADR-0214 (TC-302); expressions, disassembly rendering, and round-trip in the default dialect are supported per ADR-0215 (TC-303); `%pragma`, the `wrt` family, ELF bind/visibility, Mach-O `private_extern`, `struc`, and the k-destination form of `vcmpeq_oq*` are done (TC-109/126/128/129/130/254) | ADR-0074 §4.2 |
| 4 disassembler expressiveness boundaries | All are `rip-rel`; the forced EVEX 128/256 forms and the cpu-gating ambiguity are removed by `{evex}` output (ADR-0195) | `design-disassembler.md` §8/§8.1 |
| Disassembler throughput (criteria established) | NFR-08 was established by ADR-0066 and landed in TC-098; the four tiers are now 11.3 / 21.4 / 8.5 / 123.1 MB/s (before: 4.4 / 6.6 / 3.1 / 12.4). The criterion defines the measurement, not a numeric threshold; going further first requires arguing that "output volume is itself the cost" and establishing a new requirement | `requirements.md` NFR-08; ADR-0066; `design-disassembler.md` §8.8; `plan/roadmap.md` |
| Test-environment dependencies | **Linux (Ubuntu 26.04.1 / GCC 15.2.0, measured 2026-12-05)**: Debug/Release full builds have zero errors and CTest is **288/288** in each; 9 NASM/iced cross-checks previously SKIPped for missing dependencies and all Passed once the NASM path/source and iced-x86 were supplied; `lexer_dfa_diff` SKIPs 77 because the user's PATH has no Node (Passed with Node), while `unit_python` / `insn_tables_gen` all Passed. **Windows**: Node v22.23.4 is installed and `lexer_dfa_diff` / `nasm_diff_8086` / `iced_check_8086` all recently **Passed** (SKIP 77 is only the no-Node fallback and did not trigger here); `lexer_diff/corpus.json` containing no `\r` is the intended contract of `diff_lexer_dfa.py` (LF enforced by `.gitattributes`, CRLF normalized before comparison), not a gap. The website demo's 10 interactive examples are now auto-regressed by the CTest `web_demo_smoke` (SKIP 77 when Node < 22 or no browser), so there are no genuine manual items left | Fully automated (SKIP 77 when dependencies are missing) |
| File hygiene | On 2026-12-03, trailing newlines were added to 12 tracked text files (the 4 trailing spaces at the end of `script.js` were stripped as well); 3 are intentionally left alone: `tests/fuzz/corpus/disasm-evex.bin` (binary corpus governed by a byte contract), `docs/adr/0159-amx.md`, and `.ai/sessions/archive/2026-11/SESSION-20261121-02.md` (frozen history; adding a newline would trigger a meaningless version bump). Other clones still on CRLF just need one fresh checkout | Closed |

## Key Numbers (2026-12-24, all values measured by command)

| Metric | Value |
| --- | --- |
| `insns.dat` | 4947 lines; 4243 forms; 1873 mnemonics; 115 capability keys |
| Operand type words / encoding specs | 101 / 13 kinds (VEX, EVEX, SSE, FIXED, X87, GPR, BR, FAR, MOFFS, ENTER, 3DNOW, XOP, REX2) |
| CTest | **326** registered; Debug/Release full `ctest` **326/326** (2 Windows platform skips: `elf32_e2e`, `macho64_e2e`); `web_demo_smoke` passes under `-j 8`, TC-399; `fuzz_short` is registered only in `-DTATUM_FUZZ=ON` clang-cl trees and is not counted |
| Executables | 5: `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm` |
| Unit tests | 32: `test_lang_asm` **15205**, `test_lang_disasm` **11193**, `test_lang_obj` 713, `test_lang_omf` 201, `test_lang_pool` 2029, `test_lang_lexer` 330, `test_lang_parser` 419, `test_directives` 1572, `test_lang_exec` **539**, `test_lineedit` 256, `test_theme` **166**, `test_diag` 133, `test_config` 329, `test_console` 5, `test_exec` **248**, `test_link_coff` 43, `test_link_merge` 43, `test_link_pe` 177, `test_link_elf` **208**, `test_link_elf_dyn` 94, `test_link_macho` 107, `test_link_macho_dyn` 39, `test_link_omf` 626, `test_ar_lib` **165**, and others (per-item definitions in `testing.md`) |
| Python black box | `tatum` **503** cases, `tatum-dbg` 70 cases |
| Diagnostic error codes | **606**; coverage **1667/1667 (100%)**, a hard gate; `error` cannot be suppressed |
| Controlled docs / ID references / ADRs | 355 / 7330 / 262 (plus 1 template and 6 digest volumes; `docs/zh-Hans/` is a translation mirror and is not counted) |
| zh-Hans mirror parity | 349 mirrored pairs: 129 aligned, 220 behind recorded in `tests/zh_hans_mirror_baseline.txt`, 0 ahead; 5 English docs without a mirror (warning only) |
| Requirements / risks | 106 FR + 8 NFR (all have rows in `traceability.md`); 10 RISK (7 active, 3 mitigated) |
| Lexer differential corpus | 107 cases (`tests/lexer_diff/corpus.json`) |
| Memory safety | ASan 3000 rounds with zero findings (`assemble=1970 disasm=1030`); UBSan trap and line-attribution modes never triggered; libFuzzer 20,000 rounds all green; no leak detection (Windows ASan has no LSan) |
| Memory stress | Floor 9.7 MB; source text ×19; 9.9 MB within the `%rep` ceiling; disassembly ×2 |
| Disassembler throughput | `roundtrip` 11.3 MB/s, `known-repeat` 21.4, `random` 8.5, `prefix-dense` 123.1 (median of 5 Release runs; baselines only, no targets) |
| `AGENTS.md` size | 184 lines / 15.9 KB (contract form in ADR-0008; `tools/check_context_budget.py` ceiling is 16 KB) |
| Source formatting | `.clang-format` (LLVM + 4 spaces, `ColumnLimit: 100`, `Attach`) and `.clang-tidy` are tracked; `tools/format.py` manages **148** files, excluding 7 generated/verbatim headers; the first full sweep (2026-12-13) rewrote 122 files (7,281+/9,827−, net −2,546 lines) and CTest stayed 309/309; clang-format pinned at **23.1.4** |

## Build and Test Commands

All platforms (Windows / Linux / macOS) use Ninja single-config presets (`CMakePresets.json`: `debug` → `build/debug/`, `release` → `build/release/`, flat output under `build/<config>/bin/`):

```sh
# Recommended wrapper (auto-locates Ninja & MSVC env on Windows, clears proxies/PYTHONPATH)
python tools/build.py -c both --test

# Equivalent manual preset commands
cmake --preset debug && cmake --build --preset debug
ctest --test-dir build/debug -j 16 --output-on-failure < /dev/null
cmake --preset release && cmake --build --preset release
ctest --test-dir build/release -j 16 --output-on-failure < /dev/null
python tests/check_insn_tables.py
```

Summary mode (recommended; full logs go to `temp/`, look only at the tail on success and the end of
the matching log on failure):

```sh
mkdir -p temp
cmake --build --preset debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# If build rc is non-zero, tail -40 temp/build-debug.log first; do not proceed to ctest
ctest --test-dir build/debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

The build trees are `build/debug/` and `build/release/` at the repository root (no `<Config>/` subdirectory under `bin/`); `unset https_proxy http_proxy` before building and `unset PYTHONPATH` before running Python tests (`operations.md` §3). For environment differences between AI tools / non-interactive shells and login terminals (PATH, Python interpreter, injected shims), see `operations.md` §1.4/§1.5.

## Document Map and Maintenance Rules

- The **document map** is maintained only in [`index.md`](./index.md) §1; for **on-demand location**
  use [`context-map.md`](./context-map.md) (section → line range → size).
- This file is **rewritten in full** after each batch and holds only currently valid facts; the full
  chronicle is appended to `development-log.md`; per-round details go to `.ai/sessions/`; runtime
  numbers must be measured by command before being written (`AGENTS.md` §6).
- Size ceilings are gated by `tools/check_context_budget.py`: this file ≤ 24 KB, a single handoff ≤ 8 KB,
  a single task card ≤ 24 KB.
