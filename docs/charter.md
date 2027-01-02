---
title: Project Charter
doc_id: CHARTER
version: 1.13
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: overview
source_of_truth: true
---

# Project Charter

> This file is the **single source of truth for scope and invariants**. Division of labour with [`AGENTS.md`](../AGENTS.md): the charter says "what to do, what not to do, and what must never break"; [`AGENTS.md`](../AGENTS.md) says "how to do it concretely and how to verify it". If the two conflict, the charter wins.

## Background: the terms this charter uses

This charter is a **scope contract**, not a narrative, so a few terms carry most of its weight. Each is an established software-engineering idea, reused here with a project-specific meaning; the canonical one-line definitions are in [`glossary.md`](glossary.md), and this section gives the background only. The deeper treatment of the underlying theory — in particular *Design by Contract* — is in *Appendix A* below.

- **Scope** comes from project management. In the PMI *PMBOK Guide*, a *scope statement* fixes what a project will and will not deliver *before* work starts, precisely so that "scope creep" can be recognised later. A scope statement has two halves: the positive list (deliverables) and the negative list (exclusions). Here "scope" is the union of §2 (what we do) and §3 (what we deliberately do not).
- **Non-goal** is the explicit negative half of scope: a direction we have chosen not to pursue, written down so it cannot be re-litigated later. Naming non-goals is a common engineering convention — the Rust RFC process, for example, asks authors to state what a proposal *does not* do, as a guard against scope creep. §3 makes each non-goal an L3 decision, so they cannot be dropped quietly.
- **Invariant** comes from *Design by Contract* (Bertrand Meyer, Eiffel): a condition that must hold at all times — e.g. a class invariant "size is never negative". Here each `INV-xx` in §5 is a property that no change may break. The full idea, including its three obligations and an Eiffel example, is in *Appendix A*.
- **Single source of truth** comes from data governance: one authoritative place for a class of facts, everything else only references it. The classic instance is master-data management, where a customer's address lives in exactly one system and every other system refers to it instead of copying it. Here the charter is that place for scope and invariants, and [`AGENTS.md`](../AGENTS.md) for "how".
- **Charter** echoes a *project charter*: the short authorising document that gives a project its mandate — why it exists, what it may do, what it may not. Open-source foundations use the same device (e.g. CNCF project charters) to fix a project's scope and governance in writing. This file plays that role for the toolchain.

Reading path: §2 (what we do), §3 (what we do not), §5 (what must never break) — the three together are the project's contract.

## 1. Vision

To build an x86 assembler toolchain — a language that is **clear in syntax, explainable in behavior and easy to extend**, together with an assembler, disassembler, linker, archiver and symbol inspector that reliably produce byte-identical objects and executables on Windows / Linux / macOS. The toolchain selects a dialect with `--syntax` (`tatum` by default, `nasm`, `masm`, `asm86`), each bound to its macro/expansion stage (ADR-0260); beside the native `tatum` dialect it offers a NASM- and a MASM-aligned dialect. We do not seek a compatibility layer with existing assemblers; we seek that the same source produces the same bytes on every platform, judged byte-for-byte where a dialect is offered. Hosted target scope: Windows / Linux / macOS **x86_64** is delivered; macOS **arm64** (Apple Silicon) is included as an in-scope target pending sliced implementation, with CI running x86_64 Mach-O under Rosetta 2 during the transition ([ADR-0303](adr/0303-macos-arm64-hosted-target-scope.md)).

## 2. What we do

