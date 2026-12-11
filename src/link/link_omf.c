#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_omf.c: 16 位 DOS OMF 目标文件读取与合并（ADR-0223 / TC-312）。
 *
 * 子集：THEADR / LNAMES / SEGDEF / GRPDEF / EXTDEF / PUBDEF / LEDATA /
 * FIXUPP / MODEND；COMENT 忽略。FIXUPP 支持 16 位偏移（M=1）、近
 * call/jmp 的 PC 相对（M=0）与段基址修正（LOC=2，D7/D8）；frame 支持
 * 目标、组与节（D9）。 */

enum {
    OMF_THEADR = 0x80,
    OMF_MODEND = 0x8A,
    OMF_MODEND32 = 0x8B,
    OMF_EXTDEF = 0x8C,
    OMF_PUBDEF = 0x90,
    OMF_PUBDEF32 = 0x91,
    OMF_LNAMES = 0x96,
    OMF_SEGDEF = 0x98,
    OMF_SEGDEF32 = 0x99,
    OMF_GRPDEF = 0x9A,
    OMF_GRPDEF32 = 0x9B,
    OMF_FIXUPP = 0x9C,
    OMF_FIXUPP32 = 0x9D,
    OMF_LEDATA = 0xA0,
    OMF_LEDATA32 = 0xA1,
    OMF_LIDATA = 0xA2,
    OMF_LIDATA32 = 0xA3,
    OMF_COMDEF = 0xB0
};

typedef struct {
    uint32_t len;
    uint16_t name_idx;
    uint16_t class_idx;
    uint8_t  acbp;
    int      out_sec;
    uint32_t base;
    bool     bss;
} OmfSeg;

typedef struct {
    char   **lnames;
    size_t   n_lnames;
    char   **ext;
    size_t   n_ext;
    /* COMDEF 名字（ADR-0223 D11）：外部索引空间接在 EXTDEF 之后。 */
    char   **com;
    size_t   n_com;
    OmfSeg  *segs;
    size_t   n_segs;
    /* 模块内 GRPDEF 序号（1 基）→ LinkImage.groups 下标。 */
    int     *grp_img;
    size_t   n_groups;
    /* 模块位宽：16 或 32（ADR-0225 D2）。 */
    unsigned bits;
} OmfMod;

static bool omf_ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static bool omf_bad(const char *file, const char *what) {
    diag_error_c("LK024", file, 0, "%s", what);
    return false;
}

static bool omf_unsupported(const char *file, const char *what) {
    diag_error_c("LK025", file, 0, "%s", what);
    return false;
}

static bool omf_need(size_t pos, size_t n, size_t need, const char *file,
                     const char *what) {
    if (need > n - pos) {
        return omf_bad(file, what);
    }
    return true;
}

/* 变长索引：高位置 1 表示两字节。 */
static bool omf_get_index(const uint8_t *p, size_t n, size_t *pos, unsigned *v,
                          const char *file) {
    if (!omf_need(*pos, n, 1, file, "truncated OMF index")) {
        return false;
    }
    uint8_t b = p[(*pos)++];
    if (b & 0x80) {
        if (!omf_need(*pos, n, 1, file, "truncated OMF index")) {
            return false;
        }
        *v = ((unsigned)(b & 0x7F) << 8) | p[(*pos)++];
    } else {
        *v = b;
    }
    return true;
}

static bool omf_get_name(const uint8_t *p, size_t n, size_t *pos, char **out,
                         const char *file) {
    if (!omf_need(*pos, n, 1, file, "truncated OMF name")) {
        return false;
    }
    size_t l = p[(*pos)++];
    if (!omf_need(*pos, n, l, file, "truncated OMF name")) {
        return false;
    }
    *out = str_dup_n((const char *)p + *pos, l);
    *pos += l;
    return true;
}

static const char *omf_lname(const OmfMod *m, unsigned idx) {
    if (idx == 0) {
        return "";
    }
    if (idx > m->n_lnames) {
        return NULL;
    }
    return m->lnames[idx - 1];
}

/* 外部索引空间（ADR-0223 D11）：1..n_ext 是 EXTDEF，其后是 COMDEF。 */
static const char *omf_ext_name(const OmfMod *m, unsigned idx) {
    if (idx == 0) {
        return NULL;
    }
    if (idx <= m->n_ext) {
        return m->ext[idx - 1];
    }
    unsigned c = idx - (unsigned)m->n_ext;
    if (c <= m->n_com) {
        return m->com[c - 1];
    }
    return NULL;
}

/* COMDEF 的 communal length / segment alignment：< 0x80 一字节，
 * 0x81/0x84/0x88 后跟 2/3/4 字节小端（ADR-0223 D11）。 */
static bool omf_get_communal(const uint8_t *p, size_t n, size_t *pos,
                             uint32_t *v, const char *file) {
    if (!omf_need(*pos, n, 1, file, "truncated COMDEF number")) {
        return false;
    }
    uint8_t b = p[(*pos)++];
    if (b == 0x81) {
        if (!omf_need(*pos, n, 2, file, "truncated COMDEF number")) {
            return false;
        }
        *v = link_rd16(p + *pos);
        *pos += 2;
    } else if (b == 0x84) {
        if (!omf_need(*pos, n, 3, file, "truncated COMDEF number")) {
            return false;
        }
        *v = (uint32_t)p[*pos] | ((uint32_t)p[*pos + 1] << 8) |
             ((uint32_t)p[*pos + 2] << 16);
        *pos += 3;
    } else if (b == 0x88) {
        if (!omf_need(*pos, n, 4, file, "truncated COMDEF number")) {
            return false;
        }
        *v = (uint32_t)p[*pos] | ((uint32_t)p[*pos + 1] << 8) |
             ((uint32_t)p[*pos + 2] << 16) | ((uint32_t)p[*pos + 3] << 24);
        *pos += 4;
    } else if (b >= 0x80) {
        return omf_bad(file, "invalid COMDEF number encoding");
    } else {
        *v = b;
    }
    return true;
}

static uint32_t omf_align(uint8_t acbp) {
    switch ((acbp >> 5) & 7) {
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
        return 1;
    }
}

/* 在输出节的指定偏移写入数据（允许留下零填充）。 */
static bool omf_put(LinkImage *img, int sec, uint32_t off, const uint8_t *data,
                    size_t len) {
    if (sec < 0 || (size_t)sec >= img->n_secs) {
        return false;
    }
    LinkOutSection *s = &img->secs[sec];
    size_t need = (size_t)off + len;
    if (need < off) {
        return false;
    }
    if (s->bss) {
        if (s->size < need) {
            s->size = need;
        }
        return true;
    }
    if (need > s->size) {
        s->data = (uint8_t *)tatum_xrealloc(s->data, need);
        memset(s->data + s->size, 0, need - s->size);
        s->size = need;
    }
    if (len && data) {
        memcpy(s->data + off, data, len);
    }
    return true;
}

static bool omf_parse_lnames(const char *file, OmfMod *m, const uint8_t *p,
                             size_t n) {
    size_t pos = 0;
    while (pos < n) {
        char *name = NULL;
        if (!omf_get_name(p, n, &pos, &name, file)) {
            return false;
        }
        m->lnames = (char **)tatum_xrealloc(
            m->lnames, (m->n_lnames + 1) * sizeof *m->lnames);
        m->lnames[m->n_lnames++] = name;
    }
    return true;
}

