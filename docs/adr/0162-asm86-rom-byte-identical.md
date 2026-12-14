---
title: Natively assembling the IBM 5150 BIOS: --syntax asm86, absolute-segment ROM image and ASM86-compatible encoding
adr_id: ADR-0162
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0162 Natively assembling the IBM 5150 BIOS: `--syntax asm86`, absolute-segment ROM image and ASM86-compatible encoding

- **Status**: Accepted (2026-12-01 funnyddq confirmed "confirmed, start implementation")
- **Date**: 2026-12-01
- **Scope**: `include/tatum/tatum.h` (`syntax`/`compat` fields), `src/cli.c`, `src/config.c`,
  `src/lang_lexer.c`, `src/lang_parser.c`, `src/lang_asm.c`, `src/lang_run.c`,
  `src/lang_disasm.c` (if needed), `src/diag_codes.def`, `docs/`, `tests/`
- **Related**: ADR-0074 (`--syntax=nasm` precedent), ADR-0002 (first match and data line order),
  ADR-0012 (8086 short encodings and branch relaxation), ADR-0003 (generated artefacts), `tools/bios-port/README.md`,
  `docs/comparison/bios-5150-port-report.md`

## 1. Background and problem

`temp/BIOS/PCBIOS.ASM` is the 5941-line Intel ASM86 source (a MASM-compatible subset) of the IBM PC 5150 BIOS
(ROM date `04/24/81`). It cannot currently be handed to Tatum's `lang` front end: `--frontend lang -f bin` reports
`LX003 invalid numeric literal` at line 5 (`;` comments, `60H/12Q` suffixes, `SEGMENT AT`, `EQU`,
`PROC/ENDP`, `ASSUME`, `LABEL`, colonless labels, `OFFSET`, `PTR`, `SHORT`, `DUP(?)`,
multi-character single-quoted strings and `$TITLE` are all outside the current syntax).

The existing approach first translates with `tools/bios-port/masm2tatum.py` into the Tatum dialect and then assembles: the output is
  8192 bytes, checksum 0, zero semantic differences, but only **747/8192 bytes are identical byte-for-byte** . The differences have been attributed:

| Category | Groups | Explanation |
| --- | --- | --- |
| Direction bit (D bit) | 329 | For register-register, 1981 ASM86 puts the destination in `ModRM.reg` (`8A/8B/2A/…`), Tatum picks `88/89/28/…` |
| Immediate/displacement drift | 44 | Field values change after the layout moves forward; not an encoding-form problem |
| Relative branches | 136 | Targets verified one by one |
| Length differences | 21 groups (−27 bytes) | `MOV disp16→disp8` 13 groups, `JMP E9→EB` 4 groups, `AND/CMP 81→83` 4 groups |
| NOPs inserted by ASM86 | 6 places | `E34B/E9EF/EB60/EB7B/EDAB/F65F`, absent from the source; layout residue of the 1981 assembler's forward references |

