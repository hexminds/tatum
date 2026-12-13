---
title: Source mapping for diagnostic positions (turning lang-stage line numbers into source lines)
adr_id: ADR-0095
version: 1.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0095 Source mapping for diagnostic positions (fixing BUG-025)

- **Status**: Accepted (2026-11-25; this round's option card returned no choice, so per the user's standing convention "an unselected card ≠ rejection" it proceeds as a **full implementation**, with scope as D1–D6 below)
- **Date**: 2026-11-25 (TC-131)
- **Impact**: `src/diag.{c,h}` (position remap hook), `src/lang_ir.{c,h}` (marker parser), `src/lang_exec.c` (validate only, no longer builds the map), `src/lang_run.c` (build the map earlier + install the hook), `tests/unit_tests.py` and documentation.
- **Related**: BUG-025 (`.ai/bug-log.md`), ADR-0063 D4 (`LangSrcMap`), ADR-0064 (chain strings), ADR-0071 D4 (always emit `%line`), ADR-0072 (default `asm` frontend), ADR-0057 (suppression and statistics)

## 1. Background

The default frontend is `asm` (ADR-0072): the preprocessor writes the expansion into an in-memory intermediate stream, and the stream **inserts a `%line <source line> "<file>" ["<macro>"…]` line before every statement line** (ADR-0071 D4). So the intermediate stream's line numbers are about twice the source lines.

The lang side consumes `%line` as a position directive (ADR-0063 D4) and collects it into `LangSrcMap`, **but only the listing, symbol table and xref consult this map** (`src_line_of()` / `src_in_macro()` in `src/lang_asm.c`); the diagnostic exit uniformly prints the intermediate-stream line number as the source line. BUG-025 records this, and the judgment then was "fixing it needs its own card".

The blast radius is not a corner case: under `--frontend=asm` (the default) **all** lang-stage diagnostic positions are wrong — the 257 `AS…` codes, the 23 `PA…` codes, the `EX…` expression codes, and the **file attribution** of files brought in via `%include`.

## 2. Measured facts (2026-11-25, HEAD `a076e5e`)

Four scenarios, probes under `temp/srcmap/` (`ln3.asm`/`q3.asm`/`m.asm`+`inc/sub.asm`/ `mac.asm`).

| # | Scenario | Source | Intermediate stream (`-E --line-markers`) | Current `--frontend=asm` | Truth |
| --- | --- | --- | --- | --- | --- |
| 1 | exec (`AS198`) | 3 lines, error on line 3 | `%line 1`/`section .text`/`%line 2`/`mov ax, bx`/`%line 3`/`mov [eax], 1` | `ln3.asm:6:1` | `ln3.asm:3:1` |
| 2 | parse (`PA011`) | 3 lines, `mov eax, [1` on line 2 | same shape | `q3.asm:4:1` | `q3.asm:2:1` |
| 3 | error inside `%include` | `m.asm` has 3 lines, the included `sub.asm` has only 1 | `%line 1 "…/inc/sub.asm"`/`mov [eax], 1`/`%line 2 "…/m.asm"`/… | `m.asm:2:1` | `inc/sub.asm:1:1` |
| 4 | macro body | 6 lines, macro body on line 2, call on line 5 | `%line 5 "…/mac.asm" "m"`/`mov [eax], 1` | `mac.asm:4:5` | see §2.2 |

### 2.1 The preprocessor side was already correct

For the same source and the same error, `PP…` diagnostics report the **source line**:

```
$ tatum --frontend=asm -f bin pp1.asm        # line 3 is an orphan %endif
pp1.asm:3: error[PP001]: %endif without matching %if
```

pp tracks `src_file/src_line` line by line in its own stream and never loses position. Only the lang side is missing this. That is also why it is "visible only under `--frontend=asm`": `--frontend=lang` input has no markers, the map is empty, and the line number happens to equal the source line.

### 2.2 NASM 3.02's convention: the primary position falls on the **call line**

```
$ nasm -f bin mac2.asm          # %macro m 0 / nosuchinsn / %endmacro … line 5 is m
mac2.asm:5: warning: label `nosuchinsn' alone on a line without a colon …
mac2.asm:2: ... from macro `m' defined here
```

The primary position is the **call line** (5), followed by a note pointing at the **macro definition site** (2). In Tatum's marker, `src_line` stores exactly the call line (`%line 5 "…" "m"`), so "map to the marker" naturally matches NASM's primary position.

### 2.3 The marker map is currently built at execution time, not yet at parse time

`lang_srcmap_push()` is called only in `exec_src_marker()` in `lang_exec.c`. But the lang stage order is **lex → parse → exec → asm**: scenario 2's `PA011` is reported at the parse stage, when the map is still empty. So "just make the diagnostic exit consult the map" cannot fix `PA…` — this is why this ADR must move map building earlier.

