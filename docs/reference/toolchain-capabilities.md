---
title: Tatum Toolchain Capabilities
doc_id: REF-TOOLCHAINS
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-30
source_of_truth: false
---

# Tatum Toolchain Capabilities

> This document inventories the **current capability-retention status** of the Tatum toolchain: which historical paths remain available, which are closed, and what the default chain is. It is a capability-overview supplement to the per-tool manuals and design documents; every statement here is derived, and its authority lives in the per-path references and the "Related documents" table below. **Runtime numbers** (phase counts, task groups) are maintained only in [`development-status.md`](../development-status.md) (ADR-0228) and are intentionally not repeated here.

## 1. Historical arc

Tatum is the toolchain itself (assembler, linker, archiver, symbol inspector, interactive frontend), so its "history" is the growth of its own surface area. Each stage below is still reachable through the switch listed, unless §4 says otherwise.

| Stage | What landed | Tools / switches |
| --- | --- | --- |
| ① Native assembler | tatum's own dialect: the hygienic `#` meta-frontend (`#macro`, `#const`, `#if`, `#for`, `#include`, …) alongside the `%` NASM preprocessor | `tatum` (default `--syntax=tatum`) |
| ② Compatible dialects | NASM 3.02 (ADR-0074), asm86 for the IBM PC 5150 BIOS (ADR-0162), MASM (ADR-0217) added as `--syntax` modes | `--syntax=nasm` / `asm86` / `masm` |
| ③ Object formats | COFF `win64`/`win32` (ADR-0045, ADR-0048), Mach-O `macho64`/`macho32` (ADR-0047), ELF, 32-bit formats, 16/32-bit OMF, and flat binary | `-f bin\|elf64\|elf32\|win64\|win32\|macho64\|macho32\|omf` |
| ④ Disassembler + interactive frontend | disassembler shares `insns.dat` (ADR-0053); `tatum-dbg` interactive frontend (ADR-0052) | `--disasm`, `tatum-dbg` |
| ⑤ Linker | five-stage rollout per ADR-0219 D5: PE32+ → ELF64 → Mach-O 64 → 32-bit ×3 → OMF 16/32 | `tatum-link` |
| ⑥ Archiver + symbol inspector | `tatum-ar` (ADR-0226/0227/0248/0254); `tatum-nm` (ADR-0262/0263/0265) | `tatum-ar`, `tatum-nm` |
| ⑦ CLI dialect unification | ADR-0260 retired the dual-frontend model (`--frontend`/`-a`/`--assemble`) and made `--syntax` the single dialect + pipeline selector | `--syntax`, `-E`, `-M`, `--no-preprocess` |

## 2. Capability retention status

| Capability | Status | Switch / tool | Detail |
| --- | --- | --- | --- |
| Native tatum dialect | Retained (default) | `--syntax=tatum` | §3.1 |
| NASM-compatible dialect | Retained | `--syntax=nasm` | §3.2 |
| MASM-compatible dialect | Retained | `--syntax=masm` | §3.3 |
| asm86 dialect | Retained | `--syntax=asm86` | §3.4 |
| Object formats (8) | Retained | `-f <fmt>` | §3.5 |
| Linker targets (PE/ELF/Mach-O/OMF/KEX) | Retained | `tatum-link` | §3.6 |
| Archiver | Retained | `tatum-ar` | §3.7 |
| Symbol inspector | Retained | `tatum-nm` | §3.8 |
| Interactive frontend | Retained | `tatum-dbg` | §3.9 |
| Disassembler | Retained | `--disasm` / `tatum-dbg` `U` | §3.10 |
| Dual frontends (`--frontend`/`-a`/`--assemble`) | **Closed** | — (`CL002`) | §4.1 |
| Linker boundary items (4) | **Closed** | — | §4.2 |
| `tatum-nm`/`tatum-ar` format boundaries | Not a target | — | §4.3 |
| Charter non-goals | Not provided | — | §4.4 |

## 3. Per-path detail

### 3.1 Native tatum dialect — `--syntax=tatum` (default)

The default dialect; intended source is `.ttm`. The active macro stage is the hygienic `#` expansion (`#macro`, `#const`, `#var`, `#if`, `#for`, `#while`, `#include`, `#import`). Default pipeline: `#` expand → assemble.

- `-E` resolves all `#` directives before `LangIr` emission, so the output is self-contained pure-assembly text with no remaining `#` directives.
- `-M` emits deduplicated Make dependency rules for `#include` / `#import`.
- `-D NAME[=VAL]` binds a top-level `#const`: `-D NAME` binds `NAME = 1` (int64); `-D NAME=VAL` parses `VAL` as a tatum integer literal.
- `--no-preprocess` is rejected (`CL007`) — there is no separate text-preprocessing stage to skip.
- `--emit-doc <html|markdown|json>` is valid only under this dialect (`CL007` elsewhere).
- `%`-prefixed directives (`%define`, `%macro`, `%include`, …) are rejected here (`AS165`), pointing to native `#` or `--syntax=nasm`.

