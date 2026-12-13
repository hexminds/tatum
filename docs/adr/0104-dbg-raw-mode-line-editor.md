---
title: tatum-dbg's raw-mode line editor and live syntax highlighting
adr_id: ADR-0104
version: 0.8
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0104 tatum-dbg's raw-mode line editor and live syntax highlighting

- **Status**: Accepted (2026-11-27; the user confirmed four scope items: Windows + POSIX, full line editing, highlighting in both command mode and A mode, and landing ADR-0103 before this card)
- **Date**: 2026-11-27
- **Scope**: `src/lineedit.{c,h}` (new); `src/dbg.c`, `src/CMakeLists.txt`; the new C unit test `tests/unit/test_lineedit.c`; `tests/unit_tests_dbg.py`, `tests/test-cases.cmake`; `docs/reference/tatum-dbg.md`, `docs/guide-user-manual.md` chapter 2, `docs/operations.md` §3, `README.md`; status and log
- **Related**: ADR-0103 (colors and role table; this card reuses its `theme_text` classifier and **supersedes ADR-0103 D7 "no live input highlighting"**), ADR-0052 D1/D6 (separate binaries, prompt only on a TTY), INV-05 (zero third-party runtime dependencies), `docs/security-privacy.md` §5 (T-07 terminal injection), task card `.ai/task-cards/TC-143-dbg-live-highlight.md`

## 1. Background and problem

ADR-0103 colors only what "the program prints itself": prompt, command table, A-mode echo, dump, disassembly and diagnostics. When the user types assembly statements line by line in A mode, **the half line being typed** has no color—the terminal's line discipline handles echo and the program receives no bytes until Enter, so the program has no opportunity to insert SGR into uncommitted text.

The user explicitly asked for "colors as you type". The only feasible path is to turn off the line discipline's `ICANON`/`ECHO` (on Windows, disable `ENABLE_LINE_INPUT`/`ENABLE_ECHO_INPUT`), have the program read character by character, maintain the cursor and display itself, and reprint the whole line. That amounts to implementing a line editor inside the project.

## 2. Decisions

### D1 Scope: `tatum-dbg` only, both platforms, two input paths

- Only the interactive frontend changes. `tatum` batch mode has no interactive input and is not involved in this card.
- Both Windows and POSIX are supported: Windows uses `ReadConsoleInputW` `KEY_EVENT`, POSIX uses `termios` raw + `read(2)` with escape-sequence parsing.
- Lines that need live highlighting: command-mode input lines, assembly source lines in A mode, and argument lines for `O`/`B`/`W` (the same read path as command mode).
- **Degradation must be lossless**: `stdin` is not a terminal, `stdout` is not a terminal, `--color=never`, color detection is off, raw mode fails to enable—if any condition holds, the whole thing falls back to the existing `fgets()` line mode with byte-for-byte identical output. Live highlighting is a **display enhancement**, not a change to the input contract: the pipe path never emits `ESC` or any redraw sequence.

### D2 Key model: the platform layer produces only "key events"; the editor core never touches the terminal

The platform layer normalizes input into `LeKey`:

```c
typedef enum {
    LE_KEY_NONE = 0, LE_KEY_CHAR,      /* codepoint holds a UTF-32 code point */
    LE_KEY_ENTER, LE_KEY_TAB, LE_KEY_BACKSPACE, LE_KEY_DELETE,
    LE_KEY_LEFT, LE_KEY_RIGHT, LE_KEY_HOME, LE_KEY_END,
    LE_KEY_UP, LE_KEY_DOWN,            /* history */
    LE_KEY_CTRL_A, LE_KEY_CTRL_B, LE_KEY_CTRL_D, LE_KEY_CTRL_E,
    LE_KEY_CTRL_K, LE_KEY_CTRL_L, LE_KEY_CTRL_U, LE_KEY_CTRL_W,
    LE_KEY_CTRL_C, LE_KEY_EOF, LE_KEY_UNKNOWN
} LeKeyKind;
```

