---
title: NASM bracket pseudo-instructions (7 mapping forms) supported under --syntax=nasm
adr_id: ADR-0208
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0208 NASM bracket pseudo-instructions (7 mapping forms) under `--syntax=nasm`

- **Status**: Accepted (2026-12-10 the user chose "implement bracket directives" and picked the first batch of
  "7 mapping forms")
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm.c` (statement dispatch), `src/diag_codes.def`
  (new `AS277`), `docs/diagnostics.md` (generated),
  `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `tests/test-cases.cmake`, `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **Related**: ADR-0074 (NASM dialect), ADR-0083 (`default rel|abs`),
  ADR-0168 (`org` position constraints), TC-293 (gap registration), TC-294 (this card)

## 1. Background and problem

NASM's legacy directives can also be written in brackets — `[bits 64]`, `[section .text]`,
`[default rel]` and so on — with the same meaning as the unbracketed spelling. Under
`--syntax=nasm` tatum treats a statement-initial `[` as an illegal statement and reports:

```
error[AS165]: expected label, directive or instruction, got '['
```

TC-293 registered this family item by item in ADR-0074 §4.2 and pinned it with the
`bracket-bits`/`bracket-org`/`bracket-section`/`bracket-default` matrix rows
labelled `gap:AS165`. This card promotes the 7 that map directly onto existing
directive handlers, keeping the 4 that do not map as registered gaps.

A NASM 3.02 measurement (2026-12-10) confirmed three boundaries:

| Spelling | NASM behaviour |
| --- | --- |
| `[bits 64]` / `[org 0x100]` / `[section .text]` / `[global f]` / `[extern puts]` / `[cpu 8086]` / `[default rel]` | accepted, equivalent to the unbracketed form |
| `[bits 64] db 1` | rejected: `garbage found on line after directive` |
| `[bits 64` | rejected: `invalid directive line` |
| `[db 1]` | rejected: `unrecognized directive [db]` |
| `foo: [bits 64]` | rejected: `instruction expected, found '['` |
| `[absolute 0]` + `dd 1` | accepted (the data lands in the absolute space) |
| `[map all x.map]` / `[list -]` / `[warning +all]` | accepted (does not affect the target bytes) |
| `[error "x"]` | fails as the user intended (`rc=1`); not an "accepted directive" |

## 2. Decision

### D1 Recognised only under `--syntax=nasm`, first batch of 7

When a statement-initial `[` appears (after the label, before the instruction) it is handled as a bracket directive; the inner
directive name must be one of the following 7 (case-insensitive) and is dispatched recursively to the existing handler:

`bits`, `org`, `section`, `global`, `extern`, `cpu`, `default`.

The default `tatum` dialect is entirely unchanged, and `[bits 64]` still reports `AS165`.

### D2 Syntax boundaries aligned with NASM

- A matching `]` is required. The statement-grouping layer (`parse_raw` in `lang_parser.c`) already
  counts `[` into its group depth, so a missing `]` reports `PA011`
  `unterminated '{' in statement` before the assembly layer is reached; this layer adds no second code.
- No token may follow `]`; otherwise `AS277` is reported (matching NASM's
  `directive-garbage-eol`).
- An empty bracket pair `[]` reports `AS277`.
- A bracket directive cannot carry a label prefix (NASM rejects that too); the existing label/statement
  dispatch still reports it.
- No nested parsing: the first `]` ends the form, and no new bracket
  syntax is introduced inside directive arguments.

### D3 Diagnostics

New `AS277`: `illegal bracket directive (missing ']', trailing text after ']', empty brackets or unrecognised name)`.
The missing-`]` case is intercepted earlier by the grouping layer's `PA011`, so `AS277` actually covers empty brackets,
trailing text after `]` and unrecognised names. Directives in the supported list keep their handlers' existing diagnostics (for example
`AS140` "org requires flat binary") with unchanged wording. An unrecognised name reports `AS277` and names the culprit,
rather than falling to `AS121 unsupported instruction`, so a directive is not mistaken for an instruction.

### D4 The rest stay registered as gaps

`[absolute]` (needs absolute-segment semantics) and `[map]`/`[list]`/`[warning]` (need
map-file/listing/warning switches) are not in the first batch and stay registered as
`gap:AS277` in ADR-0074 §4.2 and the matrix. `[error]` is NASM's user-error trigger directive, which by design
makes the assembly fail, so it is not a "NASM accepts, tatum rejects" gap.

### D5 Verification

- Matrix: the 7 supported items become `same`; the 4 remaining items keep `gap:AS277`;
  the 3 illegal spellings (trailing text, unterminated, unrecognised) are registered as `nasm_err`.
- Unit tests: byte-for-byte comparison against NASM 3.02 for the 7 inputs, plus `AS277` negatives and
  the tatum dialect still reporting `AS165`.
- Full Debug/Release CTest and documentation gates.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Drop the statement-initial `[`/`]` in the lexer | The lexer does not know statement boundaries and cannot tell an `[es:di]` operand from a directive; it would also alter macro-expansion text and preprocessor output |
| Implement all 11 at once | `[absolute]` needs an absolute segment, and `[map]`/`[list]`/`[warning]` need new output and suppression facilities; the change and verification surface far exceeds this goal |
| Accept bracket directives as no-ops | Silently loses the layout semantics of `bits`/`org`/`section`, which is more dangerous than rejecting them (the `diff:` lesson in ADR-0074 §5) |
| Reuse `AS165` for every bracket error | A missing `]`, trailing tokens and an unrecognised name need different fixes; one code weakens diagnostic resolution (ADR-0056 D8) |

## 4. Consequences

**Positive**

- Common NASM source such as `[bits 64]` assembles directly and is byte-identical to the spelling
  without brackets.
- The gap narrows from "the whole family unimplemented" to 4 items with clear reasons, so the registration is more accurate.

**Negative**

- The bracket form cannot carry a label prefix (consistent with NASM, but narrower than the unbracketed spelling).
- One new diagnostic code, so `docs/diagnostics.md` and the coverage gate need syncing.
- `[absolute]` and the output-class directives are still unavailable; NASM sources that use them keep failing.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A real source need for `[absolute]` appears, with clear cases for absolute-segment semantics;
- output-level behaviour of `[map]`/`[list]`/`[warning]` needs supporting;
- a later NASM version changes the bracket-directive syntax boundaries (for example allowing nesting or trailing statements).

## 6. Grounds

- NASM 3.02 measurement (2026-12-10): the table in §1 and `nasm -f bin` return codes.
- The bracket-directive registration rows in ADR-0074 §4.2 (TC-293).
- Existing directive handlers: `asm_bits`/`asm_org`/`asm_section`/
  `asm_global_extern`/`asm_cpu`/`asm_default` (`src/lang_asm_directive.c`,
  `src/lang_asm_symbol.c`).
- Diagnostic grading rules: ADR-0056 D8.
