---
title: The OMF archiver tatum-ar (L2)
adr_id: ADR-0226
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0226 The OMF archiver tatum-ar (L2)

- **Status**: Accepted (2026-12-11, the user chose the `r`/`t`/`x` subcommands, `r`
  always rebuilding from scratch, and an error on duplicate common symbols across members).
- **Impact**: a new executable target `tatum-ar` and the `AR` diagnostic prefix; writing and reading
  Microsoft Library archives; the CLI and artifacts of `tatum`, `tatum-dbg` and `tatum-link` are
  unchanged.
- **Prerequisites**: ADR-0223 (Microsoft Library reading and OMF on-demand pulling), ADR-0224
  (32-bit OMF writer), ADR-0225 (32-bit OMF reading).

## 1. Background

`tatum -f omf` can produce 16/32-bit OMF and `tatum-link -l` can pull Microsoft Library
members on demand (ADR-0223 D14), but the repository has no archiver: to use a library the user had to
assemble an archive by hand or rely on external `lib.exe`/`llvm-lib`. The chain `tatum -f omf`
→ archive → `tatum-link -l` had a missing link.

## 2. Decision

### D1 Scope

- A new standalone executable target `tatum-ar`, handling Microsoft Library (`!<arch>`
  archives) only, whose members must be 16- or 32-bit OMF object files; one archive may mix 16/32
  (the archive is just a container, and the linker enforces the width when pulling, `LK023`).
- Subcommands: `r` creates an archive, `t` lists members, `x` extracts members. No replace/delete/
  merge (`d`, `q`, `s` and so on), and no COFF/ELF/Mach-O members.
- `r` always rebuilds from scratch: it reads no existing archive and overwrites the target file. The file content is decided only by
  the members given on this command line and their order (reproducible).

### D2 CLI contract

```
tatum-ar r <archive> <object>...     create an archive (overwrites an existing file)
tatum-ar t <archive>                 one member name per line
tatum-ar x <archive> [member...]     extract all or the named members into the current directory
tatum-ar -h | --help
tatum-ar --version
```

- Exit code 0 on success; 1 on a runtime failure; 2 on a usage error (same as `tatum-link`).
- `t` writes stdout only; `r`/`x` write nothing to stdout on success; diagnostics always go to stderr.
- `r` needs at least one object file; a missing archive name, an unknown subcommand and `r` without input
  are all usage errors reported as `AR001`.

### D3 Archive layout

- The global header `!<arch>\n`; then in order the first linker member (`/`, big-endian symbol table),
  the second linker member (`/`, little-endian symbol table), the optional long-name table (`//`) and the ordinary members.
- A 60-byte member header: 16 name, 12 time, 6 uid, 6 gid, 8 mode, 10 decimal size,
  a backtick plus LF terminator; member data is padded with `\n` to an even length.
- Time, uid, gid and mode are always written as `0`, never taking the system time (INV-08 reproducibility).
- Member offsets in the dictionary point at the start of the member header, matching `link_lib.c`'s reading convention.
- The first linker member: `u32 symbol count` + `u32 member offsets[]` + symbol names (NUL-terminated),
  all big-endian; the second: `u32 member count` + `u32 member offsets[]` + `u32 symbol count` +
  `u16 member indices[]` (1-based) + symbol names, all little-endian.
- The member name is the basename of the input path; 15 characters or fewer are written as-is, otherwise it goes into the `//`
  long-name table with the name field written as `/<decimal offset>`.

### D4 Symbol index

- What is indexed are **definitions**: the symbol names in `PUBDEF` (`0x90/0x91`) and `COMDEF` (`0xB0`);
  `EXTDEF` is a reference and is not indexed.
- A repeat within one member is recorded once; the same name in different members reports `AR006` (the user chose rejection).
- Symbols keep first-appearance order and are not sorted; a member without symbols is allowed (it only takes part in `t`/`x`).

### D5 Input validation

- Each OMF record is validated at the framework level: the type's top bit is set, the record length is in bounds, the checksum is
  zero (skipped per the existing convention when the checksum byte is 0), the first record must be `THEADR`, and
  `MODEND` must appear (anything after it is ignored).
