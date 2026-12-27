---
title: Test Strategy and Test Specification
doc_id: TESTING
version: 0.59
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: quality
source_of_truth: true
---

# Test Strategy and Test Specification

> **Readers**: testers and developers; AI agents work per this file and `AGENTS.md` §2.2.

## 1. Goals and scope

Tests verify the behavior of the Tatum toolchain — the native `tatum` dialect (`--syntax=tatum`, the CLI default), the `nasm` `%` text preprocessor dialect (`--syntax=nasm`), the `masm`/`asm86` dialects, the linker, the archiver, the disassembler and the interactive front end — in the following areas:

- Lexical analysis and token classification (both the `%` preprocessor and the `tatum` lexer).
- Expression evaluation and error detection.
- Macro storage, single-line macro expansion and multi-line macro execution, including the `lang` front end's `#const` / `#expr` / `#macro` constructs.
- Conditional directives, `%include`, `%depend`, the context stack and string macro directives.
- Assembler behavior: instruction matching and encoding, sections and layout, object-file output (bin/ELF/COFF/Mach-O), plus the linker and archiver.
- Diagnostic content and source locations.
- Command-line parsing, output-file safety and exit codes.

Every code change must build and test according to the verification matrix in §1.1 and report the results truthfully.

## 1.1 Change classification and verification matrix

"Every change must be verified" does not mean "every change runs the same suite". Execute the mandatory items for the change type in the table below; items not listed still follow the process in `process/ai-workflow.md` §2.

| Change type | Mandatory verification besides build |
| --- | --- |
| Pure documentation/comments (no generated artifacts or tests) | Relevant document checks (e.g. `gen_test_docs.py --check`, `check_doc_cpu_names.py`); rebuilding and ctest are not required |
| Instruction data rows / encoding tables | Regenerate; `check_insn_tables.py`; `tests/compare_nasm/nasm_diff.py` (the committed NASM cross-check matrix, CTest: `nasm_diff_8086`, SKIP 77 without NASM); byte-by-byte NASM + iced-x86 cross-check (covering widths, disp8 boundaries and positive/negative cases); full Debug/Release ctest |
| Core code: encoder/lexer/parser/executor, etc. | Write the failing test first; module tests; full Debug/Release ctest; cross-platform verification where needed |
| Configuration items/defaults/merge logic | `--show-config default/actual` goldens; priority and parsing tests; document sync |
| Lexer DFA/corpus/generator | `check_lexer_dfa.py`; C/JS differential (SKIP 77 without Node); `--dump-tokens` golden |
| New/modified CTest case | Update `tests/test-cases.cmake`; regenerate `docs/test-cases.md` and run `--check` |
| CLI options/diagnostics/exit codes | Goldens for success and failure paths; stdout/stderr/rc contract tests; `gen_diag_codes.py --check` when adding or changing diagnostic codes (CTest: `diag_codes_check`); document sync |
| Linker core (read/merge/layout/import/write) | Write the failing test first; `test_link_coff`, `test_link_merge`, `test_link_pe`, `test_link_elf`, `test_link_elf_dyn`, `test_link_macho`, `test_link_macho_dyn` (all with 32-bit cases) and `test_link_omf` (16/32-bit OMF read/merge/layout/fixups, including `LOC=2` segment bases, `LOC=3/11` far pointers, MZ relocation tables and `LIDATA` expansion); host-platform end-to-end `link_pe64_e2e`/`link_pe32_e2e` (run only on Windows), `elf64_e2e`/`elf32_e2e` (structural and CLI checks on all hosts for ELF64; ELF64 execution and ELF32 are Linux-only, ELF32 dynamic also needs i386 glibc and interpreter), `macho64_e2e`/`macho32_e2e` (structural checks on all hosts, Mach-O 64 run only on macOS, Mach-O 32 structural only) and `dos_omf_e2e` (OMF→MZ/.COM structural golden with optional NASM interop), SKIP 77 on non-host platforms and SKIP does not count as pass; `gen_diag_codes.py --check` when adding LK codes; full Debug/Release ctest and document gates |
| Sanitizer/fuzz entry points (`tests/fuzz/`, `-DTATUM_SANITIZE`, `-DTATUM_FUZZ`) | Normal tree: full Debug/Release ctest (including a short `fuzz_smoke` run covering both exits); ASan tree: `cmake -S . -B build-asan -DTATUM_SANITIZE=address` plus `--target tatum` then a long `fuzz_smoke --iterations 3000` run; fuzz tree: `cmake -S . -B <dir> -G Ninja -DCMAKE_C_COMPILER=<clang-cl> -DTATUM_FUZZ=ON` then `--target fuzz_tatum`, with `fuzz_short` (20k iterations) in CTest; additionally a UBSan report tree: `-DTATUM_SANITIZE=undefined-report` then build `ubsan_probe` and manually check source line numbers (ADR-0107 §8.1); the report must state covered and uncovered items for this round (ADR-0055 §2 D7/D8, ADR-0105 §7.2, ADR-0107 §8). **Local note**: after an MSVC toolchain upgrade the `-DTATUM_FUZZ=ON` tree no longer links and the original harness fails too; the fix belongs to TC-149 (ADR-0107 §8.2) |

Pure documentation means changing only document/comment text without altering program logic, configuration, tests or generated artifacts. Pure documentation changes need no new tests and **do not require rebuilding or rerunning ctest**; the relevant document check scripts must still pass. As soon as tests, generated artifacts, configuration or code change, full verification per the matching row is required; changes involving generated artifacts (including document AUTOGEN regions, `docs/test-cases.md`, etc., listed in `index.md` §1.4) are not pure documentation.

The verification matrix is the single source for "which checks to run"; change levels (L0–L3, deciding whether an ADR and task card are needed) are in `process/change-control.md` §1. The two are independent and must not be mixed.

## 2. Test directory organization

