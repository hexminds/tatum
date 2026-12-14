---
title: tatum-ar incremental operations: r merge and d delete (L2)
adr_id: ADR-0227
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0227 tatum-ar incremental operations: `r` merge and `d` delete (L2)

- **Status**: Accepted (2026-12-11, the user chose to skip `u`, allow an empty archive, replace
  same-named members in place, and confirmed work under this ADR).
- **Impact**: `tatum-ar` only: `r` changes from "rebuild from scratch" to "create when missing,
  merge when present", and `d` is added. `t`/`x`, the archive layout, the diagnostic codes and the other three executable
  targets are unchanged.
- **Prerequisites**: ADR-0226 (archive writing and reading, `AR001`–`AR008`).

## 1. Background

ADR-0226 fixed `r` as a from-scratch rebuild, which by design could not add members to or replace
implementations inside an existing archive: every adjustment meant rewriting all object files on the command line, and no member could be deleted.
`tatum -f omf` → `tatum-ar r` → `tatum-link -l` was closed, but the archive itself was not
maintainable.

## 2. Decision

### D1 Scope

- `r`: creates the archive when it does not exist (same behaviour as ADR-0226) and merges when it does.
- New `d`: deletes the named members from an existing archive.
- No `u`, `q` or `s`. `u` is skipped because the archive's time, uid, gid and mode fields are always
  written as `0` (ADR-0226 D3), leaving members no mtime to compare; writing timestamps for `u` would
  break INV-08's byte-for-byte reproducibility. The user chose to skip it.

### D2 CLI contract

```
tatum-ar r <archive> <object>...     create when missing; merge when present
tatum-ar d <archive> <member>...     delete the named members
tatum-ar t <archive>                 one member name per line
tatum-ar x <archive> [member...]     extract all or the named members into the current directory
tatum-ar -h | --help
tatum-ar --version
```

- `r` without an object file and `d` without a member name are still usage errors reported as `AR001` (exit code 2).
- `d` on an unreadable or non-archive file reports `AR004`; a named member that does not exist reports `AR008`.
  Neither case writes a file.
- Success writes nothing to stdout (as in ADR-0226) and diagnostics always go to stderr; exit codes stay
  0/1/2.

### D3 Merging (`r`)

1. When the archive exists, `ar_lib_parse_file` reads the ordinary members, ignoring the two linker
   members `/` and `//`, and keeps the retained members in their original archive order.
2. Both retained members and new input go through ADR-0226 D5's OMF framework validation; a retained member must be acceptable
   to `ar_omf_scan` (including "near `COMDEF` only"), or `AR002` is reported.
3. Input member names use the basename. A name matching a retained member is **replaced in place**: the member keeps its
   position while data and symbols come from the new file; new members without a match are appended in command-line order.
4. A repeated basename within one command line reports `AR005`, with no implicit
   "last one wins" merge.
5. The symbol dictionary is rebuilt as a whole and the old one discarded; duplicate common symbols across members still report `AR006`.
6. When the archive does not exist it is created from scratch, with output bytes identical to ADR-0226 D3.

### D4 Deleting (`d`)

- After the named members are removed, the remaining members are rebuilt in their original order and the dictionary is rebuilt.
- Member names match exactly the full name resolved through the long-name table, with no globbing and no path forms accepted.
- Deleting everything is allowed: it writes `!<arch>\n` + the two linker members (0 members, 0 symbols, 140
  bytes in total). Then `t` prints nothing, `x` has nothing to do, and `tatum-link -l` reports undefined symbols
  through the existing `LK005`.
- Any named member that does not exist reports `AR008`, and the whole batch is neither deleted nor written.

### D5 Writing and atomicity

- Merging and deleting both rewrite an existing archive, and a failure must leave no half-written file: it first writes
  `<archive>.tmp` in the same directory and atomically replaces the target with `outfile_commit` on success; a failure reports `AR003`
  and deletes the temporary file.
- Reading the archive, reading inputs, the OMF scan, member existence and symbol conflicts all finish before any file is written.

### D6 Diagnostics

Reuses `AR001`–`AR008` with no new codes: `AR001` usage, `AR002` invalid input OMF,
`AR003` archive write failure, `AR004` archive read failure, `AR005` a repeated member name within one command line,
`AR006` a duplicate common symbol across members, `AR008` a named member does not exist. `AR008`'s
wording serves both `x` and `d`.

### D7 Verification

- Unit test `test_ar_lib`: writing an empty archive and reading it back (0 members, 140 bytes); the bytes rebuilt
  from parsing an existing archive match those before the rebuild.
- e2e `ar_e2e`: ① batched `r` merging (`[a]` + `b` → `[a,b]`), with the link result byte-identical to
  passing two `.obj` files directly; ② a same-named replacement keeping its position and the link taking the new
  symbol; ③ after `d` deletes a member, `t`'s listing, `x`'s restoration and the link result are correct; ④ after deleting
  everything `t` prints nothing and the archive can be `r`-ed again; ⑤ merging, replacing and deleting each run twice are
  byte-identical; ⑥ negative cases cover `AR001/002/003/004/005/006/008`.
- Full Debug/Release ctest and the doc gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Implement `u` (update by mtime) | The archive time field is fixed at `0` for reproducibility, leaving members no mtime; judging by source mtime would force timestamps into the archive, directly breaking INV-08 |
| Make `u` an alias of `r` | Differs from GNU ar/llvm-ar's `u` (by mtime) and would mislead users about what gets updated |
| On replacement, delete the old member and append at the end | Member order drifts with each operation, so repeating a command yields different bytes, violating reproducibility |
| Refuse to delete all members | The user chose to allow empty archives; GNU ar allows it too, and refusing needs an extra code and a special case |
| Keep the old dictionary and patch offsets | Adding or removing members changes every member offset and symbol ordinal, which amounts to rebuilding the dictionary with more room for error |
| Overwrite the original file directly (no temporary file) | Merging and deleting rewrite an existing archive, and a mid-write failure would destroy the user's only copy |

## 4. Consequences and review

- **Positive**: archives stay maintainable (add members, replace implementations, delete members) without rewriting the whole
  command; member order is stable and repeating a command yields identical bytes; a failed validation leaves the existing
  archive intact; the archive layout, diagnostic codes and `t`/`x` contracts are unchanged.
- **Negative**: every incremental operation rewrites the whole file, which gains nothing for very large archives; retained members must be
  acceptable to `tatum-ar`'s OMF scan, so far `COMDEF` members produced by `lib.exe` are rejected with
  `AR002`; `u`/`q`/`s` and COFF/ELF/Mach-O members remain out.
- **Review triggers**: needing mtime-based updates (`u`), accepting external archives containing far `COMDEF`,
  needing COFF/ELF/Mach-O members, or needing incremental writing that does not rewrite the whole file
  call for reopening this ADR.
