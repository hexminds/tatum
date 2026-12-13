---
title: The classic frontend (preproc) also supports -l and emits a preprocessor listing
adr_id: ADR-0070
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0070 The classic frontend (preproc) also supports `-l`, emitting a preprocessor listing

- **Status**: Accepted (funnyddq 2026-11-22 chose: `-l` is accepted by both frontends; the classic frontend emits a preprocessor listing of "line number + expanded statement + macro expansion chain" without addresses or machine code; no new option, no implicit frontend switch. A CLI contract change, L2 under `process/change-control.md` §1, requiring an ADR + task card TC-104)
- **Date**: 2026-11-22
- **Impact**: `src/cli.c` (`CL007` interception point, `-l`/`-M` mutual exclusion, help text), `src/preproc.c` / `src/preproc.h` (source state and listing rendering), `docs/keywords.md` §7, `docs/syntax-v0.1.md` §9.5.1, `docs/03-requirements.md` (FR-99), `docs/07-traceability.md`
- **Related**: ADR-0064 (the expansion-chain shape and dedup key of `--line-markers`), ADR-0060 (the stats basis of the lang listing), ADR-0028 (symbols/xref of the listing), ADR-0051 / FR-97

## 1. Background

`-l` currently hard-requires `--frontend=lang`:

```
$ tatum -l out.lst a.tasm
tatum: error[CL007]: --list requires --frontend=lang      # rc=2, also prints the full usage
```

`docs/keywords.md` §7 records this as an intentional contract: "`-l` is only valid under the lang frontend and a real assembly: it emits a per-statement listing (line number, section offset, machine-code bytes, normalized source)".

The problem is that **this contract equates "listing" with "assembly listing"**, while the classic frontend (the default frontend) is not an assembler at all—it only does text expansion. The user's actual need is "I preprocessed it, now I want to see which source line the expansion maps back to", which is a routine request on the classic frontend (macro mistakes, odd `%rep` expansion, line-number drift after `%include`).

The classic frontend **is not missing line numbers**; what it lacks is rendering them as a listing:

```
$ tatum --line-markers a.tasm
%line 5 "l3.tasm" "m"
    db 3
%line 6 "l3.tasm"
    db 1
```

`--line-markers` already yields "expanded text + logical line number + expansion chain", but it is in the shape of `%line` directives (designed to feed a downstream assembler), not a readable listing; and it **deduplicates** (the same file+line+chain is emitted once, ADR-0064 D3), so one-to-many expansions (one `%rep` round covering several lines, one line expanding to several) cannot be told apart on markers.

## 2. Decision

### D1 `-l` is accepted by both frontends, with content split by frontend

| Frontend | The listing is | Has addresses/bytes | Has symbols/cross-reference |
| --- | --- | --- | --- |
| `lang` | assembly listing (unchanged) | yes | yes |
| `preproc` | **preprocessor listing** (new in this ADR) | **no** | **no** |

Remove the `CL007` call site in `cli.c` for `--list requires --frontend=lang` (the two for `--dump-tokens` and `--format` are **kept**). No new diagnostic code.

The reason is that **honesty beats symmetry**: the preprocess stage has no section layout and no encoding, so it cannot produce addresses or bytes; if it cannot, it should not pretend it can. Same name and same option on both sides, with content honestly differing by stage, costs one fewer switch for users to remember than adding `--list-expanded` (see the rejected alternatives in §4).

### D2 Format of the preprocessor listing

```
; tatum preprocessed listing for <input>
; frontend preproc
; file <current file>
    1      bits 16
    2      start:
    4          db 3        ; "m"
    5      db 1
```

- Columns: `%5d` line number + two spaces + **the expanded statement verbatim** (keeping its original leading whitespace).
- **File switches print `; file <path>`**: after `%include` the line number restarts at 1, and only a line-number column would not tell you which file it is. Print once on entering `%include` and once on returning to the main file, with the same provenance as `%line ... "<file>"` in `--line-markers`.
- Line end: append `; <expansion chain>` only when the statement is inside a macro/`%rep` expansion; the chain text follows the shape of `marker_chain_text()` (`"m" "@2" "outer"`, innermost first, ADR-0064 D1). **Only one `;` in the trailing comment is written by the listing itself**; if the statement text carries a preserved comment there will be a second `;`—the listing is not reassemblable input and allows that ambiguity, but the chain is wrapped in double quotes so the eye can separate them.
- Blank lines are not listed: the listing lists "statements", consistent with the lang side; therefore line numbers can jump and can repeat due to `%rep` / macro expansion (**repetition is correct behavior**, not a bug).
- No `; symbols` / `; xref` / `; stats` sections: the preprocess stage has no symbol table and no cross-reference, so none of the sections is written, not even as empty.
- The second header line `; frontend preproc` is the **sole identifier separating the two listing kinds**; downstream scripts branch on it, not on the filename.

### D3 Source state is decoupled from `--line-markers`

