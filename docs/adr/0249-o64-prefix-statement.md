---
title: "Introduce the o64 prefix statement and retire the sysretq alias (L2)"
adr_id: ADR-0249
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: decision
source_of_truth: false
---

# ADR-0249 Introduce the `o64` prefix statement and retire the `sysretq` alias (L2)

- **Status**: Accepted (2026-12-18)
- **Date**: 2026-12-18
- **Scope**: `src/lang_asm.c` (`o64` statement branch), `src/lang_asm_internal.h` (`enc_o64` field),
  `src/lang_asm_encode.c` (REX.W injection path), `src/lang_disasm_render.c` (`o64` round-trip
  emission), `tools/insns.dat` (`O64OK` eligibility flag + `sysretq` removal),
  `tools/gen_insn_tables.py` (`O64OK` form-flag parser), `src/lang_insn_tables.{c,h}` (regenerated),
  `tests/unit/test_lang_asm.c`,
  `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`,
  `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`.
- **Related**: ADR-0168 (standalone `o16`/`o32` prefixes), ADR-0020 D1 (`want_size_prefix` single
  point), ADR-0074 (NASM dialect), TC-390 / P28-M1 (the `sysretq` temporary exception), roadmap §12
  (`o64` standalone prefix, recorded 2026-12-17, "needs L2 + ADR").

## 1. Background and problem

P28-M1 (TC-390) registered `sysretq` (`void FIXED.m64.480F07 x86-64`, `tools/insns.dat`) as a
**temporary** non-SDM mnemonic: the SDM lists only `SYSRET` (`0F 07`), whose 64-bit form is the same
opcode prefixed with REX.W `48`; an OS Ring-0 → Ring-3 return path writes `sysretq`. The insns.dat
comment marks the row `TEMPORARY EXCEPTION` and directs its replacement by the `o64` standalone
prefix (roadmap §12).

The NASM-family canonical spelling is `o64 sysret` → `48 0F 07` (REX.W + `0F 07`), matching the SDM
`REX.W + 0F 07` for 64-bit operand size. Today `o64` reports `AS121`: it is not registered as a
prefix statement. The standalone `o16`/`o32` prefix lines landed in ADR-0168 D3 (emit `66` when the
requested width differs from the mode default, no cross-statement state), but ADR-0168 §4 explicitly
deferred two things this ADR now picks up:

1. "prefix modifies the next instruction" (`o16 nop` still reports `AS121`/`PA006`);
2. `o64` itself (ADR-0168 noted NASM's standalone `o64` panics).

NASM 3.02 measurement (`-f bin`, `bits 64`): `o64 sysret` on one line → `48 0F 07`; NASM's
standalone `o64` (own line) panics with "instruction length changed during code generation (0 -> 1)".
`{vex}` / `{evex}` / `{rex2}` cannot inject REX.W into a `FIXED` row (`AS259`/`AS266`/`AS267`), so
the decorator path is unavailable.

## 2. Decision

**D1** Register `o64` as a prefix statement, a sibling of the ADR-0168 D3 `o16`/`o32` lines, with two
spellings. `o64` maps to REX.W, which exists only in long mode, so **both** spellings report `AS185`
(64-bit operand size unavailable in this mode) under `bits 16`/`bits 32`:

- **Standalone line** `o64` (own line, no following tokens): emit `0x48` (REX.W) under `bits 64`.
- **Prefix + instruction** `o64 <insn>` on one line: inject REX.W into the immediately following
  instruction, so `bits 64` + `o64 sysret` → `48 0F 07`. This is the "prefix modifies the next
  instruction" semantic deferred by ADR-0168 §4, and it is the primary deliverable.

The asymmetry with `o16`/`o32` is deliberate: `o16`/`o32` map to `0x66`, a valid operand-size
override in every mode (ADR-0168 D3 emits it whenever the requested width differs from the mode
default, and NASM agrees), whereas `o64` maps to REX.W — under 16/32-bit mode a `48` byte is
`dec ax`/`dec eax`, not a prefix, so emitting it would silently change the instruction and emitting
0 bytes would silently drop an invalid prefix. Erroring matches the `AS270` (`{rex2}` requires
64-bit mode) / `AS185` precedent and removes NASM's standalone-`o64` panic hole (tatum reports a
clear error where NASM crashes).

**D2** Retire the `sysretq` alias: remove the `tools/insns.dat` row
`sysretq void FIXED.m64.480F07 x86-64`, restoring the SDM-only naming rule; `sysret` keeps
`FIXED.0F07`. After this, the canonical 64-bit spelling is `o64 sysret`.

