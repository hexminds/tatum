---
title: "Toolchain version identity `<tool> <X.Y.Z>[+g<rev12>][.dirty]` (L2)"
adr_id: ADR-0312
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0312 Toolchain Version Identity (L2)

- **Status**: Accepted (2027-01-02; owner asked to copy matum's implemented identity
  contract directly; implemented by `TC-532`)
- **Date**: 2027-01-02
- **Scope**: `tools/version.py` (new), `CMakeLists.txt`, `src/CMakeLists.txt`,
  `src/version.c` (new), `src/version.h` (new), `src/cli_args.c`, `src/dbg.c`,
  `src/link/link_main.c`, `src/ar/ar_main.c`, `src/nm/nm_main.c`, `tools/build.py`,
  `tests/cli/version_e2e.py` (new), `tests/CMakeLists.txt`, `tests/test-cases.cmake`,
  `docs/test-cases.md` (generated), `docs/operations.md`, `docs/high-level-design.md`,
  `docs/technology-selection.md`, `docs/adr/README.md`, `CHANGELOG.md`
- **Related**: `matum` `ADR-0082` (source contract this ADR copies), `matum` `TC-0366`,
  `INV-08` (same source yields the same bytes on every platform), `INV-07` (CLI contract),
  `docs/process/document-versioning.md` (document lock vs product SemVer)
- **Technical selection sync**: `docs/technology-selection.md` §7.11 (written in the same
  batch this ADR became `Accepted`)

## 1. Background and problem

1. All five user-facing binaries (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`,
   `tatum-nm`) print a hardcoded version literal: `src/CMakeLists.txt` passed
   `TATUM_VERSION="${PROJECT_VERSION}"` from `project(tatum VERSION 0.1.0 LANGUAGES C)`,
   and every entry file also carried a fallback `#define TATUM_VERSION "0.1.0"`. A
   copied binary or a CI log cannot be traced to the source revision it came from.
2. `--version` output `tatum 0.1.0` was identical for every commit, and `--help`'s first
   line was `tatum 0.1.0 - x86 macro assembler`; no commit identity and no dirty marker.
3. `matum` landed the tri-repo contract first (`ADR-0082` Decisions 1A, 2, 3B) and sent a
   five-section handoff note (`TC-0366-matatum-version-identity.md`). The owner directed
   this repo to copy the implemented identity mechanism directly instead of only
   recording it as informational.
4. Reproduction is deterministic only if the identity is computed at build time and
   embedded as strings: reading git at runtime would add a runtime dependency and make
   output depend on the environment, violating `INV-05` / `INV-08`; embedding a build
   timestamp is non-deterministic.

## 2. Decision

### D1 — Format and CLI surface

- One stdout line, exit 0, empty stderr, `-V` ≡ `--version` where both exist:
  - built from a git worktree: `<tool> <X.Y.Z>+g<rev12>` (clean) or
    `<tool> <X.Y.Z>+g<rev12>.dirty` (dirty);
  - without git metadata: `<tool> <X.Y.Z>`.
  - `<tool>` is the binary's own name (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`,
    `tatum-nm`). `<rev12>` is the first 12 lowercase hex characters of
    `git rev-parse HEAD` truncated by our code (not `--short`); dirty means non-empty
    `git status --porcelain` (untracked files included). `.dirty` appears only when a
    revision exists.
- `--help` starts with the same identity line (for `tatum`, the following line is
  `x86 macro assembler`, then `usage: ...`; for the other binaries the `Usage:`/`usage:`
  block follows).
- `tatum` keeps the existing immediate-exit contract: `-V`/`--version` return before
  later options are parsed.

### D2 — Single source and build wiring

- `tools/version.py` (stdlib only) computes the stamp: version from
  `CMakeLists.txt` `project(tatum VERSION X.Y.Z LANGUAGES C)`, revision and dirty from
  git, and provides `--header PATH` (write `tatum_version.h` only when content changes),
  `--check` (CMakeLists/CHANGELOG agreement, pure `X.Y.Z`, HEAD tag `vX.Y.Z` match),
  `--print` (`tatum <identity>`).
