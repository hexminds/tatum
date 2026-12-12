---
title: "80386 instruction-set completion (stage three: control/debug/test registers)"
adr_id: ADR-0022
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0022 80386 instruction-set completion (stage three: control/debug/test registers)

- **Status**: Accepted (approved and implemented 2026-11-18, card TC-022 is Done; §7 records the five implementation deviations)
- **Date**: 2026-11-18
- **Impact**: `tools/regs.dat` (20 new registers), `tools/gen_cpu_tables.py` (three new `RegDef` flags), `src/lang_cpu_tables.h` (generated), `tools/gen_insn_tables.py` (the three `cr`/`dr`/`tr` type words), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (three `OPK_*` match branches), `tools/insns.dat` (10 rows), `tests/unit/test_lang_asm.c`, `tests/check_insn_tables.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/development-{status,log}.md`
- **Prerequisite**: ADR-0020 (S1) is Accepted; this stage does not depend on S2

## 1. Context and problem

**S3** of ADR-0020 §1.1: transfers between `mov` and the 386's control registers (CR), debug registers (DR) and test registers (TR). It is the only one of the five stages that **needs a new operand class** - names like `cr0` do not exist even at the lexical layer today, reporting `undefined symbol 'cr0'` rather than "instruction unsupported", so adding data rows cannot even begin.

### 1.1 Measured today (`temp/build-v2`, 2026-11-18, `bits 16` + `cpu 386`)

| Source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `mov eax, cr0` | `undefined symbol 'cr0'` | `0F 20 C0` |
| `mov ecx, cr3` | same | `0F 20 D9` |
| `mov cr0, eax` | `operand 1 of 'mov' must be 'al'` | `0F 22 C0` |
| `mov cr3, ecx` | same | `0F 22 D9` |
| `mov eax, dr0` | `undefined symbol 'dr0'` | `0F 21 C0` |
| `mov dr7, eax` | `operand 1 of 'mov' must be 'al'` | `0F 23 F8` |
| `mov eax, tr3` | `undefined symbol 'tr3'` | `0F 24 D8` |
| `mov tr3, eax` | `operand 1 of 'mov' must be 'al'` | `0F 26 D8` |
| `mov eax, cr8` (`bits 16`) | same | `error: invalid operands in 16-bit mode` |
| `mov ax, cr0` | same | `error: invalid combination of opcode and operands` |
| `mov dword [bx], cr0` | same | same |

`bits 64` (NASM):

| Source | Bytes |
| --- | --- |
| `mov rax, cr0` | `0F 20 C0` (**no REX.W**) |
| `mov cr0, rax` | `0F 22 C0` |
| `mov rax, cr8` | `44 0F 20 C0` (REX.R) |
| `mov cr8, rax` | `44 0F 22 C0` |
| `mov rax, dr0` / `mov dr0, rax` | `0F 21 C0` / `0F 23 C0` |
| `mov eax, cr0` | `error: not supported in 64-bit mode` |
| `mov eax, tr3` / `mov rax, tr3` | errors |

### 1.2 Three width facts that differ from S1

1. **The GPR side is always "the widest general register the mode has"**: `mov eax, cr0` in `bits 16` is `0F 20 C0` - **no `0x66`**; `mov rax, cr0` in `bits 64` is `0F 20 C0` - **no REX.W**. The operand size is implied by the instruction (CR/DR are 32-bit in 16/32-bit modes and 64-bit in 64-bit mode), not decided by the register name in the source.
2. **No 16-bit form**: `mov ax, cr0` is rejected on both sides.
3. **No memory form**: `mov dword [bx], cr0` is rejected on both sides.

Those three facts rule out simply reusing the existing semantics of `gpr32`/`gprW`, which `want_size_prefix` would treat as "width 4 ≠ default 2" and turn into a `0x66`.

## 2. Decision

### D1 Three new register classes instead of reusing the segment registers

The existing mechanism is one boolean flag on `RegDef` plus one `OPK_*` match branch (the segment registers' `sreg` follows exactly this pattern, and ADR-0017's `fs`/`gs` took it too). This round extends it by three in the same shape:

| Class | Names | Flag letter | Encoding field | Width |
| --- | --- | --- | --- | --- |
| control registers | `cr0`–`cr4`, `cr8` | `c` | 0..4, 8 | 0 (special) |
| debug registers | `dr0`–`dr7` | `d` | 0..7 | 0 (special) |
| test registers | `tr3`–`tr7` | `t` | 3..7 | 0 (special) |

