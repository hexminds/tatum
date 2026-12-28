---
title: Translate ADR 0050-0059 to English
card_id: TC-343
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-343 Translate ADR 0050-0059 to English

## Goal

Batch 6 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers `%assign`
character-constant semantics, the `tatum-dbg` interactive frontend, the shared `insns.dat`
disassembler source, match/select/encode layering, sanitizer/fuzz coverage, diagnostic codes and
suppression, the disassembler/dbg diagnostics, and the suppression scope review.

## Scope

| File | Version |
| --- | --- |
| `0050-assign-charconst-preserve.md` | 0.4→0.5 |
| `0051-assign-charconst-numeric-warning.md` | 0.3→0.4 |
| `0052-interactive-assembler-frontend.md` | 0.3→0.4 |
| `0053-disassembler-shared-tables.md` | 0.7→0.8 |
| `0054-match-select-encode-layering.md` | 0.10→0.11 |
| `0055-memory-safety-sanitizer-fuzz.md` | 0.3→0.4 |
| `0056-diagnostic-codes.md` | 0.3→0.4 |
| `0057-diagnostic-suppression.md` | 0.4→0.5 |
| `0058-disassembler-dbg-diagnostics.md` | 0.3→0.4 |
| `0059-suppress-scope-review-and-show-suppressed.md` | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` and the matching rows in
`digests/0001-0050.md` (0050) and `digests/0051-0100.md` (0051–0059).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1` and `last_reviewed: 2026-12-13`; the mirror keeps its own
  version and earlier date.
- Frontmatter titles that carry a colon are double-quoted.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
