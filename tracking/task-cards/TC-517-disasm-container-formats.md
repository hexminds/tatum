---
card_id: TC-517
title: "Add Mach-O / ELF / PE container auto-detection to tatum --disasm (slice 1)"
level: L2
status: Done
owner: funnyddq
created: 2027-01-01
confirmed: 2027-01-01
related_adr: [ADR-0304]
related_task: [P30 / cross-repo handoff MATUM-20270101-disasm-container-formats]
related_inv: [INV-01, INV-05, INV-07, INV-08]
---

# TC-517 Add Mach-O / ELF / PE Container Auto-Detection to `tatum --disasm` (slice 1)

## Goal
`tatum --disasm --color=never <macho64|elf64|win64 executable>` decodes the executable code
section at its virtual address in the container's native width (32/64) instead of decoding the
header magic as 16-bit instructions; `tatum --disasm --disasm-flat --disasm-bits 32 <blob>`
continues to decode raw bytes as before.

## Basis
- Specification clause: `docs/charter.md` §2 (disassembler), `docs/requirements.md` FR-89 (disassembly round-trip), INV-07 (CLI contract)
- Design section: `docs/design-disassembler.md` §1 (flat-binary non-goal superseded for container inputs by ADR-0304), §9
- ADR: [ADR-0304](../../docs/adr/0304-disasm-container-format-detection.md) (`Accepted`, v0.2)
- Upstream plan item: `docs/plan/roadmap.md` P30 / `matum` handoff `MATUM-20270101-disasm-container-formats.md`
- Technical selection sync: `docs/technology-selection.md` §7.3 (v0.13)

## Change Level and Rationale
L2: language-visible CLI behaviour and output contract of `--disasm` change for container inputs,
requiring an `Accepted` ADR (ADR-0304). Flat-binary behaviour and existing mutual-exclusion rules
remain unchanged, so no existing Golden changes.

