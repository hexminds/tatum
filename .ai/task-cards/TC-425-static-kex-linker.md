---
card_id: TC-425
title: Add static KEX output to tatum-link
level: L2
status: Done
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
- [x] Linux COFF link evidence and cross-repository receipt recorded.
- [x] Atalanta loader execution receipt received and Matum receipt acknowledged.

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

The prior Linux CI run 51686178787 tested 3e028751, before KEX. Its bin_e2e
passed, but five tests failed in both configurations. See session 20261225-08.
It cannot satisfy the KEX Linux acceptance item.

Linux evidence was obtained on the remote Ubuntu 26.04.1 host (GCC 15.2.0) in
a temporary checkout at 57fb359a (session 20261225-09). Debug and Release each
built, ran the full suite 329/329 with NASM 3.02, and linked start.obj plus
worker.obj twice to KEX images with SHA-256
950a7f7d0f0c99215fdf5283f80a840b184d4448e73919695bc6cc200f3f9c50; entry
0x8000001000, preferred base 0x8000000000, segments RX/RW [5, 3], header CRC
valid, repeats identical. Linux CI run 51693966417 at 57fb359a also passed
bin_e2e in Debug and Release; its five failures were NASM-differential cases
caused by apt's NASM 3.01 and are fixed by TC-427. The Matum receipt was
written. The Atalanta loader execution receipt remains open.

The Atalanta loader receipt arrived in `.ai/inbox/20261225-atalanta-kex-loader-receipt.md`
(session 20261225-10). Atalanta commits 8c8a30f, 822e19b and 03342e1 load,
map and run a static KEX v2 hello image built by Matum's `matumc` from Tatum
1ad1a060: `build_os.py --check-golden` 39 passed (kex_validation, kex_load,
putstr_validation), `build.py -c both --test` 6/6 in Debug and Release, and a
live Bochs run printed `hello from ring 3` through two syscalls (`kexstat` = 2)
then reclaimed the thread and process. Page permissions matched RX/RW/NX,
the initial stack carried empty argv/envp and the preferred base, and W+X
segments were rejected. Atalanta did not rerun the cross-object link fixture;
its loader check used the syscall-enabled hello fixture without relocation
directories. Scope limits were unchanged: static only, no relocation or
dynamic directories, no TLS, no ASLR/PIE, fixed 4-process / 8-thread tables,
at most 256 KEX-owned pages, single core, `putstr`/`exit` only. Matum's
receipt `20261225-matum-kex-linux-receipt-ack.md` independently reproduced
the Linux link at 57fb359a (same SHA-256 and header/segment parse) and asked
Tatum to delete its two processed incoming items. All four inbox items were
processed and removed.
