---
task_id: TC-357
title: ADR English translation batch 20 (0190-0199)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
related_adr: ADR-0234
---

# TC-357: ADR English translation batch 20 (0190-0199)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, preserving each
`docs/zh-Hans/adr/` mirror untouched. This batch is the APX enabled-only and
EVEX-modelling series: the `{rex2}`/`{vex}` conflict closure, the `vcmpeq_oq*`
k-destination gap, the scalar three-operand NDS fixes, the VPCLMULQDQ EVEX
128/256 forms, the `{evex}` disassembly decorator, `ccmp`/`ctest` map4 SCC,
AMD FMA4 `/is4`, and the wide data / wide float directives.

| File | Version |
| --- | --- |
| `0190-apx-rex2-vex-conflict.md` | 0.1→0.2 |
| `0191-vcmp-eq-oq-k-target.md` | 0.1→0.2 |
| `0192-vgetexp-scalar-nds.md` | 0.1→0.2 |
| `0193-scalar-reduce-rndscale-nds.md` | 0.1→0.2 |
| `0194-vpclmulqdq-evex-128-256.md` | 0.1→0.2 |
| `0195-disasm-evex-short-forced.md` | 0.1→0.2 |
| `0196-apx-ccmp-ctest-map4-scc.md` | 0.1→0.2 |
| `0197-amd-fma4-is4.md` | 0.2→0.3 |
| `0198-wide-data-directives.md` | 0.2→0.3 |
| `0199-wide-float-initializers.md` | 0.1→0.2 |

## Design

- Data rows, byte tables, diagnostic codes, register names and source paths are
  copied verbatim from the mirror; only prose is translated.
- Block boundaries, blank-line placement, heading levels, fence/table rows and
  item counts match the mirror. Blocks and items were taken from a dumped
  skeleton of each mirror (block index, line count, item counts) rather than a
  style rule, because the mirror's own splits vary: `0196` keeps its correction
  note as a five-line `> ` blockquote (one item per line) and its `/r`, `/s`, `/N`
  sub-bullets indented inside the parent item, while `0197`/`0198` alternate
  between standalone and combined bold headings.
- English front-matter `version:` is the mirror version + 0.1. Titles holding a
  colon or braces are quoted in YAML.
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md`
  and `docs/adr/digests/0151-0200.md`; versions are bumped 1.193→1.194,
  1.190→1.191 and 0.5→0.6 respectively.

## Verification

- Mirror-exact parity on line count, block count and item counts for all ten files.
- No CJK residue or full-width punctuation, no username paths, even backtick and
  bold-marker parity, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  generated-table/lexer/link/context-budget checks and `git diff --check`.