- The width is **0**: neither `reg_is_gpr()` (widths 1/2/4/8) nor address-register parsing accepts them, and type words like `r32` will not match them by mistake either.
- The encoding field is the ModRM.reg number; `build_rex` supplies REX.R automatically for `code >= 8` (`cr8` in 64-bit mode = `44 0F 20 C0`), while `code >= 8` is already rejected by `build_rex` in 16-bit mode.
- `RegDef` gains three boolean fields `creg`/`dreg`/`treg`; the flag column of `regs.dat` gains the letters `c`/`d`/`t`.

**Why not decide by name prefix**: the result of `reg_lookup` feeds address-register parsing, the label-name rejection set, `reg_is_gpr` and several other decisions, so string-prefix testing would pollute all of those paths; a flag is the existing, already-verified shape.

### D2 Three new operand kinds that only add match branches

`OPK_CREG = 12`, `OPK_DREG = 13`, `OPK_TREG = 14` (appended, existing values untouched). The match branch does one thing:

```c
case OPK_CREG:
    if (op->kind != OP_REG || !op->reg || !op->reg->creg) {
        return MATCH_KIND;
    }
    return MATCH_OK;
```

**No `*gw`**: these registers do not contribute an operand width; the width comes from the GPR side (unlike `sreg`, which is inherently 16-bit and does take part in width sharing).

### D3 Use `gpr32`/`gpr64` plus `N66`/`D64` on the GPR side, not `gprm32`

> **Implementation revision**: this section originally named `r32`/`r64`, which measurement showed does not work (`r32` sets no shared width, so `mov eax, cr0` always reports "operand size required"). It became `gpr32`/`gpr64`; the full reason is §7 deviation 1, and the rows below are the **final shape**.

Data rows (`mov` is the only mnemonic that needs CR/DR/TR):

```
mov  gpr32,cr    GPR.N66.N64.0F:20/s   -
mov  cr,gpr32    GPR.N66.N64.0F:22/r   -
mov  gpr32,dr    GPR.N66.N64.0F:21/s   -
mov  dr,gpr32    GPR.N66.N64.0F:23/r   -
mov  gpr32,tr    GPR.N66.N64.0F:24/s   -
mov  tr,gpr32    GPR.N66.N64.0F:26/r   -
mov  gpr64,cr    GPR.D64.0F:20/s       -
mov  cr,gpr64    GPR.D64.0F:22/r       -
mov  gpr64,dr    GPR.D64.0F:21/s       -
mov  dr,gpr64    GPR.D64.0F:23/r       -
```

