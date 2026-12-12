---
title: NASM Macro and Preprocessor Capability Gaps (2026-11)
doc_id: COMPARE-NASM-MACRO-GAP
version: 0.14
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# NASM Macro and Preprocessor Capability Gaps (2026-11)

> **Non-authoritative report.** This file is a forensic snapshot at a point in time, answering "what was measured then, and on what basis was it judged so". Current behavior is governed by `syntax-v0.1.md`, `macro-system.md`, the code, and `tests/`; the landing plan is in [`../plan/roadmap.md`](../plan/roadmap.md) §12 P16. Numbers drift with the implementation; the body contains no regression counts.

## 1. One-Sentence Conclusion

Working from NASM 3.02's manual chapter 5 (preprocessor), chapter 6 (standard macros), and chapter 7 (standard macro packages), I built a **probe** item by item (promoted to the CTest case `nasm_macro_matrix` on 2026-11-23, see §2) and compared against `nasm -f bin` under `--syntax=nasm`. The table below is eight snapshots: **at filing** (130 entries), **after TC-111** (136), **after TC-112** (142), **after TC-113** (155), **after TC-114** (161), **after TC-115** (172), **after TC-116** (176), and **after TC-117** (186):

| Verdict | At filing | TC-111 | TC-112 | TC-113 | After TC-114 | After TC-115 | After TC-116 | After TC-117 | Meaning |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `same` | 38 | 63 | 77 | 117 | 129 | 146 | 166 | **183** | Both sides pass and are byte-identical |
| `bytes_diff` | 18 | 13 | 13 | 13 | 13 | 13 | 0 | **0** | Both sides pass but the **bytes differ** (happens silently on the user side) |
| `gap` | 73 | 59 | 51 | 24 | 17 | 11 | 8 | **0** | NASM passes, Tatum rejects |
| `nasm_reject` | 1 | 1 | 1 | 1 | 2 | 2 | 2 | **3** | Both sides reject (the case itself is illegal) |

TC-111 zeroed out two blocks, **single-line macro mechanics** and **string directives** (§5.3: 31 entries, 29 same; §5.4: 7/7 same). TC-113 zeroed out the **preprocessor functions** block entirely (§5.5: 39 entries, 39 same) and incidentally cleared §5.3's last `gap` (the `a+` greedy parameter) and §5.14's `%!ENV`. TC-114 zeroed out **conditionals and miscellany** (§5.7's `%ifdirective`/`%iffile`, §5.12 `%note`, §5.13's three `%pragma` items, §5.14 `%line`), with §5.7 dropping from 4 gaps to 2 (`%ifusable`/`%ifusing` depend on `%use`, deferred to TC-117). TC-115 zeroed out the **context stack and stack frame** block (§5.10 12/12, §5.11 7/7). TC-116 zeroed out the **whole 6.x standard macro block** (17/17 same; 13 silent `diff` and 3 `gap` all promoted, plus 4 new pinned-value cases), bringing **`bytes_diff` to zero**. TC-117 promoted the last 8 `gap` entries: `%use`, the six embedded macro packages, and the capability predicates landed, with 10 functional cases added (cases that only verify "the package loads" do not count). `gap` and `bytes_diff` are **both at zero**; the 1 new `nasm_reject` is a negative case for an unknown package.

Among the "documentation disagrees with NASM" items, **`struc NAME, base`** was corrected in TC-116 (ADR-0080 D6 erratum to ADR-0074 D8); see §6.1.

## 2. Forensic Environment and Reruns

| Item | Value |
| --- | --- |
| NASM | 3.02 (`nasm -v`: compiled on Jun 28 2026) |
| Tatum | Debug binary at commit `b77a94b` (TC-109 close-out) |
| Criterion artifact | `-f bin`, compared byte by byte; no relocations involved |
| Forensic probe | [`tools/probes/nasm_macro_compat.py`](../../tools/probes/nasm_macro_compat.py) |
| Gate case | [`tests/compare_nasm/nasm_macro_matrix.py`](../../tests/compare_nasm/nasm_macro_matrix.py) (CTest: `nasm_macro_matrix`) |

```sh
# Forensics: report the actual category, make no judgment, always exit 0
python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe
python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe \
    --sections 5.5 --filter fn-

# Gate: compare against the EXPECT table, exit 1 on mismatch
python tests/compare_nasm/nasm_macro_matrix.py --tatum build/bin/Debug/tatum.exe
```

**There is only one case table**: `CASES` in `nasm_macro_matrix.py` (186 entries, grouped by manual section). The probe imports it and reruns the same table under a different reporting convention. The `EXPECT` verdict table is in the matrix too — the probe deliberately makes no judgment, so that after a gap is fixed one can first see "what it actually became" and only then decide to change the label.