Authority: ADR-0260, ADR-0241, ADR-0242, ADR-0244; [`macro-system.md`](../macro-system.md).

### 3.2 NASM-compatible dialect — `--syntax=nasm`

Intended source is `.asm` (NASM 3.02 compatible). The active macro stage is the NASM `%` text preprocessor (`%define`, `%macro`, `%rep`, `%include`, …). Default pipeline: `%` preproc → assemble in memory.

- `-E` emits `%`-expanded text; `-M` emits `%include` dependencies; `--no-preprocess` assembles already-expanded `.pp` input (two-stage flow, with `%line` markers).
- Native `#` meta-directives are disabled in the lexer (`meta_enabled = 0`); `#` remains a valid identifier character per ADR-0074.
- `.cfi_*` call-frame directives (ADR-0282 D2/D3): `.cfi_startproc`/`.cfi_endproc`, `.cfi_def_cfa*`, `.cfi_offset`, `.cfi_register`, `.cfi_restore`, `.cfi_remember_state`/`.cfi_restore_state` emit an ELF `.eh_frame` section in `-f elf32`/`-f elf64` objects; other formats and malformed use report `AS301`.

Authority: ADR-0074, ADR-0260, ADR-0282; [`design-frontends.md`](../design-frontends.md).

### 3.3 MASM-compatible dialect — `--syntax=masm`

Intended source is `.asm` (MASM compatible). The active macro stage is the MASM text preprocessor (`MACRO`, `REPT`, `IF`, `INCLUDE`, …). Default pipeline: MASM preproc → assemble in memory.

- `-E` emits MASM-expanded text; `-M` emits `INCLUDE` dependencies.
- Native `#` meta-directives are disabled in the lexer.

Authority: ADR-0217, ADR-0231, ADR-0236, ADR-0260.

### 3.4 asm86 dialect — `--syntax=asm86`

Intended source is `.asm` for the IBM PC 5150 BIOS / ASM86. It shares the MASM text preprocessor (`pp_set_masm` is enabled for both `masm` and `asm86`). The `--compat=asm86`, `--compat=asm86-v2` and `--rom-*` compatibility switches preserve byte-for-byte identity on the BIOS ROM regression tests.

Authority: ADR-0162, ADR-0163, ADR-0217, ADR-0260.

### 3.5 Object formats — `-f`

Eight output formats are supported: `bin` (flat binary), `elf64`, `elf32`, `win64` (COFF AMD64), `win32` (COFF I386), `macho64`, `macho32`, and `omf` (16- and 32-bit). DWARF debug info emission (ADR-0099) is layered on the relevant formats.

Authority: [`design-object-files.md`](../design-object-files.md), [`high-level-design.md`](../high-level-design.md).

### 3.6 Linker — `tatum-link`

The cross-linker reads relocatable objects produced by `tatum -f` and emits executables or flat images. Input → output matrix:

| Input objects (`tatum -f`) | Output | Default image base |
| --- | --- | --- |
| `win64` (COFF AMD64) | PE32+ | `0x140000000` |
| `win32` (COFF I386) | PE32 | `0x400000` |
| `elf64` | ELF64 x86-64 `ET_EXEC` | `0x400000` |
| `elf32` | ELF32 x86 `ET_EXEC` | `0x08048000` |
| `macho64` | Mach-O 64 `MH_EXECUTE` | `0x100000000` |
| `macho32` | Mach-O 32 `MH_EXECUTE` | `0x1000` |
| `omf` (16-bit) | DOS MZ EXE, or `.COM` if `-o` ends in `.com` | `0x400000` |
| `omf` (32-bit) | PE32 | `0x400000` |

- `--target=kex` emits a static KEX v2 executable from AMD64 COFF objects (requires `--image-base` and `-e`).
- `--oformat=binary` emits a flat raw image (no headers) from ELF or COFF objects only, image base `0`.
- `-g` / `--emit-symtab` passes debug info through for static ELF64/ELF32 (`.symtab`/`.strtab` + `.debug_*`) and static PE32+/PE32 (`.debug$S`/`.debug$T`), and is rejected for dynamic, Mach-O, OMF, KEX and binary output (ADR-0247, ADR-0282 D6/D7/D9). ELF `.eh_frame` sections from `.cfi_*` are merged with duplicate CIEs deduplicated (ADR-0282 D4).
- `-T`/`--script` selects a declarative linker-script subset (static ELF64/ELF32 or `--oformat=binary`); `--keep-section` retains a named section with `__start_<stem>`/`__stop_<stem>` boundary symbols (ADR-0279).
- `-shared` (PE DLL with `.edata` exports, or ELF64 `ET_DYN` shared object), `-pie` (ELF64 `ET_DYN` executable), `--reloc` (PE `.reloc` ASLR table), `--export`/`--def` (export lists) and `--soname` (ELF `DT_SONAME`) cover P30 Batch 3B (ADR-0280); `LK034`/`LK035` report bad export definitions and unsupported dynamic relocations.

