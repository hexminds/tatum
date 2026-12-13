---
title: Document role model and process glossary
adr_id: ADR-0128
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0128 Document role model and process glossary

- **Status**: Accepted (2026-11-30, user instruction "fully implement according to the suggested rollout order")
- **Date**: 2026-11-30
- **Scope**: new `docs/roles.md`, `docs/guide-onboarding.md`; `docs/glossary.md` §5; `docs/index.md` §1.2/§2; `docs/process/ai-workflow.md` §1; `docs/traceability.md` §4; doc center sidebar and top navigation
- **Related**: `AGENTS.md` §4 (permissions), §6 (single source of truth), §7 (term red lines), §9 (commit authorization); `docs/process/change-control.md` §1 (levels); `docs/requirements.md` §3 (external user roles)

## 1. Background and problem

The project already has reading paths for development, testing, review, and security, but `index.md` only registers three reader abbreviations **A / D / T**, with no architect role. In practice the architectural invariants, cross-module design, and ADR review are carried by the project owner, yet there is no role name, reading path, or decision-authority boundary, so newcomers cannot tell "whom to ask for architectural questions, and who is authorized to approve".

At the same time, glossary §3 only covers engineering artifacts and verification terms; high-frequency process terms such as task card, task group, batch, handoff record, ADR status, DoR/DoD, red/green phase, baseline, comparison, probe, permission zone, and commit authorization have no centralized definition; newcomers must read ten process documents to piece together the full picture.

## 2. Decision

**D1. Add a project-internal role model.** Define ten roles in `docs/roles.md` — `OWNER`, `A`, `ARCH`, `D`, `T`, `REV`, `SEC`, `DOC`, `REL`, `CONTRIB` — and mark `PERF` and `OPS` as on-demand roles. For each role, spell out core responsibilities, decision/approval authority, reading path, and first task.

**D2. Roles are "hats", not headcount.** Currently carried by funnyddq and AI collaboration; one person may wear multiple hats at once, and one role may be shared by multiple people. `roles.md` does not bind specific names; the people mapping follows `development-status.md` and the handoff records.

**D3. Make the architect role explicit, but without sole L3 approval authority.** `ARCH` is responsible for architecture documents, invariants, cross-module design, and ADR review; L2/L3 are still approved by `OWNER` per `change-control.md` §1, and `ARCH` cannot mark L3 as `Accepted` on its own.

**D4. Process terms enter the existing glossary, no second glossary.** Add §5 "Collaboration and process" to `glossary.md`, one sentence of definition per term pointing to the authoritative section; full rules remain maintained only in their respective process documents, and the glossary does not copy the level table, checklists, or state machines.

**D5. Add a newcomer onboarding guide.** `guide-onboarding.md` provides three reading lines (development, testing, architecture/review) and two exercises (L0 document fix, L1 small batch), only paths and drills, no duplicated spec. `index.md` §2, the README, and the doc center navigation must all reach that page.

**D6. External user roles are not mixed into project roles.** The "assembler user / macro-library author / toolchain integrator" in `requirements.md` §3 are product-user personas, not project contributor roles; `roles.md` only handles the latter, and makes the distinction explicit.

**D7. Change level set to L2.** This change only touches controlled documents, site navigation, and collaboration records; it does not change language-visible behavior, public API/CLI, generated-artifact contracts, or the verification matrix; per `change-control.md` §1 it needs an ADR, but not L3-level additional approval.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Build a separate `process/glossary.md` | Terms get two definition entries, violating the single source of truth in `AGENTS.md` §6; readers must also decide which one to consult |
| Only list the architect role as one reading path in `index.md` | A path only answers "what to read", not "who is responsible, who approves"; duties and decision authority still need a document |
| Stuff the role table directly into `index.md` | The index is a map, not a duties manual; role details would bloat the index, and every personnel/duty adjustment would change the index |
| List PERF, OPS, PM, and external contributors all at once | Currently single-person + AI collaboration; too many roles creates empty roles and maintenance burden; merge into `REL`/`ARCH` on demand for now |
| Add a role table in `AGENTS.md` | `AGENTS.md` is a contract summary, role details belong to expanded documents; changing a red-line file would also raise L2 to L3 |

## 4. Consequences

**Positive**

- Newcomers can find their duties, reading paths, and decision authority in `roles.md`, no longer seeing only the three abbreviations A/D/T.
- Process terms get a unified entry; only pointers remain between the glossary and process documents, producing no second set of rules.
- `index.md` §2 covers the four previously missing paths: architecture, documentation, release, and new contributors.
- The doc center can directly reach "newcomer onboarding" and "roles and responsibilities", lowering verbal handoff cost.

**Negative**

- Controlled documents increase by 2, ADR by 1; `check_docs.py` index coverage and maintenance cost grow accordingly.
- `roles.md`, `index.md`, and `ai-workflow.md` all involve roles, so duty adjustments must be kept in sync; the glossary pointers may also break as section numbers change.
- The onboarding guide must be reviewed as the process evolves, otherwise it becomes an outdated "second spec".

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- The project moves from "single person + AI" to multi-person collaboration, or dedicated architect/testing/ops roles appear.
- `AGENTS.md` §4 permission zones or §9 commit authorization rules change.
- `process/change-control.md` §1 levels or ADR requirements change.
- `index.md` §2 reading paths and `roles.md` diverge.
- The onboarding guide goes two consecutive phases without following the process updates, or a newcomer cannot complete the first task by the guide.

## 6. Basis

- `AGENTS.md` §4 (three permission levels), §6 (single source of truth), §7 (term red lines), §9 (commit authorization)
- `docs/process/change-control.md` §1 (change levels)
- `docs/process/ai-workflow.md` §1 (roles and permissions status quo)
- `docs/requirements.md` §3 (external user roles)
- `docs/index.md` §2 (existing reading order)
- `.ai/sessions/SESSION-20261130-15.md` (this round's audit and implementation record)