/* 32 位模块按类名映射到 PE 固定节（ADR-0225 D4）；16 位路径保留段名。 */
static const char *omf32_section_name(const char *name, const char *cls,
                                      char *tmp, size_t cap) {
    if (omf_ci_eq(cls, "CODE")) {
        return ".text";
    }
    if (omf_ci_eq(cls, "CONST")) {
        return ".rdata";
    }
    if (omf_ci_eq(cls, "BSS") || omf_ci_eq(cls, "STACK")) {
        return ".bss";
    }
    if (omf_ci_eq(cls, "DATA")) {
        return ".data";
    }
    const char *n = name[0] == '.' ? name + 1 : name;
    if (omf_ci_eq(n, "text")) {
        return ".text";
    }
    if (omf_ci_eq(n, "rdata") || omf_ci_eq(n, "rodata") ||
        omf_ci_eq(n, "const")) {
        return ".rdata";
    }
    if (omf_ci_eq(n, "bss")) {
        return ".bss";
    }
    snprintf(tmp, cap, ".data");
    return tmp;
}

static bool omf_parse_segdef(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n, bool wide_rec) {
    size_t hdr = wide_rec ? 5 : 3;
    if (n < hdr) {
        return omf_bad(file, "truncated SEGDEF");
    }
    uint8_t acbp = p[0];
    if (m->bits == 16) {
        if (acbp & 1) {
            return omf_unsupported(
                file, "32-bit OMF segment (use32) is not supported");
        }
        if (acbp & 2) {
            return omf_unsupported(
                file, "32-bit OMF segment length is not supported");
        }
    } else {
        if (!(acbp & 1)) {
            return omf_unsupported(
                file, "16-bit OMF segment in a 32-bit module is not supported");
        }
        if (acbp & 2) {
            return omf_unsupported(file, "big OMF segments are not supported");
        }
    }
    uint32_t len = wide_rec ? link_rd32(p + 1) : link_rd16(p + 1);
    size_t pos = hdr;
    unsigned name_idx = 0, class_idx = 0, overlay_idx = 0;
    if (!omf_get_index(p, n, &pos, &name_idx, file) ||
        !omf_get_index(p, n, &pos, &class_idx, file) ||
        !omf_get_index(p, n, &pos, &overlay_idx, file)) {
        return false;
    }
    (void)overlay_idx;
    const char *name = omf_lname(m, name_idx);
    const char *cls = omf_lname(m, class_idx);
    if (!name || !cls) {
        return omf_bad(file, "SEGDEF references an unknown LNAMES index");
    }
    char tmp[32];
    if (!name[0]) {
        snprintf(tmp, sizeof tmp, ".seg%u", (unsigned)m->n_segs + 1);
        name = tmp;
    }
    bool bss = omf_ci_eq(cls, "BSS") || omf_ci_eq(cls, "STACK");
    char mapped[32];
    const char *out_name = name;
    if (m->bits == 32) {
        out_name = omf32_section_name(name, cls, mapped, sizeof mapped);
        bss = strcmp(out_name, ".bss") == 0;
    }
    uint32_t align = omf_align(acbp);
    int sec = link_section_find_or_add(img, out_name, 0, align, bss);
    LinkOutSection *s = &img->secs[sec];
    uint64_t base = link_align_up((uint32_t)s->size, align);
    uint64_t end = base + len;
    uint64_t limit = m->bits == 32 ? 0xFFFFFFFFull : 0xFFFFull;
    if (end > limit) {
        diag_error_c("LK027", file, 0, "OMF segment is too large");
        return false;
    }
    /* 段长是模块内该段的完整占用；未由 LEDATA 覆盖的部分保持零。 */
    if (s->size < (size_t)end) {
        if (bss) {
            s->size = (size_t)end;
        } else if (!omf_put(img, sec, (uint32_t)base, NULL, len)) {
            return omf_bad(file, "cannot extend OMF segment");
        }
    }
    m->segs = (OmfSeg *)tatum_xrealloc(
        m->segs, (m->n_segs + 1) * sizeof *m->segs);
    OmfSeg *seg = &m->segs[m->n_segs++];
    memset(seg, 0, sizeof *seg);
    seg->len = len;
    seg->name_idx = (uint16_t)name_idx;
    seg->class_idx = (uint16_t)class_idx;
    seg->acbp = acbp;
    seg->out_sec = sec;
    seg->base = (uint32_t)base;
    seg->bss = bss;
    return true;
}

/* 登记一条 OMF 重定位并写入 frame 信息（ADR-0223 D9）。 */
static bool omf_reloc_add(LinkImage *img, int sec, LinkRelocKind kind,
                          uint32_t off, int64_t addend, const char *sym,
                          int target_sec, LinkFrameKind fk, int frame_sec,
                          int frame_grp, const char *file) {
    if (!link_reloc_add(img, sec, kind, off, addend, sym, target_sec)) {
        return omf_bad(file, "cannot add OMF relocation");
    }
    if (sym) {
        int si = link_sym_find(img, sym);
        if (si >= 0) {
            img->syms[si].used = true;
        }
    }
    LinkOutSection *os = &img->secs[sec];
    LinkReloc *r = &os->relocs[os->n_relocs - 1];
    r->frame_kind = fk;
    r->frame_sec = frame_sec;
    r->frame_grp = frame_grp;
    return true;
}

static bool omf_parse_grpdef(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n) {
    size_t pos = 0;
    unsigned name_idx = 0;
    if (!omf_get_index(p, n, &pos, &name_idx, file)) {
        return false;
    }
    const char *name = omf_lname(m, name_idx);
    if (!name) {
        return omf_bad(file, "GRPDEF references an unknown LNAMES index");
    }
    int grp = link_group_find_or_add(img, name);
    while (pos < n) {
        if (p[pos] != 0xFF) {
            return omf_unsupported(file,
                                   "unsupported GRPDEF component type");
        }
        pos++;
        unsigned seg_idx = 0;
        if (!omf_get_index(p, n, &pos, &seg_idx, file)) {
            return false;
        }
        if (seg_idx == 0 || seg_idx > m->n_segs) {
            return omf_bad(file, "GRPDEF references an unknown segment");
        }
        int out = m->segs[seg_idx - 1].out_sec;
        int owner = link_group_of_sec(img, out);
        if (owner >= 0 && owner != grp) {
            return omf_bad(file, "segment belongs to more than one group");
        }
        if (!link_group_add_sec(img, grp, out)) {
            return omf_bad(file, "cannot add GRPDEF member");
        }
    }
    m->grp_img = (int *)tatum_xrealloc(
        m->grp_img, (m->n_groups + 1) * sizeof *m->grp_img);
    m->grp_img[m->n_groups++] = grp;
    return true;
}

static bool omf_parse_extdef(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n) {
    size_t pos = 0;
    while (pos < n) {
        char *name = NULL;
        unsigned type = 0;
        if (!omf_get_name(p, n, &pos, &name, file)) {
            return false;
        }
        if (!omf_get_index(p, n, &pos, &type, file)) {
            free(name);
            return false;
        }
        (void)type;
        if (link_sym_add(img, name, -1, 0, 1, false) < 0) {
            free(name);
            return false;
        }
        m->ext = (char **)tatum_xrealloc(
            m->ext, (m->n_ext + 1) * sizeof *m->ext);
        m->ext[m->n_ext++] = name;
    }
    return true;
}

