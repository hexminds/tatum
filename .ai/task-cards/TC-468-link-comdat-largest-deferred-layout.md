---
card_id: TC-468
title: Defer COFF section merges so IMAGE_COMDAT_SELECT_LARGEST emits exactly one copy
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
related_adr: [ADR-0270]
related_task: [BUG-073, P30 follow-up]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-468 Defer COFF section merges so `LARGEST` emits exactly one copy

## Goal

After this card, linking two `-f win64`/`-f win32` objects whose same-key COMDAT
sections use `comdat=largest` yields an image that contains **one** copy of the section —
the larger one — instead of the current two (the earlier copy plus 16-byte-aligned padding
and the later copy). Only the fix's own case changes bytes; every non-COMDAT input and
every other COMDAT selection stays byte-identical.

## Basis

- Specification clause: [`docs/design-linker.md`](../../docs/design-linker.md) §COFF input —
  "`LARGEST` (the larger section wins)"; [`docs/charter.md`](../../docs/charter.md) INV-01
  (specification / implementation / tests must describe the same behaviour).
- Design section: [`docs/design-linker.md`](../../docs/design-linker.md) §"COFF input",
  `src/link/link_coff.c` COMDAT block (lines ~300–420) and the merge loop (~440–650).
- ADR: `ADR-0270` Slice C, item 3 — `LARGEST` ("pick largest") is already `Accepted`; this
  card fixes the implementation, it does not decide new semantics, so no new ADR.
- Defect record: [`.ai/bug-log.md`](../bug-log.md) `BUG-073`.
- Upstream plan item: P30 follow-up (no plan-file change; the P30 batches keep `TC-463`–`TC-466`).

## Change Level and Rationale

`L1`: it is a bug fix whose target behaviour is already defined by `ADR-0270` Slice C and
`docs/design-linker.md`, but the fix restructures an internal layout phase
(deferring section merge to a post-input flush) instead of patching one branch, so it is
judged upward from `L0`. No ADR: no language-visible behaviour, CLI option, diagnostic code
or generated-artifact contract changes; `LK004` keeps its wording and trigger set.

## Design Proposal (mandatory before coding)

1. **Change points and files**
   - `src/link/link_coff.c`: split `link_coff_load_mem()` into "parse one input into a pending
     node" and "merge one parsed input into the image"; move the existing per-input COMDAT
     block out of the parse path so selection runs over all pending inputs at once.
   - `src/link/link_internal.h`: declare the pending-input type, `img->pending_coff` /
     `n_pending_coff` / `cap_pending_coff`, `link_coff_flush()`, and `LinkComdat.img_sec`
     (winning image section index).
   - `src/link/link_main.c`: call `link_coff_flush(img)` after each of the three input loops
     (`link_run_bin_coff`, `link_run_pe`, `link_dispatch`'s kex path) before
     `link_imports_resolve` / layout.
   - `src/link/link_lib.c`: flush right after loading an archive member, so a member's symbols
     are visible to the following resolution rounds (see the boundary in item 3).
   - `tests/unit/test_link_coff.c`: flush after the direct `link_coff_load_mem()` calls in the
     existing tests, and add a `largest` case with sizes 2/3, equal sizes and the
     larger-first order.
   - `tests/link/coff_comdat_e2e.py`: turn the relaxed `largest` assertion back into strict
     byte assertions.
   - `docs/design-linker.md`: one sentence on the deferred merge and the archive-member
     boundary; `docs/development-status.md` / `development-log.md` at close-out.

2. **Approach**
   - **Parse phase (queue)**: `link_coff_load_mem()` keeps its signature and validation
     (header/machine/bits/relocation/string-table checks), but instead of merging it stores a
     node with: the input name, owned copy of the section table, per-section
     `{bytes or bss, size, flags, alignment, canonical name, COMDAT selection, associated
     section, leader name}`, the symbol list and the relocation list. `img` is not mutated yet.
   - **Selection phase (`link_coff_flush`)**: walk pending nodes in input order and apply the
     six selections exactly like today's block — `NODUPLICATES` (duplicate strong definition →
     `LK004`), `ANY`/`SAME_SIZE`/`EXACT_MATCH` (drop the later copy, size/byte mismatch →
     `LK004`), `ASSOCIATIVE` (drop when the target section is dropped, transitively), and
     `LARGEST` (strictly larger copy replaces the record; equal size keeps the first). The
     winner of each key is remembered together with its pending node/section so the merge
     phase knows exactly which copy to lay out.
   - **Merge phase**: for each pending node in input order, drop the sections marked as losers
     and run the *existing* code path (`link_section_append`, `link_sym_add`,
     `link_reloc_add`) for the rest, unchanged. Because losers are dropped before any symbol or
     relocation is registered, the winner's symbols/relocations are the only ones in the image
     — which is what makes `LARGEST` correct, and also keeps `ANY`/`SAME_SIZE`/`EXACT` output
     byte-identical to today.
   - Reuse: no new module; the COMDAT record (`LinkComdat`) gains only `img_sec`, the merge code
     is moved, not rewritten.
