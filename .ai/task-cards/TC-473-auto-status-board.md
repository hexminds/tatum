---
card_id: TC-473
title: Replace manual development-status.md closeout with auto-generated .ai/STATUS.md
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-28
related_fr: []
related_adr: []
related_task: [matum TC-0198, atalanta TC-060]
---

# TC-473 Auto-Generated `.ai/STATUS.md` & Zero-Manual-Status Daily Closeout

## Goal

Eliminate the recurring time and token cost of manually trimming `docs/development-status.md` (currently 22.6 KB / 24 KB cap) on every task closeout and reading it whole at every session start. Generate a deterministic, compact `.ai/STATUS.md` (<= 6 KB) via `tools/gen_ai_index.py`, switch session startup to `.ai/STATUS.md` + latest `SESSION`, and demote `docs/development-status.md` to milestone-only snapshots.

## Design Proposal (5 Elements)

1. **Change points and files**:
   - `tools/gen_ai_index.py`: generate and `--check` `.ai/STATUS.md` alongside `.ai/sessions/INDEX.md` and `.ai/task-cards/INDEX.md`, derived purely from repo files (cards, sessions, `docs/adr/[0-9]*.md`, `.ai/bug-log.md` Open bugs) with zero git-HEAD/timestamp drift.
   - `tools/check_context_budget.py`: add `.ai/STATUS.md` (6 KB cap) to `RULES`; switch `boot_files()` to read `.ai/STATUS.md` instead of `docs/development-status.md`.
   - `AGENTS.md`: update §2 startup reading and §9 closeout to use `.ai/STATUS.md` + latest `SESSION` and remove daily manual edits to `docs/development-status.md` / `docs/development-log.md` (keeping `AGENTS.md` <= 16 KB).
   - `docs/process/dev-test-playbook.md` and `docs/zh-Hans/process/dev-test-playbook.md`: update Stage 1 and Stage 6 closeout to use `.ai/STATUS.md` via `python tools/gen_ai_index.py`.
   - `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/SESSION-20261228-15.md`, `.ai/sessions/INDEX.md`: generated outputs and handoff.
2. **Approach**:
   - Keep `.ai/STATUS.md` bounded to counts + active non-Done cards + recent 5 cards + recent 5 sessions + Open bug IDs (~2 KB forever).
   - Keep `docs/development-status.md` intact as a milestone-level snapshot (updated only on milestone transitions, read on demand).
3. **Compatibility and impact**:
   - Zero impact on assembler, linker, disassembler, generated tables, or CTest assertions.
   - All 8 T0 gates remain green; startup boot tokens drop from ~10,162 to ~4,700.
4. **Rejected alternatives and why**:
   - **Embedding `git log` in `.ai/STATUS.md`**: rejected because commit advances `HEAD` and breaks `gen_ai_index.py --check`.
   - **Raising `development-status.md` cap above 24 KB**: rejected because it worsens startup token burn without eliminating manual rewriting.
5. **Verification method**:
   - Run `python tools/gen_ai_index.py` and `--check` → exit `0`, `.ai/STATUS.md` <= 3 KB.
   - Run `python tools/check_context_budget.py --boot` → exit `0` with reduced boot tokens.
   - Run `python tools/verify.py --gates-only` → 8/8 gates PASS (exit `0`).

## Files Allowed to Change (Whitelist)

- `tools/gen_ai_index.py`
- `tools/check_context_budget.py`
- `AGENTS.md`
- `docs/process/dev-test-playbook.md`
- `docs/zh-Hans/process/dev-test-playbook.md`
- `.ai/STATUS.md`
- `.ai/task-cards/TC-473-auto-status-board.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261228-15.md`
- `.ai/sessions/INDEX.md`

## Acceptance

- [x] `tools/gen_ai_index.py` generates and checks `.ai/STATUS.md` deterministically (<= 6 KB)
- [x] `tools/check_context_budget.py --boot` uses `.ai/STATUS.md` instead of `docs/development-status.md`
- [x] `AGENTS.md` (0.23→0.24, <= 16 KB), `docs/process/dev-test-playbook.md` (0.5→0.6), and `docs/zh-Hans/process/dev-test-playbook.md` (aligned 0.6) updated
- [x] `python tools/verify.py --gates-only` passes 8/8 gates (exit `0`)
