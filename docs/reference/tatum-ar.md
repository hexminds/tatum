---
title: tatum-ar Command Manual (OMF/COFF/ELF64/Mach-O Archiver)
doc_id: REF-AR
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# tatum-ar Command Manual (OMF/COFF/ELF64 Archiver)

> `tatum-ar` produces and maintains object archives. It writes Microsoft Library (`!<arch>`) archives of 16/32-bit OMF and COFF members (the two-linker-member layout) and GNU/SVR4 archives of ELF64 relocatable members (the single-index layout); one archive has one flavor. It closes the `tatum -f omf` → archive → `tatum-link -l` loop, and also covers the binutils `ar`/`ranlib` roles of create/merge, quick append, reindex, delete, list and extract. Decisions are in [ADR-0226](../adr/0226-ar-archive-writer.md), [ADR-0227](../adr/0227-ar-incremental.md) and [ADR-0254](../adr/0254-ar-quick-append-and-reindex.md).

## 1. Usage and subcommands

```text
tatum-ar r <archive> <object>...    create when missing; merge when present
tatum-ar q <archive> <object>...    append members; never replace
tatum-ar s <archive>                rebuild the symbol index in place (ranlib)
tatum-ar d <archive> <member>...    delete the named members
tatum-ar t <archive>                list member names, one per line
tatum-ar x <archive> [member...]    extract all or the named members to the current directory
tatum-ar -h | --help
tatum-ar --version
```

| Subcommand | Effect | Operands |
| --- | --- | --- |
| `r` | Create the archive if absent; merge if present (same-named members replaced in place, new ones appended) | ≥1 object file |
| `q` | Append members to the end; refuse to overwrite a same-named member (`AR005`) | ≥1 object file |
| `s` | Re-scan every member's symbols and rebuild the symbol index atomically (the `ranlib` operation); no members added or removed | exactly the archive |
| `d` | Delete the named members; remaining members keep their order and the index is rebuilt | ≥1 member name |
| `t` | List member names to stdout, one per line (linker members `/` and `//` are hidden) | exactly the archive |
| `x` | Extract all members, or only the named ones, into the current directory | archive + optional member names |

`r` without an object file, `d` without a member name, `q` without an object file, `s` without exactly one archive, a missing archive name, and an unknown subcommand are all usage errors (`AR001`, exit 2). `t`/`x`/`s`/`d` require the archive to already exist (`AR004` otherwise).

## 2. Archive flavor and layout

- The global header is `!<arch>\n`, followed by 60-byte member headers, each terminated with a backtick + LF and data padded with `\n` to an even length.
- OMF and COFF archives use the Microsoft layout: two linker members (a big-endian symbol table `/`, a little-endian symbol table `/`), an optional long-name table (`//`), then the ordinary members.
- ELF64 archives use the GNU/SVR4 single-index layout.
- Mach-O 64/32 `MH_OBJECT` x86 members use the Darwin/BSD layout (ADR-0283 D6/D7): a leading `__.SYMDEF SORTED` index member (hidden from `t`/`x`) with sorted ranlib entries `(strx u32, member_header_off u32)`, a string-table length and NUL-terminated strings; member headers are 8-byte aligned with `\n` padding; member names of 16 characters or fewer stay inline, longer names use `#1/<len>` with the name bytes prepended to the member data. An emptied Darwin archive keeps the index member.
- Time, uid, gid and mode are always written as `0`, never the system time — archives are byte-for-byte reproducible (INV-08).
- The member name is the basename of the input path; for OMF/COFF/ELF64, names of 15 characters or fewer are written as-is, longer ones go into the `//` long-name table as `/<decimal offset>`.
- One archive holds one flavor; the flavor is inferred from the members and preserved by `r`/`q`/`s` (including an emptied GNU or Darwin archive staying in its flavor). Mixing OMF/COFF/ELF64/Mach-O members reports `AR008`; malformed Mach-O members report `AR002`.

## 3. Subcommand details

### 3.1 `r` — create / merge

- When the archive does not exist, it is created from scratch with the given members in command-line order.
- When it exists, it is read, the retained members keep their original order, and each new input is merged: a name matching a retained member is **replaced in place** (position kept, data and symbols from the new file); a new name is appended.
- A repeated basename within one command line reports `AR005` (no silent "last one wins").
- The symbol dictionary is rebuilt as a whole; duplicate common symbols across members report `AR006`.

### 3.2 `q` — quick append (never replace)

- Reuses the `r` merge pipeline with one difference: an input whose basename matches an existing member reports `AR005` and the whole batch is left unwritten, instead of replacing in place.
- It is a "never overwrite" guard over `r`'s "replace in place"; it does **not** implement GNU `ar`'s "append without rebuilding the index" fast path — this archiver always rewrites a correct index.

### 3.3 `s` — rebuild the symbol index (`ranlib`)

