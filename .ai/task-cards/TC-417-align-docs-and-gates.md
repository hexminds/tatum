---
card_id: TC-417
title: Align architecture documentation with the code and add a zh-Hans mirror version gate
level: L1
status: Done
owner: funnyddq
created: 2026-12-24
related_adr: [ADR-0053]
related_task: [PLAN-ARCH-REMEDIATION Batch A]
related_inv: [INV-01]
---

# TC-417 Align architecture documentation with the code and add a zh-Hans mirror version gate

## Goal

Make the controlled documentation and the derived cross-AI index describe the code that actually
exists, and add a gate that reports a Chinese mirror file whose frontmatter version no longer
matches its English source. After this batch:

- `high-level-design.md` §1 no longer claims that `INSN_FORMS` has a per-compilation-unit static
  copy, and its `lang_exec` dependency list matches the include graph;
- `.ai/handoff-practices.md§ points at the current Ninja single-config build layout instead of the
  pre-TC-415 multi-config tree;
- a stale or missing `docs/zh-Hans/` counterpart is reported by a script and by a CTest case,
  introduced in report mode first and tightened to a gate afterwards.

No assembler, linker, archiver or `tatum-nm` behaviour changes, and no CLI contract changes.

## Basis

- Specification clause: AGENTS.md §1 (single source of truth priority), §3 (INV-01: specification,
  implementation and tests describe the same behaviour), §9 (controlled documents are bumped before
  commit).
- Design section: `docs/high-level-design.md§ §1 (module layout, dependency direction,
  `lang_disasm` entry), `docs/process/document-versioning.md§ §4 (mirror copies the English
  version verbatim).
- ADR: ADR-0053 (the disassembler shares the instruction tables) — the statement corrected here is
  the one that ADR-0053 produced.
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch A (findings F-06, F-09, F-10).
- Authority for the corrected build layout: `docs/operations.md§ §1.6 (single source of truth).

## Change Level and Rationale

L1 — internal details plus a new development-time check script. The documentation wording fixes are
L0 on their own; adding a check script and registering a CTest case keeps the batch at L1 because no
public API, CLI contract, diagnostic wording or generated artifact changes, and no runtime
dependency is added (the script uses only the Python 3 standard library, INV-05).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/high-level-design.md§ — correct the `lang_disasm` entry's table-copy rationale and add
     `lang_asm` to the `lang_exec` dependency list (one +0.1 round).
   - `docs/development-log.md§ — append one chronicle entry for this batch.
   - `docs/development-status.md§ — record the batch in the status table (one +0.1 round).
   - `.ai/handoff-practices.md§ — rewrite the two stale build-layout bullets against
     `docs/operations.md§ §1.6.
   - `tests/check_docs.py§ — add a mirror frontmatter parity check: for every English document that
     has a `docs/zh-Hans/` counterpart, the counterpart's `version:` and `last_reviewed:§ must equal
     the English file's; report missing counterparts as a separate, non-fatal list.
   - `tests/test-cases.cmake§ — register the new check as a CTest case.
   - `docs/test-cases.md§ — regenerate with `python tests/gen_test_docs.py§.
2. **Approach**: the parity check reuses the existing frontmatter parser in `check_docs.py§; it reads
   both files and compares two scalar fields, so it needs no new parsing logic. The check is
   introduced in **two steps**, because the measured drift is already wide: on 2026-12-24, of 349
   mirrored pairs, **132 are aligned and 217 are misaligned**, and 5 English documents have no
   mirror. Step 1 is report mode — the script prints the misaligned pairs and the count and never
   fails. Step 2 adds a baseline file (`tests/zh_hans_mirror_baseline.txt§) listing the pairs that
   are known to be misaligned; the check then fails only for pairs outside the baseline, and the
   baseline shrinks as the mirror catches up. A mirror whose version is *ahead* of its English
   source is always an error, because translation lag cannot explain that direction. A missing
   mirror stays a warning, because AGENTS.md §1 states the mirror is translated batch by batch
   during the framework stage and must not block the English source.
3. **Compatibility and impact**: documentation-only plus one new CTest case. Existing Golden files
   are unaffected. The new CTest case changes the ctest case count (325 → 326), which is a number
   reported in `docs/development-status.md§ and must be refreshed in the same batch (AGENTS.md §6:
   run numbers are measured, never remembered).
4. **Rejected alternatives and why**:
   - (a) Requiring every English document to have a mirror file — rejected: AGENTS.md §1 makes the
     mirror a manually maintained translation that is translated batch by batch; making absence an
     error would block the English source.
   - (b) Fixing the mirror by re-translating all 351 files — rejected: out of scope for a gate
     batch, and the framework stage explicitly defers translation.
   - (c) Checking parity in `tools/doc_version.py§ — rejected: that script implements the commit
     lock for English sources and is exempt for `zh-Hans§; adding mirror rules there would mix two
     different responsibilities and break its documented exemptions.
   - (d) Making the check a hard error immediately — rejected: 217 pairs are currently misaligned,
     so a hard gate would fail the whole tree on day one and force a bulk header rewrite of the
     mirror that would look like translation work without being translation work. The baseline-file
     step turns the existing debt into a shrinking, measurable list instead.
5. **Verification method**: expected values are the frontmatter fields themselves — for a chosen
   pair (`docs/high-level-design.md§ / `docs/zh-Hans/high-level-design.md§) the script must report
   parity when the versions match and must report a mismatch when a temporary copy with a different
   version is injected in a scratch directory. The corrected design statements are checked by
   re-reading `src/lang_insn_tables.h§ and the include graph.

## Files Allowed to Change (whitelist)

- `docs/high-level-design.md§
- `docs/development-log.md§
- `docs/development-status.md§
- `docs/test-cases.md§ (generated)
- `.ai/handoff-practices.md§
- `tests/check_docs.py§
- `tests/test-cases.cmake§

## Explicitly Forbidden

- No hand edits to generated artifacts; `docs/test-cases.md§ is regenerated by the generator
  (ADR-0003, AGENTS.md §8).
- No version bump twice for one document in one commit (`document-versioning.md§ §5).
- No change to the Chinese mirror's own version numbers: the mirror copies the English values.
- No change to any C source, diagnostic code or CLI option.

