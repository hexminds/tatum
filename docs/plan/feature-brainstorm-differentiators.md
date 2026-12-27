---
title: "Feature Brainstorm: Differentiating Capabilities for the Tatum Toolchain"
doc_id: PLAN-BRAINSTORM-FEATURES
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-27
category: plan
source_of_truth: false
---

# Feature Brainstorm: Differentiating Capabilities for the Tatum Toolchain

> **Status**: Exploratory discussion memo (`Draft`, non-binding). No implementation, ADR, or charter change is authorized by this document. Its purpose is to capture candidate differentiating features for future prioritization and design review.

---

## 1. Context

`tatum` already combines four assets that are rarely unified in a single assembler toolchain:

1. A pure data-table-driven x86/x86-64 instruction database (4,243 forms, 1,873 mnemonics, 115 ISA feature keys, 8086 through APX/AVX10/AMX).
2. Four frontends in one codebase (native `tatum`, `nasm`, `masm`, `asm86`).
3. A hygienic `#`-directive macro and compile-time evaluation layer.
4. A self-contained binary toolchain (`tatum`, `tatum-link`, `tatum-ar`, `tatum-nm`, `tatum-dbg`) with zero third-party runtime dependencies (`INV-05`) and deterministic cross-platform byte output (`INV-08`).

Beyond closing parity gaps with NASM/MASM (tracked in [`p30-toolchain-maturity-plan.md`](./p30-toolchain-maturity-plan.md)), the candidates below explore distinctive features that leverage these four assets.

---

## 2. Candidate Features

### 2.1 Symbol Server & ABI Symbol Packages (`tatum-sym`)

- **Standard debug symbol fetching**:
  - Support Microsoft Symbol Server (SymSrv) and Linux `debuginfod` protocols to fetch PDB/DWARF/symbol artifacts on demand by PE `GUID + Age`, ELF `Build-ID`, or Mach-O `UUID`.
  - Feed resolved symbols into `tatum-dbg`, `tatum-nm`, and disassembly workflows via a shared local cache directory.
- **Differentiator — lightweight `.tsym` ABI interface packages**:
  - Writing assembly against OS APIs (Win32, libc, syscalls) currently requires tedious manual `extern` declarations, calling-convention annotations, ordinals, and structure offsets.
  - Extend the symbol server model to host compact `.tsym` interface packages describing exported symbols, calling conventions, parameter arity, library/DLL names, ordinals, and standard struct layouts.
  - Usage sketch: `#import "win32/kernel32"` or `tatum-link --sym-server=https://...`.
- **Reproducibility guard**:
  - Pair remote lookups with a local cache and a hash-pinned lockfile (e.g., `tatum-sym.lock`) plus an `--offline` mode so builds remain deterministic (`INV-08`).

### 2.2 Turning the 4,243-Form Instruction Table into Developer Tools

- **Instruction & encoding anatomy (`tatum explain`)**:
  - Given an assembly instruction (e.g., `vfmadd231ps zmm0 {k1}{z}, zmm1, [rax + rcx*4 + 64]{1to16}`) or raw hex bytes, emit a structured breakdown: legacy prefixes, REX/REX2/VEX/EVEX bitfields, opcode map, ModRM/SIB/disp/imm fields, required CPUID/ISA gates, shorter equivalent encodings, and legality diagnostics.
- **Minimum-CPU profile & ISA static audit (`tatum audit` / `--report-isa`)**:
  - Scan `.asm`, `.obj`, or linked binaries and report the minimum required CPU feature set plus outlier instructions (e.g., "99.8% SSE2, but line 412 uses AVX2 `vpbroadcastd`"), preventing unexpected `#UD` faults on older targets.
- **Assembly linter (`tatum --lint`)**:
  - Flag common size, performance, and correctness hazards statically: e.g., `mov rax, 0` vs `xor eax, eax`, missing `vzeroupper` around AVX/SSE transitions, unaligned hot loop headers, and unintentional 32-bit zero-extension or truncation pitfalls.

### 2.3 "Safe-ish Assembly" via the Hygienic `#` Layer

