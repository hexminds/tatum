---
title: NASM `default rel|abs` global addressing defaults
adr_id: ADR-0083
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0083 NASM `default rel|abs` global addressing defaults

- **Status**: Accepted (2026-11-23T19:22:47+08:00; after TC-118 closed, the user chose to continue filling the remaining NASM gaps, starting with `default rel|abs`)
- **Date**: 2026-11-23 (TC-119)
- **Impact**: `src/lang_asm.c` (`default` directive, memory operand defaults), `src/preproc.c` (`%ifdirective default` name table), `src/diag_codes.def` (`AS249`), `tests/compare_nasm/nasm_syntax_matrix.py` and unit tests.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0048 (32-bit formats lack RIP-relative), ADR-0078 (`%ifdirective` capability criterion), ADR-0054 (evidence levels)

## 1. Background

`nasm_syntax_matrix`'s `default-rel` is still `gap:`:

```asm
bits 64
default rel
section .text
    mov rax, [x]
x:  dq 0
```

NASM emits `48 8B 05 00 00 00 00 ...`, while Tatum treats `default` as an unknown instruction and reports `AS121`. `[rel ...]` has long been supported; what is missing is **the global default** and switching back with `abs`. This card does only this one item; the other `rel-address` case in the matrix also contains `global f`, which is a separate gap for `-f bin` symbol declarations and is out of scope.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 compiled on Jun 28 2026; `nasm -f bin` read back byte by byte, script `temp/tc119/probe_default_rel.py` (temporary, not part of the gates).
- Source: the `D_DEFAULT` branch of NASM 3.02 `asm/directiv.c` (read-only verification).

### 2.2 Facts from the NASM source

```c
case D_DEFAULT: /* [DEFAULT] */
{
    enum ea_flags relabs_applies = EAF_NOTFSGS;
    bool eat_colon = false;
    stdscan_reset(value);
    while (!bad_param) {
        enum token_type type = stdscan(NULL, &tokval);
        if (type <= 0) break;
        switch (tokval.t_type) {
        ...
            case S_REL: globl.rel |= relabs_applies;
                        globl.reldef |= relabs_applies; break;
            case S_ABS: globl.rel &= ~relabs_applies;
                        globl.reldef |= relabs_applies; break;
        ...
            case ',': break;
        ...
        }
    }
}
```

Parameters are read as a token stream, commas are only separators; multiple `rel`/`abs` apply in order with **the last one winning**. Illegal parameters go through `invalid parameter to [default] directive`. The `fs`/`gs` qualifiers and `bnd`/`nobnd` are in the same branch and are not implemented by this card (see D6).

### 2.3 Byte-level samples (`bits 64`, `-f bin`)

| Source fragment | NASM 3.02 output (instruction part) |
| --- | --- |
| `mov rax, [x]` (no default) | `48 8b 04 25 08 00 00 00` (absolute SIB + disp32) |
| `default rel` + same | `48 8b 05 00 00 00 00` (RIP-relative) |
| `default rel` → `default abs` + same | absolute SIB |
| `default abs` → `default rel` + same | RIP-relative |
| `default rel` + `[abs x]` | absolute SIB (explicitly overrides the default) |
| `default abs` + `[rel x]` | RIP-relative (explicitly overrides the default) |
| `default rel` + `[x+8]` | `48 8b 05 08 00 00 00` (the symbol still counts as relative) |
| `default rel` + `[rbx+x]` | `48 8b 83 07 00 00 00` (with a base register the symbol is an absolute displacement) |
| `default rel` + `[0x1000]` | absolute SIB (pure constants are not made relative) |
| `default rel` + `[.x]` (local label) | RIP-relative |
| `default rel` written before `bits 64` | RIP-relative (the state is not position-dependent) |
| `default rel` / `default abs` under `bits 32` | both accepted, still absolute `a1 disp32`, no warning |

## 3. Decision

- **D1 Scope**: recognize the `default` directive only under `--syntax=nasm`; in the default Tatum dialect it remains an unknown statement, semantics unchanged.
- **D2 Syntax and state**: add a position-class directive `asm_default()`, accepting a whitespace- or comma-separated sequence of `rel` / `abs`, with the last one written to `Asm.default_mode` (`-1` undeclared / `0` abs / `1` rel). No arguments, unknown arguments, `fs`/`gs`/`bnd` etc. all report the new code `AS249`. It produces no bytes and does not advance position; with a label prefix it only records that a statement occurred, like other position directives.
- **D3 Memory defaults**: explicit `[rel ...]` / `[abs ...]` in `Operand` parsing still take precedence. For a plain `[...]` with `bits == 64`, no base/index and a symbol-bearing displacement, set `rip_rel` if `default_mode == rel`; if `default_mode == abs`, explicitly do not (including turning off the object format's existing Tatum default RIP-relative). When undeclared, the existing criteria stay: bin absolute, object formats still default to RIP-relative. **Pure constants are not made relative**, and neither are operands with base/index.
- **D4 Non-64-bit**: `default rel` and `default abs` are both legally stored; at encoding time, `bits != 64` produces no RIP-relative; explicit `[rel ...]` is still rejected with the existing `AS030`.
- **D5 Capability answers**: add `default` to `preproc.c`'s `ASM_DIR_NAMES`, so `%ifdirective default` and `%isdirective(default)` go from 0 to 1, same source as the `asm_body()` dispatch chain (ADR-0078).
- **D6 Explicitly not done**: per-segment defaults `default fs rel` / `default gs abs`, and `default bnd` / `default nobnd`; these arguments are rejected with `AS249` by this card, not "silently swallowed if it looks plausible". The bracket form `[default rel]` is not included in the lang dialect either (the post-preprocess expansion chain conflicts with the existing bracketed memory operand).
- **D7 Listing and diagnostics**: `default` is a position-class statement; it does not enter `LST_KIND_INSN`/`DATA`, does not change `xref`, `; stats` or the `org` position-check criteria. No diagnostic codes beyond `AS249`.

## 4. Alternatives

- **A Just add a `%define` line in the matrix to bypass**: distorts the criterion; rejected.
- **B Make `default rel` rewrite source text during macro expansion**: cannot change the final memory encoding choice and breaks line/column mapping; rejected.
- **C Make bin mode unconditionally default to RIP-relative**: would change existing bytes without `default`, breaking ADR-0074's dialect isolation; rejected.
- **D Also change the object format default to NASM's absolute**: that is Tatum's existing semantics (ADR-0031 / object-format design), beyond this card; only override when the user explicitly writes `default abs`, and leave undeclared as-is.

## 5. Risks and verification

- The default is global state and must be initialized consistently across both passes and relaxation rounds; otherwise the first pass computes length as absolute while the second writes relative bytes, misaligning.
- `default abs`'s override for object formats must apply only to operands **without an explicit rel/abs**; existing `[rel sym]` cases and corpus must not regress.
- Verification: `nasm_syntax_matrix` deletes the `gap` for `default-rel`, and adds positive/negative cases for abs switching back, explicit override, 32-bit acceptance and illegal arguments; `nasm_corpus_syntax` 71/71 and `nasm_macro_matrix` 186 cases do not regress; Debug/Release CTest, `unit_tests.py` and the seven documentation gates all green.
