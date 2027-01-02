/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld_omf.c — Intel OMF reader (ADR-0314 D3, TC-537).
 *
 * Record framing matches the writer in `src/lang_obj_omf.c`: one type byte,
 * a little-endian 16-bit length that counts the payload plus the checksum
 * byte, then the payload, then the additive checksum. Indices are the
 * variable-length ones in `objfmt_omf_get_index`.
 *
 * The fields that the model needs (sections, symbols, data, fixups) are
 * decoded; FIXUP threading is refused with "012" rather than guessed, and
 * the frame/target layout follows the linker's reader in
 * `src/link/link_omf.c` so both agree on the same bytes.
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "objfmt/objfmt.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OMF_THEADR 0x80
#define OMF_COMENT 0x88
#define OMF_MODEND 0x8A
#define OMF_MODEND32 0x8B
#define OMF_EXTDEF 0x8C
#define OMF_PUBDEF 0x90
#define OMF_PUBDEF32 0x91
#define OMF_LNAMES 0x96
#define OMF_SEGDEF 0x98
#define OMF_SEGDEF32 0x99
#define OMF_GRPDEF 0x9A
#define OMF_FIXUPP 0x9C
#define OMF_FIXUPP32 0x9D
#define OMF_LEDATA 0xA0
#define OMF_LEDATA32 0xA1
#define OMF_LIDATA 0xA2
#define OMF_LIDATA32 0xA3
#define OMF_COMDEF 0xB0

typedef struct {
    const uint8_t *p;
    size_t n;
    size_t pos;
} OmfCur;

typedef struct {
    char **lnames;
    size_t n_lnames;

    char **ext;
    size_t n_ext;
    char **com;
    size_t n_com;
    char **grp;
    size_t n_grp;

    /* OMF segment index (1-based) to section index in `Tobj`, or -1. */
    int *seg_sec;
    size_t n_segs;

    unsigned bits;
    bool saw_wide;

    /* Most recent data record, for FIXUP offsets. */
    bool have_data;
    int data_sec;
    uint32_t data_start;
    uint32_t data_len;
} OmfMod;

static void omf_mod_free(OmfMod *m) {
    for (size_t i = 0; i < m->n_lnames; i++) {
        free(m->lnames[i]);
    }
    free(m->lnames);
    for (size_t i = 0; i < m->n_ext; i++) {
        free(m->ext[i]);
    }
    free(m->ext);
    for (size_t i = 0; i < m->n_com; i++) {
        free(m->com[i]);
    }
    free(m->com);
    for (size_t i = 0; i < m->n_grp; i++) {
        free(m->grp[i]);
    }
    free(m->grp);
    free(m->seg_sec);
    memset(m, 0, sizeof *m);
}

static char *omf_push(char ***arr, size_t *n, const char *name, size_t len) {
    char *copy = str_dup_n(name, len);
    *arr = (char **)tatum_xrealloc(*arr, (*n + 1) * sizeof **arr);
    (*arr)[(*n)++] = copy;
    return copy;
}

static bool omf_need(const OmfCur *c, size_t k, TobjError *err) {
    if (k > c->n - c->pos) {
        objld_fail(err, "010", "OMF record is truncated");
        return false;
    }
    return true;
}

static bool omf_u8(OmfCur *c, unsigned *out, TobjError *err) {
    if (!omf_need(c, 1, err)) {
        return false;
    }
    *out = c->p[c->pos++];
    return true;
}

static bool omf_u16(OmfCur *c, unsigned *out, TobjError *err) {
    if (!omf_need(c, 2, err)) {
        return false;
    }
    *out = objfmt_rd16(c->p + c->pos);
    c->pos += 2;
    return true;
}

static bool omf_u32(OmfCur *c, uint32_t *out, TobjError *err) {
    if (!omf_need(c, 4, err)) {
        return false;
    }
    *out = objfmt_rd32(c->p + c->pos);
    c->pos += 4;
    return true;
}

static bool omf_index(OmfCur *c, unsigned *out, TobjError *err) {
    ObjfmtStatus st = objfmt_omf_get_index(c->p, c->n, &c->pos, out);
    if (st != OBJFMT_OK) {
        objld_fail(err, "010", "OMF index is truncated");
        return false;
    }
    return true;
}

