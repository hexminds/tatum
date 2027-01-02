---
card_id: TC-539
title: "Fix BUG-095: interactive Windows console crash caused by _O_U8TEXT in src/console.c"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_inv: [INV-01, INV-08]
related_adr: [ADR-0252]
related_bugs: [BUG-095]
whitelist:
  - src/console.c
  - tests/unit/test_console.c
  - tracking/bug-log.md
  - tracking/task-cards/TC-539-fix-console-u8text-crash.md
---

# TC-539 — Fix `BUG-095`: Interactive Windows Console Crash (`_O_U8TEXT`)

- **Authorization**: User explicitly requested "记录bug，开卡修复" on 2027-01-02.
- **Level**: L0 (bug fix restoring working console UTF-8 output; notes `ADR-0252` D3 deviation for owner follow-up).

## Goal

Stop `tatum.exe` (and `tatum-dbg.exe`) from crashing with `0xC0000409` (`FAST_FAIL_INVALID_ARG`) on every interactive Windows console invocation.

## Design Proposal (`AGENTS.md` §2.1)

1. **Files & changes** (one sentence per file):
   - `src/console.c`: remove `_setmode(..., _O_U8TEXT)` on console `stdout`/`stderr` and restore `SetConsoleOutputCP(CP_UTF8)` with `atexit(console_restore)` (pre-`ce0b70f4` behavior).
   - `tests/unit/test_console.c`: update the property assertion to match `SetConsoleOutputCP(CP_UTF8)` on console-attached handles (unchanged when redirected) and perform a narrow `fputs("", stdout)` smoke check after `tatum_console_utf8()`.
   - `tracking/bug-log.md`: record `BUG-095` and update status to `Fixed` upon completion.
2. **Approach**:
   - Restore the exact pre-`ce0b70f4` output code-page handling in `src/console.c`: if any of `stdout`/`stderr`/`stdin` is a console, save `GetConsoleOutputCP()`, switch to `CP_UTF8`, and restore via `atexit(console_restore)`. Keep `SetConsoleCP(CP_UTF8)` for console `stdin`. Return `changed` (true only if a code page was actually changed, false on subsequent calls and on POSIX).
3. **Compatibility & impact**:
   - Redirected/piped streams are completely untouched (no bytes change).
   - Interactive Windows consoles stop crashing on narrow `stdio` (`printf`/`fprintf`/`fwrite`/`puts`) and display UTF-8 properly.
   - Deviates from `ADR-0252` D3 prose (which mandated `_O_U8TEXT` on the mistaken assumption that narrow `stdio` works with it); recorded explicitly in Deviations for ADR follow-up.
4. **Rejected alternatives & rationale**:
   - Rewrite every `printf`/`fprintf`/`fwrite` across the entire toolchain to wide `wprintf`/`fwprintf` (rejected: massive invasive change across hundreds of call sites and breaks raw UTF-8 byte piping).
   - Replace `stdio` output with a custom `WriteConsoleW` shim inside `diag.c` only (rejected: misses `--version`, `--help`, `--dump-*`, `--disasm`, and all non-diagnostic output).
5. **Verification**:
   - Build Debug + Release (`python tools/build.py -c debug` and `-c release`).
   - Run `ctest` for `unit_console` / `test_console` (with `TEMP`/`TMP` pointed inside `temp/` if needed).
   - Format check via `python tools/format.py src/console.c tests/unit/test_console.c`.
   - Ask user to run `.\build\release\bin\tatum.exe --version` in their interactive PowerShell to confirm `rc=0`.

## Definition of Done

- [x] `BUG-095` logged in `tracking/bug-log.md`.
- [x] `src/console.c` and `tests/unit/test_console.c` updated and formatted.
- [x] Debug and Release builds succeed; `test_console` passes (`6 checks passed` in both).
- [x] `BUG-095` marked `Fixed`.
- [x] User confirms `tatum.exe --version` exits `0` in interactive PowerShell.

## Deviations

- `ADR-0252` D3 (Accepted) specifies `_O_U8TEXT` for console `stdout`/`stderr`, but that crashes MSVC UCRT on every narrow `stdio` call (`0xC0000409`). Per `AGENTS.md` §10, this conflict is surfaced to the user rather than silently rewriting the Accepted ADR.
