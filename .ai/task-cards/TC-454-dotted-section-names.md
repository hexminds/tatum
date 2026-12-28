---
card_id: TC-454
title: Support internal dots in tatum/masm section names
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: [ADR-0274]
related_task: []
related_inv: [INV-01, INV-07]
---

# TC-454 Support internal dots in `tatum`/`masm` section names

## Goal
Allow `section .text.boot(exec, alloc, align=16)` and similar layered section names (`^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$`) under `--syntax=tatum` and `--syntax=masm`, with ELF64/COFF64 object output and `tatum-link` compatibility; reject malformed forms with a clear diagnostic.

## Basis
- Cross-repo handoff from Matum (`#[section("NAME")]`, ADR-0053 S1 / TC-0177), owner decision: keep `CL006` (no `masm` + `elf64`).
- Specification clause: `docs/syntax-v0.1.md` §9.3 (`section name` / `section .name`); INV-01, INV-07.
- ADR: ADR-0274 (Accepted before coding).

## Change Level and Rationale
L2: changes language-visible syntax of the `section` directive and adds diagnostic `AS295`, requiring an Accepted ADR (ADR-0274).

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_asm_directive.c`: add `parse_section_name()` and call it at the start of `asm_section()`; assemble the dotted name from the token stream and validate the grammar + 255-byte cap; emit `AS295` for malformed names, keep `AS149` for missing names.
   - `src/diag_codes.def`: add `AS295` (`section 名称非法`); regenerate `src/diag_codes_table.h`, `docs/diagnostics.md`, `docs/zh-Hans/diagnostics.md` via `tests/gen_diag_codes.py`.
   - `tests/unit/test_lang_obj.c`: add unit tests for dotted names in `tatum`/`masm`/`nasm`, `elf64`/`win64`, COFF long name `/<offset>`, flags/alignment, invalid forms, and unchanged `CL006`.
   - Controlled docs: `docs/syntax-v0.1.md` §9.3, `docs/adr/README.md` (ADR-0274), `docs/development-status.md`, `docs/development-log.md`, `.ai/handoff-practices.md`, session handoff.
2. **Approach**: parser-level token assembly in `asm_section()` only; lexer DFA and `merge_local_refs` untouched. Start with optional `.` punct or identifier; consume `.` + (identifier | all-decimal number) segments; validate the resulting string against the exact grammar. Object writers and linker reuse existing COFF `/<offset>` and ELF `shstrtab` support.
3. **Compatibility and impact**: existing undotted and single-dot-prefix names produce identical bytes; `nasm` dialect already satisfies the grammar and is unchanged; `--syntax=masm` + `-f elf64` stays rejected by `CL006`; linked PE canonicalizes custom COFF section names by flags/prefix.
4. **Rejected alternatives and why**: lexer-wide `.` inclusion would break local labels, MASM member access, and the formal DFA; quoted-name stripping diverges from NASM 3.02 (which keeps quotes in the ELF name); enabling `masm` + `elf64` changes the CLI contract unnecessarily.
5. **Verification method**: TDD red/green in `test_lang_obj.c`; `tatum-link` + `tatum-nm` end-to-end check on a >8-byte COFF section name; full Debug/Release CTest (`python tools/verify.py`), `python tools/verify.py --docs-only`, `python tools/format.py --check`.

## Acceptance
- Dotted names assemble and emit correct ELF64/COFF64 section names, flags, and alignment under `tatum` + `elf64`/`win64` and `masm` + `win64`.
- COFF64 `.text.boot_entry` (>8 bytes) uses the COFF long-name string table (`<Zeros=0><Offset>`; shared decoder also accepts `/<offset>`) and links/runs via `tatum-link`.
- `.text..boot` and `.text.` report `AS295`; `AS149`/`AS153` and `CL006` contracts unchanged.
- Full Debug/Release CTest and all doc gates green.

## Files Allowed to Change
`src/lang_asm_directive.c`, `src/diag_codes.def`, `src/diag_codes_table.h`, `tests/unit/test_lang_obj.c`, `docs/diagnostics.md`, `docs/zh-Hans/diagnostics.md`, `docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`, `docs/adr/0274-dotted-section-names.md`, `docs/zh-Hans/adr/0274-dotted-section-names.md`, `docs/adr/README.md`, `docs/development-status.md`, `docs/development-log.md`, `.ai/handoff-practices.md`, `.ai/task-cards/TC-454-*`, `.ai/sessions/*`, and a create-only receipt under `matum/.ai/inbox/`.

## TDD Evidence
- Red phase: `test_lang_obj` failed 26 new checks (`asm_obj_dialect` rejected `.text.boot` with `AS153`, 1 != 4 sections, COFF long-name bytes missing).
- Green phase: `test_lang_obj` **805 checks passed**; Debug and Release CTest **329/329** (2 documented Windows SKIPs: `macho64_e2e`, `elf32_e2e`), 0 new warnings.

## Actual Changes / Deviations
- `src/lang_asm_directive.c`: added `is_sec_name_char()`, `section_name_valid()`, `section_name_append()`, `parse_section_name()`; `asm_section()` now calls `parse_section_name()` and uses `namebuf` for the validated name. `AS149` covers missing names (including lone `.`), `AS295` covers malformed names (including `..boot` IDENT), `AS153` unchanged.
- `src/diag_codes.def`: `AS295`; regenerated `src/diag_codes_table.h` and `docs/diagnostics.md` (607 codes / 1707/1707 call sites, two new sites).
- `tests/unit/test_lang_obj.c`: `asm_obj_lex_opt()` helper refactor + `test_section_dotted_names()` covering all dialects/formats, COFF long-name `<Zeros=0><Offset=4>`, flags/alignment, backward compatibility, and diagnostics.
- Deviation: COFF writer emits `<Zeros=0><Offset>` (shared decoder also accepts `/<offset>`); `tatum-link` PE output canonicalizes custom COFF section names by flags/prefix. Both documented in ADR-0274 and the Matum receipt.
- Receipt: `matum/.ai/inbox/2026-12-27-tatum-dotted-section-names-reply.md` (create-only cross-repo exception).

## Status
Completed 2026-12-27; left uncommitted pending owner §9 authorization.

