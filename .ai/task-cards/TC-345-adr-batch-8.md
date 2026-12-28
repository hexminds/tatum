---
title: Translate ADR 0070-0079 to English
card_id: TC-345
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-345 Translate ADR 0070-0079 to English

## Goal

Batch 8 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the preprocessor
listing, the one-command assemble pipeline, the default frontend flip, `times`/`$$`, the
`--syntax=nasm` dialect, and the NASM alignment work for single-line macros, multi-line macro
parameter specs, preprocessor functions, conditional/misc directives, and context locals with
stack-frame directives.

## Scope

| File | Version |
| --- | --- |
| `0070-preproc-listing.md` | 0.2→0.3 |
| `0071-assemble-pipeline.md` | 0.3→0.4 |
| `0072-default-frontend-assemble.md` | 0.3→0.4 |
| `0073-times-directive.md` | 0.4→0.5 |
| `0074-nasm-syntax-mode.md` | 0.28→0.29 |
| `0075-nasm-single-line-macros.md` | 0.3→0.4 |
| `0076-nasm-macro-param-specs.md` | 0.3→0.4 |
| `0077-nasm-preprocessor-functions.md` | 0.4→0.5 |
| `0078-cond-misc-directives.md` | 0.5→0.6 |
| `0079-context-locals-and-stackframe.md` | 0.4→0.5 |

Also: the master-table rows in `docs/adr/README.md` and the matching rows in
`digests/0051-0100.md` (0070–0079).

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
