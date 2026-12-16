---
title: Current Development Status
doc_id: STATUS
version: 2.263
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: overview
source_of_truth: true
---

# Current Development Status

> **Snapshot date: 2026-12-17**. This file is a **snapshot of current state** and keeps only facts
> that are still valid; it is rewritten in full after each batch completes.
> The complete history lives in [`development-log.md`](./development-log.md) (append-only, **never
> read whole**; locate with `grep -n '^## '`); for document navigation see
> [`context-map.md`](./context-map.md); the document map is maintained only by
> [`index.md`](./index.md).
>
> **Session-start reading (P0)**: **first run** `python tools/check_context_budget.py --boot`
> (estimates loaded tokens; exit code 1 above 20,000 — if over the limit, report the number to the
> user first) → all of this file → the latest record under `.ai/sessions/` (check
> [`INDEX.md`](../.ai/sessions/INDEX.md) first) → use `context-map.md` to locate task-relevant
> sections → read only 1–3 sections. Never read whole: `development-log.md`, `adr/README.md`,
> `test-cases.md`, `tools/insns.dat`, `src/lang_*tables.h`, and any generated artifact (for
> `adr/README.md`, read only the §3 master table to locate entries; digests live in
> `adr/digests/` volumes); a single `Read` never exceeds 150 lines.

## Current Phase: P25 (M2–M3 complete; M1 pending) — `matum` self-hosting hardening & MASM/Win64 gap closure (P24 Windows complete; M7 deferred)

- **Completed**: P8 instruction-table infrastructure; P9/P10 object files (elf64 / win64 / macho64 /
  elf32 / win32 / macho32); P12 disassembler (legacy / VEX / EVEX batches); P13 language alignment
  decision batch; P15 interactive front end `tatum-dbg`; P18 execution and debugging commands; P19
  instruction coverage audit; P20 instruction coverage (including AMX, Key Locker, SHA512/SM3/SM4,
  RAO-INT, future ISA); linker `tatum-link` first PE32+ batch (TC-308 / ADR-0219), ELF64 static and
  glibc dynamic (TC-309 / ADR-0220), Mach-O 64 static and libSystem dynamic (TC-310 / ADR-0221), the
  three 32-bit formats PE32/ELF32/Mach-O 32 (TC-311 / ADR-0222), 16-bit DOS OMF → MZ EXE/`.COM`
  (TC-312 / ADR-0223) plus Microsoft Library on-demand pulls (TC-318), the 32-bit OMF writer (TC-319 /
  ADR-0224), the first seventeen P21 APX batches (TC-230…TC-237, TC-239…TC-251, TC-253), the k-destination
  form of the NASM-dialect `vcmpeq_oq*` (TC-254), three-operand NDS for scalar `vgetexpss/sd` (TC-255),
  three-operand NDS for scalar `vreduce*`/`vrndscale*` and `NOOPT` for scalar `vgetmant*`/`vgetexpsh`
  (TC-256), EVEX 128/256-bit VPCLMULQDQ (TC-257), `{evex}` output for forced EVEX 128/256 forms in the
  disassembler (TC-258), map4 SCC encoding for the APX conditional family `ccmp`/`ctest` (TC-259),
  responsibility-based splitting of `lang_asm.c` and other modules plus memory-primitive cleanup
  (TC-260–TC-272, split list in the table below), AMD FMA4 digitless names (TC-280), wide-data and
  reserved pseudo-instructions (TC-279), 80/128-bit float initializers for `dt/do` (TC-281), the
  AVX-512 general family (TC-275), FP16/AMX/`jmpabs` (TC-276), system/virtualization scope decision
  (TC-277), the sweep for residual VEX blend/3DNow/x87/AVX512BMM (TC-282), form-level audit and
  follow-up filling (TC-283…TC-288), the OMF archiver `tatum-ar` (TC-321 / ADR-0226) with incremental
  operations (TC-322 / ADR-0227), charter capability-table calibration (TC-323 / ADR-0228), OMF far
  pointers `LOC=11`/`LOC=3` (TC-324 / ADR-0229), 32-bit segment base `LOC=13` (TC-325 / ADR-0230),
  MASM completion B1/B2 (TC-326/TC-327 / ADR-0231) and B3 (TC-328), B4 nested `DUP` (TC-329),
  wide-data directives and float literals (TC-330), structures/types (TC-331), and the B5
  procedure model (TC-364), B6 segment models/object output (TC-365 / ADR-0236), Stage 4
  HLL/OPTION/SEH (TC-366 / ADR-0237), MASM CLI/typed data (TC-367), COFF64 `REL32_1..5` and
  `lea` RIP-relative (TC-368), and Phase P23 `matum` full-chain self-hosting support (M1–M4:
  TC-369, TC-371, TC-372, TC-373), P25-M2 MASM x64 audit and `(type PTR [reg]).field` (TC-379 / ADR-0239),
  and P25-M3 linker stress coverage (TC-380: multi-function SEH, COFF long names, dual-lib).
