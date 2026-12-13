---
title: "Introducing --syntax=nasm: providing NASM-compatible syntax on top of the preprocessor"
adr_id: ADR-0074
version: 0.29
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0074 Introducing `--syntax=nasm`: providing NASM-compatible syntax on top of the preprocessor

- **Status**: Accepted (funnyddq 2026-11-23T01:26+08:00 chose "byte-identical" + "`--syntax=nasm`" + "lexer + basic pseudo-instructions first". Adds a language dialect, L2 under `process/change-control.md` §5; the default dialect is unchanged, with zero migration of existing cases)
- **Date**: 2026-11-23 (v0.3: TC-109 closes the `struc` family, corpus 71/71; v0.4: TC-118 hands `-f bin` multi-section alignment to ADR-0082; v0.5: TC-119 hands `default rel|abs` to ADR-0083; v0.14: TC-128 completes `wrt ..gotoff/..got/..plt/..sym`, see ADR-0092; v0.15: TC-129 completes ELF bind/visibility and Mach-O `private_extern`, see ADR-0093; v0.20: TC-252 registers the 10 candidates of the P20 audit, see §4.2; v0.22: TC-293 registers the bracket pseudo-instructions, see §4.2; v0.23: TC-294 promotes 7 mapping forms, see §4.2; v0.24: TC-297 promotes `[absolute]`, see §4.2 and ADR-0209; v0.25: TC-298 promotes `[list]`, see §4.2 and ADR-0210; v0.26: TC-299/300 promote `[warning]`/`[map]`, see §4.2 and ADR-0211/0212)
- **Impact**: `include/tatum/tatum.h` (`syntax` field), `src/cli.c` (`--syntax`), `src/lang_lexer.c` (NASM lexing), `src/lang_asm.c` (`equ`, `section` attributes, bare-memory default width, `align` padding, the `struc` family, NASM conventions for memory expressions), `src/lang_run.c` (option passing), `tests/`
- **Related**: ADR-0070/0072 (frontend and pipeline), ADR-0069 (quotes and escapes), ADR-0068 (narrowing point and critical), ADR-0073 (`times`/`$$`, the basis of NASM spellings)

## 1. Background

### 1.1 The preprocessor layer is already semantically equivalent to NASM

`--frontend=preproc` expands the checked-in corpus libjpeg-turbo SIMD (71 independently assemblable files) and hands it to **NASM 3.02**; the product is byte-identical to "NASM assembling the original file directly", **71/71** (`docs/comparison/libjpeg-turbo-corpus-2026-11.md` §4). That is, the whole macro semantics of `%macro`/`%if`/`%assign`/`%include`/`%rep`, `%%` local labels, and `..@N.name` naming already line up.

### 1.2 The assembly frontend is another language, corpus 0/71

Handing the same batch of files straight to `--frontend=asm` (pp + lang), **0/71 pass**. The errors are highly concentrated (measured 2026-11-23T01:10+08:00, aggregated with `--max-errors 200`):

| Count | Code | Message skeleton | Root cause |
| --- | --- | --- | --- |
| 3559 | `LX004` | `unexpected character 'X'` | **3269 of them are `@`**: the `..@6.bs` produced by pp is a legal NASM identifier, but lang lexing does not accept it; another 290 are non-ASCII bytes in comments (`©`, `ä`) |
| 936 | `LX003` | `invalid numeric literal` | NASM literal forms such as `1_000`, `$1234`, `0FFh`, `0b1010` |
| 168 | `LX001` | `unterminated string literal` | **secondary errors**: the apostrophe in `; NASM doesn't ...` is taken as an opening quote—lang does not recognize `;` comments |
| 360 | `PP001` | `%elif without matching %if` | only on the 20 fragment files that NASM itself cannot assemble either, so not counted in the denominator |

At the same time, 51 "same NASM spelling" comparisons were run (assembling each once with `nasm -f bin` and once with `tatum -f bin`): **NASM accepts 46, Tatum passes 22, of which 21 are byte-identical**. The 24 that fail split into four classes: `;` comments (4), identifier character set (3), numeric literals (7), pseudo-instructions and syntax (`equ`, `section ... align=`, bare-memory default width, `align` padding, `default rel`, `struc`, `[es:di]`, `short`).

### 1.3 Why not change the default syntax

