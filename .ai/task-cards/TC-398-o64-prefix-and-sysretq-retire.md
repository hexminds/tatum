---
card_id: TC-398
title: Introduce the `o64` prefix statement and retire the `sysretq` alias
level: L2
status: Done
owner: funnyddq
created: 2026-12-18
related_adr: [ADR-0249, ADR-0168, ADR-0020, ADR-0074]
related_task: []
related_inv: [INV-01, INV-03, INV-06, INV-08]
---

# TC-398: `o64` prefix statement + retire `sysretq` (L2)

> Authorized by ADR-0249 (Accepted 2026-12-18) and the user's 2026-12-18 instruction to advance
> the post-P28 roadmap item (§12, `o64` standalone prefix). L2 per ADR-0249: a language-visible
> prefix statement, a REX.W injection path through `encode_insn`, a disassembler `o64` emission,
> an `insns.dat` form-flag, and one data-row removal.

## Goal

1. Register `o64` as a prefix statement (sibling of the ADR-0168 D3 `o16`/`o32` standalone lines)
   with two spellings: a standalone line and a prefix-on-instruction form.
2. Retire the `sysretq` alias by removing its `tools/insns.dat` row, restoring the SDM-only naming
   rule (P28-M1 was a temporary exception).
3. Round-trip the result through the disassembler: `48 0F 07` → `o64 sysret`.

Decision criteria:

- `bits 64` + standalone `o64` → `48`; `bits 16`/`bits 32` → `AS185`.
- `bits 64` + `o64 sysret` → `48 0F 07`; `bits 16`/`bits 32` → `AS185`.
- `sysret` (every mode) → `0F 07` (unchanged).
- `sysretq` → `AS121` (removed row).
- `48 0F 07` disassembles to `o64 sysret` and re-assembles to the same bytes; `0F 07` stays `sysret`.
- `48 90` still disassembles to `xchg rax,rax` (the `o64` injection must not shadow GPR forms).

## Basis

- ADR-0249 D1/D2/D3 + §7 (Accepted 2026-12-18): `o64` = REX.W, `sysretq` retirement, REX.W
  injection bound, disassembler round-trip in scope.
- ADR-0168 D3 + §4: standalone `o16`/`o32` prefixes (the `o64` sibling); prefix-modifies-instruction
  and `o64` were deferred there.
- ADR-0020 D1: `want_size_prefix` single point (the `o16`/`o32` standalone emission rule).
- Roadmap §12 (`o64` standalone prefix, recorded 2026-12-17, "Needs L2 + ADR").
- TC-390 / P28-M1: the `sysretq` row this card removes (temporary exception).
- Code anchors: `o16`/`o32` standalone branch (`src/lang_asm.c:303-322`); `Asm` decoration fields
  cleared per statement (`src/lang_asm_internal.h`); FIXED emission branch (`src/lang_asm_encode.c:1629-1668`);
  disassembler `render_kind2` residual-REX rejection (`src/lang_disasm_render.c:573-672`);
  FIXED form-flag regex (`tools/gen_insn_tables.py:566`).

## Change Level and Rationale

**L2.** A new language-visible prefix statement + a REX.W injection path through `encode_insn`
(core encoder), a disassembler `o64` emission path, a new `insns.dat` form-flag (`O64OK`), and a
data-row removal. ADR-0249 authorizes this L2 and its scope (including the disassembler round-trip).

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `src/lang_asm_internal.h`: add `unsigned char enc_o64;` to the `Asm` statement fields, cleared at
  the top of `asm_body` alongside `enc_evex`/`enc_nf`/`enc_rex2` (no cross-statement leakage).
- `src/lang_asm.c` (`asm_body`):
  - Standalone `o64` (own line, `body + 1 >= s->n`): emit `0x48` under `bits 64`, report `AS185`
    under `bits 16`/`bits 32`; keep the same `check_nobits_write` / `abs_depth` guards as the
    `o16`/`o32` branch.
  - Prefix-on-instruction (`o64 <insn>`, `body + 1 < s->n`): report `AS185` under `bits 16`/`32`,
    then set `a->enc_o64 = 1`, advance `body`, and re-dispatch to the instruction.
- `src/lang_asm_symbol.c` (`nasm_directive_or_prefix_word`): add `"o64"` to the directive/prefix
  word list, otherwise NASM dialect's colon-less label detection treats `o64` in `o64 sysret`
  (and standalone `o64`) as a bare label, and the statement never reaches `asm_body`.