Formats must not be mixed within one link (`LK013`), nor 16/32/64-bit objects (`LK023`). Authority: [`reference/tatum-link.md`](tatum-link.md), [`design-linker.md`](../design-linker.md).

### 3.7 Archiver — `tatum-ar`

Subcommands `r` (create/merge), `q` (quick append, never overwrite), `s` (rebuild symbol index = `ranlib`), `d` (delete), `t` (list), `x` (extract).

- OMF and COFF archives use the Microsoft Library layout (big-endian `/` and little-endian `/` linker symbol tables, optional `//` long-name table); ELF64 archives use the GNU/SVR4 single-index layout.
- Time, uid, gid and mode are always written as `0` — archives are byte-for-byte reproducible (INV-08).
- One archive holds one flavor (no OMF/COFF/ELF64 mixing); `q` always rebuilds the index (the GNU "append without index" fast path is deliberately absent).

Authority: [`reference/tatum-ar.md`](tatum-ar.md), ADR-0226, ADR-0227, ADR-0248, ADR-0254.

### 3.8 Symbol inspector — `tatum-nm`

Reads ELF32/ELF64 relocatable objects, GNU/SVR4 ELF archives, and standalone i386/AMD64 COFF objects. Type letters are GNU `nm`-compatible: `T`/`t`, `D`/`d`, `B`/`b`, `R`/`r`, `A`/`a`, `U`, `W`, `V`, `?`, plus COFF-specific `C` (common) and `w` (undefined weak external). `-S` shows section-relative size/address, `-g`/`-u` filter external/undefined, `-n` sorts by address.

Authority: [`reference/tatum-nm.md`](tatum-nm.md), ADR-0262, ADR-0263, ADR-0265.

### 3.9 Interactive frontend — `tatum-dbg`

An interactive assembler/debugger frontend. Commands: `A` (assemble), `D` (dump), `O` (output format), `B`/`W` (breakpoints/watchpoints), `Q`/`?` (quit/help), plus `R`/`T`/`G`/`E`/`P`/`F`/`C`/`M`/`U`. Supports assembly, memory dump, disassembly, single-step, breakpoints, conditional breakpoints, and flat-binary output.

Authority: [`reference/tatum-dbg.md`](tatum-dbg.md), ADR-0052, ADR-0113, ADR-0114.

### 3.10 Disassembler

Reachable via `tatum --disasm` and `tatum-dbg` `U`. It shares the instruction tables (`insns.dat`) with the assembler, so legacy, VEX and EVEX encodings stay in lockstep with assembly. The known residual limits are four rip-relative expression cases recorded in `design-disassembler.md` §8.

Authority: ADR-0053, [`design-disassembler.md`](../design-disassembler.md).

## 4. Closed paths

### 4.1 Dual frontends (`--frontend` / `-a` / `--assemble`)

ADR-0260 retired the `--frontend <preproc|lang|asm>` switch, its `-a`/`--assemble` aliases, and the user-facing `lang` frontend concept. Passing any of them fails as an unrecognized option (`CL002`, exit code 2) with no compatibility shim. The public C API follows suit: `TatumOptions.frontend` / `TATUM_FRONTEND_*` were replaced by `TatumOptions.mode` / `TATUM_MODE_*`. This is a deliberate breaking change to the CLI contract (INV-07).

Authority: ADR-0260.

### 4.2 Linker boundary non-goals

ADR-0257 declared four residual `tatum-link` boundary items as non-goals, each with a re-evaluation trigger, and closed FR-104 as Implemented:

| Item | Decline | Re-evaluation trigger |
| --- | --- | --- |
| 4 GiB segments | location-counter and relocation arithmetic are 32-bit; OMF 32-bit already rejects these | a consumer needs a single segment ≥ 4 GiB (64-bit location counter) |
| group-base `LOC=13` | segment-base `LOC=13` (ADR-0230) is implemented; the group-base variant and 16-bit `LOC=13` report `LK026`/`LK025` | a consumer needs group-relative 32-bit base fixups or 16-bit `LOC=13` |
| `LOC=5/6` loader resolution | PE/ELF/Mach-O and OMF MZ/COM relocation models never use loader-resolved fixups | a DOS/OS2 consumer emits loader-resolved fixups |
| LE/LX/PharLap output | niche DOS-extender formats with no consumer; OMF MZ/`.COM` + 32-bit OMF→PE32 already cover the need | a consumer targets OS/2, VxD, or a PharLap extender |

