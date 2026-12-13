---
title: Macro-body diagnostics gain a definition-site note (closing the D5 gap in ADR-0095)
adr_id: ADR-0098
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0098 Macro-body diagnostics gain a definition-site note

- **Status**: Accepted (TC-134 has approved implementation)
- **Date**: 2026-11-25
- **Impact**: `src/macro.{c,h}`, `src/preproc.c`, `src/diag_codes.def`, `src/lang_ir.{c,h}`, `src/lang_exec.c`, `src/lang_run.c`, `tests/`, the D5 gap registration in ADR-0095, and controlled docs.
- **Related**: ADR-0095 D5/D6 (chain strings do not participate in diagnostics, leaving a note gap), ADR-0063/0064 (`%line` and expansion chains), ADR-0097 (the position criterion is still single-copy), NASM 3.02 measurements.

## 1. Background

ADR-0095 changed the default frontend's `AS…`/`PA…`/`EX…` and ADR-0097's `LX…` to source coordinates, but D5 intentionally left one difference: NASM follows a diagnostic inside a macro body with a `... from macro 'm' defined here` line pointing at the **macro definition line**; Tatum's `%line` chain string has only names (`%m <- @2 <- %outer`) and no definition position, so printing it would just duplicate the call line, and it was not implemented. The roadmap lists it as the last gap in diagnostic positions.

NASM 3.02 measurements (local `nasm.exe`, `-f bin`):

| Input | Primary diagnostic | Note (order is output order) |
| --- | --- | --- |
| `%macro m 0` / `nosuchinsn` / `%endmacro` / `m` | `t.asm:4: warning` | `t.asm:2: ... from macro 'm' defined here` |
| `%macro m 0` / blank line / `nosuchinsn` / `%endmacro` / `m` | `t.asm:5: warning` | `t.asm:3`: skips the blank line, points at the **macro-body line that produced the diagnostic** |
| `%macro m 0` / `nop` / `nosuchinsn` / `%endmacro` / `m` | `t.asm:5: warning` | `t.asm:3`: not the first macro-body line, but the failing line |
| `inner` called inside `outer`'s body, `outer` called at top level | `t.asm:7: warning` | `outer`'s call line 5, then `inner`'s failing line 2 |
| `%include "defs.inc"` defines `m`, called from the main file | `t.asm:2: warning` | `defs.inc:2: ... from macro 'm' defined here` |
| `%define m nosuchinsn` then `m` | has a primary diagnostic | **no** definition-site note |
| `%line 100 "virtual.asm"` placed before `%macro` | `virtual.asm:104: warning` | `virtual.asm:102`: the failing macro-body line is converted via `%line` |
| `%line` placed only before the call | primary diagnostic follows `%line` | the note still uses the real path and line number from the definition body |

Conclusion: the primary position is the call line; notes are ordered **outer→inner**; only multi-line macros have notes; a note points at the line in each macro body that **actually produced (or forwarded) the diagnostic**, converted to report coordinates using the `%line` offset in effect **at definition time** — not the `%macro` directive line, and changes to `%line` after the call site must not rewrite it.

Tatum today: `pp_diag_trace()` only emits `PP073` "invoked from here"/"expanded from here" and `PP074` `%rep` notes after preprocessing-stage errors/warnings, pointing at the call site; the lang stage has no trace hook at all. The macro-body error users see is only a single primary diagnostic, with no definition-site information.

## 2. Decision

### D1 Record the file at definition time, the macro-body coordinate per line at execution time

`Macro` gains `def_file` (owns the string), storing in `handle_macro_def()` the report file name in effect at definition time (the `%line` file name has already been substituted by `exec_line()`); single-line macros such as `%define` keep NULL, consistent with NASM 3.02's "single-line macros get no note". `Macro` also stores `def_off` (a snapshot of the `%line` offset at definition time), and `TraceFrame` gains `def_file`/`def_off`/`def_line`: multi-line macro frames copy the first two when created, and `def_line` refreshes line by line during execution — `exec_source()` computes the report line of that macro-body line as `src->def_line_nums[ip-1] + def_off` each time it takes a line, writing it to the current innermost **multi-line macro frame** (skipping `%rep` frames). An outer frame's `def_line` stops at the line where it called the inner macro, exactly matching NASM's outer→inner chain.

What is stored here is the **macro-body line coordinate**, not the `%macro` directive line: NASM's note points at the macro-body line that produced the diagnostic (the blank-line/two-line-body probes in §1), and if `%line` is already in effect in the definition file it is converted with the offset of that time. A single constant cannot achieve this.

### D2 The preprocessing stage emits notes directly along the backtrace frames

