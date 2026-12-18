---
title: Current Development Status
doc_id: STATUS
version: 2.278
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: overview
source_of_truth: true
---

# Current Development Status

> **Snapshot date: 2026-12-18**. This file is a **snapshot of current state** and keeps only facts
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

## Current Phase: P29 planned — joint OS kernel & Ring-3 Shell delivery (tatum-side support); P28 complete

- **Completed**: P8 instruction tables; P9/P10 object files (`elf64`/`win64`/`macho64`/`elf32`/
  `win32`/`macho32`); P12 disassembler; P13 alignment; P15 `tatum-dbg`; P18 debugging; P19/P20
  coverage/audit; P23–P25 `matum` self-hosting (TC-369, TC-371–TC-381; P24 M7 deferred);
  P26-M1 bare-metal ELF (TC-382 / ADR-0240); P27-M1–M5 `lang` frontend (TC-384–TC-388 /
  ADR-0241–0243; M4 closed by ADR-0244); P28-M1–M5 `sysretq`, boundary symbols, flat binary,
  ELF64 `.symtab`/DWARF, ELF64 `.a` (TC-390–TC-394 / ADR-0245–0248). Also: `tatum-link`/
  `tatum-ar` (ADR-0226/0227), MASM B1–B6 (ADR-0231/0236/0237), OMF (ADR-0223/0225).
- **Not started**: none in P28; P26-M2 was folded into P28-M3 (ADR-0240 §5 trigger, now
  complete); the EVEX/NF shapes of the `bt` family were confirmed not to exist (ADR-0189).
- **Deferred**: the `o64` standalone prefix (recorded in `plan/roadmap.md` §12, after P28) replaces
  the temporary `sysretq` alias and restores the SDM-only naming rule; it needs an ADR with the next
  free number after ADR-0248.
- **Next phase**: P29 ([`plan/p29-os-kernel-shell-support.md`](./plan/p29-os-kernel-shell-support.md)) — tatum-side support for the joint OS kernel & Ring-3 Shell phase; M1–M3 not started.