static bool omf_name(OmfCur *c, const char **out, size_t *len, TobjError *err) {
    unsigned l = 0;
    if (!omf_u8(c, &l, err)) {
        return false;
    }
    if (!omf_need(c, l, err)) {
        return false;
    }
    *out = (const char *)c->p + c->pos;
    *len = l;
    c->pos += l;
    return true;
}

static const char *omf_lname(const OmfMod *m, unsigned idx) {
    if (idx == 0 || idx > m->n_lnames) {
        return NULL;
    }
    return m->lnames[idx - 1];
}

static uint32_t omf_align(uint8_t acbp) {
    switch ((acbp >> 5) & 7u) {
    case 0:
        return 0; /* absolute */
    case 1:
        return 1;
    case 2:
        return 2;
    case 3:
        return 16;
    case 4:
        return 256;
    case 5:
        return 4;
    case 6:
        return 4096;
    default:
        return 0;
    }
}

static bool omf_parse_lnames(OmfMod *m, const uint8_t *p, size_t n, TobjError *err) {
    OmfCur c = {p, n, 0};
    while (c.pos < c.n) {
        const char *s = NULL;
        size_t len = 0;
        if (!omf_name(&c, &s, &len, err)) {
            return false;
        }
        omf_push(&m->lnames, &m->n_lnames, s, len);
    }
    return true;
}

/* SEGDEF: ACBP, length, name index, class index, overlay index. */
static bool omf_parse_segdef(Tobj *o, OmfMod *m, const uint8_t *p, size_t n, bool wide,
                             TobjError *err) {
    OmfCur c = {p, n, 0};
    if (!omf_need(&c, 1, err)) {
        return false;
    }
    uint8_t acbp = p[c.pos++];
    uint32_t len = 0;
    if (wide) {
        if (!omf_u32(&c, &len, err)) {
            return false;
        }
    } else {
        unsigned v = 0;
        if (!omf_u16(&c, &v, err)) {
            return false;
        }
        len = v;
    }
    unsigned name_idx = 0, class_idx = 0, overlay_idx = 0;
    if (!omf_index(&c, &name_idx, err) || !omf_index(&c, &class_idx, err) ||
        !omf_index(&c, &overlay_idx, err)) {
        return false;
    }
    (void)overlay_idx;
    const char *cls = omf_lname(m, class_idx);
    const char *name = omf_lname(m, name_idx);
    if (!name) {
        objld_fail(err, "010", "OMF SEGDEF references an unknown LNAMES index");
        return false;
    }
    uint32_t align = omf_align(acbp);
    bool use32 = (acbp & 1u) != 0 || wide;
    if (use32) {
        m->saw_wide = true;
        m->bits = 32;
    } else if (m->bits == 0) {
        m->bits = 16;
    }

    TobjSection *s = objld_add_section(o);
    if (name[0]) {
        s->name = str_dup(name);
    } else {
        char tmp[32];
        snprintf(tmp, sizeof tmp, "SEG%u", (unsigned)m->n_segs + 1);
        s->name = str_dup(tmp);
    }
    s->addralign = align;
    s->size = len;
    s->flags = 0;
    s->raw_flags = acbp;
    if (cls && strcmp(cls, "CODE") == 0) {
        s->type = TOBJ_SEC_CODE;
        s->flags = TOBJ_SEC_CODE | TOBJ_SEC_RODATA;
    } else if (cls && (strcmp(cls, "BSS") == 0 || strcmp(cls, "STACK") == 0)) {
        s->type = TOBJ_SEC_BSS;
        s->flags = TOBJ_SEC_BSS;
    } else {
        s->type = TOBJ_SEC_DATA;
        s->flags = TOBJ_SEC_DATA;
    }

    int sec = (int)(o->n_secs - 1);
    m->seg_sec = (int *)tatum_xrealloc(m->seg_sec, (m->n_segs + 1) * sizeof *m->seg_sec);
    m->seg_sec[m->n_segs++] = sec;
    return true;
}

static bool omf_parse_grpdef(OmfMod *m, const uint8_t *p, size_t n, TobjError *err) {
    OmfCur c = {p, n, 0};
    unsigned name_idx = 0;
    if (!omf_index(&c, &name_idx, err)) {
        return false;
    }
    const char *name = omf_lname(m, name_idx);
    if (!name) {
        objld_fail(err, "010", "OMF GRPDEF references an unknown LNAMES index");
        return false;
    }
    omf_push(&m->grp, &m->n_grp, name, strlen(name));
    return true;
}