After the **existing** `PP073`/`PP074`, `pp_diag_trace()` walks the frame chain **from outer to inner** (reverse of `pp->trace`'s inner→outer order) and, for each multi-line macro frame with `def_file` and `def_line > 0`, emits the new code `PP105 note`:

```
<def_file>:<def_line>: note[PP105]: from macro '<name>' defined here
```

The wording, order and codes of the existing `PP073`/`PP074` are unchanged; the new note is additive and replaces no existing diagnostic. The number of notes per macro-body error equals the number of multi-line macro frames; `%rep` frames produce no note but keep the outer macro frame's coordinate at the actual call line.

### D3 The lang stage writes the current line's definition coordinate into a `%line` suffix

In-memory records alone cannot cover the two-stage "`-E` to a `.pp`, then `--frontend=lang`" workflow, and would also create a second source of truth for the position criterion. So extend the `%line` that pp writes, appending zero or more triples after the existing chain fields for the **current output line**:

```
%line <src_line> "<file>" "<chain1>" ... "#def" "<macro>" "<def_file>" "<def_line>"
```

The triples come from the same set of backtrace frames, ordered inner→outer (reversed when printing), so different failing lines in the same macro body carry their own `def_line`. `#def` is a marker that cannot clash with legal macro names / `@<n>`; `def_line` is a positive decimal. `lang_srcmark_parse()` is the sole parsing criterion: after recognizing `#def` it consumes three strings, interns them into `LangPool`, and writes them to `LangSrcMark.defs`; `#def` does not enter the `chain` display string, so the chain appearance in the `-l` listing is unchanged. The count upper bound is 8 (consistent with `MARK_CHAIN_MAX`); malformed shapes reuse `LANG_SRCMARK_BAD` → `AS240`, with no new error message.

### D4 The lang stage emits the same note via a trace hook

`lang_diag_remap()` writes the hit `LangSrcMark` into the thread-local `t_last_mark` when consulting the map; the new `lang_macro_defs_trace()` reads it after each error/warning report (notes do not trigger it) and emits `PP105` in **reverse order** of `defs`. The hook is installed at the entry and cleared at the exit of `lang_run_stream()`/`lang_run_image()`; the early-map window and the formal-map window share the same hook, and switching maps updates `t_last_mark` along the way. `diag_reset()` clears both the trace hook and `t_last_mark`, avoiding a leftover map pointer from the previous run when calling consecutively in a library.

### D5 Criteria and boundaries

- The code, level, message, file/line/column of the primary diagnostic and the object artifact are byte-for-byte unchanged.
- `PP073`/`PP074` are unchanged; `--suppress PP105` and `--suppress PP` can hide the new notes (notes go through the existing suppression table).
- Single-line macros, top-level `%rep`, and ordinary input without an expansion chain produce no `PP105`.
- Paths containing quotes or control characters are out of scope — the existing `%line` file field is likewise unescaped, and no new text protocol is added for this.
- The `same`/`diff`/`gap` labels of the three criteria do not change because of this decision; the macro-expansion part of `-E` lines gains `#def` fields, and golden expectations are updated accordingly.

## 3. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Pass only an in-memory `TatumMacroDefs` struct from pp→lang (modeled on `TatumPragmas`) | The two-stage `.pp` workflow could not get the notes; position information would have two sources of truth, "textual `%line`" and "in-memory table", conflicting with ADR-0095 D2's single criterion |
| Reuse `PP073` and change its wording to "defined here" | Would lose the existing "invoked from here" call chain, and nested macros need to keep both kinds of position; changes existing diagnostic semantics |
| Stuff the definition position into the `chain` display string (such as `%m@2:file:line`) | Pollutes the `-l` listing appearance; in ADR-0064 the chain is a display-only string, and parsing it would make the listing and diagnostics share a fragile encoding |
| Look up the "last definition site" globally by macro name on the lang side | Redefinition and same-name overloading would make the note point at the wrong definition; NASM uses the definition actually hit by this call |
| Do nothing, keep the gap long-term | Macro-body errors are exactly where knowing the definition matters most; the primary position is on the call line, leaving users to search `%macro` themselves |

## 4. Consequences

**Positive**

- ADR-0095 D5's last diagnostic gap is closed; both the default frontend and the two-stage `.pp` workflow can see a definition-site note isomorphic to NASM.
- Notes refresh per macro-body line, so nested macros can each point at their own actual line, consistent with NASM measurements.
- Parsing remains single-copy in `lang_srcmark_parse()`; the chain display string is unchanged.

**Negative**

- New `PP105` (note) and two output points; the call-site count in `docs/diagnostics.md` increases by 2, and the code count by 1.
- The `-E` text of macro expansion grows: each multi-line macro frame adds 4 quoted fields. Users writing `%line` by hand still work with the old format (`#def` is an optional suffix), but goldens and any downstream scripts comparing `-E` line by line need updating.
- `Macro`/`LangSrcMark` each gain a group of fields plus one alloc/free; macro-definition-dense input incurs a small memory and parsing cost.
- The trace hook changes from "pp-exclusive" to "shared by pp and lang in stages", adding one exit that must clear the hook; a missed clear would attach notes to the next round of diagnostics.

## 5. Re-review triggers

1. A later NASM version changes the note wording, order or trigger conditions (for example also annotating single-line macros) → re-measure and re-review D1/D2.
2. `%line` syntax expands or gains a fourth field → re-review D3's `#def` encoding to avoid clashing with official fields.
3. Notes are needed for multi-line macro chains deeper than 8 → raise the limit and sync `MARK_CHAIN_MAX` and `SRC_CHAIN_MAX`, or switch to a structured list.
4. A benchmark on macro-dense input shows notes increase the lang frontend's total time by more than 10% → evaluate lazy parsing of "look up the definition position only on error", but do not introduce a second criterion.

## 6. Evidence

- NASM 3.02 local measurements (2026-11-25): see the §1 table; probe commands were `nasm -f bin t.asm -o t.bin` and `nasm -E t.asm`, with no corpus changed.
- ADR-0095 §2.2/D5/§6: NASM's primary position is the call line and the note is the definition line; D5 left a gap on the grounds that "the chain has no definition position".
- Code: `src/preproc.c:732-749` (`pp_diag_trace`), `:703-730` (`MacroFrame`/`TraceFrame`), `:7263-7272` (multi-line macro frames), `:7685-7711` (chain text), `:7440-7478` (macro definition), `src/lang_ir.c:192-299` (`lang_srcmark_parse`), `src/lang_run.c:21-35` (remap).
