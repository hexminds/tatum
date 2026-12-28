---
title: "P30 Batch 3C: CFI unwind tables (.eh_frame) and multi-format -g debug passthrough in tatum-link (L2)"
adr_id: ADR-0282
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0282 P30 Batch 3C: CFI Unwind Tables and Multi-Format `-g` Passthrough (L2)

## 1. Context

`docs/plan/p30-toolchain-maturity-plan.md` §5 defines Batch 3C (`TC-465`, L2, new ADR) as two
slices:

1. **Unwind tables**: assembler support for core `.cfi_*` directives emitting ELF
   `.eh_frame` / `.debug_frame`; linker merging and PE exception-directory emission for Win64
   `.pdata` / `.xdata`.
2. **Linker `-g` passthrough**: extend the debug line-table passthrough beyond ELF64
   (`ADR-0247` / `TC-393`) to PE (CodeView), Mach-O, and ELF32.

Baseline in the tree on 2026-12-29 (after `TC-464`, commit `2e3bd7d4`):

- **Linker `-g` is ELF64-static only.** The option is `{"emit-symtab", 'g', false}`
  (`src/link/link_main.c:533`); it sets `o->emit_debug` (`:641-643`) which becomes
  `LinkImage.emit_debug` (`src/link/link_internal.h:276`). Every other shape is rejected with
  `LK009`: non-ELF output (`:837-840`), ELF32 (`:841-844`), any `-l` dynamic link
  (`:845-848`), `--oformat=binary` (`:849-852`); `--target=kex` (`:795`) and
  `-T`/`--script` (`:809-812`) reject it too. The assembler's own option is a different name,
  `--debug-info` (`src/cli_args.c:210`).
- **ELF64 debug passthrough exists** (`ADR-0247` / `TC-393`): `src/link/link_elf.c:643-676`
  keeps non-alloc `.debug_*` PROGBITS inputs as their own output sections, `link_elf_build_debug`
  (`src/link/link_elf_out.c:1091`) emits `.symtab`/`.strtab`, debug sections get `sh_flags = 0`
  (`:1309-1318`), their file offsets start after the last `PT_LOAD` (`:1196-1203`) and they are
  excluded from `PT_LOAD` (`:1243-1250`). The symbol sink `link_dbg_sym_add`
  (`src/link/link_image.c:300`) and `put_elf64_dbg_sym` are ELF64-only.
- **Debug sections per format**: ELF writes `.debug_abbrev`/`.debug_info`/`.debug_line`/
  `.debug_aranges` (`src/dwarf.c:365-368`) with `R_X86_64_64` / `R_X86_64_32`
  (`src/dwarf.c:118`); COFF writes `.debug$S` and `.debug$T` (`src/codeview.c:318`) with
  `SECREL` / `SECTION` relocations (`src/codeview.c:105-106`); Mach-O writes `__debug_*` inside
  `__DWARF` (`src/lang_obj_macho.c:33-48`) **without any relocation** — the address fields are
  hard-wired section-relative offsets (`src/dwarf.c:380-410`).
- **Unwind exists only on the MASM path.** `PROC FRAME` (`src/lang_asm_masm_proc.c:253`) plus
  `.pushreg`/`.allocstack`/`.savereg`/`.setframe`/`.endprolog` (`:808`) emit `.xdata` and
  `.pdata` for win64 only (`:961-990`) with three `ADDR32NB` relocations per entry (`:544-552`).
  The PE linker does **not** build RUNTIME_FUNCTION records: it points data directory 3 at the
  `.pdata` section RVA and size (`src/link/link_pe.c:499-501`, `:604-607`). Multi-function SEH is
  already covered (`tests/link/pe64_e2e.py:273-311`).
- **No CFI exists at all.** No `.cfi_*` directive is recognised; such a token falls through to
  `AS121 unsupported instruction` (`src/lang_asm_encode.c:3043`). NASM dot-directives are
  dispatched in `asm_body` (`src/lang_asm.c:224`).