static bool omf_parse_extdef(OmfMod *m, const uint8_t *p, size_t n, Tobj *o, TobjError *err) {
    OmfCur c = {p, n, 0};
    while (c.pos < c.n) {
        const char *name = NULL;
        size_t len = 0;
        unsigned type = 0;
        if (!omf_name(&c, &name, &len, err) || !omf_index(&c, &type, err)) {
            return false;
        }
        (void)type;
        char *copy = omf_push(&m->ext, &m->n_ext, name, len);
        TobjSymbol *sym = objld_add_symbol(o);
        sym->name = str_dup(copy);
        sym->shndx = TOBJ_SHN_UNDEF;
        sym->bind = TOBJ_BIND_GLOBAL;
        sym->type = TOBJ_TYPE_NOTYPE;
        sym->vis = TOBJ_VIS_DEFAULT;
    }
    return true;
}

static bool omf_parse_comdef(OmfMod *m, const uint8_t *p, size_t n, Tobj *o, TobjError *err) {
    OmfCur c = {p, n, 0};
    while (c.pos < c.n) {
        const char *name = NULL;
        size_t len = 0;
        unsigned type = 0;
        unsigned dtype = 0;
        if (!omf_name(&c, &name, &len, err) || !omf_index(&c, &type, err) ||
            !omf_u8(&c, &dtype, err)) {
            return false;
        }
        (void)type;
        uint32_t len_bytes = 0, align = 0;
        ObjfmtStatus a = objfmt_omf_get_communal(c.p, c.n, &c.pos, &len_bytes);
        ObjfmtStatus b = objfmt_omf_get_communal(c.p, c.n, &c.pos, &align);
        if (a != OBJFMT_OK || b != OBJFMT_OK) {
            objld_fail(err, "010", "OMF COMDEF number is truncated");
            return false;
        }
        char *copy = omf_push(&m->com, &m->n_com, name, len);
        TobjSymbol *sym = objld_add_symbol(o);
        sym->name = str_dup(copy);
        sym->shndx = TOBJ_SHN_COMMON;
        sym->bind = TOBJ_BIND_GLOBAL;
        sym->type = TOBJ_TYPE_OBJECT;
        sym->vis = TOBJ_VIS_DEFAULT;
        sym->size = (uint64_t)len_bytes * (align ? align : 1u);
        sym->value = 0;
    }
    return true;
}

static bool omf_parse_pubdef(Tobj *o, OmfMod *m, const uint8_t *p, size_t n, bool wide,
                             TobjError *err) {
    OmfCur c = {p, n, 0};
    unsigned group = 0, seg_idx = 0;
    if (!omf_index(&c, &group, err) || !omf_index(&c, &seg_idx, err)) {
        return false;
    }
    (void)group;
    int sec = -1;
    if (seg_idx != 0) {
        if (seg_idx > m->n_segs) {
            objld_fail(err, "010", "OMF PUBDEF references an unknown segment");
            return false;
        }
        sec = m->seg_sec[seg_idx - 1];
    }
    while (c.pos < c.n) {
        const char *name = NULL;
        size_t len = 0;
        if (!omf_name(&c, &name, &len, err)) {
            return false;
        }
        uint32_t off = 0;
        if (wide) {
            if (!omf_u32(&c, &off, err)) {
                return false;
            }
        } else {
            unsigned v = 0;
            if (!omf_u16(&c, &v, err)) {
                return false;
            }
            off = v;
        }
        unsigned type = 0;
        if (!omf_index(&c, &type, err)) {
            return false;
        }
        (void)type;
        TobjSymbol *sym = objld_add_symbol(o);
        sym->name = str_dup_n(name, len);
        sym->value = off;
        sym->shndx = sec < 0 ? (uint16_t)TOBJ_SHN_ABS : (uint16_t)sec;
        sym->bind = TOBJ_BIND_GLOBAL;
        sym->type = TOBJ_TYPE_NOTYPE;
        sym->vis = TOBJ_VIS_DEFAULT;
    }
    return true;
}

