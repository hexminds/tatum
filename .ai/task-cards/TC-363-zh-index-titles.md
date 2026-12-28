---
task_id: TC-363
title: Restore Chinese titles in the zh-Hans ADR index
level: L1
status: Done
owner: funnyddq
created: 2026-12-15
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-363: Restore Chinese titles in the zh-Hans ADR index

## Scope

`docs/zh-Hans/adr/README.md` §3 carried 126 English titles because earlier translation
batches copied the English front-matter title into both indexes. Each index should speak the
language of the documents it points at, so the Chinese table takes the `title:` of the
same-named mirror and nothing else.

| File | Version |
| --- | --- |
| `docs/zh-Hans/adr/README.md` | 1.196→1.197 |
| `docs/development-log.md` | 0.432→0.433 |

## Design

- **Restoration, not translation.** All 233 titles are read from `docs/zh-Hans/adr/*.md`
  front matter; the script asserts the row text equals the mirror title after unescaping, so
  a human never rewords a title. Mirror files are not modified.
- Before the pass the table held 126 English titles, 53 Chinese titles truncated with `…`, and
  54 that already matched byte for byte; truncation is dropped in favour of the full mirror
  title, which is what the digest volumes have always carried.
- Markup follows the existing rows: backticks stay, a title's own pipe is escaped (`0083`), and
  the YAML quotes on `0143`–`0145` are stripped because index rows are plain text.
- Rows `0140`–`0149` have no `[摘要]` cell in either index; the row pattern handles the
  4-column form so those titles are restored too. The missing anchors are left as they are.
- `docs/adr/README.md` and both digest trees already carried titles in their own language and
  were not touched.

## Verification

- 233 of 233 rows equal the mirror front-matter title; no CJK residue check applies to the
  English index, which still has zero Chinese titles.
- Column integrity: 223 rows at five pipes plus 10 at four pipes, matching the two row shapes,
  with `0083`'s escaped pipe counted once.
- `check_docs`, `doc_version --check`, `gen_ai_index --check`, `check_context_budget --boot`
  and `git diff --check` all green.
