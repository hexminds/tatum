---
title: A small family of new system instructions (rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs, 8 mnemonics)
adr_id: ADR-0124
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0124 A small family of new system instructions

- **Status**: Accepted (2026-11-30T15:20:00+08:00, user selected "A small family of new system instructions (recommended)" on the option card)
- **Date**: 2026-11-30
- **Scope**: `tools/cpus.dat` (7 new extension keys), `tools/insns.dat` (13 data rows), `tools/xref_access.dat` (3 memory-access classifications), `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (generated artifacts), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- **Related**: ADR-0115 (coverage audit), ADR-0117 (pure data-row completion), ADR-0044 (splitting feature keys by CPUID bit), ADR-0022 (control-register family gating)

## 1. Background and problem

The TC-163 audit listed `rdpid`/`cldemote`/`movdiri`/`ptwrite`/`senduipi`/`umwait`/`tpause`/`lkgs` as candidates. A read-only probe (`temp/probe172`) confirmed they are all within the existing legacy-prefix encoding (kind 1) capability: `0F`/`0F38` mappings, `F2`/`F3`/`66` mandatory prefixes, `/N` group numbers, the `W` bit, and the `m`/`m16`/`m32`/`m64` type words are all sufficient. What is missing is the **names, data rows, and feature keys**.

| Source (`bits 64`) | NASM 3.02 bytes |
| --- | --- |
| `rdpid eax` / `rdpid rax` | `F3 0F C7 F8` |
| `rdpid r8` | `F3 41 0F C7 F8` |
| `cldemote [rax]` | `0F 1C 00` |
| `cldemote [eax]` | `67 0F 1C 00` |
| `movdiri [rax], eax` | `0F 38 F9 00` |
| `movdiri [rax], rax` | `48 0F 38 F9 00` |
| `movdiri [rax], r8d` | `44 0F 38 F9 00` |
| `movdiri [rax], r8` | `4C 0F 38 F9 00` |
| `ptwrite eax` | `F3 0F AE E0` |
| `ptwrite rax` | `F3 48 0F AE E0` |
| `senduipi rax` | `F3 0F C7 F0` |
| `senduipi r8` | `F3 41 0F C7 F0` |
| `umwait eax` | `F2 0F AE F0` |
| `tpause eax` | `66 0F AE F0` |
| `lkgs eax` / `lkgs ax` | `F2 0F 00 F0` |
| `lkgs word [rax]` / `lkgs [rax]` | `F2 0F 00 30` |
| `lkgs [eax]` | `67 F2 0F 00 30` |

Two conventions must be pinned down first:

- **The width spellings of `rdpid` and `lkgs`**. iced-x86 decodes `F3 0F C7 F8` as `RDPID_R64` and `F2 0F 00 F0` as `LKGS_R32M16`; NASM also accepts the 32-bit spellings (`rdpid eax`, `lkgs ax`). These spellings produce exactly the same bytes — width is only a spelling — so they are registered as "alias rows", the same convention as `rdpid`'s r32/r64.
- **Three instructions excluded from this batch**: `umonitor eax` (the operand itself is an address; NASM emits `0x67` for r32 in 64-bit mode, while kind 1's `r32` does not emit an address-size prefix), `movdir64b`/`enqcmd(s)` (the destination register width must be paired with the address size; iced's `MOVDIR64B_R32_M512`/`R64_M512` are selected by `0x67`; the existing type words cannot express this pairing, and forcing in two rows would make the disassembly text semantically wrong). These three are deferred to the next batch along with the address-size capability.

Judged as an **omission rather than intentional deviation**: all eight are independent instructions defined by the SDM, with no corresponding rows in the existing data tables; the bytes from NASM and iced-x86 agree (each row above verified individually).

## 2. Decision

- **D1 Add 13 data rows** (the system-family section of `tools/insns.dat`, after CET):

  ```
  rdpid       r32               SSE.F3.0F:C7/7        rdpid
  rdpid       r64               SSE.F3.0F:C7/7        rdpid
  cldemote    m                 SSE.NP.0F:1C/0        cldemote
  movdiri     m32,r32           SSE.NP.0F38:F9/s      movdir
  movdiri     m64,r64           SSE.W.NP.0F38:F9/s    movdir
  ptwrite     r32               SSE.F3.0F:AE/4        ptwrite
  ptwrite     r64               SSE.W.F3.0F:AE/4      ptwrite
  senduipi    r64               SSE.F3.0F:C7/6        uintr
  umwait      r32               SSE.F2.0F:AE/6        waitpkg
  tpause      r32               SSE.66.0F:AE/6        waitpkg
  lkgs        r32               SSE.F2.0F:00/6        lkgs
  lkgs        r16               SSE.F2.0F:00/6        lkgs
  lkgs        m16               SSE.F2.0F:00/6        lkgs
  ```

  `rdpid`'s two rows and `lkgs`'s r32/r16 two rows have identical bytes and are distinguished by operand width only in the spelling; the disassembler takes the first row in order (`rdpid` as r64, `lkgs` as r32), and re-assembled bytes are unchanged. `lkgs`'s `m16` is registered per SDM/iced's `LKGS_R32M16`; the width prefix can be omitted.
- **D2 Add 7 extension keys** (append to the end of `[isa]` in `tools/cpus.dat`): `rdpid` (RDPID, `CPUID.(EAX=7,ECX=0):ECX[22]`, 32-bit onward), `cldemote` (CLDEMOTE, `ECX[25]`, 32-bit onward), `movdir` (MOVDIRI/MOVDIR64B, `ECX[27]`/`ECX[28]`, 32-bit onward), `ptwrite` (PTWRITE, `CPUID.(EAX=14H,ECX=0):EBX[4]`, 32-bit onward), `uintr` (UINTR/SENDUIPI, `CPUID.(EAX=7,ECX=0):EDX[5]`, 64-bit), `waitpkg` (WAITPKG/UMONITOR/UMWAIT/TPAUSE, `ECX[5]`, 32-bit onward), `lkgs` (LKGS, `ECX[18]`, 64-bit). All `parent -`, `class ortho`, same shape as `prefetchw`/`gfni`.
- **D3 Memory-access classification** (`tools/xref_access.dat`): `cldemote a` (acts only on a cache line), `movdiri w -` (destination memory whole-integer overwrite), `lkgs r` (reads a selector from memory). The other six have register-only operands and are not registered.
- **D4 Model rows untouched this batch**: the CPUID bits of the seven features are distributed by product line (Tremont / Ice Lake / Sapphire Rapids / Zen 2+); per-model attribution needs separate review. When `cpu` is not written, no restriction by default; writing `cpu <model>` conservatively rejects. Model data is completed in a separate batch, not mixed with this batch's byte criteria.
- **D5 Criteria**: add 18 matrix entries (all `same`); unit tests assert byte-for-byte including extended registers (`r8`) and the `0x67` variant; 17 full round-trip disassembly entries; audit report both-sides-success 965 → **973**, candidates 313 → **305**, reproduced by `--check` — these 8 move from candidates to "both sides succeed", other candidates unchanged.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| One key per mnemonic (rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs) | `CpuFeat` is a 64-bit mask with 57 existing keys; adding 8 overflows. Keys must be merged by CPUID group |
| Expand `CpuFeat` to 128 bits along with this batch | It is an independent generator/header/diagnostics change, unrelated to this batch's byte criteria; and 7 keys exactly fill 64 bits — defer the expansion to a separate ADR when the next key is added |
| Hang `lkgs` under the existing `fsgsbase` | LKGS is an independent bit `CPUID.7.0:ECX[18]`; hanging it under FSGSBASE would misplace models that only have FSGSBASE |
| Only register `rdpid r64` / `lkgs r32`, rejecting the 32/16-bit spellings | The audit template itself is `rdpid eax`, `lkgs ax`; the bytes are identical, so rejecting the spelling has no basis |
| Do `umonitor`/`movdir64b`/`enqcmd(s)` in this batch as well | They need "operand-is-address" `0x67` emission and "register width ↔ address size" pairing, which are encoder/generator changes; this batch only accepts pure data rows |
| Follow NASM in treating `lkgs dword [rax]` as valid | NASM itself rejects it (`invalid combination`); SDM/iced use m16; do not follow |

## 4. Consequences

**Positive**: 8 new system mnemonics added, audit candidates reduced by 8 at once; the disassembler automatically gains decoding from the single source, with no separate branch needed; the `waitpkg`/`movdir`/`uintr` keys reserve gating for the later `umonitor`/`movdir64b`/`enqcmd`.

**Negative**: `[isa]` reaches **64/64**; the `CpuFeat` mask is full. The next batch must first do the mask expansion before adding even one extension key (a separate L2 ADR). Model rows are not updated, `cpu
icelake` and similar will conservatively reject these instructions until the model data is completed.

**Review triggers**: ① the next time a new extension key is needed; ② when adding `umonitor`/ `movdir64b`/`enqcmd(s)`; ③ when the model-data batch adds these keys to `[cpu]` rows.

**Acceptance**: 18 matrix cases byte-for-byte identical; unit-test positive/negative cases pass; disassembly round-trip consistent; audit report candidates 313 → 305 and `--check` reproduces byte-for-byte; Debug/Release CTest all green, build zero warnings.
