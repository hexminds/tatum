---
title: Current Development Status
doc_id: STATUS
version: 2.357
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: overview
source_of_truth: true
---

# Current Development Status

> **Snapshot date: 2026-12-29 (P30 milestone)**. This file is a **milestone-level snapshot** and keeps only facts that are still valid; it is rewritten in full at milestone transitions. Daily closeout lives in the auto-generated `.ai/STATUS.md`; full history is in [`../tracking/development-log.md`](../tracking/development-log.md) (append-only, **never read whole**; locate with `grep -n '^## '`) and per-card records in `tracking/task-cards/` / `.ai/sessions/`. For on-demand navigation see [`context-map.md`](./context-map.md); the document map is maintained only by [`index.md`](./index.md).
>
> **Session-start reading (P0)**: run `python tools/check_context_budget.py --boot` (ceiling 20,000 tokens) → read `.ai/STATUS.md` (auto board) → latest record under `.ai/sessions/` ([`INDEX.md`](../.ai/sessions/INDEX.md)) → read this file only on demand for the milestone snapshot. Never read whole: `../tracking/development-log.md`, `adr/README.md`, `test-cases.md`, `tools/insns.dat`, `src/lang_*tables.h`, or any generated artifact.

## Current Phase: P30 complete (Batches 1A–3D) — toolchain maturity & NASM/MASM gap closure

- **Completed**: P8 instruction tables; P9/P10 object files (`elf64`/`win64`/`macho64`/`elf32`/`win32`/`macho32`); P12 disassembler; P13 alignment; P15 `tatum-dbg`; P18 debugging; P19/P20 coverage/audit; P23–P25 `matum` self-hosting (P24 M7 deferred); P26-M1–M2 bare-metal ELF + linker script (`TC-382`, `TC-463`); P27-M1a–M5 `lang` frontend; P28-M1–M5; P29-M1–M3 cross-repo governance; Wave 1/2 (`TC-433`–`TC-448`, `ADR-0266`–`ADR-0270`); macOS platform verification (`TC-449`–`TC-453`, `ADR-0271`–`ADR-0273`); **P30 complete**: 1A–1C hygiene/CI (`TC-455`, `TC-456`, `TC-459`, `TC-460`), 2A ADR promotion/doc sync (`TC-457`), 2B native `#struct` (`TC-458` / `ADR-0276`), 2C float constant expressions + COFF COMDAT declarations (`TC-462` / `ADR-0278`), 3A declarative linker script + `--keep-section` (`TC-463` / `ADR-0279`), 3B PE ASLR/DLL exports + ELF64 PIE/`-shared` (`TC-464` / `ADR-0280`), 3C `.cfi_*`/`.eh_frame` + multi-format `-g` passthrough (`TC-465` / `ADR-0282`), 3D data/TLS imports + `tatum-ar` Mach-O archives + `tatum-nm` Mach-O/OMF (`TC-466` / `ADR-0283`, closing FR-105); follow-ons: `TC-467` `#struct` doc comments (`ADR-0277`), `TC-468` COMDAT `LARGEST` (`BUG-073`), `TC-469` Mach-O `__LINKEDIT` overlap (`BUG-074`), `TC-472` Mach-O PC32 addend tail (`BUG-075`), `TC-473` `--gates-only`/stamp cache, `TC-474` auto `.ai/STATUS.md`, `TC-475` headless C11 embedding API Phase 1 (`ADR-0281`).
- **Deferred**: `o16`/`o32` prefix-modifies-instruction stays deferred per `ADR-0168` §4 and `ADR-0249` D3/§7 (rejected for Batch 2C in `ADR-0278` §1.2/§3); P30 Phase 4 L3 decisions were closed by the owner on 2027-01-02: D-01 authorised as full implementation (`ADR-0314` Proposed, P31 M1–M6), D-02 landed as `ADR-0301`, D-03 recorded as status quo (C1).
- **Pending Proposed ADRs (awaiting owner decision)**: none outstanding. `ADR-0276`–`ADR-0283` were promoted `Proposed` → `Accepted` in their batches (2026-12-28/29).