| Date | Card | Content |
| --- | --- | --- |
| 2026-12-18 | TC-394 / ADR-0248 | P28-M5 (L2): `tatum-ar` handles ELF64 `ET_REL` members and writes GNU/SVR4 archives (single `/` index, `//` name/\n long names, `name/` or `/offset` fields, mixed kinds `AR008`); `tatum-link -l` on static ELF64 falls back from `.so` to `lib<name>.a` and pulls referenced members to a fixed point (`LK014`/`LK030`); six diagnostic descriptions generalized, no new codes; `test_ar_lib` 159, `test_link_elf` 208; Debug/Release ctest pass |
| 2026-12-17 | TC-393 / ADR-0247 | P28-M4 (L2): opt-in `-g`/`--emit-symtab` on `tatum-link` for static ELF64 — merged `.symtab`/`.strtab` (null first, local then global, real names, final VMAs, `sh_link`→`.strtab`, `sh_info`=first non-local) plus non-alloc `.debug_*` passthrough (concatenated, `sh_addr=0`, `R_X86_64_64/32` fields relocated to final VMAs); default output byte-identical (separate `link_elf_build_debug` path); `-g` with `-l`/ELF32/PE/Mach-O/OMF/`--oformat=binary` rejected (LK009 exit 2); `test_elf64_emit_debug`/`test_elf64_emit_debug_off` added, `test_link_elf` 178 checks; Debug/Release `test_link_elf` pass |
| 2026-12-17 | TC-392 / ADR-0246 | P28-M3 (L2): `--oformat=binary` flat image for static ELF64/32 & COFF64/32 — sections laid out `.text`→`.rodata`/`.rdata`→`.data`→`.bss` from `--image-base` (default 0) with `file_off == rva`, `.bss` omitted from the file; repeatable `--section-first` forces a named section to offset 0 (Multiboot2 magic verified); ADR-0245 boundary symbols resolve unchanged; `-l`/`--dynamic-linker`/`--subsystem`/`--lma-base`/Mach-O/OMF rejected (LK009 exit 2), missing `--section-first` section (LK009 exit 1); unit 85 checks + `bin_e2e` structural all-host; Debug/Release ctest 310/310 |
| 2026-12-17 | TC-391 / ADR-0245 | P28-M2 (L2): nine boundary symbols (`__image_start`, section ranges, `_end`/`__kernel_end`) resolved after layout in static ELF64/32 and PE32+/32 with `PROVIDE` semantics (`synth` flag; user definition wins; zero-length ranges for absent sections; no CLI, no new code); import resolver skips candidates; unit checks 139 (ELF) / 177 (PE); e2e ELF64+PE64; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-390 | P28-M1 (L1): `sysretq` registered as `FIXED.m64.480F07` (`48 0F 07`, 64-bit only; bare `sysret` stays `0F 07`), superseding the TC-046 SDM-only naming convention per PLAN-P28 §3 M1; audit confirmed all eight 64-bit FPU/XSAVE rows present and closed the `xrstor64` test gap; asm/disasm round-trip tests; `test_lang_asm` 14907, `test_lang_disasm` 11193; 1874 mnemonics / 4244 forms; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-389 / ADR-0244 | P27-M4 closed (decision-only): `#ident(...)` hygienic identifier synthesis not included — `#local` + `#for` covers per-expansion names, no consumer for per-iteration synthesis (matum corpus: zero `%+`/`%%`/`&`/`LOCAL`); design frozen in ADR-0244 Appendix A with review triggers; docs only, CTest unchanged at 308 |
| 2026-12-17 | TC-388 | P27-M5: single-definition `lang_*_tables.{c,h}`, `PP.out_mem` + `SBuf` pipeline sink + `lang_run_text()` (no temp file), `LangIr.max_stmts` / `EX068` / `exec_list()` stop; early quiet lex pass retained (lex-stage `LX…` remap); `test_lang_exec` 305; 584 codes / 1554/1554; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-387 / ADR-0243 | P27-M3 `lang` operand categories (`reg`/`mem`/`imm`, macro-only `PA026`, `EX064`–`EX066`, verbatim `LVAL_TOKENS`) + predicates (`is_reg`/`is_mem`/`is_imm`, `EX067`), shared `lang_operand_classify()` over `lang_cpu_tables`; `test_lang_parser` 396, `test_lang_exec` 296, `TestLangOperandCategories` 5/5, `tests/unit_tests.py` 492; 583 codes / 1555/1555; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-386 / ADR-0242 | P27-M2 `lang` `#macro` expansion-chain pool (`LangExpNode`/`exp_id`), `lang_asm` `EX015`/`PP105` notes, `-l` `#name (file:line)` chains, shared DWARF/CodeView `lang_ir_debug_line` call-line mapping, cross-file macro `def_file` attribution; `test_lang_exec` 174, `test_lang_asm` 14899, `TestLangMacroExpansionChain` 4/4 + ELF/CodeView row tests; 578 codes / 1545/1545; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-385 / ADR-0241 | P27-M1b `lang` `#import "<path>" [as alias]` (idempotent canonical cache, `EX059`–`EX063`, `home_scope` closure) + `SCOPE` `::` token/DFA; `test_lang_lexer` 330, `test_lang_parser` 322, `TestLangImportNamespaces` 5/5; 578 codes / 1543/1543; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-384 / ADR-0241 | P27-M1a `lang` frontend `#include "<path>"` (AST-level inclusion, `-I` search, `--max-include` / `EX057`, child-file `LangIrStmt.file` attribution in `lang_asm`/`-l`, `EX058` include trace) and `--frontend=lang -M` Makefile dependency output; `test_lang_parser` 271, `test_lang_exec` 150, `TestLangIncludeAndDeps` 6/6; diagnostics 572 codes / 1515/1515; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-382 / ADR-0240 | P26-M1 bare-metal ELF kernel linking: `--image-base`/`--lma-base` width overflow guard (`LK008`), `--lma-base` VMA/LMA split for static ELF (`PT_LOAD p_paddr = lma_base + offset`), high-half base regression lock; `test_link_elf` 117/117, `elf64_e2e` structural all-host PASS; diagnostics 1501→1506; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-381 | P25-M1 downstream regression + site sync (L0): Release rebuilt, `matum` 326/326, L1/L2 fixed point, SDK-free link, site deployed |
| 2026-12-17 | TC-380 | P25-M3 linker stress coverage (L0, test-only): multi-function SEH `.pdata`, COFF long names, static+import dual-lib; Debug/Release ctest 308/308 |
| 2026-12-17 | TC-379 / ADR-0239 | P25-M2 audit (all named targets supported) + `(type PTR [mem]).field` token rewrite in `parse_operand`; win64 bytes ML64-identical (`66 8B 43 02`); diagnostics 1497→1501; Debug/Release ctest 308/308 |



