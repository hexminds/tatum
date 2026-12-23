---
id: TC-415
title: Unify cross-platform Ninja CMake presets and flat bin/ output
level: L1
status: Done
created: 2026-12-23
owner: funnyddq
source: .ai/inbox/2026-12-23-unify-cmake-presets-from-matum.md
---

# TC-415: Unify cross-platform Ninja CMake presets and flat `bin/` output

## Goal

Process the cross-repo handoff from `matum` (`2026-12-23-unify-cmake-presets-from-matum.md`) so `tatum` uses `Ninja` single-config presets (`debug` -> `build/debug`, `release` -> `build/release`) and outputs all four deliverables (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`) flat into `${CMAKE_BINARY_DIR}/bin` with no `<Config>/` subdirectory across Windows and Linux.

## Whitelist

- `CMakePresets.json`
- `CMakeLists.txt`
- `src/CMakeLists.txt`
- `tests/unit_tests.py`
- `tools/build.py`
- `docs/operations.md`
- `docs/zh-Hans/operations.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`
- `.ai/task-cards/TC-415-unify-cmake-presets.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261223-05.md`
- `.ai/sessions/INDEX.md`
- `.ai/inbox/2026-12-23-unify-cmake-presets-from-matum.md` (delete after verification)

## Design Proposal

1. **Files & changes**:
   - `CMakePresets.json`: define `debug` (`build/debug`) and `release` (`build/release`) Ninja single-config configure and build presets matching `matum`.
   - `src/CMakeLists.txt`: set `RUNTIME_OUTPUT_DIRECTORY` and `_DEBUG`/`_RELEASE`/`_RELWITHDEBINFO`/`_MINSIZEREL` to `${CMAKE_BINARY_DIR}/bin` for `tatum`, `tatum-dbg`, `tatum-link`, and `tatum-ar` (English comments).
   - `tools/build.py` & `tests/unit_tests.py`: switch `build.sh` to Ninja presets (auto-locating VS-bundled Ninja and setting up MSVC env on Windows) and include `build/*/bin/<exe>` in `unit_tests.py` auto-discovery.
   - `CMakeLists.txt`: add trailing newline.
   - `docs/operations.md` (0.57 -> 0.58) & `docs/zh-Hans/operations.md`: document Ninja single-config presets and flat `build/<debug|release>/bin/` layout.
   - `docs/development-status.md`, `docs/development-log.md`, and `zh-Hans` mirror headers: record `TC-415` and update build commands.
2. **Approach**: apply flat output properties per deliverable target in `src/CMakeLists.txt` so both Ninja single-config presets and any multi-config generator emit directly to `${CMAKE_BINARY_DIR}/bin` without polluting it with unit test binaries.
3. **Compatibility & impact**: no change to emitted bytes, public C API, or CLI contract (`INV-07`, `INV-08`). `tests/unit_tests.py` retains legacy discovery paths alongside `build/*/bin`. Stale `build-release/` directory removed locally per user approval.
4. **Rejected alternative**: setting global `CMAKE_RUNTIME_OUTPUT_DIRECTORY*` in top-level `CMakeLists.txt` — rejected because it would move all 32 `test_*` executables into `build/<config>/bin/` alongside the four cross-repo deliverables.
5. **Verification**:
   - Windows: rebuild `debug` and `release` presets via `tools/build.py -c both --test`, confirming flat `build/release/bin/{tatum,tatum-link,tatum-ar,tatum-dbg}.exe` and full `ctest` pass.
   - Assemble `call rax` with `build/release/bin/tatum.exe --syntax=masm -f win64` and confirm exit code `0`.
   - Remove stale `build-release/` directory; leave remote Linux untouched per user decision.
   - Run all doc/index/budget gates and delete the processed inbox handoff.

## Actual Changes / Deviations

- Added `CMakePresets.json` (`debug` -> `build/debug`, `release` -> `build/release`, Ninja single-config).
- Updated `src/CMakeLists.txt` so `tatum`, `tatum-dbg`, `tatum-link`, and `tatum-ar` all set `RUNTIME_OUTPUT_DIRECTORY` and `_DEBUG`/`_RELEASE`/`_RELWITHDEBINFO`/`_MINSIZEREL` to `${CMAKE_BINARY_DIR}/bin` (with English comments).
- Updated `tools/build.py` (Ninja preset runner + Windows Ninja/MSVC env setup), `tests/unit_tests.py` (`build/*/bin/<exe>` discovery), and `CMakeLists.txt` (trailing newline).
- Updated `docs/operations.md` (0.58), `docs/zh-Hans/operations.md`, `docs/development-status.md` (2.303), `docs/development-log.md` (0.488), and `zh-Hans` mirror headers.
- Removed stale `build-release/` directory; left remote Linux untouched per user instruction.
- Deleted processed inbox handoff `.ai/inbox/2026-12-23-unify-cmake-presets-from-matum.md`.
- **Verification**: `tools/build.py -c both --test` passed 324/324 on both `debug` and `release` (2 expected Windows skips); flat `build/debug/bin/` and `build/release/bin/` verified; `build/release/bin/tatum.exe --syntax=masm -f win64` assembled `call rax` / `call qword ptr [rax]` / `jmp rax` with exit code `0`.
- **Deviations**: none.
