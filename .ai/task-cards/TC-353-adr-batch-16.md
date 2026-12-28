---
task_id: TC-353
title: ADR English translation batch 16 (0150-0159)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-353: ADR English translation batch 16 (0150-0159)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English. The corresponding
`docs/zh-Hans/adr/` mirrors remain untouched.

| File | Version |
| --- | --- |
| `0150-masked-vmovw-load.md` | 0.2→0.3 |
| `0151-x87-implicit-zero-operand.md` | 0.2→0.3 |
| `0152-hint-nop-second-half.md` | 0.2→0.3 |
| `0153-xop-encoding-and-tbm-lwp.md` | 0.2→0.3 |
| `0154-xop-vector-family.md` | 0.2→0.3 |
| `0155-xop-vpcom.md` | 0.2→0.3 |
| `0156-xop-is4.md` | 0.2→0.3 |
| `0157-tbm-bextr.md` | 0.2→0.3 |
| `0158-keylocker.md` | 0.3→0.4 |
| `0159-amx.md` | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` (1.189→1.190) and
`docs/zh-Hans/adr/README.md` (1.186→1.187), the ADR-0150 row in
`digests/0101-0150.md` (0.7→0.8), and the ADR-0151–0159 rows in
`digests/0151-0200.md` (0.1→0.2).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Continuation lines in wrapped Chinese paragraphs stay as separate physical lines;
  English prose must not be merged into one line to gain readability.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1`; the mirror keeps its own version and earlier date.
- No username-bearing absolute paths occur in this batch; nothing to normalise.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`,
  `check_lexer_dfa`, `check_doc_links`, `check_context_budget`, `gen_context_map --check`,
  `gen_ai_index --check`, `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
