---
title: P20 Batch 30: x87 implicit zero-operand forms
adr_id: ADR-0151
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0151 P20 Batch 30: x87 implicit zero-operand forms

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (22 forms), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (`--check` re-verification only), `.ai/sessions/`
- **Related**: ADR-0115 (P20 gap-fill process), ADR-0074 (NASM dialect), ADR-0122 (precedent for fixed x87 forms), ADR-0054 (evidence hierarchy)

## 1. Background and problem

NASM accepts a **zero-operand spelling** for x87 stack-register instructions and supplies the implicit `st(1)` by a fixed convention (arithmetic families expand to the `p` form `st(1), st(0)`). Tatum currently registers only explicit register/memory forms and rejects all zero-operand inputs:

```
fadd  → error[AS081]: instruction 'fadd' expects 2 operands, got 0
fld   → error[AS081]: instruction 'fld' expects 1 operand, got 0
```

The existing table already uses `void FIXED.<bytes>` for `fcom`/`fcomp`/`fucom`/`fucomp`/`fxch`/`faddp` and all operand-less x87 constants; this batch completes that existing pattern for the remaining 22 mnemonics. **No change to the encoder, matcher, generator or diagnostic codes.**

## 2. Upstream basis and measured bytes

SDM's x87 instruction pages make `st(1)` the hardware default when the operand is omitted (`FADD ST(1), ST(0)` etc.), and the NASM manual chapter F does the same. Under the evidence hierarchy of ADR-0054, semantics come from SDM and byte-for-byte criteria from NASM 3.02. **All 22 mnemonics were measured successfully** (`bits 64`, `nasm -f bin`):

| Mnemonic | NASM bytes | Implicit semantics |
| --- | --- | --- |
| `fld` | `D9 C1` | `fld st(1)` |
| `fst` | `DD D1` | `fst st(1)` |
| `fstp` | `DD D9` | `fstp st(1)` |
| `fadd` | `DE C1` | `faddp st(1), st(0)` |
| `fmul` | `DE C9` | `fmulp st(1), st(0)` |
| `fsub` | `DE E9` | `fsubp st(1), st(0)` |
| `fsubr` | `DE E1` | `fsubrp st(1), st(0)` |
| `fdiv` | `DE F9` | `fdivp st(1), st(0)` |
| `fdivr` | `DE F1` | `fdivrp st(1), st(0)` |
| `ffree` | `DD C1` | `ffree st(1)` |
| `fcomi` | `DB F1` | `fcomi st(0), st(1)` |
| `fcomip` | `DF F1` | `fcomip st(0), st(1)` |
| `fucomi` | `DB E9` | `fucomi st(0), st(1)` |
| `fucomip` | `DF E9` | `fucomip st(0), st(1)` |
| `fcmovb` | `DA C1` | `fcmovb st(0), st(1)` |
| `fcmove` | `DA C9` | `fcmove st(0), st(1)` |
| `fcmovbe` | `DA D1` | `fcmovbe st(0), st(1)` |
| `fcmovu` | `DA D9` | `fcmovu st(0), st(1)` |
| `fcmovnb` | `DB C1` | `fcmovnb st(0), st(1)` |
| `fcmovne` | `DB C9` | `fcmovne st(0), st(1)` |
| `fcmovnbe` | `DB D1` | `fcmovnbe st(0), st(1)` |
| `fcmovnu` | `DB D9` | `fcmovnu st(0), st(1)` |

For comparison, the existing zero-operand forms of `fcom`/`fcomp` are `D8 D1`/`D8 D9` (`st(1)`), isomorphic to the table above. NASM accepts only the zero-operand spelling, not other implicit spellings beyond `fadd st`; the implicit operand supplied for `fld`/`fst`/`fstp`/`ffree`/`fcmov*` is a **stack register**, not the `p` form.

## 3. Decisions

1. **Add 22 `void FIXED.<bytes>` rows**, each next to its own family (`fld`/`fst`/`fstp` under load/store, the six arithmetic rows under x87 arithmetic, the `ffree`/`fcomi` cluster under compare/control, and the eight `fcmov*` rows under conditional move).
2. **Reuse the `FIXED` kind**: implicit operands are encoded in fixed bytes, as the existing `faddp void`/`fcom void` rows already do; no new encoding kind, type word, `BC` marker or diagnostic code.
3. **Capability key `-`**: as for all existing x87 rows (`x87` participates only in CPU model closure, not in data rows).
4. **xref disambiguation only**: zero-operand forms have no memory operand and need no new entry (the generator writes `acc = 0` for missing accesses); but because `fld`/`fst`/`fstp` gain a zero-operand count, the existing entries must be rewritten as `fld:1`/`fst:1`/`fstp:1` as the generator requires, with unchanged semantics.
5. **Disassembly text follows the single data source**: the new `FIXED` rows win at rank 0 and, for identical bytes, take the earlier row, so all 22 byte patterns render in the zero-operand spelling (e.g. `fld` for `D9 C1` rather than `fld st1`, and `fadd` for `DE C1` rather than `faddp`); re-encoded bytes are unchanged. No existing DecCase pins these bytes (verified), and new cases cover all 22.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Let the matcher treat zero operands as omitted explicit operands (`fadd` falling through to `fadd st`) | Would encode `D8 C1`, differing from NASM's `DE C1`; and the implicit operand of `fld`/`fst` is `st(1)` rather than `st(0)`, so no uniform rule works |
| Inject default operands in source (rewrite `fadd` as `faddp st(1), st(0)`) | Requires a per-mnemonic hard-coded rewrite table, violating INV-03 (behaviour driven by data); `fld`/`fst`/`ffree`/`fcmov*` are not `p` forms |
| Fill only the six arithmetic rows and leave the rest as gaps | NASM accepts all 22, so leaving half would keep audit candidates open; `fcmov*` and `fcomi*` use the same model |
| Add an x87-specific encoding kind for implicit operands | Bytes are fixed with no ModRM, so `FIXED` already suffices; a new kind would add generator and disassembler branches for no gain |
| Restrict the zero-operand spelling to `--syntax nasm` | The implicit operand is SDM semantics, not a NASM dialect difference; existing `fcom void` is not dialect-restricted either |

## 5. Verification and risks

- Red stage: all 22 mnemonics currently report `AS081` (measured); new positive cases fail first.
- Green stage: append 22 data rows → `gen_insn_tables.py` → `check_insn_tables.py`; unit tests match NASM byte-for-byte; 22 matrix entries all `same`; disassembly DecCases plus full round trip (text → re-encoded bytes unchanged).
- Risk 1: disassembly text changes (22 byte patterns). No existing DecCase pins them (verified), new cases cover all 22; the criterion remains "re-encoded bytes identical".
- Risk 2: several byte patterns map to multiple mnemonics (six groups such as `DE C1`). The assembler matches uniquely by zero-operand signature; the disassembler takes the new zero-operand row via "rank 0 + earlier row", with no ambiguity.
- Risk 3: the CPUID level of `fcmov*` (P6) is outside gating, consistent with the existing two-operand `fcmov*` rows and not expanded in this batch.

## 6. Negative consequences and review triggers

- **Negative consequences**: x87 zero-operand spelling becomes available to both frontends; disassembly text switches to the zero-operand spelling for some bytes, so downstream consumers relying on the old text need to adapt (re-encoded bytes are unaffected).
- **Review triggers**: (1) NASM changes the zero-operand convention or rejects any of these; (2) SDM revises the implicit `st(1)` rule; (3) disassembly round-trip tests show new `db` fallbacks.
