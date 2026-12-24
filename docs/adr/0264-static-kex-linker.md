---
title: "Add static KEX output to tatum-link"
adr_id: ADR-0264
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-25
category: decision
source_of_truth: false
---

# ADR-0264 Add static KEX output to tatum-link

## Context

Matum ADR-0044 requests static user executables for Atalanta. The accepted
Atalanta KEX specification defines the disk format in sections 2, 4 and 7.
The request is recorded in `.ai/inbox/20261225-matum-static-kex.md`.

## Proposed decision

Add `tatum-link --target=kex --image-base=<address> -e <entry> -o <file> <object>...`.
Require AMD64 COFF relocatable inputs and an explicit page-aligned user virtual
base and entry symbol. Use 4 KiB pages. Emit KEX v2 EXEC with STATIC, NO_EXEC_STACK
and ABI_CUSTOM flags. Set `preferred_base` to the supplied base and `entry_vaddr`
to the absolute entry address. Do not set PIE. Write the 72-byte header, 48-byte
load segment records, no directories and CRC-32/IEEE over the header with its
checksum field zeroed, as specified by Atalanta.

Group allocated sections into RX, R and RW loads with page-aligned file offsets
and virtual addresses. Include zero-filled BSS in memory size. Resolve supported
COFF relative relocations after layout. Reject unresolved symbols, dynamic
libraries, writable executable sections, unsupported relocations and absolute
address relocations requiring load-time fixups. Reject incompatible output
options. Preserve existing linker modes. No loader relocation table is emitted.

## Alternatives

Reusing flat binary output omits the KEX header and permission boundaries.
Producing a relocatable image would require a loader relocation mechanism that
Atalanta's current static subset excludes.

## Verification

Check header fields, CRC, segment permissions and alignment with an independent
Python reader. Link multiple COFF objects with cross-object calls and RIP-relative
data references. Compare repeated outputs byte for byte and exercise rejection
paths. Run the Linux build and link tests on Linux when available, then send
the receipt to Matum through its inbox. Atalanta loader execution remains a
cross-repository acceptance step.