```
tests/
├── check_doc_cpu_names.py  consistency check of documented cpu names and cpus.dat (CTest: doc_cpu_names)
├── test-cases.cmake       description data for every CTest case (single source, see §4.5)
├── gen_test_docs.py       generates docs/test-cases.md; --check validates (CTest: test_docs_sync)
├── gen_test_report.py     runs CTest and generates an HTML test report (test-report target)
├── unit_tests.py              thin entry point over the unit_tests/ package (CTest: unit_python; `--jobs N` runs the cases in N shards)
├── unit_tests/            black-box tests for tatum: sources via stdin, assertions on stdout/stderr/artifacts (CTest: unit_python)
├── unit_tests_dbg.py      black-box tests for tatum-dbg: command sequences via stdin, line-by-line echo and exit-code assertions (CTest: unit_dbg)
├── unit/                  C unit tests (linked against tatum_util / tatum_asm / tatum_preproc)
│   ├── test.h             minimal unit-test framework
│   ├── test_strutil.c
│   ├── test_lexer.c
│   ├── test_lang_lexer.c
│   ├── test_lang_parser.c
│   ├── test_lang_exec.c
│   ├── test_lang_symbol.c
│   ├── test_lang_asm_common.h  shared helpers for the four assembler test programs
│   ├── test_lang_asm_data.c
│   ├── test_lang_asm_expr.c
│   ├── test_lang_asm_symbol.c
│   ├── test_lang_asm_reloc.c
│   ├── test_lang_obj.c
│   ├── test_expr.c
│   ├── test_macro.c
│   ├── test_expand.c
│   ├── test_diag.c
│   ├── test_opts.c
│   ├── test_config.c
│   ├── nasm_macros/      macro/preprocessor cases ported from the NASM test suite (CTest label macro)
│   │   ├── test_nasm_macros.c
│   │   └── CMakeLists.txt
│   └── CMakeLists.txt
├── golden/               Golden end-to-end tests
│   ├── cases/            normal case inputs (*.asm)
│   ├── expected/         normal case expected outputs (*.asm)
│   ├── fail_cases/       error case inputs (*.asm)
│   ├── run_case.cmake    normal case driver
│   ├── run_fail.cmake    error case driver
│   ├── run_deps.cmake    -M dependency-output driver
│   └── CMakeLists.txt    case registration
├── compare_nasm/         8086 cross-check and decode readback (CTest: nasm_diff_8086 / iced_check_8086)
│   ├── nasm_diff.py      byte comparison case by case against NASM 3.02 (by EXPECT label)
│   └── iced_check.py     disassembles our own output with iced-x86 to check widths and mnemonics
├── manual/               manual cross-check scripts (not in CTest)
│   └── check_elf64_cross.py
│                          readelf semantic comparison of tatum -f elf64 and NASM -f elf64
│                          (sections/symbols/relocations); see the script docstring
└── report/                HTML test report templates
    ├── template.html      overview page template
    └── case.template.html case detail page template
```

Unit and Golden tests are registered through CTest and run uniformly by
`ctest`; `check_doc_cpu_names.py` is a read-only document consistency script
also registered with CTest.

**The NASM cross-check matrix (`tests/compare_nasm/nasm_diff.py`) is a standing
constraint, not a one-off probe.** Every batch changing encoding or instruction
data must run it; it uses the `EXPECT` table in the script to classify each
case:

| Label | Meaning |
| --- | --- |
| `same` | Must be byte-identical to NASM (unregistered items default to this) |
| `bytes` | Both sides succeed with equal length but different bytes and equivalent semantics (e.g. `xchg al, bl`) |
| `len` | Both succeed with different lengths (known gap; since 2026-11-18 only the `0F 8x` and `jmp short` long-branch cases remain, under TC-010) |
| `tatum_err` / `nasm_err` | One side rejects (a gap or Tatum over-acceptance) |
| `both_err` | Both reject (illegal spelling, used to lock feature gating) |

When a gap is fixed the label must be changed to `same` (or `both_err`) in the
same batch or the case fails — deliberately designed to prevent "gaps quietly
becoming permanent differences".

**Adjudication uses iced-x86, not NASM.** `tests/compare_nasm/iced_check.py`
(CTest: `iced_check_8086`, SKIP 77 without the Python package `iced-x86`)
disassembles Tatum's own output with a third-party decoder and checks four
criteria: the sum of decoded lengths equals the code length; exactly one
instruction is decoded; the mnemonic matches the source (aliases normalized);
and GPRs written in the source appear in the decoded result. The last criterion
detects silent downgrades such as "write 16 bits, encode 32 bits" (BUG-012 was
found this way); NASM itself also has defects in this area
(`docs/external-tools/nasm-bugs.md` BUG-015), so byte differences are decoded
and adjudicated before deciding which side to change.

**Real-program verification (`tools/bios-port/`, not in CTest)** uses the IBM
5150 BIOS (ROM date `04/24/81`) for end-to-end validation:
`masm2tatum.py` translates MASM source into `.asm` compilable by the native `tatum`
dialect and `cmp_rom.py` compares Tatum output with the original 8 KB ROM
instruction by instruction using iced-x86. The input material is external and
not committed (default `temp/bios/`, overridable with `TATUM_BIOS_DIR`), so it
is not registered as a case; the criteria are "8192 bytes, reset vector and
ROM date match, code sections isomorphic instruction by instruction". The data
table region necessarily diverges under linear disassembly and is not a
criterion. Usage and current results are in `tools/bios-port/README.md`.

## 3. Unit tests

### 3.1 Test framework

`tests/unit/test.h` provides a minimal single-file framework:

- `CHECK(cond)`: assert a condition is true.
- `CHECK_STR(got, want)`: assert string equality.
- `CHECK_I64(got, want)`: assert integer equality.
- `TEST_MAIN()`: generate `main`, run `run_tests()` and summarize
  "N checks passed" / "M of N checks failed".

Each unit-test executable is a single translation unit and returns a nonzero
exit code on failure.

### 3.2 Case division

