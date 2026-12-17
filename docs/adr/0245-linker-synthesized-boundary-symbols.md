---
title: "Synthesize linker boundary symbols in static ELF and PE output (L2)"
adr_id: ADR-0245
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0245 Synthesize linker boundary symbols in static ELF and PE output (L2)

- **Status**: Proposed (awaiting `funnyddq` confirmation before `Accepted`; no code may be written
  under this ADR until it is `Accepted` and `TC-391` is `Confirmed`, per `AGENTS.md` §2.1)
- **Date**: 2026-12-17
- **Scope**: `tatum-link` static ELF64/ELF32 and PE32+/PE32 output and symbol resolution. Dynamic
  ELF, Mach-O, and OMF paths are unchanged. No new CLI option and no new diagnostic code.
- **Related**: PLAN-P28 §3 M2; ADR-0220 (fixed section fold), ADR-0222 (32-bit parity), ADR-0240
  (bare-metal bases and VMA/LMA split); `matum` roadmap T-20.

## 1. Background and problem

`matum` T-20 builds a real x86-64 kernel: it must zero `.bss` at boot, keep the physical memory
manager away from the kernel image, and map sections with per-section RX/RO/RW+NX permissions. All
three need the final in-memory extents of `.text`/`.rodata`/`.data`/`.bss` and of the whole image.
`tatum-link` today exposes none of them:

1. Section order is a fixed four-section fold by flags (ADR-0220) and there is no linker script
   (ADR-0240 §5). Inputs cannot declare "image size" or "bss range" as symbols.
2. A kernel therefore hardcodes the image end or grows a post-link Python/sed rewrite step — both
   break as soon as a section changes size.
3. ELF static output emits no `.symtab` yet (P28-M4), and PE images never carry a symbol table, so
   even a human-visible boundary list does not exist; the values must be resolved inside the linker
   and substituted into relocations.
4. An unresolved name currently reaches relocation application and reports `LK005` (undefined
   symbol). A boundary name referenced by an input object is not a user mistake; it must resolve
   without extra flags.

GNU `ld` solves this with `PROVIDE` plus its canonical `__bss_start`/`_end` symbols. This ADR pins
the minimal equivalent that the fixed four-section model can support, without a linker-script
parser.

## 2. Decision

### D1. Canonical symbol set

The linker recognizes exactly these nine names. Values are **VMAs** (`--image-base + RVA`, the same
value written into `PT_LOAD.p_vaddr` / PE RVAs plus `ImageBase`):

| Symbol | ELF section | PE section | Meaning |
| --- | --- | --- | --- |
| `__image_start` | image | image | VMA of the image base (`--image-base`) |
| `__text_start` / `__text_end` | `.text` | `.text` | RX code range |
| `__rodata_start` / `__rodata_end` | `.rodata` | `.rdata` | read-only data range |
| `__data_start` / `__data_end` | `.data` | `.data` | initialized writable data range |
| `__bss_start` / `__bss_end` | `.bss` | `.bss` | zero-initialized range |
| `_end`, `__kernel_end` | — | — | end of the in-memory image (`.bss` end when present) |