Authority: ADR-0257; [`design-linker.md`](../design-linker.md) §17.

### 4.3 Format boundaries of `tatum-nm` / `tatum-ar`

- `tatum-nm` does not read COFF libraries, import objects, bigobj, Mach-O or OMF (ADR-0262, ADR-0263, ADR-0265).
- `tatum-ar` does not produce Mach-O archives and does not mix OMF/COFF/ELF64 members in one archive.

These are recorded out-of-scope boundaries, not open bugs; the re-evaluation path is a new ADR when a consumer appears.

### 4.4 Charter non-goals

Per [`charter.md`](../charter.md) §3, Tatum does **not** provide: a compatibility layer over external assemblers; a loader/executor of linked images; a standalone reusable disassembler; JIT or host native code generation (execution is offline interpretation only); an IDE; any third-party runtime dependency (INV-05); or vendor-specific instruction sets outside the declared system/vendor scope (ADR-0202), e.g. MPX, RTM, Cyrix, VIA, 287, LOADALL, LWP, FRED, UINTR.

## 5. Default chain at a glance

### 5.1 Assembly pipeline binding (per `--syntax`)

`--syntax` uniquely determines both the assembly dialect and its macro/expansion stage (ADR-0260 D2):

| `--syntax` | Source | Macro / expansion stage | Default pipeline | `-E` output | `-M` dependencies |
| --- | --- | --- | --- | --- | --- |
| `tatum` (default) | `.ttm` | hygienic `#` expansion | `#` expand → assemble | expanded pure-assembly text | `#include` / `#import` |
| `nasm` | `.asm` | NASM `%` text preprocessor | `%` preproc → assemble in memory | `%`-expanded text | `%include` |
| `masm` | `.asm` | MASM text preprocessor | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |
| `asm86` | `.asm` | MASM text preprocessor | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |

### 5.2 Linking defaults

`tatum-link` sniffs the input object's magic bytes to pick the target (no `-f`): the input format determines both the output format and the default image base (table in §3.6). `--image-base` overrides the default; `--subsystem` selects the PE subsystem: `console` (default), `windows`, `efi_application`, `efi_boot_service_driver` or `efi_runtime_driver` (PE output only).

## 6. Unverified surface

1. **macOS host real-machine testing.** The CTest matrix runs on Linux (Ubuntu) and Windows; Mach-O end-to-end cases are `SKIP`ped off-macOS. Byte-for-byte identity across all three hosts (INV-08) still needs a macOS host run to be demonstrated end to end.
2. **NASM-dialect unsupported items.** The known gaps are itemized in ADR-0074 §4.2 (e.g. narrow-field handling, 64-bit `[es:…]` addressing) rather than treated as silent acceptances.
3. **Disassembler residual expression limits.** The four rip-relative cases in `design-disassembler.md` §8 remain documented limits.
4. **`tatum-nm`/`tatum-ar` format boundaries.** The unsupported formats in §4.3 are recorded boundaries, not outstanding deliverables.

## 7. Related documents

| Document | Role |
| --- | --- |
| [`charter.md`](../charter.md) | scope, capabilities and non-goals (source of truth) |
| [`high-level-design.md`](../high-level-design.md) | architecture and cross-platform contract |
| [`design-object-files.md`](../design-object-files.md), [`design-linker.md`](../design-linker.md) | object/executable formats and linking |
| [`design-disassembler.md`](../design-disassembler.md), [`design-execution-engine.md`](../design-execution-engine.md) | disassembly and offline execution |
| [`design-frontends.md`](../design-frontends.md), [`macro-system.md`](../macro-system.md), [`language-specification.md`](../language-specification.md), [`keywords.md`](../keywords.md) | dialects, macros, language and CLI |
| [`reference/tatum-link.md`](tatum-link.md), [`reference/tatum-ar.md`](tatum-ar.md), [`reference/tatum-nm.md`](tatum-nm.md), [`reference/tatum-dbg.md`](tatum-dbg.md) | per-tool manuals |
| [`plan/roadmap.md`](../plan/roadmap.md), [`development-status.md`](../development-status.md) | plan and runtime numbers |
| ADR-0260, ADR-0257, ADR-0219, ADR-0074, ADR-0162, ADR-0217, ADR-0052, ADR-0053, ADR-0202, ADR-0226/0227/0248/0254, ADR-0262/0263/0265, ADR-0228 | decisions backing this overview |
