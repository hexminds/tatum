---
title: Translate ADR 0030-0039 to English
card_id: TC-341
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
confirmed: 2026-12-13
completed: 2026-12-13
---

# TC-341 Translate ADR 0030-0039 to English

## Goal

Batch 4 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. These ten are the
performance/memory scaling series that follows the 80386 work — pre-existing encoding/listing
cleanups, the correctness-gap closures, encoding-length selection, the scaling work for name
lookup, listing cross-references and `#const` scope lookup, then relaxation pass merge, text
interning, slice aliasing and multi-error recovery.

## Scope

| File | Lines | Version |
| --- | --- | --- |
| `0030-small-fixes.md` | 92 | 0.3→0.4 |
| `0031-correctness-gaps.md` | 149 | 0.3→0.4 |
| `0032-length-optimization.md` | 124 | 0.3→0.4 |
| `0033-name-lookup-scaling.md` | 85 | 0.2→0.3 |
| `0034-listing-xref-scaling.md` | 88 | 0.2→0.3 |
| `0035-const-scope-lookup.md` | 98 | 0.2→0.3 |
| `0036-relax-pass-merge.md` | 91 | 0.2→0.3 |
| `0037-text-interning.md` | 90 | 0.2→0.3 |
| `0038-slice-aliasing.md` | 88 | 0.2→0.3 |
| `0039-multi-error-recovery.md` | 153 | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` (1.175→1.176) and the matching rows in
`digests/0001-0050.md` (0.4→0.5).

## Rules applied

- **Structure is copied, words are not.** Every file keeps its mirror's exact line count, heading
  levels, code fences, bullet markers (including nested and continuation indents), table rows and
  blank-line positions. Line breaks that exist only to wrap a long Chinese sentence are reproduced
  at the same physical position.
- **Identifiers, hex byte strings and numbers are carried over unchanged** — 0033/0034/0035 are
  measurement records (label/iteration/entry counts and timings) and stay as digits, only the prose
  around them changes language.
- **Error messages, code blocks and quoting stay verbatim**: the diagnostic strings and C snippets
  in 0031/0038/0039 are untouched.
- **Version and date tokens differ by design**: English gets `version + 0.1` and
  `last_reviewed: 2026-12-13`; the mirror keeps its own version and earlier date.
- Markdown-hard characters in prose are left as they were; frontmatter `title:` values are
  double-quoted — required for the two colon titles (`0030` `seg:off`, `0039`, since an unquoted
  `title: …: …` breaks `docs:build`) and applied to the rest for safety (only `0035` and `0036`
  stay unquoted).

## Verification

- Structure comparison against each mirror: line counts equal, per-line shape equal (blank /
  heading level / fence / table / bullet / numbered / quote / text) for all ten files.
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- No C, header or test change: documentation only.

## Notes

- `docs/zh-Hans/adr/` is untouched. Zero mirror typos were found this batch, so — unlike 0010-0019 —
  there is no defect fix riding along.
- References to the ADR-0233 baseline documents use their semantic names (no `03-`/`07-` numeric
  prefixes) in these ten files.
- 41 of 236 ADRs are now English.
