---
card_id: TC-462
title: P30 Batch 2C - float constant expressions and COFF COMDAT declarations
level: L2
status: Done
owner: funnyddq
created: 2026-12-28
related_adr: [ADR-0278]
related_task: [P30 Batch 2C]
related_inv: [INV-01, INV-02, INV-05, INV-07, INV-08]
---

# TC-462 P30 Batch 2C: float constant expressions and COFF COMDAT declarations

## Goal

Deliver the two P30 Batch 2C language/assembler ergonomics items defined by `ADR-0278`:

1. Deterministic IEEE-754 binary64 float constant expressions (`+ - * /` and unary `+`/`-`)
   for `tatum` `dd`/`dq`/`dt`/`do` initializers and `#const`/`#var` values, with identical
   bytes across Windows/Linux/macOS (INV-08).
2. Native `--syntax=tatum` `section` COFF COMDAT declarations (`comdat=`, `leader=`,
   `assoc=`) written into `win64`/`win32` COFF objects so `tatum-link` can apply its existing
   selection rules 1-6 end-to-end.

`o16`/`o32` prefix-modifies-instruction was considered as a third item and **dropped** after
owner review: it conflicts with `ADR-0249` D3/§7's scope bound and with NASM's own
`prefix-opsize` warning (see `ADR-0278` §1.2/§3).

## Basis

- Specification clauses: `docs/syntax-v0.1.md` §4.2.1 (expression operators; currently says
  float arithmetic is unsupported), §4.3/#const, §8.3 (execution-time expression evaluation),
  §9.2 (data pseudo-ops and float initializers; standalone `o16`/`o32` stays unchanged),
  §9.3 (`section` attributes and COFF COMDAT attributes).
- Design sections: `docs/high-level-design.md` (`lang_exec`, `lang_asm_*`, `lang_obj`
  paragraphs), `docs/design-object-files.md` (COFF section/symbol/aux layout).
- ADR: `ADR-0278` (`Accepted` by the owner on 2026-12-28, before any implementation code;
  drafted and revised on 2026-12-28, owner review removed the `o16`/`o32` candidate).
- Related decisions: `ADR-0168` D3 and §4 (standalone `o16`/`o32` unchanged; deferral of
  prefix-modifies-instruction kept); `ADR-0249` D3 and §7 (`o64` modifier and
  scope bound rejecting `o16`/`o32` modifiers); `ADR-0198`/`ADR-0199` (wide data and
  80/128-bit float literals); `ADR-0270` Slice C / TC-447 (COFF COMDAT selection reader);
  `ADR-0056` (diagnostic codes); `ADR-0268` (INV-08 golden check); `ADR-0274` (section-name
  grammar).
- Upstream plan: `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2C (`TC-462`, L2).

## Change Level and Rationale

`L2`. Each part changes language-visible behaviour or observable output contracts:

- D1 adds float constant expressions to the `tatum` dialect; `dd`/`dq` float literals and
  float `#const` values that previously reported `AS011`/`EX019` now assemble; new
  diagnostics `AS296`-`AS298` and `EX081` are added and `EX019` is retained with a reworded
  description.
- D2 adds accepted `section` attributes and changes COFF bytes for sections that opt in;
  non-COMDAT COFF bytes stay unchanged. New diagnostics `AS299`/`AS300`.

`ADR-0278` is `Accepted` and this card is `Confirmed` (owner, 2026-12-28); implementation may
now start under this card.

## Design Proposal (mandatory before coding)