- `gpr32` is **not** `gprm32`: the `/s` form requires the first operand to be in the generator's `MEM_TYPES`, and `gpr32` was not (it is `F_REG_ONLY`), so §7 deviation 2 added `gpr32`/`gpr64` to `MEM_TYPES` (that check really means "can serve as rm", not "is always memory"). `gpr32` has `mem_w = 0`, and `match_vpath_desc` returns `MATCH_KIND` straight away when `d->mem_w == 0`, so `mov dword [bx], cr0` is still rejected (matching NASM).
- `N66`: width 4 emits no `0x66` under `bits 16` (the same flag as `8C`/`8E`, whose semantics ADR-0018 froze).
- `D64`: width 8 emits no REX.W under `bits 64` (one of `D64`'s existing meanings).
- `N64`: in `bits 64` only the `gpr64` forms exist - `mov eax, cr0` operates on rax in long mode, so without the rejection it would silently emit a wrong encoding (NASM errors out).
- The gpr64 rows for `tr` are **omitted**: `mov rax, tr3` is `invalid combination of opcode and operands` in NASM, as long mode has no TR form.

### D4 Capability gating lives on the register, not on the data row

`RegDef.cpu` is `i386` for `cr0`–`cr4`, `dr0`–`dr7` and `tr3`–`tr7`, and `x86-64` for `cr8` (the isa key, not the cpu name `x64`) - consistent with what ADR-0017 did for `fs`/`gs` (register-level tiers). The data rows carry **no feature**: writing one would create two paths, both of which would need maintenance. Diagnostics use the existing `register 'cr0' requires 80386 or later` family of messages (`cr8` is an exception, see §7 deviation 3).

### D5 Take the name set strictly from the SDM, not NASM's leniency

NASM accepts `cr5` (`0F 20 E8`) and any `crN`/`drN`; the SDM has only CR0–CR4 (plus CR8 in long mode), DR0–DR7 and TR3–TR7. This project's standing criterion for "NASM encodes something the SDM does not have" is "agree with the SDM + decoding restores the source spelling" (see the BUG-015 section of `development-status.md`), hence:

- `mov eax, cr5` reports `undefined symbol 'cr5'` (NASM would encode `0F 20 E8`).
- `cr1` is not accepted either (reserved by the SDM).

This difference must be written into `syntax-v0.1.md` §9.7 so that later readers do not "fix" it as a defect.

### D6 The label-name rejection set grows, as expected

ADR-0015's rejection set is "names that would be consumed first in operand position", i.e. whatever `reg_lookup` resolves. With 20 new register names, labels such as `cr0:`/`dr7:`/`tr3:` are now rejected (message `label name 'cr0' is a register`). That is the same thing as `fs:`/`gs:` being rejected after TC-017: expected, **not a regression**.

## 3. Out of scope

1. **No CR/DR transfers other than `mov`**: `lmsw`/`smsw` take r/m16 and have nothing to do with CR; operand-less instructions such as `clts`/`wbinvd` are not in this stage.
2. **No `bits 32`** (S5).
3. **No `m32` form for CR**: the SDM has none and neither does NASM.
4. **No "removed from Pentium onwards" gate for `tr`**: `cpus.dat`'s capability bits cannot express "removed after generation N", and NASM cannot either. Rejection happens only under `bits 64`.
5. **No aliases for renaming CR/DR** (`cr0`/`CR0` stay case-insensitive via `reg_lookup`'s existing rule).

## 4. Alternatives rejected

| Alternative | Why rejected |
| --- | --- |
| Reuse `sreg`'s flag and the `OPK_SREG` branch | segment registers take part in width sharing (inherently 2), CR/DR do not; mixing them would make `gw` 2 for `mov eax, cr0` and emit `0x66` |
| `gpr32` plus an extra flag meaning "emit no 66" | `gpr32` is not in `MEM_TYPES`, so the generator rejects the `/s` form outright; switching to `gprm32` would open the memory form (`mov dword [bx], cr0` must error) |
| Treat CR/DR/TR as "a label + special syntax" (e.g. `cr:0`) | adds a lexical unit at the syntax layer, beyond this stage; and the source could not be assembled by NASM |
| Accept any `crN` (following NASM) | would let `cr5`/`cr1` encode register numbers the SDM does not define; this project's standing rule where NASM is lenient is to align with the SDM |
| Do only the 32-bit forms (no `bits 64`) | `0F 20` is valid in long mode and NASM already provides the baseline, so an artificial limit creates a new inconsistency; `D64` already aligns the bytes |

## 5. Verification plan

1. **Case-by-case comparison** (one directory per case): the 10 rows of the D3 table × `bits 16`/`bits 64`, plus negative cases (`mov ax, cr0`, `mov dword [bx], cr0`, `mov eax, cr8`, `mov eax, cr0` under `bits 64`, `mov eax, tr3`) against NASM 3.02 - negative cases are judged as "both sides reject" with no requirement that the wording match.
2. **Unit tests**: positive cases (`cr0`–`cr4`, `dr0`/`dr7`, `tr3`/`tr7` both directions, `rax` and `cr8` under `bits 64`), negative cases (the list above plus undefined `cr5`), gating (`cpu 8086`/`286` reports 386, `cr8` errors in 16-bit mode) and invariants (`mov eax, cr0` under `bits 16` emits no `66`).
3. **Regression**: `nasm_diff_8086` (303 cases) and `iced_check_8086` (276 cases) change not at all - every new form needs 386 and is outside the fixed `cpu 8086` matrix.
4. **Full ctest**: 232 cases each in Debug and Release, all passing.
5. **The four documentation gates** plus `doc_version --bump`.

## 6. Landing order

1. Add 20 rows to `regs.dat` (`c`/`d`/`t`); extend flag parsing and the `RegDef` fields in `gen_cpu_tables.py`; regenerate `src/lang_cpu_tables.h`.
2. Add the three type words `cr`/`dr`/`tr` (`K_CREG`/`K_DREG`/ `K_TREG`) to `gen_insn_tables.py`; add `OPK_CREG`/`OPK_DREG`/`OPK_TREG` and the three match branches to `lang_asm.c`.
3. Add 10 rows to `insns.dat`; regenerate `src/lang_insn_tables.h`.
4. Add unit tests → case-by-case comparison → four-way verification → docs sync → commit.

## 7. Implementation deviations (2026-11-18, TC-022)

Five, all passive revisions of "the original plan's assumption did not survive contact with the code", with the direction unchanged (still three new kinds + `N66`/`D64`/`N64`).

### Deviation 1: `r32`/`r64` → `gpr32`/`gpr64`

The original D3 chose `r32` because "it has `mem_w = 0` and therefore rejects memory forms naturally". In implementation all 10 rows failed to encode:

```
operand size required for 'mov'
```

The cause is that the **non-vector register branch** of `match_vpath_desc` only compares `d->reg_w` and **does not write** `*gw` - `r32` itself cannot say "how wide an operand appeared here", and with `gw` empty the code falls into the "size prefix required" error path. The existing `les`/`lds` only work because their data rows carry `D16` as a fallback that fills `gw` in; CR/DR had no such layer.

Switching to `gpr32`/`gpr64` (which go through `K_GPATH` and do write `*gw`) fixes it. The cost is that `gpr32` is `F_REG_ONLY`, so `mem_w` changes meaning - which leads straight to deviation 2.

### Deviation 2: `MEM_TYPES` gains `gpr32`/`gpr64`

After switching to `gpr32` the generator reported:

```
store form (/s) requires the first operand to be memory-capable
```

That check really means "**can serve as rm**" (`/s` puts the reg field into ModRM.reg and treats the first operand as r/m), not "is always memory". `gpr32`/`gpr64` plainly can serve as rm and were merely missing from the `MEM_TYPES` whitelist. Both were added, with a comment explaining the semantics so the next person does not take it for a "memory type table" and delete them.

"Must not have a memory form" is not relaxed by this: `gpr32` has `mem_w = 0`, `match_vpath_desc` returns `MATCH_KIND` when `d->mem_w == 0`, and `mov dword [bx], cr0` still errors (measured, agrees with NASM).

### Deviation 3: `reg_cpu_allows` messages are tiered by capability

The original plan said "use the existing family of messages". In the existing implementation that message is **hard-coded**:

```c
"register '%s' requires 80386 or later"
```

It had only two users, `fs`/`gs`, so hard-coding was fine; `cr8`'s minimum tier is `x86-64`, so hard-coding would produce the obviously wrong "cr8 requires 80386". It became:

- `i386` keeps the original message (wording frozen by TC-017, and 386 is the main tier for this batch of registers)
- everything else goes through `cpu_feat_name()` → `register 'cr8' requires x86-64, which is not enabled by cpu '386'`

### Deviation 4: the `n64` message-selection criterion is tightened

The "selection" logic TC-020 wrote for `n64` used the criterion "an `n64` form exists and the operands contain `r32`". After adding `mov`'s cr rows, **two existing assertions went red**:

| Source | Expected | Measured (before the fix) |
| --- | --- | --- |
| `bits 64` / `mov es, eax` | an operand-shape error | `instruction 'mov' is not available in 64-bit mode` |
| `bits 64` / `mov eax, es` | same | same |

Because `mov gpr32,cr` is also `n64` + two operands and also contains an `r32`-family register, it was judged as "this probably meant to write the long-mode form". The criterion became **actually re-running the match**: ignore the `n64` flag and redo `match_insn_op` + `insn_imm_selectable` for every candidate form; only when both succeed is "64-bit mode has another form" established and the `n64` message reported.

The cost is one extra O(forms) scan at the tail of `match_insn`, on the error path only, so it costs no heat.

### Deviation 5: the name set is deliberately narrower than NASM's

D5's wording was "take it from the SDM", and implementation confirmed the difference is more visible than expected:

| Source | Tatum | NASM 3.02 |
| --- | --- | --- |
| `mov eax, tr0` | `undefined symbol 'tr0'` | `0F 24 C0` |
| `mov eax, cr5` | `undefined symbol 'cr5'` | `0F 20 E8` |
| `mov eax, cr1` | `undefined symbol 'cr1'` | `0F 20 C8` |

This family is the **only** byte difference among the 53 comparison cases (everything else had zero diff). The criterion follows BUG-015's "agree with the SDM + decoding restores the source spelling" rather than "agree with NASM": TR0–TR2 do not exist on the 386 (which has only TR3–TR7) and CR1/CR5–CR7 are reserved, so encoding them yields nothing runnable and cannot be restored to the SDM spelling.

This difference is already written into `docs/syntax-v0.1.md` §9.6 so that later readers do not "fix" it as a defect.
