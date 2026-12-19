---
card_id: TC-402
title: Emit opt-in label-range metadata sections and boundary symbols
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0251]
related_task: []
related_inv: [INV-01, INV-02, INV-06]
---

# TC-402 Emit opt-in label-range metadata sections and boundary symbols

## Goal

After this task, `reflect start, end` in the default tatum dialect of `--frontend=lang` appends a
fixed 24-byte record to a read-only `.tatum.symtab` with names in `.tatum.strtab`, and a consumer
can walk the table in a bare-metal kernel through `__tatum_symtab_start` / `__tatum_symtab_end`
(and the string-table pair) without parsing ELF or PE. `start`/`end` are relocatable in object
output and the linker adjusts string offsets when it merges input objects. With no `reflect`
directive, every output remains byte-identical.

## Basis

- Specification clause: `docs/charter.md` §5 (INV-01, INV-02, INV-06),
  `docs/syntax-v0.1.md` §9.1 (label references and local labels), §9.4 (two-pass resolution and
  relocations), §9.5 (output formats).
- Design section: `ADR-0251` §D1–D6, `ADR-0245` §D1–D4 (boundary symbols), `ADR-0246` §D5
  (`--keep-section` deferred), `docs/design-object-files.md` (section layouts).
- ADR: `ADR-0251` (Accepted 2026-12-19; implementation is authorized under this card).
- Upstream plan item: none committed; consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Depends on ADR-0250 §D3 (layout values after
  the final pass).

## Change Level and Rationale

**L2.** Adds a language-visible directive, a generated-section contract and four
linker-synthesized symbols; all three are L2 triggers under `AGENTS.md` §5. No CLI option and no
public C API change, so not L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_asm_directive.c`: dispatch `reflect start, end`; resolve both operands through the
     label reference rules; validate that both are defined in this object and in the same section;
     create `.tatum.symtab` / `.tatum.strtab` lazily with alloc, progbits and read-only
     attributes; reserve one 24-byte record and intern the name in pass 1; write the record in
     pass 2.
   - `src/lang_asm_data.c` / `src/lang_asm_output.c`: emit the fixed 24-byte record
     (`start`, `end`, `name_off`, `flags`) through the existing data/relocation path; emit the
     deduplicated NUL-terminated string table.
   - `src/lang_asm_internal.h`: declare metadata state and helpers; no second emitter.
   - `src/lang_asm.c`: ensure the directive participates in both passes and does not switch the
     current section.
   - `src/link/link_internal.h`, `src/link/link_merge.c`, `src/link/link_elf.c`,
     `src/link/link_pe.c`: add the four boundary names to the ADR-0245 `PROVIDE` set; perform the
     linker-aware `.tatum.strtab` merge that rewrites each record's `name_off` by the source
     object's string-table base.
   - `src/diag_codes.def`: new `AS` codes for undefined/extern/cross-section operands,
     `end < start`, and unsupported output formats.
   - `docs/syntax-v0.1.md`, `docs/design-object-files.md`, `docs/adr/README.md` (ADR-0251 index
     entry already present; update only if the title changes).
   - `tests/unit/test_lang_asm.c`, `tests/link/bin_e2e.py`, `tests/link/elf_e2e.py`,
     `tests/link/pe_e2e.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated).
2. **Approach**: pass 1 reserves exactly 24 bytes per record and interns the `start` name, so
   section sizes are stable; pass 2 writes `start`/`end` through standard symbol relocations
   (ELF64 `R_X86_64_64`, COFF AMD64 `ADDR64`) and writes the name offset. `-f bin` resolves the
   addresses directly. The linker recognizes `.tatum.symtab` / `.tatum.strtab`, concatenates the
   string tables in input order, and adds each source object's string-table base to the records
   that came from that object. Records follow section concatenation order and are not
   deduplicated across objects. Boundary symbols use the ADR-0245 `synth` flag; a user definition
   wins silently. Format rejection happens at directive dispatch, not at output write.
3. **Compatibility and impact**: with no `reflect`, the assembler and linker paths are unchanged;
   existing Golden images and NASM matrices must be byte-identical. `-g`/`--emit-symtab` remains
   independent (ADR-0247). Supported formats are `-f bin`, static `elf64` and static `win64`;
   Mach-O, OMF, dynamic ELF and 32-bit formats reject the directive explicitly. With `reflect`,
   image size grows; the e2e test must measure a representative consumer image.
