---
title: "Encoding-length selection (zero-extended mov imm32 short form, [reg*s] address compression)"
adr_id: ADR-0032
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0032 Encoding-length selection

- **Status**: Accepted (the user picked "second tier: length selection" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `tools/insns.dat` (one `mov gpr64,imm` row), `tools/gen_insn_tables.py` (new immediate code `idz` + rank table), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (immediate selectability, REX.W suppression, address-scale rewrite), `tests/unit/test_lang_asm.c`, `tests/golden/expected/*` (goldens whose bytes change)

## 1. Background and problem

The 2026-11-19 NASM cross-check listed the "same meaning but longer" spellings in one table; two of them were still standing after TC-032:

| Spelling | Tatum (before) | NASM | Delta |
| --- | --- | --- | --- |
| `mov rax, 0x1234` | `48 C7 C0 34 12 00 00` (7) | `B8 34 12 00 00` (5) | +2 |
| `mov r8, 0x1234` | `49 C7 C0 34 12 00 00` (7) | `41 B8 34 12 00 00` (6) | +1 |
| `mov rax, 0xFFFFFFFF` | `48 B8 FF FF FF FF 00 00 00 00` (10, TC-032's fallback) | `B8 FF FF FF FF` (5) | +5 |
| `mov rax, [rax*2]` | `48 8B 04 45 00 00 00 00` (8) | `48 8B 04 00` (4) | +4 |
| `mov rax, [rax*3]` | errors with "address scale must be 1, 2, 4 or 8" | `48 8B 04 40` (4) | cannot encode |

On a 200k-line synthetic corpus Tatum came out 2.1% larger than NASM (600000 B vs 587500 B) — a real difference for size-sensitive targets like boot sectors and ROMs, and this project itself targets 8086.

There are two independent root causes:

1. `mov gpr64, imm32` has only the sign-extended path. In 64-bit mode x86's `B8+r id` writes a **32-bit destination register** and the hardware zero-extends the result into r64, so a non-negative 32-bit constant takes that route, saving 1–5 bytes with a perfectly correct value. In the current model "written width" and "operand width" are the same quantity (`width`), which cannot express this.
2. A base-less address `[reg*s]` lands on the "SIB base=101 + disp32" absolute path and drags 4 useless disp32 bytes along. Every `s ∈ {2,3,5,9}` can be rewritten as `[reg + reg*(s-1)]` (base and index being the same register), and `s-1 ∈ {1,2,4,8}` happens to be a legal scale.

## 2. Decision

### D1 A new immediate code `idz`: the zero-extended short form of `mov gpr64, imm`

One row is added on the data side, placed **before** `C7/0+iz`:

```
mov         gpr64,imm         GPR.NONE:B8/o+idz        -
mov         gpr64,imm         GPR.NONE:C7/0+iz         -
mov         gpr64,imm         GPR.NONE:B8/o+io         -
```

The semantics of `idz` (one code fixing three things at once, so the `GPR.` flag group needs no new member):

- **the field is 4 bytes, with no sign extension**, range `0..0xFFFFFFFF` (unsigned 32-bit);
- **no REX.W is emitted** — `B8+r id` writes a 32-bit register and the hardware does the zero extension; `REX.B` is still emitted from the register number (`r8` → `41 B8`), which does not conflict with omitting REX.W;
- **no `0x66` is emitted** (`width == 8` already suppresses it, so `want_size_prefix` needs no change).

Match phase (`insn_imm_selectable`): the value must fall in `0..0xFFFFFFFF`, and any symbolic reference is `BLOCKED` (both passes agree on length). `BLOCKED` rather than `RANGE`: an out-of-range value should quietly step aside for `C7` (negatives) or `io` (too large), not raise an error.

Ordering: `idz`'s rank sits between `id` and `is` (`IMM_RANK` is a separate rank table, so changing it leaves the existing `InsnDef`/`InsnForm` values alone), which satisfies the "narrower immediate first" generator contract automatically and gets `idz` tried before `iz`.

`mov rax, sym` (elf64) is unaffected: `idz` is `BLOCKED` for symbolic immediates, so it still falls to `C7/iz`'s movabs special path (10 bytes plus an absolute relocation).

### D2 `[reg*s]` (s ∈ {2,3,5,9}) becomes `[reg + reg*(s-1)]`

The change happens in the **parse phase** (`parse_operand`'s address-term handling), right next to the existing `[reg*1] ≡ [reg]`:

- no base and scale ∈ {2,3,5,9} → `base = index = reg`, `scale = s-1`;
- with a base, only scales 1/2/4/8 are allowed: `[rax + rbx*3]` cannot be expressed as "one base plus one scaled index", so it errors (NASM refuses it too);
- the existing rule that `rsp`/`esp` cannot serve as an index (`code == 4`) applies **before** the rewrite, so `[rsp*2]` still errors (same as NASM); `r12` is legal (REX.X supplies bit 4);
- `eval_scale`'s whitelist widens from {1,2,4,8} to {1,2,3,4,5,8,9}, and the message follows.

No rewrite for `[reg*4]`/`[reg*8]`: they are already legal single-index encodings (SIB + disp32) with no shorter equivalent.

### D3 No general "shortest of multiple matches" layer

The analysis note's §3.1 suggests replacing first-match with "collect the first K matching forms, encode each into a scratch buffer, keep the shortest". This batch **does not**, because:

- both gaps here are solved by "one data row plus one index predicate" and "one parse-phase rewrite", each under ten lines;
- the general layer would change emission from `enc_insn_db`'s `return emit_*_form()` to "collect, then emit", while `emit_*_form` raises diagnostics internally (`check_value`, refusing symbolic references, prefix gating). Trial-encoding several forms forces you to tell "the trial failed" from "genuinely wrong", the same risk that made batch E keep the hand-written encoder;
- three invariants — `strict` semantics, diagnostic wording, two-pass length agreement — would all need re-arguing, for a payoff that covers only these two classes.

Keeping first-match and expressing "route by value" as **row order plus immediate-code rank** is what this repo already does (`ibs`/`n1`/`iz` all work that way): consistent and explainable.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Give the `GPR.` flag group a `Z32` (32-bit written width) | The three facts — 4 bytes, no extension, no REX.W — must hold together; split into a flag, there are still `io`/`iz`/`id` combinations with it, and the rank table degrades. An immediate code is where "field width plus extension mode" belongs |
| Loosen the `io` row to 32 bits by value | `io` means "8-byte immediate" elsewhere; loosening it breaks the semantics of `mov rax, imm64` |
| Route every `mov rax, imm32` to `B8+r id` (no REX.W) | A negative (`mov rax, -1`) would be written as `0x00000000FFFFFFFF` — wrong value, so `C7/iz` has to stay |
| Do the `[reg*s]` rewrite inside `mem_analyze` | After a parse-phase rewrite, `mem_addr_bits`, `rex_x`/`rex_b` and the disp decision all reuse the existing path with no new branch; doing it in `mem_analyze` means rebuilding the base/index/scale computation inside the "no base" branch |
| Rewrite `[rax*4]` while we are here | No shorter equivalent exists; rewriting only makes it wrong |

## 4. Consequences

- **Byte changes**: `mov r64, <0..0xFFFFFFFF>` always gets shorter (`mov rax, 0xFFFFFFFF` 10 → 5, `mov r8, 0x1234` 7 → 6); `[reg*s]` (s∈{2,3,5,9}) always loses 4 bytes. **Semantics are unchanged**, and TC-032's leftover "10-byte fallback" disappears over the common value range.
- **`[reg*3/5/9]` goes from an error to encodable** — a language-visible behaviour change that `syntax` must record.
- **`mov rax, 0x80000000`** goes from 10 bytes to 5 (`B8 00 00 00 80`), zero-extended to the source value — exactly the TODO logged in ADR-0031 D2's "Consequences".
- External assumptions that `mov r64, imm32` is always 7/10 bytes break (today only this repo's goldens and unit tests rest on that), and `development-log`'s corpus-size comparison needs re-measuring.
- Diagnostics: the message for `[reg*6]`/`[reg*7]` becomes "address scale must be 1, 2, 3, 4, 5, 8 or 9".

## 5. Review triggers

- NASM changes how `B8+r id` is routed (for instance, using the zero-extended form for negatives too);
- an external contract demands that `mov r64, imm32` be fixed-length (patch-style code generation);
- an `--opt=none|size` switch is introduced (then `idz` must follow it);
- the analysis note's §3.1 general size-selection layer gets built (`idz`'s rank would join a unified cost model).

## 6. References

- Cross-check command: `nasm -f bin` (NASM 3.02) against `tatum --no-config --frontend lang -f bin`, case by case.
- Measured bytes (local, 2026-11-19):

  | Spelling | NASM | Tatum (after this ADR) |
  | --- | --- | --- |
  | `mov rax, 0x1234` | `B8 34 12 00 00` | same |
  | `mov rax, 0xFFFFFFFF` | `B8 FF FF FF FF` | same |
  | `mov rax, -1` | `48 C7 C0 FF FF FF FF` | same |
  | `mov r8, 0x1234` | `41 B8 34 12 00 00` | same |
  | `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00` | same |
  | `mov rax, [rax*2]` | `48 8B 04 00` | same |
  | `mov rax, [rax*3]` | `48 8B 04 40` | same |
  | `mov rax, [r13*2]` | `4B 8B 44 2D 00` | same |
  | `mov rax, [rsp*2]` | error | error (`rsp/r12 cannot be an index register`) |
  | `mov rax, [rax*4]` | `48 8B 04 85 00 00 00 00` | same |

- Analysis note: `temp/analysis/2026-11-19-nasm-gap-analysis.md` §2.2, §3.1 (a temporary report, not committed).