## 3. Decision

### D1 Single gateway: do position remapping inside `diag`'s `report()`

**Do not touch the 400+ call sites.** The `AS…`/`PA…`/`EX…`/`OB…` call sites all write `diag_*_c_at(CODE, a->file, line, col, …)`, and changing each to "look up first, then report" is neither feasible to align nor immune to missed edits. Instead, add a **thread-local position remap hook** at the entry of `report()` in `src/diag.c`:

```c
/* Position remap: replace (file, line, col) in place with source coordinates before a diagnostic is reported;
 * if not remapped, leave the original values (no return value — callers never need to know whether it was remapped). */
typedef void (*DiagRemapFn)(void *user, const char **file, int *line, int *col);
void diag_set_remap(DiagRemapFn fn, void *user);
```

The shape copies the existing `diag_set_trace()` (same thread-local, same "whoever installs it clears it"). `report()` calls it after normalizing the code and before suppression checks — suppression is by code and position-independent, but this guarantees that `report_limit()` (`CL016`) and the sink get the same coordinates.

### D2 Move map building earlier: after `lang_lex`, before `lang_parse`, built once from the token stream

In `lang_run_stream()`, right after `lang_lex` succeeds, scan the tokens line by line, build `ir.srcmap`, and only then parse:

```
lang_lex → [build srcmap] → install remap hook → lang_parse → lang_exec → lang_asm_assemble
```

Scan convention: treat **consecutive tokens with the same `line`** as one line; a line starting with `%` + the identifier `line` is a marker (the same criterion as `is_src_marker()`). A marker line always occupies a line by itself (that is how pp writes them), so full statement splitting is unnecessary.

`exec_src_marker()` in `lang_exec.c` **keeps validation and no longer pushes in the main path**: the map is built only once, leaving no two sources of truth. `lang_ir_init()` therefore must be called before parse.

**But exec must be able to fall back**: `lang_exec()` has other callers (C unit tests, `lang_run_image`, embedding), whose input may not have gone through `lang_run`. The contract is "the IR produced by `lang_exec()` **always carries a position map**" — the entry checks `ir->srcmap.n == 0`, and if empty, exec pushes as before when it encounters a marker (`Exec.own_srcmap`). This fallback was forced by measurement: removing exec's push turned all 17 listing assertions in `test_lang_asm` red (`; tatum listing for <test>` lost `(source src.asm)` and the trailing `; <- %m`), because those cases call exec directly.

### D3 Extract marker parsing into a shared function, one syntax only

Add `lang_srcmark_parse()` (in `src/lang_ir.{c,h}`, because `LangSrcMap` lives there) — input a token slice, output `{src_line, file, chain, in_macro}` or a **ready-made error message** plus the index of the offending token:

```c
typedef enum {
    LANG_SRCMARK_NOT_MARKER = 0, /* not a marker statement */
    LANG_SRCMARK_OK,
    LANG_SRCMARK_BAD            /* is a marker but malformed; err holds the message */
} LangSrcMarkStatus;

LangSrcMarkStatus lang_srcmark_parse(const LangTok *v, size_t n,
                                     LangPool *pool, LangSrcMark *out,
                                     size_t *bad_idx, SBuf *err);
```

When `exec_src_marker()` gets `BAD`, it calls `exec_fail(…, "AS240", "%s", err.data)`, and **all eight `AS240` messages stay word-for-word unchanged** (`malformed source marker: …`); the early map-building stage, on `BAD`, **stops building the map** (no further mapping) and leaves the error to exec — which is the legitimate diagnostic exit. This way "the parser only parses, the message is written once, and the code is emitted only in exec".

### D4 Position conventions