- Loads the archive, re-scans every member's symbols, rebuilds the canonical layout and replaces the archive atomically.
- Repairs a stale or corrupt index and normalizes archives written by other tools (GNU `ar`, `llvm-ar`, `lib.exe`) into tatum's canonical bytes.
- Members remain subject to the same scan restrictions as `r`/`d` (e.g. an OMF member with far `COMDEF` reports `AR002`).

### 3.4 `d` — delete

- Removes the named members and rebuilds the remaining ones in their original order with a fresh index.
- Member names match exactly the full name resolved through the long-name table; no globbing, no path forms.
- Deleting everything is allowed (an empty archive of 140 bytes); any named member that does not exist reports `AR008` and the whole batch is left unwritten.

### 3.5 `t` — list

- Parses the archive and prints one member name per line; the linker members `/` and `//` never appear. Writes to stdout only.

### 3.6 `x` — extract

- With no member names, extracts every ordinary member to the current directory.
- With names, extracts only those; a named member that does not exist reports `AR008`. Extraction is validated against the safe-name rule (`AR007`).

## 4. Atomicity and input validation

- `r`/`q`/`s`/`d` rewrite the archive by first writing `<archive>.tmp` in the same directory and then atomically replacing the target; a failure reports `AR003` and removes the temporary file, so no half-written archive survives.
- Reading the archive, reading the inputs, the member scan, name-existence and symbol-conflict checks all finish before any file is written.
- Each member is validated at the framework level (record type top bit, in-bounds length, checksum, leading `THEADR` for OMF, trailing `MODEND`); a non-OMF/non-COFF/non-ELF64 file, a bad checksum, or a missing `THEADR`/`MODEND` reports `AR002`.
- A member name must be a safe basename (non-empty, not `.`/`..`, no `/`, `\` or `:`); `r` rejects it before writing (`AR007`), keeping the archive extractable.

## 5. Examples

```sh
# create an archive from two 16-bit OMF objects (overwrites an existing file)
tatum-ar r libtest.lib foo.o bar.o

# add a member (replaces foo.o in place if it already exists)
tatum-ar r libtest.lib foo.o

# append without ever overwriting
tatum-ar q libtest.lib baz.o

# rebuild the symbol index (repair / normalize)
tatum-ar s libtest.lib

# list members
tatum-ar t libtest.lib
# foo.o
# bar.o
# baz.o

# extract everything into the current directory
tatum-ar x libtest.lib

# extract one member
tatum-ar x libtest.lib bar.o

# delete members
tatum-ar d libtest.lib bar.o baz.o
```

End-to-end with the toolchain:

```sh
tatum -f omf foo.asm -o foo.o          # 16-bit OMF object
tatum-ar r libtest.lib foo.o           # archive it
tatum-link -o foo.com -e start -l libtest.lib main.o   # link, pulling members on demand
```

## 6. Exit codes and diagnostics

| Exit code | Meaning |
| --- | --- |
| `0` | Success |
| `1` | Runtime failure (invalid input, archive read/write failure, missing member, symbol conflict) |
| `2` | Usage error (bad option, unknown subcommand, missing operand) |

`r`/`q`/`s`/`d`/`x` write nothing to stdout on success; `t` writes to stdout; diagnostics always go to stderr with the `AR` prefix (`docs/diagnostics.md`):

| Code | Meaning |
| --- | --- |
| `AR001` | Invalid command-line option or subcommand, or missing operand |
| `AR002` | Input object cannot be read or is not a valid OMF/COFF/ELF64 object |
| `AR003` | Archive cannot be opened for writing, or a write failed |
| `AR004` | Archive cannot be opened or is not a valid archive (used by `s`/`d`/`t`/`x`) |
| `AR005` | Duplicate member name within one command, or a `q` collision with an existing member |
| `AR006` | Duplicate common symbol across members |
| `AR007` | Member name is not a safe file name, or an extracted file could not be written |
| `AR008` | A named member does not exist (used by `d` and `x`), or an archive mixes members of different formats (OMF/COFF/ELF64/Mach-O) |

## 7. Known limitations

- No `u` (mtime-based update): archive timestamps are fixed at `0` for reproducibility, so there is nothing to compare (ADR-0227 §3).
- One archive holds one flavor; mixing OMF/COFF/ELF64/Mach-O members in a single archive is not supported (the flavor is inferred and preserved). `tatum-link` does not pull Mach-O archive members.
- `q` always rebuilds the index; the GNU "append without index" fast path is deliberately absent.
- Symbol indexing covers **definitions** (`PUBDEF`/`COMDEF` for OMF); `EXTDEF` references are not indexed.
- The member name is the input basename — two inputs from different directories with the same basename collide (`AR005`).

## 8. References

- [ADR-0226 — The OMF archiver tatum-ar](../adr/0226-ar-archive-writer.md)
- [ADR-0227 — incremental operations: r merge and d delete](../adr/0227-ar-incremental.md)
- [ADR-0254 — quick append (`q`) and symbol-index rebuild (`s`)](../adr/0254-ar-quick-append-and-reindex.md)
- [design-linker.md §18 — archive production](../design-linker.md)
- [diagnostics.md](../diagnostics.md)