- **Readers canonicalise aggressively.** `elf_canon` (`src/link/link_elf.c:83-95`) folds
  `.eh_frame` into `.rodata`; `coff_dropped` (`src/link/link_coff.c:62-68`) drops every
  `.debug*` input; Mach-O debug sections are skipped unconditionally
  (`src/link/link_macho.c:72-76`, `:222-224`). Output order is hard-coded: ELF `k_order[]`
  (`src/link/link_elf_out.c:42-45`) has no `.eh_frame` slot, PE `fixed[]`
  (`src/link/link_pe.c:12-13`) has no `.pdata`/`.xdata` slot (they fall into the tail loop).

This ADR decides the `.cfi_*` subset and its object encoding, the `.eh_frame` merge rules, the
widened `-g` format set, the diagnostics, and the deferrals (PE CFI to UNWIND_INFO, Mach-O `-g`).

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-465` (`Draft`) on 2026-12-29
with no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and
`TC-465` confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2 (new assembler directives, a widened public CLI contract, one new diagnostic
code, new output-file contracts). Slice A and Slice B are independently implementable and
testable; a reviewer may split this ADR after acceptance.

### D1 — Two slices under one ADR

- **Slice A — CFI unwind**: `.cfi_*` directives in the NASM dialect, emitted as ELF `.eh_frame`
  in object files, merged by the linker into the ELF output image.
- **Slice B — `-g` widening**: the linker's `-g` gains ELF32 (static) and PE (CodeView).

Slice A lands first: it introduces a new object-section contract that Slice B's PE debug work
does not depend on, and it is the slice that the plan's headline (`.cfi_*`) names.

### D2 — Accepted `.cfi_*` subset (NASM dialect only)

The following directives are accepted, with GAS-compatible spelling and semantics:

```
.cfi_startproc            .cfi_endproc
.cfi_def_cfa <reg>, <off> .cfi_def_cfa_register <reg>   .cfi_def_cfa_offset <off>
.cfi_offset <reg>, <off>  .cfi_register <reg>, <reg>     .cfi_restore <reg>
.cfi_remember_state       .cfi_restore_state
```

Semantics follow the DWARF Call Frame Information (DWARF 4 §7.4) restricted to the register-table
model: `.cfi_offset` records a saved-register rule at the CFA offset, `.cfi_register` records a
register saved in another register, `.cfi_restore` returns a register to its caller-saved rule,
`.cfi_remember_state`/`.cfi_restore_state` push and pop the rule set, and the three
`.cfi_def_cfa*` forms define the canonical frame address.

Out of scope for this batch, reported as an error when used: `.cfi_personality`, `.cfi_lsda`,
`.cfi_escape`, `.cfi_sections`, `.cfi_signal_frame`, `.cfi_negate_ra_state`,
`.cfi_adjust_cfa_offset`. The directives are recognised **only** in the NASM dialect; the
`tatum` and MASM dialects keep their current behaviour (`AS121`).

### D3 — Object encoding: ELF `.eh_frame`

- `.cfi_startproc` opens a frame; the assembler allocates an alloc PROGBITS section named
  `.eh_frame` in the object (`sec_ensure` / `lang_obj_add_section` accept arbitrary names, so
  no writer change is needed for section creation itself).
- Each opened frame produces one CIE (version 1, augmentation `""`, code alignment 1, data
  alignment -8 on x86-64 / -4 on x86, return-address register 16, initial instruction
  `DW_CFA_def_cfa` with the frame pointer and the frame size) followed by one FDE
  (`initial_location`, `address_range` = the frame's code size, `augmentation` length 0).
- Encodings: CIE pointer `DW_EH_PE_pcrel | DW_EH_PE_sdata4` (`0x1b`); FDE `initial_location`
  and `address_range` as `DW_EH_PE_absptr` (`0x00`).
- Relocations: the CIE pointer uses `R_X86_64_PC32`; `initial_location` uses `R_X86_64_64`
  against the frame's entry symbol. Section-relative addends follow the existing ELF PC32
  convention (`field - 4`).
- `.cfi_endproc` closes the frame; directives outside a frame, or a frame left open at end of
  input, are errors.

### D4 — Linker: merge `.eh_frame`

- The ELF reader keeps an input section named `.eh_frame` as its own output section instead of
  folding it into `.rodata` (an explicit exception next to the existing `.tatum.*` handling in
  `elf_canon` / `link_sec_keep_name`).
- The merge concatenates the inputs' `.eh_frame` content in input order and dedupes CIEs that
  are byte-identical (same version, augmentation, alignment and initial instructions); the
  surviving CIE is placed first and every FDE's CIE pointer is rewritten to point at it.
- The output `.eh_frame` is alloc and read-only, and gets an explicit slot in the ELF output
  section order (`k_order[]`) so that it lands in the RX group after `.rodata`. `.eh_frame_hdr`
  is not emitted in this batch.

### D5 — PE unwind is unchanged in this batch

- PE keeps the MASM `PROC FRAME` path as its only unwind producer; `.pdata` / `.xdata` and the
  exception directory behave exactly as today (`TC-372`, `TC-380`).
- Mapping `.cfi_*` onto Win64 `UNWIND_INFO` / `RUNTIME_FUNCTION` is **not** part of Batch 3C: the
  CFI and UNWIND_INFO opcode models do not correspond one-to-one, and the PE consumer contract
  already works. The plan's phrase "PE exception-directory emission for Win64 `.pdata`/`.xdata`"
  is therefore treated as already satisfied; only the CFI-to-UNWIND_INFO mapping is deferred.

### D6 — `-g` widening: ELF32 (static)

- The linker accepts `-g` for static ELF32 output and emits `.symtab` / `.strtab` plus the
  merged `.debug_*` sections with the same rules as ELF64, using ELF32 symbol encodings and
  `R_X86_64_32` for absolute debug addresses.
- The ELF64-only symbol sink is generalised to cover both word sizes.

### D7 — `-g` widening: PE (CodeView)

- With `-g`, the COFF reader keeps `.debug$S` and `.debug$T` inputs (today `coff_dropped`
  discards every `.debug*`); other `.debug*` names stay dropped.
- The two subsections are merged in input order and their `SECREL` / `SECTION` relocations are
  applied against the final section addresses.
- The PE image receives `.debug$S` and `.debug$T` sections with
  `IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_LNK_INFO` characteristics,
  placed after `.idata`. No PDB is produced.

### D8 — Mach-O `-g` is deferred

- Mach-O stays rejected by `-g` (`LK009`). Reason: the Mach-O DWARF writer hard-wires
  section-relative addresses and emits no relocations (`src/dwarf.c:380-410`), so a linker-side
  passthrough would carry pre-link addresses; making Mach-O debug data relocatable is an
  assembler-side change and belongs in its own card. The Mach-O reader also drops debug sections
  unconditionally (`src/link/link_macho.c:222-224`), which that card would have to change too.

### D9 — Diagnostics and user-visible messages

- New `AS301`: `.cfi_* directives require ELF output` (error) — raised when a `.cfi_*`
  directive appears while the object format is not ELF32/ELF64.
- The `LK009` message for `-g` changes from "only valid for ELF output" to "only valid for ELF or
  PE output" (user-visible contract, INV-07; Golden and documentation must be updated together).
- No other new codes; `LK009` continues to reject Mach-O, OMF, binary output, dynamic links,
  `--target=kex` and `-T`/`--script` together with `-g`.

### D10 — Compatibility

- Without a `.cfi_*` directive and without `-g`, every PE / ELF / Mach-O / OMF / binary output
  stays byte-identical.
- `-g` only changes by removing rejections (ELF32, PE); no existing accepted invocation changes
  its output.
- The new `.eh_frame` section appears in an object only when `.cfi_*` is used, so existing
  object bytes are unaffected.

### D11 — Non-goals for this batch

Personality routines and LSDA; `.eh_frame_hdr`; `.debug_frame`; PE CFI-to-UNWIND_INFO mapping;
Mach-O `-g`; local-variable and type DIEs; DWARF 4/5 features beyond §7.4 CFI; incremental
linking; a PDB writer.

## 3. Alternatives and reasons for rejection

- **Full GNU `ld` CFI parity in one batch** (personality, LSDA, `.eh_frame_hdr`, signal frames):
  rejected — it would need the C++ personality ABI and exception-table machinery, which the project
  does not have; a partial but verifiable subset is more useful than an unverifiable whole.
- **Deriving `.eh_frame` at link time from DWARF instead of emitting it in the object**: rejected —
  the assembler is the only place that knows the register rules per instruction, and the object
  format is the contract other tools consume.
- **Emitting `.cfi_*` for PE as `.debug_frame`**: rejected — Win64 consumers read
  `UNWIND_INFO` from `.xdata`, not DWARF CFI; a `.debug_frame` in a PE image would be read by
  nobody.
- **Mapping `.cfi_*` to Win64 `UNWIND_INFO` now**: rejected — the two models do not correspond
  one-to-one (`UWOP_*` codes versus CFA rules), and the PE unwind path already works through MASM
  `PROC FRAME`; D5 keeps the batch honest.
- **Mach-O `-g` passthrough now**: rejected — the object writer emits no relocations for Mach-O
  DWARF, so the passthrough would carry stale addresses (D8).
- **Widening `-g` to dynamic ELF and PE DLLs**: rejected — dynamic images need `.dynsym`/
  `.rela.dyn` interaction that `ADR-0280` D4 covers separately; the debug passthrough stays
  static-only in this batch.
- **Adding `.cfi_*` to the `tatum` native dialect**: rejected — the dialect is a hygienic
  macro language with its own directive syntax (`#const`, `#struct`); a GAS-style dot-directive
  belongs to the NASM dialect (D2).

