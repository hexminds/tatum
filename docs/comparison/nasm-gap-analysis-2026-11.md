---
title: Tatum vs NASM Gap Analysis and Improvement Landing Report (2026-11)
doc_id: COMPARE-NASM-GAPS
version: 2.1
status: Archived
owner: funnyddq
last_reviewed: 2026-12-17
source_of_truth: false
---

# Tatum vs NASM Gap Analysis and Improvement Landing Report

> **This file is a comparative analysis report, not an authoritative source of behavioral fact.** Where it conflicts with [`../syntax-v0.1.md`](../syntax-v0.1.md), [`../design-insn-tables.md`](../design-insn-tables.md), or [`../development-status.md`](../development-status.md), those documents prevail. Runtime numbers quoted here (form counts, case counts, gate counts) always take [`../development-status.md`](../development-status.md) as the single source; this document only records the **comparative measurements** as intermediate data and establishes no numbers of its own.
>
> NASM's role in this project is "the byte-for-byte baseline", not a design standard (see [`../reference/sources.md`](../reference/sources.md) §1, S-02, and the Non-goal in [`../charter.md`](../charter.md) §3.1). Wherever something differs from NASM, the criterion is "consistent with the SDM + decodable back to the source syntax", not "how NASM writes it".

## 0. How to Read This Report

| Section | Content | Reader |
| --- | --- | --- |
| §1 | Remediation progress overview (which batch landed, anchored to which TC/ADR) | Everyone |
| §2 | Functional and compatibility gaps: fixed / still missing | Users, porters |
| §3 | Architectural ceilings and recommendations | Maintainers |
| §4 | Performance measurements (cross-sectional + before/after) | Maintainers |
| §5 | Ordering of remaining items and open judgment calls | Maintainers |
| §6 | Reproduction method | Maintainers |
| §7 | **NASM's own defects** confirmed this round (do not copy) | When assigning blame |

**Scope**: architecture / feature coverage / encoding length / performance / diagnostic interaction. **Out of scope**: line-by-line syntax comparison (that is the job of [`../syntax-v0.1.md`](../syntax-v0.1.md)), target format coverage (see [`../plan/roadmap.md`](../plan/roadmap.md) §12).

## 1. Remediation Progress Overview

The initial analysis produced eight batches, T1–T8. As of 2026-11-19, T1, T2, all of T4, and the text layer of T5 have landed:

| Batch | Content | Status | Anchor |
| --- | --- | --- | --- |
| T1 | `mov r64, imm64`, `rax` accumulator short forms, `test rax, imm32`, `movsxd`/`pushfq`/`popfq`/`st0`–`st7` aliases | **Landed** | TC-032 / ADR-0031 |
| T2 | 64-bit FS/GS segment override + fixing self-contradictory error text | **Landed** | TC-032 / ADR-0031 |
| T1′ | `db 'hello'` multi-byte single quotes, ELF64 section alignment following the data, spurious `%assign` warning | **Landed** (found incidentally during analysis) | TC-032 / ADR-0031 |
| T6 | Length preference: `mov r64, imm32` zero-extended short form, `[reg*s]` address compaction | **Partially landed** (no general preference layer) | TC-033 / ADR-0032 |
| T4 | Three quadratic paths that look up by name (symtab growth, `global`, relocation index) | **Landed** | TC-034 / ADR-0033 |
| T4 | Deduplicating `--list` xrefs | **Landed** | TC-035 / ADR-0034 |
| T3 | Multi-error recovery + `--max-errors` | **Not done** | Needs its own card (cross-module) |
| T4 | Merging the relaxation round with pass 1 | **Landed** (−23%, right down to the theoretical non-relaxing floor) | TC-037 / ADR-0036 |
| T4 | `#const` scope linear search | **Landed** (16k constants −94%) | TC-036 / ADR-0035 |
| T5 | Token interning + arena | **Partially landed**: text interning and the arena are done (−18%), node/token array arenas are not | TC-038 / ADR-0037 (remaining items in `../plan/roadmap.md` §12 P14) |
| T7 | Instruction coverage backfill (PCLMUL/SHA/CET/system family/BMI1/x87 environment/AVX-512/3DNow!) | **Five batches landed, census at zero** (TC-045…049, 136 entries total) | TC-045…048 (pure data rows, no ADR), TC-049 (new encoding kind → ADR-0043) |
| T8 | `-g` debug info (all object formats) | **Landed** (TC-136/138/139, ADR-0099/0101): ELF's DWARF 3, Mach-O's DWARF 2 (four `__DWARF` sections), win's CodeView 8 (`.debug$S`/`.debug$T`); same source semantics cross-check identical | ADR-0099 / ADR-0101 |
| T8 | `-w`/`-Werror` warning grading | **Landed** (TC-137 / ADR-0100, 2026-11-26): `-Werror`/`-w+error` global promotion, `-Werror=<code or prefix>` promotion by spec, `-Wno-<code or prefix>` as a `--suppress` alias; suppression precedes promotion, notes are not promoted | ADR-0100 |