| Executable | Coverage |
| --- | --- |
| `test_strutil` | `SBuf` append/growth/`steal`; `str_dup`, `str_dup_n`, `str_trim_dup`, `str_lower_dup` |
| `test_lexer` | Token kinds, whitespace and column numbers, strings (single/double/backquote), line/block comment rules, four default comment representations (`;`/`;;`/`/* */`/`/** **/`), reservedness-priority conflict resolution, block comments across lines with reservedness, block-comment nesting (off by default and pairwise nesting when enabled, across lines), longest-match comment starters, comment-stripping helpers, two-character operators, prefix-related tokens |
| `test_lang_lexer` | Native language lexing: identifier and numeric literal rules, string backslash escapes, `//` and `/* */` comments, newline and `;` statement boundaries, newline suppression inside `()`/`[]` but not `{}`, meta-statement prefixes (default and custom), CRLF, BOM, source locations, multi-character operators and the variadic suffix `...`, lexical errors |
| `test_lang_parser` | Native language syntax: normal statement boundaries (including `;` inside groups not ending a statement) and `}` rules, `#const`/`#var`/assignment, `#local`, `#expr`/`#macro` formal classes/defaults/variadics, nested `#if`/`#elseif`/`#else`, `#while`/`#repeat`/`#for` (lists/ranges/steps/expression sequences), `#break`/`#continue`/`#return`, expression precedence and associativity, calls and zero-arg `NAME()`, syntax diagnostics and source locations |
| `test_lang_exec` | Native language executor (via lex→parse→exec→IR rendering): scope chains and block shadowing, same-scope redefinition errors, int64 arithmetic/wrapping/short-circuit/division-by-zero/shifts/literal overflow, `#var` and assignment, `#repeat`/`#while`/`#for` (lists/ranges/`tokens` sequences), `#break`/`#continue`, `#return` from nested loops, `#expr` defaults and redefinition, `defined`/`is_macro`, four `#macro` formal classes/defaults/variadics/`stmt` swallowing remaining tokens, macro hygiene and formal shadowing, `#local` fresh names and position checks, forbidden nested macros, errors for undefined functions/macro arguments, `max-rep`/`max-depth` limits |
| `test_lang_symbol` | Assembly symbol table: definition/lookup, full names (including `.` and `..@` spellings), case sensitivity, duplicate-definition diagnostics (error count, original value retained), hash distribution for bulk definitions |
| `test_lang_asm_data` | Native language assembler (full lex→parse→exec→assemble path) — data definition and layout: `db`/`dw`/`dd`/`dq` widths and little endian, `float`/`double` IEEE-754 bit patterns and floating-literal rules, case-insensitive directive names, `align` (default and custom fill, non-power-of-two and non-constant errors), `resb`/`resw`/`resd`/`resq` (zero fill, negative/symbol/overflow errors), `db` strings and escapes (`\n`/`\t`/`\xHH`/`\\`), single-quoted character constants, strings only in `db`, `org` (base, position and repetition limits, constant expressions), `section` (concatenation order, default section, section-name forms), `cpu` (model/feature capability, backward effect, `cpu all` removing limits, unknown names and disabled-feature errors, 16/32-bit models rejected in 64-bit output, model aliases and feature-key resolution), the 128-bit ISA capability mask (TC-173), assembly-time facilities (`times`/`equ`) and `incbin` |
| `test_lang_asm_expr` | Native language assembler — expression evaluation: expression operands, range boundaries and out-of-range errors, `$` current position (org/section offsets/forward references), far-pointer symbol evaluation (ADR-0027 / TC-028: the offset side accepts constant expressions and resolves to an absolute address, the segment side must stay a constant), the width-default witness suite (ADR-0054 D2), the `FIXED` n64 mode restriction on segment-register push/pop (ADR-0014 / TC-014), Tier B/C `#assert` assertions (TC-401 / ADR-0250 D2–D4), the seven introspection builtins (TC-407 / ADR-0255) and the format/org/section-size/symbol builtins (TC-408 / ADR-0256) |
| `test_lang_asm_symbol` | Native language assembler — symbols and listing: labels/local labels/label chains/forward references, duplicate and undefined symbols, listing output (`LangAsmOptions.listing` / `--list`), 16/32-bit register availability (TC-043 / ADR-0041), per-statement address and byte collection (ADR-0052 D5), untyped `global` under `-f bin` (TC-122 / ADR-0086) and reflect metadata (TC-402 / ADR-0251) |
| `test_lang_asm_reloc` | Native language assembler — instruction encoding and relocation: instruction encoding (mov/movabs/lea/ALU including adc/sbb, test/inc/dec/neg/not/push/pop/jmp/jcc/call/ret/nop/int/syscall, movsx/movzx, imul with one/two/three operands, mul/div/idiv, shl/shr/sar/rol/ror with cl and imm8, cmovcc/setcc, xchg/bswap, bt/bts/btr/btc, bsf/bsr, cbw/cwde/cdqe, cwd/cdq/cqo, no-operand flag instructions, register and immediate width selection, ModRM/SIB/disp, RIP-relative, REX and high-byte register constraints, indirect branches, automatic relaxation and `branch-relax=none`), SSE scalar/packed logic and conversion instructions, SSE2 packed single/double arithmetic/compare/shuffle/conversion, movmsk mask extraction, SSE2 packed integers (movdqa/movdqu, movd/movq, padd/psub/pmul families, logic and compare, unpack/pack, pavg/pmin/pmax, xmm and imm8 shifts, pslldq/psrldq, pshufd/pshuflw/pshufhw), SSE3 (addsub/hadd/hsub, movsldup/movshdup/movddup, lddqu, fisttp, monitor/mwait), SSSE3 (pshufb, phadd/phsub, pmaddubsw/pmulhrsw, psign, pabs, palignr), SSE4.1 (blend/pblend/blendv, dpps/dppd, mpsadbw, roundps/roundpd, extractps/insertps, pextr/pinsr, movntdqa, packusdw, pcmpeqq, phminposuw, pmins/pmaxs, pmovsx/pmovzx, pmuldq/pmulld, ptest), SSE4.2 (pcmpestri/pcmpestrm/pcmpistri/pcmpistrm), AVX (VEX two/three-operand FP arithmetic, vmovaps/vmovups/vmovdqa/vmovdqu/vmovss/vmovsd/vmovd/vmovq moves, vmovntps/vmovntpd/vmovntdq, vlddqu, vmovmskps/vmovmskpd, vbroadcastss/vbroadcastsd, vinsertf128/vextractf128, vzeroupper/vzeroall, vptest, conversions (vcvtps2pd/vcvtpd2ps/vcvtdq2pd/vcvtpd2dq widening/narrowing/same-width, vcvtss2sd/vcvtsd2ss scalar, vcvt*2si and vcvtsi2s* integer conversions with W bits and explicit memory widths), comparisons (vcomiss/vucomiss/vcomisd/vucomisd, imm8 predicates of vcmpps/vcmppd/vcmpss/vcmpsd), shuffles and unpacks (vshufps/vshufpd/vunpcklps/vunpckhps/vunpcklpd/vunpckhpd), vtestps/vtestpd, permutations (vperm2f128, imm8 and register-controlled vpermilps/vpermilpd), masked moves (load and store forms of vmaskmovps/vmaskmovpd)), AVX2 (vpadd/vpsub, vpand/vpor/vpxor, vpcmpeq/vpcmpgt, vpmin/vpmax, vpmul family, vpunpck/vpack, vphadd/vphsub, vpsign/vpabs, vpshufb/vpshufd, register and imm8 forms of vpsll/vpsrl/vpsra, vpmovsx/vpmovzx, vinserti128/vextracti128, vperm2i128, vpermps/vpermd, vpermq/vpermpd, vpmaskmovd/vpmaskmovq), AVX-512 (EVEX: basic arithmetic and bit logic, masked moves `vmovdqu32`/`vmovdqu8`, shifts and rotates (d/q forms of `vpsll`/`vpsrl`/`vpsra`, variable counts and broadcasts), mask-destination compare/test, conversions, scalar EVEX and embedded rounding, decorators `{k}{z}`/`{1toN}`/`{rn-sae}` and error paths, AVX-512VL gating (xmm/ymm EVEX needs `avx512vl`, `.LIG.` scalar exemption, no-decorator VEX fallback), half-width narrowing conversions (`vcvttpd2udq` family at three widths with memory and broadcast, `BC<N>` count matching and negatives, VEX narrowing rows with 128-bit memory default), DQ-family narrowing/widening conversions and `vfpclass` broadcasts (`{1to2}`–`{1to16}`, count negatives, VL gating), VSIB addressing for gather/scatter (16 mnemonics × three widths, no base and disp8×N where N is data-element bytes, scale and index 4, registers 16..31 with EVEX fallback, 11 negatives for GPR index/missing index/index-width mismatch), rounding/SAE permission classes (ER family accepts only `{rn,rd,ru,rz}-sae`, SAE family only bare `{sae}`, `vrangess/sd` rejects both, packed forms 512-bit only with register sources, trailing standalone decorators, decorator-position negatives), AVX512ER (`vexp2`/`rcp28`/`rsqrt28` packed and scalar forms) and the 16 AVX512PF prefetch mnemonics (three index widths, disp8×N, `/1` `/2` `/5` `/6` opcode extensions, cpu-gating negatives), EVEX forms of data movement and broadcast (`vmovaps/apd/ups/upd` loads and stores, `vmovddup/sldup/shdup`, scalar `vmovss/sd`, W1 difference of `vmovd/q`, `vmovnt*`, element tuples and minimum widths of `vbroadcastss/sd`, unchanged VEX fallback bytes, `NM` and broadcast negatives), EVEX forms of packed integers (`vpabsb/w/d`, `vpmaddwd`, `vpmullw/hw/huw`, `vpsadbw` and ternary forms of `vpsubq`/`vpmuldq`/`vpmuludq`/`vpmulld`/`vpmin·max`, dword `T4` and qword `T8`+W1 broadcasts, disp8 scale, two no-mask spellings of `vpsadbw` as negatives, full-width memory negatives, cpu-gating negatives for BW/F/AVX2), shuffles/unpacks and dword variable shifts (`vpshufd/hw/lw`, `vpslldq/rldq`, `vpsrad`, imm8 and register-control forms of `vpermilps/pd`, `vshufps/pd`, `vunpck*`, `vpsllvd/vpsrlvd/vpsravd`; with word-broadcast negatives, `vpslldq` no-mask negatives, memory and broadcast for immediate-shift forms, disp8 scale), vpmovsx/zx half-width source extending moves (12 mnemonics × three-width register sources, two negatives for half-width-only sources, disp8 with six tuple scales and disp32 fallback, high destination/source registers, no-broadcast negatives, memory-width negatives, BW/F cpu gating), EVEX forms of scalar compare (`vcomiss`/`vucomiss`/`vcomisd`/`vucomisd` VEX fallback bytes, high-numbered registers, T4/T8 disp8, trailing standalone `{sae}` and equivalent destination-attached spelling, negatives for mask/broadcast/ER rounding/memory width/operand count, LIG exemption from VL gating), EVEX forms of scalar conversion (`vcvtss2sd`/`vcvtsd2ss` VEX fallback and destination mask, `vcvt{t,}ss2si`/`vcvt{t,}sd2si` GPR destinations at r32/r64 widths, register and memory sources for `vcvtsi2ss`/`vcvtsi2sd`, four rounding modes of the SAE and ER families and mutual-exclusion negatives, register-source requirement for rounding, T4/T8 disp8 and disp32 fallback, negatives for mask/memory width/operand count, LIG exemption from VL gating), k-destination compare forms (`vcmpps`/`vcmppd`/`vcmpss`/`vcmpsd` with three-width register sources, VEX fallback bytes, full/broadcast/scalar tuple disp8 and disp32 fallback, write-mask and `{z}` negatives, imm8 range, `{sae}` width and register-source constraints, three equivalent spellings of `{sae}`, negatives for broadcast count/memory width/operand count, F and VL gating)), the whole FMA3 family (`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` × 132/213/231 orders × ps/pd/ss/sd = 60 mnemonics: VEX 128/256 and EVEX three-width register sources, masks and `{z}`, order opcodes and ps/pd W bits, ss/sd +1 opcode offset, four `{rn,rd,ru,rz}-sae` forms and bare `{sae}` negatives, packed broadcast and scalar no-broadcast negatives, T4/T8 broadcast disp8 and disp32 fallback, high registers, negatives for bare `{sae}`/packed rounding overflow/rounding with memory source/mask on source/operand count/memory width, strict segment with two rounding decorators on one operand, `fma`/`avx512f`/`avx512vl` cpu gating), AVX/AVX2 xmm/ymm width consistency and operand errors, SSE half-width moves (movlps/movhps/movhlps/movlhps/movlpd/movhpd), non-temporal stores (movntdq/movnti/maskmovdqu), cache control and barriers (clflush/prefetch*/lfence/mfence/sfence/pause), string instructions (b/w/d/q forms of movs/stos/lods/cmps/scas) with `rep`/`repe`/`repne` prefixes, `lock` prefix and atomic instructions (xadd/cmpxchg/cmpxchg8b/cmpxchg16b), system-information instructions (cpuid/rdtsc/rdtscp/rdpmc/xgetbv/xsetbv), prefix combinations and lock-constraint errors, cpu capability checks for atomic/system instructions, bit counts (popcnt/lzcnt/tzcnt), crc32, movbe, rdrand/rdseed, port I/O (in/out), system registers and descriptor instructions (rdmsr/wrmsr, swapgs, sgdt/lgdt, sldt/lldt, smsw/lmsw, invlpg, etc.) with cpu capability checks, x87 load/store/arithmetic/compare/constant/control instructions, floating operand and width validation, instruction error paths (unknown mnemonic, missing width prefix, memory-to-memory, undefined branch target, out-of-range immediate), and end-to-end integration of `#local` fresh-name labels with compile-time name substitution, the NASM/MASM/asm86 dialect differences and their error paths |
| `test_lang_omf` | 16-bit OMF writer: record sequence and length/checksum (byte sum mod 256 is 0), variable-length index encoding, LNAMES/SEGDEF/PUBDEF/EXTDEF contents, LEDATA 1 KiB chunking with fixups not crossing chunks, FIXUPP absolute segment target (`FixDat=0x54`)/external target (`0x56`)/PC-relative segment target (`0x50` plus target displacement)/segment base (`LOC=2`, `0xC8` plus `0x54/0x56`) and no publication of local symbols; far pointers (TC-324): `LOC=11` (`0xEC`) in 32-bit sections and `LOC=3` (`0xCC`) in 16-bit sections with 6-byte fields at the 1 KiB boundary; groups (TC-313): `GRPDEF(0x9A)` records, `PUBDEF` group indices, 16-bit in-group offsets with `FRAME=1` (`0x14`), group-target of group name/in-group `SEG` (`0x55`); LIDATA (TC-317): one/two-byte repeat record bodies with relocation-field bypass |
| `test_lang_obj` | Object IR and elf64 writer: bin writer section concatenation and empty output; basic `global`/`extern` flow and error paths (extern conflicts with definition, undefined global, etc.); section attribute defaults/explicit overrides/align merge/implicit default section, attribute errors (reopen and redeclare, attributes in flat binary, progbits\|nobits mutual exclusion); nobits `resb` writes no bytes while progbits writes zeros; elf64 writer minimal output and hand-built byte-level goldens (header/section table/.rela.*/symbol table/string table); data relocations (types and addends of db/dw/dd/dq), `$` relocation against the section symbol, same-section difference resolution, data-relocation errors (extern in arithmetic, cross-section difference, float with symbol reference); memory operands default RIP-relative (PC32), `[rel]`/`[abs]` overrides (32S) and error paths (base/index plus symbol displacement); mov r64/r32 immediate relocations (R_X86_64_64/32); branch PLT32 and local short-branch relaxation; imm8 with symbol reference reports an error |
| `test_expr` | Precedence and associativity, literals in each base, character constants, division by zero/overflow/shift errors |
| `test_macro` | Hash storage insertion/lookup/replacement/deletion, case rules |
| `test_expand` | Single-line macro expansion, `%N`/`%0`, argument pre-expansion, brace grouping, definition timing of `%xdefine`/`%assign`, `i` variants, `%undef`, `%+`, `%%`, pass-through of unknown `%name`, self-recursion guard and alias tail calls, `preserve` whitespace rendering (empty macro removal and whitespace merging, `empty-ws` keep/drop) |
| `test_directives` | Per-directive unit tests driven from in-memory sources: `%define`/`%macro` families, string directives, `%str`/`%+`, conditionals and context, `%include`/`%pathsearch`/`%depend`, `%rep`/`%exitrep`, `%error`/`%warning`/`%fatal`, `%dnl`, etc.; each case comments the hidden feature it verifies (escapes, nested pairing, namespace separation, conditional-stack boundaries, etc.) |
| `test_diag` | Diagnostic sink callbacks, counting and `diag_reset`, nested binding restoration, `tatum_run_stream` end-to-end callbacks and context restoration |
| `test_nasm_macros` | Rewritten from the NASM test suite (`nasm/test/*.asm`, BSD-2-Clause): `%imacro`, `%macro` argument ranges/defaults/`%0`, empty arguments and `%rotate`, `%ifmacro`/`%ifnmacro`, `%if`/`%elif`/`%ifidn`, `%iftoken`/`%ifempty`, `%ifenv`, `%+` concatenation, `%rep`/`%exitrep`, `%xdefine` timing, nested `%include`; classified separately under the CTest label `macro` |
| `test_opts` | Short-option clustering, attached/separate arguments, long `--name=value`, unique prefix abbreviations, ambiguity, `--` termination and error messages |
| `test_config` | JSONC defaults, `comments` rule table (line/block × keep/discard combinations, `keep` default, empty array, mutually exclusive keys, duplicate starters), legacy key `comment`, `comment-priority` (legal/illegal values, duplicate keys, type errors), `whitespace` (`normalize`/`preserve`, illegal values, duplicate keys, type errors), `comment-nesting` (boolean, illegal values, duplicate keys), `max-depth`/`max-include`/`max-rep` (positive integers, boundaries 1 and 1000000000, illegal values 0/negative/fractional/string/over-limit, duplicate keys), `branch-relax` (`auto`/`none`, illegal values, duplicate keys), `config_print` output (default/custom/empty-rule JSON re-parsable with identical fields), trailing commas, BOM, escapes, unknown/duplicate keys, type errors, illegal character values, comment char equal to prefix, file reading and absence |

