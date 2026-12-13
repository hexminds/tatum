---
title: Paste queue line shows a line-start position hint (1/3)
adr_id: ADR-0110
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0110 Paste queue line shows a line-start position hint (1/3)

- **Status**: Accepted (2026-11-28; after reviewing the draft the user chose "Accept + Confirm and start"; implementation conclusions in §9)
- **Date**: 2026-11-28
- **Impact scope**: `src/lineedit.{c,h}` (two `LeState` counters, the `le_render` line-start prefix), `src/theme.{c,h}` (new role `hint`), `tests/unit/test_lineedit.c`, `tests/unit/test_theme.c`, `docs/reference/tatum-dbg.md` §9, the ADR-0103 role table
- **Related**: ADR-0109 (paste queued by line), ADR-0104 (raw line editor render protocol D3), TC-153

## 1. Background and problem

After TC-153, multi-line paste is queued by line, but **the queue is invisible to the user**: pasting three lines shows only the first, and the remaining two get no hint at all. The user cannot tell whether anything remains, nor how many lines are left; after submitting the first line they see the second filled in automatically and easily mistake it for the program inventing content.

When TC-153 was drafted, a dim `…+2` at the end of the line was listed as optional and written into the plan as "not doing". After the first real-terminal trial the user asked for a grey hint `1/3` `2/3` `3/3`, **placed at the line start**.

## 2. Decisions

### D1 Display condition: only when "from the paste queue" and total >= 2

- `pend_total >= 2`: a single-line paste (`1/1`) shows nothing, avoiding noise.
- The current buffer line must come from the queue (`pend_shown > 0`): lines the user typed, history lines recalled with `↑`, and lines after the queue is exhausted never show it.
- Once the queue is full (`LE_PEND_MAX`), `pend_total` stops growing: the denominator counts only lines **actually enqueued**, so the hint stops at `256/256`; later content is merged into the current line per the TC-153 decision, and a sequence number that tops out is an honest reflection needing no extra marker.

### D2 Content and format

`"<n>/<total> "`, with `n` running from 1 to `total` and one trailing space separating it from the content. Examples `1/3 `, `2/3 `, `3/3 `. No percentage, countdown or remaining-line preview.

### D3 Position: after the prompt, before the content

"Line start" means **after the prompt** (e.g. `0000  1/3 mov ax, 1`), not column 1 of the screen: the address/command prompt already occupies the line start, and inserting the hint between it and the content keeps it from being pushed out. It appears only on the first visual line; continuation segments after wrapping get no hint (consistent with the existing prompt handling).

### D4 Render integration: count it into the "line-start prefix width"

`le_render` currently uses `prompt_cols = le_text_width(pr)` as the starting column, and both `layout()` and `seg_end()` start from it. The hint is just an extra grey text run after the prompt, with its display width added to the same variable:

- Wrap positions, the `cur_col` cursor shift, and `rows`/`cur_row` erasure all stay consistent automatically;
- The `le_render` signature and the row/column model of `LeState` keep their semantics;
- The only visible side effect: four fewer usable content columns (five when `total >= 10`), so the wrap point moves earlier.
- **Narrow-terminal defence**: if `prompt_cols + hint width >= cols` (the hint would squeeze out the content area), no hint is shown this time. Otherwise `seg_end()` would return a non-advancing offset right at the starting column and the `le_render` main loop would spin — the prompt already carries this risk, and adding a hint amplifies it.

### D5 Colour: new theme role `hint`, default `90`

`90` (bright black) reuses the grey of the existing `address`/`ascii`, and does not depend on whether faint (`2`) is implemented by the terminal — the lesson of ADR-0103 §7 is that "relying only on weight/intensity is no colour at all in most terminals". The role-name table and the print table are both driven by `ROLE_NAMES`, so adding one entry takes effect in both parsing and printing; with `--no-theme` or colours off, no SGR is emitted and only the plain text `1/3 ` remains.