4. **Rejected alternatives and why**:
   - `reflect_proc <name>` with a MASM `PROC` extent: rejected by ADR-0251 §3 — the default
     dialect has no `PROC` and a single label has no end.
   - Records without relocations: rejected by ADR-0251 §D6 — object-format VMAs are link-time
     values; only `-f bin` can resolve them at assembly.
   - Constant `name_off` without a merge pass: rejected — string-table bases shift when inputs are
     concatenated and names would silently point at the wrong string.
   - `emit_layout` / `.tatum.layout` over `MasmType`: rejected by ADR-0251 §D2 — the lang frontend
     has no type system; layout descriptors are producer-emitted data.
   - Inline fixed-width names: rejected — truncation or variable stride breaks O(1) `RIP` lookup.
   - Single-object-only metadata: rejected — Atalanta links several objects.
5. **Verification method**: unit cases with hand-computed 24-byte records, string dedup, same-
   section validation and pass-stable sizes; one consolidated e2e fixture in `-f bin`, static
   `elf64` and static `win64` that links two objects, checks the linker-adjusted `name_off`
   values, walks the table through the four boundary symbols and resolves a known label range; a
   no-directive byte-equality check of existing goldens; negative cases for undefined/extern/
   cross-section operands, `end < start`, Mach-O, dynamic ELF and 32-bit formats.

## Files Allowed to Change (whitelist)

- `src/lang_asm_directive.c`
- `src/lang_asm_data.c`
- `src/lang_asm_output.c`
- `src/lang_asm_internal.h`
- `src/lang_asm.c`
- `src/link/link_internal.h`
- `src/link/link_merge.c`
- `src/link/link_elf.c`
- `src/link/link_pe.c`
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/design-object-files.md`
- `tests/unit/test_lang_asm.c`
- `tests/link/bin_e2e.py`, `tests/link/elf_e2e.py`, `tests/link/pe_e2e.py` (as applicable)
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py`

## Explicitly Forbidden

- No `emit_layout`, `.tatum.layout`, type descriptors or MASM type-registry use.
- No Mach-O, OMF, dynamic ELF or 32-bit record variant in this card.
- No CLI option, no change to `-g`/`--emit-symtab` semantics, no encoder change.
- No change to `--frontend=asm`/`preproc` or `--syntax nasm|masm|asm86`.
- No in-kernel parser, runtime library or panic/stack implementation — this card emits data only.
- No hand-edit of generated artifacts; regenerate and run `--check`.
- No write to any sibling repository.

## Test Plan (fill in before implementation)

- Tests added/modified: new directive cases in `tests/unit/test_lang_asm.c`; one consolidated link
  e2e fixture that uses all four boundary symbols in `-f bin`, static `elf64` and static `win64`;
  register in `tests/test-cases.cmake`; regenerate `docs/test-cases.md`.
- Red-phase command and expected failure: `ctest --test-dir build -C Debug -R
  "^test_lang_asm$" --output-on-failure` plus the link e2e tests. Before implementation `reflect`
  is an unknown statement/directive, the metadata sections are absent, and boundary symbols report
  `LK005`.
- Failure paths: undefined label; extern operand; cross-section pair; `end < start`; no
  directive (byte equality); Mach-O, dynamic ELF and 32-bit rejection; user-defined boundary
  symbol wins without `LK004`; two-object string-table offset adjustment; `start == end`.

## Acceptance

- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: relevant tests green after implementation (record command + pass count)
- [ ] Full verification per `AGENTS.md` §2.2 rows "编码器/词法/解析器/执行器核心代码" and
      "配置项/默认值/合并逻辑" (boundary-symbol contract)
- [ ] Debug and Release full CTest green (no `-E` exclusion)
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Default-byte equality: existing golden images and NASM matrices byte-identical
- [ ] Multi-object e2e proves the linker-adjusted `name_off` values
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-402` anchor
- [ ] No new compiler warnings

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot; counts from commands)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `docs/syntax-v0.1.md`, `docs/design-object-files.md`
- [ ] `.ai/handoff-practices.md` (linker-aware strtab merge practice)
- [ ] `docs/traceability.md` if a new FR covers runtime metadata

## Actual Changes / Deviations (fill in when done)

None — card revised for ADR-0251 0.3; no implementation has been performed.
