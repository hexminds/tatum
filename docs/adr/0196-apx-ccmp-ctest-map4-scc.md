---
title: "APX conditional compare and conditional test `ccmp`/`ctest` (map4 SCC encoding)"
adr_id: ADR-0196
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0196 APX conditional compare and conditional test `ccmp`/`ctest` (map4 SCC encoding)

- **Status**: Accepted (2026-12-02 the user confirmed to implement this plan; the first draft was Proposed)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `tools/insns.dat`,
  `tools/gen_insn_tables.py`, `src/lang_insn_tables.h/.c` (regenerated),
  `src/lang_asm.c`, `src/lang_disasm.c`, `tests/`, `docs/`
- **Related**: ADR-0001 (data-driven), ADR-0002 (row-order semantics), ADR-0003
  (generated artefacts), ADR-0170/0172/0174/0175/0176 (APX map4, EGPR, NF, ND,
  immediates), ADR-0054 (disassembly criterion), `docs/design-insn-tables.md`

## 1. Background and problem

In the APX condition family, `ccmp<cc>` (conditional compare) and `ctest<cc>` (conditional test) are a
family that is not implemented yet. They pack both the 4-bit condition code (SCC) and the 4-bit default
flag value (DFV) into the EVEX prefix, with a byte layout different from ordinary APX map4 forms:

- XED `apx-evex-enc.txt:66-69`: `APX_CC_EVEX_BYTE3_ENC()`,
  byte3 = `0b000 d ssss`, where `d` is ND and `ssss` is SCC.
- XED `apx-evex-dec.txt:46-70`: `DFV_PARSER()` maps `VEXDEST3/210`
  directly to DFV (0..15, bit order OF,SF,ZF,CF); `EVAPX_SCC_DFV()`
  clears aaa/V4/NF/BCRC and then interprets byte3 as SCC.
- The `CCMPB` / `CTESTNZ` pattern strings of XED
  `apx-f-isa.xed.txt` are `MAP4`, `SCC2`/`SCC5`, `VL128`, `mode64`.
- NASM 3.02 `x86/insns.dat:963-970` likewise uses `evex.scc.dfv.l0.m4`.

> **Correction to an existing record**: item 5 of §3.1 in `docs/comparison/intelxed-crosscheck-2026-12.md`
> says "the CCMP/CTEST of map7 are not implemented". Both XED and NASM measure as **map4**;
> `apx-evex-maps.txt:20-21` merely lists the two spaces map4/map7 that APX uses, and map7 belongs
> to the MSR-immediate family. That item is corrected by this ADR, and map7 is not implemented on
> that basis.

`tools/insns.dat` currently has no `ccmp`/`ctest` at all, and the disassembler does not
know the SCC layout either; such input falls through to an unknown mnemonic or `db`.

## 2. Decision

**D1 — Scope.** This batch implements the
8/16/32/64-bit GPR forms of `ccmp<cc>` and `ctest<cc>`:

| Mnemonic | Form | Opcode | Notes |
| --- | --- | --- | --- |
| `ccmp` | `rm,reg` | `38 /r` (8-bit) / `39 /r` (16/32/64) | rm first, reg second |
| `ccmp` | `reg,rm` | `3A /r` (8-bit) / `3B /r` (16/32/64) | reg first, rm second |
| `ccmp` | `rm,sbyte` | `83 /7 ib,s` | 16/32/64 only |
| `ccmp` | `rm,imm` | `80 /7 ib` (8-bit) / `81 /7 iz` | `iz` is 16/32 bits for 16/32/64 |
| `ctest` | `rm,reg` | `84 /r` (8-bit) / `85 /r` (16/32/64) | rm first |
| `ctest` | `rm,imm` | `F6 /0 ib` (8-bit) / `F7 /0 iz` | — |

All are EVEX map4, `VL128` (LL=00), 64-bit mode, with the `apx` capability. Out of scope for
this batch: `cfcmovcc`, APX `cmovcc`, APX `setcc`, NASM's `ctest` `/1` immediate alias (XED
has no such form and NASM also picks `/0` by default), and the map7 MSR-immediate family.

**D2 — Surface syntax.**

- The mnemonic is `ccmp`/`ctest` plus an SCC condition suffix. Allowed suffixes
  (the scc table of NASM `x86/insns.pl`): `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g`
  and the aliases `b,nae,ae,nb,e,ne,be,nbe,nge,ge,le,nle`; bare
  `ccmp`/`ctest` equal `f` (SCC=0xB). `p/np/pe/po` are not accepted.
