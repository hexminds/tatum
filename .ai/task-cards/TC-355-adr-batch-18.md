---
task_id: TC-355
title: ADR English translation batch 18 (0170-0179)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-355: ADR English translation batch 18 (0170-0179)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, preserving each
`docs/zh-Hans/adr/` mirror untouched. This batch is the APX stack / integer
promotion series (EVEX map4, REX2, EGPR, NDD roles and lazy-immediate forms).

| File | Version |
| --- | --- |
| `0170-apx-push2-pop2-prelude.md` | 0.3→0.4 |
| `0171-apx-rex2-push-pop.md` | 0.2→0.3 |
| `0172-apx-egpr.md` | 0.2→0.3 |
| `0173-movsx-movzx-r16-dest.md` | 0.2→0.3 |
| `0174-apx-integer-nf-add.md` | 0.2→0.3 |
| `0175-apx-add-three-operand-nd.md` | 0.1→0.2 |
| `0176-apx-add-immediate-shapes.md` | 0.3→0.4 |
| `0177-apx-rex2-egpr-auto.md` | 0.1→0.2 |
| `0178-apx-arith-batch5.md` | 0.1→0.2 |
| `0179-apx-unary-shift-batch6.md` | 0.1→0.2 |

## Design

- Data rows, byte tables, diagnostic codes, register names and source paths are
  copied verbatim from the mirror; only prose is translated.
- Blank-line placement, block boundaries, heading levels, fence/table rows and
  bullet (including numbered-list) counts match the mirror line for line. A
  heading joined to its bullets without a blank line in the mirror stays joined.
- English front-matter `version:` is the mirror version + 0.1. Titles holding a
  colon are quoted in YAML.
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md`
  and `docs/adr/digests/0151-0200.md`; versions are bumped 1.191→1.192,
  1.188→1.189 and 0.3→0.4 respectively.

## Verification

- Mirror-exact parity on line count, block count and marks (fence/table/heading/
  bullet) for all ten files.
- No CJK residue, no username paths, even backtick parity, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  generated-table/lexer/link/context-budget checks and `git diff --check`.