## Test Plan (fill in before implementation)

- Tests added/modified: one new CTest case (mirror parity check) registered in
  `tests/test-cases.cmake§; the existing doc gates keep running unchanged.
- Red-phase command and expected failure: `python tests/check_docs.py§ after deliberately editing a
  scratch mirror copy's version → the new check must report that pair as misaligned; without the
  check the command exits 0.
- Failure paths: a mirror file with a missing frontmatter field, a mirror with a mismatched
  `last_reviewed§, a mirror whose version is ahead of its English source (must always fail), and an
  English file without a mirror (must be a warning, not an error).

## Acceptance

- [x] Red phase: the parity check fails on an injected mismatch before the fix is complete
- [x] Green phase: `python tests/check_docs.py§ and `python tests/gen_test_docs.py --check§ pass,
      and the full Debug and Release ctest suites pass
- [x] Full verification run per AGENTS.md §2.2 rows "纯文档/注释" and "新增/修改 CTest 用例"
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one +0.1 round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/high-level-design.md§
- [x] `docs/development-status.md§
- [x] `docs/development-log.md§
- [x] `.ai/handoff-practices.md§
- [x] `docs/plan/architecture-remediation-plan.md§ (batch A close-out)

## Actual Changes / Deviations (fill in when done)

- Owner confirmed Batch A (user instruction 2026-12-24 "继续开发") and the card ran as designed.
- `.ai/handoff-practices.md` F-10 repair had already landed in commit `043d717d`; no further edit was needed there (only the new mirror-gate practical bullet was appended in this batch).
- `docs/high-level-design.md` §1 corrected both statements (F-06): `INSN_FORMS` is `extern` with one definition in `lang_insn_tables.c`; `lang_asm` added to the `lang_exec` dependency set.
- `tests/check_docs.py` now carries `--mirror-parity` and `check_mirror_parity()`; the gate ran with a baseline from the start (`tests/zh_hans_mirror_baseline.txt`, 220 entries). Measured 2026-12-24: 349 pairs, 129 aligned, 220 behind baseline, 0 ahead, 5 English docs without a mirror (warnings).
- CTest case `mirror_parity` registered in `tests/CMakeLists.txt` and described in `tests/test-cases.cmake`; `docs/test-cases.md` regenerated.
- Deviations: the whitelist omitted `tests/CMakeLists.txt` (required to register the new CTest case) and `tests/zh_hans_mirror_baseline.txt` (named in the design proposal); both were changed as part of the card's stated intent.
