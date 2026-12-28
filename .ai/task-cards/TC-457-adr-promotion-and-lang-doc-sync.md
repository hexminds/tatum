---
card_id: TC-457
title: Promote ADR-0256 and ADR-0261 to Accepted, supersede ADR-0244, and sync the lang specification with the delivered #ident/#sym and compile-time string features
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-28
related_fr: []
related_adr: [ADR-0244, ADR-0256, ADR-0261]
related_task: [P30 Batch 2A]
related_inv: [INV-01]
---

# TC-457 Promote `ADR-0256` / `ADR-0261` to Accepted, supersede `ADR-0244`, and sync the lang specification

## Goal
After this card, `ADR-0256` and `ADR-0261` carry `status: Accepted`, `ADR-0244` carries
`status: Superseded` with the replacement named at the top of its body, `docs/adr/README.md`
and the zh-Hans ADR mirrors carry the same three statuses, and no normative document still
claims that `#ident(...)` / `#sym(...)` or compile-time string values are "deferred",
"not included", or "not yet accepted or implemented" — the specification describes the
behaviour the code already has.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2A (owner-committed
  2026-12-27, commit `2ea5c288`).
- Owner instruction (2026-12-27): promote the two pending ADRs; option **A** was selected for the
  one open design point — do **not** change the lexer; use the supported `0 .. n` spelling and
  record the lexical constraint.
- Specification clause: INV-01 (specification, implementation and tests must describe the same
  behaviour); `docs/syntax-v0.1.md` §2.4, §4.2.1, §5.2.1, §8.2, §8.3, §10, §11;
  `docs/macro-system.md` §10 / §12; `docs/guide-user-manual.md` §4.11 / A.1.
- ADR: `ADR-0256` (introspection surface, `Proposed` → `Accepted`), `ADR-0261`
  (`#ident`/`#sym` + compile-time strings, `Proposed` → `Accepted`), `ADR-0244`
  (`Accepted` → `Superseded` by `ADR-0261`, per `ADR-0261` D4 and §6 item 4).
- Measured baseline: both features are **already implemented** — the nine `ADR-0256` builtins in
  commit `2e87a7d7` (TC-408) and `ADR-0261` in commit `d57c5dd3`; `EX072`–`EX076` are
  registered in `src/diag_codes.def` and `docs/diagnostics.md`. The batch therefore performs
  no implementation work beyond closing the test-coverage gap for `EX072` / `EX073` / `EX076`.

## Change Level and Rationale
L2: the card changes language-visible normative content (the specification starts describing
`#ident(...)`, `#sym(...)` and compile-time string values as part of the language) and flips
two ADRs from non-binding to binding. No product code path changes: the implementation predates
the card. The lexical rule of `..` is **not** changed (owner option A), so no existing program
changes meaning.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `docs/adr/0256-lang-introspection-format-org-section-size-symbol.md`: `Proposed` →
     `Accepted`, version 0.2 → 0.3; cite the delivering commit in §6 Basis.
   - `docs/adr/0261-tatum-hygienic-ident-and-comptime-strings.md`: `Proposed` → `Accepted`,
     version 0.1 → 0.2; D1 examples rewritten to the supported `0 .. n` spelling; a new
     D1.3 records the lexical constraint on `..`; §6 cites the delivering commit.
   - `docs/adr/0244-lang-ident-synthesis-not-included.md`: `Accepted` → `Superseded`,
     version 0.2 → 0.3; body top names `ADR-0261` as the replacement.
   - `docs/adr/README.md`: the Status column of the three index rows.
   - `docs/syntax-v0.1.md`: §2.4 (the `..` lexical rule), §4.2.1 (compile-time string values and
     the four string builtins), a new §4.8 (`#ident` / `#sym`), §5.2.1 (the range spelling rule),
     §8.2 (string binding substitution), §8.3 (string literals are compile-time values), §10 and §11
     (the two "not included" rows and the open-questions paragraph).
   - `docs/macro-system.md`: §10 closing paragraph (the ADR-0261 sentence), a new §12.6.
   - `docs/guide-user-manual.md`: §4.11 (compile-time strings), a new §4.13, Appendix A.1
     (meta-statement count 14 → 16 and the two new rows).
   - `docs/keywords.md`: §1.5 (double-quoted strings are legal compile-time values in the lang
     macro layer) and §2.2 (the string builtins).
   - `docs/learn/02-lang-macros.md`: a new §2.10 on identifier synthesis and compile-time strings.
   - zh-Hans mirrors of every file above (the three ADRs plus the five specifications): the
     English frontmatter `version:` / `last_reviewed:` values are copied verbatim and the new
     sections are translated.
   - `tests/unit/test_lang_exec.c`: coverage for `EX072`, `EX073` and `EX076`.
   - Bookkeeping: `docs/development-status.md`, `docs/development-log.md`,
     `.ai/handoff-practices.md`, this card, the session handoff record.
