---
title: Definition of Done (DoD)
doc_id: PROC-DOD
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# Definition of Done (DoD)

> This file is the **sole source** for completion criteria; [`AGENTS.md`](../../AGENTS.md) §2 keeps
> only a quick reference. It breaks "all satisfied" into a checklist that can be ticked one item at a
> time and pointed at a concrete command, and lists the most common forms of fake completion.

## 1. Three DoD Levels

| Level | Applies to | Who judges |
| --- | --- | --- |
| Task level | A single task card / a single instruction batch | The executor self-checks |
| Batch level | The complete change behind one commit | The executor self-checks + gate scripts |
| Stage level | One task group in [`docs/plan/roadmap.md`](../plan/roadmap.md) (e.g. B2.5, C3) | User acceptance + rewrite of [`development-status.md`](../development-status.md) |

## 2. Task-level Checklist

- [ ] Change is complete and `git diff` contains no files unrelated to the task
- [ ] The mandatory verification for the matching row of [`../testing.md`](../testing.md) §1.1 was run
      (not just "ran ctest")
- [ ] New or changed behavior has tests; bug fixes have a case that reproduces the original problem
- [ ] No new compiler warnings (`grep -ci warning <build log>` matches the baseline)
- [ ] Generated artifacts were regenerated when touched, and the matching `--check` was run
- [ ] Documents are in sync: specification / design / [`development-status.md`](../development-status.md)
      / [`development-log.md`](../development-log.md)
- [ ] This round's new reusable practical pitfalls were synced to
      [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md)(write "none" if there are none)
- [ ] Open items are written into the status "open items" table, not left only in the conversation

## 3. Batch-level Checklist (Before Committing)

```sh
# 1. Document, index and context-budget gates (the hook runs all of these automatically)
python tests/check_docs.py --selftest
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
python tools/gen_ai_index.py --check
python tools/check_context_budget.py
python tools/check_context_budget.py --boot

# 2. Generated-artifact consistency
python tests/check_doc_cpu_names.py
python tests/check_insn_tables.py
python tests/check_lexer_dfa.py

# 3. Source formatting (the hook checks only staged files; after a wide edit run the full sweep)
python tools/format.py --check

# 4. Whitespace and line endings
git diff --check
```

Build and test (when code or data changed):

```sh
unset https_proxy http_proxy      # duplicated-in-case proxy vars injected by the host break MSBuild
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure

unset PYTHONPATH                  # the host's safe-delete shim makes unit_python fail spuriously
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

- [ ] Debug and Release are both fully green, and the case count matches the current baseline recorded
      in [`development-status.md`](../development-status.md)
- [ ] Build logs have zero warnings
- [ ] The commit message carries a `type(scope):` prefix and a number anchor

## 4. Stage-level Checklist

- [ ] Every acceptance criterion for that task group in [`docs/plan/roadmap.md`](../plan/roadmap.md) has
      measured evidence
- [ ] [`development-status.md`](../development-status.md) was rewritten in full (not appended to), with
      key numbers measured by command
- [ ] The matching entries in the known-gap table of [`syntax-v0.1.md`](../syntax-v0.1.md) §9.7 are
      deleted or updated
- [ ] User acceptance passed; failed items return to "open items" rather than being marked complete

## 5. Six Kinds of Fake Completion

1. **Running only the relevant tests.** [`../testing.md`](../testing.md) §1.1 requires the full
   Debug/Release ctest unless the change is genuinely documentation-only.
2. **Running only one configuration.** Release has its own `NDEBUG` path, so green Debug does not imply
   green Release.
3. **Editing a generated artifact without regenerating.** The next generation overwrites it and
   `--check` turns red.
4. **Changing expected values to make tests green.** Explicitly forbidden by
   [`tdd-policy.md`](tdd-policy.md) §8; fix the implementation or record it as a known deviation.
5. **Documenting "implemented" with no matching gate or Golden.** These slip through review most easily
   because the tests really are green.
6. **Leaving open items in the conversation.** The next session cannot read them, so they vanish
   ([`AGENTS.md`](../../AGENTS.md) §8, "leaving open items in the chat instead of writing them into
   status / log").

## 6. Closing the Loop with DoR

DoR item 4 requires the verification method to be fixed before starting, and DoD §2 closes the work
with the same method. Both point at the same commands so that "the verification planned at the start"
and "the verification run at the end" are not different things.

## 7. Test Result Report Format

Report with the following fields after every code change (documentation-only changes use the same
format, with "test results" meaning the relevant document checks). This is the sole source for the
report format.

- What changed: the problem solved or the feature implemented.
- Scope: the modules and files involved.
- New tests: the test cases added or modified.
- Commands run: the build and test commands actually executed.
- Test results: pass count, fail count, and related information.
- Open items: unresolved problems or tests not run.

Never fabricate test records or test results. The numbers in the report, in the task card's "actual
changes / deviations", and in the `.ai/sessions/` handoff record must agree.
