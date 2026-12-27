---
card_id: TC-467
title: Teach the --emit-doc model to document native #struct declarations
level: L2
status: Done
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
   - `docs/development-status.md`, `docs/development-log.md`, `docs/context-map.md` (regenerated section map), `.ai/sessions/SESSION-*.md`, `.ai/task-cards/INDEX.md`: close-out sync and handoff per AGENTS.md §2.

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
- `docs/development-status.md`, `docs/development-log.md`, `docs/context-map.md` (regenerated only)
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
  - Build debug `python tools/build.py -c debug`, then run `build/debug/tests/unit/test_lang_doc.exe`: **observed red 2026-12-28: `14 of 53 checks failed`** (29 baseline checks all passed; 24 new checks added of which 14 failed — adjacency case `model.n` was 1 instead of 2 because the doc attached to `BUF_SIZE`, `@target` emitted `DC001` so `model.n == 0` / `1` mismatched and warning counts were 1 and 4 instead of 0 and 3, and all struct JSON/Markdown/HTML rendering assertions failed). Only `src/lang_doc.h` declarations were added for the red compile; `src/lang_doc.c` was untouched.
  - `ctest --test-dir build/debug -R golden_lang_doc --output-on-failure` (run via `tools/build.py`'s `_find_tool('ctest', env)`): **observed red 2026-12-28: 3 tests failed out of 9** — all three new `golden_lang_doc_struct_{json,markdown,html}` failed (`#307`–`#309`), while the pre-existing `golden_lang_doc_*` and failure-path cases (`#304`–`#306`, `#310`–`#312`) all passed.
- Failure paths: `@param` on `#struct` → `DC002` on stderr with source line:col and non-zero warning presence in JSON model check; `@return` on `#struct` → `DC003`; unmatched `@target` → `DC001` and item omitted; `--syntax=masm --emit-doc json` still fails with `CL007` exit 2 (existing Golden).

## Acceptance
- [x] `ADR-0277` is `Accepted` (promoted by owner on 2026-12-28, commit `e0527fcf` after draft commit `090f4266`) before implementation code is written, and this card was `status: Confirmed` before code (now `Done`).
- [x] Red phase: tests written first and seen failing (`build/debug/tests/unit/test_lang_doc.exe`: **14 of 53 checks failed**; `ctest --test-dir build/debug -R golden_lang_doc --output-on-failure`: **3 failed out of 9**, the 3 new struct Goldens, while all 6 pre-existing `golden_lang_doc*` cases passed).
- [x] Green phase: `build/debug/tests/unit/test_lang_doc.exe` **80 checks passed** and `ctest --test-dir build/debug -R lang_doc` **10/10 passed** (`golden_lang_doc` subset 9/9).
- [x] Full verification run per the CLI row of `AGENTS.md` §2.2 plus module tests: `python tools/verify.py` (T3) `rc=0` — Debug **333/333** and Release **333/333** (2 Windows skips each: `elf32_e2e`, `macho64_e2e`, 0 warnings, `temp/tc467-verify.log`); `python tools/verify.py --docs-only` **8/8 OK** and `format.py --check` clean.
- [x] Pre-existing `golden_lang_doc_{json,markdown,html}` pass with byte-identical expected files (`git diff` on those three files is empty); JSON Golden parsed and checked with Python `json.loads`.
- [x] Generated artifacts regenerated (`python tools/gen_test_docs.py`, `python tools/gen_ai_index.py`, `python tools/gen_context_map.py`) and passing `--check` scripts; zh-Hans mirrors (`syntax-v0.1.md`, `guide-user-manual.md`) aligned with `mirror_parity` green.
- [x] Controlled documents bumped at most one `+0.1` round per commit (`doc_version.py --check` OK relative to HEAD `e0527fcf`).
- [ ] Commit message contains a type prefix and a number anchor — prepared: `feat(lang-asm): TC-467 document native #struct in --emit-doc (ADR-0277)`; left **uncommitted** because owner §9 authorization covered Commit 1 (`090f4266`) and Commit 2 (`e0527fcf`) only, not the implementation commit.
- [x] No new compiler warnings (MSVC `/W4` Debug and Release clean in `verify.py`).

## Documents to Sync
- [x] `docs/syntax-v0.1.md` (§4.0) + `docs/zh-Hans/syntax-v0.1.md` mirror
- [x] `docs/guide-user-manual.md` (§3.2) + `docs/zh-Hans/guide-user-manual.md` mirror
- [x] `docs/high-level-design.md` (if `lang_doc` description changes)
- [x] `docs/adr/README.md` (only to reflect owner-promoted `ADR-0277` status)
- [x] `docs/development-status.md` (snapshot: ADR count, CTest count, Open Items `#struct` doc row closed) and `docs/development-log.md` (chronicle entry)

## Actual Changes / Deviations (fill in when done)
Draft batch committed first in `090f4266` (ADR-0277 `Proposed`). Owner then instructed `先别Accept，先把上批改动的代码提交。然后再accept`;
`ADR-0277` promoted to `Accepted` (`version: 0.2`) and `TC-467` `Confirmed` in `e0527fcf` before implementation code.

**Close-out (2026-12-28)**: delivered the ADR-0277 D1–D5 model. `src/lang_doc.h` / `src/lang_doc.c`
implement `LANG_DOC_STRUCT`, AST field list (`LangDocField` array owned by model, strings borrowed from
AST/pool), struct-only rendering in JSON/Markdown/HTML, and unchanged non-struct rendering. Changed/added
files are all in the whitelist above; `docs/context-map.md` is added above as a process-generated file
(regenerated by `tools/gen_context_map.py` after `development-status.md` section-line changes, version
`0.19` -> `0.20` once). Recorded deviations/refinements from initial card text:
1. Two initial unit-test expectation typos were corrected during green bring-up (product behaviour
   followed ADR-0277): (a) an undocumented `#const` after `#struct` is not a model item, so the adjacency
   test asserts `model.n == 1` with `model.v[0]` being `Point` (name, kind, brief and fields all asserted)
   instead of asserting an extra `BUF_SIZE` item; (b) a `@param` tag explicitly written by the user is
   preserved in `params` by existing model code (`n_params == 1` after `DC002`), while fields still never
   auto-populate `params` (`n_params == 0` asserted in the adjacency/empty tests).
2. Unit HTML test asserts the `<ul><li><code>name</code> (<code>type</code>)</li>` field markup rather than
   HTML-entity escaping of metacharacters, because grammar restricts field names and type names to
   identifiers; the renderer still escapes through `html_text`.
3. Test generator script path in this card (`tools/gen_test_docs.py`) is the real path; `tests/AGENTS.md`
   table lists `tests/gen_test_docs.py` and `tests/gen_diag_codes.py`, which do not exist (reported to
   owner; `tests/AGENTS.md` left untouched as outside whitelist).
4. `docs/zh-Hans/guide-user-manual.md` previously had matching frontmatter `0.56` without the English
   `--emit-doc` paragraph in its body; the updated Chinese paragraph was inserted at the end of §3.2
   and its frontmatter set to `0.57` to match English (`mirror_parity` green).
5. Implementation is left **uncommitted** in the working tree for owner §9 authorization; commits
   `090f4266` and `e0527fcf` are local and unpushed.
