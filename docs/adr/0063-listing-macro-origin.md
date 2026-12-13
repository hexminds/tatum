---
title: "The listing annotates macro-expansion origin (position channel: `%line` carries the macro name)"
adr_id: ADR-0063
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0063 The listing annotates macro-expansion origin

- **Status**: Accepted (funnyddq chose "annotate macro expansion with 'came from macro'" in the "next step" card on 2026-11-21, then chose "**add a third field to `%line`**" and "**switch statements + symbol table + xref together**" in the approach card; yellow zone — changes both the `-l` generated-artifact contract and preproc's `%line` output contract, which per `process/change-control.md` §1 is L2 and needs an ADR + task card)
- **Date**: 2026-11-21
- **Scope**: `src/preproc.c` (`mark_output_line()` and `TraceFrame`), `src/lang_asm.c` (position-directive consumption, `LstRec` source position, listing rendering, symbol-table and xref line numbers), `src/lang_lexer.c` (if `%` needs separate recognition), `tests/golden/expected/{line_markers,rep_line_markers}.txt`, `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.7, `docs/keywords.md` (`%line` contract), `docs/05-high-level-design.md` §preprocessor, `docs/guide-user-manual.md` and the `.tex`, `docs/03-requirements.md`, `docs/07-traceability.md`
- **Prerequisites**: ADR-0028 (the listing symbol table and xref, whose §5 lists this under "not covered"), ADR-0060 (precedent for adding a listing section), ADR-0062 (the `line:column` reading, reused here)

## 1. Background and problem

Of ADR-0028 §5's three "not covered" items, statistics were cleared by ADR-0060 and column precision by ADR-0062, leaving only this one. The real reason it sat for two years is not "should it be annotated" but **the two-stage pipeline has no position channel**. Four measurements (`tatum 0.1.0`, Release):

**① The listing's line numbers are `.pp` line numbers, not source line numbers.**

```asm
; m.asm (8 lines)
1  %macro two 0
2      db 1
3      db 2
4  %endmacro
5  bits 16
6  start:
7      two
8      db 3
```

The preproc output has 5 lines (the macro is expanded), so the listing says `db 1` is on line 3:

```
    1  0000                           bits 16
    2  0000                           start:
    3  0000  01                       db 1        <- source line 2 (macro body); call site is line 7
    4  0001  02                       db 2
    5  0002  03                       db 3
```

**② `%line` has no macro name.** The output of `tatum --line-markers m.asm` is:

```
%line 5 "m.asm"
bits 16
%line 6 "m.asm"
start:
%line 7 "m.asm"
    db 1
    db 2
%line 8 "m.asm"
    db 3
```

The two macro-body lines share one `%line 7` (the outermost call site), and **the macro name is entirely lost**. Nesting is murkier: `outer` calls `inner`, and all three lines land on `%line 9`:

```
%line 9 "n.asm"
    db 1
    db 9
```

**③ The lang frontend does not recognize `%line`'s output at all.**

```
$ tatum --line-markers -o m.pp m.asm && tatum --frontend lang -o m.bin m.pp
m.pp:1:1: error[AS165]: expected label, directive or instruction, got '%'
(one per marker, 4 in total, exit code 1)
```

That is, `--line-markers` today can only be read by humans and **cannot be fed back into its own downstream**. Any scheme that "passes position through intermediate text" must first close this loop, otherwise the annotation cannot be read either.

**④ The data is already in the preprocessor's hands.** `TraceFrame` (`src/preproc.c`) already carries the full call chain:

```c
typedef struct TraceFrame {
    struct TraceFrame *prev;
    const char *name;  /* macro name; %rep frames do not use it */
    const char *file;  int line;  int col;
    int iteration;     /* > 0 means a %rep frame */
    bool single;       /* true: single-line macro expansion */
} TraceFrame;
```

The `PP073`/`PP074` diagnostic backtraces use it to print frame by frame. The emission site `mark_output_line()` only needs to read the top frame of `pp->trace` to get both the macro name and the call site, **without collecting any new information**.

## 2. Decision

### D1 Channel: inline markers in the intermediate text, not a side file

The reasons boil down to "two macros called on one line" and "pipelines": a side file must key on `.pp` line numbers, and the moment the user edits `.pp` or goes through a `|` pipe (stdin has no side file) the whole thing misaligns; inline markers travel with the text and align naturally. Rejection reasons in §3.

### D2 Marker syntax: append a **third field** (macro name) to `%line`; the first two fields are byte-for-byte unchanged

```
%line <line> "<file>"              ; not inside a macro body (status quo, unchanged)
%line <line> "<file>" "<macro>"    ; this line comes from a macro body; the position is the outermost call site
```

`<macro>` is the **innermost** frame's `name`, and `<line>` is the **outermost** frame's `line` — the former answers "who generated it", the latter "where it was called". Only the two fields together give the reader what they need.

The unquoted form keeps its original meaning: the marker lines in the two existing goldens (`line_markers`, `rep_line_markers`) **need no change**, and the new field appears only at macro-expansion sites.

The emission side is even simpler than expected: when a macro-body line executes, the `file`/`line_no` passed to `exec_line()` **are already the call site** (`__LINE__`'s stance is "macro-body lines inherit the call-site line number"), so the two `<line>` parameters are usable as-is; only the name is missing — and the top frame of `pp->trace` has it. `%rep` frames (`iteration > 0`) are not macros; when taking the name, **skip them and walk up `prev` to the nearest non-`%rep` frame**.

### D3 `%line`'s dedup key must carry the macro name

The current dedup key is `(file, line)`. When two macros are called on one line (`    two three` → five output lines, all on the same source line), the second macro's expansion **gets no marker**, so the whole block is attributed to the first macro. Changing the key to `(file, line, macro)` fixes it; the cost is one extra `%line` line, with no semantic effect.

### D4 The lang side consumes `%line` as a **position directive**

Recognize `%line` at the statement dispatch point and parse it into "current source position" state (file/line/macro), **producing no statement, not entering the `stmts` count, writing no bytes, and not entering listing statement lines**. This also fixes the `AS165` in ③ above — `--line-markers` output can from then on be fed back to lang, which is a by-product of this ADR and half the reason it is worth doing.

Hand-written `%line` receives the same treatment (`%` is not a legal identifier character, so it does not conflict with existing statements); its semantics is defined as "declare the source position from here on", written into `keywords.md`.

> **Addendum (TC-131 / ADR-0095, 2026-11-25)**: this decision initially wired the table only into the listing, the symbol table and xref, and **the diagnostic exit did not consult the table** — line numbers reported by the default frontend were intermediate-stream line numbers (BUG-025). ADR-0095 moved the table ahead of parsing and consults it once in `diag`'s `report()`, so diagnostics now report source coordinates too; the parsing and message of `AS240` moved into `lang_srcmark_parse()` at the same time.

### D5 Listing presentation: the line-number column becomes the source line; macro-body lines show their origin at the end

```
; tatum listing for m3.pp (source m.asm)
    1  0000                           bits 16
    2  0000                           start:
    7  0000  01                       db 1        ; <- %two
    7  0001  02                       db 2        ; <- %two
    8  0002  03                       db 3
```

- The left column's line number = the **source line** (macro-body lines get the call-site line, consistent with `__LINE__`);
- The header gains `(source <file>)`, so the reader knows which of the two line-number sets they are looking at;
- The trailing `; <- %<macro>` appears only on macro-body lines, and its width does not participate in alignment (the listing is for humans; appending to the last column does not affect earlier columns).

### D6 The symbol table and xref line numbers switch to source coordinates too

Otherwise one listing would have two coordinate sets (statement lines give source lines, xref gives `.pp` lines) that cannot point at each other. `LstRec` and `XrefRec` each record a "source position", used at render time.

**Column numbers have no source meaning inside a macro body** (columns are positions in the expanded text), so references inside a macro body are **line-only** (`9` rather than `9:5`). ADR-0062's `line:column` format therefore becomes "columns outside macros, lines only inside macros" — an explicit trade-off of this ADR, written into `syntax` §9.7.

### D7 With no markers, no hint; the header simply reflects the truth

The first draft wanted to add a hint line to the header when "the input has no `%line` at all". **Rejected**: the default two-stage flow (without `--line-markers`) has no markers, so **every existing listing golden would gain a line**, and that line is pure noise for inputs that "have no macros anyway". The header already says `; tatum listing for <input file>`, so the reader can see they are looking at `.pp`; the benefit of a hint does not justify changing every golden.

Instead: **with markers**, the header gains `(source <source file>)`; without markers, not a line changes. The documentation (`guide-user-manual`'s `-l` section) explicitly says "to see source line positions, add `--line-markers` in the preproc step".

### D8 No new command-line switch

`-l`'s behavior is determined by the input (markers → source coordinates; no markers → `.pp` coordinates + hint), and no `--listing-source-positions`-style switch is introduced. The same trade-off as ADR-0028 D1 / ADR-0060 / ADR-0062: do not add a switch for something expressible by the input.

## 3. Alternatives and rejection reasons

| Alternative | Rejection reason |
| --- | --- |
| **A2: add an independent marker `%origin "<macro>"`** (`%line` byte-for-byte unchanged) | Requires paired emission and clearing: the line ending the macro body must add a clear marker, otherwise the two cases "two macros called on one line" and "a same-line statement right after a macro call" misattribute. `%line` has built-in reset semantics (every `%line` is a new position boundary), removing a class of state-machine bugs |
| **B: side-file mapping** (`--origin-map`, plus `--origin-map` on the lang side) | The key is the `.pp` line number, so once `.pp` is edited/filtered the whole thing misaligns; a `\|` pipe has no side file; users must pass one more parameter and misconfiguration silently misaligns. The only advantage is that `.pp` bytes are unchanged, but D2 already guarantees existing `%line` lines are unchanged |
| **C: fix only the line numbers, not annotate the macro name** | Solves ①③ but not "who generated this line"; the card's reason for existing (ADR-0028 §5's item) is exactly the macro name |
| **D: merge into a single frontend** (preproc + lang sharing memory in one invocation) | Completely bypasses the file channel, but changes the pipeline contract (the `%` directive must still be recognizable on the lang side), the CLI, and a large batch of docs and tests; the benefit equals B while the cost is an order of magnitude larger. **Left as an independent topic**, outside this ADR |
| **E: change `.pp` line numbers directly into source line numbers (write the source order into `.pp`)** | That is "preserve source line order after expansion", requiring output lines = source lines, impossible for multi-line macro bodies or `%rep` expansion |

## 4. Consequences

**Positive**

- For the first time the listing gives **usable line numbers** on inputs with macros (today it gives `.pp` line numbers);
- "Which macro generated this statement, and where was it called" is queryable, so troubleshooting need not go back and read the expansion output;
- `--line-markers` output can be fed back to the lang frontend, closing an existing self-consistency gap;
- `TraceFrame` already has the data, so the preproc-side change is small.

**Negative**

- The `%line` output contract changes (one optional field), requiring changes to `keywords.md` §`%line`, `05-high-level-design.md` and the related descriptions in `language-spec.md`;
- The two goldens (`line_markers`, `rep_line_markers`) gain fields at macro-expansion sites, requiring regeneration and line-by-line checking;
- The listing's `line` column and the symbol-table/xref stance change together, a **cross-three-places** line-number change with a larger regression surface than ADR-0062 (which touched only the xref section);
- References inside macro bodies are line-only, with no column (D6's trade-off).

## 5. Still not covered

- **Column numbers inside macro bodies** (D6): columns have no source meaning in expanded text.
- **The full expansion chain** (`%inner ← %outer ← call site`): only the innermost name and outermost position are given. A chain would take table width, and one level is enough in most cases; split it out when needed (an appendix like `; xref` is more suitable).
- **`%rep` iteration number**: `TraceFrame.iteration` exists, but the listing does not show "which iteration".
- **Similar annotations for `%emit-asm` / `tatum-dbg`**: this ADR covers only `-l`.
- **Flowing source text back** (the listing showing the macro body's original text rather than the expanded text): expanded text is what gets encoded, and showing the original would not match the bytes.

## 6. Evidence

- `src/preproc.c`: `TraceFrame` (macro name + call site + `%rep` marker), `pp_diag_trace()` (existing consumer), `mark_output_line()` (3 call sites: blank lines, multi-line macro calls after a leading label chain, ordinary statements), the `--line-markers` implementation and the goldens `cases/line_markers.tasm`, `cases/rep_line_markers.tasm`.
- `src/lang_asm.c`: `LstRec` (currently only `line`, no file/macro), the `AS165` emission point (the statement dispatch point, where `%` is rejected), `render_listing()`, `render_listing_symbols()`.
- `docs/keywords.md` §`--line-markers`: currently says "insert `%line <line> "<file>"` when the source position changes"; this ADR adds the third field.
- Measurement records are the four output blocks in §1 (`m.asm` / `n.asm`, Release build).

## 7. Validation plan (at landing)

1. Regenerate the `line_markers` / `rep_line_markers` goldens; the diff may appear only on marker lines at macro-expansion sites (the extra third field);
2. `test_lang_asm`: `%line` consumption (with markers → listing line numbers = source lines; without → `.pp` line
   + hint line); macro-body line-end `; <- %name`; same-line two macros (D3) attribution; nesting taking the innermost name + outermost position; positions inside `%rep` bodies;
3. `test_preproc` (or the corresponding unit test): emission of `%line`'s third field and the dedup key;
4. end to end: `tatum --line-markers -o x.pp a.asm && tatum --frontend lang -l x.lst
   x.pp` produces a listing with source coordinates (today this command directly gets `AS165`);
5. Debug/Release ctest 262 each (or the increased total); all seven gates green.