| Capability | Current status | Authoritative doc |
| --- | --- | --- |
| Dialects and modes: `--syntax tatum\|nasm\|asm86\|masm`, each bound to its macro/expansion stage (`-E` expansion text, `--no-preprocess` pre-expanded input); no separate frontend selector | Implemented | [`high-level-design.md`](high-level-design.md), [`language-specification.md`](language-specification.md), [`keywords.md`](keywords.md) |
| Preprocessing language: macros, conditionals, includes, context stack | Implemented | [`keywords.md`](keywords.md), [`macro-system.md`](macro-system.md) |
| Lexing and DFA documentation | Implemented | [`syntax-v0.1.md`](syntax-v0.1.md) §2.5 |
| Instruction-table-driven encoding (incl. AVX-512, APX and historical instruction families; scale measured from `tools/insns.dat`, see [`development-status.md`](development-status.md)) | Implemented | [`design-insn-tables.md`](design-insn-tables.md), [`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| AVX-512F body, masks, tuple types | Implemented | [`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| Assembly-time and runtime introspection: three-tier evaluation primitives and opt-in runtime metadata sections | Implemented | [ADR-0250](adr/0250-assembly-time-introspection.md), [ADR-0251](adr/0251-runtime-introspection-metadata.md) |
| Object-file output: raw binary, ELF64/ELF32, COFF (win64/win32), Mach-O 64/32, 16/32-bit OMF | Implemented | [`design-object-files.md`](design-object-files.md) |
| Linking: PE32+/PE32, ELF64/ELF32 (static and glibc dynamic), Mach-O 64/32 (static and libSystem dynamic) | Implemented | [`design-linker.md`](design-linker.md), [ADR-0219](adr/0219-linker-introduction.md) |
| Linking: 16-bit OMF → MZ/`.COM`, 32-bit OMF → PE32, Microsoft Library on-demand pulls | Implemented | [`design-linker.md`](design-linker.md), [ADR-0223](adr/0223-omf-dos-linking.md)–[ADR-0225](adr/0225-omf32-linking.md) |
| Linking: synthesized boundary symbols, flat binary output, ELF64 `.symtab`/DWARF passthrough | Implemented | [`design-linker.md`](design-linker.md), [ADR-0245](adr/0245-linker-synthesized-boundary-symbols.md)–[ADR-0247](adr/0247-elf64-symtab-dwarf-passthrough.md) |
| Archiver `tatum-ar`: create/merge, delete, list members, extract; OMF and ELF64 `.a` archives | Implemented | [`design-linker.md`](design-linker.md) §18, [ADR-0226](adr/0226-ar-archive-writer.md), [ADR-0227](adr/0227-ar-incremental.md), [ADR-0248](adr/0248-elf64-static-archives.md) |
| Disassembly: `--disasm` and `tatum-dbg`'s `U`, sharing `insns.dat` with the assembler | Implemented | [`design-disassembler.md`](design-disassembler.md), [ADR-0053](adr/0053-disassembler-shared-tables.md) |
| Offline finite-subset interpretation and interactive front end `tatum-dbg` | Implemented | [`design-execution-engine.md`](design-execution-engine.md), [ADR-0052](adr/0052-interactive-assembler-frontend.md) |
| Deterministic clean-room system-mode x86-64 emulation (M0–M5: protected mode, paging, long-mode system state, isolated `src/emu/` PC device bus; M6 FP/vector deferred) | Authorized (M0 accepted, M1 drafted) | [`design-execution-engine.md`](design-execution-engine.md), [ADR-0324](adr/0324-system-mode-x86-emulation-and-emu-bus.md) |
| Unified configuration system and `--show-config` | Implemented | [`keywords.md`](keywords.md) §7 |
| Symbol inspection: standalone `tatum-nm` reads symbol tables from ELF64/ELF32 objects, ELF archives, and standalone COFF objects | Implemented | [ADR-0262](adr/0262-tatum-nm-symbol-inspector.md), [ADR-0263](adr/0263-tatum-nm-elf-archives.md), [ADR-0265](adr/0265-tatum-nm-coff-objects.md) |
| Object inspection: standalone `tatum-objdump` prints file/segment headers, section headers, static and dynamic symbol tables, relocations, section hex dumps and shared-table disassembly for ELF32/ELF64, PE/COFF objects and images, Mach-O 32/64, OMF, flat binaries and archives | Planned — `ADR-0314` M1 (`TC-537`) | [`design-object-files.md`](design-object-files.md), [`design-disassembler.md`](design-disassembler.md), [ADR-0314](adr/0314-object-tools-objdump-objcopy.md) |
| Object rewriting: standalone `tatum-objcopy` rewrites objects through the lossless `Tobj` model — format conversion (incl. flat binary), section select/remove/rename/re-flag/align/payload edits, stripping, symbol-class edits, entry/address/padding edits, byte-identical same-format round trips | Planned — `ADR-0314` M2–M5 | [`design-object-files.md`](design-object-files.md), [ADR-0314](adr/0314-object-tools-objdump-objcopy.md) |

## 3. What we do not do (Non-goals)

The following directions are **explicitly out of scope**; changing them requires L3 authorization plus an `Accepted` ADR:

1. **No compatibility layer with existing assemblers.** NASM- and MASM-aligned dialects are offered (`--syntax nasm|masm`), but never a bug-for-bug compatibility layer; another assembler's behavior is not our standard.
2. **No loader.** Linking is fully in-house via `tatum-link`, authorized by [ADR-0219](adr/0219-linker-introduction.md); loading and running executables is the host OS's job, not the toolchain's.
3. **No general-purpose binary toolkit beyond the toolchain's own needs.** Disassembly exists only to restore text that reassembles byte-for-byte (`--disasm`, `tatum-objdump -d`, `tatum-dbg` `U`), sharing `insns.dat` with the assembler; object inspection and rewriting exist to inspect and adjust `tatum`/`tatum-link` outputs and the standard objects they consume (`tatum-objdump`, `tatum-objcopy`). Explicitly out of scope: demangling, control-flow or graph analysis, source interleaving, semantic rewriting of debug information, fat/universal Mach-O handling, archive rewriting, and cross-format relocation translation; scoped by [ADR-0053](adr/0053-disassembler-shared-tables.md) / [ADR-0058](adr/0058-disassembler-dbg-diagnostics.md) / [ADR-0304](adr/0304-disasm-container-format-detection.md) / [ADR-0305](adr/0305-disasm-symbol-labels.md) / [ADR-0314](adr/0314-object-tools-objdump-objcopy.md), and [`design-disassembler.md`](design-disassembler.md) / [`design-object-files.md`](design-object-files.md).
4. **No JIT / host native code generation.** Execution is offline deterministic interpretation only (`tatum-dbg`, and clean-room system-mode M0–M5 scoped by [ADR-0324](adr/0324-system-mode-x86-emulation-and-emu-bus.md)), never JIT or host-CPU execution — cross-platform determinism (INV-08) rules it out; scoped by ADR-0112, [ADR-0324](adr/0324-system-mode-x86-emulation-and-emu-bus.md), and [`design-execution-engine.md`](design-execution-engine.md).
5. **No IDE / graphical interface.** The VitePress site under `website/` mirrors `docs/` for documentation; it is documentation, not a product UI.
6. **No third-party runtime dependencies.** See INV-05.
7. **No specific historical/vendor instruction families.** MPX (`bnd*`), RTM/HLE (`xbegin` family), Cyrix EMMI/SMM, VIA PadLock, 287/LOADALL, AMD LWP data instructions (`lwpins`/`lwpval`), and Intel FRED/UINTR/MSRLIST/TSXLDTRK/HRESET/PCONFIG/PBNDKB/WRMSRNS, TXT `getsec`, SMM `rsm`, the removed `pcommit` and undocumented `udb/udw` are not encoded; assembling them reports `AS121` as unknown mnemonics. Scope and rationale are in [ADR-0202](adr/0202-system-vendor-scope.md).

## 4. Principles

1. Correctness takes priority over implementation convenience.
2. Simplicity takes priority over unnecessary abstraction.
3. Explicit behavior takes priority over implicit behavior.
4. Consistency across features: the same concept behaves the same under different mnemonics.
5. Cross-platform implementations take priority; platform differences must be explicitly isolated (see [`high-level-design.md`](high-level-design.md) §7).
6. Nothing may be claimed complete without verification.

Principles 1–3 have corresponding clauses in the prohibitions of [`AGENTS.md`](../AGENTS.md) §8; the charter restates them here because they constrain **trade-offs** (whether to sacrifice correctness for compatibility), not just coding style.

## 5. Invariants

Invariants are properties that **no change may break**. Violating one is treated as an L3 change and requires an ADR explaining why an exception is worthwhile.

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

| Metric | How judged |
| --- | --- |
| Debug / Release ctest | `ctest --test-dir build -C <cfg>` |
| `test_lang_asm` check items | stdout of that test |
| Build warnings | `grep -ci warning` on the build log |
| Generated-artifact idempotence | zero diff after regeneration (`git status --short`) |
| Instruction coverage | `tools/insns.dat` count |

Current numbers live only in [`development-status.md`](development-status.md) (see [`AGENTS.md`](../AGENTS.md) §6); this table records the metrics and how they are judged, not running numbers.

## 7. Security and privacy boundary

The assembler handles **untrusted input** (any `.asm` file may contain overlong lines, deeply nested macros, circular includes or malformed bytes), but **does not execute** the code it assembles, does not access the network and has no accounts.

Three boundaries:

1. **No out-of-bounds:** malformed input must not cause out-of-bounds reads/writes or undefined behavior.
2. **No runaway:** macro depth, include depth and `%rep` iterations have explicit limits; exceeding them exits with a diagnostic.
3. **No privilege escalation:** read/write only files the runner specified; never silently overwrite or write outside the user's directory.

Honest conclusion on the current security posture: **partial memory-safety verification only**. Crashes, out-of-bounds and common undefined behaviors are covered by an ASan build, UBSan builds (trap and source-line-location modes), deterministic mutation fuzz and coverage-guided in-process fuzz, plus a quantified stress baseline. Still absent: leak detection (Windows ASan has no LSan), fuzz and ASan active together, and any input size ceiling — memory still grows linearly with input. We may therefore claim "crashes, out-of-bounds and common undefined behaviors are covered", not "memory safety verified".

The full threat model (T-01–T-11), resource-limit table, filesystem boundary, diagnostic injection risk and security-test checklist are in [`security-privacy.md`](./security-privacy.md); this file keeps only the three boundaries and does not repeat the detail.

## 8. Relationship to other documents

- Scope changes → edit this file §2/§3 and adjust task groups in [`plan/roadmap.md`](plan/roadmap.md).
- Invariant changes → an `Accepted` ADR is required first, then edit this table.
- Concrete rules and verification commands → [`AGENTS.md`](../AGENTS.md).
- Terminology → [`glossary.md`](glossary.md); selection rationale → [`technology-selection.md`](technology-selection.md) and `adr/`.

## Appendix A: Design by Contract

The term **invariant** is borrowed from *Design by Contract* (DbC), introduced by Bertrand Meyer and first embodied in the language Eiffel. DbC frames every software component as a **contract** between a caller and a callee, made of three obligations:

1. **Precondition** — what the *caller* must guarantee before the operation runs.
2. **Postcondition** — what the *callee* guarantees once it finishes.
3. **Class invariant** — what both sides may assume holds at every stable state, i.e. before and after every public operation.

The canonical example is a bounded stack:

```eiffel
class STACK [G]
    capacity: INTEGER
    count: INTEGER
    top: G
    push (x: G)
        require          -- precondition
            count < capacity
        ensure           -- postcondition
            count = old count + 1
            top = x
    pop
        require
            count > 0
        ensure
            count = old count - 1
    invariant            -- class invariant
        0 <= count and count <= capacity
end
```

The contract's value is that it assigns responsibility: a violated precondition is the
*caller's* bug, a violated postcondition or invariant is the *callee's* bug. That
assignment of blame is the point — a contract turns "undefined behaviour" into "a named
party is responsible".

This charter adopts only the third element — the **invariant** — and lifts it from a
single class to the whole project. Each `INV-xx` in §5 is a project-level invariant: a
property that must hold at every stable state of the codebase, i.e. at every accepted
change. Breaking one is therefore not a defect to fix later but a **contract breach**,
which is why §5 treats it as an L3 change that needs an ADR explaining why the exception
is worthwhile.

Preconditions and postconditions are deliberately not adopted here as charter machinery;
their operational equivalent lives in [`AGENTS.md`](../AGENTS.md) as the preconditions
and verifications attached to every task (for example "run the documentation gates before
committing").
