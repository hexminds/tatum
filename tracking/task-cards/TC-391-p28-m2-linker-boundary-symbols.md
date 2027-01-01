---
card_id: TC-391
title: P28-M2 — linker-synthesized boundary symbols in static ELF and PE output
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0245, ADR-0220, ADR-0222, ADR-0240]
related_task: [P28-M2]
related_inv: [INV-01, INV-04, INV-07]
---

# TC-391 P28-M2: linker boundary symbols

> **Status Confirmed** (2026-12-17): ADR-0245 is Accepted. The implementation scheme below is the
> D1–D5 contract of ADR-0245 expressed as file-level work.

## Goal

Make `tatum-link` synthesize the canonical boundary symbols from ADR-0245 for static ELF64/ELF32 and
PE32+/PE32 output, with `PROVIDE` semantics: synthesized only when referenced and not user-defined;
values are final VMAs; absent sections give zero-length ranges; no CLI option and no new diagnostic.

Acceptance criteria:

- Referencing `__bss_start`/`__bss_end`/`_end` from an input object resolves and patches the
  relocation (no `LK005`).
- A user definition of any boundary name wins silently (no `LK004`).
- Empty `.bss` yields `__bss_start == __bss_end` at the end of the preceding present section.
- Output without boundary references is byte-for-byte identical to `HEAD`.
- Dynamic ELF, Mach-O, OMF keep today's `LK005` behaviour.

## Basis

- `docs/adr/0245-linker-synthesized-boundary-symbols.md` (D1–D5).
- `docs/plan/p28-os-kernel-toolchain.md` §3 M2; `matum` roadmap T-20 (`.bss` zeroing, PMM, VMM).
- Fixed section fold: ADR-0220; 32-bit parity: ADR-0222; base/LMA: ADR-0240.
- Code entry points: `src/link/link_internal.h` (`LinkSym`), `src/link/link_merge.c`
  (`link_sym_add`), `src/link/link_elf_out.c` (`link_elf_layout`, `link_elf_relocs_apply`),
  `src/link/link_pe.c` (PE layout, `link_relocs_apply`).

## Change Level and Rationale

**L2.** Adds a linker-visible symbol contract (`AGENTS.md` change-control: language/public contract
class), so ADR-0245 is mandatory. No assembler change, no CLI option, no object-format change, no
new diagnostic.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `src/link/link_internal.h`: add `bool synth;` to `LinkSym`; declare
  `bool link_synth_resolve(LinkImage *img);` next to the merge helpers.
- `src/link/link_merge.c`: in `link_sym_add()`, when `sec == -1` and the name is one of the nine
  ADR-0245 names, set `synth = true`; when a real definition replaces a candidate, clear it. Two
  candidates for the same name merge without `LK004`.
- `src/link/link_elf_out.c`: implement `link_synth_resolve()` shared by both formats, or a static
  ELF-specific helper that maps `.text`/`.rodata`/`.data`/`.bss` RVAs to the nine values; call it at
  the end of `link_elf_layout()` before `link_elf_relocs_apply()`.
- `src/link/link_pe.c`: call the same resolver after PE section RVAs and `SizeOfImage` are fixed
  and before `link_relocs_apply()`; `.rodata_*` maps to `.rdata`.
- `tests/unit/test_link_elf.c`: new cases built with `build_erel`/`build_erel32` and relocation
  entries naming boundary symbols; override case; empty-`.bss` case; byte-identical no-reference
  case.
- `tests/unit/test_link_pe.c`: same via `build_coff64_obj` and a 32-bit variant; `.rdata` mapping.
- `tests/link/elf64_e2e.py`, `tests/link/pe64_e2e.py`: end-to-end checks that assemble a small
  object with `lea`/`dq` references and verify the patched values with the existing structural
  helpers.
- `docs/design-linker.md`: document the symbol set, resolution order, zero-length rule, and format
  mapping; bump the version.

### 2. Approach

Follow ADR-0245 D4 exactly: the new logic is (a) one `LinkSym` flag, (b) one post-layout resolver,
and (c) existing relocation math unchanged. The resolver writes `sec`/`off` (`sec >= 0` for a
present section, `sec = -2` absolute for `__image_start` and for ranges whose preceding section is
absent), so `R_X86_64_64`/`PC32`/`32S` and COFF `ADDR64`/`REL32`/`ADDR32`/`ADDR32NB` continue to use
`section.rva + sym.off` or an absolute value. Values are computed from the same layout fields the
writers already use (`s->rva`, `s->size`, `image_base`, `rw_mem_end`/`SizeOfImage`), not
recomputed.

### 3. Compatibility and Impact

- No boundary reference → no synthesized symbol → identical bytes, identical section sizes.
- No new `LK` code; `LK004`/`LK005`/`LK008` text and exit codes unchanged.
- Dynamic ELF (`-l`), Mach-O, OMF are untouched; a boundary name there still reports `LK005`.
- Nine names become reserved by contract (documented in ADR-0245 §4); this is the `PROVIDE`
  trade-off, not an implementation accident.
- CTest count stays 309; unit-test check counts will rise.

### 4. Rejected Alternatives and Why

- **Linker script / `PROVIDE` parser** — rejected; a subsystem, and P28-M3 owns section ordering
  (ADR-0245 §3).
- **Emit into `.symtab`** — rejected; ELF static output has no `.symtab` (P28-M4), PE has none, and
  it would change outputs even when unused.
