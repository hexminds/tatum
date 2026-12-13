---
title: NASM -O optimization-level switch
adr_id: ADR-0091
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0091 NASM `-O` optimization-level switch

> **Erratum and supersession (2026-12-10, ADR-0213)**: D2/D5/D6 have been superseded by ADR-0213 —
> `-O0`/`-O1` now encode per NASM's three levels and no longer report `CL022`. D1/D3/D4 remain valid
> (short option only, value parsing, last one wins; `CL022` is kept only for "illegal value").
> In the §2.2 table, the `-O1` column for `mov rax, 1` is wrong (it originally read `B8 01 00 00 00`);
> the same version of NASM 3.02 measures `48 B8 01 …` (10 bytes), and ADR-0213 §2.1 is authoritative.

- **Status**: Accepted (2026-11-24; TC-127)
- **Date**: 2026-11-24
- **Impact**: `src/cli.c` (option table), `src/diag_codes.def`, `tests/unit_tests.py` and documentation.
- **Related**: ADR-0074 (NASM dialect specification and the §4.2 gaps), ADR-0054 (forensics levels)

## 1. Background

ADR-0074 §4.2 registered the `-O` optimization level as a P16 long-tail gap. Tatum has no `-O` option: any `-O*` reports `CL011 invalid option -- 'O'`, so build scripts migrated from NASM that explicitly write `-O2`/`-Ox` simply do not compile. This card covers **the CLI acceptance surface and semantic ownership** only; it does not change the encoder.

## 2. Measured facts (NASM 3.02, `temp/opt/probe*.py`)

### 2.1 CLI acceptance surface

| Spelling | NASM | Notes |
| --- | --- | --- |
| `-O0` … `-O9`, `-O10`, `-O99`, `-O2147483648` | accepted | reads the decimal value only; **overflow makes no difference** (≥2 is always the same level) |
| `-O00` / `-O01` / `-O02` | accepted | leading zeros parsed in decimal |
| `-O+2` | accepted | a `+` sign is allowed |
| `-O 2` (with a space inside the same argv) | accepted | whitespace is skipped during parsing |
| `-O` / `-O-1` | rejected | `fatal: unknown optimization option -O-` (`-` truncates the value) |
| `-Oz` / `-Ofoo` | rejected | non-numeric is always rejected |
| `--optimize[=N]` | rejected | NASM has no long-option form |
| repeated (`-O2 -O0`, `-O0 -O2`) | accepted | **the last occurrence wins** |

### 2.2 Only three levels of behavior (18 spellings measured)

| Spelling | `-O0` | `-O1` | `-O2`…`-O10` / `-Ox` |
| --- | --- | --- | --- |
| `add eax, 1` | `05 01 00 00 00` | `83 C0 01` | `83 C0 01` |
| `or eax, 0x7f` | `0D 7F 00 00 00` | `83 C8 7F` | `83 C8 7F` |
| `and eax, -1` | `25 FF FF FF FF` | `83 E0 FF` | `83 E0 FF` |
| `push 1` | `68 01 00 00 00` | `6A 01` | `6A 01` |
| `imul eax, eax, 2` | `69 C0 02 00 00 00` | `6B C0 02` | `6B C0 02` |
| `mov rax, 1` (bits 64) | `48 B8 01 …` (10 bytes) | `48 B8 01 …` (10 bytes) | `B8 01 00 00 00` |
| `jmp l` (backward, distance 1) | `E9 01 00 00 00` | same as left | `EB 01` |
| `jmp l` (forward, zero distance) | `E9 00 00 00 00` | same as left | `EB 00` |
| `jz l` (forward, zero distance) | `74 00` | `0F 84 00 00 00 00` | `74 00` |

Two conclusions:

- **`-O2`…`-O10` and `-Ox` are byte-for-byte identical on all 18 spellings** (including `-O99`, `-O2147483648`, `-O99999999999999999999`), i.e. NASM in practice has only three levels: "no optimization (0)", "shrink immediates only (1)" and "full optimization (≥2)".
- **`-O1` is not an intermediate level between `-O0` and `-O2`**: a forward `jz` under `-O1` is actually longer than under `-O0` (`0F 84` vs `74`). The levels are non-monotonic, and copying them means copying NASM's pass-count implementation details.

### 2.3 Tatum's current convention ≡ `-O2`+ (18/18 byte-for-byte identical)

Comparing the same set of spellings between `tatum --syntax=nasm -f bin` and `nasm -O2`: **all 18 are byte-for-byte identical**; 8 differ from `-O0` (immediates not shrunk, `jmp` not shrunk).

This is consistent with the existing criteria: `nasm_syntax_matrix` (117 cases) and the corpus matrix (71 files) were always compared against **NASM's default level** (= `-Ox`). Tatum has never had a "no optimization" encoding path — form matching always takes the shortest available form, and branch relaxation always takes the short form when it fits.

