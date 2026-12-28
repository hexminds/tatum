---
task_id: TC-360
title: ADR English translation batch 23 (0220-0229)
level: L1
status: Done
owner: funnyddq
created: 2026-12-15
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-360: ADR English translation batch 23 (0220-0229)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, leaving each
`docs/zh-Hans/adr/` mirror untouched. This batch covers the linker's platform stages and
the archiver series: ELF64 static/dynamic linking, Mach-O 64 with libSystem and ad-hoc
signing, the three 32-bit formats, 16-bit OMF with MZ/COM, the 32-bit OMF writer and its
PE32 consumer, `tatum-ar` creation and incremental operations, the charter capability
calibration, and `LOC=11`/`LOC=3` far pointers.

| File | Version |
| --- | --- |
| `0220-elf64-linking.md` | 0.2→0.3 |
| `0221-macho64-linking.md` | 0.1→0.2 |
| `0222-32bit-linking.md` | 0.1→0.2 |
| `0223-omf-dos-linking.md` | 0.11→0.12 |
| `0224-omf32-writer.md` | 0.2→0.3 |
| `0225-omf32-linking.md` | 0.1→0.2 |
| `0226-ar-archive-writer.md` | 0.1→0.2 |
| `0227-ar-incremental.md` | 0.1→0.2 |
| `0228-charter-capability-calibration.md` | 0.2→0.3 |
| `0229-omf-far-pointers.md` | 0.1→0.2 |

## Design

- Data rows, byte tables, diagnostic codes, directive names and source paths are copied
  verbatim from the mirror; only prose is translated.
- Block boundaries, blank-line placement, heading levels, fence/table rows and item
  counts match the mirror. `0223` mixes pre-batch `### D1`–`### D6` sections with eight
  `### D7`–`### D14` "added 2026-12-11" sections whose bullets open with a bold lead-in;
  `0228` is a pure-document ADR with prose-only sections and no `### Dx` headings.
- `0223` carries the `LIDATA` literal-block wording and the OMF record tag list, and
  `0226`/`0227` carry fenced `tatum-ar` usage bodies; fence bodies keep their line count
  and stay ASCII apart from the documented placeholders.
- Inline code spans follow the mirror's markup: where the mirror writes a token bare
  (`FIXUPP` in `0223` D12, `SEGDEF` in `0225`'s background), the English keeps it bare,
  so per-block backtick counts stay equal.
- English front-matter `version:` is the mirror version + 0.1, incremented as a string on
  the minor component (0.11→0.12, 0.2→0.3).
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md` and
  `docs/adr/digests/0201-0232.md`; versions are bumped 1.196→1.197, 1.193→1.194 and
  0.7→0.8 respectively.

## Verification

- Mirror-exact parity on line count, block count, indent width, table column count and
  item counts for all ten files; backtick and bold-marker counts equal per block.
- No CJK residue or full-width punctuation, no username paths, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  `gen_test_docs --check`, `gen_ai_index --check`, the generated-table/lexer/diagnostic
  checks, `check_context_budget --boot` and `git diff --check`.