static bool omf_parse_comdef(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n) {
    size_t pos = 0;
    while (pos < n) {
        char *name = NULL;
        unsigned type = 0;
        if (!omf_get_name(p, n, &pos, &name, file)) {
            return false;
        }
        if (!omf_get_index(p, n, &pos, &type, file)) {
            free(name);
            return false;
        }
        (void)type;
        if (pos >= n) {
            free(name);
            return omf_bad(file, "truncated COMDEF data type");
        }
        uint8_t dtype = p[pos++];
        /* 0x61 = near communal；0x62（NASM `:0`）属 far/无对齐，不支持。 */
        if (dtype != 0x61) {
            free(name);
            return omf_unsupported(
                file, "only near COMDEF symbols (data type 0x61) are supported");
        }
        uint32_t len = 0, align = 0;
        if (!omf_get_communal(p, n, &pos, &len, file) ||
            !omf_get_communal(p, n, &pos, &align, file)) {
            free(name);
            return false;
        }
        if (align == 0 || align > 0xFFFF || (align & (align - 1)) != 0) {
            free(name);
            return omf_bad(file, "invalid COMDEF alignment");
        }
        uint64_t size = (uint64_t)len * align;
        uint64_t limit = m->bits == 32 ? 0xFFFFFFFFull : 0xFFFFull;
        if (size > limit || size > 0xFFFFFFFFull) {
            diag_error_c("LK027", file, 0,
                         m->bits == 32
                             ? "OMF common '%s' exceeds 4 GiB"
                             : "OMF common '%s' exceeds 64 KiB",
                         name);
            free(name);
            return false;
        }
        if (link_sym_add_common(img, name, (uint32_t)size, align) < 0) {
            free(name);
            return false;
        }
        m->com = (char **)tatum_xrealloc(m->com,
                                       (m->n_com + 1) * sizeof *m->com);
        m->com[m->n_com++] = name;
    }
    return true;
}

static bool omf_parse_pubdef(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n, bool wide_rec) {
    size_t pos = 0;
    unsigned group = 0, seg_idx = 0;
    unsigned off_width = wide_rec ? 4u : 2u;
    if (!omf_get_index(p, n, &pos, &group, file) ||
        !omf_get_index(p, n, &pos, &seg_idx, file)) {
        return false;
    }
    if (group > m->n_groups) {
        return omf_bad(file, "PUBDEF references an unknown group");
    }
    if (seg_idx == 0) {
        return omf_unsupported(file, "absolute PUBDEF frames are not supported");
    }
    if (seg_idx > m->n_segs) {
        return omf_bad(file, "PUBDEF references an unknown segment");
    }
    const OmfSeg *seg = &m->segs[seg_idx - 1];
    while (pos < n) {
        char *name = NULL;
        unsigned type = 0;
        if (!omf_get_name(p, n, &pos, &name, file)) {
            return false;
        }
        if (!omf_need(pos, n, off_width, file, "truncated PUBDEF offset")) {
            free(name);
            return false;
        }
        uint32_t off = wide_rec ? link_rd32(p + pos) : link_rd16(p + pos);
        pos += off_width;
        if (!omf_get_index(p, n, &pos, &type, file)) {
            free(name);
            return false;
        }
        (void)type;
        uint64_t abs = (uint64_t)seg->base + off;
        if (m->bits == 32 && abs > 0xFFFFFFFFull) {
            free(name);
            return omf_bad(file, "PUBDEF offset exceeds 32 bits");
        }
        if (link_sym_add(img, name, seg->out_sec, abs, 1, true) < 0) {
            free(name);
            return false;
        }
        free(name);
    }
    return true;
}

typedef struct {
    bool     valid;
    int      out_sec;
    uint32_t start;   /* 已合并到输出节的偏移 */
    uint32_t len;
} OmfLastData;

static bool omf_parse_ledata(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n, OmfLastData *last,
                             bool wide_rec) {
    size_t pos = 0;
    unsigned seg_idx = 0;
    unsigned off_width = wide_rec ? 4u : 2u;
    if (!omf_get_index(p, n, &pos, &seg_idx, file)) {
        return false;
    }
    if (!omf_need(pos, n, off_width, file, "truncated LEDATA offset")) {
        return false;
    }
    uint32_t off = wide_rec ? link_rd32(p + pos) : link_rd16(p + pos);
    pos += off_width;
    if (seg_idx == 0 || seg_idx > m->n_segs) {
        return omf_bad(file, "LEDATA references an unknown segment");
    }
    const OmfSeg *seg = &m->segs[seg_idx - 1];
    size_t len = n - pos;
    if (seg->bss) {
        return omf_bad(file, "LEDATA targets a BSS segment");
    }
    if (m->bits == 32) {
        if ((uint64_t)off + len > seg->len) {
            return omf_bad(file, "LEDATA exceeds the declared segment length");
        }
    } else if ((uint64_t)seg->base + off + len > 0x10000u) {
        return omf_bad(file, "LEDATA exceeds the 16-bit segment");
    }
    uint64_t start = (uint64_t)seg->base + off;
    if (start > 0xFFFFFFFFull) {
        return omf_bad(file, "LEDATA offset exceeds 32 bits");
    }
    if (!omf_put(img, seg->out_sec, (uint32_t)start, p + pos, len)) {
        return omf_bad(file, "cannot place LEDATA");
    }
    last->valid = true;
    last->out_sec = seg->out_sec;
    last->start = (uint32_t)start;
    last->len = (uint32_t)len;
    return true;
}

/* LIDATA 展开的临时字节缓冲（ADR-0223 D13）。 */
typedef struct {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} OmfData;

static void omf_data_append(OmfData *d, const uint8_t *p, size_t n) {
    if (n == 0) {
        return;
    }
    if (d->len + n > d->cap) {
        size_t cap = d->cap ? d->cap : 64;
        while (cap < d->len + n) {
            cap *= 2;
        }
        d->data = (uint8_t *)tatum_xrealloc(d->data, cap);
        d->cap = cap;
    }
    memcpy(d->data + d->len, p, n);
    d->len += n;
}

/* 读取一个 iterated data block 并展开到 dst：
 *   Repeat Count(2/4) + Block Count(2)
 *   Block Count == 0：count(1) + count 字节，按 Repeat Count 重复；
 *   否则：Block Count 个嵌套块，整体再按 Repeat Count 重复。
 * limit 是该次展开允许的最大字节数（32 位为段声明长度）。 */
