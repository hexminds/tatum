---
title: Mach-O %pragma macho subsections_via_symbols and its coupling with jump short-form selection
adr_id: ADR-0094
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0094 Mach-O `%pragma macho subsections_via_symbols`

- **Status**: Accepted (2026-11-25; the last P16 gap in ADR-0074 §4.2)
- **Date**: 2026-11-25 (TC-130)
- **Impact**: `src/preproc.{c,h}`, `src/pragma.h` (new), `src/lang_run.{c,h}`, `src/lang_asm.{c,h}`, `src/lang_obj.{c,h}`, `src/diag_codes.def`, `tests/unit_tests.py` and documentation.
- **Related**: ADR-0074 (NASM dialect and the byte-for-byte criterion), ADR-0078 D5 (the `%pragma` namespace convention), ADR-0091 (`-O` levels), ADR-0047/0048 (Mach-O writers)

## 1. Background

ADR-0074 §4.2 registered `%pragma` as "unimplemented", but a 2026-11-24 review found that `handle_pragma()` in `src/preproc.c` already accepts the three namespaces `ignore`/`preproc`/`limit`, while all other namespaces (`asm`/`list`/`output`/format names) were uniformly "accepted and ignored". Ignoring is harmless for most pragmas, except Mach-O's `%pragma macho subsections_via_symbols`, which sets `MH_SUBSECTIONS_VIA_SYMBOLS` (`0x2000`) in the object header; silently dropping it produces an object with **different linker behavior** — the most dangerous kind of `diff` (both sides succeed, bytes differ).

It also has a side effect: within this pragma NASM also sets `OPTIM_DISABLE_JMP_MATCH` (`macho_pragma()` in `output/outmacho.c`), so from then on **all `jmp`/`jcc` stop being optimized to short forms**. So "just add the header flag" is not enough to be byte-for-byte identical.

## 2. Measured facts (NASM 3.02, 2026-11-25)

Probes: `temp/pragma/*.asm`, each assembled with `nasm -f macho32|macho64` and then parsed for header flags, section bytes and nlist.

### 2.1 Header flags

| Source | macho64 header flags | Other bytes |
| --- | --- | --- |
| no pragma | `0x0000` | — |
| `%pragma macho subsections_via_symbols` | `0x2000` | only byte 25 (the high flags byte) changes |
| same, `-f macho32` | `0x2000` | same as above |
| written twice | `0x2000` | idempotent |

### 2.2 Namespace and case

| Spelling | macho64 | macho32 | elf64 / bin |
| --- | --- | --- | --- |
| `%pragma macho …` | `0x2000` | `0x2000` | silent, no effect |
| `%pragma macho64 …` | `0x2000` | no effect | silent, no effect |
| `%pragma macho32 …` | no effect | `0x2000` | silent, no effect |
| `%pragma MACHO SUBSECTIONS_VIA_SYMBOLS` | `0x2000` | — | — |
| `%pragma nosuchns …` | no effect | — | silent |

The namespace must match the current output format (`macho` is the common name for both); both the namespace and the sub-directive are case-insensitive. A misspelled sub-directive (`subsections_via_symbols_typo`) is silent.

### 2.3 Extra arguments

`%pragma macho subsections_via_symbols 1` reports ``error: bad argument to %pragma macho subsections_via_symbols``, exits with code 1, and produces no object. An empty `%pragma macho` (only the namespace) **crashes** under 3.02 (`0xC0000005`, no diagnostic, no artifact).

### 2.4 Jump encoding (jmp-match disabled)

| Form | Without pragma | With pragma |
| --- | --- | --- |
| `jmp lbl` (forward, displacement 1) | `EB 01` | `E9 01 00 00 00` |
| `jmp lbl` (backward) | `EB 00` | `E9 00 00 00 00` |
| `jz lbl` (forward) | `74 01` | `0F 84 01 00 00 00` |
| `jmp short lbl` | `EB 01` | `EB 01` (explicit short form unaffected) |
| `jmp near lbl` | `E9 …` | `E9 …` |
| `call lbl` | `E8 …` | `E8 …` |
| `loop lbl` | `E2 FE` | `E2 FE` |
| `add eax, 1` / `push 1` / `inc eax` | `83 C0 01` / `6A 01` / `FF C0` | same as left (immediate selection unaffected) |

- Position-independent: when the pragma is written in the middle of the file, jumps **before it** are also near-form (measured with `a: jmp a1` first and the pragma after, still producing `E9 00 00 00 00`). It is a global switch, not "effective only afterwards".
- `-O0`/`-O1`/`-O2`/`-Ox` do not change this result (all four `-O` produce artifacts of the same length).
- Effective only in macho formats: under `-f bin` / `-f elf64` the same pragma is silently accepted and jumps remain `EB 01`.

### 2.5 `no_dead_strip` is unusable in 3.02

`%pragma macho no_dead_strip <sym>` under 3.02 reports ``error: cannot parse contents after symbol`` for **any** symbol (defined, undefined, declared `global`, data symbol — all four were tried). Mainline NASM implements `macho_no_dead_strip()` via a **section attribute** (`S_ATTR_NO_DEAD_STRIP`), and 3.02's parsing takes an extra step; this is a defect of that version and has no observable behavior to compare against.

## 3. Decision

