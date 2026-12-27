---
card_id: TC-467
title: Teach the --emit-doc model to document native #struct declarations
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-28
related_adr: [ADR-0277]
related_task: [P30 Batch 2B follow-up / ADR-0276 §4]
related_inv: [INV-01, INV-07]
---

# TC-467 Teach the `--emit-doc` model to document native `#struct` declarations

## Goal
After this card is implemented, `tatum --syntax=tatum --emit-doc <html|markdown|json> file.ttm`
renders a doc comment written immediately before `#struct Name` (or carrying `@target Name`)
under `Name` as a `"struct"` item with its field names and declared types, instead of silently
attaching the text to a following `#const`/label or dropping it with `DC001`.

## Basis
- Specification clause: `docs/syntax-v0.1.md` §4.0 (documentable declaration list and `DC001`–`DC003`), §4.9 (`#struct`).
- Design section: `docs/high-level-design.md` (`lang_doc` module line ~110), `docs/guide-user-manual.md` §3.2 (`--emit-doc` paragraph).
- ADR: `ADR-0277` (**`Accepted` by the owner on 2026-12-28**, after the draft batch `090f4266` and before implementation code); amends the documentable set in `ADR-0253` D3 and fulfils `ADR-0276` §4. Also cites `ADR-0253` §5 review trigger 2.
- Upstream plan item: P30 Batch 2B follow-up (owner decision "Route A" on 2026-12-28); does not take a reserved P30 batch card number (`TC-462`–`TC-466` are reserved in `docs/plan/p30-toolchain-maturity-plan.md`).

## Change Level and Rationale
`L2`. Per `docs/process/change-control.md` §1 and `docs/adr/README.md` §1 ("Changes to public contracts"), `--emit-doc` output is an observable CLI/stdout contract: this card changes the set of documentable declarations (binding behaviour and `DC001` emission on a new construct) and adds a new `"kind": "struct"` value plus a conditional `"fields"` key to `--emit-doc json`. It therefore requires `ADR-0277` in `Accepted` state plus this card at `status: Confirmed` before code. Assembly bytes, token streams and `-E` output do not change.

