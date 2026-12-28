---
card_id: TC-400
title: Add Tier A assembly-time operand and target introspection builtins
level: L2
status: Done
owner: funnyddq
created: 2026-12-19
completed: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0250]
related_task: []
related_inv: [INV-01, INV-03, INV-06]
---

# TC-400 Add Tier A assembly-time operand and target introspection builtins

## Goal

After this task, a `#macro` body in `--frontend=lang` can ask `is_label(op)`, `op_size(op)`,
`reg_class(op)`, `reg_id(op)`, `__FILE__`, `__LINE__`, `__ARCH__`, `__ENDIAN__`, `__ABI__` and `has_isa(name)` and
get a deterministic value at expansion time, while existing `is_reg`/`is_mem`/`is_imm` behavior is
unchanged. No emitted byte changes when no new builtin is used.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §4.2.1 / §4.4 / §8.3 (compile-time values are int64),
  `docs/charter.md` §5 (INV-01, INV-03).
- Design section: `ADR-0250` §D1 (Tier A definition), `docs/high-level-design.md` (lang frontend
  layering).
- ADR: `ADR-0250` (Accepted 2026-12-19; implementation is authorized under this card).
- Upstream plan item: none committed; this is a consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Owner authorized the introspection work directly on 2026-12-19; implementation may start under this Confirmed card.

## Change Level and Rationale

**L2.** Adds language-visible builtins and two new diagnostics to `--frontend=lang`, which is a
change to language semantics and diagnostic surface (`AGENTS.md` §5 L2 row). It does not touch the
encoder, CLI or generated artifacts, so it does not reach L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_parser.c` — recognize the new builtin names so `lang_exec_expr.c` receives them as
     calls (extend the ADR-0243 reserved-name check).
   - `src/lang_exec_expr.c` — evaluate the new builtins in `lang_exec` using only the token slice,
     `RegDef` data and immutable CLI config; no `Asm` access.
   - `src/lang_exec_internal.h` — share helpers that need the register table/classification.
   - `src/lang_asm_names.c` (or a new read-only helper in `src/lang_cpu_tables.c`) — expose
     `reg_class`/`reg_id` derivation from `RegDef` flags without duplicating the name table.
   - `src/diag_codes.def` — add codes for empty/top-level-comma arguments and wrong-context use
     (exact `EX` numbers to be assigned at implementation time; next free is `EX069`).
   - `docs/syntax-v0.1.md`, `docs/keywords.md` — document the Tier A names and their values.
   - `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_parser.c`, `tests/test-cases.cmake`,
     `docs/test-cases.md` (generated) — tests per the matrix.
2. **Approach**: reuse `lang_operand_classify()` (ADR-0243 D2) for shape and `RegDef` for
   size/class/id. `reg_class` maps `RegDef` flags to the ADR-0250 §D1 integer classes; `reg_id`
   returns `code` plus a class discriminator so `reg_id(rax) == reg_id(eax)` is true while
   `reg_id(rax) != reg_id(xmm0)` is true. `__FILE__`/`__LINE__` reuse the preproc builtin values at the
   call site (ADR-0080 D2), not the definition site. `__ARCH__`/`__ENDIAN__`/`__ABI__` come from the CLI
   config snapshot only. `has_isa(name)` checks the CLI `--cpu`/format baseline via
   `tools/cpus.dat` keys; it never reads `Asm.cpu_feat` (that is Tier B in ADR-0250 §D2). Any use
   of a Tier B/C builtin in `#if` reports the wrong-context diagnostic from `EX069`.
3. **Compatibility and impact**: defaults and all existing builtins keep their values. No encoder
   or output change; NASM/MASM dialect expression paths are untouched. New diagnostics need Golden
   updates for their templates only if a test asserts them; no existing Golden changes otherwise.
4. **Rejected alternatives and why**:
   - Read `__BITS__`/`__SECTION__` in Tier A as well: rejected by ADR-0250 §D2 — these need `Asm` state
     and would be order-dependent at expansion time.
   - Build a separate register-name table for classes: rejected — INV-01 and ADR-0243 require one
     read-only table.
   - Return `-1` for non-register `op_size`/`reg_class`: rejected — int64-only compile-time values
     (§8.3) with `0` as "not applicable" matches the existing predicate convention.