1. **Change points and files** (one sentence per file):
   - `src/diag_codes.def`: add `AS296` (float expression division by zero), `AS297`
     (unsupported float expression operator/operand), `AS298` (non-finite or unrepresentable
     float expression result), `AS299` (COMDAT attributes require tatum dialect + COFF
     output), `AS300` (invalid COMDAT declaration), `EX081` (macro-layer float expression
     division by zero or non-finite); reword `EX019` from "floating-point literal" to
     "floating-point value" in an integer-only context.
   - `src/lang_float_expr.h`, `src/lang_float_expr.c` (new, compiled into `tatum_asm`): one
     internal evaluator over `LangExpr` for binary64 `+ - * /` and unary `+`/`-` (integer
     promotion, unresolved-symbol callback/flag, reason enum for divide-by-zero / non-finite /
     unsupported), plus deterministic bit-level helpers: binary64 -> binary32 round-half-even,
     binary64 -> x87 80-bit explicit-integer widening, binary64 -> IEEE binary128 widening,
     and canonical decimal rendering of a binary64 value with 17 significant digits.
   - `src/CMakeLists.txt`: add `lang_float_expr.c` to the `tatum_asm` source list.
   - `src/lang_exec_internal.h`: add `LVAL_FLOAT` to `LValKind` and a `double f` payload to
     `LVal`; declare the float-value helper used by the executor.
   - `src/lang_exec_expr.c`: in the `tatum` dialect evaluate `LANG_EXPR_FLOAT` and float
     arithmetic through the shared helper, promote integers when mixed, map divide-by-zero /
     non-finite to `EX081` and unsupported operators to `EX074`; keep `EX019` in the
     integer-expected path (`expect_int` / `eval_expr_int`).
   - `src/lang_exec_value.c`: value copy/lifetime handling for `LVAL_FLOAT` (same ownership
     rules as `LVAL_INT`).
   - `src/lang_exec_macro.c`: binding substitution renders `LVAL_FLOAT` as its canonical
     decimal float literal (no quotes), alongside the `LVAL_INT`/`LVAL_STR` cases; `#const`
     and `#var` accept float values.
   - `src/lang_exec.c`: only if `#const`/`#var` statement plumbing needs the new value kind;
     no other execution-path change.
   - `src/lang_asm_internal.h`: add COMDAT declaration fields (selection, leader name,
     association name, directive line/column) to `Section`.
   - `src/lang_asm.c`: resolve/validate COMDAT declarations after pass 1 (or call the
     validator from `lang_asm_directive.c` at the end of pass 1); no `o16`/`o32` or other
     encoder path changes.
   - `src/lang_asm_data.c`: in the `tatum` dialect accept bare `dd`/`dq` float literals via
     the existing literal path and evaluate float-expressions for `dd`/`dq`/`dt`/`do` in
     binary64 with the helpers (`AS137` for symbols, `AS296`/`AS297`/`AS298` for failures);
     leave `db`/`dw`/`dy`/`dz`, `float`/`double`, and NASM/MASM/asm86 paths unchanged.
   - `src/lang_asm_eval.c`: only if the float data path needs a diagnostic/position hook; no
     integer-expression semantics change.
   - `src/lang_asm_directive.c`: extend `parse_sec_attr()` / `asm_section()` for
     `comdat=<selection>`, `leader=<symbol>`, `assoc=<section>`; enforce tatum-dialect + COFF
     format (`AS299`), syntax/duplicate/redeclaration rules (`AS146`/`AS148`/`AS154`),
     semantic validation and cross-section resolution (`AS300`).
   - `src/lang_asm_output.c`: `asm_finalize_obj()` copies resolved `comdat_sel` /
     `comdat_assoc` from `Section` to `LangObjSection`.
   - `src/lang_obj.h`: add `uint8_t comdat_sel` and `uint16_t comdat_assoc` to
     `LangObjSection` (internal struct; zero for non-COMDAT).
   - `src/lang_obj_coff.c`: set `IMAGE_SCN_LNK_COMDAT` in section header flags; write
     `Number` at aux+12 (1-based assoc section for selection 5, else 0) and `Selection` at
     aux+14 (1..6) in the existing section-symbol aux record; leave all non-COMDAT bytes
     unchanged.
   - `src/diag_codes_table.h`, `docs/diagnostics.md` (and `docs/zh-Hans/diagnostics.md` if the
     mirror parity baseline requires it): regenerated by `tests/gen_diag_codes.py` only.
   - `tests/unit/test_lang_exec.c`: float `#const`/`#var` expression cases, float substitution
     rendering, `EX019`/`EX074`/`EX081` failure cases.
   - `tests/unit/test_lang_asm_data.c`: `dd`/`dq`/`dt`/`do` tatum float literal/expression
     bytes, symbol/`AS137` and `AS296`-`AS298` failure cases, NASM/MASM/asm86 regressions.
   - `tests/unit/test_lang_obj.c`: win64/win32 COFF COMDAT writer assertions (header flag,
     aux `Selection`/`Number`, leader/assoc symbols), non-COMDAT byte identity, `AS299`/
     `AS300` failure cases across dialects/formats.
   - `tests/link/coff_comdat_e2e.py` (new): assemble duplicate COMDAT objects with `tatum -f
     win64` and link with `tatum-link` to exercise selection rules 1-6 end-to-end; register
     the CTest case in `tests/CMakeLists.txt` (skip 77 when `tatum-link` is unavailable).
   - `tests/test-cases.cmake`, `docs/test-cases.md`: register/regenerate for the new CTest
     case (`python tools/gen_test_docs.py` only).
   - `tools/check_inv08_golden.py`: add a `float_expr` fixture (tatum `#const` + `dd`/`dq`/
     `dt`/`do` expressions) and pin the SHA-256 produced by the verified implementation via
     `--print-hashes`; the CI matrix must report it identical on all three hosts.
   - `docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`: document tatum float expressions
     and `#const` float values (§4.2.1/§4.3/§8.3/§9.2) and COFF COMDAT section attributes
     (§9.3), with mirror version/last_reviewed copied from the English source.
   - `docs/high-level-design.md`: update `lang_exec` (float value kind/arithmetic) and
     `lang_asm_*`/`lang_obj` descriptions for the new `lang_float_expr` module and COMDAT
     fields.
   - `docs/adr/README.md`: only to sync the `ADR-0278` index status after owner promotion.
   - `docs/development-status.md`, `docs/development-log.md`, `docs/context-map.md`
     (regenerated only), `.ai/task-cards/TC-462-*`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/*`: close-out sync and handoff.

2. **Approach**:
   - D1: extend `LValKind` with `LVAL_FLOAT` instead of overloading `LVAL_STR`; keep one
     `LangExpr` float evaluator in the new internal `lang_float_expr` unit so macro execution
     and assembly-time data initialization cannot drift (INV-01). Evaluation is strictly
     binary64 (`double`) with an explicit store per operation; never call `long double` APIs.
     Keep bare-literal paths untouched (`dt`/`do` exact decimal via `lang_wide_float_bits`,
     NASM `dd`/`dq` via `eval_float_bits`) so existing bytes and Goldens stay identical. Add
     COMDAT fields to internal structs only; public `include/tatum/` headers do
     not change. Keep COMDAT metadata in `LangObjSection` so the writer reads the model, not
     section names.
   - D2: parse attributes in `parse_sec_attr()` into `Section` fields; perform leader/assoc
     resolution after pass 1 (labels are all known by then) and report `AS300` at the stored
     `section` line/column; abort before pass 2/object write on failure. In
     `lang_obj_coff.c` the section symbol already has one aux record, so COMDAT only fills
     aux+12/aux+14 and ORs the section flag; the leader stays a normal global symbol. Do not
     touch `src/link/link_coff.c`; its existing reader is the integration contract.

3. **Compatibility and impact**:
   - Existing assembled bytes: NASM/MASM/asm86 dialect outputs unchanged (including NASM
     float literals and MASM `dt`/`do`); tatum integer expressions, `db`/`dw`/`dy`/`dz`,
     `float`/`double`, and all non-COMDAT COFF/ELF/Mach-O/OMF outputs stay byte-identical.
     Only newly accepted constructs and opt-in COMDAT sections produce new bytes.
   - Diagnostics: existing codes/messages keep meaning except the wording of `EX019`
     (literal -> value in an integer context, same code/class); new codes `AS296`-`AS300`,
     `EX081` must have 100% call-site coverage; `docs/diagnostics.md` and
     `docs/diag_codes_table.h` regenerated. `--dump-tokens`, `-E`, listing, CLI options and
     exit-code contracts unchanged (`INV-07`).
   - INV-08: binary64 arithmetic and bit conversions are compiler/locale independent; add a
     `tools/check_inv08_golden.py` fixture verified on Windows, Ubuntu and macOS CI.
   - Generated artifacts: only existing generators run; no hand edits; `docs/test-cases.md`
     regenerated for the new CTest case. No new C dependencies (`INV-05`); no instruction
     table rows (`tools/insns.dat` untouched) or generated instruction tables; no linker
     changes; no public C API/ABI change.

4. **Rejected alternatives and why**: see `ADR-0278` §3 — `long double`/arbitrary-precision
   expression evaluation rejected for INV-08/cost; decimal round-trip for expressions
   rejected for double-rounding/precision; NASM-dialect float expressions rejected (NASM
   rejects them); `float`/`double`/`db`/`dw` extension deferred; `o16`/`o32` instruction
   modifiers rejected as a whole (`ADR-0278` §1.2/§3, `ADR-0249` §7); implicit COMDAT
   leader/auto-association rejected for determinism; ELF/Mach-O section groups out of scope.

5. **Verification method**:
   - D1 expected values hand-derived from IEEE-754 encodings and `ADR-0278` D1: e.g.
     `dd 1.5+2.5` = `00 00 80 40`, `dq 1.5+2.5` = `00 00 00 00 00 00 10 40`,
     `dt 1.5*2.0` = `00 00 00 00 00 00 00 C0 00 40`; `#const` float substitution is asserted
     against its canonical decimal text; failure cases assert code + line/column.
   - D2 expected COFF bytes follow the existing section header and 18-byte aux layout
     (`tests/unit/test_link_coff.c` `build_comdat_sel_obj` fixture is the cross-reference for
     flag/aux offsets); `coff_comdat_e2e.py` asserts `tatum-link` selection outcomes 1-6
     (`nodup` -> `LK004`, `any` -> duplicate dropped, `same_size`/`exact` mismatch -> `LK004`,
     `largest` -> larger kept, `assoc` -> dropped with primary).
   - Regression pins: all pre-existing unit/Golden/CTest cases and `nasm_diff_8086` /
     `iced_check_8086` pass unchanged except newly added cases; full Debug + Release `ctest`
     (`python tools/verify.py`, T3) and T0 `python tools/verify.py --docs-only`.

## Files Allowed to Change (whitelist)

- `src/diag_codes.def`, `src/diag_codes_table.h` (generated only), `docs/diagnostics.md`
  (generated only), `docs/zh-Hans/diagnostics.md` (mirror only)
- `src/lang_float_expr.h`, `src/lang_float_expr.c` (new), `src/CMakeLists.txt`
- `src/lang_exec_internal.h`, `src/lang_exec_expr.c`, `src/lang_exec_value.c`,
  `src/lang_exec_macro.c`, `src/lang_exec.c`
- `src/lang_asm_internal.h`, `src/lang_asm.c`, `src/lang_asm_data.c`, `src/lang_asm_eval.c`
- `src/lang_asm_directive.c`, `src/lang_asm_output.c`, `src/lang_obj.h`,
  `src/lang_obj_coff.c`
- `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_asm_data.c`,
  `tests/unit/test_lang_obj.c`
- `tests/link/coff_comdat_e2e.py` (new), `tests/CMakeLists.txt`, `tests/test-cases.cmake`,
  `docs/test-cases.md` (generated only)
- `tools/check_inv08_golden.py`
- `docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`, `docs/high-level-design.md`
- `docs/adr/README.md` (only to sync `ADR-0278` status after owner promotion)
- `docs/development-status.md`, `docs/development-log.md`, `docs/context-map.md`
  (regenerated only)
- `.ai/task-cards/TC-462-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`

## Explicitly Forbidden

- Do not write implementation code while `ADR-0278` is `Proposed` or this card is not
  `status: Confirmed`; never set an ADR to `Accepted` yourself (`AGENTS.md` §8).
- No change to `src/link/link_coff.c` or any linker/archiver/nm source; no new object format;
  no ELF/Mach-O COMDAT.
- No instruction data rows (`tools/insns.dat`, generated instruction tables) and no encoder
  changes (no `o16`/`o32` modifier work); no float arithmetic in `nasm`/`masm`/`asm86`;
  no `float`/`double` expression support; no `db`/`dw`/`dy`/`dz` float formats.
- No `long double`/`strtold` or locale-dependent formatting in float evaluation/conversion;
  no hand edits to generated files (`docs/diagnostics.md`, `docs/diag_codes_table.h`,
  `docs/test-cases.md`, `.ai/task-cards/INDEX.md`, `docs/context-map.md`).
- No edits to pre-existing Goldens or existing unit expectations to make tests pass; no
  skipping tests; no public `include/tatum/` header changes without a separate L2/L3 decision.
- No commit or push without owner §9 authorization; only one `+0.1` bump per controlled
  document per commit (`docs/process/document-versioning.md`).

## Test Plan (fill in before implementation)

- Tests added/modified:
  - `tests/unit/test_lang_exec.c`: float `#const`/`#var` arithmetic, precedence/parentheses,
    unary sign, int promotion, substitution text, `EX019`/`EX074`/`EX081` (positive and
    negative paths).
  - `tests/unit/test_lang_asm_data.c`: tatum `dd`/`dq`/`dt`/`do` bare literals and expressions,
    `times`, `#const` substitution into data, `AS137`/`AS296`/`AS297`/`AS298`, NASM/MASM
    regression cases unchanged.
  - `tests/unit/test_lang_obj.c`: win64/win32 COMDAT header flags, aux `Number`/`Selection`,
    leader external symbol, assoc section numbering, non-COMDAT byte identity, `AS299`/
    `AS300` cases.
  - `tests/link/coff_comdat_e2e.py` (new): `tatum` -> `tatum-link` end-to-end for all six
    COFF COMDAT selections.
  - `tools/check_inv08_golden.py`: `float_expr` fixture + pinned SHA-256.
- Red-phase commands and expected failure (to be executed and recorded before green code):
  - `python tools/build.py -c debug`, then run each updated unit executable
    (`build/debug/tests/unit/test_lang_exec.exe`, `test_lang_asm_data.exe`,
    `test_lang_asm_expr.exe`, `test_lang_obj.exe`): the new checks fail (exact counts and
    first failure messages to be recorded on this card when run).
  - `ctest --test-dir build/debug -R "link_coff_comdat_e2e"`
    (run through `tools/build.py`'s `ctest` discovery): the new e2e case and the float
    INV-08 fixture fail before implementation; existing `nasm_diff_8086` / `iced_check_8086`
    remain green as regression.
- Failure paths:
  - D1: `dd 1.0/0.0` -> `AS296`; `dd 1.5%2` -> `AS297`; `dd 1e308*2` / `dd 1e39` expression
    overflow -> `AS298`; `dd 1.5+sym` -> `AS137`; `#const x = 1.0/0.0` -> `EX081`;
    `#const x = 1.5; #if x` -> `EX019`; `#const x = 1.5; #const y = x > 1` -> `EX074`.
  - D2: `comdat=`/`leader=` in nasm/masm/elf64/macho64/omf -> `AS299` (or `AS150` for
    non-object attrs); unknown selection, missing leader, non-global/undefined/other-section
    leader, `assoc` without `comdat=assoc`, `assoc` target missing/self/non-COMDAT ->
    `AS300`; duplicate/redeclared attributes -> existing `AS148`/`AS154`.

## Acceptance

- [x] `ADR-0278` is `Accepted` and this card is `status: Confirmed` before any implementation
      code is written (owner actions, 2026-12-28).
- [x] Red phase: the new checks failed before the behaviour existed — `test_lang_exec`
      46/822 checks failed, `test_lang_asm_data` 28/674, `test_lang_obj` 53/924 (first
      failures: `EX019` message `floating-point literal ...` vs the new `floating-point value
      ...`, `dd 1.5`/`dd 1.5+2.5` expected-success vs the old `AS011`, `comdat_sel` 0 vs the
      new selection numbers). Caveat recorded in "Actual Changes": that run used an
      incremental build right after the `Section`/`LangObjSection` field additions, so 6 of
      the failures were stale-object artifacts; a clean rebuild kept exactly the intended
      failures plus the two pre-existing pins that assert the *old* `tatum` float rejection
      (updated in this card, see Deviations).
- [x] Green phase: `test_lang_exec` 837/837, `test_lang_asm_data` 687/687,
      `test_lang_obj` 924/924; `link_coff_comdat_e2e` passes (rules 1–5 byte-strict,
      rule 6 no-false-duplicate, `BUG-073`); `check_inv08_golden.py` 6/6 fixtures
      (new `float_expr` = `1911e3e3773bff1d…`); `nasm_diff_8086` / `iced_check_8086` green.
- [x] Full verification per `AGENTS.md` §2.2 (encoder/language/object-writer rows):
      `python tools/build.py -c both --test` (Debug + Release, 0 warnings, 0 failures),
      `python tools/verify.py --docs-only` (8/8), `python tools/format.py --check`,
      `tests/gen_diag_codes.py --check`, `tools/gen_test_docs.py --check`.
- [x] New diagnostics `AS296`-`AS300` and `EX081` have unit call-site coverage and regenerated
      `docs/diagnostics.md` / `src/diag_codes_table.h` (617 codes, coverage 1747/1747);
      `EX019` description reworded without changing its code/level.
- [x] Non-COMDAT COFF output and all pre-existing paths remain byte-identical
      (`unit_lang_obj`, `win64`/`win32` Goldens, `golden_*` all green); the two pre-existing
      expectations that pinned "tatum rejects float in `dd`" are the only changed pins and are
      listed as deviations below.
- [x] Controlled documents bumped at most one `+0.1` round per commit
      (`doc_version.py --check`); zh-Hans mirror for `syntax-v0.1.md` aligned (1.132) and its
      four touched spots translated; zh-Hans `diagnostics.md` rows added for the six new codes.
- [ ] Commit message contains a type prefix and `TC-462` anchor, and commit/push follow
      owner §9 authorization (not granted by this card).

## Documents to Sync

- [x] `docs/syntax-v0.1.md` (§4.2.1, §9.2, §9.3 + the §2.1 literal legality bullet; 1.132) +
      `docs/zh-Hans/syntax-v0.1.md` (same four spots translated, version copied)
- [x] `docs/high-level-design.md` (`lang_exec`, `lang_asm_*`, `lang_obj`; 0.62)
- [x] `docs/diagnostics.md` + `src/diag_codes_table.h` (regenerated only)
- [x] `docs/test-cases.md` (regenerated only; 335 cases) for the new CTest case
- [x] `docs/adr/README.md` (only to reflect owner-promoted `ADR-0278` status — already done in
      the draft/promotion round, unchanged here)
- [x] `docs/development-status.md` and `docs/development-log.md` (close-out)
- [x] `docs/context-map.md` (regenerated only)

## Actual Changes / Deviations (fill in when done)

Draft round 2026-12-28: `ADR-0278` (`Proposed`, `version: 0.1`) and this card (`Draft`) were
created; **no implementation code was written**. Measurements in `ADR-0278` §1 come from
throwaway probes (`temp/probe_2c*.py`) against commit `3dfa2baa` and NASM 3.02.

Revision 2026-12-28 (owner review, Plan A): the `o16`/`o32` prefix-modifies-instruction item
was removed from `ADR-0278` and this card and is recorded as rejected in `ADR-0278` §1.2/§3
(`ADR-0249` D3/§7 scope bound; NASM 3.02 `prefix-opsize` warning and silent semantics
change). COMDAT became D2; the new diagnostic codes are now `AS296`-`AS300` and `EX081`.
`docs/plan/p30-toolchain-maturity-plan.md` Batch 2C was narrowed accordingly (0.3 -> 0.4).

Owner promotion 2026-12-28: `ADR-0278` promoted `Proposed` -> `Accepted` (`version: 0.1 -> 0.2`)
and this card moved `Draft` -> `Confirmed` by owner instruction, before any implementation code.
Still **no implementation code**.

Implementation round 2026-12-28: both items implemented and verified, card `Done` (awaiting
owner §9 commit authorization). Details live in `development-log.md` (TC-462) and
`SESSION-20261228-10`; the file-level summary is in "Documents to Sync" above.

- **D1** — `src/lang_float_expr.{h,c}` (binary64 evaluator, integer-only `f32`/`f80`/`f128`
  conversion, canonical rendering); `LVAL_FLOAT` in `LVal`; exec expression/macro/value
  plumbing; `lang_asm_data.c` float literals + expressions for `dd`/`dq`/`dt`/`do`.
- **D2** — `Section`/`LangObjSection` COMDAT fields, `SecComdatAttr` in `parse_sec_attr()`,
  `asm_validate_comdat()` after `global`/`type`, COFF flags `0x1000` + aux `Number`/`Selection`.
  `src/link/` untouched.

Deviations (each verified as the smallest necessary change):

1. **Two pre-existing pins rewritten** — `asm_fail("dd 1.5")` (C unit) and
   `test_float_literal_rejected_in_tatum` (Python) pinned "tatum rejects float in `dd`", which
   D1 changes. `tests/unit_tests/__init__.py` is outside the whitelist; the change is
   unavoidable for a language-visible change. `db 1.5`/`dw 1.5` stay as isolation pins.
2. **`largest` e2e relaxed** — the reader keeps both copies (`BUG-073`); `src/link/` is
   forbidden here, so the e2e asserts "no false `LK004`" and rules 1–5 keep strict bytes.
3. **`str(float)` renders the canonical decimal** (the old fallback would print `0`).
4. **Diagnostics at the initializer/expression position** (`AS296`–`AS298` at the root,
   `EX081` at the operator/literal, `AS300` at the `section` line), matching `AS137`/`AS275`.
5. **`parse_sec_attr()` gained one `SecComdatAttr *` parameter** instead of three `bool *`.
6. **Stale-incremental-build hazard** — the red-phase counts were measured on an incremental
   tree right after the struct-field additions (6 unrelated byte mismatches); clean rebuild
   restored them. Recorded in `.ai/handoff-practices.md`.
7. `docs/zh-Hans/high-level-design.md` (0.48) stays behind baseline like the other mirrors;
   only the `syntax-v0.1.md` mirror was aligned (this card edits it).
