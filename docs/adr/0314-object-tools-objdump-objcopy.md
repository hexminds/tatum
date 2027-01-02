---
title: "Add tatum-objdump and tatum-objcopy: object inspection and rewriting tools (L3)"
adr_id: ADR-0314
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0314 Add `tatum-objdump` and `tatum-objcopy` (L3)

- **Status**: Accepted (2027-01-02; owner sign-off recorded the same day, in response to the L3 confirmation request that carried this ADR together with `TC-537`. Basis: owner direction "complete objdump and objcopy implementation" in place of the deferred `D-01`)
- **Date**: 2027-01-02
- **Scope**: `docs/charter.md` §2/§3; new subsystem `src/objtools/` (`objdump_main.c`, `objdump_cmd.c`, `objcopy_main.c`, `objcopy_cmd.c`, `tobj.c`/`.h`, `objld_elf.c`, `objld_coff.c`, `objld_macho.c`, `objld_omf.c`, `objld_bin.c`, `objst_elf.c`, `objst_coff.c`, `objst_macho.c`, `objst_omf.c`, `objst_bin.c`, `objsym.c`); `src/CMakeLists.txt`; `CMakeLists.txt` (install list, CPack summary); `src/diag_codes.def`; `tests/gen_diag_codes.py`; `tests/objtools/`; `tests/test-cases.cmake`; `tests/cli/version_e2e.py`; `docs/operations.md`; `docs/keywords.md` §7; `docs/reference/tatum-objdump.md`; `docs/reference/tatum-objcopy.md`; `docs/requirements.md`; `docs/traceability.md`; `docs/index.md`; `docs/plan/roadmap.md`; `docs/plan/p30-toolchain-maturity-plan.md`; `docs/technology-selection.md` §7.12; `CHANGELOG.md`
- **Related**: `ADR-0053` / `ADR-0058` (shared instruction tables, disassembler diagnostics), `ADR-0304` / `ADR-0305` / `ADR-0308` / `ADR-0309` (container detection and symbol labels), `ADR-0262` (standalone `tatum-nm` precedent), `ADR-0226` / `ADR-0227` (standalone `tatum-ar` precedent), `ADR-0228` (previous `charter.md` §3.3 calibration), P30 Phase 4 items `D-01` / `D-03`
- **Technical selection sync**: `docs/technology-selection.md` §7.12

## 1. Background and problem

1. `charter.md` §3 non-goal 3 currently forbids "a standalone general-purpose disassembler … no symbolication, control-flow analysis, 16-bit object support or NASM/MASM dual syntax". P30 Phase 4 recorded `D-01` ("object-aware symbolic disassembly and `tatum-objcopy`") as an **L3 decision deferred to owner sign-off**; the owner's direction on 2027-01-02 is to implement **both tools in full** rather than prune the item.
2. That non-goal text is already behind the implementation: `ADR-0304` (container auto-detection), `ADR-0305` (opt-in `ADDR  NAME:` label rows), `ADR-0308` (PE export labels) and `ADR-0309` (PE CodeView labels) shipped container-aware symbolic disassembly at **L2** without amending §3.3. This is an `INV-01` inconsistency: the charter, the design doc and the shipped behaviour describe the same surface differently.
3. Users inspecting toolchain output today must reach for external tools or chain `tatum --disasm --disasm-symbols` (decode only), `tatum-nm` (symbols only) and `tatum-ar t` (archives only). There is no way to see section headers, relocations, file/segment headers or a section hex dump, and no way to adjust an object (convert to/from flat binary, strip debug info, select/rename/re-flag sections, rewrite symbols) — the gap that `matum` and OS-kernel work keep working around by hand.
4. No reader in the tree is lossless: `link_elf.c` / `link_coff.c` / `link_macho.c` canonicalise section names, order and most flags into `LinkImage` for linking (`link_elf.c:91-102`, `link_macho.c:98-120`), `disasm_container.c` keeps only executable sections, and `nm_*` keeps only symbol rows. `objcopy` needs a model that preserves what it reads.
5. Governance requires the decision before code: `AGENTS.md` §5 marks changes to "project positioning and non-goals" as **L3 (ADR + `funnyddq` approval)**, and `p30-toolchain-maturity-plan.md` §7.2 restates the `Proposed → Accepted` sequence.

## 2. Decision

### D1 — Amend `charter.md` §3 non-goal 3 (L3, owner-signed)

Replace item 3 of `charter.md` §3 with the following text (verbatim), and add the two capability rows of D6 to the §2 table:

> 3. **No general-purpose binary toolkit beyond the toolchain's own needs.** Disassembly exists to restore text that reassembles byte-for-byte (`--disasm`, `tatum-objdump -d`, `tatum-dbg` `U`), sharing `insns.dat` with the assembler; object inspection and rewriting exist to inspect and adjust `tatum`/`tatum-link` outputs and the standard objects they consume (`tatum-objdump`, `tatum-objcopy`). Explicitly out of scope: demangling, control-flow or graph analysis, source interleaving, semantic rewriting of debug information, fat/universal Mach-O handling, archive rewriting, and cross-format relocation translation; scoped by [ADR-0053](0053-disassembler-shared-tables.md) / [ADR-0058](0058-disassembler-dbg-diagnostics.md) / [ADR-0304](0304-disasm-container-format-detection.md) / [ADR-0305](0305-disasm-symbol-labels.md) / this ADR, and [`design-disassembler.md`](../design-disassembler.md) / [`design-object-files.md`](../design-object-files.md).

This amendment legalises what `ADR-0304`/`0305`/`0308`/`0309` already shipped **and** licenses the two new binaries; it does not license anything in the "explicitly out of scope" list.

### D2 — Two new option-based executables (no subcommands)

`INV-07` makes option names, stdout/stderr split and exit codes a public contract, and `ADR-0310`/`ADR-0311` established that this project expresses tool modes as options rather than subcommands. Both tools therefore follow the GNU-byte-compatible option style already used by `tatum`, and both use the shared `OptSpec`/`opt_next` parser (`src/opts.h:15-19`, `src/opts.c:165`), never a hand-rolled loop.

**`tatum-objdump`** (read-only; never writes files):

| Option | Meaning |
| --- | --- |
| `-d, --disassemble` | disassemble executable sections (default when no action option is given) |
| `-D, --disassemble-all` | disassemble every section that has file contents |
| `-h, --section-headers` | section table (index, name, size, VMA, file offset, flags) |
| `-x, --all-headers` | file header + section table + symbols + relocations |
| `-f, --file-headers` | file header summary (format, class, machine, entry, flags) |
| `-p, --private-headers` | ELF program headers, PE optional header/`DataDirectory`, Mach-O load commands |
| `-t, --syms` / `-T, --dynamic-syms` | static / dynamic symbol tables |
| `-r, --reloc` / `-R, --dynamic-reloc` | static / dynamic relocations |
| `-s, --full-contents` | hex dump of section contents |
| `-j, --section=<name>` | restrict to the named section(s); repeatable |
| `--bits=16\|32\|64`, `--base=<addr>` | decoding width and base address for flat input |
| `--color=auto\|always\|never` | same contract as `tatum` |

Inputs: ELF32/ELF64 (LE/BE), PE/COFF objects and images, Mach-O 32/64 thin (LE/BE), OMF 16/32 records, flat binaries, and archives (`.a`/`.lib`: members are listed and each member inspected in turn). Output goes to stdout only; diagnostics go to stderr with the `OD` prefix.

**`tatum-objcopy`** (rewrites objects):

| Option | Meaning |
| --- | --- |
| `-I, --input-target=<fmt>` / `-O, --output-target=<fmt>` / `-F, --target=<fmt>` | `binary`, `elf32`, `elf64`, `win32`, `win64`, `macho32`, `macho64`, `omf`, `srec`, `ihex`; auto-detected when omitted |
| `-B, --binary-architecture=<arch>` | machine for `-I binary` (`i386`, `x86-64`, …) |
| `-j, --only-section` / `-R, --remove-section` | section selection, repeatable |
| `--rename-section <old>=<new>[,<flags>]`, `--set-section-flags <name>=<flags>`, `--set-section-alignment <name>=<align>` | section attribute edits (`alloc`,`load`,`readonly`,`code`,`data`,`debug`,`contents`,`noload`) |
| `--add-section <name>=<file>`, `--update-section <name>=<file>`, `--dump-section <name>=<file>` | section payload edits |
| `-S, --strip-all`, `-g, --strip-debug`, `--strip-unneeded` | stripping |
| `-N, --strip-symbol`, `-K, --keep-symbol`, `-G, --keep-global-symbol`, `-L, --localize-symbol`, `-W, --weaken-symbol`, `--globalize-symbol`, `--strip-unneeded-symbol` | symbol-class edits, repeatable or `@file` |
| `--redefine-sym <old>=<new>`, `--redefine-syms=<file>`, `--prefix-symbols=<s>`, `--prefix-sections=<s>` | renaming |
| `--set-start=<addr>`, `--change-addresses=<incr>`, `--change-section-address <sec><op><val>` | entry and address edits |
| `--pad-to=<addr>`, `--gap-fill=<byte>` | flat-output padding |
| `-p, --preserve-dates`, `-i, --info` | timestamps untouched (documented no-op) and supported-format listing |

