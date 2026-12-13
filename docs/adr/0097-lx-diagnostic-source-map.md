---
title: Making lexer diagnostics report source coordinates (closing the LX… gap in ADR-0095)
adr_id: ADR-0097
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0097 Making lexer diagnostics report source coordinates

- **Status**: Accepted (TC-133 has approved implementation)
- **Date**: 2026-11-25
- **Impact**: `src/lang_run.c`, `src/lang_lexer.{c,h}`, `tests/unit_tests.py`, the gap registration in ADR-0095, and controlled docs.
- **Related**: ADR-0095 D2/D6 (position map moved before parse; `LX…` out of scope), ADR-0063/0064 (`%line` and chain strings), `src/lang_run.c:84/108`, `:259/270`

## 1. Background

ADR-0095 changed the diagnostic positions of `AS…`/`PA…`/`EX…` to source coordinates, but explicitly kept one gap: `LX001`–`LX004` still report intermediate-stream line numbers. The reason is that these 4 codes are emitted **inside** `lang_lex()` (`src/lang_lexer.c:354/370/386/434/483/520/667`), while the position map is built only **after** lex by `lang_srcmap_build()` (`src/lang_run.c:108/270`): no matter how early the hook is installed, there is no map to consult.

Measured scenario: the default `asm` frontend's expansion text has a `%line` before every statement line, and intermediate-stream line numbers are about 2× the source lines. Measured `LX003` on source line 2 reports `:4:9`, and `LX004` on source line 3 reports `:6:1`; when `--frontend=lang` directly consumes marker-bearing text, `LX001`/`LX002` likewise report intermediate-stream lines. Lexical errors inside `%include` report the main file name. The preproc-side `src/lexer.c:496/605` catches unclosed strings/comments first and reports source lines; that is **outside this decision's scope**.

## 2. Decision

### D1 Build an early map before lex via a "silent trial scan"

`LangLexOptions` gains a `quiet` field: it suppresses only `LX…` diagnostic output, leaving all other lexer behavior (tokens, line numbers, error determination) completely unchanged. In `lang_run_stream()` and `lang_run_image()`, if the source text contains `%line` markers (a case-insensitive quick scan; if there are no markers, skip entirely), first do a `quiet` trial scan to get tokens, call the existing `lang_srcmap_build()` to build a `LangSrcMap early`, and point `diag_set_remap()` at this early map before the formal `lang_lex()`.

The trial scan and the formal scan both use **the same lexer and the same map-building function**, so there is only one criterion and no risk of drift between a "textual marker parser" and a "token-based" one. The cost is one extra lexical scan for marker-bearing input; marker-free input (hand-written `--frontend=lang` sources) pays zero extra.

### D2 The early map serves only the lexer stage, then the formal map takes over

Immediately after the formal `lang_lex()` returns, clear the remap hook; on success, build `ir.srcmap` from the formal tokens along the original path and reinstall the hook (ADR-0095 D2 unchanged); on failure, keep it cleared and free the early map. This way `AS…`/`PA…`/`EX…` still consult the formal map, `LX…` consults the early map only in the window where they do not yet exist, and the responsibility boundary between the two stages is clear.

### D3 Malformed markers keep the status quo

The early map follows the existing rules of `lang_srcmap_build()`: on a malformed `%line`, stop building the map and leave `AS240` to the executor. The trial scan's silence suppresses only `LX…` diagnostics, not `AS240`, and does not change the token array produced by the trial scan.

### D4 Criterion: change only `LX…` positions; artifacts and other diagnostics are unchanged

For the same `%line`-bearing input, the file/line of `LX001`–`LX004` must equal the corresponding source coordinates; marker-free `--frontend=lang` input, the positions/wording of all other codes, expansion text and object artifacts stay byte-for-byte unchanged. Regression is guarded by new cases in `tests/unit_tests.py` and the three criteria.

