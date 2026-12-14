---
title: "Erratum: the scope statement about Key Locker wide forms (implemented, no longer a non-goal)"
adr_id: ADR-0207
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0207 Erratum: the scope statement about Key Locker wide forms

- **Status**: Accepted (2026-12-10 the user chose "fix the documentation inconsistency")
- **Date**: 2026-12-10
- **Impact**: `docs/charter.md` §3, `docs/adr/0202-system-vendor-scope.md`
  D2 and its review triggers, the 2026-12-03 record in `docs/design-insn-tables.md`,
  the `docs/adr/README.md` index, `tests/compare_nasm/nasm_syntax_matrix.py`
  (read-only re-check; the Key Locker cases are unchanged)
- **Related**: ADR-0158 (Key Locker implementation), ADR-0202 (system/vendor extension scope),
  TC-216, TC-277, TC-293

## 1. Background and problem

ADR-0202 (2026-12-03) D2 listed "Key Locker wide forms" as a non-goal, with the reason
"the narrow forms exist; the wide forms need a new width-type word". But ADR-0158 (2026-12-01, TC-216)
had already supplied that dependency:

- `tools/insns.dat` lines 3496–3499 hold `aesencwide128kl m384`,
  `aesdecwide128kl m384`, `aesencwide256kl m512` and
  `aesdecwide256kl m512`, with capability key `kl+aeskle+widekl`;
- the narrow forms from line 3492 of `tools/insns.dat` use the same `m384`/`m512` type words;
- `tools/cpus.dat` line 137 defines `widekl` and attaches it to the `tigerlake`/`alderlake`/
  `raptorlake` model presets;
- the syntax matrix cases `tc216-aesencwide128kl`, `tc216-aesdecwide128kl`,
  `tc216-aesencwide256kl`, `tc216-aesdecwide256kl` and `tc216-bits32-wide`
  are byte-identical to NASM 3.02.

Measured (2026-12-10, NASM 3.02 and this repo's Release build):

```
bits 64
aesencwide128kl [rax]
aesdecwide256kl [rbx]
```

Both sides return `rc=0`, and both produce the bytes
`F3 0F 38 D8 00 F3 0F 38 D8 1B`.

In other words, ADR-0202's D2 row and review trigger (2) rest on an outdated premise; `charter.md`
§3 item 7 and the TC-277 record in `design-insn-tables.md` then copied that statement again,
producing a direct contradiction — the specification calls it a non-goal while implementation and tests already support it (violating INV-01).

## 2. Decision

### D1 The wide forms are in the supported scope

`aesencwide128kl`, `aesdecwide128kl`, `aesencwide256kl` and
`aesdecwide256kl` are implemented capabilities, not non-goals. Remove "Key Locker wide forms" from the non-goal list in `charter.md` §3 and
`design-insn-tables.md`; the other
non-goal items stay as they are.

### D2 ADR-0202 gets an erratum note, not a rewrite

Add a "corrected by ADR-0207" note to ADR-0202's D2 table row and to its §4 review trigger (2),
keeping the original decision text for the record. ADR-0202's other decisions (the 21 supported mnemonics,
the nine capability keys, the `invpcid` relaxation, `vmgexit`'s single encoding) are unaffected.

### D3 Implementation and capability keys unchanged

This round does not touch `tools/insns.dat`, `tools/cpus.dat`, the generated table, the encoder or
the diagnostic codes; the three capability keys `kl`/`aeskle`/`widekl` and the model presets stay as they are.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Keep the status quo and keep calling the wide forms a non-goal | Directly contradicts ADR-0158's implementation, the `tc216-*` matrix and the actual bytes, violating INV-01; the user has already asked for a fix |
| Delete the wide-form implementation so the documents become true | The implementation is byte-verified and gated by the `widekl` key; deleting it would regress verified capability, and it is not what the user asked for |
| Rewrite the D2 row in ADR-0202 in place | A substantive change to an Accepted ADR's decision needs a new ADR for the record; an in-place rewrite hides from later readers the fact that "this was once judged so" |
| Split the wide forms into "experimental support" and register them | There is no experimental flag or behavioural difference; wide and narrow forms were implemented and tested in the same batch, so demoting one only invents a false tier |

## 4. Consequences

**Positive**

- Charter, ADRs, design records and the implementation and tests agree again; INV-01 is restored.
- Later readers will no longer mistake these four mnemonics for unusable ones because of the "non-goal" label.

**Negative**

- One extra erratum ADR against an old decision, so the index and ADR-0202 both need a note.
- If Key Locker semantics change for hardware reasons, ADR-0158 and ADR-0207 must be reviewed together.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- The CPUID mapping of the `widekl` capability key is revised by an SDM update, or a model preset needs splitting;
- a new encoding variant of the Key Locker wide forms appears (for example a semantic change on a different `ModRM.reg` extension);
- the capability-key gating of the narrow and the wide forms is required to be separated.

## 6. Grounds

- `docs/adr/0158-keylocker.md` §1/§2 (`m384`, `widekl` and the four wide forms)
- `tools/insns.dat` lines 3487–3499; `tools/cpus.dat` lines 137, 212–214
- the `tc216-*` cases in `tests/compare_nasm/nasm_syntax_matrix.py`
- the measured bytes of 2026-12-10: `F3 0F 38 D8 00` and `F3 0F 38 D8 1B` on both sides
- `docs/charter.md` §3 item 7; `docs/adr/0202-system-vendor-scope.md` D2