**D3** Bound the REX.W-injection scope: the `o64 <insn>` form is required for `sysret` (a `FIXED`
row) and for instructions whose encoding already computes REX.W from operand width; a general
"`o64` rewrites every instruction family" mechanism is out of scope and would be opened only by a
`matum` request under the P29-M3 intake protocol.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep `sysretq` and add no `o64` | Leaves a non-SDM mnemonic that the insns.dat comment already marks TEMPORARY; roadmap §12 directs its replacement; `o64` stays `AS121` |
| Inject REX.W via `{vex}` / `{evex}` / `{rex2}` decorators | Already reports `AS259`/`AS266`/`AS267` — decorators cannot inject REX.W into a `FIXED` row |
| Implement `o64` only as a standalone line, never `o64 <insn>` | The primary deliverable is the SDM-canonical `o64 sysret` = `48 0F 07`, which requires the prefix-on-instruction form; a standalone-only `o64` would not replace `sysretq` |
| Extend `o64` to rewrite every instruction family | Requires changing `enc_insn_db()` form matching across all families (precisely what ADR-0168 §4 deferred); not needed to retire `sysretq` and not requested by `matum` |
| Keep `o64 <insn>` reporting `AS121`/`PA006` (status quo) | Leaves `sysretq` as the only 64-bit spelling, contradicting the temporary-exception note |

## 4. Consequences

**Positive**

- Restores the SDM-only mnemonic rule by removing the temporary `sysretq` exception.
- `o64 sysret` is the NASM/SDM-canonical spelling, byte-identical to `sysretq`'s `48 0F 07`.
- Standalone `o64` is byte-deterministic where NASM crashes: `48` under `bits 64`, a clear `AS185`
  error under `bits 16`/`32`.

**Negative**

- The `o64 <insn>` form needs a new prefix-injection path through `encode_insn` (threading a
  "force REX.W" request into the shared encoding path), touching a core module and its tests — this
  is the L2 risk this ADR authorizes.
- One more prefix keyword to maintain alongside `o16`/`o32`.
- Removing `sysretq` is a breaking change for any source that used the temporary mnemonic (mitigated:
  it was a documented temporary exception, not a stable contract).

## 5. Review triggers

- A `matum` request arrives that needs `o64` applied to an instruction family beyond `sysret`
  (re-open D3).
- A matrix row shows `o64 <insn>` for a non-`sysret` instruction disagreeing with NASM 3.02
  (re-evaluate D1's injection scope).

## 6. Basis

- `tools/insns.dat` lines 2622–2633 (`sysret` / `sysretq` + the `TEMPORARY EXCEPTION` comment).
- `docs/adr/0168-empty-data-and-standalone-oprefix.md` §3 D3 and §4 (standalone `o16`/`o32`; deferred
  "prefix modifies instruction" and `o64`).
- `docs/plan/roadmap.md` §12 (`o64` standalone prefix, recorded 2026-12-17; "Needs L2 + ADR").
- NASM 3.02 measurement: `o64 sysret` → `48 0F 07`; standalone `o64` panics.
- SDM: `SYSRET` = `REX.W + 0F 07` in 64-bit mode.
- `src/diag_codes.def` `AS185` (64-bit operands unavailable in this mode) and `AS270` (`{rex2}`
  requires 64-bit mode) — the precedent for erroring on REX.W outside long mode.

## 7. Design review notes (2026-12-18)

An interactive design review of `o64` against the ADR-0168 D3 `o16`/`o32` prefixes closed with the
following conclusions, recorded here as deferred/scope-bound decisions (no code is added for them by
this ADR):

- **`o16`/`o32` prefix-modifies-instruction stays deferred (ADR-0168 §4).** `o16 nop` still reports
  `AS121`/`PA006`. It is implementable: the encoding path already threads decoration requests through
  `enc_insn_db` (`force_vex`, `enc_evex`/`enc_nf`, `enc_rex2`), so a "force operand size" request can
  be threaded the same way. The cost is cross-cutting, because each instruction family derives its
  default width differently (`emit_gpr_form` shares it from operands, `FIXED` rows have none, far
  pointers use `OPF_MEM_MODE`). Open a dedicated TC only when NASM parity or a `matum` request
  requires it.

- **`o64` generalization is not mandatory.** For operand-typed instructions REX.W is already derived
  from operand width (`add rax, rbx` emits REX.W naturally), so an explicit `o64` prefix is redundant
  there. `o64` is uniquely valuable only for `FIXED` rows — no operand, hence no width to derive
  REX.W from — such as `sysret`. This confirms D3's bound: do not extend `o64` to every instruction
  family except through the two review triggers in §5.

- **`bits 64` default operand width is 32, not 64.** This is why `o32` emits no byte under `bits 64`
  and why `o64` (REX.W) is needed to force 64-bit operands. `o16`/`o32` are mode-universal because
  `0x66` is a valid operand-size override in every mode; `o64` maps to REX.W, which exists only in
  long mode, so it reports `AS185` under `bits 16`/`32` (D1).
- **Disassembler round-trip is in scope (scope correction).** Removing `sysretq` leaves `48 0F 07`
  with no matching `FIXED` row: `render_kind2` rejects a `FIXED` row that carries a residual REX.W
  (`!prex && c->rex >= 0`), so `48 0F 07` would degrade to `db`. The `o64` eligibility flag on
  `sysret` therefore has a disassembler counterpart — an `o64`-eligible `FIXED` row with a residual
  REX.W of exactly `0x48` renders `o64 <mn>`. Eligibility is data-driven and default-off so the
  injection cannot shadow GPR forms: `48 90` must stay `xchg rax,rax`, not become `o64 nop`.
