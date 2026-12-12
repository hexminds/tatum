---
title: The `fs`/`gs` segment registers and "register-level CPU tiers"
adr_id: ADR-0017
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0017 The `fs`/`gs` segment registers and "register-level CPU tiers"

- **Status**: Accepted (approved by the user on 2026-11-18; implemented the same day under card TC-017)
- **Date**: 2026-11-18
- **Scope**: `tools/regs.dat` (new `cpu` column), `tools/gen_cpu_tables.py`, `src/lang_cpu_tables.h` (generated), `src/lang_asm.c` (`prefix_kind` / `prefix_byte` / `emit_seg_prefix` / the `enc_insn_db` entry), `tools/insns.dat` (four `push`/`pop` rows), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.1 and §9.7, `.ai/bug-log.md` (BUG-014 / BUG-018 leftovers)
- **Related**: ADR-0014 (`n64`, the bulk of BUG-014), ADR-0015 (label-name rejection set), ADR-0010 (the `i80186` capability tier), ADR-0012 D2 (map-level gating), INV-01 / INV-06

## 1. Context and problem

`tools/regs.dat` registers only `es`/`cs`/`ss`/`ds` (encodings 0–3, the `s` flag). `fs`/`gs` (introduced by the 80386, encodings 4/5) are entirely missing. Measured (2026-11-18, `bits 16` + `cpu 386`):

| Source | Current behaviour |
| --- | --- |
| `mov ax, fs` | `undefined symbol 'fs'` |
| `push fs` / `push gs` | `undefined symbol 'fs'` |
| `pop gs` | `undefined symbol 'gs'` → taken as `pop`'s general-register operand |
| `mov ax, fs:[bx]` | `expected expression` |
| `fs movsb` | `unsupported instruction 'fs'` |

This is heavier than "the 8086 is missing one instruction", with two real consequences:

1. **In `bits 64`, fs/gs are the only segment registers left**. `push fs`/`pop fs` (`0F A0`/`0F A1`) are the only legal segment-register pushes in 64-bit mode, and both TLS (`fs:[0]`) and `swapgs` contexts depend on them. After BUG-014 was fixed, the 64-bit side reaches the state "`push es` errors, `push fs` reports `undefined symbol`" — both doors closed.
2. **16-bit real mode also uses `fs:`** to reach extended memory (the DOS protected-mode interface, HMA access). In `.COM` and boot-sector code, `fs` is as common as `es`.

There is also a structural problem: **segment registers have no way to express "from which CPU generation it is available"**. The `s` flag in `regs.dat` says "this is a segment register", not "this only exists from the 386". And `mov r16/m16, sreg` (`8C /s`) is **one data row covering every segment register**, while a row-level `feature` is a whole-row attribute — tagging `i386` would ban `mov ax, es` along with it.

## 2. Decision

**D1 (`regs.dat` gains an optional `cpu` column, data-driven)**: the format becomes

```
name  width  code  [flags]  [cpu]
fs 2 4 s i386
gs 2 5 s i386
```

The fifth column names an isa key from `cpus.dat` (`i386` here), converted by `tools/gen_cpu_tables.py` into the `RegDef.cpu` field (a `CpuFeat`, defaulting to `0` = no requirement). `gen_cpu_tables.py` already parses both `cpus.dat` and `regs.dat`, so the isa key → `CPU_FEAT_*` mapping happens at generation time and the C side needs no name lookup.

Choosing a data column over hard-coding `code >= 4`: `code` is a number in the **encoding domain**, not an expression of "introduction generation". When something beyond `fs`/`gs` is added later (for example the special `mov ss, ax` constraint in 32-bit mode), a data column still works and a hard-coded test does not.

**D2 (register-level gating sits before matching, with one shared message)**: the `enc_insn_db` entry walks the operands, and on `op->kind == OP_REG && op->reg->cpu &&
!cpu_has(a, op->reg->cpu)` reports

```
register '%s' requires 80386 or later
```

and returns false. Only `fs`/`gs` carry a `cpu` today, so only they trigger. `cpu 286` + `mov ax, fs` and `cpu 8086` + `push fs` report the same sentence — closer to the source's intent than "0F instructions do not exist on the 8086" (`fs` itself is a 386 register).

The same check must run through one helper at three sites:
- after `prefix_kind()` matches a segment prefix (the `fs movsb` / `fs:` prefix-writing path);
- the segment-register binding of `seg:` in operand parsing (`mov ax, fs:[bx]`);
- the `enc_insn_db` entry (register operands).