Each case gets its own directory and `-o` lands in a temp directory; cases needing companion files (`%include`/`%incbin`) carry them in the case table, and the two cases needing an environment variable have `PROBE_ENV=hi` fixed by the script.

> Promoted on 2026-11-23 (TC-110): the gate enters CTest, every case is registered under its actual category, and `nasm_macro_matrix` takes about 4.3 s under Debug. At the end of each subsequent card, delete the corresponding lines from `gap:`/`diff:` (they become `same`); forgetting to change the label turns the gate red. TC-111 deleted 19 registered items at once (and added 6 cases).

## 3. Verdict Conventions

Following ADR-0074 D4's "byte-identical", the probe splits out one extra tier, because **gaps come in two degrees of danger**:

- `gap` (Tatum errors) is a **loud failure**: the user knows immediately that it is unsupported and can change the spelling.
- `bytes_diff` (both sides pass, bytes differ) is a **silent error**: `%?` falls into the output verbatim and the assembler says nothing. This report lists all `bytes_diff` cases in §7; they are fixed first.

`nasm_reject` means the case is written wrong or the spelling is inherently illegal — not a gap, but it only counts as behavioral agreement once "Tatum rejects too" is confirmed (1 such case in this batch: `%define F` and `%define F(x)` mixed under one name; NASM reports `pp-macro-def-param-single`, Tatum reports an undefined symbol, so **the error timing differs**, see §6.3).

## 4. Ledger (by Manual Section)

> The table below is the **at-filing** snapshot (130 entries). After TC-111 closed: §5.3 became 31 entries / 29 same / 0 diff / 1 gap, §5.4 became 7 entries / 7 same, §5.7 became 9 entries / 5 same. After TC-112: §5.6 became 25 entries / 25 same. After TC-113: §5.5 became 39 entries / 39 same, §5.3 became 31 entries / 31 same, §5.14 became 2 entries / 1 same / 1 gap. **After TC-114: §5.7 became 11 entries / 9 same / 2 gap, §5.12 1 entry / 1 same, §5.13 became 6 entries / 5 same / 1 nasm_err, §5.14 became 3 entries / 3 same** (6 new convention-pinning cases added, 7 registered items deleted). **After TC-115: §5.10 became 12 entries / 12 same, §5.11 became 7 entries / 7 same** (11 new convention-pinning cases added, 6 registered items deleted). **After TC-116: 6.x became 21 entries / 21 same** (4 new pinned-value cases added, 16 registered items deleted); **after TC-117: 7.x became 14 entries / 14 same** (six package loads + six package functions + package macro names + unknown-package negative case), §5.7 became 13 entries / 13 same, for a total of **186 entries, 183 same / 0 diff / 0 gap / 3 nasm_err**, with `diff` and `gap` both at zero. For the per-entry current state, `CASES` + `EXPECT` in `nasm_macro_matrix.py` are authoritative (this report is a snapshot and does not serve as truth).

| Section | Topic | Cases | same | gap | diff | reject |
| --- | --- | --- | --- | --- | --- | --- |
| 5.1 | Expansion order (continuation lines, comment folding) | 2 | 2 | 0 | 0 | 0 |
| 5.3 | Single-line macros | 27 | 10 | 12 | 4 | 1 |
| 5.4 | String manipulation directives | 7 | 3 | 3 | 1 | 0 |
| 5.5 | Preprocessor functions | 26 | 1 | 25 | 0 | 0 |
| 5.6 | Multi-line macro parameter specs | 19 | 11 | 8 | 0 | 0 |
| 5.7 | Conditional assembly | 7 | 3 | 4 | 0 | 0 |
| 5.8 | `%rep` | 2 | 2 | 0 | 0 | 0 |
| 5.9 | Files and dependencies | 3 | 3 | 0 | 0 | 0 |
| 5.10 | Context stack | 6 | 2 | 4 | 0 | 0 |
| 5.11 | Stack frame directives | 2 | 0 | 2 | 0 | 0 |
| 5.12 | User diagnostics | 1 | 0 | 1 | 0 | 0 |
| 5.13 | `%pragma` | 3 | 0 | 3 | 0 | 0 |
| 5.14 | `%line` / `%!ENV` | 2 | 0 | 2 | 0 | 0 |
| 6 | Standard macros (after TC-116) | 21 | 21 | 0 | 0 | 0 |
| 7 | Standard macro packages | 6 | 0 | 6 | 0 | 0 |