static bool omf_lidata_block(const char *file, const uint8_t *p, size_t n,
                             size_t *pos, OmfData *dst, unsigned depth,
                             bool wide_rec, uint64_t limit) {
    if (depth > 32) {
        return omf_bad(file, "LIDATA blocks are nested too deeply");
    }
    size_t hdr = wide_rec ? 6 : 4;
    if (!omf_need(*pos, n, hdr, file, "truncated LIDATA block")) {
        return false;
    }
    uint32_t repeat = wide_rec ? link_rd32(p + *pos) : link_rd16(p + *pos);
    unsigned blocks = link_rd16(p + *pos + (wide_rec ? 4 : 2));
    *pos += hdr;
    if (repeat == 0) {
        return omf_bad(file, "LIDATA repeat count is zero");
    }
    if (blocks == 0) {
        if (!omf_need(*pos, n, 1, file, "truncated LIDATA block")) {
            return false;
        }
        unsigned cnt = p[(*pos)++];
        if (cnt == 0) {
            return omf_bad(file, "LIDATA block size is zero");
        }
        if (!omf_need(*pos, n, cnt, file, "truncated LIDATA data")) {
            return false;
        }
        const uint8_t *pat = p + *pos;
        *pos += cnt;
        if ((uint64_t)repeat * cnt > limit - dst->len) {
            return omf_bad(file, "LIDATA expansion exceeds the segment");
        }
        for (uint32_t r = 0; r < repeat; r++) {
            omf_data_append(dst, pat, cnt);
        }
        return true;
    }

    OmfData content;
    memset(&content, 0, sizeof content);
    bool ok = true;
    for (unsigned b = 0; ok && b < blocks; b++) {
        ok = omf_lidata_block(file, p, n, pos, &content, depth + 1, wide_rec,
                              limit);
    }
    if (ok) {
        if ((uint64_t)repeat * content.len > limit - dst->len) {
            ok = omf_bad(file, "LIDATA expansion exceeds the segment");
        }
        for (uint32_t r = 0; ok && r < repeat; r++) {
            omf_data_append(dst, content.data, content.len);
        }
    }
    free(content.data);
    return ok;
}

static bool omf_parse_lidata(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n, OmfLastData *last,
                             bool wide_rec) {
    size_t pos = 0;
    unsigned seg_idx = 0;
    unsigned off_width = wide_rec ? 4u : 2u;
    if (!omf_get_index(p, n, &pos, &seg_idx, file)) {
        return false;
    }
    if (!omf_need(pos, n, off_width, file, "truncated LIDATA offset")) {
        return false;
    }
    uint32_t off = wide_rec ? link_rd32(p + pos) : link_rd16(p + pos);
    pos += off_width;
    if (seg_idx == 0 || seg_idx > m->n_segs) {
        return omf_bad(file, "LIDATA references an unknown segment");
    }
    const OmfSeg *seg = &m->segs[seg_idx - 1];
    if (seg->bss) {
        return omf_bad(file, "LIDATA targets a BSS segment");
    }
    if (pos >= n) {
        return omf_bad(file, "LIDATA has no data block");
    }
    uint64_t start = (uint64_t)seg->base + off;
    uint64_t limit;
    if (m->bits == 32) {
        if ((uint64_t)off > seg->len) {
            return omf_bad(file, "LIDATA offset exceeds the declared segment");
        }
        limit = (uint64_t)seg->len - off;
    } else {
        if (start > 0xFFFFu) {
            return omf_bad(file, "LIDATA offset exceeds 16 bits");
        }
        limit = 0xFFFFu - start;
    }

    OmfData data;
    memset(&data, 0, sizeof data);
    bool ok = true;
    while (ok && pos < n) {
        ok = omf_lidata_block(file, p, n, &pos, &data, 0, wide_rec, limit);
    }
    if (ok) {
        if (data.len > limit || start + data.len > 0xFFFFFFFFull) {
            ok = omf_bad(file, "LIDATA exceeds the segment");
        } else if (!omf_put(img, seg->out_sec, (uint32_t)start, data.data,
                            data.len)) {
            ok = omf_bad(file, "cannot place LIDATA");
        }
    }
    if (ok) {
        last->valid = true;
        last->out_sec = seg->out_sec;
        last->start = (uint32_t)start;
        last->len = (uint32_t)data.len;
    }
    free(data.data);
    return ok;
}

