---
title: Translate ADR 0040-0049 to English
card_id: TC-342
level: L1
status: Done
owner: funnyddq
created: 2026-12-13
confirmed: 2026-12-13
completed: 2026-12-13
---

# TC-342 Translate ADR 0040-0049 to English

## Goal

Batch 5 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. These ten are the NASM
preprocessor-parity cluster and the object-format series — `.nolist` and silent `%undef`, the
32-bit register-availability check, `vmovq` WIG encoding, 3DNow! suffix encoding, `prefetchw`
feature bits, Win64 COFF output, the symbol `type` directive, Mach-O 64 output, 32-bit object
formats, and the `lang macro` parity decisions.

## Scope

| File | Lines | Version |
| --- | --- | --- |
| `0040-preproc-nasm-parity.md` | 69 | 0.3→0.4 |
| `0041-32bit-register-availability-check.md` | 102 | 0.3→0.4 |
| `0042-vmovq-wig-encoding.md` | 113 | 0.3→0.4 |
| `0043-3dnow-suffix-encoding.md` | 132 | 0.4→0.5 |
| `0044-prefetchw-feature-bits.md` | 80 | 0.4→0.5 |
| `0045-win64-coff-output.md` | 115 | 0.4→0.5 |
| `0046-symbol-type-directive.md` | 125 | 0.3→0.4 |
| `0047-macho64-output.md` | 142 | 0.3→0.4 |
| `0048-32bit-object-formats.md` | 138 | 0.3→0.4 |
| `0049-lang-macro-parity-decisions.md` | 110 | 0.2→0.3 |

Also: the master-table rows in `docs/adr/README.md` (1.176→1.177) and the matching rows in
`digests/0001-0050.md` (0.5→0.6).

## Rules applied

- **Structure is copied, words are not.** Every file keeps its mirror's exact line count, heading
  levels, code fences, bullet markers (including nested and continuation indents), table rows and
  blank-line positions. Line breaks that exist only to wrap a long Chinese sentence are reproduced
  at the same physical position.
- **Identifiers, hex byte strings and numbers are carried over unchanged** — 0042/0043 are
  encoding records (opcode bytes, `kind=10`) and the object-format set (0045–0048) keeps its field
  names, register lists and relocation kinds verbatim; only the prose around them changes language.
- **Error messages, code blocks and quoting stay verbatim**: the encoding tables, feature-bit
  names and object-format identifiers are untouched.
- **Version and date tokens differ by design**: English gets `version + 0.1` and
  `last_reviewed: 2026-12-13`; the mirror keeps its own version and earlier date.
- Only the `0049` frontmatter title is double-quoted — it carries a colon, and an unquoted
  `title: …: …` breaks `docs:build`. The other nine titles stay unquoted.

## Verification

- Structure comparison against each mirror: line counts equal, per-line shape equal (blank /
  heading level / fence / table / bullet / numbered / quote / text) for all ten files.
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- No C, header or test change: documentation only.

## Notes

- `docs/zh-Hans/adr/` is untouched. No mirror typos were found this batch, so — unlike 0010–0019 —
  there is no defect fix riding along.
- References to the ADR-0233 baseline documents use their semantic names (no numeric prefixes) in
  these ten files.
- 51 of 236 ADRs are now English.