## Status Highlights (basis for planning)

- **Instruction data**: `tools/insns.dat` 4950 lines / 4244 forms / 1874 mnemonics; `cpus.dat` has 115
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
  and preproc (NASM and MASM dialects) form a dual front end; diagnostics cover **584 codes with
  1577/1577 call sites (100%) carrying a code**, a hard gate.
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

## Key Numbers (2026-12-17, all values measured by command)

| Metric | Value |
| --- | --- |
| `insns.dat` | 4950 lines; 4244 forms; 1874 mnemonics; 115 capability keys |
| Operand type words / encoding specs | 101 / 13 kinds (VEX, EVEX, SSE, FIXED, X87, GPR, BR, FAR, MOFFS, ENTER, 3DNOW, XOP, REX2) |
| CTest | **311** registered; Debug/Release `ctest -E "^web_demo_smoke$"` 310/310; `elf32_e2e` and `macho64_e2e` SKIP as 77 on Windows (`elf64_e2e` runs its structural and CLI checks on all hosts); `masm_pp_e2e` is new in TC-328; `fuzz_short` is registered only in `-DTATUM_FUZZ=ON` clang-cl trees and is not counted |
| Executables | 4: `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar` |
| Unit tests | 31: `test_lang_asm` **14907**, `test_lang_disasm` **11193**, `test_lang_obj` 713, `test_lang_omf` 201, `test_lang_pool` 2029, `test_lang_lexer` 330, `test_lang_parser` 322, `test_directives` 1564, `test_lang_exec` **174**, `test_lineedit` 256, `test_theme` 162, `test_diag` 133, `test_config` 329, `test_console` 3, `test_exec` 164, `test_link_coff` 43, `test_link_merge` 19, `test_link_pe` 155, `test_link_elf` **208**, `test_link_elf_dyn` 94, `test_link_macho` 107, `test_link_macho_dyn` 39, `test_link_omf` 601, `test_ar_lib` **159**, and others (per-item definitions in `testing.md`) |
| Python black box | `tatum` **487** cases, `tatum-dbg` 70 cases |
| Diagnostic error codes | **584**; coverage **1577/1577 (100%)**, a hard gate; `error` cannot be suppressed |
| Controlled docs / ID references / ADRs | 328 / 6749 / 248 (plus 1 template and 6 digest volumes; `docs/zh-Hans/` is a translation mirror and is not counted) |
| Requirements / risks | 103 FR + 8 NFR (all have rows in `traceability.md`); 9 RISK (7 active, 2 mitigated) |
| Lexer differential corpus | 107 cases (`tests/lexer_diff/corpus.json`) |
| Memory safety | ASan 3000 rounds with zero findings (`assemble=1970 disasm=1030`); UBSan trap and line-attribution modes never triggered; libFuzzer 20,000 rounds all green; no leak detection (Windows ASan has no LSan) |
| Memory stress | Floor 9.7 MB; source text ×19; 9.9 MB within the `%rep` ceiling; disassembly ×2 |
| Disassembler throughput | `roundtrip` 4.7 MB/s, `known-repeat` 7.2, `random` 3.4, `prefix-dense` 13.1 (median of 5 Release runs; baselines only, no targets) |
| `AGENTS.md` size | 174 lines / 12.9 KB (contract form in ADR-0008; `tools/check_context_budget.py` ceiling is 16 KB) |
| Source formatting | `.clang-format` (LLVM + 4 spaces, `ColumnLimit: 100`, `Attach`) and `.clang-tidy` are tracked; `tools/format.py` manages **136** files, excluding 7 generated/verbatim headers; the first full sweep (2026-12-13) rewrote 122 files (7,281+/9,827−, net −2,546 lines) and CTest stayed 309/309; clang-format pinned at **23.1.4** |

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
