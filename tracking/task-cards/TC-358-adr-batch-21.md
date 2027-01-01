---
task_id: TC-358
title: ADR English translation batch 21 (0200-0209)
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-15
related_adr: ADR-0234
---

# TC-358: ADR English translation batch 21 (0200-0209)

## Scope

Translate ten ADR bodies in `docs/adr/` from Chinese to English, preserving each
`docs/zh-Hans/adr/` mirror untouched. This batch is the AVX-512 general-family and
scope/decision series: the `vpcmp` closure with predicate aliases, FP16 complex /
4FMAPS-4VNNIW / AMX transpose / APX `jmpabs`, the system-vendor support scope, the
external-tool defect log move, the form-audit accounting correction, VEX MAP7 with the
MSR imm32 forms, the 24 explicit-implicit operand forms, the Key Locker erratum, the
seven bracket directives, and the `[absolute]` space.

| File | Version |
| --- | --- |
| `0200-avx512-general-family.md` | 0.1→0.2 |
| `0201-fp16-4fmaps-amx-jmpabs.md` | 0.1→0.2 |
| `0202-system-vendor-scope.md` | 0.3→0.4 |
| `0203-external-tool-bug-log-location.md` | 1.1→1.2 |
| `0204-form-audit-remaining-scope.md` | 1.0→1.1 |
| `0205-vex-map7-msr-immediate.md` | 1.0→1.1 |
| `0206-explicit-implicit-operands.md` | 1.0→1.1 |
| `0207-key-locker-wide-scope.md` | 0.2→0.3 |
| `0208-bracket-pseudo-instructions.md` | 0.1→0.2 |
| `0209-absolute-space.md` | 0.1→0.2 |

## Design

- Data rows, byte tables, diagnostic codes, register names and source paths are
  copied verbatim from the mirror; only prose is translated.
- Block boundaries, blank-line placement, heading levels, fence/table rows and item
  counts match the mirror. This batch mixes three shapes: `0200`/`0201`/`0207`–`0209`
  use the `- **Status**` meta block with numbered sections, `0202` uses `## 2. Decision`
  with `### Dx` headings plus an "Approach:" lead-in, and `0203`–`0206` use the older
  `## Status` / `## Decision` / `## Negative consequences` layout. `0209` additionally
  carries a 13-row behaviour table inside §1.
- Inline code spans follow the mirror's markup, not the surrounding prose: where the
  mirror writes `reject`, `+id` or `tatum` bare, the English keeps them bare.
- English front-matter `version:` is the mirror version + 0.1. Titles holding a colon
  are quoted in YAML (`0207`).
- Index titles are replaced in `docs/adr/README.md`, `docs/zh-Hans/adr/README.md`,
  `docs/adr/digests/0151-0200.md` (0200 only) and `docs/adr/digests/0201-0232.md`;
  versions are bumped 1.194→1.195, 1.191→1.192, 0.6→0.7 and 0.5→0.6 respectively.

## Verification

- Mirror-exact parity on line count, block count, indent width and item counts for all
  ten files; backtick and bold-marker counts equal per file.
- No CJK residue or full-width punctuation, no username paths, correct version values.
- Full documentation gates including `check_docs`, `doc_version --check`,
  generated-table/lexer/link/context-budget checks and `git diff --check`.
