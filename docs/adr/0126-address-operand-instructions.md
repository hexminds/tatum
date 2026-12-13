---
title: Three instructions whose operand is the address (umonitor, movdir64b, enqcmd/enqcmds)
adr_id: ADR-0126
version: 1.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0126 Three instructions whose operand is the address

- **Status**: Accepted (2026-11-30, user selected "umonitor / movdir64b / enqcmd(s)" on the next-batch option card)
- **Date**: 2026-11-30
- **Scope**: `tools/gen_insn_tables.py` (SSE address-size qualifier and the `m512` type word), `tools/insns.dat` (12 data rows and header note), `tools/cpus.dat` (new `enqcmd` key), `tools/xref_access.dat` (3 memory-access classifications), `src/lang_asm.c`, `src/lang_disasm.c`, `src/diag_codes.def` (AS258), `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (generated artifacts), `docs/diagnostics.md` (generated), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, audit report
- **Related**: ADR-0124 (explicitly deferring these three to this batch), ADR-0125 (mask expanded to 128 bits, enabling this batch's 65th key), ADR-0023 (address size determined by the address register), ADR-0010 (existing precedent of `BR.A16/A32/A64`)

## 1. Background and problem

ADR-0124 added 8 new system mnemonics, while explicitly deferring three: `umonitor`, `movdir64b`, `enqcmd`/`enqcmds`. Their common trait is that **the register operand itself is the address**; the encoding choice is determined not by the operand-size prefix but by the **address size**:

- `umonitor r16/r32/r64`: `F3 0F AE /6`, the rm register is the address of the monitored region;
- `movdir64b r16/r32/r64, m512`: `66 0F 38 F8 /r`, the destination register is the address of the 64-byte target, the source memory is the 64-byte data block;
- `enqcmd`/`enqcmds r16/r32/r64, m512`: `F2`/`F3 0F 38 F8 /r`, the destination register is the status-block address, the source memory is the command block.

In 64-bit mode, the `r32` spelling must emit `0x67` (address size 32), `r64` does not; likewise in 32/16-bit mode, `0x67` switches the address size to the non-default side. Register width and address size must be **paired**: `movdir64b eax, [rbx]` or `movdir64b rax, [ebx]` are both invalid — the former demands a 32-bit address but gets a 64-bit base, the latter the reverse. The SDM's ENQCMD entry also states verbatim that "the width of the register operand is determined by the address size".

The current gap has two layers:

1. **Data table**: no rows for these three mnemonics; no 512-bit memory type word; the SSE encoding spec has no "instruction-level address size" qualifier (only `BR.` has one).
2. **Encoder**: `0x67` is only emitted at statement level by the base/index width of the memory operand, so the pure-register-operand `umonitor` is never scanned; and there is no "destination register width ↔ memory address size" consistency check.

Read-only probe (NASM 3.02 + iced-x86) measured bytes:

| Source | Bit width | NASM 3.02 bytes |
| --- | --- | --- |
| `umonitor eax` | 64 | `67 F3 0F AE F0` |
| `umonitor rax` | 64 | `F3 0F AE F0` |
| `umonitor eax` | 32 | `F3 0F AE F0` |
| `umonitor ax` | 32 | `67 F3 0F AE F0` |
| `umonitor ax` | 16 | `F3 0F AE F0` |
| `umonitor eax` | 16 | `67 F3 0F AE F0` |
| `movdir64b rax, [rbx]` | 64 | `66 0F 38 F8 03` |
| `movdir64b eax, [ebx]` | 64 | `67 66 0F 38 F8 03` |
| `movdir64b eax, [ebx]` | 32 | `66 0F 38 F8 03` |
| `movdir64b ax, [bx]` | 16 | `66 0F 38 F8 07` |
| `movdir64b ax, [bx]` | 32 | `67 66 0F 38 F8 07` |
| `enqcmd rax, [rbx]` | 64 | `F2 0F 38 F8 03` |
| `enqcmd eax, [ebx]` | 64 | `67 F2 0F 38 F8 03` |
| `enqcmd ax, [bx]` | 16 | `F2 0F 38 F8 07` |
| `enqcmd ax, [bx]` | 32 | `67 F2 0F 38 F8 07` |
| `enqcmds rax, [rbx]` | 64 | `F3 0F 38 F8 03` |
| `enqcmds eax, [ebx]` | 64 | `67 F3 0F 38 F8 03` |
| `enqcmds ax, [bx]` | 16 | `F3 0F 38 F8 07` |
| `enqcmds ax, [bx]` | 32 | `67 F3 0F 38 F8 07` |

Two conventions must be pinned down:

- **Two NASM defects not followed**. ① Under `bits 16`, `movdir64b eax, [bx]`: NASM emits `67 66 0F 38 F8 07`, but after 67, `07` decodes as `[edi]`, contradicting the `[bx]` it was written with; ② under `bits 32`, `enqcmd eax, [ebx]`: NASM directly reports `invalid 16-bit effective address`. Both the SDM and iced-x86 accept the `eax` form of ENQCMD under 32-bit address size, so it is implemented per the SDM, and these two are recorded in the comparison report rather than as criteria.
- **`umonitor ax` is invalid in 64-bit mode**. Long mode has no 16-bit addressing; NASM reports `instruction not supported in 64-bit mode`; this batch rejects it with `AS202`, same convention as `BR.A16`.

Judged as an **omission rather than intentional deviation**: all three are independent instructions defined by the SDM, with no corresponding rows in the existing data tables; apart from the two NASM defects above, the bytes agree with NASM and iced-x86. The two external-tool defects are registered as **BUG-033** (`.ai/bug-log.md`) per existing convention, with pointers added to the S-02 credibility note and the §3 conclusion table; the comparison matrix only takes the 19 combinations NASM actually gets right.

## 2. Decision

### D1 Add the `m512` type word

Append to the end of `TYPE_WORDS` in `tools/gen_insn_tables.py`:

```
m512: K_VPATH, F_MEM_ONLY | F_NOSHARE, reg_w=-1, ext=-1,
      mem_w=64, E_MEM, E_VEC_ANY, H_DWQ
