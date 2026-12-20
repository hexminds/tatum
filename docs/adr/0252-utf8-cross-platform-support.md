---
title: "UTF-8 end-to-end cross-platform support: paths, command line, and console (L2)"
adr_id: ADR-0252
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: decision
source_of_truth: false
---

# ADR-0252 UTF-8 end-to-end cross-platform support (L2)

- **Status**: Accepted (2026-12-20)
- **Date**: 2026-12-20
- **Scope**: `src/compat.{h,c}` (new), `src/console.{h,c}`, `src/outfile.c`,
  `src/lang_exec.c`, `src/preproc_func.c`, `src/preproc_cond.c`, `src/config.c`,
  `src/disasm_cmd.c`, `src/theme.c`, `src/preproc*.c`, `src/lang_asm_data.c`,
  all `src/link/*.c` (via `link_internal.h`) and `src/ar/*.c` (via `ar_internal.h`),
  the four executable entry points (`src/main.c`, `src/link/link_main.c`,
  `src/ar/ar_main.c`, `src/dbg.c`), `src/CMakeLists.txt`, `tests/unit/CMakeLists.txt`.
- **Related**: ADR-0052 (interactive frontend), TC-147 (console code-page alignment),
  `docs/operations.md` §2 (build tree). Constraint: must keep working on Windows 7,
  on a 936 (GBK) code-page console, and on POSIX.

## 1. Background and problem

The whole codebase treats text as UTF-8 bytes internally, but Windows entry points and
file APIs are **narrow-byte ANSI**: the C runtime converts `int main(int argc, char **argv)`
with the active ANSI code page (`CP_ACP`, which is 936 on a Chinese system), and `fopen`,
`_fullpath`, and `_stat64` all interpret their narrow path arguments in `CP_ACP`. Any
non-ASCII path (e.g. a source file under a directory named with CJK characters) is therefore
corrupted at the entry or at the first file open, and there is no way to recover it afterwards.

There are three independent layers, each with a different failure mode:

1. **Path layer** — `fopen` / `_fullpath` / `_stat64` on Windows are ANSI; a UTF-8 path
   passed to them is mis-decoded as GBK and the resulting wide path does not name the same
   file.
2. **Command-line layer** — `main`'s `argv` has already lost non-ASCII characters before any
   of our code runs, so no amount of in-process path fixing can recover the original
   command line.
3. **Console layer** — the program writes UTF-8 bytes, but a 936 console decodes them as GBK,
   so diagnostics and echoed source render as mojibake.

The content layer (the bytes read from and written to source/object files) is deliberately
**not** a transcoding layer: tatum is byte-oriented. A UTF-8 source file containing
`db "好的"` must emit exactly the UTF-8 bytes of `好的` — the assembler must not interpret,
re-encode, or normalize them. Content handling is therefore out of scope for transcoding and
is not part of this decision beyond explicitly excluding it.

## 2. Decision

Adopt **internal UTF-8 everywhere, with transcoding confined to the boundaries** where the
platform is not natively UTF-8. Concretely, a new `compat` module (`src/compat.{h,c}`)
becomes the single place where "UTF-8 ↔ platform-native" conversion happens; everything else
calls its wrappers.

### D1 Path layer — UTF-8-safe wrappers replace every ANSI call site

- `fopen_utf8(path, mode)` — Windows converts `path`/`mode` to wide via `MultiByteToWideChar
  (CP_UTF8, …)` and calls `_wfopen`; POSIX passes through to `fopen` unchanged.
- `tatum_fullpath_utf8(path)` — Windows uses `_wfullpath` (wide) instead of the ANSI
  `_fullpath`; POSIX uses `realpath`.
- `tatum_stat_isreg(path)` — Windows uses `_wstat64`; POSIX uses `stat` + `S_ISREG`.

All 38 `fopen` call sites across the tree, and the three canonicalization/stat helpers
(`canonicalize_path` in `lang_exec.c`, `pf_abs_if_exists` in `preproc_func.c`,
`file_is_readable` in `preproc_cond.c`), are switched to these wrappers. `outfile.c`'s
`same-file` check and temp/atomic-write paths switch from `CP_ACP`/`*A` Win32 APIs to
`CP_UTF8`/`*W` APIs.

### D2 Command-line layer — `GetCommandLineW` + `CommandLineToArgvW`, keeping `main`

`tatum_argv_utf8(argc, argv, &n)` re-fetches the command line with `GetCommandLineW()` and
splits it with `CommandLineToArgvW()`, then converts each wide argument to UTF-8 with
`WideCharToMultiByte(CP_UTF8, …)`. This bypasses the CRT's ANSI conversion entirely and
recovers the original characters. On POSIX it returns the original `argv` unchanged (already
UTF-8). `tatum_argv_free` frees the array on Windows and is a no-op on POSIX.

The four executables keep their `int main(int argc, char **argv)` signatures: each `main`
becomes a thin wrapper that obtains the UTF-8 argv and delegates to the previous body (renamed
to `<tool>_main_run`). No `wmain`, and no `/SUBSYSTEM:WINDOWS` / `WinMain` — the binaries stay
console-subsystem programs.

### D3 Console layer — `_O_U8TEXT` for output, `SetConsoleCP` for input

`tatum_console_utf8()` (called once, early, by `cli.c` and `dbg.c`) treats the console as two
halves with different constraints:

**Output (stdout/stderr)** — set UCRT's `_O_U8TEXT` stream mode **only when the underlying
handle is a console** (`GetConsoleMode` succeeds on `_get_osfhandle`):

- console handles: the CRT transcodes the narrow UTF-8 bytes to UTF-16 and writes via
  `WriteConsoleW`, so display is correct regardless of the console code page (936 or 65001),
  and the output code page is left untouched;
