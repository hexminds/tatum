---
title: "Extend tatum-nm to ELF archives"
adr_id: ADR-0263
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-25
category: decision
source_of_truth: false
---

# ADR-0263 Extend tatum-nm to ELF archives

## 1. Context

ADR-0262 includes ELF archives in the intended input scope. TC-416 delivered
object-file listing only. Archive traversal needs an explicit output contract.

## 2. Proposed decision

Accept ELF32/ELF64 relocatable members in GNU/SVR4 `.a` archives using the
existing archive and ELF readers. Keep the existing object-file output and flags.

- Print each member in archive order, headed by `member-name:` and a newline.
  With multiple input files, prefix the header with `archive-path:`.
- Apply existing sorting and filters independently to each member. Print the
  header even when no symbols match. Skip archive index and name-table records.
- Report malformed archives and unsupported members on stderr and return 1.
  Continue with other input files. Do not extract members to disk.
- Preserve existing usage errors and exit codes. Other object formats and new
  flags remain outside this batch.

## 3. Alternatives

Flatten all symbols into one sorted list. This loses member provenance and can
hide duplicate names across members. Extracting temporary objects would add
filesystem effects to a read-only tool.

## 4. Verification

Use archives assembled from known ELF fixtures, including long member names,
duplicate symbols across members, empty archives and malformed inputs. Check
stdout, stderr and exit codes with and without the existing filters. Run the
full Debug and Release suites.

## 5. Decision status

Accepted by the owner for TC-424.
