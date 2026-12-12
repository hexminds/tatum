---
title: "The 80286 system-instruction family: LAR / LSL / ARPL (the other 13 are already on hand-written paths)"
adr_id: ADR-0026
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0026 The 80286 system-instruction family

- **Status**: Accepted (the user chose "the whole family, 16 instructions" from the "scope" card on 2026-11-18; during implementation this was corrected by measurement to "add the last 3 + fix one gate", see §6)
- **Date**: 2026-11-18
- **Impact**: `tools/insns.dat` (4 new data rows), `tools/gen_insn_tables.py` (new `rm16s` type word), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (`invlpg` gating, BUG-022), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` (§9.7), `docs/03-requirements.md` (FR-76), `docs/07-traceability.md`, `docs/design-insn-tables.md`, `docs/development-{status,log}.md`, `docs/plan/roadmap.md`
- **Prerequisite**: ADR-0011 (the operand-size prefix on descriptor-table instructions, where `N66` comes from), ADR-0018 (the width semantics of `8C`/`8E`)

## 1. Context and problem

ADR-0024 §7.5 recorded that "`arpl`/`lar`/`lsl` are `unsupported
instruction` in any mode". A review of the whole family confirms that **those three really are missing and the other 13 have long been implemented**
— the six `0F 00` forms and `smsw`/`lmsw` go through `enc_desc_rm()`, `0F 01 /0../3` and `invlpg` through `enc_desc_mem()`, all hand-written in `src/lang_asm.c` and never passing through `tools/insns.dat`.

| Opcode | Mnemonics | Introduced | Current state here (measured 2026-11-18) |
| --- | --- | --- | --- |
| `0F 00 /0../5` | `sldt` `str` `lldt` `ltr` `verr` `verw` | 80286 | hand-written `enc_desc_rm` |
| `0F 01 /0../3` | `sgdt` `sidt` `lgdt` `lidt` | 80286 | hand-written `enc_desc_mem` |
| `0F 01 /4`, `/6` | `smsw` `lmsw` | 80286 | hand-written `enc_desc_rm` |
| `0F 01 /7` | `invlpg` | 80386 | hand-written `enc_desc_mem` (gate lacks 386, BUG-022) |
| `0F 02 /r`, `0F 03 /r` | `lar` `lsl` | 80286 | **missing** |
| `63 /r` | `arpl` | 80286 | **missing** |

The existing semantics of the hand-written paths (untouched this time, given for reference):

1. `sldt`/`str`/`smsw`: the register destination's width follows the register (`sldt ax` under `bits 32` = `66 0F 00 C0`, `sldt eax` = `0F 00 C0`, `sldt rax` under `bits 64` = `48 0F 00 C0`), while the memory form is always r/m16 and emits no `66`.
2. `lldt`/`ltr`/`verr`/`verw`/`lmsw`: accept only 16-bit registers and m16 memory (`lldt eax` errors, whereas NASM 3.02 accepts it and encodes r/m16).
3. `sgdt`/`sidt`/`lgdt`/`lidt`: memory only, and the width word means the **number of structural bytes** - `tword` (10 bytes) is legal while `word`/`dword` report `operand size mismatch`; `invlpg` has the same shape but accepts only `byte`.
4. The width semantics of the four-versus-three missing items:
   - `lar`/`lsl`: `0F 02/03 /r`, where the **destination register decides the width** (r16 emits `66`, r32 emits none, r64 emits `REX.W`) and the **source is always r/m16**;
   - `arpl`: `63 /s`, both operands always 16-bit, never emitting `66` in any mode; and `63` is `MOVSXD` in long mode.

## 2. Decision

### D1 Add only three, via the data tables; the 13 hand-written implementations do not migrate

Register `lar`/`lsl`/`arpl` (4 forms) in `tools/insns.dat`:

```
lar         gprW,rm16s        GPR.0F:02/r              i286
lsl         gprW,rm16s        GPR.0F:03/r              i286
arpl        gprmW,gpr16       GPR.N64.N66.NONE:63/s    i286
```

**Why the 13 do not migrate**: the hand-written paths' width words express "structural byte count" (`sgdt tword [bx]`, `invlpg byte [bx]`), while the data tables' width words only express "emit `66` or not" and take part in width sharing - different semantics. Migrating would first require a "structural width" concept in the data tables, an independent task; moreover, the table lookup in `insn_db_lookup()` runs **before** the hand-written dispatch, so duplicate registration shadows the old path entirely (hit during this implementation, see §6).

### D2 `lar`/`lsl` use a new type word `rm16s` for the source

The source's constraint is "a 16-bit register or 16-bit memory, where the **width word is optional** and **does not take part in width sharing**":

| Spelling | Expected | With `gprmW` (shared) | With `rm16` (fixed source) | `rm16s` |
| --- | --- | --- | --- | --- |
| `lar eax, [eax]` | `0F 02 00` | encodes | reports "width required" | encodes |
| `lar eax, word [eax]` | `0F 02 00` | **reports a width conflict** | encodes | encodes |
| `lar eax, dword [eax]` | error | **silently encodes** | errors | errors |
| `lar eax, ebx` | error (source is always 16-bit) | encodes | errors | errors |

`gprmW` makes the source's width compete with the destination register for the same shared width, so the SDM's canonical spelling (`word`) is judged a conflict and the wrong `dword` slips through; `rm16` belongs to `K_GPATH` and its `F_FIXED_SRC` forces the memory form to carry a width prefix. The new word `rm16s` takes `K_VPATH` + `F_NOSHARE`: the width is only validated and never enters the shared width, and omitting the memory width word is admitted by `F_MEM_REQ` being absent. The generator needs one dictionary entry and the C code none.

### D3 `arpl` uses `N64` + `N66`

`63` is `MOVSXD` in long mode, hence `N64`; both operands are always 16-bit and no mode emits `66`, hence `N66`. The destination is written `gprmW` rather than `gpr16`: `/s` requires the first operand to "be able to land in memory", and a pure register word is rejected by the generator; the cost is that `arpl dword [bx], cx`'s width conflict is reported on operand 2, whose message still clearly demands a 16-bit register.

### D4 Fixing `invlpg`'s gating (BUG-022)

`invlpg` is an 80386 instruction, but the hand-written path only tested `CPU_FEAT_I286`, so `cpu 286` silently encoded `0F 01 3F`. `enc_desc_mem()` gains a `feat` parameter (0 meaning no extra requirement) and `invlpg` passes `CPU_FEAT_I386`; `I286` is still tested first, and the 8086 message stays "0F-prefixed opcodes do not exist on the 8086".

### D5 Deliberate divergences from NASM 3.02

| Spelling | NASM 3.02 | Tatum | Criterion |
| --- | --- | --- | --- |
| `lar rax, bx` / `lar rax, [rax]` under `bits 64` | `0F 02 C3` / `0F 02 00` (missing `REX.W`) | `48 …` | the SDM's `LAR r64, r/m16` is a REX.W form |
| `lar eax, ebx` (32-bit register source) | accepted, encoded as r/m16 | error | the source is always r/m16; NASM's output decodes to `lar eax, bx`, which does not match the source spelling |
| `lar eax, dword [eax]` | accepted, width word silently ignored | reports "operand size mismatch" | the language layer does not allow "a width written but unused" |

The criterion matches ADR-0010: **align with the SDM + decoding restores the source spelling**, never "identical to NASM".

## 3. Alternatives and why they were rejected

| Alternative | Why rejected |
| --- | --- |
| Migrate the 13 hand-written implementations to the data tables too | their width words mean "structural byte count" (`tword`/`byte`), which the data tables cannot express; and "the table lookup precedes the hand-written dispatch" would have to be solved first, an independent task |
| Use `gprmW` (shared width) for `lar`/`lsl`'s source | it would judge `lar eax, word [eax]` a conflict and silently let `lar eax, dword [eax]` through (the D2 table) |
| Use `rm16` (fixed source) for `lar`/`lsl`'s source | it forces a width prefix on `lar eax, [eax]`, matching neither NASM nor user habit |
| Write `lar`/`lsl` as hand-written encoders too | no hand-written function for what the data tables can express; the lesson of this family is exactly that "hand-written paths are easily missed by gap counts" |
| Use `gpr16` for `arpl`'s destination | the `/s` check requires the first operand to be able to land in memory, and the generator rejects it outright |

## 4. Consequences

**Positive**

- All 16 instructions of the 80286 system family encode, and `cpu 286` can assemble a complete protected-mode initialisation sequence;
- `rm16s` fills the "fixed 16-bit source, width omissible" cell, which anything like `lldt` can use directly if it ever migrates;
- `invlpg`'s 80386 gate is back where it belongs, and `cpu 286` no longer silently emits a 386 instruction.

**Negative**

- One family now lives in two places (13 hand-written + 3 in the data tables), so readers must first know the dispatch order; this is spelled out in the section header comment of `insns.dat` and in `docs/design-insn-tables.md` §5: "the table lookup precedes hand-written code, **do not** register duplicates";
- `rm16s` is a new type word, taking the vocabulary from 76 to 77.

## 5. Not covered

- Migration of those 13 hand-written implementations (including the structural-width semantics of `sgdt tword`/`invlpg byte`).
- `0F 01 /5` is an undefined opcode and is not registered.
- `verr`/`verw`'s ZF semantics are runtime, unrelated to the encoder.
- The report position of `arpl dword [bx], cx` (landing on operand 2) does not affect correctness, so no match-time predicate is added for it.

## 6. Revision history

**0.2 (2026-11-18, corrected during implementation)**

Version 0.1's conclusion "only `clts` out of the 16 is supported" was wrong: the gap list had been compiled item by item from `tools/insns.dat` **without checking the hand-written dispatch table** (`lang_asm.c`'s `enc_desc_mem`/`enc_desc_rm`), so all 13 existing implementations were recorded as gaps; 0.1's D1/D2 designed 30 data rows on that basis, and implementation was immediately blocked by the existing unit tests (the three assertions `sgdt tword [rax]`, `invlpg byte [rax]`, `invlpg word [rax]` failed) - the table lookup precedes the hand-written dispatch, so duplicate registration shadows the old path. 0.2 became "add only three + fix `invlpg`'s gate" and added the `rm16s` type word.

The lesson is recorded in the legacy note of `docs/design-insn-tables.md` §5: **counting instruction gaps must consult both the data tables and the hand-written dispatch table in `lang_asm.c`**, and the two must never register duplicates.