- redirected/pipe handles: the mode is **not** set, so bytes are written verbatim (UTF-8).
  This also sidesteps a UCRT defect where the `_O_U8TEXT` write path crashes on a non-console
  handle (inside `corecrt_internal_stdio.h`'s `write_text`).

**Input (stdin)** — set `SetConsoleCP(CP_UTF8)`, recording the previous value and restoring it
via `atexit`. This is console global state, but it is unavoidable: raw mode reads via
`ReadConsoleInputW` (UTF-16, code-page independent), whereas the VT byte path (`ReadFile`) and
the line-mode `fgets` fallback both deliver bytes in the console **input** code page; without
65001 they would feed GBK bytes to a frontend that parses UTF-8. A killed process leaves the
input code page set — the same known limitation as the prior implementation.

`_O_U8TEXT` requires UCRT (MSVC 2015+ / clang-cl); on the legacy msvcrt (MinGW default)
`_setmode` fails and output silently falls back to the previous behaviour. On POSIX the
function is a no-op (the terminal is a byte stream; encoding is the locale's concern).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| `wmain` / `wWinMain` entry point | Changes the public entry signature of all four binaries; does not help any tooling or caller that expects a standard `main`; recovers argv but still leaves `fopen`/`_fullpath`/`_stat64` ANSI, so the path layer would still need the D1 wrappers anyway. |
| `/SUBSYSTEM:WINDOWS` + `WinMain` + `GetCommandLineW` | Requires switching the subsystem away from console, which changes process attachment to the console and complicates stdio setup; explicitly rejected as a needless restructure when `GetCommandLineW` works from an ordinary `main`. |
| Global **output** code-page switch (`SetConsoleOutputCP(65001)` + `atexit` restore) | The output code page is cross-process shared state: changing it pollutes the caller's shell display, cannot be restored if the process crashes or is killed, and Windows 7's 65001 output code page has historical rendering bugs. `_O_U8TEXT`'s `WriteConsoleW` path yields the same display result per-stream without touching the code page. (The **input** code-page switch `SetConsoleCP(65001)` is retained — see D3 — because the raw `ReadFile`/`fgets` console paths have no stream-mode equivalent.) |
| Transcode source content on read / `db` operands | Violates the byte-oriented model: `db "好的"` in a UTF-8 source must emit the UTF-8 bytes verbatim. Re-encoding source or string operands would silently change emitted bytes and break round-trip fidelity. |
| `_O_U16TEXT` (UTF-16 stream mode) | Forces the program to write UTF-16 wide strings to stdout, which contradicts the internal UTF-8 invariant and would still need a UTF-8→UTF-16 conversion at every write site rather than once at the boundary. |

## 4. Consequences

**Positive**

- Non-ASCII (CJK etc.) source paths, `--include`/`-I`/output paths, archive members, and
  command-line arguments survive on a 936 system, on Windows 7 and 10/11 alike.
- `db "好的"` from a UTF-8 source emits the UTF-8 bytes unchanged — no content transcoding.
- Redirected/pipe output remains byte-exact UTF-8 (scripts and golden files are unaffected),
  while interactive console output renders correctly on a 936 terminal.
- The output code page is never modified; the only global change is the input code page, which
  is restored on normal exit. (A killed process leaves only the input code page set.)
- All transcoding is confined to `compat.c`, making the platform boundary auditable in one file.

**Negative**

- `_O_U8TEXT` is UCRT-only: on MinGW's legacy msvcrt the console path silently falls back to
  the old (mojibake-on-936) behaviour, so Windows console correctness is not uniform across
  every toolchain. (The MSVC build — the project's primary and CI baseline — is unaffected.)
- The input code page is still changed globally (`SetConsoleCP`), restored only on normal exit;
  a hard-killed interactive session leaves it set (inherited limitation of the raw `ReadFile`
  input path).
- `tatum_argv_utf8` allocates a second argv array on Windows (an extra copy per process); the
  `CommandLineToArgvW`/`LocalFree` dependency adds `shell32` to the Windows link line.
- Two more concepts to keep straight (`fopen_utf8` vs `fopen`, `tatum_argv_utf8` vs raw
  `argv`); a future editor that re-introduces a bare `fopen` or `_fullpath` silently reopens
  the bug on Windows only, where it is the hardest to catch in CI.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A new bare `fopen`, `_fullpath`, `_stat64`, or a `*A`-suffix Win32 path call appears in
  `src/` (grep for `\bfopen\(` / `_fullpath` / `_stat64` / `CP_ACP` / `CreateFileA` /
  `MoveFileA` etc. should stay empty outside `compat.c`).
- The project drops Windows 7 support, at which point a UTF-8 ACP (`setlocale` /
  manifest `activeCodePage`) becomes a viable simpler alternative to the D2/D3 boundary work.
- A new executable entry point is added without routing its argv through `tatum_argv_utf8`.
- MinGW becomes a supported Windows build target (the `_O_U8TEXT` fallback in D3 must then be
  revisited, since legacy msvcrt leaves 936 consoles mis-decoded).

## 6. Basis

- `src/compat.h` / `src/compat.c` — the single transcoding boundary.
- `src/console.c` / `src/console.h` — `_O_U8TEXT` stream-mode rationale.
- `src/main.c`, `src/link/link_main.c`, `src/ar/ar_main.c`, `src/dbg.c` — entry wrappers.
- `src/CMakeLists.txt` — `shell32` link dependency for `CommandLineToArgvW`.
- `tests/unit/CMakeLists.txt` — `test_config` compiles `compat.c` directly.
