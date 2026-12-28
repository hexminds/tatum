---
task_id: TC-361
title: ADR English translation batch 24 (0230-0233, 0235)
level: L1
status: Done
owner: funnyddq
created: 2026-12-15
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-361: ADR English translation batch 24 (0230-0233, 0235)

## Scope

Translate the last five Chinese ADR bodies in `docs/adr/` into English, leaving each
`docs/zh-Hans/adr/` mirror untouched. This batch closes the governance tail: OMF 32-bit
segment-base relocations at `LOC=13`, the MASM dialect completion plan, the documentation
index architecture governance ADR, semantic document names, and the clang-format gate that
generates the `.ai` indexes.

| File | Version |
| --- | --- |
| `0230-omf-seg32-loc13.md` | 0.1→0.2 |
| `0231-masm-completeness.md` | 0.1→0.2 |
| `0232-docs-index-architecture.md` | 0.3→0.4 |
| `0233-doc-names-no-numbering.md` | 0.2→0.3 |
| `0235-format-gate-and-generated-ai-indexes.md` | 0.2→0.3 |

## Design

- `0235` has no `docs/zh-Hans/adr/` mirror, so its own pre-translation body is snapshotted
  to `temp/0235-orig.md` and serves as the structural baseline; the other four compare
  against their mirrors as usual.
- Data rows, filename tables, record names, field names and source paths are copied
  verbatim; only prose is translated.
- Block boundaries, blank-line placement, heading levels, table rows and item counts match
  the baseline. `0230` and `0231` carry a wide table; `0232` is prose-only after §3.
- Inline code spans follow the baseline markup: front-matter titles stay bare (no backticks)
  while the `# ADR-0NNN` heading keeps them, and where the mirror writes a token bare the
  English keeps it bare so per-block backtick counts stay equal.
- English front-matter `version:` is the mirror version + 0.1 on the minor component;
  `0235` bumps 0.2→0.3 against its own previous value.
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md`,
  `docs/adr/digests/0201-0232.md` (0230–0232) and `docs/adr/digests/0233-0282.md` (0233);
  versions go 1.197→1.198, 1.194→1.195, 0.8→0.9 and 0.2→0.3.

## Verification

- Mirror-exact parity on line count, block count, indent width, table column count and
  item counts for the four mirrored files, and snapshot parity for `0235`; backtick and
  bold-marker counts equal per block.
- No CJK residue or full-width punctuation, no username paths, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  `gen_test_docs --check`, `gen_ai_index --check`, the generated-table/lexer/diagnostic
  checks, `check_context_budget --boot` and `git diff --check`.