- **Not started**: P25-M1 (downstream regression + docs site sync); the EVEX/NF shapes of the `bt`
  family were confirmed not to exist (ADR-0189).

| Date | Card | Content |
| --- | --- | --- |
| 2026-12-17 | TC-380 | P25-M3 linker stress coverage (L0, test-only): multi-function SEH `.pdata`, COFF long names, static+import dual-lib; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-379 / ADR-0239 | P25-M2 audit (all named targets supported) + `(type PTR [mem]).field` token rewrite in `parse_operand`; win64 bytes ML64-identical (`66 8B 43 02`); diagnostics 1497→1501; Debug/Release ctest 308/308 |
| 2026-12-16 | TC-378 | Added `iretw` (`FIXED.o16.CF`), `iretd` (`FIXED.o32.CF`), and `iretq` (`FIXED.m64.48CF`) to `tools/insns.dat`, regenerating `src/lang_insn_tables.h` (`1873` mnemonics, `4243` forms), `tools/nasm_unimplemented.dat`, and `src/lang_asm_reserved.h` (`459 missing`); added 16/32/64-bit unit tests (`tests/unit/test_lang_asm.c`) and `TestMasmSyntax.test_masm_win64_iretq` (`tests/unit_tests.py`); verified `check_insn_tables.py`, NASM/`iced-x86`, and Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |
| 2026-12-15 | TC-377 | P24-M8 `rom8086` & P24 Windows close-out: verified all 14 `matum/tests/rom8086` cases pass under `tatum --syntax=nasm -f bin` + Bochs (`14/14 PASS`); added `test_rom8086_64k_bios` (`tests/unit_tests.py`), wrote cross-repo handoff `matum/.ai/inbox/TATUM-20261215-rom8086.md`, and marked P24 Windows complete in `docs/plan/roadmap.md` (`v0.174`, M7 deferred) |
| 2026-12-15 | TC-376 | P24-M6 COFF64 COMDAT & large-frame SEH: implemented COMDAT `Selection` deduplication (`src/link/link_coff.c`, `NODUPLICATES` → `LK004`), moved PE `> 96` section check to emitted count `n` (`src/link/link_pe.c`), and added `UWOP_ALLOC_LARGE`, `.SAVEREG`, and `.SETFRAME` unwind codes (`src/lang_asm_internal.h`, `src/lang_asm_masm_proc.c`); regenerated `docs/diagnostics.md` (`1497/1497`); added `test_comdat()` and large-frame `PROC FRAME` E2E (`pe64_e2e.py`); verified Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |
| 2026-12-15 | TC-375 / BUG-057 | Fixed Windows `IO007` under `CreateProcessA` / minimal env: added `tatum_tmpfile()` & `tatum_tmpfile_near()` (`src/outfile.h`, `src/outfile.c` using `GetTempPathA` → `dirname(hint)` → `"."` + `FILE_FLAG_DELETE_ON_CLOSE`) replacing all 3 `tmpfile()` calls (`src/preproc.c`, `src/preproc_stdmac.c`); added `test_tmpfile_minimal_env` (`tests/unit_tests.py`) and verified Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |
| 2026-12-15 | TC-374 / ADR-0238 | P24-M5 COFF `.lib` static archives & import libraries: added COFF `.obj` scanning (`src/ar/ar_coff.c`, `AR008` on OMF/COFF mix), extracted `link_add_import()` (`src/link/link_import.c`), implemented `link_lib_resolve_coff()` (`src/link/link_lib.c`: COFF `.obj` pulling + short-import headers) and PE `-l` `.lib` lookup (`src/link/link_main.c`); added `test_coff_lib`, `test_coff_scan`, `ar_e2e.py` COFF64 E2E; verified Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |
| 2026-12-15 | TC-373 | P23-M4 close-out: added `test_pdata_seh()` (`tests/unit/test_link_pe.c`), updated `link_pe64_e2e` in `tests/test-cases.cmake` and regenerated `docs/test-cases.md` (310 cases), marked Phase P23 Complete in `docs/plan/roadmap.md` (`v0.172`); verified Debug/Release `test_link_pe`, `link_pe64_e2e`, `test_docs_sync` and all doc/budget gates |
| 2026-12-15 | TC-372 | P23-M3 PE32+ SEH & `SECTION` reloc: added `LANG_R_COFF_ADDR32NB` (`src/lang_obj.h`, `src/lang_obj_coff.c`), emitted `SizeOfProlog` and 3 `.pdata` `ADDR32NB` relocations for `PROC FRAME` (`src/lang_asm_masm_proc.c`), preserved `.pdata`/`.xdata` read-only (`0x40000040`) and emitted PE32+ `DataDirectory[3]` (`src/link/link_coff.c`, `src/link/link_pe.c`), mapped `LINK_R_SECTION` to 1-based output index, verified `RtlLookupFunctionEntry` E2E (`tests/link/pe64_e2e.py`) and Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |
| 2026-12-15 | TC-371 | P23-M2 SDK-free DLL linking audit & fix: unified bare `-l <name>.dll` suffix stripping in `resolve_dll()` (`src/link/link_main.c`) across OMF and COFF/PE, freed `dlls[n_dlls]` on COFF/PE load error, added `-l kernel32.dll` E2E check (`tests/link/pe64_e2e.py`), verified SDK-free `matum` `stage2.exe` fixed-point (`rc=0`, `stage2.asm == stage1.asm`) and Debug/Release `ctest -E "^web_demo_smoke$"` (308/308) |


