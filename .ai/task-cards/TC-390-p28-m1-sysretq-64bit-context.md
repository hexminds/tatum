---
card_id: TC-390
title: P28-M1 — register `sysretq` and audit 64-bit FPU/XSAVE context instructions
level: L1
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
confirmed: 2026-12-17
related_adr: [ADR-0001, ADR-0021, ADR-0031]
related_task: [P28-M1]
related_inv: [INV-01, INV-02, INV-03, INV-08]
---

# TC-390 P28-M1: `sysretq` + 64-bit FPU/XSAVE audit

> Authorized by `docs/plan/p28-os-kernel-toolchain.md` (PLAN-P28, Accepted) and the user's
> 2026-12-17 instruction to take over and execute the plan. L1 per the plan: no ADR, one Layer-1
> `insns.dat` data row plus coverage for already-registered 64-bit rows.

## Goal

Close the P28-M1 toolchain gap for `matum` T-21 (Ring-0 → 64-bit Ring-3 return and 64-bit FPU
context switch):

1. Register `sysretq` as `48 0F 07`, accepted only in 64-bit mode (and rejected in `bits 16` /
   `bits 32`), while bare `sysret` stays `0F 07` in every mode.
2. Audit the 64-bit FPU/XSAVE rows: `fxsave64`, `fxrstor64`, `xsave64`, `xrstor64`,
   `xsaveopt64`, `xsavec64`, `xsaves64`, `xrstors64`. All eight rows already exist in
   `tools/insns.dat`; the audit's output is a register/test coverage matrix, not new encoding code.
   The one uncovered row is `xrstor64` (no assembler or disassembler test); add it.

Decision criteria:

- `bits 64\nsysretq` → `48 0F 07`; `bits 16`/`bits 32` reject it with a mode diagnostic.
- `48 0F 07` disassembles to `sysretq` and re-assembles to the same bytes; `0F 07` still
  disassembles to `sysret`.
- `48 0F AE 28` disassembles to `xrstor64 [rax]` and re-assembles to the same bytes.
- No C encoder/disassembler change: the work is one data row plus tests and documents.

## Basis

- Plan item: `docs/plan/p28-os-kernel-toolchain.md` §3 P28-M1 (downstream `matum` T-21).
- Data patterns: `iretq` at `tools/insns.dat:2786` (`FIXED.m64.48CF`), `syscall` at line 2572
  (`FIXED.0F05`, key `x86-64`), XSAVE/FXSAVE rows at lines 2650–2665 and 4404–4407.
- SDM VOL. 2B `SYSRET` (`REX.W + 0F 07`) and VOL. 2A/2B FXSAVE/XSAVE forms (`REX.W + 0F AE /0..5`,
  `REX.W + 0F AE/0F C7` group).
- Prior convention: TC-046 deliberately left `sysretq` unregistered under an "SDM mnemonic names
  only" convention (comment in `tools/insns.dat`, `docs/syntax-v0.1.md` §9). PLAN-P28 supersedes
  that convention for this mnemonic: the OS return path spells `sysretq`, and NASM 3.02 treats it
  as an orphan label, so leaving it out silently emits zero bytes for a real privilege-return
  instruction.

## Change Level and Rationale

**L1.** One Layer-1 pure data row in `tools/insns.dat` plus regenerated tables and tests, exactly
as P28-M1 classifies it. No C encoder/disassembler logic, CLI contract, diagnostic code, or object
format changes. The supersession of the TC-046 naming convention is recorded in §4 below and in the
`insns.dat` comment so the old rationale is not left contradicting the table.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `tools/insns.dat`: add `sysretq void FIXED.m64.480F07 x86-64` next to `sysret`; rewrite the
  comment block that currently says "`sysretq` **不登记**" so it records the P28-M1 supersession.
- `src/lang_insn_tables.{c,h}`: regenerate with `python tools/gen_insn_tables.py`.
- `tests/unit/test_lang_asm.c`: positive `sysretq` bytes, `bits 32`/`bits 16` rejection, `xrstor64`
  bytes; replace the "deliberately unregistered" comment at the old test site.
- `tests/unit/test_lang_disasm.c`: `0F 07` → `sysret`, `48 0F 07` → `sysretq`,
  `48 0F AE 28` → `xrstor64 [rax]` round-trip rows.
