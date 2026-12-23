---
title: tatum-dbg Command Manual (Interactive Assembly Frontend)
doc_id: REF-DBG
version: 0.26
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
source_of_truth: false
---

# tatum-dbg Command Manual

> Decisions and rationale: [ADR-0052](../adr/0052-interactive-assembler-frontend.md); build and artifacts: [`operations.md`](../operations.md) §2/§4; language-side statement syntax: [`syntax-v0.1.md`](../syntax-v0.1.md) (`tatum-dbg` consumes only statements from the lang front end, not `%`-prefixed macros).

`tatum-dbg` is the interactive front end of `tatum`: enter it, type `A`, feed assembly statements line by line, and each line immediately echoes "address bytes source". It performs **assembly, dumping and disassembly** (`U`), but does not execute code.

## 1. Startup

```sh
tatum-dbg                      # defaults to bits 16, org 0x100 (DOS DEBUG style)
tatum-dbg -b 64                # 64-bit
tatum-dbg -b 32 --org 0x400    # 32-bit, origin 0x400
```

| Option | Meaning |
| --- | --- |
| `-b, --bits <16\|32\|64>` | Initial bit width, decimal (default `16`) |
| `-o, --org <addr>` | Initial origin, hexadecimal (default `0x100`) |
| `--color <auto\|always\|never>` | Color mode (default `auto`, see §8) |
| `--theme <file>` | Read the color theme from the given file (default `./tatum-theme.jsonc`) |
| `--no-theme` | Do not read the default theme file; use the built-in palette |
| `--show-colors` | Print the effective colors (JSONC, usable as a config template) and exit |
| `-h, --help` | Print usage and exit |
| `-V, --version` | Print version and exit |

After startup it prints one status line:

```
tatum-dbg 0.1.0 (bits 16, org 0x100)
```

Commands can be typed at the terminal or piped in from standard input (for scripts and tests). **The prompt appears only when both standard input and standard output are terminals**; with piped input the output is pure results.

## 2. Commands

| Command | Semantics |
| --- | --- |
| `A` | Enter assembly mode; an empty line returns to command mode |
| `D [addr [len]]` | Hex dump, 16 bytes per line with an ASCII column; defaults to origin through end of image |
| `O [addr]` | Echo the origin with no argument; set the origin (hexadecimal) with an argument |
| `B [16\|32\|64]` | Echo the bit width with no argument; set the bit width with an argument |
| `W [file]` | Write the current image as a flat binary, default `tatum-dbg.bin` |
| `U [addr [n]]` | Disassemble, see §4.1; defaults to 8 instructions from the last `U`/`A` position |
| `R [reg[=value]]` | Show the register set or read/write a single register, see §4.2 |
| `T [n]` | Single-step 1–1000 instructions (default 1), see §4.2 |
| `E addr byte [byte ...]` | Write execution memory from hexadecimal bytes, see §4.2 |
| `P [addr \| -addr \| *]` | List/add/delete/clear persistent breakpoints, see §4.2 |
| `F [flag[=0\|1]]` | List the 9 flags symbolically, or set/clear one, see §4.2 |
| `G [addr [bp ...]]` | Run continuously until HLT or a breakpoint (including persistent ones), see §4.2 |
| `C [addr expr \| -addr \| *]` | List/add/delete/clear conditional breakpoints, see §4.4 |
| `M [addr \| -addr \| *]` | List/add/delete/clear write-only watchpoints, see §4.4 |
| `Q` | Quit (end of standard input quits too, exit code 0) |
| `?` | Command table |

Addresses, lengths and the count for `U` are parsed as **hexadecimal** (an `0x` prefix is allowed); `B`'s bit width is decimal (`b 16` is 16 bits, not `0x16`); register names for `R` are case-insensitive, and the value in `R reg=value` is hexadecimal.

## 3. Assembly Mode

Type `a` in command mode to enter assembly mode, then enter:

```
mov ax, 0x1234
int 0x21
```

Each line echoes on Enter (below is actual output):

```
0100  B8 34 12                 mov ax, 0x1234
0103  CD 21                    int 0x21
```