5. **Verification method**: unit cases with expected values derived from `tools/regs.dat` rows
   (e.g. `op_size(rax) == 8`, `reg_class(xmm0) == 2`, `reg_id(al) == reg_id(ah)` is false because
   `high8` differs), `tools/cpus.dat` for `has_isa("avx2")`, and call-site line numbers from
   `__LINE__` behavior (ADR-0080 D2). No external tool needed.

## Files Allowed to Change (whitelist)

- `src/lang_parser.c`
- `src/lang_exec_expr.c`
- `src/lang_exec_internal.h`
- `src/lang_asm_names.c` or `src/lang_cpu_tables.c` (one helper location, not both)
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/keywords.md`
- `tests/unit/test_lang_exec.c`
- `tests/unit/test_lang_parser.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py`

## Explicitly Forbidden

- No change to `src/lang_asm_encode.c`, `tools/insns.dat`, or any generated instruction table.
- No CLI option, no new output format, no diagnostic-format change.
- No hand-edit of generated artifacts; regenerate and run `--check`.
- Implementation is authorized by this Confirmed card; stay inside the whitelist.
- No write to any sibling repository, including `matum/.ai/inbox/` and `atalanta/`.

## Test Plan (fill in before implementation)

- Tests added/modified: new cases in `tests/unit/test_lang_exec.c` and
  `tests/unit/test_lang_parser.c`; register in `tests/test-cases.cmake`; regenerate
  `docs/test-cases.md`.
- Red-phase command:
  `ctest --test-dir build -C Debug -R "^test_lang_(exec|parser)$" --output-on-failure`.
  First run (before the naming revision): `test_lang_exec` 22/350 checks failed,
  `test_lang_parser` 6/418 checks failed; new builtins reported `EX028 undefined function`,
  and the `@`-prefixed forms failed at the lexer with `LX004`. After the ADR-0250 0.3
  rename to `__UPPER__`, the red phase was re-run and remains red for the same reasons.
- Failure paths: empty argument; top-level comma; non-register operand for `op_size`/`reg_class`/
  `reg_id`; unknown ISA name; Tier B/C name in `#if`; format baseline without ISA support.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: relevant tests green after implementation (record command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 row "编码器/词法/解析器/执行器核心代码"
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-400` anchor (pending commit)
- [x] No new compiler warnings (one pre-existing C4100 in `preproc_masm.c` re-emitted by the header change, present in earlier build logs)
- [x] Default bytes unchanged: NASM byte matrices and existing Golden files byte-identical (full Debug/Release CTest green)

## Documents to Sync

- [x] `docs/development-status.md` (snapshot; ADR/card/test counts from commands)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md` §4.2.1, `docs/keywords.md`
- [x] `docs/adr/README.md` index entry for ADR-0250 (already Accepted in prior commit)
- [ ] `docs/traceability.md` — no new FR; introspection maps to existing FRs, no change needed

## Actual Changes / Deviations (fill in when done)

- ADR-0250 0.3 renamed the context constants from `@file`/`@line`/`@arch`/`@endian`/`@abi`
  to `__FILE__`/`__LINE__`/`__ARCH__`/`__ENDIAN__`/`__ABI__` before implementation. Reason:
  the default tatum dialect lexer rejects `@` (`LX004`); the `__UPPER__` family matches the
  existing preprocessor builtins and needs no lexer change. Tier semantics are unchanged.
  TC-401's `__BITS__`/`__SECTION__`/`__PROC__` follow the same decision.
- Red phase recorded above on 2026-12-19.
- Green phase: `ctest --test-dir build -C Debug -R "^test_lang_(exec|parser)$"` → 2/2 passed
  (`test_lang_exec` 361 checks, `test_lang_parser` 422 checks). Full Debug/Release
  `ctest -j 8` → 311 registered, 100% passed, 0 failed in both. Nine doc/gate checks green.
- Implementation notes: `lang_asm.h` gained three read-only register metadata helpers backed
  by the generated `REGS[]` table in `lang_asm_names.c` (no second name table). String-valued
  constants compare only under `==`/`!=`; `has_isa()` reads the CLI format baseline, not
  assembler state. Two test cases were adjusted during green: `#if` conditions were wrapped
  in parentheses (correct grammar), and query calls in raw `db` statements were routed
  through `#const` bindings because query builtins are compile-time expressions.