| Date | Card | Summary |
| --- | --- | --- |
| 2026-12-29 | TC-466 | P30 Batch 3D (`ADR-0283`): data imports across dynamic boundaries (PE `__imp_` → IAT slot without thunk; ELF64 `OBJECT` → zeroed `.got` + `GLOB_DAT`; Mach-O `OBJECT` → `__got` slot without `__stubs`); ELF64 local-exec TLS (`.tdata`/`.tbss` `SHF_TLS`/`STT_TLS`, `wrt ..tpoff` → `R_X86_64_TPOFF32`, `PT_TLS`); `tatum-ar` Mach-O 64/32 Darwin/BSD archives (`#1/<len>`, `__.SYMDEF SORTED`, FR-105); `tatum-nm` Mach-O/OMF readers + content-magic dispatch; CTest 345. |
| 2026-12-29 | TC-465 | P30 Batch 3C (`ADR-0282`): `.cfi_*` → ELF `.eh_frame` (CIE/FDE, `AS301`, new `src/lang_asm_cfi.c`); linker `.eh_frame` merge with CIE dedup (new `src/link/link_ehframe.c`); `-g` passthrough widened to ELF32 and PE (CodeView `.debug$S`/`.debug$T`, `0x40000240`); `eh_frame_e2e`/`debug_passthrough_e2e`. |
| 2026-12-29 | TC-464 | P30 Batch 3B (`ADR-0280`): PE `.reloc` (ASLR) and `-shared` DLL `.edata` exports (`--export`/`--def`/`--soname`, `LK034`/`LK035`); ELF64 `ET_DYN` `-shared`/`-pie` with `.rela.dyn` (`RELATIVE`/`R_X86_64_64`/`GLOB_DAT`) and `DT_FLAGS_1/DF_1_PIE`; new `src/link/link_export.c`, `test_link_export` 120 checks, `reloc_export_e2e`. |
| 2026-12-28 | TC-475 | Headless C11 embedding API Phase 1 (`ADR-0281`): `<tatum/tatum_embed.h>`, `tatum_embed` static target, in-memory asm (4 dialects) with spans/diagnostics, disassembly wrapper, flat-memory `ExecCpu` with write tracking; Phases 2–3 out of scope (need new ADRs). |
| 2026-12-28 | TC-474 | Auto-generated `.ai/STATUS.md` (≤ 6 KB) + session start on `.ai/STATUS.md`; `docs/development-status.md` demoted to milestone-only snapshot; daily tasks regenerate `.ai` indexes via `gen_ai_index.py`. |
| 2026-12-28 | TC-473 | `tools/verify.py --gates-only` and `.verify_stamp.json` fingerprint cache eliminate redundant full test runs after doc closeout. |
| 2026-12-28 | TC-472 | `BUG-075`: Mach-O PC32 addend writeback for RIP-relative operands with trailing immediates (`addend = field - tail`); `test_lang_obj` 936 checks, `macho64_e2e` fixtures. |
| 2026-12-28 | TC-469 | `BUG-074` (matum TC-0187): Mach-O `__LINKEDIT.vmaddr = data_off + data_vmsize` while `fileoff = data_off + data_filesize`; `test_link_macho` 132 checks, `macho64_e2e` `__bss` fixtures. |
| 2026-12-28 | TC-468 | `BUG-073`: deferred COFF COMDAT merge emits one copy for `LARGEST` on direct inputs (archive boundary retained); `test_link_coff` 125 checks. |
| 2026-12-28 | TC-467 | `#struct` in `--emit-doc` (`ADR-0277`): `LANG_DOC_STRUCT`, `LangDocItem.fields`, JSON/Markdown/HTML rendering with existing `lang_doc.*` Goldens unchanged; `test_lang_doc` 80 checks. |
| 2026-12-28 | TC-463 | P30 Batch 3A (`ADR-0279`): `-T`/`--script` declarative subset (`ENTRY`, `SECTIONS`, VMA/LMA, `AT`, `ALIGN`, expressions, `.`/symbol assignments) and `--keep-section`; `LK031`–`LK033`; `test_link_script` 104 checks, `link_script_e2e`. |
| 2026-12-28 | TC-462 | P30 Batch 2C (`ADR-0278`): binary64 float constant expressions (`LVAL_FLOAT`, `dd`/`dq`/`dt`/`do`, `AS296`–`AS298`/`EX081`) and COFF `section(comdat=/leader=/assoc=)` (`AS299`/`AS300`); `link_coff_comdat_e2e`, `float_expr` INV-08 fixture. |
| 2026-12-28 | TC-458 | P30 Batch 2B (`ADR-0276`): native `#struct` layout (`packed`, `align(N)`, nesting), flattened `Name.field`/`Name.__size__`/`Name.__align__` + `sizeof(Name)`, `EX077`–`EX080`, `src/lang_exec_struct.c`; NASM 3.02 `struc` cross-check. |
| 2026-12-27 | TC-457 | P30 Batch 2A: `ADR-0256` and `ADR-0261` promoted `Accepted`, `ADR-0244` superseded; `#ident`/`#sym` and `LVAL_STR` documented; `EX072`/`EX073`/`EX076` unit coverage. |
| 2026-12-27 | TC-456 | P30 Batch 1B: `check_arch_docs` wired into T0 gates (7 → 8); `unit_python --jobs N` sharding (4 shards by default). |
| 2026-12-27 | TC-455 | P30 Batch 1A: `design-linker.md` realigned with `ADR-0270`; GCC 15 / MSVC `/W4` zero-warning cleanup (10 + 5 → 0). |
| 2026-12-28 | TC-459 / TC-460 | P30 Batch 1C: 3-OS CI matrix and sanitizer job repaired (Windows UTF-8 stdout, NASM 3.02 in CI, `TATUM_STATIC_LINK`); the three memory-safety defects surfaced (`BUG-070`/`BUG-071`/`BUG-072`) fixed; remote Ubuntu ASan tree 329/329. |
| 2026-12-28 | TC-470 / TC-471 | Python ≥ 3.10 startup gate enforced in all tool entry points and minimum-version docs synced (align with matum). |

