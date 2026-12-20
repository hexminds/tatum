---
card_id: TC-405
title: Add lang-only documentation comments and --emit-doc
level: L2
status: Done
owner: funnyddq
created: 2026-12-20
confirmed: 2026-12-20
related_adr: [ADR-0253]
related_task: []
related_inv: [INV-05, INV-08]
---

# TC-405 Add lang-only documentation comments and --emit-doc

## Goal

After this task, `tatum --emit-doc <html|markdown|json> <file>.tasm` scans lang-source
documentation comments and writes an API reference to stdout or to `-o`. `#const`, `#var`,
`#expr`, `#macro`, and ordinary labels can carry briefs, parameter classes, `#expr` result types,
and side-effect notes. No assembled byte, existing `--dump-tokens` output, or DFA artifact changes.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §2.2 (`//` / `/* */` comments), §4.1–§4.4
  (`#const` / `#expr` / `#macro` and `LangParamClass`), §9.1 (ordinary labels).
- Design section: `docs/high-level-design.md` §2 (token model); `docs/adr/0253-lang-doc-comments.md`
  D1–D7 (syntax, side channel, model, tags, CLI, invariants, scope).
- ADR: ADR-0253 is **Proposed** as of this draft; it must reach `Accepted` before this card may be
  set to `Confirmed` or any implementation code is written (`docs/process/task-card.md` §1).
- Upstream plan item: none — new standalone lang-frontend feature requested 2026-12-20.

## Change Level and Rationale

**L2.** This adds a public CLI option and public `TatumOptions` fields (public-contract trigger),
introduces lang-visible comment syntax, and adds three diagnostic codes. Per
`docs/process/change-control.md` §1 all three are L2 triggers; no architecture invariant or
documentation framework change is involved, so it is not L3. INV-05 is respected by using only
C11 / CMake; INV-08 and ADR-0003 require the byte-stability invariant in ADR-0253 D6.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_lexer.h`: add `LangDocVec *docs` to `LangLexOptions` (default `NULL`) and declare
     the doc-span record/vector plus its init/free helpers.
   - `src/lang_lexer.c`: in `scan_source()`, detect `///` and `/**` before the existing `//` and
     `/*` branches, append a span to `docs` when non-NULL, then consume the comment through the
     existing newline-accounting path; push no token.
   - `src/lang_doc.h` / `src/lang_doc.c` (new): `LangDocItem`, `LangDocModel`, tag parser,
     adjacency/`@target` binding against `LangModule`, and html/markdown/json renderers.
   - `src/lang_run.c`: after parsing and before execution, if doc mode is set, build the model,
     render, write to stdout or `-o`, and return; skip `#include` expansion.
   - `src/cli_args.c` / `src/cli_run.c` / `src/cli_internal.h`: parse `--emit-doc
     <html|markdown|json>`, add help text, apply lang-only dependency and mutual-exclusion checks,
     and suppress derived output names.
   - `include/tatum/tatum.h`: add the format constants and additive `TatumOptions` fields.
   - `src/CMakeLists.txt`: add `lang_doc.c`.
   - `src/diag_codes.def`: register `DC001`–`DC003` as warnings; regenerate `docs/diagnostics.md`.
   - Tests and documentation: see the whitelist below.
2. **Approach**: Reuse `src/lang_lexer.c` as the single scanner so strings, escapes, CRLF, and line
   numbers stay authoritative; store doc spans in a side channel rather than in `LangTokVec`.
   Build a separate `LangDocModel` from spans + existing `LangStmt` / `LangParam`; do not change
   `LangStmt`, the executor, or the assembler. Tag validation compares documented names/classes
   against AST fields only — it is not a type system. Output is three renderers over one model.
3. **Compatibility and impact**: Existing bytes, `--dump-tokens`, `lexer-dfa.json`, website JS, and
   the formal DFA are unchanged; no existing Golden changes. New surfaces: `--emit-doc` output and
   `DC001`–`DC003`. `TatumOptions` gains fields (additive ABI/API change requiring consumer
   recompile). No generated artifact under `src/` or `tests/` is hand-edited.
4. **Rejected alternatives and why**: (a) a `LANG_TOK_DOC` token would change dump Golden and DFA
   docs with no semantic benefit; (b) an external scanner duplicates lexer rules and is not tatum
   scanning the source; (c) reusing the preproc `/** **/` rule expands into config-table and dialect
   parity work; (d) following `#include` moves the feature into the executor and changes the unit
   of documentation; (e) enforcing documented types changes language semantics. Full reasoning is
   in ADR-0253 §3.