Exit codes follow the toolchain contract: `0` success, `1` runtime failure (unparsable input, unsupported operation), `2` usage error. Diagnostics use the `OC` prefix.

### D3 — One lossless model `Tobj` in a new leaf subsystem

A new `src/objtools/tobj.{c,h}` holds the read-modify-write model: format kind, class and endianness, machine, entry and header words that are not otherwise modelled, sections (name, raw type/flags, alignment, entry size, link/info, size, contents, relocations with **raw** type numbers plus their symbol/section reference), symbols (name, raw binding/type/visibility, raw section index, value, size, common block), and per-format extras (ELF program headers, PE optional header directory, Mach-O load commands, OMF records kept verbatim). The `Tobj` layer is a leaf: it knows `objfmt` primitives and nothing about linking, assembling or printing.

`lang_obj_*` stays the assembler's emitter and is **not** refactored in this decision: it deliberately models only what the assembler produces (`.rela.*`/`.symtab` synthesis, fixed section order), whereas `objcopy` must preserve inputs the assembler can never emit. Duplication is confined to format layout code and is measured by round-trip tests (D5). A future consolidation (making `lang_obj_*` consume `Tobj`) is a review trigger, not part of this decision.

Loaders (`objld_*`) never canonicalise: section names, order, flags and raw relocation type numbers survive a load/emit cycle. Unknown or unmodelled bytes (note sections, `.debug_*`, `.eh_frame`, OMF comment records) are carried as opaque payloads with their relocations.

### D4 — Disassembly is shared, not re-implemented

`tatum-objdump -d` calls `disasm_container_probe` (`src/disasm_container.h:57`) for detection and `lang_disasm_one` (`src/lang_disasm.h:80`) plus `lang_disasm_print_row` for rendering, i.e. the same `insns.dat`-driven decoder and the same row layout as `tatum --disasm` (`ADR-0053`). No new decoder, no per-format instruction printing, no demangling and no operand substitution: `INV-03` and the round-trip criterion of `design-disassembler.md` §1 stay intact.

### D5 — Fidelity invariant: canonical round-trip identity

For every supported format the same-format copy path must be **byte-identical** for files this toolchain itself emits:

```
tatum -f elf64 a.asm -o a.o && tatum-objcopy a.o b.o && cmp a.o b.o
```

The same holds for `win32`, `win64`, `macho32`, `macho64`, `elf32`, `omf` and for objects produced by NASM/GCC/clang that use only modelled features. Where an input cannot be reproduced byte-for-byte (e.g. an exotic ELF relocation type, a Mach-O `LC_*` the model carries verbatim but re-emits in canonical order), the tool must either preserve it verbatim or fail with a diagnostic naming the construct — it may never silently drop it.

### D6 — Capability table rows and scope boundary

`charter.md` §2 gains:

| Capability | Status |
| --- | --- |
| Object inspection: `tatum-objdump` (headers, sections, symbols, relocations, hex dump, disassembly of ELF/PE-COFF/Mach-O/OMF/flat/archives) | in scope |
| Object rewriting: `tatum-objcopy` (format conversion incl. flat binary, section and symbol edits, stripping, entry/address/padding edits) | in scope |

Deliberate non-goals (each is a review trigger if requested): demangling, CFG/source interleaving, DWARF semantic rewriting (debug sections are opaque payloads; stripping by name only), fat/universal Mach-O, archive rewriting (`tatum-ar` owns archives), cross-format relocation translation (ELF ⇄ COFF/Mach-O object conversion is rejected; only same-format rewrite and flat-binary conversion are supported), `--only-keep-debug`/`--add-gnu-debuglink`, and scripted/plugin extension.

### D7 — Implementation path (milestones)

| Milestone | Card | Scope |
| --- | --- | --- |
| M1 | `TC-537` | `tatum-objdump` complete: detection, loaders (read-only views), all actions of D2, archives, `OD` diagnostics, Goldens, e2e, plus its own install/CPack/version-identity wiring |
| M2 | `TC-538` | `Tobj` + ELF32/64 loaders and emitters, flat-binary conversion, section payload ops, stripping, `OC` diagnostics |
| M3 | `TC-539` | PE/COFF objects and PE image header options |
| M4 | `TC-540` | Mach-O 32/64 and OMF load/emit, archive member handling |
| M5 | `TC-541` | Symbol-class operations, address/padding edits, `srec`/`ihex` output |
| M6 | `TC-542` | Documentation for both tools, requirements status, roadmap/P30 closure, `tatum-objcopy` install/CPack/version-identity wiring, final verification |