static bool omf_parse_fixupp(const char *file, LinkImage *img, OmfMod *m,
                             const uint8_t *p, size_t n, OmfLastData *last,
                             bool wide_rec) {
    if (!last->valid) {
        return omf_bad(file, "FIXUPP without a preceding LEDATA");
    }
    unsigned disp_width = wide_rec ? 4u : 2u;
    size_t pos = 0;
    while (pos < n) {
        uint8_t b0 = p[pos];
        if (!(b0 & 0x80)) {
            return omf_unsupported(file, "OMF THREAD subrecords are not supported");
        }
        if (!omf_need(pos, n, 3, file, "truncated FIXUP subrecord")) {
            return false;
        }
        unsigned mode = (b0 >> 6) & 1;
        unsigned locat = (b0 >> 2) & 0xF;
        unsigned disp_hi = b0 & 3;
        unsigned data_off = (disp_hi << 8) | p[pos + 1];
        uint8_t fixdat = p[pos + 2];
        pos += 3;

        unsigned frame_method = (fixdat >> 4) & 7;
        bool frame_thread = (fixdat & 0x80) != 0;
        bool target_thread = (fixdat & 0x08) != 0;
        unsigned target_method = ((fixdat & 0x04) ? 4u : 0u) | (fixdat & 3u);
        if (frame_thread || target_thread) {
            return omf_unsupported(file, "OMF FIXUP threads are not supported");
        }

        if (m->bits == 32) {
            if (locat != 9 && locat != 11 && locat != 2 && locat != 13) {
                return omf_unsupported(
                    file, "only 32-bit offset (LOC=9), 48-bit pointer "
                          "(LOC=11), selector (LOC=2) and 32-bit base "
                          "(LOC=13) fixups are supported in 32-bit OMF "
                          "modules");
            }
        } else if (locat != 1 && locat != 2 && locat != 3) {
            return omf_unsupported(file,
                                   "only 16-bit offset, segment-base and "
                                   "far-pointer (LOC=1/2/3) fixups are "
                                   "supported");
        }

        /* Frame datum（ADR-0223 D9）：1=组、0=节、5/4=目标。 */
        LinkFrameKind fk = LINK_FRAME_TARGET;
        int frame_sec = -1, frame_grp = -1;
        if (frame_method == 1) {
            unsigned gi = 0;
            if (!omf_get_index(p, n, &pos, &gi, file)) {
                return false;
            }
            if (gi == 0 || gi > m->n_groups) {
                return omf_bad(file,
                               "FIXUP references an unknown GRPDEF index");
            }
            fk = LINK_FRAME_GROUP;
            frame_grp = m->grp_img[gi - 1];
        } else if (frame_method == 0) {
            unsigned seg = 0;
            if (!omf_get_index(p, n, &pos, &seg, file)) {
                return false;
            }
            if (seg == 0 || seg > m->n_segs) {
                return omf_bad(file,
                               "FIXUP frame references an unknown segment");
            }
            fk = LINK_FRAME_SECTION;
            frame_sec = m->segs[seg - 1].out_sec;
        } else if (frame_method == 5 || frame_method == 4) {
            fk = LINK_FRAME_TARGET;
        } else if (frame_method == 2) {
            diag_error_c("LK026", file, 0,
                         "external FIXUP frames are not supported");
            return false;
        } else if (frame_method == 3) {
            diag_error_c("LK026", file, 0,
                         "absolute FIXUP frames are not supported");
            return false;
        } else {
            return omf_bad(file, "invalid FIXUP frame method");
        }
        /* Target datum。 */
        unsigned targ = 0;
        uint32_t target_disp = 0;
        bool external = false;
        bool has_disp = (target_method & 4u) == 0;
        unsigned method = target_method & 3u;
        if (method == 3) {
            return omf_unsupported(file, "absolute FIXUP targets are not supported");
        }
        if (method != 0 && method != 1 && method != 2) {
            return omf_bad(file, "invalid FIXUP target method");
        }
        if (!omf_get_index(p, n, &pos, &targ, file)) {
            return false;
        }
        if (has_disp) {
            if (!omf_need(pos, n, disp_width, file,
                          "truncated target displacement")) {
                return false;
            }
            target_disp = wide_rec ? link_rd32(p + pos) : link_rd16(p + pos);
            pos += disp_width;
        }
        external = method == 2;
        /* 32 位模块的 M=1 修正只接受目标 frame；例外是选择子半条
         * （LOC=2，平坦 PE 写 0）与外部目标（NASM 远调用的偏移半用
         * 显式段 frame，frame 不参与 VA 计算，ADR-0229 D4）。 */
        if (m->bits == 32 && mode && fk != LINK_FRAME_TARGET && locat != 2 &&
            !external) {
            diag_error_c("LK026", file, 0,
                         "explicit FIXUP frames are not supported for "
                         "segment-relative 32-bit OMF fixups");
            return false;
        }
        int targ_grp = -1;
        if (method == 1) {
            if (targ == 0 || targ > m->n_groups) {
                return omf_bad(file,
                               "FIXUP references an unknown GRPDEF index");
            }
            targ_grp = m->grp_img[targ - 1];
            if (locat != 2) {
                diag_error_c("LK026", file, 0,
                             "GRPDEF targets are only supported for "
                             "segment-base fixups");
                return false;
            }
            if (fk == LINK_FRAME_TARGET) {
                fk = LINK_FRAME_GROUP;
                frame_grp = targ_grp;
            }
        }

        unsigned field_width = locat == 11 ? 6u
                               : locat == 3 ? 4u
                               : locat == 2 ? 2u
                               : (m->bits == 32 ? 4u : 2u);
        if (data_off + field_width > last->len) {
            return omf_bad(file, "FIXUP location is outside the data record");
        }
        uint32_t loc_off = last->start + data_off;
        LinkOutSection *ls = &img->secs[last->out_sec];
        if ((size_t)loc_off + field_width > ls->size) {
            return omf_bad(file, "FIXUP location is outside the segment");
        }

        if (locat == 2) {
            /* 段基址/选择子修正（ADR-0223 D7/D8、ADR-0229 D4）：16 位
             * 写段落号；32 位是平坦 PE，选择子写 0，只保留目标校验。 */
            if (!mode) {
                diag_error_c("LK026", file, 0,
                             "segment-base fixup must be segment-relative");
                return false;
            }
            if (has_disp) {
                diag_error_c("LK026", file, 0,
                             "segment-base fixups with a target displacement "
                             "are not supported");
                return false;
            }
            LinkRelocKind seg_kind =
                m->bits == 32 ? LINK_R_SEG32 : LINK_R_SEG16;
            if (targ_grp >= 0) {
                if (!omf_reloc_add(img, last->out_sec, seg_kind, loc_off,
                                   0, NULL, -1, fk, frame_sec, frame_grp,
                                   file)) {
                    return false;
                }
            } else if (external) {
                const char *name = omf_ext_name(m, targ);
                if (!name) {
                    return omf_bad(
                        file, "FIXUP references an unknown external index");
                }
                if (!omf_reloc_add(img, last->out_sec, seg_kind, loc_off,
                                   0, name, -1, fk, frame_sec, frame_grp,
                                   file)) {
                    return false;
                }
            } else {
                if (targ == 0 || targ > m->n_segs) {
                    return omf_bad(file,
                                   "FIXUP references an unknown segment");
                }
                if (!omf_reloc_add(img, last->out_sec, seg_kind, loc_off,
                                   0, NULL, m->segs[targ - 1].out_sec, fk,
                                   frame_sec, frame_grp, file)) {
                    return false;
                }
            }
            continue;
        }

        if (locat == 13) {
            /* 32 位段基址（ADR-0230）：LE 平坦 PE 没有基址语义，字段
             * 写 0，只保留目标校验。M 必须为 1、P 必须为 1（无目标
             * 位移）；组目标已在通用检查处报 LK026。 */
            if (!mode) {
                diag_error_c("LK026", file, 0,
                             "32-bit segment-base fixup must be "
                             "segment-relative");
                return false;
            }
            if (has_disp) {
                diag_error_c("LK026", file, 0,
                             "32-bit segment-base fixups with a target "
                             "displacement are not supported");
                return false;
            }
            if (external) {
                const char *name = omf_ext_name(m, targ);
                if (!name) {
                    return omf_bad(
                        file, "FIXUP references an unknown external index");
                }
                if (!omf_reloc_add(img, last->out_sec, LINK_R_BASE32,
                                   loc_off, 0, name, -1, fk, frame_sec,
                                   frame_grp, file)) {
                    return false;
                }
                continue;
            }
            if (targ == 0 || targ > m->n_segs) {
                return omf_bad(file, "FIXUP references an unknown segment");
            }
            if (!omf_reloc_add(img, last->out_sec, LINK_R_BASE32, loc_off, 0,
                               NULL, m->segs[targ - 1].out_sec, fk,
                               frame_sec, frame_grp, file)) {
                return false;
            }
            continue;
        }

        bool far = locat == 11 || locat == 3;
        if (far && !mode) {
            diag_error_c("LK026", file, 0,
                         "far pointer fixups must be segment-relative");
            return false;
        }
        unsigned off_w = locat == 11 ? 4u : locat == 3 ? 2u
                        : (m->bits == 32 ? 4u : 2u);
        uint32_t field = off_w == 4 ? link_rd32(ls->data + loc_off)
                                    : link_rd16(ls->data + loc_off);
        int64_t addend = (int64_t)field + target_disp;
        LinkRelocKind abs_kind =
            m->bits == 32 ? LINK_R_ADDR32 : LINK_R_ABS16;
        LinkRelocKind pc_kind = m->bits == 32 ? LINK_R_REL32 : LINK_R_PC16;
        LinkRelocKind kind = far ? (locat == 11 ? LINK_R_FAR32
                                               : LINK_R_FAR16)
                                 : (mode ? abs_kind : pc_kind);

        if (external) {
            const char *name = omf_ext_name(m, targ);
            if (!name) {
                return omf_bad(file,
                               "FIXUP references an unknown external index");
            }
            if (!omf_reloc_add(img, last->out_sec, kind, loc_off, addend,
                               name, -1, fk, frame_sec, frame_grp, file)) {
                return false;
            }
            continue;
        }

        if (targ == 0 || targ > m->n_segs) {
            return omf_bad(file, "FIXUP references an unknown segment");
        }
        const OmfSeg *ts = &m->segs[targ - 1];
        int64_t target = (int64_t)ts->base + addend;
        int64_t tlimit = m->bits == 32 ? 0xFFFFFFFFll : 0xFFFFll;
        if (target < 0 || target > tlimit) {
            return omf_bad(file, "FIXUP target offset is out of range");
        }
        /* 段目标统一转成重定位，由布局后再回填：COM 需要把 0x100 装入
         * 偏移，MZ 需要跨节段落基址，二者都只能在布局后确定。 */
        if (!omf_reloc_add(img, last->out_sec, kind, loc_off, target, NULL,
                           ts->out_sec, fk, frame_sec, frame_grp, file)) {
            return false;
        }
    }
    return true;
}

