/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_bin.c — flat binary emitter for the `Tobj` model (ADR-0314 D2/D3).
 *
 * Collects allocatable non-NOBITS sections with payload bytes, orders them by
 * virtual address (falling back to section order when VMAs are equal), and
 * writes a contiguous flat image with zero-fill between gaps.
 */

#include "objtools/objst.h"

#include "alloc.h"
#include "objtools/objld.h"

#include <stdlib.h>

enum { SHF_ALLOC = 0x2u, SHT_NOBITS = 8 };

typedef struct {
    size_t idx;
    uint64_t addr;
} BinSpan;

static int cmp_span(const void *a, const void *b) {
    const BinSpan *sa = (const BinSpan *)a;
    const BinSpan *sb = (const BinSpan *)b;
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
    /* Flat / other formats: emit sections with contents that are not BSS/INFO/DEBUG. */
    if (s->flags & (TOBJ_SEC_BSS | TOBJ_SEC_INFO | TOBJ_SEC_DEBUG)) {
        return false;
    }
    return true;
}

bool objst_emit_bin_opts(const Tobj *o, const ObjEmitOpts *opts, SBuf *out, TobjError *err) {
    (void)err;
    uint8_t fill = opts ? opts->gap_fill : 0u;
    bool has_pad_to = opts ? opts->has_pad_to : false;
    uint64_t pad_to = opts ? opts->pad_to : 0u;
    BinSpan *spans = NULL;
    size_t n = 0;

    bool any_nonzero_vma = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        if (!sec_is_loadable(o, &o->secs[i])) {
            continue;
        }
        if (o->secs[i].addr != 0) {
            any_nonzero_vma = true;
        }
    }

    uint64_t cur_addr = 0;
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!sec_is_loadable(o, s)) {
            continue;
        }
        spans = (BinSpan *)tatum_xrealloc(spans, (n + 1) * sizeof *spans);
        spans[n].idx = i;
        if (any_nonzero_vma) {
            spans[n].addr = s->addr;
        } else {
            spans[n].addr = cur_addr;
            cur_addr += s->data_len;
        }
        n++;
    }

    if (n == 0) {
        return true;
    }

    qsort(spans, n, sizeof *spans, cmp_span);

    uint64_t base = spans[0].addr;
    char fill_buf[64];
    for (size_t k = 0; k < sizeof fill_buf; k++) {
        fill_buf[k] = (char)fill;
    }
    for (size_t i = 0; i < n; i++) {
        const TobjSection *s = &o->secs[spans[i].idx];
        uint64_t target_off = spans[i].addr - base;
        while (out->len < target_off) {
            size_t gap = (size_t)(target_off - out->len);
            size_t chunk = gap < sizeof fill_buf ? gap : sizeof fill_buf;
            sbuf_putn(out, fill_buf, chunk);
        }
        sbuf_putn(out, (const char *)s->data, s->data_len);
    }

    if (has_pad_to && pad_to > base) {
        uint64_t target_len = pad_to - base;
        while (out->len < target_len) {
            size_t gap = (size_t)(target_len - out->len);
            size_t chunk = gap < sizeof fill_buf ? gap : sizeof fill_buf;
            sbuf_putn(out, fill_buf, chunk);
        }
    }

    free(spans);
    return true;
}

bool objst_emit_bin(const Tobj *o, SBuf *out, TobjError *err) {
    return objst_emit_bin_opts(o, NULL, out, err);
}