- `src/lang_asm_encode.c` (FIXED branch, `kind == 2`): when `a->enc_o64 && f->o64ok`, emit `0x48`
  before the fixed-byte loop (and before the `enc_rex2` replacement, which is mutually exclusive).
  Operand-typed and non-`o64ok` FIXED forms ignore `enc_o64` (ADR-0249 D3 bound — no new diagnostic).
- `tools/gen_insn_tables.py`: add `O64OK` to the FIXED form-flag regex (`:566`) and the `Form`
  constructor/assignment (`o64ok`), mirroring `m64`/`R2OK`.
- `tools/insns.dat`: add `O64OK` to the `sysret` row (`FIXED.0F07`); remove the `sysretq` row
  (`FIXED.m64.480F07 x86-64`) and rewrite the adjacent comment to record the ADR-0249 retirement.
- `src/lang_insn_tables.{c,h}`: regenerate with `python tools/gen_insn_tables.py` (adds the `o64ok`
  field and the flagged `sysret` row; drops the `sysretq` row).
- `src/lang_disasm_render.c` (`render_kind2`): for an `o64ok` FIXED row with `!prex` and a residual
  `c->rex == 0x48` (REX.W only, R/X/B = 0) under `bits 64`, accept the row and emit `o64 ` before
  `d->mn` instead of returning `false`. All other residual-REX cases (other REX bits, ineligible
  rows, `bits != 64`) keep the current rejection, preserving `48 90` → `xchg rax,rax`.
- Tests: `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py` (a `o64 sysret` parity row — see §5 note).
- Documents: `docs/syntax-v0.1.md` (§9 `sysretq` entry), `docs/design-insn-tables.md`,
  `docs/plan/roadmap.md` (§12), `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

Thread `enc_o64` exactly like `enc_rex2`/`enc_nf`/`enc_evex`: a per-statement `Asm` field, cleared
at statement entry, read at the FIXED emission branch. No new `enc_insn_db` signature is required —
the field lives on `Asm`, not as a parameter.

Data-drive eligibility (INV-03): only the `sysret` row is `O64OK` in v1. The flag makes the
assembler emit `48` only for eligible rows (`o64 sysret`), and the disassembler emit `o64 ` only
for eligible rows with a residual REX.W — so the injection can never shadow a GPR form.

Reuse `AS185` (`该模式下不能用 64 位操作数`) for both spellings under `bits 16`/`32` (REX.W exists
only in long mode); a removed `sysretq` row is naturally `AS121` (unsupported instruction).

### 3. Compatibility and Impact

- `sysret` bytes/mnemonics/mode-gating unchanged; only `sysretq` is removed (documented temporary).
- `o64 sysret` is the new SDM/NASM-canonical spelling, byte-identical to `sysretq`'s `48 0F 07`.
- Disassembler: `48 0F 07` changes from `sysretq` to `o64 sysret`; `0F 07` stays `sysret`; `48 90`
  stays `xchg rax,rax` (no shadowing regression).
- `o64 <operand-typed insn>` is a no-op for REX.W (already derived from operands) — ADR-0249 D3's
  bound; a general width-rewrite mechanism is out of scope.
- No CLI option, diagnostic-code addition, or object-format change.

### 4. Rejected Alternatives and Why

- **Keep `sysretq`, no `o64`** — leaves a non-SDM mnemonic; ADR-0249 D2 + roadmap §12 direct removal.
- **Blanket residual-REX.W → `o64` in `render_kind2` (no eligibility flag)** — would shadow GPR
  forms: `48 90` would decode to `o64 nop` instead of `xchg rax,rax`. Rejected in favor of a
  data-driven default-off flag (recorded in ADR-0249 §7).
- **Inject REX.W via `{vex}`/`{evex}`/`{rex2}`** — already `AS259`/`AS266`/`AS267` (decorators cannot
  inject REX.W into a FIXED row).
- **`o64` standalone-only, never `o64 <insn>`** — the primary deliverable is `o64 sysret`, which
  requires the prefix-on-instruction form.
- **Generalize `o64` to rewrite every family** — ADR-0249 D3 bounds this out; reopen only via the §5
  review triggers.

### 5. Verification Method

Instruction-table row of `AGENTS.md` §2.2:

1. Red: add the assembler/disassembler assertions first and run `test_lang_asm` / `test_lang_disasm`
   (expect `AS121` for `o64`/`sysretq` and `db 0x48,0x0F,0x07` for the disassembler row).
2. Add the `enc_o64` field, `o64` branch, `O64OK` flag + REX.W emission, `render_kind2` emission,
   remove `sysretq`, regenerate tables; rerun both unit tests (green).
3. `python tests/check_insn_tables.py`, `python tests/compare_nasm/nasm_diff.py`,
   `python tests/compare_nasm/iced_check.py`, and the new `nasm_syntax_matrix.py` row.
4. Full Debug and Release `ctest -E "^web_demo_smoke$"`.
5. Document gates: `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
   `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`.

