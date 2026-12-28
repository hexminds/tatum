---
title: Translate ADR 0100-0109 to English
card_id: TC-348
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-348 Translate ADR 0100-0109 to English

## Goal

Batch 11 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the `-W`/`-w`
warning policy, the other `-g` debug formats (Mach-O DWARF and win CodeView 8), the debug-artifact
consumer compatibility fixes, terminal colors and themes, the raw-mode line editor, coverage-guided
fuzzing, listing expansion chains and `nobits` sizes, UBSan source locations plus structured
mutation, the Windows VT byte input switch, and multi-line paste queueing.

## Scope

| File | Version |
| --- | --- |
| `0100-warning-error-policy.md` | 1.1→1.2 |
| `0101-debug-info-other-formats.md` | 1.2→1.3 |
| `0102-debug-consumer-compatibility.md` | 0.4→0.5 |
| `0103-terminal-color-theme.md` | 0.6→0.7 |
| `0104-dbg-raw-mode-line-editor.md` | 0.7→0.8 |
| `0105-coverage-guided-fuzz.md` | 0.4→0.5 |
| `0106-listing-chain-and-nobits-size.md` | 0.3→0.4 |
| `0107-ubsan-location-and-structured-mutation.md` | 0.6→0.7 |
| `0108-windows-vt-input-bracketed-paste.md` | 0.5→0.6 |
| `0109-multiline-paste-line-queue.md` | 0.4→0.5 |

Also: the master-table rows in `docs/adr/README.md` (1.183→1.184) and the matching rows in
`digests/0051-0100.md` (0.8→0.9, ADR-0100) and `digests/0101-0150.md` (0.2→0.3, ADR-0101–0109).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1` and `last_reviewed: 2026-12-13`; the mirror keeps its own
  version and earlier date.
- ADR-0108's mirror ends with a blank line after the last paragraph; the English keeps it.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
