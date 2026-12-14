---
card_id: TC-368
title: Fix COFF64 REL32_1..5 for trailing immediates and MASM win64 bare-symbol RIP-relative
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219, ADR-0236]
related_inv: [INV-01, INV-08]
---

# TC-368 Fix COFF64 `REL32_1..5` and MASM `win64` Bare-Symbol `RIP`-Relative (`BUG-054`, `BUG-055`)

## Goal

1. Fix `BUG-054`: When an x86-64 `RIP`-relative memory operand is followed by `tail` (`1..5`)
   immediate bytes, emit `addend = field - 4 - tail` in `resolve_rip_fixes()`, map `tail = 1..5` to
   `IMAGE_REL_AMD64_REL32_1..5` (`0x0005..0x0009`) in `src/lang_obj_coff.c`, and decode
   `0x0005..0x0009` in `src/link/link_coff.c`.
2. Fix `BUG-055`: In `src/lang_asm_parse.c`, set `op->rip_rel = true` for bare data symbols when
   `a->masm && a->bits == 64 && lang_fmt_is_obj(a->format)` so `lea rdx, sym` encodes as
   `48 8D 15 disp32` (`REL32`) instead of `ADDR32` SIB.

## Basis

- `.workbuddy/inbox/20261215-matum-rel32-1-and-lea-rip.md`
- `.ai/bug-log.md` `BUG-054`, `BUG-055`

## Change Level & Rationale

L0: Bug fix aligning COFF64 relocation emission/linking with the PE/COFF64 specification and
64-bit MASM `RIP`-relative addressing.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_asm_mem_encode.c`: Compute `tail = b->len - (pfx_len + fx->off + 4)` in
  `resolve_rip_fixes()` and pass `field - 4 - tail` to `reloc_add()`.
- `src/lang_obj_coff.c`: Map `LANG_R_X86_64_PC32` with `tail = 1..5` (`disp - 4 - rel->addend`)
  to `COFF_REL_AMD64_REL32 + tail` (`0x0005..0x0009`).
- `src/link/link_coff.c`: Accept `COFF_REL_REL32_1..5` (`0x0005..0x0009`) in `map_reloc()` and
  subtract `type - COFF_REL_REL32` from `addend`.
- `src/lang_asm_parse.c`: Set `op->rip_rel = true` for bare data symbols under
  `a->masm && a->bits == 64 && lang_fmt_is_obj(a->format)`.
- `tests/unit/test_lang_asm.c`, `tests/unit/test_link_coff.c`: Add regression tests.
- Docs (EN + ZH): `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

- Derive `tail` directly from `b->len` and `fx->off` in `resolve_rip_fixes()` (also fixes ELF64/
  Mach-O64 `add dword [rel sym], 1`).

### 3. Compatibility & Impact

- Instructions with `tail == 0` (`call`, `mov reg, [sym]`, `lea reg, [sym]`) keep `addend = field - 4`
  and `0x0004` (`REL32`) unchanged.

### 4. Rejected Alternatives & Reasons

- Special-casing only `add` or `imm8` in `lang_obj_coff.c`: rejected because `tail` in
  `resolve_rip_fixes()` handles all `imm8`/`imm16`/`imm32` cases uniformly across all object formats.

### 5. Verification

- Unit tests in `test_lang_asm` (`lea rdx, sym` in `win64` -> `48 8D 15 00 00 00 00` + `REL32`;
  `add dword ptr [sym], 1` in `win64` -> `REL32_1`) and `test_link_coff` (`COFF_REL_REL32_1`).
- Debug/Release `ctest`, plus `matum` `test.ps1 -Category asm` (`12/12 PASS`).
