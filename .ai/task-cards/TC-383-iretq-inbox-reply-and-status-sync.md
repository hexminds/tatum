---
card_id: TC-383
title: Reply to matum iretq inbox request and sync stale status/doc numbers
level: L0
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0240]
related_task: [P26-M1]
related_inv: [INV-01, INV-07]
---

# TC-383: Reply to matum `iretq` inbox request and sync stale status/doc numbers

## Goal

Close the open cross-repo inbox request `2026-12-16-matum-iretq-native.md` with the requested
reply file, and correct stale snapshot/translation facts found during the check.

## Basis

- `TC-378` (Completed, `73d92c4`) added `iretw`/`iretd`/`iretq`; `SESSION-20261217-03` recorded
  the `iret`/`iretq` adjudication. The inbox request remained unanswered in the matum inbox.
- Probe (Release): `--syntax=nasm -f win64` `iretq` and `db 0x48, 0xCF` both yield `.text` =
  `48 CF` in COFF; matum `tests/x64_os/kernel/isr.asm` lines 98/101 already use `iretq`.
- Stale numbers in `docs/development-status.md` + ZH mirror: diagnostics 1501 vs 1506,
  `insns.dat` 4940/4240/1870 vs 4949/4243/1873, unit test checks, 318/6499/239 docs/refs/ADRs vs
  319/6516/240, and `elf64_e2e` still listed as Windows-skipped. ZH `design-linker.md` lacked
  the ADR-0240 paragraph and `testing.md` still said `elf64_e2e` runs only on Linux.

## Change Level and Rationale

L0: documentation wording/facts and a cross-repo inbox reply; no code, test, or CLI change.

## Actual Changes

- Created `matum/.ai/inbox/2026-12-16-matum-iretq-native-reply.md` (create-only inbox exception)
  with TC-378 status, supported syntax, commit `73d92c4`, byte check, acceptance commands and
  receipt instructions.
- EN/ZH `development-status.md` → 2.266: refreshed measured counts and Windows skip list.
- EN/ZH `design-linker.md` → 0.20 (ZH synced from 0.18): mirrored ADR-0240 bare-metal/VMA-LMA
  paragraph, §8 limitation, and `elf64_e2e` all-host structural description.
- EN/ZH `testing.md` → 0.50: `elf64_e2e` structural/CLI checks on all hosts, run/dynamic on Linux.
- EN/ZH `development-log.md` → 0.455: append the reply/doc-sync entry.
- `.ai/handoff-practices.md` §2 bullet about snapshot-number drift; session record.

## Verification

- No code or test change; all eight gates pass (see `SESSION-20261217-06.md`).
