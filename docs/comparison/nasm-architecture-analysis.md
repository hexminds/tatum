---
title: NASM 3.02 Source Architecture Analysis
doc_id: COMPARE-NASM-ARCH
version: 0.7
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# NASM 3.02 Source Architecture Analysis

Subject: `C:\Users\marcv\src\nasm`, version `3.02`, HEAD `fbdc88565ccccfa0e8c69b21b1953d1eded02e89` (2026-08-19). Method: read-only close reading of the source and internal docs, build files, data tables, ChangeLog / doc/changes.src, and the golden test set, with line-level verification of key conclusions. Measured scale: the core directories (`asm/ include/ x86/ output/ disasm/ nasmlib/ stdlib/ common/ config/`) total roughly 68.6k lines; of which `asm/preproc.c` is 258k bytes, `asm/assemble.c` 122k bytes, `x86/insns.dat` 485k bytes, `output/outelf.c` 119k bytes.

## 1. Overall Judgment

NASM is an x86 assembler built on a **1990s design paradigm plus 30 years of incremental evolution**: its core assets are "a single instruction-set data source + multi-pass relaxation to convergence + clean module/backend boundaries + stable syntax and binary output compatibility"; its main burdens are "dual-track transitional interfaces not yet cleaned up, 16-bit segment model encoding, DOS/TASM compatibility branches, the Perl code-generation chain, global static backend state, and severely skewed test coverage".

It is neither an "elegant architecture nobody uses" project nor a "mud ball of patches": its architectural choices fit closely with the historical positioning of "an independent, embeddable x86 assembler whose output differs from GAS but is widely relied on by the ecosystem"; most of today's problems come from that positioning persisting, not from original design errors.

## 2. Design Philosophy

1. **Modular, with the main program acting as a bus.** `doc/internal.doc:3-32` explicitly states the goal of a "modular, re-usable x86 assembler, can be embedded in other programs", and requires that `preproc.c / parser.c / assemble.c / labels.c / listing.c / outform.c / *out.c` "do not directly inter-communicate except through the main program". The actual code largely complies: the frontend interacts through structs such as `insn` / `expr` / `operand` and the `struct ofmt` / `struct dfmt` function tables.
2. **Data-driven rather than hard-coded instructions.** `x86/insns.dat` (four columns: mnemonic, operand types, byte-code string, CPU flags), `x86/regs.dat`, and `x86/iflags.ph` are the single source of truth; Perl scripts generate the assembly table, disassembly table, opcode enum, name table, and register table. `doc/changes.src:2815-2817` records this design intent: "a new instruction can be added by adding it *only* to insns.dat". Adding AVX-512/APX instructions today still mainly means editing data tables.
3. **Multi-pass convergence instead of guessing at addressing.** `include/nasm.h:1510` defines `PASS_INIT / PASS_FIRST / PASS_OPT / PASS_STAB / PASS_FINAL`; in the loop at `asm/nasm.c:1817-1940`, `PASS_OPT` can repeat, detecting convergence via `global_offset_changed` and `stall_count` (`LIMIT_STALLED` / `LIMIT_PASSES`, reporting `ERR_UNDEAD` on overflow along with hints about recursive EQU and macro abuse). `doc/changes.src:3306-3311` records the classic 0.93-era bug where "EA size changed across passes, making instruction lengths inconsistent between pass1/pass2", which was the direct historical motivation for this mechanism.
4. **Frontend decoupled from output formats, while remaining compile-time trimmable.** `struct ofmt` (`include/nasm.h:985`) / `struct dfmt` (`:1201`) are pure function tables plus metadata; `output/outform.h:63-233` uses `OF_ALL / OF_DOS / OF_UNIX / OF_ONLY / OF_NO_*` macros to decide at compile time which backends to build, with no dynamic plugins. This matches the model of "ship all formats with the distribution, one output file per process".
5. **Compatibility and diagnosability over internal purity.** `-t` TASM compatibility, the dozens of `*-legacy` / `*-deprecated` categories in `warnings.dat` (e.g. `pp-macro-params-legacy` says outright "bug-compatibility ... strange and highly context-dependent"), and switches such as `%pragma preproc sane_empty_expansion yes` that let users opt out of historical behavior — all reflect a governance stance of "rather keep the old semantics than deny users a migration path".

