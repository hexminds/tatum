---
title: The disassembler and assembler share the single `insns.dat` data source
doc_id: ADR-0053
adr_id: ADR-0053
version: 0.8
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0053 The disassembler and assembler share `insns.dat`

- Status: Accepted (2026-11-20)
- Related: P12 in `plan/roadmap.md` §12, `design-disassembler.md`, `design-insn-tables.md` §2, TC-063
- Upstream requirement: P12 (disassembler), the user's 2026-11-20 instruction "build the P12 disassembler"

## 1. Background

P12 had only one line in the roadmap — "share the single `insns.dat` data source with the assembler" — and no design. Before landing it, four questions had to be answered: how to use the table in reverse, how to arbitrate multiple candidates, in what syntax to emit text, and where to call it done.

Current state: `tools/insns.dat` (2458 forms / 1204 mnemonics) generates the `InsnForm` table through `gen_insn_tables.py`, and the pattern engine in `lang_asm.c` uses it for "source → bytes". Using the table in reverse is structurally feasible: `InsnForm` already carries `map`/`opc`/`pp`/`ext`/`imm`/`modrm`/`br`/`kind` plus operand-type words, enough to infer text from bytes.

By encoding class (2070 raw data rows, `$group` not expanded): EVEX 778, SSE 462, VEX 393, FIXED 148, GPR 134, x87 112, 3DNow! 24, BR 10, MOFFS 6, FAR 2, ENTER 1. That is, **about 899 legacy-map rows and about 1171 vector rows**; the latter are just over half, and EVEX additionally needs disp8×N compression and mask/broadcast/rounding decorators.

## 2. Decision

**D1 Reuse the generated table; add no data file and no generated artifact.** On first use the disassembler builds an in-memory index by `(class, map, opc)` (2458 rows, one O(n) scan) and a reverse `form → InsnDef` lookup. It does not copy NASM's "generate separate assembly and disassembly tables from one data source" — that serves its perfect hashing, which this project's scale does not need, and would add a place where "add an instruction, forget to regenerate one of two tables, and they drift".

**D2 Candidate arbitration = the four "self-consistent" conditions + first in table order.** The four: ModRM exists and the group matches, operand literal lengths are computable and in bounds, width/bit width are consistent, and store direction is consistent (`store` × `ModRM.mod`). When several candidates are self-consistent at once, take **the first in table order**, the same stance as the assembler's "table order is priority", with no heuristic scoring.

**D3 `66`/`F2`/`F3` are first interpreted as mandatory prefixes.** First match SSE forms strictly by `(map, opc, pp)`; when no candidate exists, fall back to treating `66` as operand width and `F2`/`F3` as `rep`/`repne` and retry. The reverse order would parse `66 0F 6F` into a form that does not exist.

**D4 Text = Tatum's own syntax, with round trip as the criterion.** The single core acceptance standard: `assemble(disasm(bytes)) == bytes`. Hence numbers are always `0x` hex, memory is written `[base+index*scale+disp]`, width words are given as the assembler requires, x87 uses `st0`–`st7` (syntax-v0.1 already specifies this tier for disassembly text), and immediate far pointers are written `seg:off` (text offset first).

**D5 Branches render as absolute addresses.** `target = base + end-of-instruction offset + rel`. It has been measured that `jmp 0x105` under `bits 16` + `org 0x100` encodes as `EB 03`, so "absolute address → reassemble" returns the same bytes; `base` is supplied by the caller (`U` uses the session `org`, `--disasm` uses `--base`, default 0). Rendering `$+n` or a relative quantity would introduce syntax the assembler does not have and is rejected.

**D6 Never fail, only degrade.** Unknown opcode → `db 0xXX` (length 1); truncation after a prefix → all bytes read so far output as `db`. The disassembler has no error exit, the opposite direction from the assembler, which is also the premise for plugging it directly into `U` dumps.

