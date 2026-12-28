---
title: Translate ADR 0060-0069 to English
card_id: TC-344
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-344 Translate ADR 0060-0069 to English

## Goal

Batch 7 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers listing
statistics and cross-reference columns, macro-origin and trace-chain columns, xref access
classification, disassembly throughput, the clang-cl baseline with UBSan, the number-overflow
mode, and quote-escape semantics.

## Scope

| File | Version |
| --- | --- |
| `0060-listing-stats.md` | 0.2→0.3 |
| `0061-data-trunc.md` | 0.4→0.5 |
| `0062-xref-columns.md` | 0.3→0.4 |
| `0063-listing-macro-origin.md` | 0.5→0.6 |
| `0064-listing-trace-chain.md` | 0.3→0.4 |
| `0065-xref-access.md` | 0.2→0.3 |
| `0066-disasm-throughput-nfr.md` | 0.4→0.5 |
| `0067-clang-baseline-ubsan.md` | 0.4→0.5 |
| `0068-number-overflow-mode.md` | 0.4→0.5 |
| `0069-quote-escape-semantics.md` | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` and the matching rows in
`digests/0051-0100.md` (0060–0069).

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