- **Error on absent sections** — rejected; zero-length ranges keep kernel loops safe.
- **Per-symbol CLI** — rejected; the OS needs one canonical contract.
- **ELF-only** — rejected by the 32-bit format parity rule (ADR-0222/TC-311).

### 5. Verification Method

Instruction-encoder row does not apply; this is linker C code, so the "encoder/lexer/parser core"
row applies: failing tests first, module tests, full Debug/Release `ctest`.

1. Red: add unit cases that reference `__bss_start`/`__bss_end`/`_end` and user-override cases;
   observe `LK005` / missing symbol before the resolver exists.
2. Green: implement D4; rerun `test_link_elf` / `test_link_pe`.
3. E2E: `tests/link/elf64_e2e.py`, `tests/link/pe64_e2e.py` (SKIP 77 where the host cannot run the
   produced binary; structural checks still run).
4. Full Debug and Release `ctest -E "^web_demo_smoke$"`.
5. Document gates: `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
   `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`.

Expected results:

- `__text_end - __text_start == .text.size`; same relation for `.rodata`/`.data`; `.rdata` for PE.
- Empty `.bss`: `__bss_start == __bss_end ==` end of the preceding present section; `_end` equals it.
- User-defined `__bss_start` wins and no `LK004` is reported.
- Unreferenced link is byte-identical to `HEAD` (capture the golden before the change).

## Files Allowed to Change (whitelist)

- `src/link/link_internal.h`
- `src/link/link_merge.c`
- `src/link/link_elf_out.c`
- `src/link/link_pe.c`
- `src/link/link_import.c` (skip boundary candidates before layout)
- `src/link/link_elf_dyn.c` (same, static ELF only)
- `src/link/link_coff.c` (set the `coff` format marker)
- `tests/unit/test_link_elf.c`
- `tests/unit/test_link_pe.c`
- `tests/link/elf64_e2e.py`
- `tests/link/pe64_e2e.py`
- `docs/design-linker.md`
- `docs/adr/0245-linker-synthesized-boundary-symbols.md` (status `Proposed` → `Accepted`)
- `docs/adr/README.md` (index status)
- `docs/plan/roadmap.md` (§18 M2 status)
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-391-p28-m2-linker-boundary-symbols.md`
- `.ai/sessions/SESSION-20261217-14.md`
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No assembler, CLI-option, diagnostic-code, or object-format change.
- No dynamic ELF / Mach-O / OMF behaviour change.
- No new boundary names beyond the nine in ADR-0245 D1.
- No hand-editing generated artifacts; no `docs/zh-Hans/` edits.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- `test_link_elf.c`: `test_boundary_bss_range`, `test_boundary_empty_bss`,
  `test_boundary_user_override`, `test_boundary_no_ref_identity`, `test_boundary_elf32`.
- `test_link_pe.c`: `test_boundary_pe64`, `test_boundary_pe32_rdata`,
  `test_boundary_pe_user_override`.
- E2E: one multi-section ELF64 case and one PE64 case that `lea`/`dq` reference the symbols and
  verify the patched values; keep the existing `elf64_e2e`/`pe64_e2e` host-SKIP semantics.
- Red phase expected: `LK005` undefined symbol (ELF/PE) and, for the override case, no `LK004`.

## Acceptance

- [x] ADR-0245 is `Accepted` and this card is `Confirmed` before any `src/` edit
- [x] Boundary references resolve; user definition wins without `LK004`
- [x] Empty `.bss` yields `start == end`; `_end`/`__kernel_end` match the image end
- [x] No-reference output unchanged (existing byte-asserting linker tests and e2e goldens pass)
- [x] `test_link_elf` / `test_link_pe` green; Debug/Release `ctest` 308/308 each (2 host SKIPs)
- [x] Document gates green; `git status` shows only whitelisted files
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- `LinkSym.synth` + `link_synth_resolve()` (`link_merge.c`): nine names resolve to absolute
  VMAs (`sec = -2`), computed from the laid-out section RVAs after the ABI/LK008 guards.
- `link_elf_layout()` resolves only for static ELF; `link_layout()` only when `img->coff`.
- Import resolution (`link_import.c`, `link_elf_dyn.c`) skips boundary candidates for static
  ELF / COFF so they are not reported as missing imports before layout.
- Unit tests: `test_boundary_symbols`, `test_boundary_override`, `test_boundary_elf32`
  (ELF64/ELF32), `test_boundary_pe64`, `test_boundary_pe32_override` (PE).
- E2E: `elf64_e2e.py` and `pe64_e2e.py` assemble `extern __bss_start/__bss_end[/__image_start]`,
  link without options, and assert the patched qwords against the `.bss` VMA range.

## Deviations

- The whitelist gained `link_import.c`, `link_elf_dyn.c`, and `link_coff.c`: the import resolver
  runs before layout and otherwise rejects boundary candidates as missing imports. `link_coff.c`
  sets `img->coff` so OMF→PE and Mach-O keep the old `LK005` behaviour (ADR-0245 D5).
- `.text` is treated as present even when empty (its RVA exists); other zero-sized sections use
  the zero-length rule at the preceding section end, per ADR-0245 D3.

## Documents to Sync

- [x] `docs/design-linker.md` (§19, v0.21)
- [x] `docs/adr/0245-linker-synthesized-boundary-symbols.md` + `docs/adr/README.md`
- [x] `docs/plan/roadmap.md` §18 M2
- [x] `docs/development-status.md` + `docs/development-log.md`
- [x] `.ai/sessions/SESSION-20261217-14.md` + generated indexes
