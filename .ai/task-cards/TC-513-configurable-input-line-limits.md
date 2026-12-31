---
card_id: TC-513
title: "Implement ADR-0301: configurable --max-input-bytes and --max-line-bytes ceilings"
status: Done
level: L2
adr: ADR-0301
owner: funnyddq
created: 2027-01-01
---

# TC-513 — Implement ADR-0301: configurable `--max-input-bytes` and `--max-line-bytes` ceilings

## 1. Goal & Scope

Implement `ADR-0301` (Accepted 2027-01-01), closing the opt-in half of `T-02`
(`docs/security-privacy.md` §2/§2.1):

- Add `--max-input-bytes <N>` / `max-input-bytes` (default `0` = unlimited).
- Add `--max-line-bytes <N>` / `max-line-bytes` (default `0` = unlimited).
- Add `IO008` (input bytes exceeded) and `IO009` (line bytes exceeded) in `src/diag_codes.def`.
- Preserve `INV-05`, `INV-06`, `INV-07`, `INV-08` and zero behavior change when default `0`.

## 2. Design Plan (AGENTS.md §2.1)

1. **Files changed (whitelist)**:
   - `include/tatum/tatum.h`: add `uint64_t max_input_bytes` and `uint64_t max_line_bytes` to
     `TatumPreprocOptions` (0 = unlimited).
   - `src/diag_codes.def`: add `IO008` (input size exceeds limit) and `IO009` (line length
     exceeds limit).
   - `src/config.h`, `src/config.c`: add `max_input_bytes` and `max_line_bytes` fields, default
     `0`, JSONC parsing (non-negative `uint64_t`, duplicate check), and `--show-config` output.
   - `src/cli_internal.h`, `src/cli_args.c`, `src/cli_config.c`, `src/cli_run.c`: add
     `--max-input-bytes` and `--max-line-bytes` CLI options (`CL003` rc=2 on invalid value),
     `CLI > config > default` merge (using explicit `*_set` flags so CLI `0` overrides config),
     and forwarding to `TatumOptions` and `disasm_run_file()`.
   - `src/preproc.h`, `src/preproc_internal.h`, `src/preproc.c`, `src/preproc_source.c`: track
     `max_input_bytes` and `max_line_bytes` on `PP` and `Src`; check file/stream byte count
     (`IO008`) and line length excluding `\r`/`\n` (`IO009`) on both line and ring-buffer paths,
     setting `pp->fatal = true` on violation.
   - `src/lang_run.c`: enforce `max_input_bytes` (`IO008`) while reading input stream in
     `read_all()` and `max_line_bytes` (`IO009`) over the loaded text before lexing.
   - `src/lang_exec.c`: enforce `max_input_bytes` (`IO008`) and `max_line_bytes` (`IO009`) in
     `#include`/`#import` `read_file_all()`.
   - `src/disasm_cmd.h`, `src/disasm_cmd.c`: accept `uint64_t max_input_bytes` in
     `disasm_run_file()` (or add a thin helper keeping existing signature if callers exist) and
     enforce `IO008` while reading input bytes.
   - `tests/golden/*` (`--show-config` Goldens if any), `tests/unit/test_config.c`,
     `tests/unit_tests.py`: TDD tests for defaults, boundaries (`limit` vs `limit + 1`), CLI
     override of config (`0` overriding non-zero), invalid values (`CL003` rc=2), LF/CRLF,
     `%include`, `--disasm`.
   - `docs/keywords.md`, `docs/security-privacy.md`, `docs/plan/p30-toolchain-maturity-plan.md`,
     `docs/diagnostic-codes.md` (if generated/checked): document new options and diagnostic codes.
2. **Approach**:
   - Store limits as `uint64_t` (`0` = unlimited). In `CliArgs`, pair each with a `bool *_set`
     flag so `--max-input-bytes 0` on CLI cleanly overrides a non-zero value in `tatum.jsonc`.
   - Measure `max_line_bytes` per physical line excluding trailing `\r`/`\n` for `INV-08`
     determinism across LF/CRLF platforms.
   - In `preproc_source.c`, enforce `max_input_bytes` during reads (raw bytes read via
     `fgets`/`ring_fill` on `Src`) and check `max_line_bytes` on each physical line before
     returning; on violation emit `IO008`/`IO009` with file & line (and col 1) and return EOF
     with `pp->fatal = true`.
   - Note: on Windows text-mode `fopen(..., "r")`, `fgets` sees `\n` while binary reads see
     `\r\n`. For exact `INV-08` raw-byte parity on `max_input_bytes`, file size checks via
     `fseek`/`ftell` in binary mode (`"rb"`) or `stat`-free seekable size check can be used when
     possible, falling back to streaming byte count for `stdin` / unseekable streams.
3. **Compatibility & impact**:
   - Default is `0` (unlimited): zero change to existing assembly, disassembly, or Golden bytes.
   - `--show-config` JSON gains `"max-input-bytes": 0` and `"max-line-bytes": 0`; matching
     `--show-config` Goldens must be updated.
   - `TatumOptions` already carries `struct_size` (`ADR-0269`); appending to
     `TatumPreprocOptions` keeps `tatum_options_init()` callers safe.
4. **Rejected alternatives**:
   - Non-zero default ceilings (Option B, L3): breaks existing CLI contract (`INV-07`).
   - Leaving `T-02` permanently uncapped (Option C): provides no built-in guard for untrusted
     input callers.
   - Cumulative byte cap across all `%include` files: deferred per `ADR-0301` §3.
5. **Verification**:
   - TDD red-before-green in `tests/unit/test_config.c` and `tests/unit_tests.py`.
   - `python tools/format.py`, `python tools/build.py -c both --test`,
     `python tools/verify.py --gates-only`.

## 3. Actual Changes / Deviations

- Implemented `max_input_bytes` and `max_line_bytes` (`unsigned long long`, default `0` =
  unlimited) across `include/tatum/tatum.h`, `src/config.h`, `src/config.c`, `src/cli_internal.h`,
  `src/cli_args.c`, `src/cli_config.c`, `src/cli_run.c`, `src/disasm_cmd.h`, `src/disasm_cmd.c`,
  `src/preproc.h`, `src/preproc_internal.h`, `src/preproc.c`, `src/preproc_source.c`,
  `src/lang_run.c`, and `src/lang_exec.c`.
- Added `IO008` and `IO009` in `src/diag_codes.def` and regenerated `src/diag_codes_table.h` and
  `docs/diagnostics.md` (625 codes / 1895/1895 coverage).
- Added `--show-config` Golden updates, `tests/unit/test_config.c` cases, and 9 black-box tests in
  `tests/unit_tests/__init__.py` (`TestInputLineLimits`).
- Updated `docs/keywords.md` (0.42 → 0.43), `docs/zh-Hans/keywords.md` (mirror aligned),
  `docs/security-privacy.md` (0.17 → 0.18), and `docs/plan/p30-toolchain-maturity-plan.md`
  (0.7 → 0.8).
- Deviations:
  - Used `unsigned long long` instead of `uint64_t` in public/internal structs for clean C11
    `%llu` formatting without extra headers.
  - Caught and fixed uninitialized `pp->max_input_bytes` / `pp->max_line_bytes` in `pp_init()`
    surfaced by Release `test_directives`.
  - Used `disasm_run_file_limited()` wrapper so existing `disasm_run_file()` signature stays
    unchanged.
  - Opened files with `"rb"` in `pp_do_file()` for exact raw-byte `max_input_bytes` parity on
    Windows (`INV-08`).
