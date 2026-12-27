---
title: "P30 Batch 2C: float constant expressions and COFF COMDAT declarations"
adr_id: ADR-0278
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# ADR-0278 P30 Batch 2C: float constant expressions and COFF COMDAT declarations

## 1. Context

`docs/plan/p30-toolchain-maturity-plan.md` §4 defines Batch 2C (`TC-462`, L2) as two
independent language/assembler ergonomics gaps: native float constant expressions and COFF
COMDAT section declarations. Both are deterministic front-end or object-writer behaviour;
neither needs new instruction data rows or a linker change. This ADR decides both because the
batch plan allots one L2 batch and one ADR to them; each decision (D1–D2) is independently
implementable, testable and reviewable.

The plan originally listed a third candidate, `o16`/`o32` prefix-modifies-instruction. It is
**not adopted** (see §1.2 and §3): `ADR-0249` D3/§7 closed that path behind a dedicated TC
gated on NASM parity or a `matum` request, and the measured NASM behaviour warns
`prefix-opsize` while silently changing the operand width, which conflicts with tatum's
diagnostic contract.

The draft round (`Proposed`, `version: 0.1`) and this promotion share one change set; on
2026-12-28 the owner instructed promotion to `Accepted` (`version: 0.2`) and confirmation of
`TC-462`, before any implementation code is written.

### 1.1 Float constant expressions (measured on commit `3dfa2baa`)

Local `build/debug/bin/tatum.exe --syntax=tatum -f elf64` on 2026-12-28:

| Source | Current result |
| --- | --- |
| `dd 1.5`, `dq 1.5`, `dd -1.5`, `dd 1.5+2.5` | `AS011`: floating-point literal is only allowed in float/double initializers |
| `dt 1.5`, `do 1.5`, `float 1.5`, `double 1.5` | accepted (existing literal paths) |
| `#const PI = 1.5` | `EX019`: floating-point literal is only allowed in data initializers |

NASM 3.02 also rejects float arithmetic in data initializers (`dd 1.5+2.5` reports
`comma expected after operand`), so this is a native `tatum` dialect extension, not a NASM
parity gap. Existing code paths:

- `src/lang_parser.c` already produces `LANG_EXPR_FLOAT` (raw literal text) for a FLOAT token.
- `src/lang_exec_expr.c` `eval_expr()` rejects `LANG_EXPR_FLOAT` with `EX019`; `LValKind`
  (`src/lang_exec_internal.h`) has no float value kind.
- `src/lang_asm_data.c` `is_float_literal()` accepts only a bare literal with an optional unary
  sign. `dd`/`dq` float literals are accepted only in the NASM dialect (`a->nasm`); `dt`/`do`
  literals use the exact arbitrary-precision decimal conversion `lang_wide_float_bits()` in
  `src/lang_wide_float.c` (ADR-0199), which must stay byte-identical.
- INV-08 requires identical bytes on Windows, Linux and macOS (`tools/check_inv08_golden.py`,
  ADR-0268). `long double` differs across those hosts (MSVC has 53-bit `long double`), so any
  arithmetic design that depends on it would violate INV-08.

### 1.2 Rejected candidate: `o16`/`o32` prefix-modifies-instruction (measured 2026-12-28)

This candidate was listed in the plan's first draft and is recorded here as the evidence for
the rejection in §3; no part of this ADR implements it.

`src/lang_asm.c` handles a standalone `o16`/`o32` line (ADR-0168 D3) by emitting `0x66` per
`want_size_prefix(a, 2/4)`, with no cross-statement state; `o16 nop` and `o32 ret` currently
report `AS121`. `o64` already modifies an instruction through `a->enc_o64` (ADR-0249). The
`0x66` decision is spread over `lang_asm_encode.c`, `lang_asm_encode_legacy.c` and
`lang_asm_fixed_form` (`emit_fixed_form`), with `want_size_prefix()` in
`src/lang_asm_mem_encode.c` as the shared width criterion (ADR-0020 D1).

NASM 3.02 measured with `nasm -f bin` (warnings omitted from the byte column; NASM prints
`-w+prefix-opsize` on mismatched operand sizes but still succeeds):