- Windows: `ReadConsoleInputW` reads `KEY_EVENT`, `UnicodeChar` gives the code point; `wVirtualKeyCode` identifies arrows/Home/End/Delete; `dwControlKeyState` identifies Ctrl combinations. **Not `_getch()`**: it cannot obtain IME composition results and does not distinguish Ctrl combinations.
- POSIX: a `cfmakeraw`-equivalent setup (disable `ICANON`/`ECHO`/`ISIG`/`IXON`, `VMIN=1`, `VTIME=0`), with its own parsing of sequences such as `ESC [ C`; with `ISIG` off, Ctrl-C must be mapped to `LE_KEY_CTRL_C` ourselves, and the upper layer decides to "discard the current line".
- The editor core (`le_apply`) accepts only `LeKey` and does not `#include` any platform header; `windows.h` and `termios.h` appear only in `lineedit.c`'s implementation branches and in no `.h` (the same constraint as ADR-0103).

### D3 Redraw: erase and reprint the whole line, no incremental tracking

Redraw the whole line after every key event, with no "change only one character" incremental optimization:

1. Return the cursor to the start of this render: `\r` for a single line; `ESC[<n>A` to the first line for multiple lines.
2. Erase each line to the end with `ESC[K` (`ESC[2K` flickers the cursor on some conhost versions, so use `ESC[K`).
3. Reprint the prompt (`prompt` role, including SGR) and the highlighted buffer.
4. Move the cursor back to the column of the logical insertion point with `ESC[<n>D`.

Column-width computation must match the terminal:

- SGR sequences are zero-width (the renderer generates them itself and does not parse `ESC` in user input).
- The buffer is UTF-8; decode code point by code point and accumulate display width, counting East Asian wide characters (`W`/`F`) as 2 columns and combining characters as 0.
- Terminal width comes from `GetConsoleScreenBufferInfo` (Windows) or `ioctl(TIOCGWINSZ)` (POSIX); when unavailable, assume 80 columns conservatively.
- Line wrapping is computed by us from the width, not relying on the terminal's soft wrap—otherwise the number of lines in a multi-line redraw cannot be determined.

### D4 UTF-8, wide characters, IME and bracketed paste

The user chose the "full" tier, so all four are required:

- **UTF-8**: the buffer is always valid UTF-8; `LE_KEY_CHAR` is a code point and is encoded as UTF-8 when written back. Deletion and left movement operate on **code point boundaries**, not bytes, so multi-byte characters are never split in half.
- **Wide characters**: a built-in table of East Asian Wide/Fullwidth code point ranges (about 40 ranges covering CJK, kana, Hangul, fullwidth punctuation and the main emoji ranges), used for column width and wrapping. No ICU, no `wcwidth` (absent on Windows, and tables differ across platforms).
- **IME**: on Windows, `ReadConsoleInputW` naturally yields composed characters; the candidate window during composition is conhost's responsibility and we do not interfere. POSIX has no IME protocol, so input is handled as a UTF-8 byte stream.
- **Bracketed paste**: enable `ESC[?2004h`; after receiving `ESC[200~`, enter paste mode, where `\n`/`\r` in pasted content are inserted as ordinary characters rather than "submitted"; `ESC[201~` exits paste mode. If enabling fails on exit (old terminals), there are simply no bracket markers and characters are inserted one by one—the worst case is that a multi-line paste submits line by line, matching today's `fgets` behavior, so there is no regression.

### D5 History: a command ring buffer within this session

- `↑`/`↓` scroll up and down in separate histories for **command mode** and **A mode**, capped at 100 entries; blank lines are not recorded, and duplicate lines are merged (matching the DOS DEBUG feel).
- History lives only in memory, never on disk: writing a file would leak the source paths the user typed to disk and has nothing to do with INV-06's locatable coordinates.
- When a history entry is shown, editing starts at the end of the line; pressing `↓` past the last entry returns to the "current new input" draft (the draft is saved before browsing history).

### D6 Testability: separate the editor core from the terminal

`tests/unit_tests_dbg.py` is entirely pipe-driven, has no TTY and cannot synthesize key events, so black-box testing **cannot** be the only coverage. Therefore:

- `lineedit.h` exposes the pure core: `le_init` / `le_apply` / `le_render`. `le_render` writes "the complete byte stream needed for a redraw" into `SBuf`, including SGR and cursor sequences.
- The platform layer only "reads one key" and "writes a byte span". The C unit test `test_lineedit` drives `le_apply` + `le_render` with synthetic key events and asserts the buffer, cursor position and rendered byte stream (including wide-character wrapping, history paging, and Ctrl-K/U/W boundaries).
- The black-box side (`unit_tests_dbg.py`) asserts only two things: in pipe mode there is **no** `ESC` at all (correct degradation), and with `--color=always` the A-mode echo after submission has the exact SGR (reusing TC-142's switch).

### D7 Relationship to ADR-0103: reuse the classifier, do not copy the role table

- Live highlighting calls exactly ADR-0103's `theme_text(out, theme, enabled,
  TATUM_TEXT_SOURCE, line)`; the role table, defaults, theme file and `--color`/
  `--theme`/`--no-theme`/`--show-colors` are all reused, and this card adds **no** config keys or CLI options.
- Therefore ADR-0103 must land first: the classifier in `theme.c` is this card's only coloring entry point.
- This card supersedes the conclusion of ADR-0103 D7 (originally "no live input highlighting"); D7 keeps its original text with a pointer to this ADR.

### D8 Failure and exit semantics

- Raw mode fails to enable, key reading fails, terminal width is unavailable: **no error is reported**; silently fall back to line mode or assume 80 columns. Users do not need to know terminal implementation details.
- No new diagnostic codes: `DB001` (line too long) changes on the raw path to "refuse further insertion and beep when the input buffer is full", but is still reported under the same code on submission; `DB007`/`DB008` are unchanged.
- `Ctrl-C`: discard the current line, print `^C` and give a new prompt, **without exiting the process** (matching interactive-shell habit); `Ctrl-D` on an empty line ends the session (equivalent to EOF).
- The terminal's original state must be restored on exit (`atexit` or an explicit `le_restore`): an unrestored raw mode would leave the user's next shell without echo, the most severe failure mode of this card, so the restore path must cover normal exit, `Ctrl-D` and read errors.

## 3. Alternatives and rejection reasons

- **Command mode only, no A mode** (rejected by the user): A mode is the main input surface; doing it half-way is as good as not doing it.
- **Use `_getch()`/`conio.h` to simplify Windows input**: it cannot obtain IME results or Ctrl combination state, and mixing `conio` with VT output degrades arrow keys into two characters.
- **Windows only, POSIX keeps line mode** (rejected by the user, who chose both platforms).
- **Reprint the whole screen on every key press**: scrollback is lost, and flicker is obvious in long sessions.
- **Maintain an incremental "what is already on screen" model**: it would have to track every character's column width and wrapping, a state machine far more complex than whole-line redraw for the benefit of writing a few dozen fewer bytes.
- **Introduce readline / linenoise / ncurses**: violates INV-05; linenoise only handles single-line ASCII and cannot solve wide characters or IME either.
- **Put live highlighting into `tatum` batch mode**: batch mode has no interactive input, so there is no object.
- **Persist history to disk / support multi-line editing**: beyond the positioning of the interactive assembly frontend (ADR-0052).

## 4. Consequences

- Under a TTY, `tatum-dbg`'s input experience approaches a modern shell: arrow keys, Home/End, Ctrl-A/E/K/U/W, `↑` history, and colors as you type.
- The pipe and redirection paths are unchanged: all existing 489 black-box cases still run through pipes and never enter the raw path by default.
- About 700 lines of new platform-dependent code are introduced, with one input layer each for Windows and POSIX; CI covers only the pure core and pipe degradation, and real-terminal behavior relies on manual verification (the same evidence-tier criterion as ADR-0103).
- Terminal state restoration becomes a new failure mode and must explicitly cover the three exit paths.

## 5. Revisit triggers

- Multi-line editing / syntax completion / vi key bindings are needed: this card's "single line + whole-line redraw" model is no longer enough; open another card.
- IME semantics beyond Windows (a POSIX composition protocol) are needed: new terminal-capability detection is required; open another card.
- `src/lineedit.c` exceeds 1200 lines, or a third platform branch appears: consider splitting the platform layer into `lineedit_win.c` / `lineedit_posix.c`.

## 6. References

- Terminal line discipline and echo semantics: POSIX `termios(3)`; Windows `SetConsoleMode` / `ReadConsoleInputW` documentation.
- Bracketed paste: `ESC[?2004h` / `ESC[200~` / `ESC[201~` (xterm control sequences, supported by both Windows Terminal and conhost).
- Wide-character column width: the Unicode EastAsianWidth property (`W`/`F` count as 2 columns).
- In-project constraints: INV-05, ADR-0052 D1/D6, ADR-0103 D3/D6, T-07.

## 7. Implementation conclusion (2026-11-27)

Per this ADR, `src/lineedit.{c,h}` landed (core + two platform branches + width table + ESC matcher, about 1000 lines), along with `tests/unit/test_lineedit.c` (96 items) and the wiring in `dbg.c`. There are four deviations, none of them a semantic reduction:

1. **`le_render` writes to `FILE*` instead of `SBuf`** (D6 originally required `SBuf`). Reason: the only coloring entry point, `theme_text()`, is a `FILE*` interface (an ADR-0103 D5 decision); switching to `SBuf` would mean either duplicating the SGR emission logic in `lineedit.c` or changing `theme.c`—and the latter is outside this card's whitelist. `FILE*` also has a practical benefit: a redraw must `fflush` immediately anyway to be visible. The unit test reads back through `tmpfile()`, and the asserted byte stream matches a real terminal.
2. **Cursor repositioning uses "`\r` + `ESC[<n>C`"**, not D3 item 4's "`ESC[<n>D` left from the end of line". Moving right from column 0 is idempotent: regardless of where the cursor stopped after the previous render, the result is the same position; moving left would require an accurate "end-of-line column", and when the line is full the terminal is in a pending-wrap state where that value is unreliable.
3. **Continuation segments after wrapping are rendered as plain text** (not reclassified). `theme_text()` is a stateless single-line classifier; calling it again on a continuation would color a long comment's tail as code and a string's tail as a label; keeping it plain is more acceptable than coloring it wrongly. The cost is that source lines wider than one screen lose color from the second segment on.
4. **On Windows, `Ctrl-Z` also acts as EOF** (D8 mentioned only `Ctrl-D`): Windows has no `Ctrl-D` habit, and `cmd.exe` uses `Ctrl-Z` for end of input. No new option is added, and the POSIX side still uses `Ctrl-D`.

Two other implementation choices (not deviations, but D4 did not spell them out):

- Pasted newlines/tabs/control characters are all **inserted as spaces**: a single-line editor has nowhere else to put them, and submitting line by line would split one paste into multiple statements. **(Revised 2026-11-28)**: the "newline" item has been superseded by ADR-0109—newlines inside a paste become line boundaries, queued and submitted line by line; tabs and control characters still become spaces. The original text is kept for history, and implementation follows ADR-0109.
- Windows detects bracketed-paste markers by "the literal `ESC[200~` appearing in the key stream", sharing the same matcher as POSIX. When the terminal sends no markers (old conhost), it degrades to line-by-line submission, exactly the worst case D4 describes.

**One of §5's revisit triggers has been hit**: `src/lineedit.c` landed at 1228 lines, above the 1200-line threshold. The decision is **not to split for now**—the platform layer is already concentrated in two mutually exclusive `#if` branches at the end of the file (Windows about 250 lines, POSIX about 220 lines), and splitting into two files would add two translation units to `tatum_core` and prevent side-by-side comparison of the two implementations; the benefit of splitting is readability, the cost is that cross-platform changes must locate corresponding positions in two files. The trigger is kept and will be evaluated the next time the platform layer changes (and if a third terminal is then added, splitting becomes mandatory).

**Verification**: `test_lineedit` pins the redraw protocol and editing semantics with 96 items; `unit_tests_dbg.py` has 45 cases (two new: no redraw sequence at all under a pipe, and `0x03` being an ordinary byte in a pipe); Debug/Release CTest each 282/282; `unit_tests.py` unchanged at 414 (this card does not touch `tatum`). **Manual verification on real terminals (Windows Terminal / conhost / xterm) was not done**—this session had only a pipe environment, so that item remains unchecked in the task card's acceptance list.