The assembly-mode prompt is **the address of the next statement** (`0105` is followed by a blank line, returning to command mode); with piped input the prompt is not printed. The address column is 4 wide in 16-bit mode and 8 in 32/64-bit mode; a line holds at most 8 bytes, the hex column is 23 characters wide followed by two spaces and the source.

Rules:

- One line may contain several statements separated by `;`; bytes echo statement by statement, and the source column appears only on the first one.
- **A label can be referenced backwards from later lines** (`l1: nop` followed by `jmp l1` takes the shortest form); forward references within the same line also work (`jmp l1; l1: ret`). **Cross-line forward references do not**: at commit time the target does not exist yet, so it reports `undefined symbol l1` and rolls the line back — the same behavior as DOS DEBUG.
- A failing line is **rolled back** (the diagnostic goes to stderr, e.g. `<dbg>:1:9: error[AS023]: value 74565
  out of range for mov`), the session stays at the state of the last successful line, and you can keep typing.
- `bits` / `org` / `section` cannot be written in assembly mode: the first two use the `B` / `O` commands, and `section` is outside this tool's scope (it assembles with flat-binary semantics only).
- Session source is capped at 1 MiB; new lines are rejected beyond that.

Every commit reassembles the whole session, so the guarantee that "a later line does not change the bytes already echoed for an earlier line" is deliberate — only forward-referencing lines have displacement recomputation issues, and those are rejected anyway.

## 4. Dumping, Disassembly and Writing to Disk

```
-d 100 10
0100  B8 34 12 CD 21 90 90 90 90 90 90 90 90 90 90 90  .4.!............
```

- `D` dumps from the origin to the end of the image by default; `D <addr>` from that address to the end; `D <addr> <len>` specifies a length (anything past the image is truncated automatically).
- An address outside the image reports `address 0x... is outside the image`; the session does not exit.
- `W out.bin` writes a flat binary and echoes `wrote N bytes to out.bin`.

### 4.1 Disassembly (`U`)

```
-u 103 2
0103  CD 21                    int 0x21
0105  90                       nop
```

- The layout matches `A`-mode echo exactly: `address  bytes  text`, with lines continued 8 bytes at a time when there are more than 8.
- Cursor: after `A` the cursor sits at **the start of that block**, so running `U` right after `A` shows what was just written; a bare `U` advances to the end of its last instruction each time, so you can keep walking forward.
- `U <addr>` sets the start; `U <addr> <n>` also sets the count (hexadecimal).
- An address outside the image reports `address 0x... is outside the image`; the session does not exit.
- Unrecognized bytes are listed as `db 0xXX` rather than silently skipped; 64-bit RIP-relative lines carry a trailing `; rip-rel` — the source language has no `rip` register, so such encodings can only arise from symbols and **cannot be reassembled into the same bytes in the session** (ADR-0053 D4).
- The disassembler shares the same rendering function and the same [`insns.dat`](../design-insn-tables.md) as `tatum --disasm`; coverage is in [`design-disassembler.md`](../design-disassembler.md) §7: the legacy map, VEX (`C4`/`C5`) and EVEX (`62`) batches are all implemented; the first batch's 131 defects were cleared by TC-066, and the 12 rows still failing full round-trip are **limits of textual expressiveness** (immediate selection, `rip-rel`, cpu-gating ambiguity), itemized per class in §8.1 of the same document — they look like decoding errors but are in fact "a different one of several synonymous encodings was chosen".

### 4.2 Execution (`R` / `T`)

Offline interpreted execution authorized by ADR-0112; design and whitelist in [`design-execution-engine.md`](../design-execution-engine.md). This batch executes only the **16-bit integer subset**: `MOV`/`ADD`/`SUB`/`CMP`/`INC`/`DEC`/`JMP`/`Jcc`/ `CALL`/`RET`/`PUSH`/`POP`/`NOP`/`HLT`, with 16-bit ModRM addressing (disp8/disp16 included, no SIB/REX/prefixes).