## 3. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Queue `LX…` diagnostics and emit them all after lex builds the map | Would require changing 7 call sites and the Lexer struct, and the language failure paths return early (`:98-102`, `:260-264`); after the change, dump ordering still has to be handled, with a far larger footprint than a trial scan |
| Push to an early map held by the Lexer as soon as `%line` is encountered during `lang_lex` scanning | The lexer would need new state and newline-boundary handling, effectively duplicating `lang_srcmap_build()`'s line-splitting logic; the two would easily drift |
| Rewrite a lightweight `%line` parser from raw text in `lang_run` | The string/chain/escape rules of `%line` already have a single source (`lang_srcmark_parse`); a second copy would necessarily drift |
| Do nothing, keep the gap long-term | Lexical errors occur exactly where the source is wrong, and reporting 2× line numbers would point users at unrelated lines; inside `%include` it would also report the main file name |

## 4. Consequences

**Positive**

- `LX…` (4 codes, 7 lang-side call sites) report source coordinates, consistent with ADR-0095's other diagnostics.
- Map building and parsing criteria remain single-copy (`lang_srcmap_build` + `lang_srcmark_parse`).

**Negative**

- Marker-bearing input pays one extra lexical scan; lexing is O(n) and only tokenizes, but for very long intermediate streams this is still a visible cost, requiring a benchmark before deciding whether to optimize into incremental map building.
- `LangLexOptions` gains an internally used `quiet` field; a library caller setting it by mistake would lose lexer diagnostics, so the field comment must state "for early-map trial scans only".
- The early map and formal map briefly coexist, making the hook switch point a new invariant: one missed clear and `AS…` would consult the early map. Tests must cover both the failure and success exits.

## 5. Re-review triggers

1. The benchmark shows the double lexical scan increases the lang frontend's total time by more than 10% on marker-bearing input → switch to incremental map building (scan only `%line` lines) or the diagnostic-queue approach.
2. `LX…` and `AS…`/`PA…` positions disagree on the same input → the hook switch point has a leak; fix immediately and add regression tests.
3. `%line` syntax expands (new fields/new chain shapes) → the early and formal maps still share the map-building function, but check that the trial scan can see the new shapes.
4. The preproc-side `LX001/LX002` also need source coordinates → open a new card; this ADR does not expand scope.

## 6. Evidence

- Code: `src/lang_lexer.c:354/370/386/434/483/520/667` (`LX…` call sites), `src/lang_run.c:84/98-102` (stream exits), `:259/263-264` (image exits), `:108-109/270-271` (map building and hook installation), `src/lang_ir.c:114-148` (`lang_srcmap_build`), `:192+` (`lang_srcmark_parse`).
- ADR-0095 §2/§5/D6: `LX…` was explicitly excluded and why; this ADR closes that item.

## 7. Re-review record (2026-11-25, TC-133)

Release, median of 7 runs, one-off Python timing script (not in CTest):

| Scenario | N=2000 | N=10000 | N=40000 |
| --- | --- | --- | --- |
| `--dump-tokens`, marker-bearing N lines vs marker-free 2N lines | +12.7% | +35.8% | +83.1% |
| Full lang assembly, marker-bearing N lines vs marker-free N lines | +1.9% | +25.8% | +58.9% |

The first group widens the lexical window to "two texts of similar scan volume" to see the scale of the double scan; the second is the same-statement-count end-to-end upper bound (including the extra lines and tokens of the markers themselves, one copy of which the old path also pays). Conclusion: no obvious cost at small scale, while very long marker-bearing intermediate streams do hit §5's 10% re-review line. This card closes with the already-approved silent trial scan and **does not change the design in place**; to keep squeezing this cost, open a new card per §5 to switch to incremental map building that "scans only `%line` lines", keeping the criterion unique via the existing `lang_srcmark_parse()`.

### 7.1 Isolated re-measurement (2026-11-25T18:14:52+08:00)