| Source | bits 64 | bits 32 | bits 16 |
| --- | --- | --- | --- |
| `o16 nop` / `o32 nop` | `66 90` / `90` | `66 90` / `90` | `90` / `66 90` |
| `o16 ret` / `o32 ret` | `66 C3` / `C3` | `66 C3` / `C3` | `C3` / `66 C3` |
| `o16 ret 4` / `o32 ret 4` | `66 C2 04 00` / `C2 04 00` | same | `C2 04 00` / `66 C2 04 00` |
| `o16 retf` / `o32 retf` | `66 CB` / `CB` | `66 CB` / `CB` | `CB` / `66 CB` |
| `o16 mov eax,1` / `o32 mov eax,1` | `66 B8 01 00 00 00` / `B8 01 00 00 00` | same | `B8 01 00 00 00` / `66 B8 01 00 00 00` |
| `o16 mov ax,1` / `o32 mov ax,1` | `66 B8 01 00` / `B8 01 00` | same | `B8 01 00` / `66 B8 01 00` |
| `o16 mov rax,rcx` / `o32 mov rax,rcx` | `66 89 C8` / `89 C8` | — | — |
| `o16 mov r8,rcx` | `66 41 89 C8` | — | — |
| `o16 add r8b,r9b` | `66 45 00 C8` | — | — |
| `o16 cqo` / `o32 cqo` | `66 99` / `99` | — | — |
| `o16 movabs rax,1` / `o32 movabs rax,1` | `66 B8` + 8-byte imm / `B8` + 8-byte imm | — | — |
| `o16 movsb` / `o32 movsb` | `66 A4` / `A4` | — | — |
| `o16 movsq` / `o32 movsq` | `66 A5` / `A5` | — | — |
| `o16 in eax,dx` / `o32 in eax,dx` | `66 ED` / `ED` | — | — |
| `o16 sldt ax` / `o32 sldt ax` | `66 0F 00 C0` / `0F 00 C0` | — | — |
| `o16 paddb xmm0,xmm1` / `o32 paddb xmm0,xmm1` | `66 0F FC C1` | same | same |
| `o16 vaddps xmm0,xmm1,xmm2` | `C5 F0 58 C2` | — | — |
| `o16 o32 nop` | error: instruction has conflicting prefixes | — | — |
| `o16 o16 nop` | `66 90` | — | — |

The decisive observation is that `o16`/`o32` replace the **effective operand width used by
legacy encoding prefix decisions**, not just the `0x66` byte: `o16 mov rax,rcx` drops REX.W and
emits `0x66`; `o16 mov r8,rcx` keeps REX.B but drops REX.W; `o16 movsb` gets `0x66` although the
mnemonic is byte-sized; `o16 cqo` turns the fixed `48 99` form into `66 99`; `o16 add r8b,r9b`
still gets `0x66`; VEX and opcode-embedded-`0x66` forms (`vaddps`, `paddb`) are unchanged.
`o16 db 1` is silently treated as `db 1` by NASM, and NASM's warnings are not part of the byte
criterion.

### 1.3 COFF COMDAT section declarations (measured 2026-12-28)

`tatum-link` already implements COFF COMDAT selection rules 1–6 (ADR-0270 Slice C / TC-447):
`src/link/link_coff.c` reads `IMAGE_SCN_LNK_COMDAT` from the section flags, the section
symbol's aux record (`Selection` at aux+14, association section number at aux+12, both 1-based
for the association), and an external symbol (storage class 2) in the section as the COMDAT
key. `tests/unit/test_link_coff.c` exercises these rules with hand-built COFF fixtures
(`build_comdat_sel_obj`, `build_comdat_assoc_obj`) because the assembler side does not exist.

`src/lang_obj_coff.c` writes each section symbol with one 18-byte aux record whose
`Number`/`Selection` bytes (aux+12..15) are always zero; `coff_section_flags()` never sets
`IMAGE_SCN_LNK_COMDAT`; `LangObjSection` (`src/lang_obj.h`) has no COMDAT fields; and
`src/lang_asm_directive.c` `parse_sec_attr()` accepts only `exec`/`write`/`alloc`/
`progbits`/`nobits`/`align=N`. `section .text(exec, comdat=any, leader=f)` and
`section .text(exec, nodup)` both report `AS146 unknown section attribute`.

## 2. Decision

Both parts are `--syntax=tatum` language-visible changes (L2). Each part is gated by its
own acceptance criteria below; a reviewer may ask to split the batch after this ADR without
invalidating the other decision.

### D1 — Deterministic float constant expressions in the `tatum` dialect

- **Scope.** Enabled only for `--syntax=tatum`. `nasm`, `masm` and `asm86` dialects keep their
  current behaviour, including NASM `dd`/`dq` literal bytes and NASM's rejection of float
  expressions.