Each milestone ships as its own task card with the `AGENTS.md` §2.1 five-section design proposal and its own commit; M1 may land before M2 because `objdump` is read-only.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep `D-01` deferred (status quo) | The `INV-01` inconsistency between `charter.md` §3.3 and the shipped `ADR-0304`/`0305`/`0308`/`0309` behaviour stays, and the inspection/rewrite gap that `matum` keeps working around stays open; the owner has directed the opposite. |
| Put objdump/objcopy modes on the existing `tatum` binary instead of new executables | `tatum`'s option table is already the assembler's public contract (`keywords.md` §7); object rewriting is a different input class (no source, no assembly) and would make `tatum --help`, config merge and exit-code semantics ambiguous. `ADR-0262` (nm) and `ADR-0226` (ar) settled the standalone-tool pattern. |
| Reuse `LinkImage` as the rewrite model | It is linker-shaped and lossy by design (`link_elf.c:91-102`, `link_macho.c:98-120` canonicalise into `.text`/`.data`/`.rodata`/`.bss`); section names, order and flags are exactly what objdump/objcopy must preserve. |
| Extend `LangObj` and reuse `lang_obj_*` writers instead of a new `Tobj` + emitters | Would put raw-passthrough branches into the assembler's byte-golden emitters (regression risk on every existing Golden and on `nasm_diff`), while still lacking program headers, section `sh_link`/`sh_info`/`entsize`, note/debug passthrough and arbitrary symbol tables. Rejected for this decision; kept as a review trigger once `Tobj` proves stable. |
| Byte-level in-place surgery (patch tables inside the input buffer) | Any section add/remove/rename or strip changes every downstream offset; a patcher degenerates into an emitter with worse failure modes and no fidelity argument. |
| Full GNU objcopy feature set including S-record/Intel-HEX in the first slice | Splits attention away from the fidelity invariant; `srec`/`ihex` are pure encoders and land in M5 after the model is proven. |
| Cross-format object conversion (ELF64 → win64, Mach-O → ELF) | Requires relocation, symbol and section-flag translation semantics the project has deliberately not defined (`charter.md` §3 item 1: no compatibility layer for other assemblers); flat-binary conversion covers the real use case. |

## 4. Complete examples (positive and negative)

**Positive — inspect an object's sections, symbols and relocations:**

```sh
tatum-objdump -h -t -r build/sample.o
```

```text
build/sample.o:     file format elf64-x86-64

Sections:
Idx Name          Size     VMA              File off  Algn  Flags
  0 .text         0000002b 0000000000000000 00000040  2**4  AX
  1 .data         00000008 0000000000000000 0000006b  2**3  WA
  2 .rela.text    00000018 0000000000000000 00000073  2**3  I

SYMBOL TABLE:
0000000000000000 g     F .text  0000002b _start
0000000000000000 g     O .data  00000008 msg

RELOCATION RECORDS FOR [.text]:
OFFSET           TYPE              VALUE
0000000000000004 R_X86_64_PC32     msg-0x0000000000000004
```

**Positive — object to flat binary, then back to an object:**

```sh
tatum-objcopy -O binary --only-section=.text app.elf64 app.bin
tatum-objcopy -I binary -O elf64 -B x86-64 app.bin app.o
```

```text
# Both commands exit 0; app.bin contains exactly the .text bytes and app.o
# re-lists them as _binary_app_bin_start/_end symbols in .data.
```

**Negative — contracts that must not be introduced:**

```sh
tatum-objcopy -I elf64 -O win64 a.o b.obj      # WRONG: OC002, cross-format conversion unsupported
tatum-objcopy --only-keep-debug a.o b.o        # WRONG: OC002, out of scope (D6)
tatum-objdump -C a.o                           # WRONG: no demangling option exists
tatum-objdump -d libfoo.a                      # wrong only if member-level decode is claimed; archives list members
```

```text
"tatum-objdump -d prints `jmp _start`"           # WRONG: operands stay numeric (ADR-0305)
"tatum-objcopy silently drops an unknown reloc"  # WRONG: preserve verbatim or fail loudly (D5)
"objdump writes the object back"                 # WRONG: objdump is read-only
```

```c
/* Forbidden: a second decoder or a formatting shim for objdump rows */
lang_disasm_one(bytes, len, bits, base, &insn);  /* CORRECT: shared with --disasm */
```

**Negative — fidelity violations:**