## Status Highlights (basis for planning)

- **Instruction data**: `tools/insns.dat` 4940 lines / 4240 forms / 1870 mnemonics; `cpus.dat` has 115
  `[isa]` keys with a 128-bit capability mask (two words, 128-key ceiling, append-only at the end).
  Only `x87` and `avx512vl` still lack a `feat` data row. **Coverage gaps must be checked against both
  the data table and the hand-written dispatch table**: `insn_db_lookup()` consults the table before
  the hand-written dispatch, so registering in both places shadows the hand-written implementation
  (ADR-0026 §6).
- **Still handled by the hand-written encoder**: `in`/`out`, descriptor instructions
  (sgdt/sidt/lgdt/lidt/invlpg, sldt/str/lldt/ltr/verr/verw, smsw/lmsw), string instructions
  (movs/stos/lods/cmps/scas in b/w/d/q), and the remaining 13 members of the 80286 family. The E-batch
  assessment concluded that none of the three categories should migrate for now
  (`design-insn-tables.md` §5).
- **Modes and gating**: `bits 16`/`bits 32`/`bits 64` are all usable, and 8086 / 286 / 386 capability
  gating is closed at mnemonic level; the 16/32-bit corners have no substantive gaps, and relocation
  does not exist under the current output formats. A shift count of 1 encoded as `D0`/`D1` is not a
  gap. Two **equivalent encodings** are deliberately not done (`xchg` register directions, `rep` with
  the `0x66` bit order), see `syntax-v0.1.md` §9.7.
- **Encoding coverage**: AVX-512 F/BW/DQ/CD/ER/PF and VL gating, and mask/broadcast/rounding
  decorator permissions, are all verified against the SDM; 13 encoding specifications including
  VEX/EVEX/REX2/XOP. The disassembler has landed legacy mappings, VEX, and EVEX, with **4** residual
  text-expressiveness boundaries, all rip-rel (`design-disassembler.md` §8).
- **Language front ends**: the `lang` front end (lexer / parser / executor / assembler / disassembler)
  and preproc (NASM and MASM dialects) form a dual front end; diagnostics cover **568 codes with
  1501/1501 call sites (100%) carrying a code**, a hard gate.
- **Artifacts**: `tatum` (batch), `tatum-dbg` (interactive front end: `A/D/O/B/W/Q/?`,
  `R/T/G/E/P/F/C/M/U`), `tatum-link` (linking), and `tatum-ar` (archiving: `r` create/merge, `d`
  delete, `t`/`x`).

## Next Steps (recommended order)

1. **Form-level audit closed (Accepted, 2026-12-03)**: all real gaps among 337 candidates gone (final
   same 10784 / reject 86 / diff 20 / nasm_fail 156); the 86 are NASM-lenient aliases with frozen
   three-way evidence in `docs/comparison/insn-form-gap-audit-2026-12.md` §1/§11 and ADR-0123/0204/0206.
   **No open items; do not re-review or fill codes for these 86** (filling AMX 32-bit needs a new ADR
   overturning §4.2).
