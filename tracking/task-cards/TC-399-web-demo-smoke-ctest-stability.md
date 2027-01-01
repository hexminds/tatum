---
card_id: TC-399
title: Stabilize web_demo_smoke under parallel CTest
level: L0
status: Done
owner: funnyddq
created: 2026-12-18
confirmed: 2026-12-18
related_adr: []
related_task: []
related_inv: [INV-01]
---

# TC-399: Stabilize `web_demo_smoke` under parallel CTest

## Goal

Make the CTest case `web_demo_smoke` pass deterministically in a full parallel CTest run
(`ctest -j`), so Debug and Release both report 311 registered / 0 failed without excluding the
case via `ctest -E "^web_demo_smoke$"`.

## Basis

- `AGENTS.md` §2.2: test-infrastructure changes still require the full Debug/Release CTest run.
- `docs/development-status.md` "Test-environment dependencies": `web_demo_smoke` is the automated
  regression for the 10 interactive examples of `docs/web/index.html`.
- TC-304: the card that registered `website/scripts/demo-smoke.mjs` as CTest `web_demo_smoke`.

## Change Level and Rationale

**L0.** Test-harness bug fix only: `website/scripts/demo-smoke.mjs` changes, no product code, no
CLI, no diagnostic, no language-visible behavior, no generated artifact. No ADR required.

## Design Proposal (mandatory before coding)

1. **Change points and files**: `website/scripts/demo-smoke.mjs` — browser launch flags, readiness
   predicate, timeout handling, timeout diagnostics, and an exit guard.
2. **Approach**: block external network at the browser level (`--no-proxy-server`,
   `--host-resolver-rules=MAP * ~NOTFOUND`) so the Google Fonts stylesheet referenced by
   `docs/web/index.html` cannot stall the page `load` event; treat the page as ready when
   `document.readyState !== 'loading'` and the demo's own globals/DOM nodes exist; replace fixed
   iteration loops with deadline-based waits (30 s browser start, 30 s CDP connect, 60 s ready) and
   add a 60 s timeout per CDP call; report a page snapshot on timeout; add an unref'd 5 s forced-exit
   timer after cleanup so a lingering WebSocket/child process cannot hit the 300 s CTest timeout.
3. **Compatibility and impact**: test harness only; page markup, styles, demo behavior and all
   product outputs are untouched. No existing test registry or golden changes.
4. **Rejected alternatives and why**:
   - Raise only the 20 s waitReady cap: rejected — still depends on external network latency and
     leaves the case flaky under parallel load.
   - Remove the Google Fonts link from `docs/web/index.html`: rejected — changes the published
     demo page for a test-harness problem; the page should keep its intended typography.
   - Keep excluding the case with `ctest -E`: rejected — normalizes a red test and loses coverage.
5. **Verification method**: run `node website/scripts/demo-smoke.mjs` (expect 10/10 PASS) and full
   Debug/Release `ctest -j 8` (expect 311 registered, 0 failed, 2 Windows platform skips).

## Files Allowed to Change (whitelist)

- `website/scripts/demo-smoke.mjs`
- `.ai/task-cards/TC-399-web-demo-smoke-ctest-stability.md`
- `.ai/sessions/SESSION-20261218-05.md`
- `.ai/bug-log.md`
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)
- `docs/development-status.md`
- `docs/development-log.md`

## Explicitly Forbidden

- No change to `docs/web/index.html` or `docs/web/styles.css`.
- No change to `tests/CMakeLists.txt` test registration or `SKIP_RETURN_CODE`.
- No product `src/` change, no CLI/diagnostic/encoding change (`AGENTS.md` §8).
- No hand-edit of generated `.ai/*/INDEX.md`.

## Test Plan (fill in before implementation)

- Tests added/modified: none in CTest registry; `web_demo_smoke` itself is the test under repair.
- Red-phase evidence: latest full runs `ctest-debug.log` / `ctest-debug-2.log` show
  `web_demo_smoke` Failed with `页面加载超时：演示器脚本未就绪` (310/311), while standalone
  `node website/scripts/demo-smoke.mjs` is 10/10 PASS.
- Failure paths: stalled external request, slow browser startup under load, CDP call hang,
  lingering cleanup handles.

## Acceptance

- [x] Red phase reproduced: full CTest failed `web_demo_smoke`; standalone passed 10/10
- [x] Green phase: standalone 10/10 PASS; Debug and Release full `ctest -j 8` 311 registered, 0 failed
- [x] Full verification per `AGENTS.md` §2.2 test-infrastructure row: Debug/Release full CTest
- [x] No generated artifact changed; `.ai` indexes regenerated via `tools/gen_ai_index.py`
- [x] Controlled docs bumped once each (`development-status.md` 2.282 → 2.283; `development-log.md` 0.470 → 0.471)
- [x] Commit message carries a type prefix and the `TC-399` anchor
- [x] No new compiler warnings (no C source changed)

## Documents to Sync

- [x] `docs/development-status.md` (CTest row: full `ctest` 311/311)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `.ai/bug-log.md` (BUG-058) + `.ai/handoff-practices.md`
- [x] `.ai/task-cards/INDEX.md` + `.ai/sessions/INDEX.md` (regenerated)

## Actual Changes / Deviations (fill in when done)

- `website/scripts/demo-smoke.mjs`: added `--no-proxy-server` and
  `--host-resolver-rules=MAP * ~NOTFOUND`; readiness predicate now checks
  `document.readyState !== 'loading'` plus `TATUM_LEXER_DFA` and the demo DOM nodes; deadline-based
  waits 30/30/60 s; 60 s per-CDP-call timeout; timeout error includes a page snapshot; unref'd 5 s
  forced-exit guard after cleanup.
- Verification: `node website/scripts/demo-smoke.mjs` 10/10 PASS (~2.1 s); Debug
  `ctest --test-dir build -C Debug -j 8` 311 registered / 100% passed / 0 failed;
  Release `ctest --test-dir build-release -C Release -j 8` 311 registered / 100% passed / 0 failed
  (after rebuilding the stale `build-release/` tree, which had 309 tests registered).
- Deviations: none.
