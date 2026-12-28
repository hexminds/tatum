---
task_id: TC-356
title: ADR English translation batch 19 (0180-0189)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-356: ADR English translation batch 19 (0180-0189)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, preserving each
`docs/zh-Hans/adr/` mirror untouched. This batch is the APX REX2 expansion series
(`mov`/`jmp`/`call`, legacy `push`/`pop`, the `M0=1` 0F map, unary/shift,
`lea`/`bt`/`shld`/`shrd`, segment-register `push`/`pop`, and the 32-bit / 8-16-bit
EGPR name batches closing with the `bt` EVEX/NF gap closure).

| File | Version |
| --- | --- |
| `0180-apx-rex2-mov-jmp-call.md` | 0.1→0.2 |
| `0181-apx-rex2-push-pop.md` | 0.3→0.4 |
| `0182-apx-rex2-0f-map-families.md` | 0.1→0.2 |
| `0183-apx-rex2-unary-shift.md` | 0.1→0.2 |
| `0184-apx-egpr-memory-push-imm.md` | 0.1→0.2 |
| `0185-apx-lea-bt-shift-rex2.md` | 0.1→0.2 |
| `0186-apx-rex2-segment-push-pop.md` | 0.1→0.2 |
| `0187-apx-egpr-32bit-address.md` | 0.1→0.2 |
| `0188-apx-egpr-8bit-16bit-names.md` | 0.1→0.2 |
| `0189-apx-bt-no-evex-nf.md` | 0.1→0.2 |

## Design

- Data rows, byte tables, diagnostic codes, register names and source paths are
  copied verbatim from the mirror; only prose is translated.
- Block boundaries, blank-line placement, heading levels, fence/table rows and
  item counts match the mirror line for line. The mirror is not uniform about
  bold decision headings: `0180`–`0186` put `**Dx — …**` on its own line, while
  `0187`–`0189` keep heading and body on one line (`0188` D1 alone reverts to a
  standalone heading), so each file follows its own mirror split.
- English front-matter `version:` is the mirror version + 0.1. Titles holding a
  colon are quoted in YAML.
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md`
  and `docs/adr/digests/0151-0200.md`; versions are bumped 1.192→1.193,
  1.189→1.190 and 0.4→0.5 respectively.

## Verification

- Mirror-exact parity on line count, block count and item counts for all ten files.
- No CJK residue or full-width punctuation, no username paths, even backtick and
  bold-marker parity, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  generated-table/lexer/link/context-budget checks and `git diff --check`.
