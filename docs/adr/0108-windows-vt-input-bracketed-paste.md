---
title: Switching Windows raw input to a VT byte stream to support bracketed paste
adr_id: ADR-0108
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0108 Switching Windows raw input to a VT byte stream to support bracketed paste

- **Status**: Accepted (2026-11-28; after reviewing the draft the user chose "Accept the ADR + Confirm the card and start"; implementation conclusion in §9)
- **Date**: 2026-11-28
- **Scope**: `src/lineedit.c` (Windows platform input layer, shared byte parser, mode save/restore), `tests/unit/test_lineedit.c` (byte-stream injection cases), `docs/reference/tatum-dbg.md` §9, `.ai/bug-log.md` (BUG-028), status and log
- **Related**: ADR-0104 (raw line editor, `ReadConsoleInputW` was the choice then), TC-143 / BUG-028, INV-01 (spec/implementation/tests agree), INV-05 (zero third-party dependencies)

## 1. Problem

BUG-028: pasting 3 lines of assembly into `tatum-dbg`'s `A` mode in a real Windows terminal (Windows Terminal / pwsh) submits the three lines one by one, with the first two already executed. POSIX is unaffected.

`le_term_init()` already writes `ESC[?2004h` to stdout to request bracketed paste, but the Windows side reads `KEY_EVENT` with `ReadConsoleInputW` and never sets `ENABLE_VIRTUAL_TERMINAL_INPUT` on the input handle. Pasted content arrives as per-character `KEY_EVENT`s, newlines are ordinary `VK_RETURN`s, and `g_paste` is always false, so every line immediately triggers `LE_KEY_ENTER`.

This is not a matcher bug: `ESC_TABLE` already has `[200~` / `[201~`, and the POSIX branch receives them as a byte stream; the Windows platform layer simply never has that byte stream.

## 2. Evidence (investigation, no code changed)

1. `src/lineedit.c`: `le_term_init()` only changes `LINE_INPUT | ECHO_INPUT |
   PROCESSED_INPUT`, without `ENABLE_VIRTUAL_TERMINAL_INPUT`;
   `le_read_key()`'s Windows branch reads only `INPUT_RECORD` and tries `esc_feed()` only for `ch == 0x1B`.
2. Microsoft Learn "High-Level console modes" and "SetConsoleMode": `ENABLE_VIRTUAL_TERMINAL_INPUT` (`0x0200`) makes the virtual-terminal engine convert user input into console VT sequences, which applications can obtain via `ReadFile` / `ReadConsole`.
3. microsoft/terminal PR #15155 (2023-04-26): ConHost adds bracketed paste, but "only applies when VT input mode is enabled", and explicitly filters ESC characters to prevent bypassing the brackets—i.e., the native input-record path cannot get `ESC[200~`.
4. zellij PR #5335 provides a similar measurement: on the native `INPUT_RECORD` / crossterm `ReadConsoleInput` path, bracketed-paste sequences are invisible and multi-line pastes execute line by line; after switching to the VT byte path, applications such as WSL bash and vim correctly receive multi-line pastes.
5. Conclusion: **adding only `ENABLE_VIRTUAL_TERMINAL_INPUT` while still reading `KEY_EVENT` will not fix it**; obtaining the bracket markers requires switching the read channel.

## 3. Decisions

Add a **VT byte input path** to the Windows raw line-editing path, and extract the byte-level parser already present on POSIX into one copy shared by both platforms:

