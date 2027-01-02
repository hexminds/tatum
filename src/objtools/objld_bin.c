/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld_bin.c — flat binary reader (ADR-0314 D3, TC-537).
 *
 * A flat binary carries no headers, so the model gets one anonymous section
 * holding the whole file. `--bdfd` style hints are the caller's business; the
 * model records only what the bytes prove.
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

static const char *bin_base_name(const char *path) {
    const char *base = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    return base;
}

bool objld_load_bin(const uint8_t *data, size_t len, const char *path, Tobj *o, TobjError *err) {
    (void)err;
    o->fmt = TOBJ_FMT_BIN;
    o->bits = 16;
    o->cpu = TOBJ_CPU_I8086;
    o->entry = 0;
    TobjSection *s = objld_add_section(o);
    const char *base = path ? bin_base_name(path) : NULL;
    s->name = str_dup(base && base[0] ? base : ".data");
    s->type = TOBJ_SEC_CODE;
    s->flags = TOBJ_SEC_CODE;
    s->addralign = 1;
    s->offset = 0;
    s->size = len;
    if (len) {
        s->data = (uint8_t *)tatum_xmalloc(len);
        memcpy(s->data, data, len);
        s->data_len = len;
    }
    return true;
}
