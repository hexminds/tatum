---
title: Glossary
doc_id: GLOSSARY
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: overview
source_of_truth: true
---

# Glossary

> The **single source of truth for term definitions**. The same concept must use the
> same word in docs, code and commit messages; only one synonym is kept and the rest
> are listed as "prohibited". Register a new term before using it.

## 1. Instructions and encoding

| Term | Definition | Prohibited |
| --- | --- | --- |
| **mnemonic** | The name of an instruction, e.g. `vaddps`. Operands are not included. | "instruction name", "opcode" |
| **insn form** (operand form) | A mnemonic plus one set of legal operand patterns; the smallest unit of encoding. One mnemonic usually maps to several forms. | "variant", "version" |
| **form matching** | Selecting, from the candidate forms, the one compatible with the source operands; first match in row order. | "parsing an instruction" |
| **gating** | Using an `isa` key / CPU name to decide whether a form is available under the current `cpu` setting. | "CPU check", "filtering" |
| **isa key** | The identifier of the instruction-set extension an instruction belongs to, e.g. `avx512f`, `avx512vl`. | "feature flag" |
| **CPU name** | A processor name accepted by the `cpu` directive, e.g. `skylake`; a set of isa keys. | "CPU model" |
| **EVEX / VEX** | Two x86 encoding prefix formats; the former supports masks and 512-bit, the latter is used for AVX/AVX2. | — |
| **tuple type** | The classification of EVEX disp8 compression rules for memory operands (e.g. `Full Vector`, `Half Vector`). | "addressing type" |
| **broadcast** | Fetching one scalar from memory and copying it into every vector element; EVEX `{1toN}` syntax. | "expansion" |
| **mask register** | `k0`–`k7`; write mask and zeroing in the form `{k1}{z}`. | "condition register" |
| **size class** | An abstract classification of operand width (8/16/32/64/128/256/512). | "bit width" |

## 2. Language and preprocessing

| Term | Definition | Prohibited |
| --- | --- | --- |
| **preprocessing language** | Tatum's macro and conditional layer, executed before instruction encoding. | "macro language" |
| **translation unit** | The complete input of one assembly run (main file plus its expanded `%include`s). | "source file" |
| **macro argument splitting** | The rule for tracking brackets and nesting when splitting macro-call arguments on commas (ADR-0004). | "argument parsing" |
| **single-line / multi-line macro** | `%define` expands to text; `%macro` expands to a sequence of statements. | "simple / complex macro" |
| **context stack** | The macro context maintained by `%push` / `%pop`, including the local-label prefix. | "scope stack" |
| **token** | The smallest unit produced by lexing; its type is determined by the DFA. | "symbol" |

## 3. Engineering and verification

| Term | Definition | Prohibited |
| --- | --- | --- |
| **generated artifact** | A file produced by a script that must not be hand-edited, e.g. `src/lang_insn_tables.h`, `docs/test-cases.md`, the AUTOGEN region in `syntax-v0.1.md` §2.5. | "automatic file" |
| **AUTOGEN region** | A region of a doc that is replaced by a generator, delimited by start/end markers. | "auto section" |
| **Golden** | A committed expected-output snapshot, used for byte-by-byte / line-by-line comparison. | "baseline", "snapshot file" |
| **witness** | An input sample used in differential testing to compare the C and JS implementations. | "sample", "test data" |
| **gate** | An executable check (script or CTest case) that blocks inconsistencies from entering the repository. | "validation", "lint" |
| **first match** | Selecting the first compatible form top-to-bottom; row order therefore carries semantics. | "priority match" |
| **controlled document** | The document set with frontmatter: `AGENTS.md` and `docs/**` (except `superpowers/`). | "spec document" |
| **single source of truth** | The sole authoritative source for a class of facts; other docs may only reference, not restate it. | "main document" |
| **change level** (`L0`–`L3`) | Four levels classified by a change's impact on contracts and verification: `L0` wording/format changes and added tests that do not alter the contract; `L1` internal implementation and data rows that do not alter the contract; `L2` changes to language-visible behavior, public API/CLI or generated-artifact contracts; `L3` changes to `AGENTS.md` red lines, architecture invariants, project positioning or the document framework. See [`process/change-control.md`](./process/change-control.md) §1; when unsure, choose the higher level. | "priority", "risk level" |

## 4. Usage rules

1. Consult this table first when writing docs; register a row for a concept before using it if it is absent.
2. Code identifiers use English and map one-to-one to terms in this table (e.g. `insn_form`, `isa_key`).
3. When two words appear for one concept, do not unify them; handle it per `AGENTS.md` §10.
4. The glossary does not include general programming concepts (e.g. "pointer", "struct").

