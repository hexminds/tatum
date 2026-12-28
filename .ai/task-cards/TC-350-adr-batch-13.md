---
title: Translate ADR 0120-0129 to English
card_id: TC-350
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
completed: 2026-12-13
confirmed: 2026-12-13
---

# TC-350 Translate ADR 0120-0129 to English

## Goal

Batch 13 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the size-hint
diagnostic priority, the PCLMULQDQ alias family, the x87 control-word and BCD/integer compare
family, the VEX legacy-move and MXCSR state family, the small family of new system instructions,
the 128-bit CpuFeat capability mask, the three address-operand instructions, the change-level
glossary terms, the document role model and process glossary, and the AVX-512 integer gap-fill.

## Scope

| File | Version |
| --- | --- |
| `0120-size-hint-diagnostic-priority.md` | 1.1→1.2 |
| `0121-pclmul-alias-family.md` | 1.3→1.4 |
| `0122-x87-cw-bcd-int-compare.md` | 1.3→1.4 |
| `0123-vex-legacy-moves-mxcsr.md` | 1.1→1.2 |
| `0124-system-new-instructions.md` | 1.1→1.2 |
| `0125-cpu-feat-128-bit-mask.md` | 1.1→1.2 |
| `0126-address-operand-instructions.md` | 1.2→1.3 |
| `0127-change-level-glossary.md` | 0.3→0.4 |
| `0128-roles-and-process-glossary.md` | 0.3→0.4 |
| `0129-avx512-integer-gap.md` | 1.2→1.3 |

Also: the master-table rows in `docs/adr/README.md` (1.186→1.187) and `docs/zh-Hans/adr/README.md`
(1.183→1.184), plus the matching rows in `digests/0101-0150.md` (0.4→0.5, ADR-0120–0129).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1` and `last_reviewed: 2026-12-13`; the mirror keeps its own
  version and earlier date.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
