---
title: Community
doc_id: COMMUNITY
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
category: overview
source_of_truth: true
---

# Community

> This file is the single source of truth for Tatum's community platforms, rules, and ways to take
> part. The root [`COMMUNITY.md`](../COMMUNITY.md) is only an entry-point summary; this file wins if
> the two conflict.

## 1. Positioning

Tatum is **proprietary software developed and maintained by HexMinds Corporation**, not an open-source
project. The source code is under the proprietary license in [`LICENSE`](../LICENSE); the community may
read, discuss, and report issues, but **external code contributions are not accepted at this time**.

Only one official platform is operated today, GitHub:

| Platform | Purpose | Status |
| --- | --- | --- |
| GitHub Discussions | Q&A, design ideas, development discussion, showing work | Official |
| GitHub Issues | Reproducible bugs, documentation errors | Official |
| Repository owner (GitHub profile page) | Private reporting of security vulnerabilities (private repositories do not offer Private vulnerability reporting) | Official |
| WeChat group / Discord / QQ / Telegram | — | **Not established for now** |

There is no official WeChat group, Discord, QQ group, or Telegram group. Any group claiming to be
official but not listed on this page does not represent Tatum; if you find impersonation, contact the
repository owner through GitHub.

## 2. Where to Say What

| What you want to do | Where to go | Where not to go |
| --- | --- | --- |
| Ask "how do I use this" | Discussions → Q&A | Issues |
| Propose a feature or language design idea | Discussions → Ideas | Issues (unless it has become a definite task) |
| Discuss compiler internals | Discussions → General | Q&A |
| Show your work | Discussions → Show and Tell | Issues |
| Report a reproducible bug | Issues | Discussions (easy to lose) |
| Report a documentation error or broken link | Issues | Discussions |
| Report a security vulnerability | The private contact on the repository owner's GitHub profile | Public Issue / Discussions |
| Report harassment or discrimination | See [`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md) | The security vulnerability channel |

Issues offer only two templates, "Bug report" and "Documentation issue"; blank issues are disabled. A
bug report must at least give: version/commit, platform, command, minimal input, expected, actual, exit
code, stdout/stderr, and whether it reproduces reliably. Without a minimal input and expected output,
maintainers cannot tell a defect from a usage problem or an environment problem.

## 3. Discussion Categories

Use GitHub's default categories and do not create extra ones:

| Category | Type | Purpose |
| --- | --- | --- |
| Announcements | Announcement | Official announcements, releases, important notices |
| General | Discussion | Compiler implementation, testing, toolchain, and general discussion |
| Q&A | Q&A | Usage questions and technical help |
| Ideas | Discussion | Feature suggestions, language design ideas |
| Show and Tell | Discussion | User projects and experiments |
| Polls | Poll | Community polls; results are input only and do not replace decisions |

Announcements are posted by maintainers; a Q&A question that turns out to be a defect should move to
an Issue for tracking. Categories are enabled by the repository maintainer under GitHub Settings →
Features → Discussions; this page only defines their purpose and does not replace platform settings.

## 4. How Discussions Become Decisions

```text
Discussions (Q&A / Ideas / General)
        │  shape the problem, reproduction, or proposal
        ▼
GitHub Issue (reproducible defect) or ADR draft (design change)
        │  task card confirms scope
        ▼
implementation / verification / release
```

Community opinion is **input**, not a roadmap commitment. Highly upvoted Ideas do not automatically
enter the plan; formal decisions are only the `Accepted` ADRs under `docs/adr/` and
[`docs/plan/roadmap.md`](./plan/roadmap.md). Maintainers may turn a discussion into an Issue or an ADR
without promising a schedule.

## 5. Participation Rules

Taking part in Discussions or Issues means agreeing to:

1. **Respect others**: no personal attacks, discrimination, harassment, or exposing anyone's privacy.
2. **Address the issue, not the person**: settle technical disagreements with reproducible evidence,
   specification sections, or tests.
3. **No spam**: advertising, flooding, unrelated promotion, and malicious links will be removed.
4. **No sensitive information**: never post keys, customer data, undisclosed vulnerabilities, or
   personal information in public.
5. **No impersonation**: only the channels listed on this page represent Tatum; do not create groups or
   collect money in its name.
6. **Respect the license**: do not encourage or assist circumvention of the usage restrictions in
   `LICENSE`; do not upload code, corpora, or binaries you have no right to license.

Handling violations: content removal, warning, temporary restriction, permanent ban, and referral to
GitHub when necessary. For enforcement and reporting details see
[`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md).

## 6. Contribution Boundaries

**External code contributions are not accepted at this time** (PRs, patches, generated artifacts,
corpora, binaries). Welcome:

- Reproducible bug reports;
- Feedback on documentation typos, broken links, and outdated commands;
- Usage experience and design suggestions (Discussions → Ideas);
- Trying it in your own project and sharing the results (Show and Tell).

Reason: Tatum is proprietary software, and the current maintenance model cannot absorb the review,
legal authorization, and long-term maintenance cost of external code. If code contributions open up in
the future, [`CONTRIBUTING.md`](../CONTRIBUTING.md) will be updated first with an explicit written
authorization/CLA mechanism; until then, please do not submit code PRs.

## 7. Response Expectations

- The community is handled by maintainers **on a best-effort basis**; **there is no SLA and no 24-hour
  promise**.
- Chinese and English are both fine; please keep one question per post.
- Duplicate questions, and questions already answered in the documentation, may get only a link.
- Report security issues privately per [`SECURITY.md`](../SECURITY.md); do not press for public
  disclosure.
- Responses slow down during maintainer holidays, release windows, or GitHub outages.

## 8. Official Identity

- Project: Tatum
- Maintained by: HexMinds Corporation
- Repository: <https://github.com/hexminds/tatum>
- Documentation: <https://tatum.hexminds.com>
- Sole official community entry point: this page

Company branding and project branding are kept separate: HexMinds is the company/organization brand and
Tatum is the project brand; do not merge users of other company projects into Tatum's discussion space.

## 9. Maintainer Setup Checklist (manual, on GitHub)

Repository files cannot replace platform settings. When the community first opens, the maintainer must
complete the following on GitHub:

- [x] Settings → Features → enable Discussions (enabled, using default categories);
- [x] Confirm the default categories Announcements, General, Ideas, Polls, Q&A, and Show and Tell are
  available;
- [x] Publish and pin a welcome post ([Discussion #2](https://github.com/hexminds/tatum/discussions/2))
  linking this page, `SUPPORT.md`, `SECURITY.md`, and `CODE_OF_CONDUCT.md`;
- [x] Security settings: private GitHub repositories do not offer Private vulnerability reporting, so
  security vulnerabilities go through the private contact on the repository owner's GitHub profile (see
  [`SECURITY.md`](../SECURITY.md));
- [x] Confirm Issues are only for bugs/docs: two Issue templates are provided and blank issues are
  disabled, with feature ideas directed to Ideas;
- [ ] Designate at least one backup administrator (if Discussion moderators are added in the future).

## 10. Changes

Changes to community platforms, categories, or rules follow the L1 documentation process; anything
touching the license, whether external code is accepted, or the project's positioning follows L2/L3 in
`AGENTS.md`, starting with an ADR and `OWNER` approval.