First, the **already-stable** parts (no further action needed): continuation lines and comment folding; the basic forms of `%define`/`%xdefine` with the `!`/`&` modifiers; `%assign`/`%undef`; `%defstr`/`%deftok`; `%+` concatenation; `%rep` (including nesting and `%exitrep`); `%include`/`%pathsearch`/`%depend`; `%macro` overloading and `%%label`; default parameters `%macro d 1-2 9`; `%0`/`%00`; `%rotate` (including negative values); `%1%2` parameter concatenation; `.nolist`; `%unmacro`; `%exitmacro`; all existing variants of conditional assembly (`%if`/`%ifdef`/`%ifidn(i)`/`%ifnum`/`%ifstr`/`%iftoken`/ `%ifempty`/`%ifctx`/`%ifenv`/`%ifmacro` plus `%elif*`); `%push`/`%pop`/`%repl`; `align N, db 0x90`; the `%str()` function.

## 5. Gaps Block by Block

### 5.1 Single-Line Macro Mechanics (§5.3, 16 entries)

> **Closed 2026-11-23 (TC-111 / ADR-0075)**: all 12 `gap` and 4 `diff` entries in this table became `same` (`=expr` was solved by an `=` comparison at the expression level; `a+` is still missing, blocked on `%count`). The original table is kept as the at-filing snapshot.

| Feature | NASM | Tatum status | Verdict |
| --- | --- | --- | --- |
| Parameter modifier `=expr` (evaluate after expansion) | `%define V(a) a=1+2` → `3` | `AS…PA006 unexpected token '='` | gap |
| Parameter modifier `+` (greedy) | `%define G(a+)` takes all actual arguments | `PP018 expected ',' or ')'` | gap |
| `%[...]` macro indirect reference | Expand first, then concatenate, `%[foo_%[name]]` | Left verbatim → `PA002` | gap |
| `%?` (the macro name at call time) | Expands inside both single-line and multi-line macro bodies | Emits `%?` verbatim | **diff** |
| `%??` (the name at declaration time) | Same as above | Emits `%??` verbatim | **diff** |
| `%*?` / `%*??` | Same as above (since 2.15.04) | Emits verbatim | **diff** |
| `%defalias` / `%idefalias` / `%undefalias` / `%aliases off` / `%ifdefalias` | Macro aliases (may point at deleted macros) | `PP070 unknown directive` | gap |
| `%,` conditional comma | Emits a comma only if the following expansion is non-empty | `PA002` | gap |
| `%clear` (including `%clear defalias`) | Clears the macro table | `PP070` | gap |
| `%idefstr` / `%ideftok` | The `i` variants | `PP070` | gap |

`!` (do not strip whitespace) and `&` (convert to string) **are already implemented and byte-identical** — both `%define S(a) %str(a!)` and `%str(a&)` were measured consistent. Note that `macro-system.md` §9 states as a design limitation that "`%?` has no special meaning inside a single-line macro body", but NASM supports it, and the current state is **silent wrong bytes**; see §6.2.

### 5.2 String Directives (§5.4, 4 entries)

> **Closed 2026-11-23 (TC-111)**: optional comma, default length 1, negative length, `start ≤ 0` treated as 1, and out-of-range empty string are all aligned with NASM; §5.4 is now 7/7 `same`.

| Feature | NASM | Tatum status | Verdict |
| --- | --- | --- | --- |
| The comma in `%strcat`/`%substr` is **optional** | `%strcat s "ab" "cd"` is legal | `PP058`/`PP060` require a comma | gap (strict) |
| `%substr` default length | Directive form defaults to **1** (`"abcdef", 3` → `"c"`) | Takes "to the end" → `"cdef"` | **diff** |
| `%substr` negative length | `-2` = up to but not including the second-to-last character | `PP065 negative length` | gap |

The comma-bearing spelling (`%substr s "abcdef", 2, 3`) agrees on both sides, so this is not "unimplemented" but a difference in **argument splitting convention** from NASM.

### 5.3 Preprocessor Functions (§5.5, 25 entries)

> **Closed 2026-11-23 (TC-113 / ADR-0077)**: all 25 `gap` entries in this table became `same`, and §5.5 now has 39 entries, 39 `same`. Beyond the 25 functions themselves, this card also measured and fixed three **silent** deviations: the `%define f(&x)` parameter modifier that `%map` depends on (`&` means "convert to a quoted string", not "require expansion"), `%ifnum` not recognizing `+`/`-` signs, and the absence of `%!NAME` making `%strlen(%!X)` count the name as text. The original table is kept as the at-filing snapshot.

