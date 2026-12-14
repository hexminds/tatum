---
title: P20 Batch 45: empty data declarations, empty org and standalone o16/o32 prefixes
adr_id: ADR-0168
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0168 P20 Batch 45: empty data declarations, empty org and standalone o16/o32 prefixes

- **Status**: Accepted (2026-12-01T23:07:55+08:00 user confirmed "start on the plan" via option card;
  2026-12-01T23:03:47+08:00 user selected the "directive/prefix batch" direction)
- **Date**: 2026-12-01
- **Scope**: `src/lang_asm.c`, `tests/unit/test_lang_asm.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`,
  `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/sessions/`
- **Related**: ADR-0115 (coverage audit), ADR-0074 (NASM dialect), ADR-0009 D? (org position semantics,
  see `syntax-v0.1.md` §9.2), ADR-0020 D1 (`want_size_prefix` single-point criterion)

## 1. Background and problem

Of the 34 remaining P20 audit candidates, 11 cluster around front-end directives and statement prefixes. The differences between
  this repo and NASM 3.02 are as follows (NASM 3.02 `-f bin`, default `bits 64` measurement, `temp/probe-pseudo.txt`):

| Candidate | NASM | tatum | This batch's decision |
| --- | --- | --- | --- |
| `db` / `dw` / `dd` / `dq` (no operand) | success, 0 bytes, emits `db-empty` warning | `AS127` | D1: accept, 0 bytes |
| `dt` / `do` / `dy` / `dz` (no operand) | success, 0 bytes, same warning | `AS121` | D1: accept, 0 bytes |
| `org` (no operand) | success, 0 bytes, emits `pp-macro-params` warning | `AS143` | D2: accept, 0 bytes, position unchanged |
| `o16` (on its own line) | `66` (bits 32/64), 0 bytes (bits 16) | `AS121` | D3: accept, emit prefix byte per mode |
| `o32` (on its own line) | `66` (bits 16), 0 bytes (bits 32/64) | `AS121` | D3: accept, emit prefix byte per mode |

All 11 are **front-end behaviour** and do not touch the instruction encoding table, capability keys or generated artefacts; the common point is that
  NASM emits only a warning (not an error) for empty declarations/standalone prefixes, while this repo previously always reported an error. These
  warnings belong to `db-empty` / `pp-macro-params` / `other` (redundant prefix) and are not a byte contract; this batch introduces no warning
  codes, only makes the output byte-for-byte identical to NASM (same as the existing "warnings are not part of the criterion" convention).

## 2. Upstream basis and measured bytes

NASM 3.02 `-f bin` measurement (`temp/probe-pseudo.py`):

- Empty declarations: `db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` alone on a line are all 0 bytes, emitting only
  `warning: no operand for data declaration [-w+db-empty]`. `dt 1` with an integer operand etc. is rejected by
  NASM (`integer supplied as 80-bit data`), and this repo keeps the current behaviour.
- `org` alone on a line is 0 bytes; another operandless `org` after `org 0x100` does not change the set origin;
  an operandless `org` after `db 1` also reports no position error. NASM's operandless `org` is a "multiline
  macro called with 0 arguments" warning, equivalent to an empty statement.
- Standalone prefixes: under bits 64 `o16` = `66`, `o32` = empty; under bits 16 `o16` = empty,
  `o32` = `66`; under bits 32 `o16` = `66`, `o32` = empty. This matches this repo's
  `want_size_prefix(a, 2)` / `want_size_prefix(a, 4)` criterion — a standalone prefix line emits `0x66`
  only when the requested width differs from the mode's default operand width.
- A standalone prefix is **not persistent**: `o16\nmov eax,1` = `66 b8 01 00 00 00` (`66` belongs only to the first line,
  `mov eax,1` still encodes at its original width); `o32\nmov ax,1` = `66 b8 01 00` (the `o32` line emits no byte, and the second
  line emits `66` as usual). So it cannot be implemented as a state bit that "changes the default size of following instructions".
- Overlapping prefixes: two consecutive `o16` lines = `66 66` (independent per line, no de-duplication); `o16 o32` on one line
  reports `conflicting prefixes` in NASM, and this batch does not cover multiple prefixes on one line.
- For comparison: under bits 64 NASM itself triggers an internal panic for `o64`
  (`instruction length changed during code generation (0 -> 1)`), and `a16` under bits 64 reports
  `impossible combination of address sizes`. Neither is an audit candidate, so this batch does not
  follow up.

## 3. Decision

