---
title: Use WIG encoding for vmovq's memory forms and split the GPR and memory-source data rows
adr_id: ADR-0042
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0042 vmovq memory forms switch to WIG encoding

- **Status**: Accepted (the user chose "fix `vmovq` encoding length selection" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: the three VEX-section rows in `tools/insns.dat` → five; the generated instruction table
- **Related**: TC-044; the difference was found in the TC-041 corpus acceptance (ADR-0040), where all 30 byte differences were the same mnemonic

## 1. Background and problem

`VMOVQ` has **four** encodings in the SDM, split into two groups at the VEX layer:

| Form | Encoding | W bit | Prefix length |
| --- | --- | --- | --- |
| `VMOVQ xmm1, xmm2/m64` | `VEX.128.F3.0F.WIG 7E /r` | ignored | VEX2 |
| `VMOVQ xmm1, r64` | `VEX.128.66.0F.W1 6E /r` | **must be 1** | VEX3 |
| `VMOVQ xmm2/m64, xmm1` | `VEX.128.66.0F.WIG D6 /r` | ignored | VEX2 |
| `VMOVQ r64, xmm1` | `VEX.128.66.0F.W1 7E /r` | **must be 1** | VEX3 |

Tatum only wrote two rows, merging "GPR or memory" into one:

```text
vmovq  xmm,r64/m64   VEX.W.66.0F:6E/r   avx     ; 691
vmovq  r64/m64,xmm   VEX.W.66.0F:7E/s   avx     ; 692
```

These two rows were written following `vmovd`'s shape (rows 686/687, `xmm,r32/m32` and `r32/m32,xmm`). **`vmovd`'s merge is free**: it doesn't need the W bit, and `VEX.66.0F:6E` is already VEX2. But `vmovq` must add `VEX.W` to express 64 bits, so the merge drags the memory operand into a VEX3 prefix too — **each memory form is 1 byte longer for nothing**.

Measured (NASM 3.02 and Tatum each assemble the same statement in separate directories):

| Source | NASM | Tatum (before) |
| --- | --- | --- |
| `vmovq xmm0, [rax]` | `C5 FA 7E 00` | `C4 E1 F9 6E 00` |
| `vmovq [rax], xmm0` | `C5 F9 D6 00` | `C4 E1 F9 7E 00` |
| `vmovq xmm0, [rax+8]` | `C5 FA 7E 40 08` | `C4 E1 F9 6E 40 08` |
| `vmovq [rax+rbx*2+8], xmm9` | `C5 79 D6 4C 58 08` | `C4 61 F9 7E 4C 58 08` |

Same semantics: `WIG` (W Ignore) means "this encoding does not look at the W bit". In the real libjpeg-turbo SIMD corpus, among 7,915 comparable forms **all 30 byte differences are `vmovq`** (`docs/comparison/libjpeg-turbo-corpus-2026-11.md` §6.3).

## 2. Decision

### D1 Split `xmm, r64/m64` into two rows

```text
vmovq  xmm,xmm       VEX.F3.0F:7E/r    avx   ; existing, unchanged
vmovq  xmm,m64       VEX.F3.0F:7E/r    avx   ; new
vmovq  xmm,r64       VEX.W.66.0F:6E/r  avx   ; old 691 narrowed
```

`xmm,xmm` and `xmm,m64` are two rows of the same encoding — **copied from `movq`'s existing shape** (rows 1361/1362, `movq xmm,xmm` and `movq xmm,m64` are both `SSE.F3.0F:7E/r`). Do not add a merged type word like `xmm/m64`: a merged type word would compress "XMM and memory share an encoding" and "XMM and memory differ" into one spelling, and the next time a W-bit difference appears it would hit the same trap.

### D2 Split `r64/m64, xmm` into two rows too

```text
vmovq  r64,xmm       VEX.W.66.0F:7E/s  avx   ; old 692 narrowed
vmovq  m64,xmm       VEX.66.0F:D6/s    avx   ; new
```

### D3 Distinguish via type words; do not introduce "shortest of multiple matches"

`r64` and `m64` are mutually exclusive type words (one is a GPR, the other memory), so the match phase takes the first matching row in row order. **No** general "pick the shortest when multiple forms match" mechanism is needed — that mechanism would touch both the match loop and emission, and its payoff is unrelated to this decision (`development-status.md`'s backlog still lists "general shortest-of-multiple-matches" as an explicit non-item).

### D4 Leave the three EVEX rows unchanged this time

Rows 693–695 also merge `r64/m64` in one place, and in theory the EVEX-side `m64` forms are also `WIG` (`EVEX.128.F3.0F.WIG 7E` / `EVEX.128.66.0F.WIG D6`). Reasons for not touching them:

1. **No length difference**: the EVEX prefix is always 4 bytes, and the W bit only flips one bit;
2. EVEX is only reached with `xmm16`+ or with masking/decorators, which needs a different set of diff cases (`{k}{z}`, the `NM` decorator rules, the `.T4`/`.T8` tuples) — a different topic from this decision's "length selection";
3. The W-bit difference doesn't change semantics (it is likewise covered by `WIG` semantics), a lower risk than the byte difference.

Listed as a follow-up, logged in the `development-status.md` backlog.

### D5 Error message and failure path unchanged

After the split the type words are narrower, so `vmovq xmm0, eax` still matches no form and still reports `operand type mismatch` (the existing `asm_fail` assertion is untouched).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Keep the merged row and "emit VEX2 for a memory operand" at emission | One data row would have to express two prefixes ("GPR goes W1, memory goes WIG"), achievable only by branching on the operand kind at emission — turning a data-table expressiveness problem into a code special case |
| Introduce the general "shortest of multiple matches" | The change surface covers the match loop and emission, for a payoff of exactly this one item; it would also change selection results for a large number of unknown statements, conflicting with "don't actively reorder existing encodings" |
| Copy NASM and change to a `xmm, xmm/m64` merged word | Tatum's type-word table has no `xmm/m64`; adding it would mix the "same encoding" and "different encoding" cases in one place (see D1) |
| Split the EVEX rows too | See D4: no length difference and a separate validation surface; mixing it in would blur this decision's acceptance criterion |

## 4. Consequences

**Positive**

- All 9 memory forms of `vmovq` are byte-identical to NASM; the corpus's 30 differences go to zero;
- Each memory form saves 1 byte; `vmovq` appears 30 times in the libjpeg-turbo corpus, saving 30 bytes in total (about 0.003% — **this change's value is not the size but "the spurious difference is gone"**, making the diff rate a reliable signal from here on);
- The data table returns to the "one encoding per row" shape; `vmovq` aligns structurally with `movq`.

**Negative / risks**

- Form count 2285 → 2287 (+2 rows). The `first_form` index is unchanged (built per mnemonic).
- `vmovq`'s memory-form bytes in `bits 32`/`bits 16` also change — this is the **correct** fix (the VEX prefix is still usable in those modes), but any external snapshot that depends on the old bytes must be updated.
- If the SDM ever revises `VMOVQ`'s WIG forms, D1/D2's rows must be updated to match.

## 5. Review triggers

- A general "select among multiple matching forms" mechanism is introduced (at which point D3's rationale expires);
- Byte-level diffing begins on the EVEX side (at which point D4 should be handled together);
- `insns.dat` introduces merged type words (like `xmm/m64`), at which point D1's shape must be re-evaluated.
