---
card_id: TC-472
title: Fix Mach-O PC32 addend writeback for RIP-relative operands with trailing immediates
level: L0
status: Done
owner: funnyddq
created: 2026-12-28
related_adr: [ADR-0047, ADR-0048, ADR-0102]
related_task: [matum TC-0189 / MAC-09 inbox, BUG-054 sibling]
related_inv: [INV-01, INV-08]
---

# TC-472 Fix Mach-O PC32 addend writeback for RIP-relative operands with trailing immediates (`BUG-075`)

## Goal

After this card, `tatum -f macho64` (and `macho32`) writes the `LANG_R_X86_64_PC32` addend
into the section's 4-byte field so that `tatum-link` produces correct RIP-relative
displacements for instructions with trailing immediate bytes (`add dword [rel value], 1`,
`mov dword [rel value], 7`, `add dword [rel value], 100000`). `add dword [rel value - 1], 1`
is no longer needed as a manual workaround. Existing Mach-O outputs without trailing
immediates stay byte-identical.

## Basis

- Specification clause: `AGENTS.md` §3 INV-01/INV-08; Mach-O relocation semantics in
  `docs/design-object-files.md` (PC-relative field contains the implicit addend).
- Design: `ADR-0047` D5 (Mach-O 64 relocation types), `ADR-0048` D6 (Mach-O i386),
  `ADR-0102` D3 (COFF addend writeback precedent).
- Prior fix: `TC-368` / `BUG-054` fixed the same root cause for COFF64 (`REL32_1..5`);
  `src/lang_asm_mem_encode.c` `resolve_rip_fixes()` already computes
  `addend = field - 4 - tail`.
- Inbox: `.ai/inbox/MATUM-TC0189-tatum-macho-pc32-addend-tail.md` (matum TC-0189 / MAC-09).

## Change Level and Rationale

`L0`: fixes a bug matching an existing definition (`BUG-054` sibling in the Mach-O object
writer); no CLI contract, output contract for valid existing inputs, or ADR change.

## Design Proposal (mandatory before coding)

1. **Change points and files**
   - `src/lang_obj_macho.c`: before emitting section data (step 4), build a mutable copy of
     each section's bytes and patch 4-byte PC-relative relocation fields (`LANG_R_X86_64_PC32`
     / `LANG_R_X86_64_PLT32` with `pcrel && length == MACHO_RELOC_LEN_4`) to
     `rel->addend + 4` when it differs from the current field; emit the patched bytes.
   - `tests/unit/test_lang_obj.c`: add a Mach-O 64/32 unit case asserting the 4-byte field
     equals `field - tail` for `tail = 1` and `tail = 4`, and equals `field` for `tail = 0`.
   - `tests/link/macho64_e2e.py`: add three fixtures (`add dword [rel value], 1`,
     `mov dword [rel value], 7`, `add dword [rel value], 100000`) plus a no-tail fixture
     (`mov ebx, dword [rel value]`), asserting object field bytes, linked displacement bytes,
     and macOS runtime exit codes 1235 / 7 / 100235 / 210.
   - `.ai/bug-log.md`: register `BUG-075` with symptom/root cause/fix/verification.
   - `docs/design-object-files.md`: document the Mach-O PC32 implicit-addend writeback rule.
   - `docs/development-status.md`, `docs/development-log.md`, and receipt in
     `matum/.ai/inbox/TATUM-TC472-receipt-macho-pc32-addend-tail.md` (per inbox §5).

2. **Approach**
   - `resolve_rip_fixes()` stores `rel->addend = field - 4 - tail` where `field` is the
     displacement already written into the section bytes. The Mach-O linker reads that field
     and unconditionally computes `addend = field - 4` (`src/link/link_macho.c` lines ~754
     and ~398), so the `-tail` component is lost. Writing `rel->addend + 4 = field - tail`
     into the object's 4-byte field makes the linker recover the exact original addend.
   - Only patch when `rel->addend + 4` differs from the current 32-bit field (i.e. `tail > 0`);
     check int32 range and that `rel->offset + 4 <= s->bytes.len`, else `OB002`. Use a
     per-section byte copy allocated like `src/lang_obj_coff.c` `body[]` so `obj->secs[i]`
     stays immutable for other passes.
   - Option A (field writeback) works uniformly for macho64 and macho32 without changing the
     relocation type encoder or the linker's accepted `rtype` set.

3. **Compatibility and impact**
   - When `tail == 0`, `rel->addend + 4 == field`, so every existing Mach-O object stays
     byte-identical (`macho64_e2e`, `nasm_struct_layout`, `test_lang_obj`, `test_link_macho`,
     `test_link_macho_dyn` unchanged). Only previously broken `[rel sym] + imm` objects
     change to the correct field bytes.
   - No CLI, public C API, diagnostic code, or generated-artifact contract change.