- Documents: `docs/syntax-v0.1.md` §9, `docs/design-insn-tables.md` (stale "sysretq deliberately
  unregistered" sentence), `docs/comparison/nasm-gap-analysis-2026-11.md` (same stale row),
  `docs/plan/roadmap.md` §1/§17, `docs/development-status.md`, `docs/development-log.md`.

### 2. Approach

Mirror `iretq`: `FIXED.m64.<bytes>` gives mode gating and emits the literal `48` byte, and the
`x86-64` key matches `syscall`. Row order: `sysret` first (`0F 07` still matches bare bytes),
`sysretq` second (only the REX.W byte sequence matches). No C change is expected because the
disassembler already ranks `FIXED` rows over wildcard rows (verified: `48 CF` → `iretq`).

### 3. Compatibility and Impact

- Existing `sysret` bytes, mnemonics, gating, and CLI behavior are unchanged.
- `--syntax=nasm` gains the `sysretq` spelling that NASM 3.02 does not know (it warns
  `label-orphan`); bytes match SDM/iced-x86. Recorded as a deliberate leniency in `syntax-v0.1.md`.
- All other dialects inherit the row through the shared table, consistent with `iretq`.
- No generated object bytes change for any existing source; no CTest case is added or removed.

### 4. Rejected Alternatives and Why

- **Keep `sysretq` unregistered (TC-046 convention)** — rejected by PLAN-P28 §3 M1: `matum` T-21
  writes `sysretq`; the bare name is parsed as an orphan label and emits nothing, a silent
  zero-byte privilege-return instruction.
- **Special-case the name in C** — violates INV-03 (ADR-0001): behavior belongs in `insns.dat`.
- **Make `sysret` emit `48 0F 07` in 64-bit mode** — changes the long-standing bare `sysret` bytes
  and loses the distinction; rejected.
- **Add new `sysretq` variants for 32-bit compatibility mode (`sysexitq` etc.)** — outside P28-M1
  scope and not requested by the downstream plan.

### 5. Verification Method

Instruction-table row of `AGENTS.md` §2.2:

1. Red: add the assembler/disassembler assertions first and run `test_lang_asm` / `test_lang_disasm`
   (expect failures for `sysretq`/`xrstor64`).
2. Add the row, regenerate tables, rerun both unit tests (green).
3. `python tests/check_insn_tables.py`, `python tests/compare_nasm/nasm_diff.py`,
   `python tests/compare_nasm/iced_check.py` (NASM cannot encode `sysretq`; bytes are checked with
   iced-x86 and SDM).
4. Full Debug and Release `ctest -E "^web_demo_smoke$"`.
5. Document gates: `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
   `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`.

## Files Allowed to Change (whitelist)

- `tools/insns.dat`
- `src/lang_insn_tables.c`
- `src/lang_insn_tables.h`
- `tools/nasm_unimplemented.dat` (regenerated, expected unchanged)
- `src/lang_asm_reserved.h` (regenerated, expected unchanged)
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/comparison/nasm-gap-analysis-2026-11.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-390-p28-m1-sysretq-64bit-context.md`
- `.ai/sessions/SESSION-20261217-13.md`
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No C changes under `src/` other than the two generated table files.
- No new diagnostic codes; no CLI option changes; no object-format changes.
- No edits to `docs/zh-Hans/` (build-time mirror).
- No `sysexitq`/`sysret` byte changes or unrelated 64-bit rows beyond the audit list.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- `tests/unit/test_lang_asm.c`: `asm_ok("bits 64\nsysretq\n", {48 0F 07})`,
  `asm_fail("bits 32\nsysretq\n")`, `asm_fail("bits 16\nsysretq\n")`,
  `asm_ok("xrstor64 [rax]\n", {48 0F AE 28})`.
- `tests/unit/test_lang_disasm.c`: `{64, "0F 07", "sysret"}`, `{64, "48 0F 07", "sysretq"}`,
  `{64, "48 0F AE 28", "xrstor64 [rax]"}`.
- Red phase expected: `AS121 unsupported instruction 'sysretq'` and the disassembler `db 0x48…`.
- No CTest registration change (`tests/test-cases.cmake` untouched); CTest count stays 309.

## Acceptance

- [x] `bits 64` `sysretq` → `48 0F 07`; `bits 16`/`bits 32` rejected (`AS203`)
- [x] `xrstor64 [rax]` → `48 0F AE 28`; disassembler round-trips both new rows
- [x] `check_insn_tables.py`, `nasm_diff.py`, `iced_check.py` pass
- [x] Debug and Release `ctest -E "^web_demo_smoke$"` green (308/308 each)
- [x] Document gates green; `git status` shows only whitelisted files
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- `tools/insns.dat`: added `sysretq void FIXED.m64.480F07 x86-64` after `sysret`; the old "not
  registered" comment block now records the TC-046 → PLAN-P28 supersession and the NASM
  `label-orphan` observation.
- `src/lang_insn_tables.{c,h}`: regenerated (1874 mnemonics / 4244 forms). `tools/nasm_unimplemented.dat`
  and `src/lang_asm_reserved.h`: regenerated header counts 1873 → 1874, missing set unchanged (459).
- `tests/unit/test_lang_asm.c`: red-then-green `sysretq` (`48 0F 07`), `bits 32`/`bits 16`
  rejection (`only available in 64-bit mode`), and `xrstor64 [rax]` (`48 0F AE 28`); the stale
  "deliberately unregistered" comment replaced. Measured checks: 14899 → **14907**.
- `tests/unit/test_lang_disasm.c`: `0F 07` → `sysret`, `48 0F 07` → `sysretq`,
  `48 0F AE 28` → `xrstor64 [rax]` round-trip rows. Measured checks: 11175 → **11193**.
- Audit outcome: `fxsave64`, `fxrstor64`, `xsave64`, `xrstor64`, `xsaveopt64`, `xsavec64`,
  `xsaves64`, `xrstors64` were all already registered; only `xrstor64` had no test.
- Docs: `syntax-v0.1.md` 1.109 → 1.110; `design-insn-tables.md` 0.132 → 0.133;
  `comparison/nasm-gap-analysis-2026-11.md` 2.0 → 2.1; `plan/roadmap.md` 0.185 → 0.186;
  `development-status.md` 2.272 → 2.273; `development-log.md` 0.461 → 0.462.
- Verification: `check_insn_tables.py` OK (18 rejected / 12 accepted fixture rows, tables current);
  `nasm_diff.py` (306 cases: 279 same / 1 byte-class / 10 tatum_err / 16 both_err / 0 mismatch);
  `iced_check.py` (276 checked / 0 mismatch); CLI probe `48 0F 07` and `AS203` under `bits 32`;
  Debug and Release `ctest -E "^web_demo_smoke$"` **308/308** each (macho64_e2e and elf32_e2e
  SKIP 77 on Windows). No CTest registration change (309 registered).

## Deviations

1. **Archived NASM gap report updated.** `docs/comparison/nasm-gap-analysis-2026-11.md` is not in the
   plan's doc list, but its `sysretq` row stated the now-superseded SDM-only naming policy. The row
   was corrected and the document bumped 2.0 → 2.1 (`status: Archived` kept).
2. **No `nasm_syntax_matrix.py` row.** NASM 3.02 cannot encode `sysretq` (orphan label, 0 bytes), so
   the case would need a `diff:` label whose classification depends on how the script treats a
   zero-byte NASM success. The byte criterion is the SDM + iced-x86, and TC-378 set the precedent of
   not adding an `iretq` matrix row.
3. **`--syntax=nasm` leniency.** The shared table makes `--syntax=nasm` accept `sysretq`, which its
   baseline does not; recorded in `syntax-v0.1.md` §9 as a deliberate divergence (bytes `48 0F 07`).

## Follow-up (deferred by user decision, 2026-12-17)

- **Decision B2**: `sysretq` is a **temporary exception**; the intended permanent fix is the `o64`
  standalone prefix (sibling of `o16`/`o32`, TC-228 / ADR-0168), so `bits 64` + `o64` + `sysret`
  emits `48 0F 07` under the SDM-only naming rule.
- **Why deferred**: P28's handoff protocol reserves `docs/adr/0245-*.md` for P28-M2. Drafting the
  `o64` ADR now would consume 0245 and force M2–M5 to renumber; the plan's prose reference would
  become misleading (no automated check fails, but humans would follow the wrong number). Record it
  now, implement after P28.
- **Evidence to reuse**: NASM inline `o64 sysret` → `48 0F 07`; NASM standalone `o64` panics
  (`instruction length changed during code generation`); tatum standalone `o16` + `sysret` already
  emits `66 0F 07`; `{vex}`/`{evex}`/`{rex2}` cannot inject REX.W (`AS259`/`AS266`/`AS267`);
  `rex.w`/`{rex}`/`o64` are unsupported today (`AS025`/`AS165`/`AS121`).
- **Numbering**: 0245 stays reserved for P28-M2; the `o64` ADR takes a later number when drafted.

## Documents to Sync

- [x] `docs/syntax-v0.1.md` §9 (naming-convention supersession, `--syntax=nasm` leniency)
- [x] `docs/design-insn-tables.md` (stale coverage-probe sentence)
- [x] `docs/comparison/nasm-gap-analysis-2026-11.md` (stale `sysretq` row)
- [x] `docs/plan/roadmap.md` §1/§17 P28-M1 status
- [x] `docs/development-status.md` + `docs/development-log.md`
- [x] `.ai/sessions/SESSION-20261217-13.md` + generated indexes
- [x] `.ai/handoff-practices.md` §3 (`FIXED.m64` row pattern + naming-supersession carriers)