5. **Verification method**: Expected values come from ADR-0253 D1–D6, `syntax-v0.1.md` §4.1–§4.4
   parameter classes, and the manually specified JSON schema / HTML anchor contract in the Golden
   expected files. `--dump-tokens` and DFA expectations are existing Goldens byte-for-byte.

## Files Allowed to Change (whitelist)
- `src/lang_lexer.h`, `src/lang_lexer.c`
- `src/compat.c` (pre-existing build blocker only — reorder `windows.h` before `shellapi.h`;
  see deviations)
- `src/lang_doc.h`, `src/lang_doc.c` (new)
- `src/lang_run.c`, `src/cli_args.c`, `src/cli_run.c`, `src/cli_internal.h`
- `include/tatum/tatum.h`, `src/CMakeLists.txt`, `src/diag_codes.def`
- `tests/unit/test_lang_doc.c` (new), `tests/unit/CMakeLists.txt`, `tests/test-cases.cmake`
- `tests/gen_diag_codes.py` (register the new `DC` diagnostic prefix; generated
  `docs/diagnostics.md` and `src/diag_codes_table.h` come from this script)
- `tests/golden/CMakeLists.txt` (CTest registration for the new Goldens; whitelist corrected
  before coding because the registration does not live in `tests/test-cases.cmake`)
- `tests/golden/cases/lang_doc_*`, `tests/golden/expected/lang_doc_*`
- `docs/syntax-v0.1.md`, `docs/guide-user-manual.md`, `docs/high-level-design.md`
- `docs/development-status.md`, `docs/development-log.md`, `docs/adr/README.md`
- `docs/adr/0253-lang-doc-comments.md` (already drafted this round)
- `.ai/task-cards/TC-405-lang-doc-comments.md` (this card)
- Generated by scripts, never hand-edited: `docs/diagnostics.md`, `docs/test-cases.md`,
  `.ai/sessions/INDEX.md`, `.ai/task-cards/INDEX.md`, `docs/zh-Hans/**`.

## Explicitly Forbidden
- No implementation code while this card is `Draft` or while ADR-0253 is not `Accepted`.
- No change to preproc comment rules, `comments` config, `comment-priority`, or any NASM/MASM
  dialect behaviour.
- No new token kind, no `lexer-dfa.json` / website JS change, no hand edit of generated artifacts.
- No byte-output change; no change to existing `--dump-tokens` Golden.
- No `#include` expansion, macro-body docs, or local-label docs in this batch.
- No self-promotion of ADR-0253 to `Accepted`; no commit without separate authorization
  (`AGENTS.md` §9).

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_lang_doc.c` (span capture, binding, tag parsing,
  `DC001`–`DC003`, UTF-8, CRLF, `LX002`, token-stream invariance); new Golden cases
  `lang_doc_html`, `lang_doc_markdown`, `lang_doc_json` plus stdout and `-o` variants; failure
  Goldens for `CL006`, `CL007`, `CL001`.
- Red-phase command and observed failure: the new Golden was run directly against the already
  built `build/bin/Debug/tatum.exe` (the build tree could not be regenerated yet, see deviations):
  `cmake -DEXE=build/bin/Debug/tatum.exe "-DARGS=--frontend=lang;--emit-doc;html"`
  `-DARGS_POST=tests/golden/cases/lang_doc.tasm`
  `-DEXPECTED=tests/golden/expected/lang_doc.html -DCAPTURE_STDOUT=1`
  `-P tests/golden/run_case.cmake` → `cmake_exit=1`, `tatum exited with 2`,
  `error[CL011]: unrecognized option '--emit-doc'`. This is the intended red.
  Secondary red (unit target) is currently masked by the pre-existing `src/compat.c` build
  blocker recorded under deviations.
- Failure paths: `--emit-doc` with `--frontend=asm` (`CL007`); with `--emit-asm`, `--dump-tokens`,
  `-E`, `--list`, or `--format` (`CL006`); invalid format (`CL001`); unterminated doc block
  (`LX002`); orphan doc (`DC001`); unknown `@param` / class mismatch (`DC002`); `@return` on
  `#macro` (`DC003`).

## Acceptance
- [x] Red phase: tests written first and seen failing — `golden_lang_doc_html` against the
      existing binary: exit 2 / `CL011 unrecognized option '--emit-doc'`; one Golden case, not a
      check-count failure (CLI rejection happens before output comparison).
- [x] Green phase: `test_lang_doc` 29/29 checks; `ctest -R lang_doc` 7/7 (3 render Goldens +
      3 failure Goldens + unit); `golden_lang_dump_tokens`, `lexer_dfa_gen`, `lexer_dfa_diff` pass.
