---
title: "Add a declarative linker script subset and --keep-section to tatum-link"
adr_id: ADR-0279
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# ADR-0279 Add a declarative linker script subset and `--keep-section` to `tatum-link`

## 1. Context

`docs/plan/p30-toolchain-maturity-plan.md` §5 defines Batch 3A (`TC-463`, L2, P26-M2) as a
lightweight declarative linker script for `tatum-link` plus `--keep-section` (closing
`ADR-0246` D5), applying to static ELF64, ELF32 and `--oformat=binary`. Current state:

- `tatum-link` has no script support. Static ELF layout is fixed (`src/link/link_elf_out.c`
  `k_order`, two `PT_LOAD` segments, `vaddr = image_base + rva`); `--lma-base` (ADR-0240) is
  one linear LMA base; `--oformat=binary` with `--section-first` (ADR-0246) orders a few
  named sections but has no address control, no symbol assignment, and no per-section LMA.
- Every address computation assumes one 64-bit base plus a 32-bit section offset:
  `LinkOutSection.rva` is `uint32_t` (`src/link/link_internal.h`), and `link_elf_relocs_apply`
  (`src/link/link_elf_out.c`), `link_relocs_apply` (`src/link/link_pe.c`) and
  `link_synth_resolve` (`src/link/link_merge.c`) compute `image_base + sec->rva`. A kernel
  whose VMA is high-half (`0xFFFFFFFF80000000`) while its LMA is low (`0x100000`) cannot be
  represented by one base plus 32-bit offsets.
- The ELF64/ELF32 and COFF readers fold allocatable input sections by flags
  (`elf_canon` / `coff_canon`) into `.text`/`.rodata`/`.data`/`.bss`; only names in
  `img->section_first` survive (`link_sec_is_first`, used by `link_elf.c` and `link_coff.c`).
  The ELF writer (`collect()` in `link_elf_out.c`) only emits names from `k_order`, so a
  retained custom section cannot appear in ELF output.
- `link_synth_resolve` recognizes a fixed list of 15 boundary names (`link_synth_name` in
  `src/link/link_image.c`). `ADR-0246` D5 deferred `--keep-section <name>` and its
  `__start_<name>`/`__stop_<name>` symbols until a consumer appeared; the plan now schedules
  it.
- Native `tatum` source cannot spell a symbol containing a dot after a leading identifier:
  a label `__start_.drivers` is lexed as the local label reference `.drivers` (`AS025`,
  measured with `build/debug/bin/tatum.exe --syntax=tatum -f elf64` on 2026-12-28). The GNU
  ld convention `__start_<raw section name>` is therefore not referenceable from tatum source
  for the typical dotted section names (`.drivers`, `.init_array`).

This ADR decides the script grammar, the per-section 64-bit address model, the ELF and flat
binary output contracts, and the `--keep-section` boundary-symbol naming.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-463` (`Draft`) on 2026-12-28
with no implementation code, then promoted `Proposed` → `Accepted` (`version: 0.2`) and
`TC-463` confirmed (`Draft` → `Confirmed`) by owner instruction on 2026-12-28, before any
implementation code.

## 2. Decision

Both parts are L2 (public CLI options, new layout model, new diagnostic codes). Each part is
independently implementable and testable; a reviewer may split the batch after this ADR.

### D1 — CLI options and gating

- `-T <file>` (long `--script <file>`): read one linker script. At most one `-T`; a second
  `-T` reports `LK009`.
- `--keep-section <name>`: repeatable, order-preserving. `<name>` must be non-empty, at most
  255 bytes and contain no whitespace; invalid names report `LK009`. Duplicate names are
  accepted as a no-op (first occurrence keeps its position).
- `-T` is accepted only for **static ELF64/ELF32 output** (`FMT_ELF`, no `-l`, no
  `--dynamic-linker`) or **`--oformat=binary`** with ELF or COFF inputs. It is rejected with
  `LK009` (exit 2) for PE, Mach-O, OMF, `--target=kex`, dynamic ELF (`-l` or
  `--dynamic-linker`), `-g`/`--emit-symtab`, `--lma-base`, and `--section-first` (the script
  owns ordering and LMA).
- `--keep-section` is accepted for static ELF64/ELF32 output (including with `-g`) and for
  `--oformat=binary` with ELF or COFF inputs. It is rejected with `LK009` for PE, Mach-O,
  OMF, `--target=kex`, and dynamic ELF. It may be combined with `--section-first` in binary
  output (`--section-first` keeps its existing placement rule).
- `-e <symbol>` overrides a script `ENTRY(symbol)` when both are given; no diagnostic. With
  `-T` and neither `-e` nor `ENTRY`, ELF output reports `LK009` (entry required), binary
  output keeps `-e` optional as in ADR-0246 D6.
- With `-T`, `--image-base` sets the initial location counter (default unchanged: ELF
  `0x400000`/`0x08048000`, binary `0`). Explicit script addresses override it.

### D2 — Script grammar (self-contained subset)

Lexical rules: ASCII whitespace; `/* ... */` comments (non-nested; unterminated is a syntax
error); decimal or `0x`/`0X` hexadecimal integers; identifiers/section names are
`[A-Za-z_.][A-Za-z0-9_.]*` (patterns may additionally end in `*`); no string or character
literals, no `#` comments, no macros. Keywords: `ENTRY`, `SECTIONS`, `AT`, `ALIGN`. Names are
case-sensitive. Errors report the script path and 1-based line number.