*(Earlier batches `TC-415`–`TC-454` are archived in [`../tracking/development-log.md`](../tracking/development-log.md) and `tracking/task-cards/INDEX.md`.)*

## Status Highlights (basis for planning)

- **Instruction data**: `tools/insns.dat` 4947 lines / 4243 forms / 1873 mnemonics; `cpus.dat` has 115 `[isa]` keys (128-bit mask, append-only). Only `x87` and `avx512vl` lack a `feat` data row. Check both data table and hand-written dispatch before claiming gaps (ADR-0026 §6).
- **Hand-written encoders**: `in`/`out`, descriptor instructions, string instructions (`movs`/`stos`/`lods`/`cmps`/`scas`), and 13 remaining 80286 members (`design-insn-tables.md` §5).
- **Modes & encoding**: `bits 16`/`32`/`64` and 8086/286/386 gating closed at mnemonic level; 13 encoding kinds (VEX/EVEX/REX2/XOP/etc.); AVX-512 F/BW/DQ/CD/ER/PF/VL + decorators verified against SDM. Disassembler shares `insns.dat`, with 4 residual `rip-rel` expressiveness boundaries (`design-disassembler.md` §8).
- **Dialects & diagnostics**: one pipeline bound to `--syntax` (`tatum` default, `nasm`, `masm`, `asm86`; ADR-0260); `-E` stops after expansion, `--no-preprocess` assembles pre-expanded text; `--emit-doc` from native doc comments (ADR-0253); `#struct` (`ADR-0276`) and COFF COMDAT declarations (`ADR-0278`). Dotted section names supported in `tatum`/`masm` (`ADR-0274`); `CL006` keeps `--syntax=masm` off `-f elf64`. Diagnostics cover **623 codes with 1882/1882 call sites (100%)**, a hard gate.
- **Artifacts**: 5 executables — `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`; plus static library `tatum_embed` (`include/tatum/tatum_embed.h`, `ADR-0281`).
- **Linker & tools**: `tatum-link` covers PE32+/PE32 (ASLR, DLL exports, COFF/import libs), ELF64/ELF32 (PIE, `-shared`, `.eh_frame` merge, `.symtab`/DWARF, `-g`), Mach-O 64/32, OMF 16/32, flat binary, declarative scripts (`-T`), boundary symbols, data/TLS imports; `tatum-ar` covers COFF, ELF64, OMF, Mach-O 64/32 Darwin/BSD containers; `tatum-nm` covers ELF, COFF, Mach-O, OMF and archive dispatch.
- **Compiler warnings**: Windows MSVC `/W4` and Ubuntu GCC 15.2 `-Wall -Wextra -Wpedantic` build Debug **and** Release with **0 warnings**; macOS AppleClang 11 is at zero since TC-450.

