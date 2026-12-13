---
title: Terminal colors and configurable themes for tatum and tatum-dbg
adr_id: ADR-0103
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0103 Terminal colors and configurable themes for tatum and tatum-dbg

- **Status**: Accepted (2026-11-27; the user confirmed four scope items: a standalone theme file, default `auto`, 17 roles, and colored batch output in `tatum`)
- **Date**: 2026-11-27
- **Scope**: `src/theme.{c,h}` (new); `src/dbg.c`, `src/cli.c`, `src/diag.{c,h}`, `src/disasm_cmd.{c,h}`, `src/lang_disasm.{c,h}`, `src/lang_asm.{c,h}`, `src/CMakeLists.txt`, `src/diag_codes.def`; the new config-file contract `tatum-theme.jsonc`; 4 new CLI options each for `tatum` and `tatum-dbg`; `docs/reference/tatum-dbg.md`, `docs/keywords.md` §7, `docs/guide-user-manual.md` chapter 2, `docs/operations.md` §3, `docs/diagnostics.md`, `README.md`; `tests/`
- **Related**: ADR-0052 D1/D6 (separate binaries and prompt detection), ADR-0053 D8 (`U` and `--disasm` share rendering), ADR-0066 (disassembly throughput baseline), INV-05 (zero third-party runtime dependencies), INV-07 (CLI contract), `docs/security-privacy.md` §5 (T-07 terminal injection), task card `.ai/task-cards/TC-142-dbg-color-theme.md`

## 1. Background and problem

`tatum-dbg` is an interactive tool for probing encodings line by line, and `tatum`'s diagnostics and `--disasm` are also the output most watched during comparison. Today both are plain text: mnemonics, registers, immediates, labels, comments and diagnostic levels have no visual distinction, so locating things in long sessions is costly.

The requirement is "provide colored text in supported environments, color commands, registers, immediates, keywords and so on, and allow the scheme to be customized via a config file". It also raises four questions that must be answered:

1. **Capability detection**: Windows conhost, Windows Terminal, Linux/macOS terminals, pipes and redirections have different support surfaces; color must not pollute logs or downstream tools.
2. **Scope**: should color be added only to `tatum-dbg`, or to batch mode as well; which output counts as "for humans" and which as "for machines".
3. **Config ownership**: `tatum.jsonc` is `tatum`'s public config contract (flat keys, `--show-config` output); where should theme config live so the existing contract is not widened.
4. **Relationship to the existing architecture**: `U` and `--disasm` must share a layout (ADR-0053 D8), and `--disasm` has a measured throughput baseline (ADR-0066); coloring must not start a second rendering path.

## 2. Decisions

### D1 Scope: both binaries get color, but only on "human-read" output

- `tatum-dbg`: prompt, the `?` command table, `A` echo, `D` dump, `U` disassembly, `O/B/W` echo, diagnostics.
- `tatum`: **diagnostics** (stderr) and **`--disasm` lines** (stdout).
- **No color on data-type output**: `-o` artifacts, `-l` listings (including `-l -`), `-E` expansion text, `--emit-asm`, `--dump-tokens`, `-M` dependencies and `--show-config` are always plain text. These outputs are consumed by downstream tools or files, and SGR is pollution.
- `tatum --help` stays plain text: writing a parser for help text just for coloring is not worth the benefit.

### D2 A standalone theme file shared by both binaries

- Default path `./tatum-theme.jsonc`, **independent of** `tatum.jsonc`.
- `--theme <file>` selects it, `--no-theme` skips it; the two are mutually exclusive (reuse `CL006`).
- `--config` is not used: `tatum`'s `--config` already belongs to `tatum.jsonc`, and `tatum-dbg` also uses `--theme` so the two binaries stay consistent.
- The theme file is flat JSONC, following the `tatum.jsonc` rules: `//`, `/* */`, trailing commas, an optional UTF-8 BOM, and no `\u` escapes. Top-level keys are only `color` and the 17 role names; roles that are absent use built-in defaults.

What was rejected is "reuse `tatum.jsonc`": that would add theme keys to `tatum`'s public schema and the `--show-config` golden, and a bad theme would make batch runs fail at startup; the theme is a presentation config shared by two binaries, and a standalone file is the smaller contract surface.