The two groups above are **upper bounds** of "marker-bearing vs marker-free", including the cost of the extra lines and tokens of the markers themselves, and cannot be attributed to the double scan alone. This round uses **the same marker-bearing input**, temporarily changing `src_has_line_marker()` to always `false` to build the control group (`temp/tatum-noearly.exe`), with the source immediately restored and `git diff -- src/lang_run.c` empty; Release, median of 7 runs, A/B/B/A alternating order to remove warm-up bias. The synthetic input is N `%line` + N `nop`:

| Scenario | N=2000 | N=10000 | N=20000 | N=40000 | N=80000 |
| --- | --- | --- | --- | --- | --- |
| `--dump-tokens`, early map on vs off | +2.0% | +8.8% | +12.6% | +15.0% | +14.2% |
| Full `lang` assembly, early map on vs off | +5.1% | +8.9% | +9.7% | +16.7% | +20.1% |

Real-corpus scale: `tests/corpus/libjpeg-turbo-simd/simd/i386/jchuff-sse2.asm` yields 1148 markers / 2296 lines via `-E --line-markers`, and under the same convention `--dump-tokens` is **+5.8%** (median of 15 runs); it is one of the largest `.pp` files in the checked-in corpus.

Conclusion: the real increment of the double scan crosses §5's 10% line at N≈20000 statements (about a 40k-line intermediate stream), and is about 5–9% below N=10000; the current corpus scale (≤1200 markers) does not cross the line. §5's trigger conditions **hold for very long input but not for the current corpus**. This round only quantifies, without changing the design; whether to open a separate "scan only `%line` lines" incremental map-building card is decided separately based on expected input scale. The benchmark script `temp/bench_double_scan.py` is not part of CTest.

### 7.2 Incremental map-building evidence (2026-11-26T08:15:04+08:00)

Aimed at §5's "scan only `%line` lines", three temporary prototypes (all reverted; `git diff` of the source is empty) measured the benefit ceiling on the same input, toggling only the early map, A/B/B/A alternating:

| Prototype | N=2000 | N=10000 | N=20000 | N=40000 | N=80000 |
| --- | --- | --- | --- | --- | --- |
| §7.1 full trial scan (baseline) | +5.1% | +8.9% | +9.7% | +16.7% | +20.1% |
| Skeleton text (keep only marker-line content; blank lines preserve line count) | +5.1% | +10.0% | +6.6% | +12.1% | +17.2% |
| Call `lang_lex` line by line (feed only marker lines, backfill line numbers) | +4.6% | +8.4% | +13.0% | +20.2% | +27.7% |
| Skip lines inside the lexer (check the leading `%line`, otherwise skip the whole line) | +0.6% | +6.1% | +7.5% | +12.2% | +17.9% |

All three prototypes were verified to still report source coordinates for `LX…`, with `--dump-tokens` and artifacts byte-for-byte unchanged. Conclusion:

- **No prototype reliably pushes the increment below 10%**: lexer-internal line skipping shaves 2–3 points at N≤20000, but N=80000 is still +17.9%; calling the lexer line by line is worse at scale because of the fixed per-line overhead. The full trial scan is itself a single linear scan, and extra layering only adds allocation and traversal, offsetting the benefit.
- **Criterion-uniqueness conflict**: all three prototypes add a textual "which lines are `%line`" recognition alongside `lang_srcmap_build()`'s line-splitting criterion, exactly the "rewrite a lightweight `%line` parser / push inside the lexer" path already rejected in §3. Doing it for real would require folding the line-splitting logic into the single criterion, with a non-trivial footprint.
- **Decision**: **do not open the incremental map-building card for now**. Reasons: ① the current corpus (≤1200 markers) is far from the 10% line, so the benefit does not materialize; ② prototype benefits are unstable, and stress tests that have not crossed the line still exceed it; ③ the risk of introducing a second criterion outweighs the benefit. If a stable ten-thousand-line-scale marker-bearing input becomes a regular load in the future, re-review per §5, and prefer the "diagnostic queue" approach (no criterion change) over textual pre-filtering.