## Next Steps (recommended order)

1. **P31 (object tools) is the current phase** (`plan/roadmap.md` §21, `ADR-0314` Proposed; owner has authorised full `tatum-objdump` + `tatum-objcopy` implementation). Remaining candidate directions: (a) `tatum-playground` headless embedding API Phases 2–3 (encoding anatomy, CPU profile gating/`CPUID`, real-mode segmented addressing/A20, then port/trap/IRQ hooks — each needs a new L2 ADR per `ADR-0281`); (b) P30 Phase 4 L3 decisions (`D-01`–`D-03`); (c) brainstorm candidates in [`plan/feature-brainstorm-differentiators.md`](./plan/feature-brainstorm-differentiators.md).
2. **Operational follow-ons**: `TC-459` final 3-OS CI re-verification is still blocked account-side (GitHub Actions spending limit; raise the limit and re-run); optional zh-Hans mirror hygiene (216 mirrors behind baseline; `docs/design-frontends.md` and `docs/development-status.md` among them).
3. **Do not re-review closed ground**: the 86 NASM-lenient aliases stay frozen (`insn-form-gap-audit-2026-12.md`, ADR-0123/0204/0206); `bt` has no EVEX/NF shapes (ADR-0189); 10 P20 candidates characterised (ADR-0074 §4.2); 4 disassembler boundaries are all `rip-rel` (ADR-0195); 16-bit DOS linking non-goals frozen (ADR-0257); data/TLS import non-goals frozen (ADR-0283).

## Open Items and Known Issues (unclosed items only)