## Design Proposal (mandatory before coding)
1. **Change points and files** (one sentence per file):
   - `src/lang_doc.h`: add `LANG_DOC_STRUCT` to `LangDocItemKind`, define `LangDocField { const char *name; const char *type; }`, and add `LangDocField *fields` / `size_t n_fields` to `LangDocItem` (convert comments touched on new lines to English; keep existing Chinese header comment untouched).
   - `src/lang_doc.c`: add `case LANG_STMT_STRUCT` in `stmt_info()`, free `it->fields` in `lang_doc_model_free`, map `LANG_DOC_STRUCT` → `"struct"` in `kind_name`, and render struct-only fields in `lang_doc_render_json` (after `"params"`, as `"fields": [...]` / `"fields": []`), `lang_doc_render_markdown` (`- Fields:` bullets) and `lang_doc_render_html` (`<ul><li>` list with `html_text` escaping); no change to `find_target` needed once `stmt_info` returns true (both adjacency and `@target` paths already use `stmt_info`).
   - `tests/unit/test_lang_doc.c`: add unit cases for adjacency binding before a following `#const`, `@target` binding to a later `#struct`, empty struct, `packed` / `align(N)` struct fields, `@param` on `#struct` (`DC002`), `@return` on `#struct` (`DC003`), orphan `@target Missing` (`DC001`), and HTML escaping of field/type strings.
   - `tests/golden/cases/lang_doc_struct.ttm` (new): input exercising adjacency `#struct` before `#const`, nested-type field, `packed` and `align(8)` structs, and an `@target` struct doc comment.
   - `tests/golden/expected/lang_doc_struct.{json,markdown,html}` (new, 3 files): expected outputs produced by the verified implementation and hand-checked field-by-field against the input source.
   - `tests/golden/CMakeLists.txt`: register `golden_lang_doc_struct_${fmt}` for `json`/`markdown`/`html` in a `foreach(fmt ...)` loop mirroring `golden_lang_doc_${fmt}` (`CAPTURE_STDOUT=1`, `run_case.cmake`).
   - `tests/test-cases.cmake`: add the three new `golden_lang_doc_struct_*` case entries (and update `test_lang_doc` description conditions if the checked scope text enumerates documentable kinds).
   - `docs/test-cases.md`: regenerate with `python tools/gen_test_docs.py` (never hand-edit) and verify with `--check`.
   - `docs/syntax-v0.1.md` and `docs/zh-Hans/syntax-v0.1.md`: in §4.0 add `#struct` to the documentable list, state that struct items list source field names/types and omit layout offsets (computed at execution time), and state that doc comments *inside* the braces are not bound to fields; copy the English `version:`/`last_reviewed:` into the zh-Hans mirror after translating the changed paragraph.
   - `docs/guide-user-manual.md` and `docs/zh-Hans/guide-user-manual.md`: extend the `--emit-doc` paragraph (§3.2, aligned mirror at 0.56) to mention `#struct` field documentation and the offset exclusion; copy English `version:`/`last_reviewed:` into the mirror and bump the English doc once (`+0.1`).
   - `docs/high-level-design.md`: update the `lang_doc` module description if it enumerates documentable kinds (currently line ~110) and bump once (`+0.1`) only if content changed.
   - `docs/adr/README.md`: flip the `ADR-0277` index row Status to `Accepted` **only after** the owner promotes the ADR file, bumping `docs/adr/README.md` once for that commit (handled in the acceptance commit or the implementation commit, never twice).
   - `docs/development-status.md`, `docs/development-log.md`, `.ai/sessions/SESSION-*.md`, `.ai/task-cards/INDEX.md`: close-out sync and handoff per AGENTS.md §2.

2. **Approach**:
   - Reuse the existing `LangDocItem` pipeline end to end; do not modify `LangStmt`, `LangStructField`, parser, lexer or `lang_run.c` (all three renderers read `LangDocModel` built in `lang_run.c:321`).
   - In `lang_doc_build`, for `kind == LANG_DOC_STRUCT` allocate `it->fields` with `calloc`/`malloc` (`diag_oom()` on failure, matching existing pool/heap convention), copy `fields[j].name` and `fields[j].type` pointers (borrowed from AST/intern pool, valid for model lifetime; pool freed after model use), and set `it->n_params = 0` so `validate_params` naturally rejects `@param` with `DC002`. Confirm `lang_doc_model_free` runs before pool destruction at every call site (only `lang_run.c:321` builds the model).
   - Renderers check `it->kind == LANG_DOC_STRUCT` before emitting `"fields"` / `- Fields:` / the field `<ul>`, keeping all non-struct output byte-identical to HEAD.
   - No offsets, sizes, alignments or `#struct` field-path constants are evaluated: `lang_doc` stays a pure AST consumer (`ADR-0253` D5, `ADR-0277` D2).

3. **Compatibility and impact**:
   - `--emit-doc` is the only observable output that changes, and only for inputs containing `#struct` plus doc comments (or doc comments positioned between a `#struct` and the next declaration, which previously misattached to that next declaration).
   - Existing `tests/golden/expected/lang_doc.{json,markdown,html}` must pass **without modification** (zero churn to existing Goldens).
   - No change to assembled bytes, `-E`, `--dump-tokens`, diagnostics on assembly paths, CLI options or exit codes; `DC001`–`DC003` formats unchanged (`INV-07`). No public `include/tatum/` API change. No new C dependencies (`INV-05`). No new generated-artifact contracts (`docs/test-cases.md` is regenerated by its existing generator only).