## 3. System Framework

Entry point and dispatch:

```
asm/nasm.c:638 main()
  ├─ two-phase parse_cmdline() (fix output/debug formats first, then validate arguments)
  ├─ three modes: dependency-only / preprocess-only / normal assembly
  └─ asm/nasm.c:1786 assemble_file()
       while (!pass_final()):
         pp_reset() → pp_getline() → parse_line()
                    → forward_refs() → process_insn() → cleanup_insn()
         each pass: ofmt->reset() / ofmt->section(NULL)
         final pass: assemble() really emits; before that only insn_size()
```

Layering:

| Layer | Main files | Responsibility |
|---|---|---|
| Main program and options | `asm/nasm.c`, `common/` | Command line, multi-pass scheduling, file management, error aggregation |
| Preprocessing | `asm/preproc.c`, `asm/pptok.dat`, `asm/pragma.c` | Macros (single-line/multi-line), conditionals, `%include`, `%line`, dependency collection; `pp_getline()` at `:8979` |
| Parsing and evaluation | `asm/parser.c` (`:713 parse_line`), `asm/eval.c`, `asm/exprlib.c`, `asm/stdscan.c` | Line → `insn`; recursive-descent expression evaluation; forward references/relocations expressed as `expr` vectors |
| Symbols and sections | `asm/labels.c`, `asm/directiv.c` | Labels/EQU/global symbols, `[section]`, `[bits]`; calls `ofmt->symdef()` at `PASS_STAB` |
| Instruction encoding | `asm/assemble.c`, `x86/*` | `find_match()` (`:2932`) scores and selects a template; `calcsize()` (`:1435`) computes length; `gencode()` (`:2402`) writes bytes; `process_insn()` (`:4157`) dispatches by pass |
| Output and debug | `output/out*.c`, `output/outform.c`, `output/codeview.c`, `output/dwarf.h`, `output/stabs.h` | 11 object formats, 3 debug formats; `ofmt->output()` actually writes to disk during the `cleanup()` stage |
| Support libraries | `nasmlib/` (SAA/RAA/hashtbl/rbtree/strlist/file/crc/md5), `stdlib/` (system function shims) | Chunked arrays that can exceed a single malloc limit, intrusive red-black tree, CRC64 hash, etc. |
| Disassembly | `disasm/` (disasm.c/prefix.c/sync.c/ndisasm.c) | Shares instruction data and `libnasm.a` with the assembler; behavior layer split out as `libdis.a` |

Backend data flow: `parse_line` → `process_insn` → `out(struct out_data *)` (`asm/assemble.c:339`) → `dfmt->linenum()` / listing / macro debug → `nasm_ofmt_output()` (`:271`, old/new interface conversion) → `ofmt->output()` → `cleanup()` produces the file. Object backends, once they know the section indices, call **back** into `dfmt->debug_output()` (e.g. `output/outelf.c:1113`, `outmacho.c:557`) to write DWARF line numbers.

### 3.1 The Measured Cost of Pass Count: the Preprocessor Reruns Every Pass

`pp_reset()` sits inside the pass loop, so "multi-pass" means the source is **re-read, re-lexed, and re-expanded** the same number of times. `-Ov` prints this directly (`pass_count()` in `asm/nasm.c` back-computes `A+B+C`):

```
$ nasm -O0 -Ov -f bin -o /dev/null tiny.asm
tiny.asm: info: assembly completed after 1+2+2 passes
```

