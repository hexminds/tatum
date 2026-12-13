---
title: Switch PREFETCHW / PREFETCHWT1 to their own feature bits, no longer gated on sse
adr_id: ADR-0044
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0044 `prefetchw` / `prefetchwt1` gating split out of `sse`

- **Status**: Accepted (the user chose "fix prefetchw gating" on 2026-11-19, confirming full implementation per this ADR; see card TC-050)
- **Date**: 2026-11-19
- **Scope**: `tools/cpus.dat` (new `[isa]` keys, model rows), `tools/insns.dat` (2 `feat` rows), the generated `lang_cpu_tables.h`; language-visible behavior: `cpu sse` and several existing models will no longer accept these two instructions
- **Related**: TC-050; the source is the first entry of `development-status.md`'s "not done" list

## 1. Background and problem

`0F 0D /1` and `/2` are **two mutually independent extensions**, unrelated to SSE:

| Instruction | Encoding | Capability bit | Processors that actually support it |
| --- | --- | --- | --- |
| `prefetchw` | `0F 0D /1` | `CPUID.80000001H:ECX[8]` (3DNowPrefetch) | AMD K6-2 onward; Intel Broadwell onward |
| `prefetchwt1` | `0F 0D /2` | `CPUID.(EAX=7,ECX=0):ECX[0]` | Only Intel Knights Landing (Xeon Phi x200) |

The current state is that both are written `feat = sse` (`tools/insns.dat` lines 2107–2108), with three consequences:

1. **Code that cannot run gets assembled**: `cpu pentium3` / `cpu k6-2` (no SSE) can't assemble it, but `cpu sse`-style spellings let `prefetchw` through — and PREFETCHW has nothing to do with SSE.
2. **A KNL-only instruction is open to every model**: `prefetchwt1` is currently hung on `sse`, so any SSE-capable model can assemble it, when in fact only the KNL product line supports it.
3. **The three are asymmetric as a group**: TC-049 gated `prefetch` (`0F 0D /0`) to `amd3dnow` by its AMD origin, while the other two still hang on `sse`. Three same-family encodings, three origins; `syntax` §9.7 can only write a "why asymmetric" explanation.

## 2. Decision

### D1 Add a `prefetchw` key with `class = ortho`, `parent = -`, `min_bits = 32`

`prefetchw` is an orthogonal feature: on the Intel side it comes after `avx2`, on the AMD side after `mmx`, and no common parent chain can express it. Per the `cpus.dat` header rules, `ortho` is precisely the "not included by any parent" class; the parent is written `-`, the same shape as `mmx`. The key can only be **appended to the end of the `[isa]` section** (bit order is declaration order; inserting would rewrite already-generated mask values).

### D2 Add `prefetchw` to model rows per vendor documentation

- **AMD**: `k6-2`, `k6-3`, `athlon`, `athlon-xp`, `k8`, `k10`, `bulldozer`, `piledriver`, `steamroller`, `excavator`, `zen`, `zen2`, `zen3`, `zen4` — K6-2 is 3DNow!'s debut, and PREFETCHW shipped in the same batch.
- **Intel**: from `broadwell` onward (`broadwell`, `skylake`, `kabylake`, `coffeelake`, `skylake-avx512`, `cascadelake`, `icelake`, `cometlake`, `tigerlake`, `alderlake`, `raptorlake`, `sapphirerapids`). `haswell` and earlier are **not** backfilled.

### D3 Build a separate `prefetchwt1` key, and add a `knl` model row to carry it

The key `prefetchwt1` (`ortho`, `parent = avx512f`, `min_bits = 64`). Because **no registered model supports it**, if a model row is not added at the same time, this instruction becomes "nobody can assemble it" — worse than now. So this batch adds one `knl` row (Intel Xeon Phi x200, 2016) with `isa` = `x86-64,x87,mmx,avx2,avx512f,avx512cd,avx512er,avx512pf,prefetchw,prefetchwt1`. (KNL lacks `avx512bw/dq/vl`, which is exactly its distinguishing feature in the model table.)

### D4 Change the data-row `feat` to each one's own key; `prefetch` unchanged

`prefetchw` → `prefetchw`, `prefetchwt1` → `prefetchwt1`. `prefetch` keeps `amd3dnow`: it is indeed only provided with 3DNow!, so the original assignment was correct. After the change the three each hang on their own source, and `syntax` §9.7's "asymmetry explanation" becomes "each of the three's own source".

### D5 No general "fall back to parent when the key is missing" mechanism

No special-case fallback for these two instructions. The gating granularity is the key granularity; to relax it, edit the model row's `isa` column, not the matching code.

## 3. Alternatives and why they were rejected

| Alternative | Why rejected |
| --- | --- |
| Keep `sse` and only note it in docs | The current state can assemble code that is guaranteed to `#UD` on real hardware; a doc note does not solve the "silent wrong code" category of problem (ADR-0041 already established the "mode/capability mismatch must error" stance) |
| Hang both on `amd3dnow` | Intel Broadwell has PREFETCHW but not 3DNow!, and conversely KNL has no 3DNow! either; one parent chain cannot express two vendors' orthogonal bits |
| Add only `prefetchw`, keep `prefetchwt1` on `sse` | Still wrong (a KNL-only instruction open to every model), and it leaves another debt of "three same-family instructions with two gating granularities" |
| Add `knl` but give only `prefetchwt1` a key, keep `prefetchw` on `sse` | A halfway state: the AMD-side problem that K6-2 cannot assemble PREFETCHW remains unsolved |

## 4. Consequences

**Positive**: the three `0F 0D` instructions' gating maps one-to-one to vendor capability bits; `cpu pentium3` and the like no longer assemble code that cannot run; `syntax` §9.7's asymmetry explanation can be deleted.

**Negative** (must be accepted):

1. **Language-visible behavior change**: existing user scripts that write `cpu sse` + `prefetchw` will start reporting a capability gap. This is a **deliberate tightening**; it must be recorded in `development-status.md` and `development-log.md`, not fixed back as a bug.
2. **Two new `[isa]` keys** → the generated mask bit order changes, and `lang_cpu_tables.h` is rewritten wholesale (same as every key addition, the diff covers the whole table).
3. **A new `knl` model row** → `cpus.dat` 61 → 62 rows, and `syntax` §9.3's model list plus `check_doc_cpu_names.py`'s count (159 names) must be synced.
4. `prefetchwt1` is now only usable via `cpu knl` (or an explicit `cpu prefetchwt1`); every other model reports a gap — including `cpu icelake`. That is a fact, not an omission.

## 5. Review triggers

- The SDM or AMD APM changes PREFETCHW's CPUID assignment, or Intel pushes PREFETCHWT1 down to models beyond KNL (when a new carrier model appears, add a model row rather than changing the key).
- `cpus.dat` adds a "model-level feature-bit exclusion" mechanism (currently absence can only be expressed by not listing the key).
- If "the same key is available separately in 32/64 bits" is ever required, `min_bits`'s single-value semantics must be extended first.
