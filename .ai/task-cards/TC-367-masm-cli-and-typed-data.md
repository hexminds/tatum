---
card_id: TC-367
title: MASM CLI object-format gate and typed data directives
level: L2
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0231, ADR-0236]
related_inv: [INV-01, INV-06, INV-07, INV-08]
---

# TC-367 MASM CLI Object-Format Gate & Typed Data Directives

## Goal

1. Align `src/cli_run.c` with `ADR-0236` D4 so `--syntax=masm` accepts `-f bin`, `-f omf`,
   `-f win32`, and `-f win64`.
2. Support MASM type keywords (`BYTE`, `SBYTE`, `WORD`, `SWORD`, `DWORD`, `SDWORD`, `FWORD`,
   `QWORD`, `TBYTE`, `OWORD`, `REAL4`, `REAL8`, `REAL10`) as data definition directives (aliases of
   `DB`, `DW`, `DD`, `DF`, `DQ`, `DT`, `DO`), enabling real-world ML64 sources such as
   `matum/bootstrap/stage1.asm` to assemble end-to-end.

## Basis

- `docs/adr/0236-masm-b6-segments-and-objects.md` D4 (`--syntax masm` opens `-f omf`, `win32`, `win64`).
- Real-world verification on `matum/bootstrap/stage1.asm` (49,102 lines): lines 1–47530 passed,
  line 47531 failed on `DWORD 131071` and line 47572 on `DWORD ?`.

## Change Level & Rationale

L2: Opens CLI `--syntax masm` object formats per Accepted `ADR-0236` and adds MASM typed data
directives.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/cli_run.c`: Allow `--syntax=masm` with `-f bin`/`omf`/`win32`/`win64` (keep `--syntax=asm86`
  restricted to `-f bin`).
- `src/lang_asm_directive.c`: Add `masm_data_alias()` mapping `BYTE`/`SBYTE`->`db`,
  `WORD`/`SWORD`->`dw`, `DWORD`/`SDWORD`/`REAL4`->`dd`, `FWORD`->`df`, `QWORD`/`REAL8`->`dq`,
  `TBYTE`/`REAL10`->`dt`, `OWORD`->`do`, and wire it into `masm_data_directive()` (guarding
  against `PTR` in `mov dword ptr [...]`).
- `src/lang_asm_encode.c`: Add `lea` to `asm86_no_width` so `lea reg, typed_label` does not report
  `AS120` operand size mismatch.
- `tests/unit/test_lang_asm.c`: Add unit tests for `BYTE`/`WORD`/`DWORD`/`QWORD` initializers and `?`.
- Docs (EN + ZH): `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

- Reuse `masm_data()` completely by normalizing type-named data directives via `masm_data_alias()`.

### 3. Compatibility & Impact

- Existing `DB`–`DO` and `STRUCT`/`LOCAL`/`PROC` type usage are unaffected (`masm_type_find` already
  checked `!masm_data_directive(h->text)`).

### 4. Rejected Alternatives & Reasons

- Rewriting `DWORD` in `preproc_masm.c`: rejected because `DWORD` is also used in `EXTERN x:DWORD`,
  `DWORD PTR`, and `LOCAL x:DWORD`.

### 5. Verification

- `test_lang_asm` unit tests for `BYTE`/`WORD`/`DWORD`/`QWORD` (initialized, `?`, `DUP`).
- End-to-end `tatum.exe --syntax masm -f win64` assembly of `matum/bootstrap/stage1.asm`.
- Debug/Release `ctest` and doc gates.
