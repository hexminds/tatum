---
title: "Phase P29 Development Plan: OS Kernel & Ring-3 Shell Joint Delivery — Tatum-Side Support & Coordination"
doc_id: PLAN-P29
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: plan
source_of_truth: true
---

# Phase P29 Development Plan: OS Kernel & Ring-3 Shell Joint Delivery — Tatum-Side Support & Coordination

> **Audience**: any human or AI contributor supporting the joint `tatum` × `matum` phase that
> delivers an x86-64 OS kernel and a Ring-3 command-line Shell.
> **Authoritative rules**: follow [`AGENTS.md`](../../AGENTS.md) at all times (English for all new
> code/comments/ADRs/task cards/handoffs/commits; `Proposed → Accepted` ADR before L2 code;
> `Confirmed` task card before Yellow-zone code; TDD red-before-green; full Debug/Release `ctest`
> and pre-commit gates).
> **Scope note**: this plan is the **tatum-side support and coordination plan**. The OS/Shell work
> itself is owned by `matum` and broken down in its own plan (`matum/documents/plan/os-kernel-plan.md`,
> `doc_id: OS_KERNEL_PLAN`); this file does not restate those slices, it records how `tatum`
> supports, evidences, and guards them.

---

## 1. Goal and Joint-Phase Alignment (`matum` T-19c – T-22b)

