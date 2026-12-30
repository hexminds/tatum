---
card_id: TC-502
title: "Scope ..-prefixed identifiers to NASM dialect and ..@ hygienic labels"
status: Done
level: L1
zone: yellow
created: 2026-12-31
updated: 2026-12-31
owner: funnyddq
related_adr: [ADR-0261]
related_req: [FR-10]
related_inv: [INV-01, INV-05, INV-06]
---

# TC-502 — Scope `..`-prefixed identifiers to NASM dialect and `..@` hygienic labels

## Goal

Fix the `#for` range spacing restriction (`0..n`, `n..m`, `(a+1)..n`, `(0..n)`, `0 ..n`,
`0 ..n+1` previously failed with `PA004`) by scoping the lexer's `..`-prefixed identifier
rule strictly to where it belongs:

- In `--syntax=nasm`: keep `is_nasm_id_start(lx.p[2])` unchanged (`..start`,
  `wrt ..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` / `..tpoff`, `..@N.name`).
- In non-NASM dialects (including native `--syntax=tatum` / lang): only scan `..@`
  (`lx.p[2] == '@'`, the compiler-generated hygienic local label prefix used by `#local`
  and `#ident(...)`) as a single identifier. All other `..` sequences lex directly as the
  `..` range operator.

## Basis

- `#for` exists only in the native `tatum` (lang) frontend; `wrt ..*` and `..start` are
  NASM-dialect constructs (`docs/syntax-v0.1.md` §2.4 / §9, all `tests/` `wrt ..` cases run
  under `--syntax=nasm`).
- In `tatum` (lang), ordinary user identifiers match `[A-Za-z_][A-Za-z0-9_]*` and cannot
  start with `@`. The only valid `..`-prefixed identifiers in `tatum` are hygienic labels
  `..@<serial>.<name>` (`src/lang_exec_macro.c:181,1180`, `src/lang_asm_symbol.c:1062`).
  Therefore `..@` and range expressions have zero lexical overlap.
- Owner instruction (2026-12-31): keep the rule clean by scoping `..`-prefixed identifiers
  by dialect rather than adding predecessor heuristics or parser-level token splitting.
- Invariants: INV-01 (spec / implementation / test agreement), INV-05 (C11 stdlib only),
  INV-06 (diagnostics keep accurate file/line/col).

## Change Level and Rationale

**L1** (task card required; updates existing `ADR-0261` D1.2 note without changing any
public CLI/ABI contract or breaking any valid program). Only previously failing `PA004`
forms in `#for` ranges become accepted. Commit is **not** authorized and will be left to
the owner.

## Design Proposal (final)

1. **Change points and files**:
   - `src/lang_lexer.c`: change the `..`-prefixed identifier branch condition to
     `c == '.' && lx.p[1] == '.' && (lx.nasm ? is_nasm_id_start((unsigned char)lx.p[2]) : lx.p[2] == '@')`.
   - `src/lang_parser.c`: **zero changes**.
   - `tests/unit/test_lang_exec.c`: add `run_compact_range_tests()` covering `0..n`,
     `a..b`, `(a+1)..n`, `0..(n)`, `0 ..n`, `0 ..n+1`, `0 .. n`, `0.. n`, and macro-body
     `0..n` with `#ident` (`..@1.e0`, `..@1.e1`).
   - `docs/adr/0261-tatum-hygienic-ident-and-comptime-strings.md`,
     `docs/syntax-v0.1.md`, and their `docs/zh-Hans/` mirrors: document the dialect-scoped
     `..` rule and remove the obsolete `PA004` restriction on `0..n` / `0 ..n`.
   - `.ai/task-cards/TC-502-compact-range-operator.md`,
     `.ai/sessions/SESSION-20261231-01.md`, and regenerated `.ai/STATUS.md`,
     `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`.

2. **Approach**:
   - Pure single-line lexer scoping: `lx.nasm` keeps the full NASM `..ident` rule; all other
     dialects only keep `..@` for hygienic local labels. Every `#for` range spelling
     (compact, spaced, parenthesized, asymmetric) then lexes directly as `..` plus its
     right endpoint with zero parser complexity.

3. **Compatibility and impact**:
   - Zero impact on `--syntax=nasm` (`..start`, `wrt ..gotpc` / `..gotoff` / `..got` /
     `..plt` / `..sym` / `..tpoff`, `..@N.name` unchanged).
   - Zero impact on `#local` / `#ident(...)` hygienic labels (`..@<serial>.<name>`) in
     `tatum`.
   - No changes to `src/lang_parser.c`, generated artifacts, CLI options, or diagnostic
     codes.

4. **Rejected alternatives and rationale**:
   - *Lexer predecessor check + `parse_seq()` token splitting (initial draft, superseded
     after owner review)*: rejected because it introduced a 46-line temporary-slice parser
     split and a predecessor heuristic solely to preserve NASM's `..ident` rule inside a
     dialect (`tatum`) that does not use `..start` or `wrt ..*`.
   - *Tracking `#for (...)` nesting state inside the lexer*: rejected because lexer mode
     tracking couples scanning to grammar constructs.

5. **Verification**:
   - Unit tests in `tests/unit/test_lang_exec.c` (`run_compact_range_tests()`), verified
     red first (6 of 849 checks failed) before the lexer change.
   - Full `python tools/build.py -c both --test` (Debug + Release CTest) and
     `python tools/verify.py --gates-only`.

## Implementation Notes

- Updated `src/lang_lexer.c:953-963` to scope `..`-prefixed identifiers to `lx.nasm` or
  `..@` hygienic labels; reverted the initial `src/lang_parser.c` splitting code completely.
- Kept `run_compact_range_tests()` in `tests/unit/test_lang_exec.c`.
- Updated `docs/adr/0261-tatum-hygienic-ident-and-comptime-strings.md` (v0.2 → 0.3),
  `docs/syntax-v0.1.md` (v1.133 → 1.134), and both `docs/zh-Hans/` mirrors to match the
  dialect-scoped lexer rule.
- Verification: `python tools/format.py --check src/lang_lexer.c` OK;
  `python tools/build.py -c both --test`: Debug **345/345** (11.1s, 2 Windows skips:
  `macho64_e2e`, `elf32_e2e`), Release **345/345** (10.6s, same 2 skips). (One earlier
  Debug run hit a transient `IO004` in `unit_python:test_pass_cli_replace_existing` — not
  a filename collision, since the test uses `os.urandom(8).hex()`, but likely transient
  Windows sharing/AV contention on `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)` in
  `src/outfile.c:110` with no retry; rerun passed cleanly.)

## Deviations

- Initial draft used a predecessor check in `src/lang_lexer.c` plus context-sensitive
  token splitting in `src/lang_parser.c`. Replaced at owner review with the simpler
  dialect-scoped `..` rule in `src/lang_lexer.c` only.
