---
title: Adopt a dedicated encoding kind (kind=10) for 3DNow!'s `0F 0F /r + suffix imm8` shape
adr_id: ADR-0043
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0043 3DNow!'s `suffix imm8` encoding kind

- **Status**: Accepted (the user chose "continue development" on 2026-11-19, closing out the last gap of T7 instruction coverage)
- **Date**: 2026-11-19
- **Scope**: the encoding-spec syntax in `tools/insns.dat`; `tools/gen_insn_tables.py`; the pattern engine in `src/lang_asm.c`; the generated `lang_insn_tables.h`
- **Related**: TC-049; the gap is quantified by the coverage probe established in TC-044 (`coverage_probe.py`)

## 1. Background and problem

3DNow!'s encoding shape is one of a kind in x86:

```text
0F 0F /r  ib
```

`0F 0F` **is not an instruction on its own**; the ModRM reg/rm is the usual "mm destination / mm or m64 source"; what actually decides what this instruction does is the imm8 **after** the ModRM (including SIB/disp) — AMD calls it the **opcode suffix**:

| Source | Bytes | Suffix |
| --- | --- | --- |
| `pfadd mm1, mm2` | `0F 0F CA 9E` | `9E` |
| `pfsub mm1, mm2` | `0F 0F CA 9A` | `9A` |
| `pfmul mm1, mm2` | `0F 0F CA B4` | `B4` |
| `pfrcp mm1, mm2` | `0F 0F CA 96` | `96` |
| `pfadd mm1, qword [rax+8]` | `0F 0F 48 08 9E` | `9E` (after the disp) |

**None** of the existing nine encoding kinds can express it:

| Kind | Why it does not work |
| --- | --- |
| `FIXED` (kind=2) | No ModRM; the operand table can only be empty or `ax` |
| `SSE` (kind=1) | After ModRM comes an immediate **written by the user** (`+ib`), whereas here the suffix is part of the encoding and invisible to the user |
| `VEX`/`EVEX` (kind=0/6) | Completely different prefix shape |
| `X87` (kind=3) | The instruction identity is in the **escape byte** (D8–DF), and the shape is `/m` or `+st` |
| `GPR` (kind=4) | The instruction identity is in the ModRM.reg group number, not a trailing byte |
| `BR`/`FAR`/`MOFFS`/`ENTER` (5/7/8/9) | Unrelated to ModRM |

If the suffix were written as `+ib`, the source would have to be `pfadd mm1, mm2, 0x9E` — exposing a pure encoding detail as an operand, and a wrong suffix would silently assemble **another instruction**. That is unacceptable.

## 2. Decision

### D1 Add the spec `3DNOW.<ss>/r`, compiled into `kind=10`

```text
3DNOW.<ss>/r        ss is a two-digit hexadecimal suffix (00–FF), with only the /r role
```

The generator compiles it into `kind=10, map=1, opc=0x0F, pp=0 (NP), w=0, ext=0xFF`, and writes `ss` into the new `InsnForm.suffix` field. The data row therefore only needs:

```text
pfadd  mm,mm/m64  3DNOW.9E/r  amd3dnow
```

**Only `/r` is allowed**: 3DNow! has no store form (the destination is always mm), no `/N` group number, no `/s`, and no combinable prefix. One more optional syntax is one more way to write it wrong.

### D2 The suffix is `InsnForm.suffix`, not `+ib`

`+ib`'s semantics is "append a byte of an **operand** at the end", and its validation (`ops[-1]` must be `imm8`), matching (immediate kind and range), and emission (`emit_trailing_imm8` reads from the operand) are all built on "it is an operand". The suffix is not an operand; going through `+ib` means opening a "but 3DNow! is an exception" hole in three or four validation sites.

Adding an `unsigned char suffix` field costs only one place: `InsnForm` uses a **C99 designated initializer** (see the `design-insn-tables.md` §4 ADR), so no existing row needs a single change, and no positional drift can happen.

### D3 Emission reuses `emit_legacy_modrm`, then appends the suffix

```c
if (f->kind == 10) {
    if (!emit_legacy_modrm(a, b, 1, 0, false, reg_field, 0x0F, rm, ...)) {
        return false;
    }
    put8(b, f->suffix);
    return true;
}
```

`emit_legacy_modrm`'s job is "prefix + `0F` + [38/3A] + opcode + ModRM + SIB + disp"; `map=1, opc=0x0F` produces exactly `0F 0F`, and the ModRM/SIB/disp logic that follows is identical to SSE. **Do not write a new emit function**: the only difference between 3DNow! and SSE is "one extra fixed byte at the tail"; duplicating the ModRM emission would only let the two drift.

REX is not emitted (mm is only 0–7, `build_rex` has nothing to set), `0x66` is not emitted (`pp=NP`), and the address-size and segment prefixes are still handled by the statement-level emission (`encode_insn`) as usual.

### D4 `femms` does not enter this kind — it is `FIXED.0F0E`

`femms` (clears MMX state) is the two-byte `0F 0E`, with no ModRM and no suffix. Register it under the existing `FIXED` kind; `kind=2` needs no change.