- **Operators and value model.** Binary `+`, `-`, `*`, `/`, unary `+`/`-`, and parentheses as
  produced by the existing expression grammar. Values are IEEE-754 binary64 (`double`),
  evaluated with round-to-nearest-ties-to-even at every operation; integer operands are
  converted to binary64 (rounding to nearest even when an integer exceeds 2^53). Evaluation
  never uses `long double`, `strtold`, fused operations or locale-dependent formatting;
  every intermediate is stored in a `double` so excess precision cannot leak across hosts.
  Any other operator (`%`, shifts, bitwise, comparison, logical, calls) on a float operand is
  rejected (see diagnostics). Comparisons and functions are out of scope.
- **Data initializers.** In the `tatum` dialect, an operand expression of `dd`, `dq`, `dt` or
  `do` (including under `times`) takes the float path when it contains at least one float
  literal (also after `#const` substitution) and no symbol reference:
  - A bare literal with optional unary sign is handled by the existing literal paths: `dd`/`dq`
    now accept it in `tatum` with the same bytes as the NASM dialect (`strtof`/`strtod`-based
    literal conversion); `dt`/`do` keep the exact arbitrary-precision decimal conversion of
    ADR-0199 (`lang_wide_float_bits`, unchanged); `float`/`double` directives remain
    literal-only.
  - An expression with an operator is evaluated in binary64 and converted to the target width
    by deterministic integer bit manipulation: `dq` uses the binary64 bits; `dd` rounds
    binary64 to binary32 with ties-to-even; `dt` widens the finite binary64 value exactly to
    x87 80-bit (explicit integer bit); `do` widens it exactly to IEEE binary128. A finite
    binary64 value is exactly representable in 80-bit and 128-bit formats, so `dt`/`do`
    expressions need no rounding after widening. If the result is non-finite (overflow in
    binary64) or a `dd` result overflows binary32, the initializer is rejected.
  - Symbol references in a float initializer report existing `AS137`; pure integer expressions
    and `db`/`dw`/`dy`/`dz` are untouched (including all existing integer range and format
    diagnostics).
- **Macro layer (`#const` / `#var`).** Add `LVAL_FLOAT` to `LValKind` carrying a finite binary64
  value. In the `tatum` dialect `eval_expr()` evaluates float literals, unary signs and the
  four arithmetic operators with the same binary64 rules; integer operands are promoted when
  the other operand is float. `#const`/`#var` may bind float values. When a float binding is
  substituted into a normal statement, it is rendered as a canonical decimal float literal
  that round-trips to the same binary64 (17 significant digits, always containing `.` or an
  exponent, `-0.0` preserved, C-locale-independent formatting). Downstream data initializers
  then treat that rendered literal by their normal literal rules; consequently a substituted
  `dt`/`do` value carries binary64 precision (documented limitation, not a rounding promise
  for higher precision). A float value in an integer-only context (`#if`/`#while`/`#repeat`/
  `#for` bounds, `#assert`, integer-only builtins or parameter classes) reports existing
  `EX019`; unsupported operators or mixed string/float arithmetic report existing `EX074`.
  Non-finite results or division by zero in a macro expression report new `EX081`.
- **Diagnostics.** Add:
  - `AS296` — float constant expression divides by zero.
  - `AS297` — float constant expression uses an unsupported operator or non-numeric operand.
  - `AS298` — float constant expression result is non-finite or not representable in the
    target format.
  - `EX081` — macro-layer float constant expression divides by zero or is non-finite.
  Existing `EX019` stays in use for a float value in an integer-only context; its description
  is updated from "floating-point literal..." to "floating-point value..." for the same code
  and class (no code reuse). Existing `AS137`, `AS138`, `AS139`, `AS254`, `EX074` keep their
  meaning. All new diagnostic call sites must be covered by the code-table gate
  (`tests/gen_diag_codes.py`, ADR-0056).

### D2 — Native `section` COFF COMDAT declarations

- **Syntax and scope.** In `--syntax=tatum` with COFF object output (`-f win64` or `-f win32`),
  `section name(attrs...)` accepts three additional comma-separated attributes:
  - `comdat=<selection>` where `<selection>` (case-insensitive) is one of `nodup`, `any`,
    `same_size`, `exact`, `assoc`, `largest`, mapped to COFF selection values 1–6 in that
    order.
  - `leader=<symbol>`: required for `nodup`, `any`, `same_size`, `exact` and `largest`;
    names a global symbol defined in the same section. It is forbidden with `assoc`.
  - `assoc=<section>`: required for `comdat=assoc`, forbidden for other selections; names a
    different section in the same object that itself carries a non-associative COMDAT
    selection. The target may be declared before or after the associated section and is
    resolved after pass 1.
  Examples:
  ```text
  section .text(exec, comdat=any, leader=helper)
  helper:
      ret
  section .text.part(exec, comdat=assoc, assoc=.text)
      nop
  ```
  `comdat` attributes follow the existing section-attribute rules: allowed only on the first
  declaration of a section (`AS154` on redeclaration), comma-separated in any order, at most
  one `comdat=` (duplicate attributes keep existing `AS148`), unknown syntax keeps `AS146`.
  The attributes are rejected in `nasm`/`masm`/`asm86` dialects and on non-COFF object formats
  with new `AS299`; semantic violations report new `AS300` (unknown selection value, missing
  or misplaced `leader`/`assoc`, `leader` not a defined global symbol in the section,
  `assoc` target missing/self/non-COMDAT/associative). Non-object formats keep existing
  `AS150` (attributes require an object format).
