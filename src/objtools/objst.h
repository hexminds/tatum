/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst.h — container emitters for the `Tobj` model (ADR-0314 D3, TC-540).
 *
 * Pure serialization functions over `Tobj`: they write the resulting bytes
 * into an `SBuf` and report failures via `TobjError` instead of printing.
 */

#ifndef TATUM_OBJST_H
#define TATUM_OBJST_H

#include "objtools/tobj.h"
#include "strutil.h"

#include <stdbool.h>
#include <stdint.h>

/* Emit an ELF32 or ELF64 file from `o` (honoring `o->bits`, `o->big_endian`,
 * `o->elf_type`, `o->elf_osabi`, `o->elf_abiversion`, `o->elf_shstrndx`).
 * When `rebuild_shstrtab` is false and the existing shstrtab section payload
 * is intact, its bytes are preserved verbatim for byte-identical round-trips. */
bool objst_emit_elf(const Tobj *o, SBuf *out, TobjError *err);

/* Emit a COFF relocatable object (win32/win64) or PE32/PE32+ image from `o`.
 * Preserves raw COFF symbol/aux records, string table, section flags/vsize,
 * DOS stub, and PE optional header bytes for byte-identical round-trips. */
bool objst_emit_coff(const Tobj *o, SBuf *out, TobjError *err);

/* Emit a Mach-O 32 or 64 object from `o` (honoring `o->bits`, `o->big_endian`,
 * load commands, section metadata, raw relocation words, and LC_SYMTAB). */
bool objst_emit_macho(const Tobj *o, SBuf *out, TobjError *err);

/* Emit an OMF 16-bit or 32-bit object module from `o`. Preserves raw OMF
 * records verbatim when unmodified; rejects unsupported record mutations. */
bool objst_emit_omf(const Tobj *o, SBuf *out, TobjError *err);

/* Optional layout/padding parameters for flat binary, S-Record and Intel HEX
 * emitters (ADR-0314 D2, TC-543). */
typedef struct {
    bool has_pad_to;
    uint64_t pad_to;
    uint8_t gap_fill;
} ObjEmitOpts;

/* Emit a flat binary image from `o`: collects allocatable non-NOBITS sections
 * ordered by virtual address (falling back to file order when all VMAs are 0)
 * and fills gaps between them (with `opts->gap_fill`, or 0 when `opts` is NULL). */
bool objst_emit_bin_opts(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err);
bool objst_emit_bin(const Tobj *o, SBuf *out, TobjError *err);

/* Emit a Motorola S-Record image (`S0` header, `S1`/`S2`/`S3` data records,
 * `S9`/`S8`/`S7` termination record) from `o`. */
bool objst_emit_srec(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err);

/* Emit an Intel HEX image (`04` extended linear address, `00` data records,
 * optional `05` start linear address, `01` EOF record) from `o`. */
bool objst_emit_ihex(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err);

#endif /* TATUM_OBJST_H */
