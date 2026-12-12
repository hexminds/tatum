---
title: "Performance: register lookup becomes a generated sorted index + binary search"
adr_id: ADR-0029
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0029 Performance: register lookup becomes a generated sorted index + binary search

- **Status**: Accepted (the user chose "F: performance (baseline first)" from the "next step" card on 2026-11-19)
- **Date**: 2026-11-19
- **Impact**: `tools/gen_cpu_tables.py` (new `REG_NAME_ORDER[]`), `src/lang_cpu_tables.h` (generated), `src/lang_asm.c` (`reg_lookup`), `tools/bench_assemble.py` (new measurement script), `docs/09-operations.md` (measurement method), `docs/03-requirements.md` (NFR-07), `docs/07-traceability.md`, `docs/development-{status,log}.md`, `docs/plan/roadmap.md` (closing group F)
- **Prerequisite**: `docs/plan/roadmap.md` §10 (the definition of F1/F2 and "no optimisation without measurement"), ADR-0003 (the generated-artifact contract), `docs/testing.md` §1.1

## 1. Context and problem

Group F is the last optional phase of P8, and roadmap §10 states it as two items: F1 turns `reg_lookup`'s linear search into a sorted table + binary search; F2 first measures the form-matching hot spot in `dispatch_insn`, because **there is no optimisation without measurement**. So the first task here is not to change code but to establish a reproducible baseline.

`reg_lookup` is the only function that looks a register up by name (the single `REGS[]` reference in the repository); the table is generated from `tools/regs.dat`, currently **204 entries**, and is in declaration order (general registers first, vector registers last), so a name like `xmm12` needs about 90 `strcasecmp` calls before it hits.

## 2. Baseline (before the change, Release, local Windows/MSVC)

The method is §4.1: a synthetic source, one warm-up, 7 timed runs reporting min and median, timed externally (Python `perf_counter`). The script `tools/bench_assemble.py` enters the repository with this change.

| Load | Lines | Artifact | min / med |
| --- | --- | --- | --- |
| `int` profile (general registers + memory addressing) | 200003 | 600000 B | **0.744s / 0.752s** |
| `vec` profile (mostly xmm/ymm, names at the end of the table) | 200008 | 723095 B | **0.888s / 0.894s** |
| `int` profile | 20003 | 60000 B | 0.086s / 0.087s |
| `int` profile (Debug build) | 200003 | 600000 B | 2.547s / 2.580s |

Instrumented counts (a temporary patch, reverted after measuring) give two hard numbers:

- `reg_lookup` is called **1,462,503** times (two-pass layout plus relaxation over 200k lines), scanning **134,250,612** table entries in total, **91.8** per call on average;
- form matching examines **4.67** forms per statement (the hottest, `mov`, has 13).

The second number answers F2 directly: form matching is not a hot spot, and **the upside of changing it is far smaller than the risk to the guard semantics it carries** (the mode decisions of ADR-0019/0020/0024 all hang off that chain).

## 3. Decision

### D1 Sorting happens at generation time; the runtime only binary-searches

`tools/gen_cpu_tables.py` additionally generates an index of subscripts:

```c
/* register-name index: subscripts in ascending name order, for binary search. */
static const uint16_t REG_NAME_ORDER[] = { ... };
```