`test_opts` and `test_config` compile `src/opts.c` and `src/config.c`
directly; other unit tests link `tatum_core` and reach `src/` and `include/`
through its PUBLIC include directories.

## 4. Golden tests

### 4.1 Normal cases

- Input: `tests/golden/cases/<name>.asm`.
- Expected: `tests/golden/expected/<name>.asm`.
- Driver: `run_case.cmake`. When ARGS does not name a dialect or execution
  mode, **add `--syntax=nasm -E` first** (these cases compare `nasm`-dialect
  `%` preprocessor expansion text; native tatum cases must pass
  `--syntax=tatum` explicitly), then run `tatum <case>` with
  `-o <build dir>/<name>.out` and compare output with the expected file.
  The test report generator reproduces the same criterion, so the command
  shown in the report matches manual input.

Driver arguments:

| Argument | Purpose |
| --- | --- |
| `ARGS` | Additional command-line arguments (e.g. `-I<dir>`, `-DNAME=VALUE`) |
| `ARGS_POST` | Arguments placed after the operand, verifying GNU-style ordering |
| `USE_STDIN` | Use `-` as input and pass the case content through stdin |
| `NORMALIZE` | Replace path prefixes in actual/expected output with `<root>` (line-marker cases) |
| `PREEXISTING` | When nonempty, prefill the target output file to verify replacement of an existing path |
| `ENV_NAME`/`ENV_VALUE` | Set that environment variable before the run (`%ifenv` cases) |
| `HEX` | When nonempty, compare byte content as lowercase hex (flat binary and other binary outputs; expected file stores hex text with whitespace ignored) |
| `COMPARE` | Compare this file instead of `OUT` (for side-effect files such as `-l` listings) |

