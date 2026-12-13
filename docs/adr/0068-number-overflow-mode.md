---
title: The semantics of narrowing sites and the two `--number-overflow` modes
adr_id: ADR-0068
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0068 The semantics of narrowing sites and the two `--number-overflow` modes

- **Status**: Accepted (funnyddq chose "丙" on 2026-11-22: the default stays `error`, a new `--number-overflow <error|warn>` is added, and the `warn` mode reproduces NASM's warning + truncation + still emits the artifact. Language-visible behavior + CLI contract + config item; per `process/change-control.md` §1 this is L2, needing an ADR + task card TC-102)
- **Date**: 2026-11-22
- **Scope**: `src/lang_asm.c` (range checks and data emission), `src/cli.c`, `src/config.c` / `src/config.h`, `include/tatum/tatum.h`, `src/lang_asm.h` / `src/lang_run.c`, `src/diag_codes.def` (new code `AS241`), `docs/syntax-v0.1.md` §9.7, `docs/keywords.md`, `docs/03-requirements.md` (FR-96), `docs/07-traceability.md`
- **Related**: ADR-0031 (D2 no silent truncation), ADR-0039 (multi-error recovery), ADR-0051 (`%assign` pure numeric), ADR-0057 (suppression table), ADR-0061 (`trunc`), FR-72 / FR-80 / FR-91, TC-101

## 1. Background

The previous round's discussion started from a paraphrase of the NASM manual: **expressions are evaluated as 64-bit integers, then adjusted to the appropriate size according to the place of use**. On checking, what we lack is not the evaluation model — `int64_t` evaluation, wrapping semantics, and `bits` mode not interfering with expression width are already byte-for-byte identical to NASM (`dq 0x7FFF…FFFF + 1` → `…80`, `dq 0xFFFF…FFFF + 1` → all zeros, `dq -2^63-1` → `FF … 7F`, and `dw 0x12345` under `bits 16` does not wrap at 16 bits). What we lack is the **strategy of the "adjust" step**.

The status quo is "reject everything": `db 300`, `mov al, 300`, `dw 0x12345` all report `AS023`, rc=1, and emit no artifact. NASM's default is "warning + truncate + still emit the artifact". So source that assembles under NASM does not pass here.

But "follow NASM and change the default to warning" is wrong, see §2's third measurement. The real problem is that the project **has no upgrade/downgrade mechanism**: the diagnostic system is one-way (warnings can be suppressed by code/prefix, errors cannot), with no `-Werror` / `-Wno-error` layer. So this is not "change a default value", but "fill in a missing mechanism".

## 2. Measurements (NASM 3.02 and Tatum Debug, 2026-11-22)

| Spelling | NASM 3.02 | Tatum status quo |
| --- | --- | --- |
| `db 300` | `warning: byte exceeds bounds` → `2C`, rc=0 | `error[AS023]`, rc=1 |
| `dw 0x12345` | `warning: word exceeds bounds` → `45 23`, rc=0 | `error[AS023]`, rc=1 |
| `dd 0x1FFFFFFFF` | `warning: dword exceeds bounds` → `FF FF FF FF` | `error[AS023]`, rc=1 |
| `mov al, 300` | `warning: byte exceeds bounds` → `B0 2C`, rc=0 | `error[AS023]`, rc=1 |
| `push 0x100000000` | `warning: signed dword exceeds bounds` → **`6A 00`** | `error[AS023]`, rc=1 |
| `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00`, no warning | same bytes |
| `dq 1 << 64` | `01 00 …` (count masked by `& 63`), no warning | `error[EX011]` |

Three key observations:

1. **NASM's severity is a switch, not a language property.** `-Werror` (or per-class `-Werror=number-overflow`) turns the same thing from warning into error with rc 0 → 1; `-w-number-overflow` silences it entirely. That is, NASM's model is "64-bit evaluation + narrow by position + **warn by default**", and "refuse to emit" is a user-chosen mode in NASM. What we lack is exactly that layer of choice.
2. **NASM lets truncation pollute form selection on `push 0x100000000`.** It first decides "the value does not fit imm8", then switches to `6A` (imm8 sign-extended) on that basis and truncates to 0 — emitting `push 0`. The instruction clearly has a `68 id` (imm32) form. This is not "narrowing", it is "form selection polluted in reverse by truncation". It proves: **some positions' ranges decide "which field is chosen", others only "what goes into the field"**. The latter can define truncation; the former cannot.
3. **`trunc(...)` and "allow truncation" are not the same scope.** `trunc` recognizes only the data items of the four data directives (`db trunc(x)` works, `mov al, trunc(300)` reports `AS013` — `trunc` is an operand shell, not an expression function), and it rejects symbols that need relocation (ADR-0061 D3). NASM's `number-overflow` covers both data and immediate positions. Treating `trunc` as "the general way to avoid warnings" misses the instruction-immediate half.

## 3. Decision

### D1 Define "narrowing site" as two families

A **narrowing site** is a position where "the field width is fixed by the encoding structure or the directive, while the expression value is a 64-bit integer". Split into two families by "is truncation defined":

- **Family A (fixed field width, truncation is the semantics)**: each numeric item of the data directives (`db`/`dw`/`dd`/`dq`), instruction immediate fields (fixed-width fields other than `ib`/`iw`/`id`/`io`/`idz`/ `ibs`), 8-bit immediate operands (`pextrb` and the like), 8-bit port numbers. These positions' field lengths **do not depend on the value**, and taking the low N bits is well-defined: `db 300` and `db 300 & 0xFF` are the same byte string.
- **Family B (the range participates in form selection)**: feasibility of `imm8` sign-extended short forms (`83`/`6A`/`6B`), `AS200` (64-bit operands taking a sign-extended 32-bit immediate), `AS201` (negative shift count), `AS205` (branch target out of range), `EX011` (shift count). These positions decide "which form to use", and truncation changes the bytes' meaning — §2 observation 2's `push 0x100000000` is the counterexample (degrading to imm8 gives `push 0`). Implementation-wise they **do not** go through `check_value()` / `emit_value()`, and each has its own criterion.

The grouping criterion is "**does this value decide what the field holds, or which field is chosen**", not "does the semantics change after truncation" — the latter holds for every position (`mov al, 300` emitting `B0 2C` is also "push 44"). Family A can define truncation because the field width is already fixed by the instruction/directive and only "put in the low bits" remains; Family B cannot, because after the degraded form even "how many bytes there should be" changes.

### D2 Add `--number-overflow <error|warn>`, default `error`

- Command line: `--number-overflow error|warn`; an illegal value is rejected as a usage error (`CL001`, exit code 2), the same shape as `--branch-relax`.
- Config key: `"number-overflow": "error" | "warn"`, default `"error"`. Priority follows "command line > config file > built-in default", consistent with other keys.
- Scope: effective only for `--frontend=lang` (the preproc frontend does no range checks).

The reason the default stays `error`: the existing contract (FR-72 / FR-80 ②) is "do not silently emit bytes with wrong values", and changing the default to warning would change artifacts without users noticing. NASM's default is not what we align to — **its mechanism** is.

### D3 The warn mode covers only Family A; Family B is always an error

In `warn` mode, a Family A overflow: report one warning, truncate the value to the field width, still write the bytes, and the exit code stays 0. Family B does not downgrade; it still reports `AS200`/`AS201`/`AS205` and rejects (the fallback for the `imm8` sign-extended form still reports `AS023`): there is no "truncate by fixed field" semantics there, only "the encoding is wrong". If a user needs the low bits at a Family B position, the correct spelling is to change the source (`& 0xFF`, `trunc(...)`) or use a different form.

**`push 0x100000000` does not belong to Family B.** It goes through `68 id` (a fixed imm32 field), and in the warn mode reports `AS241` and writes `68 00 00 00 00` — "the low bits of the imm32 field", matching D1's definition. Its bytes differ from NASM's `6A 00`, precisely because NASM lets truncation pollute form selection (observation 2) and we do not. Neither vendor gets "push 2^32", because the instruction simply has no such form.

This clause is the dividing line between this proposal and "mindlessly align with NASM". NASM's behavior in Family B (§2 observation 2) produces wrong bytes, and we do not follow it.

### D4 The warn mode uses the new code `AS241`, not `AS023`

`AS023` is registered as `error` in `src/diag_codes.def`, and error codes are **not suppressible** (ADR-0057 D1, `diag_suppress_check` directly returns `DIAG_SUPPRESS_IS_ERROR`). Two levels for one code would make "suppressibility" a runtime property, and the suppression table would no longer be statically decidable.

Per ADR-0056 D8 "the same wording under different semantics must be split — especially when the fix differs", the two modes' fixes inherently differ: the `error` mode requires changing the source, the `warn` mode requires changing the option (or suppressing). So a new `AS241` (`warning`) is added:

```
value 300 out of range for db, truncated to 8 bits
```

The message keeps the `value … out of range for …` stem (the same reading as `AS023`), and the tail states that it was truncated and to what bit width — from the log the user can tell "an artifact was produced, but the bytes were narrowed".

### D5 The warn mode's diagnostics can be silenced by `--suppress AS241`

`AS241` is warning-level, so it automatically falls into the existing suppression mechanism (`--suppress` / `TATUM_SUPPRESS` / config `"suppress"`, the union of three sources, ADR-0057 D3), isomorphic to NASM's `-w-number-overflow`. **Silencing does not change the artifact**: the bytes are still truncated and written, just no longer reported. By default it is not silenced.

### D6 Neither mode changes the encoding length or two-pass fixed length

Family A's field length is decided by the form/directive, independent of the value; `check_value` runs only on the second pass (`a->pass == 2`), and `emit_value` is also called only on the second pass. So the warn mode only affects "the second pass's diagnostic level and whether the field continues to be written", and **layout is byte-for-byte identical to the first pass**. This must be pinned in a test case (the same input produces the same bytes in both modes, differing only in stderr and exit code).

### D7 `trunc(...)` and the warn mode are two different things, not substitutes

| | `trunc(expr)` | `--number-overflow warn` |
| --- | --- | --- |
| Granularity | per operand | global |
| Coverage | the four data directives | all of Family A (including instruction immediates, port numbers) |
| Relocatable symbols | rejected (`AS239`) | not involved (fields are not checked in the first place) |
| Diagnostic | none | `AS241`, suppressible |
| Semantics | compile-time assertion "I only want the low bits" | globally relax "truncate on overflow" |

`trunc` is **per-site explicit**, the warn mode is **global by default**. On data directives the two produce the same bytes, but `trunc` cannot cover instruction immediates (`mov al, trunc(300)` is `AS013`), so "using `trunc` perfectly avoids warnings" does not hold — it is only a solution for the four directives.

### D8 The shift-count deviation is registered as a "deliberate deviation", not following NASM

`dq 1 << 64` is masked by `& 63` to `1 << 0` in NASM with no warning; we report `EX011` and reject. This is **outside this ADR's relaxation scope**: `& 63` masks "the UB neighborhood of the shift count" (x86 hardware takes only the low 5/6 bits), which is not the same class of thing as "the field is too narrow to fit" — the former makes users think 64-bit arithmetic is happening, while the latter at least has bytes that are the low bits of the same number. `EX011` stays, and is **explicitly registered** in `syntax-v0.1.md` §9.7's deviation list (previously only the range deviation was registered; the shift one had never been written).

### D9 Character-constant escape semantics unify to "after decoding"; `PP027` narrows to ≥2 bytes

> **Superseded by ADR-0069**: the semantic conclusion "unify to de-escaping" is void — escapes belong only to backticks (ADR-0069 D1). This section's infrastructure conclusions remain: `expr_charconst_nbytes()` as the single exit for "decoded byte count", `EX055` as the decode error code, and `PP027` judged by ≥2 bytes all continue to apply on top of ADR-0069's `quote_decode()`.

While checking `PP027`'s criterion, two frontends were found to disagree on character-constant escapes:

- `parse_charconst` in `src/expr.c` (preproc expression) **does not de-escape**, packing by the raw byte count: `%assign X '\n'` folds to `0x6E5C` = 28252 (`\` and `n` one byte each).
- `decode_quoted` in `src/lang_asm.c` (lang frontend) **de-escapes**: `db '\n'` emits `0A`.
- Yet `decode_char_const`'s comment says "consistent with the `%` frontend's expr.c parse_charconst … the two frontends' character constants no longer disagree" — the comment is the opposite of the implementation.
- `syntax-v0.1.md` §4 already states "both support escapes: `\\`, `\'`, `\"`, `\n`, `\r`, `\t`, `\0`, `\xHH`" — **the documentation promised consistency, the implementation did not deliver it**.

The three stances are mutually exclusive; resolved by "the documentation is the contract, the implementation obeys the documentation":

1. **preproc changes to de-escape**, with exactly the same escape set as `decode_quoted`; the two exits share one decode implementation (`parse_charconst()` and `expr_charconst_nbytes()` both go through `decode_charconst()`, no duplicated logic). `%assign X '\n'` goes from 28252 to 10, and `db X` from `AS023` to `0A`. A new `EX055` is added (illegal escape sequence: unterminated, unknown escape, `\x` not followed by two hex digits — the three have the same fix, so they share one code).
2. **`PP027` narrows to "decoded ≥2 bytes"**. `%assign K 'A'` folding to 65 loses no information, and `db K` after `%define K 'A'` is still `41`; the "use a string macro instead" suggestion is wrong and pure noise in the single-byte case. Only ≥2 bytes (`'ab'` → 25185) is "using it numerically loses bytes".
3. **Do not follow NASM's single-quote semantics.** NASM does not de-escape single quotes (`db '\n'` gives `5C 6E`); we keep "single and double quotes are equivalent, both de-escaped" — that is §4's existing contract, and changing back would overturn it with a far larger blast radius than this clause.

This also closes trunc's most dangerous spot: before the fix, `db trunc(X)` under `%assign X '\n'` silently output `5C` (treating 28252's last byte as `'\n'`); after the fix, `X` is 10 to begin with, and `trunc` merely writes 10 as one byte, no longer masking the error.

## 4. Rejected approaches

- **甲: change the default directly to warning + truncation** (fully aligning with NASM's default). It would overturn FR-72 / FR-80 ②'s "do not silently emit bytes with wrong values", and the default behavior change would silently alter existing users' artifact bytes; `trunc` would also be hollowed out (its sole reason to exist is "explicitly skip `AS023`"). Rejected.
- **乙: only write the 64-bit model into the spec, add no switch**. It closes the semantics, but the real problem "source that passes NASM fails here" remains unsolved, equivalent to asking users to invent the `-Werror` convention we do not support. Rejected.
- **丙′: only extend `trunc` to instruction operands** (making `mov al, trunc(300)` legal). This would upgrade `trunc` from "operand shell of data directives" to "general expression function", conflicting with ADR-0061 D4's "`trunc` is not an expression function, `db foo(1)` still reports `AS013`", and it still does not solve the batch scenario "I don't want to write `trunc` one by one". Rejected.
- **丁: reuse `AS023` to emit a warning**. See D4: errors are not suppressible, and two levels for one code would cost the suppression table its static decidability. Rejected.

## 5. Consequences

- **Default behavior unchanged**: without the new option, all existing test cases, goldens and fuzz corpora see zero change in bytes and exit codes.
- **Optional source compatibility**: under `--number-overflow warn`, things like `db 300` / `mov al, 300` have the same semantics as NASM (warning + truncation + emits an artifact). **Byte-for-byte identity with NASM is not promised**: form selection is not affected by truncation, so `push 0x100000000` is `68 00 00 00 00` here and `6A 00` in NASM. This must be written into `syntax-v0.1.md`, otherwise it will be taken as "aligned with NASM".
- **Family B is unaffected by the option**: the sign-extended imm8 fallback (`AS023`), `AS200`, `AS201` (negative shift), `AS205` (branch out of range), `EX011` (shift count) are rejected as before.
- **New public constants**: `include/tatum/tatum.h` gains `TATUM_NUMBER_OVERFLOW_ERROR` (0) / `TATUM_NUMBER_OVERFLOW_WARN` (1) and `TatumOptions.number_overflow`, the same shape as `branch_relax`.
- **Docs**: `syntax-v0.1.md` §9.7's "data-directive numeric overflow" item must be rewritten (from "reject everything" to "reject by default, truncate in `warn` mode"), with two new sections "the two narrowing-site families" and "the shift deviation"; `keywords.md` gains the option and config key; `03-requirements.md` gains FR-96; `07-traceability.md` gains a row; `diagnostics.md` is regenerated by the generator.

## 6. Validation

- **Unit** (`test_lang_asm.c`): in warn mode, `db 300` → bytes `2C` + one `AS241` + rc=0; `mov al, 300` → `B0 2C`; Family B's `push 0x100000000` **still** reports `AS023` in warn mode; both modes produce the same bytes (D6).
- **Config** (`test_config.c`): parsing the `"number-overflow"` key, rejecting illegal values, default `error`, `--show-config` round trip.
- **CLI**: illegal value → `CL001` + rc=2; `--help` lists the option.
- **Golden**: one byte-level warn-mode case (overflow of `db`/`dw`/`dd` + one immediate), asserting the hex output; and reuse `run_pipeline_fail.cmake`'s negative case to prove the default mode still rejects.
- **Suppression**: under `--suppress AS241` stderr is empty and the artifact bytes are unchanged.