## 5. Collaboration and process

This chapter gives only the term index and prohibited-word constraints; the full rules,
checklists and state machines are maintained solely in the referenced process docs; the
glossary does not keep a second copy.

| Term | Definition | Prohibited |
| --- | --- | --- |
| **task card** | The authorization boundary of one implementation task: goal, basis, design, whitelist, acceptance; not a to-do list. See [`process/task-card.md`](./process/task-card.md). | "ticket", "to-do" |
| **task group** | An independent session unit in [`plan/roadmap.md`](./plan/roadmap.md); batches within a group advance in order, each ending in its own commit. | "iteration", "milestone" |
| **batch** | The complete change set of one commit; batch-level completion criteria are in [`process/definition-of-done.md`](./process/definition-of-done.md) §3. | "round" |
| **phase** | A P-numbered stage in [`plan/roadmap.md`](./plan/roadmap.md) (e.g. P8, P17); a phase is closed by rewriting `development-status.md`. | "version" |
| **session handoff** | The factual record of each session in `.ai/sessions/`: actual changes, decisions, deviations, open items, next-session required reading. See [`process/session-handoff.md`](./process/session-handoff.md). | "daily report", "meeting notes" |
| **phase report** | "Information-only" items summarized per tier C of [`process/notification-protocol.md`](./process/notification-protocol.md), given once at a phase boundary rather than interrupting item by item. | "weekly report" |
| **ADR status** | `Proposed` / `Accepted` / `Superseded` / `Deprecated` / `Rejected`; only `Accepted` is binding. See [`adr/README.md`](./adr/README.md) §2. | "approval status" |
| **Definition of Ready (DoR)** | The six conditions that must hold before work starts. See [`process/definition-of-ready.md`](./process/definition-of-ready.md) §2. | "start check" |
| **Definition of Done (DoD)** | The three-tier (task/batch/phase) completion checklist. See [`process/definition-of-done.md`](./process/definition-of-done.md). | "acceptance checklist" |
| **red / green phase** | The two phases of TDD: first make the new case fail as expected, then make a minimal implementation pass it. See [`process/tdd-policy.md`](./process/tdd-policy.md) §3/§5. | "test phase" |
| **baseline** | The currently accepted build and test state (e.g. both CTest configurations green, case counts), used to judge whether a change introduces a regression. | "standard value" |
| **differential comparison** | Giving the same input to two implementations and comparing their outputs byte-by-byte or line-by-line; attribution rules are in `AGENTS.md` §2.2 and [`tests/compare_nasm/`](../tests/compare_nasm/). | — |
| **probe** | A minimal input or script built temporarily to observe a behavior; once the conclusion is promoted, archive or delete per [`index.md`](./index.md) §1.3. | — |
| **reader role** | Internal reader/contributor codes: `OWNER`, `A`, `ARCH`, `D`, `T`, `REV`, `SEC`, `DOC`, `REL`, `CONTRIB`; duties and reading paths are in [`roles.md`](./roles.md). | "user type" |
| **permission zone** | The three-tier (green/yellow/red) autonomy and confirmation boundary; see `AGENTS.md` §4. | "permission level" |
| **commit authorization** | The allowed sources and scope for commit/push; see `AGENTS.md` §9. | "commit permission" |
| **document version bump** | When a controlled document's body changes, the minor `version` increases by `+0.1`; no second bump in the same commit. See [`process/document-versioning.md`](./process/document-versioning.md). | "change version number" |

## 6. Charter and scope

These terms carry project-specific operational meaning and are used across the docs; the
detailed background and rationale live in [`charter.md`](./charter.md).

| Term | Definition | Prohibited |
| --- | --- | --- |
| **scope** | What the project does and does not do: the positive boundary is [`charter.md`](./charter.md) §2, the negative boundary is §3 (non-goals). | "feature list" |
| **non-goal** | An explicitly out-of-scope direction; adding, removing or changing one requires L3 authorization plus an `Accepted` ADR ([`charter.md`](./charter.md) §3). | "won't-do", "out of scope" (as a heading noun) |
| **invariant** | A property that no change may break (`INV-01`…`INV-08`); violating one is treated as an L3 change ([`charter.md`](./charter.md) §5). | "rule", "guarantee" |
| **charter** | The document that is the single source of truth for scope and invariants; it states "what / what-not / what must never break", while [`AGENTS.md`](../AGENTS.md) states "how"; on conflict the charter wins. | "manifesto", "mission statement" |