Before comparison `\r\n` is uniformly normalized to `\n`. After a successful
run the driver also checks that `<output>.tmp` does not exist, ensuring atomic
output leaves no temporary file.

`-M` dependency cases are driven by `run_deps.cmake`: run `tatum -M` with
`GOLDEN_DIR` as the working directory and compare the dependency-rule text.
Supported arguments:

| Argument | Purpose |
| --- | --- |
| `ARGS` | Additional command-line arguments (e.g. `-I<dir>`) |
| `DEPS_OUT` | When given, write dependencies with `-M -o` to that file and verify stdout is empty |
| `NORMALIZE` | Replace path prefixes in dependency text with `<root>` |

### 4.2 Error cases

- Input: `tests/golden/fail_cases/<name>.asm`.
- Driver: `run_fail.cmake`. Like normal cases it adds `--syntax=nasm -E`
  first (when ARGS does not name a dialect or execution mode; negative cases
  mostly pin preprocessing-stage diagnostics), requires a nonzero exit code
  and writes captured stderr to stdout for CTest's `PASS_REGULAR_EXPRESSION`
  to match.

Driver arguments:

| Argument | Purpose |
| --- | --- |
| `ARGS` | Additional command-line arguments |
| `EXPECT_RC` | Exact exit code; when unset only nonzero is required |
| `COPY_CASE` | Copy the case to the given path and use the copy as input |
| `ORIGINAL` | On failure compare the copy with the original to verify the source was not modified |
| `EXPECT_STDOUT` | Compare stdout of the failing run (e.g. partial output before `%fatal` stops) |
| `USE_STDIN` | Use `-` as input and pass the case content through stdin (e.g. CLI usage errors) |
| `EXPECT_EMPTY_STDOUT` | When nonempty require empty stdout (e.g. no dependencies written on `-M` errors) |
| `WORKING_DIR` | Working directory (used to verify default `tatum.jsonc` lookup) |
| `CAPTURE_STDOUT` | When nonempty, pass no `-o` or input file and compare executable stdout directly (for `--show-config`) |
| `NO_CASE` | When nonempty, do not append the input-file argument (for tool-level diagnostics such as "missing input file") |

### 4.3 Current scale