static void omf_place(Tobj *o, int sec, uint32_t off, const uint8_t *data, size_t len) {
    if (sec < 0 || (size_t)sec >= o->n_secs) {
        return;
    }
    TobjSection *s = &o->secs[sec];
    if (s->type == TOBJ_SEC_BSS) {
        if (s->size < (uint64_t)off + len) {
            s->size = (uint64_t)off + len;
        }
        return;
    }
    size_t need = (size_t)off + len;
    if (need > s->data_len) {
        s->data = (uint8_t *)tatum_xrealloc(s->data, need);
        memset(s->data + s->data_len, 0, need - s->data_len);
        s->data_len = need;
    }
    if (s->size < need) {
        s->size = need;
    }
    if (len) {
        memcpy(s->data + off, data, len);
    }
}

static bool omf_parse_ledata(OmfMod *m, Tobj *o, const uint8_t *p, size_t n, bool wide,
                             TobjError *err) {
    OmfCur c = {p, n, 0};
    unsigned seg_idx = 0;
    if (!omf_index(&c, &seg_idx, err)) {
        return false;
    }
    uint32_t off = 0;
    if (wide) {
        if (!omf_u32(&c, &off, err)) {
            return false;
        }
    } else {
        unsigned v = 0;
        if (!omf_u16(&c, &v, err)) {
            return false;
        }
        off = v;
    }
    if (seg_idx == 0 || seg_idx > m->n_segs) {
        objld_fail(err, "010", "OMF LEDATA references an unknown segment");
        return false;
    }
    int sec = m->seg_sec[seg_idx - 1];
    size_t len = c.n - c.pos;
    omf_place(o, sec, off, c.p + c.pos, len);
    m->have_data = true;
    m->data_sec = sec;
    m->data_start = off;
    m->data_len = (uint32_t)len;
    return true;
}

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} OmfBuf;

