---
title: "P20 prerequisite decision: NASM {vex} statement prefix"
adr_id: ADR-0143
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0143 P20 prerequisite decision: NASM `{vex}` statement prefix

- **Status**: Accepted (2026-12-01T00:21:51+08:00, user confirmed "start work per the plan": implement only the `{vex}` mechanism, no AVX-VNNI data rows)
- **Date**: 2026-12-01
- **Scope**: `src/lang_asm.c` (statement entry, instruction encode dispatch, form matching), `src/diag_codes.def` and `src/diag_codes_table.h`, `docs/diagnostics.md` (regenerated), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/development-status.md`, `docs/development-log.md`, `.ai/sessions/`
- **Related**: ADR-0002 (first-match on forms), ADR-0054 (evidence hierarchy), ADR-0074 (NASM dialect byte-for-byte criteria), ADR-0115 D5 (separate card for each candidate gap-fill)

## 1. Background and problem

Among the 138 remaining audit candidates is a family of AVX-VNNI VEX forms: for the same mnemonic (e.g. `vpdpbusd`), NASM 3.02 emits EVEX by default and emits VEX only when `{vex}` is written explicitly. Measured (`bits 64`, `-f bin`):

| Source | NASM 3.02 bytes |
| --- | --- |
| `vpdpbusd xmm0, xmm1, xmm2` | `62 f2 75 08 50 c2` |
| `{vex} vpdpbusd xmm0, xmm1, xmm2` | `c4 e2 71 50 c2` |
| `vaddps xmm0, xmm1, xmm2` | `c5 f0 58 c2` |
| `{vex} vaddps xmm0, xmm1, xmm2` | `c5 f0 58 c2` |

tatum currently requires the statement head to be `LANG_TOK_IDENT` in `asm_body()`, so `{vex} ...` falls into `AS165`; `enc_insn_db()` also selects forms purely by row order, with no input meaning "this time a VEX form is mandatory". Even if VEX data rows were added to `insns.dat`, INV-04 (first match) and their position relative to the existing EVEX rows would prevent NASM's bytes from being produced; reordering rows just for these instructions would change the existing output of other mnemonics.

So a general **encoding-selection mechanism** is added first, and the AVX-VNNI data gap-fill batch is opened afterwards. This ADR covers only the mechanism and introduces no new mnemonic, capability key or data row.

NASM 3.02 manual §8.11 states that `{vex}` forces VEX encoding, while `LATEVEX` / `NOEVEX` are broader statement-level switches. Additional boundary measurements:

- `{VEX}` is accepted in any case; writing `{vex} {vex}` twice still passes, with NASM issuing only a redundant-prefix warning and unchanged bytes;
- `{vex} mov eax, ebx`, `{vex} vaddps xmm0{k1}, ...` and `{vex} rep movsb` are all rejected by NASM with `instruction not encodable with {vex} prefix`;
- `{vex}` following a label encodes normally (`foo:\n{vex} vaddps ...`).

## 2. Decisions

1. **Syntax placement**: `{vex}` is a **statement-level encoding-selection prefix** of the NASM dialect, not an operand decorator. Recognise three consecutive tokens `{` / `vex` (case-insensitive) / `}` at the statement head only when `a->nasm` is true; in the default dialect it is unrecognised and still reports `AS165`. Repeated prefixes are stripped in a loop, idempotently, with no new warning.

2. **Parse location**: recognise and strip `{vex}` in `asm_body()` after label stripping and before pseudo-instruction dispatch. Once stripped, only the instruction path is allowed: a pseudo-instruction, data directive, `times`, `rep`/`lock` or a segment prefix following `{vex}` always reports `AS259`; `{vex}` after a label follows the same path, matching the NASM measurements.

3. **Encoding selection**: pass `force_vex` and the prefix source location as local parameters through `encode_insn()` → `dispatch_insn()` → `enc_insn_db()`; do not write them into `Operand` or the global `Asm` state, to avoid polluting the two-pass assembly. At the entry of `enc_insn_db()`, first scan whether the mnemonic has any `.kind == 0` form; if not, report `AS259` immediately. The match loop skips forms with `.kind != 0`; VEX forms still follow INV-04 first-match, and the emission stage is unchanged.

4. **Diagnostics**: add `AS259` (error): "the NASM `{vex}` prefix cannot be used for this instruction or position". Two message texts share the code: `'{vex}' requires a VEX-encoded form
   of '%s'` and `'{vex}' must directly precede an instruction`.
   Regenerate `src/diag_codes_table.h` and `docs/diagnostics.md` with `tests/gen_diag_codes.py`; do not reuse `AS074`, because `{vex}` is not a decorator and reporting "unknown decorator" would direct the user toward operand syntax.

5. **Not doing**: `{evex}`, `LATEVEX`, `NOEVEX`, new CPU keys, data rows in `tools/insns.dat` / `tools/xref_access.dat`, the generated instruction tables, and the 16 mnemonics / 32 forms of AVX-VNNI; these land in separate later ADRs/TCs.

## 3. Alternatives and reasons for rejection

| Alternative | Why rejected |
| --- | --- |
| Insert VEX rows before EVEX rows and rely on row order to select VEX by default | Would change the default bytes of existing mnemonics and violate INV-04; NASM's default for AVX-VNNI is precisely EVEX |
| Treat `{vex}` as an operand decorator in `parse_decorators()` | `{vex}` appears before the mnemonic and affects the form selection of the whole instruction; putting it in `Operand` would lose the semantics during alias expansion and operand copying |
| Add `LATEVEX`/`NOEVEX` CPU names and switch globally with the `cpu` directive | Would change the `cpu` namespace and make every later instruction in the file default to VEX, a far wider impact than an explicit prefix |
| Add a new encoding-kind marker in `tools/insns.dat` | Would change both the generator and the generated-artifact contract; the generator already maps `.kind == 0` unambiguously to VEX, so a second classification is unnecessary |
| Reuse `AS074` with "unknown decorator" text | Inconsistent with the statement-head position in `asm_body()`; the diagnostic would mislead toward operand decorators such as `{k1}`/`{z}` |
| Report an error for repeated `{vex}` | NASM only warns and leaves the bytes unchanged; with no warning channel in this batch, idempotent acceptance is closer to the criterion |

## 4. Consequences

**Positive**

- The AVX-VNNI VEX family can be filled with data rows only, without changing instruction-table row order or any existing bytes.
- The NASM dialect gains a general reusable VEX-forcing switch, so later late-VEX families need no parser change.
- When no VEX form exists, a dedicated diagnostic is emitted instead of zero-byte output or a misleading operand-type error.

**Negative**

- One new diagnostic code, requiring regeneration of the diagnostic document and code table; three static function signatures change.
- `{vex}` is available only in the NASM dialect; default-dialect users must switch dialects and cannot mix styles.
- NASM warns on repeated `{vex}`, while tatum accepts it idempotently without a warning; this is recorded as a registered deviation in the syntax document.
- Forcing VEX is rejected even when an EVEX form is available; this is intentional semantics, not a defect.

## 5. Review triggers

Re-evaluate this decision if any of the following holds:

- any of `{evex}`, `LATEVEX` or `NOEVEX` is required;
- a NASM diff case appears where `{vex}` succeeds on both sides but produces different bytes;
- a data row is semantically VEX but its generated `.kind` is not 0;
- `{vex}` combined with an alias family or immediate decorators silently selects the wrong form.

## 6. Basis

- NASM 3.02 manual §8.11 (encoding prefixes) and Appendix F (feature flags).
- The NASM 3.02 byte-for-byte measurements in §1 above; `iced-x86` is not a criterion.
- `src/lang_asm.c`: the existing layering of `asm_body()`, `encode_insn()`, `dispatch_insn()`, `enc_insn_db()` and `parse_decorators()`.
- `tools/gen_insn_tables.py`: `VEX.*` descriptors generate `.kind = 0`, `EVEX.*` descriptors generate `.kind = 6`.
- `docs/charter.md` §5 INV-02/INV-04/INV-06.
