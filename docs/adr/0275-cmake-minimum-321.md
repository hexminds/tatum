---
title: "Lower the CMake minimum to 3.21 and move CMakePresets.json to schema version 3"
adr_id: ADR-0275
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0275 Lower the CMake minimum to 3.21 and move `CMakePresets.json` to schema version 3

## Context

ADR-0216 raised the minimum CMake version from 3.16 to 3.23 and the external docs to "CMake ≥ 3.23". Since then, the verified macOS 11.7.11 host (TC-449–TC-453) turned out to ship system CMake 3.21, which is below that floor: the macOS verification had to install a separate CMake 4.5.1 under `/tmp/tatum_cmake/cmake/data/bin` just to configure. `CMakePresets.json`, added later by TC-415, uses schema `"version": 6` and `cmakeMinimumRequired` 3.23.0; schema version 6 itself needs CMake 3.25+, so a 3.21 host could not read the presets even if `CMakeLists.txt` allowed it.

On 2026-12-27 the owner directed: set the CMake minimum version to 3.21 and set `CMakePresets.json` `"version"` to 3. The project uses no CMake command newer than 3.21: all build logic relies on `add_library`/`add_executable`/`target_*`/`add_test`/`install`/CPack/`find_package(Python3)` features available well before 3.21, and the presets only use fields present in schema versions 2–3 (`generator`, `binaryDir`, `cacheVariables`, `inherits`, configure and build presets).

## Decision

1. `CMakeLists.txt`: `cmake_minimum_required(VERSION 3.21)`.
2. `CMakePresets.json`: `"version": 3` and `cmakeMinimumRequired` `{major 3, minor 21, patch 0}`; manifest content and preset names (`debug`, `release`), generator (`Ninja`), `binaryDir` and `cacheVariables` are unchanged.
3. External docs say "CMake ≥ 3.21" everywhere they previously said 3.23: `technology-selection.md` §1, `operations.md` (Windows / Linux / macOS sections), `reference/sources.md` S-05, `onboarding/environment.md` §1, `README.md` and `README.zh-Hans.md` (badge and Quick start), plus their `docs/zh-Hans/` mirrors and the `tools/doctor.py` install hints and the `.ai/handoff-practices.md` macOS baseline note.
4. Mark ADR-0216 `Superseded` (both language versions, the ADR index, and the digest row) and point it at this ADR; do not rewrite its historical decision.

## Alternatives considered

- **Keep the floor at 3.23**: it meets no current need and forces the macOS 11 host to keep a private CMake 4.5.1 install; the system CMake 3.21 is sufficient for the whole configuration. Rejected by the owner's directive.
- **Lower all the way to 3.16 (the pre-ADR-0216 floor)**: that would also require rewriting `CMakePresets.json` to a pre-schema version-2 shape (`cmakeMinimumRequired` and build presets do not exist in schema v1) and loses the 3.20+ preset features the cross-repo standard uses; 3.21 is the lowest version that supports schema version 3, and it is exactly the macOS 11 system CMake. Rejected.
- **Keep schema version 6 with a 3.21 floor**: internally inconsistent — CMake 3.21 rejects a preset file whose `"version"` is higher than it understands, so the floor promise would be false. Rejected.
- **Drop `CMakePresets.json` and document manual `cmake -S/-B` commands**: loses the cross-repo preset contract aligned with `matum` (TC-415) and the CI path; rejected.

## Compatibility and impact

- No C source, compile option, generated artifact, CTest case or CLI contract changes. Only the minimum version declaration, the preset schema header, documentation/tool-hint wording, and ADR bookkeeping change.
- Current development machines and CI run CMake at least 3.23 (Windows VS-bundled CMake, Ubuntu distro CMake, GitHub Actions runners), which accept schema version 3 and a lower floor unchanged; builds configure and pass identically.
- CMake 3.21 (macOS 11 system CMake) can now configure with `cmake --preset debug`, read `CMakePresets.json`, and build/test the tree; no preset field is lost by moving to schema 3.
- Diagnostics that quote the minimum version (`tools/doctor.py` hints) move to 3.21 with the rest.

## Verification

- `cmake --preset debug` (or `python tools/build.py`) configures successfully with the rewritten preset file; full Debug/Release CTest passes via `python tools/verify.py`.
- `python tools/verify.py --docs-only`, `python tools/format.py --check`, and `git diff --check` pass.
- `git grep "3\.23"` outside historical records (ADR-0216, log, task cards, sessions) has no remaining requirement text; the only active references are 3.21.

## Review triggers

- A CMake feature introduced after 3.21 becomes necessary, or the presets need a schema version above 3: open a new ADR that supersedes this file.
- The cross-repo preset contract (`matum`) moves to a newer schema version again, or a downstream host needs CMake below 3.21: record the trade-off in a new ADR instead of editing this decision in place.