```text
script      := ( "ENTRY" "(" name ")" | "SECTIONS" "{" stmt* "}" )*
stmt        := assignment | outsec
assignment  := ( "." | name ) "=" expr ";"
outsec      := name attr* ":" "{" item* "}"
attr        := expr | "AT" "(" expr ")" | "ALIGN" "(" expr ")"
item        := "*" "(" pattern+ ")" | assignment
pattern     := name | prefix "*"        ; "*" alone matches any remaining section
expr        := 64-bit unsigned arithmetic over literals, earlier script symbols, ".",
               "ALIGN" "(" expr ")", unary "+"/"-", binary
               "* / % + - << >> & ^ |", parentheses (C precedence)
```

- `ENTRY` and `SECTIONS` may appear at most once each, in either order; `SECTIONS` is
  required. Missing, duplicate or unknown top-level constructs are semantic/syntax errors
  (`LK031`/`LK032`).
- In an output section header, the bare `expr`, `AT(expr)` and `ALIGN(expr)` are each allowed
  at most once, in any order. `ALIGN(N)` requires `N` to be a positive power of two.
- Output section names must be unique; duplicate names report `LK032`.
- Inside an output section block, `.` is the current absolute VMA (`section VMA + current
  size`). `. = expr;` requires `expr >= VMA + current size` and grows the section to that
  offset (zero padding for PROGBITS, size growth for NOBITS). `name = expr;` defines an
  absolute symbol at `expr`.
- Outside blocks, `.` is the global location counter (initially `--image-base`). `. = expr;`
  sets it; `name = expr;` defines an absolute symbol. Arithmetic is `uint64_t` (wrapping);
  division/modulo by zero, an undefined symbol in an expression, or an `ALIGN` value that is
  not a positive power of two reports `LK032`. Input-defined symbols and `ADDR`/`SIZEOF` are
  not available in expressions.
- A script assignment that redefines a symbol already strongly defined by an input reports
  `LK004`; a symbol referenced by inputs and defined by a script assignment resolves without
  `LK005`.

### D3 — Input-section matching and name preservation

- Script patterns and `--keep-section` names are collected before inputs are loaded. The
  ELF64/ELF32 and COFF readers preserve the real input section name (instead of folding to
  the canonical four) when the name matches any script pattern or a `--keep-section` name;
  this generalizes `link_sec_is_first` into a keep-name predicate used by both readers and
  by archive members loaded later. Without `-T`/`--keep-section` every reader folds exactly
  as today.
- Script output sections are created in `img->secs` in script order before loading. For each
  allocatable input section, the first matching pattern in script order selects its output
  section; if no pattern matches the real name, the section folds canonically and joins the
  script output section of that canonical name (e.g. `.text.foo` folds into a script `.text`
  when no pattern matches `.text.foo`). Every non-empty output section after loading must be
  a script output section; otherwise the link fails with `LK032` naming the section (no
  silent orphan placement).
- Claimed inputs merge in input order through the existing append path. A script output
  section takes the OR of its inputs' flags, the maximum of its inputs' alignments and its
  `ALIGN(N)` value, and is `bss` only when all inputs are `SHT_NOBITS`. Mixing PROGBITS and
  NOBITS inputs in one output section reports `LK032`. A script output section that claims
  no input has size 0, alignment from `ALIGN(N)` or 1, flags `SHF_ALLOC`, and emits no
  `PT_LOAD`.

### D4 — Script layout and address model

- `LinkOutSection` gains `uint64_t vma` and `uint64_t lma`, valid in script mode. In script
  mode all address math (relocation targets, symbol values, boundary symbols, entry) uses
  `sec->vma` directly instead of `image_base + rva`; the existing `image_base + rva` paths
  are unchanged when no script is active, so all existing outputs stay byte-identical.
