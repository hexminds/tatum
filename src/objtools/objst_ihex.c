/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_ihex.c — Intel HEX emitter for the `Tobj` model
 * (ADR-0314 D2/D3, TC-543).
 *
 * Emits type 04 (extended linear address), type 00 (data, up to 16 bytes per
 * record without crossing a 64 KiB boundary), optional type 05 (start linear
 * address when `o->entry != 0`), and type 01 (EOF). Uses LF line endings and
 * uppercase hex for deterministic cross-platform output (INV-08).
 */

#include "objtools/objst.h"

#include "alloc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SHF_ALLOC = 0x2u, SHT_NOBITS = 8 };

typedef struct {
    size_t idx;
    uint64_t addr;
} IhexSpan;

static int cmp_span(const void *a, const void *b) {
    const IhexSpan *sa = (const IhexSpan *)a;
    const IhexSpan *sb = (const IhexSpan *)b;
    if (sa->addr < sb->addr) {
        return -1;
    }
    if (sa->addr > sb->addr) {
        return 1;
    }
    return sa->idx < sb->idx ? -1 : (sa->idx > sb->idx ? 1 : 0);
}

static bool sec_is_loadable(const Tobj *o, const TobjSection *s) {
    if (!s->data || s->data_len == 0) {
        return false;
    }
    if (o->fmt == TOBJ_FMT_ELF) {
        if (s->type == SHT_NOBITS) {
            return false;
        }
        return (s->raw_flags & SHF_ALLOC) != 0;
    }
    if (s->flags & (TOBJ_SEC_BSS | TOBJ_SEC_INFO | TOBJ_SEC_DEBUG)) {
        return false;
    }
    return true;
}

static void emit_ihex_line(SBuf *out, uint8_t rec_type, uint16_t addr, const uint8_t *data,
                           size_t len) {
    static const char hex[] = "0123456789ABCDEF";
    uint8_t count = (uint8_t)len;
    uint32_t sum = count + (uint32_t)((addr >> 8) & 0xffu) + (uint32_t)(addr & 0xffu) + rec_type;
    char hdr[9];
    hdr[0] = ':';
    hdr[1] = hex[(count >> 4) & 0xf];
    hdr[2] = hex[count & 0xf];
    hdr[3] = hex[(addr >> 12) & 0xf];
    hdr[4] = hex[(addr >> 8) & 0xf];
    hdr[5] = hex[(addr >> 4) & 0xf];
    hdr[6] = hex[addr & 0xf];
    hdr[7] = hex[(rec_type >> 4) & 0xf];
    hdr[8] = hex[rec_type & 0xf];
    sbuf_putn(out, hdr, 9);

    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        sum += b;
        char pair[2] = {hex[(b >> 4) & 0xf], hex[b & 0xf]};
        sbuf_putn(out, pair, 2);
    }

    uint8_t cksum = (uint8_t)((~sum + 1u) & 0xffu);
    char tail[3] = {hex[(cksum >> 4) & 0xf], hex[cksum & 0xf], '\n'};
    sbuf_putn(out, tail, 3);
}

static void ensure_upper_addr(SBuf *out, bool *has_upper, uint16_t *cur_upper, uint32_t addr) {
    uint16_t hi = (uint16_t)(addr >> 16);
    if (!*has_upper) {
        *has_upper = true;
        *cur_upper = hi;
        if (hi != 0) {
            uint8_t payload[2] = {(uint8_t)(hi >> 8), (uint8_t)(hi & 0xffu)};
            emit_ihex_line(out, 0x04, 0x0000, payload, 2);
        }
    } else if (hi != *cur_upper) {
        *cur_upper = hi;
        uint8_t payload[2] = {(uint8_t)(hi >> 8), (uint8_t)(hi & 0xffu)};
        emit_ihex_line(out, 0x04, 0x0000, payload, 2);
    }
}

static void emit_ihex_data(SBuf *out, bool *has_upper, uint16_t *cur_upper, uint64_t addr,
                           const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        uint32_t a = (uint32_t)(addr + off);
        ensure_upper_addr(out, has_upper, cur_upper, a);
        uint32_t rem_page = 0x10000u - (a & 0xffffu);
        size_t chunk = len - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        if (chunk > rem_page) {
            chunk = rem_page;
        }
        emit_ihex_line(out, 0x00, (uint16_t)(a & 0xffffu), data + off, chunk);
        off += chunk;
    }
}

