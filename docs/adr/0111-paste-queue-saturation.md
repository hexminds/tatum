---
title: Paste-queue saturation drops whole lines and says so
adr_id: ADR-0111
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0111 Paste-queue saturation drops whole lines and says so

- **Status**: Accepted (2026-11-29; supersedes ADR-0109 §2.4's "when full, fall back to dropping a space" and the last sentence of ADR-0110 §D1, "later content is merged into the current line per the TC-153 decision")
- **Date**: 2026-11-29
- **Impact scope**: `src/lineedit.{c,h}` (`pend_overflow` → `pend_dropped`, the `PASTE_END` queue-head refill, new `le_pending_take_dropped()`), `src/dbg.c` (emit a warning after `le_read_line` returns), `src/diag_codes.def` (new `DB011`), `tests/unit/test_lineedit.c`, `docs/reference/tatum-dbg.md` §9
- **Related**: ADR-0109 (paste queued by line), ADR-0110 (line-start `n/total`), BUG-030, TC-156

## 1. Background and problem

ADR-0109 capped the pending queue at 256 lines and wrote down that "once full, fall back to the old behaviour (newline drops a space), so content is not lost and lines are no longer split"; ADR-0110 D1 followed this and added "a sequence number that tops out is an honest reflection needing no extra marker". The reasoning then was that this degraded path was merely explicable and not worth a diagnostic code.

After the real-terminal close-out of TC-154 the code was reread, and the observed behaviour matches neither decision:

1. **Order inverted**. When `pend_overflow` is true, `PASTE_END` **skips the queue-head refill** (`if (!st->pend_overflow && st->pend_n > 0)`), so the tail merged by spaces stays in the buffer and becomes **the first line submitted**; the 256 lines enqueued first only surface afterwards. The assertion in `test_lineedit` said "when the queue is full, skip the queue-head refill to avoid disturbing order" — it wrote the causality backwards: skipping the refill is exactly what disturbs the order.
2. **Tail semantics scrapped**. Everything from line 257 to the end of the paste is joined by spaces into one line, which is meaningless as an assembly source statement: it is neither the original multiple lines nor anything that assembles as one line.
3. **Silent throughout**. All the user sees is "the first line suddenly became one huge blob", with no hint that the paste was truncated.

In other words, the premise "content is not lost" holds only literally: the bytes are all there, but both the order and the shape are wrong. The only defensible quality of the degraded path is being explicable, and it is precisely not explicable.

## 2. Decisions

### D1 Saturation drops the whole line instead of dropping a space

When `PASTE_LINE` finds the queue full (`pend_push()` fails), **the line just finished does not enter the buffer at all**: `buf_reset()` clears the current line and adds to `pend_dropped`. Later lines in the paste session work the same way — after saturation every line takes this branch, the buffer stays empty, and fake lines such as "A B C" glued with spaces no longer appear.

### D2 `PASTE_END` always refills from the queue head

Regardless of saturation, as long as the queue holds a line, pop the head into the buffer and set `pend_shown = 1`. This makes "first in, first submitted" a queue invariant again: the user always sees line 1, the sequence runs from `1/256` up to `256/256`, and submission order matches paste order.

When saturated the buffer is empty, so the "tail jumps to the front" problem is gone; when not saturated the behaviour is the same as ADR-0109.

### D3 The drop count is reported by the caller: `DB011`

`lineedit` does not emit diagnostics itself (it does not know which front end is running and has no sink context); it only provides `le_pending_take_dropped(st)`, which returns the number of lines dropped by this paste and clears the count. `tatum-dbg` calls it once after `le_read_line` returns `LE_LINE_OK` and emits a warning when it is greater than 0:

```
tatum-dbg: warning[DB011]: paste exceeds the 256-line queue; 44 trailing line(s) dropped
```

The level is `warning` rather than `error`: the session remains usable, the paste was merely incomplete. **`tatum-dbg` has no `-w`-style suppression entry** (its `Diag` suppression table is always empty), so this warning is always output; `warning` is chosen for semantic correctness (same as `DB010`), not to leave a door open for future suppression — adding a suppression entry would be a separate decision.

### D4 Cancel and EOF do not warn

`pend_flush()` also clears `pend_dropped`, so the `Ctrl-C` and `EOF` exits emit no warning — the user has already abandoned this content, and reporting "how many lines were lost" would be noise.

### D5 The cap stays at 256

Saturation means the paste is far beyond the usage assumption of "confirm line by line in a single-line editor" (256 lines would need 256 presses of Enter). The right response is to **truncate explicitly and say so**, not to raise the cap to 4096 and push the cliff further away: raising it only changes how likely you are to hit it, not what happens when you do, and it adds 4096 Enter presses and the corresponding memory. To really support large source batches, the right path is `tatum -f <fmt> in.asm`, already described in `tatum-dbg.md` §9.

## 3. Rejected alternatives

1. **Keep "merge with a space"** (the original wording of ADR-0109 §2.4): order inverted and tail semantics scrapped, contradicting its own claim that "content is not lost"; see §1.
2. **Drop silently** (do only D1/D2 without a warning): the user has no way to know the paste was incomplete — the same class of problem as "silent deformation", contrary to the project's "explicit over silent" stance.
3. **Raise the cap to 1024/4096**: see D5. The cap itself is not the defect; the lack of a hint is.
4. **Reject the whole batch** (clear the queue on detecting overflow, discarding the 256 lines already enqueued): the 256 lines already queued are implicated for no fault of their own; and the total is unknowable at paste start, so it can only roll back midway, which is worse for the user.
5. **Let the queue grow without bound**: pasting a 10 MB log would exhaust memory, and each line still needs an Enter to advance, so capacity buys no usability.

## 4. Compatibility and impact

- The buffer still contains no `\n`; the `le_read_line` signature, `LeLineStatus` and `LeEvent` values are unchanged; CLI options are unchanged; output bytes are unchanged (zero impact on `tatum` and obj output).
- The diagnostic-code space gains one `warning` code, `DB011`; `diag_codes.def` and the generated `diag_codes_table.h` are updated together; the code total and call-site count in the status document go up by 1.
- Behaviour before saturation (empty lines not enqueued, `n/total` hint, D7 erasure) is unchanged.
- Breaking: `LeState.pend_overflow` is removed and replaced by `pend_dropped`; both appear only inside `lineedit.c` and the unit tests, with no external semantics.

## 5. Acceptance criteria

- After saturation there is no more "space merging within a line": `paste_queue_cap_drops_rest_keeps_order` asserts that once the queue is full `PASTE_LINE` drops the whole line, the buffer is empty, and `pend_dropped` increments.
- Order invariant: under saturation `PASTE_END` refills from the queue head (= line 1), and the hint starts at `1/256`.
- `le_pending_take_dropped()` clears on read; after `Ctrl-C` / `EOF` it reads back 0.
- `DB011` appears in `diag_codes_check` and `docs/diagnostics.md`, and there is indeed one call site (`dbg_read_line` in `src/dbg.c`).
- Full Debug/Release CTest and the `test_lineedit` / `test_theme` numbers only increase.

## 6. Implementation conclusions

Landed per §2 with no substantive deviation; three points to record after implementation:

1. **Red before green**. After changing the code and leaving the old assertions, the first run reported `2 of 242 checks failed` — `got ""` / `want "y "`, and `got "x"` / `want "y "`. The first shows that a full queue no longer drops a space; the second shows that `PASTE_END` now refills from the head (`"x"` is line 1). The old assertions had nailed both consequences of BUG-030 as "expected behaviour". With the new cases: **256 checks passed** (242 → 256).
2. **The suppression wording in D3 had to be narrowed**. The draft said `warning` could be suppressed by code; after implementation the check found that `tatum-dbg`'s `parse_args` has **no** `-w` family and its `Diag` never installs a suppression table, so `DB011` is in fact always output. The level stays `warning` (meaning "the session remains usable", consistent with `DB010`), but the documentation and card were changed to "always output, no suppression entry", promising no switch that does not exist.
3. **`DB011` is emitted only from the `LE_LINE_OK` exit of `dbg_read_line`**: the `pend_flush()` on the cancel and EOF exits has already cleared the count, so "pasted 300 lines and immediately `Ctrl-C`" does not produce both `^C` and "44 lines dropped".

Verification (2026-11-29):

| Item | Result |
| --- | --- |
| `test_lineedit` | **256** items (242 → 256) |
| Full Debug / Release CTest | **283/283** each |
| `unit_tests.py` / `unit_tests_dbg.py` | **417** / **46/46** |
| Build warning count in both configurations | **0** / **0** |
| `gen_diag_codes.py --check` | 496 codes / coverage 819/819 |
| Documentation gates | 166 docs / 3400 ID references / 111 ADRs |

The saturation path still has no real-terminal receipt (it takes pasting 300 lines to trigger), so only unit tests cover it on the machine side; the rendering form of `DB011` (`tatum-dbg: warning[DB011]: ...`) is guaranteed by the existing tool-level branch of `dbg_sink`, the same as `DB001`.

