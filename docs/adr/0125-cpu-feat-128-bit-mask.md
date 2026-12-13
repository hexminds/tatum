---
title: Expanding the CpuFeat capability mask to 128 bits (two words)
adr_id: ADR-0125
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0125 Expanding the CpuFeat capability mask to 128 bits

- **Status**: Accepted (2026-11-30, user instruction "First do the CpuFeat mask expansion")
- **Date**: 2026-11-30
- **Scope**: `tools/gen_cpu_tables.py`, `tools/gen_insn_tables.py`, `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (generated artifacts), `src/lang_asm.c`, `tests/check_insn_tables.py`, `tests/unit/test_lang_asm.c`
- **Related**: ADR-0124 (`[isa]` reaches 64/64 and states the expansion precondition), ADR-0003 (generated artifacts must not be hand-edited), ADR-0029 (generation-time sort index)

## 1. Background and problem

The `[isa]` section of `tools/cpus.dat` already has 64 keys; `CpuFeat` is `typedef uint64_t`, and the generator's `validate()` fails with `too many isa keys for a 64-bit mask` when `len(ISA_ORDER) > 64`. ADR-0124's negative consequences and review triggers already make clear: as soon as the next batch adds even one extension key, the mask expansion must be done first, and the expansion is an independent L2 infrastructure change that should not be mixed with a specific instruction batch.

This ADR only solves the capacity problem: **no new instructions, no new real ISA keys**; the bit order, model capabilities, diagnostic text, and instruction bytes of the existing 64 keys all remain unchanged.

Constraints:

- INV-05: depends only on the C11 standard library; cannot use `unsigned __int128`.
- INV-02: `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` are generated artifacts; they can only be changed by regenerating after changing the generator.
- Bit order is semantic: `[isa]` declaration order is the position order; only appending at the end is allowed, no inserting.

## 2. Decision

### D1 Representation: a struct of two `uint64_t` words

```c
#define CPU_FEAT_WORDS 2
#define CPU_FEAT_BITS  (64 * CPU_FEAT_WORDS)   /* 128 */