The user has confirmed three points: ① **natively compile** `PCBIOS.ASM`, rather than continuing with the translator; ②
  the criterion is **byte-for-byte identity** (including the 1981 assembler's quirks); ③ the ASM86 dialect **covers only the subset used by PCBIOS.ASM** .

Together these require Tatum to have three capabilities at once — an "ASM86 dialect", an "absolute-segment ROM image" and "ASM86 encoding and
  layout preferences" — and all three must be usable by ordinary sources; no PCBIOS-specific address or byte may be hard-coded in C.

## 2. Decision

### D1 Add `--syntax asm86` as a third syntax dialect

`--syntax <tatum|nasm|asm86>`, default still `tatum`. Orthogonal to `--frontend`:
`--syntax asm86 -E` still yields only preprocessed text; the default `--frontend asm` (preprocess + assemble)
is already sufficient for `PCBIOS.ASM` — measurement shows `-E` preserves `$TITLE`, `60H`, `10110110B`,
`;` comments and single-quoted strings verbatim. No new front-end value is added, for the same reason as ADR-0074 D1.

Lexing follows the MASM character table, scoped to PCBIOS.ASM:

| Item | ASM86 (MASM-compatible) rule | Implementation convention |
| --- | --- | --- |
| Comments | `;` to end of line; a `;` inside a string is not a comment | line comment in asm86 mode; scan quotes before deciding on a comment |
| Strings | single quotes around text of any length (may contain `;` `$` `"`) | asm86 mode allows multi-character `'...'`; no backslash escapes |
| Integers | decimal by default; suffix `H` hex, `Q` octal, `B` binary, `D` decimal, `T` decimal, `O` octal; a leading `0` does not change the base | new asm86 number scanner; PCBIOS uses `H`/`Q`/`B` |
| Case | mnemonics, registers, directives and symbols are case-insensitive | in asm86 mode symbol names are normalised to upper case for lookup; dialect-only |
| Title | `$TITLE(text)` is a module-title directive | accepted, emits no bytes; `-l` may carry the title text, output unaffected |
| Outside line comments | no `//`, `/* */` | asm86 mode does not inherit Tatum extensions, avoiding ambiguity with `/` division |

`$` appears in PCBIOS only in `$TITLE`; MASM's location counter `$` is outside this subset and reports
`AS261` (unsupported ASM86 construct) rather than being silently treated as an identifier.

### D2 ASM86 (MASM-compatible) syntax subset: whitelist implementation, explicit errors outside it

Only constructs actually used by PCBIOS.ASM are implemented, itemised below (hit counts in parentheses for acceptance cross-checking):

- `name SEGMENT [AT addr]` / `name ENDS` (7 segments);
- `name PROC [NEAR|FAR]` / `name ENDP` (87 procedures, 13 `FAR`);
- `name LABEL BYTE|WORD|DWORD|NEAR|FAR` (38);
- `name EQU expr` (62 numeric constants);
- `ORG expr` (9);
- `ASSUME seg:segname,…` / `ASSUME NOTHING` (36);
- `DB` / `DW` / `DD`, including `n DUP(?)` (8) and single-quoted strings;
- operands: `seg:expr`, `seg:sym[reg]`, `seg:[reg+disp]`, `BYTE PTR`, `WORD PTR`,
  `DWORD PTR`, `OFFSET`, `SHORT`, `NEAR`, `FAR`;
- `END` ends the module.

Semantic points (different from Tatum's default dialect, all effective only in asm86 mode):

1. 1. **A bare data symbol is memory, not an immediate.** `MOV AH,BYTE PTR EQUIP_FLAG` encodes as `8A 26 10 00`
  (offset in DS), not `MOV AH, imm16`. An immediate requires `OFFSET`.
2. 2. **A segment name is an immediate.** `MOV AX,DATA` takes `DATA`'s `AT` value (`0x40`),
  not the physical address `0x400`; `MOV AX,CODE` takes `0xF000`.
3. 3. **`OFFSET sym` is the intra-segment offset** ; physical address = segment value × 16 + offset, used only when constructing far pointers/far jumps.
4. 4. **Cross-segment `JMP`/`CALL` is the far form.** `JMP RESET` inside `VECTOR SEGMENT AT 0FFFFH` encodes as
  `EA 5B E0 00 F0` (offset first, segment value second).
5. 5. **`PROC FAR` determines a bare `RET`.** A bare `RET` encodes as `C3` in a `NEAR` procedure and `CB`
  in a `FAR` procedure; `RET n` is `C2 iw` / `CA iw` respectively.
6. 6. **`XLAT CS:table` takes only the segment prefix.** It encodes as `2E D7`; the table name does not participate in encoding.

MASM/ASM86 constructs outside the whitelist (macros, `IF`/`IFDEF`, `INCLUDE`, `STRUCT`/`RECORD`,
`.MODEL`, the `TYPE`/`LENGTH`/`SIZE`/`SEG` operators, floating-point literals, module directives other than `END`)
report `AS261` "unsupported ASM86 construct '%s' in the implemented subset", with a source location.
No silent skipping, no guessing of semantics.

### D3 Absolute segments and ROM image: `SEGMENT AT` determines the address, `--rom-size` determines the window

In the asm86 dialect, the segment base of `SEGMENT AT addr` is `addr × 16`, the intra-segment offset starts at 0,
and `ORG` sets the intra-segment offset. Symbols carry a `(segment, offset)` pair rather than a single linear address.

`-f bin` in asm86 mode emits a **sparse image by physical address**:

- - `?` and `n DUP(?)` only advance the offset, emitting no bytes;
- - initialised bytes are written to `segment base + intra-segment offset`;
- - two segments writing the same physical address, or writing outside the window, report `AS262` (ROM image overlap/out of bounds);
- - without `--rom-size`, the output window is `[lowest initialised address, highest initialised address]`, with gaps filled with `0x00`;
- - with `--rom-size N` (N a power of two), the window starts
  at `floor(lowest initialised address / N) × N` with length N;
  unwritten bytes in the window are filled with `--rom-fill`, default `0xFF`;
- - `--rom-checksum` sets the last byte of the window to `(-Σ of all other bytes) & 0xFF`, making the byte sum of the whole window mod 256 equal to 0.

PCBIOS's `CODE AT 0F000H` begins with `DB 57344 DUP(?)`; the first initialised byte is at `F000:E000` =
physical `FE000`; `VECTOR AT 0FFFFH` writes to `FFFF0`–`FFFFC`. `--rom-size 8192` yields
`[FE000, 100000)`, and `--rom-fill 0xFF --rom-checksum` reproduces exactly `FFDA`–`FFEF` all `FF` and the
checksum byte `EB` at `FFFF`.

### D4 New `--compat asm86`: replicate the 1981 assembler's encoding and layout preferences

`--compat <none|asm86>`, default `none`. Orthogonal to `--syntax`, but the acceptance combination is
`--syntax asm86 --compat asm86`. Setting `asm86` enables the following three rule groups:

**D4.1 Direction bit: destination in `ModRM.reg` when both operands are GPRs.**

For legacy ALU forms such as `MOV/ADD/SUB/AND/OR/XOR/CMP` where both sides are registers and the data lines
contain both `r/m,r` and `r,r/m` forms, prefer the form with **the first operand in the `reg` field**
(`8A/8B/2A/2B/02/03/22/23/0A/0B/32/33/38/39`). Applies only to legacy `kind=0` GPR forms and does not touch
x87, SSE, VEX/EVEX/XOP.

**D4.2 Immediate width: do not choose the sign-extended 8-bit form when a full-width form exists.**

For `AND/CMP/ADD/… r16, imm`, when the value can be expressed with `83 /x` (sign-extended imm8), ASM86 still
chooses `81 /x` (imm16). Under `--compat asm86`, disable `83`'s short-immediate preference and fall back to the
full-width form; an explicitly written `BYTE` immediate width is unaffected.

**D4.3 Branch layout: forward references follow ASM86's "wide first, then shrink" behaviour.**

- - An explicit `SHORT` is always rel8, an explicit `NEAR` is always the near form, and `CALL` ignores the PROC attribute.
- - A bare forward `JMP`/`Jcc` reference reserves the **near form** in the first layout pass (`JMP`
  3 bytes; `Jcc` 2-byte short form), while backward references pick short/near directly by actual distance.
- - In the second pass, as long as the first-pass distance fits in rel8 and the target is in
  the same segment, a forward `JMP` shrinks to 2 bytes; **a bare forward `JMP` crossing a PROC boundary does not shrink** (PCBIOS's `JMP TST6/TST8/TST12` therefore stay `E9 rel16`).
- - When shrinking a `JMP`, if that `JMP` lies in the skipped interval of an "earlier forward
  `Jcc` → target label", insert one `0x90` after the `JMP` to keep that `Jcc`'s already-fixed target
  address unchanged. This is exactly the cause of the original ROM's five `EB xx 90` sequences.
- - When `MOV r16, OFFSET <forward symbol>` lies in a forward `Jcc`'s skipped interval and that symbol
  is the `Jcc`'s target, likewise insert one `0x90` after the instruction (the sixth occurrence, PCBIOS line 2511).

D4.3 is a **behavioural specification** , not an assertion about ASM86's internal algorithm: acceptance is judged against the original
  ROM, and the implementation may use a more general layout algorithm as long as the observable output
  is unchanged. Every rule added/modified must also gain a synthetic case, to prevent validity only for PCBIOS.

### D5 Diagnostics and contract

The asm86 dialect adds three diagnostic codes (the specific numbers `AS260`–`AS262` follow the current maximum
in `src/diag_codes.def` at implementation time, without reuse):

| Scenario | Semantics |
| --- | --- |
| Unsupported ASM86 construct | `AS261` style: report the construct name and source location, not silent |
| `SEGMENT` without `AT` but participating in a `-f bin` image | report an error pointing at that segment |
| ROM image overlap/out of bounds/invalid window | report an error with the physical address |

The values of `--syntax`, the values of `--compat`, and `--rom-size`/`--rom-fill`/`--rom-checksum` are all part of
the public CLI contract; per AGENTS.md INV-07 sync usage, the `--show-config` Golden and the docs.

### D6 Criteria and material not to be committed

Acceptance command (local, material not committed):

```
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/PCBIOS.ASM -o temp/BIOS/pcbios.bin
cmp temp/BIOS/pcbios.bin temp/BIOS/BIOS_IBM5150_24APR81_5700051_U33.BIN
```

Acceptance baselines (measured this time):

- ROM: 8192 bytes, SHA-256
  `A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`;
  last byte `EB`; from `FFF0` `EA 5B E0 00 F0 30 34 2F 32 34 2F 38 31 FF FF EB`.
- Source: SHA-256 `9A7862351ED9102AD33F62B9BF7ED90CBE53E7799EB8EA8710BDE01D967602CA`.

The ROM and source are copyright-protected and **are not committed** . CI runs only synthetic small cases that
  lock rules D1–D4 individually; the real end-to-end run is performed by a local script, with results
  (hash, zero differing blocks) recorded in the handoff and in `docs/comparison/bios-5150-port-report.md`. The report is upgraded
  from "semantic equivalence" to "native compilation byte-for-byte identical", keeping the old path as a comparison.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| A Keep translating with `masm2tatum.py`, then binary-patch the output | The translator changes line numbers and layout, so the 1981 quirks cannot be recovered from the source; a patch is external knowledge and breaks when the source changes; the user explicitly chose native compilation |
| B Add `--frontend asm86` as a fourth front end | Front-end values go from 3 to 4, doubling the `--frontend` × `-E`/`-a`/`-l` combination matrix; ADR-0074 already showed the orthogonal `--syntax` switch is smaller |
| C Add only a `--jmp-mode near` option | Affects only the 4 `JMP` groups and cannot solve the 329 direction-bit groups, 4 `81/83` groups, 13 displacement groups, 6 `nop` places or the ROM image; byte-for-byte identity is never reached |
| D Fold `AT` segments into a single linear layout with `org 0xE000` | Hard-codes PCBIOS's `E000` into the assembler; other `AT` segments (`0`/`30H`/`40H`/`50H`/`0B800H`/`0FFFFH`) cannot be expressed, and `OFFSET` and far jumps are distorted |
| E Make `--compat asm86` read the original ROM directly for comparison | Turns the acceptance baseline into a runtime dependency; unusable when the user has no ROM; violates "the specification is the single source of truth" |

## 4. Consequences

**Positive**

- - `PCBIOS.ASM` can be compiled natively, with output byte-for-byte identical to the 1981 ROM; the old translator and semantic comparison remain usable.
- - `--syntax asm86` provides an entry point for later ASM86/MASM sources; `--compat asm86` isolates "replicating an
  old assembler" as an optional gear, with zero byte changes to the default and NASM dialects.
- - Absolute segments and ROM windows are reusable for other 8-bit/16-bit firmware.

**Negative**

- - Three dialects, one compatibility-encoding gear and one absolute-segment image enlarge the long-term maintenance
  surface; every ASM86 quirk needs a synthetic case, otherwise only PCBIOS guards it.
- - D4.3's behavioural spec is inferred from one ROM and may miss untriggered ASM86 behaviours; review when a second source appears.
- - The real end-to-end material cannot be committed, so CI can only prove "rules are
  locked", not that "PCBIOS is still byte-for-byte identical"; local acceptance is a manual step.
- - asm86 mode's case insensitivity changes the symbol-lookup path; confirm it does not affect the tatum/nasm dialects.

## 5. Review triggers

Re-evaluate this decision if any of the following holds:

- A second source needing `--syntax asm86` appears.
- The original ROM or an authoritative listing disagrees with any byte predicted by D1–D4.
- A synthetic case exposes an ASM86 quirk not covered by the whitelist in D2 or the layout rules in D4.3.
- The ROM or source SHA-256 recorded in D6 no longer matches.

## 6. Basis

- `docs/charter.md` §5 (INV-01, INV-03, INV-04, INV-07, INV-08)
- ADR-0074 (`--syntax` shape and lexical isolation), ADR-0002 (first match by data line order),
  ADR-0012 (8086 short encoding and branch relaxation), ADR-0003 (generated artefacts)
- `docs/comparison/bios-5150-port-report.md` §5 (difference attribution), §6 (limits of the byte-level criterion)
- `temp/BIOS/PCBIOS.TXT` (difference notes of the original listing)
- `temp/BIOS/tatum/cmp_auto.txt` (this round's per-item difference localisation)
- `src/lang_asm.c` (`emit_branch_form`, `relax_check_branches`),
  `src/lang_lexer.c`, `src/lang_parser.c`, `src/cli.c`, `src/config.c`