Manual §5.5 lists 26 functions (since NASM 2.16). At filing, Tatum had **only `%str()` implemented**, and the other 25 all landed in the expression parser's `PA002`:

- **Numeric/conversion**: `%abs` `%eval` `%hex` `%num` `%chr` `%ord`
- **String**: `%strlen` `%substr` `%strcat` `%hs2b` `%b2hs` `%tok`
- **List**: `%count` `%sel` `%find` `%findi` `%map` `%cond` `%null` `%selbits`
- **Environment/file**: `%env` `%pathsearch` `%realpath` `%depend` `%limit`
- **The `%is*()` predicate family**: `%isdef` `%isid` `%isnum` `%isstr` `%istoken` `%isempty` `%isctx` `%isenv` `%ismacro` `%isidn` … (reported `EX008 unexpected token` at filing)

Note that these are **two different things**: `%strlen`/`%substr`/`%strcat` have both a **directive form** (5.4, already implemented) and a **function form** (5.5), with different defaults (`%substr()` defaults to length `-1`, the directive form to `1`).

### 5.4 Multi-Line Macro Parameter Specifications (§5.6, 8 entries)

> **Closed 2026-11-23 (TC-112 / ADR-0076)**: all 8 `gap` entries in this table became `same`. In addition, one deviation the matrix did not cover was measured — with default values, `%0` follows the "count after padding" convention, while Tatum previously used "count passed in" — and fixed along the way; §5.6 now has 25 entries, 25 `same`. The original table is kept as the at-filing snapshot.

| Feature | NASM | Tatum status | Verdict |
| --- | --- | --- | --- |
| Greedy parameter `%macro g 1+` | Extra actual arguments merge into the last position, commas included | `PP015` | gap |
| Parameter range `%{x:y}` | Supports reverse order `%{3:2}` and negatives `%{-1:-1}` | `PA002` | gap |
| Unbounded upper limit `%macro d 1-* 9` | `*` = no upper limit | `PP012` (only accepts `MIN-MAX`) | gap |
| Condition-code parameter `%+1` / `%-1` | Validate / negate the condition code | `AS121 'j1'` / `PA002` | gap |

`.nolist`, default parameters, `%0`, `%00`, `%rotate`, `%unmacro`, and `%exitmacro` already agree.

### 5.5 Conditionals and Miscellaneous Directives (§5.7 / §5.12 / §5.13 / §5.14, 16 entries)

> **Closed 2026-11-23 (TC-114 / ADR-0078)**: everything except `%ifusable`/`%ifusing` became `same`. TC-113 incidentally landed two of them: `%!NAME` (5.14.2, which would otherwise make `%strlen(%!X)` silently emit wrong bytes) and the sign convention for `%ifnum`.

