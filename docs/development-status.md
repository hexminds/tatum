---
title: Current Development Status
doc_id: STATUS
version: 2.339
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: overview
source_of_truth: true
---

# Current Development Status

> **Snapshot date: 2026-12-28**. This file is a **snapshot of current state** and keeps only facts that are still valid; it is rewritten in full after each batch completes. Full history lives in [`development-log.md`](./development-log.md) (append-only, **never read whole**; locate with `grep -n '^## '`); for on-demand navigation see [`context-map.md`](./context-map.md); the document map is maintained only by [`index.md`](./index.md).
>
> **Session-start reading (P0)**: run `python tools/check_context_budget.py --boot` (ceiling 20,000 tokens) → read this file → latest record under `.ai/sessions/` ([`INDEX.md`](../.ai/sessions/INDEX.md)) → locate task sections via `context-map.md` (1–3 sections). Never read whole: `development-log.md`, `adr/README.md`, `test-cases.md`, `tools/insns.dat`, `src/lang_*tables.h`, or any generated artifact.

## Current Phase: P29 complete (M1–M3) + Wave 1 (`TC-433`–`TC-437`) + Wave 2 (`TC-438`–`TC-448`) + macOS platform verification (`TC-449`–`TC-453`) + dotted section names (`TC-454` / `ADR-0274`) + CMake 3.21 floor / presets schema 3 (`TC-305` second round / `ADR-0275`) + P30 Batch 1A (`TC-455`): ADR-0270 doc drift and GCC 15 / MSVC zero-warning cleanup + P30 Batch 1B (`TC-456`): T0 gate set 7 → 8 and sharded `unit_python` + P30 Batch 2A (`TC-457`): `ADR-0256` / `ADR-0261` promoted to `Accepted`, `ADR-0244` superseded, lang specification doc drift closed + P30 Batch 1C (`TC-459`): 3-OS CI matrix and sanitizer job repaired (Windows UTF-8 stdout, NASM 3.02 in CI, `TATUM_STATIC_LINK`), three memory-safety defects surfaced + P30 Batch 1C follow-up (`TC-460`): the three memory-safety defects the sanitizer job surfaced are fixed (`BUG-070`/`BUG-071`/`BUG-072`)