## 3. Decision

- **D1 Scope**: add the CLI option `-O<level>` (equivalent to `-O <level>`), orthogonal to `--syntax` — it describes the **encoding optimization level**, not a dialect feature, and both dialects accept it. Non-nasm dialects likewise accept it only when `level >= 2` (see D2).
- **D2 Level semantics**: `level >= 2` is accepted and **does not affect the artifact** — Tatum has only one optimization level, byte-for-byte equivalent to NASM `-O2`/`-Ox` (§2.3). `level <= 1` is explicitly rejected (new code `CL022`): NASM produces different bytes under `-O0`/`-O1` (§2.2), so silently accepting them would be a `diff` — more dangerous than a `gap`, because it does not error on the user side.
- **D3 Value parsing**: a decimal integer, allowing a `+` prefix and leading zeros; overflow **saturates** to a large value (as in NASM: ≥2 is the same level); negative, non-numeric and empty values all report `CL022`. Repeated occurrences **last one wins** (as in NASM). When `-O` has no argument, because the option table declares "requires an argument", the next argv is taken as the value; if it is not a legal integer, report `CL022` (NASM says `unknown optimization option`; both reject, with different wording).
- **D4 Diagnostics**: add `CL022` (error), covering "level outside the supported surface", "value is not an integer" and "missing argument"; the message must state Tatum's equivalence (`-O2`/`-Ox` are this implementation's convention) so users know what to change it to.
- **D5 Out of scope**: do not implement the `-O0`/`-O1` encodings (no immediate shrinking / no branch shrinking), do not implement NASM's pass reports or `--info`, do not support the `--optimize` long option, and do not give `-O` a separate long-option name — it is a **short option only** in the option table, otherwise it would add a unique-prefix ambiguity such as `--o` (the existing `--output` abbreviation would become ambiguous).
- **D6 Register the gap**: rejecting `-O0`/`-O1` (listed separately in ADR-0074 §4.2); in Tatum `-O<n>` is a **pure compatibility switch** that changes no bytes, and this must be written into the CLI section of `syntax-v0.1.md`, or users will mistakenly think they can tune optimization with it.

## 4. Alternatives

- **A Accept `-O0`/`-O1` but keep producing per the `-O2` convention**: silently wrong bytes. Rejected (`diff` is more dangerous than `gap`, conflicting with ADR-0074's criteria).
- **B Implement three levels**: reproducing pass-count side effects such as "`jz` under `-O1` is longer than under `-O0`" means dragging NASM's multipass details in; and no real corpus (the 71 libjpeg-turbo files) depends on `-O0`/`-O1` bytes anywhere. High cost, zero benefit. Rejected.
- **C Accept only `-Ox` and `-O2`, rejecting everything else (including `-O3`)**: `-O3`…`-O10` are byte-for-byte identical to `-O2` (§2.2), so rejecting them would create a meaningless migration obstacle. Rejected.
- **D Treat `-O` as a Tatum-dialect-only switch (tuning only Tatum's own optimization)**: Tatum has no second level to tune, which amounts to an empty switch plus semantic drift. Rejected.

## 5. Negative consequences

- Build scripts using `-O0`/`-O1` cannot migrate directly and must change the argument. This is **intentional**: silently producing bytes different from NASM is harder to diagnose.
- `-O2` does not change the artifact in Tatum, contrary to the user intuition that "higher optimization is better"; documentation and `CL022` wording must make it clear.
- Only the CLI surface of `-O` is covered; `--info`/pass reports are still missing (a separate item).

## 6. Re-review triggers

- Real corpora appear that require `-O0`/`-O1` to be byte-for-byte identical to NASM → reopen the card to implement three levels (first fill in the level matrix under `temp/opt/`).
- NASM later makes `-O2` and `-O3+` produce different bytes → rerun `temp/opt/probe2.py`, and D2's "≥2 is the same level" conclusion no longer holds.
- Tatum later introduces genuine multi-level optimization → this ADR is superseded by a new ADR.

## 7. Risks and verification

- Red phase: add CLI cases to `tests/unit_tests.py` first — `-O2`/`-Ox` should produce **the same bytes** as without `-O`, `-O0`/`-O1` report `CL022`, `-Oz` reports `CL022`, and repeated arguments use the last one. Before the implementation changes, these cases should fail with `CL011`.
- Green phase: `-O2`/`-O3`/`-O10`/`-Ox` produce byte-for-byte the same artifact as without `-O` (comparing two outputs of the same source); `-O0`/`-O1`/`-Oz`/`-OX`/`-O-1` report `CL022` with exit code 2 (uppercase `X` is rejected as in NASM).
- Regression: Debug/Release CTest, `unit_tests.py`, the three criteria and the seven gates all green; existing behavior without `-O` shows zero change.