| Item | Current state | Where it went |
| --- | --- | --- |
| 16-bit OMF & archive boundaries | 16/32-bit OMF, `tatum-ar` (`r`/`q`/`s`/`d`/`t`/`x`, OMF/COFF/ELF64/Mach-O Darwin/BSD), far pointers `LOC=3/11` landed; Mach-O archive members delivered by `TC-466` (FR-105 closed); non-goals per ADR-0257: 4 GB segments, group-base `LOC=13`, `LOC=5/6`, LE/LX/PharLap | ADR-0257, ADR-0224–0230/0238/0248/0254/0283 |
| Dynamic/TLS import boundaries | ELF copy relocations, ELF32 data/TLS imports, dynamic/initial-exec/TLV TLS (`..gottpoff`, `TLSGD`, Mach-O TLV, PE TLS), Mach-O archive pulling in `tatum-link`, and fat/universal Mach-O stay out of scope | ADR-0283 §non-goals |
| Embedding API Phases 2–3 | Phase 1 delivered (`TC-475` / `ADR-0281`); Phase 2 (encoding anatomy, CPU profile `#UD` gating/`CPUID`, segmented real-mode/A20) and Phase 3 (port/trap/IRQ/cycle hooks) need separate L2 ADRs | `ADR-0281` D1/§out-of-scope |
| Optional listing (`-l`) enhancements | Expansion chains, `%rep` rounds, `nobits` length display landed (ADR-0063/0064/0106) | `syntax-v0.1.md` §9.6 |
| E2/E3 migration (if restarted) | Requires dropping "diagnostics unchanged" premise and updating 6 assertions | `design-insn-tables.md` §5 |
| Merging GPR/mem on EVEX `vmovq` | No length difference (fixed 4-byte EVEX), only W bit differs | ADR-0042 D4 declines |
| Memory safety | Local ASan / UBSan / libFuzzer + custom mutator (`TC-148`/`TC-149`) green. **Gaps**: fuzz+ASan cannot share one tree on local Windows LLVM; no Windows LSan; no input-size ceiling (T-02). CI sanitizer job (`ADR-0268`) builds/runs weekly and on demand; the three defects it surfaced (`BUG-070`/`BUG-071`/`BUG-072`) are fixed in `TC-460` | `security-privacy.md` §2; ADR-0055/0105; `tracking/bug-log.md` |
| No hard ceiling on file size / line length | Stress baselines measured, no hard ceiling (adding one is red-zone CLI contract change) | `security-privacy.md` §2.1 |
| `tatum-dbg` terminal coverage | Windows Terminal, legacy conhost, and Linux real-terminal checklists 1–13 verified; `auto` fallback / `DB010` / `CL024` real-terminal branches have no test env | `operations.md` §3; ADR-0108/0109 |
| Unsupported NASM-dialect items | Recorded per ADR-0074 §4.2: narrow-field `wrt` (`AS256`), 64-bit `[es:…]` (`AS056`), 10 audit candidates | ADR-0074 §4.2 |
| 4 disassembler expressiveness boundaries | All are `rip-rel` (`{evex}` output removes EVEX/VEX shadow ambiguity, ADR-0195) | `design-disassembler.md` §8/§8.1 |
| Disassembler throughput | NFR-08 measured (11.3 / 21.4 / 8.5 / 123.1 MB/s); criteria define measurement, not numeric threshold | `requirements.md` NFR-08; ADR-0066 |
| Test-environment & CI coverage | `.github/workflows/ci.yml` covers `ubuntu-latest`, `windows-latest`, `macos-latest` × `debug`/`release` via Ninja presets + `tools/check_inv08_golden.py`; `.github/workflows/sanitizers.yml` runs weekly Clang ASan/UBSan + corpus replay. Local macOS 11.7.11 verification done in `TC-449`–`TC-453` (AppleClang 11, Python 3.9.8, CMake 4.5.1 + NASM 3.02 from source); 6 documented SKIPs on that host (`nasm_unimplemented_gen`, `web_demo_smoke`, `link_pe64_e2e`, `link_pe32_e2e`, `elf32_e2e`, `iced_check_8086`). **State (TC-459)**: after the UTF-8 stdout, NASM 3.02 and ASCII-directory repairs the last fully observed run had `format-check`, both `ubuntu-latest` and both `macos-latest` cells green and one Windows case (`win64_coff_struct`) since fixed but not re-verified; the final run and rerun could not start any job because the organisation's Actions spending limit was reached (account-level block, not a tree defect). The sanitizer job's own flags were verified locally on the remote Ubuntu host: 37/37 in the job's scope and 329/329 overall with no UBSan error | `operations.md` §1; `ADR-0268`; `SESSION-20261227-06`; `TC-459`; `TC-460`; `TC-461` |
| zh-Hans mirror parity | 149 mirrors aligned / 216 behind baseline / 0 ahead (`check_docs.py`, 2026-12-29); optional hygiene, not a gate failure | `tests/zh_hans_mirror_baseline.txt`; P30 Phase 4 D-03 |
| `tatum-objdump` (FR-107) | Not implemented. L3 decision `ADR-0314` Proposed (2027-01-02); milestone M1 | `plan/roadmap.md` §21; `ADR-0314` |
| `tatum-objcopy` (FR-108) | Not implemented. L3 decision `ADR-0314` Proposed (2027-01-02); milestones M2–M5 | `plan/roadmap.md` §21; `ADR-0314` |

## Key Numbers (2026-12-29, measured by command)