- [x] Full verification per `AGENTS.md` §2.2 rows 「CLI 选项/诊断/退出码」 and
      「词法 DFA/语料/生成器」: success/failure Golden, contract tests, C/JS differential
      (unchanged), full Debug/Release ctest 317/318; the only failure is pre-existing
      `test_console` `after == CP_UTF8` environment assertion (ADR-0252), with 2 Windows skips.
- [x] Generated artifacts regenerated and passing their check scripts:
      `tests/gen_diag_codes.py` (596 codes, 1627/1627), `tests/gen_test_docs.py --check`
      (319 registered descriptions), `python tools/gen_ai_index.py --check`.
- [x] Controlled documents bumped with one implementation `+0.1` round each; `docs/adr/README.md`
      had an additional drafting-round bump recorded under deviations.
- [ ] Commit message contains a type prefix and a number anchor (`TC-405`) — no commit was
      authorized in this round.
- [x] No new compiler warnings; `python tools/format.py --check` clean after one reformat pass.
- [x] ADR-0253 reached `Accepted` before `Confirmed`.

## Documents to Sync
- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md` §2.2 and new documentation-comments section in §4
- [x] `docs/guide-user-manual.md` (`--emit-doc`)
- [x] `docs/high-level-design.md` §2 (side-channel note)
- [x] `docs/adr/README.md` (ADR-0253 index row; status synced to Accepted)
- [x] `docs/diagnostics.md` (regenerated from `src/diag_codes.def`)

## Actual Changes / Deviations (fill in when done)
ADR-0253 accepted (0.1 → 0.2) and this card confirmed on 2026-12-20 by explicit user
confirmation. Implementation completed after the red phase.

Actual code changes: `src/lang_lexer.{c,h}` gained the optional `LangDocVec` side channel with
`///` and slash-star-star block detection that pushes no token; `/**/` stays an ordinary block
comment so the DFA corpus is unchanged. New `src/lang_doc.{c,h}` parses tags, binds by
adjacency or `@target`, validates `DC001`–`DC003`, and renders JSON/Markdown/HTML. `src/lang_run.c`
adds the `--emit-doc` short circuit after parse; `src/cli_args.c` / `src/cli_run.c` /
`src/cli_internal.h` / `include/tatum/tatum.h` add the option and public field;
`src/diag_codes.def` plus `tests/gen_diag_codes.py` register `DC`;
`src/CMakeLists.txt` registers the new module. `src/compat.c` got the include-order fix.

Green evidence: `test_lang_doc` 29 checks pass; `ctest -R lang_doc` 7/7; full Debug/Release
`ctest -j 16` 317/318 with only the pre-existing `test_console` CP_UTF8 environment failure;
`lexer_dfa_gen` and `lexer_dfa_diff` pass with no DFA or website changes; `diag_codes_check`
596 codes / 1627/1627; all doc gates and `format.py --check` green.

Version bumps: `syntax-v0.1` 1.117 → 1.118, `guide-user-manual` 0.49 → 0.50,
`high-level-design` 0.42 → 0.43, `development-status` 2.290 → 2.291,
`development-log` 0.477 → 0.478, `adr/README` 1.221 → 1.223 (two rounds: registration at
drafting, status sync at acceptance). `docs/development-status.md` was trimmed by removing the
older TC-402 row to satisfy `check_context_budget` after the new snapshot row.

Plan correction before coding: the whitelist was expanded to include
`tests/golden/CMakeLists.txt`, which is where Golden CTest cases are registered;
`tests/test-cases.cmake` holds descriptions only. `tests/golden/run_case.cmake` is deliberately
not changed — the new cases use `CAPTURE_STDOUT` with `--frontend=lang` in `ARGS`.

Red evidence: `golden_lang_doc_html` run directly against the pre-existing Debug binary ended with
exit 2 / `CL011 unrecognized option '--emit-doc'` (`cmake_exit=1`). No implementation code had
been written at that point.

Whitelist expanded a second time during implementation: `tests/gen_diag_codes.py` owns the
stage-prefix registry, so `DC001`–`DC003` cannot pass `diag_codes_check` without adding `DC`
there; this is a generator-source change, not a hand edit of generated artifacts.

Build blocker found during the red phase: regenerating the CMake build tree recompiles
`src/compat.c`, which includes `<shellapi.h>` before `<windows.h>`; with the current Windows SDK
10.0.26100 this produces `DECLSPEC_IMPORT` / `STDAPICALLTYPE` syntax errors and stops the build.
This is a pre-existing ADR-0252 defect, not caused by TC-405. It blocks every green-phase check,
so the whitelist is expanded to include `src/compat.c` for the minimal include-order fix
(`windows.h` before `shellapi.h`) and the deviation is recorded here rather than hidden.