```
-r
AX=0000 CX=0000 DX=0000 BX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0100 FLAGS=0000
CS=0000 DS=0000 ES=0000 SS=0000
-r ax=1234
AX=1234
-t
0100  B8 34 12                 mov ax, 0x1234
AX=1234 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0103 FLAGS=0000
```

- After every successful `A` the image is loaded into 64 KiB of flat memory and the CPU returns to its initial values (`IP=org`, `SP=FFFE`, all segment registers 0); switching with `O`/`B` reloads the same way.
- `T` executes first, then shows the instruction just executed in `U` layout plus a register summary; after `HLT` the CPU halts and further `T` reports `DB012`.
- Instructions outside the whitelist, an instruction past the image, and non-16-bit modes all report `DB012`, with IP, registers, flags and memory **all unchanged** (`U` still displays those bytes fine: it answers "what is this", while `T` answers "can it run").
- `G [addr [bp ...]]` runs continuously from `addr` (default: current IP), stops at a breakpoint address **before executing** that instruction, printing the disassembly there, the register summary and `breakpoint at …`; on `HLT` it prints the instruction before the halt and `halted`. Beyond 1,000,000 steps it reports `DB013` and preserves the current CPU state, so an infinite loop cannot wedge the session.
- Since TC-160 `T`/`G` also execute the 32/64-bit integer subset: REX.W, R8–R15, SIB/disp32, imm32 sign extension, width-correct stack (64-bit `push`/`pop`/`call`/`ret` are always 8 bytes). The prefixes `67`/`LOCK`/`REP` are unsupported and report `DB012`; in 64-bit mode `R` additionally shows R8–R15.
- Invalid register names, invalid addresses or invalid values report `DB004`; vectors, system I/O, JIT and the full address space are outside the authorization (`design-execution-engine.md` §10).

### 4.3 Memory, Breakpoints and Flags (ADR-0113)

```
-e 100 90 f4
-d 100 2
0100  90 F4                       ..
-p 103
breakpoint added: 0103
-f zf=1
ZF=1
-f
CF=0 PF=0 AF=0 ZF=1 SF=0 TF=0 IF=0 DF=0 OF=0
```

- **`D` now dumps execution memory** (the same 64 KiB image that `T`/`G` read and write), not the byte copy from assembly time. Before anything runs the two are identical, so existing output is unchanged; after `push`/ `pop`/memory writes, `D` shows the modifications. A bare `D` still dumps from the origin to the end of the image; an explicit `addr` is relaxed to the whole 64 KiB (previously only `org..org+image.len`), and anything above 0xFFFF reports `DB005`.
- **`E addr byte [byte ...]`** writes execution memory from hexadecimal bytes (both address and bytes accept an `0x` prefix). All bytes are parsed before anything is written; if any is invalid the whole command is a no-op and reports `DB004`; an address beyond 64 KiB reports `DB005`. `E` does not write the assembly image, so the next `A`/`B`/`O` reassembly overwrites what it wrote.
- **`P`** manages persistent breakpoints: no argument lists them (empty prints `breakpoints: (none)`), `P addr` adds, `P -addr` deletes, `P *` clears; the cap is 8 and duplicate adds are idempotent. Breakpoints are a session property and survive `A`/`B`/`O` reassembly. `G` uses the persistent breakpoints automatically when no explicit bp arguments are given; explicitly given bps apply only to that run, are deduplicated when merged, and are not written back to the persistent table.
- **`F`** with no argument lists CF/PF/AF/ZF/SF/TF/IF/DF/OF symbolically; `F flag=0|1` sets/clears a single flag (only 0/1 allowed), and an invalid flag name or value reports `DB004`. `R FLAGS=xxxx` can still write the whole flags register.
- `W` still writes the assembly image, not the post-execution memory snapshot.

### 4.4 Conditional Breakpoints and Write-Only Watchpoints (ADR-0114)

```
a
mov ax, 1
mov ax, 0x1234
jmp 0x103
hlt

c 103 ax=1234
g
breakpoint at 0103 (ax=1234)
```