`syntax-v0.1.md` §1 writes "modern, concise, not bound by the MASM/NASM traditional syntax" as a design goal, and `nasm-gap-analysis-2026-11.md` §2.4 also marks differences like bare-memory default width and `equ` as "established design, no change". Changing the default dialect to NASM would rob the 280 test cases and every documentation example of meaning, and lose Tatum's own strict side (unknown escapes, bare memory must declare width). Therefore compatibility must be introduced as an **explicit dialect**.

## 2. Decision

### D1 Shape: `--syntax <tatum|nasm>`, default `tatum`

Orthogonal to `--frontend`: `--syntax=nasm -E` still fetches expanded text, and only `--syntax=nasm --frontend=asm` is "pp + NASM-syntax assembly". No new frontend value, avoiding the frontend combinations growing from 3 to 4. The default is unchanged, with zero migration of existing sources.

### D2 Lexing replicates NASM's character table and number rules

This is based on the NASM 3.02 source (`include/nctype.h`, `nasmlib/nctype.c`, `asm/stdscan.c`, `nasmlib/readnum.c`), not inferred from "what it looks like":

| Item | NASM rule | Implementation |
| --- | --- | --- |
| Identifier first character | letters, `_`, `.`, `@`, `?`, plus non-ASCII bytes with no ctype | same table |
| Identifier subsequent | first-char set + digits + `$`, `#`, `~` | same table |
| `..@N.name` | `.` is IDSTART, and the whole string is one identifier | when starting with `..`, scan the whole string (same for `..start`); a lone `.name` still remains "`.` + identifier", handed to the existing local-reference merge (`merge_local_refs`), without touching existing semantics |
| `;` | line comment (`stdscan` returns EOS on `;`) | in nasm mode, a line comment to end of line; in Tatum mode, `;` is still an on-line statement separator |
| Integers | prefixes `0x`/`0h`/`0b`/`0y`/`0o`/`0q`/`0d`/`0t` and `$`; suffix `<letter>`; `_` separator | per `readnum`'s `radix_letter` table: `b/y`=2, `o/q`=8, `h/x`=16, `d/t`=10; when both prefix and suffix appear, **take the larger radix** |
| `$` ambiguity | `$` followed by a digit → hex number; `$` followed by an identifier character → escaped symbol name; otherwise HERE | same criterion; `$$` is still BASE |
| Floats | contains `.`, `e±`, `p±` → float token | reuse the existing FLOAT token |
| Non-ASCII | non-punctuation non-ASCII bytes are identifier characters | same table (inside comments and strings they are skipped by byte anyway) |

### D3 Basic pseudo-instructions and default widths per NASM semantics

- **`equ`**: `name equ expr`, where the value is a **critical expression** (evaluated at layout time, no forward references). Semantically on par with `#const`, but it only appears in this dialect; referencing it yields a pure numeric value, with no relocation.
- **`section .name align=N [progbits|nobits]`**: NASM's space-separated attribute spelling (Tatum's dialect is `section .name (align=N, ...)`). Under object formats it maps to the existing `attr_align`/`type`/`flags`; under flat binary `align=` does not take effect for now (recorded in §4 risks).
- **Bare-memory default width**: `mov [eax], 1`, `add [eax], 1`, `inc [eax]` all behave as **byte** (NASM 3.02 measured `C6 00 01`, `80 00 01`, `FE 00`). Forms like `push`/`call`/`jmp` that have no "byte" interpretation use the **mode default width** (`d16` takes 2/4/8 under 16/32/64-bit respectively), which also fixes Tatum's current byte difference where `push [eax]` emits `66 FF 30` under `bits 32` (NASM is `FF 30`).
- **`align`**: NASM's `ALIGN` is a macro with a default second argument of `nop`, i.e. **padding byte 0x90** (the same in data sections; `alignb` is the one that uses 0). In nasm mode `align N` fills 0x90, and both `align N, db V` and `align N, V` are accepted.

### D4 Criterion: byte-identical, not "it assembles"

The two numbers when TC-109 closed (v0.3):

- the checked-in corpus **71/71 have SHF_ALLOC PROGBITS section bytes identical to `nasm -f elf32/elf64`** (of 91 `.asm` files NASM itself cannot assemble 20, leaving 71 independently assemblable).
- the syntax matrix **58 NASM-valid, 52 byte-identical**; the remaining 6 are all registered: 5 `gap:` (Tatum rejects, §4.2) + 1 `diff:` (both pass but bytes differ: `-f bin` multi-section alignment, §4.1).