```

- `F_MEM_ONLY`: only accepts memory operands.
- `F_NOSHARE`: the 512-bit memory width does not participate in the "shared width within one statement" derivation; otherwise the destination `r32` (4 bytes) would collide with `m512` (64 bytes) into a width conflict inside `match_insn_op`.
- The width prefix can be omitted (same convention as `zmm/m512`); `qword [rbx]` is judged a width mismatch because of `mem_w=64` — consistent with NASM rejecting `movdir64b rax, qword
  [rbx]`. `zword` is not a memory-width word in this project and is not added this batch (the existing
  `zmm/m512` likewise only accepts bare memory).

### D2 Add address-size qualifiers `A16/A32/A64` to the SSE encoding spec

`ENC_LEGACY_RE` in `tools/gen_insn_tables.py` allows one `A16`/`A32`/`A64` to appear after `SSE.` and before the mandatory prefix:

```
umonitor  r32  SSE.A32.F3.0F:AE/6
```

- After parsing, write to the existing `InsnForm.ia` (reusing `BR.`'s field, no new struct member).
- `ia`'s legal kind relaxes from "only 5" to "1 and 5"; other kinds are still forced to zero.
- At most one A qualifier per row; `A16/A32/A64` are mutually exclusive, duplicates raise a generator error.
- `ia`'s semantics is **instruction-level address size**: it does not produce `66`, only decides the matching convention between `0x67` and the operand width.

### D3 Data rows (12 rows)

Append to the system-family section of `tools/insns.dat`:

```
umonitor    r16               SSE.A16.F3.0F:AE/6   waitpkg
umonitor    r32               SSE.A32.F3.0F:AE/6   waitpkg
umonitor    r64               SSE.A64.F3.0F:AE/6   waitpkg
movdir64b   r16,m512          SSE.A16.66.0F38:F8/r movdir
movdir64b   r32,m512          SSE.A32.66.0F38:F8/r movdir
movdir64b   r64,m512          SSE.A64.66.0F38:F8/r movdir
enqcmd      r16,m512          SSE.A16.F2.0F38:F8/r enqcmd
enqcmd      r32,m512          SSE.A32.F2.0F38:F8/r enqcmd
enqcmd      r64,m512          SSE.A64.F2.0F38:F8/r enqcmd
enqcmds     r16,m512          SSE.A16.F3.0F38:F8/r enqcmd
enqcmds     r32,m512          SSE.A32.F3.0F38:F8/r enqcmd
enqcmds     r64,m512          SSE.A64.F3.0F38:F8/r enqcmd
```

Row order is `r16 → r32 → r64`; because widths differ, first-match does not shadow each other.

### D4 Add the `enqcmd` extension key

Append the 65th key to the end of `[isa]` in `tools/cpus.dat`:

```
enqcmd  ENQCMD  -  ortho  32   ; ENQCMD/ENQCMDS, CPUID.(EAX=7,ECX=0):ECX[29]
```

- `umonitor` continues to use `waitpkg`, `movdir64b` continues to use `movdir` (ADR-0124 already registered them by CPUID bit); `enqcmd`/`enqcmds`'s `ECX[29]` and MOVDIR64B's `ECX[28]` are two distinct bits and cannot be merged.
- Appended at the end; the bit order and masks of the existing 64 keys are unchanged; mask capacity 128 (ADR-0125) is sufficient.

### D5 Encoder: address-size consistency and pure-register emission

In `src/lang_asm.c`, before the kind dispatch of `emit_insn_form()`, unified handling for `kind == 1 && f->ia`:

1. `ia == 16 && a->bits == 64` → `AS202` (long mode has no 16-bit addressing).
2. `ia == 64 && a->bits != 64` → `AS203`.
3. Each memory operand (including RIP-relative) must have `mem_addr_bits()` equal to `ia`, otherwise report the new diagnostic `AS258`, positioned at that memory operand.
4. If the statement has no memory operand (only `umonitor`) and `ia` differs from the mode's default address size, emit `0x67` at the head of the instruction body; when `ia == 32` and `a->bits == 16`, reuse the existing `width_needs_i386()` gate (`AS230`).
5. When there is a memory operand, do not emit `0x67` here: statement-level `emit_addr_prefix()` already emits by the address-register width, and step 3 guarantees it equals `ia`, so there is no duplication.

No special-casing of mnemonics; behavior is entirely driven by the data row's `ia` (INV-03).

### D6 Disassembly: `ia` participates in legacy SSE form matching

`render_kind1()` in `src/lang_disasm.c` adds at its entry:

```c
if (f->ia && f->ia != c->adsz) return false;
```

- In 64-bit mode without `0x67`, `adsz = 64`, only matching the `r64` row; with `0x67`, `adsz = 32`, only matching the `r32` row.
- 16-bit mode defaults to `adsz = 16`, and 32 after `0x67`.
- The rendered register width and memory address width are both given by `c->adsz`, so the text can be re-assembled by Tatum back into the same bytes.

### D7 Memory-access classification

`tools/xref_access.dat` appends:

```
movdir64b   - r
enqcmd      - r
enqcmds     - r
```

`umonitor` has no memory operand and is not registered; the three destination registers are not memory operands syntactically, registered as `-`.

### D8 Criteria

- Matrix adds 19 entries (all `same`), covering the 19 NASM-acceptable combinations in the table above.
- Unit tests cover byte-for-byte `r16/r32/r64`, `0x67`, high registers (`r8`, `r15d`), and the two failure paths (address-size mismatch).
- Disassembly unit tests cover `adsz` selection (`67` or not) and full round-trip.
- After re-running the audit script, the four template candidates (`umonitor eax`, `movdir64b eax,
  [ebx]`, `enqcmd eax, [ebx]`, `enqcmds eax, [ebx]`) move from "candidate" to
  "both sides succeed"; the report and `--check` reproduce byte-for-byte.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Special-case address size and `0x67` in `lang_asm.c` by mnemonic | Violates INV-03 (instruction behavior driven by the data table); the same behavior would be written once in the assembler and once in the disassembler, inevitably drifting |
| Add a new encoding kind (e.g. `ADDR`) | The three instructions are isomorphic to the existing SSE rows except for address size; a new kind requires changing the generator, both emission/rendering branches, and all validation for the benefit of a single qualifier |
| Use `m` instead of `m512` | `m` does not constrain width, so it would accept `movdir64b rax, qword [rbx]`; the SDM operand is m512, and NASM also rejects |
| Express memory via `zmm/m512` | Forces the first operand to be zmm, cannot express `r32/r16`; writing `zmm/m512` and then relaxing register matching would scramble the type-word semantics |
| Add `ar16/ar32/ar64` type words, hiding `ia` inside the type word | `TYPE_WORDS` currently has no "also constrain address size" field, requiring descriptor-struct expansion; `ia` already exists and `BR.` has validated it, so a data-row qualifier is smaller |
| Let `m512` share width (no `F_NOSHARE`) | The destination `r32`'s 4 bytes and the memory's 64 bytes would collide into a width mismatch, so `movdir64b eax, [ebx]` can never match |
| Follow NASM: reject `enqcmd eax, [ebx]` in 32-bit mode | The SDM explicitly allows this form in legacy mode, and iced-x86 also decodes it; NASM's error is its implementation gap, not our standard |
| Follow NASM: encode `[bx]` as `[edi]` in 16-bit mode | The product would not match the source spelling — a NASM defect; this batch rejects the inconsistent address size with `AS258` |
| Also complete the `cpu` attribution of model rows this batch | Model data is a separate batch (registered in ADR-0124 D4), unrelated to this batch's byte criteria |

## 4. Consequences

**Positive**: the three instructions deferred by ADR-0124 all land, audit candidates reduced by 4 more; `ia` changes from "branch-only" to "branch + legacy SSE shared", so later instructions of the same "operand-is-address" kind (e.g. a future `prefetchi`-type instruction using the same encoding) can be reused directly; `m512` provides a formal type word for 64-byte memory blocks.

**Negative**: `InsnForm.ia`'s semantic surface expands, and the generator plus both backends must understand `kind 1`'s `ia`; `AS258` is a new diagnostic code, so the diagnostics document and count grow; `m512` does not accept an explicit `zword` width word, and bare memory remains the written form.

**Review triggers**: ① when a new "register width ↔ address size" paired instruction appears; ② when 512-bit width words such as `zword` are brought into the language; ③ when NASM fixes the 16-bit `[bx]` and 32-bit ENQCMD defects and the comparison matrix needs to be re-run.

**Acceptance**: 19 matrix cases byte-for-byte identical; unit-test positive/negative cases pass; disassembly round-trip consistent; audit candidate count drops as expected and `--check` reproduces byte-for-byte; Debug/Release CTest all green, build zero warnings.
