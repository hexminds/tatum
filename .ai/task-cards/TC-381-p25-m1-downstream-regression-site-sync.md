---
card_id: TC-381
title: "P25-M1 downstream regression & docs site sync (L0)"
level: L0
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
---

# TC-381: P25-M1 Downstream Regression & Docs Site Sync

## Goal

Close P25-M1 acceptance: verify `matum` against the current Release binaries (including
`TC-379`), including bootstrap fixed point, SDK-free linking and the full test suite, then
rebuild and deploy the docs site so `tatum.hexminds.com` is synced past `73d92c4`.

## Basis

- P25 M1 acceptance in `docs/plan/roadmap.md` §15: "`matum` bootstrap fixed-point and all
  categories pass; `tatum.hexminds.com` HTTP 200 and synced past `73d92c4`".
- `docs/operations.md` §5.1 docs-site release procedure.
- Prior P23-M1 practice (`SESSION-20261215-11`): `MATUM_TOOLCHAIN=tatum` + `bootstrap.ps1
  -Toolchain tatum` + SDK-free `stage2.exe` link.

## Change Level & Rationale

L0: verification and documentation/deployment only; no product-code or test change.

## Approach

1. Rebuild Release so `build-release/bin/Release/` includes `TC-379`
   (`src/lang_asm_parse.c` postdated the existing binaries).
2. Respect the cross-repo zero-write rule while `matum` has concurrent WIP: export `matum`
   HEAD (`6d1ec18`) with `git archive` into `temp/p25m1/matum`. Copy the three untracked
   `.asm` fixtures required by `x64_os` (`tests/x64_os/boot/mbr.asm`, `boot/loader.asm`,
   `kernel/isr.asm`; ignored by matum's `*.asm` rule).
3. Run L1 bootstrap, L2 bootstrap (`-Mode l2`), SDK-free `stage2` link, and the full
   `test.ps1` suite (then `l2_stage3.exe` suite) against the Release binaries.
4. Sync EN/ZH roadmap/status/log, close P25, rebuild and deploy `website/`.

## Whitelist

- `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`
- `docs/development-status.md`, `docs/zh-Hans/development-status.md`
- `docs/development-log.md`, `docs/zh-Hans/development-log.md`
- `.ai/task-cards/TC-381-p25-m1-downstream-regression-site-sync.md`
- `.ai/sessions/SESSION-20261217-04.md`
- `.ai/handoff-practices.md`

## Verification

- Release rebuild: `tatum.exe` / `tatum-link.exe` current (includes `TC-379`).
- L1 bootstrap: `native bootstrap OK`, `stage1.asm == stage2.asm`
  (`14553AE1B26044BA5661A54D7311D8D2AAF9D3CE1759D8DE996FB1A03A8DD047`).
- L2 bootstrap: `native L2 bootstrap OK (12 modules)`, `l2_stage2 == l2_stage3` for all 12.
- SDK-free: `tatum-link --image-base 0x400000 -e matum_start --subsystem console -o
  stage2_sdkfree.exe stage1.obj -L C:\Windows\System32 -l kernel32` → `rc=0`; running
  `stage2_sdkfree.exe stage2.mtm` yields `stage2.asm` with the same SHA-256.
- Full suite (`MATUM_TOOLCHAIN=tatum`, `-NoReport`): **326/326** across 32 categories.
- `x64_os` note: the first archive-copy run failed `build_image` only because the ignored
  `.asm` fixtures were missing; after copying them, `x64_os` passes 3/3
  (`build_image`, `bochs_boot_long_mode`, `bochs_shell_cli`).
- Docs gates: all eight pass; site check `check_doc_links.py --site` 2836 links OK.
- Deploy + live verification recorded in `.ai/sessions/SESSION-20261217-04.md`.

## Actual Changes & Deviations

Verification-only card; no code/test changes. `matum` repo untouched (zero write).