- `C <addr> <expr>` is evaluated when the address is hit and **stops only if true**, printing `breakpoint at XXXX (<expr source text>)`. `<expr>` is a single comparison `lhs op rhs`: either side may be a register name (the same name table as `R`), one of the 9 flag names, `byte[<hex addr>]` or a hexadecimal immediate; `op` supports `=`, `!=`, `<`, `>`, `<=`, `>=`, compared as unsigned 64-bit. At evaluation time the instruction at that address **has not executed yet**, so what is read is the state after the previous instruction. An invalid expression reports `DB004`.
- `C` with no argument lists, `C -addr` deletes, `C *` clears; the cap is 8, and like `P` it is a session property that survives `A`/`B`/`O` reassembly. Re-adding the same address is idempotent (the first condition is kept).
- `M [addr | -addr | *]` manages **write-only watchpoints** (cap 8): each step of `G` takes a byte snapshot of the watched address before and after `exec_step()`, and stops as soon as the value changes, printing `watchpoint at XXXX` (XXXX is the watched address). Reading memory does not trigger it.
- **Inherent limitations**: multiple writes to the same address within one instruction report only the net change; writing the original value back (write A, then write A again) is not detected. Read watchpoints would require the executor to expose access records or callback hooks, which lies within ADR-0112's authorization boundary and is evaluated separately (ADR-0114 §2 D3).

## 5. Relationship to `tatum`

| Scenario | What to use |
| --- | --- |
| Probe what bytes a given instruction assembles to | `tatum-dbg`'s `A` mode |
| Compile a complete source file | `tatum` (default `--syntax=tatum`; `--syntax=nasm`: `%` preprocessor + assembly) |
| Need a listing, symbol table or cross-reference | `tatum -l` |
| Need an ELF/COFF/Mach-O object file | `tatum -f` |

`tatum-dbg` links only `tatum_core` and writes no temporary files; `W` is the only write-to-disk action.

## 6. Exit Codes and Diagnostic Shapes

| Exit code | Meaning |
| --- | --- |
| `0` | Normal termination (`Q` or end of standard input), including sessions in which some lines were rolled back |
| `2` | Command-line usage error (invalid option, invalid bit width, invalid origin, extra positional argument) |

In-session errors (assembly errors, bad command arguments, unknown commands) do not change the exit code — the interactive tool does not treat "a failed probe" as a program failure.

Diagnostics come in two shapes, both carrying codes (`docs/diagnostics.md`):

| Shape | Example | When it is used |
| --- | --- | --- |
| With session coordinates | `<dbg>:1:9: error[AS023]: value 74565 out of range for mov` | An error in the statement itself; the coordinate is the **session statement index** (not a disk line number) |
| Tool level | `tatum-dbg: error[DB008]: unknown command 'x'; type ? for help` | Startup arguments, command arguments, write failures — none of which correspond to any statement |

The tool-level `DB` codes: `DB001` line too long, `DB002` session source full, `DB003` wrote a pseudo-instruction such as `bits`/`org`, `DB004` invalid command argument, `DB005` address out of range, `DB006` file write failed, `DB007` invalid startup option, `DB008` unknown command, `DB009` invalid theme file — these nine are `error`s and therefore cannot be suppressed (the interactive session has no configuration entry point either). There are two more `warning`s: `DB010` (color requested but the terminal lacks ANSI support, falling back to monochrome) and `DB011` (paste exceeded 256 lines, the excess was dropped). A `warning` means "the session remains usable", but `tatum-dbg` has no suppression entry point such as `-w`, so both are always printed.

Tool-level messages may also appear during `parse_args` (`-b 12`), when no session context exists yet — which is why the prefix is always `tatum-dbg:` rather than the batch tool's `tatum:`.

## 7. Known Limitations

