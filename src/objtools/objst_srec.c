/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_srec.c — Motorola S-Record emitter for the `Tobj` model
 * (ADR-0314 D2/D3, TC-543).
 *
 * Emits S0 header, S1/S2/S3 data records (16 bytes per record max), and a
 * matching S9/S8/S7 termination record with `o->entry`. Uses LF line endings
 * and uppercase hex for deterministic cross-platform output (INV-08).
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
} SrecSpan;

static int cmp_span(const void *a, const void *b) {
    const SrecSpan *sa = (const SrecSpan *)a;
    const SrecSpan *sb = (const SrecSpan *)b;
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

static void emit_srec_line(SBuf *out, char type, int addr_bytes, uint32_t addr, const uint8_t *data,
                           size_t len) {
    static const char hex[] = "0123456789ABCDEF";
    uint8_t count = (uint8_t)((size_t)addr_bytes + len + 1u);
    uint32_t sum = count;
    char hdr[16];
    size_t p = 0;

    hdr[p++] = 'S';
    hdr[p++] = type;
    hdr[p++] = hex[(count >> 4) & 0xf];
    hdr[p++] = hex[count & 0xf];
    for (int i = addr_bytes - 1; i >= 0; i--) {
        uint8_t b = (uint8_t)((addr >> (i * 8)) & 0xffu);
        sum += b;
        hdr[p++] = hex[(b >> 4) & 0xf];
        hdr[p++] = hex[b & 0xf];
    }
    sbuf_putn(out, hdr, p);

    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        sum += b;
        char pair[2] = {hex[(b >> 4) & 0xf], hex[b & 0xf]};
        sbuf_putn(out, pair, 2);
    }

    uint8_t cksum = (uint8_t)((~sum) & 0xffu);
    char tail[3] = {hex[(cksum >> 4) & 0xf], hex[cksum & 0xf], '\n'};
    sbuf_putn(out, tail, 3);
}

static void emit_srec_data(SBuf *out, int addr_bytes, char rec_type, uint64_t addr,
                           const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        emit_srec_line(out, rec_type, addr_bytes, (uint32_t)(addr + off), data + off, chunk);
        off += chunk;
    }
}

static void emit_srec_fill(SBuf *out, int addr_bytes, char rec_type, uint64_t addr, uint64_t len,
                           uint8_t fill) {
    uint8_t buf[16];
    memset(buf, fill, sizeof buf);
    while (len > 0) {
        size_t chunk = len < 16u ? (size_t)len : 16u;
        emit_srec_line(out, rec_type, addr_bytes, (uint32_t)addr, buf, chunk);
        addr += chunk;
        len -= chunk;
    }
}

bool objst_emit_srec(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err) {
    uint8_t fill = opts ? opts->gap_fill : 0u;
    bool has_pad_to = opts ? opts->has_pad_to : false;
    uint64_t pad_to = opts ? opts->pad_to : 0u;

    SrecSpan *spans = NULL;
    size_t n = 0;
    bool any_nonzero_vma = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        if (sec_is_loadable(o, &o->secs[i]) && o->secs[i].addr != 0) {
            any_nonzero_vma = true;
        }
    }

    uint64_t max_end = 0;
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
                         "srec output does not support addresses above 0xffffffff");
            }
            return false;
        }
        uint64_t end = a + (uint64_t)s->data_len;
        if (end > max_end) {
            max_end = end;
        }
        spans = (SrecSpan *)tatum_xrealloc(spans, (n + 1) * sizeof *spans);
        spans[n].idx = i;
        spans[n].addr = a;
        n++;
    }

    if (has_pad_to) {
        if (pad_to > 0x100000000ull) {
            free(spans);
            if (err) {
                strcpy(err->code, "010");
                snprintf(err->message, sizeof err->message,
                         "srec --pad-to address exceeds 32-bit range");
            }
            return false;
        }
        if (pad_to > max_end) {
            max_end = pad_to;
        }
    }

    if (o->entry > 0xffffffffull) {
        free(spans);
        if (err) {
            strcpy(err->code, "010");
            snprintf(err->message, sizeof err->message,
                     "srec output does not support entry addresses above 0xffffffff");
        }
        return false;
    }

    uint64_t highest = max_end > 0 ? max_end - 1u : 0;
    if (o->entry > highest) {
        highest = o->entry;
    }

    int addr_bytes = 2;
    char data_type = '1';
    char end_type = '9';
    if (highest > 0xffffffull) {
        addr_bytes = 4;
        data_type = '3';
        end_type = '7';
    } else if (highest > 0xffffull) {
        addr_bytes = 3;
        data_type = '2';
        end_type = '8';
    }

    /* Header record */
    emit_srec_line(out, '0', 2, 0, NULL, 0);

    if (n > 0) {
        qsort(spans, n, sizeof *spans, cmp_span);
        uint64_t end_cursor = spans[0].addr;
        for (size_t i = 0; i < n; i++) {
            const TobjSection *s = &o->secs[spans[i].idx];
            if (spans[i].addr > end_cursor && fill != 0) {
                emit_srec_fill(out, addr_bytes, data_type, end_cursor, spans[i].addr - end_cursor,
                               fill);
            }
            emit_srec_data(out, addr_bytes, data_type, spans[i].addr, s->data, s->data_len);
            uint64_t span_end = spans[i].addr + s->data_len;
            if (span_end > end_cursor) {
                end_cursor = span_end;
            }
        }
        if (has_pad_to && pad_to > end_cursor) {
            emit_srec_fill(out, addr_bytes, data_type, end_cursor, pad_to - end_cursor, fill);
        }
    } else if (has_pad_to && pad_to > 0) {
        emit_srec_fill(out, addr_bytes, data_type, 0, pad_to, fill);
    }

    /* Termination record */
    emit_srec_line(out, end_type, addr_bytes, (uint32_t)o->entry, NULL, 0);

    free(spans);
    return true;
}
