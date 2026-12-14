---
title: "Scalar `vreduce*`/`vrndscale*` become three-operand NDS, closing the omitted middle operand of scalar `vgetmant*`/`vgetexpsh`"
adr_id: ADR-0193
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0193 Scalar `vreduce*`/`vrndscale*` become three-operand NDS, closing the omitted middle operand of scalar `vgetmant*`/`vgetexpsh`

- **Status**: Accepted (2026-12-02 the user asked to "continue development"; scope = D1–D4 of this
  ADR and TC-256; revises the sentence "`vreduce*`/`vrndscale*` are still two-operand" in ADR-0192
  §5 negative, and the vvvv-reserved convention of ADR-0140 (TC-197) for `vreducesh`/`vrndscalesh`)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `tools/insns.dat`, `tools/xref_access.dat`,
  `src/lang_insn_tables.h` (regenerated), `tests/`, `docs/`; the operand signature and encoding
  of six existing data rows change (the old three-operand spelling no longer produces bytes),
  and four scalar rows gain `NOOPT` (narrowing the NASM dialect's omitted-middle expansion)
- **Related**: ADR-0192 (the three-operand fix for `vgetexpss/sd`; this batch
  completes the same class), ADR-0140 (first registration of the FP16 reduce/scale
  two-operand convention), ADR-0131 (first registration of scalar `vgetmant`),
  ADR-0074 D3 (NASM may omit operands), ADR-0065 D2 (xref access classification)

## 1. Background and problem

`vreducess/sd`, `vrndscaless/sd` and the FP16 `vreducesh`/`vrndscalesh` have been modelled
as **three-operand** (destination, source, imm8) since registration, with EVEX.vvvv reserved:

```
vreducess   xmm,xmm/m32,imm8  EVEX.LIG.66.0F3A:57/r+ib.T4
vreducesh   xmm,xmm/m16,imm8  EVEX.LIG.NP.0F3A:57/r+ib.T2
```

But the SDM's `VREDUCESS`/`VREDUCESD`/`VREDUCESH` and `VRNDSCALESS`/`VRNDSCALESD`/`VRNDSCALESH`
are all **three-operand NDS**: `xmm1, xmm2, xmm3/m32|m64|m16, imm8`. The
old convention pinned vvvv to 1111, meaning the third operand was always
`xmm0`; when the source text said `xmm1` the result silently switched sources.
This is the same wrong modelling as `vgetexpss/sd` before the TC-255 fix.

The same measurement round also found a deviation in the opposite direction: the data rows of
`vgetmantss/sd/sh` and `vgetexpsh` are already correctly written as three-operand NDS, but they carry no
`NOOPT`. The `--syntax nasm` omitted-middle expansion silently pads `vgetmantss xmm0, xmm1, 3` into `xmm0,
xmm0, xmm1, 3`, while NASM 3.02 clearly rejects the two/three-operand shorthand for these instructions.

## 2. Evidence

**SDM**: the operand tables of the six reduce/round scalars are all three register positions plus imm8, and
the encoding carries the NDS attribute that writes `xmm2` into vvvv; the tuple is `ss→T4`, `sd→T8`, `sh→T2`.

**NASM 3.02 (`-f bin`, `bits 64`)**:

| Source | tatum before | NASM 3.02 |
| --- | --- | --- |
| `vreducess xmm0, xmm1, xmm2, 3` | `AS081` (expects 3) | `62 F3 75 08 57 C2 03` |
| `vreducess xmm0, xmm1, dword [rax], 3` | `AS081` | `62 F3 75 08 57 00 03` |
| `vreducesd xmm3, xmm4, xmm5, 2` | `AS081` | `62 F3 DD 08 57 DD 02` |
| `vrndscaless xmm0, xmm1, xmm2, 1` | `AS081` | `62 F3 75 08 0A C2 01` |
| `vrndscalesd xmm3, xmm4, xmm5, 4` | `AS081` | `62 F3 DD 08 0B DD 04` |
| `vreducesh xmm0, xmm1, xmm2, 3` | `AS081` | `62 F3 74 08 57 C2 03` |
| `vrndscalesh xmm0, xmm1, word [rax], 1` | `AS081` | `62 F3 74 08 0A 00 01` |
| `vgetmantss xmm0, xmm1, xmm2, 3` | already accepted | `62 F3 75 08 27 C2 03` |
| `vgetexpsh xmm0, xmm1, xmm2` | already accepted | `62 F6 75 08 43 C2` |

**Omitted middle operand (`--syntax nasm`)**:

| Source | tatum before | NASM 3.02 |
| --- | --- | --- |
| `vreducess xmm3, xmm4, 3` | `62 F3 7D 08 57 DC 03` (vvvv=0) | `62 F3 65 08 57 DC 03` (vvvv=3) |
| `vrndscaless xmm3, xmm4, 1` | `62 F3 7D 08 0A DC 01` (vvvv=0) | `62 F3 65 08 0A DC 01` (vvvv=3) |
| `vgetmantss xmm0, xmm1, 3` | `62 F3 7D 08 27 C1 03` (vvvv=0) | rejected |
| `vgetexpsh xmm3, xmm4` | `62 F6 65 08 43 DC` (vvvv=3) | rejected |

For reduce/round the shorthand is a legal "destination doubles as the middle source" on the NASM side, and after omission
vvvv should take the **destination register**; the old rows kept vvvv at 0, which coincides only when the destination happens
to be `xmm0`. `vgetmant*`/`vgetexpsh` are the opposite case: NASM offers no such shorthand, so tatum should not invent one.

## 3. Decision

**D1 — Change the six reduce/round scalars to four-operand NDS, without `NOOPT`.** `vreducess/sd`
and `vrndscaless/sd` become `xmm,xmm,xmm/m32|m64,imm8`, and `vreducesh`/`vrndscalesh`
become `xmm,xmm,xmm/m16,imm8`; the encoding spec gains `NDS` and the rest (capability
key, tuple, pp, W) is unchanged. They are not marked `NOOPT`, so the NASM dialect's
omitted-middle expansion keeps working: the expansion copies the destination into the
second operand, vvvv is then the destination, and the bytes match NASM's shorthand.

**D2 — Add `NOOPT` to `vgetmantss/sd/sh` and `vgetexpsh`.** These four are already
three-operand NDS; with `NOOPT` the omission expansion does not apply, so under `--syntax
nasm` the shorthand is rejected by the operand-count diagnostic, matching NASM's
acceptance surface. `vgetexpss/sd` were already marked by ADR-0192 and are untouched here.

**D3 — Change the six xref entries to `- - r -`.** The second operand is an NDS register source
and the third operand is the position that can access memory; the trailing imm8 is `-`. The xref of
`vgetmant*`/`vgetexpsh` is already the four/three-position `-`/`r` combination and does not change.

**D4 — The disassembler follows the data rows automatically.** Reduce/round now render three
register positions; the old bytes (vvvv=0) re-decode as an `xmm0` source and round-trip
unchanged. No hand-editing of generated tables; `src/lang_insn_tables.h` is merely regenerated.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Keep the old three-operand spelling as a compatibility alias while also accepting four | The old bytes semantically mean vvvv=0, so a user writing `xmm1` gets `xmm0`; keeping it would fossilise the silent wrong source into the contract. Neither the SDM nor NASM accepts it. |
| Mark the six reduce/round rows `NOOPT` as well | NASM **accepts** the "destination doubles as the middle source" shorthand for these and the expanded bytes are byte-identical; marking `NOOPT` would reject a legal NASM spelling and create a new difference. |
| Change only the data rows and leave `vgetmant*`/`vgetexpsh` unmarked | The NASM dialect would silently pad a shorthand that does not exist into an xmm0 source; the matrix cannot be registered as `same` and only a hidden difference would be left behind. |
| Split into two ADRs/batches (reduce fix, NOOPT closure) | Both share one root cause (the operand model and the omittable mark); batching is what lets the matrix and the docs align at once, and splitting would leave two classes of difference in the intermediate state. |

## 5. Consequences

**Positive**

- The six reduce/round instructions agree with the SDM/NASM three-operand convention
  and no longer produce the wrong code that silently replaces the source with xmm0;
- The NASM dialect's legal shorthand keeps working, and after omission
  vvvv takes the destination register, with bytes identical to NASM;
- The acceptance surface of `vgetmant*`/`vgetexpsh` aligns with NASM;
- No new mnemonic, capability key, type word, diagnostic code or encoding kind;
  the change touches only the data rows, the xref entries and the generated table.

**Negative**

- In the default dialect the three-operand old spelling of the six reduce/round instructions changes from accepted to rejected and the
  four-operand one from rejected to accepted, a language-visible behaviour change (already handled via an ADR and task card under L2);
- Under `--syntax nasm` the shorthand of `vgetmant*`/`vgetexpsh` changes from accepted to rejected;
- The old bytes still decode (the third operand renders as `xmm0`) and round-trip, so existing binaries are not broken.

## 6. Review triggers

- The SDM revises the operand tables or NDS attribute of the six instructions;
- NASM changes the shorthand acceptance surface of reduce/round, or the shorthand of `vgetmant*`/`vgetexpsh`;
- The disassembler's rendering rule for vvvv=0 is adjusted (it affects the text of old bytes).

## 7. Grounds

- Status quo: the six reduce/round rows and the four `vgetmant*`/`vgetexpsh`
  rows in `tools/insns.dat`, the matching entries in `tools/xref_access.dat`,
  and the TC-048/TC-197/TC-203/TC-204 cases in `tests/unit/test_lang_asm.c`.
- Evidence: NASM 3.02 `-f bin`
  (`%TEMP%/tc256_probe/*.asm`, not committed); bytes in §2.
- Objects closed: "`vreduce*`/`vrndscale*` are still two-operand" in
  ADR-0192 §5 negative, the old "vvvv reserved (role=0)" record in
  `design-insn-tables.md`, and the old convention in `syntax-v0.1.md` §9.7.
