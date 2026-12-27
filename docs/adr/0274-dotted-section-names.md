---
title: "Support internal dots in section names for the tatum and masm dialects"
adr_id: ADR-0274
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0274 Support internal dots in section names for the `tatum` and `masm` dialects

## Context

Matum's `#[section("NAME")]` (ADR-0053 S1 / TC-0177) emits `section NAME(...)` for OS-kernel and linker-script section names such as `.text.boot`, `.data.ro_after_init`, and `.bss.stack`. In Tatum, `asm_section()` accepts only a single `LANG_TOK_IDENT` or a leading `.` punct followed by one `LANG_TOK_IDENT`. Consequently:

- `--syntax=tatum` lexes `.text.boot` as `.` / `text` / `.` / `boot` and reports `AS153: unexpected token after section name`;
- `--syntax=masm` lexes it as `.text` / `.` / `boot` and reports the same `AS153`;
- `--syntax=nasm` already accepts `.text.boot` because its lexer includes `.` in identifier continuation characters (`is_nasm_id_char`).

Matum therefore had to forbid internal dots in `section` names at its semantic stage. The COFF long-name table (writer emits `<Zeros=0><Offset>`; shared decoder `objfmt_coff_name()` also accepts `/<offset>`) and ELF (`shstrtab`) object writers already support arbitrary names; the gap is exclusively in name parsing in `asm_section()`.

The cross-repo request also mentions `--syntax=masm` with `-f elf64`, which conflicts with the existing `CL006` CLI contract (`--syntax=masm requires -f bin, omf, win32, or win64`). Owner decision: keep `CL006` unchanged.

## Decision

1. Extend `asm_section()` in `src/lang_asm_directive.c` to assemble a section name from the token sequence up to the attribute list, accepting exactly:

   ```
   ^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$
   ```

   with a 255-byte length cap. Concretely, start with an optional leading `.` punct or an identifier (which may itself start with `.` in the MASM dialect or contain dots in the NASM dialect), then consume zero or more `.` punct tokens followed by an identifier or an all-decimal number token (so `.rodata.str1.1` works). Dot-separated segments after the first may start with a digit; the first segment may not.
2. Reject malformed names with new error code `AS295` (`invalid section name`), covering consecutive dots (`..`), trailing dots (`.text.`), illegal characters, and over-long names. Keep `AS149` for a genuinely missing name (no name token, or a lone `.` with no following segment). `AS153` remains the diagnostic for unexpected tokens after a valid name.
3. Do **not** alter the lexer DFA, `merge_local_refs`, or NASM's literal-quoted section names (NASM 3.02 keeps the quote characters inside the ELF section name for `section ".text.boot"`, so accepting and stripping quotes would not be NASM-compatible). Do **not** alter `CL006`: `--syntax=masm` remains restricted to `-f bin`, `-f omf`, `-f win32`, `-f win64`.
4. Object writers and `tatum-link` need no change: ELF64 `shstrtab` and COFF `/<offset>` long names already round-trip, and `link_coff.c` canonicalizes linked PE section names by flags/prefix (a consequence recorded below).

## Alternatives considered

- **Change the lexer to include `.` in tatum/masm identifier characters**: would break local-label references (`.loop`), MASM member access (`base.field`), and the formal DFA in `syntax-v0.1.md` §2.5 plus its differential tests; rejected.
- **Accept and strip quoted section names (`section ".text.boot"`)**: NASM 3.02 emits the quotes literally in the section name, so stripping them would silently diverge from NASM; rejected.
- **Allow `--syntax=masm` + `-f elf64`**: changes the `CL006` CLI contract for a combination Matum does not use (Matum uses `tatum` + `elf64` on Linux and `masm` + `win64` on Windows); rejected by owner decision.

## Compatibility and impact

- All existing single-dot-prefix and undotted names remain valid with identical flags, alignment, and object bytes.
- `--syntax=nasm` behavior is unchanged (its `.`-containing identifiers already satisfy the new grammar).
- Newly accepted names are allocated on first appearance with the existing `sec_default_attrs()` defaults (`alloc`/progbits/align=1 unless explicitly attributed); inheriting flags from a prefix such as `.text` would make `.text.boot` silently executable even when the caller declares otherwise, so no prefix inference is added.
- `AS295` is added to `src/diag_codes.def` and regenerated tables/docs; diagnostic code count becomes 607 and call sites 1707 (two new sites: `AS295` for malformed names and `AS149` for a lone `.`).
- Linked PE images canonicalize custom COFF section names by flags/prefix (`coff_canon()` in `link_coff.c`), so `.text.boot` becomes `.text` in the output PE; input COFF objects retain their full long name in the string table. ELF linked output preserves full names.

## Verification

- TDD red/green in `tests/unit/test_lang_obj.c`: `.text.boot(exec, alloc, align=16)`, `.data.init(write, alloc)`, `.bss.boot(nobits, write, alloc)` under `--syntax=tatum` + `-f elf64` / `-f win64` and `--syntax=masm` + `-f win64`; section-table flag/alignment/name assertions; COFF `/<offset>` long name for `.text.boot_entry`; invalid `.text..boot` / `.text.` → `AS295`; `CL006` unchanged.
- `tatum-link` + `tatum-nm` end-to-end check on the >8-byte COFF section name and full Debug/Release CTest, `tools/verify.py --docs-only`, and `tools/format.py --check`.

## Review triggers

Revisit when a downstream consumer needs section names outside this grammar (e.g. `-`, `$`, or quoted names), when `--syntax=masm` should gain `-f elf64`, or when `tatum-link` must preserve distinct custom COFF section names in PE output.