3. **Compatibility and impact**
   - Non-COMDAT COFF links, `bin`+COFF, `-kex`, PE32/PE32+ output, import/DLL handling and
     `.lib` extraction keep their bytes and diagnostics; the merge code is the same code, just
     run after input parsing.
   - COMDAT selections 1–5 keep today's bytes and `LK004` texts. Diagnostics are emitted in
     the selection phase, i.e. before import resolution; a case that today reports a
     relocation/import error *and* a COMDAT error may change order (the code set does not
     change). Any test that pins such a mixed order must be identified and recorded.
   - `LARGEST` with a strictly larger later copy now emits one copy; section sizes/VMA of the
     following sections shift accordingly (that is the fix). Deterministic: input order decides
     ties, no hash iteration.
   - **Boundary (documented, stays open in `BUG-073`)**: archive (``.lib``) members are merged
     one at a time because the resolution loop needs each member's symbols immediately, so a
     `LARGEST` key spread across two archive members keeps today's behaviour; the card records
     this as an explicit limit rather than silently widening its scope.
4. **Rejected alternatives and why**
   - **Overwrite the survivor's bytes in place** (`rec->data` already exists): the earlier
     object's local symbols and already-applied relocations point into the replaced bytes and
     become stale, and pruning them would silently break references from the earlier object's
     other sections.
   - **Leave the behaviour and document it**: contradicts `ADR-0270` Slice C and
     `design-linker.md` (INV-01 violation).
   - **Deduplicate in the PE/ELF/Mach-O writers**: the writers have no COMDAT knowledge; the
     selection rules would be duplicated per format and `LARGEST` would still be wrong for
     `.bin` + COFF.
   - **Change the CLI/`-e` handling**: does not touch the defect.
5. **Verification method**
   - `tests/unit/test_link_coff.c`: hand-built COFF objects (existing `build_comdat_obj()`,
     extended with size/content parameters); expected `.text` size = winner size (3), no
     `LK004` for equal sizes, `LK004` retained for `NODUPLICATES`/size/content mismatch.
   - `tests/link/coff_comdat_e2e.py`: `tatum -f win64` objects built from
     `section .text(exec, comdat=largest, leader=f)`; expected PE `.text` VirtualSize and bytes
     derived by hand from the object bytes (`AA C3` vs `BB 90 C3`), plus the two repeat-link
     byte-identity check. Expected values come from this repo's own writer, not from NASM.
   - Regression: the whole existing COFF/link corpus (`link_pe64_e2e`, `link_pe32_e2e`,
     `elf64_e2e`, `macho*`, `omf*`, `ar_e2e`, `bin_e2e`, `unit_python` COFF cases) must stay
     green without Golden edits.

## Files Allowed to Change (whitelist)

- `src/link/link_coff.c`
- `src/link/link_internal.h`
- `src/link/link_main.c`
- `src/link/link_lib.c`
- `tests/unit/test_link_coff.c`
- `tests/unit/test_link_merge.c` (flush calls only — owner-approved whitelist extension)
- `tests/unit/test_link_bin.c` (flush call only — owner-approved whitelist extension)
- `tests/link/coff_comdat_e2e.py`
- `docs/design-linker.md` (one implementation/boundary sentence)
- `docs/development-status.md`, `docs/development-log.md`, `docs/test-cases.md` (generated only)
- `.ai/bug-log.md`, `.ai/task-cards/*`, `.ai/sessions/*`

## Explicitly Forbidden

- No change to the `tatum` producer side (`src/lang_asm*`, section attributes — landed in
  `TC-462`), no new/changed CLI option, exit code or `LK` diagnostic.
- No changes to `link_elf*.c`, `link_macho*.c`, `link_omf.c`, `link_ar.c`; no Golden file
  updates to mask a byte difference; no `--no-verify`.