**D3 (`prefix_kind`'s `default → PFX_DS` becomes exhaustive)**: the current implementation maps via the `sreg` flag plus `switch (code)`, and the `default` branch treats any encoding other than 0/1/2 as `DS` — adding `fs`/`gs` would **silently become `3E` (DS)**. Change to explicit `case 4 → PFX_FS`, `case 5 → PFX_GS`, and let unknown encodings `return false` (`reg_lookup` already guarantees only 0–5 are possible, but keep the defence).

**D4 (the segment prefix byte becomes an explicit table)**: `emit_seg_prefix` currently computes the prefix as `0x26 + (code & 3) * 8`, which for 4/5 yields `26`/`2E` (colliding with `ES`/`CS`). Replace it with the explicit table `{0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65}` indexed by `code`; add `PFX_FS → 0x64` and `PFX_GS → 0x65` to the exhaustive switch in `prefix_byte()`. Both must change together: the former handles `seg:` operands, the latter handles prefix-word spellings.

**D5 (four data rows)**:

```
push  fs  FIXED.0FA0  i386
pop   fs  FIXED.0FA1  i386
push  gs  FIXED.0FA8  i386
pop   gs  FIXED.0FA9  i386
```

They are tagged `i386` so that `cpu 286` reports `requires 80386` (`FIXED` rows have no `map` field, so map-level gating cannot catch the 286). Under `bits 64` these four are legal (only fs/gs remain in 64-bit mode), so `n64` is **not** added.

**D6 (the label-name rejection set grows automatically, a breaking change)**: once `fs`/`gs` enter `reg_lookup`, using `fs:`/`gs:` as a top-level label name is rejected by ADR-0015's check (`label name 'fs' is a register`). D5 of ADR-0015 §2 already foresaw this knock-on effect, and the BUG-018 follow-up note recorded that "registering them in future will fall into the rejection set automatically". Repository self-audit (2026-11-18): `tests/**/*.tasm`, `temp/bios8086` and `tests/compare_nasm` contain **no** `fs:`/`gs:` label definitions, so existing Goldens and the cross-check matrix are unaffected. `.fs:` / `.gs:` local labels are unaffected (ADR-0015 judges top-level bare names only).

## 3. Rejected alternatives

| Alternative | Verdict | Reason |
| --- | --- | --- |
| (A) Hard-code `code >= 4` to mean "from the 386" | Rejected | The encoding domain is not a generation; and it breaks as soon as `sign-extend` or encoding reuse appears (reuse beyond `fs`/`gs`) |
| (B) Tag the `8C /s` and `8E /r` rows with an `i386` feature | Rejected | A whole-row attribute would ban `mov ax, es` along with it; the same trap ADR-0012 D2 already fell into |
| (C) No gating: keep assembling `mov ax, fs` under `cpu 8086` | Rejected | G6 has just tightened the 8086 mnemonic-level boundary, and leaving one hole in reverse would invalidate "`cpu 8086` produces correct code" |
| (D) Allow fs/gs only in `bits 64` and keep rejecting them in 16/32-bit | Rejected | `fs:` in 16-bit real mode is a real usage; `fs` and `es` stand on equal footing in 16-bit mode |
| (E) Add `fs` but not `gs` | Rejected | They are the same generation and encoding domain; splitting them only makes the `gs:` error harder to explain |
| (F) Keep computing the segment prefix as `0x26 + (code & 3) * 8` | Rejected | `code 4` would compute `0x26` (ES), silently changing semantics — exactly the class of defect BUG-018 was |

## 4. Impact and compatibility

- **`bits 64`**: `push fs`/`pop fs`/`push gs`/`pop gs` go from errors to `0F A0`/`0F A1`/`0F A8`/`0F A9`; `fs:`/`gs:` operands and prefix words become usable. Existing bytes are unchanged (these spellings always failed before, so they produced no bytes).
- **`bits 16`/`bits 32`**: allowed at `cpu 386` and above; `cpu 8086`/`286` reports `register 'fs' requires 80386 or later`.
- **`bits 16` + default cpu (x86-64)**: allowed (the default cpu includes i386).
- **Language-visible behaviour (breaking)**: `fs:`/`gs:` as top-level label names go from "usable" to an error (D6). No instances in the repository, but it is a behaviour change for external source and must be written into `syntax-v0.1.md` §9.1 and §9.7.
- **Data layer**: `regs.dat` +2 rows (plus 1 new column), `insns.dat` +4 rows; `lang_cpu_tables.h` and `lang_insn_tables.h` are regenerated (mnemonic count unchanged at 1042, form count 2209 → 2213).
- **Diagnostics**: one new message class, `register '%s' requires 80386 or later`.

## 5. Verification criteria

1. **Registers and board level**: under `bits 16` + `cpu 386`, `mov ax, fs` = `8C E0`, `mov fs, ax` = `8E E0`, `mov ax, gs` = `8C E8`, `mov gs, ax` = `8E E8`; `mov word [bx], fs` = `8C 1F`.
2. **Pushes**: `bits 16` + `cpu 386`: `push fs` = `0F A0`, `pop fs` = `0F A1`, `push gs` = `0F A8`, `pop gs` = `0F A9`; `bits 64` gives the same bytes.
3. **Segment prefixes**: `bits 16` + `cpu 386`: `mov ax, fs:[bx]` = `64 8B 07`, `mov ax, gs:[bx]` = `65 8B 07`; `fs movsb` = `64 A4`, `gs movsb` = `65 A4` (byte-for-byte against NASM 3.02).
4. **Gating**: under `cpu 8086`/`cpu 286` all the spellings above report `register 'fs' requires 80386 or later`; `cpu 386` allows them.
5. **Label names**: `fs: nop` / `gs: nop` report `label name 'fs' is a register`; `base: nop` + `.fs: nop` + `jmp .fs` = `90 90 EB FD` (local exemption unchanged).
6. **Regression**: existing `bits 64` Goldens unchanged; `nasm_diff_8086` (299 cases) and `iced_check_8086` (276 cases) gain no mismatches; the full ctest passes in Debug/Release.

## 6. Implementation order

1. `tools/regs.dat` and `tools/gen_cpu_tables.py` (the `cpu` column and `RegDef.cpu`), regenerating `lang_cpu_tables.h`.
2. `lang_asm.c`: exhaustive `prefix_kind` plus `PFX_FS`/`PFX_GS`, two `prefix_byte` cases, the explicit table in `emit_seg_prefix`, and the register-level check at the `enc_insn_db` entry.
3. `tools/insns.dat`: the four `FIXED.0FA0/…` rows with `i386`, regenerating `lang_insn_tables.h`.
4. Unit tests (five groups: registers / pushes / prefixes / gating / label names); byte-for-byte NASM cross-check.
5. Documents: `syntax-v0.1.md` §9.1 (add `fs`/`gs` to the label rejection set) and §9.7 (the full segment-register set and cpu tiers), the leftover entries in BUG-014 and BUG-018, and a `+0.1` pass over the controlled documents.