- The generated header defines `TATUM_VERSION`, `TATUM_REVISION`, `TATUM_DIRTY`.
  CMake generates it at configure time into `${CMAKE_BINARY_DIR}/generated/`, and
  `tools/build.py` refreshes it before every build (configure-time-only stamps go stale
  on incremental builds). `src/version.c` (in `tatum_util`) is the one formatter
  (`tatum_version_identity()`, `tatum_version_line()`, `tatum_print_version()`); the
  five entry files include `version.h`; the five per-target
  `TATUM_VERSION="${PROJECT_VERSION}"` compile definitions and the five local
  `#define TATUM_VERSION` fallbacks are removed.
- Release-number policy (mirrors `matum` `ADR-0082`): `CMakeLists.txt` is the single
  source; `CHANGELOG.md` newest released section mirrors it; pre-1.0, language/CLI/format
  additions or breaking changes bump MINOR and fixes/tests/tooling/docs bump PATCH. A
  release is a clean tree at a commit tagged `vX.Y.Z` whose declared versions equal
  `X.Y.Z` and whose `CHANGELOG.md` has the matching section; "release versus development"
  is decided by the tag, never by the version string alone.
- `tools/version.py --check` is wired into `tools/build.py` `DOC_GATES`, hence into
  `tools/verify.py --docs-only`, `--gates-only`, and `--fast`.

## 3. Alternatives considered

| Option | Pros | Cons | Decision |
| --- | --- | --- | --- |
| A: keep hardcoded `X.Y.Z` and bump manually per commit | Zero tooling | Cannot identify a commit; merges conflict; provenance lost | Rejected |
| B: embed build timestamp / hostname | Shows build time | Non-deterministic output breaks `INV-08`; leaks host details | Rejected |
| C: read `git` at runtime inside the binaries | Always current | Adds runtime dependency and environment dependence (`INV-05`, `INV-08`); a copied binary outside git prints no identity | Rejected |
| D: build-time stamp via `tools/version.py` → generated `tatum_version.h`, identity printed by one C formatter | Deterministic for a given commit+tree state; no runtime dependency; one format across the five binaries and across the tri-repo stack | Requires regenerating the header on every build (`tools/build.py` does) and a `--check` gate to keep declared versions aligned | **Accepted** (copy of `matum` `ADR-0082`) |

## 4. Positive and negative examples

### Positive: identity line across build states

```sh
$ build/release/bin/tatum --version
tatum 0.1.0+g615371ce6e91

$ gcc -o /dev/null /dev/null  # after editing a tracked file, rebuild
$ build/release/bin/tatum --version
tatum 0.1.0+g615371ce6e91.dirty

$ build/release/bin/tatum --help | head -1
tatum 0.1.0+g615371ce6e91

$ build/release/bin/tatum-link --version
tatum-link 0.1.0+g615371ce6e91
```

### Positive: `tools/version.py` modes

```sh
$ python tools/version.py --check
OK version CMakeLists.txt=0.1.0 CHANGELOG.md=0.1.0 tag=none

$ python tools/version.py --print
tatum 0.1.0+g615371ce6e91

$ python tools/version.py --header build/release/generated/tatum_version.h
# writes TATUM_VERSION / TATUM_REVISION / TATUM_DIRTY; unchanged content leaves mtime alone
```

### Negative: forbidden forms

```text
tatum 0.1.0                                  # WRONG: no revision on git builds
tatum 0.1.0-dirty                            # WRONG: suffix is +g<rev12>.dirty
tatum 0.1.0.dirty                            # WRONG: .dirty needs a revision
tatum 0.1.0+gABCDEF012345                    # WRONG: must be lowercase hex, 12 chars
tatum-link 0.1.0 (wrong tool name)           # WRONG: identity carries the tool's own name
```

## 5. Consequences and basis

- `CHANGELOG.md`, `docs/operations.md` (§5 Release) and `docs/technology-selection.md`
  §7.11 record the contract and release procedure.
- Tests: `version_e2e` (`tests/cli/version_e2e.py`) checks all five binaries, `--help`
  first lines, `--check`/`--print`/`--header`; the existing `golden_cli_version`
  (`tatum [0-9]`) and `tatum-dbg` banner regex (`^tatum-dbg \S+ \(bits ...\)$`) stay
  valid because the identity contains no whitespace.
- Review triggers: tag/release automation, `--json` version output, or identity on any
  new user-facing binary require updating this ADR and `tools/version.py`.
