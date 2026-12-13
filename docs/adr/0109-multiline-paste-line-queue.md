---
title: Multi-line paste is queued by line instead of merged into one
adr_id: ADR-0109
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0109 Multi-line paste is queued by line instead of merged into one

- **Status**: Accepted (2026-11-28; after reviewing the draft the user chose "Accept + Confirm and start"; implementation conclusion in §9)
- **Date**: 2026-11-28
- **Scope**: `src/lineedit.{c,h}` (key model, editor core, read-line entry), `tests/unit/test_lineedit.c`, `docs/reference/tatum-dbg.md` §9, the paste-newline clause of ADR-0104 D4
- **Related**: ADR-0104 (raw line editor, D2 key model / D4 bracketed paste), ADR-0108 (Windows VT byte stream, letting Windows receive bracket markers too), TC-152

## 1. Background and problem

After TC-152, both Windows and POSIX receive `ESC[200~` / `ESC[201~`, and newlines inside a paste are no longer mistaken for Enter. But for "how to handle newlines after receiving the markers", ADR-0104 D4 only said "insert as ordinary characters", which in implementation landed in `insert_cp()`:

```c
/* src/lineedit.c:300 */
if (cp < 0x20 || cp == 0x7F) {
    cp = ' ';
}
```

That is, pasting three lines into A mode yields one line `mov ax, 1 mov bx, 2 add ax, bx`—neither what the user pasted nor a valid statement (in tatum, multiple statements on one line are separated by `;`, see the A-mode description in `docs/reference/tatum-dbg.md`). ADR-0104's "two other implementation choices" section itself notes this falls under "D4 did not spell it out": it was a convenient default under a single-line buffer, not a weighed user policy.

The essence of the problem: two constraints that are **both right** crossed—"paste must not trigger submission" (safety) and "the buffer must not contain `\n`" (single-line rendering contract). The implementation of the time satisfied both at the cost of a third property that should not have been sacrificed: **content fidelity**. Fidelity does not conflict with the first two: line splitting can exist only in the "pending submission queue" and need not enter the buffer.

## 2. Decisions

Treat newlines inside a paste as **line boundaries** and split into multiple lines; the first line goes into the buffer and the rest into a session-local FIFO queue, one line submitted per Enter, with the next automatically filled in on the next read-line.

1. **Two new key events** (`src/lineedit.h`):
   - `LE_KEY_PASTE_LINE`: `\r` or `\n` in paste mode. Paired sequences such as `\r\n`/`\n\r` merge into one boundary (producing no blank line).
   - `LE_KEY_PASTE_END`: `ESC[201~`. Previously this sequence only flipped `g_paste` and produced no key; now it produces a key so the editor core knows "this paste has ended". Other key semantics are unchanged; in paste mode ESC still goes to `esc_feed()` first (preventing pasted content from forging control sequences), and DEL is still discarded.
