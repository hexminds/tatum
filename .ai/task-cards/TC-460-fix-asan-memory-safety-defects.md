---
card_id: TC-460
title: Fix the three memory-safety defects the CI sanitizer job surfaced — nobits out-of-bounds read, %undefalias use-after-free, and an over-long test fixture
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
related_fr: []
related_adr: [ADR-0268, ADR-0055]
related_task: [P30 Batch 1C]
related_inv: [INV-01, INV-08]
---

# TC-460 Fix the three memory-safety defects found by the sanitizer job

## Goal
The CI sanitizer job (`ADR-0268`) now builds and runs for the first time, and it reports three
memory-safety defects that its own link error had been hiding until now. This card fixes all three
so the sanitizer job can go green: no out-of-bounds read in the assembler's nobits check, no
use-after-free in the macro store, and no over-long read in the linker's flat-binary test.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §3 Batch 1C (the sanitizer job must
  pass in CI); the defects were surfaced by `TC-459`'s repair of that job.
- `ADR-0268` (3-OS CI matrix + sanitizers, Accepted, TC-438); `ADR-0055` D1 (the ASan configuration).
- Measured red phase (all three reproduced on the remote Ubuntu host `ubuntu`, 26.04.1 / GCC 15.2.0,
  `-fsanitize=address -DTATUM_STATIC_LINK=OFF`):
  - `BUG-070` — `src/lang_asm_data.c:317` `check_nobits_write`: heap-buffer-overflow, a 4-byte read
    96 bytes **before** the section array (`a->secs[-1].type`; `sizeof(Section) = 144`,
    `offsetof(Section, type) = 48`). Trigger: `bits 64` + a standalone `o64` prefix, i.e.
    `tests/unit/test_lang_asm_reloc.c:12662` `asm_ok("bits 64\no64\n", w, sizeof w)`.
  - `BUG-071` — `src/macro.c:272` `remove_key` + `src/preproc_directive.c:375` `handle_undefalias`:
    heap-use-after-free in `strcmp` (3-byte freed region). Trigger: `%undefalias NAME` on an alias.
  - `BUG-072` — `tests/unit/test_link_bin.c:525`: stack-buffer-overflow, a 25-byte read from the
    24-byte stack array `rec0` inside `link_section_append` (`src/link/link_image.c:167`).
- Defect records: `.ai/bug-log.md` BUG-070 / BUG-071 / BUG-072; handover in
  `.ai/task-cards/TC-459-ci-green-windows-utf8-and-sanitizer-dynamic-link.md`.

