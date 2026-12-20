---
title: "tatum-ar quick append (`q`) and symbol-index rebuild (`s`) (L2)"
adr_id: ADR-0254
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: decision
source_of_truth: true
---

# ADR-0254 `tatum-ar` quick append (`q`) and symbol-index rebuild (`s`) (L2)

- **Status**: Accepted (2026-12-20)
- **Date**: 2026-12-20
- **Scope**: `tatum-ar` gains two subcommands: `q` (quick append — append members, never
  replace) and `s` (rebuild the symbol index in place, the `ranlib` operation). The third
  deferred item from ADR-0227 §3, `u` (mtime-based update), stays declined and is not reopened.
- **Related**: ADR-0226/0227 (`tatum-ar`), ADR-0238 (COFF archive), ADR-0248 (ELF64 archive).

## 1. Background and problem

ADR-0226 (archive writer) and ADR-0227 (incremental operation) delivered `r` (create/merge),
`d` (delete), `t` (list), and `x` (extract), and deferred three operations to a later batch:
`u`, `q`, and `s`. ADR-0227 §3 already declined `u` on the grounds that archive timestamps are
fixed at zero for byte reproducibility (INV-08), so an mtime-based update has nothing to compare.
The two remaining items are `q` and `s`.

GNU `ar` gives `q` ("quick append") and `s` ("write an object-file index", the `ranlib`
operation) distinct roles. In `tatum-ar` the symbol index is always rebuilt atomically on every
write (ADR-0227 D5), so GNU `q`'s historical "append without updating the index" fast path is
meaningless here. What remains useful is the *safety* distinction between `r` and `q`: `r`
replaces a same-named member in place, while `q` refuses to overwrite an existing member. The
`s` operation remains useful as a standalone repair/normalize step: re-derive the `/` symbol
index and `//` long-name table from member content without adding or removing members.

## 2. Decision

### D1. Scope

Add `q` and `s` to `tatum-ar`. Do not implement `u`; ADR-0227 §3's decline stands unchanged and
is reaffirmed here rather than reopened.

### D2. CLI contract

```
tatum-ar q <archive> <object>...   append members; never replace (AR005 on existing name)
tatum-ar s <archive>               rebuild the symbol index in place
```

Exit codes are unchanged (0 success, 1 runtime failure, 2 usage error). `q` requires at least one
object file (AR001 otherwise, exactly like `r`); `s` takes exactly one archive (AR001 otherwise).
The two new subcommands join the existing `r`/`d`/`t`/`x` set; no modifier-letter combining is
introduced, matching the current one-subcommand-per-invocation design.

### D3. `q` — quick append

`q` reuses the `r` merge pipeline (`load_archive` → scan inputs → `ar_lib_build` → atomic
`write_file`) with a single difference: the in-place replacement step becomes a collision error.

- Duplicate basenames within the command line are rejected with AR005 (unchanged from `r`).
- An input whose basename matches an existing archive member is rejected with AR005 and the whole
  batch is left unwritten (same atomicity contract as `r` and `d`).
- Otherwise each input is appended to the end in command-line order.

Archive flavor is preserved exactly as in `r` (OMF/COFF members keep the Microsoft two-linker-
member layout, ELF64 members keep the GNU/SVR4 single-index layout, and an empty archive keeps
its existing flavor). `q` therefore provides a "never overwrite" guard over `r`'s "replace in
place"; it does not implement GNU's "append without rebuilding the index" fast path, because this
archiver always rewrites a correct index (ADR-0227 D5).

### D4. `s` — rebuild the symbol index

`s` loads the archive with `load_archive(must_exist=true)`, which re-scans every ordinary member's
symbols via `ar_member_scan`, then rebuilds the canonical layout with `ar_lib_build` and replaces
the archive atomically. No object operands are taken. The archive must already exist (AR004
otherwise).

Because `ar_lib_build` re-derives the `/` symbol index and `//` long-name table from member
content, `s` repairs a stale or corrupt index and normalizes archives written by other tools
(GNU `ar`, `llvm-ar`, `lib.exe`) into tatum's canonical bytes. Members remain subject to the same
scan restrictions as `r`/`d` (for example, an OMF member with far `COMDEF` still reports AR002 —
the ADR-0227 review trigger is unchanged). The archive flavor is preserved, including the existing
rule that an emptied GNU archive stays GNU layout.

### D5. Diagnostics

No new diagnostic code is added. Codes reused: AR001 (usage), AR002 (invalid input object),
AR003 (write failure), AR004 (missing/invalid archive for `s`), AR005 (duplicate/colliding member
name for `q`), and AR006/AR007/AR008 as already defined. Code numbers, levels, and the generated
`docs/diagnostics.md` do not change.

### D6. Verification

Extend the end-to-end archive tests (`tests/link/ar_e2e.py`) to cover the `q`/`s` subcommand layer (the `q`/`s` logic lives in `ar_main.c`; the underlying reindex is already
covered by `test_rebuild_after_parse` in `tests/unit/test_ar_lib.c`):

- `q` appending disjoint names produces the same bytes as `r` for the same inputs.
- `q` colliding with an existing member reports AR005 and leaves the archive unchanged.
- `q` with duplicate command-line basenames reports AR005 (same as `r`).
- `s` over an archive whose index was tampered with rebuilds the canonical bytes (equal to a
  fresh `r` build of the same members).
- `s` preserves an emptied GNU archive's layout and an emptied Microsoft archive's layout.
- Negatives: `q` without an object → AR001, exit 2; `s` without an archive → AR001, exit 2;
  `s` on a missing archive → AR004, exit 1.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Implement GNU `q` faithfully (append and allow duplicate member names) | Violates the unique-member-name invariant (AR005) and breaks `x`/`d` disambiguation. |
| Make `q` a full alias of `r` | Removes the only useful distinction ("never overwrite"); a no-op alias has no value. |
| Implement `u` (mtime-based update) in this batch | Timestamps are fixed at zero for reproducibility (INV-08); ADR-0227 §3 already declined it. |
| Fold `s` into `r` with zero operands | `r` requires at least one object; a dedicated maintenance op is clearer and matches GNU `ranlib`/`ar s`. |
| Add new `AR` codes for the collision and reindex cases | AR005 and AR004 already mean "duplicate member name" and "missing/invalid archive". |

## 4. Consequences

- `tatum-ar` now covers `r`/`d`/`t`/`x`/`q`/`s`; only `u` remains deferred (by ADR-0227 §3, INV-08).
- `s` reindexes only archives whose members pass `ar_member_scan`. Accepting external archives
  whose members use far `COMDEF` or unsupported object formats, and incremental writing that does
  not rewrite the whole file, remain the existing ADR-0227 review triggers and are out of scope.