`mark_output_line()` currently starts with `if (!pp->line_markers) return;`, so the listing cannot ride that path to get its provenance. `PP` gains three fields `src_line` / `src_file` / `src_chain`, updated unconditionally **before each output statement is rendered** (**no dedup**—the dedup key is marker semantics, not listing semantics: two rounds of the same `%rep` line must be two lines in the listing).

`mark_output_line()` is changed to read these three fields and then decide whether to emit `%line` and whether to deduplicate. The dedup semantics and the dedup key **do not change by one word** (ADR-0064 D3 still holds).

### D4 `-l` and `-M` are mutually exclusive

`-M` means "emit dependency rules and discard the preprocess result", and the listing has no statements to list. Add `CL006: --list and --dependencies are mutually exclusive`. The conflict of `-l -` with output both going to stdout **reuses the existing `CL010`**, with no new criterion (the classic frontend writes to stdout by default, so `-l -` without `-o` should already be rejected).

### D5 Failure writes no listing

Same as lang: a preprocess failure (rc=1) produces no listing file. Half a listing is worse than none—it makes people think "the expansion ended here".

**Implemented in the same shape as lang**: the listing is rendered into an `SBuf` first, and after `pp_process_stream()` returns success it is handed to `outfile_write_text()` in one go (`"-"` goes to stdout). It does not use the existing two-stage "temp file + `outfile_commit`" of `run_stream()`—that exists for `.pp` products (which must be written while expanding), whereas the listing is pure append with no intermediate state.

### D6 No new config keys for format or language

The listing shape is unaffected by `--whitespace` / `--empty-ws`: the statement text is **the result already rendered under those two options**, and the listing only adds a line-number prefix and a chain suffix, without re-normalizing.

### D7 Documentation and help stay in sync

- `--help`: drop the `lang frontend:` prefix from the description of `-l, --list <file>`, changing it to "write a source listing to `<file>` (lang: assembly listing with addresses and bytes; preproc: preprocessor listing with line numbers and expansion chain)".
- Rewrite the `-l` entry in `docs/keywords.md` §7 per the table in D1.
- Keep the existing content of `docs/syntax-v0.1.md` §9.5.1 as the "lang listing" and add §9.5.2 "preprocessor listing".

## 3. Consequences

**Positive**

- The classic frontend can finally show at a glance "this line came from an expansion, from which source line, through which macros", without having to read `%line` directives.
- `--line-markers` and `-l` become complementary rather than overlapping: the former is for machines (feeding downstream), the latter for humans.
- The two listing kinds branch on the header identifier, so a future listing for a disassembly output will not collide with them.

**Negative**

- **The same `-l` produces structurally different files on the two frontends**. This is the price of D1, covered by the table in `docs/keywords.md` §7 and the `; frontend` header line; but it does add a branch to the scenario of "scripts parsing `-l` output".
- The listing has no addresses or bytes and is not comparable with NASM's `-l`—**do not use it in NASM comparison**; it only describes the facts of the preprocess stage.
- `PP` gains three fields and a path of "update on every statement"; `src_chain` must copy the string when the chain changes, costing one `str_dup` on the hot path. Using the existing `--line-markers` implementation as reference, the cost is of the same order.

## 4. Rejected alternatives

1. **`-l` implicitly switches to lang**: when the user passes `-l`, run the full pipeline as `--frontend=lang`. Rejected—preprocessor sources (`%define` / `%macro` / `%rep`) are not necessarily valid assembly, so it would emit a pile of `AS` errors out of nowhere; the `-o` product would also flip from `.pp` text to binary, a semantic collapse.
2. **Add `--list-expanded <file>` for the classic frontend**: the cleanest contract, zero ambiguity. Rejected—what the user wants is for "the classic frontend does not support `-l`" to be solved; an extra option means thinking "which switch for my frontend" before use, whereas the two listing kinds are distinguishable by the header line.
3. **Both frontends emit exactly the same listing format (blank columns when there are no addresses/bytes)**: rejected—leaving a pile of blank address columns for preproc is format implying it should have addresses, which misleads more than not writing them.
4. **Treat the `--line-markers` product as the listing directly**: rejected—`%line` is a directive for a downstream assembler, and after dedup it cannot express one-to-many expansions (last paragraph of §1).

## 5. Verification

- New golden `golden_pp_list`: classic frontend + `-l`, comparing the listing text (`run_case` style, text-level).
- New golden `golden_pp_list_macro`: one `%macro` and one `%rep` case, pinning "the suffix is written only when there is a chain" and "two rounds of the same source are two lines in the listing".
- Unit tests (`TestListing` in `tests/unit_tests.py`): the classic frontend `-l` emits a listing whose header is `; frontend preproc`; `-l -` without `-o` reports `CL010`; rc=1 produces no listing file.
- Regression: `golden_lang_listing` and `test_pass_*_list*` in `unit_python` must be byte-identical (zero change to the lang listing is a hard criterion).
- Criterion self-check: revert D3's "unconditional update" to "update only when markers are on", and `golden_pp_list` must turn red (line numbers all become 0 or misaligned).