4. **Rejected alternatives and why**
   - Option B (emit `X86_64_RELOC_SIGNED_1..4` for `tail = 1..4` and teach `link_macho.c` to
     subtract the tail): closer toMach-O convention, but requires coordinated changes in the
     object writer, the 64-bit linker's `rtype` decoder and Mach-O object readers; larger
     blast radius for the same runtime result, and changes object bytes for all tail cases.
   - Patch `s->bytes.data` in place: mutates the assembler's in-memory section bytes shared
     with listing/emit passes; a per-section copy isolates the writer.

5. **Verification method**
   - Expected bytes are derived by hand from `addend = field - 4 - tail` and the linker's
     `addend = field - 4` rule, cross-checked against NASM `-f macho64` output for
     `add dword [rel value], 1` / `mov dword [rel value], 7` / `add dword [rel value], 100000`.
   - Red phase: add the unit and E2E assertions first; `test_lang_obj` field assertions and
     `macho64_e2e` runtime exit codes fail before the writer change.
   - Green phase: targeted `test_lang_obj` + `macho64_e2e`, then full Debug/Release CTest
     with the NASM 3.02 baseline.

## Files Allowed to Change (whitelist)

- `src/lang_obj_macho.c`
- `tests/unit/test_lang_obj.c`
- `tests/link/macho64_e2e.py`
- `.ai/bug-log.md`
- `docs/design-object-files.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-472-macho-pc32-addend-tail.md`
- `.ai/task-cards/INDEX.md` (generated), `.ai/sessions/SESSION-*.md`,
  `.ai/sessions/INDEX.md` (generated)
- `matum/.ai/inbox/TATUM-TC472-receipt-macho-pc32-addend-tail.md` (new receipt only;
  cross-repo rule: no other path in `matum` may be touched)

## Explicitly Forbidden

- Changing `resolve_rip_fixes()` or the COFF/ELF object writers; changing `src/link/link_macho.c`
  relocation semantics for existing inputs.
- Hand-editing generated artifacts; relaxing assertions or deleting existing tests.
- Any edit in `matum` outside the new receipt file in its `.ai/inbox/`.
- Anything else prohibited by `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_lang_obj.c` (Mach-O PC32 field assertion),
  `tests/link/macho64_e2e.py` (3 tail fixtures + 1 no-tail fixture).
- Red-phase command and expected failure: `python tools/build.py -t tatum-link -R 'test_lang_obj|macho64_e2e'` — record exact failing assertions before coding.
- Failure paths: `OB002` out-of-bounds relocation field, int32 overflow of `rel->addend + 4`.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count).
- [x] Green phase: targeted unit + E2E green; full Debug/Release CTest green with NASM 3.02.
- [x] Verification per `AGENTS.md` §2.2 core-code row (failing test first + module tests +
      full Debug/Release ctest) and `docs/test-cases.md` unchanged (no CTest registration change).
- [x] `BUG-075` registered; receipt written to `matum/.ai/inbox/`; inbox item deleted after
      confirmation.
- [x] No new compiler warnings; commit only with owner authorization (`AGENTS.md` §9).

## Documents to Sync

- [ ] `docs/design-object-files.md`, `docs/development-status.md`, `docs/development-log.md`,
      `.ai/bug-log.md`, `.ai/sessions/` handoff.

## Actual Changes / Deviations (fill in when done)

- **Red phase**: `python tools/build.py -t test_lang_obj -R test_lang_obj` → 3/936 checks failed
  (`0 != -1`, `0 != -4`, `0 != -4`); `python tests/link/macho64_e2e.py` →
  `PC32 field 0, want -1` (exit 1).
- **Implementation**: `src/lang_obj_macho.c` `macho_write()` builds a per-section byte copy and
  patches 4-byte PC-relative `SIGNED`/`BRANCH` fields to `rel->addend + 4` (`OB002` guard);
  section data emits from the copy, `tail == 0` leaves all existing bytes unchanged.
- **Tests**: `tests/unit/test_lang_obj.c::test_macho64_pc32_addend_tail` (4 relocs);
  `tests/link/macho64_e2e.py` `check_pc32_tail_obj` + 4 fixtures; no CTest registration change.
- **Green**: `test_lang_obj` 936/936, `macho64_e2e` 4 fixtures (object fields -1/-4/-4/0,
  macOS exit 211/114/7/210 = `(1235, 101234, 7, 1234) & 0xFF`); full Debug/Release CTest
  336/336 with NASM 3.02 baseline, `format.py --check` clean, `verify.py --docs-only` 8/8.
- **Docs**: `docs/design-object-files.md` v0.36, `docs/diagnostics.md` regenerated
  (1803/1803 call sites), `docs/development-status.md` v2.352, `docs/development-log.md`
  v0.534, `.ai/bug-log.md` BUG-075; receipt in `matum/.ai/inbox/`, inbox item deleted.
- **Deviation**: `OB002` also guards int32 overflow of `rel->addend + 4` (beyond the
  out-of-bounds check in the test plan). Commit pending owner authorization.
