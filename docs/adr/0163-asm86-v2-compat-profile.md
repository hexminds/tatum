---
title: ASM86 V2.0 compatibility profile --compat asm86-v2
adr_id: ADR-0163
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: true
---

# ADR-0163 ASM86 V2.0 compatibility profile `--compat asm86-v2`

- **Status**: Accepted (2026-12-01 user selected "add `--compat asm86-v2`")
- **Date**: 2026-12-01
- **Scope**: `include/tatum/tatum.h`, `src/cli.c`, `src/lang_run.c`,
  `src/lang_asm.c`, `src/lang_asm.h`, `tests/unit/test_lang_asm.c`,
  `docs/syntax-v0.1.md`, `docs/keywords.md`, `docs/comparison/bios-5150-port-report.md`
- **Related**: ADR-0162 (`--syntax asm86` / `--compat asm86` / ROM image)

## 1. Background and problem

ADR-0162's `--compat asm86` replicates the encoding preferences of 1981 ASM86 V1.0, making
`temp/BIOS/1981-04-24/PCBIOS.ASM` byte-for-byte identical to the original ROM.

`PCBIOSV3.ASM` of 1982-10-27 was assembled by ASM86 **V2.0** and the same statements produce different bytes:

| Statement | V1.0 (1981 ROM) | V2.0 (1982 ROM) |
| --- | --- | --- |
| `MOV PRINTER_BASE[SI],DX` | `89 94 08 00` (disp16) | `89 54 08` (disp8) |
| `MOV DX,PRINTER_BASE[SI]` | `8B 94 08 00` | `8B 54 08` |

The source text is identical (`PRINTER_BASE` is at offset 8 in `DATA SEGMENT AT 40H`). V2.0 compresses the
  displacement of 16-bit addressing to disp8 when the symbol value is known and fits in a signed
  8-bit; V1.0 always uses disp16 for displacements containing a symbol. A single convention cannot match both versions.

## 2. Decision

Add a compatibility profile `TATUM_COMPAT_ASM86_V2 = 2`:

- - CLI value `asm86-v2`; must be used together with `--syntax asm86` (reusing `CL006`).
- - `LangAsmOptions.compat_asm86` changes from a "boolean" to a "level": `0` =
  none, `1` = V1.0, `2` = V2.0. Existing checks remain unchanged
  under "non-zero", and V2-only behaviour is enabled under ">= 2".
- - V2-only behaviour (first batch): for 16-bit addressing, `bin` output, a displacement containing a symbol whose **value is known** ,
  choose `mod=01 + disp8` if it fits in a signed 8-bit; an unknown value (forward symbol) is
  not compressed (that spelling currently reports `AS012` in the ASM86 parser, so this profile is not involved).
- - All compatibility behaviours already in ADR-0162 (direction bit, `81/83`, branch phase, forward
  `OFFSET` `nop` insertion, `ORG` gap fill with `--rom-fill`) are inherited unchanged under `asm86-v2`.

## 3. Rejected alternatives

- - **Change the `asm86` profile directly** : the 1981 ROM would gain disp8 encodings, breaking the already-accepted byte-for-byte identity.
- - **Sniff the version from source content** : the two source texts are highly similar, with no reliable version declaration to decide by.
- - **Add a separate dialect `--syntax asm86-v2`** : the difference is only in backend encoding and does not
  change lexing/parsing; putting it in `--compat` is consistent with ADR-0162's orthogonal split.

## 4. Consequences

- Default `--compat none` and `--syntax nasm` bytes are unchanged.
- `--show-config`, `docs/keywords.md` and `docs/syntax-v0.1.md` need the new value synced.
- The 1982 ROM's byte-for-byte acceptance uses this profile; the 1981 ROM still uses the `asm86` profile.
- If further V2.0-only differences are found, append them at the same level rather than opening a new profile.
