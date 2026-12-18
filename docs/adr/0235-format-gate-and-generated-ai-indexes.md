---
title: Enforce clang-format in the commit gate and generate the .ai indexes
adr_id: ADR-0235
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
source_of_truth: false
---

# ADR-0235 Enforce clang-format in the commit gate and generate the .ai indexes

- **Status**: Accepted
- **Date**: 2026-12-13
- **Approved**: 2026-12-13 funnyddq (user approved in that round; an L2 change, committed by this round after approval)
- **Scope**: build/toolchain (`.clang-format`, `.clang-tidy`, `tools/format.py`), the commit gate
  (`.githooks/pre-commit`), CI (`ci.yml`), generated-artifact contracts (`.ai/sessions/INDEX.md`,
  `.ai/task-cards/INDEX.md`), `docs/c-coding-style.md` §5/§9
- **Related**: `docs/c-coding-style.md` §5/§9, `docs/process/definition-of-done.md` §3,
  `docs/process/session-handoff.md` §6, TC-238 (3352606), TC-338

## 1. Background and problem

Two things surfaced in the same round, and they share a cause: **the rule existed, but no executable gate did**.

1. **Formatting has no source of truth.** `docs/c-coding-style.md` §5 prescribes indentation, braces and line width in prose, but the repository has no
   formatter configuration, so "conforming" depends on a human reading it. The actual result: 4-space indentation and Attach braces mostly agree, but line-break
   positions were all hand-made — running `clang-format` with LLVM defaults judged 120 of 137 managed files non-conforming, and
   every difference was a line-break choice, not a style disagreement. Worse, the document contradicts itself: the §5.2 example uses Attach, the §5.3 example uses
   Allman, leaving readers unable to tell which is the rule.
