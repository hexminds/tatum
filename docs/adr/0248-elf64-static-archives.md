---
title: "ELF64 .a static archives in tatum-ar and on-demand pulling in tatum-link (L2)"
adr_id: ADR-0248
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: decision
source_of_truth: true
---

# ADR-0248 ELF64 `.a` static archives in `tatum-ar` and on-demand pulling in `tatum-link` (L2)

- **Status**: Accepted (2026-12-18)
- **Date**: 2026-12-18
- **Scope**: `tatum-ar` accepts ELF64 `ET_REL` members and writes GNU/SVR4 `!<arch>` archives;
  `tatum-link` resolves `-l <name>` on static ELF64 output to `lib<name>.a` and pulls only the
  members that define currently unresolved symbols. No change to OMF/Microsoft Library archives,
  ELF32, COFF/PE, Mach-O, or flat-binary output.
- **Related**: PLAN-P28 §3 M5 and roadmap §18 M5; ADR-0226/0227 (`tatum-ar`), ADR-0238 (COFF
  archive), ADR-0223 D14 (OMF on-demand pull), ADR-0247 (`-g` static ELF64), `matum` T-22.

## 1. Background and problem

`tatum-ar` handles only Microsoft Library archives whose members are OMF or COFF objects, and
`tatum-link` reads `-l` for ELF only as dynamic shared objects (`.so`, `ET_DYN`). A static ELF64
program cannot share code through `libuser.a`: `tatum-ar` rejects ELF64 members (`AR002`), and
`tatum-link -l user` reports `LK014`. `matum` T-22 (standalone Ring-3 Shell and user programs over
a shared `libuser.a`) needs both.

The container `!<arch>\n` is shared by Microsoft Library and GNU/SVR4 archives; the differences
are the number of linker members (`/`), the long-name table entry terminator, and the member name
field (GNU appends `/`). The `tatum-ar` writer currently emits only the Microsoft two-linker-member
layout, and its long-name reader accepts only NUL-terminated entries.

## 2. Decision

### D1. ELF64 member detection and symbol collection (`tatum-ar`)

Add `src/ar/ar_elf.c` and `AR_KIND_ELF`. Detection (in `ar_member_scan`): the member starts with
`\x7fELF`, `EI_CLASS = ELFCLASS64`, `EI_DATA = ELFDATA2LSB`, `e_type = ET_REL`, `e_machine = 62`.
Any other ELF object is `AR002`. The scanner validates the ELF header, the section-header table,
and the `SHT_SYMTAB` section (with its `sh_link` `SHT_STRTAB`), and appends to `member->syms` every
defined (`st_shndx != SHN_UNDEF`) `STB_GLOBAL` / `STB_WEAK` symbol that is neither `STT_SECTION`
nor `STT_FILE`; `SHN_ABS` and `SHN_COMMON` count as defined. A missing or out-of-range symbol table
reports `AR002`. Mixing ELF with OMF or COFF members reports `AR008` (message generalized to list
all three kinds).

### D2. GNU/SVR4 archive layout (`ar_lib_build`)

`ar_lib_build()` gains an `ArKind kind` parameter. `AR_KIND_NONE` keeps the existing Microsoft
layout (two `/` linker members, `//` long names), so every existing archive and empty archive is
byte-identical. `AR_KIND_ELF` writes GNU/SVR4 layout:

1. global header `!<arch>\n`;
2. one `/` symbol-index member: big-endian 32-bit symbol count, big-endian 32-bit member-header
   offsets, then NUL-terminated names, in member order then symbol order;
3. an optional `//` long-name table when any member name is longer than 15 bytes, with entries
   `name/\n` (GNU convention);
4. ordinary members in command-line order; a name of at most 15 bytes is stored as `name/`, a
   longer name as `/<decimal offset into //>`.

Numeric header fields stay deterministic: date/uid/gid/mode are spaces, size is the plain decimal
string at bytes 48–57, terminator `\n``, odd member bodies are padded with `\n`. The 4 GiB archive
cap, duplicate member name (`AR005`), and duplicate symbol (`AR006`) rejections are unchanged.
Long-name references longer than 15 characters (a table beyond 10^15 bytes) are rejected with
`AR003`; archives above 4 GiB also report `AR003`.

### D3. Reading both archive flavors

`ar_lib_parse_mem()` reports the container flavor in the parsed `ArArchive`: one `/` linker member
means GNU layout, two mean Microsoft layout. The long-name table reader accepts both NUL-terminated
entries (Microsoft layout written by `tatum-ar`) and GNU `name/\n` entries, so archives written by
GNU `ar` can be read as well. `t` and `x` are unchanged; the existing trailing-`/` member name
stripping covers GNU names. In `tatum-ar`, `r` (merge) and `d` (delete) keep the archive flavor
even when the last member is removed, so an emptied ELF archive stays GNU layout and an emptied
Microsoft archive stays Microsoft layout.

### D4. `tatum-link -l` resolution for static ELF64

For ELF64 output, each `-l <name>` resolves in this order:

1. existing shared-object search (`lib<name>.so…`, explicit path) — unchanged, so dynamic
   linking keeps today's results;
2. when no shared object is found, static archive search: an explicit path or a name with a `.a`
   suffix is used directly; otherwise `lib<name>.a` is tried in every `-L` directory in order and
   then in the current directory.

If neither exists, the link fails with `LK014` (message updated to "cannot find shared object or
static archive"). ELF32 output keeps the shared-object-only search (static ELF32 archives are out
of this batch). `-g` with any `-l` remains rejected by ADR-0247 D2 (see review triggers).

A resolved archive is loaded with the existing Microsoft Library reader (`link_lib_load_file`),
which parses the GNU single-index layout and `//` names.

