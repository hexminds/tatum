---
title: Translate ADR 0110-0119 to English
card_id: TC-349
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-349 Translate ADR 0110-0119 to English

## Goal

Batch 12 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the line-start
paste position hint, paste-queue saturation, the execution-engine scope, the debug command-set
expansion, conditional breakpoints and watchpoints, the instruction-coverage audit, SSE predicate
aliases, the approximate reciprocal/reciprocal-square-root family, the vcmp predicate aliases and
the pcmpgtq family.

## Scope

| File | Version |
| --- | --- |
| `0110-paste-line-position-hint.md` | 0.4→0.5 |
| `0111-paste-queue-saturation.md` | 0.3→0.4 |
| `0112-execution-engine-scope.md` | 0.4→0.5 |
| `0113-db-debug-command-set.md` | 0.3→0.4 |
| `0114-db-conditional-breakpoints-watchpoints.md` | 0.3→0.4 |
| `0115-insn-coverage-audit.md` | 0.3→0.4 |
| `0116-sse-predicate-alias.md` | 0.2→0.3 |
| `0117-sse-reciprocal-family.md` | 0.2→0.3 |
| `0118-vcmp-predicate-family.md` | 0.3→0.4 |
| `0119-pcmpgtq-family.md` | 1.1→1.2 |

Also: the master-table rows in `docs/adr/README.md` (1.185→1.186) and `docs/zh-Hans/adr/README.md`
(1.182→1.183), plus the matching rows in `digests/0101-0150.md` (0.3→0.4, ADR-0110–0119).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1` and `last_reviewed: 2026-12-13`; the mirror keeps its own
  version and earlier date.
- ADR-0110 and ADR-0111 mirrors end with a blank line after the last paragraph; the English
  keeps it.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