- No widening of the scope to archive-member `LARGEST` (recorded as a boundary instead).
- Per `AGENTS.md` §8 (no test weakening, no hand-edited generated artifacts, no silent
  document changes).

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_link_coff.c` (`test_comdat_largest*`),
  `tests/link/coff_comdat_e2e.py` (`largest` block made strict).
- Red-phase command: `python tools/build.py -t test_link_coff` then the binary, plus
  `python tests/link/coff_comdat_e2e.py --tatum build/debug/bin/tatum.exe --link
  build/debug/bin/tatum-link.exe`; expected failures: unit `.text` size 19 (2 + pad + 3)
  or 5 instead of 3, e2e `section_bytes() == b"\xBB\x90\xC3"` mismatch.
- Failure paths: `largest` with equal sizes (first kept, no error), larger-first order
  (first kept, no error), `nodup` duplicate → `LK004`, `same_size`/`exact` mismatch →
  `LK004`, `assoc` still dropped with its primary, and one mixed input where a later
  non-COMDAT section follows the winner (VMA shift checked).

## Acceptance

- [x] Red phase: the new unit/e2e assertions fail first (record command + failure counts)
      — `test_link_coff` 2/105 failed (`19 != 3`, `16 != 0`); `coff_comdat_e2e` failed
      `largest` bytes `aac3…bb90c3`
- [x] Green phase: `test_link_coff` 125 checks, `test_link_merge` 46, `test_link_bin` 139,
      `link_coff_comdat_e2e` pass (including the 0x800/0x801 VMA check, `.data` RVA 0x2000)
- [x] Full verification per `AGENTS.md` §2.2 row "编码器/词法/解析器/执行器核心代码":
      red test first + module tests + full Debug/Release `ctest` 334/334, 0 warnings
- [x] No generated artifact hand-edited; `gen_test_docs --check` green
- [x] `BUG-073` updated to `fixed` for direct inputs, archive-member boundary recorded
- [x] Controlled documents bumped once (`+0.1`), one commit with `TC-468` anchor (pending
      owner §9 commit authorization; nothing committed yet)
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/design-linker.md` (0.29 → 0.30; deferred merge + archive boundary)
- [x] `docs/development-status.md` (2.347), `docs/development-log.md` (0.529 entry)
- [x] `.ai/bug-log.md` (`BUG-073` status), `.ai/sessions/` handoff, card indexes regenerated
- [x] `docs/test-cases.md` unchanged (no CTest list change)

## Actual Changes / Deviations (fill in when done)

- Implemented as planned in `src/link/link_coff.c`: `coff_parse()` builds a `CoffPending`
  node (owned section bytes, `CoffPendSym` list, per-section `CoffPendReloc` list, COMDAT
  selection/leader metadata); `link_coff_load_mem()` queues it on `img->pending_coff` and
  clears the queue when a parse fails; `link_coff_flush()` runs `coff_select()` over all
  pending inputs and then `coff_merge_node()` in input order; `coff_pending_clear()` frees
  the queue array because `link_image_free()` (`link_image.c`, not whitelisted) does not know
  about it.
- Deviation from the file-list note: `LinkComdat` stores `CoffPendSec *winner` instead of the
  proposed `img_sec` image-section index, because selection runs before layout and the winner
  is a pending section; the pointer is cleared at the end of flush.
- Archive-member boundary: when a `LARGEST` replacement arrives after the earlier winner was
  already merged (`rec->winner == NULL`, i.e. `.lib` member flush), the section is marked
  `replace_leader` and the existing leader symbol is redirected exactly like the old
  `comdat_replace` branch, so no `LK004` and both copies remain — `BUG-073` stays open for
  archive members only.
- Associative drops: `coff_propagate_assoc()` runs per input during selection and once more
  across all pending inputs afterwards, so associative sections of an earlier `LARGEST` loser
  are dropped too.
- Whitelist extension approved by the owner: `tests/unit/test_link_merge.c` (flush calls plus
  the duplicate-strong-definition case moved to flush-time `LK004`) and
  `tests/unit/test_link_bin.c` (one flush call). `tests/unit/test_link_coff.c` existing cases
  gained flush calls; the old `LARGEST` redirect-offset assertion became "one copy, leader
  offset 0".
- Stale incremental objects: touching `LinkImage` in `link_internal.h` required `rm -rf
  build/debug` and `rm -rf build/release`; without it `link_image.c.obj` kept the old struct
  offsets and the unit tests crashed writing `img->syms[si].used` (recorded in
  `.ai/handoff-practices.md`).
- Mixed-error diagnostic ordering (card item 3): no existing test pins a COMDAT error mixed
  with a relocation/import error; none changed.
