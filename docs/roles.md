---
title: Roles and Responsibilities
doc_id: ROLES
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
category: overview
source_of_truth: true
---

# Roles and Responsibilities

> This file defines the project's **internal** reader/contributor roles and answers three questions:
> who is responsible for what, who holds which decision rights, and what to read first when joining
> the project. Roles are "hats", not headcount: per
> [`process/ai-workflow.md`](./process/ai-workflow.md) §1, the work is currently carried out by
> funnyddq collaborating with AI, and one person can wear several hats at once.
>
> Terminology is defined in [`glossary.md`](./glossary.md) §5; permission tiers in
> [`../AGENTS.md`](../AGENTS.md) §4; external user roles in [`requirements.md`](./requirements.md) §3
> — do not conflate those with this file.

## 1. Role Table

| Code | Role | Core responsibilities | Decision / approval rights |
| --- | --- | --- | --- |
| `OWNER` | Project lead / approver | Scope, priority, release and L3 decisions; maintains `charter.md`, `plan/roadmap.md`, `development-status.md` | Approves L2/L3, red-zone actions, releases and rollbacks; final acceptance of ADRs |
| `A` | AI agent | Executes implementation, tests, docs, and verification per task card and permission zone | Autonomous in green zone; yellow zone limited to task-card scope; red zone drafts only, never self-approves |
| `ARCH` | Architecture designer | Maintains `high-level-design.md` and the low-level design documents; reviews cross-module design, architecture invariants, and ADRs | Proposes architecture and performs design review; cannot mark L3 `Accepted` alone |
| `D` | Developer | Implements, adds tests, keeps docs in sync; delivers per DoR/DoD and the verification matrix | L0/L1 autonomous within task-card scope; L2/L3 need an ADR and confirmation |
| `T` | Tester | Test strategy, case design, Golden/differential checks, defect reproduction and regression | Judges whether testing is sufficient; may block a release recommendation on a gate failure |
| `REV` | Reviewer | Code/document review, consistency and traceability checks | Raises review findings; does not make scope decisions on behalf of `OWNER` |
| `SEC` | Security reviewer | Threat model, resource ceilings, filesystem boundaries, ASan/fuzz conclusions | May block a release recommendation on security defects |
| `DOC` | Documentation maintainer | `index.md`, glossary, versions and gates, documentation-site structure | Proposes documentation structure; L2/L3 still need an ADR and `OWNER` approval |
| `REL` | Release / maintenance lead | Branches, commits, versions, builds, deployment, rollback and backup | Release-readiness judgement; executes rollbacks |
| `CONTRIB` | New contributor | Completes a first L0/L1 task per the onboarding guide and gradually takes on a role | No independent decision rights; acts under whichever hat is worn |
| `PERF` | Performance / benchmarking lead (as needed) | Performance baselines, benchmark scripts, regression explanations; may fold into `REL`/`ARCH` | Advisory judgement on performance regressions |
| `OPS` | Operations (as needed) | Servers, site, deployment environments, certificates; may fold into `REL` | Advisory on operational changes |

`PERF` and `OPS` currently have no dedicated people and are covered by `REL`/`ARCH`; split them out
only when a dedicated owner or cross-environment operations need arises, so the role table does not
balloon.

## 2. Reading Paths and First Task

| Role | Read first when joining | First task |
| --- | --- | --- |
| `OWNER` | `AGENTS.md` §1/§4/§5/§9 → `charter.md` → `development-status.md` → `plan/roadmap.md` → `adr/README.md` | Review one L2 card and confirm scope, ADR, and acceptance are closed |
| `A` | `AGENTS.md` → `index.md` → `development-status.md` → latest record under `.ai/sessions/` → `process/ai-workflow.md` §3 | Complete one L0/L1 batch inside a card already `Confirmed` |
| `ARCH` | `charter.md` → `high-level-design.md` → the low-level design documents → `adr/README.md` → `traceability.md` | Review one ADR or cross-module design and write down impact and objections |
| `D` | `index.md` → this file → `guide-onboarding.md` → `charter.md`/`glossary.md`/`requirements.md` → `high-level-design.md` → the relevant low-level design docs → `process/ai-workflow.md` | Complete one L0 documentation fix, then one L1 data row or small batch per a card |
| `T` | This file → `testing.md` → `test-cases.md` → `requirements.md` → `traceability.md` → `guide-add-instruction.md` (when relevant) | Run a dual-config baseline CTest, and add an assertion for one negative case |
| `REV` | `AGENTS.md` §8 → `index.md` §1 → this file → `traceability.md` → `adr/README.md` → the matching batch in `development-log.md` | Review one documentation/code change and check red lines and the verification matrix item by item |
| `SEC` | This file → `security-privacy.md` §2/§8 → `operations.md` → `testing.md` | Do one boundary review against threat model T-01–T-10 |
| `DOC` | This file → `index.md` → `glossary.md` → `process/document-versioning.md` → `tests/check_docs.py` | Run one documentation gate round and fix one index or glossary gap |
| `REL` | This file → `process/branching-strategy.md` → `process/document-versioning.md` → `operations.md` | Do one build/rollback drill per the release checklist |
| `CONTRIB` | `roles.md` → `guide-onboarding.md` → `index.md` → `development-status.md` | Complete the L0 exercise in the onboarding guide, then take an L1 card |

## 3. Decision-Rights Boundaries

- **L0/L1**: `D`/`T`/`DOC` act autonomously within the task-card allowlist; `A` follows the green/yellow
  zone rules in `AGENTS.md` §4.
- **L2**: requires an `Accepted` ADR and a `Confirmed` task card; `ARCH` performs architecture review,
  `OWNER` approves, and `A` must not accept an ADR on its own.
- **L3**: in addition to an ADR, requires explicit `OWNER` approval; `ARCH` can only advise and cannot
  mark L3 `Accepted` alone.
- **Security and release**: opinions from `SEC`/`REL` are blocking recommendations, not substitutes for
  `OWNER`'s final decision; the final release decision still belongs to `OWNER`.
- When roles conflict or a boundary is unclear, follow `AGENTS.md` §4: "when in doubt, treat it one
  level higher".

## 4. Difference from External User Roles

The three roles in `requirements.md` §3 are **product users**:

| External role | Focus |
| --- | --- |
| Assembler user | Diagnostic positions for `.asm` files, output bytes matching NASM |
| Macro library author | Multi-line macros, conditional assembly, local labels, and recursion protection |
| Toolchain integrator | CLI contract, ELF64 output, and build-pipeline stability |

They are not project contributor roles and need not read `process/`; likewise, internal roles should
not treat external user expectations as implementation constraints — requirements are still governed
by the FR/NFR entries in `requirements.md`.

## 5. Maintenance Rules

1. Adding, removing, or renaming a role is L2 and requires an `Accepted` ADR, updating this file,
   `index.md` §2, `process/ai-workflow.md` §1, and `glossary.md` §5 in the same batch.
2. Adjusting role duties without changing decision-rights boundaries may go through an L1 task card;
   once approval rights or red lines change, treat it as L3.
3. This file does not bind specific names; the current staffing map is kept in `development-status.md`
   and the handoff records under `.ai/sessions/`, so personnel changes must not invalidate this file.
4. If a role description conflicts with `AGENTS.md` §4 or `change-control.md` §1, stop and record per
   `AGENTS.md` §10 rather than reconciling it on your own.
