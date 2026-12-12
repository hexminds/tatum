---
title: Generated artifacts must come from their generator, byte for byte
adr_id: ADR-0003
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0003 Generated artifacts must come from their generator, byte for byte

- **Status**: Accepted
- **Date**: 2026-11-15 (recorded retrospectively)
- **Scope**: `src/lang_insn_tables.h`, `src/lang_cpu_tables.h`, `docs/test-cases.md`, the lexer DFA outputs, `docs/web/img/*.svg`
- **Related**: `docs/index.md` §1.4

## 1. Background and problem

Several things in the repository are produced by scripts: the instruction and CPU table headers, the test-case document, the lexer DFA's JS/SVG/corpus, and the website diagrams. Once a generated artifact is edited by hand, the next generation overwrites the edit, or else the generator and the artifact stay inconsistent for a long time — in both cases "what you think you changed" and "what the code does" diverge.

The question was whether generated artifacts may be fine-tuned by hand, and how consistency is guaranteed.

## 2. Decision

Generated artifacts are **produced only by their generator** and match it byte for byte; each generator has a check script that the verification matrix enforces. To change a requirement, change the source (data file or generator) and regenerate; never edit the artifact directly.

| Artifact | Generator | Check |
| --- | --- | --- |
| `src/lang_insn_tables.h`, `src/lang_cpu_tables.h` | `tools/gen_insn_tables.py`, `tools/gen_cpu_tables.py` | `tests/check_insn_tables.py` |
| `docs/test-cases.md` | `tests/gen_test_docs.py` | `--check` |
| `docs/web/js/lexer-dfa.js`, `tests/lexer_diff/corpus.json`, `docs/img/lexer-dfa.svg`, `syntax-v0.1.md` §2.5 AUTOGEN | `tools/gen_lexer_dfa.py` | `tests/check_lexer_dfa.py` |
| `docs/web/img/*.svg` | `tools/render_web_diagrams.py` | `git diff` after re-rendering |

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Allow hand-tuning of generated artifacts | Lost on the next generation; or, if generation stops, the artifact drifts from the generator unnoticed |
| Do not track artifacts, generate at build time | Users would need Python and generation-time dependencies; code review could not see table content, so diffs lose their meaning |
| Rely on review discipline without check scripts | Discipline is not executable; when artifact and generator disagree a reviewer cannot confirm byte for byte |

## 4. Consequences

**Positive**

- Table content is reviewable, diffable and traceable; an artifact out of step with its generator shows up immediately in CI or locally.
- Idempotence defects in a generator are also caught by `--check` along the way.

**Negative**

- Changing one data row becomes four steps — change data, generate, run the check, commit — slower than editing by hand.
- Generators become a critical path: a generator bug blocks every related batch.
- Adding metadata such as frontmatter to a generated artifact requires changing the generator, not the file (see ADR-0003 and how this batch handled the frontmatter rework).

## 5. Review triggers

- Content appears that the generator cannot express but that must ship, forcing a "hand-edit only" situation.
- A check script's runtime exceeds an acceptable threshold and it is skipped in practice.
- Generator and artifact twice or more pass the check while being semantically wrong (the check compares bytes only and cannot verify semantic correctness).

## 6. Basis

- `docs/index.md` §1.4 artifact-to-generator table.
- The implementations of `tests/gen_test_docs.py`, `tests/check_insn_tables.py` and `tests/check_lexer_dfa.py`.