- Output section placement in script order: effective alignment `A` = max(all claimed input
  alignments, `ALIGN(N)` if given, 1). VMA = explicit expression if given, else
  `align_up(cursor, A)`. An explicit VMA not divisible by `A` reports `LK033`. LMA =
  `AT(expr)` if given, else VMA. `cursor` becomes `VMA + size`.
- After placement, any two output sections with `size > 0` whose `[VMA, VMA+size)` ranges
  intersect report `LK033`; the same check applies to `[LMA, LMA+size)` ranges. There is no
  monotonicity requirement on explicit addresses; `. = expr;` may move the cursor freely as
  long as no placed ranges overlap.
- 32-bit ELF/binary requires every VMA, LMA and end address to fit in 32 bits; 64-bit
  overflow is also checked; violations report `LK008` (consistent with ADR-0240 D1).
- Entry resolution: `-e` symbol, else `ENTRY` symbol, else ELF `LK009` / binary none. The
  symbol may be defined by an input or by a script assignment; undefined reports `LK010`.
- Boundary symbols (`link_synth_resolve`) in script mode: `__image_start` = lowest VMA among
  present output sections (or `--image-base` if none); `_end`/`__kernel_end` = highest
  `VMA + size` (or `--image-base`); `__text_start/_end`, `__rodata_start/_end`,
  `__data_start/_end`, `__bss_start/_end` = the VMA range of the same-named output section
  when present, else both equal `_end`; `__tatum_symtab_*`/`__tatum_strtab_*` keep the
  existing rule (range of the same-named section, else 0).

### D5 — `--keep-section` and boundary symbols

- Without `-T`, a kept input section becomes its own output section named `<name>`.
  - Flat binary: kept sections are placed after the canonical `.bss` in `--keep-section`
    command-line order (non-empty only); a kept NOBITS section contributes no file bytes.
  - Static ELF: kept non-writable sections are placed in the RX group after `.rodata`;
    kept writable sections are placed in the RW group after `.data` (before `.got`), in
    command-line order; each keeps its name, flags and alignment and stays inside the
    matching existing `PT_LOAD`. Existing outputs without `--keep-section` are unchanged.
- Boundary symbols: for each kept `<name>`, the stem is `<name>` with a leading `.` removed
  and every character outside `[A-Za-z0-9_]` replaced by `_` (e.g. `.drivers` →
  `__start_drivers` / `__stop_drivers`; `.init_array` → `__start_init_array`). Two kept names
  mapping to the same stem report `LK032`. The symbols follow ADR-0245 D2 PROVIDE semantics
  (synthesized only when referenced and not user-defined). Values: the VMA range of the
  output section named `<name>` when it exists (`__stop` = VMA + size, including zero-size);
  when the section is absent, both equal the image end (`_end` value).
- With `-T`, `--keep-section <name>` requires the script to route input `*(<name>)` to an
  output section named `<name>`; otherwise `LK032`. The boundary values are that output
  section's VMA range.

### D6 — ELF64/ELF32 output in script mode

- New script build path (new module `src/link/link_script.c` plus a script branch in
  `src/link/link_elf_out.c`). Output sections appear in script order in both the program
  headers and the section header table.
- Program headers: one `PT_LOAD` per output section with `size > 0` (NOBITS included, with
  `p_filesz = 0`, `p_memsz = size`), `p_vaddr = VMA`, `p_paddr = LMA`, `p_flags = PF_R |
  (SHF_WRITE ? PF_W) | (SHF_EXECINSTR ? PF_X)`, `p_align = 0x1000`, followed by the
  existing `PT_GNU_STACK` (`R|W`, `0x10`). No `PT_INTERP`/`PT_DYNAMIC` (dynamic linking is
  rejected by D1).
- File layout: ELF header and program headers at offset 0. For each non-empty non-NOBITS
  section in script order, `file_off` is the smallest offset `>= cursor` that is a multiple
  of `A` and congruent to `VMA` modulo `0x1000` (equivalently `align_up(cursor, max(A,
  0x1000))` when `A > 0x1000`, otherwise `align_up(cursor, 0x1000) + (VMA & 0xFFF)`), and
  `cursor = file_off + size`; gaps are zero-filled. NOBITS sections take `file_off =
  align_up(cursor, A)` without advancing the cursor. `.shstrtab` and the section header
  table follow, aligned 8 (ELF64) / 4 (ELF32).
