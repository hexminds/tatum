---
title: Translate ADR 0080-0089 to English
card_id: TC-346
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-346 Translate ADR 0080-0089 to English

## Goal

Batch 9 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the standard
macro family and standard macro packages, `-f bin` multi-section alignment, `default rel|abs`,
the bracket segment override, `incbin`, untyped `global`/`extern` under `-f bin`, `db`/`dw`
float literals and their round-half-even follow-up, and typed `global sym:function` under
object formats.

## Scope

| File | Version |
| --- | --- |
| `0080-standard-macros.md` | 0.3→0.4 |
| `0081-standard-macro-packages.md` | 0.4→0.5 |
| `0082-bin-section-align.md` | 0.3→0.4 |
| `0083-default-rel-abs.md` | 0.3→0.4 |
| `0084-bracket-seg-override.md` | 0.3→0.4 |
| `0085-incbin.md` | 0.3→0.4 |
| `0086-bin-global-untyped.md` | 0.3→0.4 |
| `0087-db-dw-floats.md` | 0.5→0.6 |
| `0088-dw-ties-to-even.md` | 0.2→0.3 |
| `0089-obj-global-sym-type.md` | 0.5→0.6 |

Also: the master-table rows in `docs/adr/README.md` (1.181→1.182) and the matching rows in
`digests/0051-0100.md` (0.6→0.7) (0080–0089).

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