```sh
tatum -f elf64 a.asm -o a.o
tatum-objcopy a.o b.o
cmp a.o b.o        # must be identical (D5); any difference is a defect, not a test to update
```

## 5. Consequences

- **Positive**: the toolchain becomes self-contained for inspecting and adjusting its own outputs (kernel images, `.a` members, PE/ELF/Mach-O objects) without `objdump`/`objcopy`/`otool`/`dumpbin`; `charter.md` §3.3 again matches shipped behaviour (`INV-01`); two new user-facing binaries extend the `INV-07` contract in a documented way.
- **Negative**: two new executables to maintain (build, install, CPack, version identity, help/version Goldens, docs manuals), a new object model whose fidelity must be defended case by case, and deliberate duplication against `lang_obj_*` until the consolidation trigger fires. `objcopy` can produce objects the linker rejects (e.g. a stripped object with unresolved relocations); that is a documented consequence of stripping, not a defect.
- **Security**: both tools parse untrusted files with C11 only; all reads are bounds-checked against the input length, failure is fail-soft with a `OD`/`OC` diagnostic, and no tool ever writes outside the path it was given (`objdump` writes nothing). Fuzz coverage is added for the four loaders in M2/M4.
- **Verification**: per-milestone Goldens plus end-to-end scripts (`tests/objtools/objdump_e2e.py`, `objcopy_e2e.py`, `objcopy_fidelity_e2e.py`), `gen_diag_codes.py --check`, `test_docs_sync`, full Debug/Release ctest, and `python tools/verify.py --force`; see §6.

## 6. Verification

| Milestone | Required evidence |
| --- | --- |
| M1 | `objdump_e2e` covering `-d/-D/-h/-x/-f/-p/-t/-T/-r/-R/-s/-j` on ELF32/ELF64/PE-COFF/Mach-O/OMF/flat/archive fixtures; byte-stable output Goldens; `OD001`–`OD00n` usage/parse paths (rc 2/1); `--help`/`--version`; idempotent output (two runs identical) |
| M2 | `objcopy_fidelity_e2e`: assemble with every `-f` format, copy, `cmp`; flat-binary round trips; strip/section-op Goldens; `OC` diagnostic paths; loader fuzz harness |
| M3 | PE/COFF identity and header-option Goldens; `tatum-link`-produced PE inspection differences documented |
| M4 | Mach-O/OMF identity and archive member Goldens; `dumpbin`/`otool` cross-checks where available (SKIP 77 otherwise) |
| M5 | Symbol-operation Goldens (each `-N/-K/-G/-L/-W/--redefine-sym/--prefix-*`), `srec`/`ihex` encoder Goldens, padding/address edits |
| M6 | `version_e2e` extended to seven binaries; install list and CPack summary include both; docs sync (`check_docs`, `doc_version --check`, `gen_test_docs --check`), full ctest Debug+Release, `verify.py --force` |

## 7. Review triggers

- `Tobj` and `lang_obj_*` drift beyond shared `objfmt` primitives → consolidate `lang_obj_*` onto `Tobj`.
- A user needs any D6 non-goal (DWARF rewriting, fat Mach-O, cross-format conversion, archive rewriting) → new ADR, not a flag on these tools.
- GNU compatibility requests for options not listed in D2 → separate ADR that names the option set and its Goldens.
- `objdump -d` output diverging from `tatum --disasm` for the same bytes → treat as a defect (`INV-01`), not as a formatting preference.

## 8. Basis

- `charter.md` §3 (non-goals, L3 amendment rule) and §2 capability table; `ADR-0228` as the prior §3.3 calibration precedent.
- `AGENTS.md` §5 (L3 ⇒ ADR + owner approval) and §2.1 (design proposal before code).
- `docs/plan/p30-toolchain-maturity-plan.md` §6 (`D-01`, `D-03`) and §7 (handoff checklist).
- `ADR-0304`, `ADR-0305`, `ADR-0308`, `ADR-0309` (shipped container/symbol work this ADR reconciles), `ADR-0053`, `ADR-0058`.
- `ADR-0262` (`tatum-nm`) and `ADR-0226`/`ADR-0227` (`tatum-ar`) as the standalone-tool and diagnostics-prefix precedents.
- `src/objfmt/objfmt.h` (shared byte-order/name primitives), `src/lang_obj.h` (existing IR boundaries), `src/link/link_internal.h` (lossy `LinkImage`), `src/disasm_container.h:57`, `src/lang_disasm.h:80`, `src/opts.h:15-19`.
- `docs/design-disassembler.md` §1 (round-trip criterion), `docs/design-object-files.md` §5–§10 (per-format layouts), `docs/testing.md` §1.1.
