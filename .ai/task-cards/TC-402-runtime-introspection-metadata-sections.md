---
card_id: TC-402
title: Emit opt-in runtime introspection metadata sections and boundary symbols
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0251]
related_task: []
related_inv: [INV-01, INV-02, INV-06]
---

# TC-402 Emit opt-in runtime introspection metadata sections and boundary symbols

## Goal

After this task, `reflect_proc <name>` and `emit_layout <Type>` emit fixed-record, read-only
`.tatum.symtab` / `.tatum.strtab` / `.tatum.layout` sections, and a consumer can walk them in a
bare-metal kernel through `__tatum_symtab_start` / `__tatum_symtab_end` (and the layout/string
pairs) without parsing ELF or PE. With no directive, every output remains byte-identical.

## Basis

- Specification clause: `docs/charter.md` §5 (INV-01, INV-02, INV-06), language-visible directive
  semantics in `docs/syntax-v0.1.md`.
- Design section: `ADR-0251` §D1–D5, `ADR-0245` §D1–D4 (boundary symbols), `ADR-0246` §D5
  (`--keep-section` deferred), `docs/design-object-files.md` (section layouts).
- ADR: `ADR-0251` (Accepted 2026-12-19; implementation is authorized under this card).
- Upstream plan item: none committed; consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Depends on ADR-0250 §D3 (Tier C values available
  only after final layout). Owner authorized the introspection work directly on 2026-12-19; implementation may start under this Confirmed card.

## Change Level and Rationale

**L2.** Adds new directives (language-visible behavior), a generated-section contract and six new
linker-synthesized symbols; all three are L2 triggers under `AGENTS.md` §5. No CLI option and no
public C API change, so not L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_ast.h` / `src/lang_parser.c` — parse `reflect_proc <name>` and `emit_layout <Type>` as
     directives in `--frontend=lang`; reject unsupported operands with a new diagnostic.
   - `src/lang_asm_directive.c` — dispatch the directives; resolve proc/type names against existing
     state (`Asm.proc[]`, `masm_type_find()`), queue metadata records for the final pass.
   - `src/lang_asm_data.c` / `src/lang_asm_output.c` — emit the three sections with read-only +
     alloc attributes, deduplicated strings in `.tatum.strtab`, and the fixed record layouts from
     ADR-0251 §D1–D2.
   - `src/lang_asm_internal.h` — declare the metadata state/helpers; reuse section creation and
     `reloc_add()` paths rather than introducing a second emitter.
   - `src/link/link_internal.h`, `src/link/link_elf.c`, `src/link/link_pe.c` — add the six
     boundary names to the ADR-0245 `PROVIDE` resolution set; no new CLI path.
   - `src/diag_codes.def` — new `AS` codes for unsupported format/type and `LK`-family reuse for
     invalid metadata (exact numbers at implementation time).
   - `docs/syntax-v0.1.md`, `docs/design-object-files.md`, `docs/adr/README.md` — document the
     directives, section format and boundary-symbol extension.
   - `tests/unit/test_lang_asm.c`, `tests/link/*_e2e.py`, `tests/test-cases.cmake`,
     `docs/test-cases.md` (generated) — tests per the matrix.
2. **Approach**: metadata records are assembled only in the final pass (post layout), so `start`
   and `end` are final VMAs and records carry no relocations. `.tatum.*` sections are created lazily
   on the first directive; sections exist only when requested. Strings are interned within one
   object via the existing text pool. The linker resolves the six symbols through the ADR-0245
   `synth` flag (`PROVIDE` semantics; user definition wins), including in `--oformat=binary`.
   Format rejection happens at directive dispatch, not at output write, so failure is early.
3. **Compatibility and impact**: when no directive is present, assembler and linker paths are
   unchanged — this must be proven by byte-comparing existing Golden images and NASM matrices.
   With directives, image size grows; Atalanta's 64 KiB PE64 window must be measured in e2e.
   `-g`/`--emit-symtab` stays independent (ADR-0247); both can be used together.
4. **Rejected alternatives and why**:
   - Always-on metadata: rejected by ADR-0251 §D4 — violates zero inflation and would change every
     golden hash.
   - Emit from `tatum-link`: rejected by ADR-0251 §3 — proc/type information is gone by link time.
   - Generic `--keep-section`: rejected by ADR-0246 §D5 — six fixed names are enough; no CLI change.
   - Inline fixed-width names: rejected by ADR-0251 §3 — truncation or variable stride breaks O(1)
     RIP lookup.
5. **Verification method**: unit cases with hand-computed 24-byte records and descriptor bytes;
   ELF64/PE64/flat-binary e2e that links a consumer stub which walks the table via boundary symbols
   and prints the resolved name for a known RIP; negative cases for Mach-O/OMF/dynamic ELF and
   `RECORD`/`TYPEDEF`; byte-equality check of all existing goldens in the no-directive case.

## Files Allowed to Change (whitelist)

- `src/lang_ast.h`
- `src/lang_parser.c`
- `src/lang_asm_directive.c`
- `src/lang_asm_data.c`
- `src/lang_asm_output.c`
- `src/lang_asm_internal.h`
- `src/link/link_internal.h`
- `src/link/link_elf.c`
- `src/link/link_pe.c`
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/design-object-files.md`
- `docs/adr/README.md` (index entry for ADR-0251)
- `tests/unit/test_lang_asm.c`
- `tests/link/bin_e2e.py`, `tests/link/elf_e2e.py`, `tests/link/pe_e2e.py` (as applicable)
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py`

## Explicitly Forbidden

- No CLI option, no change to `-g`/`--emit-symtab` semantics (ADR-0247), no encoder change.
- No in-kernel parser, runtime library or panic/stack implementation — this card emits data only.
- No hand-edit of generated artifacts; regenerate and run `--check`.
- Implementation is authorized by this Confirmed card; stay inside the whitelist.
- No write to any sibling repository, including `matum/.ai/inbox/` and `atalanta/`.

## Test Plan (fill in before implementation)

- Tests added/modified: new directive cases in `tests/unit/test_lang_asm.c`; one consolidated link
  e2e fixture that uses all six boundary symbols in ELF64, PE64 and `--oformat=binary`; register in
  `tests/test-cases.cmake`; regenerate `docs/test-cases.md`.
- Red-phase command and expected failure: `<to be recorded>` — expected failing cases: directives
  are unknown statements; boundary symbols report `LK005`; metadata sections absent.
- Failure paths: `reflect_proc` on undefined proc; `emit_layout` on unknown type; `RECORD`/
  `TYPEDEF`; Mach-O/OMF/dynamic ELF; user-defined boundary symbol wins without `LK004`; duplicate
  proc names; no-directive golden byte equality.

## Acceptance

- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: relevant tests green after implementation (record command + pass count)
- [ ] Full verification per `AGENTS.md` §2.2 rows "编码器/词法/解析器/执行器核心代码" and
      "配置项/默认值/合并逻辑" (boundary-symbol contract)
- [ ] Debug and Release full CTest green (no `-E` exclusion)
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Default-byte equality: existing golden images and NASM matrices byte-identical
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-402` anchor
- [ ] No new compiler warnings

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot; counts from commands)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `docs/syntax-v0.1.md`, `docs/design-object-files.md`, `docs/adr/README.md`
- [ ] `docs/traceability.md` if a new FR covers runtime introspection

## Actual Changes / Deviations (fill in when done)

None — Draft only; no implementation has been performed.
