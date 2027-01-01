---
title: "Include macOS arm64 (Apple Silicon) as a hosted target scope (L3)"
adr_id: ADR-0303
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: decision
source_of_truth: true
---

# ADR-0303 Include macOS arm64 (Apple Silicon) as a Hosted Target Scope (L3)

- **Status**: Accepted (2027-01-01)
- **Date**: 2027-01-01
- **Scope**: `docs/charter.md`, `docs/requirements.md` NFR-01, `docs/operations.md` §1.3, `docs/technology-selection.md` §5; future AArch64 encoder/decoder, Mach-O arm64 object and linker slices
- **Related**: `matum` ADR-0054 v0.3, `matum` `I-04`, ADR-0219, ADR-0221, ADR-0268, INV-08
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.2

## 1. Background and problem

1. Apple Silicon (`arm64` / AArch64) is the mainstream macOS architecture and the default architecture of GitHub Actions `macos-latest` runners. The older Intel `macos-15-intel` image now triggers Homebrew deprecation warnings and missing-bottle stalls (`matum` CI run `53111714483` spent 31m44s in one `brew install` step).
2. `matum` revised its `ADR-0054` to v0.3 (2027-01-01) to make macOS `arm64` a first-class hosted target and asked `tatum` to align platform scope and report upstream capability (`matum/.ai/inbox/MATUM-20270101-adr-macos-arm64-support.md`).
3. `tatum` currently builds and passes full ctest on Windows, Linux, and macOS **x86_64** only. There is no AArch64 instruction encoding/decoding, no Mach-O `arm64` object writer, no `tatum-link` arm64 linking, and no native arm64 CI job. `ADR-0219` §Review triggers and `ADR-0221` §Review triggers already name arm64 as a future re-evaluation trigger; `docs/design-linker.md` §1 lists Mach-O `chained fixups`/arm64 under "Not doing".

## 2. Decision

1. **macOS `arm64` (Apple Silicon) is included in `tatum`'s hosted target scope** as an accepted future target, clearly distinguished from what is delivered:
   - **Delivered**: host builds and full ctest on Windows / Linux / macOS **x86_64**; `tatum` emits x86_64 bytes and `tatum-link` produces PE32+/PE32, ELF64/ELF32, and Mach-O 64/32 **x86_64** executables (ADR-0221).
   - **In scope, pending sliced implementation**: native `arm64` host builds, AArch64 encoder/decoder, Mach-O `arm64` object/relocation support, `tatum-link` arm64 linking, and native arm64 CI legs.
2. **Transition period**: CI on `macos-latest` (arm64) runs x86_64 Mach-O artifacts under Rosetta 2; no native arm64 binary is claimed or tested yet. `INV-08` continues to govern byte identity for supported x86_64 targets and is not broadened to arm64 until an arm64 backend exists.
3. **Division of labour with `matum`**: `matum` follows `I-04` (it does not write its own object files or linker). When `matum` opens arm64 Mach-O work, it consumes `tatum` / `tatum-link` capabilities; AArch64 encoding, relocations, and linking must be agreed jointly before any slice is scheduled.
4. No implementation code is authorized by this ADR; each capability slice gets its own ADR and task card before code.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep scope strictly x86_64 and ignore Apple Silicon | Diverges from `matum` ADR-0054 v0.3 and from the actual default architecture of hosted macOS runners; leaves `tatum` unable to serve the mainstream macOS host. |
| Claim arm64 support now based on Rosetta 2 CI passing | Rosetta 2 executes x86_64 Mach-O; passing under emulation is not evidence of AArch64 encoding or Mach-O arm64 object/link capability and would violate INV-01. |
| Implement an AArch64 backend inside `matum` | Violates `matum` `I-04` and duplicates `tatum`'s role as the assembler/linker toolchain. |

## 4. Complete examples (positive and negative)

**Positive — accurate status reporting in docs and CI:**

```markdown
| Item | Status |
| --- | --- |
| macOS x86_64 hosted build + ctest | Delivered |
| Mach-O 64/32 x86_64 object + executable | Delivered (ADR-0221) |
| macOS arm64 (Apple Silicon) hosted target | In scope, pending sliced implementation (ADR-0303) |
| CI `macos-latest` | Runs x86_64 Mach-O under Rosetta 2 during transition |
```

```yaml
# Transition-period CI contract: no native arm64 artifact is claimed.
strategy:
  matrix:
    os: [ubuntu-latest, windows-latest, macos-latest]
    preset: [debug, release]
```

**Negative — claims and assumptions that must not be written:**

```text
"tatum supports macOS arm64"                  # WRONG: no AArch64 backend exists
"macos-latest CI proves native arm64 bytes"   # WRONG: Rosetta 2 runs x86_64 Mach-O
"tatum-link emits Mach-O arm64 MH_EXECUTE"    # WRONG: only x86_64 is implemented
```

```sh
# Do not widen INV-08 byte-identity golden manifests to arm64 before a backend exists.
python tools/check_inv08_golden.py --add-target macos-arm64   # WRONG (premature)
```

## 5. Consequences

- **Positive**: `tatum` and `matum` share one explicit scope statement; `matum` can plan its arm64 Mach-O integration against a documented upstream boundary rather than guessing.
- **Negative**: platform scope now names a target with no implementation, so documentation must always pair "in scope" with "pending sliced implementation" to avoid overclaiming (INV-01).
- **Slicing order (proposed, not yet authorized)**: S1 AArch64 instruction table / encoder / decoder → S2 Mach-O arm64 object + relocations → S3 `tatum-link` arm64 executable + dyld details → S4 native arm64 CI legs and INV-08 extension.

## 6. Review triggers

- Revisit when `matum` opens its first arm64 Mach-O integration card, or when GitHub Actions deprecates Rosetta 2 support on `macos-latest`.
- Promote a slice from "pending" to "delivered" only after its own ADR, task card, and full Debug/Release ctest pass on a native arm64 host.

## 7. Basis

- `matum/docs/adr/0054-macos-x86-64-hosted-target.md` v0.3 (2027-01-01).
- `matum/.ai/inbox/MATUM-20270101-adr-macos-arm64-support.md`.
- `docs/adr/0219-linker-introduction.md` §Review triggers, `docs/adr/0221-macho64-linking.md` §Review triggers, `docs/design-linker.md` §1 / §196.