Both criteria are script-reproducible (see §5), and the scripts are anti-drift by design: if a gap is filled without changing `EXPECT` / `KNOWN_GAP`, they fail. "Assembles but bytes differ" is treated as a defect.

### D5 Batching: lexing and basic pseudo-instructions → the `struc` family

TC-108 lands all of D2 + all of D3; TC-109 lands D8 (the `struc` family). The following remain later, and must be registered item by item in the §4.2 deviation table, never silently absent:

- none (this list is empty since TC-130). `default rel|abs`, `[es:di]`, `incbin`, `-f bin` multi-section alignment, `db`/`dw` floats, object-format `global sym:type`, `wrt ..gotpc`, `wrt ..gotoff/..got/..plt/..sym`, `-O`, `%pragma` and object-format ELF bind/visibility / Mach-O `private_extern` (TC-108…130) are all done and removed from this list.

### D6 Deviations and supersets (explicitly kept)

- In nasm mode `//` and `/* */` are **still accepted** (a Tatum extension, a superset, not affecting NASM sources); `;` is no longer a statement separator.
- `global`/`extern` still require an object format (consistent with NASM's `-f bin` behavior: NASM also errors under bin).
- Tatum's strict side (unknown escapes error, bare memory must declare width) applies **only in Tatum mode**; nasm mode allows what NASM allows.
- `struc` names **do not enter the symbol table** (Tatum has no absolute segment; members land in the equ constant table, see §4.4). The symbol area of `-l` and ELF `.symtab` have no `NAME` / `NAME.member` / `NAME_size`; section bytes are unaffected.

### D7 Diagnostics reuse existing codes

Dialect differences only change "what counts as legal", not "how errors are reported": lexing still uses `LX001`–`LX004`, and assembly still uses `AS…`. `equ`'s forward reference reuses `AS012` (undefined symbol)—exactly NASM's `symbol not defined` semantics.

There is only one exception: TC-109 adds four codes **`AS244`–`AS247`** for the `struc` family (missing/mismatched struct name, `at`/`iend` overflow and negative zero-fill, nesting, bytes emitted inside a struct). The reason is the same as ADR-0056—when "one piece of semantics has four failure modes", squeezing them into one code robs both the suppression table and the docs of resolution.

### D8 The `struc` family replicates the real expansion of the standard macros

`struc`/`endstruc`/`istruc`/`at`/`iend` are not built-in instructions in NASM but standard macros in `macros/standard.mac`. Take `nasm -e`'s expansion as authoritative (`-e` is the **only** reliable basis; do not infer from "what it looks like"):

```
struc NAME   →  [absolute 0] + `NAME:`
.member res* →  advance the absolute offset
endstruc     →  `NAME_size equ ($-NAME)` + restore the section **named on entry**
istruc NAME  →  `%$strucname = NAME`, `%$strucstart = $`
at m, stmt   →  `times (m - NAME) - ($ - strucstart) db 0` + `stmt`
iend         →  `times NAME_size - ($ - strucstart) db 0`
```

Three hard constraints derived from measurement:

1. **`struc` takes only one argument**. The 3.02 macro is `%imacro struc 1`, and `%1` greedily swallows the rest: `struc p 4` expands into the label `p 4:`, and `p_size` is then undefined. So `struc NAME base` is not a feature in NASM at all, and Tatum reports `AS244`.
2. **`endstruc` restores "the section named on entry"**, not "the absolute segment on entry". Measured: define a struc in `section .data`, and the following data still lands in `.data` (bytes like `11 12 13 14 aa 04 00 00 00 22` only come out under this rule).
3. **Nesting is unusable**; see §4.4 for the reason and handling.

Tatum has no absolute segment, so it uses the existing `equ` constant table instead: member values are pure numbers, the evaluator needs no change, and `dd NAME.member` and `[ebx + NAME.member]` work as before. The cost is that these names do not enter the symbol table (the last item of D6).

## 3. Alternatives

- **A Add `--frontend=nasm`**: one command straight through, but the frontend values go from 3 to 4, the mutual-exclusion matrix of `--frontend` with `-E`/`-a` must be rewritten wholesale, and the combinations in docs and cases double. An orthogonal switch costs less, and combinations like `--syntax=nasm -E` are usable naturally.
- **B Change the default dialect to NASM directly**: see §1.3; it breaks existing semantics and all examples.
- **C Write an `.asm` → Tatum-dialect source converter**: the converter would have to implement all post-expansion syntax differences itself, amounting to a second frontend, and after conversion the error line numbers no longer match the original file.

## 4. Risks and known deviations

### 4.1 Risks

- **The semantic switch of `;`**: in nasm mode `db 1; db 2` becomes "one statement + a comment". This is NASM's real semantics, but for those used to Tatum's on-line separator it is a behavior change—isolated only by the explicit choice of `--syntax`.
- **`..@N.name` and `..start`**: after whole-string scanning, the `..` in `#for i in 0..5` is still an operator (followed by a digit, not an identifier character), but a spelling like `0..foo` no longer holds; nasm mode simply not supporting `#for` ranges is acceptable, not a regression.
- **Flat binary's `section align=` now takes effect per NASM semantics** (TC-118 / ADR-0082): only under `--syntax=nasm -f bin` does it align per section attribute and zero-fill, with empty and nobits sections not written to the file; Tatum's dialect tight packing and object-format bytes are unchanged.
- **The `diff:bin-section-align` of `-f bin` multi-section concatenation is eliminated** (TC-118). Example: 1 byte in `.text` + 1 byte in `.data`, both sides emit `11 00 00 00 aa`; the matrix keeps explicit alignment, section order, `org`, empty section and `.bss` positive cases as anti-drift.
- **Byte-identity is a long tail**: syntax acceptance is only the first step; encoding preferences (`mov eax, ebx` takes `8B C3` rather than `89 D8`), `align` padding, the mode default width of `push [mem]`, and relocation addend conventions all cause byte differences. The criterion remains "both the corpus and matrix scripts are green", with no promise for arbitrary NASM sources.

### 4.2 Explicitly not done (registered item by item, never silently absent)

The following items **error per NASM semantics** under the nasm dialect (or assemble but differ from NASM in bytes, marked separately), without pretending to support them. Status as measured on 2026-11-24 (TC-127 closure); on 2026-12-02 TC-252 registers the 10 candidates of the P20 audit; on 2026-12-10 TC-293 registers the bracket pseudo-instructions; the same day TC-294 promotes 7 of the mapping forms, and TC-297 promotes `[absolute]`.

| Item | NASM behavior | Current Tatum | Follow-up |
| --- | --- | --- | --- |
| `default rel` / `default abs` | switch the default addressing of `[sym]` | implemented per ADR-0083 | TC-119 done, matrix keeps switch-back/override positives |
| `[es:di]` segment override inside brackets | accepted | supported under `--syntax=nasm` per ADR-0084; the default dialect still reports `AS029` | TC-120 done, matrix keeps disp/32-bit/far-indirect/`les` positives and misplacement, conflict negatives |
| 64-bit `[es:rbx]` etc. | emits the prefix as-is (ignored by hardware) | `AS056` (long mode only accepts `fs:`/`gs:`) | keep ADR-0031 D5; matrix registers as `gap` |
| `incbin` | reads in the bytes of an external file | supported under `--syntax=nasm` per ADR-0085; the default dialect still reports `AS121` | TC-121 done; `-M` does not include the embedded file (registered deviation) |
| `global sym:function` (object format) | ELF accepts function/data/object/notype, COFF only function, Mach-O rejects | accepted under `--syntax=nasm` + object format per ADR-0089, reusing ADR-0046's TypeDecl | TC-125 done; under `-f bin` with a type both sides reject, matrix still `nasm_err` |
| ELF `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc` | change symbol binding or visibility | supported under `--syntax=nasm` + `elf32`/`elf64` per ADR-0093: `weak`→`STB_WEAK`, visibility→`st_other`, `gnu_ifunc`→`STT_GNU_IFUNC`; COFF still `AS255` | TC-129 done; a symbol allows only one special word, different words report `AS257` |
| Mach-O `private_extern` | sets `N_PEXT` | supported under `--syntax=nasm` + `macho32`/`macho64` per ADR-0093: defined symbols set `N_PEXT`, undefined externs do not (replicating NASM) | TC-129 done; other formats/words still `AS255` |
| `global sym` under `-f bin` | accepts an untyped declaration, emits no bytes; with a type errors at the symbol definition | accepts the untyped form under `--syntax=nasm -f bin` per ADR-0086; the default dialect still `AS155` | TC-122 done; with a type reports `AS253` at the declaration (registered as gap) |
| 8/16-bit float literals in `db`/`dw` | `db 1.5`→`3c`, `dw 1.5`→`00 3e` (exp4/mant3 and exp5/mant10) | supported under `--syntax=nasm` per ADR-0087/0088; the default dialect still reports `AS011` | TC-123 done; TC-124 changes rounding to round-half-even, after which midpoint values are byte-identical to NASM and the matrix diff is zero |
| `-f bin` multi-section alignment padding | aligns per section (default 4) then concatenates | aligned per ADR-0082 | TC-118 done, matrix keeps positives as anti-drift |
| `wrt ..gotpc` | ELF32 `R_386_GOTPC` / ELF64 `R_X86_64_GOTPC32`, PC-relative uses `R_X86_64_GOTPCREL` | supported under `--syntax=nasm` + `elf32`/`elf64` per ADR-0090; the default dialect still `PA006` | TC-126 done, unit tests and ELF32 structural comparison pin the fields/addend |
| `wrt ..gotoff`/`..got`/`..plt`/`..sym` | other PIC modifiers | supported under `--syntax=nasm` + `elf32`/`elf64` per ADR-0092: type/symbol/field conventions aligned with NASM, illegal combinations report `AS256` | TC-128 done; ELF32 `..plt` local and `sym+4`, ELF32 `dq` with this modifier family registered as gap |
| narrow fields of `wrt ..gotpc` | NASM also accepts `db`/`dw`/`mov r64`, writing a 32-bit relocation into a 1/2/8-byte field | `AS256` (only 32-bit fields accepted) | intentional deviation: the NASM side produces a bad object (ADR-0090 D6) |
| `-O` optimization level | `-O0`…`-Ox` affect encoding preference | accepts `-O<level>` per ADR-0091/ADR-0213 with three encoding tiers: `-O2`+ (incl. `-Ox`, `-O3`…`-O10`) is byte-identical to no `-O`; `-O0` does not shrink sign-extended imm8, `mov r64` only goes movabs, `jmp` is always near while `jcc` may be short; `-O1` shrinks imm8 and makes both `jmp`/`jcc` always near | TC-127 / TC-301 done, matrix `opt-o0-*`/`opt-o1-*` byte-identical in the same tier on both sides |
| `%pragma` | preprocessor-level directive; the `macho` namespace's `subsections_via_symbols` changes the product | accepts `ignore`/`preproc`/`limit` per ADR-0078 D5 (other namespaces silent); `macho`'s `subsections_via_symbols` sets header flags `0x2000` per ADR-0094 and **disables short-branch preference** (all `jmp`/`jcc` take the near form), orthogonal to `--syntax` | TC-130 done; `no_dead_strip` (3.02 always errors) and empty `%pragma macho` (3.02 crashes) registered as gap, see ADR-0094 D5 |
| `bswap ax` | accepted, encodes as `86 C4` (the equivalent encoding of `xchg al, ah`; SDM's 16-bit BSWAP result is undefined) | `AS105` (only `gpr32`/`gpr64` accepted) | intentional deviation: no 16-bit equivalent-encoding preference (TC-252) |
| bare memory of `cvtsi2sd`/`cvtsi2ss`/`fiadd`/`ficom`/`vcvtsi2sd`/`vcvtsi2ss` | accepted at the operand's default width (`cvtsi2sd xmm0, [eax]`=`67 F2 0F 2A 00`) | `AS119` (requires explicit `dword`/`qword`/`word`) | intentional deviation: same convention as "bare memory must declare width" (TC-252) |
| `jmpe` | accepted, encodes as `66 0F 00 F0` (IA64 instruction) | `AS121` | out of scope: x86 targets exclude IA64 (TC-252) |
| `lea eax, 1` | treats the immediate as an address expression, encodes as `8D 04 25 01 00 00 00` | `AS103` (requires a memory operand) | intentional deviation: `lea`'s source operand must be memory by syntax (TC-252) |
| `movabs eax, 1` | treated as a `mov` alias, encodes as `B8 01 00 00 00` | `AS105` (only `r64,imm64` accepted) | intentional deviation: `movabs` keeps only Intel's 64-bit form (TC-252) |
| bracket pseudo-instructions `[bits]`/`[org]`/`[section]`/`[global]`/`[extern]`/`[cpu]`/`[default]` | accepted (NASM's older pseudo-instruction spelling, equivalent to the unbracketed one) | supported under `--syntax=nasm` per ADR-0208 (TC-294) | done; matrix `bracket-*` positives byte-identical |
| bracket pseudo-instruction `[absolute]` | accepted (enters absolute space; labels become absolute constants, `res*` advances the offset, emitting bytes errors) | supported under `--syntax=nasm` per ADR-0209 (TC-297), both bracketed and bare forms | done; matrix `bracket-absolute-*` positives byte-identical, illegal spellings rejected on both sides |
| bracket pseudo-instruction `[list]` | accepted (`+`/`-` control whether following lines enter the `-l` listing, only the first character of the argument is examined) | supported under `--syntax=nasm` per ADR-0210 (TC-298) | done; matrix `bracket-list-*` positives byte-identical, missing/bad arguments rejected on both sides |
| bracket pseudo-instruction `[warning]` | accepted (`±all`/`±class`, `error=class` adjust the overflow policy) | supported under `--syntax=nasm` per ADR-0211 (TC-299) | done; `all`/`number-overflow` map to `AS241`/`AS023`, unknown classes silently ignored |
| bracket pseudo-instruction `[map]` | accepted (summary/full mapping written to stdout or a file) | supported under `--syntax=nasm` per ADR-0212 (TC-300) | done; matrix `bracket-map*` compares bytes only, the mapping text is locked by unit cases; first line is `tatum Map file` |
| `[absolute]` labels are absolute-value symbols in object formats | produces `*ABS*` (ELF `SHN_ABS`) symbols, usable with `global` | handled as `equ` constants, not entering the symbol table; `global`/`type` pointing at them report `AS162`/`AS164` | registered deviation (ADR-0209 D6): numeric usage is byte-identical to bin products, object symbols and relocations are not promised |

`[error]` is NASM's user-error-triggering pseudo-instruction; it fails assembly by itself (NASM 3.02
measured `rc=1`), so it is not listed in this table; it is not a gap of "NASM accepts but tatum rejects".

Removed from this table (done in this version): `struc`/`endstruc`/`istruc`/`at`/`iend` (TC-109, D8, implementation conventions and deviations in §4.4), `default rel|abs` (TC-119, ADR-0083), `[es:di]` segment override inside brackets (TC-120, ADR-0084; rejection of 64-bit `es:` and similar prefixes is still listed separately in the table), `incbin` (TC-121, ADR-0085; supports 1–3 arguments, `-M` dependencies exclude the embedded file), `-f bin` untyped `global`/`extern` (TC-122, ADR-0086; with a type reports `AS253` at the declaration), `db`/`dw` floats (TC-123/TC-124, ADR-0087/0088; rounding is round-half-even, upper midpoints clamp to maxfinite, midpoint values byte-identical to NASM), `wrt ..gotpc` (TC-126, ADR-0090; non-PC-relative and PC-relative `GOTPCREL` fields landed separately, the narrow-field deviation and the same-family modifiers still listed separately in the table), `wrt ..gotoff`/`..got`/`..plt`/`..sym` (TC-128, ADR-0092; type/symbol/addend aligned per NASM measurement, `..plt` uniformly requires PC-relative 32-bit and extern/`global`, ELF32's local/constant-offset forms registered as gap), `-O` optimization level (TC-127, ADR-0091; ≥2 accepted and does not change the product; `-O0`/`-O1` completed to three tiers by TC-301 / ADR-0213), `%pragma`'s format facilities (TC-130, ADR-0094; macho's `subsections_via_symbols` sets `MH_SUBSECTIONS_VIA_SYMBOLS` and disables short-branch preference, other namespaces keep ADR-0078 D5's convention), the k-destination form of `vcmpeq_oq*` (TC-254, ADR-0191; `eq_oq` accepts only masked destinations, the VEX form continues `AS121`), `[list]` (TC-298, ADR-0210; only controls listing visibility, target bytes unchanged), `[warning]` and `[map]` (TC-299/300, ADR-0211/0212; the former only adjusts the overflow policy, the latter only adds a mapping product).

### 4.3 NASM conventions for memory expressions (calibrated along the way by TC-109)

`struc` members push the mixed expression "constant + symbol + register" to the limit; the NASM behavior in four places differs from intuition, all rewritten per measurement, each with one case in the matrix:

- **Parentheses are only grouping** (`case '('` in `expr6` of `asm/eval.c` returns the inner directly). `(eax - 16)` equals `eax - 16`; but `a - (b + 4)` ≠ `a - b + 4`, so a parenthesized group after a minus sign must be **distributed recursively** rather than dropped (`[eax - (128 + 4)]` makes NASM emit `8D A0 7C FF FF FF`, while dropping parentheses wrongly gives `8D 60 84`).
- **`[dword rdi - 2]` forces disp32**: the `dword` inside brackets is an **address-size** declaration, not the operand width (`lea rdi, [dword rdi - 2]` emits disp32 even though -2 fits in disp8).
- **When two unscaled registers are present, base = the one with the smaller name in lexicographic order**. NASM sets `EAH_SUMMED` when adding items of the same type in `add_vectors` (`asm/eval.c`); thereafter `parse_mref` walks the type-sorted expression vector and takes the first unscaled GPR as base; measured `[rbx+r9]`→base=r9, `[r10+r8]`→base=r10, `[esi+edi]`→base=edi, which matches neither the encoding number nor the enumeration order of `regs.dat` (`regs.dat` itself is alphabetical, so under 64-bit it looks like enumeration order). `esp`/`rsp` are exceptions: they cannot be an index and are always the base.
- **Zero-coefficient terms do not count as references**: after `(m - m)` in `[tbl + (m - m)]` cancels to 0, it should no longer report "sum of symbol references" (`AS018`).

### 4.4 Implementation conventions and deviations of the `struc` family (D8)

Implementation (`asm_struc`/`asm_endstruc`/`asm_istruc`/`asm_at`/`asm_iend` in `src/lang_asm.c`):

- No "absolute segment" is introduced; the `equ` constant table carries `NAME` / `NAME.member` / `NAME_size`; `define_label()` rewrites to `asm_equ_set(off)` inside a `struc` context, and the three label branches of the syntax (`name:`, `.name:`, colon-less local label) share the same entry.
- `asm_res` only advances the offset counter inside a `struc` context and enters no section.
- `endstruc` restores `a->cur` (the section named on entry) and defines `NAME_size`.
- `at`/`iend` zero-fill per member offset and `NAME_size`, then hand off to `asm_body` for normal emission.

Three **intentional deviations**:

1. **Member names do not enter the symbol table**: the symbol area of `-l` and ELF `.symtab` have no `NAME.member`. NASM represents them with absolute symbols, Tatum with equ constants. Section bytes are unaffected (the criterion looks only at `SHF_ALLOC PROGBITS`), but symbol-table comparison will differ. Adding them requires an absolute-symbol category, on the scale of another card.
2. **Nested `struc` is rejected (`AS246`)**. NASM's `endstruc` restores the **named section**, and an inner `endstruc` drags the current space from the absolute segment back into that section, so the outer `NAME_size` becomes "section offset − 0", and `.member`s written after the inner one also land in a real section while still belonging to the inner name (the macro context has no `%pop`). Measured: `struc outer / .x resd 1 /
   struc inner / .y resd 1 / endstruc / endstruc`: when `.text` is empty
   `outer_size = 0`; when `.data` already has 1 byte, `outer_size = 1`. This is a byproduct of the macro implementation rather than usable semantics; replicating it would freeze a bug, so it is rejected outright and registered as `gap:struc-nested` in the matrix (nasm passes, Tatum rejects).
3. **`struc NAME base` does not exist**: see D8 item 1; Tatum reports `AS244`.

## 5. Criterion scripts and anti-drift

Two standing scripts, both in CTest (missing `nasm` is SKIP, not failure):

| Script | Cases | Criterion | Registration mechanism |
| --- | --- | --- | --- |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 2200 spellings | `-f bin` product byte-identical | `gap:` / `diff:` labels in the `EXPECT` table |
| `tools/corpus/nasm_syntax_corpus.py` | 71 eligible corpus files | `SHF_ALLOC PROGBITS` section bytes of `-f elf32/elf64` identical | `KNOWN_GAP` (path → reason) |

Both are deliberately made **anti-drift**: if a gap is filled without changing the registration, they fail. The `diff:` label is new in TC-109—it means "both sides pass but bytes differ", which is more dangerous than `gap:` because it happens silently on the user side rather than being rejected; before this, such deviations had nowhere to be registered and could only be mixed into `same` pretending to pass.

The matrix cases cover D2 (lexing), D3 (basic pseudo-instructions), D8 (the `struc` family), plus one case for each undone item in the §4.2 table. The corpus script counts only files `nasm` itself can assemble (20 of 91 cannot, mostly fragments or depending on undefined external conditions).

## 6. Implementation record

Implementation was split into two cards: TC-108 (lexing + basic pseudo-instructions) and TC-109 (the `struc` family). The code is concentrated in four files: `src/cli.c` (`--syntax`), `src/lang_lexer.c` (NASM lexing), `src/lang_asm.c` (most of this ADR's semantics), `src/diag_codes.def` (`AS244`–`AS247`).

### 6.1 Lexing-related (D2)

- `LangLexOptions.nasm` switch; the identifier character table, `;` line comments, whole-string scanning of `..@N.name`, `readnum`'s radix prefix/suffix and `_` separator, and the three-way `$` decision.
- Non-ASCII bytes are handled per NASM's ctype (Tatum mode still reports `LX004`).

### 6.2 Pseudo-instruction and encoding-related (D3)

| Behavior | Landing point | Criterion |
| --- | --- | --- |
| `equ` constant table | `asm_equ_find` | the value produces no relocation |
| `section .n align=` | attribute parsing | object-format alignment correct |
| bare-memory default byte / mode default width | form selection | `mov [eax],1`=`C6 00 01` |
| immediate width declaration (`decl_w`) | `insn_imm_selectable` | `add eax,dword 1`=`83 C0 01`; `push imm` is an exception, where the declaration is the operand size (ADR-0214: `push word 1`=`66 6A 01`) |
| `short`/`near` (`br_dist`) | `emit_branch_form` | `jz near`=`0F 84` |
| parenthesis grouping and multiplication distribution | `strip_outer_parens` / `nasm_distribute_mem` | `[esi+(eax-1)*1]`=`8A 54 06 FF` |
| NOTBASE base/index swap | end of the `parse_mem_flat` loop | `[eax*1+esi]`=`8A 14 06` |
| VEX omittable operand | `enc_insn_db` | `vpor ymm0,ymm1` has the same bytes as the three-operand form |
| inlining of local near branches | second-pass branch emission | same-section `jz near .l` with no relocation |
| no-base absolute address rm=101 | `encode_mem` | `[sym]` is 7 bytes |
| relocation addend for local symbols | `eval_write` (the `pc_rel` parameter) | corpus `bytes_diff` goes to zero |
| float literals in integer data pseudo-instructions | `emit_data_value` + `eval_float_bits` | `dd 1.5`=`00 00 C0 3F` |
| `align N` fills `0x90` | `asm_align` | byte-identical to NASM |
| isolated local labels, `rep` not a label | `asm_labels` | measured on jchuff/jcsample |
| the `struc` family (D8) | `asm_struc`/`asm_endstruc`/`asm_istruc`/`asm_at`/`asm_iend` | corpus 71/71; matrix `struc*` 5 cases byte-identical |
| labels and `res*` in a `struc` context | `define_label` / `asm_res` (the `struc_depth` branch) | `resd 1` only advances the offset, enters no section |
| base/index ownership after SUMMED | `mem_analyze` (the `nconst >= 2` branch) | `[rbx+r9]`/`[esi+edi]` same bytes as NASM |
| `dword` inside brackets forces disp32 | `Operand.addr_force32` | `lea rdi,[dword rdi - 2]` is 6 bytes |
| zero-coefficient terms do not participate in reference counting | filtering after the `refs_merge` merge | `[tbl + (m - m)]` no longer reports `AS018` |
| relocation symbol convention (defined in this file → section symbol) | `eval_write` | the reference to `global tbl` is 4 bytes like NASM |

### 6.3 Coverage (2026-11-23 TC-109 closure, Debug binary)

- Corpus `tests/corpus/libjpeg-turbo-simd`: of 91 files, 20 cannot be assembled by nasm itself, 71 are independently assemblable, and **all 71 are byte-identical to NASM** (`KNOWN_GAP` cleared; starting point 0/71, 69/71 at TC-108 closure).
- Syntax matrix of 67 cases: 58 NASM-valid, Tatum **52 byte-identical**; the remaining 6 all registered (5 `gap:`: `default rel`, the reference convention of `global` under `-f bin`, `[es:di]`, `incbin`, nested `struc`; 1 `diff:`: `-f bin` multi-section alignment).
- Zero regression of the default dialect: full Debug and Release CTest, `tests/unit_tests.py` all green (`TestNasmSyntax` grew from 21 to 33 cases); all five documentation gates green.


### 6.4 Documentation corrected along the way

`guide-user-manual.md` §2.2 still wrote the `--frontend` default as `preproc` (it should be `asm` after ADR-0072), corrected in this pass.
