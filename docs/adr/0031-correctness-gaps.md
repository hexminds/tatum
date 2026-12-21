---
title: "Correctness gaps closed (imm64, rax accumulator, aliases, 64-bit segment override, ELF alignment, character constants)"
adr_id: ADR-0031
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: true
---

# ADR-0031 Correctness gaps closed

- **Status**: Accepted (the user's 2026-11-19 instruction: "fix per the recommendations, correctness fixes first")
- **Date**: 2026-11-19
- **Scope**: `tools/insns.dat` (one `mov` row, one each for the arithmetic/`test` groups, `movsxd`, `pushfq`/`popfq`), `src/lang_insn_tables.h` (generated), `src/lang_asm.c` (immediate selectability, `st0`–`st7`, 64-bit segment overrides, section alignment, string/character constants), `src/preproc.c` (`%assign` warning), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_obj.c`, `docs/syntax-v0.1.md`, `docs/design-object-files.md`, `docs/requirements.md`, `docs/traceability.md`, `development-{status,log}`
- **Prerequisites**: `temp/analysis/2026-11-19-nasm-gap-analysis.md` (a one-off analysis note, not a controlled document), ADR-0025 (short-form selection precedent), ADR-0030 (`rax` type word)

## 1. Background and problem

After cross-checking more than 240 instructions one by one against NASM 3.02, and scale-testing synthetic corpora of 50,000 to 800,000 lines, we confirmed a set of problems that are **not "missing optimization" but "cannot encode, or encodes wrongly"**. This ADR deals only with that class; performance and size selection go in separate batches.

| Id | Symptom | Measured |
| --- | --- | --- |
| P1 | `mov rax, 0x100000000` reports `value out of range` | NASM `48 B8 00 00 00 00 01 00 00 00`; a 64-bit immediate is only wired to `movabs` |
| P2 | `mov rax, 0xFFFFFFFF` **silently encodes `mov rax, -1`** | Tatum `48 C7 C0 FF FF FF FF`; NASM `B8 FF FF FF FF` (zero-extends) — different meanings, and Tatum is wrong |
| P3 | `add rax, 0x1234` is 1 byte longer than NASM, `test rax, 0x1234` 1 byte longer | The accumulator short form stops at `al/ax/eax`; there is no `rax` row |
| P4 | **Every** segment override is rejected in 64-bit mode | `mov rax, fs:[0x28]` is the only way to write TLS / stack-protector access, and both spellings are blocked |
| P5 | `movsxd`, `pushfq`/`popfq`, `st0`–`st7` are unknown | Disassembler text and compiler output fail to assemble as-is |
| P6 | ELF64 `sh_addralign` is always 1 (unless `align` is written) | After a `dq` in `.data` it is still 1; the linker may then place things at odd addresses and `vmovdqa` takes #GP |
| P7 | `db 'hello'` reports `character constant must contain exactly one byte` | NASM treats single and double quotes alike; the `%` frontend **already** supports multi-byte (`'ab'` = 0x6261) |
| P8 | `%assign i i+1` warns on every `%rep` iteration | NASM's `%assign` is built to be reassigned; the noise grows linearly with the loop count |

P2 was **newly found** this round and is worse than P1: it reports nothing, and the output means something other than the source.

## 2. Decision

### D1 `mov gpr64, imm` gains `B8/o+io` (imm64)

One row `mov gpr64,imm GPR.NONE:B8/o+io` is appended after the `C7/0+iz` row. Ordering is guaranteed by the generator's "narrower immediate first for the same signature" contract: `iz` (rank 7) precedes `io` (rank 8), so constants that fit a sign-extended 32-bit field still take `C7` and the rest fall through to `B8`.

This fixes **whether it encodes**, not the length: `mov rax, 0x1234` is still 7 bytes (NASM 5), a size gap outside D2's scope that belongs to the later "shortest of multiple matches" batch.

### D2 A 32-bit immediate for a 64-bit operand must round-trip

When `id`/`is`/`iz` write into a 64-bit operand, the hardware **sign-extends** the 4-byte field to 64 bits. The value must therefore satisfy `(int64_t)(int32_t)v == v`; otherwise the encoded value differs from the source (P2). The predicate goes in two places — the **match phase** (`insn_imm_selectable`) and the **emit phase** — from one source:

- the match phase drops that form, which makes D1's `B8/io` row reachable;
- when every form falls through, report a range error that names "a 64-bit operand takes only a sign-extended 32-bit immediate", not a vague "no matching form".

Immediates containing symbolic references are not judged in the match phase (the value is unknown and both passes agree on length); the emit-phase range check still catches them, matching the existing `ibs`/`iz` division of labour.

**Deliberate deviation from NASM**: `and rax, 0xFFFFFFFF` **warns and then encodes anyway** in NASM (`48 83 E0 FF`, i.e. an AND with -1, not a zero extension; `add rax, 0xFFFFFFFF` likewise yields `48 83 C0 FF`). Here it is an error. The rule is "the output must mean what the source says"; silently wrong code is not acceptable.

### D3 The `rax` accumulator short form (P3)

New rows `$arith rax,imm GPR.NONE:{p+5}/f+id` and `test rax,imm GPR.NONE:A9/f+id`. Their position matches the `eax` rows: after `83` (sign-extended imm8) and before `81` (generic iz). The `/f` form takes its operand width from the fixed register operand (`OPK_FIXREG`'s `reg_w = 8`), and `REX.W` is emitted by the existing `width == 8 && !f->d64` test, so no new encoding kind is needed.

Effect: `add rax, 0x1234` 7 → 6 bytes, `test rax, 0x1234` 7 → 6 bytes, byte-identical to NASM; `add rax, 1` is still `48 83 C0 01` (the `83` form comes first).

### D4 Three aliases (P5)

| Alias | Data row | Note |
| --- | --- | --- |
| `movsxd` | `movsxd gpr64,rm32 GPR.NONE:63/r` | Same encoding as `movsx rax, ebx`; disassembler text uses this name |
| `pushfq` | `pushfq void FIXED.m64.9C` | Available only in 64-bit mode (`pushf` still takes the mode's default width) |
| `popfq` | `popfq void FIXED.m64.9D` | Same |
| `st0`–`st7` | Code (`x87_name_index`) | Coexist with `st(0)`–`st(7)` and bare `st`; no new table beyond `ST_REGS[8]` |

`st0`–`st7` take the same `OP_ST` branch as `st(i)`, so `fadd st0, st1`, `fadd st1` (implicit `st0`), `ffree st0` and `fld st2` all work. The label-name test is extended to match (these names are consumed first in operand position, for the same reason as ADR-0015).

**Not extended**: `movsxd rax, [rbx]` (memory width omitted) still errors, consistent with the existing `movsx rax, [rbx]` (`rm32` requires an explicit width word).

### D5 `fs:`/`gs:` segment overrides open up in 64-bit mode (P4)

Long mode recognises only two overrides, `FS`/`GS` (`64`/`65`), and they are the only way to express TLS and per-CPU access. The syntax stays the existing "outside the brackets" form (`fs:[0x28]`); `[fs:rbx]` keeps erroring with a pointer to the rewrite — `parse_mem`'s override model is untouched.

`cs:`/`ds:`/`es:`/`ss:` are errors in 64-bit mode: `segment override 'ds:' has no effect in 64-bit mode (only fs: and gs: are recognized)`. **Deviation from NASM**, which encodes them happily, because the SDM is explicit that these four segments are ignored in long mode and the emitted prefix only makes the reader believe it has an effect.

### D6 ELF64 section alignment follows the content (P6)

Two changes together:

1. **Content raising**: when `db`/`dw`/`dd`/`dq` and `float`/`double` are emitted, raise the current section's `max_align` to the element width (1/2/4/8), down the same path `align n` already uses.
2. **Default floor**: when `section` gives no explicit `align=`, `.text` gets 16 and `.data`/`.rodata`/`.bss` get 8; other section names stay at 1.

`sh_addralign` is `max(attr_align, max_align)`, and both changes feed that one expression. **Deviation from NASM**: NASM 3.02 gives `.data` 4, and still 4 after a `dq`; here it is 8, because under-alignment sends an aligned access to #GP, so we would rather be more conservative than NASM.

### D7 Multi-byte single quotes become strings / packed constants (P7)

Two semantics, aligned with the `%` frontend (`parse_charconst` in `src/expr.c`):

1. **Data directives**: a quoted token (single and double quotes alike) inside `db`/`dw`/`dd`/`dq` is written out as a byte string. Above width 1 it is **zero-padded to a multiple of the element width** (`dw 'abc'` → `61 62 63 00`), as NASM does. The old "strings only in `db`" restriction goes with it.
2. **Expressions**: a multi-byte character constant packs little-endian into an integer (`'ab'` = 0x6261), up to 8 bytes; anything longer reports `character constant too long (max 8 bytes)`.

That makes `db 'hello'`, `dw 'hi'` and `mov eax, 'abcd'` byte-identical to NASM, and finally consistent with `%assign ch 'ab'` (an existing golden case expecting 25185).

### D8 Redefinition by `%assign` no longer warns (P8)

`ms_put()`'s return value means "replaced an existing definition", and **repeated assignment is the normal use** of `%assign`. The change: no warning when the new definition is `MK_NUM` (`%assign`); everything else (`%define`/`%xdefine`/`%macro`) keeps the existing warning.

`%assign` overwriting a `%define` is silent too — acceptable, because the ownership of the name is declared explicitly on the `%assign` side.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Add the `B8/io` row without D2's round-trip predicate | `mov rax, 0xFFFFFFFF` keeps taking `C7` and silently encodes -1; the new row is never reachable (first match, plus a range check only at emit time) |
| Add `B8+id` + `D64` for `mov r64, imm32` (zero-extended, 5 bytes) | Needs a new immediate code that accepts only non-negative 32-bit values; that is size-selection work (shortest of multiple matches). This batch guarantees semantics only and leaves length to a later one |
| Let all six segment overrides through in 64-bit mode | The SDM ignores cs/ds/es/ss in long mode; the bytes would look useful while doing nothing |
| Put `st0`–`st7` in `regs.dat` with a new register class | Three new places: a `RegDef` boolean, a `regs.dat` flag column, an `OPK_*` branch; the existing `OP_ST` branch already covers all x87 semantics, only the names need loosening |
| Accept `[fs:rbx]` as well | Would mean changing `parse_mem`'s override model (hanging a segment inside `OP_MEM`), which conflicts with the existing trade-off of emitting overrides at statement level, all to save one rewrite |
| Raise alignment by content only, with no default floor | `.text` would still be 1 and the linker could place functions at odd addresses; two lines of code, and no reason to leave them out |
| Keep `db 'hello'` an error and only reword the diagnostic | It is a frequent stumble when porting NASM code, and the `%` frontend already supports it; the two frontends would disagree |

## 4. Consequences

**Positive**

- Four "cannot write it" classes gone: imm64, 64-bit segment overrides, `movsxd`/`pushfq`/`st0`, multi-byte character constants;
- One class of **silently wrong code** (P2) becomes an explicit error or a correct encoding;
- Two length gaps (`add/test rax, imm32`, 1 byte each) go to zero;
- ELF64 output no longer carries an under-alignment hazard;
- The diagnostic noise (`%assign`) is gone.

**Negative**

- `and rax, 0xFFFFFFFF` and its kind **go from silently wrong to an error**, so sources relying on NASM's behaviour need rewriting (`mov eax, eax`);
- `mov rax, 0x80000000..0xFFFFFFFF` goes from 7 bytes to 10 (the value goes from wrong to right), and the length optimization is left to a later batch — an **explicitly accepted size regression**;
- `insns.dat` form count +12 (1 + 8 + 1 + 1 + 2 - 1, keeping `movabs`), with full regeneration and cross-check rerun;
- The ELF64 `sh_addralign` change affects the expected values of existing object-file cases;
- `db 'AB'` goes from an error to writing two bytes — a language-visible behaviour change, so the syntax doc needs a version bump.

## 5. Review triggers

- A "shortest of multiple matches" size-selection layer appears (then D1's 7/10-byte cost should be re-evaluated, and `mov r64, imm32` should encode in 5 bytes);
- NASM changes `.data`'s default alignment, or how `mov r64, imm32` is routed;
- Someone asks to use `cs:`/`ds:` and similar overrides in long-mode code (then re-evaluate D5).

## 6. References

- `temp/analysis/2026-11-19-nasm-gap-analysis.md` §2.1, §2.3, §3.5, §5;
- `tools/insns.dat`: `mov gpr64,imm` (C7/iz), the `$arith` group, the `test` group, the `pushf` group; `tools/gen_insn_tables.py`'s same-signature ordering contract (the "ambiguity" section);
- `src/lang_asm.c`: `insn_imm_selectable`, `case 5/6/7` in `emit_gpr_form`, the `st` branch of `parse_operand`, `sec_default_attrs`, `asm_data`;
- `parse_charconst` in `src/expr.c` (the existing semantics of multi-byte character constants);
- Local measurements: NASM 3.02 and iced-x86 read-back (commands in §7 of the analysis note).