One lesson has been written into the process: **comparative testing conclusions must land in this directory** (`docs/comparison/`); analysis drafts in temporary directories must after conclusions form either be promoted or deleted, and may not be left hanging long-term as semi-authoritative material.

## 2. Functional and Compatibility

### 2.1 Fixed: Four Hard "Cannot Express the Code" Gaps

Three of the four P0s are fixed (TC-032):

| Gap | Before | After |
| --- | --- | --- |
| `mov r64, imm64` | Only `movabs` could write it; `mov rax, 0x100000000` reported out of range | `mov gpr64,imm` gains a `B8/o+io` row; `movabs` is kept as an equivalent spelling |
| 64-bit FS/GS segment override | Both syntaxes rejected (TLS / per-CPU code unexpressible) | `fs:`/`gs:` are legal in long mode; other segment names report "has no effect in 64-bit mode" |
| `db 'hello'` | Reported "character constant must contain exactly one byte" | 1..8 bytes packed little-endian |
| `%assign` repeated assignment | Warned on every assignment (amplified linearly inside `%rep`) | Only `#define`-style constructs report redefinition |

Along the way a **long-standing silent wrong-code bug** was also fixed: `imm8_ext_fits` clamped the width to 4 bytes, so `and rax, 0xFFFFFFFF` was assembled into the bytes for "AND with -1" (wrong value, no error). The root cause is that `wb` must take the **operand width** (capped at 8) rather than `min(width,4)`.

**Still unfixed**: multi-error recovery. `asm_pass` returns immediately on error, so in a 200k-line file only one error can be fixed per round — that is **interaction cost ×N**, and it hurts daily use more than any encoding defect. Doing it requires three things: (1) an independent `ok` per statement; (2) still advancing `sec.size` after an error (using an estimated length), otherwise all subsequent addresses are wrong and a flood of spurious errors results; (3) a cap (`--max-errors`, default 10). This is a cross-module change (parse/emit/data/labels all need to "fail but still have a length"), so it must be a separate project.

### 2.2 Fixed: Encoding Length (Previously in Conflict with the "No Equal-Length Gaps" Conclusion)

| Spelling | Tatum before | NASM | Tatum after |
| --- | --- | --- | --- |
| `add rax, imm32` and 7 more arithmetic instructions | `48 81 /r id` (7) | `48 05 id` (6) | `48 05 id` (6) |
| `test rax, imm32` | `48 F7 /0 id` (7) | `48 A9 id` (6) | `48 A9 id` (6) |
| `mov rax, imm32` (0..2³²-1) | `48 C7 /0 id` (7) | `B8+r id` (5) | `B8+r id` (5) |
| `mov r8, imm32` | `49 C7 C0 id` (7) | `41 B8 id` (6) | `41 B8 id` (6) |
| `mov rax, [rax*2]` | `48 8B 04 45 00000000` (8) | `48 8B 04 00` (4) | `48 8B 04 00` (4) |

- The first four share one root cause: the accumulator short forms previously went only as far as `al/ax/eax`. The fix is to add a `rax` data row (type word `rax`, going through the generic `OPK_FIXREG` match branch), **not** to add special-case code.
- The `mov r64, imm32` case cannot be solved by "adding a form": NASM **chooses the path by value**. This repo, inside the "first match + line order" model, uses a **new immediate code `idz`** (4 bytes, zero-extended, no REX.W) plus line order, equivalent to "declare the narrow-range form first" (ADR-0032 D1).
- `[reg*s]` is an address optimization: when there is no base, rewrite it **at parse time** into `[reg + reg*(s-1)]`, reducing the scale to 1/2/4/8 and saving the disp32 (ADR-0032 D2).
- Measured total: a 200k-line `int` corpus went from 600000B to parity with NASM's 587500B (previously +2.1%).

