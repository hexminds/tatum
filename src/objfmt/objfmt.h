/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_OBJFMT_H
#define TATUM_OBJFMT_H

/* objfmt/objfmt.h: shared object-format primitives (TC-421).
 *
 * Leaf module: it knows nothing about linking, archiving or assembling.
 * The linker, the archiver and the object writers use these helpers instead
 * of keeping their own copies of the byte-order and OMF record decoding
 * rules. Error reporting stays with the caller: decoders return a status and
 * the caller maps it to its own diagnostic code and wording. */

#include "strutil.h"

#include <stddef.h>
#include <stdint.h>

/* Little-endian byte-array read/write primitives. */
uint16_t objfmt_rd16(const uint8_t *p);
uint32_t objfmt_rd32(const uint8_t *p);
uint64_t objfmt_rd64(const uint8_t *p);
void objfmt_wr16(uint8_t *p, uint16_t v);
void objfmt_wr32(uint8_t *p, uint32_t v);
void objfmt_wr64(uint8_t *p, uint64_t v);

/* Little-endian SBuf writers (object, archive and CodeDirectory writers). */
void objfmt_put_u8(SBuf *b, unsigned v);
void objfmt_put_u16(SBuf *b, unsigned v);
void objfmt_put_u32(SBuf *b, uint32_t v);
void objfmt_put_u64(SBuf *b, uint64_t v);

/* OMF variable-length field decoder status. */
typedef enum { OBJFMT_OK = 0, OBJFMT_TRUNCATED, OBJFMT_INVALID } ObjfmtStatus;

/* OMF variable-length index: below 0x80 one byte; otherwise
 * 0x80|high 7 bits followed by the low 8 bits. *pos advances past the
 * bytes consumed. */
ObjfmtStatus objfmt_omf_get_index(const uint8_t *p, size_t n, size_t *pos, unsigned *v);

/* COMDEF communal length / alignment: below 0x80 one byte; 0x81 / 0x84 / 0x88
 * followed by 2 / 3 / 4 little-endian bytes (ADR-0223 D11). */
ObjfmtStatus objfmt_omf_get_communal(const uint8_t *p, size_t n, size_t *pos, uint32_t *v);

/* COFF 8-byte Name field decoder (IMAGE_SYMBOL.Name / IMAGE_SECTION_HEADER.Name).
 * Supports <Zeros=0><Offset>, "/<decimal>" string-table offsets, and inline up-to-8-byte
 * short names (copied into short_name[9] with a trailing NUL). Long names require a non-NULL
 * strtab, 4 <= offset < str_size, and a NUL terminator within strtab[offset..str_size).
 * Returns a borrowed pointer into strtab or short_name, or NULL on an invalid long name. */
const char *objfmt_coff_name(const uint8_t *raw, const uint8_t *strtab, size_t str_size,
                             char short_name[9]);

#endif /* TATUM_OBJFMT_H */