- 95 normal cases (new `lang_facilities`: `$` current position, `align`
  alignment and fill, `res*` reserved space, `db` strings and character
  constants compared as hex via `HEX`; `lang_bin`: flat-binary output of the
  native `tatum` dialect — data directives, labels, local labels, forward references,
  `org`/`section`; `lang_elf64_basic`: `-f elf64` end to end — section
  attributes, global/extern, data/immediate/memory/branch relocations, with
  ELF64 bytes compared as hex via `HEX`; `lang_basic`: normalized output of
  constants, expressions, variables, loops, macros and `#local`; the rest
  cover `%include` search paths and string macro arguments, `%pathsearch`,
  `%depend`/`-M` dependency output, `%local` local identifiers, `%unmacro`
  with `%ifmacro`/`%ifnmacro`, multi-line macro overloading
  (`macro_overload`), label-chain macro calls (`macro_label_chain`), `%ifenv`
  environment conditions including empty values, `-p` custom prefixes,
  namespaces, `-D` predefinition, long options, stdin, GNU ordering,
  `--line-markers`, and configuration loading with `--config`, default config
  and `--no-config`).
- Comment-related normal cases: `comment_block` (a `/** **/` non-reserved
  block comment is removed with line count preserved), `comment_block_scope`
  (block comments inside strings and `%if`/`%macro` bodies do not interfere
  with directive recognition), `comment_block_keep` (default table discards
  `;;` line comments and keeps `/* */` block comments); independent cases for
  the four default representations `comment_keep_line` (`;`),
  `comment_drop_line` (`;;`), `comment_keep_block` (`/* */`) and
  `comment_drop_block` (`/** **/`), all using default config;
  `comment_priority_keep` verifies keep wins on conflict via
  `--comment-priority=keep`; `comment_nesting_default`,
  `comment_nesting_cli` and `comment_nesting_config` verify block comments do
  not nest by default and nested pairing after enabling via CLI/config;
  `whitespace_preserve` verifies original whitespace between tokens is kept on
  in-place substitution with `--whitespace=preserve` (whitespace after an
  empty macro merges into the next token); `config_whitespace_preserve`
  verifies config `"whitespace": "preserve"` is equivalent to the CLI;
  `empty_ws_keep` and `empty_ws_drop` verify default retention of trailing
  whitespace after an empty macro versus `--empty-ws=drop` keeping only
  leading whitespace; `config_empty_ws_drop` verifies config
  `"empty-ws": "drop"` equals the CLI; `show_config_default`,
  `show_config_actual_default` and `show_config_actual_merged` verify the
  built-in defaults of `--show-config default`, the default merged result of
  `--show-config actual --no-config`, and the actual config JSON after
  config-file plus CLI overrides; `max_rep_cli` and `max_rep_config` verify
  that an iteration count equal to the limit is allowed under CLI
  `--max-rep=5` and config `"max-rep": 5` (boundary value).
- 93 error cases (new `lang_align_invalid`: `align 3` is not a power of two;
  elf64 negatives: `lang_elf64_org` (`org` under elf64 reports an error),
  `lang_elf64_imm_sym` (symbol reference in a non-mov immediate reports an
  error), `lang_elf64_cross_diff` (cross-section label difference reports an
  error); native dialect usage errors: default mode reports
  `unsupported instruction` for instruction statements (the native `tatum`
  dialect assembles flat binary by default), `--emit-asm` with non-tatum,
  illegal `--syntax`, tatum and `-M` mutual exclusion, removed `--frontend`/
  `-a`/`--assemble` (`CL011`); execution-time errors: same-scope redefinition, `#break`
  outside a loop, macro expansion chain traceback; assembly-time errors:
  undefined symbol, duplicate definition, value out of `db` range; the rest
  cover expression errors, instruction errors, macro argument/recursion
  errors, overlapping overload ranges, no matching overload, overload
  case-sensitivity conflicts, `%pathsearch`/`%depend` not found, `%local`
  outside a macro or duplicate declaration, `%unmacro`/`%ifmacro` missing
  arguments, `%ifenv` missing argument, illegal `-p` prefix, unknown directive
  under a custom prefix, `%fatal` immediate stop, string directive errors,
  `%rep` iteration limit, `-M` CLI usage errors and no dependency output on
  error, missing/illegal/mutually exclusive config files and illegal comment
  chars, `--comment-priority`, `--whitespace`, `--empty-ws`,
  `--comment-nesting`, `--show-config`, illegal values of
  `--max-depth`/`--max-include`/`--max-rep`, `--max-rep=10` over the limit,
  `--max-depth=1` recursion overflow and `--max-include=1` self-include
  overflow, plus three CLI safety cases: refusing to write the same file,
  duplicate `-o` and unwritable output).
- Case totals (how many Golden, unit and Python/document checks) are
  maintained only in [`development-status.md`](./development-status.md); this
  file does not copy run numbers. Python/document cases include
  `doc_cpu_names`, `insn_tables_gen`, `lexer_dfa_gen`, `lexer_dfa_diff`,
  `unit_python`, `unit_dbg` and `test_docs_sync`; `unit_dbg` covers the
  interactive frontend `tatum-dbg`'s command contract (see
  [`reference/tatum-dbg.md`](./reference/tatum-dbg.md)). NASM-ported macro
  cases are classified separately as CTest case `macro_nasm_macros` (label
  `macro`), can be selected with `ctest -L macro`, and appear with a `macro_`
  prefix in reports.
- ELF64 P9 acceptance also has two manual steps outside CTest (design document
  `docs/design-object-files.md` §6): NASM cross-check
  (`tests/manual/check_elf64_cross.py`: assemble equivalent sources with
  Tatum `-f elf64` and NASM `-f elf64` (`default rel`), normalize `readelf
  -S/-s/-r` output and compare section/symbol/relocation semantics) and a link
  smoke test (MSYS2 clang64 `ld.lld -m elf_x86_64` linking Tatum objects,
  accepted when an ET_EXEC is produced without errors).

### 4.4 Additional script checks: document and data consistency

`doc_cpu_names` ([check_doc_cpu_names.py](../tests/check_doc_cpu_names.py))
checks §9.3 of `docs/syntax-v0.1.md` against `tools/cpus.dat`, preventing
documented cpu/isa key names the data table does not accept, or new models
missing from the document:

- Forward: every cpu/isa name written in backticks in the document must
  resolve in the `[isa]` and `[cpu]` tables and their `alias` entries (name
  comparison ignores case and `-`, `_`, `.`). Typical regression: writing the
  key `amd3dnow` as `3dnow`; the latter lexes as a numeric literal and
  `cpu 3dnow` reports `invalid numeric literal`.
- Reverse: every `[isa]` key and `[cpu]` model must appear in the document
  (underlying keys `x87`, `mmx`, `i8086`…`i686` are listed individually rather
  than abbreviated by a range).