2. **REX2 expansion landed**: `R2OK` forms across arithmetic/mov/jmp/call/push/pop/test/imul/div,
   `mov cr/dr`, unary/shift, `push imm`, `lea`, `shld`/`shrd`/`bt`; EGPR memory, 32-bit addressing,
   and 8/16-bit names opened (ADR-0184…0188); `{rex2}` vs `{vex}`/`{evex}`/`{nf}` unified as
   `AS268` (ADR-0190). Details in `development-log.md`.
2. **The `bt` family has no EVEX/NF shapes**: the APX specification Rev 7.0 §3.1.5 promotion list does
   not include this family; ADR-0189 closes the blank, and the `bt` family is REX2-only (ADR-0185).
3. **The 10 remaining P20 candidates are characterized**: TC-252 judged each one as either an
   intentional deviation or out of scope, recorded in ADR-0074 §4.2 and locked by the `gap:` labels on
   the `tc252-*` matrix rows; filling any of them later requires a new ADR/TC with byte-level criteria.
4. **Maintainability**: there are no known equal-length gaps on the instruction-set side; the 4 residual
   disassembler expressiveness boundaries (all rip-rel) are no longer treated as work items.
   `lang_asm.c`, `preproc.c`, `lang_obj.c`, `lang_disasm.c`, `lang_exec.c`, and `cli.c` have been split
   by responsibility (TC-260–TC-265), the duplicated scanners in `config`/`theme` are merged (TC-266),
   and this round's extraction of the allocator, the UTF-8 encoder, and the two large files has landed
   (TC-267–TC-270).
5. **16-bit DOS linking (ADR-0219 D5 stage 5)**: `-f omf` and the MZ EXE/`.COM` linking batches 1–8 are
   landed (ADR-0223 D7–D14: segment base and MZ relocation, `group`/`GRPDEF`, group reordering,
   `COMDEF`, unique-group common folding, `LIDATA`, Microsoft Library on-demand pulls); the 32-bit OMF
   writer (ADR-0224) and linker read-in → PE32 (ADR-0225) are both in place; archiving is produced by
   the standalone tool `tatum-ar` (ADR-0226).
6. **Source formatting is now enforced**: `.clang-format` and `.clang-tidy` live in the repo,
   `tools/format.py` is the single entry point (`--check`, `--check --staged`, `--tidy`), the
   pre-commit hook checks only staged C/H files, and `ci.yml` runs the full sweep on a pinned
   clang-format 23.1.4. Five files are excluded by design: the four generated headers
   (`diag_codes_table.h`, `lang_cpu_tables.h`, `lang_insn_tables.h`, `lang_asm_reserved.h`) and
   `nasm_use_pkgs.h`, which embeds NASM `macros/*.mac` verbatim. Rules: `c-coding-style.md` §5, §9.

## Open Items and Known Issues (unclosed items only)

| Item | Current state | Where it went |
| --- | --- | --- |
| 16-bit OMF extensions | `-f omf` with MZ/COM, `SEG`/groups/`COMDEF`/`LIDATA`/library on-demand pulls are in place (ADR-0223); the 32-bit OMF writer (ADR-0224), linker read-in → PE32 (ADR-0225), the archiver `tatum-ar` (ADR-0226/0227), far pointers `LOC=3/11` (ADR-0229), and 32-bit segment base `LOC=13` (ADR-0230) are in place; still not done: 4 GByte segments, group-base `LOC=13`, `LOC=5/6` loader resolution, LE/LX/PharLap, `u`/`q`/`s`, and COFF/ELF/Mach-O members | ADR-0224/0225/0226/0227/0229/0230 review triggers |
| Optional listing (`-l`) enhancements | Full expansion chains, `%rep` rounds, and `nobits` `res*`/`align` length display are all landed per ADR-0063/0064/0106 | `syntax-v0.1.md` §9.7 |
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

## Key Numbers (2026-12-11, all values measured by command)