static void emit_ihex_fill(SBuf *out, bool *has_upper, uint16_t *cur_upper, uint64_t addr,
                           uint64_t len, uint8_t fill) {
    uint8_t buf[16];
    memset(buf, fill, sizeof buf);
    while (len > 0) {
        uint32_t a = (uint32_t)addr;
        ensure_upper_addr(out, has_upper, cur_upper, a);
        uint32_t rem_page = 0x10000u - (a & 0xffffu);
        size_t chunk = len < 16u ? (size_t)len : 16u;
        if (chunk > rem_page) {
            chunk = rem_page;
        }
        emit_ihex_line(out, 0x00, (uint16_t)(a & 0xffffu), buf, chunk);
        addr += chunk;
        len -= chunk;
    }
}

bool objst_emit_ihex(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err) {
    uint8_t fill = opts ? opts->gap_fill : 0u;
    bool has_pad_to = opts ? opts->has_pad_to : false;
    uint64_t pad_to = opts ? opts->pad_to : 0u;

    IhexSpan *spans = NULL;
    size_t n = 0;
    bool any_nonzero_vma = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        if (sec_is_loadable(o, &o->secs[i]) && o->secs[i].addr != 0) {
            any_nonzero_vma = true;
        }
    }

    uint64_t cur_addr = 0;
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!sec_is_loadable(o, s)) {
            continue;
        }
        uint64_t a = any_nonzero_vma ? s->addr : cur_addr;
        if (!any_nonzero_vma) {
            cur_addr += s->data_len;
        }
        if (a > 0xffffffffull || (uint64_t)s->data_len > 0x100000000ull - a) {
            free(spans);
            if (err) {
                strcpy(err->code, "010");
                snprintf(err->message, sizeof err->message,
                         "ihex output does not support addresses above 0xffffffff");
            }
            return false;
        }
        spans = (IhexSpan *)tatum_xrealloc(spans, (n + 1) * sizeof *spans);
        spans[n].idx = i;
        spans[n].addr = a;
        n++;
    }

    if (has_pad_to && pad_to > 0x100000000ull) {
        free(spans);
        if (err) {
            strcpy(err->code, "010");
            snprintf(err->message, sizeof err->message,
                     "ihex --pad-to address exceeds 32-bit range");
        }
        return false;
    }

    if (o->entry > 0xffffffffull) {
        free(spans);
        if (err) {
            strcpy(err->code, "010");
            snprintf(err->message, sizeof err->message,
                     "ihex output does not support entry addresses above 0xffffffff");
        }
        return false;
    }

    bool has_upper = false;
    uint16_t cur_upper = 0;

    if (n > 0) {
        qsort(spans, n, sizeof *spans, cmp_span);
        uint64_t end_cursor = spans[0].addr;
        for (size_t i = 0; i < n; i++) {
            const TobjSection *s = &o->secs[spans[i].idx];
            if (spans[i].addr > end_cursor && fill != 0) {
                emit_ihex_fill(out, &has_upper, &cur_upper, end_cursor, spans[i].addr - end_cursor,
                               fill);
            }
            emit_ihex_data(out, &has_upper, &cur_upper, spans[i].addr, s->data, s->data_len);
            uint64_t span_end = spans[i].addr + s->data_len;
            if (span_end > end_cursor) {
                end_cursor = span_end;
            }
        }
        if (has_pad_to && pad_to > end_cursor) {
            emit_ihex_fill(out, &has_upper, &cur_upper, end_cursor, pad_to - end_cursor, fill);
        }
    } else if (has_pad_to && pad_to > 0) {
        emit_ihex_fill(out, &has_upper, &cur_upper, 0, pad_to, fill);
    }

    if (o->entry != 0) {
        uint32_t e = (uint32_t)o->entry;
        uint8_t ep[4] = {(uint8_t)(e >> 24), (uint8_t)(e >> 16), (uint8_t)(e >> 8),
                         (uint8_t)(e & 0xffu)};
        emit_ihex_line(out, 0x05, 0x0000, ep, 4);
    }

    /* EOF record */
    emit_ihex_line(out, 0x01, 0x0000, NULL, 0);

    free(spans);
    return true;
}