1. `le_term_init()` (Windows): save the original input mode and enter the VT path when `ENABLE_VIRTUAL_TERMINAL_INPUT` can be set successfully; on failure keep the existing native `ReadConsoleInputW` path. Still send `ESC[?2004h`, and on exit restore the original mode and send `ESC[?2004l` (following ADR-0104's cleanup protocol).
2. Add a platform-neutral byte-stream read function: input comes from a "read several bytes at once" callback, reusing the existing `EscMatcher`, `ESC_TABLE`, UTF-8 decoding, Ctrl-key and `ENTER` criteria. POSIX's `read(STDIN_FILENO, …)` and Windows VT's `ReadFile(CONIN$)` both feed the same function; **no second "which bytes are paste markers" criterion is maintained**. (The original text required "POSIX behavior byte-for-byte unchanged"; implementation found and fixed an old non-ASCII decoding defect, with the exception and reasoning in §9.2 item 1.)
3. The Windows native fallback path stays as is: terminals without VT input support can still edit single lines normally, but multi-line paste still submits line by line, registered honestly per BUG-028 without timing/clipboard guessing as a remedy.
4. The public interface is unchanged: the signatures of `LeKey` / `LeEvent` / `le_read_line()`, diagnostic codes, CLI options, config keys and artifact bytes are all unchanged; no new runtime dependency (only Win32 and the C11 standard library).
5. Change level: **L2** (changes interactive input behavior, requiring an ADR and task card), but it does not touch the `AGENTS.md` red lines or architectural invariants, so not L3; if probes show the public contract must change, immediately escalate to L3 and re-request approval.

## 4. Alternatives and rejections

- **Only add the VT input flag and keep reading `KEY_EVENT`**: evidence §2.3/§2.4 shows markers are filtered or simply not delivered on the native path; it has the lowest implementation complexity but is very likely ineffective, and would mistake "the flag looks set" for fixed.
- **Monitor high-speed consecutive key presses and sample the clipboard to synthesize paste events**: not introduced. Normal fast manual typing would be misdetected, and clipboard contents may differ from the paste moment; BUG-028 already explicitly rejects such timing guesses.
- **Keep documenting workarounds only (paste line by line / write to a file and assemble with `tatum`)**: kept as the current workaround, but not as the fix; multi-line paste is basic usability for A mode.
- **Rewrite the input layer uniformly across all platforms**: POSIX is already a byte stream and only needs the shared parser extracted; rewriting POSIX behavior for "formal uniformity" would add a regression surface with no benefit.

## 5. Negative consequences and risks

- Windows input semantics change with the path switch: arrows/Home/End/Delete are ESC sequences on the VT path, and how Ctrl keys appear in the byte stream needs measurement; any inconsistency with existing key behavior counts as a regression and must be caught by TC-143's real-terminal list.
- Terminals without `ENABLE_VIRTUAL_TERMINAL_INPUT` support still lack bracketed paste; the reference manual must spell out the capability split and must not promise "full Windows support". **Measurement correction (2026-11-28T23:22)**: old conhost accepts the flag and a 3-line paste is queued by line, so the fallback path has no triggerable terminal on this machine; the code and registration notes are kept.
- `ReadFile` and `ReadConsoleInputW` have different blocking/error semantics; the VT path must correctly preserve EOF/error returns and must not treat a read failure as an empty-line submission.
- Pipes, `--color=never`, `NO_COLOR` and `TERM=dumb` still go through `fgets`, and this decision does not change that path's zero-`ESC` contract.
- Machine-side CTest cannot cover the generation of paste markers by a real terminal; acceptance must include user confirmation.

## 6. Verification strategy

- Machine side: inject fixed byte streams into the shared byte parser and assert the `LE_KEY_*` sequence and `g_paste` state (a `VK_RETURN` inside `ESC[200~` becomes `\n`, submission resumes after `ESC[201~`), plus UTF-8 Chinese characters and arrow-key sequences; the full Debug/Release CTest and goldens are byte-for-byte unchanged.
- Real-terminal side (user confirmation): run a 3-line paste once each in Windows Terminal and old conhost; then rerun TC-143 list items 2/3/5/7/8 and the `--color=never` fallback, recording terminal names and versions. Any regression stops the merge.
- No browser or third-party terminal automation dependency is introduced (INV-05).

## 7. Revisit triggers

- Any key regression appears in TC-152's real-terminal matrix, or paste is still submitted line by line;
- A terminal claims VT input support but `ReadFile` receives no bracket markers;
- ADR-0104's `LeKey`/redraw contract is replaced by later changes;
- The VT path needs to be exposed as a CLI/config option (re-evaluate as L2/L3 then).

## 8. Current status

`Accepted` (2026-11-28); implementation conclusion in §9. Task card TC-152 is `Confirmed` and landed. In the real-terminal matrix, **the 3-line paste has been confirmed passing in both Windows Terminal and old conhost** (2026-11-28T23:17 and 23:22: paste is no longer submitted line by line, and both queue by line—conhost also accepts `ENABLE_VIRTUAL_TERMINAL_INPUT`); rerunning TC-143 list items 2/3/5/7/8 is still an **open item**.

## 9. Implementation conclusion

### 9.1 What landed

- `src/lineedit.c`: extracted `le_read_key_stream(LeKey *, LeByteReader, void *)` as the **only** byte-level parsing implementation (ESC table, bracketed paste, UTF-8 decoding, ASCII control keys), with `le_input_reset()` clearing paste markers / half-finished ESC / half-finished UTF-8 / the pushback queue. POSIX's `le_read_key()` becomes two lines: "`stdin` byte source + the shared parser"; the Windows native implementation is renamed `read_key_native()`, and `le_read_key()` dispatches on `g_vt_input`.
- `le_term_init()` (Windows): first try `SetConsoleMode(mode | ENABLE_VIRTUAL_TERMINAL_INPUT)` and set `g_vt_input = true` on success; on failure try `mode` without the flag; only if both fail return false. `ENABLE_VIRTUAL_TERMINAL_INPUT` is not defined in old SDKs, so the file provides a fallback macro `0x0200`. `le_restore()` still restores the whole saved `g_saved_mode` from entry, so the VT flag is withdrawn with it.
- The header gains two platform-layer declarations (`LeByteReader` / `le_input_reset()` / `le_read_key_stream()`). **The signatures of `LeKey` / `LeEvent` / `le_read_line()`, the CLI, diagnostic codes, config keys and artifact bytes are all unchanged**; what is added is an internal entry shared by the three platforms and does not constitute an expansion of the external contract (INV-01 criterion: spec and implementation agree, with no new promises).

### 9.2 Deviations from the design (three, all recorded in the card)

1. **POSIX is not "byte-for-byte unchanged"**: extracting the implementation exposed a UTF-8 assembly defect that shifted by one bit width (decoding the CJK character U+4E2D as 0x4000E2D), so non-ASCII code points had always landed as 4-byte invalid UTF-8 on POSIX. §3.2 originally said "keep POSIX behavior byte-for-byte unchanged"; in practice it was fixed as a bug, registered as BUG-029. **This is the only behavior change, and it is in the right direction**; the byte-to-key mapping for ASCII and ESC sequences is unchanged.
2. **Windows Ctrl-Z stays as EOF**: the shared parser maps `0x1A` to `LE_KEY_EOF` under `#if defined(_WIN32)` (the native path's habit from ADR-0104 D8), while on POSIX that byte remains unbound. The trade-off is "one implementation + one compile-time branch" rather than adding a capability bit to `LeByteReader`—the latter would leak platform differences into the callback contract.
3. **`ReadFile` failures are not retried**: `vt_byte_reader()` returns −1 directly on any read failure, and `le_read_line()` takes the EOF exit, avoiding treating a failure as an empty-line submission (§5's hard requirement). `ERROR_OPERATION_ABORTED` is also handled as −1, with no retry loop.

### 9.3 Verification

- Red phase: `tests/unit/test_lineedit.c` wrote the cases first with an empty stub implementation, reporting `45 of 160 checks failed` (`temp/build152-red.log` and the run output).
- Green phase: `test_lineedit` **170 checks passed** (two new: `\r`/`\n` inside a bracketed paste land as characters and the same CR resumes ENTER after `ESC[201~`; UTF-8 widths for é / U+4E2D / 😀). The full Debug / Release CTest each **283/283**, with goldens and artifact bytes unchanged; the three documentation gates (`check_docs` / `gen_test_docs --check` / `doc_version --check`) all green. Real-terminal confirmations: Windows Terminal 3-line paste passed (2026-11-28T23:17); old conhost also takes the VT path and queues a 3-line paste by line (2026-11-28T23:22); the TC-143 list rerun is still empty (§8).

