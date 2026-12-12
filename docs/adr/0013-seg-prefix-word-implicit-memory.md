---
title: Segment prefix words for instructions with implicit memory access
adr_id: ADR-0013
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0013 Segment prefix words for instructions with implicit memory access

- **Status**: Accepted (confirmed by funnyddq on 2026-11-18, landed with TC-012; scope is `xlat`/`xlatb` + `lods*`/`movs*`/`cmps*`)
- **Date**: 2026-11-18
- **Amends**: the scope of ADR-0009 §2(1) "always error when there is no memory operand"
- **Scope**: `src/lang_asm.c`, `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_diff.py`, `docs/syntax-v0.1.md`, `docs/requirements.md`, `docs/traceability.md`
- **Related**: FR-65 (`bits 16` and 8086 support), ADR-0009 (segment override and far pointers), ADR-0012 (8086 completeness), BUG-018 in `.ai/bug-log.md`

## 1. Context and problem

The rule ADR-0009 §2(1) established is: a segment override must be written `es:[bx]` and **must be attached to a memory operand**; with no memory operand (`es mov ax, bx`) it always errors, rather than following NASM's "prefix statement" semantics.

That rule has a hole on `xlat` and the string instructions: **their memory operand is implicit**.

| Instruction | Implicit access | Overridable |
| --- | --- | --- |
| `xlat` / `xlatb` | `AL ← DS:[BX+AL]` | Yes (DS is replaceable) |
| `lodsb`/`lodsw`/`lodsd`/`lodsq` | `AL/AX/EAX/RAX ← DS:[SI]` | Yes |
| `movsb`/`movsw`/`movsd`/`movsq` | source `DS:[SI]` → destination `ES:[DI]` | source yes, destination no |
| `cmpsb`/`cmpsw`/`cmpsd`/`cmpsq` | compare `DS:[SI]` with `ES:[DI]` | source yes, destination no |
| `stosb`/…, `scasb`/… | only `ES:[DI]` | **No** |

Since the source has no bracket to hang it on, a segment override has nowhere to go syntactically — this is an **expressiveness gap**, not an encoding gap (ADR-0009 already built the path that emits the `2E` prefix byte).

The real cost of the gap: `XLAT CS:table` is legal MASM spelling, and the IBM 5150 BIOS uses exactly that (two `2E D7` in the original ROM prove it); Tatum cannot express it, so one writes the semantically equivalent `mov al, cs:[bx]` (`2E 8A 07`, one byte more per site).

Another contributing factor: `cs: xlatb` (with the colon) is **silently treated as a label definition** in Tatum (BUG-018), which shows the prefix-versus-label boundary needs redrawing anyway; rather than making users guess between two interpretations, it is better to nail down the legal shape.

## 2. Decision

**(1) Add a "segment prefix word": `es` / `cs` / `ss` / `ds` may be the first word of a statement and apply to the instruction in the same statement**, on the same layer as the existing `rep` / `lock` (`PrefixKind` / `prefix_kind` / `prefix_byte` / the emission point), and **not** a cross-statement semantic. `cs xlatb` assembles to `2E D7` and `cs movsd` to `2E 66 A5` (the segment prefix precedes `0x66`, matching measurement against NASM 3.02).

**(2) The opening is limited to instructions with "no explicit operand + an overridable segment"**:

- `xlat` / `xlatb`
- `lodsb` / `lodsw` / `lodsd` / `lodsq`
- `movsb` / `movsw` / `movsd` / `movsq` (source operand)
- `cmpsb` / `cmpsw` / `cmpsd` / `cmpsq` (source operand)

Every combination outside that set errors, and the diagnostic distinguishes three cases:

| Spelling | Result |
| --- | --- |
| `cs xlatb` / `cs lodsb` / `cs movsb` / `cs cmpsb` | Legal, emits `2E` |
| `cs stosb` / `cs scasb` | **Error**: the destination `ES:[DI]` segment cannot be overridden |
| `cs add ax, bx` | Error: the instruction has no implicit memory access |
| `cs mov ax, [bx]` | Error: with an explicit memory operand, write `cs:[bx]` |

