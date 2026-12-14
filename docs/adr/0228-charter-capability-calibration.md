---
title: Calibrating the charter capability table and fixing the disassembler non-goal (L3)
adr_id: ADR-0228
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0228 Calibrating the charter capability table and fixing the disassembler non-goal (L3)

- **Status**: Accepted (2026-12-11, the user chose to "calibrate the charter capability table" and explicitly approved
  proceeding under this ADR).
- **Impact**: changes only `docs/charter.md` §2's capability table and §3 item 3;
  the project positioning is unchanged, no non-goal is added or removed, and no code, artifact or test changes.
- **Prerequisites**: ADR-0053 (the disassembler shares `insns.dat` with the assembler), ADR-0219 to
  ADR-0227 (linking and archiving scope).

## 1. Background

`docs/charter.md` §2's capability table froze at an early snapshot and no longer matches what was implemented:

- "853 mnemonics / 1462 forms": `tools/insns.dat` now measures 4240 forms /
  1870 mnemonics (see `development-status.md`).
- "PE32+ executable linking | in progress": PE32+/PE32, ELF64/ELF32, Mach-O
  64/32, 16-bit OMF → MZ/COM and 32-bit OMF → PE32 all shipped.
- The table omits `tatum-ar`, the disassembler, the execution engine and the interactive front end, yet all are
  authorised and delivered capabilities (ADR-0052/0053/0112/0226/0227).
- §3 item 3 says "no disassembler", directly contradicting ADR-0053 (disassembly sharing
  `insns.dat`) and `--disasm`/`tatum-dbg`'s `U`, violating INV-01.

## 2. Decision

### D1 Running numbers leave the charter

§2's table records only capability areas, current status and authoritative documents; mnemonic counts, form counts, code counts and test counts
are maintained in `development-status.md` alone (AGENTS §6). The charter is a stable
document, the numbers change every batch, and writing them down must drift.

### D2 §2's capability table is rewritten to match reality

Existing capability areas are kept and delivered capabilities are added:

- The preprocessor language, lexer, instruction-table-driven encoding and the AVX-512/APX gating (status
  becomes "implemented", pointing at `syntax-v0.1.md` and `design-insn-tables.md`).
- Object-file output: ELF64/ELF32, COFF (win64/win32), Mach-O 64/32,
  16/32-bit OMF (`design-object-files.md`, ADR-0224).
- Linking: PE32+/PE32, ELF64/ELF32 (static and glibc dynamic), Mach-O 64/32
  (static and libSystem dynamic), 16-bit OMF → MZ/`.COM`, 32-bit OMF → PE32,
  plus on-demand Microsoft Library pulling (`design-linker.md`, ADR-0219 to
  ADR-0225).
- Archiving: `tatum-ar`'s create/merge/delete/list/extract (ADR-0226/0227).
- Disassembly: `--disasm` and `tatum-dbg`'s `U`, sharing `insns.dat` with the assembler
  (ADR-0053/0058).
- Execution engine: interpreted execution of the offline finite subset (ADR-0112).
- The interactive front end `tatum-dbg` and the unified configuration system (ADR-0052, `keywords.md` §7).

### D3 §3 item 3 aligns with ADR-0053

"No disassembler" becomes: **no standalone general-purpose disassembler product**; disassembly capability
is limited to table inversion over the shared `insns.dat`, `--disasm` output and `tatum-dbg`'s `U`
dump, scoped by ADR-0053/0058. This keeps the non-goal boundary while removing the contradiction with
the implementation and the ADRs.

### D4 The other non-goals are unchanged

§3 items 1, 2 and 4–7 (no NASM compatibility layer, no loader, no JIT, no
IDE, no third-party runtime, and no partial-historical or vendor instruction families) are kept verbatim.

### D5 Verification

A documentation-only change, following the "docs only" row of `testing.md` §1.1: run `check_docs.py`,
`doc_version.py --check` and the related document-consistency checks, without rebuilding or rerunning ctest.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Add only the `tatum-ar` row | The table's "853/1462" and "PE32+ in progress" are still wrong, so the next round would have to change it again |
| Keep the exact numbers and refresh them | They drift with every instruction batch and violate AGENTS §6's "running numbers live in status only" |
| Delete §3 item 3 | Loses the "no standalone general-purpose disassembler product" boundary and detaches from ADR-0053's limited scope |
| Change only §2 and leave §3 alone | The charter would keep contradicting ADR-0053, violating INV-01 |
| Rewrite the whole table as a marketing capability list | The charter is a scope contract, not a product pitch; calibrate facts only, keep the positioning |

## 4. Consequences and review

- **Positive**: the charter agrees with the implementation and the ADRs (INV-01); running numbers return to a single
  source in status; new readers no longer meet stale conclusions such as "PE32+ in progress".
- **Negative**: the charter no longer gives a glanceable size figure and requires following the link to status; this is
  the trade-off AGENTS §6 already chose.
- **Review triggers**: adding or revoking a capability area, changing a non-goal, or needing running numbers back in
  the charter calls for reopening this ADR.