Phase P28 (see [`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md)) closed the five concrete
toolchain gaps needed to build a practical x86-64 bare-metal OS kernel and a standalone Ring-3
command-line Shell. P28 is complete. Phase P29 starts when the two repositories move from
"toolchain enablement" to **joint delivery**: `matum` writes the kernel/Shell code and runs the Bochs
acceptance suite; `tatum` supports that work without owning it.

Division of labor for the joint phase:

| Side | Owns | Does **not** own |
| --- | --- | --- |
| `matum` | OS kernel + Ring-3 Shell source, compiler/target behavior, Bochs acceptance, its own ADRs/task cards | `tatum` toolchain internals |
| `tatum` | Toolchain-gap intake and delivery, cross-repo receipts, downstream-consumption regression, `tatum` doc/status sync | OS/Shell code, `matum` files (except `matum/.ai/inbox/` notes) |

**Deliverable of the joint phase**: an x86-64 kernel boots into a Ring-3 Shell that runs user ELF64
programs, with every `tatum` capability it relies on reconciled, evidenced, and regression-guarded on
the `tatum` side.

### 1.1 `matum` slice ↔ `tatum` capability reconciliation

The matrix below maps each `matum` slice (from `matum/documents/plan/os-kernel-plan.md` §3) to the
`tatum` capability it relies on, its evidence, and its current `tatum` status. Keep it current; a
`matum` slice change or a `tatum` capability change updates this table. `TC-NNN` numbers are cited as
evidence only (they are not validated by the doc gate).

| `matum` slice (stage) | `tatum` capability relied on | Evidence | Status |
| --- | --- | --- | --- |
| **T-19c** function pointers (stage 1) | Indirect `call r/m64` encoding already present in the instruction tables | — | Available (no `tatum` change) |
| **T-19d** freestanding heap hooks (stage 1) | `--target=x64-freestanding` link contract + linker boundary symbols | TC-391 / ADR-0245 | Available |
| **T-19e** high-half / ELF64 freestanding linking (stage 1) | `--image-base` / `--lma-base` VMA/LMA split; boundary symbols; `--oformat=binary` + `--section-first`; ELF64 `.symtab`/DWARF | TC-382 / ADR-0240; TC-391 / ADR-0245; TC-392 / ADR-0246; TC-393 / ADR-0247 | **Delivered** — receipt sent 2026-12-18 (`matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md`) |
| **T-20a** exception trampolines (stage 2) | `lidt`, `iretq`, `mov cr*` | TC-378 (`iretq`) | Available |
| **T-20b** physical page-frame allocator (stage 2) | Boundary symbols + flat binary output | TC-391 / ADR-0245; TC-392 / ADR-0246 | Delivered |
| **T-20c** dynamic VMM + kernel heap (stage 2) | `invlpg`, `mov cr3`, boundary symbols | — | Available |
| **T-21a** timer / APIC (stage 3) | MMIO loads/stores and port I/O | — | Available |
| **T-21b** kernel threads / preemptive scheduling (stage 3) | Context-switch instructions (`push`/`pop`/`mov cr3`), `lock` atomics | — | Available |
| **T-21c** TSS + Ring-3 + `syscall`/`sysret` (stage 3) | `sysretq`, `syscall`, `wrmsr`/`rdmsr`, `swapgs`, `ltr`, `lgdt` | TC-390 (`sysretq`) | Available (P28-M1) |
| **T-22a** PCI enumeration / block driver (stage 4) | Port I/O (`in`/`out`) | — | Available |
| **T-22b** filesystem + ELF64 loader + Shell extension (stage 4) | ELF64 user-program production, `.a` static archives, `.symtab` | TC-394 / ADR-0248; TC-393 / ADR-0247 | Delivered |

**Reconciliation note.** `matum`'s own cross-repo table (`os-kernel-plan.md` §4) still lists the
high-half / ELF64 freestanding linker request (its `T-19e`) as *pending*. Phase P26-M2 plus P28-M2/M3/M4
already delivered that capability, so on 2026-12-18 (`TC-395` / P29-M1) `tatum` sent a completion
receipt to `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md` asking `matum` to flip that
row. This stays an open cross-repo inconsistency, handled per [`AGENTS.md`](../../AGENTS.md) §10, until
`matum` acknowledges; `tatum` must not edit `matum/` outside `.ai/inbox/`.

#### 1.1.1 Downstream link-shape coverage (P29-M2 audit)

Per §3.2, each link shape the matrix relies on is audited against the existing e2e/unit suites and a
verdict recorded. **Covered** = an existing assertion exercises the shape; **N/A** = the shape cannot
be expressed (see the deviation note below).

| Link shape | Verdict | Test evidence |
| --- | --- | --- |
| High-half / low-half VMA base (`--image-base`) | Covered | `tests/link/elf64_e2e.py` (`bare.asm`), `tests/unit/test_link_elf.c` `test_lma_split` |
| Flat binary + `--section-first .multiboot` at offset 0 | Covered | `tests/link/bin_e2e.py` (single `.o`, low base) |
| Boundary symbols (`_end` / `__bss_start` / `__bss_end` / `__image_start`) | Covered | `tests/link/elf64_e2e.py` (TC-391), `tests/unit/test_link_elf.c` `test_boundary_symbols` |
| ELF64 `.symtab` / `.strtab` + DWARF passthrough | Covered | `tests/link/elf64_e2e.py` (TC-393), `tests/unit/test_link_elf.c` `test_elf64_emit_debug` |
| ELF64 `.a` member pull | Covered | `tests/link/ar_e2e.py` (TC-394), `tests/unit/test_link_elf.c` `test_elf_archive_pull` |
| Multi-`.o` + high-half + `.multiboot`-first + boundary-symbol, consolidated | **Covered (added)** | `tests/link/bin_e2e.py` (TC-396 / P29-M2) |
| Flat binary that also pulls members from a `.a` | **N/A** | Impossible: `--oformat=binary` rejects `-l` with `LK009` (ADR-0246 D2) |

**Deviation note (P29-M2, `AGENTS.md` §10).** §3.2's problem statement lists "…and pulls members
from a `.a`" as one of the shapes to guard. That combination is **structurally unreachable**: a flat
binary rejects `-l` / dynamic imports (`LK009`, ADR-0246 D2), and a `.a` member is only pulled
through `-l`. The consolidated fixture therefore guards every expressible part of the shape
(multi-`.o` high-half + `.multiboot`-first + boundary symbols), and the `.a`-pull aspect stays
covered separately by the ELF64 `.a` e2e/unit tests above. Recorded here per `AGENTS.md` §10 rather
than silently dropping it.

### 1.2 Non-Goals

- No OS kernel or Shell code inside `tatum` (that is `matum`'s deliverable).
- No new instruction encodings, linker features, CLI options, or output-format changes **unless** a
  `matum/.ai/inbox/` request opens a batch (then L2 + `Accepted` ADR; see §3.3).
- No change to P28 default outputs; existing byte-for-byte behavior stays.
- No editing of any file under `matum/` other than creating handoff notes in `matum/.ai/inbox/`
  ([`AGENTS.md`](../../AGENTS.md) §6).

---

## 2. Batch Execution Order and Dependencies

```mermaid
flowchart LR
    M1["P29-M1: Reconciliation & receipts (L0)"] --> M2["P29-M2: Downstream regression guard (L0/L1)"]
    M2 --> M3["P29-M3: Gap intake & standby protocol (L0)"]
```

| Batch | Level | ADR Required | Suggested Order | Primary Modules |
| --- | :---: | :---: | :---: | --- |
| **P29-M1** | L0 | No | 1 | `docs/plan/p29-os-kernel-shell-support.md`, `matum/.ai/inbox/` (new notes only) |
| **P29-M2** | L0/L1 | No (unless a new CLI is proposed) | 2 | `tests/link/elf64_e2e.py`, `tests/link/ar_e2e.py`, `tests/unit/test_link_elf.c` |
| **P29-M3** | L0 | No | 3 | `docs/plan/p29-os-kernel-shell-support.md` |

A `matum` inbox request that requires a new toolchain feature is **not** one of the three batches
above: it is triaged under §3.3 and becomes a new `P29-Mxx` batch (L1 task card or L2 ADR + task card)
before any implementation.

---

## 3. Detailed Batch Specifications (AI Handoff Ready)

### P29-M1: Cross-repo capability reconciliation & completion receipts (L0)

- **Problem**: P28 delivered every capability the current `matum` OS plan requests, but `matum`'s
  cross-repo table (`os-kernel-plan.md` §4) still shows the high-half / freestanding linker request
  as pending, and no completion receipt has been written back. Left unresolved this becomes a
  cross-repo inconsistency (`AGENTS.md` §10).
- **Scope**:
  1. Maintain §1.1 as the reconciliation matrix; correct it whenever a `matum` slice or a `tatum`
     capability changes.
  2. For each `matum` request already satisfied (first: `T-19e` high-half / ELF64 freestanding
     linking), write a concise completion receipt to `matum/.ai/inbox/` in the contract's five-section
     format (facts → evidence → request → acceptance suggestion → receipt method). Evidence cites
     `TC-382` / ADR-0240 and P28-M2/M3/M4 (`TC-391`–`TC-393`, ADR-0245–0247) with paths/line anchors.
  3. Answer any open `matum` inbox request that falls inside `tatum`'s toolchain scope.
- **Deliverable**: receipt note(s) under `matum/.ai/inbox/` + updated §1.1.
- **Verification**:
  - `python tests/check_docs.py` and `python tests/doc_version.py --check`.
  - Receipts contain all five sections and exact TC/ADR anchors; no file outside `matum/.ai/inbox/`
    is created or modified.

### P29-M2: Downstream consumption regression guard (L0 / L1)

- **Problem**: P28's e2e tests exercise each feature individually, but not necessarily the exact
  combination `matum` consumes — a multi-`.o` bare-metal link that is simultaneously high-half,
  flat-binary, `.multiboot`-first, boundary-symbol-referencing, and pulls members from a `.a`. A
  regression could pass `tatum`'s per-feature tests yet break `matum`'s real link shape.
- **Scope**:
  1. Audit `tests/link/elf64_e2e.py`, `tests/link/ar_e2e.py`, `tests/unit/test_link_elf.c` (and the
     PE counterparts) against the shapes in §1.1; record "covered" or "gap" per shape.
  2. **Only if** a shape is uncovered, add one consolidated fixture (test-only; no CLI change) that
     links a representative bare-metal kernel image in that shape and asserts the documented
     byte-level and relocation properties.
  3. Do not add a CLI option or change any output default.
- **Deliverable**: coverage verdicts recorded in §1.1 + at most one new fixture (if a gap exists).
- **Verification**:
  - Full Debug & Release `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure`.
  - `tests/link/*_e2e.py` green; `tests/compare_nasm/nasm_diff.py` and `iced_check.py` unaffected
    (no encoding change).

### P29-M3: Toolchain-gap intake & standby batch protocol (L0)

- **Problem**: `matum`'s T-21/T-22 work may surface new toolchain gaps. Without a defined intake
  path, such requests risk being handled ad hoc (ad-hoc code, or editing `matum/` directly).
- **Scope**:
  1. Record the intake path in this section: a `matum/.ai/inbox/` request → `tatum` triage (classify
     L0/L1/L2) → L1 task card, or L2 `Accepted` ADR + task card → a new numbered `P29-Mxx` batch →
     receipt back to `matum`.
  2. Keep a standby candidate list (below) of plausible but unconfirmed gaps. Items are **not**
     started until a request arrives; speculative encoding or linker work is forbidden
     (`AGENTS.md` §8).
- **Standby candidates** (illustrative; opened only on request): additional privileged/OS
  instructions if `matum` hits a missing encoding; a light linker-script or `--keep-section`
  follow-up if driver / `.init_array` table placement needs it (deferred per ADR-0246 D5); any new
  `.a` or loader feature `matum` requires for `T-22b`.
- **Deliverable**: this section (protocol + candidate list).
- **Verification**: `python tests/check_docs.py`; the candidate list carries no committed batch
  numbers until a request exists.

---

## 4. Cross-AI Handoff and Execution Protocol

Any AI session picking up the next uncompleted P29 batch must follow these exact steps:

1. **Boot sequence** (`AGENTS.md` §2): run `python tools/check_context_budget.py --boot`; read
   `docs/development-status.md` + the latest `.ai/sessions/SESSION-*.md` + this plan.
2. **Pre-code authorization**:
   - **P29-M1–M3 (L0/L1)**: an English task card (`.ai/task-cards/TC-xxxx-p29-*.md`, `status: Draft` →
     confirm → `Confirmed`) is sufficient.
   - A new toolchain feature opened by a `matum` request is **L2**: an English ADR
     (`status: Proposed` → confirm → `Accepted`) and a matching `Confirmed` task card are required
     before writing C code.
3. **TDD & verification matrix** (`AGENTS.md` §2.2): write failing tests first (record the red phase);
   implement within the task card whitelist; format with `python tools/format.py`; run the gates for
   the change type (for M2, the full Debug & Release `ctest`).
4. **Doc sync & commit**: update `docs/plan/roadmap.md`, `docs/development-status.md`, and
   `docs/development-log.md`; bump modified controlled doc versions once
   (`python tests/doc_version.py --bump ...`); run `python tools/gen_ai_index.py`; write
   `.ai/sessions/SESSION-*.md`; verify all pre-commit gates. **No commit without explicit
   authorization** (`AGENTS.md` §9).
5. **Cross-repo coordination with `matum`**: never edit files inside `matum/` except new notes under
   `matum/.ai/inbox/` (`AGENTS.md` §6). Receipts and requests use the five-section format
   (facts → evidence → request → acceptance suggestion → receipt method) and cite exact
   paths / lines / commit IDs.
