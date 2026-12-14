---
card_id: TC-365
title: MASM B6 segment models, startup directives, and object output
level: L3
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0231, ADR-0236]
related_inv: [INV-01, INV-06, INV-07, INV-08]
---

# TC-365 MASM B6 Segment Models & Object Output (ADR-0231 B6 / ADR-0236)

## Goal

Implement MASM B6:
1. `.MODEL compact | medium | large | huge | flat` (plus optional language qualifier) and `@CodeSize`/`@DataSize`.
2. 64-bit ML64 simplified segments (`.code`/`.data`/`.data?`/`.const`) without `.MODEL`.
3. `GROUP` / `DGROUP` directives, `.STARTUP`, `.EXIT`, `.DOSSEG`, `.RADIX`.
4. `--syntax masm` object output (`-f omf`, `-f win32`, `-f win64`) with `PUBLIC`, `EXTERN`/`EXTRN`, `EXTERNDEF`, `END [entry]`, and `tatum-link` integration.

## Basis

- `docs/adr/0231-masm-completeness.md` D2/D6.
- `docs/adr/0236-masm-b6-segments-and-objects.md` (Proposed; must be Accepted before coding).

## Change Level & Rationale

L3: Expands `--syntax masm` from `-f bin`-only to OMF/COFF object output and adds `.MODEL`/`.STARTUP`/`.EXIT`/`.RADIX`/`GROUP` semantics. Requires `Accepted` `ADR-0236` and `Confirmed` `TC-365`.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_asm_directive.c`: Extend `masm_model_stmt`, allow 64-bit simplified segments without `.MODEL`, implement `GROUP`, `.STARTUP`, `.EXIT`, `.DOSSEG`, `.RADIX`, `END [entry]`, and wire `PUBLIC`/`EXTERN`/`EXTRN`/`EXTERNDEF` into `asm_global_extern`.
- `src/lang_asm_internal.h` / `src/lang_asm_output.c`: Add `masm_radix` (default 10) and `masm_dosseg` / `masm_entry` fields on `Asm`, and pass `masm_entry` to OMF `MODEND` / object output.
- `src/lang_asm_eval.c`: Respect `a->masm_radix` for unsuffixed numeric literals when `--syntax masm` is active.
- `src/cli.c`: Allow `--syntax masm` with `-f omf`, `-f win32`, and `-f win64` (remove bin-only restriction for MASM).
- `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_omf.c`, `tests/unit/test_lang_obj.c`: Add unit and link e2e tests.
- Docs (EN + ZH): `docs/syntax-v0.1.md`, `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

- Reuse `Asm.groups` for `GROUP` / `DGROUP` so OMF `GRPDEF` emission works identically to NASM.
- Reuse `asm_global_extern` for `PUBLIC`/`EXTERN`/`EXTRN`/`EXTERNDEF` (stripping optional MASM `:type` qualifiers such as `:PROC`, `:DWORD`, `:QWORD`).
- For 64-bit (`a->bits == 64`), map `.code`/`.data`/`.data?`/`.const` to `.text`/`.data`/`.bss`/`.rdata` without requiring `.MODEL`.

### 3. Compatibility & Impact

- Existing `.MODEL tiny|small` under `-f bin` produces unchanged bytes.
- NASM/ASM86 dialects are unaffected.

### 4. Rejected Alternatives & Reasons

- Implementing a separate MASM-only object writer: rejected due to duplicating COFF/OMF emission logic.

### 5. Verification

- Hand-derived byte checks in `test_lang_asm` for `.MODEL flat`, `.STARTUP`/`.EXIT`, `.RADIX`, `GROUP`.
- OMF/COFF object & `tatum-link` e2e tests for 16/32-bit OMF and 64-bit PE32+ MASM sources.
- Full Debug/Release `ctest` and doc gates.