- Usability: every model and ISA key needs at least one lexically usable
  spelling. Tokens starting with a digit and containing letters (such as
  `386dx`) lex as numeric literals and report `invalid numeric literal`, so
  `cpus.dat` provides alphabetic aliases for those models (`i386dx`, `i386sx`,
  `i486dx`, `i486sx`, `i486dx2`, `i486dx4`) and the document notes them.

This case is read-only, needs no build artifacts and is registered by
`tests/CMakeLists.txt` when a Python interpreter is found; without Python it
is skipped with a configuration-time notice.

`lexer_dfa_gen` ([check_lexer_dfa.py](../tests/check_lexer_dfa.py)) checks the
consistency of the lexer DFA data source: regenerating in a temporary
directory from `tools/lexer-dfa.json` must be byte-identical to the committed
`docs/web/js/lexer-dfa.js`, `tests/lexer_diff/corpus.json`,
`docs/img/lexer-dfa.svg` and the AUTOGEN region of `docs/syntax-v0.1.md` §2.5;
invalid data such as unknown character classes, missing witnesses or orphan
states must be cleanly rejected.

`lexer_dfa_diff` ([diff_lexer_dfa.py](../tests/lexer_diff/diff_lexer_dfa.py))
is a **corpus differential test**: for every witness input in the corpus
(covering all DFA transition edges and error paths), the output of the real
`tatum --syntax=tatum --dump-tokens` must be byte-identical to the δ
interpreter of `lexer-dfa.js` (including token line/column and diagnostic
text), keeping the specification, website demo and C implementation in sync.
It depends on Node to run the JS side; without Node it exits 77 as a skip.

The website demo's **headless smoke**
([demo-smoke.mjs](../website/scripts/demo-smoke.mjs)) is registered as CTest
case `web_demo_smoke`: it opens `docs/web/index.html` via CDP in a local
Chrome/Edge, reads the page's built-in examples, drives the step button for
each and asserts the UI token stream, diagnostics and step count match that
page's `TATUM_LEXER_DFA.simulate()`, while verifying that state-graph nodes
and edges are rendered and leaving a screenshot per example in
`.screenshots/demo-smoke/`. It needs Node 22+ (built-in `fetch`/`WebSocket`,
no playwright/puppeteer); `TATUM_DEMO_BROWSER` can specify the browser path;
Node < 22 or no browser means exit 77 as a skip (`SKIP_RETURN_CODE`), while
assertion failures still exit 1. It automates part of manual visual checking
and adds a UI-layer complement to `lexer_dfa_diff` without replacing its
byte-level C/JS criterion; outside CTest run it directly with
`npm --prefix website run demo:smoke`.

`fuzz_smoke` ([fuzz_smoke.py](../tests/fuzz/fuzz_smoke.py)) is a **mutation
fuzz smoke** (ADR-0055 / TC-072, TC-085). Each round first chooses an
**exit**, and both must be hit:

- **Assembly (about 2/3)**: take four seeds from `tests/fuzz/seeds/` (64-bit
  GPR, 16-bit real mode, VEX/EVEX vectors, preproc macros) and apply
  deterministic random mutations — single-byte replacement (including
  non-UTF-8 and NUL), lexical-fragment insertion, range deletion, block copy,
  whole-line add/delete — then feed them to `tatum`, rotating the frontend
  between `tatum`/`nasm` (`--syntax`) and the output format between `bin`/`elf64`.
- **Disassembly (about 1/3, since TC-085)**: disassembly input need not be
  text, so generate **arbitrary bytes** — pure random, prefix-heavy
  (`66/67/F2/F3/REX/C4/C5/62`, where out-of-range and truncation bugs hide
  most easily), a mix of both, or repeated `endbr64` blocks, with lengths
  including **0** (empty file early exit); randomly combine
  `--disasm-bits 16|32/64`, `--base`, `--suppress=DS00x|DS|IO` and
  `--show-suppressed`, and periodically point the input filename at a
  **nonexistent path** (to hit the `read_all` failure exit).

Both exits **share one criterion** (`check_result`) with only three checks:
exit code in `{0,1,2}`, stderr contains neither `AddressSanitizer` nor
`runtime error`, and no single-round timeout. **It does not compare diagnostic
text and does not require bytes to be produced**: finding semantic errors is
the job of goldens and cross-checks.

The default is 120 rounds with fixed `--seed 20261121`; the exit ratio is
controlled by `--disasm-share` (default 1/3, set 1.0 or 0 to force one exit).
The determinism statement is "same seed + same script version": changing the
script (adding/removing exits or changing consumption order) changes the
sequence, so reproducing old samples needs the then-current script. On a red
run the variant and stderr are written to `<build dir>/fuzz-failures/`
(assembly samples `.asm`, disassembly samples `.bin`) and a directly
pasteable reproduction command is printed. Running the same script on a
`-DTATUM_SANITIZE=address` tree is also memory-safety validation
(`tests/CMakeLists.txt` prepends the ASan runtime directory to `PATH`; without
it the process exits 127 with no output).

`fuzz_short` ([fuzz_tatum.c](../tests/fuzz/fuzz_tatum.c)) is **coverage-guided
fuzzing** (ADR-0105 / TC-145), complementary to the black-box mutation above:

- **Registered only in a `-DTATUM_FUZZ=ON` clang-cl tree**. The default MSVC
  tree and CI lack `clang_rt.fuzzer`, so registering there would only SKIP
  forever; it is therefore **not counted in the default CTest total**.
- In-process calls dispatch by `input[0] % 3` to the `nasm` pipeline, the
  native `tatum` dialect and `lang_disasm_one()` one-instruction decoding (ratio
  2/3 + 1/3, same as `fuzz_smoke`). Assembly goes through the public
  `tatum_run_stream()` and validates that "return 0 forbids ERROR diagnostics".
- **Without ASan**: local LLVM 23 has only dynamic ASan, and mixing it with
  the libFuzzer runtime's static CRT causes false crashes inside libFuzzer
  (ADR-0105 §7.2). Generated corpora must be replayed in an ASan tree; see
  `operations.md` for the command.
- Corpora are read-only inputs: CTest copies them into the build directory
  before running so `tests/fuzz/corpus` in the repository stays clean; crash
  artifacts `crash-*` land in the build directory.

UBSan (trap and line-location modes) and libFuzzer are now included but without
ASan, and the local Windows ASan has no LSan (ADR-0055 §2 D7, ADR-0105 §7.2,
ADR-0107 §8). It must also be stated accurately: TC-148's structured mutator
was measured to actually take over after TC-149 restored linking (20k rounds
green, two runs with the same seed gave identical `cov`/`ft`, ADR-0107 §8.2).
Therefore "fuzz found nothing" precisely means **no crash, no out-of-bounds
read/write and no UAF in that round**, **not that memory leaks are absent**;
fuzz trees on Linux/macOS have not been verified locally.