2. **Approach**: documentation-first, implementation-second. Every normative sentence is derived
   from a measured behaviour, not from the ADR prose: the `#ident` spelling
   `..@<expansion-serial>.<parts>`, the `#sym` bare spelling, the `EX072`–`EX076` triggers,
   the `+` / `==` / `!=` string operators and the `str()` / `hex()` / `strlen()` /
   `substr()` builtins were all exercised against `build/release/bin/tatum.exe` before the
   text was written. The `..` constraint is documented in the two places a reader meets it
   (§2.4 lexing and §5.2.1 ranges) instead of being patched in the lexer.
3. **Compatibility and impact**: no emitted byte changes; no product code changes; no public API,
   CLI or diagnostic-format change. The CTest case list and every Golden file are untouched
   (the new tests are unit-test functions inside the existing `test_lang_exec` binary), so
   `tests/test-cases.cmake` and `docs/test-cases.md` need no new rows. The only behavioural
   difference visible to a user is that code that previously failed with `PA004` now works:
   `#for (i in 0 .. n)` was already legal, and the newly documented `#ident` / `#sym` /
   string features were already implemented.
4. **Rejected alternatives and why**:
   (a) *Fix the lexer so `#for (i in 0..n)` works.* Rejected by owner decision (option A): the
   `..`-prefixed identifier rule is load-bearing for the NASM `wrt ..gotpc` family and for
   `..@N.name`, and the supported spelling `0 .. n` already exists — the defect is a
   readability trap, not a missing capability.
   (b) *Keep the ADR examples as `0..n` and describe them as working.* Rejected: the flagship
   example must be runnable; measured, `0..n` reports `PA004` because `..n` lexes as one
   identifier.
   (c) *Implement the nine `ADR-0256` builtins.* Rejected as out of scope: measurement shows they
   are already implemented (`2e87a7d7`) and already specified (§4.2.1 / §4.2.2); the plan text
   "9 missing introspection builtins" is stale.
   (d) *Promote the ADRs and leave the specification text as it is.* Rejected: `syntax-v0.1.md`
   §10 / §11 and `macro-system.md` §10 would then contradict an Accepted ADR (INV-01).
5. **Verification method**:
   - ADR/index: `python tools/check_docs.py` (status vocabulary, index coverage, ID references).
   - Mirrors: `python tools/check_docs.py --mirror-parity` (frontmatter version / `last_reviewed`
     equality for every mirror not listed in `tests/zh_hans_mirror_baseline.txt`).
   - Versions: `python tools/doc_version.py --check`.
   - Spec text: every new normative sentence is backed by a measured probe in
     `temp/tc457/` (`--dump-tokens` token dumps and compile results), and the worked example in
     `ADR-0261` D1.1 is executed with `-E` and `-f bin` before the text is published.
   - Tests: `tests/unit/test_lang_exec.c` gains `EX072` / `EX073` / `EX076` cases; red phase
     shows the missing coverage, green phase runs the full `unit_lang_exec` binary.
   - Full run: `python tools/verify.py` (Debug + Release CTest) and
     `python tools/verify.py --docs-only` (T0 gate set), plus `python tools/format.py --check`.