PE has no `.rodata`; `__rodata_*` maps to `.rdata` (the PE read-only section). Mach-O and OMF are
out of scope (they keep today's `LK005` behaviour).

### D2. `PROVIDE` semantics

A boundary symbol is synthesized only when **both** hold:

1. an input object references it through a relocation, and
2. no input object defines it.

A user definition always wins and produces **no** `LK004` duplicate-definition error; the linker
simply never creates the synthesized candidate (or replaces it when the definition arrives after the
reference). The entry symbol (`-e`) does not count as a boundary reference: it must name a real
symbol.

There is **no CLI option**: the set is part of the static linker contract, and output is
byte-for-byte unchanged when nothing references a boundary name (no symbol table is emitted today).

### D3. Values and zero-length ranges

Let `image_start = image_base`. For each section pair, when the section exists with `size > 0`:

- `__<sec>_start = image_base + section.rva`
- `__<sec>_end = __<sec>_start + section.size`

When the section is absent or zero-sized, `__<sec>_start == __<sec>_end ==` the VMA immediately
after the **preceding present section** in the canonical order (ELF `.text → .rodata → .data →
.bss`; PE `.text → .rdata → .data → .bss`). `.text` is always present, so the range is always
defined. This makes `rep stosb` over `[__bss_start, __bss_end)` and `while (p < __bss_end)` safe
no-ops instead of forcing conditional code in the kernel.

`_end` and `__kernel_end` equal `__bss_end` when `.bss` is present, otherwise the end of the last
present section in that order (the ELF `rw_mem_end` / PE `SizeOfImage` end).

### D4. Resolution order and data model

- `LinkSym` gains one flag, `bool synth`. `link_sym_add()` marks an **undefined** reference whose
  name is in the D1 set as synthesized (instead of leaving it for `LK005`). A later real definition
  overwrites the candidate and clears `synth`; two synthesized candidates never raise `LK004`.
- After section layout computes final RVAs, and **before** relocations are applied, a new
  `link_synth_resolve()` assigns each synthesized symbol a `sec`/`off` pair (or absolute
  `sec = -2` with `off = value` for `__image_start` and for ranges whose preceding section is
  absent). Existing relocation math (`R_X86_64_64`/`PC32`/`32S`, COFF `ADDR64`/`REL32`/`ADDR32`/
  `ADDR32NB`) therefore needs no change: it already reads `section.rva + sym.off` or an absolute
  value.
- Call sites: ELF static path at the end of `link_elf_layout()`; PE path after its section
  RVAs/`SizeOfImage` are fixed and before `link_relocs_apply()`. Dynamic ELF (`-l`), Mach-O, and
  OMF do not call it.

### D5. Diagnostics

No new diagnostic code. Referencing a boundary name in an out-of-scope format still reports
`LK005` (undefined symbol). The 32/64-bit range guard stays `LK008` (ADR-0240); all boundary values
lie inside the image range it already checks.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Require a linker script (`-T`) with `PROVIDE` | A parser, per-section placement, and ordering are a subsystem (ADR-0240 §5). P28-M3 covers light section ordering separately; kernels need only named ranges now. |
| Emit the symbols into `.symtab` and let users link against them | ELF static output has no `.symtab` yet (P28-M4) and PE images have none; building this now couples M2 to M4 and changes output files even when unused. |
| GNU `__start_<name>`/`__stop_<name>` for every retained section | Requires section retention/renaming from P28-M3; the four-section fold has no such sections yet. |
| Error out when a referenced section is absent | Forces per-configuration `#ifdef`/conditional assembly in the kernel; the zero-length range is the established `ld` convention and keeps loops safe. |
| Per-symbol CLI (`--defsym`, `--provide`) instead of a fixed set | The OS needs one canonical, always-present contract; CLI entries add public surface with no consumer and make every kernel build script differ. |
| Implement ELF only and leave PE undefined | ADR-0222/TC-311 established ELF/PE parity for 32-bit and 64-bit static output; the same layout data is available in `link_pe.c`, so parity costs little. |

## 4. Consequences

**Positive**

- A kernel can zero `.bss`, compute the PMM-free range, and set VMM permissions directly from
  linker-provided symbols on both ELF and PE output.
- No CLI option, no new diagnostic, no symbol table; builds that do not use the names are
  byte-identical.
- Existing relocation code is reused unchanged; the new logic is one flag plus one post-layout
  resolution pass.

**Negative**

- The nine names become a reserved namespace: a user symbol with the same name is shadowed
  silently (by design, matching `PROVIDE`).
- The values are not visible in the output file (no `.symtab`), so a debugger or map file cannot
  show them until P28-M4.
- `.rodata` vs `.rdata` is a format-specific mapping that callers must know.
- Mach-O and OMF kernel users still have to hardcode ranges.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs boundaries for custom or retained sections (`.multiboot`, `.init_array`,
  `.drivers`) → tie to P28-M3's `--keep-section`/`__start_<name>` convention.
- A consumer needs the symbols visible in the output symbol table or a map file → P28-M4.
- A Mach-O or OMF kernel workflow appears.
- A real user symbol collides with one of the nine names in a downstream project.
- A consumer needs segment-level (rather than section-level) boundaries or per-segment LMA ranges.

## 6. Basis

- Upstream plan: `docs/plan/p28-os-kernel-toolchain.md` §3 M2; downstream `matum` roadmap T-20.
- ADR-0220 (fixed `.text`/`.rodata`/`.data`/`.bss` fold), ADR-0222 (32-bit format parity),
  ADR-0240 (image/LMA bases and `LK008` guard).
- Code: `src/link/link_internal.h` (`LinkSym` 77–88, `LinkImage` 109–145),
  `src/link/link_merge.c` (`link_sym_add` 147–192), `src/link/link_elf_out.c`
  (`set_section_offsets` 103–157, `link_elf_layout` 159+),
  `src/link/link_pe.c` (section layout 90–166, `link_relocs_apply` 168–299),
  `src/link/link_main.c` (option table 399–404, dispatch 471–488).
- Diagnostics: `docs/diagnostics.md` (`LK004`/`LK005`/`LK008` rows).
