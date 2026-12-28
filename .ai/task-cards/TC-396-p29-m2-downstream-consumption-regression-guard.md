---
card_id: TC-396
title: P29-M2 — downstream consumption regression guard (one consolidated bare-metal link fixture)
level: L1
status: Done
owner: funnyddq
created: 2026-12-18
completed: 2026-12-18
confirmed: 2026-12-18
related_adr: [ADR-0240, ADR-0245, ADR-0246]
related_task: [P29-M2]
related_inv: [INV-01, INV-08]
---

# TC-396 P29-M2: downstream consumption regression guard

> Authorized-by basis: `docs/plan/p29-os-kernel-shell-support.md` §3.2 (P29-M2, Accepted) and
> `docs/plan/roadmap.md` §19. Test-only change: one consolidated fixture, no CLI change, no output
> default change, no ADR.

## Goal

Guard the exact `matum` link shape that P28's per-feature tests do not combine: a multi-`.o`
bare-metal link that is **simultaneously** high-half, flat-binary, `.multiboot`-first, and
boundary-symbol-referencing. Today `tests/link/bin_e2e.py` covers the Multiboot2-first shape only
with a **single** `.o` at a **low** base; `tests/link/elf64_e2e.py` covers high-half and boundary
symbols but not the flat-binary + `.multiboot`-first combination. A regression could therefore pass
every per-feature test yet break `matum`'s real boot link.

Decision criteria:

- `tests/link/bin_e2e.py` contains **one** added fixture that links two ELF64 `.o` modules at a
  high-half `--image-base` with `--section-first .multiboot`, resolves the boundary symbol `_end`
  and a cross-module `_start` reference, omits `.bss` from the file, and asserts the exact bytes.
- §1.1 records a covered / gap / not-applicable verdict per shape.
- No CLI option is added and no output default changes.

## Basis

- Plan item: `docs/plan/p29-os-kernel-shell-support.md` §1.1 (matrix) and §3.2 (P29-M2).
- Layout rules to assert: `docs/adr/0246-flat-binary-output-and-section-ordering.md` D3 (canonical
  RX→RO→RW→`.bss` order, RVA = previous end aligned to the section's own alignment, file offset =
  RVA, `.bss` writes no file bytes), D2 (`-l`/`--dynamic-linker`/`--subsystem`/`--lma-base` and
  Mach-O/OMF inputs report `LK009`), D7 (boundary symbols resolve for binary output).
- Boundary-symbol semantics: `docs/adr/0245-*` (`_end`/`__bss_start`/`__bss_end`/`__image_start`
  reflect in-memory VMA).
- Consistency invariants: INV-01 (spec/implementation/test agree), INV-08 (identical bytes across
  hosts).

## Change Level and Rationale

**L1.** Adding a test is L0 by `AGENTS.md` §5, but this batch also edits controlled plan/status docs
and adds a regression fixture whose exact bytes become a guard; when a level is unclear, go higher
(L1). No ADR is required either way: no code, CLI, diagnostic, generated artifact, or object-format
change. A `Confirmed` task card is required before writing the fixture (`AGENTS.md` §2.1).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `tests/link/bin_e2e.py`: add one consolidated fixture block (two ELF64 objects, high-half
     `--image-base 0xFFFFFFFF80100000`, `--section-first .multiboot`, `_end` + cross-module `_start`,
     `.bss` omission) reusing the existing `asm()` / `link()` helpers; assert exact bytes and length.
   - `docs/plan/p29-os-kernel-shell-support.md` §1.1: replace the prose status cells with a
     covered / gap / N-A verdict per shape and cite the new fixture; bump the version once.
   - `docs/plan/roadmap.md` §19: update the P29-M2 status; bump once.
   - `docs/development-status.md` + `docs/development-log.md`: record M2 (status edit size-neutral).
   - `.ai/sessions/SESSION-20261218-03.md` (new handoff), `.ai/task-cards/TC-396-*.md` (this card),
     generated `.ai/task-cards/INDEX.md` + `.ai/sessions/INDEX.md`.
2. **Approach**: the fixture is deliberately a *combination* test, not a new mechanism test — it
   links `boot.o` (`.multiboot` magic + `.text` `_start: ret`) and `kern.o` (`.text` `kmain: ret` +
   `.data` `dq _end` / `dq _start` + `.bss` `resb 16`). Expected bytes are derived by hand from
   ADR-0246 D3 and confirmed byte-for-byte against Debug and Release builds.
3. **Compatibility and impact**: no CLI option and no output default change; every existing
   `bin_e2e` assertion and Golden is untouched. The added block is appended to the same script; the
   CTest case `bin_e2e` already exists, so no `tests/test-cases.cmake` name/condition change is
   required. `docs/development-status.md` sits near the snapshot cap (24576 B) — the status edit must
   be size-neutral (retire an older row rather than append).