| Metric | Value |
| --- | --- |
| `insns.dat` | 4947 lines; 4243 forms (`INSN_FORMS_COUNT`); 1873 mnemonics (`INSN_DEFS_COUNT`); 115 capability keys; 101 operand words / 13 encoding kinds |
| CTest | **345** registered (`gen_test_docs.py --check`); full `python tools/verify.py` on `TC-466`: Windows Debug **344/344** and Release **344/344** passed (2 host-conditional skips: `elf32_e2e`, `macho64_e2e`; `fuzz_short` is `-DTATUM_FUZZ=ON` only) |
| Executables | 5: `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`; static library `tatum_embed` |
| Unit tests (selected, measured 2026-12-29) | 36 binaries; `test_lang_asm_reloc` **13815**, `test_lang_asm_data` **687**, `test_lang_asm_symbol` **531**, `test_lang_asm_expr` **231**, `test_lang_asm_cfi` **68** (lang_asm total **15332**), `test_lang_disasm` **11262**, `test_lang_obj` **936**, `test_lang_exec` **837**, `test_lang_doc` **80**, `test_link_elf` **246**, `test_link_pe` **238**, `test_link_elf_dyn` **138**, `test_link_macho` **132**, `test_link_coff` **125**, `test_link_export` **120**, `test_link_script` **104**, `test_link_macho_dyn` **85**, `test_ar_lib` **169**, `test_exec` **267**, `test_theme` **290** |
| Python black box | `unit_python` **507** cases (measured 2026-12-29; `--jobs 8` 2.16 s) |
| Diagnostic error codes | **623**; coverage **1882/1882 (100%)**, hard gate |
| Controlled docs / ID refs / ADRs | **381** docs / 380 unique ids / **8059** id refs / **283** ADRs (`check_docs.py`, 2026-12-29); zh-Hans 149 aligned / 216 behind / 0 ahead |
| Requirements / risks | 114 requirements traced (106 FR + 8 NFR, `traceability.md`); 10 RISK (7 active, 3 mitigated) |
| Memory safety / stress / disasm | ASan 3000 rounds 0 findings; libFuzzer 20k rounds green; floor 9.7 MB; disasm 11.3 / 21.4 / 8.5 / 123.1 MB/s (last measured on `TC-148`/`TC-149`/`NFR-08`) |
| Parallel test runner | `unit_python`: **507** cases; CTest default is 4 shards (`TATUM_UNIT_PYTHON_JOBS`); `--jobs 8` 2.16 s on 2026-12-29 |
| Compiler warnings | Windows MSVC `/W4`: **0** (Debug + Release); Ubuntu GCC 15.2: **0** (Debug + Release); macOS AppleClang 11: **0** |
| Formatting | `clang-format` **23.1.4**, **166** managed files (`python tools/format.py --check`, 2026-12-29) |

## Build and Test Commands

All platforms use Ninja single-config presets (`CMakePresets.json`: `debug` → `build/debug/bin/`, `release` → `build/release/bin/`):

```sh
python tools/verify.py --docs-only   # T0: 8 doc/index/budget/architecture gates (~2s)
python tools/verify.py --only <re>   # T1: targeted Debug build + CTest regex
python tools/verify.py --fast        # T2: Debug build + fast CTest (~14s)
python tools/verify.py               # T3: full Debug + Release build + CTest
python tools/verify.py --gates-only  # doc-only recheck after code freeze (stamp cache)
python tools/doctor.py               # environment & tool baseline diagnostics
```

See [`operations.md`](./operations.md) and [`process/dev-test-playbook.md`](./process/dev-test-playbook.md) for manual `cmake --preset` commands, summary logging, and environment troubleshooting.

## Document Map and Maintenance Rules

- **Document map**: [`index.md`](./index.md) §1; **on-demand section map**: [`context-map.md`](./context-map.md).
- Daily tasks do not hand-edit this file or `../tracking/development-log.md`; they regenerate `.ai/STATUS.md` and the `.ai` indexes via `python tools/gen_ai_index.py`. This file is rewritten in full at milestone transitions with command-measured numbers (`AGENTS.md` §6); per-round details go to `.ai/sessions/`.
- Budgets gated by `tools/check_context_budget.py`: `AGENTS.md` ≤ 20 KB, this file ≤ 24 KB, `.ai/STATUS.md` ≤ 6 KB, handoff ≤ 8 KB, task card ≤ 24 KB, boot ≤ 20,000 tokens.