`reg_lookup` binary-searches `REG_NAME_ORDER` and returns `&REGS[idx]` on a hit. **No runtime `qsort` once and cache**: that would need mutable global state and a one-shot initialisation branch (this repository's `Asm` is a per-instance structure, and adding implicit global state would degrade the "stateless tables" property), whereas the data is fully known at generation time, making the sort free there.

`REGS[]`'s declaration order **stays unchanged**: it mirrors the data file's order, which readers need when comparing against `regs.dat`; the binary search walks the index and neither depends on nor alters `REGS[]`'s order.

### D2 The comparator semantics are defined here, not delegated to `strcasecmp`

Binary search requires a **strict weak order**. In the current implementation `strcasecmp` maps to `_stricmp`, whose case folding follows the locale's `LC_CTYPE`; this repository never calls `setlocale`, so under the default "C" locale it is equivalent to ASCII folding, but resting correctness on "nobody sets a locale" is unwise. Hence:

- `reg_name_cmp` performs ASCII folding explicitly in `lang_asm.c` (`A`–`Z` → `a`–`z`);
- the generator sorts by the same rule (`name` is already validated as **lowercase alphanumeric**, and Python's default string order is byte order) and writes the index;
- the generator's existing name validation (lowercase alphanumeric, no duplicates) is the premise of that order: data violating it fails generation outright instead of silently producing an out-of-order index.

### D3 F2 is not implemented

Form matching averages 4.67 forms/statement, which is noise level. It is **not changed**, and roadmap group F records "measured; conclusion is to leave it" so that later readers do not get the same idea and measure it again.

### D4 No perfect hashing

Roadmap §10 already excluded it (complex to generate, unproven payoff). This round's data does not support it either: after the change `reg_iters` drops from 134 million to 9.75 million (6.7 per call on average), and the remaining lookup cost is at noise level.

### D5 Criteria: improvement plus zero artefact change

- Quantitative bar: the median time of the `int` 200k load **improves by ≥ 15%** (measured −23% to −26%, see §4.2), and the `vec` load improves by at least as much (it is the worst case for linear search).
- Hard constraint: `-f bin` / `-f elf64` artifacts are **byte-for-byte unchanged** (`nasm_diff_8086` 306 cases and `iced_check_8086` 276 cases with zero mismatches, `golden_lang_listing` unchanged), with all unit tests and both Debug/Release ctest runs green.

## 4. Measurement method and results

### 4.1 Method

- **Binary**: `Release` (performance conclusions come only from Release; Debug is reference only, since without the optimiser function-call overhead is inflated and the improvement looks better than it is).
- **Load**: generated by `tools/bench_assemble.py`, `bits 64` + `org 0x1000`, a fixed block loop unrolled; two profiles (`int` general registers, `vec` vector registers).
- **Runs**: 1 warm-up (file cache and process start not counted) + 7 timed runs, reporting **min and med**; each timing includes process start and file I/O, because that is the end-to-end time users feel.
- **Not in CI**: timing assertions inevitably jitter on shared machines, so `tools/bench_assemble.py` is **not registered with CTest**, and the criteria are checked by hand and recorded in this document and on the card.

### 4.2 Results (same machine, same loads, after the change)

| Load | Baseline min / med | After min / med | Improvement (med) |
| --- | --- | --- | --- |
| `int` 200k | 0.744s / 0.752s | 0.569s / 0.574s | **−23.7%** |
| `vec` 200k | 0.888s / 0.894s | 0.594s / 0.595s | **−33.4%** |
| `int` 20k | 0.086s / 0.087s | 0.067s / 0.067s | −23.0% |

Instrumented comparison (temporary patch): `reg_iters` 134,250,612 → 9,750,024 (−92.7%), averaging 91.8 → 6.7 table entries per call.

## 5. Not covered

- The lexer/parser layers and `SBuf`'s append allocation strategy (not measured, no data to support it).
- Mnemonic lookup (`INSN_DEFS` is already a generated sorted table + binary search, the precedent in ADR-0003).
- Multi-threaded/parallel two-pass layout.
- Perfect hashing.
- In-section symbol lookup (`lang_symtab_find`) - it is an existing structure keyed by in-section offset/name, not measured this round, and not changed without evidence.

## 6. Evidence

- `src/lang_asm.c`: `reg_lookup()` (the only `REGS[]` user), the form-matching loop of `dispatch_insn()` (`for k < d->n_forms`).
- `src/lang_cpu_tables.h`: `REGS[]` (204 entries, declaration order).
- `tools/gen_cpu_tables.py`: `load_regs()` (name validation: lowercase alphanumeric, no duplicates), `generate()` (where `REGS[]` is written).
- `docs/plan/roadmap.md` §10: the definition of F1/F2 and "no optimisation without measurement".
- The user chose "F: performance (baseline first)" from the "next step" card on 2026-11-19.
