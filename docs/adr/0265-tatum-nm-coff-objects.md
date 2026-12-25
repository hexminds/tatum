---
title: "Extend tatum-nm to COFF objects"
adr_id: ADR-0265
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-25
category: decision
source_of_truth: false
---

# ADR-0265 Extend tatum-nm to COFF objects

## Context

ADR-0262 identifies COFF as a later input phase. The current tool lists ELF
objects and archives. The linker merges COFF sections and renames local symbols,
so inspection requires access to the original records.

## Proposed decision

Accept standard AMD64 and i386 COFF relocatable objects. Preserve ELF and archive
behavior. COFF libraries, import objects, bigobj, Mach-O and OMF remain outside
this batch.

Print original names and section-relative values in the existing layout, using
16 hexadecimal digits for AMD64 and 8 for i386. Classify section characteristics
as T, D, B or R, with lowercase for locals. Print absolute symbols as A or a,
undefined externals as U, undefined weak externals as w, and common symbols as C
with their COFF value. Skip section, file and debug records and auxiliary entries.
Unclassified symbols use ?.

COFF has no general symbol size field. Under -S, print zero for defined symbols
whose size is unavailable. Preserve the existing undefined-row format. Apply
-g, -u and -n to original symbols, including undefined weak externals in -u and
sorting them after defined symbols. Malformed or unsupported inputs produce a
diagnostic on stderr and exit 1. Continue with other files. Usage errors remain
exit 2.

## Alternatives

The linker's merged image loses original local names and section identity.
Invoking a system tool adds a runtime dependency. A read-only reader can share
bounded name and byte-reading primitives with existing object code.

## Verification

Add nm_e2e fixtures for both machines, long names, local and external symbols,
absolute and common values, weak externals and all existing filters. Derive
expected rows from fixture records. Check truncated tables, invalid names,
unsupported inputs, stdout, stderr and exit codes. Preserve ELF and archive
output. Run Debug and Release CTest and documentation gates.

## Decision status

Accepted by the owner for TC-426.