**Explicitly not done**: the general preference layer that "collects the first K matching forms and encodes each to take the shortest" (ADR-0032 D3). `emit_*_form` emits diagnostics internally, so trial-assembling several forms requires distinguishing "trial attempt failed" from "genuinely written wrong", a risk equal to batch E's refusal to migrate the hand-written encoder. This batch obtained its gains with explicit spellings of under ten lines each.

### 2.3 Still Missing: Instruction Coverage

| Category | Missing items | Impact |
| --- | --- | --- |
| SSE2 | ~~`pmovmskb r32, xmm`~~ **added** (TC-042, plus the xmm forms of `pinsrw`/`pextrw`) | Closed |
| AES neighborhood | ~~`pclmulqdq` entirely absent~~ **added** (TC-045: legacy and VEX forms; EVEX 512-bit added by TC-135, EVEX 128/256 by TC-257) | Closed |
| SHA | ~~`sha1rnds4`/`sha256msg1`~~ **added** (TC-045, seven entries across the family) | Closed |
| CET | ~~`endbr64`/`endbr32`~~ **added** (TC-046, including `rdssp*`/`incssp*`/`wrss*`/`wruss*`/`saveprevssp`/`rstorssp`/`setssbsy`/`clrssbsy`) | Closed |
| System/privileged | `sysret`, the `xsave` family, the whole VMX family, `rdfsbase`/`wrfsbase`, `clflushopt`/`clwb`, `prefetchw`/`prefetchwt1`, `icebp`/`int1`, `clac`/`stac` — **added** (TC-046); `fxsave`/`fxrstor`/`fxsave64`/`fxrstor64`, `ldmxcsr`/`stmxcsr`, the six x87 environment/state-block entries, the eight `fcmov*` entries — **added** (TC-047) | Closed |
| BMI1/ADX | **BMI1 is almost entirely missing**: `andn`, `bextr`, `blsi`, `blsmsk`, `blsr` (only `tzcnt` present); plus `adcx`, `adox`. BMI2 is conversely complete | Optimized code |
| 3DNow! | ~~24 arithmetic entries + `femms` + `prefetch`~~ **added** (TC-049): `0F 0F /r` + suffix imm8 is a new encoding kind | Closed (census at zero) |
| AVX-512 | ~~`vpbroadcastb/w`~~, ~~`vpcompressd`/`vpexpandd`~~, ~~`vp2intersect*`~~, ~~`vpmadd52*`~~, ~~`vmulti…`~~ **added** (TC-048, 24 entries, including scalar and packed forms of `vreduce*`/`vrndscale*`/`vgetexp*`/`vscalef*`); ~~the EVEX forms of `vpclmulqdq`~~ (512-bit TC-135, 128/256-bit TC-257) and ~~`vgf2p8affineqb` (GFNI)~~ are both added | Closed |
| gather | Only accepts 2 operands (`vgatherdps xmm, vsibx`), while NASM is 3 operands (destination, VSIB memory, mask) | Existing data rows are incompatible with NASM source; needs a design decision |

Aliases fixed: `movsxd`, `pushfq`/`popfq`, `st0`–`st7` (previously only `st(N)` was recognized). x87 names are now unified by `x87_name_index()`, which accepts all three spellings: `st`/`st(N)`/`st0`–`st7`.

Order of magnitude: these are not "AVX-512 corner cases" but the dozens of most-used instructions from 2005–2020. Under the three-layer model, the vast majority are **layer-1 pure data changes** (edit `insns.dat` + regenerate), low cost and direct benefit, but each must be cross-checked byte for byte against NASM.

### 2.4 Pseudo-instructions and Syntax (Established Design, No Change)

| Feature | NASM | Tatum | Note |
| --- | --- | --- | --- |
| `incbin` | Yes | No | Embeds binary firmware/fonts; no substitute (only via the preprocessor) |
| `times` | Yes | No | `resb`/`#repeat` can substitute, but porting requires code changes |
| `equ` | Yes | No (`#const`) | A deliberate design choice, but all NASM code must change |
| `dq 1.5` | Yes | Error (requires `double`) | Minor friction |
| `dw "hi"` | Yes | Error (strings only allowed with `db`) | Minor friction |
| `mov [eax], 1` | Defaults to byte, **no warning** | Error | Tatum is safer; NASM code relying on the default will not assemble |