**(3) `stos*` / `scas*` are rejected outright, deliberately diverging from NASM**: their only memory access is `ES:[DI]`, and the ES segment cannot be overridden (SDM Vol.1 §3.7.1.1), so the hardware ignores the prefix. NASM 3.02 silently assembles `2E AA`; Tatum errors, because "accepting a spelling that exists at the byte level but does nothing semantically" turns typos into silent output differences. Recorded in the deviation list in `syntax-v0.1.md` §9.7.

**(4) Instructions with explicit operands are still rejected** (keeping ADR-0009 §2(1)'s conclusion), but **the reason is rewritten**: the original record's reason was "a prefix is a cross-statement semantic acting on the next instruction, and after macro expansion 'the next instruction' is undecidable" — that reason stopped holding once `rep`/`lock` landed (they are same-statement prefix words too). **The real reason** is "do not give one thing two spellings": `es:[bx]` already expresses it, and allowing `es mov ax, [bx]` as well would give the language two equivalent spellings, with the prefix scoping differently in the two positions (operand level versus instruction level), which makes it easy to write self-contradictory sentences such as `es mov es:[bx], ds:[si]`.

**(5) Effective only under `bits 16`** (consistent with ADR-0009 §2(1)). `bits 64` errors: in 64-bit mode only `fs`/`gs` are meaningful, and they are not yet defined in `tools/regs.dat`.

**(6) Prefix words do not combine**: at most one prefix word per statement, `rep cs movsb` errors (following the existing "prefixes do not stack" rule). This is an **explicit non-goal** — ordering prefixes and defining a combination matrix for each would be needed, and the material contains zero cases.

**(7) Prefix words do not span lines**, following the existing `rep`/`lock` semantics: `cs` alone on a line reports `'cs' must be followed by an instruction` and does **not** carry the prefix to the next line.

This is a deliberate divergence from NASM: NASM treats prefixes as bytes, so `cs` on one line and `xlatb` on the next assembles to `2E D7`, `rep` followed by `db 0x90` even glues into `F3 90`, and a lone `rep` at end of file emits a bare `F3`. Tatum's model is "prefix word + instruction" sharing one statement:

- Statement splitting happens in `lang_exec.c` (`lang_ir_push`): a line or a `;` segment is one statement, with no cross-line continuation; `encode_insn` only looks for a following instruction in the **token sequence of the same statement**, and the front end has no "pending prefix" state.
- `#repeat`/`#macro` expand whole statements, so a same-statement prefix can never be cut off; this is the real reason ADR-0009 §3 rejected "cross-statement prefixes" ("the next instruction" is undecidable), and that reason does not hold for same-statement prefixes — `rep movsb` has always worked that way.
- It also avoids ownerless output such as a bare prefix byte: NASM allows a statement that produces only prefix bytes, Tatum does not.

## 3. Alternatives and why they were rejected

| Alternative | Reason for rejection |
| --- | --- |
| Use bracket form `xlatb cs:[bx]` / `xlat cs:[bx]` | `xlat`'s `[bx]` is not an addressable operand, only a semantic placeholder; accepting it would require a special case for "formally a memory operand, but does not participate in encoding", and there would be no basis for what `cs:[si]` or `cs:[di]` mean. NASM 3.02 does not accept `xlatb cs:[bx]` either |
| Open it for `xlat` only and ignore the string instructions | Same mechanism, same family; covering only one would leave a reasonless inconsistency ("`cs xlatb` works, `cs movsb` does not"). The string instructions' source operand is inherently overridable, which is the common spelling for this family |
| Follow NASM completely: any instruction may take a prefix, including `cs stosb` | Silently accepts bytes with no semantic effect, conflicting with "explicit over implicit"; it also contradicts item (4)'s rejection of `es mov ax, [bx]` |
| Support prefix combinations (`rep cs movsb`) | Requires ordering the prefix bytes plus a legality matrix for combinations — an expansion with no demand (zero cases in the BIOS material) |
| Adopt NASM's byte-level prefix model (cross-line, glue with data, stand alone) | Once a prefix is detached from its instruction it has no scope, and after `#repeat`/`#macro` expansion "the next instruction" is undecidable (ADR-0009 §3's original rejection reason); it also permits ownerless output consisting only of prefix bytes. Tatum uses the same-statement "prefix word + instruction" model, at the cost of two spelling differences (cross-line, `cs stosb`) and the benefit that a prefix always has an explicit target |
| Treat `cs:` (with the colon) as a segment override too | Directly conflicts with statement-label syntax, and NASM rejects it as well. That is what BUG-018 (label names unchecked) should fix, not a reason to open the hole here |

