---
task_id: TC-354
title: ADR English translation batch 17 (0160-0169)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-354: ADR English translation batch 17 (0160-0169)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English. The corresponding
`docs/zh-Hans/adr/` mirrors remain untouched.

| File | Version |
| --- | --- |
| `0160-amx-complex-tf32.md` | 0.2→0.3 |
| `0161-amx-avx512.md` | 0.1→0.2 |
| `0162-asm86-rom-byte-identical.md` | 0.2→0.3 |
| `0163-asm86-v2-compat-profile.md` | 0.1→0.2 |
| `0164-avx512-evex-tail.md` | 0.1→0.2 |
| `0165-sha512-sm3-sm4.md` | 0.1→0.2 |
| `0166-rao-int.md` | 0.1→0.2 |
| `0167-nasm-aliases-movsxd.md` | 0.1→0.2 |
| `0168-empty-data-and-standalone-oprefix.md` | 0.4→0.5 |
| `0169-future-isa-msr-and-bitrev.md` | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` (1.190→1.191) and
`docs/zh-Hans/adr/README.md` (1.187→1.188), and the ADR-0160–0169 rows in
`digests/0151-0200.md` (0.2→0.3).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Continuation lines in wrapped Chinese paragraphs stay as separate physical lines;
  English prose must not be merged into one line to gain readability.
- A block's equal total line count does not guarantee equal per-line shape: internal
  bullet continuation splits are checked line-by-line and corrected by hand.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim; `**...**`
  spans are kept intact when re-wrapping.
- English gets `version + 0.1`; the mirror keeps its own version and earlier date.
- No username-bearing absolute paths occur in this batch; nothing to normalise.

## Verification

- Structure comparison against each mirror (line count and per-line shape), plus checks
  for CJK residue, version values, username paths and backtick parity.
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`,
  `check_lexer_dfa`, `check_doc_links`, `check_context_budget`, `gen_context_map --check`,
  `gen_ai_index --check`, `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
