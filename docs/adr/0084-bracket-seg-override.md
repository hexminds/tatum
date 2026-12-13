---
title: NASM segment override inside brackets `[es:di]`
adr_id: ADR-0084
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0084 NASM segment override inside brackets `[es:di]`

- **Status**: Accepted (2026-11-24; after TC-119 closed, the user chose to fill `[es:di]` first per ADR-0074 §4.2's priority)
- **Date**: 2026-11-24 (TC-120)
- **Impact**: `src/lang_asm.c` (`parse_mem()` and the shared segment-override validation function), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c` and docs.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0009 (the three deliberate deviations of segment override), ADR-0031 D5 (long mode recognizes only fs/gs), ADR-0054 (evidence levels)

## 1. Background

`nasm_syntax_matrix`'s `brackets-seg` is still `gap:`:

```asm
bits 16
mov ax, [es:di]
```

NASM 3.02 emits `26 8B 05`, the same bytes as `es:[di]`; Tatum reports `AS029` (`segment override must be written outside the brackets`). ADR-0009 §3 lists "only outside the brackets" as a deliberate deviation, but that protects existing semantics under Tatum's default dialect; `--syntax=nasm` aims to accept NASM source, and there is no reason to keep this restriction in that dialect.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 compiled on Jun 28 2026; `nasm -f bin` read back byte by byte (temporary script, not part of the gates).
- Consistent with ADR-0074 D4: the criterion is byte-identical output, not "Tatum does not report an error".

### 2.2 Byte-level samples (`-f bin`)

| Source fragment | NASM 3.02 output |
| --- | --- |
| `bits 16` + `mov ax, [es:di]` | `26 8B 05` |
| `bits 16` + `mov ax, [es:di+4]` | `26 8B 45 04` |
| `bits 16` + `mov ax, [cs:bx]` | `2E 8B 07` |
| `bits 32` + `mov eax, [fs:eax]` | `64 8B 00` |
| `bits 16` + `jmp far [es:bx+si+8]` | `26 FF 68 08` |
| `bits 16` + `les dx, [es:di+0x10]` | `26 C4 55 10` |
| `bits 64` + `mov rax, [es:rbx]` | `26 48 8B 03` (NASM still emits the prefix) |
| `bits 64` + `mov rax, [fs:rbx]` | `64 48 8B 03` |
| `bits 16` + `mov ax, [bx+es:di]` | error `invalid segment override` |
| `bits 16` + `mov ax, [es:ds:di]` | error `conflicting segment overrides` |
| `bits 16` + `mov ax, ds:[es:bx]` | error `conflicting segment overrides` |
| `bits 16` + `mov ax, [di:es]` | error `invalid segment override` |

## 3. Decision

- **D1 Scope**: accept segment overrides inside brackets only under `--syntax=nasm`; the default Tatum dialect still reports `AS029`, and ADR-0009 §3's deliberate deviation for the default dialect is unchanged.
- **D2 Syntactic position**: only the "segment register + colon" at the **first** position inside brackets is recognized, stripped, and the rest parsed as the existing address expression. Misplaced forms like `[bx+es:di]` and `[di:es]` are still rejected (the former falls into the existing `AS029`, the latter into an address-expression error), matching NASM's `invalid segment override` in rejection.
- **D3 Reuse validation**: add `apply_seg_override()` so the outside-brackets path (`es:[bx]`) and the inside-brackets path share one set of checks—`reg_cpu_allows()`'s cpu level, the `AS056` for 64-bit recognizing only `fs`/`gs`, and the duplicate-override `AS228`. Do not duplicate rules, avoiding gate drift between the two spellings.
- **D4 Conflicting forms**: `[es:ds:di]` and `ds:[es:bx]` report `AS228` in Tatum (at most one segment override per instruction). NASM's wording is `conflicting segment
  overrides`; the meaning is the same and no new diagnostic code is added.
- **D5 Long mode**: under 64-bit, `es:`/`cs:`/`ss:`/`ds:` still report `AS056` per ADR-0031 D5, not following NASM's emission of an invalid prefix. `fs:`/`gs:` are accepted normally. This is a known deviation explicitly registered in ADR-0074 §4.2, pinned in the matrix as a `gap:`.
- **D6 Diagnostics**: no new diagnostic codes; the wording and goldens of `AS029` / `AS056` / `AS228` are unchanged. If the inside-bracket form appears in the default dialect, `AS029`'s "write it outside the brackets" suggestion still holds.
- **D7 Encoding**: do not touch prefix emission. `op->seg` is emitted by `emit_seg_prefix()` in the existing order (after rep/lock, before `0x66`/REX); all six segments are available in 16/32-bit modes.

## 4. Alternatives

- **A Accept `[es:di]` in both dialects**: changes the default dialect's language-visible behavior and would touch ADR-0009 §3's existing contract and negative tests; this card only fills nasm compatibility; rejected.
- **B Rewrite `[es:di]` to `es:[di]` in the preprocessor**: requires understanding nested brackets and strings, high risk of breaking line/column mapping, and `parse_mem` already knows the segment register; rejected.
- **C After accepting, still emit the `es:` prefix in 64-bit to chase NASM**: conflicts with ADR-0031 D5 and emits a prefix the hardware ignores, more dangerous than rejecting; rejected.
- **D Also interpret misplaced forms (`[bx+es:di]`) as a segment override on `di`**: NASM itself rejects them, and it would blur the meaning of "segment override applies to the whole memory operand"; rejected.

## 5. Risks and verification

- Inside-bracket prefix stripping must happen before bracket allocation and `dword` address-size forcing; otherwise `[es:di+4]` treats `es:` as a symbol in the expression. Implementation order follows D2.
- The recursive entry strips only one level; duplicate overrides are stopped by `op->seg` already being set, never silently overwritten.
- Verification: matrix `brackets-seg` turns `same`, adding positive cases for disp, 32-bit, far indirect, `les` and negative cases for misplacement/conflict, 64-bit `es` as `gap` and `fs` as `same`; unit tests cover the same sample set byte by byte; Debug/Release CTest, `unit_tests.py` and `nasm_corpus_syntax` / `nasm_macro_matrix` do not regress.
