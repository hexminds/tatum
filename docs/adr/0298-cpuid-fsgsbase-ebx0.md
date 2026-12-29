---
title: "Report FSGSBASE in CPUID leaf 7 EBX[0], amending ADR-0284 D4 (L2)"
adr_id: ADR-0298
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0298 Report `FSGSBASE` in `CPUID` leaf 7 `EBX[0]`, amending ADR-0284 D4 (L2)

- **Status**: Accepted (2026-12-29; owner approved via "起草 ADR-0298 并落地")
- **Date**: 2026-12-29
- **Scope**: Add the missing `CPU_FEAT_FSGSBASE` → `CPUID.(EAX=07H,ECX=0):EBX[0]` mapping in
  `cpuid_leaf7` (`src/exec.c`), locally amending the deterministic `CPUID` bit table in
  `ADR-0284` §D4, with red-before-green unit tests. No execution semantics, public ABI, CLI,
  diagnostic, or generated-table change.
- **Related**: `ADR-0284` §D4 (deterministic `CPUID`), `ADR-0016` (precedent for locally
  amending an Accepted ADR's clause), `TC-497` (attached `fsgsbase` to `excavator`), `TC-498`,
  INV-01, INV-03.

## 1. Context and problem

`ADR-0284` §D4 defines a deterministic `CPUID` whose leaf 7 subleaf 0 `EBX` feature bits are
derived only from `CpuDef.feat`, and explicitly states that capability keys absent from that
table are not reported. `CPU_FEAT_FSGSBASE` (bit 47 in `tools/cpus.dat` `[isa]`) was omitted
from that table when `ADR-0284` was written, because no named CPU model carried `fsgsbase` at
the time.

`TC-497` attached `fsgsbase` to the `excavator` named CPU model row (AMD Family 15h fourth
generation / GCC `bdver4`; confirmed by real CPUID dumps for Athlon X4 845 and A10-9700). The
assembler now accepts `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`tools/insns.dat` lines
2667–2674, 8 forms), and `CPU_FEAT_FSGSBASE` is set in `CpuDef.feat`, but `CPUID` still
reports `EBX[0] = 0` for `cpu excavator` and `cpu fsgsbase`. That contradicts the architectural
feature flag and INV-01.

Architectural basis: Intel SDM Vol.2 Table 3-8 (`CPUID` instruction, leaf 07H subleaf 0) and
Intel Architecture Instruction Set Extensions Programming Reference Table 1-2 define
`EBX[0] = FSGSBASE` ("Supports `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` if 1"); AMD APM
uses the same bit position. Bit 0 is the lowest leaf-7 `EBX` bit and is currently unused by
`cpuid_leaf7` (which starts at bit 3 BMI1).

Impact is narrow: currently only `cpu excavator` and the ISA level `cpu fsgsbase` carry
`CPU_FEAT_FSGSBASE`. No other named profile or ISA level is affected, and no existing
`check_cpuid` assertion changes (all those profiles lack `fsgsbase`).

## 2. Decision

All parts are L2: a language-visible `CPUID` result changes for profiles carrying `fsgsbase`.

### D1 — Map `CPU_FEAT_FSGSBASE` to leaf 7 `EBX[0]`

In `cpuid_leaf7` (`src/exec.c`), add one mapping before the existing bit 3 BMI1 line:

```c
    if (feat_has(p, CPU_FEAT_FSGSBASE))
        b |= 1u << 0;
```

`cpuid_eval` computes leaf 0's maximum basic leaf dynamically from
`(l7b | l7c | l7d) != 0 ? 7u : 1u`, so ISA level `fsgsbase` (whose parent closure contains
no other leaf-7 feature) now correctly advertises max basic leaf 7 instead of 1. All other
leaf/subleaf behavior is unchanged.

### D2 — Locally amend `ADR-0284` §D4

This ADR contributes one entry to the `ADR-0284` §D4 leaf 7 `EBX` bit table:
`0 FSGSBASE←fsgsbase` (in bit order, before `3 BMI1←bmi1`). `ADR-0284` stays `Accepted` and
its frozen text is **not** rewritten; the amendment is recorded here and linked through
`Related` and the ADR index, following the `ADR-0016` amends `ADR-0012` D5 precedent, rather
than wholesale supersession. `docs/design-execution-engine.md` §10 refers to `ADR-0284` D4
rather than duplicating the bit table, so no design-document edit is needed.

### D3 — Boundary between `CPUID` capability reporting and execution support

Reporting `FSGSBASE` in `CPUID` asserts the architectural capability bit only; it does **not**
add `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` to the `src/exec.c` execution whitelist
(those instructions still raise `EXEC_ERR_UD`, as do `AVX2` and `PCLMULQDQ` today). CPUID
reporting and execution-engine instruction coverage remain independent axes; closing the
execution gap requires a separate ADR.

### D4 — ABI and generated artifacts

No public header, `ExecCpu` / `TatumEmbedCpuState` field, result code, CLI option, diagnostic
code, `tools/cpus.dat` row, or generated-artifact change.

## 3. Alternatives considered and rejected

1. **Rewrite `ADR-0284` §D4 in place**: rejected — Accepted ADR substantive content is frozen;
   scoped amendment via a new ADR preserves the decision record (`docs/adr/README.md` rules).
2. **Remove `fsgsbase` from `excavator` to avoid the mismatch**: rejected — contradicts
   hardware and GCC `bdver4`, and leaves the ISA level `fsgsbase` with no CPUID bit at all.
3. **Implement the four FSGSBASE instructions in the same ADR**: rejected — would add new
   execution semantics (privileged `CR4.FSGSBASE`-dependent behavior, segment-base register
   state) beyond the CPUID bit correction; deferred to its own ADR if ever needed.
4. **Leave `EBX[0] = 0` as intentional**: rejected — `ADR-0284` §D4's "keys absent from the
   mapping are not reported" was a scope statement made when no profile carried `fsgsbase`,
   not a hardware-modeling decision once `TC-497` introduced the key on a real profile.

## 4. Consequences

### Positive

- `cpu excavator` and `cpu fsgsbase` now report `CPUID.(EAX=07H,ECX=0):EBX[0] = 1`,
  consistent with the architectural bit definition and `CpuDef.feat`.
- Leaf 0 for ISA level `fsgsbase` becomes 7 automatically through the existing dynamic rule.
- Single-line implementation; zero impact on other profiles or existing CPUID assertions.

### Negative / Risks

- `CPUID` advertises FSGSBASE while `src/exec.c` does not execute the four FSGSBASE
  instructions (`EXEC_ERR_UD`), matching the pre-existing AVX2/PCLMULQDQ boundary defined in
  D3. Callers must not infer execution support from this bit alone.

## 5. Verification

- TDD red before green: extend `cpuid_leaves_per_profile` (`tests/unit/test_exec.c`) with
  `excavator` leaf 7 `EBX[0]` and ISA `fsgsbase` leaf 0 / leaf 7 `EBX[0]` bit assertions;
  expected values come from SDM Vol.2 Table 3-8 and `ADR-0284` §D4's leaf-0 rule, not from
  copying generated results.
- Green: `python tools/verify.py --only "test_exec|test_tatum_embed"` passes, then full T3
  (`python tools/verify.py --force`) with 8/8 docs-only gates and Debug/Release CTest.

## 6. Review triggers

- Implementing `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` execution semantics (new ADR,
  including `CR4.FSGSBASE` policy and segment-base state).
- Adding other currently unmapped leaf-7 `EBX` bits (e.g. `TSC_ADJUST`, `CLFLUSHOPT`, `CLWB`,
  `SMEP`, `SMAP`, `UMIP`) or completing the CPUID bit table generically.