| Feature | At filing | Now |
| --- | --- | --- |
| `%ifdirective` (test whether a directive/pseudo-instruction exists) | `PP070` | `same` (answers with Tatum's own capability, see ADR-0078 D2) |
| `%iffile` (file is readable) | `PP070` | `same` (requires a quoted string, does not search include paths) |
| `%ifusable` / `%ifusing` (macro package usable/already used) | `PP070` | `same` (TC-117: `usable` consults the package table, `using` consults load state) |
| `%note` (goes only into the listing file) | `PP070` | `same` (only into the preprocessor listing; the assembly listing does not render it) |
| `%pragma` (`ignore`/`preproc`/`limit`/`asm`/`list`/`output`…) | `PP070` | `same` (unknown namespaces are silent; `limit` takes effect) |
| `%line n[+m] [file]` | `PP070` | `same` (only changes reporting) |
| The corresponding `%is*()` entries (`%isdirective`/`%isfile`/…) | `PA002` | `same` (plus 4 function-form cases) |
| `%!ENV` (read an environment variable) | `PA002` | `same`, and supports quoted-string variable names (`%!"A.B"`) |

The difference between `%ifdirective` and NASM is **not a gap**: it answers "what does this implementation support", so for the `align`/`struc` family Tatum answers 1 (NASM answers 0, where those are stdmac macros), for `%use` it answers 1 since TC-117 (both sides agree), and for `dt`/`incbin` it still answers 0 (unimplemented). The full comparison table is in ADR-0078 D2 (its `%use` row is a snapshot from that time).

### 5.6 Context Stack and Stack Frames (§5.10 / §5.11, 6 entries, zeroed by TC-115)

`%push`/`%pop`/`%repl`/`%ifctx` have been present since P4, but **context-local names** were always missing, so this group of directives could only serve as "tagging for `%ifctx`". After TC-115 filled them in (ADR-0079):

| Feature | Before TC-115 | After TC-115 |
| --- | --- | --- |
| `%$name` context-local labels | `PP070 unknown directive '%$val'` | Identifier `..@<index>.val` (12/12 `same`) |
| `%$$name` outer-context name | `PP070` | Walks up N levels according to the number of `$` |
| `%define %$localmac` / `%assign %$x` | `PP008` | Lands in this level's namespace, **case-sensitive** |
| `%pop name` (error when the name does not match) | `PP045 %pop takes no arguments` | Case-insensitive comparison; on mismatch **does not pop** (`PP092`) |
| `%stacksize` / `%arg` / `%local NAME:SIZE` | `PP070` / `PP008` | Copies NASM's `case PP_STACKSIZE/PP_ARG/PP_LOCAL` |

One **deliberate deviation** is retained: `%local foo` (no colon) is a syntax error in NASM 3.02 (macro-local labels accept only `%%foo`), whereas Tatum still treats it as a macro-local label; only the colon-bearing `%local t:dword` is a TASM local variable. Also, `%local` recognizes only the `%assign`-style `%$localsize` (NASM expands then evaluates, so `%define %$localsize 8` works there too) and reports `PP097`.

### 5.7 Standard Macros (Chapter 6, 21 entries; zeroed by TC-116)

At filing, all 13 matrix cases took `%ifdef`'s false branch, **silently emitting wrong bytes** (not errors): Tatum had only its own dialect's `__FILE__`, `__LINE__`, and `__COUNTER__`, none of which use the `__?…?__` spelling. TC-116 implemented 27 names (13 matrix names + date/UTC variants, `PTR`, `LIST_OPTIONS_DEFAULT`, version subdivisions, `SECTALIGN_ALIGN_UPDATES_SECTION`) and added pinned-value cases for `__?FILE?__`/`OUTPUT_FORMAT`/`SECT`/the numeric family.

Deliberate deviations (all recorded in ADR-0080 §4): under `-E`, Tatum's `BITS`/`PTR` reflect `[bits]` while NASM is always 16; `FILE` uses a backtick string (`db` bytes identical, `%defstr` text differs); the version family reports **dialect compatibility level 3.02** rather than Tatum's own version; `NASM_LIMITS` and `%limit` share a source and report Tatum's own limit names; `[default]` is unsupported, and `DEFAULT` always reports the default string.

Three other items are also promoted:

| Feature | NASM 3.02 | Tatum (after TC-116) |
| --- | --- | --- |
| `struc NAME, base` | Macro signature `1-2`, second argument must carry a comma | Same; member offset = base + accumulated, `pt_size` = 4 |
| `alignb N` | Equivalent to padding with `resb`, filling 0 | Same; inside a struc it only advances the absolute offset |
| `sectalign N` (including `on`/`off`) | Monotonically changes section alignment; `on/off` are macro switches | Same; an illegal value reports `AS248` |

`align N, db 0x90` still agrees.

### 5.8 Standard Macro Packages (Chapter 7, zeroed by TC-117)

At filing `%use` was unimplemented (`PP070`) and all six packages were unavailable: `altreg` (register aliases), `smartalign` (a smarter `ALIGN` + `ALIGNMODE`), `fp` (`float8/16/32/64`, `Inf`/`NaN`/`bf16`), `ifunc` (`ilog2*`), `masm` (`PTR`/`SEGMENT`/`PROC`/ `TBYTE`/`FLAT`/`OFFSET`), and `vtern` (the `VPTERNLOG` immediate helper).

**Fixed 2026-11-23 (TC-117 / ADR-0081)**: the six packages are compiled into the binary and loaded by looking up NASM's package names in a table; capability predicates decide by the package table/load state. 7.x now has 14 cases: 6 loads, 6 functions, 1 `__?USE…?__` macro-name probe, and 1 unknown-package negative case, all consistent with NASM. Landing also incidentally filled three prerequisite gaps — adjacent `%[...]` pasting, `$`/`$$` substitution inside the preprocessor, and whole-token scanning of `..@N.name` local labels in the Tatum dialect (§2.4 / D9–D11).

## 6. Three Cases of "Documentation Disagrees with Implementation"

### 6.1 `struc NAME, base`: the Manual and the ADR Conflict, and the ADR Is Wrong

- Manual 6.14.1: "`STRUC` accepts 1 or 2 parameters... the second (optional) is the structure's **base offset**", with the example `struc mytype, -40`.
- NASM 3.02 measured: `struc pt, -40` + `.x resd 1` → both `pt`/`pt.x` are **-40**, `pt_size` = 4, and `nasm -e` expands to `[absolute -40]` + `pt:`.
- ADR-0074 D8 and the TC-109 card say "`struc` accepts only one parameter (`%imacro struc 1`, `%1` greedy)". That conclusion was inferred from the failure of the **comma-free spelling** `struc p 4`, and the conclusion itself is wrong.

Impact: the matrix case `struc-with-base` uses `struc p 4` (comma-free), which both sides reject — **the case is legal, but it masked the gap that "the comma-bearing form was also unimplemented"**. **Fixed 2026-11-23 (TC-116 / ADR-0080 D6)**: `struc NAME, <expr>` landed, and the comma-free form is still rejected; ADR-0074 D8 is corrected by an erratum in ADR-0080.

### 6.2 `%?`/`%??` Inside a Single-Line Macro Body: the Design Limitation Contradicts NASM (Erratum Issued)

`macro-system.md` §9 says "`%?`/`%??`/`%00` have special meaning only inside multi-line macro bodies", but NASM 5.3.5 states explicitly that they are valid inside any macro body (`%?` = the macro name at call time, `%??` = the name at declaration time, and under case-insensitive macros the two can differ). At filing the state was **verbatim emission**, which is silent wrong bytes. **Fixed 2026-11-23 (TC-111)**: inside single-line macro bodies they expand per "call spelling / declaration spelling", with `%*?`/`%*??` synonymous; the `macro-system.md` §9 limitation has been corrected to "only `%00` is still restricted to multi-line macros".

### 6.3 Three Small Convention Differences

- `%define F` and `%define F(x)` mixed under one name: NASM reports `pp-macro-def-param-single` **at definition time**, while Tatum reports an undefined symbol **at use time**. Both fail, but the diagnostic timing and code differ; registered as "already consistent, only the error location differs".
- `%substr` default length: see §5.2 (directive form 1 / function form -1; Tatum once took "to the end" uniformly). **Fixed (TC-111)**: the directive form uses 1; the function form still belongs to TC-113.
- `%strcat`/`%substr` comma: see §5.2. **Fixed (TC-111)**.

### 6.4 Three Alignment Differences Not in the Matrix (Measured by TC-112)

Cross-checking while writing the TC-112 card revealed three more differences **outside the 142 cases' coverage**, handled as "register it rather than pretend it is not there" and left unfixed for now:

| Difference | NASM 3.02 | Tatum | Blast radius |
| --- | --- | --- | --- |
| **Trailing empty actual argument** in a multi-line macro call | Discarded with a warning (`dropping trailing empty parameter`): `r 1,` is **1** argument | Keeps the empty argument → `%0` differs by 1 | Only on calls written with a trailing comma; also affects `%{A:B}` out-of-range determination |
| Counting in `%unmacro`/`%unimacro` | Locates the specific overload by `min-max`; deletes nothing if the signature does not match (silent) | Deletes **all** overloads by name; warns on a miss | Deletes too much when several overloads share a name |
| `%macro d 1 9` (exact parameter followed by a default value) | Accepted with a `too many default macro parameters` warning (the default value is ineffective) | Reports `PP015` and rejects | Only when the spec is written wrong; NASM warns, Tatum errors |

The first two concern call-side/delete-side semantics, and their blast radius is larger than parameter specs (they require changing the contracts of `split_args` and `ms_remove`), so they are left to later cards; if the third is to change, `PP015` needs a new use site (deleting the code would break "no gaps within the prefix").

## 6.5 Three Silent Differences the Matrix Did Not Cover (Measured by TC-113)

These turned up while writing TC-113's cross-check cases; none were in the original 130 probes, and all are of the "both sides pass, results differ" kind:

| Difference | NASM 3.02 | Tatum (before the fix) | Conclusion |
| --- | --- | --- | --- |
| The `&` in `%define f(&x)` | **Expands the argument, then converts to a quoted string** (re-quoting if already a string); `&&` does not re-quote | `PP017` rejects the parameter list | Fixed (ADR-0077 D9): the `%map` example in manual 5.5.14 depends on it, and implementing it as "merely requires expansion" would silently produce a number instead of a string |
| `%ifnum -12` / `%isnum(-12)` | `1` (manual 5.7.7: an integer constant may carry a `+`/`-` sign) | `0` (`-12` is `-` + `12`, two tokens; `CA_NUM` requires exactly one) | Fixed (ADR-0077 D11): all three paths `%if`/`%elif`/`%isnum` benefit |
| `%strlen(%!PROBE_ENV)` | `2` (`%!NAME` takes the environment variable's value and remembers the sign) | Before TC-113 it was `PA002` (loud); after implementing `%strlen` it became counting `%!PROBE_ENV` as text, giving `11` (**silent**) | Fixed (ADR-0077 D12): the basic `%!NAME` form landed; `%!{...}` left to TC-114 |

The second is especially worth recording: **it was an illusion of being correct all along** — the matrix had no signed `%ifnum` case and the unit tests had none either, so the conclusion "`%ifnum` is supported" had never been verified before 2026-11-23.

## 7. Why Fix `bytes_diff` First

Of the 18 `bytes_diff` entries, 13 are standard macros (TC-111 fixed 4 `%?`-family entries and 1 `%substr` entry, leaving these 13; **TC-116 brought them to zero**) (`%ifdef __?LINE?__` takes the false branch — because the macro does not exist, no error, **silently switching branches**), 4 are `%?`/`%??`/`%*?`/`%*??` (the bytes pasted into the output are the three characters `%?`), and 1 is the `%substr` default length.

The common thread: **the user gets no signal at all**. Whereas `gap` at least turns red. That is why the batch order puts "first build the matrix and pin 91 entries as registered items" at the very front (TC-110) with single-line macro mechanics right after (TC-111), rather than starting with the bulkiest block, preprocessor functions.

## 8. Development Plan

Eight cards, one commit each, with acceptance uniformly "the corresponding macro-matrix line goes from `gap:`/`diff:` to `same`". Card numbers are consecutive and never reused; each card must be ready per `process/definition-of-ready.md` before work starts.

| Card | Scope | Manual | Depends on | Main landing sites |
| --- | --- | --- | --- | --- |
| **TC-110** | **Macro matrix promotion** (**done 2026-11-23**): `tests/compare_nasm/nasm_macro_matrix.py` with the `EXPECT` table and `--filter`/`--sections`, registering CTest `nasm_macro_matrix`, with 91 gaps registered one by one as `gap:`/`diff:`; the probe changed to reuse the same case table | — | None | `tests/compare_nasm/`, `tests/test-cases.cmake` |
| **TC-111** | Single-line macro mechanics (**done 2026-11-23**): `%[...]`, `%?`/`%??`/`%*?`/`%*??`, `%,`, `%clear`, the `%defalias` family, `%idefstr`/`%ideftok`, `=`/`<>` comparison, the comma and default/negative length of `%strcat`/`%substr`, `f()` with one empty argument. The `a+` greedy modifier moves to TC-112 (its matrix case is blocked on `%count`, which belongs to TC-113) | 5.3, 5.4 | 110 | `src/preproc.c`, `src/macro.c`, `src/expr.c`, `src/lang_parser.c` |
| **TC-112** | Multi-line macro parameter specs (**done 2026-11-23**): `1+` greedy, `1-*` unbounded, `%{A:B}`/`%{A}` ranges, `%+N`/`%-N` condition codes, `%unimacro`, plus a fix to the `%0` convention under default-value padding (breaking). §5.6: 25 entries, 25 same | 5.6 | 111 | `src/preproc.c`, `src/preproc.h`, `src/macro.{h,c}` |
| **TC-113** | Preprocessor functions (**done 2026-11-23**): the 25 functions + the `%is*()` predicate family (`%eval`/`%hex`/`%num`/`%str`/`%chr`/`%ord`/`%abs`/`%count`/`%sel`/`%find`/`%map`/`%cond`/`%null`/`%selbits`/`%substr()`/`%strlen()`/`%strcat()`/`%hs2b`/`%b2hs`/`%tok`/`%env`/`%pathsearch`/`%realpath`/`%depend`/`%limit`). §5.5: 39 entries, 39 same | 5.5 | 111 | `src/preproc.c` (new function dispatch table) |
| **TC-114** | Conditionals and miscellany (**done 2026-11-23**): `%ifdirective`/`%iffile` and their `%is*()` counterparts, `%note`, `%pragma` (including `limit`), `%line`, the `%!` quoted forms. **`%ifusable`/`%ifusing` handed to TC-117** (without `%use`, answering 1 would be lying about capability and answering 0 would be a silent diff, ADR-0078 D1) | 5.7, 5.12–5.14 | 110 | `src/preproc.c` |
| **TC-115** | **Done** (ADR-0079): `%$`/`%$$` labels and macros, `%pop name`, anonymous contexts, `%stacksize`/`%arg`/`%local NAME:SIZE` | 5.10, 5.11 | 111 | `src/preproc.c` |
| **TC-116** | **Done** (ADR-0080): the 27 `__?…?__` + the date/time family + **the `struc NAME, base` fix**, `alignb`, `sectalign`; 6.x 17/17 same, `diff` at zero | 6.1–6.15 | 111 | `src/preproc.c`, `src/lang_asm.c`, `src/diag_codes.def` |
| **TC-117** | **Done (ADR-0081)**: standard macro packages (chapter 7) — `%use` + `altreg`/`smartalign`/`fp`/`ifunc`/`masm`/`vtern`, plus **the `%ifusable`/`%ifusing`/`%isusable`/`%isusing` that can only hold together with `%use`**; 7.x 14/14, `gap` at zero | 7.1–7.6 | 112, 113, 114 | `src/preproc.c`, `src/nasm_use_pkgs.h`, `src/lang_lexer.c` |

### 8.1 Completion Criteria for Each Card

Beyond "the matrix line becomes `same`", every card must:

1. Add positive and negative cases to `unit_tests.py` (new diagnostic codes must be triggerable);
2. Add new diagnostic codes to `diag_codes.def` (`PP…` continues onward; this document reserves no numbers) and regenerate `diagnostics.md`;
3. Have zero regression in the default dialect (without `--syntax=nasm`) — any change affecting generic paths (e.g. the `%substr` default length) must keep the original semantics under the Tatum dialect, or state in the ADR that the unification is deliberate;
4. Keep `macro-system.md` in sync (§9's "known limitations" shrink as `%?`, `%set`, etc. land);
5. Strike items one by one from the "not yet supported" list in `syntax-v0.1.md` §9.5.3.

### 8.2 Recommended Landing Order and Rationale

```
TC-110 (criterion) → TC-111 (silent wrong bytes) → TC-112 (multi-line macro params, done)
      → TC-113 (done) → TC-114 (done) → TC-115 (done) → TC-116 (done) → TC-117 (done)
```

- **110 must come first**: without the EXPECT table, each of the later seven cards might turn another line from `same` into `diff` with nobody noticing.
- **111 second**: 17 of the 18 silent wrong-byte entries are in this card.
- **113 can run in parallel**: it touches only function dispatch and does not overlap the macro-engine changes of 111/112; to shorten the feedback loop it could swap places with 112.
- **The `struc` fix inside 116** must occupy its own commit with an erratum added to ADR-0074 — it is **a negation of a published conclusion** and must not be quietly changed inside "new standard macros".
- **117 last**: after landing, confirm that `fp` depends on the `floatize` built-in token (filled in with the package by this card), not TC-116's ordinary `__?float32?__`; that `smartalign` depends on adjacent `%[...]` and preprocessor-time evaluation of `$`/`$$`; and that `default rel` inside `masm` is only swallowed at package load time, remaining unimplemented on the user side (§4.2's original judgment is kept as a historical record; ADR-0081 supersedes its conclusion).

## 9. Explicitly Not Done and Deferred

| Item | Disposition | Reason |
| --- | --- | --- |
| `%stacksize`/`%arg`/`%local` | **Done in TC-115** (ADR-0079), but only names and offsets, no code generation | MASM-era stack frame helpers, rare in real NASM source; NASM itself does not generate `enter`/`leave` either |
| `%map()`'s `:group` grouping, the full base 2–64 character set of `%num()`, `%limit()`'s `current/reset/default/maximum` | TC-113 does defaults first, the rest as needed | Long tail; ensure first that the default-parameter forms are byte-identical |
| `%pragma`'s `output`/`debug`/other format-name namespaces | Only "unknown pragmas do not error" + `preproc`/`limit`/`list`/`asm`; Mach-O's `subsections_via_symbols` filled in by **TC-130 / ADR-0094** (changing header flags and jump short-form preference), while the rest of the format-name pragmas (`gprefix` etc.) would touch backends and are still not done | Macro compatibility is already independent of these namespaces; only pragmas that actually change output deserve their own card |
| The 0/3 values of `__?PASS?__` | Only 1/2 (preliminary pass/final pass) | The manual itself says "avoid using it if at all possible"; `-M`/`-E` semantics are a separate frontend question |
| The full `SEGMENT`/`PROC` set in the `masm` package | Only `PTR`/`FLAT`/`OFFSET`/`TBYTE`/`END`/`ST(0)` | Segment/procedure syntax is another assembly dialect; `%use masm` targets "consuming machine-generated code" |

## 10. Invalidation Conditions

The conclusions of this report are void if any of the following happens, and the probe must be rerun and the report rewritten:

- NASM upgrades to 3.03+ (the value sets of `%limit()` and the balancing rules of `%ifdirective` are both changing);
- The function dispatch or macro engine in `src/preproc.c` is refactored;
- Any card in the table above lands — by then the corresponding line should already be `same`, and the report remains only as historical forensics.
