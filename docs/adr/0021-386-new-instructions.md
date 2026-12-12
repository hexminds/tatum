---
title: "80386 instruction-set completion (stage two: 386 additions)"
adr_id: ADR-0021
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0021 80386 instruction-set completion (stage two: 386 additions)

- **Status**: Accepted (approved by the user's "continue" directive 2026-11-18; TC-021 landed this ADR, with the implementation deviations listed in §7)
- **Date**: 2026-11-18
- **Impact**: `tools/insns.dat` (`shld`/`shrd`, `lfs`/`lgs`/`lss`, `pushad`/`popad`/`pushfd`/`popfd`/`pushfw`/`popfw`/`insd`/`outsd`, corrections to the four `pusha`/`popa`/`pushf`/`popf` rows), `tools/gen_insn_tables.py` (combined mode prefixes on `FIXED`), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (the trailing `cl` operand of `emit_gpr_form`), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/development-{status,log}.md`
- **Prerequisite**: ADR-0020 (S1, 32-bit operands) is Accepted and landed

## 1. Context and problem

ADR-0020 §1.1 split "all 80386 instructions" into five stages and S1 is done. This stage is **S2: the 386 additions**, the mnemonics that the 8086/80186/286 lack entirely and the 386 introduced. They have nothing to do with the prefix machinery; what is missing is purely data rows plus two small mechanism gaps.

### 1.1 Measured today (`temp/build-v2`, 2026-11-18, `bits 16` + `cpu 386`)

| Source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `shld ax, bx, 4` | `unsupported instruction 'shld'` | `0F A4 D8 04` |
| `shld ax, bx, cl` | same | `0F A5 D8` |
| `shld eax, ebx, 4` | same | `66 0F A4 D8 04` |
| `shld eax, ebx, cl` | same | `66 0F A5 D8` |
| `shld word [bx], ax, 4` | same | `0F A4 07 04` |
| `shld dword [bx], eax, cl` | same | `66 0F A5 07` |
| `shrd ax, bx, 4` / `shrd eax, ebx, cl` | same | `0F AC D8 04` / `66 0F AD D8` |
| `pushad` / `popad` | same | `66 60` / `66 61` |
| `pushfd` / `popfd` | same | `66 9C` / `66 9D` |
| `lfs ax, [bx]` / `lfs eax, [bx]` | same | `0F B4 07` / `66 0F B4 07` |
| `lgs ax, [bx]` / `lgs eax, [bx]` | same | `0F B5 07` / `66 0F B5 07` |
| `lss ax, [bx]` / `lss eax, [bx]` | same | `0F B2 07` / `66 0F B2 07` |
| `insd` / `outsd` | same | `66 6D` / `66 6F` |
| `smsw eax` / `lmsw ax` | `66 0F 01 E0` / `0F 01 F0` ✅ | same |
| `pusha` / `pushf` (`bits 16`) | `60` / `9C` ✅ | same |

### 1.2 Two existing defects found along the way (same rows, must be fixed together)

Changing `pushad`/`pushfd` means touching the four `FIXED.o16`/`FIXED.o32` rows, which turned out to be wrong under `bits 64` already:

| `bits 64` source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `pusha` / `popa` | `66 60` / `66 61` | `error: instruction not supported in 64-bit mode` |
| `pushf` / `popf` | `66 9C` / `66 9D` | `9C` / `9D` |
| `pushfw` / `popfw` | `unsupported instruction` | `66 9C` / `66 9D` |

- `pusha`/`popa` do not exist in 64-bit mode at all, yet Tatum emits `66 60` (a wrong encoding).
- `pushf`/`popf` push the 64-bit RFLAGS in 64-bit mode (`9C`), but Tatum treats them as the 16-bit form and emits `66` - **a systematic misreading of `FIXED.o16` under `bits 64`**: `o16` means "this form's operand width is 16", whereas `pushf`'s width is really the **mode default width** (16 in 16-bit mode, 32 in 32-bit mode, 64 in 64-bit mode). `cbw`/`cwd` (`98`/`99`) are affected too, but their `66 98`/`66 99` under `bits 64` **happens to match NASM** (NASM defines `cbw` as "16-bit accumulator" rather than the mode default), so only `pushf`/`popf` are wrong.

### 1.3 Why this stage deserves its own card

- Small and directly valuable: `shld`/`shrd` and `lfs`/`lgs`/`lss` are the 386-specific instructions 16-bit protected-mode code uses most, and `pushad`/`popad` are the standard interrupt/procedure prologue.
- Only two mechanism gaps exist, and both concern a form's expressiveness rather than encoding arithmetic: ①`FIXED` cannot express "a 32-bit operand that also belongs only to non-64-bit modes"; ②the `/s` form cannot put `cl` at the end (`shld`'s `0F A5` is "rm ← rm shifted left by reg bits, count in cl", with the register source in the middle and `cl` at the end).

## 2. Decision

### D1 `shld`/`shrd` use the existing `/s` form plus one trailing-`cl` rule

Data rows (same shape as `bt`/`bts`, where `/s` means "rm = the first operand, reg = the last non-immediate operand"):

```
shld        gprmW,gprW,cl     GPR.0F:A5/s          i386
shld        gprmW,gprW,imm    GPR.0F:A4/s+ib       i386
shrd        gprmW,gprW,cl     GPR.0F:AD/s          i386
shrd        gprmW,gprW,imm    GPR.0F:AC/s+ib       i386
```

The generator already computed `last` correctly (the `/s` check in `gen_insn_tables.py` already has `while last >= 0 and ops[last] in ("imm", "cl")`), but **the emitter did not**: `emit_gpr_form` only skips `f->imm`, so `cl` was taken as the reg field's `cl->code` (=1) and produced a wrong ModRM. The fix is the same line in `emit_gpr_form`:

```c
    if (last >= 0 && f->ops[last] == INSN_OP_CL) { last--; }
```

**Why fix the emitter instead of inventing a new form for `shld`**: the semantics of `cl` - "not part of ModRM, merely a register source" - are exactly those of the shift instructions' `D2/D3` (which hard-wire the reg field via `/N` and thereby hide the gap). Once filled, `/s` + `cl` is a general capability, and `rcl`/`rcr` will need no further work should they ever move to `/s`.

`gprmW`/`gprW` covers all three widths automatically: `shld rax, rbx, 4` = `48 0F A4 D8 04` (REX.W comes from `build_rex`) and `0x66` from `want_size_prefix` (ADR-0020 D1).

### D2 `FIXED` supports combined mode prefixes (`o32.n64`)

`pushad`/`popad`/`pushfd`/`popfd` need both "32-bit operand" (`0x66` in `bits 16`) and "not encodable in 64-bit mode", while the prefix group of `ENC_FIXED_RE` allows **one** prefix only. Make it "zero or more":

```python
r"^FIXED\.((?:(?:o16|o32|m64|n64)\.)*)((?:[0-9A-Fa-f]{2}){1,4})"
r"(?:\.(rep|repc))?$"
```

Parsing becomes a set lookup (`pfx = m.group(1).split(".")`). `o16`/`o32`/`m64`/`n64` are mutually orthogonal, so the combined semantics need no new definition: `o32` governs `0x66`, `n64` governs the mode rejection, and the decisions stay in their two existing spots (`o32` in `emit_fixed_form`, `n64` at the `emit_insn_form` entry, see TC-014).

**Rejected alternative**: give `FIXED` an `m32` prefix ("32-bit mode only") to choose instead of `n64` - it does not work, because `bits 16` must be able to encode `pushad` too.

### D3 `pushf`/`popf` become mode-default width; `pushfw`/`popfw` are added

`pushf`/`popf` drop `o16` (`FIXED.9C`/`FIXED.9D`) and mean "push the flags at this mode's default width": `bits 16` → `9C`, `bits 32` → `9C`, `bits 64` → `9C`. The 16-bit form originally intended moves to the new `pushfw`/`popfw` (`FIXED.o16.9C`), and the 32-bit form to `pushfd`/`popfd` (`FIXED.o32.n64.9C`). The three line up with NASM one by one across `bits 16`/`bits 32`/`bits 64` (`pushfw` in 64-bit mode = `66 9C`, which NASM accepts too).

`pusha`/`popa` gain `n64` (`FIXED.o16.n64.60`/`.61`): `60` in 16-bit mode, `66 60` in 32-bit mode, rejected in 64-bit mode. Likewise `pushad`/`popad` (`FIXED.o32.n64.60`/`.61`).

**Cost**: `pushf`'s bytes under `bits 64` change from `66 9C` to `9C` - this is **a bug fix**, not a compatibility break; no old assertion is affected (there is no `bits 64` `pushf` assertion in `test_lang_asm`, verified).

### D4 `lfs`/`lgs`/`lss`: one row per width, mode-unrestricted

```
lfs         gpr16,mfarld      GPR.0F:B4/r              i386
lfs         gpr32,mfarld      GPR.0F:B4/r              i386
lgs         gpr16,mfarld      GPR.0F:B5/r              i386
lgs         gpr32,mfarld      GPR.0F:B5/r              i386
lss         gpr16,mfarld      GPR.0F:B2/r              i386
lss         gpr32,mfarld      GPR.0F:B2/r              i386
```

- Reuses the `mfarld` operand type that `les`/`lds` already use (`far` may be omitted; writing it counts as a redundant qualifier, `F_FAR_OK` per ADR-0020 §7).
- **No `B16`**: `0F B4/B5/B2` are valid instructions in 64-bit mode (`lfs rax, [rbx]` = `48 0F B4 03`), unlike `les`/`lds` (whose `C4`/`C5` are VEX prefixes in 64-bit mode and therefore need `B16`).
- The width comes entirely from the register operand (`mfarld` carries `F_NOSHARE`); `0x66`/REX.W remain S1's business.
- **Changed during implementation to one `gprW,mfarld` row per mnemonic** (`gprW` carries `F_NO_BYTE`, is itself 16/32/64 and excludes `al`), see §7 item 1.

### D5 `insd`/`outsd` are just `FIXED.o32`

`6D`/`6F` need `66` in `bits 16` and none in `bits 64` (`insd`/`outsd` still take a 32-bit operand in 64-bit mode) - exactly `o32`'s semantics, so **no `n64`**. They pair up with the existing `insw`/`outsw` (`FIXED.o16`).

### D6 The 32-bit forms of `smsw`/`lmsw`/`str`/`sldt` already work; tests only

Measured `smsw eax` = `66 0F 01 E0` and `lmsw ax` = `0F 01 F0`, both matching NASM (S1's `allow_wide` + `want_size_prefix` already cover them). This stage **changes no code**, only adds assertions in `test_lang_asm` to pin the contract down.

## 3. Out of scope

1. **No `push imm32`**: still blocked on "immediate width selection" (recorded in ADR-0020 §7) and unrelated to S2.
2. **No `bts`-style wide memory forms for `shld`/`shrd`**: unnecessary - `gprmW` already covers register and memory destinations alike.
3. **No change to `cbw`/`cwd`'s `66` under `bits 64`**: it matches NASM, leave it.
4. **No `bits 32`** (S5/G4): nobody verifies `pusha`'s `66 60` in 32-bit mode, so look at it together when S5 lands.
5. **No remaining `386` corners**: `mov cr/dr/tr` (S3) and 32-bit addressing (S4) are not in this stage.

## 4. Alternatives rejected

| Alternative | Why rejected |
| --- | --- |
| A dedicated new `kind` for `shld`/`shrd` (as with `enter`) | the operand structure is the standard "rm, reg, cl/imm", so `/s` plus one `cl` rule suffices; a new kind means three more code sets (match, emit, gate), and `enter` needed one only because its **two immediates have different widths**, which is not the case here |
| A new "implicit operand" type word for `cl` | the generator's `/s` check already recognises `cl`; only one skip line is missing in the emitter; a new word would force the existing `D2/D3` rows to change as well |
| `m32` ("32-bit mode only") on `FIXED` instead of `o32.n64` | `bits 16` must encode `pushad` too, and `m32` cannot express that |
| Keep `pushf` as `FIXED.o16` and add `pushfq` | that leaves `bits 64` `pushf` at `66 9C` (wrong), and NASM's `pushf` is the mode default anyway; making `pushf` correct and `pushfw`/`pushfd` explicit better matches the existing "default width" invariant |
| `lfs`/`lgs`/`lss` only for `bits 16` (adding `B16`) | `0F B4` is valid in 64-bit mode and NASM supports it, so an artificial restriction only creates a new "differs from NASM" gap |
| `n64` on `insd`/`outsd` | they **are** valid in 64-bit mode and `o32` emits no `66` there, so `n64` would reject them wrongly |

## 5. Verification plan

1. **Case-by-case comparison** (one directory per case, avoiding BUG-019's "leftover bytes from the previous case on failure"): **all** 30 spellings of §1.1 and §1.2 × the three modes `bits 16`/`bits 32`/`bits 64`, compared byte by byte against NASM 3.02 (only NASM has values for `bits 32`, used to confirm the multi-mode semantics of `pushad`/`pushfd`/`pusha` were not inverted).
2. **Unit tests**: `test_lang_asm` gains positive cases (`shld`/`shrd` four forms × three widths, `lfs`/`lgs`/`lss` × two widths, `pushad`/`popad`/`pushfd`/`popfd`/ `pushfw`/`popfw`/`insd`/`outsd`, 32-bit `smsw`/`lmsw`), negative cases (`pusha`/`popa`/`pushad`/`popad`/`pushfd`/`popfd` under `bits 64`; `shld`/`lfs` under `cpu 8086`; `shld` missing its third operand) and invariants (`pushf` is `9C` in both `bits 16` and `bits 64`).
3. **Regression**: `nasm_diff_8086` (303 cases) and `iced_check_8086` (276 cases) must change not at all - every S2 instruction needs `cpu 386` and cannot enter the fixed `cpu 8086` matrix.
4. **Full ctest**: 232 cases each in Debug and Release, all passing.
5. **The four documentation gates** plus `doc_version --bump`.

## 6. Landing order

1. `gen_insn_tables.py`: multi-prefix `ENC_FIXED_RE` plus a doc comment; `src/lang_asm.c`: `emit_gpr_form` skips `cl`.
2. `insns.dat`: the four `shld`/`shrd` rows (after the `bt` family), the six `lfs`/`lgs`/`lss` rows (after `les`/`lds`), the eight `pushad`-family rows (replacing the four `pusha`/`pushf` rows), the two `insd`/`outsd` rows (after `insw`/`outsw`).
3. Regenerate `src/lang_insn_tables.h` and run `check_insn_tables.py`.
4. Add unit tests → case-by-case comparison → four-way verification → docs sync → commit.

## 7. Implementation deviations and additions (2026-11-18, TC-021)

| # | Item | ADR plan | What was done | Reason |
| --- | --- | --- | --- | --- |
| 1 | number of forms for `lfs`/`lgs`/`lss` | D4 said "one row per width" (6 rows) | **one row** `gprW,mfarld` per mnemonic (3 rows) | `gprW` carries `F_NO_BYTE` and already covers 16/32/64 while excluding `al`. Written as 6 rows first, the measurement showed `lfs rax, [rbx]` reporting "must be a 16-bit general register" (the 64-bit slot was missing); with `gprW` one row suffices: forms 2255 → **2252** |
| 2 | how to write `bits 64` negative cases | planned "`bits 64` + `cpu 386`" | dropped `cpu 386` | `bits 64` and `cpu 386` conflict on their own and report "386 cannot execute 64-bit code" first, masking the `n64` decision |
| 3 | warning introduced by `TC-020` | not listed | the `far` loop in `emit_insn_form` became `i < (unsigned)ol->n` | compiler warning C4018 (signed/unsigned comparison), left over from the previous card |
| 4 | the wording of the six `bits 64` rejections | unspecified | kept `instruction 'pusha' is not available in 64-bit mode` | NASM says `not supported in 64-bit mode` (`pusha`/`pushad` family) and `not valid with 32-bit operand size` (`pushfd`/`popfd`) respectively. Both sides reject and no bytes should be emitted, so the wording follows the project's existing `n64` line (frozen by TC-014) |
| 5 | `check_insn_tables` cases | not listed | one new valid case (`o32.n64` persists together) and one invalid case (a misspelt `o32.m32`) | combined prefixes are new expressiveness and need a gate to pin them down |
