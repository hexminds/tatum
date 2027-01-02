---
card_id: TC-534
title: "Make .ai/handoff-practices.md the single cross-AI memory and reduce .workbuddy/memory/MEMORY.md to a pointer"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_inv: [INV-01]
related_adr: []
related_bugs: []
whitelist:
  - .ai/handoff-practices.md
  - .ai/README.md
  - .ai/sessions/SESSION-20270102-11.md
  - .ai/sessions/INDEX.md
  - .ai/STATUS.md
  - tracking/task-cards/TC-534-cross-ai-memory-home.md
  - tracking/task-cards/INDEX.md
---

# TC-534 Make the Cross-AI Memory Home Explicit (Pointer-Only `MEMORY.md`)

## Goal

Project knowledge that only lives in `.workbuddy/memory/` (gitignored, WorkBuddy-private:
`MEMORY.md` plus eight topic notes) must be reachable by every AI. Keep
`.ai/handoff-practices.md` as the one curated cross-AI pitfall index, lift the traps that
the 2026-12-05 pass had not yet carried over, and reduce
`.workbuddy/memory/MEMORY.md` to a pointer that redirects every future WorkBuddy session
to the tracked channel. Documentation only; no behavior change.

## Basis

- Contract: `AGENTS.md` §6 note "工具私有记忆非事实源" and §2 step 8 (per-round handoff
  sync); `.ai/README.md` "与 `.workbuddy/` 的分工".
- Prior migration 2026-12-05 (`SESSION-20261205-02`) created `.ai/handoff-practices.md`
  and made `MEMORY.md` a thin mirror, but it regrew into a private full copy carrying
  stale status numbers (2026-12-02 snapshot, HEAD `49f427a`), duplicating and conflicting
  with `docs/development-status.md` as the single source of numbers (`AGENTS.md` §6).
- User instruction 2027-01-02: `.workbuddy` is only visible to this AI — give a solution
  and put the knowledge where other AIs can find it.

## Change Level and Rationale

L0: documentation and process wording only; no code, CLI, diagnostic, generated artifact
or language behavior changes. No ADR.

## Design Proposal

1. **Change points and files**:
   - `.workbuddy/memory/MEMORY.md` (local, untracked): rewrite as a pointer-only stub —
     entry points (AGENTS.md, `.ai/STATUS.md`, `.ai/sessions/`, `.ai/handoff-practices.md`,
     `docs/development-status.md`, `docs/adr/`, `tracking/`), where new knowledge must be
     written, and one WorkBuddy-only note (host `TEMP`/`TMP` workaround) that is not a
     project fact. Drop the stale status/numbers block.
   - `.ai/handoff-practices.md`: append the missing traps section by section (§1 env,
     §2 tests, §3 tables/encoder, §4 disasm, §5 object formats, §6 diagnostics, §7
     frontends) and add the "existing checkout may lag behind master" clause to the macOS
     (`silverfox`) entry.
   - `.ai/README.md`: state that `MEMORY.md` is pointer-only.
   - Leave the other `.workbuddy/memory/*.md` files untouched (user: 不清理 `.workbuddy`).
2. **Approach**: reuse the existing tracked channel instead of adding a new directory or
   doc framework — `AGENTS.md` → `.ai/STATUS.md` → `.ai/sessions/` →
   `.ai/handoff-practices.md` → `docs/` / ADRs. `MEMORY.md` is the file WorkBuddy injects
   into every session, so making it a pointer reaches future sessions without tool config
   changes.
3. **Compatibility and impact**: `.ai/` docs only; `.ai` is excluded from the code
   fingerprint by `tools/verify.py` (`_is_doc_only_path`), so pure-doc verification
   (`--gates-only` / `--docs-only`) applies and no rebuild or CTest is needed.
4. **Rejected alternatives**:
   - *Track `.workbuddy/` or symlink it into the repo*: already rejected in
     `.ai/README.md` (auto-appended scratch, noisy diffs, second source of truth that
     gates cannot check).
   - *Create a new controlled doc or an `.ai/notes/` verbatim copy of the eight notes*:
     duplicates `handoff-practices.md` and the `docs/design-*.md` authorities; two places
     to drift.
   - *Keep `MEMORY.md` as a full mirror*: already drifted (stale numbers) and invisible
     to other AIs.
5. **Verification**: read every bullet of the eight private notes against the matching
   `handoff-practices.md` section; `python tools/gen_ai_index.py` after adding the card
   and session; `python tools/verify.py --gates-only`; `git diff --check`.

## Explicitly Forbidden

- Deleting `.workbuddy/memory/` files or moving them into git.
- Recording running numbers, task status or HEAD in `.ai/handoff-practices.md`.
- Editing `AGENTS.md` or `docs/` in this card.

## Test Plan

Pure documentation change: no CTest. Gates (`--gates-only`), `git diff --check`, and
`python tools/check_context_budget.py --boot`.

## Acceptance

- [x] `MEMORY.md` is pointer-only; no facts, status or numbers remain in it
- [x] Missing traps from the eight private notes merged into the matching
      `.ai/handoff-practices.md` sections
- [x] `.ai/README.md` states the pointer-only rule
- [x] `python tools/gen_ai_index.py` regenerated the indexes
- [x] `python tools/verify.py --gates-only` passes (10/10)
- [x] Session record `SESSION-20270102-11.md` written in English

## Documents to Sync

- [x] `.ai/handoff-practices.md` (§1–§7 additions + macOS host clause)
- [x] `.ai/README.md`
- [x] `.ai/sessions/SESSION-20270102-11.md`
- [x] `.ai/STATUS.md`, `.ai/sessions/INDEX.md`, `tracking/task-cards/INDEX.md` (generated)

## Actual Changes / Deviations

- `.workbuddy/memory/MEMORY.md` rewritten as a pointer page (untracked; not deletable by
  git). The eight topic notes and the dated logs were left untouched.
- `.ai/handoff-practices.md`: added 30 entries across §1–§7 (Windows `TEMP`/`TMP` workaround,
  clang-cl/UBSan trap, Windows ASan LSan, `bench_memory.py`, 3DNow!/GFNI/`vpcompress`,
  `expect_nops`, label-name reject set, `gprW`/`regs.dat`, immediate-code sync, capability
  gating, `0F 0D` sources, EVEX decode details, repeated prefixes, `lang_fmt_is_obj`,
  ELF32/Mach-O layouts, `type` directive, struct diff scripts, `CL016`, suppression
  implementation, `--show-suppressed`, DS summary, coverage shape, data-directive bounds,
  `%line` chains, listing source state, `-E`/`-M` normalization, `LangAsmOptions`) and
  amended the `silverfox` entry with the stale-checkout clause.
- `.ai/README.md`: pointer-only rule bullet referencing this card.
- Deviations: none. Other private notes remain local drafts (history is already in
  `tracking/development-log.md` and `.ai/sessions/`).
