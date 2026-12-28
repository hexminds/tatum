---
title: Translate ADR 0130-0139 to English
card_id: TC-351
level: L1
status: Done
owner: funnyddq
created: 2026-12-14
completed: 2026-12-14
confirmed: 2026-12-14
---

# TC-351 Translate ADR 0130-0139 to English

## Goal

Batch 14 of the two-locale documentation split (ADR-0234): make the English text of ten ADRs the
fact source while `docs/zh-Hans/adr/` keeps the Chinese mirror. This batch covers the AVX-512
floating-point gap-fill, the AVX-512 scalar floating-point gap-fill with vrcp28 tuple correction,
and the P20 gap-fill batches 12 through 19 (VEX rounding and EVEX unsigned conversion, the EVEX
map 5/6 foundation with AVX10 FP16/BF16 basic arithmetic, the AVX512-FP16 vector conversion and
FMA family, the AVX512-FP16 scalar conversion, the AVX10.1/10.2 FP16/FP8 conversion extensions,
the AVX512-BF16 conversion and AVX-NE-CONVERT, the AVX10.2 floating-point non-conversion items, and
the AVX10.2 integer VNNI and media instructions).

## Scope

| File | Version |
| --- | --- |
| `0130-avx512-fp-gap.md` | 1.1→1.2 |
| `0131-avx512-scalar-fp-gap.md` | 0.3→0.4 |
| `0132-vround-and-unsigned-convert.md` | 0.3→0.4 |
| `0133-avx10-fp16-bf16-map5-6.md` | 0.3→0.4 |
| `0134-avx10-fp16-convert-fma.md` | 0.3→0.4 |
| `0135-avx10-fp16-scalar-convert.md` | 0.4→0.5 |
| `0136-avx10-fp8-saturating-convert.md` | 0.3→0.4 |
| `0137-avx512-bf16-convert-ne-convert.md` | 0.3→0.4 |
| `0138-avx10-2-nonconvert-fp.md` | 0.3→0.4 |
| `0139-avx10-2-vnni-media.md` | 0.3→0.4 |

Also: the master-table rows in `docs/adr/README.md` (1.187→1.188) and `docs/zh-Hans/adr/README.md`
(1.184→1.185), plus the matching rows in `digests/0101-0150.md` (0.5→0.6, ADR-0130–0139).

## Rules applied

- Structure is copied, words are not: line counts, heading levels, fences, bullet markers,
  table rows and blank-line positions match the Chinese mirror exactly.
- Identifiers, diagnostic codes, byte strings and numbers stay verbatim.
- English gets `version + 0.1`; the mirror keeps its own version and earlier date.

## Verification

- Structure comparison against each mirror (line count and per-line shape).
- Documentation gates: `check_docs`, `doc_version --check`, `gen_test_docs --check`,
  `gen_diag_codes --check`, `check_doc_cpu_names`, `check_insn_tables`, `check_lexer_dfa`,
  `check_doc_links`, `check_context_budget`, `gen_context_map --check`, `gen_ai_index --check`,
  `format.py --check`, `git diff --check`.
- Documentation only: no C, header or test change.