- Only the symbol names of `PUBDEF`/`COMDEF` are parsed; other records are framework-checked and skipped, with
  their acceptance settled later by the linker when it pulls the member (`LK024/025`).
- A non-OMF file, a bad checksum, or a missing `THEADR`/`MODEND` reports `AR002`.
- Two members with the same name (same basename) report `AR005`: otherwise `x` cannot restore them unambiguously.
- A member name must be a safe basename (non-empty, not `.`/`..`, containing no `/`, `\` or
  `:`); `r` rejects it before writing (`AR007`), avoiding an archive whose members cannot be extracted.

### D6 Reading (`t`/`x`)

- Parses the global header, the 60-byte member headers, the even padding and the `//` long-name table; `/` and `//`
  are special members and do not appear in `t`'s output.
- `x` writes the basename only, rejecting an empty name, `.`/`..` and member names containing path separators
  (`AR007`), so a malicious archive cannot write outside the directory; a write failure reports `AR007` too.
- A named member that does not exist reports `AR008`; with no member named, everything is extracted.

### D7 Diagnostics

- A new stage prefix `AR` (`AR001`–`AR008`), registered in `tests/gen_diag_codes.py`'s
  `PREFIXES`, with `docs/diagnostics.md` rewritten by the generator.
- `AR001` usage, `AR002` invalid input OMF, `AR003` archive write failure,
  `AR004` archive read failure, `AR005` duplicate member name, `AR006` duplicate common symbol,
  `AR007` unsafe extraction path or write failure, `AR008` named member does not exist.

### D8 Verification

- Unit tests: archive bytes field by field (global header, both linker members, long-name table,
  even padding, member offsets), the symbol index (`PUBDEF`/`COMDEF` indexed, `EXTDEF` not,
  de-duplicated within a member, rejected across members), the reading path (`t` member names, `x` rejecting unsafe names), and
  rejection of non-OMF/bad checksum/missing `MODEND`.
- e2e: assemble 16- and 32-bit fixtures with `tatum -f omf`, pack them with `tatum-ar r`, and link with
  `tatum-link -l`; compare byte for byte with passing several `.obj` files directly;
  `t`'s stdout matches input order; members extracted by `x` are byte-identical to the source `.obj`;
  negative cases cover `AR001/002/005/006/008`.
- Full Debug/Release ctest and the five gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Only `r` creation | The archive could not prove itself inside the repository: member names, padding and dictionary errors would only surface indirectly through the linker; `t`/`x` cost little and allow direct checks |
| `r` merging an existing archive and replacing same names | Needs member reordering and invalidated old dictionaries first, widening the read/write interoperation surface; this batch fixes "rebuild from scratch" for predictable behaviour |
| Allow duplicate common symbols across members | The user chose rejection; and `link_lib.c` takes the first occurrence of a name, so duplicates would make archive semantics depend on member order and easily pick wrong silently |
| Reuse `link_lib.c` for `t`/`x` | It is bound to the `LK` diagnostics and the `LinkLib` data model and exposes only the on-demand pull entry; reusing it would bind the two tools' diagnostic contracts together |
| Archive COFF/ELF/Mach-O members | The existing `-l` pulls OMF members only; other formats would fail at link time and need separate archive classification rules |
| Write timestamps/permissions | Breaks reproducibility; neither `link_lib.c` nor the existing test builders read these fields |

## 4. Consequences and review

- **Positive**: `tatum -f omf` → `tatum-ar r` → `tatum-link -l` forms a closed loop;
  archive bytes are reproducible; `t`/`x` give a direct way to check; the three existing executable targets behave
  unchanged.
- **Negative**: `r` has no incremental replacement, so repacking means rebuilding; no COFF/ELF
  archives; duplicate common symbols across members are always rejected (weak-definition/multi-implementation libraries must be split into archives).
- **Review triggers**: incremental updates (`r` merging, `d` deleting), COFF/ELF members,
  linker-member variants beyond `/`, or a requirement for byte-level interoperation with `lib.exe`/`llvm-lib`
  call for reopening this ADR.