### D1 Implement only `subsections_via_symbols`, landing `0x2000`

Accept the pragma under `--syntax=nasm` + `-f macho32|macho64` and write `MH_SUBSECTIONS_VIA_SYMBOLS` (`0x2000`) into `mach_header.flags`. Repeated writing is idempotent, and only this bit is set in the header. Other namespaces and sub-directives keep their current behavior (silent).

### D2 Also disable jump short-form selection

While the pragma is in effect, **all** `jmp`/`jcc` are emitted in near form (`E9 rel32` / `0F 8x rel32`), with no relaxation and no shrinking to rel8. Only one implementation point changes: the initial value of `branch_near[]` goes from 0 to 1 (`relax_check_branches()` therefore neither upgrades nor downgrades). Explicit `short`/`near` (`br_dist`), `call`, the `loop`/`jcxz` family and immediate selection are all left untouched, matching the §2.4 measurements one for one.

Not doing this would leave "header right, jump bytes all wrong", worse than not doing it at all: users would think the artifact is usable.

### D3 Namespace matched by format, case-insensitive

`macho` covers both macho32/macho64; `macho32`/`macho64` take effect only under the same-named format. Under non-macho formats the pragma is silently accepted with no effect (same as NASM). The decision lives in the preprocessing layer — which already knows `pp->ofmt` (ADR-0080 D1).

**Orthogonal to `--syntax`**: `%pragma` is a preprocessing directive, and `subsections_via_symbols` governs the **output format**, not the syntax, so writing it under the default Tatum dialect works just the same (with or without `--syntax=nasm`). Sources that do not write it produce zero change under any dialect — this is guarded by the two assertion groups "still 0 without the pragma / short form" in `tests/unit_tests.py`.

### D4 Extra arguments report the new code `PP104`

Aligned with NASM's `bad argument to %pragma macho subsections_via_symbols`: error level, exit code 1, no artifact. This does not conflict with "unknown pragma is silent": silence applies to **unrecognized** pragmas, while a bad argument applies to a **recognized** one.

### D5 Empty `%pragma macho` and `no_dead_strip` keep the status quo

Both remain "silently ignored" and are registered as gaps: the former crashes in NASM 3.02, the latter always errors, so reproducing the crash is pointless and reproducing the error has no artifact to compare. The §2.5 conclusion is written into the ADR-0074 §4.2 registry.

### D6 Cross-stage state is passed through an explicit struct, no globals

Preprocessing and assembly are two stages (ADR-0071 D3), the intermediate stream carries only text, and `%pragma` is consumed in the first stage. Add `src/pragma.h`:

```c
typedef struct { bool macho_subsections_via_symbols; } TatumPragmas;
```

It is owned by `run_pipeline()` and threaded through `run_stream_into()` → `lang_run_stream()` → `LangAsmOptions` → `LangObj`, finally reaching the Mach-O writer. No global variables, no change to the public API of `include/tatum/tatum.h`.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| A. Write only the header flag, keep jump optimization | Jump-heavy sources would silently produce different bytes on the user side (the whole table in §2.4), exactly the kind of `diff` ADR-0074 D4 guards against |
| B. Rescan `%pragma` in the lang stage | The first stage has already consumed the directive; either re-parse the intermediate stream or have preprocessing emit the pragma as text, both turning the "one-way pipeline" into two places of semantics |
| C. Store the switch in a global variable | Unlike `diag_bind()`, this switch has no paired unbind point; consecutive library calls to `tatum_run_stream()` would leak state across calls |
| D. Carry it via the intermediate stream's line markers | Line markers are position information (`-E` outputs them as-is); mixing switch semantics in would pollute `-E`'s contract |
| E. Reproduce `no_dead_strip` | 3.02 always errors (§2.5), so there is no observable behavior to compare; implementing to mainline would amount to inventing semantics |
| F. Turn off relaxation wholesale when the pragma is active (the `--branch-relax none` path) | That path degrades to reporting `AS204` in 16-bit mode without 386, and macho has no 16-bit mode; using the `branch_near` initial value is narrower and has a smaller footprint |

## 5. Negative consequences

- **Larger artifacts**: sources with this pragma gain 3–4 bytes per `jmp`/`jcc`. This is NASM's behavior, triggered only when the user explicitly writes the pragma, but it should not be seen as "Tatum got worse".
- **Introduces a second encoding level**: this is the first time the project has "the same source produce jumps of different lengths depending on a switch". When implementing `-O0`/`-O1` later (the gap registered in TC-127), the D2 switch must be reused, not duplicated, or the two semantics will drift.
- **`%pragma` handling moves from a pure-text layer to a layer that changes the artifact**: the first stage now has output; any future "pragma under a format name that changes bytes" should use the D6 channel, not reinvent its own.

## 6. Re-review triggers

1. NASM fixes `no_dead_strip` (3.03+ can emit `S_ATTR_NO_DEAD_STRIP`) → reopen this card and complete it via the section attribute.
2. A real need for `-O0`/`-O1` arises → reuse the D2 switch, and this ADR only adds a reference.
3. Mach-O or another format gains a `%pragma` that changes the artifact (such as `build_version`) → extend `TatumPragmas` through the same channel.
4. `TatumPragmas` exceeds three fields → review whether it should be held directly by `LangAsmOptions`, to avoid two parallel structures.