- Execution covers only the integer subset of `R`/`T`/`G` (ADR-0112 / §4.2): 16-bit is complete, 32/64-bit is the REX/SIB integer subset; vectors, system I/O, JIT and the full address space are not authorized.
- `U` covers the legacy map, VEX and EVEX (all three P12 batches have landed). Three categories still degrade to `db`: `WIG` instructions carrying `W1` (the data table compares `W` strictly as part of the form), legal encodings tatum itself cannot produce (such as MOFFS-64), and cases where "one text corresponds to two encodings" and reassembly can only reach the one the default cpu would pick (such as the EVEX form of `vfmadd132ss`); the reasons are in [`design-disassembler.md`](../design-disassembler.md) §8.
- Cross-line forward references are unavailable (§3).
- Bit width is limited to `16`/`32`/`64`; there is no in-session capability switching beyond `cpu` (`cpu` can be written as an ordinary statement, and it is reassembled with the session source).
- Flat-binary semantics only; object formats, relocations and `section` are all out of scope.
- Single-line editing: no multi-line editing, no syntax completion, no vi key bindings (the review trigger in ADR-0104 §5).
- History lives only in memory (cap 100) and is not persisted: writing it to disk would leave the paths you typed on disk.
- Continuation segments after soft-wrapping an over-wide line are shown as plain text (not re-classified), so the tail of a long comment is dimmer than its first segment.
- On Windows, bracketed-paste markers depend on the terminal delivering them as literal ESC sequences into the key stream. Both Windows Terminal and the legacy conhost have been measured to emit them (the latter also honors `ENABLE_VIRTUAL_TERMINAL_INPUT`); only a terminal that both rejects that input flag and emits no markers falls back to per-line commit — the same behavior as line mode, with no regression (ADR-0104 D4 documents this as the worst case).
- Live highlighting is active only when both `stdin`/`stdout` are terminals and color detection is on; pipes, redirection, `--color=never` and `NO_COLOR` all fall back to line mode, with output byte-for-byte identical to the pre-color version (§9).

## 8. Coloring and Themes

### 8.1 Switching

`auto` (the default) decides per stream: `stdout`/`stderr` each check isatty, `TERM=dumb` and the Windows console's VT capability; if any condition fails it falls back to plain text. Pipes, redirection and CI output are therefore **byte-for-byte identical** to before and never carry `ESC`.

Priority (high to low): the explicit `--color` value → the theme file's `"color"` → `NO_COLOR` (present and non-empty disables) → `CLICOLOR_FORCE` (non-empty and not `"0"` enables) → `TERM=dumb` → isatty + VT.

`always` is for tests and redirection (it emits SGR even when not a terminal); if the target stream is a Windows console but VT enabling fails, it falls back to monochrome and emits a `DB010`.

### 8.2 Roles and Defaults

| Role | Default SGR | What it covers |
| --- | --- | --- |
| `prompt` | `1;32` | Program name in the status line, command-mode `- `, the `A`-mode address prompt |
| `address` | `90` | Address column of `A`/`D`/`U` |
| `bytes` | empty | Hex byte column (uncolored by default) |
| `ascii` | `90` | ASCII column of `D` |
| `mnemonic` | `1;94` | Instruction mnemonics, including `rep`/`lock` prefixes |
| `register` | `36` | Registers (including `k1`/`zmm0`/`cr0`) |
| `immediate` | `35` | Numeric literals and the `{1to16}` count |
| `keyword` | `1;34` | `bits`/`org`/`section`/data pseudo-instructions/width words/`#` meta prefix |
| `label` | `33` | Label definitions and references, `.local` |
| `string` | `32` | `'...'` / `"..."` |
| `comment` | `2` | `//`, `/* */`, the trailing `; rip-rel` of `U` lines |
| `punct` | empty | Punctuation and operators (uncolored by default) |
| `command` | `1;36` | Command words in the command table, `O`/`B`/`W` echoes |
| `error` | `1;31` | The `error` label of diagnostics |
| `warning` | `1;33` | The `warning` label of diagnostics |
| `note` | `1;36` | The `note` label of diagnostics |
| `code` | `2` | Diagnostic codes `[DB009]` |
| `hint` | `90` | Interactive hints: the leading `1/3` of a queued paste line (ADR-0110) |

An empty string means that role is uncolored. Values accept only SGR parameters (`[0-9;]`, at most 31 characters, not starting or ending with `;`, no `;;`), so `38;5;214` or `38;2;1;2;3` can be written but `ESC` cannot — a deliberate injection guard.