These are **language design** differences, executed per [`../syntax-v0.1.md`](../syntax-v0.1.md), and not changed just because "NASM can assemble it".

### 2.5 Diagnostics and Interaction

- **Leading**: full `file:line:col` coverage, message quality at the level of `operand N of 'x' must be ...`, and macro expansion backtrace chains. This area is a notch ahead of NASM and should be maintained.
- **Warning grading added** (TC-137 / ADR-0100): `-Werror`/`-w+error` promote everything, `-Werror=<code or prefix>` promotes by spec, `-Wno-<code or prefix>` equals `--suppress`; an invalid spec reports `CL023`. Deliberate deviation: specs use only Tatum's 11 two-letter prefixes or five-digit codes, not NASM's `user`/`pp-*` semantic classes; pure enable (`-WPP072`) is explicitly rejected, because Tatum has no warnings that are off by default. Configuration keys and the `--disasm` exit are out of scope.
- **`-g` debug info**: DWARF 3 for ELF32/ELF64 (TC-136 / ADR-0099), DWARF 2 for Mach-O 32/64 (TC-138), CodeView 8 for win32/win64 (TC-139) are all in place, with semantic cross-checks matching NASM 3.02; deliberate deviations: producer/absolute paths differ and byte comparison is not possible; local variable/type DIEs and `.debug_frame` are not implemented. No gdb / llvm-pdbutil on this machine, so consumer-side end-to-end verification is still pending.
- The first line of `--help` still says "macro preprocessor for assembly", inconsistent with the assembler's positioning.

## 3. Architecture

### 3.1 The Ceiling of the First-Match Model (Structural, Partially Mitigated)

`enc_insn_db()` walks `insns.dat` in line order and emits the first full match. The advantage is zero ambiguity and explainability; the cost is that **any optimization that "prefers by value/by context" has nowhere to live**.

Two paths have mitigated this, and **neither overthrows first-match**:

1. **Express the value-range rank through line order**: narrow-range forms must be declared first (the generator validates with `IMM_RANK`). The three-way choice for `mov r64, imm32` and `83` preceding `81` for `add r64, imm8` both follow this rule.
2. **Add a new immediate code**: `idz` compresses "4 bytes + zero-extended + no REX.W" into one code; a code fixes three things at once, so no flags need to be added to the encoding string.

What still cannot be expressed: **global optimization levels** such as `-O0/-O1/-Ox`. Only a genuine introduction of those would require considering a general preference layer (and solving the "trial attempt failed vs genuinely written wrong" diagnostic distinction).

### 3.2 Triple Repeated Parsing: the Relaxation Round Can Be Merged with Pass 1 (Not Done, Highest Payoff)

Current flow:

```
relax_step × N   ← one full "pass 1" per round (rebuild the symbol table, re-parse all operands)
pass 1           ← one more time
pass 2           ← one more time
```

Measured cost: a branch-free file (200k lines of `mov rax, rbx`) takes 0.475s by default and 0.374s with `--branch-relax none` → **21% of the time is spent on a relaxation round that changes nothing**.

Moreover, when `changed == false` exits, **the last round's layout and symbol table are exactly what pass 1 would compute** (`a.syms`, `sec.size`, `branch_near` are all in place), so they can be reused directly, saving one full pass. Payoff −15% to −21%, zero semantic risk, but the relax round's `Asm` must be promoted to the final layout: four areas of semantics need re-confirmation — listing recording, `asm_validate_decls`, applying globals, and pass 2's size reset — which is why ADR-0033 D4 judged it to need its own card.

### 3.3 Constant Overhead (Partially Reduced, the Rest Still Actionable)

- `dispatch_insn()` first does `string_lookup(mn)` (a linear scan of 20 `strcasecmp` calls, run on every statement), then a binary search in `insn_db_lookup()`, and anything not in the table goes through an if chain of 14 `strcasecmp` calls. Suggestion: sort the string instruction table + binary search, and turn the hand-written chain into a static table + binary search. Zero risk, estimated 3–5%.
- `merge_local_refs()` `malloc`s a copy of the operand token on **every statement** and `strcpy`s it character by character, even when none of them reference a local label. When there is no `.` token, just return the original slice.
- `is_punct()` can fast-path on `text[0]`/`text[1]`, avoiding `strcmp` calls (5–10 per statement).
- Single-entry mnemonic cache (`last_mn` → `InsnDef*`): consecutive occurrences of the same mnemonic are very common in real code.