## Files Allowed to Change (whitelist)

- `src/lang_asm_internal.h`
- `src/lang_asm.c`
- `src/lang_asm_symbol.c`
- `src/lang_asm_encode.c`
- `src/lang_disasm_render.c`
- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `src/lang_insn_tables.c`
- `src/lang_insn_tables.h`
- `tools/nasm_unimplemented.dat` (regenerated; mnemonic list unchanged, count comment `1874`→`1873`)
- `src/lang_asm_reserved.h` (regenerated; mnemonic list unchanged, count comment `1874`→`1873`)
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/diagnostics.md` (regenerated; coverage count `1577`→`1579` from two reused-code call sites `AS185`/`AS279`, code count stays 584)
- `.ai/task-cards/TC-398-o64-prefix-and-sysretq-retire.md`
- `.ai/handoff-practices.md` (AGENTS.md §8 step 8; §6 diag pitfall for reused-code call-site drift)
- `.ai/sessions/SESSION-20261218-*.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No new diagnostic codes (reuse `AS185`/`AS121`); no CLI option changes; no object-format changes.
- No edits to `docs/zh-Hans/` (build-time mirror).
- No `o64` width-rewrite generalization for operand-typed forms (ADR-0249 D3 bound).
- No `o16`/`o32` prefix-modifies-instruction work (stays deferred per ADR-0168 §4).
- No C changes under `src/` beyond the five listed source files and the two generated table files.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- `tests/unit/test_lang_asm.c`:
  - `asm_ok("bits 64\no64\n", {0x48})` — standalone.
  - `asm_fail("bits 32\no64\n")`, `asm_fail("bits 16\no64\n")` (`AS185`).
  - `asm_ok("bits 64\no64 sysret\n", {0x48, 0x0F, 0x07})`.
  - `asm_fail("bits 32\no64 sysret\n")`, `asm_fail("bits 16\no64 sysret\n")` (`AS185`).
  - `asm_ok("bits 64\nsysret\n", {0x0F, 0x07})` (unchanged).
  - `asm_fail("bits 64\nsysretq\n")` (`AS121`).
- `tests/unit/test_lang_disasm.c`:
  - `{64, "0F 07", "sysret"}` and `{64, "48 0F 07", "o64 sysret"}` (round-trip).
  - regression guard: `{64, "48 90", "xchg rax,rax"}` still holds.
- Red phase expected: `AS121` for `o64`, `db 0x48, 0x0F, 0x07` for the disassembler row.
- No CTest registration change (`tests/test-cases.cmake` untouched); 311 registered, 310 run with
  `ctest -E "^web_demo_smoke$"` (Debug and Release both 310/310).

## Acceptance

- [x] `bits 64` standalone `o64` → `48`; `bits 16`/`32` → `AS185`.
- [x] `bits 64` `o64 sysret` → `48 0F 07`; `bits 16`/`32` → `AS185`.
- [x] `sysret` unchanged (`0F 07`); `sysretq` removed (`AS121`).
- [x] Disassembler `48 0F 07` → `o64 sysret` round-trip; `48 90` → `xchg rax,rax` unchanged.
- [x] `check_insn_tables.py`, `nasm_diff.py`, `iced_check.py`, matrix row pass.
- [x] Debug and Release `ctest -E "^web_demo_smoke$"` green (310/310 both).
- [x] Document gates green; `git status` shows only whitelisted files.
- [x] Commit message carries a type prefix and a number anchor (authorized by roadmap §1/§11:
      "each batch ends with its own commit").

## Actual Changes / Deviations

- `docs/diagnostics.md` was regenerated (added to the whitelist): the two reused-code call sites
  (`AS185` for `bits 16`/`32`, `AS279` for `o64` inside absolute space) raised the coded call-site
  count `1577`→`1579` with the code count unchanged at 584, so `diag_codes_check` red until the doc
  was regenerated. No new diagnostic code.
- `docs/development-status.md` re-trimmed to fit the 24576 B cap: the now-superseded `TC-390` row was
  shortened (its `sysretq` content is retired by this card).
- No other deviation from the design proposal.
