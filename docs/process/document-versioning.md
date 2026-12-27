---
title: Document Versioning and the Commit Lock
doc_id: PROC-DOCVER
version: 0.13
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# Document Versioning and the Commit Lock

> The authoritative conventions are in [`docs/index.md`](../index.md) §4 (frontmatter) and [`../index.md`](../index.md) §1, §4. This file explains the **semantics** of the version, the bump rules, and the "commit lock" enforced by `tools/doc_version.py`.

## 1. Version Semantics

The frontmatter `version` is **the document's own content version** — not a software version, and not a substitute for a commit hash.

- Format `x.y`, two integers, starting at `0.1`.
- Each **substantive change** increments `y` (`0.1` → `0.2`) and leaves `x` alone.
- There is no `1.0` threshold: these documents evolve with the implementation, so `1.0` would only be a one-off ceremony. When a document needs to say "this is frozen", use `status: Deprecated` and point at its replacement.
- **Document lock vs product SemVer**: frontmatter `version` (`0.1 -> 0.2`) is a document commit lock only; toolchain release versions are tracked independently via `CMakeLists.txt` (`project(tatum VERSION 0.1.0)`) and `CHANGELOG.md` using SemVer (`MAJOR.MINOR.PATCH`).

## 2. What Counts as a Substantive Change

| Change | Bump version | Update `last_reviewed` |
| --- | --- | --- |
| Conclusions, rules, boundaries, invariants change | Required | Required |
| Numbers change (case counts, form counts, check counts) | Required | Required |
| Sections or entries added/removed | Required | Required |
| Table rows added, list items added | Required | Required |
| Typos, punctuation, line-break adjustments | Required (see §3) | Required |
| Only the frontmatter's `version` and `last_reviewed` change | Not applicable | Not applicable |

§3 explains why even a typo bump is required — it is a deliberate trade-off.

## 3. Why There Is No Major/Minor Distinction

This project does not distinguish "substantive/non-substantive", for one reason: **judging "is it substantive" is itself a source of disagreement**, and a gate must be machine-decidable. If "non-substantive changes need no bump" were allowed, any body change could call itself non-substantive, the version number would immediately lose its meaning as "the content changed", and the commit lock would be decoration.

The cost is that version numbers climb faster than the content. That is acceptable: readers only need to know "this document differs from the last one I saw"; the specifics are `git log -p`'s job.

## 4. Exemptions

| Object | Reason for exemption |
| --- | --- |
| [`docs/test-cases.md`](../test-cases.md) | Generated artifact; the header is emitted by `tools/gen_test_docs.py`, and hand edits are overwritten by the next generation |
| [`docs/diagnostics.md`](../diagnostics.md) | Generated artifact; the header is emitted by `tests/gen_diag_codes.py`; likewise exempt from version bumps |
| [`docs/adr/0000-template.md`](../adr/0000-template.md) | Template whose `adr_id` is a placeholder |
| `docs/superpowers/**` | Historical records of standalone plans, append-only, outside the controlled document set |
| `docs/zh-Hans/**` | Chinese translation mirror; its `version` and `last_reviewed` always copy the English source, never bumped independently — `EXEMPT_DIRS` in `tools/doc_version.py` |

A document under `docs/zh-Hans/` carries no independent version history. When it is edited (for example to apply a reference remap), copy the corresponding English source's `version:` and `last_reviewed:` values verbatim — never increment the mirror's own version. The English source is the single point of version truth; `EXEMPT_DIRS` (`zh-Hans`) keeps the mirror out of the commit lock.

If a generated artifact's content changes because cases were added or removed, its `version` comes from a generator constant; change the generator rather than the document ([`../index.md`](../index.md) §1.4).

## 5. The Commit Lock (`tools/doc_version.py`)

```sh
python tools/doc_version.py --check     # commit lock: body changed but version did not → exit code 1
python tools/doc_version.py --bump docs/high-level-design.md   # auto +0.1 and refresh the date
```

Implementation: compare the old version in `HEAD` with the working-tree file.

- The file does not exist in `HEAD` (new document) → no bump required.
- The body (the part after the frontmatter) changed while `version` did not → error.
- Only the frontmatter changed and `version` did change → pass.
- Outside a git repository (e.g. an unpacked source archive) → print `skipped` and exit 0.

## 6. Relation to the Hooks

`.githooks/pre-commit` runs:

1. `python tools/verify.py --docs-only` (the full 7-gate T0 suite: `check_docs`, `mirror_parity`,
   `gen_test_docs --check`, `doc_version --check`, `gen_ai_index --check`, `check_context_budget`,
   and `check_context_budget --boot`)
2. `python tools/format.py --check --staged` (formatting check on staged C/H files)

Any failure rejects the commit. The hook is **local** configuration (`git config core.hooksPath
.githooks`) and must be installed once after cloning; commits made without the hook should still run
the commands in [`definition-of-done.md`](definition-of-done.md) §3 manually.

Document versions are not bumped in bulk because "many files changed" — each document is judged on its
own.

## 7. Review

`last_reviewed` means "the last date someone read this and confirmed it still holds", not "the last
date it was edited". Review and update only the date in these cases: the related implementation changed
but the description is still correct; a referenced section number changed.
