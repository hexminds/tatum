---
title: "Declare the remaining tatum-link boundary items as non-goals and close FR-104 (L2)"
adr_id: ADR-0257
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0257 Declare the remaining tatum-link boundary items as non-goals and close FR-104 (L2)

- **Status**: Accepted (2026-12-21)
- **Date**: 2026-12-21
- **Scope**: documentation only — `docs/requirements.md` (FR-104 status), `docs/traceability.md`
  (FR-104 trace), `docs/development-status.md` (Open Items row). No source, CLI, encoder, or
  emitted-byte change.
- **Related**: ADR-0219 (linker introduction, D5 five-stage delivery), ADR-0229 (OMF far pointers
  `LOC=11`/`LOC=3`), ADR-0230 (32-bit segment-base `LOC=13`), ADR-0042 (precedent for formally
  declining boundary items with reasons and re-evaluation triggers), ADR-0238 (COFF `.lib`
  archives), ADR-0248 (ELF64 static archives), ADR-0254 (`q`/`s` archive subcommands, `u` declined).

## 1. Background and problem

FR-104 (`tatum-link`) defines its acceptance as the ADR-0219 D5 five-stage delivery: PE32+/PE32,
ELF64/ELF32, Mach-O 64/32, and OMF 16/32. All five stages have landed and are exercised by the
Debug/Release CTest matrix. Yet `requirements.md` still marks FR-104 "In progress", and
`traceability.md` still records "remaining stages per ADR-0219 D5".

There is no missing D5 stage. What those phrases point at is the set of boundary items each source
ADR registered as a **review trigger** ("not doing yet; reopen if a consumer needs it"), which is
also the authoritative "Not doing" list in `design-linker.md` §17. Keeping FR-104 "In progress"
solely because of those items mis-states the requirement's acceptance: none of them was ever part of
FR-104's D5 criteria.

The `development-status.md` Open Items row "16-bit OMF extensions" has additionally drifted: it
lists six items, but three of the six are already resolved and one belongs to FR-105 (`tatum-ar`)
rather than FR-104:

| Open Items entry | Actual state |
| --- | --- |
| `u`/`q`/`s` | FR-105 (`tatum-ar`). `u` declined (ADR-0227, ADR-0254); `q` (quick append) and `s` (reindex) implemented (ADR-0254) |
| COFF/ELF/Mach-O members | FR-105 (`tatum-ar`). COFF `.lib` done (ADR-0238); ELF64 `.a` done (ADR-0248); only Mach-O remains |

## 2. Decision

Declare the four residual `tatum-link` boundary items as **non-goals** for the current scope, each
with a recorded reason and a re-evaluation trigger, following the ADR-0042 precedent (a formal
decline with reasons and triggers rather than an open-ended "in progress"). On this basis, FR-104
is satisfied by its D5 acceptance and is closed as **Implemented**. The `tatum-ar` boundary items
in the same Open Items row are FR-105 territory and are corrected separately in the documentation
sync (see §4).

### D1 4 GByte segments

- **Decline**: a single output segment of 4 GiB or larger. The linker's location-counter and
  relocation arithmetic is 32-bit, and the OMF 32-bit path already rejects these. No current
  consumer emits or targets such a segment.
- **Trigger**: reopen when a consumer needs a single segment ≥ 4 GiB (requires a 64-bit
  location-counter pass).

### D2 group-base `LOC=13`

- **Decline**: OMF FIXUPP `LOC=13` with a group target (the group-base variant), and `LOC=13` in
  16-bit modules. The segment-base `LOC=13` (32-bit segment base, ADR-0230) is implemented; the
  group-base variant reports `LK026`/`LK025`. No current consumer emits group-relative 32-bit base
  fixups.
- **Trigger**: reopen when an OMF consumer needs `group`-relative 32-bit segment-base fixups or
  16-bit `LOC=13`.

### D3 `LOC=5/6` loader resolution

- **Decline**: OMF FIXUPP location types 5 and 6, where the value is patched by the OS loader at
  load time. PE/ELF/Mach-O relocation models and OMF MZ/COM do not use loader-resolved fixups.
- **Trigger**: reopen when a DOS/OS2 consumer emits loader-resolved fixups.

### D4 LE/LX/PharLap output

- **Decline**: 16/32-bit DOS-extender executable formats (Linear Executable, 32-bit Linear
  Executable, PharLap). Niche legacy formats with no consumer; OMF MZ/`.COM` plus 32-bit OMF →
  PE32 already cover the 16/32-bit need.
- **Trigger**: reopen when a consumer targets OS/2, VxD, or a PharLap extender.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Keep FR-104 "In progress" until all four boundary items ship | Mis-states acceptance: none of the four was in FR-104's D5 criteria; it blocks an accurate status indefinitely on speculative work |
| Mark the four "deferred" without a decision record | Leaves no audit trail; the project records declines formally (ADR-0042), not implicitly |
| Implement the four now | Each is a full work item with no consumer; violates INV-08 (scope calibration) and would be speculative |

## 4. Consequences and review

- **Positive**: FR-104 becomes auditable and closed; `requirements.md`/`traceability.md`/
  `development-status.md` agree with the already-implemented reality; the boundary items stay
  visible as review triggers rather than silently dropping.
- **Negative**: none functional — no code, CLI, or emitted-byte change.
- **Documentation sync** (performed under the associated task card, after this ADR is Accepted):
  - `requirements.md` FR-104 → `Implemented`.
  - `traceability.md` FR-104 → replace "remaining stages per ADR-0219 D5" with the D1–D4 non-goals
    of this ADR.
  - `development-status.md` Open Items "16-bit OMF extensions" → drop `u`/`q`/`s` and the COFF/ELF
    members (resolved via ADR-0254/0238/0248), keep the four D1–D4 items plus the FR-105 Mach-O
    archive-member item.
- **Re-evaluation**: any of the D1–D4 triggers above.