- **Static ABI & stack-frame guard (`#abi(win64)` / `#abi(sysv64)`)**:
  - Annotate procedures with an ABI contract so the assembler statically checks the top causes of hand-written x64 crashes:
    - Clobbered callee-saved registers (`rbx`, `rbp`, `r12`–`r15`, Win64 `xmm6`–`xmm15`) without matching save/restore.
    - Misaligned `rsp` (non-16-byte alignment) at `call` sites.
    - Missing 32-byte shadow space on Win64 calls.
- **Deterministic compile-time table generation**:
  - Expand the `#` compile-time layer for self-contained lookup tables (CRC, fixed-point trig, FSM jump tables) without external code-generation scripts.

### 2.4 Multi-Dialect Productivity Tools

- **Cross-dialect source translator (`tatum translate --from <src> --to <dst>`)**:
  - Reuse `tatum`'s multi-dialect frontends to translate assembly source across `masm`, `nasm`, `asm86`, and native `tatum` while preserving comments and macro structure where possible.
- **Opinionated assembly formatter (`tatum fmt`)**:
  - Standardize label indentation, mnemonic casing, operand spacing, and comment-column alignment across projects.

### 2.5 Systems, Firmware & Reverse-Engineering Power Tools

- **Interactive terminal sandbox (`tatum repl`)**:
  - Type an instruction and immediately see encoded hex bytes, byte length, encoding anatomy, and round-trip disassembly — or paste hex bytes for instant annotated disassembly.
- **Binary patching engine (`tatum patch`)**:
  - Apply `@offset`-anchored assembly patch scripts to existing ROM, BIOS, ELF, or PE binaries with automatic slot-overflow checks, `nop` padding, and optional code-cave trampoline generation.
- **Binary memory-layout visualizer (`tatum map`)**:
  - Emit a human-readable text tree or self-contained HTML map from `tatum-link` showing VMA/LMA ranges, per-section and per-symbol size breakdowns, and unreferenced/dead sections.

### 2.6 Modern IDE & AI-Native Developer Experience

- **Native Language Server (`tatum lsp`)**:
  - Reuse `tatum`'s real frontends and instruction tables to provide go-to-definition, find-references, live diagnostics, hover encoding/ISA metadata, and live `#macro` expansion previews in VS Code / Neovim.
- **Macro expansion debugger (`--trace-macro`)**:
  - Emit a step-by-step expansion trace showing how nested macros expand into final assembly lines.
- **Structured machine-readable output (`--json`)**:
  - Provide stable JSON output for diagnostics, symbol tables, `explain`, and `audit` to simplify integration with compilers (such as `matum`) and AI tooling.

### 2.7 Web-Based CPU Simulator & Interactive Playground (`tatum-playground` / WASM)

- **Zero-backend browser execution via WebAssembly**:
  - Because `tatum`'s core libraries (`tatum_util`, `tatum_asm`, and the existing `tatum-dbg` offline execution engine) are pure C11 with zero third-party runtime dependencies (`INV-05`), the assembler, disassembler, and execution engine can be compiled directly to a compact `.wasm` module running 100% locally in the browser with no server backend.
- **Specific real-CPU profile simulation**:
  - Let users select concrete historical or modern CPU targets (e.g., Intel 8086, 286, 386, 486, Pentium, Core 2, AVX2/AVX-512/APX profiles):
    - **Dual-stage ISA gating**: reuse `tatum`'s 115 ISA feature keys at assembly time and enforce the same CPU profile at execution time (raising `#UD` on unsupported opcodes and returning accurate `CPUID` vendor/feature bits).
    - **Authentic addressing & CPU modes**: 16-bit real mode (`CS:IP` / `DS:SI` / `SS:SP` 20-bit segmented addressing, 1 MiB wraparound, toggleable A20 gate), 32-bit flat protected mode, and 64-bit long mode.