- **Model.** `Asm`'s `Section` stores the declared COMDAT selection, leader name, association
  target name and the directive position; after pass 1 a validation step resolves the leader
  symbol and the association section and reports `AS300` at the `section` directive position
  (pass 1 fails, no object is written). `LangObjSection` gains internal fields
  `uint8_t comdat_sel` (0 = none, 1–6) and `uint16_t comdat_assoc` (1-based section number for
  selection 5, otherwise 0); `asm_finalize_obj()` copies the resolved values. No public
  `include/tatum/` structure changes.
- **COFF writer.** `src/lang_obj_coff.c` (shared by win64 and win32):
  - section header flags OR in `IMAGE_SCN_LNK_COMDAT` when `comdat_sel != 0`;
  - the existing single section-symbol aux record gets `Number` (uint16, 1-based associated
    section number) at aux+12 for selection 5 (zero otherwise) and `Selection` (uint8, 1–6) at
    aux+14; aux+0 (Length), aux+4 (NumberOfRelocations) and all other bytes are unchanged, and
    the symbol count/aux count stays the same;
  - the leader is an ordinary global symbol already emitted in the section (COFF storage
    class 2 = `EXTERNAL`, section number and value = its offset); no extra symbol or aux entry
    is synthesized. The linker identifies it as the COMDAT key by its storage class and
    section number.
  Sections without `comdat=` write the same bytes as before (all existing COFF outputs and
  Goldens are byte-identical). Other object writers ignore the new fields (always zero for
  their formats because `AS299` rejects COMDAT there). `src/link/link_coff.c` is not modified:
  its existing reader consumes selection 1–6, `aux+12`, `aux+14` and the external leader
  symbol exactly as emitted.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Evaluate float arithmetic in `long double` or arbitrary precision (exact `dt`/`do` arithmetic) | Violates INV-08 on MSVC (53-bit `long double`) or requires a new big-number arithmetic layer beyond 2C scope; binary64 is identical on all supported hosts and deterministic under IEEE-754. Bare `dt`/`do` literals keep the existing exact decimal path. |
| Route all float initializers through decimal text and the existing literal parser | Round-tripping a binary64 result through 17-digit text can double-round and makes `dt`/`do` precision depend on decimal formatting; binary64 bit-level widening is exact and simpler to pin in tests. |
| Enable float expressions in NASM/MASM/asm86 dialects | NASM 3.02 rejects float arithmetic in data initializers; extending it would create an intentional NASM byte mismatch and break the "same input, different dialect" isolation. |
| Support every operator, comparisons, functions, or `float`/`double` expressions | Not needed by Batch 2C scope; would enlarge diagnostics/tests and raise semantic questions (NaN comparisons, bit-pattern directives); deferred to a future ADR. |
| Add `o16`/`o32` prefix-modifies-instruction despite `ADR-0249`'s scope bound | `ADR-0168` §4 deferred it and `ADR-0249` D3/§7 closed it unless NASM parity or a `matum` request requires it; neither exists (no `o16`/`o32` modifier cases in the NASM matrix). NASM 3.02 itself warns `prefix-opsize` on mismatched forms (`o16 mov rax,rcx` = `66 89 C8`, actually a 16-bit move) and silently drops the prefix on `o16 db 1`; tatum rejects instead of reproducing that. Reopening needs a new ADR that revises the scope bound. |
| Use MASM/NASM COMDAT syntax or derive the leader implicitly from the first global symbol | MASM `COMDAT` is a PROC attribute outside the native `section` grammar; implicit leaders depend on declaration order and make duplicate-section diagnostics nondeterministic. Explicit `comdat=`, `leader=`, `assoc=` are declarative and validated. |
| Put COMDAT data only in the writer by scanning section names/symbols | The object model must carry the declaration; name heuristics duplicate parser state and make `asm_finalize_obj()` lossy. `LangObjSection` already carries `flags`/`align`/`bits`. |
| Add ELF `SHF_GROUP`/Mach-O sections in the same batch | ADR-0270 Slice C is COFF-only; ELF section groups and Mach-O COMDAT differ structurally and belong to a separate ADR/card. |