## Files Allowed to Change
`docs/adr/0256-lang-introspection-format-org-section-size-symbol.md`,
`docs/adr/0261-tatum-hygienic-ident-and-comptime-strings.md`,
`docs/adr/0244-lang-ident-synthesis-not-included.md`,
`docs/adr/README.md`, `docs/zh-Hans/adr/README.md`,
`docs/zh-Hans/adr/0244-lang-ident-synthesis-not-included.md`,
`docs/zh-Hans/adr/0256-lang-introspection-format-org-section-size-symbol.md`,
`docs/zh-Hans/adr/0261-tatum-hygienic-ident-and-comptime-strings.md`,
`docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`,
`docs/macro-system.md`, `docs/zh-Hans/macro-system.md`,
`docs/guide-user-manual.md`, `docs/zh-Hans/guide-user-manual.md`,
`docs/keywords.md`, `docs/zh-Hans/keywords.md`,
`docs/learn/02-lang-macros.md`, `docs/zh-Hans/learn/02-lang-macros.md`,
`tests/unit/test_lang_exec.c`,
`docs/development-status.md`, `docs/development-log.md`,
`.ai/handoff-practices.md`, `.ai/task-cards/TC-457-*`, `.ai/task-cards/INDEX.md`,
`.ai/sessions/*`.

## Explicitly Forbidden
- No change to `src/lang_lexer.c` or to any other product source: the `..` lexical rule is
  explicitly left alone (owner decision, option A).
- No hand edit of a generated artifact (`docs/test-cases.md`, `docs/diagnostics.md`,
  `src/diag_codes_table.h`, the `.ai` indexes, the lexer DFA) — regenerate them instead.
- No change to the CTest case list, the Golden files, or the diagnostic code table.
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_lang_exec.c` — new cases for `EX072` (`#ident`
  outside a `#macro` body), `EX073` (empty argument list / non-identifier first part / part that
  is neither identifier nor non-negative integer / trailing comma) and `EX076` (synthesized
  identifier longer than 255 bytes).
- Red-phase command and expected failure: the three diagnostic codes have **no** case in
  `tests/` (measured: `grep EX072|EX073|EX076 tests/` → 0 hits; `test_lang_exec.c` covers only
  `EX074` / `EX075`), so the red phase is the missing coverage itself.
- Failure paths: every `EX072`–`EX076` trigger listed in `ADR-0261` D5 is exercised, plus the
  `EX074` / `EX075` paths that already exist.

## Acceptance
- [ ] Red phase recorded (no `EX072` / `EX073` / `EX076` coverage before the change).
- [ ] Green phase: the new unit cases fail before the implementation change and pass after it.
- [ ] Full verification per AGENTS.md §2.2 rows "编码器/词法/解析器/执行器核心代码" (unit tests +
      complete Debug/Release ctest) and "纯文档" (documentation checks).
- [ ] Generated artifacts regenerated and passing their check scripts (none regenerated; the
      `.ai` indexes are regenerated).
- [ ] Controlled documents bumped and this card did only one `+0.1` round per file.
- [ ] Commit message contains a type prefix and a number anchor.
- [ ] No new compiler warnings.

## Documents to Sync
- [ ] `docs/development-status.md` (snapshot: pending-ADR list, batch table, next steps)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `docs/adr/README.md` (index rows) and the ADR index status machine
- [ ] `docs/syntax-v0.1.md`, `docs/macro-system.md`, `docs/guide-user-manual.md`,
      `docs/keywords.md`, `docs/learn/02-lang-macros.md` (+ zh-Hans mirrors)

## Actual Changes / Deviations
- **ADR status changes**: `docs/adr/0256-lang-introspection-format-org-section-size-symbol.md`
  (v0.2 → 0.3, `Proposed` → `Accepted`, delivery commit cited in §6 Basis),
  `docs/adr/0261-tatum-hygienic-ident-and-comptime-strings.md` (v0.1 → 0.2, `Proposed` →
  `Accepted`, D1 examples rewritten to `0 .. n`, new lexical-constraint bullet in D1.2, delivery
  commit cited in §6), `docs/adr/0244-lang-ident-synthesis-not-included.md` (v0.2 → 0.3,
  `Accepted` → `Superseded`, "Superseded by ADR-0261" at the top of the body plus a note that D1 is
  history and Appendix A became the implemented design).
- **ADR index and mirrors**: `docs/adr/README.md` v1.244 → 1.245 (three Status cells);
  `docs/zh-Hans/adr/README.md` (the two rows that exist); the three zh-Hans ADR mirrors (version,
  `last_reviewed`, status line, example spelling, new lexical-constraint bullet, superseded note).