/* 预扫描模块位宽（ADR-0225 D2）：SEGDEF 的 P 位；同模块 16/32 并存
 * 报 LK025。返回 0 表示已报错。 */
static unsigned omf_scan_bits(const char *file, const uint8_t *data,
                              size_t len) {
    bool saw16 = false, saw32 = false;
    size_t pos = 0;
    while (pos + 3 <= len) {
        uint8_t type = data[pos];
        unsigned rlen = link_rd16(data + pos + 1);
        if (rlen < 1 || (size_t)rlen > len - pos - 3) {
            break;
        }
        const uint8_t *p = data + pos + 3;
        if ((type == OMF_SEGDEF || type == OMF_SEGDEF32) && rlen >= 2) {
            if (p[0] & 1) {
                saw32 = true;
            } else {
                saw16 = true;
            }
        }
        if (type == OMF_MODEND || type == OMF_MODEND32) {
            break;
        }
        pos += 3 + rlen;
    }
    if (saw16 && saw32) {
        diag_error_c("LK025", file, 0,
                     "mixed 16/32-bit OMF sections are not supported");
        return 0;
    }
    return saw32 ? 32 : 16;
}

bool link_omf_sniff_bits(const char *path, unsigned *bits) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    bool saw32 = false;
    size_t pos = 0;
    while (got >= 3 && pos + 3 <= got) {
        uint8_t type = buf[pos];
        unsigned rlen = link_rd16(buf + pos + 1);
        if (rlen < 1 || (size_t)rlen > got - pos - 3) {
            break;
        }
        if ((type == OMF_SEGDEF || type == OMF_SEGDEF32) && rlen >= 2 &&
            (buf[pos + 3] & 1)) {
            saw32 = true;
            break;
        }
        if (type == OMF_MODEND || type == OMF_MODEND32) {
            break;
        }
        pos += 3 + rlen;
    }
    free(buf);
    if (bits) {
        *bits = saw32 ? 32 : 16;
    }
    return true;
}

bool link_omf_load_mem(const char *name, const uint8_t *data, size_t len,
                       LinkImage *img) {
    const char *file = name ? name : "tatum-link";
    if (len < 4) {
        return omf_bad(file, "file is too short to be OMF");
    }
    unsigned modbits = omf_scan_bits(file, data, len);
    if (modbits == 0) {
        return false;
    }
    if (img->bits == 0) {
        img->bits = modbits;
    } else if (img->bits != modbits) {
        if (img->bits == 16 || img->bits == 32) {
            diag_error_c("LK023", file, 0,
                         "cannot mix 16-bit and 32-bit OMF modules");
        } else {
            diag_error_c("LK013", file, 0,
                         "cannot mix OMF with 32/64-bit object files");
        }
        return false;
    }

    OmfMod m;
    memset(&m, 0, sizeof m);
    m.bits = modbits;
    OmfLastData last;
    memset(&last, 0, sizeof last);
    bool ok = true;
    bool seen_header = false;
    bool seen_modend = false;
    size_t pos = 0;

    while (ok && pos < len) {
        if (len - pos < 3) {
            ok = omf_bad(file, "truncated OMF record header");
            break;
        }
        uint8_t type = data[pos];
        if (!(type & 0x80)) {
            ok = omf_bad(file, "invalid OMF record type");
            break;
        }
        unsigned rlen = link_rd16(data + pos + 1);
        if (rlen < 1 || (size_t)rlen > len - pos - 3) {
            ok = omf_bad(file, "truncated OMF record");
            break;
        }
        const uint8_t *p = data + pos + 3;
        size_t n = rlen - 1;
        uint8_t checksum = p[n];
        if (checksum != 0) {
            unsigned sum = type + (rlen & 0xFF) + ((rlen >> 8) & 0xFF);
            for (size_t i = 0; i < n; i++) {
                sum += p[i];
            }
            sum += checksum;
            if ((sum & 0xFF) != 0) {
                ok = omf_bad(file, "OMF record checksum mismatch");
                break;
            }
        }
        if (!seen_header) {
            if (type != OMF_THEADR) {
                ok = omf_bad(file, "OMF file does not start with THEADR");
                break;
            }
            seen_header = true;
        }

        switch (type) {
        case OMF_THEADR:
            break;
        case 0x88: /* COMENT */
        case 0x89:
            break;
        case OMF_LNAMES:
            ok = omf_parse_lnames(file, &m, p, n);
            break;
        case OMF_SEGDEF:
            ok = omf_parse_segdef(file, img, &m, p, n, false);
            break;
        case OMF_SEGDEF32:
            ok = omf_parse_segdef(file, img, &m, p, n, true);
            break;
        case OMF_GRPDEF:
        case OMF_GRPDEF32:
            ok = omf_parse_grpdef(file, img, &m, p, n);
            break;
        case OMF_EXTDEF:
            ok = omf_parse_extdef(file, img, &m, p, n);
            break;
        case OMF_COMDEF:
            ok = omf_parse_comdef(file, img, &m, p, n);
            break;
        case OMF_PUBDEF:
            ok = omf_parse_pubdef(file, img, &m, p, n, false);
            break;
        case OMF_PUBDEF32:
            ok = omf_parse_pubdef(file, img, &m, p, n, true);
            break;
        case OMF_LEDATA:
            ok = omf_parse_ledata(file, img, &m, p, n, &last, false);
            break;
        case OMF_LEDATA32:
            ok = omf_parse_ledata(file, img, &m, p, n, &last, true);
            break;
        case OMF_LIDATA:
            ok = omf_parse_lidata(file, img, &m, p, n, &last, false);
            break;
        case OMF_LIDATA32:
            ok = omf_parse_lidata(file, img, &m, p, n, &last, true);
            break;
        case OMF_FIXUPP:
            ok = omf_parse_fixupp(file, img, &m, p, n, &last, false);
            break;
        case OMF_FIXUPP32:
            ok = omf_parse_fixupp(file, img, &m, p, n, &last, true);
            break;
        case OMF_MODEND:
        case OMF_MODEND32:
            seen_modend = true;
            pos = len; /* 忽略 MODEND 之后的任何内容 */
            break;
        default:
            if (type & 1) {
                ok = omf_unsupported(file, "32-bit OMF records are not supported");
            } else {
                ok = omf_unsupported(file, "unsupported OMF record");
            }
            break;
        }
        if (seen_modend) {
            break;
        }
        pos += 3 + rlen;
    }

    if (ok && !seen_modend) {
        ok = omf_bad(file, "OMF file has no MODEND");
    }

    for (size_t i = 0; i < m.n_lnames; i++) {
        free(m.lnames[i]);
    }
    free(m.lnames);
    for (size_t i = 0; i < m.n_ext; i++) {
        free(m.ext[i]);
    }
    free(m.ext);
    for (size_t i = 0; i < m.n_com; i++) {
        free(m.com[i]);
    }
    free(m.com);
    free(m.segs);
    free(m.grp_img);

    if (ok) {
        img->n_inputs++;
    }
    return ok;
}

bool link_omf_load_file(const char *path, LinkImage *img) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        diag_error_c("LK002", path, 0, "cannot open object file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot seek object file");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot size object file");
        return false;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot rewind object file");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        diag_error_c("LK002", path, 0, "cannot read object file");
        return false;
    }
    bool ok = link_omf_load_mem(path, buf, got, img);
    free(buf);
    return ok;
}