Already reduced: generation-time sorted index + binary search for `reg_lookup` (ADR-0029); the three name-based table lookups (ADR-0033); listing xref deduplication (ADR-0034).

### 3.4 No Error Recovery Framework

See the last paragraph of §2.1. It requires "fail but still have a length" to run through parse/emit/data/labels; recommended as a separate project.

### 3.5 ELF64 Section Alignment (Fixed)

```
section .data + dq 0    → sh_addralign from 1 to ≥8
section .text + nop     → sh_addralign from 1 to ≥16
```

Fix: `asm_data`/`asm_float_data` raise `max_align` by element width, `sec_default_attrs` supplies a default floor per section, and finally `sh_addralign = max(attr_align, max_align)` (TC-032).

Consequence note: before the fix, `.data` could be placed at an arbitrary address by the linker, and alignment-requiring accesses such as `movdqa`/`vmovdqa` would #GP outright.

### 3.6 Duplicated Implementation Across Two Frontends (Long-Term Cost)

`preproc` (`preproc.c` + `lexer.c` + `macro.c` + `expr.c`) and `lang` (the `lang_*` family) each implement their own lexer, macro system, and expression evaluation. The operator semantics of `expr.c` and `lang_eval.c` must be kept in sync by hand.

Recommendation, to be written as a hard constraint: position the `%` frontend as a **compatibility layer** — text-level macro expansion only, explicitly no further extension; all new capability goes only into `lang`. The current roadmap is de facto in that state, but it is not written as a rule.

### 3.7 Shortcomings of the Library API

`tatum.h` only has `tatum_run_file/stream` (file in, file out), and lacks:

- memory in / memory out (`tatum_assemble(src, len, ...)`) — embedding into IDEs, editor plugins, and a WebAssembly build all stall here;
- structured diagnostics (only a sink callback; errors are not queryable);
- `abi_version` in `TatumOptions`, so binary compatibility cannot be determined;
- an interface that parses without emitting (needed for syntax checking/formatting).

### 3.8 Generated Artifacts Coupled to Compile Time

`lang_insn_tables.h` is a C static array; the benefit is that it can be validated and diffed, the cost is that changing one data row recompiles all of `lang_asm.c`. If the form count ever exceeds ten thousand, consider a compact SoA + string pool to bring each form down to ~16 bytes, improving the cache line count of the first-match loop. Not a bottleneck today (~2300 forms).

## 4. Performance Measurements

### 4.1 Cross-Sectional Comparison (2026-11-19, Release)

| Scenario | Tatum | NASM 3.02 | Ratio |
| --- | --- | --- | --- |
| 200k lines of `int` (assembly) | **0.585s** | 1.290s | 0.45× |
| 200k lines of `vec` (AVX/SSE) | **0.613s** | 1.390s | 0.44× |
| 150k lines macro-heavy (preprocessor vs `-E`) | 0.411s | 0.351s | 1.17× |
| Peak memory, 200k lines (before TC-038) | **156 MB** | 13 MB | 12× |
| Peak memory, 200k lines (after TC-038) | **128 MB** | 13 MB | 9.8× |
| Peak memory, 800k lines (before TC-038) | **597 MB** | 23 MB | 26× |
| Output size, 200k `int` | 600000 B → **587500 B** | 587500 B | Parity (was +2.1%) |

**Conclusion**: the speed advantage is real (about 2.2×), but **memory is an order-of-magnitude disadvantage**, and it grows with scale.

Where the memory goes (staged sampling, 800k lines):

```
lexing only (--dump-tokens)     270 MB
full frontend (--emit-asm)      587 MB   ← +317MB: AST + IR token copies
full assembly                   595 MB   ← the assembly passes add only 8MB (section bytes are frugal)
```

The root cause is clear: `push_tok()` `str_dup`s every token, and `lang_tokvec_free` frees them one by one; IR then **copies the result again** (`tb_push_clone`). 3.7M tokens × (24B struct + 16B malloc header + text) ≈ 200MB per copy, and two copies means 400MB+.

