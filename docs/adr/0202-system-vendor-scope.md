---
title: Support scope for system, virtualisation and vendor extensions
adr_id: ADR-0202
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0202 Support scope for system, virtualisation and vendor extensions

- **Status**: Accepted (2026-12-03 the user chose "start per the in-card recommendations")
- **Date**: 2026-12-03
- **Impact**: `tools/insns.dat`, `tools/cpus.dat`,
  `tools/xref_access.dat`, tests, `docs/charter.md` §3,
  `docs/syntax-v0.1.md` §9
- **Related**: ADR-0074 §4.2 (unsupported NASM-dialect items), ADR-0126
  (address-size prefixes), ADR-0201 (the previous census closure)

## 1. Background

In the 2026-12 census about 64 rows across the system/virtualisation/SGX/SEV, RTM, MPX, Cyrix, PadLock
and AMD LWP families were still `reject`. TC-273 unified the silent zero-byte case into
`AS121`, but did not answer "which of these should be supported deliberately and which deliberately not". This ADR
gives a per-family verdict, so that no scattered patches or "pending" leftovers remain.

## 2. Decision

### D1 Supported: 21 mnemonics / 22 rows

All reuse the existing `FIXED` specification; `invpcid` reuses the existing `SSE` specification.

| Family | Mnemonics | Encoding | Capability key |
| --- | --- | --- | --- |
| Intel system | `serialize` | `FIXED.0F01E8` | `serialize` |
| Intel system | `invpcid r32,m128` / `r64,m128` | `SSE.66.0F38:82/r` ×2 | `invpcid` |
| Intel system | `wbnoinvd` | `FIXED.F30F09` | `wbnoinvd` |
| AMD SVM | `vmrun` / `vmmcall` / `vmload` / `vmsave` | `0F01D8/D9/DA/DB` | `svm` |
| AMD SVM | `stgi` / `clgi` / `skinit` / `invlpga` | `0F01DC/DD/DE/DF`; `skinit` uses `m64` | `svm` |
| AMD SVM | `vmgexit` | `F2 0F01C1` (NASM's first form) | `svm` |
| Intel SGX | `encls` / `enclu` / `enclv` | `0F01CF/D7/C0` | `sgx` |
| AMD SEV | `rmpadjust` / `pvalidate` | `F3 0F01FE` / `F2 0F01FF` | `sev` (parent `svm`) |
| Other AMD | `clzero` / `rdpru` / `mwaitx` / `monitorx` | `0F01FC/FD/FB/FA` | `clzero` / `rdpru` / `monitorx` |

Approach:

- The `0F 01` group adds no new encoding kind; `skinit`/`invlpga` use `FIXED.m64` to restrict
  them to long mode.
- The `F3 0F01C1` variant of `vmgexit` gets no separate row: two equal-length encodings of one mnemonic
  would make the first-match semantics depend on write order; only NASM's first form is accepted, and the other spelling
  reports `AS121`.
- The two `invpcid` rows `r32`/`r64` are gated naturally by operand width; no new
  `SSE` mode flag is added. `r32` still encodes in 64-bit mode (NASM marks it `NOLONG`;
  this is a deliberate relaxation, see D3).
- Capability keys follow CPUID bits independently: `svm` does not reuse `vmx`; `sev`'s parent is `svm`.

### D2 Non-goals

Keep `AS121`, write no data rows; record in charter §3:

| Family | Mnemonics (representative) | Reason |
| --- | --- | --- |
| MPX | `bndcl/bndcn/bndcu/bndldx/bndmk/bndmov/bndstx` | deprecated by Intel |
| RTM/HLE | `xbegin/xend/xabort/xtest` | the user confirmed it is a non-goal; no transactional-memory need |
| Cyrix EMMI/SMM | `paddsiw/paveb/pmachriw/pmulhr*`, `rdshr/wrshr`, `rsdc/svdc` | historical CPUs, no hardware to verify against |
| VIA PadLock | `montmul/xsha1/xsha256/xstore/xcrypt*` | vendor extension, no hardware to verify against |
| 287 / LOADALL | `loadall/loadall286` | undocumented/historical |
| AMD LWP | `lwpins/lwpval` | the user confirmed it is a non-goal |
| New/proprietary Intel | FRED `erets/eretu`, UINTR `clui/stui/testui/uiret`, MSRLIST, `wrmsrns`, TSXLDTRK, `hreset`, `pconfig`, `pbndkb`, `getsec`, `rsm`, `pcommit` | no compiler need; separate card |
| Key Locker wide forms | `aesdecwide128/256kl`, `aesencwide128/256kl` | ~~the narrow forms exist; the wide forms need a new width-type word~~ **erratum by ADR-0207: already implemented by TC-216 / ADR-0158** |
| Undocumented | `udb/udw` | semantics undocumented |

### D3 Compatibility and known relaxations

- `invpcid eax,[rbx]` in 64-bit mode is accepted by tatum and rejected by NASM (`NOLONG`).
  The SDM selects the register form by REX.W, so accepting `r32` is unambiguous; it is recorded as
  a deliberate relaxation, and no `SSE` mode flag is added for it.
- The nine new capability keys are appended only at the end of `[isa]` and leave the existing key order untouched; they are attached to no
  model preset and are enabled explicitly by `cpu <key>`.
- `--show-config` holds no ISA keys, so the golden is expected to be unchanged.

### D4 Verification

- The supported families are byte-identical to NASM under `bits 64` (`tc277-*` in
  `nasm_syntax_matrix.py`).
- The non-goal families are pinned by `gap:` labels on their representative spellings: MPX, RTM, Cyrix, PadLock,
  LOADALL, LWP, the new Intel extensions.
- `unit_tests.py` byte goldens and gating negatives; full Debug/Release CTest.

## 3. Alternatives

| Option | Why rejected |
| --- | --- |
| Implement everything | MPX/Cyrix/PadLock/287 cannot be verified on modern hardware; maintenance cost exceeds the benefit |
| Keep the silent zero bytes | The source "succeeds" while the instruction is dropped, which is the most dangerous option (fixed by TC-273) |
| Report errors without a scope decision | Users cannot tell "deliberately unsupported" from "missed implementation" |
| Merge `svm` into `vmx` | Different CPUID bits; merging would distort gating |
| Add `N64`/`B64` to `SSE` | Introduces generator semantics for two `invpcid` rows; the cost exceeds the benefit |

## 4. Consequences

**Positive**: 21 system/virtualisation mnemonics become usable; the non-goal families have explicit diagnostics and documentation;
the mapping between capability keys and CPUID bits stays clear.

**Negative**: `vmgexit` supports one encoding variant only; `invpcid r32` is a
relaxation in 64-bit mode; supporting a non-goal family later needs a new card and a `gap:` label change.

**Review triggers**: (1) a real compilation need appears for FRED/UINTR or another new system;
(2) ~~Key Locker wide forms need a width-type word~~ (erratum by ADR-0207: already implemented by TC-216 /
ADR-0158); (3) `vmgexit` needs a second encoding.

## 5. Acceptance

The supported families are byte-identical to NASM; every non-goal family reports `AS121` and has a `gap:` case;
the nine capability keys can be enabled and disabled on a `cpu` line; full Debug/Release CTest and documentation gates
pass.