### D3 Default `auto`, decided per stream

Both binaries gain `--color <auto|always|never>` (default `auto`) and `--show-colors`. Precedence:

```text
--color explicit value > theme file "color" > NO_COLOR (non-empty disables)
             > CLICOLOR_FORCE (non-empty and != "0" forces on)
             > TERM=dumb > isatty + VT capability
```

- `auto`: decided **separately** for stdout and stderr; pipes, redirections, `NO_COLOR`, `TERM=dumb` and Windows consoles without VT all disable color.
- `always`: emits SGR even when not a TTY (for tests/redirection); if the stream is a Windows console but enabling VT fails, fall back to monochrome and report `DB010` (dbg) / `CL024` (tatum).
- `never`: no SGR and no attempt to enable VT.
- On Windows, `SetConsoleMode` adds `ENABLE_VIRTUAL_TERMINAL_PROCESSING`; `windows.h` is included only locally inside `theme.c`'s `.c` file, never in any header.
- When off, output is byte-for-byte identical to today; existing goldens and pipe tests are unaffected.

### D4 17 fixed roles, SGR parameters overridden by the theme

Roles are a fixed enum, and the name is the config key: `prompt`, `address`, `bytes`, `ascii`, `mnemonic`, `register`, `immediate`, `keyword`, `label`, `string`, `comment`, `punct`, `command`, `error`, `warning`, `note`, `code`. (ADR-0110 appends an 18th, `hint`—the `1/3` prefix on queued paste lines, default `90`; it is appended at the end of the enum, so existing roles' numeric values and already-written theme files are unaffected.) The defaults are dominated by bold, cyan, magenta, green and gray (readable on dark and light backgrounds); addresses and bytes default to low interference, and `bytes`/`punct` are uncolored by default.

A theme value is an SGR parameter string (such as `1;32`, `38;5;214`), accepting only `[0-9;]`, length 1–31, no leading or trailing `;`, and no `;;`; an empty string means that role is uncolored. Any other character (especially `ESC`) is rejected, preventing config-injected control characters (the same class of risk as T-07).

### D5 A shared rendering module; the batch fast path is untouched

- Add `src/theme.{c,h}` to `tatum_core`: the role table/defaults, flat JSONC parsing, SGR output, the display-level text classifier, color modes and VT detection.
- `tatum`: `diag.c` extracts the four format branches of `default_sink` into `diag_render_default()`; `cli.c` injects a styled sink through the existing `TatumOptions.diag_sink`, and the default sink uses the same function with an empty theme. **The diagnostic format exists in only this one place**, and the bytes of `--color=never` are pinned by existing goldens. `include/tatum/tatum.h` is unchanged.
- `tatum-dbg`: `dbg.c` wraps only the output layer, and `Dbg` holds the theme and the two streams' switches.
- `U` / `--disasm`: a new `lang_disasm_format_row()` splits a line into four pieces—"address / bytes / text / `; rip-rel`"; `print_row` keeps the original fast implementation. With color off (including all pipes and benchmarks) it still goes through `print_row` with no extra allocation; only with color on does it use the four-piece rendering. The concatenated results of the two are pinned by a consistency test (including long `db` lines and rip-rel lines).

### D6 A display-level classifier that does not call the real lexer

The classifier handles only a single line of text (source echo or `ins->text`), writes directly to the stream, builds no AST and reports no diagnostics. It recognizes comments/strings/numbers/identifiers/punctuation; identifiers are classified as "followed by `:` and not a register → label; `lang_is_register()` → register; `lang_is_mnemonic()` at statement start → mnemonic; display keyword table → keyword; otherwise → label". Register and mnemonic detection reuse the read-only interfaces of `REGS` and `insns.dat`, with no second name table.

What was rejected is "rescan with the real lexer": half lines/invalid lines would duplicate diagnostics, change diagnostic counts, and couple presentation logic to the semantic layer. A misclassification affects only color, not bytes.

### D7 No live input highlighting (**superseded by ADR-0104**)

The terminal echoes typed characters directly, so the program cannot see the half line being typed. Doing this would require implementing line editing ourselves in raw mode (backspace, arrow keys, Ctrl-C, UTF-8, paste, pipes), which is disproportionate to the benefit. "Command coloring" in this decision means only the prompt, the `?` command table, `O/B/W` echo and diagnostics; the documentation must state this limitation.

> **Added 2026-11-27**: the user asked for "colors as you type", so the conclusion of this item is superseded by **ADR-0104** (`tatum-dbg`'s raw-mode line editor). The rest of ADR-0103 (role table, classifier, theme file, the `--color` family) is unchanged; ADR-0104's live highlighting directly reuses `theme_text()` from D6 of this ADR, adding no roles or config keys. The paragraph above is kept as the decision record of the time.

### D8 New diagnostic codes

- `DB009` (error): `tatum-dbg` cannot open the theme file or its content is invalid;
- `DB010` (warning): `tatum-dbg` requested color but terminal VT is unavailable, so it fell back to monochrome;
- `CL024` (warning): the same for `tatum`.
- `tatum`'s theme-file errors reuse `CL012` (cannot open)/`CL013` (invalid content), consistent with `tatum.jsonc`'s error paths.

## 3. Alternatives and rejection reasons

| Option | Rejection reason |
| --- | --- |
| Reuse `tatum.jsonc` to carry the theme | Widens `tatum`'s public schema and `--show-config` golden; a bad theme would also break batch runs |
| A separate theme file/parser per binary | Themes and defaults would inevitably drift, and users would maintain two copies |
| Always-on ANSI | Redirections/CI logs carry control characters; `NO_COLOR` users cannot turn it off |
| Introduce a third-party coloring or line-editing library | Violates INV-05 (zero third-party runtime dependencies) |
| Rescan source lines with the real lexer for coloring | Half lines/invalid lines would report duplicate diagnostics and change diagnostic counts |
| Let `U`/`--disasm` build their own layouts at the call sites | Violates ADR-0053 D8; column widths would drift between the two |
| Color `-E`/`-l`/`--emit-asm` | Pollutes downstream tools and files; data output must remain pipeable |
| Raw-mode live input highlighting | Breaks pipes, Ctrl-C, IME and Windows consoles, for too little benefit |
| Query the terminal background (OSC 11) to auto-tune colors | Would require reading terminal responses, adding timeouts, polluting pipes; not in the first version |

## 4. Consequences

**Positive**

- Semantic levels are visible during interaction and comparison; the default behavior is unchanged under pipes/CI.
- The theme is pure data, so users can switch to 16-color/256-color/true-color SGR without code changes.
- Diagnostics and disassembly share one set of roles and styles, so the two binaries feel consistent.
- `--color=always` makes colored output testable and consumable by external tools.

**Negative**

- Adds a flat JSONC subset parser (`theme.c`) that duplicates rules from `config.c`; a third JSONC consumer would warrant extracting a common scanner.
- The display keyword table is a second "shadow list" of language constructs that must be kept in sync when pseudo-instructions are added, otherwise only colors are inaccurate, with no semantic effect.
- The 16-color defaults have mediocre contrast on some terminal themes, requiring user overrides.
- `--disasm` gains a colored rendering path and a segmented format function that need long-term consistency testing.
- Adds 3 diagnostic codes and 4 CLI options, widening the documentation and help-text maintenance surface.
- Old Windows consoles that cannot enable VT get monochrome only, so "color everywhere" cannot be guaranteed.

## 5. Revisit triggers

- VT enabling fails or garbled colors are reported on Windows ≥ 2 times;
- The display keyword table falls out of sync with new pseudo-instructions, causing obvious wrong colors ≥ 2 times;
- Theme parsing and `tatum.jsonc` produce inconsistent results on the same input;
- Users request theme presets, 256-color/true-color-specific syntax, or automatic background adaptation;
- The colored `--disasm` path affects the throughput baseline (`tools/bench_disasm.py` still uses `print_row` when color is off; revisit if the baseline moves beyond noise);
- Color is needed for data output such as `-E`/`-l` (change D1 of this ADR first).

## 6. Implementation conclusion (2026-11-27, v0.2)

Three deviations from the original design, all synced to the code and the task card:

1. **`lang_disasm_format_row` was not adopted**. The original design would concatenate a line into `SBuf` and return four offsets for the caller to color piecewise—one allocation per line, plus buffer growth for long `db` lines. The implementation instead uses `lang_disasm_print_row_themed()`: it streams the four pieces directly with zero allocation; `print_row` is not changed by a single line and remains the fast path when color is off. "The two layouts must be byte-for-byte identical" is guarded by `check_row_consistency()` in `test_lang_disasm` (five tiers: short line / 15-byte cap / MOFFS tail / 300-byte chunked line / 191-character text).
2. **`--show-colors` does not share an output format between `tatum-dbg` and `tatum`**; both call `theme_print()` directly, so the same file can be read by either binary.
3. **The banner belongs to the `prompt` role**. The ADR originally mentioned only "`- ` and the `A` mode address prompt"; the implementation also brings the program name in the status line under `prompt`, so the session's first line shares the prompt's visual level; the `?` command table keeps its fixed 16-column width (byte-for-byte identical to the old text when color is off).

There is one implementation-time correction as well: the classifier initially set "statement start" to false right after a label definition (`start:`), so the `mov` on the same line was treated as a label reference. Now a label definition does not consume statement start, the same criterion as the `rep`/`lock` prefixes (`mov` in `start: mov ax, 1` is colored as a mnemonic).

## 7. Addendum (2026-11-27, v0.3): mnemonic default and the theme key `tab`

**Trigger**: after TC-143 landed, a real-terminal trial produced two user reports: ① "Tab only moves forward one cell"; ② "assembly instructions like `mov eax` are not colored".

**Diagnosis**: ② is not a classifier problem—`theme_text` already classifies `mov` as `mnemonic`, but `mnemonic`'s default is `1` (**bold only, no color**). Most terminals render `1` as "bold in the same color", which is nearly indistinguishable from the default foreground—effectively no color (measured: `mov eax, 1` produces the byte stream `ESC[1m mov ESC[0m` + `ESC[36m eax ESC[0m`, where `mov` only gains brightness).

**D9 (default color revision)**: the `mnemonic` default changes from `1` to `1;94` (bold bright blue). Reasoning: it does not depend on "whether bold takes effect", and bright blue shares the `keyword` `34` hue family but differs in brightness, readable on both dark and light backgrounds; the register `36` cyan, immediate `35` magenta and label `33` yellow are unchanged, so a `mov eax, 1` line has four distinguishable hues.

**D10 (theme key `tab`)**: the theme file accepts a **bare integer** key `"tab": N` (1..16, default 4) as the tab-stop width of `tatum-dbg`'s line editor. The semantics are "Tab advances to the next tab stop" rather than "always insert N spaces": it is computed in **display columns** (wide characters count 2), and spaces, not `\t`, land in the buffer—tabs are only whitespace to the assembler, and writing spaces keeps `trim_line` and column-width computation a single implementation. The value is fed into `LeState` via `le_set_tab_width()`, and the editor core still does not read config files.

**Trade-off**: `tab` lives in the theme file rather than a separate config file, because `tatum-dbg` has only this one config file (D2); the cost is that the theme file's grammar grows from "string values only" to "strings + one integer key", so the parser gains a numeric branch. Old theme files are unaffected (default 4), `--show-colors` output gains a `"tab": N` line, and round-tripping still holds. Out-of-range (`0`, `17`), written as a string (`"tab": "8"`), and duplicates all report through the existing `CL013`/`DB009` channels, with **no new diagnostic code**.

## 8. References

- `src/dbg.c`: `dbg_sink` / `print_span` / `cmd_dump` / `cmd_unassemble` / `cmd_loop` are all the interactive output points.
- `src/lang_disasm.h:55` and `src/lang_disasm.c:2566`: `print_row`'s layout and the shared convention of ADR-0053 D8.
- `default_sink` in `src/diag.c`, `disasm_sink` in `src/disasm_cmd.c`, and the `--disasm` dispatch at `src/cli.c:1121`: the existing exits for diagnostics and disassembly.
- `src/config.c`: the flat JSONC grammar rules (comments, trailing commas, BOM, no `\u`).
- `src/compat.h:18`: `tatum_isatty`.
- `docs/security-privacy.md` §5: the T-07 terminal escape injection risk.
- Design details and the role default table: `.ai/task-cards/TC-142-dbg-color-theme.md`.
