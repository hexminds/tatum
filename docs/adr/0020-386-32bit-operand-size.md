---
title: "80386 instruction-set completion (stage one: 32-bit operand size)"
adr_id: ADR-0020
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0020 80386 instruction-set completion (stage one: 32-bit operand size)

- **Status**: Accepted (approved by the user 2026-11-18; TC-020 landed this ADR, with the implementation deviations listed in §7)
- **Date**: 2026-11-18
- **Impact**: `tools/insns.dat` (the r32 rows of `push`/`pop`/`jmp`/`call`, the two `moffs32` rows of `mov`), `tools/gen_insn_tables.py` (the `N64` flag, the `moffs32` type word, `MOFFS.o32`), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (the 32-bit gate, the `0x66` predicate, the `in`/`out` accumulator, the `xchg` short form, `emit_moffs_form`), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md` §5
- **Related**: ADR-0012 (8086 completeness, whose §4 lists `bits 32` as uncovered), ADR-0010 (`o16`/`o32` on `FIXED`), ADR-0011 (`0F` wide forms and `allow_wide`), ADR-0018 (operand-width semantics of `8C`/`8E`, the same "32-bit forms" gap)

## 1. Context and problem

The user asked to "complete all 80386 instructions". As an implementation task that is not one change but five mutually independent projects whose sizes differ by an order of magnitude. This section pins the boundary down first and then decides only the first stage.

### 1.1 The five stages of "all 80386 instructions"

| Stage | Contents | Current state | Size |
| --- | --- | --- | --- |
| **S1 32-bit operand size** | `0x66` in `bits 16` for 32-bit operands and 32-bit immediates (`mov eax, ebx` = `66 89 D8`) | every form errors out | medium |
| **S2 386 additions** | `shld`/`shrd`, `pushad`/`popad`/`pushfd`/`popfd`, `lfs`/`lgs`/`lss`, `insd`/`outsd`, the 32-bit forms of `smsw`/`lmsw` | all but `smsw` report `unsupported instruction` | small–medium |
| **S3 control/debug/test registers** | `mov r32, cr0`/`mov cr0, r32`/`dr`/`tr` | errors out (and depends on S1) | medium |
| **S4 32-bit address size** | the `0x67` prefix plus `[eax]`, `[eax+ebx*4+disp]` (SIB) | `address register must be bx, bp, si or di` | **large** |
| **S5 `bits 32` mode** | default operand/address size 32, `0x66` semantics inverted | `32-bit output is not implemented yet` | **large** |

S5 is G4 on the roadmap; S4 is a prerequisite for G4 (`bits 32` is meaningless without 32-bit addressing). S1 is a prerequisite for S3 (the registers in `mov eax, cr0` are r32). S2 is independent of S1, but the forms that make the 386 worthwhile - `shld eax, ebx, 4`, `lfs eax, [bx]` - all need S1.

### 1.2 Measured today (`temp/build-v2`, 2026-11-18, `bits 16` + `cpu 386`)

| Source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `mov eax, ebx` | `32-bit operand is not available in 16-bit mode` | `66 89 D8` |
| `add eax, 1` | same | `66 83 C0 01` |
| `mov eax, 0x12345678` | same | `66 B8 78 56 34 12` |
| `mov eax, [bx]` | same | `66 8B 07` |
| `inc eax` | same | `66 40` |
| `push eax` / `pop eax` | `operand 1 of 'push' must be a 16-bit general register` | `66 50` / `66 58` |
| `jmp eax` / `call eax` | `operand 1 of 'jmp' must be an immediate operand` | `66 FF E0` / `66 FF D0` |
| `mov dword [bx], 5` | `32-bit operand is not available…` | `66 C7 07 05 00 00 00` |
| `in eax, dx` / `out dx, eax` | `32-bit accumulator is not available in 16-bit mode` | `66 ED` / `66 EF` |
| `mov eax, [0x1234]` | same (falls outside `moffs`) | `66 A1 34 12` |
| `movsd` / `lodsd` / `rep movsd` | `66 A5` / `66 AD` / `66 F3 A5` ✅ | same |
| `cwde` / `cdq` | `66 98` / `66 99` ✅ | same |
| `mov eax, [eax]` (32-bit **address**) | `address register must be bx, bp, si or di` | `67 8B 00` |

### 1.3 Why S1 first

- It is the **shared foundation** of everything "32-bit": S3's `mov eax, cr0`, S2's `shld eax, ebx, 4` and S4's `[eax]` all need it in place first.
- Most of its machinery is **already there**: the `gprW`/`gprmW` type words, the `iz`/`io` immediates and `emit_modrm`'s 16-bit addressing make no 16/32 distinction; `FIXED.o32` (`cwde`/`cdq`), `enc_string` (`movsd`) and `allow_wide` (`smsw`) already each emit `66` for 32 bits. What is missing is one **unified predicate** and one **deliberate gate**.
- Risk is bounded: the change lands on the "width → prefix" predicate and never touches ModRM computation.

## 2. Decision

### D1 A mode's default width has exactly one source

Introduce one predicate function (an internal helper, not in a public header):

```
/* does this width need 0x66 in this mode? */
static bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) { return false; }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}
```

Width 1 (8-bit operands) and width 8 (expressed by REX.W) never emit `0x66`; they short-circuit without consulting `bits`.
- `bits 16`: default 16, only width 4 emits `66` (width 8 is unavailable and stopped by the guards).
- `bits 64`: default 32, width 2 emits `66`; width 8 goes through REX.W and emits no `66`.
- `bits 32`: default 32, width 2 emits `66` - this round does not support `bits 32`, but written as above this spot **needs no further change** when S5 lands.

`f->no66` (descriptor-table instructions: "width 2 emits no `66` either") applies separately after the predicate and keeps its meaning (ADR-0018 already froze the values on the `8C`/`8E` rows).

### D2 Remove `emit_gpr_form`'s 32-bit gate and add gating to the hand-written paths

```c
    if (a->bits == 16 && (width == 4 || width == 8)) { ... }
