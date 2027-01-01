---
task_id: TC-359
title: ADR English translation batch 22 (0210-0219)
level: L1
status: Done
owner: funnyddq
created: 2026-12-15
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-359: ADR English translation batch 22 (0210-0219)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, leaving each
`docs/zh-Hans/adr/` mirror untouched. This batch closes the NASM bracket gap and the
toolchain series: the `[list]` listing toggle, the `[warning]` class switch, the `[map]`
map file, the three-tier `-O0`/`-O1` encoding model, `push imm` explicit operand sizes,
the `push imm` size round-trip, the CMake 3.23 floor, the `--syntax masm` dialect, its
simplified segments, and the `tatum-link` introduction.

| File | Version |
| --- | --- |
| `0210-bracket-list.md` | 0.1→0.2 |
| `0211-bracket-warning.md` | 0.1→0.2 |
| `0212-bracket-map.md` | 0.2→0.3 |
| `0213-opt-levels.md` | 0.2→0.3 |
| `0214-push-imm-operand-size.md` | 0.2→0.3 |
| `0215-push-imm-size-syntax-roundtrip.md` | 0.1→0.2 |
| `0216-cmake-minimum-3.23.md` | 0.2→0.3 |
| `0217-masm-syntax-dialect.md` | 0.1→0.2 |
| `0218-masm-simplified-segments.md` | 0.1→0.2 |
| `0219-linker-introduction.md` | 0.2→0.3 |

## Design

- Data rows, byte tables, diagnostic codes, directive names and source paths are copied
  verbatim from the mirror; only prose is translated.
- Block boundaries, blank-line placement, heading levels, fence/table rows and item
  counts match the mirror. This batch mixes the `- **Status**` meta block with numbered
  sections (`0210`–`0213`, `0216`, `0219`) and the `## 1. Background`/`## 2. Decision`
  with `### Dx` layout, plus two documents whose §3/§4 headings are non-standard
  (`0216` "Rejected options", `0218`/`0219` "Consequences and review").
- `0212`, `0214`, `0215`, `0217` and `0218` carry fenced data rows (`insns.dat` lines,
  the map-file skeleton); the fence bodies keep their line count and stay ASCII.
- Inline code spans follow the mirror's markup: where the mirror writes a token bare, the
  English keeps it bare, so per-block backtick counts stay equal.
- English front-matter `version:` is the mirror version + 0.1, incremented as a string on
  the minor component (1.1→1.2 is never a float add).
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md` and
  `docs/adr/digests/0201-0232.md`; versions are bumped 1.195→1.196, 1.192→1.193 and
  0.6→0.7 respectively.

## Verification

- Mirror-exact parity on line count, block count, indent width, table column count and
  item counts for all ten files; backtick and bold-marker counts equal per block.
- No CJK residue or full-width punctuation, no username paths, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  `gen_test_docs --check`, `gen_ai_index --check`, the generated-table/lexer/diagnostic
  checks, `check_context_budget --boot` and `git diff --check`.