- `file`/`line` come from the marker (`mark->file` is the raw path pp wrote, including the resolved path of `%include`) — **this also fixes scenario 3's file attribution error**.
- **Column**: preserved when `in_macro == false` (the column number of a top-level `%rep` is meaningful in the source); set to 0 when `in_macro == true` (do not print a column) — the primary position is already on the call line, and that column refers to an indentation inside the macro body, which would only mislead if printed.
- When the map is empty (ordinary `--frontend=lang` input, direct-feed scenarios other than `--emit-asm`), the marker line number is ≤ 0 (such as `AS238`'s "no convergence", which has no position), or the target line is after an unparseable marker → **do not map**, report as-is.

### D5 `chain` does not participate in diagnostics (intentional blank)

The chain string in the marker (`%m <- @2`) continues to be used only for the listing. Reason: NASM's note points at the **macro definition line**, whereas Tatum's chain contains only names and no definition positions — printing an `expanded from %m` line from the chain string would only produce a duplicate line pointing at the call line, with zero information. Doing it for real would require first putting the definition position into the marker (changing the semantics of `%line`'s third field), which is another card.

This produces one intentional difference: for an error inside a macro body, Tatum only gives `mac.asm:5:5: error[AS198]: …`, without NASM's `... from macro 'm' defined
here` line. Registered as a gap (§6).

> 2026-11-25 addendum: this gap has been closed by **TC-134 / ADR-0098**. The approach is not to reuse the chain string, but to append an optional `#def "<macro>" "<def file>"
> "<def line>"` triple after the `%line` chain field (inner→outer), parsed solely by `lang_srcmark_parse()`;
> the pp stage emits the new code `PP105` directly along the backtrace frames. D5's original constraint "the chain does not participate in diagnostics" stays unchanged — the chain is still for the listing only, and `#def` is an independent suffix.

### D6 Scope is only "the intermediate stream in the pipeline"; `LX…` is not covered

`--frontend=asm` / `-a` (the default) is fixed; feeding ordinary source to `--frontend=lang` leaves the map empty → zero behavioral change; feeding `--line-markers` output follows the markers (as it should, as a by-product of ADR-0063 D4).

**`LX…` (lexer, 4 codes) is out of scope**: the lexer runs before the map is built. In the default pipeline this is almost unreachable — pp's own lexer already reports unclosed strings/comments on the **source line** (`pp` side measured `pp1.asm:3`), and for the lang lexer to error, pp would have to output malformed text, which is a Tatum defect rather than a position problem. Registered as a gap (§6).

> 2026-11-25 addendum: this gap has been closed by **TC-133 / ADR-0097** — a `quiet` silent trial scan before lex builds an early map, so `LX001`–`LX004` also report source coordinates; the formal map and hook switch points remain per this ADR's D1/D2. The preproc-side `src/lexer.c` is outside that card's scope.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| A. Change each call site to look up first | 400+ sites across four code families, guaranteed to miss some; the listing path already maps, amounting to two sources of truth |
| B. Fix only the exec/asm stages (leave parse alone) | `PA…` would still be wrong (measured 4:1 vs 2:1), leaving half the same defect |
| C. Scan `%line` by **text** in `lang_run` | Text scanning would take markers inside `%if 0` blocks and macro bodies at face value; the token-stream criterion matches exec exactly and carries no such risk |
| D. Have pp hand over the map directly (bypass) | `--frontend=lang` directly consuming a `.pp` path would lose the mapping; it would also require changing the two stages' interface |
| E. Fill the map by interpolating line numbers | Multiple macro-body lines share one marker (settled in ADR-0063 D3/D4), and interpolation would invent fake line numbers |
| F. Also print the chain as a note | Needs a new code and message, and is not equivalent to NASM's "definition site" note (D5) |

## 5. Negative consequences

- **All user-visible line numbers change**: every `--frontend=asm` `AS…`/`PA…`/`EX…` position changes from "2× source line" to the source line, and `%include` errors change from the main file name to the included file name. Line numbers copied into old logs and scripts no longer match — that is exactly the fix.
- The two-stage approach in `temp/nasm_err_lines.py` ("`-E` to a `.pp`, then `--frontend=lang`") can be simplified to one stage; this card only records that, without changing the script.
- Each process gains one linear scan of the tokens (O(token count)), on the same order as lexing.
- exec no longer pushes markers: if the map-building stage and exec's criteria drift, the listing would change accordingly. Pin this down with the shared parser + unit tests (comparing `-l` and diagnostic positions on the same input).
- `diag_reset()` also clears the remap hook (belt and braces), and every exit of `lang_run_stream()` / `lang_run_image()` clears it explicitly — two consecutive in-library runs will not leak state, and post-assembly `CL…`/`IO…` diagnostics are not mis-mapped.
- The "diagnostic call sites" gate metric drops from **801 to 793**: the 8 `exec_fail(… "AS240" …)` in `exec_src_marker()` fold into 1. The code count is unchanged (490), and coverage stays at 100%.

## 6. Re-review triggers

- `LX…` position errors have been closed by TC-133 / ADR-0097; if the preproc-side `src/lexer.c` `LX001`/`LX002` also need changing, open a new card — outside this ADR.
- The macro-body diagnostic "definition site" note has been closed by TC-134 / ADR-0098; if NASM later changes the note wording, order or trigger conditions (for example also annotating single-line macros), re-review ADR-0098 — outside this ADR.
- `%line` gains a new field or new shape (re-review D3's parser and the map-building stop rule; the `#def` suffix itself is registered by ADR-0098 D3).
