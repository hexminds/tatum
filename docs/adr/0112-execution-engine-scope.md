---
title: Scope and start conditions for the machine-code execution engine
adr_id: ADR-0112
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0112 Scope and start conditions for the machine-code execution engine

- **Status**: Accepted (2026-11-29T19:26:47+08:00; the user chose "start the minimal execution-engine loop" on the option card, i.e. approved revoking the Non-goal and starting the scope authorised by this ADR)
- **Date**: 2026-11-29
- **Impact scope**: `docs/charter.md` §3 Non-goals, `docs/adr/0052` §4 D4, `docs/plan/roadmap.md` §12 P17 boundary; future new `src/exec.*` and `tatum-dbg`'s `G`/`T`/`R` commands
- **Related**: read-only probe [`../comparison/instruction-coverage-probe-2026-11.md`](../comparison/instruction-coverage-probe-2026-11.md) §2, AGENTS.md §4/§5 (L3 needs approval + Accepted ADR)

## 1. Background and problem

The user asked to add common debugging features to `tatum-dbg` such as single-stepping, viewing registers and setting registers. The read-only probe (`instruction-coverage-probe-2026-11.md` §2) confirmed that the current code has no CPU state, no memory model and no machine-code execution engine — `lang_exec.*` executes the metalanguage, `lang_disasm.*` only decodes to text, and `dbg.c` only holds source and a byte image. Single-stepping therefore means adding an x86 execution engine from scratch, an architectural component rather than a command addition.

The direction also conflicts with three existing boundaries:

1. `charter.md` §3 item 4 lists "no JIT / runtime code generation" as a Non-goal;
2. ADR-0052 D4 (Accepted) states that "execution (`G`/`T`/`R`) is likewise out of scope: this project has no simulator and does not intend to have one";
3. `roadmap.md` §12 P17 explicitly places execution outside the positioning.

Per AGENTS.md §4/§5, changing a Non-goal is L3, requiring funnyddq's approval plus an Accepted ADR. This ADR **defines the scope and start conditions**; it does not directly authorise implementation.

## 2. Decisions

**Approve starting the minimal machine-code execution loop.** The user explicitly approved this ADR at 2026-11-29T19:26:47+08:00, revoking the Non-goal and authorising the scope below; the implementation must satisfy all preconditions:

1. **Revoke `charter.md` §3 item 4 Non-goal**, and in the same batch mark the execution part of ADR-0052 D4 as "superseded by ADR-0112" and rewrite the roadmap §12 P17 boundary to match;
2. **Add the design document first**, `docs/design-execution-engine.md`, defining at least: the instruction whitelist, the register model (the minimal set for each of 16/32/64 bits), the memory and stack mapping, flag semantics, the policy for unsupported instructions, and the isolation boundary for I/O and interrupts;
3. **Acceptance criteria** must be observable: run `T`/`R` over a fixed set of byte sequences and check the register and memory snapshot after each instruction; the source of the criteria must be the Operation / Flags Affected section of the SDM instruction pages or hardware measurement, not "looks right";
4. **Implement in batches**: first the 16-bit integer subset (aligned with DOS DEBUG scenarios), with 32/64-bit and vector instructions on separate cards; do not introduce AVX/VEX/EVEX vector semantics in one go.

Preconditions 1–2 land in the same batch under TC-158; preconditions 3–4 go into TC-159's design and verification matrix. `G` continuous execution is not in this batch and is left to TC-160.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Add `T`/`R`/`G` now, starting with common instructions | Three boundaries not revoked (L3 not approved); and without an instruction whitelist and a policy for unsupported instructions there is no way to state acceptance criteria — writing the implementation first means reverse-engineering the spec from code |
| Put the execution engine inside `tatum_core` | The current library only does offline assembly and decoding; execution state has side effects and conflicts with the library's pure-function semantics, so it should be introduced as a separate module, keeping `tatum_core` reentrant |
| Only "view/set registers", no single-step | Without CPU state there is nowhere to keep registers; a standalone pseudo-register table would conflict with the future real model and be one-off dead code |
| Drive "pseudo single-step" from disassembly text | The disassembler returns only text, with no semantics or side effects; "execution" would degrade to advancing text and could check no register result |
| Call the host CPU in JIT fashion | Hits Non-goal item 4, and cross-platform determinism (INV-08) cannot be guaranteed |

## 4. Consequences

**Positive**

- Turns "debugger features" from a vague request into a candidate stage with boundaries, criteria and batches.
- Keeps the current architecture: `tatum_core` remains a pure offline assembly library, and `tatum-dbg` remains an assemble/dump/disassemble tool over a read-only image.
- If approved later, the three preconditions are already clear and the positioning question need not be reopened.

**Negative**

- This batch delivers only `T`/`R` (the 16-bit integer subset); `G` and 32/64-bit execution are left to TC-160, and vectors and system I/O still need new ADRs.
- The `tatum` batch path does not reference the execution module, and output bytes and existing Goldens must not change at all.

## 5. Review triggers

Re-evaluate when any of these holds:

- ~~funnyddq explicitly approves bringing machine-code execution into the project positioning (revoking Non-goal item 4)~~ **satisfied** (2026-11-29T19:26:47+08:00);
- A reproducible real case appears that can only be verified by executing bytes, with no other offline criterion available;
- One of the disassembly round-trip's five text boundaries must introduce register semantics because of a language extension (then also assess whether to merge the two pieces of work).

## 6. Basis

- Probe report `../comparison/instruction-coverage-probe-2026-11.md` §0, §2
- `../charter.md` §3 Non-goals item 4
- `../adr/0052-interactive-assembler-frontend.md` §4 D4
- `../plan/roadmap.md` §12 P17 boundary
- The `Dbg` structure and `cmd_loop()` dispatch in `src/dbg.c`
