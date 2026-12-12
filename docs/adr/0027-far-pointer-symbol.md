---
title: Symbol evaluation in far pointers (bin) and the boundary of "no relocations"
adr_id: ADR-0027
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0027 Symbol evaluation in far pointers (bin) and the boundary of "no relocations"

- **Status**: Accepted (the user chose "far-pointer symbols/relocations" from the "next step" card on 2026-11-18; the scope was narrowed by measurement, see the last paragraph of §1)
- **Date**: 2026-11-18
- **Impact**: `src/lang_asm.c` (the far-pointer branch of `parse_operand` and a comment in `emit_far_form`), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` (§9.7), `docs/03-requirements.md` (FR-67 / FR-77), `docs/07-traceability.md`, `docs/guide-user-manual.md` (and `.tex`), `docs/development-{status,log}.md`, `docs/plan/roadmap.md`
- **Prerequisite**: ADR-0009 (far-pointer syntax and encoding boundary, the constant constraint in §2(2)), ADR-0024 §8.2 (offset width follows the mode), ADR-0016 (symbolic offsets in moffs)

## 1. Context and problem

ADR-0009 §2(2) requires **both sides of a far-pointer immediate to be 16-bit constants**:

> `seg` and `off` must be 16-bit constants (`0..0xFFFF`); symbols, expressions and registers all error. Rationale: bin output has no notion of relocation, elf64's 64-bit mode does not accept `EA`/`9A`, and decidability beats expressiveness.

ADR-0009 §5 lists "far-pointer symbols/relocations" as a trigger for review, `development-status.md`'s gap table has carried the item ever since, and it is the **only real capability gap** registered on the instruction-set side after TC-027.

Reviewing the current state, that gap is really **two things**, one of which is empty:

| Item | Conclusion (measured 2026-11-18) |
| --- | --- |
| "relocations" | **does not exist under the current output formats**. `--format=elf64` accepts only `bits 64` (`bits 16 requires flat binary output`), and long mode has no `ptr16:16` / `ptr16:32` form of `jmp`/`call` - with the form absent, there is no field to relocate |
| "symbols" | **a real gap**. Under `-f bin` a symbol has a definite absolute address (`org` participates) and is decidable, yet the syntax layer rejects it outright |

**Memory** forms such as `jmp far [bx+sym]` have long accepted symbols (through `disp`'s normal relocation/evaluation path); only the immediate form is missing:

```
bits 16
org 0x7C00
jmp 0x1000:target      ; now: error: far pointer operands must be constants
target: nop            ; expected: EA 05 7C 00 10 (same bytes as NASM 3.02)
```

Two properties relevant to implementation:

1. **The length is independent of the value**: the segment is always 2 bytes and the offset 2 (`bits 16`) or 4 (`bits 32`) bytes, entirely decided by the mode (ADR-0024 §8.2). A symbol therefore introduces no relaxation problem of "guess the length on the first pass, grow it on the second": two passes at a fixed length, no iteration.
2. **A symbol's value is an absolute address**: under `org 0x7C00` the value of `target` is `0x7C05`, evaluated exactly as `moffs`' symbolic offset is (ADR-0016), with no segment-base conversion.

## 2. Decision

### D1 The offset side accepts constant expressions (including symbols), evaluated to an absolute address

Remove the syntax layer's constant restriction on `fp_off` and keep the existing emit-time evaluation and range check. Evaluation matches NASM 3.02: a symbol takes its **absolute address** (`org` participates) and expressions such as `target+4` evaluate as usual.

```
bits 16
org 0x7C00
start:
    jmp 0x1000:target     ; EA 05 7C 00 10
    call 0x1000:target    ; 9A 05 7C 00 10
    jmp 0x1000:target+4   ; EA 09 7C 00 10
target: nop
```

The cost is that users must work out for themselves that "the offset is an absolute address, not an offset within the segment": with segment base `0x1000`, an in-segment `0x05` requires `jmp 0x1000:target-0x10000`. That matches `moffs` and `[disp]` (this repository has no notion of "segment-base conversion"), and is written into `syntax` §9.7.

### D2 The segment side must still be a constant, a deliberate divergence from NASM

NASM 3.02 allows a symbol on the segment side (`jmp start:0x10` → `EA 10 00 05 7C`, taking `start`'s absolute address `0x7C05` as the segment base outright). This repository rejects it:

```
error: far pointer segment must be a constant (0..0xFFFF); a label's value
       is an address, not a segment selector
