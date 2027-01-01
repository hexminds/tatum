---
title: Translate ADR 0090-0099 to English
card_id: TC-347
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-347 Translate ADR 0090-0099 to English

## Goal

Batch 10 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the NASM ELF
`wrt` family (`..gotpc` and its siblings), the `-O` level switch, object-format symbol
bind/visibility and Mach-O `private_extern`, Mach-O `subsections_via_symbols` and its effect on
jump short-form selection, diagnostic source mapping plus its two follow-ups (`LX…` and the macro
definition-site note), the preprocessor's switchable streaming input, and the first stage of
`-g` DWARF debug info.

## Scope

| File | Version |
| --- | --- |
| `0090-wrt-gotpc.md` | 0.4→0.5 |
| `0091-nasm-opt-level.md` | 0.4→0.5 |
| `0092-wrt-family.md` | 0.2→0.3 |
| `0093-obj-sym-bind-vis.md` | 0.3→0.4 |
| `0094-macho-subsections-via-symbols.md` | 0.3→0.4 |
| `0095-srcmap-diagnostic-remap.md` | 1.4→1.5 |
| `0096-preproc-stream-read-buffer.md` | 0.3→0.4 |
| `0097-lx-diagnostic-source-map.md` | 0.6→0.7 |
| `0098-macro-definition-note.md` | 0.3→0.4 |
| `0099-dwarf-debug-info.md` | 1.1→1.2 |

Also: the master-table rows in `docs/adr/README.md` (1.182→1.183) and the matching rows in
`digests/0051-0100.md` (0.7→0.8) (0090–0099).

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