## 4. Consequences

- The assembler gains a real unwind capability for ELF, which is the prerequisite for exception
  handling on top of tatum.
- `.eh_frame` becomes a first-class output section, so the ELF reader, the section order table and
  the merge logic all change — a wider blast radius than a pure new-section addition.
- The linker's `-g` becomes useful for PE images, but the result is an image with embedded
  CodeView data rather than a PDB; tools that expect a PDB are still out of reach.
- Two new paths (CIE dedup, CodeView merge) are new binary-format code that has no upstream
  reference implementation in this repository, so the expected bytes must be derived by hand from
  the DWARF and PE/COFF specifications.
- The project keeps one unwind model per platform for now (DWARF CFI on ELF, MASM `PROC FRAME` on
  PE); a future unified model is possible but not required by this batch.

## 5. Review triggers

- A consumer requires `.eh_frame` with personality / LSDA (exception handling in C++ on ELF).
- A consumer requires DWARF `.debug_frame` (for instance, an unwinder that reads it instead of
  `.eh_frame`).
- A consumer requires PE unwind generated from `.cfi_*` rather than MASM `PROC FRAME`.
- A consumer requires Mach-O debug passthrough, or a PDB writer.
- The linker must support dynamic (non-static) `-g` images.
- `.eh_frame` merge proves insufficient for a real unwinder (for instance, merged CIEs must be
  referenced from `.eh_frame_hdr`).

## 6. Basis

- `AGENTS.md` §3 INV-01/INV-02/INV-05/INV-07/INV-08; `docs/charter.md` CLI contract.
- `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3C (`TC-465`, L2, new ADR).
- `docs/design-linker.md` §21 (ELF64 `-g` passthrough), §11-§12 (ELF layout), §4-§6 (PE layout).
- `ADR-0247` (ELF64 `.symtab`/DWARF passthrough), `ADR-0102` (debug info emission),
  `ADR-0219`-`ADR-0225` (PE SEH `.pdata`/`.xdata`), `ADR-0280` (Batch 3B CLI contract),
  `ADR-0279` (linker script / `--keep-section`).
- DWARF 4 §7.4 (Call Frame Information); DWARF 4 §10.5 (`.eh_frame`); PE/COFF specification
  (exception directory, `IMAGE_SCN_LNK_INFO`, `.debug$S`/`.debug$T`).
- Baseline commit `2e3bd7d4` (TC-464).
