/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld.h — container loaders for the `Tobj` model (ADR-0314 D3, TC-537).
 *
 * One loader per container format. Each loader is a pure function over the
 * bytes the caller already read: it fills `Tobj`, borrows the payload
 * pointers from `data`, and reports failures through `TobjError` instead of
 * printing (the tool owns wording and diagnostics, ADR-0314 D2).
 *
 * Nothing here writes a file. The M2+ rewriters reuse the same model and
 * the raw slices it preserves.
 */

#ifndef TATUM_OBJLD_H
#define TATUM_OBJLD_H

#include "objtools/tobj.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Read the whole file into memory (caller frees). Fills `err` on failure with
 * code "004" (cannot open) or "006" (unreadable). */
bool objld_read_file(const char *path, uint8_t **out, size_t *out_len, TobjError *err);

/* True when the bytes start with the archive magic. */
bool objld_is_archive(const uint8_t *data, size_t len);

/* Dispatch on the detected format and fill `o` (already initialized by the
 * caller). `path` is used for OMF/flat naming only. */
bool objld_load(const uint8_t *data, size_t len, const char *path, Tobj *o, TobjError *err);

bool objld_load_elf(const uint8_t *data, size_t len, Tobj *o, TobjError *err);
bool objld_load_coff(const uint8_t *data, size_t len, Tobj *o, TobjError *err);
bool objld_load_macho(const uint8_t *data, size_t len, Tobj *o, TobjError *err);
bool objld_load_omf(const uint8_t *data, size_t len, Tobj *o, TobjError *err);
bool objld_load_bin(const uint8_t *data, size_t len, const char *path, Tobj *o, TobjError *err);

/* Fill `err` with a code ("007" .. "012") and a formatted message. */
void objld_fail(TobjError *err, const char *code, const char *fmt, ...);

/* Append helpers shared by the loaders. They allocate, so a failing loader
 * can just `return false` and let the caller call `tobj_free`. */
TobjSection *objld_add_section(Tobj *o);
TobjSymbol *objld_add_symbol(Tobj *o);
TobjReloc *objld_add_reloc(TobjSection *s);
void objld_add_omf_record(Tobj *o, uint8_t type, uint32_t offset, uint32_t len);

/* Normalized symbol classification shared by the loaders (also used for
 * Mach-O n_type and COFF storage classes). */
uint8_t objld_bind_from_elf(uint8_t bind);
uint8_t objld_type_from_elf(uint8_t type);
uint8_t objld_vis_from_elf(uint8_t other);

#endif /* TATUM_OBJLD_H */