- **Completed**: P8 instruction tables; P9/P10 object files (`elf64`/`win64`/`macho64`/`elf32`/`win32`/`macho32`); P12 disassembler; P13 alignment; P15 `tatum-dbg`; P18 debugging; P19/P20 coverage/audit; P23–P25 `matum` self-hosting (P24 M7 deferred); P26-M1 bare-metal ELF; P27-M1–M5 `lang` frontend; P28-M1–M5 `sysretq`/boundary symbols/flat binary/ELF64 `.symtab`+DWARF/ELF64 `.a`; P29-M1–M3 cross-repo governance; `tatum-link`/`tatum-ar`/MASM B1–B6/OMF; `tatum-nm` ELF+archives+COFF (`TC-416`/`TC-424`/`TC-426`); architecture remediation (`TC-417`–`TC-423`, see [`plan/architecture-remediation-plan.md`](plan/architecture-remediation-plan.md)); tri-repo governance & env tooling (`TC-428`–`TC-432`); Wave 1 cleanup (`TC-433`–`TC-437`); Wave 2 (`TC-438`–`TC-448`: `ADR-0266`–`ADR-0270`); **macOS platform verification (`TC-449`–`TC-453`: Python 3.9 compat, AppleClang zero warnings, `ADR-0271`–`ADR-0273` Mach-O object/link fixes; NFR-01 OS dimension now measured on macOS 11.7.11)**; **P30 Batch 1A (`TC-455`: ADR-0270 doc drift in `design-linker.md`, ADR-0262 index row, GCC 15 / MSVC zero-warning cleanup — 10 GCC + 5 MSVC warnings → 0)**; **P30 Batch 1B (`TC-456`: `check_arch_docs` wired into the T0 gate set (7 → 8) and `unit_python` sharded via `--jobs N` — 505 cases, 14.0 s serial → 3.7 s with 4 shards)**; **P30 Batch 2A (`TC-457`: `ADR-0256` and `ADR-0261` promoted `Proposed` → `Accepted`, `ADR-0244` → `Superseded`; `#ident`/`#sym` and compile-time string values (`LVAL_STR`) written into `syntax-v0.1.md` / `macro-system.md` / the user manual with the zh-Hans mirrors; `EX072`/`EX073`/`EX076` gained unit coverage)**; **P30 Batch 1C (`TC-459`: the 3-OS CI matrix had been red since it was introduced — the Windows cells failed on `UnicodeEncodeError` (cp1252 stdout) and the sanitizer job failed to link (`-static` vs ASan); both repaired, plus NASM 3.02 installed in the Windows cell and the COFF comparison case directory made ASCII-only; the sanitizer job now links and runs, and it surfaced three memory-safety defects: `BUG-070`/`BUG-071`/`BUG-072`)**; **P30 Batch 1C follow-up (`TC-460`: the three memory-safety defects are fixed — `check_nobits_write` no longer indexes `a->secs[-1]`, the macro store no longer compares against a freed name, and the flat-binary test fixture supplies the bytes it declares; the remote Ubuntu ASan tree is now **329/329** and the sanitizer job's 37-case scope is green there)**.
- **Deferred**: `o16`/`o32` prefix-modifies-instruction (ADR-0168 §4); `o64` standalone prefix delivered by TC-398 / ADR-0249.
- **Pending Proposed ADRs (awaiting owner decision)**: `ADR-0276` — the native `#struct` layout directive (P30 Batch 2B) — is drafted as `Proposed` (2026-12-28) and awaits the owner's Accept/adjust decision. `ADR-0256` and `ADR-0261` were promoted to `Accepted` in `TC-457` (code landed in `d57c5dd3` / `2e87a7d7`); apart from `ADR-0276` and the `0000-template.md` placeholder, no `Proposed` status remains in `docs/adr/`. (`ADR-0269` delivered in `TC-444`; `ADR-0270` delivered in `TC-445`–`TC-448`; `ADR-0271`–`ADR-0273` delivered in `TC-451`–`TC-453`; `ADR-0274` delivered in `TC-454`; `ADR-0275` delivered in the `TC-305` second round and supersedes `ADR-0216`.)

| Date | Card | Summary |
| --- | --- | --- |
| 2026-12-28 | TC-461 | P30 plan sync: `docs/plan/p30-toolchain-maturity-plan.md` (0.2 → 0.3) records the outcome of every executed batch (1A `TC-455`, 1B `TC-456`, 1C `TC-459` + `TC-460`, 2A `TC-457`), updates the baseline line, and resolves the forward card-number collision (`TC-459`/`TC-460`/`TC-461` were issued during Batch 1C and the plan sync): Batch 2B keeps `TC-458`, Batches 2C–3D become `TC-462`–`TC-466`. |
| 2026-12-28 | TC-460 | P30 Batch 1C follow-up: fixed the three memory-safety defects the sanitizer job surfaced — `BUG-070` (`check_nobits_write` read `a->secs[-1]` when no section was entered), `BUG-071` (`%undefalias` use-after-free in the macro store) and `BUG-072` (a flat-binary test fixture declared 25 bytes over a 24-byte buffer). The remote Ubuntu ASan tree is **329/329** and the sanitizer job's 37-case scope is green; Windows Debug/Release stay **329/329**. |
| 2026-12-28 | TC-459 | P30 Batch 1C (Ops): pushed `master` to `origin` and verified the 3-OS matrix and the sanitizer job. Repaired: the Windows cells' `UnicodeEncodeError` (workflow-level `PYTHONIOENCODING=utf-8`), the sanitizer link failure (`-static` vs ASan → new `TATUM_STATIC_LINK` option), the runner image's stale NASM (3.02 win64 zip, SHA-256 pinned) and the non-ASCII case directory in `tests/compare_nasm/coff_struct.py`. The sanitizer job now builds and runs 37 CTest cases; 34 pass, 3 fail on real memory-safety defects (`BUG-070`/`BUG-071`/`BUG-072`). **The final verification run was blocked account-side (organisation Actions spending limit), so the matrix is not yet re-verified green.** |
| 2026-12-27 | TC-457 | P30 Batch 2A: `ADR-0256` (nine introspection builtins) and `ADR-0261` (`#ident`/`#sym` + compile-time strings) promoted `Proposed` → `Accepted`; `ADR-0244` marked `Superseded`; the lang specification now describes `#ident`/`#sym`, `LVAL_STR` and the `..` range-operator lexical boundary; `EX072`/`EX073`/`EX076` gained unit coverage (the codes had none). |
| 2026-12-27 | TC-456 | P30 Batch 1B: `tools/check_arch_docs.py` added to the T0 `--docs-only` gate set (**7 → 8** gates, gate proven to fail on a broken `src/CMakeLists.txt` reference); `tests/unit_tests.py` gained `--jobs N` (shard by case index, one child process per shard, temp-file sweep disabled inside workers, per-shard scratch cwd); CTest `unit_python` now runs 4 shards by default (`TATUM_UNIT_PYTHON_JOBS`). |
| 2026-12-27 | TC-455 | P30 Batch 1A: `docs/design-linker.md` realigned with `ADR-0270` (PE import libraries / ordinal imports, ELF32 `.a` archives, COMDAT selection rules) and the `ADR-0262` index row set to `Accepted`; GCC 15.2 (Debug/Release) and MSVC `/W4` warning cleanup (10 + 5 → 0), including an uninitialized `Tok.def_line` read fixed in `src/lexer.c`. |
| 2026-12-27 | TC-305 (round 2) | `ADR-0275`: CMake minimum 3.23 → 3.21, `CMakePresets.json` schema 6 → 3 (`cmakeMinimumRequired` 3.21.0); `ADR-0216` superseded; docs/tool hints/mirrors synced to ≥ 3.21; card renamed `TC-305-cmake-minimum-321.md`. |
| 2026-12-27 | TC-454 | `ADR-0274`: dotted section names in `tatum`/`masm` (`^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$`, 255 B), new `AS295`; `CL006` unchanged; Matum inbox receipt. |
| 2026-12-27 | TC-449–453 | macOS platform verification: Python 3.9 `write_bytes` compat across 22 scripts (`TC-449`); AppleClang 11 zero-warning cleanup 491→0 (`TC-450`); `ADR-0271` Mach-O segment `fileoff` alignment (`TC-451`); `ADR-0272` static `MH_EXECUTE` empty `LC_DYLD_INFO_ONLY`/`LC_DYSYMTAB`/`LC_SYMTAB` + `LC_LOAD_DYLIB libSystem` (`TC-452`); `ADR-0273` SDK TAPI `.tbd` text-stub lookup for `-l system` on macOS 11+ (`TC-453`). |
| 2026-12-27 | TC-445–448 | Delivered `ADR-0270` (`tatum-link` Wave 2): COFF short-import ordinal imports & `Hint` (`TC-445`); ELF32 `.a` static archives in `tatum-ar` & `tatum-link` (`TC-446`); COFF COMDAT selection rules 1–6 (`TC-447`); ELF64 GOT relocations & `.got` synthesis (`TC-448`). |
| 2026-12-27 | TC-444 | Delivered `ADR-0269` (closing F-11): added `size_t struct_size` ABI guard, `tatum_options_init()`, and 4 grouped sub-structs (`preproc`/`asm_opt`/`output`/`diag`) in `TatumOptions`; migrated all callers and added ABI boundary unit tests. Debug/Release 329/329. |
| 2026-12-27 | TC-441–443 | Wave 2 L1 structural cleanup: added `tools/check_arch_docs.py` (106 C files, 5 exes); decoupled `tatum_preproc → tatum_util` via `src/pipeline.c` (`tatum_pipeline`); split `emit_insn_form`, `enc_insn_db`, `body_substitute`. |
| 2026-12-27 | TC-438–440 | Delivered `ADR-0266`/`0267`/`0268`: native `tatum` `incbin` + `-M` asset deps (`TC-439`); `-MD`/`-MF`/`-MT` compile-and-emit deps (`TC-440`); 3-OS Ninja CI matrix + `tools/check_inv08_golden.py` + `sanitizers.yml` (`TC-438`). |
| 2026-12-27 | TC-433–437 | Wave 1 cleanup: doc drift alignment & snapshot slimming (`TC-433`); unified `.githooks/pre-commit` (`TC-434`); shared `objfmt_coff_name` (`TC-435`/`BUG-065`); binary-searched `STR_INSNS` & `RENAME_ALIASES` (`TC-436`); wired `TATUM_NASM_INSNS` in CI (`TC-437`). |

*(Earlier batches `TC-415`–`TC-428` are archived in [`development-log.md`](./development-log.md) and `.ai/task-cards/INDEX.md`.)*

## Status Highlights (basis for planning)

- **Instruction data**: `tools/insns.dat` 4947 lines / 4243 forms / 1873 mnemonics; `cpus.dat` has 115 `[isa]` keys (128-bit mask, append-only). Only `x87` and `avx512vl` lack a `feat` data row. Check both data table and hand-written dispatch before claiming gaps (ADR-0026 §6).
- **Hand-written encoders**: `in`/`out`, descriptor instructions, string instructions (`movs`/`stos`/`lods`/`cmps`/`scas`), and 13 remaining 80286 members (`design-insn-tables.md` §5).
- **Modes & encoding**: `bits 16`/`32`/`64` and 8086/286/386 gating closed at mnemonic level; 13 encoding kinds (VEX/EVEX/REX2/XOP/etc.); AVX-512 F/BW/DQ/CD/ER/PF/VL + decorators verified against SDM. Disassembler shares `insns.dat`, with 4 residual `rip-rel` expressiveness boundaries (`design-disassembler.md` §8).
- **Dialects & diagnostics**: one pipeline bound to `--syntax` (`tatum` default, `nasm`, `masm`, `asm86`; ADR-0260); `-E` stops after expansion, `--no-preprocess` assembles pre-expanded text; `--emit-doc` from native doc comments (ADR-0253). Dotted section names supported in `tatum`/`masm` (`ADR-0274`); `CL006` keeps `--syntax=masm` off `-f elf64`. Diagnostics cover **607 codes with 1707/1707 call sites (100%)**, a hard gate.
- **Artifacts**: 5 executables — `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm` (ELF objects/archives + COFF objects).
- **Compiler warnings**: Windows MSVC `/W4` and Ubuntu GCC 15.2 `-Wall -Wextra -Wpedantic` both build Debug **and** Release with **0 warnings** (TC-455); the GCC set differs per configuration — `-Wuninitialized` / `-Wmaybe-uninitialized` only surface at `-O3` (Release), so a Debug-only sweep is not sufficient. macOS AppleClang 11 has been at zero since TC-450.

## Next Steps (recommended order)

1. **Owner review of remaining `Proposed` ADRs**: `ADR-0276` (native `#struct` layout directive, P30 Batch 2B) is drafted and awaits the Accept/adjust decision; the implementation card `TC-458` stays a draft until the ADR is `Accepted`. `ADR-0256` and `ADR-0261` were accepted in `TC-457`.
2. **Build/docs follow-ons**: `TC-459` (P30 Batch 1C) is committed and pushed (`5871d345`, `5bf1468c`, `e5114542`) but its **final CI verification is blocked account-side** — the organisation's GitHub Actions spending limit was reached, so the last run could not start a single job; raise the limit under *Billing & plans* and re-run `gh run rerun 52142351782 --failed` to close the matrix. The three memory-safety defects the sanitizer job surfaced (`BUG-070`/`BUG-071`/`BUG-072`) are fixed in `TC-460` and green under ASan on the remote Ubuntu host. The next language batch is `TC-458` (P30 Batch 2B, native `#struct` layout directives, L2) and needs a new Accepted ADR before implementation; remaining optional hygiene: zh-Hans mirrors for `ADR-0266`–`0270` and for the P30 plan.
3. **Do not re-review closed ground**: the 86 NASM-lenient aliases stay frozen (`insn-form-gap-audit-2026-12.md`, ADR-0123/0204/0206 — AMX 32-bit needs a new ADR); `bt` has no EVEX/NF shapes (ADR-0189); 10 P20 candidates characterised (ADR-0074 §4.2); 4 disassembler boundaries are all `rip-rel` (ADR-0195); 16-bit DOS linking non-goals frozen (ADR-0257).

## Open Items and Known Issues (unclosed items only)

| Item | Current state | Where it went |
| --- | --- | --- |
| 16-bit OMF & archive boundaries | 16/32-bit OMF, `tatum-ar` (`r`/`q`/`s`/`d`/`t`/`x`, OMF/COFF/ELF64), far pointers `LOC=3/11`, `LOC=13` landed; non-goals per ADR-0257: 4 GB segments, group-base `LOC=13`, `LOC=5/6`, LE/LX/PharLap; open: Mach-O archive members (FR-105) | ADR-0257, ADR-0224–0230/0238/0248/0254 |
| Optional listing (`-l`) enhancements | Expansion chains, `%rep` rounds, `nobits` length display landed (ADR-0063/0064/0106) | `syntax-v0.1.md` §9.6 |
| E2/E3 migration (if restarted) | Requires dropping "diagnostics unchanged" premise and updating 6 assertions | `design-insn-tables.md` §5 |
| Merging GPR/mem on EVEX `vmovq` | No length difference (fixed 4-byte EVEX), only W bit differs | ADR-0042 D4 declines |
| Memory safety | Local ASan / UBSan / libFuzzer + custom mutator (`TC-148`/`TC-149`) green. **Gaps**: fuzz+ASan cannot share one tree on local Windows LLVM (replay corpora in ASan tree); no Windows LSan; no input-size ceiling (T-02). The CI sanitizer job (`ADR-0268`) now builds and runs weekly and on demand; its first successful run reported three memory-safety defects — `BUG-070` (`check_nobits_write` reads `a->secs[-1]`), `BUG-071` (`%undefalias` use-after-free in the macro store), `BUG-072` (test-side stack over-read) — all **fixed in `TC-460`** and green under ASan on the remote Ubuntu host | `security-privacy.md` §2; ADR-0055/0105; `.ai/bug-log.md` |
| No hard ceiling on file size / line length | Stress baselines measured, no hard ceiling (adding one is red-zone CLI contract change) | `security-privacy.md` §2.1 |
| `tatum-dbg` terminal coverage | Windows Terminal, legacy conhost, and Linux real-terminal checklists 1–13 verified; `auto` fallback / `DB010` / `CL024` real-terminal branches have no test env (deterministic probe evidence stands) | `operations.md` §3; ADR-0108/0109 |
| Unsupported NASM-dialect items | Recorded per ADR-0074 §4.2: narrow-field `wrt` (`AS256`), 64-bit `[es:…]` (`AS056`), 10 audit candidates | ADR-0074 §4.2 |
| 4 disassembler expressiveness boundaries | All are `rip-rel` (`{evex}` output removes EVEX/VEX shadow ambiguity, ADR-0195) | `design-disassembler.md` §8/§8.1 |
| Disassembler throughput | NFR-08 measured (11.3 / 21.4 / 8.5 / 123.1 MB/s); criteria define measurement, not numeric threshold | `requirements.md` NFR-08; ADR-0066 |
| Test-environment & CI coverage | `.github/workflows/ci.yml` covers `ubuntu-latest`, `windows-latest`, `macos-latest` × `debug`/`release` via Ninja presets + `tools/check_inv08_golden.py` (ADR-0268 / TC-438); `.github/workflows/sanitizers.yml` runs weekly Clang ASan/UBSan + corpus replay. Local macOS 11.7.11 verification done in `TC-449`–`TC-453` (AppleClang 11, Python 3.9.8, CMake 4.5.1 + NASM 3.02 from source); 6 documented SKIPs on that host (`nasm_unimplemented_gen`, `web_demo_smoke`, `link_pe64_e2e`, `link_pe32_e2e`, `elf32_e2e`, `iced_check_8086`); `clang-format` 23.1.4 installed in a temporary venv for the formatting gate. **State (TC-459)**: the matrix had been red since it was introduced; after the UTF-8 stdout, NASM 3.02 and ASCII-directory repairs the last fully observed run (`52141555376`) had `format-check`, both `ubuntu-latest` and both `macos-latest` cells green and only **1** failing Windows case (`win64_coff_struct`, since fixed but not yet re-verified). The final run and its rerun could not start any job: the organisation's Actions spending limit was reached, which is an account-level block, not a tree defect. The sanitizer job's **own** flags (`-fsanitize=address,undefined -fno-sanitize-recover=all`) were verified locally on the remote Ubuntu host: **37/37** in the job's scope and **329/329** overall, with no UBSan runtime error — so the Clang job has no known remaining failure besides the billing block | `operations.md` §1; `ADR-0268`; `SESSION-20261227-06`; `TC-459`; `TC-460`; `TC-461` |

## Key Numbers (2026-12-27, measured by command)

| Metric | Value |
| --- | --- |
| `insns.dat` | 4947 lines; 4243 forms; 1873 mnemonics; 115 capability keys; 101 operand words / 13 encoding kinds |
| CTest | **330** registered (`gen_test_docs.py --check`); Linux/Windows full `ctest` green (2 Windows skips: `elf32_e2e`, `macho64_e2e`); **macOS 11.7.11** Debug/Release full `ctest`: **329/329** reported passed (6 SKIP, 0 failed; `fuzz_short` is `-DTATUM_FUZZ=ON` only) |
| Executables | 5: `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm` |
| Unit tests (selected updated) | 35 binaries; `test_link_macho_dyn` **62**, `test_lang_obj` **805**, `test_link_coff` **61**, `test_ar_lib` **169**, `test_theme` **290**, `test_lang_asm_*` **15205**, `test_lang_disasm` **11193**, `test_exec` **248** (full table in `testing.md`) |
| Python black box | `tatum` **505** cases, `tatum-dbg` 70 cases; lexer diff corpus 107 cases |
| Diagnostic error codes | **607**; coverage **1707/1707 (100%)**, hard gate |
| Controlled docs / ID refs / ADRs | **372** / **7645** / **275** (`check_docs.py`; `docs/zh-Hans/` is translation mirror, not counted); zh-Hans mirror **146** aligned / **219** behind baseline / **0** ahead |
| Requirements / risks | 106 FR + 8 NFR (all traced in `traceability.md`); 10 RISK (7 active, 3 mitigated) |
| Memory safety / stress / disasm | ASan 3000 rounds 0 findings; libFuzzer 20k rounds green; floor 9.7 MB; disasm 11.3 / 21.4 / 8.5 / 123.1 MB/s |
| Parallel test runner | `unit_python`: **505** cases; Windows Debug idle host **14.0 s** serial → **3.7 s** with `--jobs 4` → **2.2 s** with `--jobs 8`; Linux (GCC 15.2) CTest **2.8 s**; default in CTest is 4 shards (`TATUM_UNIT_PYTHON_JOBS`) |
| Compiler warnings | Windows MSVC `/W4`: **0** (Debug + Release); Ubuntu GCC 15.2: **0** (Debug + Release); macOS AppleClang 11: **0** (TC-455 / TC-450) |
| Formatting | `clang-format` **23.1.4**, **152** managed files (`python tools/format.py --check` passes on macOS 11 with a pip-installed clang-format 23.1.4) |

## Build and Test Commands

All platforms use Ninja single-config presets (`CMakePresets.json`: `debug` → `build/debug/bin/`, `release` → `build/release/bin/`):

```sh
python tools/verify.py --docs-only   # T0: 8 doc/index/budget/architecture gates (~2s)
python tools/verify.py --only <re>   # T1: targeted Debug build + CTest regex
python tools/verify.py --fast        # T2: Debug build + fast CTest (~14s)
python tools/verify.py               # T3: full Debug + Release build + CTest (Linux/Windows 329/329; macOS 329/329 with 6 documented SKIPs)
python tools/doctor.py               # environment & tool baseline diagnostics
```

See [`operations.md`](./operations.md) and [`process/dev-test-playbook.md`](./process/dev-test-playbook.md) for manual `cmake --preset` commands, summary logging, and environment troubleshooting.

## Document Map and Maintenance Rules

- **Document map**: [`index.md`](./index.md) §1; **on-demand section map**: [`context-map.md`](./context-map.md).
- Rewrite this file in full after each batch; append history to `development-log.md`; per-round details go to `.ai/sessions/`; measure runtime numbers by command (`AGENTS.md` §6).
- Budgets gated by `tools/check_context_budget.py`: `AGENTS.md` ≤ 16 KB, this file ≤ 24 KB, handoff ≤ 8 KB, task card ≤ 24 KB, boot ≤ 20,000 tokens.