### D6 Lifecycle

- Submitting a line while the queue is non-empty → the next line is prefilled, `n` increments and the hint continues (`2/3`).
- Submitting the last line (queue empty) → `pend_total = 0` and the hint disappears.
- `Ctrl-C` / EOF → queue and hint state are cleared together, leaving no half hint.
- `le_clear()` (clear the current line) **does not touch** the hint state: the queue is still there and the line-number semantics are unchanged.
- Editing content on a queued line (adding or deleting characters) → the hint stays; the sequence number belongs to the paste context.

### D7 Erase the hint from the line when the line ends

The hint describes the queued line **currently being edited**. Once that line ends (`Enter` submit, `Ctrl-C` cancel, EOF), the hint no longer holds; left unhandled it would stay on screen with the line (`A` mode adds one line of history per submit) and be taken as part of the content.

So `le_read_line` at these three exits first redraws the same line without the hint (temporarily setting `pend_shown` to 0, rendering, then restoring), and only then emits the newline / `^C`:

- Done only when `pend_shown > 0`; plain lines incur zero extra output;
- On the cancel / EOF path, `pend_flush()` only clears `pend_total` (the hint condition stops holding) and keeps `pend_shown` so this code can tell "the hint was just showing"; the next `le_pending_prefill()` empty-queue branch resets it afterwards;
- It reuses `le_render()`; the signature and render protocol are unchanged; the cost is one extra full-line redraw at line end (a `\r` plus the line content), with no extra allocation.

## 3. Alternatives and why they were rejected

- **End-of-line hint `… 1/3`**: does not affect the input start, but the hint drifts left and right as content length changes, and on a wrapped long line it lands at the end of a continuation segment, far from the line start; the user explicitly asked for the line start.
- **A separate status line (`-- 2/3 --`)**: takes an extra row and breaks the existing assertions for single-line rendering and wrapped erasure; in `A` mode the extra line is easily mistaken for assembler output.
- **Reuse the `note` role**: `note` defaults to `1;36` bright cyan, not grey; changing it would also change the colour of diagnostic notes.
- **Show only the remaining count (`+2`)**: half the information; the user cannot tell which line they are on.
- **Progress bar / percentage**: paste line counts are usually single digits, so the visual cost outweighs the benefit.

## 4. Consequences

- Positive: the queue state is visible, the user has an expectation of "how many lines are left, which line this is", and the pace of line-by-line assembly in `A` mode is graspable.
- Negative: the content start is shifted right by a fixed four columns; the hint widens when `total` crosses 10/100 (recomputed per render, protocol unchanged, but the cursor jumps one cell); the theme gains one key, and older theme files missing it fall back to the default; line end costs one extra full-line redraw (D7), which may show a slight flicker on slow terminals.
- Invariants: the buffer still contains no `\n`; paste still does not trigger submission; the `le_read_line` signature, `LeLineStatus` and `LeEvent` values, CLI options, diagnostic codes and output bytes are all unchanged.

## 5. Review triggers

- The hint width interferes with the wrap/erase protocol (if multi-line rendering is ever done, file a separate card);
- Feedback asks to move the hint to the end of the line or make it configurable;
- Paste line counts routinely exceed two digits (then consider a fixed width to avoid cursor jumps).

## 6. Basis

- ADR-0109 (queue structure, `pend_overflow`, lifecycle)
- ADR-0104 §D3 (full-line redraw, `prompt_cols` starting column)
- ADR-0103 (role key table, `ROLE_NAMES` driving parsing and printing)
- `le_render` / `layout` / `seg_end` in `src/lineedit.c` (shared starting column)
- `ROLE_NAMES` / `ROLE_DEFAULT` in `src/theme.c` (one addition takes effect both ways)

## 7. Verification strategy

