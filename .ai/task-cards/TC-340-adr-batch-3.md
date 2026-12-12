---
title: Translate ADR 0020-0029 to English
card_id: TC-340
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
confirmed: 2026-12-13
completed: 2026-12-13
---

# TC-340 Translate ADR 0020-0029 to English

## Goal

Batch 3 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. These ten are the 80386 completion
series and its immediate afterthoughts — 32-bit operands, the 386 additions, CR/DR/TR, 32-bit
addressing, `bits 32`, short-form selection, the 286 system family, far-pointer symbols, the
listing xref appendix, and the `reg_lookup` performance work.

## Scope

| File | Lines | Version |
| --- | --- | --- |
| `0020-386-32bit-operand-size.md` | 206 | 0.4→0.5 |
| `0021-386-new-instructions.md` | 170 | 0.4→0.5 |
| `0022-control-debug-test-registers.md` | 231 | 0.4→0.5 |
| `0023-32bit-addressing.md` | 213 | 0.4→0.5 |
| `0024-bits-32.md` | 263 | 0.5→0.6 |
| `0025-short-form-selection.md` | 108 | 0.3→0.4 |
| `0026-sys-286-family.md` | 123 | 0.4→0.5 |
| `0027-far-pointer-symbol.md` | 143 | 0.3→0.4 |
| `0028-listing-symbols-xref.md` | 117 | 0.2→0.3 |
| `0029-perf-reg-lookup.md` | 111 | 0.2→0.3 |

Also: the master-table rows in `docs/adr/README.md` (1.174→1.175) and the matching rows in
`digests/0001-0050.md` (0.3→0.4).

## Rules applied

- **Structure is copied, words are not.** Every file keeps its mirror's exact line count, heading
  levels, code fences, bullet markers (including nested and continuation indents), table rows and
  blank-line positions. Line breaks that exist only to wrap a long Chinese sentence are reproduced
  at the same physical position.
- **Identifiers, hex byte strings and numbers are carried over unchanged** — the byte tables in
  0020/0021/0023/0024 are measurement records, not prose.
- **Error messages, code blocks and quoting stay verbatim**: `unsupported instruction 'shld'`,
  `address register must be bx, bp, si or di`, `32-bit output is not implemented yet; use bits 16
  or bits 64`, the C snippets in 0020/0022 and the NASM listings in 0024/0027 are untouched.
- **Version and date tokens differ by design**: English gets `version + 0.1` and
  `last_reviewed: 2026-12-13`; the mirror keeps its own version and `2026-12-01`/`2026-11-19`.
- Markdown-hard characters in prose are left as they were; frontmatter `title:` values containing a
  colon are double-quoted (`0029`), the rest are not.

## Verification

- `tools/../` structure comparison against each mirror: line counts equal, per-line shape equal
  (blank / heading level / fence / table / bullet / numbered / quote / text) for all ten files.
- Multiset comparison of hex byte strings, Markdown link targets and inline code spans: only
  translated placeholders and the version/date tokens differ, plus two artefacts of the
  pre-existing line wrap in 0020 §D8 and 0024 §7.3 (an inline span that straddles a line break is
  paired differently once the words on either side change length).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- No C, header or test change: documentation only.

## Notes

- `docs/zh-Hans/adr/` is untouched. Zero mirror typos were found this batch, so — unlike 0010-0019 —
  there is no defect fix riding along.
- 0026 carries a historical correction in §6 (`0.2`, "the gap list never checked the hand-written
  dispatch table"); the English keeps the mistake and the correction side by side, as the mirror
  does. It is the clearest case in this batch of "append-only means the wrong version stays
  readable".
- 0024 is the longest file in the batch and the only one whose mirror ends with a trailing blank
  line; the English copy ends the same way so the line counts match exactly (263 both).
