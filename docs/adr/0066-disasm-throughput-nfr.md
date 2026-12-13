---
title: "The disassembly-throughput criterion (NFR-08) and the rework of output-text generation"
adr_id: ADR-0066
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0066 The disassembly-throughput criterion (NFR-08) and the rework of output-text generation

- **Status**: Accepted (funnyddq chose "set a disassembly performance NFR, change `print_row`" in the "next step" card on 2026-11-22; adding an NFR item is L2, needing an ADR + task card per `process/change-control.md` §1, while the rework itself is byte-for-byte unchanged and thus L1)
- **Date**: 2026-11-22
- **Scope**: `docs/03-requirements.md` (new NFR-08), `docs/07-traceability.md` (NFR-08 row), `src/lang_disasm.c` (`lang_disasm_print_row`), `docs/design-disassembler.md` §8.8
- **Related**: ADR-0029 (precedent for the performance-conclusion stance), ADR-0053 (single data source), TC-097 (cost breakdown: `out` accounts for 74–91%), TC-090 (the previous performance close-out)

## 1. Background

`design-disassembler.md` §8.7 (TC-097) pinned down the `random` profile's bottleneck: **per-line output-text generation takes 74–91% of cycles**, with decoding only 9–27%. The cost consists of the **per-byte `snprintf`** in `lang_disasm_print_row()` (about 150–180 cycles per byte) and **three `fprintf` calls** (about 1300–1400 cycles of intercept for a 1-byte row).

Up to this point the performance conclusions were all "obtained for free": `03-requirements.md` has only NFR-07 (the assembly-side stance), and no item on the disassembly side. Without an item there is no criterion — whether to change, and how much is enough, can only rest on ad-hoc verbal agreement. **Set the criterion first, then touch the code**.

## 2. Decision

### D1 Add NFR-08: the disassembly-throughput stance (not a threshold)

> NFR-08 The disassembly-throughput conclusion is reproducible: judge only by `tools/bench_disasm.py`'s four profiles (`roundtrip`/`known-repeat`/`random`/`prefix-dense`) and the `--shapes` single-shape stance, on a Release binary, taking the median of each class, with **no CI timing threshold**; any related change requires **the disassembly text to be byte-for-byte unchanged**.

Three reasons, from the same source as NFR-07:

