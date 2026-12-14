---
card_id: TC-366
title: MASM Stage 4 HLL control flow, OPTION switches, and ML64 SEH
level: L2
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0237]
related_inv: [INV-01, INV-06, INV-08]
---

# TC-366 MASM Stage 4: HLL, OPTION, and ML64 SEH (ADR-0237)

## Goal

Implement HLL structured control flow (`.IF`/`.ELSEIF`/`.ELSE`/`.ENDIF`, `.WHILE`/`.ENDW`,
`.REPEAT`/`.UNTIL`/`.UNTILCXZ`, `.BREAK`/`.CONTINUE`), `OPTION` switches (`CASEMAP`, `DOTNAME`,
`EXPR16`/`EXPR32`, `PROC`), and ML64 `PROC FRAME` / SEH unwind directives.

## Basis

- `docs/adr/0237-masm-hll-option-seh.md` (Proposed; must be Accepted before coding).

## Change Level & Rationale

L2: Adds new language-visible MASM directives and Win64 SEH metadata. Requires `Accepted` `ADR-0237`
and `Confirmed` `TC-366`.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_asm_masm_hll.c` (new, added to `src/CMakeLists.txt`): HLL control-flow stack, condition
  parser (`cmp`/`test`/`jcc` synthesis), and `.IF`/`.WHILE`/`.REPEAT`/`.BREAK`/`.CONTINUE` codegen.
- `src/lang_asm_internal.h` / `src/lang_asm_output.c`: Add `MasmHllCtx`, `OPTION` flags, and SEH
  unwind state on `Asm`.
- `src/lang_asm_directive.c`: Route HLL directives, `OPTION` switches, and SEH directives.
- `src/lang_asm_masm_proc.c`: Support `PROC FRAME` and `.pdata`/`.xdata` emission in `win64`.
- `tests/unit/test_lang_asm.c`: Positive and negative tests for HLL, `OPTION`, and `PROC FRAME`.
- Docs (EN + ZH): `docs/syntax-v0.1.md`, `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

- HLL conditions emit `cmp`/`test` + conditional jumps to unique generated labels via
  `asm_encode_synthetic` and `define_label` (Pass 1), participating naturally in branch relaxation.
- `OPTION` switches update `Asm` state in both passes identically.
- `PROC FRAME` records unwind operations between `PROC FRAME` and `.ENDPROLOG`, emitting `.xdata`
  `UNWIND_INFO` and `.pdata` `RUNTIME_FUNCTION` entries in `-f win64`.

### 3. Compatibility & Impact

- Existing MASM sources without HLL/`OPTION`/`FRAME` are unaffected.

### 4. Rejected Alternatives & Reasons

- Preprocessor-level HLL expansion: rejected because operand widths require assembly-time types.

### 5. Verification

- Hand-derived byte checks in `test_lang_asm` for `.IF`/`.WHILE`/`.REPEAT`/`.BREAK`/`.CONTINUE`,
  `OPTION CASEMAP:NONE`, and `PROC FRAME` `.pdata`/`.xdata` output; full Debug/Release `ctest`.