4. **Rejected alternatives and why**: see `ADR-0277` §3 — (a) Route B (document only offsets exclusion and reject `#struct` docs) rejected by owner decision on 2026-12-28 and by `ADR-0276` §4; (b) computing byte offsets in `lang_doc.c` rejected because `align_expr` needs executor scope evaluation (`ADR-0253` D5); (c) reusing `params` for fields rejected because of `class`/`DC002` semantics; (d) emitting `"fields": []` on all kinds rejected to keep existing Goldens byte-identical; (e) per-field doc comments inside braces deferred to avoid AST/lexer churn.

5. **Verification method**:
   - Unit cases in `test_lang_doc`: expected values derived by hand from `ADR-0277` D1–D4 and `src/lang_ast.h` `u.struct_decl` (e.g. `Point` with `x: word`, `y: word` yields kind `"struct"`, name `"Point"`, `n_fields == 2`, fields `[("x","word"),("y","word")]`, and the following `#const BUF_SIZE` item's brief equals its own text only).
   - Diagnostic assertions: `DC002` warning line/col on `@param` before `#struct`, `DC003` on `@return`, `DC001` on unmatched `@target`, and **no** `DC001` on an adjacency-bound struct doc comment (source: `ADR-0253` D4 rules applied per `ADR-0277` D4).
   - Golden cases `golden_lang_doc_struct_{json,markdown,html}`: expected values hand-derived from input source positions (line/column numbers counted directly from `lang_doc_struct.ttm`) and `ADR-0277` D3 format templates; cross-checked with `python -m json.tool` on the JSON Golden.
   - Regression pins: pre-existing `golden_lang_doc_{json,markdown,html}` and `test_lang_doc` existing 29 checks pass unchanged.
   - Verification matrix row (`AGENTS.md` §2.2 / `docs/testing.md` §1.1): CLI options/diagnostics row (success + failure-path Goldens, stdout/stderr/rc contract, docs sync) plus module unit tests and full Debug + Release `ctest` (and `python tools/verify.py` T3).

## Files Allowed to Change (whitelist)
- `src/lang_doc.h`, `src/lang_doc.c`
- `tests/unit/test_lang_doc.c`
- `tests/golden/cases/lang_doc_struct.ttm`
- `tests/golden/expected/lang_doc_struct.json`, `tests/golden/expected/lang_doc_struct.markdown`, `tests/golden/expected/lang_doc_struct.html`
- `tests/golden/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated by `tools/gen_test_docs.py` only)
- `docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`
- `docs/guide-user-manual.md`, `docs/zh-Hans/guide-user-manual.md`
- `docs/high-level-design.md`
- `docs/adr/README.md` (only to sync `ADR-0277` Status after owner promotes it)
- `docs/development-status.md`, `docs/development-log.md`
- `.ai/task-cards/TC-467-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`

## Explicitly Forbidden
- Do not write implementation code while `ADR-0277` is still `Proposed` or this card is not `status: Confirmed`; never set an ADR to `Accepted` yourself (AGENTS.md §8).
- No change to `src/lang_ast.h`, `src/lang_ast.c`, `src/lang_parser.c`, `src/lang_lexer.c`, `src/lang_run.c`, `src/lang_exec*.c` or instruction/object-file code.
- No layout/offset computation in `lang_doc.c`, no new diagnostic codes, no new tags (`@field` etc.), no binding of doc comments inside `#struct` braces.
- No hand edits to generated files (`docs/test-cases.md`, `.ai/task-cards/INDEX.md`, `docs/diag_codes*`), no edits to pre-existing `tests/golden/expected/lang_doc.{json,markdown,html}` to make tests pass.
- No edits to tri-repo unified environment files (`tools/env_config.py`, `.tatum.local.json`, registry env vars) and no commit or push without owner §9 authorization.
- Only one `+0.1` version bump per controlled document per commit (`docs/process/document-versioning.md`).

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_lang_doc.c` (new struct doc cases alongside the existing 29 checks); three new Golden cases `golden_lang_doc_struct_{json,markdown,html}` in `tests/golden/CMakeLists.txt` + `tests/test-cases.cmake`.
- Red-phase command and expected failure:
  - Build debug `python tools/build.py -c debug`, then run `build/debug/tests/unit/test_lang_doc.exe`: all new struct-binding assertions fail before implementation (adjacency case finds brief on `BUF_SIZE` / `n_items` mismatch; `@target` case emits `DC001` and produces no struct item), record exact failing check count out of total checks.
  - `ctest --test-dir build/debug -R golden_lang_doc_struct` (after registering the tests with placeholder expected files or missing expected files): fails because rendered output lacks `"kind": "struct"` items (record failure count = 3/3).
  - Red phase must be run **before** touching `src/lang_doc.c` / `src/lang_doc.h` implementation logic (header struct additions that make the test compile are allowed, and `kind` defaults non-struct so tests still fail on binding/rendering).
- Failure paths: `@param` on `#struct` → `DC002` on stderr with source line:col and non-zero warning presence in JSON model check; `@return` on `#struct` → `DC003`; unmatched `@target` → `DC001` and item omitted; `--syntax=masm --emit-doc json` still fails with `CL007` exit 2 (existing Golden).

## Acceptance
- [x] `ADR-0277` is `Accepted` (promoted by owner on 2026-12-28, commit after `090f4266`) before implementation code is written, and this card is `status: Confirmed`.
- [ ] Red phase: tests written first and seen failing (record command + failure count above).
- [ ] Green phase: `build/debug/tests/unit/test_lang_doc.exe` passes all checks (record command + pass count, e.g. 29 baseline + N new) and `ctest -R lang_doc` is all green.
- [ ] Full verification run per the CLI row of `AGENTS.md` §2.2 plus module tests: full Debug and Release `ctest` green (2 expected Windows platform skips, 0 warnings) via `python tools/verify.py`; T0 `python tools/verify.py --docs-only` 8/8 OK and `sh .githooks/pre-commit` pass.
- [ ] Pre-existing `golden_lang_doc_{json,markdown,html}` pass with unchanged expected files; JSON Golden validated with `python -m json.tool`.
- [ ] Generated artifacts regenerated (`python tools/gen_test_docs.py`, `python tools/gen_ai_index.py`) and passing `--check` scripts; zh-Hans mirrors (`syntax-v0.1.md`, `guide-user-manual.md`) aligned with `mirror_parity` green.
- [ ] Controlled documents bumped exactly one `+0.1` round this commit (`doc_version.py --check` OK).
- [ ] Commit message contains a type prefix and a number anchor (e.g. `feat(lang-asm): TC-467 ...`), committed only with owner §9 authorization.
- [ ] No new compiler warnings (MSVC `/W4` and `-Wall -Wextra -Wpedantic` clean).

## Documents to Sync
- [ ] `docs/syntax-v0.1.md` (§4.0) + `docs/zh-Hans/syntax-v0.1.md` mirror
- [ ] `docs/guide-user-manual.md` (§3.2) + `docs/zh-Hans/guide-user-manual.md` mirror
- [ ] `docs/high-level-design.md` (if `lang_doc` description changes)
- [ ] `docs/adr/README.md` (only to reflect owner-promoted `ADR-0277` status)
- [ ] `docs/development-status.md` (snapshot: ADR count, CTest count, Open Items `#struct` doc row closed) and `docs/development-log.md` (chronicle entry)

## Actual Changes / Deviations (fill in when done)
Draft batch committed first in `090f4266` (ADR-0277 `Proposed`). Owner then instructed `先别Accept，先把上批改动的代码提交。然后再accept`;
`ADR-0277` promoted to `Accepted` (`version: 0.2`) and `TC-467` `Confirmed` in the separate follow-up commit
before implementation code. Red/green TDD evidence and final deviations are recorded below at close-out.