`mnemonic` defaults to `1;94` (bold bright blue) rather than bold alone: most terminals render "bold only" as bold in the same color, which is indistinguishable from the default foreground and therefore uncolored in effect (ADR-0103 §7). Against `keyword`'s `1;34` it is the same hue at a different brightness, and does not depend on the terminal supporting bold.

### 8.3 Theme File

`./tatum-theme.jsonc` (shared with `tatum`, independent of `tatum.jsonc`):

```jsonc
{
  // auto | always | never
  "color": "auto",

  // Tab stop width (1..16, default 4); the only numeric key, unquoted
  "tab": 4,

  "register": "36;1",
  "immediate": "38;5;214",
  "comment": "90",
  "bytes": ""            // explicitly uncolored
}
```

Write only the keys you want to override; the rest use built-in defaults. All values except `tab` are quoted SGR strings; `tab` is the only numeric key (`"tab": "4"` is rejected). Unknown keys, duplicate keys, wrong value types, an invalid `color`, an invalid SGR, or an out-of-range `tab` all report `DB009` and **exit code 2** (the message includes `file:line`). A `--theme` file that does not exist is also `DB009`; a missing default file silently falls back to the built-in defaults. `--theme` and `--no-theme` are mutually exclusive.

`--show-colors` prints the **effective** colors (including the result of the command-line `--color`); the output can be saved directly as a theme file and passed back via `--theme`.

## 9. Line Editing and Live Highlighting

When both `stdin` and `stdout` are terminals and that stream's color detection is on, `tatum-dbg` turns off the terminal line discipline (on Windows `ENABLE_LINE_INPUT`/`ENABLE_ECHO_INPUT`, on POSIX `ICANON`/`ECHO`), reads keys one at a time and redraws the whole line itself — so **the half-typed line** is colored by role too (ADR-0104).

Windows has two input channels, and which one is used is decided by the outcome of a startup attempt (ADR-0108): terminals where `ENABLE_VIRTUAL_TERMINAL_INPUT` can be set use the **VT byte path** (`ReadFile` reads the console byte stream, sharing the same ESC/UTF-8/bracketed-paste criteria as POSIX); terminals where it fails fall back to the original `ReadConsoleInputW` **native key-event path**, where single-line editing still works but **bracketed-paste markers are unavailable** (the platform limitation in BUG-028, see "Layout and paste" below). Both paths share the same key table; only paste differs.

Keys:

