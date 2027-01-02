/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld.c — loader plumbing shared by the container readers (ADR-0314).
 *
 * Owns the file read, the format dispatch, the grow-only builders for the
 * model's arrays, and the fault formatter. The format knowledge lives in the
 * per-format files.
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "compat.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void objld_fail(TobjError *err, const char *code, const char *fmt, ...) {
    if (!err) {
        return;
    }
    snprintf(err->code, sizeof err->code, "%s", code);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err->message, sizeof err->message, fmt, ap);
    va_end(ap);
}

bool objld_read_file(const char *path, uint8_t **out, size_t *out_len, TobjError *err) {
    *out = NULL;
    *out_len = 0;
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        objld_fail(err, "004", "cannot open '%s'", path);
        return false;
    }
    SBuf b;
    sbuf_init(&b);
    unsigned char chunk[65536];
    for (;;) {
        size_t n = fread(chunk, 1, sizeof chunk, f);
        if (n > 0) {
            sbuf_putn(&b, (const char *)chunk, n);
        }
        if (n < sizeof chunk) {
            break;
        }
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        sbuf_free(&b);
        objld_fail(err, "006", "cannot read '%s'", path);
        return false;
    }
    size_t len = b.len;
    if (len == 0) {
        sbuf_free(&b);
        objld_fail(err, "006", "input file is empty");
        return false;
    }
    /* sbuf keeps a trailing NUL; hand back exactly the payload bytes. */
    uint8_t *data = (uint8_t *)tatum_xmalloc(len ? len : 1);
    if (len) {
        memcpy(data, b.data, len);
    }
    sbuf_free(&b);
    *out = data;
    *out_len = len;
    return true;
}

bool objld_is_archive(const uint8_t *data, size_t len) {
    return data && len >= 8 && memcmp(data, "!<arch>\n", 8) == 0;
}

TobjSection *objld_add_section(Tobj *o) {
    o->secs = (TobjSection *)tatum_xrealloc(o->secs, (o->n_secs + 1) * sizeof *o->secs);
    TobjSection *s = &o->secs[o->n_secs++];
    memset(s, 0, sizeof *s);
    return s;
}

TobjSymbol *objld_add_symbol(Tobj *o) {
    o->syms = (TobjSymbol *)tatum_xrealloc(o->syms, (o->n_syms + 1) * sizeof *o->syms);
    TobjSymbol *s = &o->syms[o->n_syms++];
    memset(s, 0, sizeof *s);
    s->shndx = TOBJ_SHN_UNDEF;
    return s;
}

TobjReloc *objld_add_reloc(TobjSection *s) {
    s->relocs = (TobjReloc *)tatum_xrealloc(s->relocs, (s->n_relocs + 1) * sizeof *s->relocs);
    TobjReloc *r = &s->relocs[s->n_relocs++];
    memset(r, 0, sizeof *r);
    r->sym = TOBJ_SYM_NONE;
    return r;
}

void objld_add_omf_record(Tobj *o, uint8_t type, uint32_t offset, uint32_t len) {
    o->omf_recs =
        (TobjOmfRec *)tatum_xrealloc(o->omf_recs, (o->n_omf_recs + 1) * sizeof *o->omf_recs);
    TobjOmfRec *r = &o->omf_recs[o->n_omf_recs++];
    r->type = type;
    r->offset = offset;
    r->len = len;
}

uint8_t objld_bind_from_elf(uint8_t bind) {
    switch (bind) {
    case 0:
        return TOBJ_BIND_LOCAL;
    case 1:
        return TOBJ_BIND_GLOBAL;
    case 2:
        return TOBJ_BIND_WEAK;
    default:
        return TOBJ_BIND_UNKNOWN;
    }
}

uint8_t objld_type_from_elf(uint8_t type) {
    switch (type) {
    case 0:
        return TOBJ_TYPE_NOTYPE;
    case 1:
        return TOBJ_TYPE_OBJECT;
    case 2:
        return TOBJ_TYPE_FUNC;
    case 3:
        return TOBJ_TYPE_SECTION;
    case 4:
        return TOBJ_TYPE_FILE;
    default:
        return TOBJ_TYPE_UNKNOWN;
    }
}

uint8_t objld_vis_from_elf(uint8_t other) {
    switch (other & 3u) {
    case 0:
        return TOBJ_VIS_DEFAULT;
    case 1:
        return TOBJ_VIS_INTERNAL;
    case 2:
        return TOBJ_VIS_HIDDEN;
    default:
        return TOBJ_VIS_PROTECTED;
    }
}

bool objld_load(const uint8_t *data, size_t len, const char *path, Tobj *o, TobjError *err) {
    TobjFormat fmt = tobj_detect(data, len);
    switch (fmt) {
    case TOBJ_FMT_ELF:
        return objld_load_elf(data, len, o, err);
    case TOBJ_FMT_COFF:
        return objld_load_coff(data, len, o, err);
    case TOBJ_FMT_MACHO:
        return objld_load_macho(data, len, o, err);
    case TOBJ_FMT_OMF:
        return objld_load_omf(data, len, o, err);
    case TOBJ_FMT_BIN:
        return objld_load_bin(data, len, path, o, err);
    default:
        objld_fail(err, "007", "unrecognized object format");
        return false;
    }
}
