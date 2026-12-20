---
title: Development Roadmap
doc_id: PLAN-ROADMAP
version: 0.198
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
source_of_truth: true
---

# Development Roadmap

> This file is the **sole source for phase and task-group arrangements**. The risk register is in
> [`risks.md`](./risks.md); the current snapshot is in [`../development-status.md`](../development-status.md);
> the full chronicle is in [`../development-log.md`](../development-log.md).
>
> This file does not copy runtime numbers (case counts and form counts drift) and keeps no
> implementation record.

Convention: a task group is an independent session unit; batches inside a group proceed in order and
each batch ends with its own commit. This file is a work arrangement, not a language specification —
language behavior is governed by design documents such as `../syntax-v0.1.md`.

## 1. Phase Overview

| Phase | Content | Status |
| --- | --- | --- |
| P1 | `%` macro preprocessor: lexing/expressions/macro system/conditionals/include/context stack/string instructions, diagnostics and expansion backtrace, CLI and atomic output | Stable |
| P2 | Configuration management: JSONC config, `--show-config`, comment rules, whitespace modes, limit keys | Stable |
| P3 | New-language front end: lexer/parser/executor/statement IR | Stable |
| P4 | New-language assembler: flat binary, symbol table, two-pass layout with branch relaxation, `org`/`section`/`cpu` | Stable |
| P5 | Instruction encoding, family by family: x86-64 integers, SSE/x87, SSE2, integer extensions, string/system instructions, CPU capability tables | Stable |
| P6 | Unified instruction form database: `insns.dat` → `lang_insn_tables.h`, seven encoding specifications, type-word-driven tables, group macros, short immediates | Stable |
| P7 | AVX-512 (EVEX) in four batches: encoding, `{k}{z}`, disp8×N, broadcast, rounding/SAE, mask destinations, conversions | Stable |
| P8 | Instruction-set coverage expansion and instruction-table infrastructure close-out | Stable |
| P9 | Object file output | Complete (`-f elf64` / `-f win64` / `-f macho64` and symbol `type` all landed) |
| P10 | 32-bit object file output | Complete (`-f elf32` / `-f win32` / `-f macho32`, each format forcing the matching bit width) |
| P23 | `matum` full-chain self-hosting support (M1–M4): end-to-end verification, SDK-free DLL/.def imports, COFF64/PE32+ & SEH hardening, regression matrix | Complete (`TC-369`, `TC-371`, `TC-372`, `TC-373`) |
| P24 | `matum` advanced self-hosting & multi-module support (M5–M8): COFF `.lib` archives/imports, COMDAT & large-frame SEH, cross-platform ELF64/Mach-O 64, `rom8086` | Windows complete (`TC-374`, `TC-376`, `TC-377`; M7 deferred) |
| P25 | `matum` self-hosting hardening & MASM/Win64 gap closure (M1–M3): downstream regression + site deploy, MASM x64 system/kernel instruction & directive audit, multi-module `.lib`/SEH stress coverage | Complete (`TC-379`, `TC-380`, `TC-381`) |
| P26 | Bare-metal ELF kernel linking (M1–M2): overflow-safe base/LMA checks, `--lma-base` VMA/LMA split, light linker script (outlook) | M1 complete (`TC-382`); M2 not started |
| P27 | Modern `lang` frontend completion (M1a–M5): `#include` + `-M`, `#import` + `::` namespaces, `LangIrStmt` macro expansion chains, `reg`/`mem`/`imm` operand categories, optional `#ident`, and single-definition tables + in-memory pipeline | M1a–M3, M5 complete (`TC-384`, `TC-385` / `ADR-0241`; `TC-386` / `ADR-0242`; `TC-387` / `ADR-0243`; `TC-388`); M4 closed by `ADR-0244` (not included) |
| P28 | OS kernel & Ring-3 Shell toolchain enablement (M1–M5, details in [`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md)): `sysretq`/64-bit context insns, linker boundary symbols, `--oformat=binary` & light section order, ELF64 `.symtab`/DWARF passthrough, ELF64 `.a` archives | M1–M5 complete (`TC-390`, `TC-391`, `TC-392`, `TC-393`, `TC-394` / `ADR-0248`) |
| P29 | Joint OS kernel & Ring-3 Shell delivery — tatum-side support & coordination (M1–M3, details in [`p29-os-kernel-shell-support.md`](./p29-os-kernel-shell-support.md)): cross-repo capability reconciliation & completion receipts, downstream-consumption regression guard, toolchain-gap intake protocol | M1–M3 complete (`TC-395`, `TC-396`, `TC-397`) |

## 2. Completed Phase (P8)

> P8 was closed on 2026-11-19 by TC-049 (3DNow! was an unplanned coverage fill). This chapter keeps the
> original plan and scope boundaries for traceability; **the only phase currently in progress is P17**
> (interactive debugger experience, see the first item of §12), and the remaining candidates live in the
> §12 outlook, each needing its own design document and ADR before it starts.

### 2.1 Goals

On the EVEX/VEX encoding capability already in place, widen instruction coverage: complete the main
AVX-512 instruction families (the full F set, BW/DQ/CD, VL forms), fill the VEX-era gaps (FMA3, F16C,
AES-NI, BMI2, SSE4a), finish two new encoding capabilities (mask-register instructions, VSIB addressing
for gather/scatter), and clear the instruction-table documentation debt.

> **Coverage-axis addendum (2026-12-03)**: D1–D6's "VEX-era gaps" listed only six new families
> (FMA3/F16C/AES-NI/BMI2/SSE4a/MMX) and **did not include the VEX forms of already-supported SSE
> instructions** (such as `vblendps`, `vpextrb`, `vpmovmskb`). That is a separate encoding axis, taken up
> by the census batches TC-273…TC-279; finishing group D does not mean complete VEX encoding coverage.

### 2.2 Scope Boundaries

In scope: task groups A (documentation consistency), B (AVX-512 data batches), C (new encoding
capabilities), D (VEX-era gaps), E (hand-written encoder migration assessment), F (performance
improvements, optional).

Out of scope (to prevent scope creep, see the §5 outlook): other object-file formats (COFF/Mach-O) and
relocations, 16/32-bit output, the disassembler, new language syntax features, and 3DNow! (MMX landed on
2026-11-17 per D6's "cheap to implement" conclusion).

### 2.3 Task Group Overview

| Group | Content | Depends on | Nature |
| --- | --- | --- | --- |
| A | Documentation consistency close-out, D9, temporary-file cleanup | None | Documentation |
| B1 | AVX-512F completion | A | Mostly data (partly depends on C2) |
| B2 | AVX-512BW/DQ | C1, C2 | Mostly data |
| B3 | AVX-512VL forms and gating | B1/B2 | Data + gating |
| B4 | AVX-512ER/PF and rounding/SAE permissions (done) | C3 | Data + validation |
| B5 | EVEX forms of VEX-only mnemonics (all seven slices done: moves/broadcast, packed integers, shuffles/unpack, vpmovsx/zx, scalar compares, scalar conversions, k-destination compares) | B3 | Data |
| C1 | Mask-register instructions (kand/kmov and friends) | None | Layer ② |
| C2 | New tuples (QV/T1S/EW) and memory-destination type words | None | Layer ② |
| C3 | gather/scatter (VSIB) | None | Layer ③ |
| D1–D6 | FMA3/F16C/AES-NI/BMI2/SSE4a/MMX (all six slices done) | A | Mostly data (D3–D6 each carry one assessment point) |
| E | Hand-written encoder migration assessment (done: none of the three categories migrates) | None | Assessment |
| G1–G6 | 16-bit mode and 8086 (G1/G2/G3/G4/G5/G6 all done) | ADR-0009 (G2), ADR-0010 (G5), ADR-0012 (G3/G6), ADR-0024 (G4) | Layers ①/②/③ + syntax extensions |
| H1 | Listing output (done) | None | Toolchain output |
| F | Performance improvements (done: F1 binary search landed, F2 measured and not done) | None | Refactoring |

Execution order: A → (B1 in parallel with C1/C2) → B2/B3 → C3 → B4 → D1–D6 → E → G1 → (G5 → G2 → G3 →
G6 as needed) → F. D1 on 2026-11-16, D2/D3/D4/D5/D6 on 2026-11-17, closing group D; E finished its
assessment on 2026-11-18 (conclusion: none of the three categories migrates for now); G1 (16-bit mode
foundation and basic 8086 instructions) finished on 2026-11-18; H1 (listing output) finished on
2026-11-18. G5 (8086 encoding correctness, ADR-0010) finished on 2026-11-18: TC-004 (`D0`/`D1`), TC-003
(`i80186` gating), and TC-005 (missing mnemonics) all landed; G2 (segment-override prefixes and far
pointers, ADR-0009 / TC-002) finished the same day; G3 (8086 short encodings and aliases, ADR-0012 /
TC-009) finished the same day — the full IBM 5150 BIOS port thereby dropped from 8364 bytes to 8123
bytes and produced an 8 KB ROM in one pass; G6 (`0F` map gating and long conditional branch expansion,
ADR-0012 D2/D3 / TC-010) finished the same day, zeroing the `len` and `nasm_err` gap classes in the 8086
cross-check matrix; the same day's TC-016 (`moffs` accepting symbol offsets, ADR-0016) and TC-017
(`fs`/`gs` segment registers and register-level CPU tiers, ADR-0017) cleared the `fs`/`gs` and `moffs`
symbol-relocation items from ADR-0012 §4's "known not covered" list; TC-018 (ADR-0018) corrected the
`8C` operand width under `bits 64` (the deferred 32/64-bit supplementary forms landed via **TC-067** on
2026-11-20: `mov eax, es`=`8C C0`, `mov rax, es`=`48 8C C0`, `mov es, rax`=`8E C0`), and TC-019
(ADR-0019) added `enter`'s double-immediate form (`C8 iw ib`); TC-024 (ADR-0024) landed the `bits 32`
mode foundation (G4's S5a), and TC-025 (ADR-0024 §8) filled S5b's three corners (the 32-bit `moffs`
offset, far pointer `seg:off32`, and m16:32/m16:64 for `jmp`/`call far
[mem]`), zeroing the `bits 32` item on that list; TC-026
(ADR-0025) finished "short forms and immediate-width selection" as well (13 data rows dropping `B16`,
`ibs` switching to a sign-extension criterion, `push imm`'s `68` merged into `iz`), and ADR-0020 §7's
rolled-back `push imm32` landed with it. TC-027 (ADR-0026) added the last three members of the 80286
system instruction family (`lar`/`lsl`/`arpl`, with the new type word `rm16s`) and fixed `invlpg`'s
80386 gating (BUG-022) — **all 16 members of the 286 family assemble**, 13 of which are still handled by
the hand-written encoder (migration is a separate task). TC-028 (ADR-0027) added symbol evaluation for
far pointers (the offset side takes a symbol and evaluates to an absolute address, the segment side still
requires a constant) — ADR-0009 §2(5)'s "symbol" item landed and the "relocation" item was voided
(`elf64` is always `bits 64`, long mode has no `ptr16:16`/`ptr16:32`, and there is no field to relocate).
**There are no known gaps left on the instruction-set or language side.** TC-029 (ADR-0028) added a
symbol table and cross-reference appendix to the `-l` listing, leaving only statistics and "from macro"
annotations as the optional follow-ups to H1. TC-030 (ADR-0029) closed group F: first a reproducible
baseline (`tools/bench/bench_assemble.py`), then on that basis `reg_lookup` changed from a linear scan to
a generation-time sorted index plus binary search (median −23.7% on a 200k-line synthetic Release load),
and the measurements decided F2 is **not done** (form matching scans only 4.67 forms per statement).
TC-031 (ADR-0030) then cleared three small carried-over problems: `xchg r64`'s short form (3 → 2 bytes),
the explicit width words for `les`/`lds`, and the listing's `seg:off` layout; the other two equivalent
encodings (`xchg` directions, `rep` bit order) are explicitly not done. TC-032 (ADR-0031) was a batch of
**correctness** fills from cross-checking NASM 3.02 (outside the original plan, inserted by the user):
`mov rax, imm64`, the 32-bit immediate round-trip criterion for 64-bit operands (including a width
definition fix for `imm8_ext_fits`), the 64-bit accumulator short form,
`movsxd`/`pushfq`/`popfq`/`st0`–`st7` aliases, long-mode `fs:`/`gs:` segment overrides, multi-byte
character constants and strings of every width, ELF64 section alignment, and a false `%assign` warning.
TC-033 (ADR-0032) then added the two "same meaning, shorter" classes: the zero-extended short form of
`mov reg64, imm32` (`B8+r id`, 5/6 bytes) and address compression for base-less `[reg*s]` (4 bytes
saved), aligning encoded lengths with NASM 3.02; a general "pick the shortest of multiple matches" layer
is explicitly not done. TC-034 (ADR-0033) started the third tier (architecture and performance): dynamic
growth of symbol-table bucket counts, and sorting plus binary search for `global` application and
relocation indices (three large inputs −36% to −47%, zero artifact change). TC-035 (ADR-0034) removed
the last pure name-lookup path in that batch — xref deduplication for `--list` (100k references 10.658s →
0.212s, listing artifacts byte-identical) — and promoted that round's analysis draft into the controlled
report [`../comparison/nasm-gap-analysis-2026-11.md`](../comparison/nasm-gap-analysis-2026-11.md),
establishing the registration rule that "comparison/differential documents always go into
`comparison/`". TC-036 (ADR-0035) removed that batch's last local path — `#const` scope lookup switched
to a hybrid strategy (open-addressing index above 16 entries, macro frames staying linear) — cutting 16k
constants from 0.713s to 0.042s with zero parse-result change. TC-037 (ADR-0036) removed the
highest-yield item: when relaxation converges, the `Asm` is used directly as the first-pass result
instead of being destroyed and recomputed (200k lines without branches 0.498s → 0.382s, with branches
0.470s → 0.361s, −23%), and the reuse precondition was written into the new
[`../design-assembler-passes.md`](../design-assembler-passes.md). The third tier has only "token
residency + arena" left (memory 597MB → 120–180MB, covering the lexer and IR layers), carded separately
per ADR-0033 D4. **Every in-plan P8 item is closed.** The pure-data batches (B1/B3/D1/D2/D5) are low
risk and high yield; C3 is the riskiest, done last and with a design note first (see `risks.md` RISK-04).

## 3. Task Group A: Documentation and Data Consistency Close-out (Complete)

- **A1**: complete the EVEX specification in the `insns.dat` header (NDS/NDD/W/L0-L2, `+ib`, the
  `.T4…TFV` tuples, decorators and encoding bits) and the AVX-512 type words; "six kinds" becomes
  "seven kinds".
- **A2**: implement D9, "the scope of changes a new instruction involves": ① pure data ② new type word
  ③ new encoding kind; the register table is independent of the three layers (only `regs.dat` changes).
- **A3**: fix stale wording in `syntax-v0.1.md` §9.7.
- **A4**: clean up leftover golden temporary files and check the driver scripts' failure-path cleanup.

All four are done; details are in the group A entries of `../development-log.md`.

## 4. Task Group B: AVX-512 Pure-Data Batches

**Common acceptance** (every B1–B4 batch): at least one positive case per new form (`test_lang_asm`),
with bytes cross-checked against both NASM and iced-x86; decorator combinations and disp8 boundaries at
all three widths (xmm/ymm/zmm) must be covered; negative cases cover wrong decorator positions, width
mismatches, `cpu` not enabled, and broadcast N mismatches; after finishing, sync `syntax-v0.1.md` §9.6
and the implementation record.

### B1 AVX-512F Completion (B1.1–B1.7 done)

Moves and broadcast, shifts and rotates, three-operand logic and shuffles (`vpternlog*`, `vperm*`),
compress/expand/truncating stores, arithmetic extensions (`vscalef*`, `vgetexp*`, `vgetmant*`,
`vrcp14*`, `vrsqrt14*`, `valign*`), AVX-512CD (`vplzcnt*`, `vpconflict*`), and mask↔vector moves
(`vpmovm2*`/`vpmov*2m`).

### B2 AVX-512BW/DQ (B2.1–B2.4 done)

BW: add/subtract with saturation, `vpavg*`, compares, `vpmin/max*`, `vpunpck*`, `vpack*`, `vpmaddubsw`,
`vpmulhrsw`, `vpshufb`, shifts (NDD and variable), `vmovdqu8/16` stores, and the BW mask↔vector variants.
DQ: `vpmullq`, 512-bit W1 bitwise logic, `vfpclass*` (imm8), W1 conversions, `vextractf64x2`/
`vinsertf64x2`, and `vrange*`.

### B2.5 Half-Width Conversions and `vfpclass` Broadcast (Complete)

**The form model changed**: broadcast count was promoted to a match condition (data rows
`BC2/BC4/BC8/BC16`, `InsnForm.bcst`). The cause is that narrowing conversions and `vfpclass` have the
same destination width spanning two LLs, and the L0 and L1 rows of `xmm,m64bcst` have identical operand
signatures, so row order could only hit one of them; `BC<N>` makes "N matches" part of matching while LL
is still declared explicitly per row.

Done:
- F-family narrowing: the EVEX forms of `vcvttpd2udq`/`vcvtpd2udq`/`vcvttpd2dq`/`vcvtpd2dq`/`vcvtpd2ps`
  at three widths plus memory and broadcast; along the way, fixing the VEX narrowing rows
  (`vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq`), which silently mis-encoded width-less memory as 256-bit
  (NASM uses 128-bit).
- DQ family: `vcvttps2qq`/`vcvtps2qq`/`vcvttps2uqq`/`vcvtps2uqq` (half-width source widened) and
  `vcvtqq2ps`/`vcvtuqq2ps` (narrowing), each at three widths plus memory and three broadcast tiers.
- F-family widening: `vcvtudq2pd`/`vcvtdq2pd` EVEX at three widths plus memory and broadcast.
- The `{1toN}` broadcast rows of `vfpclassps`/`vfpclasspd` (BC4/8/16 and BC2/4/8).

**Implementation point**: the broadcast count of a half-width conversion equals "source width ÷ element"
and does not match the vector width, so `enc_insn_db`'s derived check "N × element == 16<<LL" does not
hold for these rows; the count is instead determined at match time by the row's `BC<N>`, and the derived
check is skipped when `f->bcst` is non-zero.

### B3 AVX-512VL Gating (Complete)

- **Data**: xmm/ymm forms need no new rows — the `vzx` type word used by B1/B2 already matches
  xmm/ymm/zmm, with L decided by operand width. The planned item "add xmm/ymm forms" was in fact already
  delivered by B1/B2, so B3 was left with gating only.
- **Gating**: EVEX forms whose effective vector length is below 512 bits require `avx512vl`; scalar forms
  where LL is ignored (10 rows, marked with the new `.LIG.` flag) are exempt — they belong only to
  `avx512f`, and gating them uniformly would wrongly reject valid input.
- Row-order rule: for the same mnemonic the VEX form is declared first and EVEX after; without a
  decorator VEX matches, with a decorator only EVEX is allowed. Verification must cover both paths.

### B4 AVX-512ER/PF and Rounding/SAE (Complete)

ER: `vexp2ps/pd`, `vrcp28*`, `vrsqrt28*`. PF: `vgatherpf*`/`vscatterpf*`, which depend on C3.

**Outcome** (2026-11-15):

- **Permission classes**: `ER` (accepts only `{rn,rd,ru,rz}-sae`) and `SAE` (accepts only bare `{sae}`)
  are two different permissions, determined family by family by probing NASM before the data rows are
  marked; `vaddps/
  vdivps/vsqrtps/vscalefps/vcvtps2dq` are ER while `vmaxps/vminps/ vgetexpps/vcvttps2dq/vcvtps2pd` are
  SAE, and `vrangess/sd` accept neither.
- **Encoding constraints**: packed rounding exists only at 512 bits and requires a register source
  (EVEX.b is taken); `.LIG.` scalars are unrestricted. Data rows are marked only `ER`/`SAE`; rows are not
  split for narrow widths.
- **Syntax**: NASM's trailing standalone decorator form was added (`vaddss xmm1, xmm2, xmm3, {rn-sae}`) —
  NASM does not accept the form attached to a register; both positions normalize to the destination
  operand in the implementation. A decorator in the wrong position is now an error (BUG-008).
- **Data**: 27 rows (completing the EVEX rows for `vdivps/pd`, `vsqrtps/pd`, `vminps/pd`, `vmaxps/pd`
  and scalar min/max, plus the EVEX rows for `vcvtps2dq/vcvttps2dq`; 10 ER rows, 16 PF rows, 2
  `vrangess/sd` rows).
- **Verification**: 80 new cases; all 105 NASM 3.02 cross-checks agree; `test_lang_asm` 3966→4046,
  Debug/Release 215/215.

### B5 EVEX Forms of VEX-Only Mnemonics (all seven slices done)

Background: mnemonics that only have VEX data rows, such as `vmovaps`, report `requires an EVEX form`
when used with xmm16-31/ymm16-31. This batch filled them in stages by "asking NASM one at a time":

- **Done (2026-11-15)**: moves and broadcast slice, 28 rows — `vmovaps/apd/ups/upd`,
  `vmovddup/sldup/shdup`, `vmovss/sd`, `vmovd/q`, `vmovntps/pd/dq`, `vbroadcastss/sd`. Three measured
  conclusions are in `design-insn-tables.md` §5: moves have no EVEX broadcast, `vmovd/q`/`vmovnt*` accept
  no decorators, and `vmovq xmm,xmm`'s EVEX form is W1 (VEX is W0).
- **Done (2026-11-15)**: packed-integer slice, 24 rows — `vpabsb/w/d`, `vpmaddwd`, `vpmullw/hw/huw`,
  `vpsadbw`, `vpsubq`, `vpmuldq`, `vpmuludq`, `vpmulld`, `vpmaxsd/ud`, `vpminsd/ud`. Three measured
  conclusions: `vpsadbw`'s EVEX form has **no mask** (needs `NM`); the BW family has no broadcast and
  memory operands must be full width; qword broadcast goes W1 + T8 (disp8×8) while dword uses T4
  (disp8×4).
- **Done (2026-11-15)**: shuffle/unpack slice, 46 rows — `vpshufd/hw/lw`, `vpslldq/rldq`, `vpsrad`
  (imm8), `vpermilps/pd` (both imm8 and register-control forms), `vshufps/pd`,
  `vunpcklps/hps/lpd/hpd`, plus newly registered `vpsllvd`/`vpsrlvd`/`vpsravd` (dword variable shifts,
  VEX 128/256 + EVEX + broadcast). Four measured conclusions are in `design-insn-tables.md` §5:
  `vpslldq/rldq` have no mask; `vpshufhw/lw` have no broadcast while `vpshufd` does; "broadcast not
  permitted" may simply mean the operand count is wrong; immediate-shift forms do allow memory and
  broadcast.
- **Done (2026-11-15)**: `vpmovsx/zx` slice, 36 rows — `bw`/`bd`/`bq`/`wd`/`wq`/`dq`, each with an s and
  a z mnemonic at three widths. Three measured conclusions in `design-insn-tables.md` §5: the source is
  half width (bw/wd/dq take xmm/xmm/ymm respectively, bd/bq/wq take xmm/xmm/xmm respectively, and
  writing a full-width source is always rejected); **no broadcast**; the tuple is chosen by **source
  element width** (T8/T16/T32, T4/T8/T16, T2/T4/T8), and only `VPMOVSXBW`/`VPMOVZXBW` need `avx512bw`
  under the ISA.
- **Done (2026-11-15)**: scalar-compare slice, 4 rows — `vcomiss`/`vucomiss`/`vcomisd`/`vucomisd`. Four
  measured conclusions: results go to EFLAGS so there is **no mask**, but `{sae}` was added and these
  belong to the SAE family (`{rn-sae}` is rejected); `{sae}` requires a register source; scalar `.LIG.`
  exempts the xmm tier from `avx512vl`; memory width follows the mnemonic's element width. Along the way
  the `NM` flag semantics were narrowed from "accepts no decorators" to "accepts no mask or broadcast",
  since otherwise a "no mask but allows `{sae}`" combination had nowhere to be expressed.
- **Done (2026-11-16)**: scalar-conversion slice, 18 rows — `vcvtss2sd`, `vcvtsd2ss`,
  `vcvt{t,}ss2si`/`vcvt{t,}sd2si` (one each for r32/r64), `vcvtsi2ss`/`vcvtsi2sd` (two each for
  register and memory sources). Five measured conclusions: rounding permissions **differ row by row**
  (precision-preserving and pure-truncating forms take only `{sae}`, precision-losing ones take only
  `{rn,rd,ru,rz}-sae`, the criterion being "can this conversion step lose precision"); rounding/SAE
  requires a register source; a mask only holds on ss2sd/sd2ss destinations and the rest are marked `NM`;
  scalar `.LIG.` exempts `avx512vl`; memory width follows the **source** element width and the tuple is
  `T4`/`T8` by source width, independent of the W bit.
- **Done (2026-11-16)**: k-destination compare slice, 6 rows — `vcmpps`/`vcmppd` (two rows each: full
  vector + broadcast), `vcmpss`/`vcmpsd` (one row each, `LIG`). Six measured conclusions: they are
  distinguished from VEX forms by destination type (k vs xmm) and coexist unambiguously; `{k2}` is a
  merge mask so `{z}` is always rejected; the predicate is still `imm8` (bits 5-7 reserved but not
  validated); packed forms have broadcast (`T4`/`T8`) while scalar ones do not; `{sae}` holds only on
  512-bit packed and `LIG` scalars and requires a register source; NASM writes `{sae}` **before the
  imm8**, so the standalone decorator group was relaxed from "only the final position" to "after any
  operand". **B5 is now fully complete** with nothing left over.
- **Not to be added**: `vaddsubps/pd`, `vhadd/hsub`, `vphadd/phsub`, `vpsign*`, `vaddsub*` (no EVEX
  form); `vpand/vpor/vpxor/vpandn`, `vmovdqa/dqu` (renamed in EVEX to `vpandd/q`, `vmovdqa32/64`,
  `vmovdqu8/16/32/64`, registered separately); `vmaskmov*`/`vpmaskmov*`/`vmovmskps/pd`/`vptest`/
  `vtestps/pd` (EVEX replaced them with masked moves and k destinations);
  `vextractf128`/`vinsertf128`/`vperm2f128`/`...i128` (EVEX replaced them with `...f32x4/i32x4`);
  `vzeroall`/`vzeroupper` (VEX only); `k*` mask instructions (VEX encoding).

## 5. Task Group C: New Encoding Capabilities (Layer ②/③ changes)

### C1 Mask-Register Instructions (Complete)

`kand`/`kandn`/`kor`/`kxor`/`kxnor`/`knot`/`kadd`/`kshiftl`/`kshiftr`/`kunpck`/`ktest`/`kortest`/`kmov`
(k↔k, k↔m, k↔GPR). **Found during implementation**: mask instructions use **VEX encoding**, not EVEX, so
the k position was opened up in the VEX emission path and the EVEX path was left untouched.

### C2 New Tuples and Memory-Destination Type Words (Complete)

Tuples: `QV`, `T1S`, `T1S4`/`T1S8`, `EW`. Memory destinations: `vcompress`/`vexpand`/`vpmov*` need a type
word meaning "memory only, width decided by the form".

### C3 gather/scatter (Complete)

**Write the design note in `design-insn-tables.md` before starting**: the EVEX VSIB bit layout (P2 bit3
holds the index register's high 4 bits V'), disp8×N compression by index element width, no base plus a
vector index = VSIB, base and vector index together being illegal, and scatter using a `/s` memory
destination. Instructions: `vgather{dps,dpd,qps,qpd}`, `vpgather{dd,dq,qd,qq}`, `vscatter*`, `vpscatter*`.
Change points: `parse_mem` accepting a vector index, `mem_analyze` compressing by index width,
`emit_evex_modrm` emitting V', and generator validation.

**Design note complete** (2026-11-15): see `design-insn-tables.md` §4.1, with the bit layout reverse-
engineered from NASM 3.02 measurements. Two conclusions differ from the older description in this
section; §4.1 wins:

- The N in disp8×N is the **data element** byte count (4/8), not the index element width — `vgatherdpd`
  uses a dword index but N=8. Registering `T4`/`T8` on the data row is enough.
- Index bit4 lands in `EVEX.V'` (P2 bit3), while `EVEX.P1` bit2 is a fixed bit that is always 1. The
  existing `emit_evex_modrm` writes index bit4 into P1 bit2, a **latent defect** (a GPR index's bit4 is
  always 0, so it is unreachable today).

**Batch split**: C3a gather (destination is still a vector register, 8 mnemonics / 24 rows, usable with
the existing emission path); C3b scatter (memory destination, `reg_field` taken from ops[1], a structural
change, 8 mnemonics / 24 rows).

**Outcome** (2026-11-15, C3a and C3b done in one go):

- **Data**: 16 mnemonics / 48 forms (mnemonics 862→878, forms 1547→1595). Eight mnemonics each for
  gather and scatter, three rows each (LL follows the **index** width).
- **Scatter needed no structural change**: `/s` store forms already supported "ModRM.reg = last
  non-immediate operand, rm = first operand", with `reg_field` taken automatically from ops[1], so the
  planned C3b split was unnecessary and both landed in the same batch.
- **Model**: `Operand.vsib` + `InsnOpDesc.idx_w` + new type words `vsibx/vsiby/vsibz` (VSIB memory
  requiring an xmm/ymm/zmm index respectively); `parse_mem` accepts a vector index
  (`slice_index_reg`), and a vector register may only be an index; `emit_evex_modrm` moved index bit4 to
  `EVEX.V'` and dropped the logic that wrongly wrote that bit into `EVEX.P1` bit2.
- **Existing defects fixed along the way** (all only reachable once VSIB existed):
  1. `regs.dat` lacked `xmm16..31`/`ymm16..31` — only 16 of AVX-512's 32 128/256-bit registers were
     registered.
  2. `match_gpr_desc` did not reject VSIB memory, so `mov rax, [ymm0]` silently assembled as
     `[xmm0+disp32]` (wrong bytes, no diagnostic).
  3. `emit_vex_modrm`/`emit_legacy_modrm` did not validate the rm vector register number, so
     `vaddps xmm0, xmm1, xmm16` dropped bit4.
  4. High registers had no EVEX fallback: `vaddps xmm16, xmm1, xmm2` used to hard-error with "invalid
     VEX register encoding", whereas NASM selects EVEX by register number. Matching now skips VEX/legacy
     forms so the same-named EVEX form catches them.
- **Verification**: Debug/Release 215/215, zero warnings; `test_lang_asm` 3862 → 3966 checks;
  byte-for-byte cross-check against NASM 3.02 on all 73 cases (including 1 rejected by both); the 76
  regression cases from B2.5 show zero difference.


## 6. Task Group D: VEX-Era Gaps (D1–D6 all complete)

Basis: the `fma`/`f16c`/`aes`/`bmi2`/`sse4a` keys already exist in `cpus.dat` and no instruction uses
them.

| Batch | Scope | Notes |
| --- | --- | --- |
| D1 FMA3 | `vfmadd/vfmsub/vfnmadd/vfnmsub` + `vfmaddsub/vfmsubadd` × 132/213/231 × ps/pd/ss/sd (60 mnemonics, **done**) | Pure data, can use `$group` group macros |
| D2 F16C | `vcvtph2ps`, `vcvtps2ph` (with imm8 rounding, **done**) | Mostly data (also fixed a rounding defect in a store form) |
| D3 AES-NI and VAES | SSE-class `aesenc` and friends; VEX-class `vaes*` (**done**) | Assessment point landed: `feat` now supports `a+b` combinations and `cpus.dat`'s `parent` accepts commas (`vaes` = `avx,aes`) |
| D4 BMI2 | `pdep`/`pext`/`mulx`/`rorx`; `bzhi`/`sarx`/`shlx`/`shrx` (**done**) | Assessment point landed: new `NDS3` role (vvvv = third operand, rm shifts forward) |
| D5 SSE4a | `movntss`/`movntsd`; `extrq`/`insertq` (**done**) | Assessment point landed: new `+ib2` double immediate (`InsnForm.ib` changed from a boolean to a count) |
| D6 MMX | `mm0`–`mm7` register class, `mm`/`mm/m64` type words, 70 mnemonics (**done**) | Assessment point landed: zero encoding cost (NP already supported, REX.B usable, `emms` goes through FIXED); the real cost is the "width 0" encoding domain colliding with k — `RegDef` gained an `mmx` flag to tell them apart |

**D1 outcome** (2026-11-16):

- **Scope correction**: the plan said "48 mnemonics" and missed the `vfmaddsub`/`vfmsubadd` families.
  Per the SDM there are actually 60 (packed 6 families × 3 orders × 2 elements = 36, scalar 4 families ×
  3 orders × 2 elements = 24) — `addsub`/`subadd` have no scalar form.
- **Data**: 62 rows (12 `$group` + 30 template rows) expanding to 156 forms (mnemonics 909→969, forms
  1818→1974). The highest compression ratio in the table.
- **A cross-slice gating defect fixed along the way**: mnemonics mixing VEX and EVEX did mnemonic-level
  extended-gate rejection based on the first form, and form matching returned as soon as a capability was
  missing, so `cpu avx512f` could not assemble any EVEX FMA (`avx512f`'s closure parent is `avx2`, which
  does not contain `fma`). Changed to per-form checks that record the gap and keep trying. This is FR-57.
- **Verification**: 461 NASM 3.02 cross-checks with zero differences; `test_lang_asm` 4858→5776; all 10
  historical cross-check suites show zero differences. Details in `design-insn-tables.md` §5.

**D2 outcome** (2026-11-17):

- **Scope confirmation**: two mnemonics × three widths, VEX and EVEX coexisting, 10 data rows (forms
  1974→1984, mnemonics 969→971). Still a pure-data slice with no new type words.
- **Three data-side traps**: source and destination widths are always one tier apart (writing them at the
  same width is rejected on both sides); the `hvm` tuple is taken from the **narrower** side (source for
  loads, destination for stores), and `[rax+8]` versus `[rax+16]` land on the same disp8 at different
  widths; the mandatory prefix for both families is **66, not F3**.
- **Asymmetric decorators**: loads have no broadcast, and `{sae}` belongs only to 512-bit and requires a
  register source; a 512-bit store `{sae}` supports only a register destination (it may coexist with a
  mask), and rounding with a memory destination is explicitly rejected (NASM's bytes come from an
  unhandled branch in `disp8.h` and iced judges it illegal, so neither side is trustworthy).
  `vcvtps2ph`'s rounding is carried by the low 2 bits of imm8, not by `{rn-sae}`.
- **A latent defect fixed along the way**: for `/s` forms the rounding decorator was placed at the
  destination but its value read from the reg field, so the b bit was silently dropped (no
  "store + rounding" instruction existed before this batch, so it had never surfaced). This is FR-59 /
  BUG-010.
- **Verification**: 76 NASM 3.02 cross-checks with zero differences; `test_lang_asm` 5776→5888; all 10
  historical cross-check suites show zero differences. Details in `design-insn-tables.md` §5.

**D3 outcome** (2026-11-17):

- **Assessment point landed**: VAES needs "AVX ∧ AES". With user confirmation it went through a
  **data-side combination**: `cpus.dat`'s `parent` column allows commas (DAG closure) and `insns.dat`'s
  `feat` column allows `a+b` (bitwise AND); the `cpu` directive syntax is unchanged and the language
  surface only gains one `[isa]` key, `vaes`. The alternatives (a single parent `vaes`, a `cpu a + b`
  concatenation syntax) were rejected: the first would make `cpu vaes` unable to assemble legacy AES-NI,
  the second would push combination semantics into the language surface.
- **Data**: 16 rows / 12 mnemonics (forms 1984→2000, mnemonics 971→983). The six legacy entries are pure
  data; the four VAES entries each cover VEX 128/256 and EVEX at three widths with one `vx`/`vzx` row,
  while `vaesimc`/`vaeskeygenassist` are VEX.128 only.
- **Three error-prone facts**: EVEX VAES **accepts no decorators at all** (marked `NM`; missing the mark
  silently accepts `{k1}` and produces an illegal encoding); 512-bit memory compresses disp8 per TFV (a
  64-byte scale); EVEX 128/256 can only be triggered by high-numbered registers.
- **Gating does not copy NASM**: NASM marks VEX.128 VAES as needing only `AVX`, while Tatum always
  requires `vaes` (aligning bytes, not gating).
- **Two things fixed along the way**: ① when the shape matches fully and only the extension is missing,
  report a capability gap instead (it used to say "operand must be xmm/ymm", which misleads); ② Intel
  model rows lacked `aes` from Westmere onward and VAES models lacked `vaes` (BUG-011), now added to 17 +
  7 models.
- **Verification**: 75 NASM 3.02 cross-checks with zero differences; `test_lang_asm` 5888→6042;
  Debug/Release ctest 215/215 both. Details in `design-insn-tables.md` §5.

The assessment conclusion is recorded in `design-insn-tables.md` §5.

**D4 outcome** (2026-11-17):

- **Assessment point landed**: for `bzhi`/`sarx`/`shlx`/`shrx` the vvvv takes the **third** operand and
  ModRM.rm drops back to the second, which the existing NDS/NDD could not express. A new encoding role
  `NDS3` (`role=3`) was added, with generator constraints "exactly three operands, no `/s` and no `+ib`"
  plus validation that op1 can be rm and op2 is a register type; match logic needed no change.
- **The knock-on change was bigger than expected**: the emitter used to take rm as "the last
  non-immediate operand", and NDS3 must shift it forward as well. Changing only vvvv produces
  `c4 e2 78 f5 c1` (vvvv preserved, rm = third operand) — no error, and semantically wrong.
- **Data**: 16 rows / 8 mnemonics (forms 2000→2016, mnemonics 983→991). Two rows per entry for W0/W1,
  with rm written uniformly as memory-capable type words such as `r32,r32/m32,r32`.
- **Four error-prone facts**: two operand orders coexist (PDEP/PEXT/MULX are NDS, the BZHI family is
  NDS3); NASM marks MULX as `vex.ndd` but the `*` sits in the second operand, so on Tatum's side it is
  NDS; RORX has no vvvv and its imm8 is the real value (`-1`→0xFF, `256` errors); the pp of all four NDS3
  entries differ (NP/F3/66/F2).
- **Verification**: 91 NASM 3.02 cross-checks with zero differences (including 4 one-sided assertions
  where "Tatum is stricter"); 24 iced-x86 1.22.0 decodes all agree; all 10 historical suites show zero
  differences; `test_lang_asm` 6042→6204; Debug/Release ctest 215/215 both. Details in
  `design-insn-tables.md` §5.

**D5 outcome** (2026-11-17):

- **Assessment point landed**: the double-immediate forms of `extrq`/`insertq` carry two consecutive
  imm8 after the ModRM, while `InsnForm.ib` was only a boolean. The fix: `ib` became a count (0/1/2), the
  `+ib2` suffix was added, emission goes through an `emit_trailing_imm8` loop, and the "last non-imm8
  operand" index is written uniformly as `nops-1-ib`.
- **Data**: 6 forms / 4 mnemonics (forms 2016→2022, mnemonics 991→995). All four are legacy SSE
  encodings, with no VEX/EVEX and no 16-bit or memory-source forms.
- **Two structural facts**: for `extrq`'s double-immediate form ModRM.reg is a **fixed `/0`** (the only
  xmm is in rm), while `insertq`'s same position is the destination register (`/r`);
  `movntss`/`movntsd` are `F3`/`F2 0F 2B /s` with only the m32/m64 width.
- **Gating**: `sse4a` hangs off `sse3` alongside `sse4.1`/`sse4.2` as a sibling rather than a child, so
  `cpu sse4.1` cannot assemble these four.
- **Verification**: 74 NASM 3.02 cross-checks with zero differences (including 11 gating checks); 20
  iced-x86 1.22.0 decodes all agree; 12 historical suites, 1426 cases, zero differences;
  `test_lang_asm` 6204→6292; Debug/Release ctest 215/215 both. Details in `design-insn-tables.md` §5.

**D6 outcome** (2026-11-17):

- **Assessment conclusion**: the encoding cost is zero — the NP prefix path of `SSE.NP.0F` already existed
  (the comiss family uses it), REX is emitted by `build_rex` from the base address (`paddb mm7, [r8]` →
  `41 0F FC 38`), and `emms` goes through `FIXED.0F77`. The only cost is the register class: `mm0`–`mm7`
  share "width 0 / codes 0..7" with `k0`–`k7`, and "width 0" was exactly the old criterion for k, so
  without distinguishing them `kmovb k1, mm0` silently assembles as k0. Hence the conclusion "cheap to
  implement" rather than deferring by default.
- **The change**: `RegDef` gained an `mmx` field (the `m` flag in `regs.dat`), three k decisions gained a
  `!mmx` condition, `K_MMX` and the `mm`/`mm/m64` type words were added, and `emit_legacy_modrm` gained an
  `mmx_rm` branch.
- **Data**: 82 forms / 70 mnemonics (forms 2022→2104, mnemonics 995→1010). The original MMX set uses
  `mmx`, forms added by SSE use `sse`, and those added by SSE2 use `sse2`.
- **Verification**: 188 NASM 3.02 cross-checks with zero differences (including 3 "Tatum is stricter" and
  16 gating checks); 25 iced-x86 1.22.0 decodes all agree; 13 historical suites, 1500 cases, zero
  regressions; `test_lang_asm` 6292→6410; Debug/Release ctest 215/215 both. Details in
  `design-insn-tables.md` §5.

## 7. Task Group E: Hand-Written Encoder Migration Assessment (Complete, 2026-11-18)

**Never migrate for migration's sake**: a migration must leave diagnostic messages and encoded bytes
unchanged.

| Item | Content | Assessment |
| --- | --- | --- |
| E1 | `in`/`out` | **Cannot migrate.** The generator's `/n` GPR form accepts only `void` or a single `imm`; `out`'s port immediate is in the first position (the engine hardcodes `imm_idx = nops-1`); the three fixed-register words `al`/`dx`/`eax` do not exist; `in ax, dx` requires **forcing** a `66`, while the spec only has a suppression switch `N66` |
| E2 | Descriptor instructions (`sgdt`/`sldt`/`smsw` and friends) | **Can migrate but won't.** `r16/m16` + `GPR.N66` reproduces the bytes, `smsw` needs two rows, and `sgdt` using `m` would relax explicit widths; diagnostic wording would necessarily degrade to generic phrasing, conflicting with the "diagnostics unchanged" premise |
| E3 | String instructions (`movs`/`stos`/`lods`/`cmps`/`scas` in b/w/d/q) | **Can migrate but marginal.** 20 `FIXED` rows suffice, and both bytes and count diagnostics stay unchanged (empty-table rows must be ordered after same-named SSE forms); but the `rep` `mn→cond` table must stay, so the net code removal is limited |

The shared cost of all three is **diagnostic quality**: the hand-written path's tailored wording is closer
to the user's mistake than the generic engine's "operand N of 'x' must be …", and aligning them row by row
requires adding wording hooks to the data rows. If this is ever restarted, the precondition is either
"allow wording changes and sync the Golden files" or "add data-driven wording hooks first". The assessment
also found that SLDT/STR/SMSW's 16-bit forms lack the `66` (BUG-012, bytes disagreeing with NASM/iced),
awaiting a decision to fix.

Technical details and measured evidence are in the "E" entry of `design-insn-tables.md` §5.

## 8. Task Group G: 16-Bit Mode and 8086 Support (G1, G2, G3, G5, G6 complete)

**Goal**: let the `lang` front end emit 16-bit code (8086 family) to serve real-mode programs such as
`.COM` files and boot sectors; 64-bit-mode bytes change by zero.

| Item | Content | Status |
| --- | --- | --- |
| G1 | Bit-width infrastructure and basic 8086 instructions: `bits 16|64` directives, 16-bit addressing (SDM table 2-2), operand-size prefixes following the bit width, rel16 branches, segment registers (`mov`/`push`/`pop`), 8086 no-operand instructions, `loop`/`jcxz`, `cpu` gating by bit width | ✅ Complete (2026-11-18; `fs`/`gs` and
register-level `cpu` tiers added the same day by TC-017 / ADR-0017) |
| G2 | Segment-override prefixes (`es:[bx]`) and far pointers (`jmp 0x1234:0x5678`, `call far`, `les`/`lds`) | ✅ Complete (TC-002 / ADR-0009 + TC-006, 2026-11-18: segment prefixes, far pointers, and near indirect `FF /4`/`FF /2` all landed) |
| G3 | 8086 short encodings (`inc ax` via `40`, `xchg ax, bx` via `93`, `A0`–`A3` moffs, accumulator short forms `04/05/0C/0D/...`) and aliases (`retn`/`loopz`/`loopnz`) | ✅ Complete (TC-009 / ADR-0012, 2026-11-18: effective only under `bits 16`, `bits 64` bytes unchanged; cross-check matrix `same` 210→240, `len` 53→26;
`moffs` symbol offsets were added the same day by TC-016 / ADR-0016, saving one byte each) |
| G4 | 32-bit mode (`bits 32`): default operand 32, default address 32, no REX, `67`/`66` prefixes, `push imm`'s `68 id`, mode-default widths for `pusha`/`popa`, address size for the jcxz family, and widths of `moffs`/far pointers/far indirects following the mode | ✅ Complete (S5a = TC-024, S5b = TC-025 / ADR-0024, 2026-11-18: S5a's 22-case target table is byte-identical to NASM 3.02 and S5b's 13 cases likewise; `test_lang_asm` 7664 → 7806; `bits 16`/`bits 64` existing bytes unchanged. One explicit non-goal remains for `bits 64` moffs; short-form selection landed via TC-026 / ADR-0025, see ADR-0024 §8.4) |
| G5 | Encoding correctness for the 8086 target (ADR-0010): `i80186` capability tier and gating of 186-only forms, `D0`/`D1` implicit-1 forms (the `n1` suffix), missing mnemonics and aliases (`rcl`/`rcr`/`sal`/`xlatb`/`repz`/`repnz`) | Complete (TC-003 gating, TC-004 `D0`/`D1`, TC-005 mnemonics, 2026-11-18; the last 186-only form, `enter`, was added by TC-019 / ADR-0019, also `i80186`) |
| G6 | Capability boundaries and long branches on the 8086 side: map-level gating for `0F`/`0F38`/`0F3A` (the entire 80286 space does not exist under `cpu 8086`), row-level feature marks for 286-and-later mnemonics, and long conditional branches expanding to "inverted short jump + `jmp rel16`" without a 386 | ✅ Complete (TC-010 / ADR-0012 D2/D3, 2026-11-18: the `len` and `nasm_err` gap classes are zero; cross-check matrix `same` 240→275, `len` 26→0) |

**Boundary**: group G only makes code *generate correctly* and does not change existing syntax semantics;
`bits` is a new directive whose default stays 64, so existing sources and all Golden files are unaffected.

## 9. Task Group H: Development Tool Output (H1 complete)

**Goal**: let assembly results be checked by a human — line up each statement with the bytes and address
it produced. The listing only reads the assembler's existing layout information and changes no output
byte.

| Item | Content | Status |
| --- | --- | --- |
| H1 | Listing: `-l/--list <file>` writes a listing file (`-` for standard output), showing per statement the line number, section offset, machine-code bytes, and normalized source; with a header and section-switch markers, continuation beyond 8 bytes; address column width follows the bit width; `--frontend=lang` only, mutually exclusive with `--emit-asm`/`--dump-tokens`, and must not share a file with `-o` or both be stdout | ✅ Complete (2026-11-18) |

**Boundary**: the listing is derived output and takes no part in layout decisions;
`LangAsmOptions.listing` being NULL costs nothing extra (no record array is allocated). The format is
defined in `../syntax-v0.1.md` §9.5.1. Not done: the symbol-table/cross-reference appendix.

**Follow-up test record (same day)**: testing after H1 landed found that same-file protection did not
work for "a target file not yet created" (`outfile_same` depends on both stat calls succeeding), so
`-o a.bin -l a.bin` let the listing overwrite the binary; `outfile_same_path` was added and pinned by the
golden `golden_lang_list_same_output`. The CLI diagnostics now have 7 failing-case covers: missing lang
front end, `--emit-asm`/`--dump-tokens` exclusivity, same stdout, same file, duplicate `-l`, and empty
file name.

## 10. Task Group F: Performance Improvements (Complete)

- **F1**: `reg_lookup` linear search → generation-time sorted index + binary search (ADR-0029). Measured
  on a 200k-line synthetic Release load: the `int` profile 0.752s → 0.574s (−23.7%), the `vec` profile
  0.894s → 0.595s (−33.4%).
- **F2**: **measured, and the conclusion is not to change it.** Instrumentation shows form matching checks
  only 4.67 forms per statement (13 for the hottest, `mov`), which is noise level; the chain also carries
  the mode decisions of ADR-0019/0020/0024, so the risk far outweighs the gain. Nobody needs to re-measure
  it.
- Baseline script `tools/bench/bench_assemble.py` (not in CTest; methodology in ADR-0029 §4).
- No perfect hashing (complex to generate, unproven gain, conflicts with "simplicity first").

## 11. Common Execution Rules per Batch

Operating steps and verification commands are in [`../guide-add-instruction.md`](../guide-add-instruction.md);
mandatory requirements are in [`../testing.md`](../testing.md) §1.1 and
[`../process/definition-of-done.md`](../process/definition-of-done.md).

1. **Data batch flow**: edit `insns.dat` → regenerate → check the diff contains only the expected changes
   → `check_insn_tables.py` → write the failing case first → implement → full test suite.
2. **Cross-checking**: cross-check against both NASM and iced-x86; EVEX rows cover all three widths and
   the disp8 boundaries. 8086/16-bit-related changes run the checked-in matrix
   `tests/compare_nasm/nasm_diff.py` (CTest: `nasm_diff_8086`), and the expected labels in the script are
   updated once a gap is fixed.
3. **Test coverage**: positive cases, negative cases, interactions (decorator × width × prefix), and
   regressions.
4. **Document sync**: `syntax-v0.1.md` §9.6/§9.7, the implementation record in
   `design-insn-tables.md`, and `high-level-design.md` (when module capabilities change).
5. **Commit**: one independent commit per batch, in the format of `AGENTS.md` §9.
6. **Report**: output per `../process/definition-of-done.md` §7.

## 12. Outlook for Later Phases and Phases in Progress

**P17 has entered implementation** (first item of this section, three cards landed); the rest is outlook,
with no schedule promised, each needing its own design document before it starts.

- **P17 interactive debugger experience (in progress since 2026-11-28)**: the scope is `tatum-dbg`'s
  **input and display** — line editing, pasting, redrawing, and coloring in a real terminal. It does not
  change command-set semantics (`A/D/O/B/W/Q/?`), does not change any artifact byte, and does not change
  `LeReadLine`'s external signature; execution (`G`/`T`/`R`) was originally outside the project's
  positioning; after ADR-0112 was approved by the user on 2026-11-29, the 16-bit integer subset of
  `T`/`R` moved into P18 (TC-159), and P17 itself still covers only input and display.
  - **Landed**: TC-150 / ADR-0104 fixed BUG-027 (residual trails when redrawing wrapped lines — clear the
    old screen using the previous line count first, and re-fetch the column width each round); TC-152 /
    ADR-0108 moved Windows raw input onto a VT byte stream (`ENABLE_VIRTUAL_TERMINAL_INPUT` +
    `ReadFile(CONIN$)`) sharing the single byte parser `le_read_key_stream()` with POSIX, falling back to
    native when setup fails, and fixed BUG-029 (the UTF-8 first byte shifting width by one) in the same
    batch; TC-153 / ADR-0109 turned newlines inside a paste into **line boundaries** (an in-session FIFO
    cap of 256 lines, a paste still not triggering submission, the buffer containing no `\n`); TC-154 /
    ADR-0110 shows a grey `n/total` at the head of queued lines, with the width folded into the start
    column shared by `layout()`/`seg_end()`, and §D7 requires redrawing into the hint-free form before
    switching lines on commit/cancel/EOF; TC-156 / ADR-0111 changed the queue-saturation ending from
    "merge into spaces on a new line" to **dropping the whole line + preserving order + `warning[DB011]`**
    (the old behavior merged everything after the 257th line into one line and even submitted ahead of the
    256 already queued, see BUG-030). Real-terminal receipts: `BUG-028`, three-line pastes, and the hint
    all pass on Windows Terminal and legacy conhost (conhost also accepts that VT flag, voiding the
    earlier judgment that "conhost can only submit line by line").
  - **Not done (recorded, no separate card)**: the `auto` fallback / `DB010` / `CL024` real-terminal
    branches have no test environment (2026-12-05 user receipt "C has no test environment"; the
    deterministic probe byte evidence still stands, and no real-terminal receipt is claimed). The Linux
    real-terminal checklist 1–13 and the legacy-conhost second-terminal same-sequence run received the
    2026-12-05 receipt "AB both work normally", including the two boundaries of pasting blank lines and
    `Ctrl-C` discarding remaining lines; terminal name/version were not provided.
  - **Boundary**: the hint is the theme role `hint` (default `90`), not a CLI switch; coloring goes through
    the existing theme system with no new config key; every change must hold the two hard acceptance
    criteria "zero `ESC` on piped input" and "redirected streams byte-identical".
- **P18 offline execution engine (complete, from 2026-11-29)**: authorized by ADR-0112, designed in
  `docs/design-execution-engine.md`. TC-159 delivered 16-bit integer whitelist single-stepping `T` and
  register view/set `R` (DB012); TC-160 extended to 32/64-bit integers and implemented `G` continuous
  execution (DB013); TC-161 completed the `E`/`P`/`F` commands and unified `D`'s data source; TC-162
  delivered conditional breakpoints and memory watchpoints (ADR-0113). Vectors, system I/O, and JIT are
  outside the authorization.
- **P19 instruction coverage audit (complete, from 2026-11-30)**: authorized by ADR-0115 and implemented by
  TC-163. The existing three criteria only cover the chosen corpora, so this phase uses NASM 3.02 manual
  Appendix F as the manual-level candidate universe and does black-box double assembly (both `nasm` and
  `tatum --syntax nasm`) with a fixed operand template, producing a candidate list of "NASM accepts, tatum
  rejects" plus counts in three classes; `tools/probes/audit_insn_coverage.py` supports `--check`
  re-verification, and the report lands in `comparison/`. Read-only output: no instructions are added and
  the three criteria are unchanged; filling codes requires a separate ADR/TC with per-item criteria.
  **The first fill batch TC-164 / ADR-0116 has landed**: 20 SSE predicate compare aliases
  (`cmp<cc>{ps,pd,ss,sd}`) inject an imm8 at the source level and reuse the base instruction encoding, the
  criterion being byte-for-byte equality with NASM 3.02.
- **P20 code filling (complete, from 2026-11-30)**: handles audit candidates batch by batch per ADR-0115
  D5, "a candidate is not a defect; filling requires a separate card". First batch TC-165 / ADR-0117 added
  8 approximate-reciprocal and reciprocal-square-root forms (the SSE and VEX shapes of `0F 52/53`), adding
  only `insns.dat` data rows and memory classification, with disassembly gaining decoding automatically
  from the single source; second batch TC-166 / ADR-0118 extended the SSE predicate aliases to the whole
  family (8 legacy short names ×4 + 45 VEX tokens ×4, including k-destination forms), switching the
  implementation from a static table to "prefix parsing + predicate table"; third batch TC-167 / ADR-0119
  added the whole `pcmpgtq` family (SSE4.2 two-operand and VEX three-operand, 2 data rows + 1 memory
  classification); a diagnostic defect found by the same batch's probe was closed by TC-168 / ADR-0120 /
  BUG-031 (memory missing an explicit size now reports `AS119`, matching the VEX shape); fourth batch
  TC-169 / ADR-0121 added 8 PCLMULQDQ aliases (4 legacy names + 4 `v` names), purely injecting a fixed
  imm8 at the source level with zero changes to `insns.dat`/generator/disassembler; fifth batch TC-170 /
  ADR-0122 added x87's `fstcw`/`ficom`/`ficomp`/`fbld`/`fbstp` (7 rows + the new type word `m80`) and
  fixed the WAIT prefix-order defect where `0x9B` was ordered after `0x67` (BUG-032). Sixth batch TC-171 /
  ADR-0123 added VEX legacy moves and the MXCSR status family (`vmovhlps`/`vmovlhps`/`vmovhpd`/`vmovhps`/
  `vmovlpd`/`vmovlps`/`vmovntdqa`/`vmaskmovdqu`/`vldmxcsr`/`vstmxcsr`, 14 data rows, all VEX.128 gated by
  `avx`; two-operand abbreviations follow the middle-omission rule of `--syntax nasm`). Seventh batch
  TC-172 / ADR-0124 added the small family of new system instructions (`rdpid`/`cldemote`/`movdiri`/
  `ptwrite`/`senduipi`/`umwait`/`tpause`/`lkgs`, 13 data rows, all legacy prefixes; 7 new CPUID-granular
  extension keys, `[isa]` reaching 64/64; then TC-173 / ADR-0125 widened `CpuFeat` to 128 bits, lifting
  the 64-key ceiling). Eighth batch TC-174 / ADR-0126 added the three "operand is the address"
  instructions (`umonitor` plus `movdir64b`/`enqcmd`/`enqcmds`, each r16/r32/r64 + `m512`, 12 rows): the
  legacy SSE encoding specification gained the `A16/A32/A64` address-size qualifiers (reusing
  `InsnForm.ia`), the type words gained `m512`, the assembler gained address-size consistency validation
  (`AS258`) and `0x67` for pure-register forms, and the disassembler selects rows by `ia`; the 65th
  extension key `enqcmd` was added). Ninth batch TC-185 / ADR-0129 added five AVX-512 integer families (29
  mnemonics / 37 rows: DQ bitwise logic `vpandq/vpandnq/vporq/vpxorq`, `vpermw`, VBMI2's
  `vpcompressb/w`/`vpexpandb/w` and two-register shifts `vpshld*`/`vpshrd*`, BITALG/VPOPCNTDQ
  `vpopcntb/w/d/q`, VNNI `vpdpbusd/ds/vpdpwssd/ds`). EVEX tuples gained `T1` (byte family `disp8×1`),
  `mem_analyze()`'s "no compression" sentinel changed from 1 to 0 (semantically equivalent for existing
  rows); 4 extension keys were added (`avx512vbmi2`/`avx512bitalg`/`avx512vpopcntdq`/`avx512vnni`, `[isa]` 69)
  and attached to `icelake`/`sapphirerapids`/`zen4`; the W bit of `0F38 8D` distinguishes `vpermb`/
  `vpermw`, `vpexpand*` has no store form (SDM, NASM, and iced agree); audit candidates 301 → 272. Tenth
  batch TC-186 / ADR-0130 added four AVX-512 floating-point groups (20 mnemonics / 24 rows: insert/extract
  lanes `vinsert{f32x4,f32x8,f64x4,i32x4,i32x8,i64x2,i64x4}` and the matching `vextract*`, fixup
  `vfixupimmps/pd` (with broadcast), and scalar `vrcp14ss/sd` with `vrsqrt14ss/sd`): 128-bit lane source
  `T16`, 256-bit `T32`, `i64x2` has both an L1 and an L2 tier, and scalars use element bytes `T4/T8`; the
  existing `EVEX.L1/L2`, `NDS`, `/s`, `+ib`, and all type words are reused, with zero changes to the
  generator/encoder/disassembler; audit candidates 272 → 259 (the 7 extract mnemonics are outside template
  coverage, see also ADR-0130 §3). Eleventh batch TC-187 / ADR-0131 added the scalar counterparts of three
  packed families (6 mnemonics / 6 rows: `vfixupimmss/sd`, `vfpclassss/sd`, `vgetmantss/sd`): scalar
  `vgetmant`'s opcode is `0F3A:27` (not the packed `26`), `ss`/`sd` use W0/W1 with element bytes
  `T4/T8`, and `vfpclass` has no `NDS` (k destination, three operands); the same batch fixed BUG-037
  (`vrcp28sd`/`vrsqrt28sd`'s sd tuple `T4`→`T8`). Zero changes to the generator/encoder/disassembler; the
  audit counts are unchanged (the template does not cover k destinations or scalar imm8 shapes). Twelfth
  batch TC-188 / ADR-0132 added VEX fixup and EVEX unsigned conversions (8 mnemonics / 12 rows):
  `vroundss/sd` (`VEX.NDS.66.0F3A:0A/0B` four operands + `imm8`), `vroundps/pd` (`VEX.66.0F3A:08/09`, `vx`
  covering 128/256, no EVEX shape), `vcvt{s,d}2usi` (`EVEX.LIG.NM.ER.F{3,2}.0F:79`) and
  `vcvtt{s,d}2usi` (same prefix `78` + `SAE`), with W0/W1 distinguishing destination `r32`/`r64` and
  tuples `T4`/`T8`; AVX10.2's 4 saturating conversions need EVEX map 5 and were left for the AVX10 batch;
  the same batch recorded BUG-038 (NASM 3.02 fails to register `{er}`/`{sae}` for these two families).
  Audit candidates 259 → **255**. Thirteenth batch TC-189 / ADR-0133 opened **EVEX map 5/6** and added
  AVX10 FP16/BF16 basic arithmetic (15 mnemonics / 23 rows): the specification/generator gained the `M5`/`M6`
  maps, the disassembler's `parse_evex()` switched to reading the low three bits of P0 and rejecting only
  `0/4/7` and bit3, and `BUCKET_MAPS` went 4→7; a 2-byte broadcast type word `m16bcst` was added (`T2`,
  `[rax+2]`→`01`, `[rax+4]`→`02`) along with two CPUID keys `avx512fp16`/`avx512bf16` (`[isa]` 69→71,
  `sapphirerapids` with both keys and `zen4` with BF16 only); the data covers FP16 `vadd/sub/mul/div/max/
  min/sqrt`'s `ph`/`sh` (packed NP, scalar F3, `ER` and bare `SAE` kept separate) and `vdpbf16ps` (`0F38`+
  F3, with `m32bcst`); the same batch recorded BUG-040 (NASM 3.02 computes disp8 for FP16 scalar/16-bit
  broadcast as a 4-byte tuple). Audit success on both sides 1023 → 1028, candidates 255 → **250**.
  Fourteenth batch TC-190/TC-191 / ADR-0134 added **AVX512-FP16 vector conversions and FMA** (52 mnemonics /
  180 forms): 22 conversions expand into 3 non-broadcast + 3 broadcast rows each across five width shapes
  A–E, with tuples taken from the memory side and broadcast distinguished by `BC2/4/8/16/32`; 30 FMAs are
  compressed by 6 `$group`s into 48 forms (map 6, 66, W0, `ph` with `m16bcst`/`T2` broadcast and `ER`,
  `sh` as `LIG`/`m16`); the generator only gained `BC32`, with zero changes to the encoder/disassembler; the
  same batch recorded BUG-041 (NASM 3.02's 5 128-bit broadcasts, all broadcasts of `vcvtuqq2ph`, and two
  unsigned ER gaps). Forms 2623 → **2803**, mnemonics 1319 → **1371**; audit candidates 250 → **213**
  (success 1028 → 1065 on both sides, undecided 599 unchanged: the template covers only 37 of the new
  forms). Fifteenth batch TC-192 / ADR-0135 added **AVX512-FP16 scalar conversions** (10 mnemonics / 20
  forms): the four float-to-float conversions `vcvtsh2ss`/`vcvtss2sh`/`vcvtsh2sd`/`vcvtsd2sh` are `NDS`
  three-operand (map 6 NP / map 5 NP, F3, F2, W1 only for `vcvtsd2sh`), and the six integer conversions
  `vcvtsh2si/usi`, `vcvttsh2si/usi`, `vcvtsi2sh`/`vcvtusi2sh` are marked `NM`, with integer sources split
  into rows by `m32!`/`m64!` and `r32`/`r64`; all are `EVEX.LIG` with the W bit selecting 32/64-bit; no new
  type words, CPUID keys, or diagnostic codes. Forms 2803 → **2823**, mnemonics 1371 → **1381**; audit
  1065/213/599 unchanged (the template does not cover three-operand forms or GPR destinations). Sixteenth
  batch TC-193 / ADR-0136 added **AVX10.1/10.2 FP16/FP8 conversions** (26 mnemonics / 78 forms):
  `vcvt2ps2phx` (AVX10.1 dual source), AVX10.2's 13 FP8 conversions (including dual source, bias, and
  `vcvthf82ph`) and 12 saturating integer conversions (PH/PS/BF16 → int8); versioned capability keys
  `avx10-1` (parent `avx512f,avx512vl`) and `avx10-2` (parent `avx10-1`) were added, `[isa]` 71 → **73**,
  with no new model presets; FP8 accepts masks only, and saturating conversions mark `ER`/`SAE` only on the
  L2 register row (BF16 has none). Forms 2823 → **2901**, mnemonics 1381 → **1407**; audit success on both
  sides 1065 → **1082**, candidates 213 → **196**, undecided 599. `iced-x86` 1.22 cannot decode this
  batch's bytes, so bytes follow NASM 3.02 plus the SDM field tables. Seventeenth batch TC-194 / ADR-0137
  added **AVX512-BF16 conversions and AVX-NE-CONVERT** (8 mnemonics / 18 forms): `vcvtne2ps2bf16` and
  `vcvtneps2bf16` go through EVEX (mask + `m32bcst` broadcast, no ER/SAE); `vcvtne{e,o}bf162ps`,
  `vcvtne{e,o}ph2ps`, `vbcstnebf162ps`, and `vbcstnesh2ps` are VEX 128/256 with memory-only sources. A new
  capability key `avxneconvert` (parent `avx`) was added, `[isa]` 73 → **74**, attached only to
  `sapphirerapids`; NASM's proprietary spelling `vbcstnebf16ps` is not registered. Forms 2901 → **2919**,
  mnemonics 1407 → **1415**; audit success 1082 → **1090**, candidates 196 → **188**, undecided 599. This
  batch's bytes are decodable by iced-x86 1.22, restoring the NASM + iced double criterion. Eighteenth
  batch TC-195 / ADR-0138 added **AVX10.2 non-conversion floating point** (42 mnemonics / 76 forms): 30
  BF16 arithmetic and compare entries (including `vminmaxbf16` and 12 BF16 FMAs), 6
  `vminmaxps/pd/ph/ss/sd/sh`, and 6 `vcomxss/sd/sh` with `vucomxss/sd/sh`; all reuse `avx10-2` with no new
  capability key. BF16 accepts masks and `m16bcst` broadcast but not ER/SAE; VMINMAX accepts only bare
  `{sae}` (packed only at 512 bits); VCOMX is `NM.SAE` two-operand. Forms 2919 → **2995**, mnemonics 1415 →
  **1457**; matrix 724 → **774** (750 `same`); audit success 1090 → **1104**, candidates 188 → **174**,
  undecided 599. iced 1.22 reports `(bad)` for this whole batch, so the criterion is NASM 3.02 plus the SDM
  tuple rules; NASM's 16-bit disp8 scale defect is recorded separately as BUG-042. Nineteenth batch TC-196 /
  ADR-0139 added **AVX10.2 integer VNNI and media** (14 mnemonics / 29 forms): six VNNI-INT8, six
  VNNI-INT16, and three rows each for `vdpphps` and `vmpsadbw` (VEX 128/256 + EVEX); two keys
  `avx10vnniint8`/`avx10vnniint16` (parent `avx10-2`) were added, `[isa]` 74 → **76**. Forms 2995 → **3024**,
  mnemonics 1457 → **1471**; matrix 774 → **803** (779 `same`); audit 1104 / 174 / 599 unchanged. The
  remaining candidates (the rest of the x87 family, TBM, XOP, KeyLocker, `movrs`, `prefetchit0/1`, AMX, the
  VEX family of AVX-VNNI-INT8/16, and zero-extending moves) get separate ADRs/TCs by family. Twentieth batch
  TC-197 / ADR-0140 added **leftover AVX-512 FP16 non-conversions** (10 mnemonics / 14 forms):
  `vcomish`/`vucomish`, `vreduce(ph/sh)`, `vrndscale(ph/sh)`, and `vfcmulc/vfmulc(ph/sh)`, all reusing
  `avx512fp16`; forms 3024 → **3038**, mnemonics 1471 → **1481**; matrix 803 → **822** (798 `same`); audit
  candidates 174 → **169**, success 1109 on both sides. The rest of the FP16 leftovers (`vgetexpph` and
  friends), complex FMA, TBM/XOP, KeyLocker, and AMX get separate ADRs/TCs by family. Twenty-first batch
  TC-198 / ADR-0141 added the **HINT_NOP reserved NOP family** (23 mnemonics / 69 forms): `hint_nop21`～
  `hint_nop43` at three widths each, empty capability key, xref `a`; forms 3038 → **3107**, mnemonics 1481 →
  **1504**; matrix 822 → **835** (811 `same`); audit candidates 169 → **146**, success 1132. The generator
  now allows `_` in mnemonics. Twenty-second batch TC-199 / ADR-0142 added the **XSAVE64 leftovers and the
  MOVRS/PREFETCH family** (8 mnemonics / 11 forms): the four XSAVE64 entries attach to `xsave`, while
  `prefetchit0/1`/`prefetchrst2`/`movrs` attach to the new `prefetchi`/`movrs` keys; forms 3107 → **3118**,
  mnemonics 1504 → **1512**, keys 76 → **78**; matrix 835 → **847** (823 `same`); audit candidates 146 →
  **138**, success 1140. The remaining candidates (the AVX-VNNI VEX family, zero-extending moves, TBM/XOP,
  KeyLocker, AMX) get separate ADRs/TCs by family. As P20 groundwork, TC-200 / ADR-0143 first added the NASM
  `{vex}` statement prefix: the NASM dialect force-selects the VEX form (`.kind == 0`), `AS259` was added,
  the instruction table and capability keys are unchanged, and audit candidates stay 138; matrix 847 → **851**
  (827 `same`). Twenty-third batch TC-201 / ADR-0144 added the **AVX-VNNI VEX family**: 16 mnemonics / 16
  forms (the manual's 32 xmm/ymm shapes are covered by `vx` + VEX.L), three keys
  `avxvnni`/`avxvnniint8`/`avxvnniint16` were added and `avxvnni` was attached to four model presets; VEX
  rows sit after EVEX rows, so default bytes are unchanged and `{vex}` selects VEX. Forms 3118 → **3134**,
  mnemonics still 1512, keys 78 → **81**; matrix 851 → **887** (863 `same`); the audit's candidates stay 138
  and undecided 599 because the template lacks three-vector-operand shapes. Twenty-fourth batch TC-202 /
  ADR-0145 added **zero-extending partial vector moves**: four rows (`vmovd xmm,xmm`, `vmovw xmm,xmm`,
  `vmovw xmm,r16/m16`, `vmovw r16/m16,xmm`), all on the existing `avx10-2`, with the new xref `vmovw w r`
  and no changes to capability keys/models/sources; F3 distinguishes the vector source from the r/m source
  of the existing EVEX(66) form. Forms 3134 → **3138**, mnemonics 1512 → **1513**, keys still 81; matrix
  887 → **900** (876 `same`, 2 already-registered `diff`, 4 `gap`, 0 mismatch); audit success 1140 → **1142**,
  candidates 138 → **136**, undecided 599. Masked VMOVW (F.1.103) gets a separate ADR/TC. Twenty-fifth batch
  TC-203 / ADR-0146 added **leftover AVX-512 FP16 non-conversions, second batch**: 11 mnemonics / 20 forms
  (`vgetexpph`/`vgetexpsh`/`vscalefph`/`vscalefsh`/`vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh`/`vfpclassph`/
  `vfpclasssh`/`vmovsh`), all on the existing `avx512fp16`; this batch lives in **MAP6** (`P0=F6`), with
  `vfpclassph/sh` using the NP prefix. `vgetexpsh` is registered with three operands per the SDM; the old
  `vgetexpss/sd` two-operand reading is registered as an existing deviation and evaluated separately.
  `vrcp*`/`vrsqrt*` do not accept the extra `{sae}` NASM gives, per the SDM. Forms 3138 → **3158**, mnemonics
  1513 → **1524**, keys still 81; matrix 900 → **921** (897 `same`, 0 mismatch); audit 1142 / 136 / 599 all
  unchanged (the template does not cover these shapes). Twenty-sixth batch TC-204 / ADR-0147 added the last
  4 AVX-512 FP16 mnemonics / 6 forms (`vgetmantph` two rows, `vgetmantsh` with three operands per the SDM,
  `vcmpph` two rows, and `vcmpsh`; `vgetmant*`/`vcmpph` use NP, `vcmpsh` uses F3, `{sae}` only at 512/scalar,
  broadcast T2). Forms 3158 → **3164**, mnemonics 1524 → **1528**, keys still 81; matrix 921 → **942**
  (918 `same`, 0 mismatch); audit 1142 / 136 / 599 all unchanged. Twenty-seventh batch TC-205 / ADR-0148
  added **AVX10.2 saturating conversions and AVX-512F unsigned conversions** (14 mnemonics / 44 forms):
  `vcvttpd2{dqs,qqs,udqs,uqqs}`, `vcvttps2{dqs,qqs,udqs,uqqs}`, and scalar `vcvttss/sd2{sis,usis}` go on
  the existing `avx10-2`, while `vcvtps2udq`/`vcvttps2udq` go on the existing `avx512f`; narrowing/widening
  declare `L0/L1/L2` explicitly, same-width reuses `TFV`, broadcast uses `BC2/4/8`, and 512-bit rows are
  marked `SAE`/`ER` per the SDM; forms 3164 → **3208**, mnemonics 1528 → **1542**, keys still 81; matrix
  942 → **979** (955 `same`, 0 mismatch); audit success 1142 → **1156**, candidates 136 → **122**,
  undecided 599. Twenty-eighth batch TC-206 / ADR-0149 added the **first half of HINT_NOP** (20 mnemonics / 60 forms):
  `hint_nop1`～`7` land on `0F18 /1`～`/7`, `hint_nop8`～`15` on `0F19 /0`～`/7`, and `hint_nop16`～`20` on
  `0F1A /0`～`/4`, one row per width, empty capability key, xref `a`; row order arbitrates against the
  existing prefetch rows with unchanged round-trip bytes; forms 3208 → **3268**, mnemonics 1542 → **1562**,
  keys still 81; matrix 979 → **1010** (986 `same`, 0 mismatch); audit 1156 / 122 / 599 all unchanged.
  Twenty-ninth batch TC-207 / ADR-0150 added the **masked VMOVW load direction**: removing `NM` from the
  existing `vmovw xmm,r16/m16` row to support `{k}{z}` (the generator forbids duplicate same-signature rows,
  hence a single-row rewrite); stores and the vector-vector direction keep `NM`; forms still 3268, mnemonics
  still 1562; matrix 1010 → **1016** (992 `same`, 0 mismatch); audit 1156 / 122 / 599 unchanged. Thirtieth
  batch TC-208 / ADR-0151 added **x87 zero-operand implicit forms**: 22 mnemonics with one `void FIXED.<bytes>
  -` row each (all bytes measured from NASM 3.02), with the xref keys of `fld`/`fst`/`fstp` rewritten to
  `:1`; forms 3268 → **3290**, matrix 1016 → **1038** (1014 `same`, 0 mismatch), audit candidates 122 →
  **102**. Thirty-first batch TC-209 / ADR-0152 added the **rest of HINT_NOP** (21 mnemonics / 63 forms):
  `hint_nop0` lands on `0F18 /0`, `hint_nop44`～`47` on `0F1D /4`～`/7`, `hint_nop48`～`55` on `0F1E /0`～`/7`,
  and `hint_nop56`～`63` on `0F1F /0`～`/7`, one row per width, empty capability key, xref `a`; the acceptance
  criterion was upgraded to NASM 3.02's actual accepted set 0～63 (measurement rejects `hint_nop64`); forms
  3290 → **3353**, mnemonics 1562 → **1583**; matrix 1038 → **1070** (1046 `same`, 0 mismatch); audit 102 /
  599 unchanged. Thirty-second batch TC-210 / ADR-0153 added the **XOP encoding-kind groundwork plus
  TBM/LWP** (11 mnemonics / 22 forms): a new `kind=11` (`8F` + map 8/9/10) and the generator specification
  `XOP.<flags>.<pp>.M9:<opc>/<ext>`, with the disassembler recognizing XOP by the low 5 bits of the second
  byte being ≥ 8, reusing `render_kind0`, and `BUCKET_MAPS` 7→11; TBM's 9 entries (`blcfill`/`blci`/`blcic`/
  `blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`) and LWP's 2 (`llwpcb`/`slwpcb`), with the new
  `tbm`/`lwp` keys; forms 3353 → **3375**, mnemonics 1583 → **1594**, keys 81 → **83**; matrix 1070 → **1091**
  (1067 `same`, 0 mismatch); audit success 1176 → **1187**, candidates 102 → **91**, undecided 599. TC-211 /
  BUG-043 closed the leftover r64 match gap under `bits 32`/`16` from the XOP batch: at the unified
  `dispatch_insn` entry a mode gate was added for `OP_REG` general registers of `kind=0/6/11` (width 8 in
  non-64-bit mode reports `AS185`), with `m64` memory forms and SSE-specific diagnostics unchanged;
  `test_lang_asm` 12032 → **12050**, matrix and audit unchanged. Thirty-third batch TC-212 / ADR-0154 added
  the **XOP vector family** (31 mnemonics / 47 forms): `vfrczps/pd` (`vx,vx/mvx`, map 9 `80/81`),
  `vfrczss/sd` (`m32`/`m64`, `82/83`), 12 `vphadd*` and 3 `vphsub*` (`xmm,xmm/m128`,
  `C1-C3/C6-C7/CB/D1-D3/D6-D7/DB/E1-E3`), three rows each for `vprotb/w/d/q` (rmv=`NDS3` W0, rvm=`NDS.W`,
  imm8=map 8 `C0-C3+ib`), and two rows each for `vpsha*`/`vpshl*` (rmv/rvm, no immediate form); the `xop`
  key was added (`CPUID 8000_0001H:ECX[11]`) and attached to 4 F15h models, `[isa]` 83→**84**; two-operand
  shorthand takes effect automatically per ADR-0074 D3, and the disassembler reuses `kind=11` unchanged;
  forms 3375→**3422**, mnemonics 1594→**1625**; matrix 1091→**1118** (1094 `same`, 0 mismatch); audit
  success 1187→**1218**, candidates 91→**60**, undecided 599. Thirty-fourth batch TC-213 / ADR-0155 added
  the **XOP compare family** (8 mnemonics / 8 forms): `vpcomb/w/d/q` (map 8 `CC`–`CF`) and `vpcomub/uw/ud/uq`
  (`EC`–`EF`), uniformly `xmm,xmm,xmm/m128,imm8`, `XOP.NDS.NP.M8:<opc>/r+ib`, on the existing `xop` key;
  omitting the second source takes effect automatically per ADR-0074 D3, and the disassembler reuses
  `kind=11` unchanged; forms 3422→**3430**, mnemonics 1625→**1633**; matrix 1118→**1131** (1107 `same`, 0
  mismatch); audit counts 1218/60/599 unchanged (the probe template has no four-operand shapes). Thirty-fifth
  batch TC-214 / ADR-0156 added the **XOP `/is4` four-operand family** (14 mnemonics / 16 forms): `vpcmov`
  (map 8 `A2`, `vx` sharing 128/256) and `vpperm` (`A3`, 128-bit) with two rows each for W0/W1, and 12
  `vpmac*` entries (`85/86/87/8E/8F/95/96/97/9E/9F/A6/B6`) at W0 only, with the fourth register in
  `imm8[7:4]` (new `IS4` flag and `InsnForm.is4`, encoder/disassembler locating it by W); forms 3430→**3446**,
  mnemonics 1633→**1647**; matrix 1131→**1143** (1119 `same`, 0 mismatch); audit 1218/60/599 unchanged.
  Thirty-sixth batch TC-215 / ADR-0157 added **TBM `bextr`'s immediate form** (2 forms,
  `XOP.L0[.W].NP.M10:10/r+id`, with the generator gaining a `+id` suffix and the `imm32` type word); forms
  3446→**3448**, matrix 1143→**1150** (1126 `same`, 0 mismatch), audit 1218/60/599 unchanged. Thirty-seventh
  batch TC-216 / ADR-0158 added **Intel Key Locker** (11 mnemonics / 11 forms, `F3 0F 38` legacy mapping; new
  type word `m384` and capability keys `kl`/`aeskle`/`widekl`, attached to `tigerlake`/`alderlake`/
  `raptorlake`; zero C code changes); forms 3448→**3459**, matrix 1150→**1166** (1142 `same`, 0 mismatch),
  audit 1218/60/599→**1229/49/599**. Thirty-eighth batch TC-217 / ADR-0159 added **Intel AMX** (25 mnemonics /
  25 forms, with a new `tmm` register class, `tmm`/`m512sib` type words, VEX `B64`/`MAP5`, and a fixed
  ModRM `R0`; capability keys 87→**94**, with `sapphirerapids` carrying only `amx-tile`/`amx-int8`/`amx-bf16`);
  forms 3459→**3484**, matrix 1166→**1197** (1173 byte-identical, 0 mismatch), audit
  1229/49/599→**1231/47/599**. Thirty-ninth batch TC-218 / ADR-0160 added 3 AMX-COMPLEX/AMX-TF32 entries
  (`tcmmimfp16ps`/`tcmmrlfp16ps`/`tmmultf32ps`; measurement shows NASM 3.02 can assemble them, correcting this
  batch's earlier premise that "NASM does not recognize them"; keys 94→**96**, attached to no model), forms
  3484→**3487**, matrix 1197→**1203** (1179 byte-identical, 0 mismatch), audit counts unchanged (the probe
  template has no `tmm` operands). Fortieth batch TC-219 / ADR-0161 added 6 mnemonics / 12 forms of
  AMX-AVX512 (`tcvtrowd2ps`/`tcvtrowps2bf16h/l`/`tcvtrowps2phh/phl`/`tilemovrow`; each with `zmm,tmm,r32` and
  `zmm,tmm,imm8`; the first time EVEX allows a GPR `vvvv`, tmm `rm`, and `B64`; keys 96→**97**, attached to no
  model), forms 3487→**3499**, matrix 1203→**1219** (1195 byte-identical, 0 mismatch), audit counts unchanged
  (the probe template has no `zmm`+`tmm`).; Forty-first batch TC-224 / ADR-0164 closed the AVX-512 EVEX tail
  differences (6 moves opening register sources, vpalignr EVEX, variable-count shifts on xmm/m128, audit
  candidates 47→44); Forty-second batch TC-225 / ADR-0165 added the SHA512 / SM3 / SM4 instruction families
  (8 forms, with three new keys `sha512`/`sm3`/`sm4` attached to no model, audit candidates 44→**43**, success
  1234→**1235** on both sides); Forty-third batch TC-226 / ADR-0166 added the Intel RAO-INT instruction family
  (`aadd`/`aand`/`aor`/`axor`, 8 forms, with the new `rao-int` key attached to no model, audit candidates
  43→**39**, success 1235→**1239**); Forty-fourth batch TC-227 / ADR-0167 added NASM aliases (`movsxb`/
  `movsxw`/`movzxb`/`movzxw` fixed-width aliases, `salx`→`shlx`, `vbcstnebf16ps`→`vbcstnebf162ps` pure
  renames) and `movsxd r32`, forms 3519→**3520**, matrix 1263→**1278** (byte-identical 1254, 0 mismatch),
  audit candidates 39→**34**, success 1239→**1244**. Forty-fifth batch TC-228 / ADR-0168 closed 11 front-end
  candidates: 8 empty `d*` declarations, 1 empty `org`, and 2 standalone `o16`/`o32` prefix rows; three changes
  in `src/lang_asm.c` with zero changes to the encoding table or generated artifacts; matrix 1278→**1296**
  (1272 byte-identical, 0 mismatch), audit candidates 34→**23**, success 1244→**1255**, diagnostic call sites
  883→**881** (codes still 504). Forty-sixth batch TC-229 / ADR-0169 added three future-ISA entries:
  `urdmsr`/`uwrmsr` (SSE 0F38 F8, distinguished by F2/F3, `/s` and `/r` in opposite directions) and `vbitrev`
  (EVEX.M6:81/r.TFV, `vzx` at three widths + mask), with the new `avx512bmm` key (parents
  `avx512f,avx512vl`, attached to no model); forms 3520→**3523**, mnemonics 1704→**1707**, keys 101→**102**,
  matrix 1296→**1307** (1283 `same`, 0 mismatch), audit success 1255→**1258**, candidates 23→**20**,
  undecided 599. Forty-seventh batch, first entry TC-230 / ADR-0170 added the four APX
  `push2`/`push2p`/`pop2`/`pop2p` entries (EVEX map4, `NDD` + fixed `/6`/`/0`, `B1` fixing EVEX.b, `LIG`
  exempt from VL gating), with the new `apx` key and the generator/`parse_evex()` opened for map4; forms
  3523→**3527**, mnemonics 1707→**1711**, keys 102→**103**, matrix 1307→**1313** (1289 `same`, 0 mismatch),
  audit success 1258→**1262**, candidates 20→**16**. Correction: these six APX entries need only EVEX map4 +
  REX2, not map12. Forty-seventh batch, second entry TC-231 / ADR-0171 added `pushp`/`popp` under REX2 (new
  kind=12, payload=`08|reg[3]`, opcode `50|58+reg[2:0]`, with the disassembler opening class 4 to recognize
  `D5`), for R0–R15 only; mnemonics 1711→**1713**, forms 3527→**3529**, keys unchanged at 103, matrix
  1313→**1319** (1295 `same`, 0 mismatch), audit success 1262→**1264**, candidates 16→**14**. Forty-seventh
  batch, third entry TC-232 / ADR-0172 brought in EGPR `r16`–`r31`: `regs.dat` gained sixteen r64 names
  (`REGS[]` 212→**228**), map4's rm bit4 lands in P0 bit3 (not complemented), X3 is always 1, the REX2 payload
  extends to `18/19`, the disassembler allows `code > 15` only in an APX context, and the new `AS264` blocks
  "EGPR as memory base/index" (otherwise `emit_modrm()` emits only `code & 7` and silently mis-encodes);
  mnemonics/forms/keys unchanged, matrix 1319→**1330** (1306 `same`, 0 mismatch), audit 1264/14/599 unchanged
  (the template uses only R0–R15). Forty-eighth batch TC-233 / ADR-0173 added r16 destination forms of
  `movsx`/`movzx` (one `gpr16,rm16` row each for `0F BF`/`0F B7`) and removed the hardcoded rejection in
  `lang_asm.c` saying "the SDM has no r16,r/m16 form" (that assertion does not hold; the SDM, NASM, and the
  bytes agree), while also fixing the broken round-trip where `66 0F BF C3` decoded as `movsx eax, bx`; forms
  3529→**3531**, matrix 1330→**1340** (1316 `same`, 0 mismatch), audit 1268/10/599. The remaining 10
  candidates: default widths for `cvtsi2s*`/`vcvsi2s*` (4 entries, a decision tied to ADR-0122 D6's
  definition), x87 `fiadd`/`ficom` (2 entries, already registered as intended deviations), `bswap ax` /
  `lea eax,1` / `movabs eax,1` (3 entries where NASM relaxes or rewrites), and `jmpe` (1 real instruction
  `0F 00 /6`, unsupported by any CPU).
- **P9 object file output**: **fully complete**. ELF64 ET_REL, COFF AMD64 (`-f win64`, TC-053 / ADR-0045),
  and Mach-O x86-64 (`-f macho64`, TC-055 / ADR-0047) share one `LangObj` IR; the symbol `type` directive
  (TC-054 / ADR-0046) also landed.
- **P10 32-bit object file output**: **landed** (TC-056 / ADR-0048, 2026-11-19). `-f elf32` (ELF32 ET_REL,
  `Elf32_Sym` 16 bytes, `Rel` 8 bytes with a separate `.rel.*` section), `-f win32` (COFF i386, `DIR32`/
  `REL32`, no 8/16-bit relocations), and `-f macho32` (Mach-O i386, 28-byte header, `LC_SEGMENT` 56+68×N,
  addend written as 0). All three formats share one implementation with the ELF64/win64/macho64 writers
  (`coff_write(is64)` / `macho_write(is64)`). **The format forces the matching bit width**: the three 32-bit
  formats default to `bits 32` and error on `bits 64`. `[sym]` uses an absolute `disp32` at 32 bits
  (`mov eax,[g]` hits the `A1` moffs). 16-bit mode and 16-bit object files are still unsupported.
- **P11 3DNow!**: **landed** (TC-049 / ADR-0043, 2026-11-19). MMX landed with D6 (2026-11-17); 3DNow! uses a
  separate encoding kind `kind=10` (`0F 0F /r` followed by an AMD opcode suffix imm8), with `femms` and
  `prefetch` registered in the same batch, 26 mnemonics and 28 data rows. `pmulhrw` is verified against iced
  only (NASM 3.02 has dropped that entry).
- **P12 disassembler**: shares the single `insns.dat` source with the assembler (ADR-0053). **The first batch
  has landed** (TC-063, 2026-11-20): the legacy mappings (kind 1/2/3/4/5/7/8/9/10)
  plus the hand-written dispatch families (string instructions, `in`/`out`, the `0F 00`/`0F 01` descriptor
  group) all decode, and the two exits `tatum --disasm` and `tatum-dbg`'s `U` share one render function. The
  criterion is "the disassembly text reassembles to the same bytes with Tatum" — 522 unit-test assertions plus
  per-statement round-trip of 67 golden entries all green. **The first part of batch two, VEX, has landed**
  (TC-064, 2026-11-20): `C5`/`C4` prefixes, four `role` kinds (NDS/NDD/NDS3/no vvvv), `/s`, `L0`/`L1`/`L_AUTO`,
  `ib`, and strict `W` comparison; unit tests grew to 737, and a full scan of `test_lang_asm`'s 3116 sources
  raised round-trip successes from 959 to **1494**. **The second part, EVEX, has landed** (TC-065, 2026-11-20):
  the `62` four-byte prefix, 32 vector registers (the fifth bit from `R̄'`/`X̄`/`V'`), `disp8 × N` tuple
  compression (including `.TFV`), VSIB indices, five decorator classes
  (`{kN}`/`{z}`/`{1toN}`/`{rn-sae}`..`{rz-sae}`/`{sae}`), and arbitration for "register form and memory form
  share one encoding" (`form_rm_ok()`); unit tests **1019**, and the same scan script raised round-trip
  successes from 1494 to **2574** with the denominator unchanged at 2806, leaving only 1 non-round-trippable
  entry starting with `62` (`vfmadd132ss`'s cpu-gating ambiguity, see `design-disassembler.md` §8). **P12's
  three batches are closed here**; then **TC-066** (2026-11-20) did the first defect sweep: after
  characterizing all 133 round-trip mismatches one by one, **131 were real defects** (twelve legacy-mapping
  groups: `REX.W` not participating in form matching, `F2`/`F3` dual identity, mode-restriction flags not
  validated, fixed source-width words, `n1` immediates, x87 WAIT variants, no render branch for `cr`/`dr`/
  `sreg`, …), and after fixing them group by group **12** remained, all text-expressiveness boundaries
  (7 immediate selection, 4 `rip-rel`, 1 cpu gating, see the same document §8.1). Unit tests 1019 → **1455**.
  The scan methodology was corrected at the same time: the old script split byte fields on single spaces, so
  instructions longer than 8 bytes were truncated (`vgatherdps` and friends were misjudged as decode
  failures); the new script merges listing continuations, splits in groups of "≤8 bytes", and refuses to
  reconstruct bytes via `db` decomposition (which equals "not recognized"). Under the new methodology, of
  4622 statements: **2692** succeed, 12 fail, 1918 are data directives, and 3 fail source assembly. Numbers
  from the two methodologies are not comparable.
- **P13 language-side alignment items**: **settled** (TC-057 / ADR-0049, 2026-11-20). `%rotate`, `%00`, `%?`
  and string macro directives are **not included** in the lang front end: `#for` already covers `%rotate`'s
  main use (the `tokens` parameter splits on top-level commas and binds item by item), `#local` covers `%00`,
  and `%?` under a case-sensitive macro name always equals the declared name, while all three depend on
  `%+` token concatenation and `%imacro` matching, neither of which exists in lang. `syntax-v0.1.md` §10
  therefore has no TBD left; the same keywords in the preproc front end are unaffected, and reopening requires
  a new proposal + a new ADR.
- **P14 front-end memory**: **landed** (TC-038 / ADR-0037 text residency + TC-039 / ADR-0038 slice aliases).
  200k-line peak memory 159 MB → **74.3 MB** (−53%), now under 100 MB. The three `LangTok` copies and
  capacity doubling estimated at the time turned out to yield no benefit — the gain was entirely in
  "aliases", not "exact capacity" (the latter measured zero gain, ADR-0038 D2); the remaining floor is the
  statement nodes and the IR structures themselves, and compressing further needs a build-order rework, so
  it is deferred.
- **P15 interactive assembly front end**: **landed** (TC-061 / ADR-0052, 2026-11-20). A new executable target
  `tatum-dbg` (DOS DEBUG-style `A` mode): command set `A/D/O/B/W/Q/?`, default `bits 16` + `org 0x100`; each
  submitted line reassembles the whole buffer and echoes only the new statement's address and bytes, with
  error lines rolled back; per-statement bytes are exported by the assembler's new `LangAsmSpans` (not by
  parsing listing text). `U` (disassembly) landed with P12's first batch, and execution (`G`/`T`/`R`) is
  outside the project's positioning. The command reference is `../reference/tatum-dbg.md`.
- **P16 NASM compatibility (closed, 2026-11-25)**: the criterion is **artifacts byte-identical to
  `nasm -f bin|elf32|elf64`**, via the switch `--syntax=nasm` (the default dialect is unchanged character for
  character), with the decision in ADR-0074.
  - **Landed**: TC-108 lexing + basic directives (corpus 0 → 69/71); TC-109 the `struc` family (**71/71**,
    `KNOWN_GAP` cleared), matrix 67 entries / 58 valid in NASM / 52 byte-identical.
  - **Macro and preprocessor layer (TC-110–TC-117 done)**: on 2026-11-23, 130 probes were built from chapters
    5/6/7 of the NASM 3.02 manual (evidence in
    [`../comparison/nasm-macro-gap-2026-11.md`](../comparison/nasm-macro-gap-2026-11.md)), giving at
    registration time `same` 38 / silent `bytes_diff` 18 / `gap` 73. **TC-110 promoted it into a gate**
    (CTest `nasm_macro_matrix`, every case registered by actual class, Debug about 4.3 s); **after TC-111,
    136 entries: 63 `same` / 59 `gap` / 13 `diff`** (6 new entries pinning the new definitions, 19 registered
    items turning `same`); **after TC-112, 142 entries: 77 `same` / 51 `gap` / 13 `diff`**; **after TC-113,
    155 entries: 117 `same` / 24 `gap` / 13 `diff`** (sections 5.5 26→39 all `same`, 5.3 to 31/31, 5.14's
    `%!ENV` turning `same`); **after TC-114, 161 entries: 129 `same` / 17 `gap` / 13 `diff` / 2 `nasm_err`**
    (5.7's `%ifdirective`/`%iffile`, 5.12 `%note`, 5.13's three `%pragma`, and 5.14 `%line` all turning
    `same`); **after TC-115, 172 entries: 146 `same` / 11 `gap` / 13 `diff` / 2 `nasm_err`** (5.10 12/12,
    5.11 7/7);    **after TC-116, 176 entries: 166 `same` / 8 `gap` / 0 `diff` / 2 `nasm_err`** (6.x 21/21,
    `diff` to zero); **after TC-117, 186 entries: 183 `same` / 0 `gap` / 0 `diff` / 3 `nasm_err`** (7.x
    14/14, `gap` to zero). The batches are as follows, with **the acceptance of every card uniformly "the
    matching row in the macro matrix turns from `gap:`/`diff:` to `same`"**:

    | Card | Scope | Depends on |
    | --- | --- | --- |
    | TC-110 | **Done**: the macro matrix promoted into a gate (`tests/compare_nasm/nasm_macro_matrix.py` + `EXPECT` + CTest), with 91 gaps registered one by one | — |
    | TC-111 | **Done** (ADR-0075): single-line macro machinery `%[...]`, the `%?` family, `%,`, `%clear`, the `%defalias` family, `%idefstr`/`%ideftok`, `=`/`<>` comparison, commas and defaults/negative lengths in `%strcat`/`%substr`, and `f()` with one empty argument; 5.3 29/31 `same`, 5.4 7/7. Greedy `a+` turned 112 (the case is stuck on `%count`) | 110 |
    | TC-112 | **Done** (ADR-0076): `1+` greediness, unbounded `1-*`, `%{A:B}`/`%{A}` ranges, `%+N`/`%-N` condition codes, `%unimacro`, plus a fix to the `%0` definition under default filling (breaking); section 5.6 25/25 `same` | 111 |
    | TC-113 | **Done** (ADR-0077): the 26 preprocessor functions + the 26 `%is*()` predicates; along the way, `%define` formal-parameter declaration modifiers (`&`/`&&`/`!`) and greedy `a+`, `%!NAME`, and the sign definition of `%ifnum`; section 5.5 39/39 `same`, 5.3 to 31/31 | 111 |
    | TC-114 | **Done** (ADR-0078): `%ifdirective`/`%ifndirective` and `%iffile`/`%ifnfile` each as their own conditional kind, four matching `%is*()` entries, `%note` (preprocessor listing only), `%pragma` (`ignore`/`preproc`/`limit`, the rest silent), `%line` (reporting only), and the `%!` quoting form; `%limit`'s current/reset separated and maximum changed to 4294967295. 5.7 9/11, 5.12 1/1, 5.13 5/6 (1 `nasm_err`), 5.14 3/3. **`%ifusable`/`%ifusing` handed to TC-117** (answering 1 without `%use` would misreport capability, answering 0 would be a silent `diff`) | 110, 113 |
    | TC-115 | **Done** (ADR-0079): `%$`/`%$$` local names (falling back to a `..@<n>.` identifier when unmatched), `%pop name` case-insensitive and not popping on no match, anonymous `%push`/`%repl`, `%stacksize`/`%arg`/`%local NAME:SIZE` (copying NASM's built-in implementation, defining only `(register±offset)` macros and generating no code) | 111 |
    | TC-116 | **Done** (ADR-0080): the 27 `__?…?__` entries plus the date/time family plus a **`struc NAME, base` fix**, `alignb`, and `sectalign`; 6.x 21/21 same, `diff` cleared, new `AS248` | 111 |
    | TC-117 | **Done** (ADR-0081): `%use` plus `altreg`/`smartalign`/`fp`/`ifunc`/`masm`/`vtern`, and the `%ifusable`/`%ifusing`/`%isusable`/`%isusing` that only hold once `%use` is in place; 7.x 14/14, `gap` to zero | 112, 113, 114 |

    Ordering rationale: **110 must come first** (without the EXPECT table, every later card could flip another
    row from `same` to `diff` unnoticed); **111 second** (17 of the 18 silent wrong-byte entries are in this
    card); 113 touches only function dispatch and does not overlap the macro-engine changes of 111/112, so it
    can swap with them; 117 last (when actually landing it, `fp` was confirmed to depend on this card's new
    `floatize` built-in token; the `masm` package's `default rel` is only swallowed at load time and remains
    unimplemented on the user side, with the §4.2 gap table unchanged).
  - **Compatibility gaps filled**: TC-118 / ADR-0082 added `-f bin` multi-section alignment padding, clearing
    `diff:bin-section-align`; TC-119 / ADR-0083 added `default rel|abs`, with the matrix keeping the switch-
    back, explicit-override, and 32-bit positive cases; TC-120 / ADR-0084 added bracket-internal segment
    override `[es:di]` (the default dialect still reports AS029), with the matrix keeping disp/32-bit/far-
    indirect/`les` positives and the misplaced and conflicting negatives; TC-121 / ADR-0085 added
    `incbin "file"[, skip[, count]]`, reading the file in the assembly layer with `-I` fallback search, skip/
    count evaluated at layout time and non-negative, and `%ifdirective incbin` turning 1; `-M` not listing
    embedded files is a registered deviation;    TC-122 / ADR-0086 added type-less `global`/`extern` for
    `-f bin` (the default dialect still reports `AS155`, and a typed one reports `AS253`); TC-123 / ADR-0087
    added 8/16-bit floats for `db`/`dw`; TC-124 / ADR-0088 changed rounding to round-half-even (upper-bound
    midpoints clamped to maxfinite), with midpoint values byte-identical to NASM and the matrix `diff` cleared;
    TC-125 / ADR-0089 added object-format `global sym:type` (four ELF type words, COFF function only, Mach-O
    rejected), reusing ADR-0046's TypeDecl path and adding `AS255`; TC-126 / ADR-0090 added ELF's
    `wrt ..gotpc` (emitting `R_386_GOTPC` / `R_X86_64_GOTPC32` for non-PC-relative and `R_X86_64_GOTPCREL` for
    PC-relative), explicitly rejecting and registering narrow fields and same-family modifiers, and adding
    `AS256`; TC-127 / ADR-0091 added `-O<level>` (≥2 accepted without changing artifacts, a pure short
    option); **TC-301 / ADR-0213 completed the three `-O0`/`-O1` levels** (`-O0` does not shrink
    sign-extended imm8, `mov r64` goes movabs only, and `jmp` is always near while `jcc` may be short; `-O1`
    shrinks imm8 and makes all branches near; all 44 matrix entries use the same level on both sides);
    TC-128 / ADR-0092 added `wrt ..gotoff/..got/..plt/..sym` (relocation types, symbols, fields, and addends
    aligned with measured NASM 3.02 behavior; illegal format/width/context/symbol report `AS256`, and ELF32
    local `..plt` with `dq` and this family's modifiers are registered as a gap); TC-129 / ADR-0093 added ELF
    `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc` and Mach-O `private_extern` (one special word
    per symbol, a different word reporting `AS257`; COFF and cross-format words still `AS255`); TC-130 /
    ADR-0094 added Mach-O `%pragma macho subsections_via_symbols` (header flags `0x2000` plus disabling
    short-jump selection, with extra arguments reporting `PP104`).
  - **The remaining items are all registered intended deviations (listed separately in ADR-0074 §4.2, no
    further cards)**: 64-bit `es:`/`cs:`/`ss:`/`ds:` prefixes stay rejected (ADR-0031 D5, registered as
    `gap` in the matrix); `-f bin` early rejection of typed `global` (ADR-0086 D3); `wrt ..gotpc` narrow
    field rejection (ADR-0090 D6); `%pragma macho no_dead_strip` (3.02 always errors) and empty
    `%pragma macho` (3.02 crashes) get no semantics (ADR-0094 D5).
- **Ongoing items**: performance (group F leftovers), diagnostic quality, cross-platform verification.
  - **Cross-platform verification**: the **compiler dimension** is covered (TC-099 / ADR-0067 — clang-cl as
    the verification baseline, full tests and golden files byte-identical); the **operating-system dimension**
    (Linux/macOS) is still missing, the only half of the ongoing items never touched. Re-checked on
    2026-11-25: it cannot be done on this machine (`wsl.exe` is on the security policy blacklist, no docker,
    no remote Linux host), so it needs an environment first, and then a card per "add POSIX branches
    to CMake + byte-identical golden files".
  - **Diagnostic quality closed** (TC-073…084, ADR-0056 `0.2` + 0057 / 0058 / 0059): the code space
    `<two-letter prefix><three-digit number>` landed in full, **442 codes / 641 call sites all carrying a
    code**, all 11 prefixes have instances, and code-less output paths are deleted; `warning`/`note` can be
    suppressed by code or prefix (`error` cannot be suppressed, `--show-suppressed` tallies by matched code at
    the end), and `--disasm` and `tatum-dbg` each have their own prefixes and sinks. The diagnostic system
    **has no known to-dos**; per-file suppression **stays undone** — Tatum compiles one file at a time, so
    suppression is already per-file granularity. Two entries were added on 2026-11-22 (ADR-0068): the two
    `--number-overflow` tiers at the narrowing point (new code `AS241`, warning level, suppressible) and a
    unified character-constant escape definition (new code `EX055`), with the code space going 440 → 442 and
    call sites 635 → 641.
  - **Memory safety partly landed** (TC-072 / ADR-0055 + **TC-099 / ADR-0067**): an ASan build via
    `-DTATUM_SANITIZE=address` plus the deterministic mutation fuzz in the CTest case `fuzz_smoke` (from
    TC-085 on, **both exits are hit**: 2/3 assembly, 1/3 disassembly), and measurement shows ASan coexists
    with this machine's static CRT; **stress baselines added** (TC-086, source text ×19 + a 9.7 MB floor,
    disassembly ×2, 9.9 MB within the `%rep` ceiling); **UBSan added** (clang-cl verification tree +
    `-fsanitize-trap=undefined` trap mode, all 262 cases never triggering, at the cost of no source line
    attribution). **Still missing**: libFuzzer's coverage guidance (**the runtime is there** — both clang and
    MSVC ship `clang_rt.fuzzer*`, what is missing is an in-process harness; re-checked 2026-11-25:
    `~/tools/llvm/c` has `clang_rt.fuzzer{,_no_main}-x86_64.lib`, and a harness can feed `run_pipeline` via
    `tmpfile()`), and leak detection (Windows ASan has no LSan).
  - **Diagnostic positions (TC-131 / ADR-0095, TC-133 / ADR-0097, TC-134 / ADR-0098, 2026-11-25)**: the
    default front end's lang-stage diagnostics now report source coordinates (all of `AS…`/`PA…`/`EX…`), and
    errors inside `%include` report the included file; TC-133 brought `LX001`–`LX004` into the same scheme
    (a silent pre-scan builds an early table before lexing, then the official table from ADR-0095 is restored
    after). TC-134 completed NASM's "`… from macro 'x' defined
    here`" annotation (new code `PP105`, pointing from outer to inner at the line in each macro body that
    actually produced or forwarded the
    diagnostic; the `#def` suffix goes through `%line` without changing the chain), closing ADR-0095 D5's gap.
    The double-scan cost for `%line` inputs has been quantified (ADR-0097 §7); if over-long input becomes a
    hotspot, build the table incrementally under a new card.
  - **Preprocessor input (TC-132 / ADR-0096, 2026-11-25)**: `--read-buffer <N>` (config key `read-buffer`)
    keeps the original line-based `fgets` path at `N=0` and uses a ring-stream reader at `N>0`, doubling
    capacity when full without hitting a newline. The two paths coexist long-term, and any future change to
    input semantics must hold "byte-identical in both modes". The benchmark
    `tools/bench/preproc_read.py` (not in CTest) shows only ±1% versus `N=0` on the Release / 71-file corpus
    and within ±7% on synthetic corpora, with no evidence of general speedup, so the default is unchanged.
    Sources containing NUL are out of scope (ADR-0096 D5).
  - **Performance**: the disassembler's four tiers went through TC-087…090 (locating) → TC-097 (attribution)
    → **TC-098 / ADR-0066 close-out**: roundtrip **11.3 MB/s** / known-repeat **21.4** / random **8.5** /
    prefix-dense **123.1**, at 3.47–5.59 M lines/s (before: 4.4 / 6.6 / 3.1 / 12.4 and 1.22–1.80 M). The
    criterion is the new **NFR-08** (`bench_disasm.py` four tiers + `--shapes`, Release median, **no CI
    threshold**, text byte-identical). The 4–6× gap in the group-extension family was absorbed by TC-090's
    flat `form_def` lookup, and **no second hotspot hides behind it** (`design-disassembler.md` §8.5/§8.6;
    §8.4 attributed the gap to `render_kind4`, which the isolation experiment overturned). Going further
    first requires arguing that "output volume is itself the cost" — **establish the requirement before
    touching it**.
  - **`lang` front-end macro/`#expr` name hashing (deferred — ADR-0035 D4)**: a linear scan over the
    typical few dozen macro definitions is negligible, so hashing `MacroDefNode`/`ExprDefNode` lookups
    waits for measurements on a huge macro library before it is opened.
  - **MASM dialect constructs (Complete — B1–B6, ADR-0231/0236/0237)**: the constructs the first
    batch (ADR-0217 D4) deferred are now implemented across six batches — macros/conditional assembly
    (`MACRO`/`ENDM`, `IF`/`ELSEIF`/`ENDIF`, `REPT`/`IRP`/`IRPC`/`WHILE`), `INCLUDE`/`INCLUDELIB`,
    `.MODEL` and the simplified segments, `STRUCT`/`UNION`/`RECORD`/`TYPEDEF`, `PROC` parameters/`LOCAL`/
    `INVOKE`, plus HLL control flow, `OPTION` switches and ML64 `PROC FRAME`/SEH. Remaining are the
    ADR-0231 D7 non-goals: `PROLOGUE`/`EPILOGUE` user macros, `INVOKE` float/struct arguments,
    `windows.inc`-level header compatibility, and OMF CodeView `/Zi` debug info.
- **`o64` standalone prefix (recorded 2026-12-17; after P28; **Complete — TC-398 / ADR-0249**, 2026-12-18)**:
  replace the temporary `sysretq` alias with the NASM-family `o64` prefix statement, a sibling of the
  existing standalone `o16`/`o32` lines (TC-228 / ADR-0168), so `bits 64` + `o64` + `sysret` emits
  `48 0F 07` without a non-SDM mnemonic. Landed as: `o64` maps to REX.W (`0x48`), legal only in 64-bit
  long mode (`AS185` under `bits 16`/`bits 32`), standalone `o64` emits `0x48`, and `o64 sysret` emits
  `48 0F 07`; the `O64OK` form flag limits `o64` to explicitly marked FIXED rows so `48 90` still
  disassembles to `xchg rax, rax`; `sysretq` is retired (reports `AS121`). Scope bound (ADR-0249 D3):
  no width-rewrite generalization for operand-typed forms, and `o16`/`o32` prefix-modifies-instruction
  stays deferred (ADR-0168 §4). NASM 3.02's standalone `o64` still panics, so the matrix covers only
  the `o64 sysret` byte match.

## 13. Phase P23: `matum` Full-Chain Self-Hosting Support (M1–M4)

> Goal: enable `matum` to pass its full test suite and reach Stage 1 → Stage 2 → fixed-point
> self-hosting using `tatum` + `tatum-link` + `tatum-ar` without MSVC `ml64.exe`, `link.exe`,
> `lib.exe`, or (after M2) Windows SDK `.lib` import libraries.

| Batch | Scope | Level | Acceptance Criteria |
| --- | --- | --- | --- |
| **M1** | End-to-end self-hosting & diagnostic closure: run `matum` `bootstrap.ps1 -Toolchain tatum` and full `test.ps1` categories under `MATUM_TOOLCHAIN=tatum`; log & fix any assembler/linker bugs (cross-repo issues via `.ai/inbox/`) | L0/L1 | `bootstrap.ps1 -Toolchain tatum` completes Stage 1 → Stage 2 with `stage1.asm == stage2.asm`; zero regressions across `matum` test categories |
| **M2** | SDK-free Windows DLL / `.def` imports: audit and complete direct system DLL export parsing (including forwarded exports) in `src/link/link_import.c`, plus `.def` / COFF import support if needed | L1/L2 | `tatum-link` links `matum` `stage2.exe` and test binaries using system DLLs without Windows SDK `LIB` `.lib` files |
| **M3** | COFF64 / PE32+ & SEH runtime hardening: audit `IMAGE_REL_AMD64_*` (`ADDR32NB`/`SECREL`/`SECTION`), large-object section merging, and `.pdata`/`.xdata` Exception Directory emission in `link_coff.c` / `link_pe.c` | L1 | Debug & Release `ctest` pass; SEH unwind and cross-section relocation tests cover `matum`-scale objects |
| **M4** | Regression matrix & documentation sync: distill representative MASM/COFF64/PE32+ patterns from M1–M3 into `tests/` unit and Golden cases; synchronize EN/ZH docs | L0 | All doc gates (`check_docs.py`, `doc_version.py --check`, `gen_ai_index.py --check`) and Debug/Release `ctest` pass |

## 14. Phase P24: `matum` Advanced Self-Hosting & Multi-Module Support (M5–M8)

> Goal: upgrade `tatum` from single-object x64 self-hosting to multi-module/static-library builds,
> full large-frame SEH, and 16-bit `rom8086` coverage. **Windows platform work (M5 → M6 → M8) runs
> first; M7 (Linux/macOS host verification) is deferred until an external Linux/macOS environment is available.**

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | --- | --- |
| **M5** | COFF `.lib` static archives & import libraries: `tatum-link` PE mode reads COFF `.lib` (`!<arch>\n` 1st/2nd linker members, `//` longnames, on-demand COFF `.obj` pull, and short-import headers); `tatum-ar` (`src/ar/`) packs/maintains COFF `.lib` (`r`/`d`/`t`/`x`) | L2 (ADR required) | `tatum-ar` packs `-f win64`/`win32` COFF `.obj`s into `.lib` consumed by `tatum-link -l` identically to direct `.obj` linking; standard COFF import `.lib`s link cleanly; Debug/Release `ctest` pass |
| **M6** | Multi-module COFF64 COMDAT & large-frame SEH: `link_coff.c` supports `IMAGE_SCN_LNK_COMDAT` selection; `lang_asm_masm_proc.c` emits `UWOP_ALLOC_LARGE` (`.ALLOCSTACK > 128`), `.SAVEREG`, and `UWOP_SET_FPREG` (`.SETFRAME`); audit `link_pe.c` 96-section limit | L1 | Multi-`.obj` COMDAT merge unit tests and large-frame `PROC FRAME` runtime `RtlLookupFunctionEntry` E2E tests pass; Debug/Release `ctest` pass |
| **M7** | Cross-platform self-hosting (Linux ELF64 / macOS Mach-O 64): open/align non-Windows target paths, complete CMake POSIX branches, and verify `elf64_e2e`/`macho64_e2e`/`elf32_e2e` on real Linux/macOS hosts | L2 (ADR required) | **Deferred** (pending Linux/macOS host; Windows M5/M6/M8 prioritized) |
| **M8** | `matum` `rom8086` 16-bit alignment & regression close-out: cross-check `tatum --syntax=nasm -f bin` on `matum/tests/rom8086` (via `.ai/inbox/`), add P24 regression cases, and sync EN/ZH docs | **Complete (`TC-377`)**: all 14 `matum` `rom8086` cases pass under `tatum --syntax=nasm -f bin` + Bochs (`14/14 PASS`), `test_rom8086_64k_bios` added, EN/ZH docs synced |

## 15. Phase P25: `matum` Self-Hosting Hardening & MASM/Win64 Gap Closure (M1–M3)

> Goal: close any remaining MASM/COFF64/PE32+ gaps uncovered by `matum` OS/kernel/multi-module
> testing, keep `tatum.hexminds.com` synchronized, and harden multi-module `.lib` and large-frame
> SEH linking.

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | --- | --- |
| **M1** | Downstream verification & docs site sync: run `matum` `bootstrap.ps1 -Toolchain tatum`, SDK-free linking, and full test suites against `build-release/bin/Release/` (`TC-376`–`TC-378`); deploy updated docs to `tatum.hexminds.com` | L0 | **Complete (`TC-381`)**: Release rebuilt with `TC-379`; `matum` HEAD exported to a temp copy (zero-write): L1 bootstrap fixed point `stage1.asm == stage2.asm` (`14553AE1…`), L2 12/12 modules fixed point, SDK-free `-L C:\Windows\System32 -l kernel32` link `rc=0` with identical hash, full suite **326/326** across 32 categories; docs site rebuilt and deployed |
| **M2** | MASM x64 system/kernel instruction & directive audit: audit `--syntax=masm -f win64` for system/privileged instructions (`lgdt`/`lidt`/`ltr`/`invlpg`/`rdmsr`/`wrmsr`/`mov cr*`/`sysret`) and `EXTERNDEF`/`ALIGN`/struct/multi-module symbol boundaries; fix and add regression tests | L0/L1 | **Complete (`TC-379` / ADR-0239)**: all named targets already supported; `(type PTR [mem]).field` gap fixed; Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 and `check_insn_tables.py` pass |
| **M3** | Multi-module `.lib` / COFF64 linker stress & edge-case coverage: add mixed `.obj` + static `.lib` + import `.lib` linking, large-scale SEH `.pdata`/`.xdata`, and symbol-table edge cases (`tatum-ar` / `tatum-link`) | L0/L1 | **Complete (`TC-380`)**: added multi-function SEH `.pdata` / COFF long-name / dual-lib tests to `test_link_coff` / `test_link_pe` / `pe64_e2e`; Debug/Release ctest 308/308, all doc and budget gates pass |

## 16. Phase P26: Bare-Metal ELF Kernel Linking (M1–M2)

> Goal: let `tatum-link` produce static ELF kernel images for bare-metal and high-half targets
> (`matum` T-19 ②): overflow-safe base addresses, VMA/LMA separation, and — only if a consumer
> needs it — a light linker script.

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | --- | --- |
| **M1** | Bare-metal / high-half ELF kernel linking: width-aware overflow guard on `--image-base` / `--lma-base` (`LK008`), new `--lma-base` VMA/LMA split for static ELF (`PT_LOAD` `p_paddr = lma_base + offset`, `p_vaddr` unchanged), regression lock for high-half `--image-base`, all-host structural E2E checks | L2 (ADR required) | **Complete (`TC-382` / ADR-0240)**: high-half `--image-base 0xFFFFFFFF80100000` verified and locked; base wrap at `0xFFFFFFFFFFFFF000` and LMA overflow report `LK008`; `--lma-base` rejects non-ELF/dynamic/invalid values with `LK009`; `test_link_elf` 117/117, `elf64_e2e` structural all-host PASS, Debug/Release ctest -E "^web_demo_smoke$" 308/308 |
| **M2** | Light linker script / custom section names and ordering (kept as an outlook; starts only on a consumer need) | L2 (ADR required) | **Not started** — review trigger ADR-0240 §5 |

## 17. Phase P27: Modern `lang` Frontend Completion (M1a–M5)

> Goal: upgrade `--frontend=lang` into a complete modern human-authored assembly frontend aligned
> with the `matum` ecosystem (`#import` + `::` static namespaces, full macro traceback, operand
> semantic contracts) while keeping `--syntax=nasm`/`masm` drop-in compatible for `matum` backend
> interchangeability and introducing no Package manifests or assembly symbol mangling. Each batch
> ends with its own commit after passing Debug/Release `ctest` and all repository gates.

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | --- | --- |
| **M1a** | Multi-file `#include "<path>"` AST-level fragment embedding (`-I` search, `--max-include`, shared `LangPool`, `owned=true` child tokens), per-statement `LangIrStmt.file` attribution (`lang_asm` / `-l` / `-g`), and `--frontend=lang -M` Makefile dependency output | L2 (`ADR-0241`) | **Complete (`TC-384` / `ADR-0241`)**: parser/exec/CLI/listing/dep tests + Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 pass |
| **M1b** | `LANG_TOK_SCOPE` (`::`) in `tools/lexer-dfa.json` and `lang_lexer`, plus `#import "<path>" [as alias]` (idempotent, cycle-checked, declaration-only guardrail, isolated read-only namespace, `home_scope` lexical closure) | L2 (`ADR-0241`) | **Complete (`TC-385` / `ADR-0241`)**: `check_lexer_dfa.py` + C/JS diff, namespace/closure/guardrail tests (`test_lang_lexer` 330, `test_lang_parser` 322, `test_lang_exec` 150, `TestLangImportNamespaces` 5/5) + Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 pass |
| **M2** | `LangIrStmt` `#macro` expansion-chain pool (`LangExpNode` / `exp_id`), propagating `#macro` call/def stacks into `lang_asm` diagnostics, `-l` listings, and `-g` line tables alongside `%line` `LangSrcMap` | L2 (`ADR-0242`) | **Complete (`TC-386` / `ADR-0242`)**: `LangExpNode`/`LangIr.exp_pool`/`LangIrStmt.exp_id`, `lang_asm` `EX015`/`PP105` notes, `-l` `#name (file:line)` chains (8-level cap), shared `lang_ir_debug_line` DWARF/CodeView resolver; `test_lang_exec` 174, `test_lang_asm` 14899, `TestLangMacroExpansionChain` 4/4 + ELF/CodeView row tests; Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |
| **M3** | Operand semantic parameter categories (`reg` / `mem` / `imm`) and compile-time predicates (`is_reg` / `is_mem` / `is_imm`) reusing read-only `lang_cpu_tables` | L2 (`ADR-0243`) | **Complete (`TC-387` / `ADR-0243`)**: shared `lang_operand_classify()` as single source of truth for both parameter binding and predicates, `reg`/`mem`/`imm` macro-only categories (`PA026`, `EX064`–`EX066`, verbatim `LVAL_TOKENS` substitution), raw-token-capturing `is_reg`/`is_mem`/`is_imm` (`EX067`), segment-register helper; `test_lang_parser` 396, `test_lang_exec` 296, `TestLangOperandCategories` 5/5; 583 codes / 1555/1555; Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |
| **M4** | Optional controlled hygienic identifier synthesis (`#ident(...)`, triggering `ADR-0049` §5 review) | L2 (ADR required) | **Closed (`ADR-0244`, decision-only)**: not included — `#local` + `#for` covers per-expansion names, the per-iteration case has no consumer (matum corpus: zero `%+`/`%%`/`&`/`LOCAL`), and the full design is frozen in ADR-0244 Appendix A with review triggers; zero code/test change |
| **M5** | Infrastructure optimization: single-definition `.c` tables for `lang_insn_tables`/`lang_cpu_tables`, in-memory `SBuf` `preproc → lang` pipeline eliminating the temp file (early quiet lex pass retained — see below), and expansion statement cap | L1 | **Complete (`TC-388`)**: `lang_cpu_tables.{c,h}` / `lang_insn_tables.{c,h}` split into one definition per table + `extern` header (`check_insn_tables.py` byte-checks both `.c`/`.h`), `PP.out_mem` + `run_stream_into(..., SBuf*)` + new `lang_run_text()` remove `tatum_tmpfile_near()` from the pipeline, `LangIr.max_stmts` (`LANG_IR_MAX_STMTS`, 10,000,000) + `EX068` + `exec_list()` stop; the early quiet lex pass is **retained** because it is the only remap mechanism for lex-stage `LX…` diagnostics with `%line` markers (existing LX-coordinate guard cases); `test_lang_exec` 305, 584 codes / 1554/1554; Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |

## 18. Phase P28: OS Kernel & User-Mode Shell Toolchain Enablement (M1–M5)

> Goal: close the remaining five toolchain gaps needed for `matum` T-20–T-22 (practical x86-64 OS
> kernel with PMM/VMM/high-half/multitasking + standalone Ring-3 command-line Shell). Detailed
> specifications, contracts, verification plans, and AI handoff protocol live in
> [`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md).

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | :---: | --- |
| **M1** | 64-bit OS privileged instruction fill: `sysretq` (`FIXED.m64.480F07`) + audit of 64-bit FPU/XSAVE forms (`fxsave64`/`fxrstor64`/`xsave64`/`xrstor64`) | L1 | **Complete** (`TC-390`): `sysretq` registered as `48 0F 07` (64-bit only), all eight FPU/XSAVE 64-bit rows audited, `xrstor64` test gap closed — `sysretq` was the temporary exception and is retired by `TC-398` / ADR-0249 in favor of the `o64` prefix |
| **M2** | `tatum-link` linker-synthesized boundary symbols (`__image_start`, `__text_*`, `__rodata_*`, `__data_*`, `__bss_*`, `_end`, `__kernel_end`) with `PROVIDE` override semantics | L2 (ADR required) | **Complete** (`TC-391` / ADR-0245): resolved after layout for static ELF and COFF→PE; user definition wins; zero-length ranges; no CLI, no new code |
| **M3** | `tatum-link` flat binary output (`--oformat=binary`) & light section ordering (`--section-first`; `--keep-section` deferred per ADR-0246 D5), closing P26-M2 / ADR-0240 §5 | L2 (ADR required) | **Complete** (`TC-392` / ADR-0246): `--oformat=binary` for static ELF64/ELF32 & COFF64/COFF32 lays out `.text`→`.rodata`/`.rdata`→`.data`→`.bss` from `--image-base` (default 0), omits `.bss` bytes, resolves ADR-0245 boundary symbols, and rejects `-l`/`--dynamic-linker`/Mach-O/OMF/`--subsystem`/`--lma-base` with LK009; `--section-first` forces a named section (e.g. `.multiboot`) to file offset 0 |
| **M4** | `tatum-link` ELF64 `.symtab`/`.strtab` emission and DWARF `.debug_*` passthrough/relocation for QEMU + GDB source-level kernel debugging | L2 (ADR required) | **Complete** (`TC-393` / ADR-0247): opt-in `-g`/`--emit-symtab` emits a merged `.symtab`/`.strtab` and non-alloc relocated `.debug_*` for static ELF64; default output byte-identical; `-l`/ELF32/PE/Mach-O/OMF/binary rejected with LK009 |
| **M5** | ELF64 `.a` static archives in `tatum-ar` (`ar_elf.c`) and on-demand member pulling in `tatum-link` (`libuser.a` for Ring-3 Shell & user apps) | L2 (ADR required) | **Complete** (`TC-394` / ADR-0248): `tatum-ar` accepts ELF64 `ET_REL` members and writes GNU/SVR4 archives (single `/` index, `//` `name/\n` long names, `name/` or `/offset` fields; mixed kinds `AR008`); `tatum-link -l` on static ELF64 falls back from `.so` to `lib<name>.a`, pulls only referenced members to a fixed point (`LK014`/`LK030`), output equals direct link; diagnostics descriptions generalized, no new codes |

## 19. Phase P29: OS Kernel & Ring-3 Shell Joint Delivery — Tatum-Side Support & Coordination (M1–M3)

> Goal: support `matum`'s joint delivery of an x86-64 OS kernel + Ring-3 Shell (its `T-19c`–`T-22b`)
> without owning the OS/Shell code. Detailed specifications, the slice↔capability reconciliation
> matrix, and the AI handoff protocol live in
> [`p29-os-kernel-shell-support.md`](./p29-os-kernel-shell-support.md). P28 delivered the toolchain
> capabilities; P29 reconciles, evidences, and regression-guards them, and defines how new
> toolchain gaps are taken in.

| Batch | Scope | Level | Status / Acceptance Criteria |
| --- | --- | :---: | --- |
| **M1** | Cross-repo capability reconciliation & completion receipts: maintain the slice↔capability matrix and write receipts to `matum/.ai/inbox/` for satisfied requests (first: `T-19e` high-half / ELF64 freestanding linking) | L0 | **Complete (`TC-395`)** 2026-12-18: `T-19e` receipt written to `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md`; `p29-os-kernel-shell-support.md` §1.1 matrix synced; no `matum/` path touched outside that receipt |
| **M2** | Downstream-consumption regression guard: audit P28 e2e/unit coverage against the exact `matum` link shapes (multi-`.o`, high-half, flat-binary, `.multiboot`-first, boundary symbols, `.a` pull); add one consolidated fixture only if a shape is uncovered | L0/L1 | **Complete (`TC-396`)**: per-shape verdicts recorded in `p29-os-kernel-shell-support.md` §1.1.1; one consolidated fixture added to `tests/link/bin_e2e.py` (multi-`.o` + high-half + `.multiboot`-first + boundary symbols); the `.a`-pull + flat-binary combination is N/A (`LK009`, ADR-0246 D2, §10 deviation); no new CLI; Debug/Release `ctest` green |
| **M3** | Toolchain-gap intake & standby batch protocol: `matum/.ai/inbox/` request → triage → L1 task card or L2 ADR + task card → new `P29-Mxx` batch → receipt; standby candidate list with no committed batch numbers | L0 | **Complete (`TC-397`)** 2026-12-18: §3.3 review passed — intake chain complete, standby list carries no committed batch numbers; §1/§19 + status + log synced; docs only |
