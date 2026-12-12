---
title: Risk Register
doc_id: PLAN-RISKS
version: 0.14
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# Risk Register

> This file is the sole source for risk registration and review rules. The roadmap and task-group
> arrangements are in [`roadmap.md`](./roadmap.md).
>
> Registration rules: a `RISK-NN` number is never reused once assigned; **a closed risk is never
> deleted** — its status changes to "closed" with the closing basis written down. Risks do not restate
> defects — defects that have occurred go into [`.ai/bug-log.md`](../../.ai/bug-log.md); only things that
> have not happened yet but might are recorded here.

## 1. Risk List

| Number | Risk | Trigger | Impact | Mitigation | Status |
| --- | --- | --- | --- | --- | --- |
| RISK-01 | Silent wrong encoding caused by **first-match row order** | Same-signature VEX/EVEX coexisting, with the narrower value range ordered after the wider one | Emits legal but wrong bytes; green tests will not catch it | The row-order rule is written into [`design-insn-tables.md`](../design-insn-tables.md) §3; every batch checks both paths, "no decorator → VEX" and "decorator → EVEX" (ADR-0002); on 2026-11-15 B3 closed the entry where "EVEX rows were registered under `avx512f` and xmm/ymm were not gated by `avx512vl`" (15 new VL cases added) | Active |
| RISK-02 | **disp8×N tuple errors** | Adding a tuple or changing tuple assignment; boundary displacements ±127/N | The most error-prone area of EVEX encoding: one off-by-one in the displacement silently mis-encodes | Cross-checks must include all three widths (xmm/ymm/zmm) and both multiples and non-multiples of N | Active |
| RISK-03 | **Extension requirement combinations** cannot be expressed | Implementing VAES (needs `avx ∧ aes`) | `feat` is a single key, so it either lets through what it should not or rejects what it should accept | D3 assesses the combination-key approach first; this is language-visible behavior (`cpu` gating) change, so semantics must be settled first | Active |
| RISK-04 | **C3 VSIB rework** gets the bit layout wrong | Implementing gather/scatter | Index bit4 goes to `V'` and disp8 compresses by **data element** width; guessing wrong makes the whole family wrong | The design note was written on 2026-11-15 ([`design-insn-tables.md`](../design-insn-tables.md) §4.1), with the bit layout reverse-engineered from NASM 3.02 measurements (four index groups 6/14/22/30) rather than inferred; it also uncovered the latent defect where `emit_evex_modrm` wrote index bit4 into P1 bit2 | Mitigated (still needs per-item cross-checking during implementation) |
| RISK-05 | Documentation and implementation **drift** | Behavior changed without syncing §9.6/§9.7; metadata changed without a version bump | Gates only check structure; semantic drift is not reported | `check_docs` + `doc_version` + the DoD checklist; §9.6 must stay in sync with `insns.dat` | Active |
| RISK-06 | **Scope creep** | Doing the linker/disassembler/16-bit support "while we're at it" | Phase goals lose focus and the verification surface explodes | The Non-goals in [`charter.md`](../charter.md) §3; new requirements go into [`roadmap.md`](roadmap.md) §11 first and get scheduled after confirmation | Active |
| RISK-07 | **Local build environment** distortion | Duplicated-in-case proxy variables, `PYTHONPATH` shims, build trees pointing at old paths | Builds fail immediately, or tests fail/pass spuriously | The three `unset`s and the rebuild flow in [`operations.md`](../operations.md) §3; `build/` has been rebuilt at the new paths | Mitigated (the environment remains; handling is now fixed) |
| RISK-08 | **No memory-safety verification** | Handling malformed or malicious `.asm` input | Out-of-bounds reads/writes may surface only after release | Since 2026-11-21 there is an ASan build (`-DTATUM_SANITIZE=address`) and the CTest mutation fuzz `fuzz_smoke` (ADR-0055 / TC-072); UBSan and libFuzzer are still absent because this machine lacks clang, so T-01 in [`security-privacy.md`](../security-privacy.md) §2 counts as only partly covered | Mitigated ([`security-privacy.md`](../security-privacy.md) §2 T-01, residual gap registered there) |
| RISK-09 | **Single-point backup** | Local disk failure | All history lost | Push to the remote under periodic authorization; after clearing the backlog on 2026-11-16 (84 commits pushed to `a5cb15e`) the practice became pushing at each batch close, and the B5 closing batch (including this line) was in the push range | Active (mechanism unchanged: still manual) |
| RISK-10 | **Insufficient cpu gating coverage for mixed-form mnemonics** | Adding a mnemonic family where "VEX and EVEX coexist with different extension requirements", verified only on a superset cpu such as `skylake-avx512` | Capability-gating defects escape testing entirely (the superset has both extensions), surfacing only at the user as "what should assemble does not" | Every new family must be tested on three cpus: "only the VEX-side extension", "only the EVEX-side extension", and "both"; `BUG-009` escaped through exactly this blind spot (`avx512f`'s closure parent is `avx2`, which lacks `fma`) | Active |

## 2. Technical Requirements (Expanding the Mitigations)

1. **Row-order check**: for each new instruction batch, construct at least one pair of "no decorator /
   decorator" inputs and confirm the former hits VEX and the latter EVEX, with bytes matching NASM.
2. **Tuple boundaries**: for each new tuple take three displacement groups: 0, ±127/N, and ±127/N±1.
3. **Combination-key semantics**: if `avx+aes` is introduced, first pin down the `cpu` directive's
   transitivity (does enabling `skylake` satisfy it?) before changing the generator and the
   `lang_cpu_tables` structure.
4. **VSIB bit layout**: check bit by bit against the SDM's EVEX tables; inferring by "it looks like"
   is forbidden.
5. **Document sync**: a behavior change must update the §9.6 table, the §9.7 gap table, and the
   implementation record together; missing any one counts as incomplete.
6. **Three-cpu gating**: a mixed VEX/EVEX family must be tested on three cpus — "only the VEX-side
   extension", "only the EVEX-side extension", and "both" — and note that the same mnemonic may select
   different forms on different cpus (so expected bytes are not unique).

## 3. Review Rules

- **At the start of each batch**: read this table, confirm which risks the batch touches, and write them
  into the task card or handoff record.
- **At the end of each phase**: judge each status (active / mitigated / closed), and a closure must state
  its basis.
- **New risks**: take the current maximum + 1; the entry is effective once added, and requirement-style
  risks are never deleted.
- **Division of labour with defects**: once a risk "has occurred" it moves to
  [`.ai/bug-log.md`](../../.ai/bug-log.md), this table's status changes to "closed", and it points at the
  `BUG-NNN`.

## 4. Closed

None yet (RISK-07 is "mitigated": the cause remains, but the handling is now fixed in
[`../operations.md`](../operations.md) §3 and `BUG-001`–`BUG-003` are closed; RISK-08 is "mitigated":
ASan + mutation fuzz have landed (ADR-0055), but UBSan and libFuzzer are still missing, with the residual
gap registered in [`../security-privacy.md`](../security-privacy.md) §2 T-01).