1. **Timing inevitably jitters on a shared machine** — running the same binary twice on this machine, `roundtrip` drifts between 4.4–4.7 MB/s and `random` between 3.1–3.4 MB/s. Hooking it into CTest means random red.
2. **The stance matters more than the number**: `MB/s` is polluted by "bytes/line" (§8.7: `random`'s 2.5 bytes/line inherently suffers), so the criterion must give both "lines/second" and "cycles/line", otherwise the next round will again mistake a stance difference for a performance difference.
3. **Byte invariance is a hard constraint**: the output text is a user-visible artifact, and existing byte-for-byte golden comparison already pins it down; any throughput change must pass it and must not "adjust the layout along the way".

### D2 This batch's target values (written into the task card, not the NFR)

The NFR gives only the stance; target values live in the task card and are updated per batch:

- `lang_disasm_print_row()`'s **`out` cycles/line ≤ 800** (1512–1775 before the rework);
- four-profile throughput **≥ 1.4×** (`roundtrip` 4.4 → ≥ 6.2 MB/s, `random` 3.1 → ≥ 4.4 MB/s; `known-repeat` and `prefix-dense` improve by the same order);
- **lines/second ≥ 2.0 M** (1.22–1.80 M before the rework).

The target is "≥1.4×" rather than "halved": with `out` halved, total cycles drop from ~2.0k to ~1.25k, theoretically 1.6×; 15% margin is left for "the fixed cost of text `strlen` and `fwrite`".

### D3 Rework `lang_disasm_print_row()`: hand-written concatenation + a single `fwrite`

- **Address column**: hand-written lowercase hex, zero-padded on the left to `digits` places (the equivalent of `%0*PRIx64`; an address never exceeds the bit width, so the column width cannot overflow);
- **Byte column**: a two-character lookup table (`"0123456789ABCDEF"`) written straight into the buffer, **saving up to 8 `snprintf` calls per instruction**;
- **One `fwrite` per whole line**: the three `fprintf` calls become one write, removing format-string parsing;
- **The `; rip-rel` suffix and the newline** go into the buffer too.

The buffer upper bound is computed from the worst case: address 16 + 2 + byte column 15×3 + 2 + text 192 + suffix 12
< 272, so a 320-byte stack buffer is used. Text is **bounded-copied** against `ins->text`'s 192 limit,
without relying on `strlen` (preventing a silent overrun if `text` ever stops being NUL-terminated).

**Landing corrected one assumption in D3 (version 0.2)**: it originally said "worst case 15 bytes", treating "an x86 instruction is ≤15 bytes" as a **row-length** upper bound. Measurement disproved it — a `db` degradation row merges the whole input into one line when prefixes are dense (`prefix-dense` 16 MiB becomes a single line), and a fixed-size buffer walked off the stack (`0xC0000409`, caught by `/GS`). Changing to **flushing the byte-column tail in chunks** left the byte sequence unchanged (§8.8 gives a hash comparison of a 50 MB single line). **Lesson: the upper bound of `len` can only come from `lang_disasm_one()`'s return contract, not from "an instruction is at most 15 bytes"**.

### D4 Do not change the stdout buffering strategy

§8.7 found that "writing to a device is 1.4× slower than writing to a file" (the CRT line-buffers non-disk handles). Do **not** use `setvbuf` to switch to full buffering: `tatum-dbg`'s `U` command and pipe usage both rely on **line-by-line timely visibility**, and full buffering would batch interactive echo until 4 KB, a behavioral regression. The cost is that the "pipe/terminal" path remains slower than files; **record it in the docs, do not treat it as a defect**.

### D5 Do not change the text, do not add switches

Bytes, spaces, case and column widths all stay as they are. No `--no-bytes`-style "less output for speed" option is added: that would turn "the stance" into "let users choose to see less information", which is scope creep.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Merge only the three `fprintf` calls into one `snprintf` + `fwrite` | The per-byte `snprintf` is the bulk (150–180 cycles per byte); saving only the intercept half does not reach D2's target |
| `setvbuf(stdout, …, _IOFBF)` for throughput | Breaks line-by-line visibility (`tatum-dbg` echo, pipe real-time-ness); a behavioral regression, not an optimization |
| Render whole lines in bulk with SIMD/lookup tables | Bytes per line ≤15 and the address is 16 hex digits, so vectorization has low benefit and high complexity; do the scalar version first and let the data speak |
| Move text generation into `lang_disasm_one()` | The disassembler itself must be able to "give only text without layout" (`tatum-dbg` and goldens share it); layout belongs to the exit |
| Cache the previous line's address/byte columns | Adjacent lines share no prefix, so the hit rate is extremely low; one more piece of state means one more source of error |
| Add an absolute numeric threshold for `NFR-08` (e.g. ≥5 MB/s) | Machine-dependent and void on another machine; conflicts with NFR-07's existing judgment |

## 4. Consequences

- **Positive**: the disassembly side has a decidable performance stance for the first time; `out` cost is expected to drop below half, with four-profile throughput up 1.4× or more. **Measurement exceeded expectations** (§8.8): four profiles 2.57x / 3.24x / 2.74x / 9.93x, lines/second 1.22–1.80 M → 3.47–5.59 M, `out` cycles/line 1512–1775 → an estimated ~250.
- **Negative**: `lang_disasm_print_row()` goes from 30 lines of `fprintf` to ~60 lines of hand-written concatenation, and the correspondence between layout and code is no longer "visible at a glance" — so it **must** be pinned byte-for-byte by goldens, and §8.8 must spell out "which character corresponds to which code"; 5 more unit tests cover version-style boundaries (including 300 bytes across buffers and 191-character text).
- **Unchanged**: the output text is byte-for-byte identical, and both exits (`--disasm`, `tatum-dbg`'s `U`) keep sharing the same rendering function.

## 5. Evidence

- `design-disassembler.md` §8.7 (TC-097's cost breakdown, the data basis for this decision)
- NFR-07 and ADR-0029 §4 (the precedent of "judge only by the end-to-end stance, set no CI threshold")
- `docs/testing.md` §1.1 (the validation matrix for core-code lines)
- Measured: `out` cycles/line 1512–1775, `dec` 160–640 (§8.7 table)

## 6. Validation plan (at landing)

1. the same script `bench_disasm.py` before/after: four profiles + `--shapes`, median of 5 runs each;
2. `test_lang_disasm` all green (1602 items) + `golden_disasm_*` byte-for-byte unchanged + the full round-trip `ok / bad` counts unchanged;
3. Debug/Release ctest 262/262 each;
4. `lang_disasm_print_row()`'s `out` cycles/line re-measured by a temporary probe (deleted before commit);
5. docs: `03-requirements.md` NFR-08, the `07-traceability.md` row, `design-disassembler.md` §8.8, `development-status.md`, `development-log.md`.
