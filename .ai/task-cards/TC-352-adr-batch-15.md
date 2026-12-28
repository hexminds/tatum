---
task_id: TC-352
title: ADR English translation batch 15 (0140-0149)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-352: ADR English translation batch 15 (0140-0149)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English. The corresponding
`docs/zh-Hans/adr/` mirrors remain untouched.

| File | Version |
| --- | --- |
| `0140-avx512-fp16-nonconvert-leftovers.md` | 0.3→0.4 |
| `0141-hint-nop-family.md` | 0.3→0.4 |
| `0142-xsave64-movrs-prefetch-small.md` | 0.3→0.4 |
| `0143-nasm-vex-prefix.md` | 0.4→0.5 |
| `0144-avx-vnni-vex-family.md` | 0.4→0.5 |
| `0145-zero-extending-partial-vector-copy.md` | 0.4→0.5 |
| `0146-avx512-fp16-nonconvert-second.md` | 0.3→0.4 |
| `0147-fp16-getmant-compare.md` | 0.2→0.3 |
| `0148-avx10-2-saturating-conversions.md` | 0.2→0.3 |
| `0149-hint-nop-first-half.md` | 0.2→0.3 |

Also: the master-table rows in `docs/adr/README.md` (1.188→1.189) and
`docs/zh-Hans/adr/README.md` (1.185→1.186), plus the matching rows in
`digests/0101-0150.md` (0.6→0.7, ADR-0140–0149).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1`; the mirror keeps its own version and earlier date.
- The one username-bearing absolute path in ADR-0142 is written as
  `~/AppData/Local/Programs/NASM/nasmdoc.pdf` in the English fact source, per
  `docs/reference/sources.md` §1 rule 5.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`,
  `check_lexer_dfa`, `check_doc_links`, `check_context_budget`, `gen_context_map --check`,
  `gen_ai_index --check`, `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