Owner authorization: continuation of this card was instructed by the owner in the 2027-01-01
session ("接手工作，继续") after the card was drafted; implementation proceeded under that
confirmation.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/disasm_container.c` / `src/disasm_container.h` (new): magic probe and executable-section reader for Mach-O, ELF, PE/COFF, returning `(width, [(va, bytes)])`.
   - `src/disasm_cmd.c`: dispatch between flat and container paths; reuse existing `disasm_run_bytes()` core per code section.
   - `src/cli_args.c` / `src/cli_internal.h`: add `--disasm-flat` flag; track whether `--disasm-bits` / `--base` were explicitly supplied; update `--help` text; keep mutual exclusions.
   - `docs/design-disassembler.md` §1, `docs/guide-user-manual.md`: update scope and option table.
   - `tests/test-cases.cmake` + new golden/fixture scripts under `tests/disasm/`: container cases and flat-escape case.
2. **Approach**: reuse section-layout concepts already in `src/obj/` and `src/link/` without duplicating object-writer code; a self-contained C11 reader (INV-05) parses only headers and section tables needed to locate executable sections, then calls the existing instruction decoder once per section with the section's virtual address. Malformed or truncated headers fall back to a clear diagnostic (or flat mode when explicitly requested), never a crash.
3. **Compatibility and impact**: no existing `--disasm` golden, fuzz case, stdout/stderr split, exit code, or diagnostic code changes when no container magic is present or when `--disasm-flat` is used. A flat blob beginning with a container magic requires `--disasm-flat` (documented escape hatch). Symbol labels are explicitly out of scope for slice 1.
4. **Rejected alternatives and why**: shelling out to `otool`/`readelf`/`dumpbin` (violates INV-05/INV-08); ignoring `--disasm-bits` and always auto-detecting (breaks the flat contract and fuzz expectations); adding symbolication in slice 1 (symbol-table formats are a separate scope, ADR-0304 §3).
5. **Verification method**: for each of `macho64`, `elf64`, `win64`, assemble a minimal fixture via `tatum` + `tatum-link`, disassemble the produced executable, and compare decoded instructions and virtual addresses against the source fixture and `otool -tV` / `readelf -d` / `dumpbin /disasm` where available on the host; flat-mode negative case uses a magic-prefixed blob and `--disasm-flat --disasm-bits 32`; full Debug/Release ctest across Windows/Linux/macOS.

## Files Allowed to Change (whitelist)
- `src/disasm_container.c`, `src/disasm_container.h` (new)
- `src/disasm_cmd.c`, `src/disasm_cmd.h`, `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`, `src/CMakeLists.txt`
- `docs/design-disassembler.md` (+ `docs/zh-Hans/` mirror), `docs/operations.md` (+ mirror), `docs/technology-selection.md` (+ mirror), `docs/adr/0304-disasm-container-format-detection.md`, `docs/diagnostics.md` (generated via `tests/gen_diag_codes.py`), `docs/test-cases.md` (generated via `tools/gen_test_docs.py`)
- `tests/CMakeLists.txt`, `tests/test-cases.cmake`, `tests/disasm/*` (new fixtures/golden runners)

Whitelist amendments were recorded during implementation: the execution dispatch lives in
`src/cli_run.c` (not `cli_args.c`), the new entry point is declared in `src/disasm_cmd.h`,
`src/CMakeLists.txt` must list the new source, the `--disasm` CLI reference is in
`docs/operations.md` (the guide has no `--disasm` option table), and CTest registration for the new
script needed one line in `tests/CMakeLists.txt`.

## Explicitly Forbidden
- No changes to instruction tables (`tools/insns.dat`, generated `src/lang_*tables.h`) or encoder core.
- No runtime or build-time third-party dependencies (INV-05).
- No symbol-table / function-label output in this slice (separate ADR/card).
- No edits to generated `docs/test-cases.md` or `docs/diagnostics.md` by hand; regenerate.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/disasm/container_formats.py` registered as CTest `container_formats_e2e` (3 container formats × object + linked executable, flat overrides, CLI contract, flat escape, malformed fallback, plain flat default) + `tests/test-cases.cmake` description.
- Red-phase command and expected failure: `python tools/build.py -c debug --test -R "^container_formats_e2e$"` fails before the fix (`disasm macho64 did not decode the .text section`); recorded below.
- Failure paths: truncated header, unknown magic, non-executable section only, explicit `--disasm-flat` overriding magic, `--disasm-flat` without `--disasm` (`CL006`), existing `--disasm` mutual exclusions.

## Acceptance
- [x] Red phase: tests written first and seen failing — initial run of `tests/disasm/container_formats.py` failed on `macho64` (`did not decode the .text section`, Mach-O segment offsets read `nsects` from the wrong field); the malformed-header fuzz probe also exposed the PE raw-size over-read and out-of-bounds ELF header reads fixed below.
- [x] Green phase: `python tools/build.py -c debug --test --no-build -R "container_formats|disasm"` → 11/11 passed; full Debug and Release CTest → 346 tests, 344 passed, 2 skipped (`macho64_e2e`, `elf32_e2e` host environment skips), 0 failed.
- [x] Full verification run per `AGENTS.md` §2.2 ("CLI 选项/诊断/退出码" row): help text + `CL006` contract tests in `container_formats_e2e`, existing `unit_disasm`/golden disasm suites green, full Debug/Release CTest green, `python tools/verify.py --gates-only` green.
- [x] Generated artifacts regenerated and passing their check scripts (`docs/test-cases.md` via `tools/gen_test_docs.py` → 347 cases; `docs/diagnostics.md` via `tests/gen_diag_codes.py` → 625 codes / 1897/1897 call sites; `diag_codes_check` passes).
- [x] Controlled documents bumped once (`docs/operations.md` 0.72, `docs/design-disassembler.md` 0.32, `docs/technology-selection.md` 0.13, `ADR-0304` 0.2; zh-Hans mirrors synced).
- [x] ADR approval synced to `docs/technology-selection.md` §7.3 in the same batch; close-out backfilled actual diagnostics and regression paths.
- [ ] Commit message contains a type prefix and a number anchor (changes left uncommitted pending owner authorization per `AGENTS.md` §9; proposed: `feat(cli): TC-517 ADR-0304 auto-detect Mach-O/ELF/PE containers in --disasm`)
- [x] No new compiler warnings (Debug and Release builds clean under `/W4`).

## Documents to Sync
- [x] `docs/design-disassembler.md` §1/§9 (+ zh-Hans mirror)
- [x] `docs/operations.md` `--disasm` reference (+ zh-Hans mirror)
- [x] `docs/technology-selection.md` §7.3
- [x] `docs/high-level-design.md` `cli_run`/module entry (+ zh-Hans mirror; `check_arch_docs` requires the new source file to be named)
- [x] `docs/adr/README.md` (already registered `Accepted` in ADR commit `c28e6e01`)
- [ ] `docs/development-status.md` (milestone snapshot — unchanged, consistent with recent single-card practice)
- [ ] `tracking/development-log.md` (chronicle entry — deferred to the next milestone closeout; per-card record lives here and in `.ai/sessions/`)

## Actual Changes / Deviations (fill in when done)
- **New module** `src/disasm_container.c` / `.h` (C11 stdlib only): Mach-O 32/64 LE/BE (`LC_SEGMENT_64`/`LC_SEGMENT`, code sections = `S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS` or `__TEXT,__text`, zerofill skipped), ELF 32/64 LE/BE (`SHF_EXECINSTR`, `SHT_NOBITS` skipped), PE/COFF (executable `IMAGE_SCN_CNT_CODE`/`IMAGE_SCN_MEM_EXECUTE` sections, `VirtualSize` clamp against `SizeOfRawData`, PE32/PE32+ `ImageBase`). All multi-byte reads are bounds-checked; any malformed/truncated header resets to `NONE` and falls back to flat decoding.
- **`src/disasm_cmd.c` / `.h`**: new `disasm_run_auto_limited()` entry; existing `disasm_run_file_limited()` stays flat-only by delegating with `flat_mode=1`. Shared `disasm_decode_chunks()` decodes one or more contiguous chunks at per-chunk width/base while keeping `DS001`–`DS005` aggregation and file-offset diagnostic coordinates. Flat path uses a stack `DisasmChunk`.
- **`src/cli_args.c` / `src/cli_internal.h` / `src/cli_run.c`**: `--disasm-flat` option (requires `--disasm`, else `CL006` exit 2), explicit-supply tracking for `--disasm-bits` / `--base` (explicit value selects flat mode), help text updated; dispatch picks container mode only when none of the three is supplied.
- **`src/CMakeLists.txt`**: `disasm_container.c` added to the `tatum` executable.
- **Deviations from the drafted design**:
  1. Container detection is restricted to x86/x64 machines (Mach-O `cputype` x86_64/i386, ELF `e_machine` EM_X86_64/EM_386, COFF/PE machine AMD64/I386); non-x86 containers fall back to flat decoding instead of being decoded as x86.
  2. Mach-O selects code sections by instruction attributes / `__TEXT,__text` instead of the segment `initprot` execute bit, so `__TEXT` data sections (`__cstring`, `__unwind_info`) are excluded; corrected `segment_command_64` offsets (`initprot` +60, `nsects` +64; 32-bit +44/+48 — the draft read `nsects` from the wrong field, which made Mach-O silently fall back to flat).
  3. PE section length is clamped by `VirtualSize` (PE pads `SizeOfRawData` to `FileAlignment`; a 7-byte `.text` otherwise decoded 512 bytes of zero padding); COFF objects have `VirtualSize == 0` and use raw size.
  4. ELF header size (52/64) is validated before reading header fields; PE optional header must be ≥ 32 bytes before reading `ImageBase`; PE32/PE32+ magic must match the machine class.
  5. New container-chunk allocation adds one `diag_error_c("IO001", …)` call site; `docs/diagnostics.md` regenerated.
  6. CLI contract checks live in `tests/disasm/container_formats.py` instead of `tests/unit_tests_disasm.py` (whitelist), and `check_container()` verifies both object and `tatum-link`-linked executable output (non-zero virtual addresses), plus `--disasm-bits 32` and `--base 0x100` flat overrides and the plain-flat default.
  7. Docs sync targeted `docs/operations.md` (where `--disasm` is actually documented), `docs/design-disassembler.md` §1/§9, and `docs/high-level-design.md` (`check_arch_docs` requires new source files to be named) instead of `docs/guide-user-manual.md` (no `--disasm` option table there); controlled docs bumped once (operations 0.72, design-disassembler 0.32, technology-selection 0.13, high-level-design 0.82, ADR-0304 0.2).
- **Verification details**: malformed-header fuzz probe (400 random truncated/mutated Mach-O/ELF/PE/COFF inputs) — no crash, exit codes within {0,1,2}; `tatum --disasm build/debug/bin/tatum.exe` (real MSVC PE, 2.4 MB) decodes `.text` at `0x140001000`; 32-bit `elf32`/`macho32`/`win32` objects decode at 32-bit width; Debug and Release full CTest 346/346 (2 environment skips); `python tools/format.py` clean.

## Status Note
Done 2027-01-01. Implementation, docs, generated artifacts and tests are complete and verified in
Debug and Release.