**D7 Close in two batches.** First batch: `kind` 1 legacy SSE, 2 FIXED, 3 x87, 4 GPR, 5 BR, 7 FAR, 8 MOFFS, 9 ENTER, 10 3DNow! (all 16-bit DOS scenarios are here). Second batch: `kind` 0 VEX, 6 EVEX. Bytes not covered in the first batch are output as `db` sequences, not silently skipped. The second batch splits internally into two steps (filled in when the later cards land, without changing this decision's boundary): VEX (TC-064, landed) concerns only operand positions and `W`/`L` checks; EVEX (TC-065, landed) adds `disp8 × N`, fifth-bit registers and decorator rendering. **All three batches landed** (2026-11-20); `C4`/`C5`/`62` no longer degrade to `db` as whole families.

**D8 Both exits share one renderer.** `tatum-dbg`'s `U [addr [n]]` (interactive) and `tatum --disasm <file> [--base] [--disasm-bits]` (batch, for parity). The format is identical; they differ only in "how many to print, from where".

## 3. Alternatives and rejection

| Alternative | Rejection reason |
| --- | --- |
| A compact table of its own for the disassembler (like NASM's `insns.dat → disassembly table`) | Two data sets necessarily drift; this project adds instructions frequently (five cards in one T7 round), and the drift cost shows up immediately |
| Linearly scan all 2458 forms per byte | A 1 MiB dump needs 2.5 billion comparisons; building buckets is one-time O(n) and there is no reason to save it |
| Render branches as relative quantities (`jmp $+2`) | Tatum has no such syntax, and the round trip breaks immediately |
| Return an error code on overflow/unknown | The caller (`U`) would then need "skip N bytes" compensation logic; degrading to `db` is simpler and more honest |
| Do VEX/EVEX in one go | EVEX's disp8×N and decorator rendering are a separate large block (about 1350 forms) with no coupling to the first batch; merging only lengthens review |

## 4. Consequences

- The disassembler and assembler share one data set, so **adding an instruction takes effect on both sides automatically**; the price is that the decoder must understand all `InsnForm` field semantics (also its hardest part).
- The engine does not depend on `LangObj` or the symbol table and can be unit-tested independently; `tatum` and `tatum-dbg` artifact bytes are unaffected.
- Before the second batch (VEX/EVEX), `U` emitted `db` sequences for `C4`/`C5`/`62`. TC-064 / TC-065 have since closed that; the remaining `db` is only the expressiveness boundary of "encodings absent from the data table" and "one text corresponding to two encodings" (the cpu gate of `vfmadd132ss`). This is a **known limitation** that must be registered in the known-limitations table of `reference/tatum-dbg.md` and `development-status.md` so it is not mistaken for a bug. **Addendum (2026-11-20, TC-066)**: the previous sentence's "only the expressiveness boundary remains" was said from a rough classification and did not hold after a byte-by-byte review — **131 of the 133 items were real defects** (twelve legacy-map groups, including `REX.W` not participating in form matching, `F2`/`F3` dual identity, `FIXED` rows stolen by foreign prefixes, and no rendering branch for `cr`/`dr`/`sreg` operands); after TC-066 fixed them group by group, the remaining **12** are the true expressiveness boundary (immediate selection 7, `rip-rel` 4, cpu gate 1, see `design-disassembler.md` §8.1). Lesson: **the "known non-defect" classification needs byte evidence item by item, not the previous round's summary** — the number 133 was used twice in three rounds as "acceptable residual".
- The round-trip criterion makes "text can be reassembled" a hard constraint: future changes to operand spelling in `syntax-v0.1.md` (for example memory width word rules) must check disassembly rendering, or Golden round trips go red.

## 5. Verification

- Round trip: the 245 language cases in `tests/golden` and SIMD corpus fragments are assembled → disassembled → reassembled with byte equality.
- Single-instruction coverage: at least two representative forms per `kind`, including `B8+r` (`io`), `A0–A3` (moffs), `EA` (immediate far pointer), `FF /3` (far indirect), both `/m` and `+st(i)` paths of `D8–DF`, the 3DNow! suffix of `0F 0F`, `C8` (enter), and the four branch grades `EB`/`E9`/`70+cc`.
- Boundaries: zero bytes, prefixes only, missing immediate bytes, unknown opcodes, the `66`/`F2`/`F3` dual meanings, and default segment prefixes not written.
- Corroboration: compare lengths and mnemonics against `iced-x86` (local only, not a criterion).

## 6. Review triggers

1. The second batch (VEX/EVEX) starts: §2 D7's boundary and EVEX decorator rendering rules need to be added.
2. A round-trip case appears that **cannot be satisfied simultaneously** (for example the assembler accepts two width-prefix spellings while disassembly can emit only one): decide by "disassembly picks the shortest encoding" and record it here.
3. `InsnForm` gains a new field (the sixth time — every previous time required call sites to zero-initialize the whole struct, see ADR-0052 §4): the decoder must understand the new field, or it silently emits wrong text.
4. Symbolization or coupling with the `-l` listing is needed (currently explicitly not done).