- Unit tests (`tests/unit/test_lineedit.c`, reusing `render()` + `strip_sgr`):
  - paste 3 lines → the first line renders `1/3 `; after submitting `2/3 `, `3/3 `;
  - single-line paste → no hint;
  - history recall and user-typed input → no hint;
  - queue full (`LE_PEND_MAX`) → the hint stops at `N/N` and later content is merged into the current line (consistent with the TC-153 full-queue decision);
  - after `Ctrl-C` → no hint and the queue is 0;
  - the hint counts toward the column width: on the same 80-column terminal the first line holds four fewer content columns than without the hint;
  - narrow terminal (e.g. `term_cols = 12` with a long prompt): no hint is shown and rendering does not loop forever.
- Theme: `test_theme`'s `ROLE_COUNT` assertion goes 17 → 18, `theme_print` round-trips `"hint": "90"`, and a missing key falls back to the default.
- Real terminal: paste 3 lines again in Windows Terminal, confirm the grey `1/3` appears after the address, increments after submitting, and disappears after the last line is submitted; **and no sequence number remains in already-submitted history lines** (D7).

## 8. Current status

`Accepted` (2026-11-28), implementation conclusions in §9; task card TC-154 was `Confirmed` and landed. Real-terminal receipts pending: paste 3 lines each in Windows Terminal and the old conhost, confirm the grey `1/3` appears after the address, increments after submitting, and disappears after the last line is submitted.

## 9. Implementation conclusions

### 9.1 What landed

- `src/lineedit.h`: `LeState` gains `pend_total` / `pend_shown`; the header comment notes "the only role exception is `hint`".
- `src/lineedit.c`: `PASTE_LINE` and `PASTE_END` add to `pend_total` after a successful enqueue (not when full, so the denominator counts only lines really enqueued); `PASTE_END` sets `pend_shown = 1` after refilling from the queue head; `le_pending_prefill()` increments on a successful pop and clears when the queue empties; `pend_flush()` clears `pend_total` (keeping `pend_shown`, see D7); `le_render` builds `"n/total "`, adds the width to `prefix_cols` (`layout()`'s parameter is renamed from `prompt_cols` to `prefix_cols`, algorithm unchanged), and prints the leading segment with `TATUM_ROLE_HINT`.
- `src/theme.{h,c}`: `TATUM_ROLE_HINT` is appended at the end of the enum (existing role values unchanged), `ROLE_NAMES` gains `"hint"` and `ROLE_DEFAULT` gains `"90"`.
- `tests/unit/test_lineedit.c`: six new cases — counting and disappearance, no hint for a single line, no hint for typed input, no hint for history recall, counted in the column width, narrow-terminal fallback. `tests/unit/test_theme.c`: `ROLE_COUNT` 17 → 18, plus an assertion that `hint` defaults to `90`.
- `le_read_line`: the `SUBMIT` / `EOF` / `CANCEL` exits call `render_without_hint()` before the newline (or `^C` output), repainting the line without the hint (D7).

### 9.2 Deviations from the design

None. The narrow-terminal defence, counting only enqueued lines in the full-queue denominator, and leaving the hint untouched by `le_clear()` are all implemented per §2, with no extra trade-offs.

**D7 was added after the user's real-terminal test**: the first version only displayed and never erased, and the user reported "after pressing Enter, clear the preceding `1/3`" — a submitted line should not carry the hint. So the redraw at line end was added; `pend_flush()` was changed accordingly to clear only `pend_total` and keep `pend_shown` as the criterion for "the hint was showing on this line".

### 9.3 Verification

- Red phase: add the enum/fields/counters first, leaving the render as an empty stub → `7 of 242 checks failed` (the three missing-hint lines and the four wrap-shift and `rows`/`cur_row`/`cur_col` items).
- Green phase: `test_lineedit` **242 checks passed** (220 → 242); `test_theme` **162 checks passed**.
- The full CTest in both configurations and the three documentation gates are recorded in `docs/development-status.md` for that round.