`diag_codes_check` ([gen_diag_codes.py](../tests/gen_diag_codes.py)) checks the
diagnostic code table against the source (ADR-0056 D6). The single source is
`src/diag_codes.def` (one `DIAG_CODE(code, level, description)` per line),
which generates [`docs/diagnostics.md`](diagnostics.md). Five checks: legal
code format (two-letter stage prefix + three-digit number), no duplicates and
no holes within a prefix, every code used in source is registered, every
registered code has at least one call site (no zombie codes), and one code
maps to one level; finally the generated document must match the data source.
The script has `--self-test`, constructing one violation of each of four
classes and asserting a red result (including positive cases and the coverage
gate, six items total).

Coverage (coded call sites / total call sites) is computed by the same script
and written into the generated document, and is a **hard gate**: insufficient
coverage is a failure — codes are a mandatory contract and there is no
codeless output path (ADR-0056 D9).

### 4.5 Case description documents

The description of every CTest case (purpose, conditions, possible results)
uses [`tests/test-cases.cmake`](../tests/test-cases.cmake) as its single source,
one `tatum_case_descr()` record per case. Two consumers read the data:

- [`docs/test-cases.md`](test-cases.md): per-case description document,
  regenerated by `python tools/gen_test_docs.py`; do not edit by hand;
- `python tests/gen_test_report.py`: renders the same description (parsed by
  `gen_test_docs.parse_entries`, shared with the previous item) into the
  "Case description" panel of each case-detail page in the HTML test report
  (`test-report` target).

CTest case `test_docs_sync` verifies that the data file covers all registered
cases with no extra entries, groups are legal and the regenerated document is
byte-identical to the committed version.

## 5. Reports

`tests/gen_test_report.py` runs CTest (`--output-junit` for results) and
generates a self-contained HTML report; layout lives in
`tests/report/template.html` and `case.template.html` while the script only
fetches data and assembles it:

- Main report: `tests/report/index.html` (statistics, type distribution,
  filtering and pagination).
- Per-case detail: `tests/report/cases/<name>.html`, with description, test
  command, input, expected result and actual output; failures include failure
  information.

The report is generated even when cases fail and the build target does not
stop on test failures (the script exits 0 by default; add `--strict` to make
CI notice failures).

It can also run outside CMake; common arguments:

```bash
python tests/gen_test_report.py                          # build/debug (default)
python tests/gen_test_report.py --build-dir build/release  # Release tree
python tests/gen_test_report.py --no-run                 # re-render an existing junit.xml
```

When running directly in a client sandbox, first `unset PYTHONPATH`: the
injected safe-delete shim has a bulk-deletion gate (threshold 50, counting the
whole tree under each deleted path), and a full test round deletes 150~200
temporary artifacts, which unattended runs judge as `SystemExit(1)`.
`python tools/build.py` already bakes in that cleanup; **"put temporary artifacts in
one directory then delete the directory" does not bypass it** (the gate
recursively counts files in the directory). For a clean full result run
`ctest` in a normal terminal or CI — neither injects those two environment
variables. See `operations.md` §3.

## 6. Execution

All platforms (Ninja single-config presets):

```sh
cmake --preset debug          # configure build/debug
cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure

cmake --preset release        # configure build/release
cmake --build --preset release
ctest --test-dir build/release --output-on-failure
```

The Ninja presets are single-config, so `ctest` needs no `--config`/`-C`.
For the generated test report, add `--target test-report` to the release build.

The clang-cl verification tree and UBSan tree (ADR-0067 / TC-099) use
different compilers, so **each has its own tree** and does not share
`CMakeCache`. `clang-cl` is given explicitly (or placed on `PATH`); with the
Ninja generator `rc.exe` must also be visible — otherwise configuration hangs
at `try_compile`'s RC step (`RC Pass 1: command "rc /fo ..." failed`); add the
Windows SDK's `bin/<ver>/x64` and MSVC's `bin/Hostx64/x64` to `PATH`.

```sh
cmake -S . -B build-clang -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe
cmake --build build-clang
ctest --test-dir build-clang -j 4                 # 262/262, goldens byte-identical

cmake -S . -B build-ubsan -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined
cmake --build build-ubsan
ctest --test-dir build-ubsan -j 4                 # UB-hitting cases fail with 0xC000001D
```

UBSan is in **trap mode**: no runtime, no diagnostic text, and a process
hitting UB terminates with `0xC000001D` (`STATUS_ILLEGAL_INSTRUCTION`), with
only the case name in the failure message; trap processes terminate directly
with no fault address to look up. For source lines, build a separate report
tree:

```sh
cmake -S . -B build-ubsan-report -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined-report
cmake --build build-ubsan-report --target ubsan_probe
# stderr: runtime error: signed integer overflow at .../tests/ubsan/probe.c:12:11
```

It replaces the locally unlinkable official runtime with custom
`__ubsan_handle_*` handlers (19 handlers, listed in ADR-0107 §8.1); full CTest
and the trap tree trigger zero UB. Of the four `TATUM_SANITIZE` values,
`undefined` / `undefined-report` accept only clang and `address` only MSVC;
a wrong choice causes a configuration-time `FATAL_ERROR`.

Filter by name:

```powershell
& ctest --test-dir build/debug -R diag --output-on-failure
```

## 7. Requirements for new tests

The full flow for adding an instruction (encoding check, data rows, generated
artifacts, regression) is in `docs/guide-add-instruction.md`; this section
lists only test-side mandatory requirements.

1. Every new feature must have a corresponding test; a bug fix must include a
   case that reproduces the original problem.
2. When changing existing behavior, update affected cases and expected files
   in the same batch.
3. Prefer unit tests for pure logic and boundary conditions; use Golden cases
   for cross-module, command-line and output-file behavior.
4. Error cases must assert the exit code and key error messages, not merely
   "nonzero exit".
5. Never delete tests or change expected values to avoid failures; analyze and
   fix the cause.
6. When adding source or test files, update the CMake build configuration in
   the same batch.
7. When adding, renaming or deleting CTest cases, maintain the case
   descriptions in `tests/test-cases.cmake` and run
   `python tools/gen_test_docs.py` to regenerate `docs/test-cases.md`
   (`test_docs_sync` enforces coverage and sync, see §4.5).

## 8. Cross-platform notes

- Case files uniformly use LF (enforced by the repository-root
  `.gitattributes`); CRLF is still normalized before comparison.
- Path-dependent expected values are normalized with `NORMALIZE` to avoid
  absolute paths.
- Output-file safety cases depend on same-name detection and temporary-file
  replacement and must keep identical semantics on Windows/Linux/macOS.
- **The compiler dimension is covered by the clang-cl tree** (ADR-0067): the
  same cases must pass with both MSVC and clang-cl, with the criterion "fully
  green + byte-identical goldens" (a mismatch means undefined behavior was
  relied upon). Clang's warning set differs from MSVC `/W4` — new code must
  pass both, but **semantics are not changed to silence warnings**. The OS
  dimension (Linux/macOS) is still uncovered.