- The first operand is the DFV (default flag value), with two equivalent spellings:
1. `{dfv=<flags>}`: `<flags>` is any subset of `cf,zf,sf,of`, may be empty,
in any order, with duplicates OR-ed together; `{dfv=}` means 0. A comma
after the brace may be written or omitted (NASM accepts both, measured).
2. a constant expression `0..15`, which **must** be followed by a comma. It denotes
the same 4-bit value (bit order OF,SF,ZF,CF) and is equivalent to `{dfv=...}`.
- The DFV is an **encoding field**, not a machine operand: after parsing it is taken
  out of the operand list and written into EVEX.vvvv (P1 bits 6:3, the value itself,
  not complemented). Data rows and form matching still work on 2 machine operands.
- `{evex}` is allowed; `{nf}`, `{k}`, `{z}`, `{1toN}`, `{rn-sae}`
  and the like are all rejected (SCC occupies those bits).
- `{dfv=...}` is only allowed in the first-operand position of `ccmp`/`ctest`;
  unknown flags (including `pf`, which NASM mis-maps to CF) are an error.

**D3 — Data and form model.**

- `tools/insns.dat` writes 23 form rows under the **base mnemonics**
  `ccmp`/`ctest` (15 for CCMP, 8 for CTEST) with a new encoding
  flag `SCC`: `EVEX.SCC.LIG.NM.NOOPT.<pp>.M4:<opc>/<rm>...`.
- `SCC` may only be used with map4; it is mutually exclusive with `NFOK` and with the NDS/NDD
  roles (XED dies outright on `$scc && $nf`). The generator gains `InsnForm.scc` (0/1).
- Three fixed-width type words are added, `gprm16/gprm32/gprm64` (register or memory,
  "shared width"), so that the `rm,reg` direction accepts both a register rm and a
  memory rm with an omitted width prefix. The 8-bit case reuses the existing `gprm8`.
- Condition suffixes do not enter the data rows; in `lang_asm.c` the mnemonic alias table
  maps them to "base mnemonic + SCC value". Reason: 16 conditions × 23 rows would blow
  the data table up to 368 rows (644 with aliases), while a condition suffix is just
  spelling; the encoding is still decided by the row's map/opcode/pp/ext, consistent with
  ADR-0001. The existing alias mechanism of `jcc`/`cmp<token>` follows the same line.
- The DFV is carried by the statement-level attributes `Asm.enc_dfv` /
  `enc_dfv_set`, without adding an `InsnForm` operand kind. The reasoning is in §3.

**D4 — Encoder.**

- `emit_evex_modrm()` gains `scc` (-1 meaning an ordinary EVEX) and `dfv` parameters;
  when `scc >= 0` only the three prefix bytes are replaced:
  - P1 = `W | 0x04 | (dfv << 3) | pp`
  - P2 = `scc & 0x0F` (bits 7..4 all 0, ND=0)
  - P0 is still computed from the operands by the map4 R/X/B/R4/B4 rules.
- The opcode, ModRM/SIB/disp and trailing immediate keep reusing the existing path; SCC
  forms take no part in the mask, zero-merging, broadcast, rounding, NF or LL logic.
- `enc_insn_db()` lets only mnemonics with an SCC suffix match `f->scc` forms; an ordinary
  mnemonic carrying `{dfv=...}`, or `ccmp`/`ctest` missing its DFV, reports a new diagnostic each.
- Diagnostic text uses the alias as written (`Asm.enc_mn`), not the base mnemonic.

**D5 — Disassembler.**

- `parse_evex()` additionally records `dfv = (p1 >> 3) &
  0xF`, `scc = p2 & 0xF` and `scc_ok = (p2 & 0xF0) == 0`.
- `render_kind6()` handles `f->scc` first: it requires `scc_ok`,
  ignores the usual vvvv/aaa/z/b/LL checks, and outputs `ccmp`/`ctest` +
  canonical suffix + `{dfv=...}` + 2 operands + the trailing immediate.
- The canonical suffix table follows the 16 SCC values:
  `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g` (SCC=0xA → `t`, 0xB → `f`).
  The DFV is emitted in `cf,zf,sf,of` order, and 0 is emitted as `{dfv=}`.
- The `/1` immediate byte of `ctest` is not recognised (it stays `db`): reassembly picks `/0`
  and cannot round-trip; this is registered as a known boundary in `design-disassembler.md`.