- Section headers: one per script output section in script order (including zero-size ones,
  `sh_addr = VMA`, `sh_flags` = merged input flags or `SHF_ALLOC` when empty), then
  `.shstrtab`. `e_entry` = resolved entry VMA (32-bit checked).
- Pipeline: parse script -> load objects (no `-l`) -> script layout (placement, assignments,
  symbols, `link_tatum_merge`, `link_synth_resolve`) -> `link_elf_imports_resolve(img, NULL,
  0)` (undefined-symbol gate; script-defined symbols are already defined) -> script-aware
  `link_elf_relocs_apply` -> script ELF build/write. GOT/PLT relocations are unsupported
  with `-T` (static-only; reported by the existing missing-`.got`/unsupported-relocation
  checks, `LK008`/`LK016`).

### D7 — Flat binary output in script mode

- Output bytes follow ascending LMA: non-NOBITS output sections are written at file offset
  `LMA - base_lma`, where `base_lma` is the lowest LMA among non-empty non-NOBITS output
  sections; gaps are zero-filled. Equal or overlapping LMA ranges with `size > 0` were
  already rejected in D4. NOBITS sections contribute no file bytes (ADR-0246 D3); if no
  non-NOBITS output section exists the output is an empty file.
- VMA is used for relocation values, symbol values and boundary symbols; LMA only selects
  file placement. Without `AT()`, LMA equals VMA, so the existing `image_base`-relative
  flat layout is the special case.
- Pipeline: parse script -> load objects -> script layout (binary variant) -> undefined-symbol
  gate (`link_elf_imports_resolve` for ELF inputs, `link_imports_resolve` for COFF inputs)
  -> script-aware relocation application (`link_elf_relocs_apply` /
  `link_relocs_apply`) -> binary build/write.

### D8 — Diagnostics and new module

- New codes in `src/diag_codes.def` (table regenerated by `tests/gen_diag_codes.py`):
  - `LK031` — linker script cannot be read or has a syntax error (script path and line
    reported).
  - `LK032` — linker script semantic error (missing/duplicate `ENTRY`/`SECTIONS`, duplicate
    output section, undefined symbol or division by zero in an expression, invalid `ALIGN`
    value, input section not claimed by any script rule, mixed PROGBITS/NOBITS inputs in one
    output section, `--keep-section` name not placed in a same-named output section, stem
    collision).
  - `LK033` — linker script layout conflict (explicit VMA not aligned to the effective
    alignment, VMA range overlap, LMA range overlap, `. =` moving backwards inside an output
    section).
- Reused codes: `LK004` (duplicate strong symbol), `LK008` (address width overflow,
  unsupported/missing-GOT relocations), `LK009` (option gating/usage), `LK010` (undefined
  entry), `LK011` (output write), `LK016` (unsupported relocation).
- New module `src/link/link_script.c` holds the parser, expression evaluator and script
  layout; `link_internal.h` declares the script structures and the keep-name predicate;
  `link_elf_out.c`, `link_bin.c`, `link_image.c`, `link_merge.c`, `link_pe.c`, `link_elf.c`,
  `link_coff.c` and `link_main.c` gain the minimal hooks listed above. No assembler,
  instruction-table, object-writer or public C header (`include/tatum/`) change.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Full GNU ld script compatibility (`MEMORY`, `PROVIDE`, `KEEP()`, `SORT`, `ASSERT`, object-file patterns, input-symbol expressions) | A large subsystem with many corner cases; Batch 3A targets a self-contained kernel/firmware subset. Each missing construct has a review trigger. |
| Reuse `--section-first` plus `--lma-base` instead of a script | Cannot express per-section VMA/LMA split, symbol assignments, script-defined ordering for ELF output, or high-half VMA with low LMA; one linear LMA base and a 32-bit `rva` cannot represent it. |
| Keep the `image_base + uint32 rva` address model and require all VMAs within 4 GiB of one base | Blocks high-half kernels (`0xFFFFFFFF80000000`) and VMA/LMA split; per-section 64-bit VMA/LMA is the minimal model that supports both. |
| Emit two `PT_LOAD` segments grouped by flags instead of one per output section | Cannot represent distinct VMA/LMA per output section (e.g. `.text` high-half, `.boot` low); a per-section `PT_LOAD` is the minimal faithful mapping of arbitrary script placement. |
| Place unmatched input sections silently at the end (orphan placement) | A kernel script typo would silently misplace a section; failing loudly with `LK032` is deterministic and matches ADR-0246 D4's missing-name stance. |
| Name boundary symbols `__start_<raw name>` (GNU ld) | Native tatum source cannot spell `__start_.drivers` (`.` starts a local label, `AS025`); sanitizing the stem to `__start_drivers` keeps the symbols referenceable. |
| Require a script whenever `--keep-section` is used | `--keep-section` alone is useful in existing flat-binary and static-ELF workflows (ADR-0246 D5); keeping it independent avoids forcing scripts on bootloader builds. |
| Parse/evaluate the script inside the assembler (`tatum`) | The script is a linker input describing final layout and linker symbols; the assembler does not know link-time section order or LMA. |

