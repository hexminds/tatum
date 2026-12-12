---
title: Reject label-definition names that the operand position would claim first
adr_id: ADR-0015
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0015 Reject label-definition names that the operand position would claim first

- **Status**: Accepted (approved by the user on 2026-11-18; implemented the same day under card TC-015. Narrowed twice on measurement the same day it was proposed: first "all reserved words" was dropped, then local labels)
- **Date**: 2026-11-18
- **Scope**: `src/lang_asm.c` (`asm_labels` and one reserved-word predicate), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.1, `docs/keywords.md`
- **Related**: BUG-018 problem (a), ADR-0013 (segment prefix words, the fix for problem (b)), ADR-0009 (segment override contract), INV-01 / INV-06

## 1. Context and problem

`<identifier>:` at the start of a statement is taken as a label definition **unconditionally**, and the name is checked against no table at all. Defining each kind of reserved word as a label and then referring back to it with `jmp <name>` (measured 2026-11-18, `bits 16`, `temp/build-v2`) splits the results cleanly into two classes.

**First class: definable, but forever unreferenceable** — the name is claimed first in operand position and means something else:

| Source | Current behaviour | Referring back with `jmp <name>` |
| --- | --- | --- |
| `ax: nop` | assembles `90` | `90 FF E0`: assembles as an **indirect jump through a register** |
| `cs:` / `es:` / `ss:` / `ds:` | assembles `90` | `operand 1 of 'jmp' must be an immediate operand` |
| `xmm0:` / `st:` | assembles `90` | as above |
| `rax: nop` (`bits 16`) | assembles `90` | `64-bit operand is not available in 16-bit mode` |
| `byte:` / `word:` / `dword:` / `qword:` / `tword:` | assembles `90` | `size prefix requires a memory operand` |

The harm has two layers:

1. **Silent miscompilation**: after `ax: nop`, every `jmp ax` in the source jumps through a register while the author believes it jumps to the label just defined, with no warning anywhere in the process.
2. **Stealing the segment override**: `cs: xlatb` (the original trigger for BUG-018, the IBM 5150 BIOS's `XLAT CS:table`) is read as "label `cs` + `xlatb`", the segment prefix vanishes, and the output `D7` reads DS instead of CS.

**Second class: no conflict at all** — `X:` at the start of a statement has only the "label" reading, `X` in operand position has only the "symbol" reading, and measurement shows all of them reference correctly:

| Name | Measurement |
| --- | --- |
| The mnemonic `mov` | `mov: nop` + `jmp mov` → `90 EB FD` |
| Directives `org` `section` `bits` `cpu` `align` `global` `extern` `float` `double` `db` `dw` `dd` `dq` `resb` `segment` | all → `90 EB FD` |
| Modifiers `far` `near` `short` `strict` `rel` | all → `90 EB FD` |
| Prefix words `rep` `lock` | all → `90 EB FD` |
| The `.ax:` after a local label `base:` | `90 90 EB FD`: `jmp .ax` lands on the local label as expected, same as NASM 3.02 |

v0.1 of this ADR rejected the second class as well (on the grounds that "reserved words should not be labels"). Measurement refuted that: these labels are **reachable**, and rejecting them only creates a difference stricter than NASM with no beneficiary.

Problem (b) (no-operand instructions have no way to express a segment override) was solved by the "segment prefix word" of ADR-0013 / TC-012 (`cs xlatb` → `2E D7`); this ADR handles (a) only.

## 2. Decision

**D1 (the check sits before symbol definition in `asm_labels`, and both passes decide alike)**: only the first pass actually calls `lang_symtab_define`, but the check is placed where **both passes execute** (the entry of the two definition sites `name:` and `.name:`); otherwise the second pass keeps assembling with an undefined symbol and emits cascading diagnostics.

**D2 (rejection set = "names the operand position would claim first", exactly three sources)**:
- `reg_lookup(name)` hits: GPRs, vector registers, `mm`/`k`, and the segment registers `es`/`cs`/`ss`/`ds`;
- `width_prefix(name)` hits: `byte`/`word`/`dword`/`qword`/`tword`;
- the literal `st` (the `st(0)` syntax claims it first, and it is not registered in `regs.dat`).

Just those three, with **no additional static reserved-word table**. The criterion is "would this name be interpreted as something else first in operand position", not "does it appear in some list".

**The check covers only the bare name of a top-level label**: local labels such as `.name:` are exempt — `.name` in operand position is a different token and measurement shows it references correctly (`base: nop` + `.ax: nop` + `jmp .ax` → `90 90 EB FD`), and NASM 3.02 accepts it too. By the criterion above it carries no "claimed first" risk, so rejecting it would be too strict.

**D3 (the allowed set, which must be locked down by assertions)**: mnemonics, directives, `far`/`near`/`short`/`strict`/`rel`, the `rep` family and `lock` may all be label names and must stay referenceable. They occupy only the **statement position**, which does not conflict with operand position.

**D4 (two messages, styled like the existing diagnostics)**:
- Register class: `label name '%s' is a register`
- Width-word class: `label name '%s' is a size specifier`, with the position taken from the label token's own `line`/`col` (INV-06).

**D5 (D2's criterion must be written into the docs, to prevent a future widening)**: adding a register or width word later only touches `regs.dat` / `width_prefix`; the check does not move. A new **statement-level** keyword (such as the proposed `segment xxx { }`) **must not** be added to the rejection set for that reason alone — unless it also occupies operand position.

**D6 (the full label-name rules, one-sentence version)**: the renaming rules must be stated once and completely in `syntax-v0.1.md` §9.1, not merely as "register names are forbidden":

| # | Rule | Basis (measured 2026-11-18) |
| --- | --- | --- |
| R1 | The name must be an identifier `[A-Za-z_][A-Za-z0-9_]*`. `.`, `$`, `@`, a leading digit and non-ASCII are not identifier characters | `.:` reports `expected label, directive or instruction, got '.'`; `$cs:` errors the same way; `_cs`/`cs1`/`st0` are fine (`90 EB FD`) |
| R2 | The dot syntax has only one form, `.name:`, which is a **local label**; `.` is separate punctuation and `name` must still be an identifier; the full name is `<previous non-local label>.name`, and without a preceding non-local label it errors | `.ax:` (no prefix) reports `local label '.ax' without preceding non-local label`; with a prefix it gives `90 90 EB FD` |
| R3 | A top-level bare name is judged by this ADR's rejection set (9 register names + 5 width words), and **the judgement is case-insensitive** | `AX: nop` + `jmp AX` = `90 FF E0`, exactly as with `ax` |
| R4 | Symbols themselves **are case-sensitive**; the rejection set only borrows the register/width-word matching rules and does not change symbol-table semantics | `Foo: nop` + `jmp foo` reports `undefined symbol 'foo'` |
| R5 | Local labels are exempt (last paragraph of D2); `.cs:` / `.ax:` are allowed and referenceable | As above; NASM 3.02 agrees |

This table is the single statement of truth for both implementation and documentation: `ax:` rejected, `.ax:` accepted, `mov:` accepted, `AX:` rejected, and `Foo`/`foo` are two symbols.

## 3. Rejected alternatives

| Alternative | Verdict | Reason |
| --- | --- | --- |
| (A) Reject all reserved words and mnemonics (D2 of v0.1) | Rejected | Measurement shows `mov:`/`org:`/`bits:`/`far:`/`rep:`/`segment:` can all be defined and then referenced by `jmp` normally (`90 EB FD`) with no conflict; rejecting them only manufactures a pointless difference from NASM |
| (B) Reject only segment registers (enough to report BUG-018's symptom) | Rejected | `ax:` (assembled as `FF E0`) and `byte:` (`size prefix requires a memory operand`) are equally unreachable and equally silent; leaving them is the next BUG |
| (C) Special-case `cs:` as a segment prefix (making `cs: xlatb` assemble `2E D7`) | Rejected | The segment override contract is "written outside the brackets, attached to a **memory operand**" (ADR-0009 §2), and overrides for no-operand instructions are carried by ADR-0013's prefix words; one thing does not get two spellings |
| (D) Check inside the symbol table's `lang_symtab_define` | Rejected | The symbol table does not know the concepts "register" and "width word", and pushing language rules into it would make it depend on the assembler's tables; the full name of a local label (`base.ax`) is already assembled there, making the judgement more convoluted |
| (E) Check in the first pass only | Rejected | The second pass would keep assembling with a symbol that failed to define, producing cascading diagnostics; work that costs nothing does not need saving |
| (F) No check at all, document it only | Rejected | The silent miscompilation of `ax:` (`jmp ax` really is an indirect register jump) cannot be removed by documentation, and the error site can be hundreds of lines from the definition |

## 4. Impact and compatibility

- **Language-visible behaviour**: the 14 spellings that used to pass silently now error (9 register names + 5 width words; the judgement is case-insensitive, so `AX:` and `ax:` are the same class; `.name:` local labels are not in the set). Self-audit of the repository (2026-11-18): `tests/**/*.tasm` and `temp/bios8086` contain **no** such label definitions, so existing Goldens and the cross-check matrix are unaffected.
- **Allowed set**: the second class behaves exactly as before (`mov:`/`org:`/`far:`/`rep:` and others can still be defined and referenced).
- **Diagnostics**: two new messages, both carrying a source position.
- **Out of scope for this card**: `fs`/`gs` are still not registers (`undefined symbol`); the segment-prefix-word semantics of `cs xlatb` are unchanged; the fresh names `..@N.name:` generated by `#local` come from the macro system, never enter the user namespace, and are not checked.

## 5. Verification criteria

1. 15 negative cases in `test_lang_asm`: `ax:`/`al:`/`es:`/`cs:`/`ss:`/`ds:`/`xmm0:`/`rax:`/`st:` (9 register cases) and `byte:`/`word:`/`dword:`/`qword:`/`tword:` (5 width-word cases), plus one `AX:` case locking "case-insensitive judgement"; assert the text and column number for each.
2. 13 positive cases (bytes must be asserted): a plain label (`90`), a local label (`90 EB FE`), `base: nop` + `.ax: nop` + `jmp .ax` (`90 90 EB FD`, local-name exemption), `mov:`/`org:`/`bits:`/`far:`/`short:`/`rep:` + `jmp <name>` (all `90 EB FD`), `_cs:` and `st0:` (whole-name match, `90 EB FD`), `cs xlatb` (`2E D7`), `mov ax, cs:[si]` (`2E 8B 04`).
3. Full Goldens, `nasm_diff_8086` and `iced_check_8086` show zero change.
4. Full Debug/Release ctest; the four documentation gates; one `+0.1` pass over the controlled documents.
5. Reproducing BUG-018's symptom: `cs: xlatb` changes from "assembles `D7`" to an error pointing at `cs`, with a note suggesting `cs xlatb` (the note is optional and decided in the card).

## 6. Implementation order

1. `lang_asm.c`: the `label_name_operand_word()` predicate (`reg_lookup ||
   width_prefix || st`) + the top-level `name:` call site in `asm_labels` (`.name:`
   local labels exempt).
2. Unit tests (15 negative / 13 positive + text and column numbers).
3. Documents: add one rule and its criterion to `syntax-v0.1.md` §9.1, and note in `keywords.md` that "names the operand position claims first must not be used as label names".
4. The card is TC-015.
