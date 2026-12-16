---
title: "Bare-metal ELF kernel linking: address overflow guard and `--lma-base` VMA/LMA split (L2)"
adr_id: ADR-0240
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0240 Bare-metal ELF kernel linking: address overflow guard and `--lma-base` VMA/LMA split (L2)

- **Status**: Accepted (2026-12-17 user instruction "approve ADR-0240 and start TC-382", accepting
  this ADR and confirming the linked `TC-382` card).
- **Scope**: `tatum-link` ELF output (ELF64 and ELF32, static only) and its CLI. PE, Mach-O and OMF
  paths are unchanged. No new diagnostic codes: `LK008` (address error) and `LK009` (CLI misuse).
- **Predecessors**: ADR-0220 (ELF64 executable linking), ADR-0222 (the three 32-bit formats),
  downstream request `matum` roadmap T-19 ② (bare-metal kernel linking).

## 1. Background and problem

`matum` T-19 ② asks `tatum-link` to support bare-metal and high-half x64 kernel images: a
high-half or bare-metal base, VMA/LMA separation (or a light linker script), and standard static
ELF64 kernel linking. A 2026-12-17 audit of `tatum-link` against `matum`'s need found three facts.

1. **High-half and bare-metal bases already work for ELF64.** `tatum --syntax=nasm -f elf64` plus
   `tatum-link --image-base 0xFFFFFFFF80100000 -e _start` emits a well-formed static `ET_EXEC`:
   `e_entry`, every `PT_LOAD` `p_vaddr` and every `sh_addr` carry the full 64-bit base
   (`0xFFFFFFFF801000f0`, `0xFFFFFFFF80100000`, …); the static path emits no `PT_INTERP` or
   `PT_DYNAMIC`. No code change is needed — the behaviour only lacks regression tests.
2. **The base is not checked against the address width.** With `--image-base 0xFFFFFFFFFFFFF000`
   and a writable section, `image_base + rw_start` wraps silently and the second `PT_LOAD` is
   written with `p_vaddr = 0` while the link still exits 0. The existing guard in
   `set_section_offsets()` only checks the relative offsets (`mem_end > 0xFFFFFFFF`), not
   `image_base + end`. ELF32 has the same hole near 4 GiB.
3. **VMA and LMA cannot be separated.** `put_ph()` writes `p_paddr = p_vaddr` unconditionally. A
   bootloader that copies a high-half kernel into physical memory has no field telling it the
   physical load address; `p_paddr` is the only ELF field for it.

Section ordering is fixed (input sections are folded into `.text`/`.rodata`/`.data`/`.bss` by
flags, ADR-0220) and no linker script exists. That is left for a later batch (§5).

## 2. Decision

1. **Address-width overflow guard (LK008).** In `link_elf_layout()`, reject a base whose
   `image_base + image_end` exceeds the target width (ELF32: `0xFFFFFFFF`; ELF64: `UINT64_MAX`)
   with `LK008` (`image address overflows 32/64 bits`). Applies to static and dynamic output.
   No silent wrap is permitted.
2. **New `--lma-base <address>` option (ELF static output only).**
   - `p_paddr` of every `PT_LOAD` segment becomes `lma_base + offset`, where `offset` is the
     segment's image offset (the same value as its file offset, `0` for R+X and `rw_start` for
     R+W). `p_vaddr` is unchanged (`image_base + offset`).
   - When the option is absent (or equals `--image-base`), output is byte-for-byte unchanged
     (`p_paddr = p_vaddr`).
   - Validation: non-ELF output → `LK009`, exit 2; ELF with `-l` (dynamic output) → `LK009`,
     exit 2; unparsable number → `LK009`, exit 2; `lma_base + image_end` exceeding the width
     (32/64) → `LK008`, exit 1. `--image-base` keeps its 4 KiB alignment rule; `lma_base` has
     no alignment rule (physical load addresses are not required to be page aligned).
   - Non-`PT_LOAD` program headers (`PT_INTERP`/`PT_DYNAMIC`/`PT_GNU_STACK`) keep `p_paddr = p_vaddr`.
   - Data model: `LinkImage` gains `lma_base` (defaults to `image_base`) and `has_lma` (defaults
     to false); `link_main.c` sets both when the option is given; `link_elf_layout()` validates
     the LMA range; `link_elf_build()` writes the LMA into `p_paddr`.
3. **Linker script / custom section order deferred.** The fixed four-section fold stays. It is a
   review trigger (§5), not part of this decision.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Implement a linker script (`--script`/`-T`) now | Needs a parser, input-section name retention (the ELF reader currently folds names by flags), per-section VMA/LMA and ordering — a whole subsystem. The only stated need is a static kernel image at one VMA with one LMA, which two base options cover. |
| Extend `--image-base` with a `vma:lma` pair syntax | Reads as if VMA and LMA could vary independently per segment; it also makes every existing error message ambiguous. Two named options keep the CLI contract explicit. |
| `--lma-offset <delta>` relative to the image base | A bootloader knows the physical load address, not a delta; a delta also hides the 32/64-bit range check behind a subtraction. |
| Only document "do not use a base near 2^64" | Leaves a silent wrong ELF (second segment at 0) as a valid output; the fix is two comparisons. |
| Reject `--lma-base` for ELF32 | The same `PT_LOAD` writer serves both widths and the guard is shared; supporting ELF32 costs nothing and matches ADR-0222's parity rule. |

## 4. Consequences

**Positive**

- High-half and bare-metal ELF64 kernel output becomes a tested, documented capability.
- A bootloader can read the physical load address from `p_paddr` while the kernel runs at the
  high-half `p_vaddr`.
- Base-address wrap is an explicit error instead of a silently corrupt program header.
- Existing ELF outputs are unchanged when `--lma-base` is not passed.

**Negative**

- One more CLI option (`--lma-base`) and two `LinkImage` fields to maintain; the ELF option
  surface grows slightly.
- A kernel still cannot request custom section names/order or split segments beyond the fixed
  R+X / R+W pair; users needing that wait for P26-M2.
- `lma_base` has no alignment validation, so misconfigured non-page-aligned LMAs only fail in the
  bootloader.

## 5. Review triggers

- A consumer needs custom section names, explicit section ordering, or more than one writable
  segment → design the light linker script (P26-M2).
- A consumer needs per-segment LMA values rather than one linear LMA base.
- Dynamic ELF output needs a meaningful `p_paddr` (currently rejected).

## 6. Basis

- Audit probes (2026-12-17, Release build): `tatum --syntax=nasm -f elf64` + `tatum-link` with
  `--image-base 0xFFFFFFFF80100000` / `0xFFFFFFFFFFFFF000`.
- Code: `src/link/link_elf_out.c` (`set_section_offsets`, `link_elf_layout`, `put_ph`,
  `link_elf_build`), `src/link/link_internal.h` (`LinkImage`), `src/link/link_main.c` (option
  validation and dispatch).
- Downstream request: `matum/documents/plan/roadmap.md` T-19 ②.