`tiny.asm` has only two lines (`bits 32` / `mov eax, 1`) and still takes 5 passes. Measured on six sources (2026-11-22, NASM 3.02, Windows, minimum of 3 runs each; reproduction script `tools/probes/nasm_passes/run.py`):

| Source | Source lines | Expanded lines | Passes `-O0` | Passes `-Ox` | Full `-O0` | Full `-Ox` | Expand only `-E` | Assemble only `-a` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `tiny.asm` (2 bare instructions) | 2 | 3 | 5 | 5 | 0.01 s | 0.01 s | 0.01 s | 0.01 s |
| `rep.asm` (`%rep 300000`) | 4 | 300004 | 5 | 5 | 1.50 s | 1.53 s | 0.16 s | 1.72 s |
| `heavy.asm` (`%rep` + `%if` + `%assign`) | 10 | 300004 | 5 | 5 | 5.1–6.9 s | 5.1–6.9 s | 0.88 s | 1.88 s |
| `plain.asm` (300k `mov` instructions) | 300001 | 300002 | 5 | 5 | 1.80 s | 1.84 s | 0.22 s | 1.71 s |
| `mac.asm` (60k single-line macros) | 60007 | 300002 | 5 | 5 | 1.64 s | 1.63 s | 0.30 s | 2.22 s |
| `jumps.asm` (2000 groups of forward `jmp`) | 6001 | 6002 | 5 | **2004** | 0.07 s | **33.38 s** | 0.02 s | 0.06 s |

Three conclusions:

1. **The pass count is a constant, independent of source size**: from the smallest two-line source to the largest 300k-line source, `-O0` is always 5 passes (all measured with `-f bin`; that format's floor is in §3.1.1). Only the number of `PASS_OPT` repetitions optimizes — `jumps.asm` ran **2004 passes** under `-Ox`, taking 33.38 s, 476× that of `-O0`; while the same source materialized with `-E` and fed to `-a` needs only 0.06 s.
2. **The cost of re-expansion depends on how heavy the pp is**: `heavy.asm` takes 5.1–6.9 s in full (large cross-process variance), 1.88 s skipping expansion, i.e. **63%–73%** of the time goes into recomputing the same expansion 5 times; while `plain.asm` (each line is just tokenized and reassembled) wastes only 5%. So "rerunning pp is expensive" holds only when macros/conditionals are dense.
3. **Materialization is not a universal speedup**: writing `-E` to disk and consuming it with `-a` pays off only when pp is genuinely expensive (`heavy.asm` 1.8–2.5×); when pp is cheap it is actually slower — `mac.asm` 0.65×, `rep.asm` 0.80×, `plain.asm` 0.94×, because `-a` must re-read an expanded text far larger than the original (`rep.asm`: 43-byte source → 3.9 MB expanded). **The benefit comes from "computing pp one fewer time", not from "doing one fewer I/O round"**.

#### 3.1.1 Pass Model: the Floor Is 4 Passes, There Is No "Fixed 2 Passes"

The pass count is decided by the state machine at `asm/nasm.c:1817-1832` — six states, three transition rules (enum at `include/nasm.h:1510-1517`):

```
case PASS_INIT:  _pass_type = PASS_FIRST;            // unconditional
case PASS_OPT:   if (global_offset_changed) break;   // go round again in place
default:         _pass_type++;                       // FIRST/STAB/FINAL each advance one notch
```

Only `PASS_OPT` checks `global_offset_changed`; `PASS_FIRST → PASS_OPT` advances **unconditionally**, so `PASS_OPT` runs at least once; plus the mandatory `PASS_STAB` and `PASS_FINAL`, **the structural floor is 4 passes**, regardless of `-O` level and of source content. In the `1+A+B` printed by `-Ov`, the leading `1` is a literal hard-coded in `print_final_report()` (`asm/nasm.c:1771-1785`), `A` is the optimization pass count, and `B` is always `STAB+FINAL`.

The same two-line source, changing only the format, raises the floor to 5 (`tools/probes/nasm_passes/pass_model.py`):

| Output format | `-O0` | `-Ox` |
| --- | --- | --- |
| `-f bin` | `1+2+2` = 5 | `1+2+2` = 5 |
| `-f elf64` | `1+1+2` = 4 | `1+1+2` = 4 |
| `-f win64` | `1+1+2` = 4 | `1+1+2` = 4 |
| `-f macho64` | `1+1+2` = 4 | `1+1+2` = 4 |

The extra pass belongs to `-f bin` itself: `output/outbin.c:1191-1192` calls `bin_define_section_labels()` only when `!pass_first()`, and `created || ...` at `asm/labels.c:515-519` records the first creation of those section-start labels as a change, so `PASS_OPT` goes around once more. The other three formats have no new labels after the first pass, so the first `PASS_OPT` converges.

`-O` levels do not change the floor, only the number of `PASS_OPT` repetitions. On 16 groups of "forward `jmp` + 130-byte padding" sources:

| Level | Passes | Level definition (`include/nasm.h`) |
| --- | --- | --- |
| `-O0` | `1+2+2` = 5 | `OPTIM_LEVEL_0`: `STRICT_INSTR + STRICT_OSIZE + STRICT_OPER + NO_JMP_RELAX` (`:838-840`, comment `0.98 behavior`) |
| `-O1` | `1+2+2` = 5 | `OPTIM_LEVEL_1`: swaps `STRICT_OPER` for `NO_Jcc_RELAX`, plus `DISABLE_FWREF` (`:843-845`, `0.98.09 behavior`) |
| `-O2` / `-Ox` | `1+17+2` = 20 | `OPTIM_ALL_ENABLED` (0), forward relaxation fully on |

The relaxation that gets switched on is the source of the upper bound: when the target is unknown, `jmp_match()` treats it "optimistically" as rel8 (`asm/assemble.c:739-742`, comment `Be optimistic in pass 1`); if it does not fit it grows, growing moves every later label, and then it must converge again. **Each pass absorbs only one level of shrinkage**, so the pass count grows linearly with the cascade (`-O2`, `-f bin`):

| Groups n | 1 | 2 | 4 | 8 | 16 | 32 | 2000 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Passes | 5 | 6 | 8 | 12 | 20 | 36 | **2004** (33.38 s) |

The guardrail is at `asm/nasm.c:1904-1930`: exceeding `LIMIT_STALLED` / `LIMIT_PASSES` reports `ERR_UNDEAD` with hints about recursive EQU and macro abuse, so "no upper bound" is truncated in engineering terms.

The "fixed 2 passes" claim has three sources, none of which is about the total pass count: semantically there really are two segments — `asm/assemble.c:7-8` declares the entry points as `insn_size()` (non-final passes) and `assemble()` (final pass), `:4080` dispatches on `pass_final()`, and the comments on `PASS_STAB` / `PASS_FINAL` literally say `original pass 1` / `original pass 2` (`include/nasm.h:1515-1516`); the semantics of `-O0`/`-O1` are still locked to 0.98, and the 0.98.09 change log describes them as **strict two-pass assembly** (`doc/changes.src:2255-2273`); the pass one / pass two narrative in `doc/internal.doc` also belongs to that generation of the interface. The 3.02 manual body only says **optional multi-pass optimizer** (`doc/lang.src:899-906`), and a search of `doc/*.src` finds no "NASM is a two-pass assembler".

#### 3.1.2 Why Materialization Is Not Equivalent: Three Reproducible Experiments

You cannot simply cache this expansion, because it is not a pure function of the source text. Three sources where real assembly and `-E` reach different conclusions (scripts as above, §4):

| Source | Real assembly output | `-E` |
| --- | --- | --- |
| `%assign off $-$$` + `db off` | `90 01` (`off` = 1) | `rc=1`: `error: '$' not supported in preprocess-only mode` |
| `%if (here - $$) == 5` | `00 00 00 00 00 11` (condition holds) | `rc=1`: `error: symbol references not supported in preprocess-only mode` |
| `%if __?PASS?__ == 2` → `db 0xAA` / `%else db 0xBB` | `AA` | `rc=0`, expands to `db 0xBB` |

The mechanism is at `asm/eval.c:917-944`: when the preprocessor evaluates an expression it reads `location` (`$` / `$$`) directly and calls `lookup_label()` to query the symbol table, reporting `not supported in preprocess-only mode` at `:926-931` only when `location.known == false` (i.e. `-E` mode). What `%if` goes through, `evaluate(ppscan, ...)` (`asm/preproc.c:3211`), reads the symbol position "at this moment in this pass". `__?PASS?__` is a macro redefined each pass at `asm/preproc.c:8614-8638` (0 for dependency collection, 1 for preliminary pass, 2 for final pass, 3 for preprocess-only), documented explicitly in `doc/stdmac.src:244-251` with advice not to use it.

So "expand once, then assemble N times" is not an optimization for NASM but a switch to a different language subset: the first two rows above cannot be assembled at all under `-E`, and the third, even when it can, yields the preliminary-pass text. NASM's response is to make materialization an **explicitly user-chosen** two-step (`-E` to disk + `-a` to consume), still rerunning every pass by default; memory use is independent of source size, at the cost of CPU multiplied by pass count.

What this means for Tatum: the default `asm` pipeline is "materialize once, expand once", and Tatum's pp does not read assembly state (no `$`, no pass-number macro), so that choice loses no semantics and merely avoids paying the "flexibility tax" above. Conversely, the day Tatum gains `__?PASS?__` or lets `%if` read `$`, the default pipeline must degrade to rerunning every pass, or that semantics would be fake.

## 4. Key Functional Modules

- **Preprocessor**: `pp_getline()` → `pp_tokline()` → `do_directive()`; include stack `istk`, conditional stack `Cond`, macro stack `mstk`; `%rep` is implemented via unnamed multi-line macros; the `deadman` counter prevents infinite expansion. `pp_reset()` fully resets state each pass, guaranteeing multi-pass determinism.
- **Expression system**: `expr` is a `{type, value}` vector (`include/nasm.h:349`), `EXPR_UNKNOWN` means a forward reference, `EXPR_WRT` / `EXPR_SEGBASE` carry relocation semantics; `expr_class()` classifies and `evaluate()` handles it by recursive descent.
- **Instruction matching**: `enum match_result` (`asm/assemble.c:24-67`) unifies failure reasons and success "fuzziness" into an ordered enum; `find_match()` scans all templates for that opcode taking the highest score, exiting early on `MOK_GOOD`; `matches()` filters in turn on operand types/decorators, prefixes, size, CPU level, mode, and special prefixes.
- **Output backends**: `outbin/outelf/outcoff/outmacho/outobj/outaout/outas86/outieee/outaoutb/outieee/outdbg`, where COFF/win32/win64 share one file (`output/outcoff.c`), ELF32/64/x32 share callbacks across three `struct ofmt`s, and Mach-O is parameterized via `struct macho_fmt`. DWARF/STABS are included as headers by both ELF and Mach-O (implementations duplicated), while CodeView lives separately in `output/codeview.c`.
- **Build**: `configure.ac` (autoconf ≥ 2.71) + 38 custom probe macros under `autoconf/m4/pa_*.m4`; `Makefile.in:288-395` defines the Perl generation chain; `Makefile.in:271-273` notes that generated files ship with the distribution, so end users need no Perl; `Mkfiles/msvc.mak` and `openwcom.mak` cover environments without autoconf. As a tool that always cross-assembles x86, configure has only build/host, no `--target`.

## 5. Implementation Characteristics

1. **One data source, two generated table shapes**: the same source data generates `nasm_instructions[]` for assembly and `ndisasm_itable[map][opcode]` for disassembly, guaranteeing consistent assemble/disassemble semantics while each optimizes its own lookup (`include/insns.h:39-45`).
2. **Sizing and code generation both interpret the same byte-code stream**: `calcsize()` and `gencode()` both interpret `itemplate->code` item by item, the former accumulating length and the latter writing bytes, and the two results must agree (disagreement is an error). This is the key invariant of multi-pass addressing, and also an obvious duplicated implementation.
3. **Scored template matching with early exit**: linear scan of all templates, selecting the best via an ordered enum, with error messages reported in `MERR_*` priority order — balancing correctness, diagnostic quality, and performance.
4. **Self-built containers designed for very large sources**: SAA chunked in 64KB blocks, RAA as a layered trie (2^11 per level), intrusive red-black tree, CRC64 hash, perfect-hash generator. Some of these are no longer necessary on 64-bit systems, but they supported the historical need to "handle very large assembly files".
5. **Warning classification and migration switches**: `asm/warnings.dat` + `warnings.pl` generate GCC-style `-W/-Wno-`, explicitly downgrading/upgrading historical behavior; since 3.00 the `$` hex prefix and the implicit 64-bit `DEFAULT ABS` are deprecated, with deprecation warnings easing the transition.
6. **Golden tests + compressed baselines + multi-optimization-level comparison**: `travis/` holds 2913 JSON descriptors (11335 test entries measured, of which 4003 are expected errors), `tools/travis/nasm-t.py` supports `.xz`-compressed reference files and byte-for-byte binary comparison; `align13.json` compares `-Ox/-O1/-O0` on the same source.

## 6. Historical Baggage (Evidence / Impact / Migration Cost)

| Baggage | Code evidence | Impact | Migration cost |
|---|---|---|---|
| Dual-track legacy backend interface: `OUT_REL1/2/4/8ADR` + `out_data_legacy` | `include/nasm.h:81-92,134-146` (comments say outright it should be deleted); `asm/assemble.c:252-337 nasm_ofmt_output()`; `output/outlib.h:36-45` | New backends must understand two sets of semantics; the `size` field is reused as "distance to end of instruction" | High: all 11 backends must migrate |
| `ofmt->reset` is effectively vestigial | `include/nasm.h:1038-1041`; `output/nullout.c:22-25`; most backends simply fill in `null_reset` | Stateful backends (Mach-O/ELF) are not truly reset; risk of state leaking between passes | Low–medium |
| 16-bit segment model bit encoding | `include/nasm.h:49-50,344-347`; the `tsegment \|= 1` at `asm/assemble.c:303-306`; the XXX at `:114-115` "replace the segment numbers with a structure" | Expression evaluation and relocation are coupled everywhere to segment-number parity semantics, conflicting with the 64-bit flat model | High: touches eval/exprlib/all backends |
| DOS and TASM leftovers | `asm/preproc.c:1473` (^Z EOF); `nasm.txt:141-143` (-Z); `include/nasm.h:56-62` (Digital UNIX `#undef R_SP`); `-t` mode see `asm/nasm.c:68`, `asm/parser.c:43-58` | Conditionals, token hashing, and label determination fork; essentially invisible to modern users | Low–medium (must accommodate existing users) |
| Fixed limits and fixed-length buffers | `MAX_OPERANDS=5` (`x86/insns-iflags.ph:55`); `MAXPREFIX` encoded into the token hash bit width (`include/nasm.h:757,760-771`); COFF 8/18 characters, Mach-O 16 characters; `char[64]/[128]/[2048]` scattered around | New prefixes / long symbols / long paths are constrained; several truncation-type bugs historically | Medium–high (`PPS_BITS` pulls on everything; format fields themselves cannot change) |
| Backend global static state | `output/outmacho.c:187-199` self-describes as "should be cleaned up into either a structure or as function arguments"; pass state global at `asm/nasm.c:69-74` | Not reentrant, hard to embed, multiple instances impossible (contradicting the embedding vision in `doc/internal.doc`) | Medium: boundaries are clear but the work is large |
| Perl code-generation chain | `Makefile.in:57-58,288-395`; `doc/changes.src:2042` records Perl4-isms | Building from source requires Perl; implicit ordering contracts (e.g. `asm/assemble.c:713` "jcc8 byte codes must come first") | High: generated results must be byte-identical |
| Implicit hacks / accumulated FIXMEs | `asm/assemble.c:713,362,610`; `asm/labels.c:146,511`; `asm/parser.c:763-765,1294`; `output/outobj.c:1943`; `output/outelf.c:561,754`; `output/outmacho.c:565,686` | Poor local readability, easy to break by accident | Low–medium (handle one at a time) |
| Severely skewed test coverage | Of 11335 test descriptors measured: `bin` 11160, `elf64` 33, `elf32` 8, `win64` 6, `win32` 5, `macho64` 4; no ndisasm golden in `travis/*.json`; `test/gas2nasm.py` does a one-off conversion only | Backend relocation/symbols/DWARF and the disassembler lack regression protection, exactly the historical bug hotspots | Medium: no product code changes needed |
| Debug macro API defined but not wired up | `include/dbginfo.h:54-59`; the frontend already calls it at `asm/preproc.c:3378,7210,4781`, but `.debug_smacros/.debug_include/.debug_mmacros` are all NULL in ELF/Mach-O/CodeView | Macro-level debugging is unavailable to users | Low–medium: implement it in one backend |

**Designs with high enduring value**: module boundaries, the data-driven instruction table, multi-pass convergence with stall detection, the configurable limit system (`nasm_limit[]` + `--limit-*` + `%pragma limit`), warning classification, and golden tests. These should not be lost in any "rewrite".

## 7. If Designed from Scratch Today

Assuming the goal is "a modern x86 assembler that keeps NASM syntax and output binary compatibility", I would make these different choices:

1. **Single instruction description + a modern generator**: describe instructions, encodings, CPU features, and operand constraints in a type-checked DSL/JSON/YAML (or borrow LLVM TableGen), with a Rust/Python generator producing encoder tables, decoder tables, documentation, syntax highlighting, and test vectors at once. Drop the Perl dependency; express template priority explicitly, replacing implicit contracts like "jcc8 must come first" that rely on data order.
2. **Eliminate the sizing/emission dual implementation**: implement the encoder once — first emit the instruction into a section buffer with fixups, then in the relaxation stage recompute displacements from fixups and patch in place; or derive both `calcsize` and `emit` automatically from one declarative byte-code description. This mechanically kills the whole class of "length inconsistent between passes" bugs.
3. **Explicit context objects replacing global variables**: an `AssemblerContext` holds the section table, symbol table, diagnostics, current pass, and output format instance; each backend is a trait/interface object with instance state, registered at runtime, reentrant, and able to instantiate several in parallel in tests; segment numbers become a typed `Location { section, offset, kind }`, fully replacing segment parity-bit encoding.
4. **Structured IR and source maps**: preprocessing output is a token stream with spans (token-tree macro expansion), parsing produces typed IR with spans, expressions are an explicit DAG (with relocation/segment-base/WRT nodes), and diagnostics carry source snippets plus the macro expansion chain; this would greatly improve macro debugging, IDE navigation, and error message quality.
5. **Diagnostics and fault tolerance**: report multiple errors per assembly with recovery; stable, machine-readable error codes; `warnings.dat`'s role replaced by a versioned diagnostic catalog.
6. **Output layer**: keep the self-contained object-file writers (NASM's deterministic output is an important asset), but extract the common ELF/COFF/Mach-O logic (sections, symbols, relocations) into one parameterized library — `output/outlib.h` already has `ol_*` written and unused, precisely the unfinished prototype of this route. Debug formats should use a separate library rather than copying DWARF implementations into headers.
7. **Tests as first-class citizens**: golden coverage for every backend; asm→obj→disasm round-trip property tests; differential testing against GAS/LLVM; fuzzing the parser/macro expander; sanitizers in CI.
8. **Tooling**: make the core an embeddable library plus a thin CLI shell, with an accompanying LSP server; keep a libc-free WASI/embedded build possible.

**The trade-off must be stated plainly**: a from-scratch rewrite would lose the 30 years of accumulated compatibility — "any NASM syntax assembles, and the generated bytes are exactly identical" — which is NASM's greatest real value. A more realistic path is therefore not to overthrow it but to "keep frontend semantics unchanged while replacing internals incrementally", with golden tests as the safety net.

## 8. Actionable Improvement Recommendations (Ranked by Cost-Effectiveness)

1. **Fill the test blind spots** (high benefit, low cost): add golden cases for ndisasm; add ELF/COFF/Mach-O regression tests for relocations, symbol tables, and DWARF/CodeView; introduce asm↔disasm round-trip and fuzz differential testing; migrate manually inspected items like `test/changed.asm` into golden.
2. **Finish the legacy interface migration**: take the modern fields of `struct out_data` (`toffset/tsegment/twrt/relbase`) as the standard, strip `legacy.*` backend by backend, delete `OUT_REL1/2/4/8ADR` and `nasm_ofmt_output()`; clean up `null_reset` along the way.
3. **Give the backends a context**: first collect the `static` globals of the messiest, `outmacho.c`, into a `struct macho_ctx` threaded through the parameters, then extend to other backends; this makes parallel testing and libraryization possible.
4. **Eliminate the sizing/emission inconsistency**: add shared property tests to `calcsize()` and `gencode()` (random template × random operands), and upgrade length inconsistency from an error report to an internal assertion with detailed context.
5. **Remove implicit ordering contracts**: add explicit priority/flag fields to `itemplate`, replacing hacks like `asm/assemble.c:713`'s "must come first".
6. **De-Perl**: first bring the current generated artifacts into a reproducible build (pinned generator script version + byte-level verification), then replace the generator incrementally with Python/Rust; at the same time decouple `MAXPREFIX`/`PPS_BITS` from the token hash layout.
7. **Structure the segment model** (long-term, high cost): per the TODO at `include/nasm.h:114-115`, replace segment-number parity encoding with a struct, migrating eval/exprlib/backend relocation in stages; guard output equivalence with golden tests at every stage.
8. **Clean up the deprecated layer**: evaluate DOS/TASM/ancient backends one by one following the precedent of RDOFF's removal in 2.16, downgrading to warnings first and then issuing a long-term maintenance statement for the `-t` compatibility switch; never delete silently.
9. **Wire up existing capability**: implement `debug_smacros/debug_include/debug_mmacros` in the ELF backend so macro-level DWARF actually works; either enable or delete the unused `ol_*` infrastructure in `output/outlib.h`.
10. **Keep making things configurable**: fold the remaining fixed limits (macro parameters are already configurable as of 3.02) into `nasm_limit[]` / `%pragma limit`, avoiding a repeat of problems like "a 10-character instruction name blows MAX_SYMBOL".

## 9. Conclusion

NASM's architecture can be summarized as: **a clear preprocess—parse—multi-pass encode—backend output pipeline, plus a code-generation system whose source of truth is data tables, with thirty years of transitional structures deposited on top for compatibility's sake**. What is most worth learning from it is "describe the instruction set with data, solve forward references with multi-pass convergence, isolate format differences with function tables"; what is most worth improving is "the unfinished interface migration, segment semantics expressed through bit tricks, global static state, and a test system that tests almost only the bin format". A from-scratch design should keep the first three and modernize the implementation means, but any rewrite must take "byte-level compatibility with NASM's existing output" as its first constraint, or it will lose this tool's real moat.
