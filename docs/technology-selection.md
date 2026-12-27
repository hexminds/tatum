---
title: Technology Selection
doc_id: TECH
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: overview
source_of_truth: true
---

# Technology Selection

> Records **conclusions** and rationale; the full reasoning of each decision is in `adr/`. This file only states "what we use, why, and what we don't introduce", so that each new session does not have to re-argue from scratch.

## 1. Build and language

| Item | Choice | Rationale | Alternative / reason rejected |
| --- | --- | --- | --- |
| Implementation language | **C11** (`CMAKE_C_STANDARD 11`, `REQUIRED ON`) | The target domain is byte-level encoding and memory-layout control; C11 is sufficient (`_Static_assert`, anonymous structs) and fully supported by compilers on all three platforms | C++: templates and exceptions bring no benefit to an assembler while adding ABI and compile-time complexity; Rust: ecosystem and toolchain are a burden at this project's scale and incompatible with existing code |
| Build system | **CMake ≥ 3.23** (ADR-0216) | One configuration covers MSVC / GCC / Clang ([`operations.md`](operations.md) §2, [`high-level-design.md`](high-level-design.md) §7) | Hand-written Makefile: cannot be unified on Windows; Meson/Ninja: one more dependency with little benefit |
| Warning level | MSVC `/W4 /utf-8`; GCC/Clang `-Wall -Wextra -Wpedantic` | Zero warnings is a completion condition of [`process/definition-of-done.md`](process/definition-of-done.md) §2 | Lower levels: would mask initialization and sign-conversion problems |

## 2. Tool scripts

| Item | Choice | Rationale |
| --- | --- | --- |
| Generator and check scripts | **Python 3 standard library** (no third-party packages) | Generation/validation needs only text processing and regex; zero install cost, no extra toolchain on Windows |
| Lexer DFA documentation | `tools/gen_lexer_dfa.py` produces JS + SVG + the doc AUTOGEN region | Lets the spec and implementation share one DFA dataset, avoiding drift between diagram and code |
| JS side of differential tests and demo | **Node.js (optional)** | Used for C/JS lexer differential and headless smoke of the web demo (`lexer_dfa_diff`, `web_demo_smoke`); SKIP 77 when absent or too old, not a failure ([`index.md`](index.md) §1.4) |

Scripts must not introduce `pip install` dependencies — INV-05 requires that a fresh clone just runs.

## 3. External cross-check tools (not build dependencies)

| Tool | Purpose | Constraint |
| --- | --- | --- |
| **NASM** | Generate reference bytecode to verify encoding correctness | Version recorded in test comments or [`development-log.md`](development-log.md) |
| **iced-x86** | Independent decoder to verify encodings are explainable | On conflict with NASM, Intel SDM is authoritative and the difference is recorded |

These two tools are **for verification only** and do not participate in the build; when absent, the relevant tests must report explicitly or skip, never pass silently.

## 4. Dependency list

- **Runtime:** none. The `tatum` product links only the C standard library.
- **Build time:** CMake, a C compiler.
- **Development time:** Python 3, Node.js (optional), NASM / iced-x86 (optional, for cross-checking).

Introducing any new dependency requires a pass over this table with justification; adding a third-party runtime dependency is an L3 change (INV-05).

## 5. Not introduced (yet)

| Candidate | Reason not introduced | Trigger to re-evaluate |
| --- | --- | --- |
| Lexer generator (flex / re2c) | The existing DFA is already generated and documented by Python; a hand-written scanner makes it easier to attach diagnostic locations | When DFA scale grows beyond feasible manual maintenance |
| Unit-test framework (Unity / CMocka) | The existing assert macros + CTest are sufficient and must satisfy INV-05 | When assertion needs exceed what macros can express |
| Multi-platform CI (Windows / macOS) | GitHub Actions CI (`.github/workflows/ci.yml`, `docs-ci.yml`) currently runs Linux `ubuntu-latest` only; Windows is verified locally and macOS has no CI runner yet | When INV-08 cross-platform verification moves into CI (proposed in [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)) |
| CI sanitizer / fuzz jobs | Local ASan, UBSan, and libFuzzer trees exist and are verified manually ([`security-privacy.md`](security-privacy.md) §2), but are not yet scheduled in GitHub Actions CI | When scheduled sanitizer / fuzz regression jobs are enabled in CI (proposed in [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)) |

## 6. Version policy

- The software version is maintained in `CMakeLists.txt` at `project(tatum VERSION x.y.z)`, currently `0.1.0`.
- The version is not bumped without user confirmation; a bump is an L2 change and must sync the key figures in [`docs/index.md`](index.md) and [`development-status.md`](development-status.md).
- The external release form is the CPack archive plus `cmake --install` (see `operations.md` §5).