4. **Rejected alternatives and why**:
   - **Put the fixture in `tests/link/elf64_e2e.py`**: rejected — the shape is flat-binary-specific;
     `bin_e2e.py` is the `--oformat=binary` end-to-end home and already owns `--section-first`.
   - **Also pull members from a `.a` (the plan's literal §3.2 wording)**: rejected — structurally
     impossible: `--oformat=binary` rejects `-l` with `LK009` (ADR-0246 D2), so "flat binary + `.a`
     member pull" cannot be expressed. Recorded as *not applicable* and as an `AGENTS.md` §10
     deviation (§1.1 / §3.2 wording vs ADR-0246 D2).
   - **Add a new CTest case or a new CLI option**: rejected — the plan forbids a CLI change
     (§3.2 Scope 3), and a new CTest case would add no coverage beyond the existing `bin_e2e` run.
   - **Assert only symbol values, not exact bytes**: rejected — the guard must lock the byte layout
     and `.bss` omission `matum` depends on, not just resolved values.
5. **Verification method**: fixture = the new consolidated block in `tests/link/bin_e2e.py`;
   expected-value source = **manual derivation** from ADR-0246 D3 + ADR-0245, cross-checked against
   Debug and Release builds (byte-identical, INV-08). Then the full Debug & Release
   `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure`.

## Files Allowed to Change (whitelist)

- `tests/link/bin_e2e.py`
- `tests/test-cases.cmake` (only the `bin_e2e` `PURPOSE` description)
- `docs/test-cases.md` (regenerated from `tests/test-cases.cmake`)
- `docs/plan/p29-os-kernel-shell-support.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-396-p29-m2-downstream-consumption-regression-guard.md`
- `.ai/sessions/SESSION-<date>-<nn>.md`
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No CLI option addition, no output-default change, no diagnostic change (`AGENTS.md` §8; plan §3.2).
- No edits to `tests/link/elf64_e2e.py`, `tests/link/ar_e2e.py`, `tests/unit/test_link_elf.c` (audited
  read-only in this batch), or to `src/`.
- No hand-edit of generated documentation; no edits to `docs/zh-Hans/`.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- New fixture (in `tests/link/bin_e2e.py`): `boot.o` + `kern.o`, high-half base, `.multiboot`-first;
  assert `magic @0`, `ret` bytes at the per-input `.text` slots, `le64(_end)` and `le64(_start)` in
  `.data`, file length ends at `.data` (no `.bss` bytes).
- Red-before-green: run the new block against the pre-change script first (it does not exist yet →
  the assertion is added and shown to pass only after the layout is derived and confirmed).
- Regression: re-run the whole `bin_e2e` case; confirm the pre-existing blocks are unchanged.

## Acceptance

- [x] One consolidated fixture added to `tests/link/bin_e2e.py`; Debug and Release produce identical
      bytes (56 B, verified)
- [x] §1.1 carries a covered / gap / N-A verdict per shape; the `.a` + flat-binary row is N-A
- [x] No CLI option added; no output default changed; no `src/` change
- [x] `python tools/format.py` clean; full Debug & Release
      `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure` green (310/310
      each)
- [x] `check_docs.py`, `doc_version.py --check`, `gen_ai_index.py --check`,
      `check_context_budget.py --boot` green
- [x] Deviations recorded per `AGENTS.md` §10 (`.a` + flat-binary is structurally unreachable)
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Documents to Sync

- [ ] `docs/plan/p29-os-kernel-shell-support.md` §1.1
- [ ] `docs/plan/roadmap.md` §19 (P29-M2 status)
- [ ] `docs/development-status.md` (snapshot) + `docs/development-log.md` (chronicle entry)
- [ ] `.ai/handoff-practices.md` (if a reusable lesson emerges)

## Actual Changes / Deviations (fill in when done)

- `tests/link/bin_e2e.py`: added one consolidated fixture (after the existing `--section-first .multiboot`
  block) — `boot.o` + `kern.o` linked at high-half `--image-base 0xFFFFFFFF80100000` with
  `--section-first .multiboot`; asserts `magic @0`, both `.text` `ret` slots, `le64(_end)=base+0x48`,
  `le64(_start)=base+0x10`, and file length 56 (`.bss` omitted). Docstring extended.
- `tests/test-cases.cmake`: `bin_e2e` `PURPOSE` now mentions the consolidated fixture; `docs/test-cases.md`
  regenerated (312 cases, `--check` green).
- `docs/plan/p29-os-kernel-shell-support.md` 0.2 → 0.3: new §1.1.1 per-shape coverage verdict table +
  the `.a`-pull + flat-binary N/A deviation note.
- `docs/plan/roadmap.md` 0.192 → 0.193: §1 P29 row and §19 M2 row → **Complete (`TC-396`)**.
- `docs/development-status.md` 2.279 → 2.280: phase/next-phase lines + `TC-396` row; kept within the
  24576 B cap (24492 B) by retiring the already-logged `TC-382`/`TC-379` rows.
- `docs/development-log.md` 0.467 → 0.468: new P29-M2 chronicle section.
- Deviations: the `.a`-pull + flat-binary combination named in §3.2 is structurally unreachable
  (`--oformat=binary` rejects `-l` with `LK009`, ADR-0246 D2); recorded as *not applicable* per
  `AGENTS.md` §10 rather than dropped. No other deviation; implementation matches the design proposal.
- Not committed (no authorization this session).
