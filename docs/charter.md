---
title: Project Charter
doc_id: CHARTER
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
category: overview
source_of_truth: true
---

# Project Charter

> This file is the **single source of truth for scope and invariants**. Division of
> labour with [`AGENTS.md`](../AGENTS.md): the charter says "what to do, what not to do,
> and what must never break"; [`AGENTS.md`](../AGENTS.md) says "how to do it concretely
> and how to verify it". If the two conflict, the charter wins and the conflict is
> recorded as a deviation in the handoff record.

## 1. Vision

To build an x86 assembly language that is **clear in syntax, explainable in behavior
and easy to extend**, together with an assembler that reliably produces object files on
Windows / Linux / macOS. We do not seek syntax compatibility with existing assemblers;
we seek that the same source produces the same bytes on every platform.

## 2. What we do

| Capability | Current status | Authoritative doc |
| --- | --- | --- |
| Preprocessing language: macros, conditionals, includes, context stack | Implemented | [`keywords.md`](keywords.md), [`macro-system.md`](macro-system.md) |
| Lexing and DFA documentation | Implemented | [`syntax-v0.1.md`](syntax-v0.1.md) §2.5 |
| Instruction-table-driven encoding (incl. AVX-512, APX and historical instruction families; scale measured from `tools/insns.dat`, see [`development-status.md`](development-status.md)) | Implemented | [`design-insn-tables.md`](design-insn-tables.md), [`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| AVX-512F body, masks, tuple types | Implemented | [`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| Object-file output: ELF64/ELF32, COFF (win64/win32), Mach-O 64/32, 16/32-bit OMF | Implemented | [`design-object-files.md`](design-object-files.md) |
| Linking: PE32+/PE32, ELF64/ELF32 (static and glibc dynamic), Mach-O 64/32 (static and libSystem dynamic) | Implemented | [`design-linker.md`](design-linker.md), [ADR-0219](adr/0219-linker-introduction.md) |
| Linking: 16-bit OMF → MZ/`.COM`, 32-bit OMF → PE32, Microsoft Library on-demand pulls | Implemented | [`design-linker.md`](design-linker.md), [ADR-0223](adr/0223-omf-dos-linking.md)–[ADR-0225](adr/0225-omf32-linking.md) |
| Archiver `tatum-ar`: create/merge, delete, list members, extract | Implemented | [`design-linker.md`](design-linker.md) §18, [ADR-0226](adr/0226-ar-archive-writer.md), [ADR-0227](adr/0227-ar-incremental.md) |
| Disassembly: `--disasm` and `tatum-dbg`'s `U`, sharing `insns.dat` with the assembler | Implemented | [`design-disassembler.md`](design-disassembler.md), [ADR-0053](adr/0053-disassembler-shared-tables.md) |
| Offline finite-subset interpretation and interactive front end `tatum-dbg` | Implemented | [`design-execution-engine.md`](design-execution-engine.md), [ADR-0052](adr/0052-interactive-assembler-frontend.md) |
| Unified configuration system and `--show-config` | Implemented | [`keywords.md`](keywords.md) §7 |

## 3. What we do not do (Non-goals)

The following directions are **explicitly out of scope**; changing them requires L3
authorization plus an `Accepted` ADR:

1. **No NASM syntax compatibility layer.** Its design may inform ours, but its behavior
   is not our standard.
2. **No loader.** Linking is provided by `tatum-link` as authorized by
   [ADR-0219](adr/0219-linker-introduction.md), scoped by that ADR; other linking needs
   may still go to the system linker.
3. **No standalone general-purpose disassembler product.** Disassembly is limited to
   reverse use of the tables shared with the assembler, `--disasm` output and the
   `tatum-dbg` `U` dump, scoped by [ADR-0053](adr/0053-disassembler-shared-tables.md) /
   [ADR-0058](adr/0058-disassembler-dbg-diagnostics.md); encoding reversibility is not an
   independent product goal.
4. **No JIT / host native code generation.** The assembler remains an offline tool;
   offline finite-subset interpretation is authorized separately by ADR-0112, scoped in
   [`design-execution-engine.md`](design-execution-engine.md).
5. **No IDE / graphical interface.** The demo under `docs/web/` is for doc
   visualization only, not a product.
6. **No third-party runtime dependencies.** See INV-05.
7. **No partial historical/vendor instruction families.** MPX (`bnd*`), RTM/HLE
   (`xbegin` family), Cyrix EMMI/SMM, VIA PadLock, 287/LOADALL, AMD LWP, and Intel
   FRED/UINTR/MSRLIST/TSXLDTRK/HRESET/PCONFIG/PBNDKB/WRMSRNS, TXT `getsec`, SMM `rsm`,
   the removed `pcommit` and undocumented `udb/udw` are not encoded; assembling them
   reports `AS121` as unknown mnemonics. Scope and rationale are in
   [ADR-0202](adr/0202-system-vendor-scope.md).

## 4. Principles

1. Correctness takes priority over implementation convenience.
2. Simplicity takes priority over unnecessary abstraction.
3. Explicit behavior takes priority over implicit behavior.
4. Consistency across features: the same concept behaves the same under different mnemonics.
5. Cross-platform implementations take priority; platform differences must be explicitly
   isolated (see [`high-level-design.md`](high-level-design.md) §7).
6. Nothing may be claimed complete without verification.

Principles 1–3 have corresponding clauses in the prohibitions of
[`AGENTS.md`](../AGENTS.md) §8; the charter restates them here because they constrain
**trade-offs** (whether to sacrifice correctness for compatibility), not just coding
style.

## 5. Invariants

Invariants are properties that **no change may break**. Violating one is treated as an
L3 change and requires an ADR explaining why an exception is worthwhile.

| ID | Invariant | Guaranteed by |
| --- | --- | --- |
| INV-01 | Specification, implementation and tests describe the same behavior consistently | [`syntax-v0.1.md`](syntax-v0.1.md) §9 coverage table + CTest + `check_doc_cpu_names` |
| INV-02 | Generated artifacts are never hand-edited, only regenerated | [`index.md`](index.md) §1.4 + each `--check` script |
| INV-03 | Instruction behavior is data-table driven, not hardcoded in C | [`design-insn-tables.md`](design-insn-tables.md) three-layer boundary + ADR-0001 |
| INV-04 | Formal matching selects the first match in row order; row order is semantics | ADR-0002 + Golden cases |
| INV-05 | Builds depend only on the C11 standard library and CMake; tool scripts only on the Python 3 standard library | Dependency-list review ([`technology-selection.md`](technology-selection.md)) |
| INV-06 | Every diagnostic must carry a source location (file, line, column) | [`testing.md`](testing.md) diagnostic contract + Golden |
| INV-07 | CLI option names, stdout/stderr split and exit codes are a public contract | [`keywords.md`](keywords.md) + CLI Golden |
| INV-08 | The same source produces identical bytes on Windows / Linux / macOS | Cross-platform tests + [`high-level-design.md`](high-level-design.md) §7 |

## 6. Success metrics

| Metric | Current baseline | How judged |
| --- | --- | --- |
| Debug / Release ctest | 215 / 215 | `ctest --test-dir build -C <cfg>` |
| `test_lang_asm` check items | 3726 | stdout of that test |
| Build warnings | 0 | `grep -ci warning` on the build log |
| Generated-artifact idempotence | zero diff after regeneration | `git status --short` |
| Instruction coverage | 853 mnemonics / 1462 forms | `tools/insns.dat` count |

Numbers are maintained only in [`development-status.md`](development-status.md); this
table records baselines and is not updated to chase them.

## 7. Security and privacy boundary

The assembler handles **untrusted input** (any `.asm` file may contain overlong lines,
deeply nested macros, circular includes or malformed bytes), but **does not execute** the
code it assembles, does not access the network and has no accounts.

Three boundaries:

1. **No out-of-bounds:** malformed input must not cause out-of-bounds reads/writes or
   undefined behavior.
2. **No runaway:** macro depth, include depth and `%rep` iterations have explicit limits;
   exceeding them exits with a diagnostic.
3. **No privilege escalation:** read/write only files the runner specified; never
   silently overwrite or write outside the user's directory.

Honest conclusion on the current security posture: **there is no systematic memory-safety
verification** (no sanitizer build, no fuzz targets, no stress baseline) — a known gap.

The full threat model (T-01–T-10), resource-limit table, filesystem boundary, diagnostic
injection risk and security-test checklist are in [`security-privacy.md`](./security-privacy.md);
this file keeps only the three boundaries and does not repeat the detail.

## 8. Relationship to other documents

- Scope changes → edit this file §2/§3 and adjust task groups in [`plan/roadmap.md`](plan/roadmap.md).
- Invariant changes → an `Accepted` ADR is required first, then edit this table.
- Concrete rules and verification commands → [`AGENTS.md`](../AGENTS.md).
- Terminology → [`glossary.md`](glossary.md); selection rationale →
  [`technology-selection.md`](technology-selection.md) and `adr/`.