**D1 Accept empty data declarations, 0 bytes**: change `asm_data()`'s "no operand" branch (AS127) to success and
return, writing no bytes, not raising `max_align` and not changing `seen_stmt` (keeping the "statement with no
output" inventory convention). The four existing `db`/`dw`/`dd`/`dq` and four newly registered `dt`/`do`/`dy`/`dz`
share this branch. `dt`/`do`/`dy`/`dz` are allowed only with "no operand": an integer still reports `AS011` for
the same reason NASM rejects it; the 80/128/256/512-bit float/string formats are unsupported in this repo, so the
status quo is kept (this batch only consumes the audit candidates' empty spelling, not a general wide-data
directive). (2026-12-03 note: ADR-0198 has since extended the string spelling of these four directives; integers
now report `AS275`. ADR-0198 has also added `dt/do` 80/128-bit float initialisers; `dy/dz` floats still report
`AS276`. This item's "this batch" scope is unchanged.)

**D2 Accept empty `org`, 0 bytes** : `asm_org()`'s "no operand" branch no longer reports `AS143`, but returns success directly, without setting origin,
  without setting `seen_org` and without checking whether it is the first statement; equivalent to NASM's "empty
  macro call". The existing `org expr` position constraints (first, at most once, flat binary) are unchanged.

**D3 Standalone `o16`/`o32` prefixes**: in `asm_body()`, when `head` is `o16`/`o32` and the statement has no other
tokens besides the prefix, use `want_size_prefix(a, 2)` / `(a, 4)` to decide whether to write a `0x66` directly to
the current section (pass 1 only adds length, pass 2 writes bytes), setting no cross-statement state and not entering
`insn_db_lookup()`. Spelling with an instruction after the prefix (`o16 nop`, `o16 mov ax,1`) still reports
`AS121`/`PA006` as before — that is the semantics of "a statement prefix modifying the next instruction", which
belongs to another batch (see §4). Other prefix words (`o64`/`a16`/`a32`/`osp`/`asp`) are outside this batch.

**D4 Inventory and diagnostic convention**: the `66` produced by a standalone prefix counts as `LST_KIND_INSN`
(consistent with existing `rep`/segment prefixes, because it is real output bytes); empty data/empty `org` produce
no bytes, keeping the existing `seen_stmt` semantics. No new diagnostic code is added; **registered codes remain 504**;
one `AS127` and one `AS143` call site are removed, and after regenerating `docs/diagnostics.md` the call sites
go **883→881**, with coverage still 100%.

**D5 Audit interpretation**: all 11 candidates turn positive; expected candidates 34→**23**, both-sides-success
1244→**1255**, undetermined unchanged at 599; verify the report byte-for-byte with `--check`. The remaining 23
(APX, future ISA, NASM odd cases, etc.) are left to later batches.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Implement `o16`/`o32` as a state bit "changing the default operand size of the next instruction" | Measurement shows it is not persistent (`o16\nmov eax,1`'s second line still encodes at its original size); a state implementation would produce an extra `66 66`, disagreeing with NASM's bytes. This batch does standalone prefix lines only |
| Support `o16 o32` / multiple overlapping prefixes on one line | NASM itself reports an error for conflicting prefixes; redundant prefixes only emit a warning, not a byte contract, and would require changing the prefix-parsing path |
| Also implement `o16 nop` and similar "prefix modifying an instruction" | Would require changing `enc_insn_db()`'s form matching and the argument semantics of `want_size_prefix()`, affecting all instruction families; beyond this batch's "front-end directives" scope, needing a separate ADR/TC |
| Expand `dt`/`do`/`dy`/`dz` into general wide-data directives (float 80/128-bit, string 256/512-bit) | Needs 80/128-bit float bit-pattern generation (`eval_float_bits` currently only goes to 8 bytes), a new capability; the audit candidates cover only empty spelling, so per ADR-0115 D5 no scope expansion for "possible candidates" |
| Follow NASM in emitting a `db-empty` warning for empty declarations | This batch's criterion is "output byte-for-byte identical + success exit code"; adding a warning code would change the diagnostic contract and Golden, conflicting with the existing "warnings are not part of the comparison criterion" convention |
| Follow up on `o64` / `a16` | NASM itself panics or reports an impossible address size, not a defect of this repo |

## 5. Verification and risks

- - **Red phase** : the 11 sources currently report `AS121`/`AS127`/`AS143`;
  the comparison matrix `tc228-*` fails on the tatum side.
- - **Positive cases** : 8 empty declarations + empty `org` + six mode shapes of standalone
  `o16`/`o32` + two overlapping lines `o16\no16`. Byte expectations all come from §2's NASM measurement.
- - **Negative cases** : `dt 1`, `do 1` (integers still rejected), `o16 o32` (conflict
  on one line), `o16 nop` (prefix modifying still reports `AS121`), `org 1` followed
  by a second `org` (existing AS141), `org` in a non-bin format (existing AS140).
- - **Byte guards** : existing bytes of `db 1` / `dw 1` / `dd 1` / `dq 1`,
  `float 1.0` / `double 1.0` are unchanged; `mov ax, 1`'s `66` decision at three widths is unchanged.
- - **Matrix** : add `tc228-*` covering the 11 items + six
  width shapes, all `same`; no new mismatches in the full matrix.
- - **Audit** : regenerate the report, verify byte-for-byte with `--check`; record measured counts.
- - **Full run** : Debug/Release builds 0 warning, CTest 284/284 each; documentation gates all green.
- - **Risks** : `asm_data`'s empty branch serves both default and NASM dialects, so `pass 1`/`pass 2`
  behaviour must stay consistent (neither writes bytes); `o16`/`o32`'s inventory classification affects only `-l` statistics, not bytes.

## 6. Review triggers

- - If a later NASM version changes empty declarations/`org` to errors, or defines persistent semantics for standalone prefixes, re-take evidence.
- - If `o16 nop`-style "prefix modifying an instruction" is required to match NASM, open a separate ADR/TC (change form matching).
- - If `dt`/`do` float initialisers (80/128-bit) are required, open a separate ADR/TC to introduce long-double bit-pattern generation.