static void omf_buf_push(OmfBuf *b, const uint8_t *p, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        while (cap < b->len + n) {
            cap *= 2;
        }
        b->data = (uint8_t *)tatum_xrealloc(b->data, cap);
        b->cap = cap;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

/* Iterated data block: repeat, blocks, then either a literal or nesting. */
static bool omf_lidata_block(OmfCur *c, OmfBuf *out, unsigned depth, bool wide, uint64_t limit,
                             TobjError *err) {
    if (depth > 16) {
        objld_fail(err, "010", "OMF LIDATA is nested too deeply");
        return false;
    }
    uint32_t repeat = 0;
    unsigned blocks = 0;
    if (wide) {
        if (!omf_u32(c, &repeat, err)) {
            return false;
        }
    } else {
        unsigned v = 0;
        if (!omf_u16(c, &v, err)) {
            return false;
        }
        repeat = v;
    }
    if (!omf_u16(c, &blocks, err)) {
        return false;
    }
    if (repeat == 0) {
        objld_fail(err, "010", "OMF LIDATA repeat count is zero");
        return false;
    }
    if (blocks == 0) {
        unsigned cnt = 0;
        if (!omf_u8(c, &cnt, err) || !omf_need(c, cnt, err)) {
            return false;
        }
        const uint8_t *pat = c->p + c->pos;
        c->pos += cnt;
        if ((uint64_t)repeat * cnt > limit - out->len) {
            objld_fail(err, "010", "OMF LIDATA overruns the segment");
            return false;
        }
        for (uint32_t r = 0; r < repeat; r++) {
            omf_buf_push(out, pat, cnt);
        }
        return true;
    }
    OmfBuf inner = {NULL, 0, 0};
    bool ok = true;
    for (unsigned b = 0; ok && b < blocks; b++) {
        ok = omf_lidata_block(c, &inner, depth + 1, wide, limit, err);
    }
    if (ok) {
        if ((uint64_t)repeat * inner.len > limit - out->len) {
            objld_fail(err, "010", "OMF LIDATA overruns the segment");
            ok = false;
        }
        for (uint32_t r = 0; ok && r < repeat; r++) {
            omf_buf_push(out, inner.data, inner.len);
        }
    }
    free(inner.data);
    return ok;
}

static bool omf_parse_lidata(OmfMod *m, Tobj *o, const uint8_t *p, size_t n, bool wide,
                             TobjError *err) {
    OmfCur c = {p, n, 0};
    unsigned seg_idx = 0;
    if (!omf_index(&c, &seg_idx, err)) {
        return false;
    }
    uint32_t off = 0;
    if (wide) {
        if (!omf_u32(&c, &off, err)) {
            return false;
        }
    } else {
        unsigned v = 0;
        if (!omf_u16(&c, &v, err)) {
            return false;
        }
        off = v;
    }
    if (seg_idx == 0 || seg_idx > m->n_segs) {
        objld_fail(err, "010", "OMF LIDATA references an unknown segment");
        return false;
    }
    int sec = m->seg_sec[seg_idx - 1];
    OmfBuf buf = {NULL, 0, 0};
    bool ok = true;
    while (ok && c.pos < c.n) {
        ok = omf_lidata_block(&c, &buf, 0, wide, 0xFFFFFFFFull, err);
    }
    if (ok) {
        omf_place(o, sec, off, buf.data, buf.len);
        m->have_data = true;
        m->data_sec = sec;
        m->data_start = off;
        m->data_len = (uint32_t)buf.len;
    }
    free(buf.data);
    return ok;
}

static uint32_t omf_sym_lookup(const Tobj *o, const char *name) {
    for (size_t i = 0; i < o->n_syms; i++) {
        if (o->syms[i].name && strcmp(o->syms[i].name, name) == 0) {
            return (uint32_t)i;
        }
    }
    return TOBJ_SYM_NONE;
}

/* FIXUPP reaches the model as one relocation per FIXUP subrecord. The field
 * layout is shared with `src/link/link_omf.c`: LOCAT carries M at bit 6, LOC
 * at bits 5..2 and the high offset bits at 1..0; FIXDAT carries the frame
 * thread at bit 7, the frame method at bits 6..4, the target thread at bit 3
 * and the target method at bits 2..0. Threads are refused instead of guessed.
 */
static bool omf_parse_fixupp(OmfMod *m, Tobj *o, const uint8_t *p, size_t n, bool wide,
                             TobjError *err) {
    OmfCur c = {p, n, 0};
    unsigned disp_width = wide ? 4u : 2u;
    while (c.pos < c.n) {
        if (!omf_need(&c, 3, err)) {
            return false;
        }
        uint8_t b0 = p[c.pos];
        if ((b0 & 0x80u) == 0) {
            objld_fail(err, "012", "OMF THREAD subrecords are not supported");
            return false;
        }
        unsigned mode = (b0 >> 6) & 1u;
        unsigned locat = (b0 >> 2) & 0xFu;
        unsigned hi = b0 & 3u;
        uint32_t data_off = (uint32_t)((hi << 8) | p[c.pos + 1]);
        uint8_t fixdat = p[c.pos + 2];
        c.pos += 3;
        if ((fixdat & 0x88u) != 0) {
            objld_fail(err, "012", "OMF FIXUP threads are not supported");
            return false;
        }
        unsigned frame_method = (fixdat >> 4) & 7u;
        unsigned target_method = ((fixdat & 0x04u) ? 4u : 0u) | (fixdat & 3u);
        if (frame_method == 0 || frame_method == 1) {
            unsigned dummy = 0;
            if (!omf_index(&c, &dummy, err)) {
                return false;
            }
        } else if (frame_method != 4 && frame_method != 5) {
            objld_fail(err, "012", "OMF FIXUP frame method is not supported");
            return false;
        }
        unsigned method = target_method & 3u;
        if (method == 3) {
            objld_fail(err, "012", "OMF absolute FIXUP targets are not supported");
            return false;
        }
        unsigned targ = 0;
        if (!omf_index(&c, &targ, err)) {
            return false;
        }
        uint32_t target_disp = 0;
        if ((target_method & 4u) == 0) {
            if (!omf_need(&c, disp_width, err)) {
                return false;
            }
            target_disp = wide ? objfmt_rd32(c.p + c.pos) : objfmt_rd16(c.p + c.pos);
            c.pos += disp_width;
        }
        if (!m->have_data) {
            objld_fail(err, "010", "OMF FIXUP appears before any data record");
            return false;
        }
        if (data_off > m->data_len) {
            objld_fail(err, "010", "OMF FIXUP offset is outside the data record");
            return false;
        }
        int sec = m->data_sec;
        if (sec < 0 || (size_t)sec >= o->n_secs) {
            objld_fail(err, "010", "OMF FIXUP has no target section");
            return false;
        }
        TobjReloc *rel = objld_add_reloc(&o->secs[sec]);
        rel->offset = (uint64_t)m->data_start + data_off;
        rel->type = locat;
        rel->has_addend = false;
        rel->addend = (int64_t)target_disp;
        rel->sym = TOBJ_SYM_NONE;
        if (method == 2) {
            if (targ == 0 || targ > m->n_ext + m->n_com) {
                objld_fail(err, "010", "OMF FIXUP references an unknown external index");
                return false;
            }
            const char *name = targ <= m->n_ext ? m->ext[targ - 1] : m->com[targ - m->n_ext - 1];
            rel->sym = omf_sym_lookup(o, name);
        } else if (method == 1) {
            rel->sym = TOBJ_SYM_NONE;
        } else if (targ == 0 || targ > m->n_segs) {
            objld_fail(err, "010", "OMF FIXUP references an unknown segment");
            return false;
        }
        (void)mode;
        (void)m;
    }
    return true;
}

bool objld_load_omf(const uint8_t *data, size_t len, Tobj *o, TobjError *err) {
    o->fmt = TOBJ_FMT_OMF;
    o->bits = 0;
    o->raw = data;
    o->raw_len = len;
    OmfMod m;
    memset(&m, 0, sizeof m);

    size_t pos = 0;
    bool ok = true;
    bool seen_modend = false;
    bool first = true;
    while (ok && !seen_modend && pos < len) {
        if (len - pos < 3) {
            objld_fail(err, "010", "OMF record header is truncated");
            ok = false;
            break;
        }
        uint8_t type = data[pos];
        unsigned rlen = objfmt_rd16(data + pos + 1);
        if (!(type & 0x80u) || rlen == 0 || (size_t)rlen > len - pos - 3) {
            objld_fail(err, "010", "OMF record is malformed");
            ok = false;
            break;
        }
        const uint8_t *p = data + pos + 3;
        size_t n = rlen - 1; /* payload without the checksum byte */
        objld_add_omf_record(o, type, (uint32_t)pos, (uint32_t)(3 + rlen));
        if (first) {
            first = false;
            if (type != OMF_THEADR) {
                objld_fail(err, "010", "OMF file does not start with THEADR");
                ok = false;
                break;
            }
        }
        bool wide = false;
        switch (type) {
        case OMF_THEADR: {
            if (n >= 1) {
                size_t l = p[0];
                if (l + 1 <= n) {
                    o->omf_module = str_dup_n((const char *)p + 1, l);
                }
            }
            break;
        }
        case OMF_LNAMES:
            ok = omf_parse_lnames(&m, p, n, err);
            break;
        case OMF_SEGDEF:
        case OMF_SEGDEF32:
            wide = type == OMF_SEGDEF32;
            ok = omf_parse_segdef(o, &m, p, n, wide, err);
            break;
        case OMF_GRPDEF:
            ok = omf_parse_grpdef(&m, p, n, err);
            break;
        case OMF_EXTDEF:
            ok = omf_parse_extdef(&m, p, n, o, err);
            break;
        case OMF_COMDEF:
            ok = omf_parse_comdef(&m, p, n, o, err);
            break;
        case OMF_PUBDEF:
        case OMF_PUBDEF32:
            wide = type == OMF_PUBDEF32;
            ok = omf_parse_pubdef(o, &m, p, n, wide, err);
            break;
        case OMF_LEDATA:
        case OMF_LEDATA32:
            wide = type == OMF_LEDATA32;
            ok = omf_parse_ledata(&m, o, p, n, wide, err);
            break;
        case OMF_LIDATA:
        case OMF_LIDATA32:
            wide = type == OMF_LIDATA32;
            ok = omf_parse_lidata(&m, o, p, n, wide, err);
            break;
        case OMF_FIXUPP:
        case OMF_FIXUPP32:
            wide = type == OMF_FIXUPP32;
            ok = omf_parse_fixupp(&m, o, p, n, wide, err);
            break;
        case OMF_MODEND:
        case OMF_MODEND32:
            seen_modend = true;
            break;
        case OMF_COMENT:
        case 0x89:
            break;
        default:
            objld_fail(err, "012", "OMF record type 0x%02x is not supported", (unsigned)type);
            ok = false;
            break;
        }
        pos += 3 + rlen;
    }
    if (ok && !seen_modend) {
        objld_fail(err, "010", "OMF file has no MODEND");
        ok = false;
    }
    if (ok) {
        if (m.bits == 0) {
            m.bits = m.saw_wide ? 32 : 16;
        }
        o->bits = (int)m.bits;
        o->cpu = m.bits == 32 ? TOBJ_CPU_I386 : TOBJ_CPU_I8086;
    }
    omf_mod_free(&m);
    return ok;
}