typedef struct {
    uint64_t w[CPU_FEAT_WORDS];   /* w[0] = bits 0..63, w[1] = bits 64..127 */
} CpuFeat;
```

- Bit `N` falls in bit `N % 64` of `w[N / 64]`.
- The struct is assignable, returnable, and passable by value; it is not an array type, avoiding decay to a pointer.
- Capacity is fixed at 128. More than 128 keys requires a separate ADR (do not silently add words to this struct).

### D2 Helper API in the generated header

`src/lang_cpu_tables.h` adds `static inline` helper functions:

```c
static inline CpuFeat cpu_feat_bit(unsigned bit);   /* out of range returns all-zero */
static inline CpuFeat cpu_feat_zero(void);
static inline bool cpu_feat_is_zero(CpuFeat f);
static inline bool cpu_feat_eq(CpuFeat a, CpuFeat b);
static inline bool cpu_feat_contains(CpuFeat all, CpuFeat need);
```

- The semantics of `cpu_feat_contains` are exactly the same as the old expression `(all & need) == need`: an empty requirement (all-zero) is always true.
- The `CPU_FEAT_XXX` macros are kept but expand to `cpu_feat_bit(N)`, used only in expressions inside function bodies; handwritten code does not use these macros in static initializers (verified in `src/*.c`).
- The generated tables (`CPU_DEFS`, `ISA_DEFS`, `REGS`, `INSN_FORMS`, `INSN_DEFS`) are produced by Python as explicit literals `{{0x...ull, 0x...ull}}`, depending neither on the macros nor on compound literals (`((CpuFeat){...})` is illegal in static initialization, and MSVC's C11 compound-literal support is unreliable).
- `cpu_feat_name()`'s bit scan changes from `b < 64` to `b < CPU_FEAT_BITS`, taking the bit via `feat.w[b / 64]`; the " and " concatenation and buffer-failure fallback logic are unchanged.
- The new helpers use `static inline`: avoid triggering `-Wunused-function` in translation units that do not reference them (e.g. `lang_disasm.c`).

### D3 Generators

- `tools/gen_cpu_tables.py`:
  - Define `MASK_WORDS = 2`, `MASK_BITS = 64 * MASK_WORDS`.
  - Add `feat_init(mask)`: outputs the `{{lo, hi}}` literal.
  - Add `feat_mask_of(keys)` / `feat_mask_of_bits(keys)` for reuse by the instruction-table generator.
  - Change `validate()` to `len(ISA_ORDER) > MASK_BITS`, with text `too many isa keys for a 128-bit mask`.
  - `CPU_DEFS`/`ISA_DEFS`/`RegDef.cpu` all switch to `feat_init(...)`.
- `tools/gen_insn_tables.py`:
  - Change `feat_expr(keys)` to return `feat_init(mask)` (`None` returns `{{0, 0}}`), no longer generating the `CPU_FEAT_A | CPU_FEAT_B` form of static initialization.
  - Update the `InsnForm.feat`/`InsnDef.feat` comments to "all-zero = no restriction".

### D4 Rewriting the assembler consumption points

In `src/lang_asm.c`, all arithmetic/comparison on `CpuFeat` is changed to helpers:

| Semantics | Old | New |
| --- | --- | --- |
| Empty requirement | `feat == 0` | `cpu_feat_is_zero(feat)` |
| Bit containment | `(all & need) == need` | `cpu_feat_contains(all, need)` |
| Single-key equality | `feat == CPU_FEAT_I286` | `cpu_feat_eq(feat, CPU_FEAT_I286)` |
| Zeroing | `a->cpu_feat = 0` | `a->cpu_feat = cpu_feat_zero()` |
| Ternary fallback | `cond ? 0 : d->feat` | `cond ? cpu_feat_zero() : d->feat` |

Other argument passing and whole-struct assignment (`a->cpu_feat = d->feat`) remain unchanged.

### D5 Criteria

- Generator capacity cases: synthesizing keys 65/66/67 generates successfully, with the 64th bit landing in `w[1]`; synthesizing the 129th key fails cleanly with `too many isa keys for a 128-bit mask`.
- Unit tests: `cpu_feat_bit(64).w[1] == 1`, `cpu_feat_bit(127)` highest bit, and the boundaries of `cpu_feat_contains`/`cpu_feat_eq`/`cpu_feat_is_zero`.
- Regression: the two generated headers are reproduced byte-for-byte by `check_insn_tables.py`; existing instruction bytes, matrix, audit, and diagnostic text see zero change.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| `unsigned __int128` | Not C11 standard, MSVC has no such type, violates INV-05's portability premise |
| `typedef uint64_t CpuFeat[2]` | Arrays cannot be assigned/returned, `==` breaks, callers must all switch to pointer arithmetic |
| Keep 64 bits, merge or reuse the new keys | ADR-0124 already rejected: different CPUID bits cannot be merged, it would cause gating false-allow or false-reject |
| Macro expands to the compound literal `((CpuFeat){...})` | Illegal in static initialization; MSVC's C11 compound-literal support is unreliable |
| Expand directly to 256 bits or dynamic length | Current need only requires lifting the 64 ceiling; a beyond-128 scenario does not exist, keep minimal complexity for now |

## 4. Consequences

**Positive**: `[isa]` can continue appending keys at the end (ceiling 128); the next instruction-completion batch is no longer blocked by infrastructure. The generator's and assembler's capability-bit model is centralized in one place, with the model table, register table, and instruction-form table sharing the same helpers.

**Negative**: `CpuFeat` grows from 8 bytes to 16 bytes; functions that pass by value (`cpu_has`, `cpu_allows`, `enc_insn_db`, etc.) incur slight copy overhead. The generated headers and instruction tables show a large mechanical diff (every `feat` field goes from a single value to `{{lo, hi}}`); beyond 128 keys still requires another expansion and a separate ADR.

**Review triggers**: ① when the `[isa]` key count reaches 120 or more; ② when a new capability model beyond bitwise operations is needed (e.g. a sparse set); ③ when the compiler shows a significant performance regression on 16-byte struct pass-by-value.

**Acceptance**: capacity cases and unit tests pass; the two generated headers are reproduced byte-for-byte by `check_insn_tables.py`; Debug/Release CTest all green, build zero warnings; matrix, audit, and diagnostic text are identical to before the expansion.
