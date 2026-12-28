---
card_id: TC-455
title: Clear ADR-0270 doc drift in design-linker.md and remove the GCC 15 warning set
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: [ADR-0270, ADR-0262]
related_task: [P30 Batch 1A]
related_inv: [INV-01]
---

# TC-455 Clear ADR-0270 doc drift in `design-linker.md` and remove the GCC 15 warning set

## Goal
After this card, `docs/design-linker.md` no longer states capabilities that `ADR-0270` already
delivered (PE import libraries / ordinal imports, ELF32 `.a` archives, COFF COMDAT selection
rules, ELF GOT relocations), the ADR index row for `ADR-0262` matches the ADR file, and a
GCC 15.2 `-Wall -Wextra -Wpedantic` build of `master` emits **zero** warnings in Debug and
Release.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §3 Batch 1A (owner-committed
  2026-12-27, commit `2ea5c288`), "Doc Drift & GCC 15 Zero-Warning Cleanup".
- Specification clause: INV-01 (specification, implementation and tests describe the same
  behavior); `docs/design-linker.md` §1/§3/§8/§22 vs `docs/adr/0270-linker-wave2-import-lib-got-elf32-comdat.md`
  (Accepted 2026-12-27).
- Design section: `docs/design-linker.md` §8 "Known limitations", §22 "ELF64 `.a` static archives".
- ADR: none required — `ADR-0270` and `ADR-0262` already exist and are `Accepted`; this card
  only aligns documentation and warning-free code with them.
- Measured baseline (red phase): GCC 15.2.0 (Ubuntu 26.04.1, remote host `ubuntu`) build of
  `master` (`2ea5c288`) emits **8 warnings in Debug** and **2 more in Release** (see
  "Verification method"); the Windows MSVC `/W4` build of the same tree emits **5 warnings**
  (3 × C4310, 2 × C4334).

## Change Level and Rationale
L1: the documentation edits are wording (L0); the source edits are internal implementation details
with byte-identical behavior on every platform (no public API, CLI contract, diagnostic code, or
generated-artifact change). No ADR is required for L0/L1 (AGENTS.md §5); the decision content
already lives in `ADR-0270`/`ADR-0262`.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `docs/design-linker.md`: §1 scope bullet (drop "ordinal imports" from the not-doing list and
     state that MSVC COFF import libraries and ordinal imports are supported), §3 COMDAT bullet
     (selection rules 1–6 are implemented, not "not yet differentiated"), §8 limitations (import
     libraries / ordinal imports / ELF32 `.a` pulls are no longer limitations), §18 and §22
     ("no ELF32 archives" and "ELF32 keeps the shared-only search" are obsolete).
   - `docs/adr/README.md`: ADR-0262 index row `Proposed` → `Accepted` (the ADR file itself is
     `status: Accepted`, 2026-12-24).
   - `src/config.c`: `parse_delim()` copies the already validated 1–3 character delimiter with a
     bounded precision (`"%.*s"`, `TATUM_COMMENT_DELIM_MAX - 1`) instead of an unbounded `"%s"`
     into a 4-byte buffer.
   - `src/nm/nm_coff.c`: the allocation-overflow guard multiplies in `uint64_t` before comparing
     against `SIZE_MAX` instead of comparing a `size_t` count against `SIZE_MAX / sizeof`.
   - `src/lexer.c`: `push_tok()` initializes `Tok.def_line` to 0 — the field was read
     uninitialized by `__?LINE?__` (`preproc_stdmac.c`) whenever a token was not tagged by
     `tag_def_line()`.
   - `src/exec.c`: `exec_reg_index()` initializes its 8-byte name buffer.
   - `tests/unit/test_lang_omf.c`, `tests/unit/test_lang_obj.c`: the byte literals `0x90` /
     `0xAA` passed to `sbuf_putc(SBuf *, char)` go through a named `unsigned char` constant
     (GCC 15 `-Woverflow` without MSVC C4310), and the Mach-O section alignment shift becomes
     `1ULL << align` (MSVC C4334).
   - `tests/unit/test_lang_disasm.c`: the round-trip reassembly buffer `src2` grows from
     `SRC_MAX * 2` to `SRC_MAX * 3` and the `snprintf` return value is asserted, so the
     `"bits %d\n"` header + prefix + disassembly text cannot be truncated.
   - `docs/plan/p30-toolchain-maturity-plan.md`: Batch 1A scope text corrected to the files that
     actually carry the warnings (the plan is `Draft` / `source_of_truth: false`).
   - `docs/development-status.md`, `docs/development-log.md`, `.ai/handoff-practices.md`,
     `.ai/sessions/*`: status snapshot, chronicle entry, reusable practice, handoff record.