2. **Editor core** (`le_apply`):
   - `LE_KEY_PASTE_LINE`: push the whole current buffer to the tail of the queue, clear the buffer and reset the cursor to zero.
   - `LE_KEY_PASTE_END`: if the queue is non-empty, first push the current buffer (the paste's last segment) to the tail, then pop the head back into the buffer. So when the paste ends, the buffer shows the **first line**, with the rest pending in original order.
   - `LE_EVENT_SUBMIT` is unchanged (it submits the buffer).
   - `LE_EVENT_CANCEL` / `LE_EVENT_EOF`: clear the queue (remaining lines are discarded, the same semantics as Ctrl-C discarding the current line).
3. **Read-line entry** (`le_read_line`): before entering the loop, if the buffer is empty and the queue is non-empty, take the head into the buffer (whole-line replacement, cursor at end, the same visual as history recall). So after a paste, pressing Enter → submits the first line → the main loop reads a line again → the second line is already in place.
4. **Queue bounds**: cap at 256 lines (`LE_PEND_MAX`), and each line is still limited by `LeState.cap`. Paste newlines after the queue is full fall back to the old behavior (become spaces), **without dropping content or adding diagnostic codes**—256 lines far exceeds normal paste volume for a single-line editor, and the degraded path only needs to be explainable.
5. **What does not change**: the buffer still contains no `\n`, `le_render`'s single-line wrapping and erase protocol, `LeState`'s column-width/line-count model, and the signatures of `le_read_line` and `LeLineStatus` are all unchanged; paste still **does not trigger submission** (D4's safety property is preserved); command mode and A mode behave the same.

## 3. Alternatives and rejection reasons

| Option | Rejection reason |
| --- | --- |
| Keep the status quo (newlines become spaces) | Content distortion: A mode receives invalid statements, and users are slower fixing them than retyping; ADR-0104 already admitted "D4 did not spell it out", so this is an undecided default, not a decision |
| Newline becomes `;` | Semantically correct only in A mode: `;` is not a separator in command mode; and `//` line comments would swallow all following continuation lines. Still a mode special case, not a rule |
| Multi-line buffer + multi-line redraw (bash-style) | Requires redoing wrapping, cursor positioning, erasing and the history row/column model, affecting all existing 170 rendering assertions; this problem's pain point is "content is altered", which the queue already solves, so the regression surface is not worth it. Kept as a §5 revisit trigger |
| Auto-submit line by line after paste (before BUG-028) | Paste can trigger execution: copying text with newlines from a web page can let `q`/`w`/`o` run away. Violates D4's safety property and reopens a hole that was fixed |
| Drop newlines without inserting spaces | `mov ax,1mov bx,2` glues directly together, worse than inserting spaces |

## 4. Consequences

**Positive**

- Pasted content is preserved: three lines in, three lines out, one instruction per line in A mode, matching the actual use of "paste a block of assembly and assemble it statement by statement".
- The safety property is unchanged: every line requires the user to press Enter before submission.
- Command mode benefits too (paste a sequence of commands and confirm one by one).
- No new CLI options, config keys, diagnostic codes or runtime dependencies; the single-line rendering contract is unchanged.

**Negative**

- A 3-line paste needs 3 Enter presses. That is the cost of "submit to execute", traded for controllability; but it is indeed more keystrokes than "one Enter runs everything", and must be spelled out in the reference manual.
- The queue is hidden state: users cannot see how many lines remain pending and can only discard the rest with Ctrl-C. This version adds no visual marker (same visual as history recall); if real use proves confusing, revisit per §5.
- Pasting again while the queue is non-empty appends new lines to the tail of the existing pending lines by FIFO, not in visual order—a rare path, explainable but not "smart".
- The native fallback path has no bracket markers and still submits line by line, gaining nothing; **measurement correction (2026-11-28T23:22)**: old conhost takes the VT path and a 3-line paste is queued by line, so the fallback path has no triggerable terminal on this machine.

## 5. Revisit triggers

Re-evaluate this decision when any of the following holds:

- Users request "edit the whole block and submit once" (i.e., a multi-line buffer); reopen an ADR with the bash-style option then;
- The 256-line cap is hit more than 2 times in real use (indicating paste volume exceeds this assumption);
- "Cannot see how many lines remain" is reported as confusing more than 2 times, requiring a visual marker or skip-line editing;
- `LeKey` / `LeEvent` / the redraw protocol are replaced by later changes.

## 6. References

- `src/lineedit.c:300` (`insert_cp()` turns control characters into spaces), `src/lineedit.c:856` (paste mode returns per character), `src/lineedit.c:816` (`ESC[201~` only flips state, producing no key).
- `docs/adr/0104-dbg-raw-mode-line-editor.md` §D4 (bracketed paste), §"two other implementation choices" (newlines becoming spaces falls under "D4 did not spell it out").
- `docs/adr/0108-windows-vt-input-bracketed-paste.md` §9.1 (both platforms share the byte parser, so this decision only changes one parsing point).
- `docs/reference/tatum-dbg.md` §9 (the explanation of `;` separating statements in A mode).

## 7. Verification strategy

- Unit tests (`tests/unit/test_lineedit.c`):
  - Byte stream: `ESC[200~a\r\nb\r\nc ESC[201~` → `a` / `PASTE_LINE` / `b` / `PASTE_LINE` / `c` / `PASTE_END` (CRLF produces only one boundary); a `\r` after `ESC[201~` restores `LE_KEY_ENTER`.
  - Synthetic keys: after `le_apply` finishes the paste, assert the buffer is the first line and the queue length is 2; `le_pending_prefill()` yields lines in the correct order; `CANCEL`/`EOF` clear the queue; after the queue fills, newlines fall back to spaces (`' '` appears in the buffer and the queue length stops at 256).
  - The existing 170 rendering/editing assertions must be byte-for-byte unchanged.
- Overall: full Debug/Release CTest + the three documentation gates (`check_docs` / `gen_test_docs --check` / `doc_version --check`).
- Real terminal (user confirmation): paste 3 lines each in Windows Terminal and POSIX xterm, confirming all three lines are present and each enters A mode as-is after one Enter (both Windows Terminal and old conhost have confirmed).

## 8. Current status

`Accepted` (2026-11-28); implementation conclusion in §9; task card TC-153 is `Confirmed` and landed. Real-terminal confirmation: **the 3-line paste in Windows Terminal has passed** (2026-11-28T23:17, first line into the buffer, three `Enter` presses assembling each line as-is); POSIX xterm is still pending, and the interactive change is not claimed to work on all terminals until the xterm confirmation arrives.

## 9. Implementation conclusion

### 9.1 What landed

- `src/lineedit.h`: `LeKeyKind` gains `LE_KEY_PASTE_LINE` / `LE_KEY_PASTE_END`; `LeState` gains `pend` (one `malloc` copy per line), `pend_n`, `pend_cap`, `pend_overflow`; adds `LE_PEND_MAX` (256) and two declarations, `le_pending_prefill()` / `le_pending_count()`.
- `src/lineedit.c`: four static helpers `pend_push` / `pend_pop` / `pend_flush` / `buf_reset`; `le_apply` gains the `LE_KEY_PASTE_LINE` / `LE_KEY_PASTE_END` branches and clears the queue at the `Ctrl-C` / `Ctrl-D` (empty line) / `LE_KEY_EOF` exits; `le_free` frees the queue; `le_read_line` calls `le_pending_prefill()` on entry and also clears the queue on read failure and EOF paths. The parser gains `g_paste_nl` (CRLF/LFCR pairing), `ESC[201~` now produces `LE_KEY_PASTE_END`, and the pairing flag is reset when an ESC starts, preventing a following LF from being swallowed when an ESC is embedded in a paste.
- `le_clear()` does **not** touch the queue: it clears "the current line", while the queue belongs to "lines not yet reached for editing", with a different lifetime.
- Tests: `stream_bracketed_paste_keeps_lines` expectations change to line boundaries + `PASTE_END`; new `stream_paste_line_boundaries` (`\r\n` / `\n\r` merge, `\r\r` counts as two), `paste_queue_and_prefill`, `paste_drops_blank_lines`, `paste_queue_cap_falls_back_to_space`, `cancel_and_eof_flush_queue`.

### 9.2 Deviations from the design (two, both recorded in the card)

1. **Blank lines are not queued** (§2.2 did not say): when the buffer is empty, a line boundary is not pushed to the queue. Reason: in A mode "an empty submission" means exiting assembly, and a blank line contained in a paste becoming a submission would drop out of A mode halfway through pasting assembly with blank lines—far worse than losing one blank line.
2. **Queue-full handling is more conservative than §2.4**: when `pend_push` fails, `pend_overflow` is set and **all subsequent** newlines in this paste become spaces (no more repeated splitting attempts), and `LE_KEY_PASTE_END` also skips "head refill", leaving the current line in the buffer. This way the order is not scrambled and no content is lost; the cost is that the latter part of the overflowed segment becomes space-merged again.

### 9.3 Verification

- Red phase: the new cases against an empty implementation report `34 of 220 checks failed` (the buffer is filled to the cap by pasted content and the queue length is always 0).
- Green phase: `test_lineedit` **220 checks passed** (170 → 220); the full Debug/Release CTest each 283/283; the three documentation gates all green.
- Real terminal: Windows Terminal has confirmed (2026-11-28T23:17 "works normally": 3-line paste → three Enters, each line entering A mode as-is); xterm awaits an environment, and the two boundaries "paste containing a blank line" and "Ctrl-C discarding remaining lines" have not been confirmed separately.