- **Specification**: `docs/syntax-v0.1.md` v1.128 → 1.129 (§2.4, §4.2.1, new §4.8, §5.2.1, §8.2,
  §8.3, §10, §11); `docs/macro-system.md` v0.33 → 0.34 (§10, §12.1, §12.4, new §12.6);
  `docs/guide-user-manual.md` v0.55 → 0.56 (§4.11, new §4.13, Appendix A.1 14 → 16);
  `docs/keywords.md` v0.40 → 0.41 (§1.5, §2.2); `docs/learn/02-lang-macros.md` v0.3 → 0.4
  (new §2.9); every zh-Hans mirror of those five files (English `version:` / `last_reviewed:`
  copied verbatim, new sections translated).
- **Tests**: `tests/unit/test_lang_exec.c` gained `run_ident_sym_tests()` (7 positive + 8 error
  cases). No CTest case was added, so `tests/test-cases.cmake` and `docs/test-cases.md` are
  unchanged and `gen_test_docs.py --check` stays valid.
- **Bookkeeping**: `docs/development-status.md` v2.334 → 2.335, `docs/development-log.md` v0.518 →
  0.519, `.ai/handoff-practices.md` (two entries in §7), this card, `.ai/sessions/SESSION-20261228-01.md`,
  regenerated `.ai/{task-cards,sessions}/INDEX.md`.
- **Deviations**:
  1. The plan's Batch 2A text calls the nine `ADR-0256` builtins "missing"; measurement shows they
     landed in `2e87a7d7` (TC-408) and are already specified in `docs/syntax-v0.1.md` §4.2.1 /
     §4.2.2. The batch therefore carried no implementation work for `ADR-0256` — only the approval
     bookkeeping. Recorded in the development log.
  2. `ADR-0261`'s flagship example `#for (i in 0..n)` does not run: the lexer scans `..n` as one
     identifier (`src/lang_lexer.c`), so the range operator disappears and the parser reports
     `PA004`. Measured matrix: `0 .. n`, `0.. n`, `0..(n)`, `0..(n+1)`, `8..-1 step -1` work;
     `0..n`, `0 ..n`, `n..m`, `(0..n)` fail. The owner decided (2026-12-27, option A) **not** to
     change the lexer — the `..`-prefixed identifier rule is load-bearing for NASM's
     `wrt ..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` family and for the
     preprocessor-produced `..@N.name`. The constraint is recorded instead: `ADR-0261` D1.2,
     `docs/syntax-v0.1.md` §2.4 / §5.2.1, and the zh-Hans mirrors. The ADR example was rewritten to
     `0 .. n` and verified end to end (`-E` expansion and `-f bin` bytes).
  3. Two documents outside the plan's doc list were edited because the Accepted ADR made them false:
     `docs/keywords.md` §1.5 ("double-quoted strings … are errors") and
     `docs/learn/02-lang-macros.md` (the tutorial for these features). Both are in the whitelist.
  4. The zh-Hans ADR index mirror still ends at ADR-0258 while the English index reaches ADR-0275.
     It is a registered baseline entry (`tests/zh_hans_mirror_baseline.txt`), so the lag is allowed;
     its ADR-0244 / ADR-0256 status cells were still corrected.

## Verification Evidence
- **Red phase**: `grep "#ident|#sym" tests/` → 0 hits and `grep "EX072|EX073|EX076" tests/` → 0 hits;
  `tests/unit/test_lang_exec.c` covered only `EX074` / `EX075`. The coverage gap is the red phase.
- **Green phase**: `python tools/build.py -t test_lang_exec -R test_lang_exec` → `test_lang_exec`
  Passed; the binary now runs **601 checks**.
- **Teeth check**: a deliberately wrong expectation (`dq TEETH_CHECK`) fails exactly **1 of 601**
  checks; the expectation was restored afterwards.
- **Full run**: `python tools/build.py -c both --test` — Debug CTest **329/329**, Release CTest
  **329/329** (2 documented Windows SKIPs: `macho64_e2e`, `elf32_e2e`), 0 compiler warnings.
- **Gates**: `python tools/verify.py --docs-only` **8/8** green; `python tools/format.py --check`
  152 files OK; `python tools/doc_version.py --check` OK; `python tools/gen_ai_index.py` regenerated.
- **Linux**: not repeated — no product source changed in this batch (the only code change is a unit
  test).

## Status
Completed 2026-12-28; left uncommitted pending owner §9 authorization.