### D5 `prefetch` also does not enter this kind — it is `SSE.NP.0F:0D/0`

AMD's `prefetch` is `0F 0D /0` (ModRM.reg=0, rm=memory), sharing the same group and map as the existing `prefetchw` (`/1`) and `prefetchwt1` (`/2`); express it with the existing `SSE` kind, `kind=1` needs no change.

**Gate it with `amd3dnow`**: `0F 0D /0` was introduced by AMD with 3DNow! in the K6-2 generation, and Intel still has no such encoding. The existing `sse` gating on `prefetchw`/`prefetchwt1` is **the existing spelling**, which this ADR leaves alone — their correct gating should be a separate `prefetchw` feature bit (PREFETCHW is an independent CPUID.80000001H:ECX bit, implemented by both AMD and Intel), which is a feature-table matter, listed in the `development-status.md` backlog table.

### D6 The mnemonic set follows AMD APM, and `pmulhrw` is verified with iced

24 arithmetic + `femms` + `prefetch`, 26 mnemonics in total. Of these, **`pmulhrw` is no longer accepted by NASM 3.02** (reports `instruction expected`), so it can only be confirmed by iced-x86 readback: `0F 0F CA B7` → `pmulhrw mm1, mm2`.

The criterion is the same as the `sysretq` one: **mnemonic names follow the vendor manual** — 3DNow! is not in the Intel SDM, the authority is AMD APM Vol 3, and `PMULHRW` does exist on `0F 0F /r B7` (in the same 3DNow!/MMX extension group as `PAVGUSB`). NASM is only a byte-for-byte comparison baseline; its deletion of an entry does not constitute evidence that "this instruction does not exist".

**Addendum (2026-11-20)**: re-checking found that NASM 3.02 does have this encoding, just under a **different name** — it registers `0F 0F /r B7` as `pmulhrwa` (the AMD variant), and the `pmulhrw` entry was deleted. `pmulhrwa mm1, mm2` → `0F 0F CA B7`, `pmulhrwa mm3, [eax]` → `0F 0F 18 B7`, byte-for-byte identical to Tatum's `pmulhrw` (`ndisasm` reads the same bytes back as `pmulhrwa`). So D6's "can only rely on iced" is upgraded to "NASM's `pmulhrwa` as the byte baseline + iced readback", and the **mnemonic name remains `pmulhrw`** (APM and iced's spelling).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Route the suffix through `+ib`, letting the user write `pfadd mm1, mm2, 0x9E` | The suffix is an encoding detail, not an operand; exposing it is allowing the user to use the suffix to turn one instruction into another, and it requires opening a "3DNow! exception" in matching, the `imm8` range, and emission |
| Split `0F 0F` into an `opc` high byte + low byte and reuse `SSE` | `opc` is a single-byte field; widening it to 16 bits would ripple into every kind and `check_insn_tables.py`'s validation; and "the suffix comes after the disp" is still inexpressible in `SSE` |
| Hand-write `emit_3dnow_form` to fully emit ModRM | Duplicates 90% of `emit_legacy_modrm`'s logic, violating ADR-0001's three-layer data-driven boundary (encoding kinds should stay thin) |
| Give 3DNow! its own `emit_mmx_*` set | The mm-register vs GPR difference is already absorbed by the `OPK_MMX` type word; no need to split emission by register family |

## 4. Consequences

**Positive**

- T7 "instruction coverage gap-filling" probe gap drops from 51 to **2** (`sysretq` deliberately unregistered, `vgetexpss`'s three-operand spelling deliberately rejected), and this systematic sweep can be closed;
- The encoding kinds go from nine to ten, but the new emission code is only 6 lines — because it reuses rather than copies;
- Adding the `InsnForm` field has zero impact on the existing 3003 data rows (designated initializer).

**Negative / risks**

- The `InsnForm` struct grows by 1 byte, and the `INSN_FORMS` array grows as a whole (2423 rows × 1 byte, negligible); the generated diff rewrites **every row's initializer text** (`.suffix = 0` appears in every row), so the review should look at "every existing row only gains `.suffix = 0`" rather than reading row by row;
- 3DNow! is bound by `amd3dnow`'s `min_bits 32` (same as `mmx`), i.e. unavailable under `bits 16`. This is the repository's existing capability-modeling stance (`mmx` is also 32), not a deviation introduced by this ADR;
- `pmulhrw`'s byte baseline comes from NASM 3.02's `pmulhrwa` (same encoding, different entry name), plus iced-x86 readback; the mnemonic name follows APM as `pmulhrw`, and this item is closed after the 2026-11-20 re-check.

## 5. Review triggers

- NASM restores the `pmulhrw` entry (currently only `pmulhrwa`, whose byte baseline is already present), or a second 3DNow! decoder is introduced (at which point add a third cross-check);
- A **second** instruction family with "a fixed byte after ModRM" appears (e.g. VIA PadLock's `0F A7` family if it is adopted) — at which point `suffix` should be promoted from "3DNow!-specific" to a general "trailing fixed byte" concept, and the spec name should change too;
- `prefetchw` introduces a separate feature bit (at which point D5's gating asymmetry should be handled together).