2. **Approach**: documentation is aligned to already-shipped code (no behavior change); the code
   edits are expression-level rewrites that keep the same accept/reject decisions:
   - `parse_delim()`: `delim_ok()` already guarantees `strlen(value) ∈ [1, 3]`, so a
     precision-3 copy is byte-identical to the old `"%s"` copy and additionally caps the copy.
   - `nm_coff.c`: `(uint64_t)count * sizeof *syms > (uint64_t)SIZE_MAX` is equivalent to the old
     `count > SIZE_MAX / sizeof *syms` threshold (`count * s > SIZE_MAX` ⟺ `count > SIZE_MAX / s`)
     on every platform; on 64-bit `size_t` neither form can trigger, on 32-bit `size_t` both
     trigger at the same count.
   - `lexer.c`: `def_line = 0` is the value the preprocessor already uses for "not a macro
     body" (`preproc_expand.c`, `preproc_macro.c`, and the `at->def_line ? at->def_line :
     at->line` fallback), so the fix removes the uninitialized read without changing any reported
     coordinate.
   - test files: named `unsigned char` constants document the intended byte value and are warning
     free on both toolchains; the buffer growth removes a real truncation possibility in the
     round-trip test (the old `src2` could not hold `"bits %d\n"` + prefix + up to 8191 bytes of
     disassembly text).
3. **Compatibility and impact**: no output bytes change (assembler, linker and archiver output are
   untouched), no public API or CLI change, no diagnostic code added or removed, no generated
   artifact touched. Affected existing cases: none — the touched test helpers keep their
   assertions; `test_lang_disasm` gains one truncation assertion.
4. **Rejected alternatives and why**: (a) adding `-Wno-format-truncation` / `-Wno-type-limits` /
   `-Wno-overflow` to `CMakeLists.txt` — hides the defect instead of fixing it, and the project
   bans lowering warning levels (AGENTS.md §8); (b) changing `sbuf_putc` to take `uint8_t` —
   touches a shared utility API (~200 call sites) for a test-only warning; (c) deleting the
   `nm_coff.c` overflow guard because it "cannot trigger on 64-bit" — it still guards 32-bit
   `size_t` builds, so the guard is rewritten instead of removed; (d) silencing the two
   Release-only `-Wuninitialized` / `-Wmaybe-uninitialized` warnings with `(void)buf[0]` style
   tricks — the fields are simply left uninitialized, so they are initialized.
5. **Verification method**:
   - Baseline (red): GCC 15.2.0 build of `master` on the remote Ubuntu host — Debug 8 warnings:
     2 × `-Wformat-truncation` (`src/config.c:315`), 2 × `-Wtype-limits` (`src/nm/nm_coff.c:67`),
     3 × `-Woverflow` (`tests/unit/test_lang_omf.c:783,786`, `tests/unit/test_lang_obj.c:98`),
     1 × `-Wformat-truncation` (`tests/unit/test_lang_disasm.c:3035`); Release adds 2 more:
     `-Wuninitialized` (`src/lexer.c:179`) and `-Wmaybe-uninitialized` (`src/exec.c:895`).
     Windows MSVC `/W4`: 3 × C4310 (the byte literals) + 2 × C4334 (the 32-bit shift).
   - Target (green): the same GCC 15.2.0 build emits 0 warnings in Debug and Release; the MSVC
     build emits 0 warnings.
   - Behavior: `python tools/verify.py` Debug + Release CTest green (expect 329/329 on Windows
     with 2 documented SKIPs `macho64_e2e`, `elf32_e2e`), `python tools/verify.py --docs-only`
     7/7, `python tools/format.py --check`, `python tools/gen_ai_index.py`.
   - Doc truth: every `design-linker.md` claim changed here is checked against the corresponding
     implementation in `src/link/link_lib.c`, `src/link/link_import.c`, `src/link/link_coff.c`,
     `src/link/link_elf_out.c`, `src/ar/ar_elf.c` (source of truth), not against the plan text.

## Files Allowed to Change
`src/config.c`, `src/nm/nm_coff.c`, `src/lexer.c`, `src/exec.c`, `tests/unit/test_lang_omf.c`,
`tests/unit/test_lang_obj.c`, `tests/unit/test_lang_disasm.c`, `docs/design-linker.md`,
`docs/adr/README.md`, `docs/plan/p30-toolchain-maturity-plan.md`, `docs/development-status.md`,
`docs/development-log.md`, `.ai/handoff-practices.md`, `.ai/task-cards/TC-455-*`,
`.ai/task-cards/INDEX.md`, `.ai/sessions/*`.

## Explicitly Forbidden
- No changes to `CMakeLists.txt` warning flags, no `-Wno-*` suppression (AGENTS.md §8).
- No hand edits to generated artifacts (`docs/test-cases.md`, `docs/diagnostics.md`, ADR digest volumes).
- No changes to the linker/assembler behavior, diagnostic codes, or CLI contract.
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_lang_disasm.c` (one truncation assertion in
  `check_roundtrip`); `tests/unit/test_lang_omf.c` and `tests/unit/test_lang_obj.c` keep their
  existing assertions (byte literals and shift width only).
- Red-phase command and expected failure: GCC 15.2.0 build of `master` on `ubuntu` —
  8 Debug warnings + 2 Release warnings, and the MSVC `/W4` build — 5 warnings; the zero-warning
  gate fails before the change.
- Failure paths: the changed tests keep covering their original negative paths (malformed COFF
  symbol tables → the `malformed` label in `tatum-nm`; truncated comment delimiters →
  `value of '%s' must be 1-3 comment characters`).

## Acceptance
- [ ] Red phase: the GCC 15.2.0 build of `master` shows 8 Debug + 2 Release warnings (recorded above).
- [ ] Green phase: the same GCC 15.2.0 build shows 0 warnings in Debug and Release.
- [ ] Full verification run per AGENTS.md §2.2 row "编码器/词法/解析器/执行器核心代码" →
      `python tools/verify.py` Debug + Release CTest green, plus the documentation row
      (`--docs-only`) since controlled documents change.
- [ ] Generated artifacts: none touched (no new CTest case, no new diagnostic code).
- [ ] Controlled documents bumped and this card did only one `+0.1` round per file.
- [ ] Commit message contains a type prefix and a number anchor.
- [ ] No new compiler warnings.

## Documents to Sync
- [ ] `docs/design-linker.md` (§1, §3, §8, §18, §22)
- [ ] `docs/adr/README.md` (ADR-0262 row)
- [ ] `docs/plan/p30-toolchain-maturity-plan.md` (Batch 1A scope correction)
- [ ] `docs/development-status.md` (snapshot)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `.ai/handoff-practices.md` (GCC 15 warning reproduction recipe)

## Actual Changes / Deviations
- `docs/design-linker.md` (v0.28 → 0.29): §1 scope (PE import libraries + ordinal imports supported; "ordinal imports" and "archive libraries" removed from the not-doing list; debug-info passthrough narrowed to "beyond the ELF64 `-g` path"), §3 COMDAT bullet (selection rules `NODUPLICATES`/`ANY`/`SAME_SIZE`/`EXACT_MATCH`/`ASSOCIATIVE`/`LARGEST`), §8 limitations (import libraries, ordinal imports and ELF32 `.a` pulls removed from the limitation list), §18 (`tatum-ar` also takes ELF32 members), §22 (`tatum-ar` accepts ELF32 `ET_REL`, `tatum-link -l` resolves `.a` for ELF32 as well, member class follows the link width, "no ELF32 archives" removed).
- `docs/adr/README.md` (v1.243 → 1.244): ADR-0262 row `Proposed` → `Accepted`.
- `src/config.c`: `parse_delim()` copies with `"%.*s"` and precision `TATUM_COMMENT_DELIM_MAX - 1`; output is byte-identical because `delim_ok()` already bounds the value to 1-3 characters.
- `src/nm/nm_coff.c`: the allocation-overflow guard now multiplies in `uint64_t` before comparing with `SIZE_MAX`; the accepted/rejected counts are unchanged on 64-bit and 32-bit `size_t`.
- `src/lexer.c`: `push_tok()` sets `t.def_line = 0`. Before this, a token that `tag_def_line()` never tagged carried stack garbage in `Tok.def_line`, which `__?LINE?__` (`preproc_stdmac.c`) could read as a line number — a real uninitialized read, not only a warning.
- `src/exec.c`: `exec_reg_index()` zero-initializes its 8-byte name buffer.
- `tests/unit/test_lang_omf.c`, `tests/unit/test_lang_obj.c`: byte literals go through named `unsigned char` constants (GCC `-Woverflow` clean, MSVC C4310 clean); the Mach-O section-alignment shift is `1ULL << align` (MSVC C4334 clean).
- `tests/unit/test_lang_disasm.c`: the round-trip reassembly buffer is `SRC_MAX * 3` and the `snprintf` length is asserted; the previous `SRC_MAX * 2` buffer could not hold the `"bits %d\n"` header plus the prefix plus up to 8191 bytes of disassembly text.
- `docs/plan/p30-toolchain-maturity-plan.md` (v0.1 → 0.2): Batch 1A scope corrected to the measured warning set; the plan's original file list (`src/lang_vocab.c`, `src/lang_asm_parse.c`) carried no GCC 15 warning.
- **Deviations**: the plan's file list was wrong (see above) — the batch goal is unchanged and the plan was corrected in place rather than the code bent to match it. Scope grew by `src/lexer.c` and `src/exec.c`, whose warnings appear only in Release (`-O3` + NDEBUG); both were added to the whitelist. Two pre-existing MSVC C4334 warnings in `tests/unit/test_lang_obj.c` were fixed in the same batch to meet the "MSVC zero warnings" acceptance bar.

## Verification Evidence
- Red phase: GCC 15.2.0 build of `master` (`2ea5c288`) on the remote Ubuntu host — 8 warnings (Debug) + 2 (Release); MSVC `/W4` build of the same tree — 5 warnings.
- Green phase: GCC 15.2.0 — Debug **0 warnings**, Release **0 warnings**; MSVC — Debug/Release **0 warnings**.
- `python tools/verify.py`: Debug CTest **329/329**, Release CTest **329/329** (2 documented Windows SKIPs: `macho64_e2e`, `elf32_e2e`).
- `python tools/format.py --check`: 152 files OK. `python tools/verify.py --docs-only`: 7/7 gates OK. `python tools/gen_ai_index.py`: regenerated.
- No output byte changed: the assembler, linker and archiver code paths are untouched; only warning-free rewrites of the same decisions.

## Status
Completed 2026-12-27; left uncommitted pending owner §9 authorization.