**D6 — Documentation correction.** Correct item 5 of §3.1 in
`intelxed-crosscheck-2026-12.md`: CCMP/CTEST are map4, not map7; map7 remains
an unimplemented gap. The rest of the documentation sync is in TC-259.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Expand the data rows per condition (15/8 rows each) | A 16× blow-up, while conditions are only mnemonic spelling; `jcc`/`cmp` already prove that an alias table can keep the encoding data-driven. |
| Implement map7 per the old crosscheck record | XED/NASM both measure as map4; map7 is the MSR-immediate family. Implementing the wrong mapping would emit bytes that are illegal on real hardware. |
| Treat `spec4` as an ordinary immediate operand and write 3-operand data rows | Needs a new operand kind for "a 4-bit immediate that emits no trailing byte" and disrupts the ModRM role model of `/r`, `/s`, `/N`; the gain is only one less extraction layer. |
| Omit the DFV and default it to 0 | NASM explicitly requires the first operand; default-flag semantics should not be implicit. |
| Accept only memory `m*` or only register `r*` | `ccmp reg,reg` goes through `38` in NASM (rm=first operand), so only a row whose "rm may be a register" can be byte-identical; splitting into `m*` + `r*` rows adds ambiguity and row-order dependence. |
| Hand-write a ccmp/ctest encoder | Violates INV-03/ADR-0001; 28 mnemonics × 23 shapes hard-coded in C is unmaintainable. |
| Support `{dfv=pf}` to follow NASM | NASM mis-maps `pf` to CF; APX's DFV has only OF/SF/ZF/CF, so copying the mistake would produce wrong flag semantics. |
| Implement `ctest` `/1` | XED does not define it and NASM picks `/0` by default; after decoding it cannot be reassembled back to `/1`, breaking the round-trip criterion. |
| Do `cfcmovcc`/APX `cmovcc`/APX `setcc` in this batch | Different encoding families (cmov uses the nd/nf bits, setcc uses F2 map4); one change would be too large, and separate batches make byte differences easier to locate on review. |

## 4. Consequences

**Positive**

- The APX condition family goes from "completely unimplemented" to assemblable, disassemblable and round-trippable;
- The SCC/DFV layout is expressed by data rows plus one prefix branch, introducing no new encoding kind;
- The disassembler can turn `ccmp`/`ctest` bytes back into reassemblable text;
- The map7 misrecord in the crosscheck is corrected, so the later MSR-immediate family will not be misled by it.

**Negative / cost**

- The generated tables gain an `scc` field and three type words, so every generated artefact must be regenerated;
- Three new diagnostic codes and some disassembly text are added;
- The data table grows by 23 rows, but that is the minimum viable amount;
- `{dfv=...}` is new surface syntax that must be spelled
  out in `syntax-v0.1.md` and `design-insn-tables.md`;
- `ctest` `/1` remains a disassembly blind spot, registered as a known boundary.

## 5. Review triggers

- The APX spec or XED/NASM update the map and the SCC/DFV layout of CCMP/CTEST;
- `cfcmovcc`, APX `cmovcc`/`setcc` or `ctest` `/1` need support;
- The syntax acceptance surface of `{dfv=...}` changes (for example allowing symbol or macro expressions);
- The disassembly round-trip criterion changes;
- The `gprm16/32/64` type words or the APX map4 prefix rules change.

## 6. Grounds

- XED: `apx-evex-enc.txt:53-69`, `apx-evex-dec.txt:46-70`,
  and the `CCMPB`/`CTESTNZ` of `apx-f-isa.xed.txt` (`MAP4`).
- NASM 3.02: `x86/insns.dat:963-970`, the scc table of `x86/insns.pl`,
  the `instrux_CCMP*`/`instrux_CTEST*` of `x86/insnsa.c`,
  and the expected bytes of `travis/test/apx-ccmpscc.asm`.
- Measured (2026-12-02, temporary directory, not committed):
  - `ccmpnz {dfv=} rax, rbx` → `62 F4 84 05 39 D8`
  - `ccmpnz {dfv=cf} rax, rbx` → `62 F4 8C 05 39 D8`
  - `ccmpnz {dfv=of,sf,cf,zf} rax, rbx` → `62 F4 FC 05 39 D8`
  - `ccmpb {dfv=} byte [rbx], al` → `62 F4 04 02 38 03`
  - `ccmpg {dfv=} word [rbx], 0x1234` → `62 F4 05 0F 81 3B 34 12`
  - `ccmpg {dfv=} dword [rbx], 0x7f` → `62 F4 04 0F 83 3B 7F`
  - `ctestnz {dfv=cf} [rbx], al` → `62 F4 0C 05 84 03`
  - `ctestz {dfv=} rax, 0x1234` → `62 F4 84 04 F7 C0 34 12 00 00`
  - `ccmpg {dfv=} r16, r31` → `62 6C 84 0F 39 F8`
- Counterexamples: NASM rejects `ccmpnz rax, rbx` (missing spec4) and
  `ctest rax, rbx` (missing spec4); `ccmpp` is not a legal SCC suffix.
