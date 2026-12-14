---
title: "MASM B6: segment models, startup directives, and object output (L3)"
adr_id: ADR-0236
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: true
---

# ADR-0236 MASM B6: segment models, startup directives, and object output (L3)

- **Status**: Accepted (2026-12-15 user approved)
- **Date**: 2026-12-15
- **Scope**: `--syntax masm` segment model (`.MODEL`, `GROUP`, `.STARTUP`, `.EXIT`, `.DOSSEG`, `.RADIX`),
  symbol declarations (`PUBLIC`, `EXTERN`/`EXTRN`, `EXTERNDEF`, `END [entry]`), and object output
  (`-f omf`, `-f win32`, `-f win64`) plus `tatum-link` integration.
- **Predecessors**: ADR-0217, ADR-0218, ADR-0223, ADR-0224, ADR-0225, ADR-0231 (D2/D6).

## 1. Background

`ADR-0231` D2/D6 deferred B6 to its own L3 ADR because B1–B5 targeted `-f bin` with `.MODEL tiny|small`.
Real MASM 6.11 and ML64 sources require:
1. Full `.MODEL` variants (`compact`, `medium`, `large`, `huge`, `flat`) and `GROUP`/`DGROUP`.
2. Program startup/radix directives (`.STARTUP`, `.EXIT`, `.DOSSEG`, `.RADIX`).
3. Object output (`-f omf` 16/32-bit, `-f win32`, `-f win64`) with `PUBLIC`/`EXTERN`/`EXTERNDEF`
   wired into object symbol tables, and `END [entry]` / `tatum-link` linking.
4. In 64-bit object mode (`-f win64`, ML64 semantics), simplified segments (`.code`, `.data`, `.data?`,
   `.const`) are used directly without `.MODEL`.

## 2. Decision

### D1 `.MODEL` expansion and 64-bit simplified segments

- `.MODEL` accepts `tiny`, `small`, `compact`, `medium`, `large`, `huge`, and `flat` (plus optional
  calling-convention / OS qualifiers such as `, C` / `, STDCALL`).
- `@CodeSize` (0 for tiny/small/compact/flat; 1 for medium/large/huge) and `@DataSize` (0 for
  tiny/small/medium/flat; 1 for compact/large; 2 for huge) are populated in Pass 1.
- `.MODEL flat` sets default mode to 32-bit (`bits 32`, `FLAT` group semantics).
- In 64-bit mode (`a->bits == 64` or `-f win64`), `.code`/`.data`/`.data?`/`.const` work without
  requiring `.MODEL` and map directly to `.text`/`.data`/`.bss`/`.rdata`.

### D2 `GROUP` / `DGROUP` and `ASSUME`

- `name GROUP seg1, seg2, ...` reuses the existing `Asm.groups` table and OMF `GRPDEF` emitter
  (ADR-0223/0224), instead of introducing a separate MASM group structure.
- Under `.MODEL small|compact|medium|large|huge`, simplified segments automatically register into
  `DGROUP` (`_DATA`, `CONST`, `_BSS`, `STACK`).

### D3 `.STARTUP`, `.EXIT`, `.DOSSEG`, `.RADIX`

- `.STARTUP` defines the entry label (`..start` / `_start` / `__start` as appropriate for format)
  and emits standard DOS/tiny/small `DS`/`SS` setup bytes in 16-bit `.MODEL` modes (no-op setup in
  `flat`).
- `.EXIT [code]` emits DOS `mov ah, 4Ch; int 21h` (with `mov al, code` if provided) in 16-bit DOS
  models, or `ret` in `flat`.
- `.DOSSEG` sets DOS segment ordering; `.RADIX n` (2..16) sets default integer radix for unsuffixed
  numeric literals in MASM mode.

### D4 Object output and symbol declarations

- `--syntax masm` is opened for `-f omf` (16/32-bit), `-f win32`, and `-f win64` (sharing the
  existing OMF and COFF writers).
- `PUBLIC sym, ...` registers symbols in `global_decls`; `EXTERN`/`EXTRN sym[:type], ...` and
  `EXTERNDEF sym[:type], ...` register external/global symbols in `extern_decls`/`global_decls`.
- `END [entry]` records the entry symbol for OMF `MODEND` start address when `-f omf` is selected.

## 3. Rejected alternatives

| Option | Reason |
| --- | --- |
| Build a separate OMF/COFF writer for MASM | Duplicates ADR-0219/0224 writers; sharing section/symbol tables keeps `-f omf`/`win32`/`win64` consistent |
| Require `.MODEL flat` in 64-bit ML64 mode | Real ML64 assembly (including `ml64` output) omits `.MODEL` entirely |

## 4. Consequences and review

- **Positive**: Completes `ADR-0231` B6 across 16/32-bit MASM and 64-bit ML64 object output.
- **Negative**: Increases coupling between MASM simplified segments and OMF/COFF section naming.
- **Review triggers**: Need for CodeView `/Zi` debug info in OMF, or `HLL` (`.IF`/`.WHILE`) / `OPTION` switches.
