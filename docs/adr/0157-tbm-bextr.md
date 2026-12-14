---
title: P20 Batch 36: TBM BEXTR immediate form (XOP +id)
adr_id: ADR-0157
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0157 P20 Batch 36: TBM BEXTR immediate form (XOP +id)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/gen_insn_tables.py` (XOP `+id` suffix, type word `imm32`, `Form.ibw` and generated header fields), `src/lang_asm.c` (32-bit immediate emission and match width), `src/lang_disasm.c` (trailing immediate read-back by `ibw`), `tools/insns.dat` (2 rows), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0153 (XOP encoding-kind foundation and TBM family), ADR-0156 D6 (TBM `bextr` listed as later work), ADR-0074 D3 (omissible-operand shorthand), ADR-0065 D3 (memory-access classification), ADR-0044 (capability keys from CPUID bits), ADR-0025 (immediate width and value range), ADR-0031 (range diagnostics)

## 1. Background and problem

ADR-0153 established `kind=11` (XOP), landed TBM's 9 logical instructions and LWP, and explicitly deferred TBM's `bextr` to a later batch; ADR-0156 D6 again listed it as "not in this batch". It is the last TBM-encoded instruction among the audit candidates.

`bextr` has the same mnemonic as BMI1 but different **encoding and operand kinds**:

- BMI1: `bextr r32, r32/m32, r32` / `r64, r64/m64, r64`, `VEX.NDS3.L0.NP.0F38:F7/r`, with a **register** third operand (control bits).
- TBM: `bextr r32, r32/m32, imm32` / `r64, r64/m64, imm32`, `XOP.L0.W?NP.M10:10/r id`, with a **32-bit immediate** third operand.

Both have 3 operands, destination first and a memory-capable second operand; they differ only in third-operand kind and prefix namespace. The current matcher distinguishes the two families correctly, but `kind=11` only has `+ib` (8-bit) for trailing immediates and cannot express `id` (32-bit). Writing the immediate as `imm8` would be wrong in value range, diagnostics and emission width.

## 2. Upstream basis and measured bytes

**Encoding facts** (AMD TBM, `XOP.L0[.W].NP.M10:10 /r id`):

- Three-byte XOP prefix `8F`; the low five bits of the second byte are `01010` = map **10** (M10).
- Third byte: `W` distinguishes 32/64 bits (W=0 `r32`, W=1 `r64`), `vvvv = 1111` (reserved value), `L = 0` (LZ), `pp = 00` (NP).
- Opcode `10`; `ModRM.reg` = destination (first operand), `ModRM.rm` = source (second operand, memory-capable).
- Trailing **imm32** (little-endian), not imm8.

**NASM 3.02 measurements** (`-f bin`; registers and opcodes chosen to locate fields):

| Source | Bytes |
| --- | --- |
| `bits 64` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |
| `bits 64` / `bextr rax, rbx, 0x12345678` | `8F EA F8 10 C3 78 56 34 12` |
| `bits 64` / `bextr eax, [rbx], 0x12345678` | `8F EA 78 10 03 78 56 34 12` |
| `bits 64` / `bextr rax, [rbx], 0x12345678` | `8F EA F8 10 03 78 56 34 12` |
| `bits 64` / `bextr r8, r9, 0x12345678` | `8F 4A F8 10 C1 78 56 34 12` |
| `bits 64` / `bextr r8d, [r9+r10*2+16], 0x12345678` | `8F 0A 78 10 44 51 10 78 56 34 12` |
| `bits 32` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |
| `bits 16` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |

**Field interpretation example**: in `8F EA 78 10 C3 78 56 34 12`, `EA` = `R̄X̄B̄=111`, `map=01010` (10); `78` = W=0, `vvvv=1111` (reserved value inverted gives 0), L=0, pp=00; `C3` = reg=eax, rm=ebx; `78 56 34 12` = `0x12345678`. The `4A` and `C1` in the `r8`/`r9` example show R/X/B still carry extended registers as inverted bits in XOP.

**Third-party cross-check**: iced-x86 1.22.0 decodes the 9 bytes as `Code=4171` (`XOP_BEXTR_r32_rm32_imm32`) and `Code=4172` (`XOP_BEXTR_r64_rm64_imm32`), both length 9, operand order `dst, src, imm32`. Setting the third byte's L bit to 1 (`8F EA 7C 10 C3 ...`) makes iced reject it (`Code=0`, `is_invalid=True`), consistent with SDM's LZ.

**Mode measurements**: `bits 16`/`bits 32`/`bits 64` emit identical bytes for the same 32-bit source — XOP emits no `0x66` due to mode and has no separate REX prefix; W depends only on operand width.

**NASM's two caveats**:

- It accepts and encodes under the default CPU but warns `instruction obsolete and removed from the target CPU`; explicit `cpu x64` rejects it (`no instruction for this cpu level`). This implementation therefore gates on TBM's `tbm` key rather than following NASM's "obsolete" marker.
- In object formats the third operand can be a symbol, and NASM emits an `R_X86_64_32` absolute relocation (measured `bextr eax, ebx, target` has `.rela.text` type=10). This implementation follows the existing VEX/XOP immediate criterion and does not support symbols for now (see D3 and §4).

**Negative measurements**: `bextr ax, bx, 1` and other 16-bit register forms are outside NASM's accepted set; giving a register as the third operand makes NASM fall back to BMI1's VEX encoding (`bextr eax, ebx, ecx`), so the two forms do not shadow each other.

## 3. Decisions

**D1 Data: 2 rows, next to the existing BMI1 `bextr` forms (forms of one mnemonic must be consecutive, with the BMI1 rows first)**:

```text
bextr   r32,r32/m32,imm32   XOP.L0.NP.M10:10/r+id     tbm
bextr   r64,r64/m64,imm32   XOP.L0.W.NP.M10:10/r+id   tbm
```

- `role=0` (vvvv reserved), `/r` (`reg=op0`, `rm=op1`), followed by one `imm32`.
- `L0` is written explicitly (LZ): the encoding always has `L=0`, and disassembly also accepts only `L=0`.
- `W` distinguishes 32/64 bits; `pp=NP`, map M10, opcode `10`.
- The two BMI1 rows stay first: `bextr eax, ebx, ecx` still matches the VEX register-control form first, with unchanged bytes; when the third operand is an immediate, the BMI1 rows fail type matching and matching naturally falls to the TBM rows.
- Gating uses the existing `tbm` key (CPUID `8000_0001H:ECX[21]`), with no model change.

**D2 Generator extension** (`tools/gen_insn_tables.py`):

- Append `imm32` to `TYPE_WORDS`: `K_IMM`, `err_kind/err_width = E_IMM`, `size_hint = H_DWQ`. Matching only checks "is it an immediate", and width is checked at emission time (isomorphic to `imm8`).
- Extend `ENC_XOP_RE`'s trailing suffix from `(\\+ib2?)` to `(\\+ib2?|\\+id)`; `+id` belongs only to XOP (the VEX/EVEX/SSE regexes do not accept it).
- Add an `ibw` field to `Form` and the generated `InsnForm`: the byte width of each trailing immediate, 1 for `+ib`/`+ib2` and 4 for `+id`; `ib` still means the **number of trailing operands** (1 for `+id`), so the existing `last = nops-1-ib` and `+ib2` loops are unaffected.
- Generation-time validation: `+id` is XOP-only; with `+id` the last operand must be `imm32`; `imm32` without `+id` is always an error; `RM_TYPES` excludes `imm32` (it cannot be `ModRM.rm`).
- Register `+id` and `imm32` in sync in `insns.dat`'s encoding-spec header and `docs/design-insn-tables.md`.

**D3 Encoder** (`src/lang_asm.c`):

- Generalize `emit_trailing_imm8` to `emit_trailing_imm`: take the width from `f->ibw` (default 1) and emit trailing immediates one by one by width.
- `+id` goes through `xop_imm32_operand()`: constants are checked against the 32-bit unsigned range (`0..0xFFFFFFFF`, negatives accepted as two's complement, out-of-range reports `AS023`); in object format, a symbolic reference reports `AS199` (same code and text as existing GPR non-`mov` immediates), closing the "no symbol support for now" case.
- The `+ib` branch of `insn_imm_selectable()` changes the `strict` width criterion from a fixed 1 to `f->ibw`, so an explicit `dword 0x...` width aligns with `+id`.

**D4 Disassembly** (`src/lang_disasm.c`):

- Change `render_kind0`'s trailing immediate from `render_imm(..., 1, f)` to reading by `f->ibw` (`+id` reads 4 bytes). `render_imm` already supports 1/2/4/8 bytes and prints signed; negative-value re-encoding is restored by D3's range rule.
- XOP's `L0` is already validated by `form_l_expected()`; bytes with `L=1` are not decoded (fall back to `db`), matching iced's invalid verdict.

**D5 Memory-access classification and docs**:

- The existing `bextr - r -` entry in `xref_access.dat` serves both families: the first operand is a destination register, the second a read-only r/m, and the third a register in BMI1 or an immediate in TBM — none accesses memory. **No new row**.
- Capability keys, diagnostic codes and register classes are unchanged; no new `isa` key.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Reuse the `imm8` type word with `+id` | The type word participates in matching and diagnostics: `imm8` would describe a 32-bit range as 8-bit, and `insn_imm_selectable`'s `strict` criterion would compute 1 byte; naming the width in the word costs only one vocabulary entry |
| Change `ib` directly to "immediate byte count" (`+id` writes 4) | `ib` is also the "trailing operand count": all `nops-1-ib` positioning for `rm` and the `+ib2` loops count operands; changing the meaning would also shift `rm`, the same class of lesson as ADR-0054/TC-197's `+ib2` |
| Create a new encoding kind for TBM `bextr` | Its only difference from existing `kind=11` is trailing immediate width; a new kind would duplicate all XOP prefix, ModRM and R/X/B extension logic, violating INV-03's minimal data-driven boundary |
| Put TBM rows before BMI1 rows | Would change first-match ownership and capability-gap diagnostics for `bextr eax, ebx, ecx` (`InsnDef.feat` takes the first row); BMI1 is the more common form and stays first |
| Use `bmi1+tbm` or only `bmi1` | `bulldozer` has `tbm` but not `bmi1`; the two families have independent capabilities and must be gated per **form**, not combined into one mnemonic-level requirement |
| Support `imm32` symbol relocation in this batch too | NASM emits `R_X86_64_32`, but this project has always rejected symbols in VEX/XOP immediates (`AS177`/`AS199` criterion); folding it in would expand value range, relocation and two-pass sizing verification, so it remains a separate task (§6) |
| Add `+id` to VEX/EVEX as well | There is no consumer today; restricting the suffix to the XOP branch keeps the accepted surface minimal and avoids opening an unverified width for future VEX rows |

## 5. Verification and risks

- **Red stage**: `test_lang_asm` currently reports `AS105` ("operand 3 … must be a 32-bit general register") for `bextr eax, ebx, 0x12345678`, and likewise for `bextr rax, rbx, …`; `test_lang_disasm` cannot decode the 9 bytes in §2 (`db`). Write these cases first and retain the failure evidence.
- **Green stage**: 2 data rows + generator `+id`/`imm32`/`ibw` + one site each in encoder and disassembler; regenerate `src/lang_insn_tables.h`, and `python tools/check_insn_tables.py` passes.
- **Unit tests**: positive cases cover 32/64-bit registers, memory source, high `r8`/`r9` registers, `bits 32` and `bits 16`; negative cases cover 16-bit registers, `imm32` out of range (`0x100000000`), object-format symbol immediate (`AS199`), missing `tbm` under `cpu x64`, and under `cpu bulldozer` (has `tbm` but not `bmi1`) the immediate form encodes while the register-control form still requires `bmi1`.
- **Disassembly**: DecCases for representative bytes in §2 plus full round trips; the `L=1` variant is not decoded.
- **Matrix**: add `tc215-*` to `nasm_syntax_matrix.py` (two widths, memory, high registers, `bits 32`), expected all `same`.
- **Generated artifacts and numbers**: mnemonics unchanged at **1647**; forms 3446→**3448**; `insns.dat` 4169→**4179** lines (+2 data rows, +2 comments, +5 XOP spec block, +1 type word); type words 87→**88**; capability keys unchanged at 84 (subject to generator measurement).
- **Audit**: the report does not list `bextr`, so counts are expected to be unchanged; still regenerate and pass `--check`.
- **Risk (diagnostic criterion)**: `InsnDef.feat` takes the first row of a mnemonic (BMI1). If the target CPU lacks both `bmi1` and `tbm` and the source uses the immediate form, the capability-gap hint may point to `bmi1` instead of `tbm`; shape matching, bytes and accepted surface are unaffected. This batch does not change the generator's mnemonic-level feat aggregation rule, leaving it as a known diagnostic boundary.
- **Risk (symbol immediate)**: `bextr eax, ebx, sym` in object format reports `AS199` in this batch, a registered difference from NASM's `R_X86_64_32`; neither the matrix nor the audit covers that shape.
- **Regression**: BMI1 `bextr` VEX bytes, TBM M9's nine mnemonics, LWP, XOP vector/compare/is4 families and the `0x8F` `pop` fallback must all remain unchanged.

## 6. Review triggers

1. If other XOP/TBM forms needing 64-bit or variable-width trailing immediates appear, review whether `+id` should be generalized into a `+iw/+id/+iq` family instead of accumulating suffixes one by one.
2. If the audit or real corpora show a need for symbolic `imm32` references, implement `R_X86_64_32` relocation in a separate task and update `AS199`'s scope accordingly.
3. If a future NASM version removes TBM `bextr` encoding (currently marked with an obsolete warning), review D1 and the capability key against the new evidence.
4. If the generator changes `InsnDef.feat` to an intersection/empty of per-form capabilities, review §5's diagnostic boundary and add cases.
