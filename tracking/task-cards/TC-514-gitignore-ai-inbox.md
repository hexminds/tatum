---
card_id: TC-514
title: Ignore local cross-repo handoff directory .ai/inbox/*
level: L0
status: In Progress
owner: funnyddq
created: 2027-01-01
related_fr: []
related_adr: []
related_task: []
---

# TC-514 · Ignore `.ai/inbox/*` in `.gitignore`

## Goal

Ignore `.ai/inbox/*` (keeping `!.ai/inbox/.gitkeep`) in `.gitignore` so cross-repo handoff memos
do not pollute `git status`.

## Whitelist

- `.ai/task-cards/TC-514-gitignore-ai-inbox.md`
- `.gitignore`