/* ADR-0223 D10：布局前把组员重排为连续块。组块按块内最小原下标排序，
 * 非组节为单节块；重排后同步符号、重定位与组成员的下标。 */
static bool omf_reorder_groups(LinkImage *img, const char *entry) {
    if (img->n_groups == 0 || img->n_secs == 0) {
        return true;
    }
    size_t n = img->n_secs;
    for (size_t g = 0; g < img->n_groups; g++) {
        LinkGroup *grp = &img->groups[g];
        for (size_t i = 1; i < grp->n_secs; i++) {
            int v = grp->secs[i];
            size_t j = i;
            while (j > 0 && grp->secs[j - 1] > v) {
                grp->secs[j] = grp->secs[j - 1];
                j--;
            }
            grp->secs[j] = v;
        }
        for (size_t k = 0; k < grp->n_secs; k++) {
            int si = grp->secs[k];
            if (si < 0 || (size_t)si >= n) {
                diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                             "group '%s' references an invalid section",
                             grp->name);
                return false;
            }
        }
    }

    bool *used = (bool *)tatum_xmalloc(n * sizeof *used);
    memset(used, 0, n * sizeof *used);
    int *order = (int *)tatum_xmalloc(n * sizeof *order);
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (used[i]) {
            continue;
        }
        int g = link_group_of_sec(img, (int)i);
        if (g < 0) {
            order[k++] = (int)i;
            used[i] = true;
            continue;
        }
        const LinkGroup *grp = &img->groups[g];
        for (size_t j = 0; j < grp->n_secs; j++) {
            int m = grp->secs[j];
            if (!used[m]) {
                order[k++] = m;
                used[m] = true;
            }
        }
    }
    if (k != n) {
        free(used);
        free(order);
        diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                     "group layout is inconsistent");
        return false;
    }
    bool identity = true;
    for (size_t i = 0; i < n; i++) {
        if (order[i] != (int)i) {
            identity = false;
            break;
        }
    }
    if (!identity) {
        int *remap = (int *)tatum_xmalloc(n * sizeof *remap);
        for (size_t i = 0; i < n; i++) {
            remap[order[i]] = (int)i;
        }
        LinkOutSection *tmp =
            (LinkOutSection *)tatum_xmalloc(n * sizeof *tmp);
        memcpy(tmp, img->secs, n * sizeof *tmp);
        for (size_t i = 0; i < n; i++) {
            img->secs[i] = tmp[order[i]];
        }
        free(tmp);
        for (size_t i = 0; i < img->n_syms; i++) {
            int sec = img->syms[i].sec;
            if (sec >= 0 && (size_t)sec < n) {
                img->syms[i].sec = remap[sec];
            }
        }
        for (size_t i = 0; i < n; i++) {
            LinkOutSection *s = &img->secs[i];
            for (size_t r = 0; r < s->n_relocs; r++) {
                LinkReloc *rel = &s->relocs[r];
                if (rel->target_sec >= 0 && (size_t)rel->target_sec < n) {
                    rel->target_sec = remap[rel->target_sec];
                }
                if (rel->frame_sec >= 0 && (size_t)rel->frame_sec < n) {
                    rel->frame_sec = remap[rel->frame_sec];
                }
            }
        }
        for (size_t g = 0; g < img->n_groups; g++) {
            LinkGroup *grp = &img->groups[g];
            for (size_t i = 0; i < grp->n_secs; i++) {
                grp->secs[i] = remap[grp->secs[i]];
            }
        }
        free(remap);
    }
    free(used);
    free(order);
    return true;
}

/* 布局前分配公共符号（ADR-0223 D11）：仍为公共的符号按各自对齐放进
 * 专用 BSS 输出节 `.common`，符号值即节内偏移。真实定义已清除 common
 * 标记，因此这里只会看到需要分配的。 */
static bool omf_alloc_commons(LinkImage *img, const char *entry) {
    bool any = false;
    for (size_t i = 0; i < img->n_syms; i++) {
        if (img->syms[i].common && img->syms[i].sec == -1) {
            any = true;
            break;
        }
    }
    if (!any) {
        return true;
    }
    int c = link_section_find_or_add(img, ".common", 0, 16, true);
    LinkOutSection *cs = &img->secs[c];
    cs->bss = true;
    /* 唯一组时把 .common 追加为组成员（ADR-0223 D12）：公共符号的 16 位
     * 偏移与 SEG 随后以组基址为 frame；无组或多组保持独立 .common。 */
    if (img->n_groups == 1 && !link_group_add_sec(img, 0, c)) {
        diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                     "cannot add .common to the only group");
        return false;
    }
    if (cs->size > 0xFFFF) {
        diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                     "OMF common symbols exceed 64 KiB in .common");
        return false;
    }
    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (!s->common || s->sec != -1) {
            continue;
        }
        uint32_t align = s->common_align ? s->common_align : 1;
        uint64_t base = link_align_up((uint32_t)cs->size, align);
        if (base + s->common_size > 0xFFFF) {
            diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                         "OMF common symbols exceed 64 KiB in .common");
            return false;
        }
        s->sec = c;
        s->off = base;
        cs->size = (size_t)base + s->common_size;
        s->common = false;
    }
    return true;
}

bool link_omf32_alloc_commons(LinkImage *img, const char *file) {
    if (!img || img->bits != 32) {
        return true;
    }
    bool any = false;
    for (size_t i = 0; i < img->n_syms; i++) {
        if (img->syms[i].common && img->syms[i].sec == -1) {
            any = true;
            break;
        }
    }
    if (!any) {
        return true;
    }
    int c = link_section_find_or_add(img, ".bss", 0, 16, true);
    LinkOutSection *cs = &img->secs[c];
    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (!s->common || s->sec != -1) {
            continue;
        }
        uint64_t align = s->common_align ? s->common_align : 1;
        uint64_t base = (cs->size + align - 1) / align * align;
        if (base + s->common_size > 0xFFFFFFFFull) {
            diag_error_c("LK027", file ? file : "tatum-link", 0,
                         "OMF common symbols exceed 4 GiB in .bss");
            return false;
        }
        s->sec = c;
        s->off = (size_t)base;
        s->common = false;
        cs->size = (size_t)(base + s->common_size);
    }
    return true;
}