| Metric | Value |
| --- | --- |
| `insns.dat` | 4946 lines; 4240 forms; 1870 mnemonics; 115 capability keys |
| Operand type words / encoding specs | 101 / 13 kinds (VEX, EVEX, SSE, FIXED, X87, GPR, BR, FAR, MOFFS, ENTER, 3DNOW, XOP, REX2) |
| CTest | **309** (309/309 in both Debug and Release; `elf64_e2e`, `elf32_e2e`, and `macho64_e2e` SKIP as 77 on Windows; `masm_pp_e2e` is new in TC-328); `fuzz_short` is registered only in `-DTATUM_FUZZ=ON` clang-cl trees and is not counted |
| Executables | 4: `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar` |
| Unit tests | 31: `test_lang_asm` **14809**, `test_lang_disasm` **11175**, `test_lang_obj` 713, `test_lang_omf` 201, `test_lang_pool` 2029, `test_lang_lexer` 264, `test_lang_parser` 251, `test_directives` 1564, `test_lang_exec` 146, `test_lineedit` 256, `test_theme` 162, `test_diag` 133, `test_config` 329, `test_console` 3, `test_exec` 164, `test_link_coff` 27, `test_link_merge` 19, `test_link_pe` 77, `test_link_elf` 66, `test_link_elf_dyn` 94, `test_link_macho` 107, `test_link_macho_dyn` 39, `test_link_omf` 601, `test_ar_lib` 107, and others (per-item definitions in `testing.md`) |
| Python black box | `tatum` 455 cases, `tatum-dbg` 70 cases |
| Diagnostic error codes | **568**; coverage **1501/1501 (100%)**, a hard gate; `error` cannot be suppressed |
| Controlled docs / ID references / ADRs | 318 / 6499 / 239 (plus 1 template and 5 digest volumes; `docs/zh-Hans/` is a translation mirror and is not counted) |
| Requirements / risks | 103 FR + 8 NFR (all have rows in `traceability.md`); 9 RISK (7 active, 2 mitigated) |
| Lexer differential corpus | 100 cases (`tests/lexer_diff/corpus.json`) |
| Memory safety | ASan 3000 rounds with zero findings (`assemble=1970 disasm=1030`); UBSan trap and line-attribution modes never triggered; libFuzzer 20,000 rounds all green; no leak detection (Windows ASan has no LSan) |
| Memory stress | Floor 9.7 MB; source text ×19; 9.9 MB within the `%rep` ceiling; disassembly ×2 |
| Disassembler throughput | `roundtrip` 4.7 MB/s, `known-repeat` 7.2, `random` 3.4, `prefix-dense` 13.1 (median of 5 Release runs; baselines only, no targets) |
| `AGENTS.md` size | 174 lines / 12.9 KB (contract form in ADR-0008; `tools/check_context_budget.py` ceiling is 16 KB) |
| Source formatting | `.clang-format` (LLVM + 4 spaces, `ColumnLimit: 100`, `Attach`) and `.clang-tidy` are tracked; `tools/format.py` manages **132** files, excluding 5 generated/verbatim headers; the first full sweep (2026-12-13) rewrote 122 files (7,281+/9,827−, net −2,546 lines) and CTest stayed 309/309; clang-format pinned at **23.1.4** |

## Build and Test Commands

Windows: `cmake`/`ctest` are not on PATH, so use the versions bundled with Visual Studio 18:

```sh
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CTEST="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
"$CMAKE" --build build --config Debug
"$CTEST" --test-dir build -C Debug --output-on-failure
"$CMAKE" --build build --config Release
"$CTEST" --test-dir build -C Release --output-on-failure
python tests/check_insn_tables.py
```

Linux / macOS (single-config generators; Release needs its own tree `build-release/`):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Debug
ctest --test-dir build -C Debug -j 8 --output-on-failure < /dev/null
cmake --build build-release --config Release
ctest --test-dir build-release -C Release -j 8 --output-on-failure < /dev/null
```

Summary mode (recommended; full logs go to `temp/`, look only at the tail on success and the end of
the matching log on failure):

```sh
mkdir -p temp
"$CMAKE" --build build --config Debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# If build rc is non-zero, tail -40 temp/build-debug.log first; do not proceed to ctest
"$CTEST" --test-dir build -C Debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

The build directory is always `build/` at the repository root; `unset https_proxy http_proxy` before
building and `unset PYTHONPATH` before running Python tests (`operations.md` §3). For environment
differences between AI tools / non-interactive shells and login terminals (PATH, Python interpreter,
injected shims), see `operations.md` §1.4/§1.5; with single-config generators on Linux, Release uses
a separate `build-release/` tree.

## Document Map and Maintenance Rules

- The **document map** is maintained only in [`index.md`](./index.md) §1; for **on-demand location**
  use [`context-map.md`](./context-map.md) (section → line range → size).
- This file is **rewritten in full** after each batch and holds only currently valid facts; the full
  chronicle is appended to `development-log.md`; per-round details go to `.ai/sessions/`; runtime
  numbers must be measured by command before being written (`AGENTS.md` §6).
- Size ceilings are gated by `tools/check_context_budget.py`: this file ≤ 24 KB, a single handoff ≤ 8 KB,
  a single task card ≤ 24 KB.
