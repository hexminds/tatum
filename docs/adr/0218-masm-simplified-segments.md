---
title: --syntax masm simplified segment model (first batch, tiny/small)
adr_id: ADR-0218
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0218 `--syntax masm` simplified segment model (first batch: tiny/small)

- **Status**: Accepted (2026-12-10, the user picked "simplified segment model" as MASM's next
  batch and confirmed this ADR the same day)
- **Prerequisite**: ADR-0217 (`--syntax masm` basic batch)
- **Impact**: `src/lang_asm_directive.c`, `src/lang_asm.c`,
  `src/lang_asm_output.c`, `src/lang_asm_internal.h`, `src/diag_codes.def`,
  `tests/`, `docs/`

## 1. Background

ADR-0217's first batch supports only explicit `SEGMENT AT <paragraph>`. Common MASM source uses the
simplified segment directives (`.MODEL` plus `.CODE`/`.DATA`/…), leaving segment bases to the linker.
Tatum's `masm` currently emits `-f bin` with no linker, so it must define a **deterministic,
reproducible** segment arrangement or such sources cannot be supported.

## 2. Decision

### D1 First-batch models: tiny and small

- `.MODEL tiny [, language-type]` and `.MODEL small [, language-type]`;
  the language type (C/PASCAL/STDCALL/…) is accepted and ignored.
- `compact/medium/large/huge` report `AS282` and are left to later batches.
- `.MODEL` may appear only once and only before any code or data; otherwise `AS282`.

### D2 Simplified segment directives and their mapping

| Directive | tiny | small |
| --- | --- | --- |
| `.CODE [name]` | `_TEXT` | `_TEXT`; a `name` reports `AS282` |
| `.DATA` | `_TEXT` | `_DATA` |
| `.DATA?` | `_TEXT` | `_BSS` (uninitialised data only) |
| `.CONST` | `_TEXT` | `CONST` |
| `.STACK [n]` | records the stack size only, no file bytes | `STACK`, default 1024 bytes, no file bytes |
| `.FARDATA [name]` | reports `AS282` | `FAR_DATA` / `FAR_DATA_<name>` |

Using any of these directives without `.MODEL` reports `AS282`. Simplified segments and explicit
`SEGMENT AT` are mutually exclusive: mixing them reports `AS282`.

### D3 Deterministic bin layout

- all simplified segments are marked absolute (`absolute = true`), and the assembler assigns
  paragraph bases **after the first pass, before the second**; symbol values stay section-local
  offsets, and `SEG` returns the paragraph base.
- fixed order: `_TEXT` → `_DATA` → `CONST` → `_BSS` → `STACK` →
  `FAR_DATA*`; within a role, source order. Each segment starts on a 16-byte boundary and bases grow
  from 0 (`base = align16(cursor)`, `cursor = base + size`).
- `.DATA?`/`.STACK` occupy address space and produce no initialised bytes; if a later segment
  follows, the gap in the file is filled per the existing `--rom-fill` rule (0x00 by default).
- no PSP, EXE header or `ORG 100h` is inserted. tiny's COM layout is the user's explicit
  `ORG 100h`, and the file then contains that prefix; documented.

### D4 Predefined symbols

After base assignment, numeric `EQU`s are written:

- `@code` = `_TEXT`'s paragraph value;
- `@data` = `DGROUP` = tiny's `_TEXT` / small's `_DATA` paragraph value;
- `@stack` = tiny's `_TEXT` / small's `STACK` paragraph value;
- `@CodeSize` / `@DataSize` = 0 (small/tiny are both near);
- `DGROUP` as an alias of `@data`.

`ASSUME` is still ignored per ADR-0217, so the user must load `DS` themselves.

### D5 Diagnostics

- unsupported models, mixing `SEGMENT AT`, a named `.CODE`, `.FARDATA` under tiny, initialised data
  in `.DATA?`, and simplified segments without `.MODEL`:
  all report `AS282` with a source location.
- `.STACK`'s argument must be a constant; a negative value reports `AS263`.

### D6 Out of scope

Object formats, the `GROUP` directive, `compact/medium/large/huge`, language-type semantics,
automatic PSP/EXE headers, `.FARDATA?`, and `.MODEL`'s `NEARSTACK/FARSTACK` modifiers
are all out of scope.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Order segments as they appear in the source | The same source would produce different output in a different writing order, violating INV-08; the MASM linker also sorts by group/class |
| tiny inserts `ORG 100h` automatically | `-f bin` would emit a 0x100-byte prefix and clash with an explicit `ORG`; COM semantics should be the user's decision |
| Leave simplified segments non-absolute | `SEG` has no value and the ROM image would not include them, which is the same as not implementing it |
| Do all six models in the first batch | far code/data needs new operand defaults and multi-code-segment rules, far beyond this batch |

## 4. Consequences and review

- Positive: everyday small/tiny MASM sources assemble directly under `-f bin`, and `SEG`/`@data`
  are available.
- Negative: the layout is Tatum's own deterministic rule and is not a real linker's output; 32/64-bit
  simplified segments are not in this batch.
- Review trigger: when a far model, object format, PSP/EXE header or `.FARDATA?` is needed.