### D5. On-demand member pulling (`link_elf`)

Add `link_lib_resolve_elf()` in `src/link/link_lib.c`, mirroring `link_lib_resolve_coff()`: iterate
over every archive symbol until a fixed point; a member is pulled when its indexed symbol exists in
`LinkImage.syms` as undefined (`sec == -1`), is referenced by at least one relocation (`used`), and
is not a common symbol. Before pulling, the member must be an ELF64 `ET_REL` x86-64 object;
otherwise the link fails with `LK030` (description generalized from "OMF only" to "not an object of
the expected format"). A pulled member is loaded with `link_elf_load_mem()`, so its symbols,
sections, and relocations join `LinkImage` exactly as a directly passed object; already-pulled
members are never loaded twice. Order in the ELF branch of `link_main.c`: load input objects,
resolve static archives to a fixed point, resolve dynamic imports against the remaining undefined
symbols, then layout/fixup/relocations/write.

### D6. Diagnostics

No new diagnostic code is added. Codes reused: `AR002` (unreadable or invalid input object,
including ELF), `AR003` (archive write failure / too large), `AR004` (unreadable or invalid
archive), `AR005`/`AR006`/`AR007`/`AR008` (duplicate name, duplicate symbol, unsafe member name,
mixed kinds or missing member), `LK005` (undefined symbol after all pulling), `LK012` (corrupt ELF
object), `LK014` (ELF `-l` library not found / invalid), `LK029` (invalid archive),
`LK030` (wrong member object format). The descriptions of `AR002`, `AR004`, `AR008`, `LK014`,
`LK029`, and `LK030` in `src/diag_codes.def` are updated to cover ELF archives; code numbers and
levels do not change, and `docs/diagnostics.md` is regenerated.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Add a second archive writer for a separate `tatum-ar` ELF mode | The container and most code are shared; one `kind` parameter keeps one writer and one byte layout per kind. |
| Make GNU layout the only layout | Breaks every byte-exact Microsoft Library archive test and existing OMF/COFF `-l` consumers. |
| Match GNU `ar` timestamps/modes in headers | Breaks byte reproducibility and existing tests; spaces and deterministic zeros are already the project convention. |
| `ld -r`-style whole-archive pulling | A static link must pull only needed members; whole-archive is out of scope (no consumer). |
| Resolve archives in `link_main.c` directly | The fixed-point loop duplicates `link_lib_resolve_coff`/`_omf` logic; keeping it in `link_lib.c` shares the archive representation and counting. |
| Support ELF32 archives and `/SYM64/` in this batch | No consumer (`matum` T-22 is ELF64); the format rules are recorded as review triggers. |
| New `LK`/`AR` codes for ELF archive errors | Existing codes already mean "invalid object/archive/member format"; only their descriptions need to match actual usage. |

## 4. Consequences

**Positive**

- `tatum-ar r libuser.a user_a.o user_b.o` produces a GNU-readable archive with a big-endian symbol
  index and `//` long names; `t`/`x`/`d` and incremental `r` work for ELF members.
- `tatum-link -L dir -l user app.o -o app` pulls only the members `app.o` needs and produces the
  same bytes as passing those objects directly.
- Existing Microsoft Library archives, OMF/COFF linking, and dynamic ELF64 linking are unchanged.

**Negative**

- `tatum-ar` still rejects a mix of ELF and OMF/COFF members; one archive is one flavor.
- Archives above 4 GiB and 64-bit symbol indices (`/SYM64/`) are not supported.
- Static archives cannot be linked with `-g` yet (ADR-0247 D2 gate).
- Duplicate public symbols across members remain an archive-creation error (`AR006`), stricter than
  GNU `ar`, which keeps both.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs ELF32 `.a` archives, `/SYM64/`, or archives above 4 GiB.
- A consumer needs `-g` debug output together with static archives → relax ADR-0247 D2 and test
  `.symtab`/`.debug_*` merging for pulled members.
- A consumer needs weak-symbol override or common-symbol merging across archive members.
- A consumer needs `--whole-archive`/`--start-group` semantics.

## 6. Basis

- Upstream plan: `docs/plan/p28-os-kernel-toolchain.md` §3 M5; roadmap §18 M5; `matum` T-22.
- ADR-0226/0227 (`tatum-ar` Microsoft Library writer/reader), ADR-0238 (COFF archive members),
  ADR-0223 D14 (OMF on-demand pulling), ADR-0247 (static ELF64 `-g` gate).
- Code: `src/ar/ar_internal.h`, `src/ar/ar_lib.c`, `src/ar/ar_coff.c`, `src/ar/ar_main.c`,
  `src/link/link_lib.c`, `src/link/link_main.c`, `src/link/link_internal.h`,
  `src/link/link_elf.c` (`link_elf_load_mem`).