## 4. Consequences

**Positive**

- Bare-metal kernels and firmware can place sections at explicit VMA/LMA, define linker
  symbols (stack top, section bounds) and order output sections for ELF64, ELF32 and flat
  binary, including high-half VMA with low LMA.
- `--keep-section` closes ADR-0246 D5: custom sections survive with their names in binary
  and static ELF output and expose referenceable `__start_<stem>`/`__stop_<stem>` boundaries.
- Without `-T`/`--keep-section`, every existing output is byte-identical; no assembler,
  instruction-table or object-writer change.
- Script errors are loud and line-numbered; unmatched input sections cannot be silently
  dropped.

**Negative**

- Three new `LK` diagnostic codes (`LK031`–`LK033`) and two new CLI options (`-T`/`--script`,
  `--keep-section`) expand the public contract and must be documented and tested; `-T` is
  restricted to static ELF/binary (no PE/Mach-O/OMF/dynamic ELF/KEX, no `-g`).
- Script ELF output emits one `PT_LOAD` per output section with `p_align = 0x1000` and
  page-congruent file offsets; files can be larger than the minimal packed layout because of
  the page congruence padding, and `p_align` is fixed (no per-section loader alignment).
- Script expressions cannot reference input-defined symbols, and GOT/PLT relocations are not
  supported under `-T`.
- Boundary symbols are synthesized only for `--keep-section` names (not every script output
  section); script users define their own symbols via assignments.
- `--keep-section` in static ELF output adds custom sections inside the existing two
  `PT_LOAD` segments; a consumer needing a separate segment for a kept section must use a
  script.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs `MEMORY` regions, `PROVIDE`, `KEEP()`, `SORT`, `ASSERT`, wildcard
  object-file patterns, or script expressions over input-defined symbols/`ADDR`/`SIZEOF`.
- A consumer needs a script for PE, Mach-O, OMF, dynamic ELF or KEX output.
- A consumer needs `__start_<name>`/`__stop_<name>` for sections not listed in
  `--keep-section`, or needs automatic orphan placement.
- A loader requires a per-section `p_align` other than `0x1000` or rejects per-section
  `PT_LOAD` headers.
- A kept section must live in its own `PT_LOAD` segment in static ELF output without a
  script.

## 6. Basis

- `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3A (`TC-463`, L2, P26-M2);
  `docs/adr/0246-flat-binary-output-and-section-ordering.md` D4/D5 (name preservation,
  `--keep-section` deferred); `docs/adr/0245-linker-synthesized-boundary-symbols.md` D2/D3
  (PROVIDE semantics and zero-length boundary convention); `docs/adr/0240-baremetal-elf-kernel-linking.md`
  (`--image-base`/`--lma-base` and 32-bit overflow guard).
- Source: `src/link/link_main.c` (option table, `link_cli_validate`, `link_run_elf`,
  `link_run_bin_elf`, `link_run_bin_coff`), `src/link/link_internal.h` (`LinkOutSection`,
  `LinkImage`, `link_section_find_or_add`), `src/link/link_image.c` (`link_sec_is_first`,
  `link_synth_name`), `src/link/link_merge.c` (`link_synth_resolve`),
  `src/link/link_elf.c` (`elf_canon`, `shstr` lookup, section merge), `src/link/link_coff.c`
  (`coff_canon`, `link_sec_is_first` use), `src/link/link_elf_out.c` (`k_order`, `collect`,
  `set_section_offsets`, `link_elf_layout`, `link_elf_relocs_apply`, `link_elf_build`),
  `src/link/link_pe.c` (`link_relocs_apply`), `src/link/link_bin.c` (`bin_collect`,
  `link_bin_layout`, `link_bin_build`).
- Local measurement on 2026-12-28: `build/debug/bin/tatum.exe --syntax=tatum -f elf64` on a
  label `__start_.drivers` reports `AS025` (local label reference `.drivers`), motivating the
  sanitized symbol stem in D5.
- Task card: `TC-463` (Draft).
