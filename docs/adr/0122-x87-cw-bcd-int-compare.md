---
title: The x87 control word and BCD/integer compare family (with WAIT prefix order and the m80 type word)
adr_id: ADR-0122
version: 1.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0122 The x87 control word and BCD/integer compare family (with WAIT prefix order and the m80 type word)

- **Status**: Accepted (2026-11-30T10:12:00+08:00; the user chose "approve the full plan" on the option card, i.e. approved D1–D6 and TC-170 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `tools/insns.dat` (7 data rows), `tools/xref_access.dat` (5 memory-access classifications), `tools/gen_insn_tables.py` (new type word `m80` and x87 whitelist), `src/lang_asm.c` (WAIT prefix-order fix), `src/lang_insn_tables.h` (generated artifact), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`
- **Related**: ADR-0115 (coverage audit; the report's candidate-gap section lists `fstcw`/`fbld`/`fbstp`/ `ficom`), ADR-0121 (the previous batch's PCLMUL aliases), ADR-0054 (forensic tiers), ADR-0074 D3 (NASM byte-for-byte criteria approach)

## 1. Background and problem

The TC-163 audit report lists 4 x87 mnemonics as candidates. A read-only probe (`temp/probe`) produced two sets of facts:

**① What is missing is the form, not the semantics.** NASM and the SDM agree, and the encodings are all within the existing `X87` specification:

| Source | NASM 3.02 bytes | tatum |
| --- | --- | --- |
| `fstcw word [rax]` | `9b d9 38` | `AS121 unsupported instruction 'fstcw'` |
| `fstcw [eax]` | `9b 67 d9 38` | same as above |
| `fbld tword [eax]` / `fbld [eax]` | `67 df 20` | same as above |
| `fbstp tword [rax]` / `fbstp [eax]` | `df 30` / `67 df 30` | same as above |
| `ficom word [eax]` | `67 de 10` | same as above |
| `ficom dword [eax]` | `67 da 10` | same as above |
| `ficomp word [eax]` | `67 de 18` | same as above |
| `ficomp dword [eax]` | `67 da 18` | same as above |

**② Two secondary findings, neither of which "add a data row" can cover.**

- **Width-default approach**: when there is a **unique width**, tatum **already** accepts size-less memory operands (`fnstcw [eax]`=`67 d9 38`, `fldcw [eax]`, `movss xmm0, [eax]`, `sgdt [eax]` are all byte-for-byte with NASM), and only requires an explicit width when **several widths coexist** (`fld [eax]`, `fiadd [eax]` report `AS119`). But in the type-word table `m80` only has `m80!` (width required), while `m16` has both `m16`/`m16!` — so `fbld [eax]` is rejected for "must write tword", even though `fbld` has only the one 80-bit form. This contradicts the existing `fstcw`/`fnstcw` approach.
- **WAIT prefix order**: for `fstsw word [eax]`, tatum measured `67 9B DD 38`, while NASM emits `9B 67 DD 38`. `9B` (FWAIT) is a **standalone instruction** and must come before the address-size prefix; tatum emits `0x67` first at the statement level and then lets the instruction body emit `9B`, so the order is reversed. The existing cases all use `[rax]`/`[bx]` (no `67`), so this deviation was never caught by the matrix. The newly added `fstcw [eax]` in this batch would hit it directly.

The four candidates are judged to be an **omission, not an intentional deviation**: the SDM's `FSTCW`/`FBLD`/`FBSTP`/ `FICOM`/`FICOMP` are the regular forms `D9 /7`, `DF /4`, `DF /6`, `DE|DA /2`, `DE|DA /3`; `fnstcw` (`D9 /7` without WAIT), `fld m80!`, and `fiadd m16!/m32!` are already in the table — what is missing are the rows of the same family that were left out.

`fstcw` is the standard compiler exit on the `fnstcw` + `fldcw` rounding-mode-switch path (the implementation of `_control87`); without it, code that needs to change the rounding mode will inevitably hit `AS121`.

## 2. Decisions

- **D1 Add 7 data rows** (the x87 section of `tools/insns.dat`):

  ```
  fstcw     m16    X87.WAIT.D9:7/m  -
  ficom     m16!   X87.DE:2/m       -
  ficom     m32!   X87.DA:2/m       -
  ficomp    m16!   X87.DE:3/m       -
  ficomp    m32!   X87.DA:3/m       -
  fbld      m80    X87.DF:4/m       -
  fbstp     m80    X87.DF:6/m       -
  ```

  `fstcw` uses `m16` (not `!`): consistent with `fstsw m16` and `fnstcw m16`, where a unique width needs no written prefix. `ficom`/`ficomp` use `m16!`/`m32!`: two widths coexist, so an explicit size is required per the current approach. `fbld`/`fbstp` use the new `m80` (see D2). Placement follows the existing groups: `fstcw` right after `fnstcw`; `ficom`/`ficomp` right after `fidivr` (end of the integer family); `fbld`/`fbstp` right after `fistp` (load/store group).
- **D2 Add the type word `m80` (width omittable)**, isomorphic to the existing `m16`/`m16!` split: the generator's type-word table adds `"m80"` (`K_VPATH`, `F_MEM_ONLY`, `mem_w = 10`, `H_TWORD`, **without** `F_MEM_REQ`), and the `X87_MEM_TYPES` whitelist adds `m80`. Type words 84 → **85**. Rejected "use `m80!` plus a data row": that would make `fbld [eax]` always report `AS119`, contradicting the already-working `fnstcw [eax]` approach and leaving a NASM-assemblable spelling as an audit candidate.
- **D3 Fix the WAIT prefix order (BUG-032)**: the `9B` emitted by `emit_x87_form()` is changed to be emitted **before** the statement-level prefix group (`rep`/`lock`, segment overrides, `0x67`). The implementation takes a "strip the first byte" form: after `dispatch_insn()` produces `tmp`, if the first byte is `0x9B` emit it first and then assemble from `tmp.data + 1`; `body_shift` is computed against the new `b->len` before assembly, and relocation/RIP-fill offsets shift with the whole, with no other change. Without a prefix the bytes are unchanged (`9B` was already first); with a prefix it matches NASM (`9B 67 …`). The existing FIXED forms `fwait`/`finit`/`fstsw ax` are unaffected.
- **D4 Memory-access classification**: add `fstcw w`, `ficom r`, `ficomp r`, `fbld r`, `fbstp w` (same approach as `fnstcw w`, `fiadd r`, `fstp w`).
- **D5 Criteria**:
  - Matrix: add 8 cases — `fstcw word [rax]`, `fstcw [eax]` (verify 9B before 67), `fstsw word [eax]` (a regression point for the same fix), `fbld [eax]`, `fbstp [eax]`, `ficom word [eax]`, `ficom dword [eax]`, `ficomp dword [eax]`.
  - Unit tests: 7 positive encoding rows (across three modes and both explicit/omitted-width paths), `ficom [eax]` and `fiadd [eax]` still report `AS119` (multiple widths require an explicit one), the `fbl` alias is rejected, and `lang_is_mnemonic` positive/negative cases.
  - Disassembly round-trip: `fbld`/`fbstp` render `tword`, `ficom`/`ficomp` render `word`/`dword`, and `fstcw` is still split into `fwait` + `fnstcw` (same approach as `fstsw`; `9B D9 38` is not fused into a single `fstcw`).
- **D6 Explicitly do not follow NASM's x87 default width**: for **multi-width** spellings like `ficom [eax]`, `fiadd [eax]`, `fld [eax]`, NASM silently picks 32 bits, while tatum keeps reporting `AS119`. This is a recorded intentional deviation (explicit size preferred for readability) and is not changed in this batch; `ficom [eax]` therefore stays as an audit candidate, and ADR-0115's candidate count only drops by 3.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Use `m80!` without adding the `m80` type word | Only solves "this instruction exists"; `fbld [eax]`/`fbstp [eax]` are still rejected, contradicting the working `fnstcw [eax]` fact, and the audit candidates do not decrease |
| Make all x87 memory forms follow NASM's 32-bit default | Would silently encode `fld [eax]` as dword — exactly the width-guessing `AS119` is meant to block; the impact covers the whole family and needs a separate ADR |
| Move `9B` before all prefixes inside `emit_x87_form()` | The function only writes the instruction body; `0x67` is emitted at the statement level, so the function cannot move it forward — `9B` can only be split out at assembly time |
| Only change the data rows, not the WAIT prefix order | The newly added `fstcw [eax]` would encode `67 9B D9 38`, one byte off from NASM — the most dangerous `diff`-class deviation |
| Also fill the whole x87 family beyond `fisttp` (`fcmov`, `fxtract`, etc.) | Those are already in the table; this batch only takes the four listed by the audit plus `ficomp` (a same-family symmetry) |

## 4. Consequences

**Positive**: the x87 control-word and BCD/integer-compare family is filled in, so `_control87`-style code works; the type-word table gains the `m80`/`m16` split, removing the "two width approaches in one family" contradiction; the WAIT prefix order aligns with NASM, eliminating a silent byte difference in the matrix.

**Negative**: the type-word count (84→85), the instruction-form count, the matrix case count, and the `test_lang_asm` check items all have to be synced; the assembly site in `src/lang_asm.c` gains a "strip the first byte" branch, and if any other instruction later starts with `0x9B` this must be re-checked (currently only the x87 WAIT form does). `ficom [eax]` stays as a candidate, so the audit candidates only drop by 3.

**Review triggers**: if the project later decides to follow NASM's x87 default width (D6), the `F_MEM_REQ` values of `m16!`/`m32!`/ `m80` must be re-evaluated as a whole.

**Acceptance**: 8 matrix cases byte-for-byte identical; unit-test positive and negative cases pass; disassembly round-trip consistent; audit candidates 326→323 and `--check` reproduces byte-for-byte; all three criteria and the Debug/Release CTest are green with zero build warnings.
