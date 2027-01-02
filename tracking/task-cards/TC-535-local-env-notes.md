---
card_id: TC-535
title: "Add gitignored .local environment notes (AGENTS.local.md + host sheets) mirroring matum"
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
  - .gitignore
  - .ai/README.md
  - .ai/handoff-practices.md
  - .ai/sessions/SESSION-20270102-12.md
  - .ai/sessions/INDEX.md
  - .ai/STATUS.md
  - tracking/task-cards/TC-535-local-env-notes.md
  - tracking/task-cards/INDEX.md
---

# TC-535 Add Local Environment Notes under `.local/`

## Goal

Mirror matum's private `.local/` layout in tatum: a gitignored
`.local/AGENTS.local.md` entry that gathers local build-environment details (Windows host
environment-variable pitfalls, local/remote verification conventions) and links the
per-host sheets `ubuntu.md` / `silverfox.md`, each marked **read only when needed —
do not read by default**. Documentation only; no behavior change.

## Basis

- User instruction 2027-01-02: create a `.local` folder with `AGENTS.local.md` holding
  local build-environment config (Ubuntu, macOS) and environment-variable pitfalls,
  following matum's setup; emphasize "按需读取，不要直接读".
- matum reference (read-only): `.local/AGENTS.local.md`, `.local/ubuntu.md`,
  `.local/silverfox.md`; `.gitignore` ignores `.local/`; matum AGENTS.md notes the local
  entry as private.
- tatum's tracked cross-AI environment facts remain in `docs/operations.md` §1/§3 and
  `.ai/handoff-practices.md` §1; `.local/` only carries machine-specific values.

## Change Level and Rationale

L0: local notes plus a `.gitignore` entry and pointers in `.ai/` docs; no code, CLI,
diagnostic, generated artifact or language behavior.

## Design Proposal

1. **Change points and files**:
   - `.local/AGENTS.local.md` (gitignored, never committed): private entry — on-demand
     host index, Windows env-var/launch pitfalls (proxy duplicates → MSB6001,
     `PYTHONPATH` safe-delete, `TEMP`/`TMP` IO003, PowerShell launch shell, MASM
     `MSYS2_ARG_CONV_EXCL`, PowerShell BOM on `git commit -F -`), local-first/remote-verify
     conventions, language preference.
   - `.local/ubuntu.md` and `.local/silverfox.md` (gitignored): host sheets with SSH,
     repo paths/PATH, measured toolchain versions, build/CTest notes.
   - `.gitignore`: ignore `/.local/` next to `/.workbuddy/`.
   - `.ai/README.md` and `.ai/handoff-practices.md` §1: one pointer each, both marking the
     host sheets read-on-demand.
2. **Approach**: copy matum's three-file pattern (entry + per-host sheets) because that is
   the user's reference; keep host specifics out of git (machine-specific values) and out
   of `AGENTS.md` (red zone, and only 33 bytes of the 16 KB cap remain).
3. **Compatibility and impact**: only `.gitignore` and `.ai/` docs change; `.local/` is
   ignored so `git status` stays clean. Pure docs → gates only, no rebuild/CTest.
4. **Rejected alternatives**:
   - *Put host sheets into `docs/operations.md` / `.ai/handoff-practices.md`*: these hold
     generic "symptom → criterion → source" entries without machine-specific values
     (accounts, exact paths, DHCP addresses).
   - *Add the matum-style "read at session start" line to `AGENTS.md`*: red-zone change
     and no byte headroom; pointer placed in `.ai/README.md` and
     `.ai/handoff-practices.md` §1 instead, with the host sheets explicitly on-demand.
   - *Track `.local/`*: defeats the private-local purpose and prior repo decision.
5. **Verification**: `git check-ignore -v .local/AGENTS.local.md` reports `/.local/`;
   `git status --short` lists no `.local/`; `python tools/gen_ai_index.py`;
   `python tools/verify.py --gates-only` passes 10/10.

## Explicitly Forbidden

- Committing any `.local/` file.
- Putting cross-AI facts (numbers, status, decisions) in `.local/` instead of `.ai/`/`docs/`.

## Test Plan

Pure documentation change: no CTest; gates, `git check-ignore`, `git diff --check`.

## Acceptance

- [x] `.local/AGENTS.local.md`, `.local/ubuntu.md`, `.local/silverfox.md` created (untracked)
- [x] `/.local/` ignored in `.gitignore`
- [x] Host sheets marked read-on-demand in `AGENTS.local.md` and the `.ai/` pointers
- [x] `python tools/gen_ai_index.py` run; `python tools/verify.py --gates-only` passes 10/10

## Documents to Sync

- [x] `.gitignore`
- [x] `.ai/README.md`
- [x] `.ai/handoff-practices.md` §1 pointer
- [x] `.ai/sessions/SESSION-20270102-12.md`
- [x] `.ai/STATUS.md`, `.ai/sessions/INDEX.md`, `tracking/task-cards/INDEX.md` (generated)

## Actual Changes / Deviations

- Created `.local/AGENTS.local.md`, `.local/ubuntu.md`, `.local/silverfox.md` (local,
  gitignored); contents from tatum's own measurements (`SESSION-20270102-10.md` macOS
  verification, Ubuntu TC-533 run) and matum's host toolchain notes where the same host
  was measured.
- `.gitignore`: added `/.local/` with a comment next to `/.workbuddy/`.
- `.ai/README.md` and `.ai/handoff-practices.md` §1: pointer bullets marking host sheets
  on-demand.
- Deviations: `AGENTS.md` untouched (red zone + 16 KB cap headroom of 33 bytes); the
  matum-style session-start line was not added — pointer lives in `.ai/` instead.