## 4. Consequences

**Positive**

- `cs xlatb` → `2E D7`, matching MASM's `XLAT CS:table` and NASM's `cs xlatb` three ways. The IBM 5150 port can drop the `mov al, cs:[bx]` fallback, and at those two sites the output aligns byte for byte with the original ROM (the fallback cost one extra byte per site, so removing it moves the length difference from 31 to 33, that is `-27 - 6`).
- Reuses the existing prefix layer: about 40 lines of new code plus two static sets; `resolve_rip_fixes`' "prefix is 1 byte" assumption still holds (a segment prefix is 1 byte too).
- Every error path is decidable: unmet no-operand requirement, fixed ES segment, non-16-bit mode, prefix stacking — each has a negative case.

**Negative and costs**

- `PrefixKind` grows from 5 values to 9. The existing `default: return "lock"` in `prefix_name()` must become exhaustive — otherwise a segment prefix gets called `lock` in diagnostics (a must-fix point this ADR calls out by name).
- Two new deliberate divergences from NASM (rejecting `cs stosb`, prefixes not spanning lines), both to be written into `syntax` §9.7. The cross-line one especially must be made known: a "prefix on its own line" spelling copied from NASM errors in Tatum, and the error says "no instruction after the prefix" rather than "segment prefixes unsupported", which is easy to misread as the feature being missing.
- The rejection of `stos`/`scas` rests on the SDM fact that ES cannot be overridden; if `fs`/`gs` under `bits 32` are supported later, the overridable set must be re-listed per mode.

## 5. Re-review triggers

- `fs`/`gs` segment prefixes are to be supported (they must first be defined in `tools/regs.dat`, and are meaningful only under `bits 64`).
- Prefix combinations (`rep cs movsb`) are to be supported.
- Cross-line prefixes (`cs` alone on a line, then the next instruction) are to be supported — that is a model change at the `rep`/`lock` layer, unrelated to this ADR, and needs its own decision.
- `bits 32` is implemented (G4) — at that point the width-prefix combination of `cs lodsd` must be re-verified.
- If real code turns out to depend on "`cs stosb` assembles", item (3) degrades to a warning.

## 6. Evidence

- SDM Vol.2 `XLAT`/`XLATB`: `AL ← DS:[(E)BX + AL]`, segment overridable (`docs/reference/sources.md` S-01).
- SDM Vol.1 §3.7.1.1: the destination operand of `stos`/`scas` is fixed at `ES:[DI]`, and ES cannot be overridden.
- Measured with NASM 3.02 (`docs/reference/sources.md` S-02): `cs xlatb` → `2E D7`, `es xlatb` → `26 D7`, `ss xlatb` → `36 D7`, `ds xlatb` → `3E D7`, `cs movsd` → `2E 66 A5`, `cs stosb` → `2E AA` (silently accepted, no semantic effect).
- Measured current Tatum behaviour: `cs xlatb` reports `unsupported instruction 'cs'`; `cs: xlatb` parses as a label definition (BUG-018); `rep` then a newline then `movsb` reports `'rep' must be followed by an instruction` (prefixes do not span lines, existing semantics).
- NASM's prefix is **byte level**: `rep` then newline then `movsb` → `F3 A4`; `rep` then newline then `db 0x90` → `F3 90`; a lone `rep` at end of file → bare `F3`; `cs` then newline then `xlatb` → `2E D7`.
- MASM side: `XLAT [[segment:]table]`, where the segment override hangs on the optional table operand and the table name does not participate in encoding (IBM 5150 BIOS `PCBIOS.ASM` lines 2161 and 2224: `XLAT CS:K11` / `CS:K9`).