2. **The indexes are empty files.** TC-238 (3352606) added `.ai/sessions/INDEX.md` (claiming "214 entries, one line each") and
   `.ai/task-cards/INDEX.md` ("238 cards grouped by status"), yet in both commits their blobs are `e69de29`
   (Git's empty file). `git log --follow` shows no content since creation. At the same time
   `docs/process/session-handoff.md` §6 requires "add a line after writing a new record",
   and `docs/process/ai-workflow.md` §3 and the session-start must-read chain treat this file as the search entrance — the contract exists,
   the file does not. Hand-writing a one-line index for 324 records is also unrealistic, and the convention was never executed.

The common point: **rules kept by self-discipline fail silently**, and only when someone actually reads that file.

## 2. Decision

Both become "one source of truth + one command + one gate".

**Format**

- New `.clang-format` at the repository root: `BasedOnStyle: LLVM` + 4 spaces + `ColumnLimit: 100` +
  `BreakBeforeBraces: Attach` + `PointerAlignment: Right`. It is the only source of truth;
  `c-coding-style.md` §5 becomes explanatory documentation and states explicitly "the configuration wins on conflict".
- New `.clang-tidy` as the static-analysis baseline, with `WarningsAsErrors` left empty (advisory, non-blocking).
- New `tools/format.py` as the only entry point: `--check`, `--check --staged`, `--tidy`, with a built-in exclusion list.
- Five files are excluded: 4 generated headers (`diag_codes_table.h`, `lang_cpu_tables.h`, `lang_insn_tables.h`,
  `lang_asm_reserved.h`) and `nasm_use_pkgs.h`, which embeds NASM's `macros/*.mac` verbatim. The reason in each case is
  "the bytes themselves are the contract" (a direct corollary of ADR-0003).
- One-off reformat of 122 files (7,281+/9,827−, a net 2,546 lines removed), as a separate pure-format commit,
  not mixed with functional changes.
- Layered gates: the commit hook checks only **staged** C/H files (milliseconds, not blocking unrelated work); CI runs `--check` on everything
  and pins clang-format at 23.1.4. When staged C/H files exist but the tool is missing locally, the hook refuses the commit (exit code 2 is
  treated as a failure, not a warning).

**Indexes**

- New `tools/gen_ai_index.py` generates both `INDEX.md` files from the frontmatter of
  `.ai/sessions/**/SESSION-*.md` and the `status` field of `.ai/task-cards/TC-*.md`, with `--check` verifying staleness.
- Both indexes are declared generated artifacts: never hand-edited, and the generator is re-run after adding or removing records or cards. `session-handoff.md` §6's
  "add a line" becomes "re-run the generator".
- The generator reads and never writes: `task-cards/INDEX.md` changes no card status (continuing TC-238's constraint).
- The index header states "do not read whole, use grep to locate", keeping the 57 KB table out of the startup must-read set.

## 3. Alternatives and rejection reasons

| Option | Rejection reason |
| --- | --- |
| Write only the format script, no gate | Equivalent to the status quo: the rule still relies on self-discipline and drifts again after any reformat. |
| Run `--check` over the whole repo in the hook | Adds 3 minutes per commit, and an untouched historical file blocks unrelated commits, encouraging `--no-verify`. |
| Do not exclude generated artifacts; emit `// clang-format off` from the generators instead | Workable but more fragile: new generators easily miss it, and the miss makes the generated artifact silently red under `--check`; the script's `EXCLUDE` is an explicit list, and a miss shows up in the diff at once. |
| Use a system `apt` clang-format | The version drifts with the distribution and line breaks change with it, so the gate goes red for false reasons. Pin the version. |
| Keep maintaining the indexes by hand | 324 records and 337 cards were never hand-maintained (see §1), and there is no reason to expect otherwise. |
| Summarise the indexes weekly/monthly instead | It loses the ability to locate one specific record by date or card number, which is the only search entrance defined by `session-handoff.md` §6. |

## 4. Consequences

**Positive**

- Formatting moves from "read the prose" to "run the command": non-conformance is stopped at commit, no longer a visual comparison in review.
- `c-coding-style.md` §5.2/§5.3's self-contradiction disappears (Attach unified), and document and configuration correspond one to one.
- The search entrance the session start depends on finally has content: 324 records and 337 cards locatable by date/status.
- A stale index is blocked by hook and CI together, never silently empty again.

**Negative**

- The one-off reformat of 122 files makes `git blame` jump to this commit on those lines. Mitigation: a separate pure-format commit with
  a clear message; use `git blame -w` (ignoring whitespace) when tracing.
- The clang-format version becomes part of the source of truth: upgrading the binary equals changing the format, requiring a separate commit and a full reformat.
  This constraint is permanent.
- The hook adds one subprocess call (about 20 ms/file). Staged C/H files are usually ≤ 5, acceptable.
- The two indexes total about 110 KB, the largest text files in the repository. They are not must-read, but anything other than `grep`
  (opening them in an editor, say) gets slower.
- The generator's body extraction relies on two historical frontmatter spellings and the "this round…" section naming, a soft convention over old records;
  a new record with neither `topic` nor a `this round*` section gets an empty body column.

## 5. Review triggers

Re-evaluate this decision when any condition holds:

- One format-decision disagreement where the local hook is green and CI is red (the version or configuration is unstable).
- The `EXCLUDE` list in `tools/format.py` needs changing more than twice in one quarter (the generated-artifact boundary is drifting,
  and generators should emit `clang-format off` themselves).
- Index size passes 200 KB, or index generation takes over 5 seconds (the search entrance needs a different data structure).
- A clang-format major version upgrade (currently 23.1.4).

## 6. Grounds

- `docs/c-coding-style.md` §5, §9 (rewritten here)
- `.clang-format`, `.clang-tidy`, `tools/format.py`, `tools/gen_ai_index.py`
- `.githooks/pre-commit`, `.github/workflows/ci.yml`, `.github/workflows/docs-ci.yml`
- TC-238 commit `3352606` (adding the two empty INDEX files), the matching entries in `docs/development-log.md`
- ADR-0003 (generated artifacts are never hand-edited), ADR-0008 (task-card gates)