- **Interactive Web debugging & visualization**:
  - Single-step execution, breakpoints, conditional breakpoints, and memory write watchpoints (building on the existing `tatum-dbg` execution-engine contract).
  - **Time-travel debugging (step back / timeline scrubber)**: record lightweight per-step register snapshots and dirty memory-byte diffs so users can step backward or scrub execution history.
  - **Live state-change highlighting**: highlight modified registers, individual `EFLAGS`/`RFLAGS` bits (`CF`/`ZF`/`SF`/`OF`/`PF`/`AF`), memory cells, and stack-frame (`RSP`/`RBP`) movement on every step.
  - **3-way linked view & shareable URLs**: synchronize source line ↔ memory machine-code bytes ↔ instruction encoding anatomy, and serialize source + CPU profile + dialect + breakpoints into shareable playground links.
- **Optional plug-in virtual peripherals (education & retro computing)**:
  - Virtual 80×25 VGA text buffer (`0xB8000`), 320×200 framebuffer (`0xA0000`), port I/O monitor (`in`/`out`), and minimal `INT 10h` / Linux `syscall` terminal console — pairing naturally with `tatum`'s `asm86` (IBM PC 5150 BIOS) support.
- **Repository boundary**:
  - Detailed Web architecture, frontend governance, and UI i18n specifications belong in the standalone downstream repository; `tatum` only owns the headless pure-C11 embedding API for its assembler, disassembler, and execution engine.

---

## 3. Architectural Boundary & Governance Fit

To preserve `tatum`'s core invariants (`INV-05`: pure C11 stdlib, zero third-party runtime dependencies; `INV-08`: deterministic cross-platform bytes), candidate features divide cleanly into two buckets:

| Bucket | Candidates | Architectural Fit | Governance Tier (when promoted) |
| --- | --- | --- | --- |
| **Core offline (pure C11, zero deps)** | `explain`, `audit`, `lint`, `#abi` guard, `translate`, `fmt`, `repl`, `map`, `--trace-macro`, `--json` | Fits directly inside existing libraries (`tatum_util` / `tatum_asm` / `tatum_preproc`) without external dependencies or network I/O | L2 (new ADR per feature) |
| **Core offline (scope-sensitive)** | `patch`, object-aware symbolic disassembly | Pure C11 feasible, but touches [`charter.md`](../charter.md) §3 boundaries (general-purpose binary tooling / symbolic disassembly) | L3 (ADR + owner charter review) |
| **Decoupled network / protocol companion** | `tatum-sym` (symbol server), `tatum-lsp` | Keep core assembler strictly offline and dependency-free; implement as optional standalone binaries or define a pure local-cache / pluggable-fetcher contract | L2 or L3 (depending on TLS/HTTP dependency policy under `INV-05`) |
| **Decoupled Web / WASM companion** | `tatum-playground` (Web CPU simulator & interactive debugger) | Keep core C11 execution engine headless and dependency-free inside `tatum`; package the browser UI + Emscripten/WASM glue as a separate companion directory or repository so [`charter.md`](../charter.md) §3 (no GUI/IDE in core) stays intact | L2 (core execution-engine API expansion) + separate companion UI (no L3 charter break if kept decoupled) |

---

## 4. Open Questions for Next Discussion

1. **Top 1–2 flagship differentiators**: Which direction delivers the highest value first — symbol server (`tatum-sym`), ISA tools (`explain` / `audit` / `repl`), safe assembly (`#abi` guard), or IDE/tooling (`fmt` / `translate` / `lsp`)?
2. **Networking boundary for `tatum-sym`**: Should `tatum-sym` shell out to an external fetcher (`curl`/OS HTTP API) or live as a separate companion tool/package so core `tatum` keeps `INV-05` untouched?
3. **Timing relative to `PLAN-P30`**: Should any lightweight pure-C11 feature (such as `tatum explain` or `tatum audit`) be slotted alongside [`PLAN-P30`](./p30-toolchain-maturity-plan.md), or deferred until after P30 closes?
4. **Web CPU simulator scope & hosting**: Should `tatum-playground` start by exposing the existing `tatum-dbg` execution engine via WASM (16/32/64-bit integer + flags + memory + breakpoints + time-travel), and should its Web UI live in a separate companion repo or a decoupled `web/` directory?