| Key | Behavior |
| --- | --- |
| `←` `→` | Move one **character** left/right (by UTF-8 code point, never splitting one); `Ctrl-B` behaves like `←` |
| `Home` `End` / `Ctrl-A` `Ctrl-E` | Jump to start / end of line |
| `Backspace` / `Del` | Delete the character before / at the cursor |
| `Ctrl-K` / `Ctrl-U` | Delete to end / to start of line |
| `Ctrl-W` | Delete the previous word (skipping trailing whitespace, whitespace-delimited) |
| `Tab` | Advance to the next tab stop (4 columns by default, changeable via the theme's `"tab"`);
  what lands in the buffer is spaces, not `\t` |
| `Ctrl-L` | Clear the screen and redraw at the current width |
| `↑` `↓` | Browse the separate histories of **command mode** and `A` mode (cap 100, in memory) |
| `Ctrl-C` | Discard the current line and print a fresh prompt, **without exiting** |
| `Ctrl-D` | End the session on an empty line (`Ctrl-Z` also works on Windows); on a non-empty line, delete the character at the cursor |

Layout and paste:

- Cursor movement, deletion and wrapping all use display width: CJK, kana, hangul and full-width characters count as 2 columns, combining characters as 0; a wide character is never split across a column boundary — it wraps whole instead.
- When the terminal width is unavailable, assume 80 columns. The program inserts its own line breaks rather than relying on terminal soft wrap, so multi-line redraws return to the first line accurately.
- The tab width comes from the theme's `"tab"` (1..16, default 4) and is computed in **display columns**: a `Tab` at the start of a line fills 4 spaces, after `ab` it adds 2, and after `中` (2 columns) it also adds 2. What lands in the buffer is spaces rather than `\t`, so paste, history and `trim_line` all have exactly one form.
- With bracketed paste (`ESC[?2004h`) enabled, newlines inside pasted content are not treated as commits but as **line boundaries** (ADR-0109): the first line enters the buffer, the rest queue up, one `Enter` commits one line, the next is filled in automatically, and you press `Enter` again. Pasting three assembly lines into `A` mode is "paste once, press Enter three times", assembling each line verbatim; no line ever executes on its own. When two or more lines are pasted, a gray hint such as `1/3` appears at the start of the line (after the address prompt) — "current line / total lines" — incrementing with each commit and disappearing after the last one; committing that line (or cancelling with `Ctrl-C`) erases the hint, and committed lines keep no ordinal. The color comes from the theme's `hint` key (default `90` gray). Single-line pastes, self-typed lines and history lines recalled with `↑` do not show it; neither does a terminal so narrow that the prefix would consume the content area. Blank lines inside a paste are not queued — a single empty commit in `A` mode means leaving assembly. The queue is capped at 256 lines: excess lines are **dropped whole**, and the current line does not degrade into "merging with spaces" (ADR-0111); the first line remains pasted line 1 and enters the buffer, in paste order, and `tatum-dbg` immediately prints a `warning[DB011]` stating how many lines were dropped. `Ctrl-C` discards the current line and empties the queue, at which point the dropped count is no longer reported. **On Windows this holds only for the VT path**: the application requests bracketed paste from the terminal, but markers can only be obtained from the VT byte stream (ADR-0108). Both the legacy conhost and Windows Terminal have been measured to work (conhost also honors `ENABLE_VIRTUAL_TERMINAL_INPUT`, and a 3-line paste queues line by line there too); only terminals where the setup fails and the native path is used commit line by line — in that case paste line by line, or put the code in a file and assemble with `tatum -f <fmt> in.asm`. There is **no** "paste mode" switch here, and no relying on key timing or clipboard guessing to detect a paste.
- On exit (`Q`, `Ctrl-D`, read error) the terminal's original state is restored and bracketed paste is turned off; `atexit` adds another layer. **If this process terminates abnormally and leaves a shell with no echo, run `stty sane` (POSIX) or `reset` to recover**.

When the conditions are not met (pipe, redirection, `--color=never`, `NO_COLOR`, `TERM=dumb`, raw mode setup failed) everything falls back to `fgets` line mode: no prompt, no `ESC` at all, output byte-for-byte identical to the pre-color version. This degradation has no switch and needs none.

Windows cooked mode provides line editing and DOSKEY history via conhost (OpenConsole under Windows Terminal), so `↑`/`↓` may recall lines typed earlier; that is the console preprocessing input for `fgets`, not this program's history, and it emits no `ESC`. A POSIX cooked terminal usually hands arrow keys to the application verbatim, so under `fgets` you see bytes like `^[[A`/`^[[D`. The two sides behave differently and cannot be transposed onto each other (clarified in item 9 of the TC-143 list).

### 9.1 Chinese Text and Code Pages

The buffer always holds UTF-8 bytes: the Windows native path takes UTF-16 code units from `ReadConsoleInputW` and converts them to UTF-8; the VT path receives bytes like POSIX and decodes them as UTF-8 (VT mode delivers bytes in the console's **input** code page, and the switch in the next paragraph fixes it at UTF-8). **Mojibake can only arise on the echo side**: a Chinese Windows console defaults to code page 936 (GBK), and UTF-8 bytes interpreted as GBK turn into things like `涓`. So at startup the console's output code page (and input, when `stdin` is a console) is switched to UTF-8 and restored on exit (TC-147); redirected streams are not touched at all, so files still receive UTF-8 and open correctly in a UTF-8 editor.

This is also the precondition for "`; 中文注释 abc` displays correctly and its width counts as 2 columns" — if the code page is not UTF-8, the echo is mojibake and even a perfect width table has nothing to show.