## Change Level and Rationale
L1: internal implementation details and one test fixture. No language-visible behaviour change for
defined inputs, no public API or CLI contract change, no diagnostic code added or removed, no
emitted-byte change (INV-08 unaffected). The card needs no ADR.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_asm_data.c` — `check_nobits_write()`: guard the current-section lookup with
     `a->cur >= 0` before indexing `a->secs[a->cur]`.
   - `src/macro.c` — `remove_key()`: compare against a private copy of the key instead of the
     caller's pointer, so the store cannot free a buffer it is still comparing with.
   - `tests/unit/test_link_bin.c` — the malformed-length case gets its own 25-byte buffer instead
     of declaring 25 bytes over the existing 24-byte one.
   - Docs: `.ai/bug-log.md` (fix + verification for BUG-070/071/072), `docs/development-status.md`,
     `docs/development-log.md`, `.ai/handoff-practices.md`, `.ai/task-cards/TC-460-*`,
     `.ai/task-cards/INDEX.md`, `.ai/sessions/*`.
2. **Approach**:
   - *nobits guard*: put the guard at the **use site**, not at every `a->secs[a->cur]` access.
     `a->cur` is `-1` until a section is entered (`src/lang_asm_internal.h`), and five of the six
     `check_nobits_write` call sites run after `sec_current()` (which lazily creates the default
     `.text` and therefore guarantees `a->cur >= 0`); the only site that can still see `-1` is the
     standalone `o64` path at `src/lang_asm.c:349`, which calls the check before `sec_current()`.
     The guard is a short-circuit conjunct, so the pass-1 fast path is untouched.
   - *macro store*: copy the key **inside** `remove_key()`. `ms_remove()` is a public function of
     the macro store (`src/macro.h`), and `handle_undefalias()` legitimately passes `m->name` — the
     name buffer owned by the macro that the call is about to delete. The store must therefore not
     hold a pointer into its own storage across a removal; the copy is an exact copy (`str_dup`,
     already available through `strutil.h`), not the lowercased variant used by the icase path.
   - *test fixture*: `link_section_append()` copies exactly the number of bytes the caller declares;
     the length check (`LK008`) belongs to the later `link_bin_layout()` stage. The fixture must
     therefore supply the bytes it declares — the malformed part is the **length value** (25 is not
     a multiple of 24), not the buffer size.
3. **Compatibility and impact**:
   - `check_nobits_write`: for every defined input the outcome is unchanged — a statement that is
     not inside a section is not inside a nobits section, so it is allowed, and `AS126` still fires
     when the current section *is* nobits. The change removes an undefined read, it does not add a
     new rejection.
   - `ms_remove`: the removal semantics are unchanged (every overload with that name is deleted);
     only the comparison source changes. The `%undefalias` behaviour asserted by
     `tests/unit/test_directives.c` (alias gone, macro kept) stays identical.
   - `test_link_bin`: the malformed case still asserts `LK008`; the fixture now passes 25 in-bounds
     bytes instead of 25 bytes read from a 24-byte array.
   - No emitted byte, diagnostic code, CLI option or Golden file changes; the default build tree is
     untouched (no build-system change in this card).
4. **Rejected alternatives and why**:
   - (a) *Call `sec_current()` inside `check_nobits_write()`* — it would eagerly create the default
     `.text` section and change an observable side effect; the caller already calls `sec_current()`
     immediately afterwards, so the guard is enough.
   - (b) *Make `a->cur` default to 0 instead of -1* — `-1` is the documented "not in any section"
     sentinel, and section 0 is not necessarily `.text`; changing the sentinel would ripple through
     the whole assembler and the listing code.
   - (c) *Fix `%undefalias` at the call site only* (copy `m->name` into a local buffer there) — the
     diff is smaller, but the store API keeps the ability to free a buffer it is still comparing
     against, i.e. the same trap for the next caller. The store-level fix costs one allocation per
     removal, and removals are rare.
   - (d) *Make `link_section_append()` validate the reflect-record length before copying* — the
     `LK008` check belongs to `link_bin_layout()`, and the copy contract ("copy what the caller
     declares") is what the rest of the linker relies on; moving the check would change the
     linker's diagnostic order, i.e. a language-visible change (red zone).
   - (e) *Skip the three cases under ASan or relax the assertions* — hides the defect instead of
     fixing it, and `AGENTS.md` §8 forbids weakening criteria to make tests pass.
5. **Verification method**:
   - Red phase (already captured): the remote Ubuntu ASan tree aborts in `test_lang_asm_reloc`,
     `test_directives` and `test_link_bin` with the reports recorded in `.ai/bug-log.md`.
   - Green phase: the same remote ASan tree runs the three tests to completion, and the sanitizer
     job's scope (`ctest -R "^test_"`, 37 cases) is green under ASan.
   - Regression: `python tools/build.py -c both --test` → Debug **329/329**, Release **329/329** on
     Windows; the remote Ubuntu normal tree → **329/329**.
   - Teeth: the existing assertions must still hold — `test_lang_obj.c` `elf64_fail("section .bss\ndb
     1\n")` (D10, `AS126` still fires), `test_directives.c` `%undefalias` still deletes the alias,
     `test_link_bin` still asserts `LK008` for the malformed length.
   - Docs: `python tools/verify.py --docs-only` (8 gates), `python tools/format.py --check`,
     `python tools/doc_version.py --check`, `python tools/gen_ai_index.py`.

## Files Allowed to Change
`src/lang_asm_data.c`, `src/macro.c`, `tests/unit/test_link_bin.c`, `.ai/bug-log.md`,
`docs/development-status.md`, `docs/development-log.md`, `.ai/handoff-practices.md`,
`.ai/task-cards/TC-460-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`.

## Explicitly Forbidden
- No change to any diagnostic code, diagnostic text, CLI option, emitted byte or Golden file.
- No change to the assembler pass structure, to the `-1` sentinel convention, or to the linker's
  length-validation order.
- No hand edit of a generated artifact.
- No third-party dependency (INV-05).
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_link_bin.c` only — the malformed fixture now supplies the
  bytes it declares. No new test case, no changed expectation: the three defects were already
  reachable through the existing 329-case suite under ASan.
- Red-phase command and expected failure: the remote Ubuntu ASan tree aborts in
  `test_lang_asm_reloc` (heap-buffer-overflow, `check_nobits_write`), `test_directives`
  (heap-use-after-free, `remove_key`) and `test_link_bin` (stack-buffer-overflow,
  `link_section_append`).
- Failure paths: the nobits guard must not disable `AS126`; the macro-store copy must not change
  which definitions are removed; the malformed length must still be rejected with `LK008`.

## Acceptance
- [x] Red phase recorded (the three ASan reports).
- [x] Green phase: the three tests pass under ASan on the remote Ubuntu host, and the sanitizer
      job's 37-case scope is green there.
- [x] Full verification per `AGENTS.md` §2.2 (Windows Debug/Release 329/329; remote Ubuntu
      329/329; ASan tree green).
- [x] Teeth: `AS126` still fires for a real nobits section, `%undefalias` still deletes the alias,
      `LK008` still rejects the malformed length.
- [x] Controlled documents bumped and this card did only one `+0.1` round per file.
- [x] Commit message contains a type prefix and a number anchor.
- [x] No new compiler warnings.

## Documents to Sync
- [x] `.ai/bug-log.md` (BUG-070 / BUG-071 / BUG-072: fix + verification)
- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `.ai/handoff-practices.md` (only if a new reusable trap was found)

## Actual Changes / Deviations

1. `src/lang_asm_data.c` — `check_nobits_write()` now reads
   `if (a->pass == 2 && a->cur >= 0 && a->secs[a->cur].type == LANG_SEC_NOBITS)`. The guard is a
   short-circuit conjunct, so the pass-1 path is untouched and `AS126` still fires for a real
   nobits section (`tests/unit/test_lang_obj.c` D10 negative cases stay green).
2. `src/macro.c` — `remove_key()` takes a private copy of the key (`str_dup`) before the bucket
   scan and frees it afterwards. `handle_undefalias()` keeps passing `m->name` to `ms_remove()`:
   that is a legitimate use of the store API, so the store is where the aliasing has to be cut.
3. `tests/unit/test_link_bin.c` — the malformed-length case gets its own 25-byte buffer (`badlen`)
   instead of declaring 25 bytes over the existing 24-byte one. The malformed part stays the
   **length value** (25 is not a multiple of 24), and the case still asserts `LK008`.

No deviation from the design proposal was needed, and no file outside the whitelist was touched.
The product fixes required no new test case: all three defects were already reachable through the
existing suite under ASan, which is why the sanitizer job (not a new unit test) is what exposed
them.

## Verification Evidence

- **Red phase (captured before the fix)**: the remote Ubuntu 26.04.1 / GCC 15.2.0 ASan tree
  (`-fsanitize=address -DTATUM_STATIC_LINK=OFF`) aborted in `test_lang_asm_reloc`
  (heap-buffer-overflow, `check_nobits_write`), `test_directives` (heap-use-after-free,
  `remove_key`) and `test_link_bin` (stack-buffer-overflow, `link_section_append`).
- **Green phase, same ASan tree**: `test_lang_asm_reloc` **13815 checks passed**,
  `test_directives` **1567 checks passed**, `test_link_bin` **138 checks passed** — zero ASan
  reports in each. The sanitizer job's scope (`ctest -R "^test_"`) is **37/37**, and the whole
  suite under ASan is **329/329** (21.52 s).
- **The CI job's own sanitizer flags** (ASan **and** UBSan, `-fno-sanitize-recover=all`,
  `halt_on_error=1`), rebuilt from the pushed `HEAD` on the remote Ubuntu host: the
  sanitizer job's scope is **37/37** and the whole suite is **329/329**, with no UBSan runtime
  error either — so the Clang job has no known remaining failure beyond the organisation's
  Actions spending limit.
- **Remote Ubuntu normal tree**: **329/329** (14.55 s).
- **Windows local**: `python tools/build.py -c both --test` → Debug **329/329**, Release **329/329**
  (2 documented Windows SKIPs: `macho64_e2e`, `elf32_e2e`).
- **Teeth**: `AS126` still fires for a real nobits section (`test_lang_obj.c` D10 negatives), the
  `%undefalias` case still deletes the alias and keeps the macro (`test_directives.c`), and the
  malformed reflect record is still rejected with `LK008` (`test_link_bin`).
- **Docs**: `python tools/verify.py --docs-only` **8/8**; `python tools/format.py --check` 152 files
  OK; `python tools/doc_version.py --check` OK; `python tools/gen_ai_index.py` regenerated.

The Clang ASan witness remains the CI job (`sanitizers.yml`), which could not be re-run here: the
organisation's GitHub Actions spending limit was reached (see `TC-459`), and the remote Ubuntu
host has no clang. GCC 15.2's AddressSanitizer was used as the local witness instead — it reports
the same three defects at the same sites.