**Implemented (TC-038 / ADR-0037)**: after token text interning + arena landed, 200k lines under `--emit-asm` went **156 → 128.1 MB**, full assembly **159 → 130.9 MB**, `--dump-tokens` **87 → 69.4 MB** (each −18% to −20%); runtime also dropped from 0.382s to **0.262s** (branch-free corpus). The estimate of "597MB → 120–180MB" falls inside the corresponding range at the 200k scale, with no divergence.

**The remaining floor is unrelated to text**: of the 131 MB at 200k lines, 83 MB is **three copies of `LangTok`** (lexer vector, AST raw tokens, IR tokens) at ≈28 MB each, compounded by `LangTokVec`'s doubling capacity (1.15M tokens ⇒ 2.1M slots ≈ 50 MB). Only two routes remain for further reduction — an arena for node/token arrays, or having IR directly alias AST token slices (zero-copy for unexpanded statements). Both touch structure lifetimes; logged as P14 in `../plan/roadmap.md` §12.

### 4.2 Quadratic Paths (Four Fixed, One Not)

| Path | Before | After | Anchor |
| --- | --- | --- | --- |
| symtab bucket count fixed at 1024 | 160k labels 0.862s | **0.473s** (−45%) | ADR-0033 D1 |
| `global` application linearly scanning symbol order | 16k symbols + 16k globals 0.640s | **0.408s** (−36%) | ADR-0033 D2 |
| Relocation symbol index linearly scanning the whole table | 8k relocations 0.119s | **0.063s** (−47%) | ADR-0033 D3 |
| Deduplicating `--list` xrefs | 50k references 0.414s → 100k **11.128s** (scale ×2 → time ×3.9) | 100k references **0.689s** (xref overhead 10.658s → 0.212s, −98%) | ADR-0034 |
| `#const` scope linear search | 8k constants 0.245s (≈15µs/line, baseline 3µs) | **0.029s** (16k: 0.713s → 0.042s, −94%) | ADR-0035 |
| Relaxation round rerunning pass 1 | 200k lines 0.498s / 0.470s | **0.382s / 0.361s** (−23%, hugging the `--branch-relax none` floor) | ADR-0036 |

Three lessons worth reusing:

1. **"Sort + binary search/grouping" is this repo's standard playbook** (`reg_lookup`, `name_idx_*`, xref aggregation); there is no need to reach for hashing, and open addressing is used only for **online deduplication** (where uniqueness is required at insertion).
2. **Performance numbers must be measured before and after yourself**: stash the source, rebuild, and measure; do not quote old reports.
3. **Zero product change is the best acceptance test**: the three batches changed no golden or unit-test expectation, and a full ctest passing in both configurations is the evidence.

### 4.3 Fixed Overhead Per Statement

> The numbers in this section are the baseline before TC-037/TC-038 (0.585s), kept as a decomposition reference; after those two batches the same corpus is down to 0.262s, and the proportional structure has not been re-measured.

200k lines in 0.585s ≈ 2.9µs/line. Decomposed with switches (`--emit-asm` includes text rendering, so the "frontend" item is somewhat overstated): frontend ≤0.22s (about 35%), the two assembly passes ≥0.235s (about 40%), relaxation round 0.13s (22%).

Repeated work per statement per pass: `merge_local_refs` copies all tokens, `split_operands` allocates a slice array, `parse_operand` builds an expression AST for every operand, and `lang_expr_free` then frees them one by one. **The same statement is parsed 3–4 times**, each time re-`malloc`/`free`-ing the whole AST.

Mid-term direction: cache the parsed operands in a table hanging off IR, reuse them across both passes, and recompute only for `$`/symbol evaluation; combine with an arena allocator. This is the same batch of work as the token interning in §4.1.

## 5. Ordering of Remaining Items