```
becomes a check on width 8 only (`64-bit operand is not available in 16-bit mode`, the same wording as the existing `smsw`/`str` message). Width 4 is left to D1's prefix predicate, plus a 386 gate (the predicate kept in one place):

```c
static bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}
```

**The hand-written paths each need their own check** (added during implementation): `in`/`out` (`enc_in_out`) and the descriptor-table instructions (`enc_desc_rm`: `sldt`/`str`/`smsw`) do not pass through the data tables' feature gating, so once the hard error is deleted `0x66` would be emitted silently on an 8086/286. All three share the predicate above and the message `32-bit operand of '<mn>' requires 80386 or later`.

### D3 The r32 forms of `push`/`pop`/`jmp`/`call` need a "non-64-bit mode" flag

These four mnemonics are currently "one 16-bit row plus one 64-bit row", and the **32-bit form is not encodable in 64-bit mode** (`push eax` does not exist there, `50` is `push rax`), so they cannot become `gprW` directly.

`FIXED` already has `n64` ("encodable only outside 64-bit mode", TC-014/ADR-0012). Give the `GPR` forms a flag of the same name, `.N64`, with identical semantics and predicate, reusing the same guard at emission (next to `only64`). New data rows:

```
push        gpr32             GPR.N64.NONE:50/o         i386
pop         gpr32             GPR.N64.NONE:58/o         i386
jmp         gpr32             GPR.N64.NONE:FF/4         i386
call        gpr32             GPR.N64.NONE:FF/2         i386
```

Row order: the r32 rows of `push`/`pop` go after `gpr16` and before `gpr64` (equal widths are mutually exclusive, so order does not matter); the r32 rows of `jmp`/`call` must precede `rm64` (the existing comment already gives the reason `mfar`/`m16` must precede `rm64`: `rm64`'s `D64` would match a width-less memory operand first).

### D4 `moffs32`: the absolute-address form of the 32-bit accumulator

`mov eax, [0x1234]` = `66 A1 34 12`. Add the type word `moffs32` (the same matcher as `moffs8`/`moffs16`, present only to give the `gpr32` rows a symmetric operand type) and give the `MOFFS` encoding string an optional `o32` (reusing `FIXED`'s `o32` semantics: emit `0x66` first when `bits == 16`):

```
mov         gpr32,moffs32     MOFFS.o32.B16.A1          i386
mov         moffs32,gpr32     MOFFS.o32.B16.A3          i386
```

`B16` stays: the 16-bit absolute-address form of `moffs` does not hold in `bits 64` (existing policy).

### D5 The 32-bit accumulator of `in`/`out`

Delete the `bits 16 && w == 4` error in `enc_in_out` and switch `size_pfx` to D1's predicate (`66 ED`/`66 EF`). Port registers are still restricted to `dx` (unchanged).

### D6 The short form of `xchg`

`xchg eax, ebx` = `66 93`: the existing "`90 + r`" special path must gain `0x66` per D1.

**Corrected by measurement**: that path is not a width-agnostic special case but two data rows (`xchg gpr16,ax` / `xchg ax,gpr16`) with the width hard-wired in the type word, so D1's predicate supplies `0x66` on its own. The 32-bit form therefore needs two extra data rows (§7 deviation 3), after which `xchg eax, r8d` in `bits 64` also shrinks from `44 87 C0` to the shorter `41 90`.

### D7 32-bit **addressing** is explicitly unsupported

`[eax]`/`[eax+ebx*4]` keep reporting `address register must be bx, bp, si or di
in 16-bit mode`. Only S4 does `0x67` and SIB. This ADR does **not** touch `mem_analyze`
's 16-bit mod/rm computation (ADR-0017 already warns against touching it).

### D8 `bits 32` is explicitly unsupported

`bits 32` keeps reporting `32-bit output is not implemented yet; use bits 16 or
bits 64`, which S5 handles. Every change here takes effect in the two existing
modes; the `bits 32` error text is unchanged.

## 3. Out of scope

| Item | Reason |
| --- | --- |
| S2's 386 additions (`shld`/`shrd`/`pushad`/…) | its own card, no code overlap with S1 (except that `pushad` needs `o32`, which exists) |
| `mov cr`/`dr`/`tr` | needs a new operand class (control registers are not GPRs, they encode in ModRM.reg), S3 |
| 32-bit addressing (`67`/SIB) | S4, comparable in size to G1 |
| `bits 32` | S5 = roadmap G4 |
| `esc` (8087 escape) | NASM rejects the bare spelling too, lowest value |
| NASM's width-less bare-memory inference difference on `dword` | `mov [bx], eax` takes its width from the register, existing machinery, no new semantics |

## 4. Alternatives rejected

| Alternative | Why rejected |
| --- | --- |
| One card for S1–S5 | the five stages have prerequisite relations (S3 needs S1, S4 precedes S5), so they cannot be verified piecewise; `bits 32` rewrites the mode guards and mixed into the same commit as S1's predicate change it becomes impossible to assign blame |
| A new `B32` flag instead of reusing `n64` | `n64` is already the predicate "encodable only outside 64-bit mode" (`FIXED` uses it, TC-014 froze the semantics); two names for one predicate would put "`push fs` errors in 64-bit" and "`push eax` errors in 64-bit" on two code paths |
| Turn `push gpr16`/`gpr64` into `gprW` | `push eax` is **not encodable** in 64-bit mode and `gprW` would silently encode `push rax` (`50`) - a silent wrong encoding |
| Reject width 4 at the `match` stage | 32-bit operands are exactly what this round **supports**, so the rejection point must be at the "mode does not support it" semantics only (D2/D8) |
| Split into `B16`/`B64` rows to dodge width 4 | the generator's dedup only looks at "operand signature + immediate code", so two rows with the same signature are reported as duplicates (already recorded in ADR-0018) |

## 5. Verification plan

| Area | Criterion |
| --- | --- |
| Unit tests | at least 30 new cases: every Tatum error row in §1.2 becomes a positive case with bytes matched to NASM 3.02 one by one; the existing 16-bit assertions under `bits 16` change **not at all**; the existing `bits 64` assertions change **not at all** (the `0x66` predicate gives the same result for width == 2) |
| Negative cases | `push rax`/`mov rax, rbx` under `bits 16` still report the 64-bit unavailability; `push eax`/`jmp eax` under `bits 64` report "non-64-bit mode" (the new `N64` guard); `[eax]` still reports the address-register error |
| `nasm_diff_8086` | the existing 303 cases change not at all (the matrix HEADER pins `cpu 8086`, while 32-bit operands need `i386`, so they stay out of the matrix) → new cases must raise the CPU themselves, handled as with `enter`: **not added to CASES**, bytes pinned by unit tests plus a one-off NASM comparison |
| `iced_check_8086` | reuses `nasm_diff.CASES`, so nothing new; the 32-bit operand bytes are checked once with iced (decoding the 32-bit variant of `Code`) |
| `check_insn_tables.py` | type words 75 → **76** (`moffs32`), forms 2214 → **2218**; positive and negative cases required for `N64` and `MOFFS.o32` |
| ctest | 232 cases each in Debug and Release, all passing (the case count adds no ctest entries) |
| Docs | `syntax-v0.1.md` §9.6 gains a "32-bit operands (`0x66`)" subsection and §9.7 narrows the gap list; `design-insn-tables.md` §5 gains one implementation record; the `bits 32` entry in ADR-0012 §4 stays put (only S5 touches it) |

**Actual results** (2026-11-18): forms 2214 → **2237** (planned 2218; the extra 19 rows come from completing the accumulator short forms as well, see §7 deviations 1–3), mnemonics 1043 (unchanged), type words 75 → **76** (the planned `moffs32` plus `eax`); unit tests 7312 → **7430**; the 303 `nasm_diff_8086` cases and the 276 `iced_check_8086` cases change **not at all**; ctest 232/232 (Debug and Release both fully passing).

## 6. Landing order

1. `src/lang_asm.c`: D1 predicate + D2 gate + D5 `in`/`out` + D6 `xchg`;
2. `tools/gen_insn_tables.py`: the `N64` flag, the `moffs32` type word, `MOFFS.o32`;
3. `tools/insns.dat`: the four D3 rows + the two D4 rows;
4. regenerate `src/lang_insn_tables.h` and sync the `check_insn_tables.py` counts;
5. unit tests: the positive cases of the whole §1.2 table + the three kinds of negative case;
6. docs sync (syntax / design / status / log / ADR index);
7. four-way verification (`test_lang_asm` / `nasm_diff` / `iced_check` / ctest), then commit.

## 7. Implementation deviations and additions (2026-11-18, TC-020)

| # | Item | Plan | Actual | Reason |
| --- | --- | --- | --- | --- |
| 1 | `$arith eax,imm` | not listed | one new row (8 expansions) | `add eax, 0x12345678` gave `66 81 C0 …` before the fix, NASM `66 05 …` |
| 2 | `$incdec gpr32` | not listed | one new row (2 expansions) | `inc eax` gave `66 FF C0` before the fix, NASM `66 40` |
| 3 | short form of `xchg` | D6 assumed "the existing special path just needs `0x66`" | two data rows had to be added | "`90 + r`" is two data rows, not a special path, and the width is hard-wired in the type word |
| 4 | type word `eax` | not listed | added (`K_FIXREG`, `reg_w = 4`) | the three short forms above are written as the fixed-register forms `gpr32,eax` / `eax,imm` |
| 5 | reverse `far` check | not listed | added `OPF_FAR_OK` (2048) plus a single check at the `emit_insn_form` entry | after the `m32` rows, `jmp far dword [bx]` silently became the near jump `66 FF 27` - an existing gap exposed |
| 6 | stage at which `N64` is decided | D3 said "reuse the same guard at emission" | the match stage additionally excludes GPR `n64` (`f->kind == 4`) | otherwise `jmp m32` picks up the `bits 64` `jmp [rax]` first |
| 7 | `report_match_error` wording | not listed | `bd->reg_w` → `bd->reg_w * 8` | existing bug: `reg_w` is counted in bytes, so the message printed "2-bit general register" |
| 8 | where the 32-bit gate lives | D2 only said "change that one line in `emit_insn_form`" | the predicate became `width_needs_i386()`, **shared by three sites** (`emit_gpr_form`/`enc_in_out`/`enc_desc_rm`) | after deleting `enc_in_out`'s hard error, `cpu 80286` + `in eax, dx` silently encoded `66 ED` (measured); the descriptor-table instructions likewise bypass the data tables' feature gating |

**Rolled back**: `push imm32` (`GPR.B16.NONE:68/n+id`). With it, `push 0xFFFF` changed from `6A FF` to `68 FF FF`, and `push 0x10000` instead started to error (NASM gives `6A FF` / `6A 00` respectively) - the shared-width `gw` inference picked the wide immediate. **Already rolled back**, to be revisited once "immediate width selection" is solved.

**Existing defects noticed but not fixed** (unrelated to 32-bit operands):
- `rep` prefix order: `rep movsd` in `bits 16` yields `F3 66 A5` while NASM gives `66 F3 A5`; likewise `rep movsw` in `bits 64`.
- The segment prefix word on `es mov eax, [bx]`: rejected in `bits 16` but accepted in `bits 64`, an inconsistent behaviour.

**This ADR covers only S1 of §1.1**. S2 (386 additions), S3 (control/debug/test registers), S4 (32-bit addressing) and S5 (`bits 32`) each need their own ADR.
