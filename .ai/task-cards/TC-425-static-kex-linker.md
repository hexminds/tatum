---
card_id: TC-425
title: Add static KEX output to tatum-link
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-25
related_adr: [ADR-0264]
related_task: []
related_inv: [INV-01, INV-07, INV-08]
---

# TC-425 Static KEX output

## Goal

Deliver the Tatum side of the Matum static user program request. The Atalanta
KEX specification is the format authority. ADR-0264 proposes the CLI and scope.

## Design proposal

1. `src/link/link_main.c` parses and validates `--target=kex`, and dispatches the
   static COFF pipeline. `src/link/link_internal.h` declares the KEX writer.
2. A new `src/link/link_kex.c` groups sections by permissions, assigns page-aligned
   addresses and offsets, writes the KEX header and segment table, and computes
   CRC-32/IEEE. Reuse the COFF reader and relocation application after layout.
   Reject address-dependent relocations and imports before writing output.
   Update `src/CMakeLists.txt` for the new source.
3. Existing output modes and CLI defaults stay unchanged. KEX adds a public CLI
   contract, with explicit base and entry as specified in ADR-0264.
4. Reject using `--oformat=binary` as the output itself because it lacks segment
   permissions and the KEX header. Reject temporary files for conversion because
   they add filesystem effects and another tool dependency.
5. Extend linker end-to-end tests with hand-checked KEX fields, independent CRC
   calculation, repeated output comparison, cross-object references and rejection
   cases. Check Linux and Windows builds, and request an Atalanta loader receipt.

## Acceptance

- [x] Owner accepts ADR-0264 and confirms this card.
- [x] Failure tests precede implementation.
- [x] Debug and Release suites, format and documentation gates pass.
- [ ] Linux COFF link evidence and cross-repository receipt recorded.

## Actual changes and deviations

Owner approved the proposal. The COFF reader canonicalises section flags before
the KEX layout sees them. Extend the design to `src/link/link_coff.c` and
`link_internal.h` with a KEX-only check of the original flags to reject W+X
input sections before canonicalisation. This preserves other output modes.

The Matum cross-object fixture was rechecked on Windows using the Debug linker
at 10787755's implementation. Two links produced SHA-256
950a7f7d0f0c99215fdf5283f80a840b184d4448e73919695bc6cc200f3f9c50.
The entry was 0x8000001000, preferred base 0x8000000000, and loads RX/RW.
The header CRC passed an independent check. Linux and loader receipts remain
open. New requests were placed in the Matum and Atalanta inboxes.
