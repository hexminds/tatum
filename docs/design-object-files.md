---
title: Tatum Object File Output Design (ELF64 and COFF)
doc_id: DESIGN-OBJ
version: 0.37
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
category: design
source_of_truth: true
---

# Tatum Object File Output Design (P9: ELF64 and COFF)

> This document records the design decisions and rationale of the P9 "object file output" phase, for implementation and review reference. Only ELF64 is implemented in this phase; COFF/Mach-O follow the output-generation architecture in this document and are implemented separately. Language behavior is governed by this document and [`docs/syntax-v0.1.md`](syntax-v0.1.md) (updated in sync after implementation). Status: **finalized**.

- Update date: 2026-11-10
- Basis: [`docs/plan/roadmap.md`](plan/roadmap.md) §12 (P9), [`docs/high-level-design.md`](high-level-design.md), [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9, ELF64 System V ABI specification.

## 1. Scope and acceptance baseline

- **Goal**: produce standard ELF64 ET_REL object files linkable into executables or shared libraries by GNU ld / lld.
- **Acceptance baseline**:
  1. Structural cross-check against NASM `-f elf64` output (section/symbol/relocation semantics consistent, file layout need not be byte-identical);
  2. Real link smoke test (ld or lld linking object files produced by this assembler);
  3. No regression in all existing tests (flat binary byte behavior unchanged).
- **Out of scope for this phase**: ET_EXEC executable output, Mach-O, elf32, 16/32-bit output, common symbols, TLS. The symbol `type` directive landed with ADR-0046 on 2026-11-19 (see §3.1); COFF is in §7.

## 2. Finalized design decisions (user-confirmed)

| # | Decision | Content | Rationale |
| --- | --- | --- | --- |
| D1 | Acceptance baseline | ET_REL linkable by a real linker (ld/lld) | User choice |
| D2 | Syntax direction | Self-developed semantics + universal keywords (retain `global`/`extern` and `section` names) | Consistent with the `#` language's "explicit over implicit" principle; low dual-writing cost for cross-checking |
| D3 | Section-attribute syntax | Parenthesized parameter list: `section .text(exec, align=16)`, bare words for flags, `name=value` for key-values | Isomorphic to `#macro`/`#expr` parameter-list style |
| D4 | `org` and elf64 | Under elf64 report `org requires flat binary output`; flat binary unchanged | ET_REL section offsets start at 0, addresses determined by the linker; `$` still usable |
| D5 | Default section attributes | `.text`→exec+alloc (align 16), `.data`→write+alloc, `.bss`→nobits+write+alloc (align 8), `.rodata`→alloc (align 8); all other section names default uniformly to alloc/progbits/noexec/nowrite/align=1; **content promotion**: db/dw/dd/dq and float/double raise the current section's alignment to 1/2/4/8 (ADR-0031 D6); explicit attributes override independently | Ecosystem consensus (GAS/LLVM same), prevents segfaults and silent bss traps; insufficient `.data` alignment would keep `dq`/`vmovdqa` off natural boundaries |
| D6 | Implementation architecture | Second pass produces an intermediate representation of "section buffers + symbol table + relocation table"; consumed by `bin`/`elf64` writers; expression evaluator upgraded to `(constant, symbol-reference set)` | Clear responsibility boundary, flat binary behavior locked by existing tests, later formats only add writers |
| D7 | Non-mov instruction immediates referencing symbols | Error under elf64 (initial version supports only table B forms: db family, mov r64/r32, branches, memory operands, `$`) | Minimal scope, clear semantics; extended in later phases |
| D8 | Base/index registers + symbolic displacement | `[rbx+sym]` etc. error under elf64 (only pure symbolic addresses `[sym+off]` and `[abs sym]` supported) | Initial version covers only table B forms |
| D9 | `constant − sym` semantics | addend = constant part, link result = S + addend (symbols always participate with a positive sign; both `-sym` and `5 - sym` behave this way). Consistent with NASM, facilitating cross-checks | Relocation formula is only S + A |
| D10 | Data in nobits sections | db/dw/dd/dq/float/double and instructions in a nobits section report `cannot emit data in nobits section '<name>'` (except resb and align padding) | Same behavior as NASM/GAS, prevents silent data loss |

## 3. Language syntax and semantics design (finalized)

### 3.1 `global` / `extern`

- Syntax: `global name[, name...]`, `extern name[, name...]`, comma-separated identifier lists; the `.name` form is first assigned to the current ownership base per §9.4 reference rules.
- **Order of declarations and references**:
  - `global x` may appear before the `x:` definition (forward declaration); end of first pass validates that `x` is defined in the file.
  - `extern` is a file-scope declaration: references to a symbol may appear before the `extern` declaration; declaration order does not affect output (symbol table and relocations are order-independent).
  - Under the two-pass architecture, `undefined symbol` is determined uniformly at the end of the first pass: a symbol with neither definition nor extern declaration reports an error (consistent with the existing forward-label-reference rule).
- Validation rules (executed uniformly at end of first pass):
  1. `global x` with `x` not defined in the file → report `global symbol 'x' is not defined`.
  2. `extern x` with `x` defined in the file → error (extern conflicts with definition).
  3. A symbol both `global` and `extern` → error.
  4. Repeated `extern x` / repeated `global x` → idempotent, allowed.
  5. No implicit extern: a reference to an undefined, undeclared-extern symbol retains the existing `undefined symbol` error.
- Symbol table: declared externs enter the symbol table (`SHN_UNDEF`) even if never referenced; when referenced, relocations are generated per §3.3.
- `global` symbols have binding=GLOBAL in ELF, other labels binding=LOCAL. Symbol type defaults to `STT_NOTYPE`, rewritten by the `type name kind` directive (ADR-0046): `function` → `STT_FUNC`, COFF `Type = 0x0020`; `object` → `STT_OBJECT`, COFF `Type = 0`. May apply to any symbol (defined or extern), no `global` required; `st_size` is always still 0.
- Under flat binary `global`/`extern` always report an error (`'global' requires an object format (elf64 or win64)`, consistent with D4's org error); on the COFF side the corresponding `StorageClass`: global and extern are `EXTERNAL`, local is `STATIC` (see §7.4).

### 3.2 Section attribute semantics

- Attribute set (initial version):
  - Type: `progbits` (default, has file content) | `nobits` (no file content, occupies size only); mutually exclusive, co-occurrence is an error.
  - Flags: `exec`, `write`, `alloc`; boolean, independently override defaults.
  - `align=N`: N is a positive power of two, defaulting to the section's natural alignment (see rule 2).
- Rules:
  1. Attributes are declared only on a section's first appearance; writing attributes when reopening an existing section reports `section '.x' attributes already declared` (prevents silent override); reopening without attributes = pure switch (existing behavior unchanged).
  2. Known defaults (D5): exact spelling `.text`→exec+alloc (natural alignment 16), `.data`→write+alloc, `.bss`→nobits+write+alloc (natural alignment 8), `.rodata`→alloc (natural alignment 8), all progbits except `.bss`; all other section names (section names are case-sensitive, as currently) uniformly default to alloc/progbits/noexec/nowrite/align=1. **Content promotion** (ADR-0031 D6): `db`/`dw`/`dd`/`dq` and `float`/`double` raise the current section's `max_align` to element width 1/2/4/8, with final `sh_addralign` taking the maximum of the three values. Explicit attributes override independently.
  3. The implicit default section (never writing `section`) is `.text`, using its known defaults: a zero-attribute source assembled with `-f elf64` yields a linkable, runnable code section.
  4. `resb` family: in a `nobits` section writes no file bytes, only increases `sh_size`; in a `progbits` section writes zeros (consistent with current flat binary); `align` padding bytes likewise write no file bytes in a `nobits` section.
  5. In-section `align n`: under elf64 `sh_addralign` takes the maximum in-section alignment value; fill bytes are still written in the file.
  6. Under flat binary writing section attributes reports `section attributes require elf64 output` (same style as D4).

### 3.3 Addressing defaults and relocation generation rules

The expression evaluator is upgraded to produce "constant value + symbol reference set".

**A. Expression-level rules**:

| Expression form | Result under elf64 |
| --- | --- |
| Pure constant (number, difference of labels in the same section, `$` minus a same-section label) | constant, no relocation |
| `sym`, `sym±constant`, `constant±sym` (sym is a label or extern) | relocation: against sym, addend = constant part |
| `$`, `$`±constant (as a written value) | relocation against the section symbol, type by write width |
| `sym1 - sym2` (both defined and **in the same section**) | constant (difference computable at assembly time), no relocation |
| `sym1 - sym2` (cross-section) | error (unsupported initially, ET_REL has no corresponding relocation semantics) |
| `sym1 + sym2`, `ext1 - ext2`, multiplication/division involving symbols | error (extern may only be ± a pure constant) |

**B. Write form → relocation type table**:

| Write form | Relocation | Addend |
| --- | --- | --- |
| `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | off |
| `mov r64, sym` (64-bit target immediate) | `R_X86_64_64` (forces movabs form, not C7 imm32sx) | 0 |
| `mov r32, sym` | `R_X86_64_32` | 0 |
| Direct `call`/`jmp`/`jcc sym` | `R_X86_64_PLT32` (also generated for local labels, not resolved) | `disp field value − 4` |
| Memory `[sym+off]` (default RIP-relative) | `R_X86_64_PC32` | `off − 4` |
| `[abs sym]` (explicit absolute) | `R_X86_64_32S` | 0 |
| `$` written to data/immediate | relocation against section symbol (SECTION symbol), type by width | offset value |

- Under elf64 **any** symbol reference (including local labels) generates a relocation and is not resolved (local labels likewise generate relocations without resolution; differs from NASM's local-label resolution and default PC32 for `call extern`, see §6 cross-check); the only resolving context is "same-section label difference".
- Fields with relocations do not undergo range checks (value known only at link time); pure constants retain existing range checks.
- `float`/`double`, instruction imm8, etc. containing symbol references always report an error.
- PC-relative formula: `addend = field value − 4` (disp field holds the user displacement, addend compensates RIP's +4).
- rel8 short branches: local-label relaxation as before (distance known after two passes → directly encoded, no relocation); extern targets fixed to near.

**C. Addressing defaults**:

- Under elf64 memory operands default to RIP-relative (`mov rax, [sym]` is `[rel sym]`), explicitly overridable with `[rel ...]`/`[abs ...]`; flat binary retains existing absolute addressing.
- Differs from NASM/GAS default abs: SysV x86-64 convention (PIE-friendly, smaller code); when cross-checking NASM writes `default rel`. This difference is recorded in the specification.

## 4. Output generation architecture (option D6 expanded)

- `lang_asm_assemble` gains a format parameter (`opt->format`: `BIN`/`ELF64`). Address computation during the two passes distinguishes formats: under elf64 symbol value = offset within section (`org_base=0`, `file_off=0`), bin mode unchanged.
- The second pass produces an intermediate representation:
  - Section array: `{name, bytes, attributes, relocation table}`;
  - Symbol table: `{name, (section, offset) | UNDEF, binding}`;
  - A SECTION symbol for each section.
- New module `src/lang_obj.h/.c` (standalone output-generation module, per AGENTS.md module responsibilities): intermediate representation types + `bin` writer (sections concatenated in first-appearance order, bytes identical to current) + `elf64` writer.
- Parsing locations for new syntax (parser/IR untouched):
  - `section name(...)` attributes parsed in `asm_section` (lang_asm.c directly consumes statement IR tokens, consistent with current `section`/`cpu` dispatch);
  - `global`/`extern` add branches at statement dispatch;
  - `[rel]`/`[abs]` prefixes added at memory-operand parsing.
- Relocation collection points: in the second pass at each "write value" site (data pseudo-ops, instruction immediates, branches, memory operands), check whether the expression carries a symbol reference and record `{offset within section, type, symbol, addend}`; all intrusiveness is confined to lang_asm.c.

## 5. ELF64 writer details

- ELF header: ET_REL, EM_X86_64, ELFCLASS64, LSB, no program headers.
- Section layout (self-defined, need not be byte-identical to NASM): NULL → user sections in first-appearance order (including empty and nobits sections, all emitted) → `.rela.<name>` immediately after its corresponding section → `.symtab` → `.strtab` → `.shstrtab`.
- Attribute mapping: `progbits/nobits` → `SHT_PROGBITS/NOBITS`; `exec/write/alloc` → `SHF_EXECINSTR/WRITE/ALLOC`; `sh_addralign` = max(attribute `align=N`, in-section `align` directive value, data's natural alignment); `.rela.*` is SHT_RELA (entsize 24), `.symtab` SHT_SYMTAB (entsize 24); sh_link/sh_info per ELF rules.
- Symbol table order (NASM style): NULL symbol → SECTION symbols for each section → user symbols in appearance order (binding: global labels=GLOBAL, others=LOCAL, extern=GLOBAL+SHN_UNDEF); `st_value`=offset within section, `st_size=0` (label distances not counted, linker does not rely on it; `type` only changes the type nibble of `st_info`, see ADR-0046 D6). Section symbols are always `STT_SECTION`; user symbols take `LANG_SYM_*`: `NOTYPE`(0)/`OBJECT`(1)/`FUNC`(2)/`IFUNC`(10), aligned with `STT_*` values. The binding nibble of `st_info` takes `LANG_BIND_*` (LOCAL/GLOBAL/WEAK, aligned with `STB_*`), `st_other` takes `LANG_VIS_*` (DEFAULT/INTERNAL/HIDDEN/PROTECTED, aligned with `STV_*`) — both rewritten by NASM's `weak` and `hidden`/`protected`/`internal`/`default` declarations (TC-129 / ADR-0093), defaulting to GLOBAL/DEFAULT.
- `nobits` section bytes are not written to file (resb only grows sh_size).
- String tables are not deduplicated in the initial version, simply appended.
- Symbol table grouping (clarification of "user symbols in appearance order"): NULL → SECTION symbols for each section → user LOCAL symbols in appearance order → user GLOBAL symbols in appearance order. sh_info = index of the first GLOBAL symbol (ELF requires LOCAL symbols contiguous first, same as NASM).
- `.rela.<name>` is emitted only when that section has relocation entries (same as NASM); "immediately after the corresponding section" in the section layout sequence means relative order.
- **TLS sections (ADR-0283 D4/D5, ELF64 only)**: `.tdata` and `.tbss` are created with `SHF_ALLOC | SHF_WRITE | SHF_TLS` (`0x403`); `.tdata` is PROGBITS with 8-byte default alignment, `.tbss` is NOBITS with 8-byte default alignment. Symbols defined in a `SHF_TLS` section get `LANG_SYM_TLS` (`STT_TLS`, value 6) as their symbol type. `wrt ..tpoff` emits `R_X86_64_TPOFF32` (value 23) as a 4-byte non-PC relocation with the symbol value as addend; width or PC-relative misuse reports `AS256`, and any object format other than ELF64 (including ELF32) reports `AS020`.

## 6. Test plan and CLI

**CLI**: add `-f, --format <bin|elf64>` (default bin); `--format=elf64` requires an assembling mode (`--syntax=tatum` assembling; `--syntax=nasm|masm|asm86` assemble in memory after preprocessing or with `--no-preprocess`; `-E` produces text only and reports `CL006`, ADR-0260), and is mutually exclusive with `--emit-asm` (error).

**Test composition**:

1. **Unit tests** (new `test_lang_obj.c`): byte-level golden for the elf64 writer (deterministic layout, precisely assertable); full coverage of error-path negatives: `org` error under elf64, section attributes error under flat, cross-section difference, extern vs definition conflict, undefined global, extern in arithmetic, `float`/instruction imm8 with symbol reference, rel8 with extern forced near, etc.
2. **Cross-check**: assemble equivalent sources with Tatum `-f elf64` and NASM `-f elf64` respectively (NASM writes `default rel`), compare with MSYS2 `readelf -S/-s/-r` for semantic consistency of sections (name/type/flags/alignment), symbols (name/binding/shndx/value) and relocations (offset/type/target symbol/addend).
3. **Link smoke**: MSYS2 clang64 `ld.lld -m elf_x86_64` links object files produced by Tatum, acceptance = successfully produces ET_EXEC with no errors (NASM objects already validated that the local toolchain works; Windows cannot run ELF executables, run verification left to Linux).
4. **CTest golden cases** + full regression of existing cases (flat binary byte behavior unchanged).
5. **Symbol types**: unit tests directly assert the type nibble of `st_info` and COFF `Type`; semantic cross-check with NASM goes through `tests/manual/check_elf64_cross.py` (manual step); such cases have different sources on the two sides, with the NASM-side source passed via `--nasm-src`.

**Tool paths** (verified locally):

- NASM: `~/github/netwide-assembler/nasm/build/Release/nasm.exe`
- readelf/objdump: `~/Tools/msys64/usr/bin/readelf.exe`, etc.
- Linker: `~/Tools/msys64/clang64/bin/ld.lld.exe` (`-m elf_x86_64`)

**Documentation sync checklist** (AGENTS.md §9, updated with code at implementation time):

- [`docs/syntax-v0.1.md`](syntax-v0.1.md): §9.3 section-attribute syntax and default rules, §9.4 symbol resolution (global/extern, relocations), §9.6 limitations (org vs flat boundary).
- [`docs/design-frontends.md`](design-frontends.md): §2 output and CLI (`-f`).
- [`docs/high-level-design.md`](high-level-design.md): module list gains `lang_obj` (output generation).
- [`docs/plan/roadmap.md`](plan/roadmap.md) §12: P9 changes from "outlook" to in-progress/completion record.
- [`docs/testing.md`](testing.md): test-scale numbers synchronized.

## 7. COFF (win64) writer details

`-f win64` produces COFF AMD64 (`Machine = 0x8664`), sharing the same `LangObj` intermediate representation with ELF64. Decision basis is in ADR-0045; only implementation conventions are recorded here.

### 7.1 File layout

| Region | Size | Notes |
| --- | --- | --- |
| File header | 20 | `TimeDateStamp = 0` (reproducible), `SizeOfOptionalHeader = 0`, `Characteristics = 0` |
| Section header table | 40 × N | Order is the first-appearance order of sections in IR |
| Section data | each section's `bytes.len` | Only `PROGBITS`; **contiguous with no padding** (consistent with NASM measurements) |
| Relocations | 10 × entries per section | Contiguous per section, `PointerToRelocations` points to the first entry |
| Symbol table | 18 × M | Null symbol → one STATIC section symbol + 1 aux per section → remaining symbols |
| String table | 4 + Σ(name+1) | First 4 bytes are the table length (including itself); long names here |

Section header fields: `VirtualSize` always 0 (object file); `SizeOfRawData` writes actual byte count for `PROGBITS`, section size for `NOBITS` with `PointerToRawData = 0` (same as NASM).

### 7.2 Section characteristics

`Characteristics = alignment flags | content flags | access flags`:

- Alignment: `align` folded into `IMAGE_SCN_ALIGN_*` (1…8192, out of range clamped to 8192);
- Content: `.text` (IR has `SHF_EXECINSTR`) → `CNT_CODE`; `NOBITS` → `CNT_UNINITIALIZED_DATA`; others → `CNT_INITIALIZED_DATA`;
- Access: code section `MEM_EXECUTE|MEM_READ`, writable section `MEM_READ|MEM_WRITE`, read-only data `MEM_READ`.

### 7.3 Relocations and addends

COFF has no explicit addend; the addend is implicit in the relocated field. The value currently emitted into the field is exactly the addend, so the writer **only changes the type, not the field**:

| IR type (ELF constant) | COFF type | Notes |
| --- | --- | --- |
| `R_X86_64_64` | `ADDR64` (0x01) | `dq sym`, `mov rax, imm64` |
| `R_X86_64_32` / `32S` | `ADDR32` (0x02) | `dd sym`, `[abs sym]` |
| `R_X86_64_PC32` / `PLT32` | `REL32` (0x04) | `[sym]` (RIP-relative), `call`/`jmp` external targets |
| `R_X86_64_8` / `16` | none | **error at emission**: `COFF (win64) has no 8/16-bit relocation` |

Two notes on PC-relative: ELF's addend is "field − 4" (formula `S + A − P`), while COFF's `REL32` formula is `S + A − (P + 4)`, so the constant in the field is directly A — simply drop that −4 and the final displacement is identical.

### 7.4 Symbol table

- Null symbol occupies index 0 (18 bytes all zero);
- One `IMAGE_SYM_CLASS_STATIC` symbol per section (`SectionNumber = section index + 1`, `Value = 0`) + 1 aux section definition (`Length`, `RelocCount`, 0 line numbers, `CheckSum = 0`, `Number = 0`, `Selection = 0`) — the linker reads it for `SECTION`/`SECREL` and `/Gy` folding;
- `section < 0` (extern) → `EXTERNAL` + section number 0; `global` → `EXTERNAL` + section number; other local symbols → `STATIC` + section number;
- `Type` field: `function` writes `0x0020` (`DTYPE_FUNCTION << 4`), others write 0. NASM's win64 backend only recognizes `function` and rejects `object`; this implementation accepts it and writes `Type` 0 (ADR-0046 D4) — `IMAGE_SYM_TYPE_*` are basic-type codes for debug symbols, not read by the linker, and MSVC likewise writes 0 for data symbols;
- Names ≤ 8 bytes inline, longer names write `/offset` into the string table (same for section names).

### 7.5 Difference list vs ELF64

| Item | ELF64 | COFF (win64) |
| --- | --- | --- |
| Width | 16/32/64 all possible (but 16/32 require flat binary, see §3.3) | 64 only, other widths error directly |
| Addend | explicit field in `.rela.*` | folded into the relocated field |
| 8/16-bit relocation | supported | no corresponding type, error |
| Timestamp / `.file` | none | none (NASM has them, Tatum deliberately omits) |
| Long names | `.shstrtab` | symbol/section names share the string table, expressed as `/offset` |

### 7.6 Verification conventions

**No whole-file byte-for-byte comparison**: NASM writes `TimeDateStamp` (different each time) and a `.file` symbol recording the absolute source path, so byte comparison necessarily fails. Instead structural comparison (`tests/compare_nasm/coff_struct.py`): three tables must be equal — section bytes by name, relocation quadruples `(section name, offset, type, target symbol name)`, and global-symbol set `(name, section name, value, Type)`; `NOBITS` compares size not bytes. Symbol Type is compared too, so the `type` directive (ADR-0046) is also covered; such cases have different sources on the two sides (Tatum writes `type f function`, NASM can only write `global f:function`), so the script accepts an optional second source per case.

## 8. Mach-O (macho64) writer details

`-f macho64` produces Mach-O x86-64 objects (`MH_OBJECT`), also consuming the same `LangObj`. Decision basis is in ADR-0047; only implementation conventions are recorded here.

### 8.1 File layout

| Region | Size | Notes |
| --- | --- | --- |
| Header | 32 | `magic 0xfeedfacf`, `cputype 0x01000007`, `cpusubtype 3`, `filetype 1`, `flags 0` (`0x2000` for `%pragma macho subsections_via_symbols`), `reserved 0` |
| `LC_SEGMENT_64` | 72 + 80 × N | Single unnamed segment: `vmaddr 0`, `fileoff = 32 + sizeofcmds`, `maxprot = initprot = 7` |
| `LC_SYMTAB` | 24 | **not emitted when there are no symbols at all**, `ncmds` correspondingly changes from 2 to 1 |
| Section data | each progbits section | Written in order after rounding each section up by `align`, gaps filled with 0; zerofill sections occupy no file |
| Relocations | 8 × entries per section | Contiguous per section, `reloff` points to the first entry, in ascending `r_address` order |
| Symbol table | 16 × M | `nlist_64`, local definitions → global definitions → undefined |
| String table | 1 + Σ(name+1) | First byte `\0`, appended in symbol-table order, no deduplication |

`vmsize = last section addr + last section size`; `filesize` covers all bytes from `fileoff` to the end of the last progbits section (including alignment padding before the first section). The section header's `align` field holds `log2(section align)`; a `zerofill` section has `offset = 0`.

Only one bit of the header's `flags` is ever set: `MH_SUBSECTIONS_VIA_SYMBOLS` (`0x2000`) when `%pragma macho subsections_via_symbols` (ADR-0094) was written, otherwise always 0. The same pragma also disables short-branch selection per NASM semantics (all `jmp`/`jcc` use near forms, see [`design-frontends.md`](design-frontends.md) §2); the two are halves of the same switch, and the writer only looks at the object's `macho_subsections_via_symbols` field. Same for macho32.

### 8.2 Section name mapping

| IR section name | Segment name | Section name | Section type bits |
| --- | --- | --- | --- |
| `.text` | `__TEXT` | `__text` | `S_REGULAR \| PURE_INSTRUCTIONS \| SOME_INSTRUCTIONS` |
| `.data` | `__DATA` | `__data` | `S_REGULAR` |
| `.bss` | `__DATA` | `__bss` | `S_ZEROFILL` |
| `.rodata` | `__TEXT` | `__const` | `S_REGULAR` |
| other `.foo` | `__DATA` (`__TEXT` if IR has `SHF_EXECINSTR`) | `__foo` | same rule as above |

When a section has relocations, append `LOC_RELOC | EXT_RELOC` (same as NASM). When the concatenated section name (including the `__` prefix) exceeds 15 characters, report `section name '__…' is longer than 15 characters in Mach-O`, without truncation.

### 8.3 Relocations and addends

| IR type | Mach-O type | `pcrel` | `length` | Notes |
| --- | --- | --- | --- | --- |
| `R_X86_64_64` | `UNSIGNED` (0) | 0 | 3 (8 bytes) | `dq sym` |
| `R_X86_64_PC32` | `SIGNED` (1) | 1 | 2 (4 bytes) | `[sym]` (RIP-relative) |
| `R_X86_64_PLT32` | `BRANCH` (2) | 1 | 2 (4 bytes) | `call`/`jmp` external targets |
| `R_X86_64_32` / `32S` | none | — | — | **error at emission**: `has no 32-bit absolute relocation` |
| `R_X86_64_8` / `16` | none | — | — | **error at emission**: `has no 8/16-bit relocation` |

Packing of the `info` word: `symnum` in the low 24 bits, `pcrel` at bit24, `length` at bits25–26, `extern` at bit27, `type` at bits28–31. When `extern = 0`, the low 24 bits hold the **section number** (1-based), which is the local form of "relocation target is the section symbol".

**Implicit addend writeback for PC32**: Mach-O has no explicit addend; `SIGNED`/`BRANCH` semantics are "32-bit displacement from the **end of the instruction**" (`S + A − (P + 4)`, same as COFF `REL32`), and `src/link/link_macho.c` reads the section field and subtracts 4. `resolve_rip_fixes()` stores `addend = field − 4 − tail` (`tail` = trailing immediate bytes). For `tail == 0` the field already holds `addend + 4` and is untouched; for `tail > 0` (`BUG-075` / `TC-472`) the writer patches a per-section copy of the 4-byte `SIGNED`/`BRANCH` field to `addend + 4 = field − tail` before emitting section bytes, so the linker recovers the exact addend. Out-of-range or out-of-bounds fields report `OB002`.

The diagnostic for 32-bit absolute addressing shares the single gate `reloc_add()` (`reloc_type_supported()`) with other formats, so `dd sym`, `mov eax, sym` and `[abs sym]` all report at emission time with line and column numbers.

### 8.4 Symbol table

`nlist_64`: `n_strx u32` + `n_type u8` + `n_sect u8` + `n_desc u16` + `n_value u64`. `n_type`: local definition `N_SECT`(0x0e), global definition `N_SECT|N_EXT`(0x0f), undefined `N_UNDF|N_EXT`(0x01); NASM `private_extern` adds `N_PEXT`(0x10) only to **defined** symbols → `0x1f`, undefined externs remain `0x01` (TC-129 / ADR-0093); `n_sect` is the 1-based section number, 0 for undefined; `n_desc` always 0. Section symbols do not enter the Mach-O symbol table (the concept does not exist there), only user symbols are written.

The `type` directive (ADR-0046) is **accepted but produces no bytes** under macho64: `nlist_64` has no size field and no function/object type bits.

### 8.5 Difference list vs NASM

| Item | Tatum | NASM 3.02 |
| --- | --- | --- |
| Section `align` / inter-section gaps | real alignment (16/8), zeros in file | always 0, contiguous |
| In-section relocation order | ascending `r_address` | creation order (measured descending) |
| `__text` for pure `.bss` source | not added | adds one with `size 0` |
| Unknown section name | auto-mapped (`__foo`) | reports `unknown section name`, requires two-part `section __DATA,mysec` |

### 8.6 Verification conventions

No whole-file byte-for-byte comparison: items 1 and 2 above misalign `addr`/`offset`/`vmsize`/`filesize` entirely. Instead structural comparison (`tests/compare_nasm/macho_struct.py`), comparing five groups of facts: header fields (`magic` through `sizeofcmds`), the single unnamed segment's `vmaddr`/`maxprot`/`initprot`, sections' `(sectname, segname, size, flags, bytes)`, relocation **set** `(section name, offset within section, pcrel, length, extern, type, target symbol name)`, and symbol **set** `(name, n_type, section name, n_value − section addr)`.

`type` cases have different sources on the two sides: Tatum writes `type f function`, NASM's macho64 has no symbol-type syntax, so the assertion is "adding `type` leaves the artifact byte-identical".

## 9. 32-bit object files (elf32 / win32 / macho32)

`-f elf32` / `-f win32` / `-f macho32` produce i386 objects, consuming the same `LangObj`. Decision basis is in ADR-0048; only implementation conventions are recorded here.

### 9.1 Common conventions

| Item | Rule |
| --- | --- |
| `bits` | All three formats **accept only `bits 32`**, and the default is 32; `bits 16`/`bits 64` report `format 'elf32' requires bits 32` |
| `[sym]` | No RIP-relative at 32 bits: symbolic displacement without a base is **absolute** `disp32` (`R_386_32`/`DIR32`/`VANILLA pcrel=0`), and `[abs sym]` is equivalent |
| `mov eax, [g]` | Hits `A0–A3` (moffs), offset field goes through relocation; same mapping as `dd g` |
| `dq sym` | **rejected at emission**: `<fmt> has no 64-bit relocation; use 'dd' or a 64-bit output format` |
| `db`/`dw` symbols | supported in elf32 (`R_386_8`/`R_386_16`) and macho32 (`VANILLA` len=0/1); win32 reports `COFF (win32) has no N-bit relocation` |
| Addends | ELF32 REL has no explicit addend → writer back-patches `addend` into the field; COFF64 uses `REL32_1..5` for PC32 tails; Mach-O (32/64) back-patches PC-relative 4-byte fields to `addend + 4` (`BUG-075` / `TC-472`); Mach-O 32 absolute fields are not rewritten |
| Alignment and ordering | Follow the 64-bit conventions: section `addr`/`offset` rounded up by `align` with zero fill, in-section relocations in ascending `addr` order |

The 32-bit COFF and Mach-O writers are the `is64 = false` branches of `coff_write(obj, out, is64)` / `macho_write(obj, out, is64)` — **one copy of code for the structurally identical form**, differing only in a few constants and one relocation mapping table.

### 9.2 ELF32 (elf32)

| Region | Size | Notes |
| --- | --- | --- |
| `Ehdr` | 52 | `ELFCLASS32`, `EM_386`(3), `ET_REL`, `e_ehsize 52`, `e_shentsize 40` |
| Section data | each progbits section | Rounded up by `align` with zero fill; NOBITS occupies no file |
| `.rel.<name>` | 8 × entries | Immediately after user sections; `link` = `.symtab` index, `info` = target section index, `entsize` 8, `sh_addralign` 4 |
| `.symtab` | 16 × N | `Elf32_Sym`: `name/value/size u32` + `info/other u8` + `shndx u16` |
| `.strtab` / `.shstrtab` | 1 + Σ | Isomorphic to 64-bit |

Section order: NULL → user sections (IR first-appearance order) → `.rel.<name>` → `.symtab` → `.strtab` → `.shstrtab` (consistent with the ELF64 writer; NASM's section numbering differs, but the numbers have no semantics).

`r_info` is `sym << 8 | type` (**not** ELF64's `sym << 32`).

### 9.3 COFF i386 (win32)

Structure is identical to win64 (file header 20, section header 40, symbol 18, relocation 10), differing only in two places:

| Item | win32 |
| --- | --- |
| `Machine` | `0x014C` |
| Relocation types | `R_X86_64_32`/`32S` → `IMAGE_REL_I386_DIR32`(0x6), `PC32`/`PLT32` → `IMAGE_REL_I386_REL32`(0x14); no usable 8/16-bit types (rejected at emission) |

`TimeDateStamp = 0`, no `.file` (reproducible); null symbol + one `STATIC` section symbol per section + 1 aux share the same code as win64.

### 9.4 Mach-O i386 (macho32)

| Region | Size | Notes |
| --- | --- | --- |
| Header | 28 | `magic 0xfeedface`, `cputype 7`, `cpusubtype 3`, `filetype 1`, `flags` as above (`0` or `0x2000`) (no `reserved`) |
| `LC_SEGMENT` | 56 + 68 × N | Fields half as wide; `vmaddr 0`, `prot 7/7` |
| `LC_SYMTAB` | 24 | Not emitted when there are no symbols |
| Section data | each progbits section | Rounded up by `align` with zero fill, zerofill occupies no file |
| Relocations | 8 × entries | Ascending `r_address` |
| Symbol table | 12 × M | `nlist`: `n_strx u32` + `n_type u8` + `n_sect u8` + `n_desc u16` + `n_value u32` |

Relocations: i386 has **only `GENERIC_RELOC_VANILLA`(0)**, with all semantics in `pcrel`/`length`:

| IR type | `pcrel` | `length` | Notes |
| --- | --- | --- | --- |
| `R_X86_64_32`/`32S` | 0 | 2 (4 bytes) | **legal** — absolute addresses are normal in 32-bit images (opposite of macho64) |
| `R_X86_64_PC32`/`PLT32` | 1 | 2 | `call`/`jmp`/`[sym]` |
| `R_X86_64_16` | 0 | 1 | `dw sym` |
| `R_X86_64_8` | 0 | 0 | `db sym` |
| `R_X86_64_64` | — | — | rejected at emission |

### 9.5 Difference list vs NASM

| Item | Tatum | NASM 3.02 |
| --- | --- | --- |
| Addend in pc-relative field | writes 0 (consistent with our own macho64, relies on relocation) | macho32 writes `0 − end-of-instruction offset` (`call` → `fbffffff`) |
| Local-symbol relocation | points to the real symbol, field writes 0 | points to the section symbol, field writes offset within section |
| `extern` bit for macho32 local targets | `extern=1` + symbol index | `extern=0` + section number |
| Section `align` / gaps | real alignment, zeros filled | macho32 always 0, elf32/win32 by element width |
| ELF32 section numbering | user sections → `.rel.*` → `.symtab`… | `.text`/`.data`/`.shstrtab`/`.symtab`/`.strtab`/`.rel.*` |
| COFF `.rodata` section flags | data/readable | treated as a code section (`0x60500020`) |
| COFF null symbol | written (`IMAGE_SYM_CLASS_NULL`) | not written |

The first three only affect the addend/target encoding in fields, **relocation semantics are equivalent**; once ld is verified on real machines they will be unified per actual acceptance (ADR-0048 §5 items 3, 4).

### 9.6 Verification conventions

The same source is fed to all three formats and compared structurally with NASM's output for the same format (`tests/compare_nasm/obj32_struct.py`, 4 cases × 3 formats): format identifiers and structural sizes, sections' `(name, size, bytes)`, relocation set `(section name, field offset, normalized type, target)`, and symbol set `(name, binding, containing section, value within section[, COFF Type])`.

- **Relocation fields are zeroed before byte comparison**: where the addend lives is a format detail (first three items of §9.5).
- Defined targets are folded into "section + effective offset within section (symbol value + field value)", undefined targets compare by symbol name.
- Does not compare `align`, section file offsets, Mach-O `addr` and the `LOC/EXT_RELOC` bits of section flags, or COFF section flags (ALIGN bits + `.rodata` classification difference).
- win32 16/8-bit cases require **both sides to fail** (NASM also does not support them).

## 10. OMF (16/32-bit, omf, ADR-0223 / ADR-0224)

- **Scope**: `tatum -f omf` produces the Intel OMF-51 subset: 16-bit sections for `tatum-link` to generate MZ EXE or `.COM`; 32-bit sections write OMF-386 records, which `tatum-link` reads to generate PE32 (ADR-0225) and can also be consumed by external toolchains. Accepts `bits 16` and `bits 32`, `bits 64` reports `AS283`.
- **Records**: `THEADR` (module name `tatum`) → `LNAMES` → `SEGDEF*` → `GRPDEF*` → `PUBDEF` → `EXTDEF` → `COMDEF*` → `LEDATA`/`LIDATA`/`FIXUPP`* → `MODEND`; `COMENT` is not written and ignored when read by the linker.
- **Length and checksum**: each record is `type(1) + length(2, including checksum) + data + checksum(1)`; `length` includes the checksum, and the byte sum of the whole record mod 256 is 0. SEGDEF's segment/class/overlay names, PUBDEF's group/segment, EXTDEF/PUBDEF's type index and FIXUPP's frame/target datum are all 1- or 2-byte variable-length indices (`0x80 | high 7 bits` plus low 8 bits).
- **Segments**: SEGDEF's ACBP writes `0x68` (paragraph alignment, public combination, 16-bit section) or `0x69` (same combination plus P=use32, 32-bit section); segment length, name and class name come from `LangObjSection`; executable segment class name `CODE`, `NOBITS` segment class name `BSS`, others `DATA`. One `LEDATA` per 1 KiB, with corrected fields not crossing block boundaries.
- **Width and record width (ADR-0224)**: section-level `bits` determines SEGDEF's P bit; segment length ≤ `0xFFFF` uses `SEGDEF(0x98)` + 2-byte length, above uses `SEGDEF32(0x99)` + 4-byte length; PUBDEF uses `0x90` if all symbol offsets in the segment are ≤ `0xFFFF`, otherwise the whole record uses `0x91` + 4-byte offsets; `LEDATA`/`LIDATA` choose `0xA0`/`0xA2` (2 bytes) or `0xA1`/`0xA3` (4 bytes) by block offset, `LIDATA32`'s Repeat Count is 4 bytes while Block Count remains 2 bytes; `MODEND` writes `0x8B` when the image contains 32-bit sections. Multiple `bits` within one section use the last value (OMF segment attributes have only one bit).
- **Repeated data**: a repeated string within a 1 KiB block with period 1–4 bytes, expansion length at least 8 bytes and an integer multiple of the period is written as `LIDATA` (16-bit sections `0xA2`, 32-bit sections `0xA2/0xA3` by offset, ADR-0223 D13 / ADR-0224 D4): `Repeat Count = expansion length / period`, `Block Count = 0`, literal `count = period` followed by the period bytes; relocation fields (2 or 4 bytes) bypass as `LEDATA`, with `FIXUPP` immediately following their data record. Only flat literal blocks are written, no nested blocks.
- **Groups**: `--syntax nasm`'s `group <name> <sec>...` writes `GRPDEF` (`0x9A`): group name `LNAMES` index + each member `0xFF + SEGDEF index`. The group name is also registered as a symbol with `section == LANG_SEC_GROUP`; `mov ax, dgroup` produces a segment-base fixup whose target is the group. In-group offset fixups for a group frame are still handled as 16-bit fields.
- **Symbols**: globally defined symbols are written as `PUBDEF` (group field is the owning group index, 0 if none), undefined external symbols as `EXTDEF`; local symbols are not published, and references to symbols defined in this file have `FIXUPP` point directly to their `SEGDEF`, with the target offset left in the field (absolute) or Target Displacement (pc-relative).
- **Common symbols**: `--syntax nasm`'s `common name size[:align]` writes `COMDEF` (`0xB0`, ADR-0223 D11): `name` + type index `0` + data type `0x61` (near) + communal length `size/align` + segment alignment `align`, with values encoded variably as `0x81/0x84/0x88`. The external index space is fixed as "all `EXTDEF` first, then all `COMDEF`", and `FIXUPP` references a common symbol with an external target (16-bit offset `0x56`, `SEG` as `0x56` + `LOC=2`). For a pure 16-bit module `size` must be `1..65535`; when 32-bit sections are present it is relaxed to `0xFFFFFFFF` (ADR-0224 D7). `align` defaults to 1 and must divide `size`, else `AS285`.
- **Fixups**: internal `LANG_R_X86_64_16` writes a 16-bit in-segment offset (M=1); when the target is in a group the frame writes the group (`FIXDAT=0x14` + group index + segment index), otherwise `FIXDAT=0x54` segment target / `0x56` external target. `LANG_R_X86_64_PLT32` writes the pc-relative near call/jmp (M=0; segment target uses `FIXDAT=0x50` + target displacement, external target uses `0x56`). `LANG_R_SEG16` (`SEG sym` and bare group names) writes a segment-base fixup (`LOC=2`, M=1, no target displacement, field writes 0): the target for a group name or a symbol in a group is the group (`FIXDAT=0x55` + group index), otherwise `0x54` segment / `0x56` external. The 4-byte segment base of 32-bit sections uses `LANG_R_SEG32` to write `LOC=13` (M=1, no target displacement, 4-byte field of 0, ADR-0230): segment target `0x54`, external target `0x56`, group target reports `AS020` at emission; a 2-byte field still uses `SEG16`/`LOC=2`. 32-bit sections (ADR-0224 D6) additionally have `LANG_R_X86_64_32`/`32S` (`LOC=9`, M=1) and 32-bit `PLT32` (`LOC=9`, M=0), recorded with `FIXUPP32(0x9D)` and a 4-byte target displacement; 16-bit sections still use `0x9C`/2 bytes.
- **Far pointers (ADR-0229)**: `jmp/call far <sym>` is accepted only under `-f omf` with `bits 16/32`, where `sym` is a label in this file, an `extern` or `common` symbol (a group name reports `AS282`, a width prefix reports `AS058`). The internal type `LANG_R_FAR16` writes a 16:16 pointer (2-byte offset + 2-byte selector), `LANG_R_FAR32` writes a 48-bit pointer (4 + 2). Field conventions match NASM's offset half: the offset field holds "symbol offset + addend" and the selector writes 0; `FIXUP` is `M=1`, `P=1`, `FRAME=5` (target frame), segment target `FIXDAT=0x54`, external target `0x56`. 16-bit sections write a single `LOC=3` (`0x9C`), 32-bit sections a single `LOC=11` (`0x9D`); the whole pointer is within one `LEDATA` block, does not cross a 1 KiB boundary, and repeated strings bypass. 8-bit and 64-bit relocations report `AS020` at emission.
- **Diagnostics**: `AS020` (no corresponding OMF relocation), `AS283` (OMF accepts only bits 16 or bits 32), `AS284` (invalid `group` declaration), `AS285` (invalid `common` declaration), `OB004` (segment length/symbol offset exceeds the corresponding width or name exceeds 255 bytes).
- **Differences from NASM**: does not write NASM's `COMENT` or the "The Netwide Assembler" comment; segments default to paragraph alignment (NASM defaults to byte); `THEADR` module name is fixed as `tatum`; `MODEND` has no start address; repeated strings use `LIDATA` (NASM 3.02 still writes `LEDATA`); NASM strips the leading dot from OMF section names (`.text` → `text`), while `tatum` retains the source name. Far pointers (ADR-0229): NASM writes two records `LOC=9`/`LOC=1` + `LOC=2`, while `tatum` writes a single `LOC=11`/`LOC=3`; the offset field and addend conventions are the same, and link results agree after semantic normalization. Apart from these registered differences, record layout, variable-length indices and FIXUPP bit fields match NASM `-f obj`.
- **Verification**: `tests/unit/test_lang_omf.c` checks bytes and checksums record by record (including 16/32-bit record selection, `LIDATA` record bodies and relocation bypass), `tests/link/dos_omf_e2e.py` performs 16-bit structural Goldens and, when NASM is available, cross-reads `nasm -f obj` output, `tests/link/omf32_writer.py` performs structural Goldens for 32-bit records and compares semantic models with NASM's `use32` output, and `tests/link/omf32_link.py` performs structural and run Goldens for OMF-386 → PE32 (including NASM `use32` interoperability and negatives).

## 11. Open items

- None (CLI and test plan finalized with §6; the three 32-bit formats are in §9).

## 12. Reflect metadata sections (`.tatum.symtab` / `.tatum.strtab`, ADR-0251 / TC-402)

- **Scope**: default tatum dialect only; `-f bin`, `-f elf64` and `-f win64` emit the sections on demand; `macho64`, `elf32`, `win32`, `macho32` and `omf` report `AS294` and dynamic ELF (`-l`) reports `LK009`. No `reflect` directive means neither section exists and output bytes are unchanged.
- **Assembler emission**: `reflect start, end` creates `.tatum.symtab` (align 8) and `.tatum.strtab` (align 1) lazily as `PROGBITS` with alloc and read-only attributes. Pass 1 reserves 24 bytes per record and interns the `start` label name (NUL-terminated, deduplicated per object); pass 2 validates both labels and writes the record. `.tatum.symtab` holds back-to-back 24-byte little-endian records: `u64 start` VMA, `u64 end` VMA, `u32 name_off` into `.tatum.strtab`, `u32 flags` (0). In `-f bin` the addresses are final; in object output they are `R_X86_64_64` (ELF64) / `ADDR64` (COFF) relocations with addend 0 and name the two labels. `reflect` does not switch the current section.
- **Object sections**: `.tatum.symtab` and `.tatum.strtab` keep their own names in ELF64 and COFF objects (the ELF64 reader always parses the section-name string table and `link_sec_is_first` preserves both names). `reflect` is invalid for 32-bit, Mach-O and OMF objects, so only ELF64 and COFF64 inputs carry them.
- **Linker merge**: `link_section_append` records the output offset, length and input-object index of every `.tatum.*` chunk. After layout, `link_tatum_merge` pairs each `.tatum.symtab` chunk with the `.tatum.strtab` chunk of the same input object, verifies the chunk length is a multiple of 24 and each `name_off` lies inside that object's string table, and adds the source string table's base in the merged section to `name_off`. Record order follows section concatenation order; strings are not deduplicated across objects. Malformed metadata reports `LK008`.
- **Boundary symbols**: `__tatum_symtab_start`, `__tatum_symtab_end`, `__tatum_strtab_start` and `__tatum_strtab_end` extend the ADR-0245 `PROVIDE` set and resolve to final VMAs in static ELF64, static PE32+ and `--oformat=binary`; a missing section yields a zero-length range at 0 and a user definition wins.
- **Output order and names**: `.text → .rodata/.rdata → .tatum.symtab → .tatum.strtab → .data → .bss` in ELF64 (`k_order`), PE32+ (`build_order`) and flat binary (`bin_collect`). Both sections are read-only (`SHF_ALLOC` in ELF64; `0x40000040` in PE32+). PE section headers keep only 8 bytes of a name, so both appear as `.tatum.s`; consumers locate them through the boundary symbols.
- **Verification**: `tests/unit/test_lang_asm.c` (records, relocations, dedup, local labels, `AS289`–`AS294`, `AS242`), `tests/unit/test_link_bin.c` / `tests/unit/test_link_merge.c` (order, merge offsets, boundary symbols, `LK008`), and `tests/link/bin_e2e.py` / `elf64_e2e.py` / `pe64_e2e.py` (two-object links in all three formats, dynamic-ELF rejection, malformed input).

## 13. Symbol inspection (`tatum-nm`, ADR-0262 / TC-416)

TC-424 extends inspection to GNU/SVR4 ELF archives (ADR-0263). The archive reader
provides member bytes to `link_elf_load_mem` without writing temporary files.
Each member is rendered independently in archive order, with a member header.
The CLI header and error rules are specified in `design-frontends.md` §3.

- **Scope**: `tatum-nm` lists ELF64/ELF32 relocatable objects, standalone COFF/Mach-O/OMF objects, and archives of those formats to stdout. The `-S`/`-g`/`-u`/`-n` flags apply to each member. `src/nm/nm_elf.c` reuses `link_elf_load_file` and `link_elf_load_mem` with `emit_debug = true` to register `.symtab` names and `st_size` for rendering; Mach-O and OMF readers are described in §13.2.
- **Type letters** (ADR-0262 §D4): the binding × section-class mapping derives GNU `nm`-compatible letters — `T`/`t` text, `D`/`d` data, `B`/`b` bss, `R`/`r` read-only data, `A`/`a` absolute, `U` undefined, `W` weak function (weak `.text`), `V` weak object (weak `.data`/`.bss`/`.rodata`), `?` for any unsupported section. Local binding lowers the letter, global keeps it uppercase, weak selects `W`/`V` by section class; undefined (`sec == -1`) is always `U`, absolute (`sec == -2`) is `A`/`a`. ELF `.tdata` maps to `D`/`d` and `.tbss` to `B`/`b` (ADR-0283 D8).
- **Output layout**: `<address> [<size>] <type> <name>`, one symbol per line; the size column appears only with `-S`. Address and size are zero-padded hexadecimal, 16 digits for ELF64 and 8 for ELF32. Undefined symbols print a space-aligned blank address and omit the size column under `-S`; defined symbols print `st_size` as the size (zero for tatum-emitted objects). `-g` keeps only global/weak symbols, `-u` keeps only undefined symbols. Default order is by name (byte-wise `strcmp`); `-n` orders by ascending address with undefined symbols last.
- **Diagnostics and exit codes** (INV-07): the listing goes to stdout (binary mode on Windows so `\n` is not rewritten to `\r\n`), diagnostics go to stderr with the `NM` prefix — `NM001` usage/option errors (exit 2), `NM002` cannot open input, `NM003` invalid x86 ELF, COFF, Mach-O or OMF relocatable object, `NM004` unsupported architecture or file type (exit 1). Exit code `0` on success, `1` on a runtime/unsupported-file error, `2` on a usage error.
- **Verification**: `tests/nm/nm_e2e.py` assembles `tests/nm/fixtures/nm_basic.asm` in place with `tatum -f elf64` and byte-compares the `tatum-nm` output for the default/`-n`/`-g`/`-u`/`-S` modes, plus the nonzero-exit paths (missing file, non-ELF input).

### 13.1 Standalone COFF objects (ADR-0265 / TC-426)

The read-only COFF reader preserves original symbol names and section-relative
values for i386 and AMD64. It validates section, symbol and string table bounds,
skips auxiliary and section records, and classifies symbols using section flags
and storage classes. It shares the output filters and sorting with the ELF
reader. Common symbols use `C`, and undefined weak externals use `w`.
COFF sizes without an explicit value print zero under `-S`. COFF libraries,
import objects and bigobj remain outside this scope.

### 13.2 Mach-O, OMF and archive dispatch (ADR-0283 D8 / TC-466)

- **Mach-O (`src/nm/nm_macho.c`)**: reads little-endian 64-bit (`0xFEEDFACF`) and 32-bit
  (`0xFEEDFACE`) `MH_OBJECT` x86 files. Symbol value is `n_value`; section symbols map by
  section flags/segment: `__TEXT,__text` or instruction sections → `T`/`t`, `__data` → `D`/`d`,
  `__bss`/`S_ZEROFILL` → `B`/`b`, `__const` and other read-only sections → `R`/`r`, `N_ABS` →
  `A`/`a`. `N_UNDF` with value 0 → `U`, non-zero → `C`; weak definitions (`N_EXT | N_WEAK_DEF`)
  → `W`/`V`, other unsupported kinds → `?`. Debug (`N_STAB`) entries are skipped. Address width
  is 16 hex digits for 64-bit and 8 for 32-bit; `-S` prints size 0. Fat/universal, big-endian,
  non-x86 and non-`MH_OBJECT` inputs report `NM004`; malformed tables report `NM003`.
- **OMF (`src/nm/nm_omf.c`)**: parses `THEADR` (must be first), `LNAMES`, `SEGDEF`/`SEGDEF32`,
  `PUBDEF`/`PUBDEF32`, `EXTDEF`, `COMDEF`, `MODEND` and validates record framing/checksums.
  `PUBDEF` letters follow segment class/name: `CODE` → `T`, `BSS`/`STACK` → `B`, `CONST` and
  other read-only classes → `R`, otherwise `D`; address is the segment-relative offset.
  `EXTDEF` → `U`. `COMDEF` (`dtype 0x61`) → `C` with address `len * align`. Width is 4 hex
  digits for pure 16-bit modules and 8 when any 32-bit segment (`acbp` P bit) exists; `-S`
  prints size 0. Malformed OMF reports `NM003`.
- **Archive dispatch (`src/nm/nm_archive.c`)**: standalone files and archive members are
  dispatched by content magic rather than filename: ELF (`7F ELF`), COFF (`0x014C`/`0x8664`),
  Mach-O little-endian (`0xFEEDFACF`/`0xFEEDFACE`), and OMF (first record byte `0x80`). Archive
  output prints `member:` or `path:member:` headers; GNU/SVR4, Microsoft and Darwin/BSD archives
  are read through `ar_lib.c`.
- **Verification**: `tests/nm/nm_e2e.py` covers ELF `.tdata`/`.tbss` letters, Mach-O 64/32 and
  OMF 16/32 listings and filters, `NM003`/`NM004` negatives, and archive dispatch via `tatum-ar`.
