---
title: NASM `[list]` listing toggle supported under --syntax=nasm
adr_id: ADR-0210
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0210 NASM `[list]` listing toggle under `--syntax=nasm`

- **Status**: Accepted (2026-12-10, the user picked `[list]` from the remaining bracket gaps)
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm.c` (bracket whitelist and listing recording),
  `src/lang_asm_internal.h` (`Asm.list_on`, `LstRec.listed`),
  `src/lang_asm_output.c` (initialisation and render skip),
  `src/lang_asm_directive.c` (`asm_list`), `src/diag_codes.def`
  (new `AS280`), the generated `docs/diagnostics.md`,
  `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `tests/test-cases.cmake`, `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **Related**: ADR-0074 (NASM dialect), ADR-0208 (bracket pseudo-instructions),
  ADR-0209 (`[absolute]`), ADR-0063/0064/0106 (listing), TC-298 (this card)

## 1. Background and problem

After TC-294/TC-297, `[map]`/`[list]`/`[warning]` were still rejected as `AS277`,
pinned by `gap` labels such as `bracket-gap-list`. `[list]` controls whether later
source lines enter the `-l` listing without touching target bytes; tatum already
has `LstRec`, `render_listing` and `--list`, so this is the smallest step.

NASM 3.02 measurement (2026-12-10):

| Spelling | NASM behaviour |
| --- | --- |
| `[list -]` + `db 1` | Accepted; `db 1` does not appear in the listing |
| `[list +]` + `db 1` | Accepted; `db 1` appears |
| `[list -]` then `[list +]` | The `[list -]` line is still listed, the `[list +]` line itself is not, and the lines after it resume |
| `[list]` | `invalid parameter to [list] directive` |
| `[list foo]` | Same as above (reported even without `-l`) |
| `[list +/-]` / `[list -x]` / `[list ++]` / `[list + -]` | Accepted; only the first character of the argument counts, `+` on and `-` off |
| `[list x-]` | Rejected (the first character is neither `+` nor `-`) |
| `list -` (no brackets) | **Not** a pseudo-instruction: taken as the label `list`, then `instruction expected` |
| `[LIST -]` | Equivalent to `[list -]` (pseudo-instruction names are case-insensitive) |

## 2. Decision

### D1 Bracket form only, and only under `--syntax=nasm`

Add `list` to the ADR-0208 bracket whitelist. Bare `list -` gets no new dispatch:
NASM does not accept it either, so both dialects keep the "label plus unknown statement" path.

### D2 Argument rule: the first character of the first token

The inner slice holds at least one token; take its first character: `+` turns the
listing on, `-` off, anything else gives `AS280`. Later characters and extra
tokens are ignored, matching NASM (`+/-`, `-x`, `++`, `+ -` act by first character).

### D3 Visibility follows the state at statement start

Each statement records the current `list_on` into `LstRec.listed` before it runs:

- the `[list -]` line is still listed (the listing is on when it starts);
- the `[list +]` line is not listed (the listing is off when it starts), and later lines resume;
- it only decides whether `render_listing` prints the line; the address, byte and
  segment-marker algorithms stay as they are, along with symbols, xrefs and statistics.

### D4 Validated independently of `--list`

`[list]` checks its argument and maintains state whether or not `--list` was given;
only rendering consults `listed`, matching NASM and avoiding an error-only-with-`-l` fork.

### D5 Both passes agree

`list_on` is set true in `asm_init` and reset with the other location-class state
before the second pass; `LstRec.listed` is written alike in both, and rendering uses pass two.

### D6 Diagnostics

New `AS280`: `[list] argument invalid (must start with '+' or '-')`. A missing
argument and an illegal first character are both covered by it, and `AS277` is not
reused (a spelling fix and an argument-semantics fix are different, ADR-0056 D8).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Accept `[list]` but leave listing output unchanged | Silently drops the user's intent and makes listing content impossible to diff against NASM; more insidious than rejecting |
| Accept only exact `+`/`-` and reject `+/-`, `-x` and the rest | NASM accepts those spellings, so rejecting them would manufacture new `gap` entries out of nothing |
| Let `[list -]` skip target bytes too | `[list -]` controls only the listing, not assembly; skipping bytes would change the output |
| Reuse `AS277` for the argument error | An illegal spelling and an illegal argument are different fixes, and mixing codes weakens diagnostic resolution (ADR-0056 D8) |

## 4. Consequences

**Positive**

- `[list ±]` in NASM sources assembles directly, target bytes are unchanged and listing output aligns.
- The bracket gap narrows from three to two (`[map]`/`[warning]`).

**Negative**

- One diagnostic code and one listing record field are added, so `docs/diagnostics.md`,
  the matrix counts and the listing tests move together.
- Argument suffixes are ignored (as in NASM), less obvious than strict validation.

## 5. Review triggers

Re-evaluate this decision when any of these holds:

- a real need appears to distinguish argument suffixes (e.g. a later NASM version changes `+/-` semantics);
- `[list]` has to affect the symbol block, cross-references or statistics;
- bare `list` has to be supported (NASM itself does not support it today).

## 6. Grounds

- NASM 3.02 measurement (2026-12-10): see the table in §1.
- ADR-0208 (bracket recognition and the `AS277` boundary), ADR-0209 (precedent for extending the whitelist).
- Listing implementation: `LstRec`, `asm_stmt`, `render_listing` (ADR-0063/0064/0106).
- Diagnostic-ranking rules: ADR-0056 D8.