| Batch | Content | Payoff | Risk |
| --- | --- | --- | --- |
| **T3** | Multi-error recovery + `--max-errors` | Daily efficiency (interaction cost ×N) | Medium (length estimation across parse/emit/data) |
| **T4′** | Merge the relaxation round with pass 1 | −15% to −21% time | Low (local reuse) but broad in semantics; needs a design doc first |
| **T4″** | Change `#const` scope to a small open-addressing table | Large constant sets −80% | Low (local to `lang_exec.c`) |
| **T5** | Token interning + arena | Memory −3 to −4×, lexing −20% to −30% | Medium (broad changes, needs full regression) |
| **T6′** | General length preference layer (if `-O` is introduced) | Further output reduction | Medium-high (diagnostics must not regress) |
| **T7** | Instruction coverage backfill | Real code assembles | Low (pure data, cross-checked entry by entry) |
| **T8** | `-g` debug info (ELF DWARF3 / Mach-O DWARF2 / win CodeView8, TC-136/138/139), `-w/-Werror` (TC-137) | Debuggable + controllable noise | Closed; consumer end-to-end verification pending |

Prerequisite actions (per `process/change-control.md`): T3/T4′/T5/T6′/T8 fall in the yellow zone and need an ADR + TC card first; T7 is a pure data change and still needs a card, but can be merged into one "data backfill" card.

### 5.1 Judgment Calls Still Pending

1. **The 3-operand form of gather**: existing data rows are 2-operand, while NASM is 3-operand. **Fix the data** (change the syntax, breaking existing cases) or **add an alias** (accept both, introducing ambiguity)?
2. **Whether to introduce the `-O` concept**: only do "take the shortest within equal length" (no levels), or follow NASM with `-O0/-O1/-Ox`? The former costs far less and is consistent with the "explainable" positioning.
3. **Whether to freeze the `%` frontend**: recommended as a hard constraint (§3.6), but it would affect existing NASM-compatible code.
4. **The granularity of T3's length estimation**: should an erroring statement advance `sec.size` by "maximum possible length" or by "0 bytes"? The former produces no cascading spurious errors, but makes the address column inconsistent with the final output.

Two decisions already made, recorded here as conclusions: `mov r64, imm64` goes with "add `B8+io` to `mov`" (equivalent to `movabs`, ADR-0031 D1); single-quoted multi-byte **changes to string semantics** (ADR-0031 D5), with `NOT_NAMES` letting the doc gate know that `db/dw/dd/dq/float/double` are not CPU names.

## 6. Reproduction Method

```bash
export PATH="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin:$PATH"
unset http_proxy https_proxy HTTPS_PROXY HTTP_PROXY PYTHONPATH
cmake --build temp/build-rel --config Release
```

- **End-to-end timing**: `python tools/bench/bench_assemble.py --exe
  temp/build-rel/bin/Release/tatum.exe --lines 200000 --profile int` (both the `int` and `vec`
  profiles, taking the minimum of several runs after warmup; criterion in ADR-0029 §4, not in CTest).
- **Per-instruction byte cross-check**: `tests/compare_nasm/nasm_diff.py` (CTest `nasm_diff_8086`) and `tests/compare_nasm/iced_check.py`; temporary probes for a single instruction need **a separate directory per case**, otherwise stale output files cause an "error" to be misread as "silent wrong code".
- **Scale curve for listing xref**: the corpus is `L_i: nop` + `jmp L_i` in N groups each — references resolve in place and all go through `asm_note_ref`, the worst case for the dedup path; the control is the same corpus without `-l`. The 50k/100k tiers in this report were generated from it; the script was one-off and not checked in.
- **Memory**: `tasklist` polled every 30ms to take the peak, sampled in three tiers: `--dump-tokens` / `--emit-asm` / full assembly.
- **Assigning blame**: byte differences are always read back with iced-x86, the interpreter being the one Python 3.15 that has `iced-x86` installed; NASM 3.02 serves only as a baseline, never as a standard.

## 7. NASM's Own Defects Confirmed This Round (Do Not Copy)