## 4. Consequences

**Positive**

- `tatum` users can compute data constants in source (`#const PI = 3.141592653589793`,
  `dd 2 * PI`, `dq 1.0 / 3`) with deterministic bytes on every host.
- The assembler writer closes the COMDAT loop opened by ADR-0270: objects produced by
  `tatum -f win64|win32` can now exercise all six selection rules in `tatum-link` without
  hand-built fixtures, and non-COMDAT object bytes are unchanged.
- No instruction table, generated instruction data, linker code or public C API changes.
- All new diagnostics are covered by the existing code-table generator and tests; the
  cross-platform INV-08 fixture gains float-expression coverage.

**Negative**

- `tatum` float expressions diverge from NASM (which rejects them) and are tatum-only; users
  switching dialects cannot carry expression syntax to `--syntax=nasm`.
- Float expressions are limited to binary64 precision even for `dt`/`do`; a `#const` float
  substituted as a decimal literal also passes through the literal parser, so very-large or
  high-precision `dt`/`do` expressions cannot expect more than binary64 precision. Bare
  literals retain the full ADR-0199 conversion.
- COMDAT support is COFF-only and requires an explicit leader global symbol; associative
  sections must name their primary section, and ELF section groups are not covered.
- Five new `AS` diagnostic codes (`AS296`–`AS300`) plus one new macro-layer code (`EX081`) and
  one reworded description (`EX019`) increase the code table and must be regenerated with
  `tests/gen_diag_codes.py` in the implementation commit.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- Float expressions in `nasm`/`masm` dialects, in `db`/`dw`/`dy`/`dz`, in `float`/`double`
  directives, or more operators/precision (exact `dt`/`do` arithmetic, comparisons, functions)
  are requested; or a platform/compiler makes the binary64 INV-08 golden fail.
- A request to reopen `o16`/`o32` instruction modifiers arrives with a new ADR revising
  `ADR-0249` §7's scope bound (NASM parity or a `matum` request plus a warning design); the
  existing deferral and §1.2 rejection stay otherwise.
- `section` COMDAT declarations are needed in `nasm`/`masm` dialects, on ELF/Mach-O/OMF, or
  the emitted objects are rejected by `tatum-link` or the MSVC linker/dumpbin tools.
- Associative COMDAT sections need leaders, chained association, or a different syntax.

## 6. Basis

- `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2C (`TC-462`, L2; scope revised to two
  items after owner review on 2026-12-28).
- `ADR-0168` D3 and §4 (standalone `o16`/`o32` unchanged; prefix-modifies-instruction deferral
  kept); `ADR-0249` D3 and §7 (`o64` modifier and standalone statement; scope bound closing
  `o16`/`o32` modifiers); `ADR-0020` D1 (`want_size_prefix` background for §1.2); `ADR-0074`
  (NASM dialect deviations); `ADR-0198`/`ADR-0199` (wide data directives and exact 80/128-bit
  float literals).
- `ADR-0270` Slice C / TC-447 (COFF COMDAT selection rules 1–6 in `link_coff.c`);
  `ADR-0056` (stable diagnostic codes and coverage gate); `ADR-0268` (INV-08 cross-platform
  golden check); `ADR-0274` (section-name grammar reused by `assoc=`).
- Source references: `src/lang_parser.c` (`parse_atom` / `LANG_EXPR_FLOAT`),
  `src/lang_exec_expr.c` (`eval_expr` / `EX019`), `src/lang_exec_macro.c` (binding
  substitution), `src/lang_exec_internal.h` (`LValKind`), `src/lang_asm_data.c`
  (`is_float_literal`, `emit_data_value`, `emit_wide_data_value`, `eval_float_bits`),
  `src/lang_wide_float.c` (`lang_wide_float_bits`), `src/lang_asm_directive.c`
  (`parse_sec_attr`, `asm_section`), `src/lang_obj.h` (`LangObjSection`),
  `src/lang_asm_output.c` (`asm_finalize_obj`), `src/lang_obj_coff.c`
  (`coff_section_flags`, section symbol/aux writer), `src/link/link_coff.c` (COMDAT reader).
- Local measurements on commit `3dfa2baa` (Windows, `tatum.exe` and NASM 3.02) recorded in
  §1; probes are throwaway files under `temp/` and are not committed.
