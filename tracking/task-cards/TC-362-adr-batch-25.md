---
task_id: TC-362
title: ADR English translation batch 25 (0068, 0127) and program closure
level: L1
status: Done
owner: funnyddq
created: 2026-12-15
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-362: ADR English translation batch 25 (0068, 0127) and program closure

## Scope

Finish the ADR English translation program: `0068-number-overflow-mode.md` and
`0127-change-level-glossary.md` are the last two Chinese bodies in `docs/adr/`. Both predate
the batch series and were already translated in substance, so this batch clears the residual
Chinese notation and brings their inline markup back into mirror parity.

| File | Version |
| --- | --- |
| `0068-number-overflow-mode.md` | 0.6→0.7 |
| `0127-change-level-glossary.md` | 0.4→0.5 |

## Design

- Both files have `docs/zh-Hans/adr/` mirrors of identical length (147 and 74 lines), and both
  were already English prose apart from seven Chinese tokens; the work is fragment-level, not
  a re-translation.
- `0068` §4 labels the four rejected options `甲`/`乙`/`丙′`/`丁`. Following the existing
  precedent in `0100-warning-error-policy.md` (`- **A: …**` … `- **E: …**`), they become
  `A`/`B`/`C′`/`D`, and the status line's `funnyddq chose "丙"` becomes `chose "C"`.
- `0127` carried two parenthetical Chinese glosses — `change level (变更级别)` and
  `Use "change grade" (变更等级)` — which are dropped; the term row keeps its `L0`–`L3` value
  range and the alternative row keeps its contrast.
- `0068`'s front-matter `title:` loses its backticks (the mirror writes `--number-overflow`
  bare, matching the rule recorded for `0230`/`0235`), and the status line writes `error` and
  `warn` bare as the mirror does, so per-block backtick counts fall from 8 to the mirror's 4.
  The `# ADR-0068` heading keeps its two backticks, as the mirror's heading does.
- Index rows: `docs/adr/README.md` already carried the English title for `0068`, and the
  `0051-0100` / `0101-0150` digest volumes already carried both; only
  `docs/zh-Hans/adr/README.md` still had the Chinese `0068` title. It is replaced and that
  file goes 1.195→1.196. The two digest volumes carry no title change, so their versions stay.
- `docs/development-log.md` gains the program-closure entry and goes 0.431→0.432.

## Verification

- Mirror-exact parity on line count, block count, indent width, table column count, bullet and
  table-row counts; backtick and bold-marker counts equal per file and per block.
- No CJK residue or full-width punctuation in either English file; versions are +0.1 on the
  minor component.
- Full documentation gates including `check_docs`, `doc_version --check`,
  `gen_test_docs --check`, `gen_ai_index --check`, the generated-table/lexer/diagnostic
  checks, `check_context_budget --boot` and `git diff --check`.