```

Rationale: a label's value is an **address** while a segment base is a **segment selector / paragraph base**, and the two differ by a `/16` conversion; NASM's spelling encodes bytes but corresponds to nothing semantically, so it is "encodable yet almost always wrong". Nor is there a "user wants to type less" scenario on the segment side - segment bases come from constants or load-time selectors, not link-time addresses.

### D3 No relocation type is introduced

`elf64` has no `EA`/`9A` (long mode has no immediate far jump with `ptr16:64`), and `bits 16`/`bits 32` can only produce flat binary, so **no current output format needs a far-pointer relocation**. The `a->bits == 64` branch of `parse_operand` (`far pointer is not available in
64-bit mode`) stays as it is, which is the final answer for the elf64 scenario.

Should ELF32 or 16-bit object files ever appear, far pointers would then need relocations - at which point the ELF must define the types and additivity of the "segment field" and "offset field" separately, which is independent work (§5).

### D4 The range check stays at emit time

`emit_far_form()`'s range check does not move: the first pass takes a symbol as 0 (`eval_maybe_symbol`'s existing behaviour) and the second checks the real value against `0..0xFFFF` / `0..0xFFFFFFFF`, with the wording unchanged. No "also check the range at the syntax layer" - the syntax layer has no symbol values, and doing so would split one criterion into two ("constants at the syntax layer, symbols at emit time").

### D5 Documentation

- `syntax-v0.1.md` §9.7: change "a far pointer's segment and offset must be 16-bit constants, and a symbol reports `far pointer operands must be constants`" to "the segment must be a constant; the offset may be a constant expression (including symbols), evaluated to an absolute address", and state the divergence from NASM on the segment side.
- Rewrite the corresponding sentence of FR-67; add **FR-77** recording this capability (decidability + two fixed-length passes + the segment-side rejection).
- The user manual's error table drops `far pointer operands must be constants` in favour of the new segment-side message (`.md` and `.tex` come from one source; change both).

## 3. Alternatives and why they were rejected

| Alternative | Why rejected |
| --- | --- |
| Keep "both sides are constants" | under `-f bin` a symbol has a definite value, so rejecting it just pushes a decidable addition onto the user; and the elf64 side has no such form at all, so this was never about "fearing mistakes" |
| Make elf64 support far pointers too (adding a relocation type) | elf64 only does `bits 64`; long mode has no immediate far jump with `ptr16:16`/`ptr16:32`, so there is no field to carry it |
| Allow symbols on the segment side too (NASM's behaviour) | a label value is an address and a segment base is a selector, differing by a `/16` conversion; it encodes bytes with no semantic counterpart (D2) |
| After allowing symbols on the offset side, widen further to "any bit-pattern truncation" | conflicts with the existing "over-wide immediates error" trade-off (ADR-0025): this repository always errors, never truncates silently |
| Make `far`-qualified immediates use `GPR`'s `iz` suffix | `iz` expresses only "one field, width follows the operand", whereas a far pointer is "two fields, off then seg" (the same reason as ADR-0009 §3) |

## 4. Consequences

**Positive**

- The "only real capability gap" in the gap table is cleared: under `-f bin`, `jmp`/`call <seg>:<sym>` encodes byte for byte like NASM, unified with the symbol rules of `moffs` and `[disp]`.
- The language layer's decidability does not degrade: fixed length, and the range is still decided solely at emit time, consistently across both passes.
- The documentation no longer carries an "awaiting an independent task" gap, and the review trigger changes from "implement relocations" to "ELF32/16-bit object files appear".

**Negative**

- One more deliberate divergence from NASM (symbols on the segment side), registered in `syntax` §9.7's divergence list.
- The "the offset is an absolute address" rule needs explaining, with an example in §9.7 - not merely "symbols are supported".
- The error vocabulary grows from one message to two (the segment side is new), so the user manual's error table must follow.

## 5. Not covered

- Relocations for ELF32 / 16-bit object files (the types of the segment and offset fields would only need defining then).
- Segment-base conversion (`jmp 0x1000:target` does not do `target - 0x1000*16`; the user writes the subtraction).
- `extern` / cross-section symbols in far pointers (`-f bin` has no linking, so a symbol must resolve within this file).
- The 64-bit form of far pointers (no such encoding in long mode; `bits 64` always errors, an existing boundary from ADR-0024 §8.2).

## 6. Evidence

Measured with NASM 3.02 (`nasm -v` → `NASM version 3.02 compiled on Jun 28 2026`), `-f bin`, verified with `xxd`:

| Source (`bits 16` + `org 0x7C00`) | NASM bytes | Tatum (after this ADR) |
| --- | --- | --- |
| `jmp 0x1000:target` (`target` at `0x7C05`) | `EA 05 7C 00 10` | same |
| `call 0x1000:target` | `9A 05 7C 00 10` | same |
| `jmp 0x1000:target+4` | `EA 09 7C 00 10` | same |
| `jmp 0x1000:target` without `org` | `EA 05 00 00 10` | same |
| `jmp start:0x10` (`start` at `0x7C05`) | `EA 10 00 05 7C` | **error** (D2) |
| `bits 32` + `org 0x10000`: `jmp 0x1000:target` | `EA 07 00 01 00 00 10` | same |

Other evidence:

- Current-state measurement (`temp/build-v2/bin/Debug/tatum.exe`): `bits 16 / cpu 8086 / jmp 0x1000:0x5678` → `EA 78 56 00 10` (constants work); `jmp 0x1000:target` → `error: far pointer operands must be constants`; `jmp far [bx+tgt]` → `90 FF AF 00 7C` (memory forms have always accepted symbols).
- `--format=elf64` + `bits 16` → `error: bits 16 requires flat binary output`; a far pointer under `bits 64` → `error: far pointer is not available in 64-bit mode`.
- Code locations: the far-pointer branch of `parse_operand` in `src/lang_asm.c` (the `expr_has_symbol` check), `emit_far_form()` (evaluation + range), `eval_maybe_symbol()` (the two-pass rule).
- `docs/syntax-v0.1.md` §9.7, `docs/03-requirements.md` FR-67, `docs/design-insn-tables.md` §5 (the implementation record for the `FAR` spec).
- The user chose "far-pointer symbols/relocations (recommended)" from the "next step" card on 2026-11-18.