bool link_omf_layout(LinkImage *img, const char *entry, bool com) {
    if (!img || img->bits != 16) {
        return false;
    }
    /* 公共分配必须在 .COM 单节检查之前：需要分配时 `.common` 会成为
     * 第二个节，从而正确触发 LK028（ADR-0223 D11）。 */
    if (!omf_alloc_commons(img, entry)) {
        return false;
    }
    if (com && img->n_secs != 1) {
        diag_error_c("LK028", entry ? entry : "tatum-link", 0,
                     ".COM output requires exactly one section");
        return false;
    }
    if (!omf_reorder_groups(img, entry)) {
        return false;
    }
    /* 重排后组员应已连续；保留检查作为内部不变量防线（ADR-0223 D10）。 */
    for (size_t g = 0; g < img->n_groups; g++) {
        const LinkGroup *grp = &img->groups[g];
        if (grp->n_secs == 0) {
            continue;
        }
        int lo = (int)img->n_secs, hi = -1;
        for (size_t k = 0; k < grp->n_secs; k++) {
            int si = grp->secs[k];
            if (si < lo) {
                lo = si;
            }
            if (si > hi) {
                hi = si;
            }
        }
        if (hi - lo + 1 != (int)grp->n_secs) {
            diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                         "members of group '%s' are not contiguous",
                         grp->name);
            return false;
        }
    }
    uint32_t off = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        if (s->size > 0xFFFF) {
            diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                         "section '%s' exceeds 64 KiB", s->name);
            return false;
        }
        if (com) {
            s->rva = 0;
        } else {
            off = link_align_up(off, 16);
            s->rva = off;
            off += (uint32_t)s->size;
        }
    }
    img->size_of_image = com ? (uint32_t)(img->n_secs ? img->secs[0].size : 0)
                             : off;

    int ei = link_sym_find(img, entry);
    if (ei < 0) {
        diag_error_c("LK010", entry ? entry : "tatum-link", 0,
                     "entry symbol '%s' is not defined", entry ? entry : "");
        return false;
    }
    LinkSym *es = &img->syms[ei];
    if (es->sec < 0) {
        diag_error_c("LK005", entry ? entry : "tatum-link", 0,
                     "entry symbol '%s' is not defined", entry);
        return false;
    }
    if (es->off > 0xFFFF) {
        diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                     "entry offset exceeds 16 bits");
        return false;
    }
    img->entry_sec = es->sec;
    img->entry_off = (uint32_t)es->off;
    if (com) {
        if ((uint64_t)img->entry_off + 0x100 > 0x10000) {
            diag_error_c("LK028", entry ? entry : "tatum-link", 0,
                         ".COM entry address exceeds 64 KiB");
            return false;
        }
    } else {
        uint32_t end = img->secs[es->sec].rva + (uint32_t)es->off;
        if (end > 0xFFFF) {
            diag_error_c("LK027", entry ? entry : "tatum-link", 0,
                         "entry address exceeds the 16-bit offset space");
            return false;
        }
    }
    return true;
}

bool link_omf_relocs_apply(LinkImage *img, bool com) {
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            LinkReloc *rel = &s->relocs[r];
            if (rel->kind != LINK_R_ABS16 && rel->kind != LINK_R_PC16 &&
                rel->kind != LINK_R_SEG16 && rel->kind != LINK_R_FAR16) {
                diag_error_c("LK026", "tatum-link", 0,
                             "unsupported 16-bit relocation");
                return false;
            }
            int64_t target = 0;
            int     target_sec = -1;
            if (rel->sym) {
                int si = link_sym_find(img, rel->sym);
                if (si < 0 || img->syms[si].sec < 0) {
                    diag_error_c("LK005", "tatum-link", 0,
                                 "undefined symbol '%s'", rel->sym);
                    return false;
                }
                LinkSym *sym = &img->syms[si];
                target = (int64_t)sym->off + rel->addend;
                target_sec = sym->sec;
                sym->used = true;
            } else {
                target = rel->addend; /* 读取时已加上模板块基址 */
                target_sec = rel->target_sec;
            }

            int64_t v;
            /* frame 基址（ADR-0223 D9）：目标（组内目标取组基址，否则
             * 节基址）、组或显式节。 */
            uint32_t frame_base = 0;
            if (rel->kind == LINK_R_SEG16 || rel->kind == LINK_R_ABS16 ||
                rel->kind == LINK_R_FAR16) {
                if (rel->frame_kind == LINK_FRAME_GROUP) {
                    frame_base = link_group_base(img, rel->frame_grp);
                } else if (rel->frame_kind == LINK_FRAME_SECTION) {
                    if (rel->frame_sec < 0 ||
                        (size_t)rel->frame_sec >= img->n_secs) {
                        diag_error_c("LK027", "tatum-link", 0,
                                     "FIXUP frame section is invalid");
                        return false;
                    }
                    frame_base = img->secs[rel->frame_sec].rva;
                } else {
                    if (target_sec < 0 || (size_t)target_sec >= img->n_secs) {
                        diag_error_c("LK027", "tatum-link", 0,
                                     "FIXUP target frame is invalid");
                        return false;
                    }
                    int fg = link_group_of_sec(img, target_sec);
                    frame_base = fg >= 0 ? link_group_base(img, fg)
                                         : img->secs[target_sec].rva;
                }
            }
            if (rel->kind == LINK_R_SEG16) {
                /* 段基址：frame 基址相对装入模块起点的段号（D8/D9）。
                 * .COM 的装入段由 DOS 决定，链接期不可知。 */
                if (com) {
                    diag_error_c("LK028", "tatum-link", 0,
                                 ".COM output cannot contain segment fixups");
                    return false;
                }
                v = (int64_t)(frame_base / 16u) + rel->addend;
            } else if (rel->kind == LINK_R_ABS16) {
                if (target_sec < 0 || (size_t)target_sec >= img->n_secs) {
                    diag_error_c("LK027", "tatum-link", 0,
                                 "16-bit fixup target is invalid");
                    return false;
                }
                /* COM 的装入偏移是 0x100；MZ 的段内偏移不含镜像基址。 */
                v = (int64_t)img->secs[target_sec].rva + target - frame_base +
                    (com ? 0x100 : 0);
            } else if (rel->kind == LINK_R_FAR16) {
                /* 16:16 远指针（ADR-0229 D5）：偏移相对 frame，选择子取
                 * frame 的段落号。.COM 的装入段由 DOS 决定，不可解析。 */
                if (com) {
                    diag_error_c("LK028", "tatum-link", 0,
                                 ".COM output cannot contain far pointers");
                    return false;
                }
                if (target_sec < 0 || (size_t)target_sec >= img->n_secs) {
                    diag_error_c("LK027", "tatum-link", 0,
                                 "far pointer target is invalid");
                    return false;
                }
                v = (int64_t)img->secs[target_sec].rva + target - frame_base;
                if (v < 0 || v > 0xFFFF || frame_base / 16u > 0xFFFF) {
                    diag_error_c("LK027", "tatum-link", 0,
                                 "far pointer value is out of range");
                    return false;
                }
                if ((size_t)rel->offset + 4 > s->size || !s->data) {
                    diag_error_c("LK027", "tatum-link", 0,
                                 "far pointer is outside the section");
                    return false;
                }
                link_wr16(s->data + rel->offset, (uint16_t)v);
                link_wr16(s->data + rel->offset + 2,
                          (uint16_t)(frame_base / 16u));
                continue;
            } else {
                if (target_sec >= 0 && target_sec != (int)i) {
                    diag_error_c("LK026", "tatum-link", 0,
                                 "cross-segment near references are not "
                                 "supported");
                    return false;
                }
                v = target - ((int64_t)rel->offset + 2);
            }
            if (rel->kind == LINK_R_SEG16) {
                if (v < 0 || v > 0xFFFF) {
                    diag_error_c("LK027", "tatum-link", 0,
                                 "segment value is out of range");
                    return false;
                }
            } else if (v < -32768 ||
                       (rel->kind == LINK_R_PC16 ? v > 32767 : v > 0xFFFF)) {
                diag_error_c("LK027", "tatum-link", 0,
                             "16-bit relocation value is out of range");
                return false;
            }
            if ((size_t)rel->offset + 2 > s->size || !s->data) {
                diag_error_c("LK027", "tatum-link", 0,
                             "16-bit relocation is outside the section");
                return false;
            }
            link_wr16(s->data + rel->offset, (uint16_t)v);
        }
    }
    return true;
}
