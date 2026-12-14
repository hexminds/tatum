---
title: "MASM Stage 4: HLL control flow, OPTION switches, and ML64 SEH (L2)"
adr_id: ADR-0237
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: true
---

# ADR-0237 MASM Stage 4: HLL control flow, OPTION switches, and ML64 SEH (L2)

- **Status**: Accepted (2026-12-15 user approved)
- **Date**: 2026-12-15
- **Scope**: `--syntax masm` HLL directives (`.IF`/`.ELSEIF`/`.ELSE`/`.ENDIF`, `.WHILE`/`.ENDW`,
  `.REPEAT`/`.UNTIL`/`.UNTILCXZ`, `.BREAK`/`.CONTINUE`), `OPTION` switches (`CASEMAP`, `DOTNAME`,
  `EXPR16`/`EXPR32`, `PROC`), and ML64 `PROC FRAME` / SEH unwind directives.
- **Predecessors**: ADR-0231 (D7), ADR-0236.

## 1. Background

`ADR-0231` D7 explicitly deferred HLL structured control-flow directives, the `OPTION` table, and
ML64 SEH directives, naming them as review triggers. With B1–B6 landed, Stage 4 closes these
remaining MASM 6.11 / ML64 compatibility items.

## 2. Decision

### D1 HLL structured control flow

- Implement `.IF` / `.ELSEIF` / `.ELSE` / `.ENDIF`, `.WHILE` / `.ENDW`, `.REPEAT` / `.UNTIL` /
  `.UNTILCXZ`, `.BREAK [.IF cond]`, `.CONTINUE [.IF cond]` in the assembler directive layer
  (`src/lang_asm_masm_hll.c`), reusing `asm_encode_synthetic` and unique generated branch labels
  (`@@HLL_...`) so forward/backward branch relaxation works identically to user labels.
- Supported conditions: `==`, `!=`, `<`, `<=`, `>`, `>=`, `&` (bit test), `!` (negation), `&&`,
  `||`, and `ZERO?`/`CARRY?`/`SIGN?`/`OVERFLOW?`/`PARITY?` flag predicates.

### D2 `OPTION` switches

- Implement `OPTION` in `src/lang_asm_directive.c`:
  - `CASEMAP:NONE | NOTPUBLIC | ALL` (controls case sensitivity of symbol lookup; default `ALL`
    in MASM).
  - `DOTNAME` / `NODOTNAME` (allow leading `.` on identifiers).
  - `EXPR16` / `EXPR32` (expression evaluator width).
  - `PROC:PRIVATE | PUBLIC | EXPORT` (default `PROC` visibility in object output).

### D3 ML64 `PROC FRAME` and SEH directives

- Accept `PROC FRAME` and prologue unwind directives (`.ALLOCSTACK`, `.PUSHREG`, `.SAVEREG`,
  `.SETFRAME`, `.ENDPROLOG`) in 64-bit COFF (`-f win64`) mode, recording unwind codes to emit
  `.pdata` and `.xdata` sections when `FRAME` procedures are present.

## 3. Rejected alternatives

| Option | Reason |
| --- | --- |
| Expand HLL directives in the preprocessor | HLL condition evaluation (`<`, `>`, `cmp`/`test` width) depends on assembly-time register/type widths |

## 4. Consequences and review

- **Positive**: Completes MASM 6.11 HLL/OPTION and ML64 SEH compatibility.
- **Negative**: Adds a HLL label/branch stack and `.pdata`/`.xdata` emission in `win64`.
- **Review triggers**: Need for custom `OPTION PROLOGUE:macro` / `EPILOGUE:macro` hooks.
