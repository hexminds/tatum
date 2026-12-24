---
card_id: TC-418
title: Unify the 16-bit and 64-bit instruction interpreters in src/exec.c into one width-parameterised core
level: L1
status: Draft
owner: funnyddq
created: 2026-12-24
related_adr: []
related_task: [PLAN-ARCH-REMEDIATION Batch B]
related_inv: [INV-01]
---

# TC-418 Unify the 16-bit and 64-bit instruction interpreters in src/exec.c

## Goal

Replace the two parallel interpreter paths in `src/exec.c§ with a single execution core parameterised
by operand width, so that flag semantics and ModRM decoding exist in exactly one implementation.
After this batch, a defect in flag computation cannot exist in one width and be absent in the other,
because there is only one place that computes a flag.

Execution results — register values, flags, memory writes and the returned status — must be
bit-identical to the pre-refactor behaviour for every instruction the interpreter currently supports.

## Basis

- Specification clause: AGENTS.md §3 (INV-01: specification, implementation and tests describe the
  same behaviour).
- Design section: `docs/high-level-design.md§ §1 (`exec` is the interactive front end's execution
  engine; it has no dependency on the assembler).
- ADR: none required — L1 internal refactor, no public API, CLI contract, diagnostic wording or
  emitted byte changes.
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch B (finding F-01).
- Existing coverage: `tests/unit/test_exec.c§ (15.5 KB) plus the interactive front end's own
  Golden cases.

## Change Level and Rationale

L1 — internal implementation detail. The module's external behaviour, its header
(`src/exec.h§), the `tatum-dbg§ CLI contract and every observed execution result are unchanged.
Judgment basis: `change-control.md§ §1 lists "internal implementation details" and "local refactors
that do not change the contract" as L1; no language-visible behaviour changes, so the L2 trigger
("language-visible behaviour") is not met.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/exec.c§ — replace `exec_step16§ / `exec_step_wide§ and their duplicated helper families
     with one core; keep two thin entry shims that select the width.
   - `src/exec.h§ — unchanged unless a helper must become visible; the public surface stays as it is.
   - `tests/unit/test_exec.c§ — extend the existing cases to cover both widths for the instructions
     whose flag semantics are shared.
   - `docs/development-status.md§ / `docs/development-log.md§ — batch record (one +0.1 round each).
2. **Approach**: one interior state struct holding the machine state (registers, flags, memory
   window, instruction pointer) and one `step(width)§ dispatcher; the width selects the operand
   size, the address size and the REX handling. The existing 64-bit path is the reference
   implementation for semantics, because it already handles REX and 64-bit addressing; the 16-bit
   path is folded into it by restricting the width parameter. Flag computation becomes one function
   taking the operand width, and ModRM decoding becomes one function taking the address size.
   Nothing in the module gains a dependency: it stays free of assembler and object-file code.
3. **Compatibility and impact**: no emitted bytes and no CLI contract change. The observable
   behaviour of every currently supported instruction must be identical, including the order in
   which flags are written and the exact values of undefined-result cases. No Golden file changes.
   The interpreter is used by `tatum-dbg§ (interactive front end) and by the `exec§ unit test
   program only.
4. **Rejected alternatives and why**:
   - (a) Keep both paths and add a cross-check test that runs the same program on both — rejected:
     16-bit and 64-bit execution are not comparable for the same program, and the duplication would
     remain in the code, which is the actual defect.
   - (b) Generate both paths from one template at build time — rejected: it introduces a generator
     and a generated artifact for a module of about 1,400 lines, and the generator would itself
     become a second source of truth for flag semantics.
   - (c) Port the interpreter to the existing disassembler's decode tables so that the interpreter
     reuses the decoder — attractive for consistency but it couples the interpreter to the
     instruction tables and would change the interpreter's dependency footprint; deferred.
5. **Verification method**: expected values come from the current implementation's observable
   behaviour — every existing case in `tests/unit/test_exec.c§ must pass unchanged, and the
   red-phase test asserts one specific flag result per width (CF/PF/AF/ZF/SF/OF after ADD, SUB,
   INC, DEC, SHL and a compare) whose expected values are derived by hand from the Intel SDM
   flag tables, cross-checked against the pre-refactor binary's output.

## Files Allowed to Change (whitelist)

- `src/exec.c§
- `src/exec.h§
- `tests/unit/test_exec.c§
- `docs/development-status.md§
- `docs/development-log.md§

## Explicitly Forbidden

- No change to the observable behaviour of any instruction, including undefined-result cases.
- No new dependency from `exec§ onto assembler, object-file or diagnostic modules.
- No change to any diagnostic code or diagnostic wording (INV-07).
- No hand edits to generated artifacts (AGENTS.md §8).

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c§ — add width-parameterised flag and ModRM cases for
  both widths.
- Red-phase command and expected failure: the new cases assert the flag values of the width that
  currently lacks coverage; before the refactor they must fail (or the unified helper does not yet
  exist), and the command is `ctest --test-dir build/release -R test_exec§.
- Failure paths: 16-bit forms of the instructions that only have 64-bit coverage today, and the
  segment-override / address-size edge cases the two decoders currently treat differently.

## Acceptance

- [ ] Red phase: the new tests were seen failing (record command + failure count)
- [ ] Green phase: `test_exec§ green and the full Debug and Release ctest suites green
- [ ] Full verification run per AGENTS.md §2.2 row "编码器/词法/解析器/执行器核心代码"
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one +0.1 round
- [ ] Commit message contains a type prefix and a number anchor
- [ ] No new compiler warnings

## Documents to Sync

- [ ] `docs/development-status.md§
- [ ] `docs/development-log.md§
- [ ] `docs/high-level-design.md§ (only if the module's dependency description changes)

## Actual Changes / Deviations (fill in when done)

Not started — card is `Draft§; implementation requires owner confirmation.