| Spelling | NASM 3.02 | Criterion conclusion |
| --- | --- | --- |
| `crc32 rax, byte [rbx]` | Misses `REX.W` (`F2 0F 38 F0`, iced reads it back as `crc32 eax, …`) | **Tatum is correct** (`F2 48 0F 38 F0`) |
| `and rax, 0xFFFFFFFF` | Emits `48 83 E0 FF` (wrong-value bytes, warning only) | **Tatum errors** (no silent wrong-value bytes) |
| `add rax, 0xFFFFFFFF` | Emits `48 83 C0 FF` (same) | Same as above |
| `smsw` (16-bit), the 64-bit forms of the descriptor family | Misses `0x66` / `REX.W` | Tatum is correct (BUG-015) |
| `[rax*2]` | Assembles to `[rax+rax]` via a base/index trick, shorter | Semantically equivalent; an optimization (TC-033 has caught up) |
| `xchg eax, eax` | `87 C0` | Tatum emits `90` (NOP), equivalent and shorter |
| `vgetexpss xmm0, xmm1` (the old two-operand spelling) | **Rejects** (`invalid combination of opcode and operands`) | **Tatum also rejects**: the SDM/NASM three-operand NDS form is authoritative, and the old two-operand convention (vvvv=0) silently picks the wrong source register; corrected by ADR-0192. The three-operand spelling is byte-identical to NASM (`62 F2 75 08 43 C2`), and the same holds for `vgetexpsd` |
| `vreducess xmm3, xmm4, 3` (shorthand where destination doubles as the middle operand) | Accepted, vvvv=destination (`62 F3 65 08 57 DC 03`) | **Tatum has aligned** (ADR-0193): the old row pinned vvvv to 0 (`62 F3 7D …`), silently swapping the source when the destination was not `xmm0`; the shorthand is now kept as three-operand NDS, expanded with vvvv=destination, bytes matching NASM; the same for `vrndscaless/sd` and the two FP16 entries |
| `vreducess xmm0, xmm1, 1` (the old three-operand spelling) | **Rejects** (SDM/NASM require four operands) | **Tatum also rejects** (`AS081`, expects 4 operands), corrected by ADR-0193 |
| `vgetmantss xmm0, xmm1, 3` (shorthand omitting the middle operand) | **Rejects** (`invalid combination of opcode and operands`) | **Tatum also rejects** (ADR-0193 marks scalar `vgetmant*`/`vgetexpsh` as `NOOPT`); the four-operand spelling is byte-identical to NASM |
| `sysretq` | Not recognized (treated as an orphan label, 0 bytes + `label-orphan` warning) | **Tatum registers it** (P28-M1 / TC-390, 2026-12-17) as `48 0F 07`, rejected outside 64-bit mode; bare `sysret` stays `0F 07`. This is a temporary exception to the earlier SDM-only naming convention (planned replacement: the `o64` standalone prefix after P28): the OS return path writes `sysretq`, and an unregistered name would emit zero bytes. Bytes follow the SDM and iced-x86; NASM 3.02 is not a naming criterion |
| `pmulhrw mm1, mm2` (3DNow! `0F 0F /r B7`) | **Does not recognize this spelling** (`instruction expected`) — 3.x keeps only AMD's `pmulhrwa`, same bytes `0F 0F CA B7` | **Tatum registers it** (`0F 0F CA B7`): 3DNow! is not in the SDM, and the authority is AMD APM Vol 3 (`pmulhrw`); the byte baseline matches NASM's `pmulhrwa` byte for byte (re-verified 2026-11-20, see §7.1) |
| `cpu athlon` (NASM's `cpu` directive) | Does not recognize this model name (`unknown CPU type or flag`) | Irrelevant to this implementation (the two cpu name tables were never the same) |

The criterion is always "consistent with the SDM + decodable back to the source syntax", not "how NASM writes it".

### 7.1 A Second Byte Baseline for `pmulhrw` (Added 2026-11-20)

When TC-049 closed, `pmulhrw` had only the iced-x86 readback, and the gap was recorded as "missing a second baseline". Review found that a baseline did exist, but **it used a different mnemonic**: NASM 3.x registers 3DNow!'s `0F 0F /r B7` as `pmulhrwa` (the AMD version) and dropped the `pmulhrw` name — so "NASM does not recognize `pmulhrw`" is a naming difference, not a missing encoding. Measured:

```
; NASM 3.02
pmulhrwa mm1, mm2   →  0F 0F CA B7
pmulhrwa mm3, [eax] →  0F 0F 18 B7
; tatum
pmulhrw  mm1, mm2   →  0F 0F CA B7
pmulhrw  mm3, [eax] →  0F 0F 18 B7
```

Both entries (register form and memory form) are byte-identical, and `ndisasm 3.02` reading back the same bytes also gives `pmulhrwa mm1, mm2`. **The mnemonic name is still `pmulhrw`** (AMD APM Vol 3's spelling, consistent with iced-x86, ADR-0043 D6); NASM's `a` suffix serves only as a byte baseline. With this, the "`pmulhrw` missing a second baseline" item in T7 is **closed**.

