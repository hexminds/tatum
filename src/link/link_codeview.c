/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"

#include <stdlib.h>
#include <string.h>

/* link_codeview.c: CodeView 8 subsection merge for PE `-g` links (TC-525 /
 * BUG-091). Each input object carries a complete `.debug$S` stream (signature 4
 * + f3 STRTAB / f4 FILECHKMS / f2 LINES / f1 SYMBOLS subsections) and a
 * `.debug$T` stream (signature 4 + type records). The linker records one
 * LinkCvChunk per appended input section and, before layout, rebuilds each
 * output section into one conforming stream: a single signature, one
 * subsection of each kind, merged string/checksum tables with remapped
 * references, line blocks with their section-relative offsets rebased by each
 * input's `.text` base, and concatenated symbol / type records (exact
 * duplicates dropped). Relocation offsets in the output section are remapped
 * through a byte-origin map; the LINES header relocations of every input after
 * the first are dropped. Malformed input or an unmappable relocation leaves
 * the section bytes and relocations untouched (fail-soft). */

#define CV_SIGNATURE 4u
#define CV_SS_SYMBOLS 0xf1u
#define CV_SS_LINES 0xf2u
#define CV_SS_STRTAB 0xf3u
#define CV_SS_FILECHKSMS 0xf4u
#define CV_F4_ENTRY 24u
#define CV_UNMAPPED 0xffffffffu

typedef struct {
    const uint8_t *s;
    size_t len;
    uint32_t old_off;
} CvName;

typedef struct {
    const uint8_t *raw;
    uint32_t old_off;
} CvChk;

typedef struct {
    uint32_t f4_off;
    uint32_t count_raw;
    uint32_t block_size;
    uint32_t n_pairs;
    const uint8_t *pairs;
} CvBlock;

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t old_base;
    uint32_t text_base;
    int has_f3, has_f4, has_f2, has_f1;
    CvName *names;
    size_t n_names;
    CvChk *chks;
    size_t n_chks;
    CvBlock *blocks;
    size_t n_blocks;
    const uint8_t *syms;
    size_t syms_len;
    uint8_t lines_hdr[12];
    uint32_t f2_pay_off;
    uint32_t f1_pay_off;
} CvStream;

typedef struct {
    uint32_t start;
    uint32_t end;
} CvDrop;

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t old_base;
} CvTStream;

static void cv_put32(SBuf *b, uint32_t v) {
    char t[4];
    t[0] = (char)(v & 0xffu);
    t[1] = (char)((v >> 8) & 0xffu);
    t[2] = (char)((v >> 16) & 0xffu);
    t[3] = (char)((v >> 24) & 0xffu);
    sbuf_putn(b, t, sizeof t);
}

static void cv_patch32(SBuf *b, size_t at, uint32_t v) {
    b->data[at] = (char)(v & 0xffu);
    b->data[at + 1] = (char)((v >> 8) & 0xffu);
    b->data[at + 2] = (char)((v >> 16) & 0xffu);
    b->data[at + 3] = (char)((v >> 24) & 0xffu);
}

static void cv_pad4(SBuf *b) {
    while ((b->len & 3u) != 0) {
        sbuf_putc(b, 0);
    }
}

static void cv_map_range(uint32_t *map, size_t maplen, uint64_t old_off, uint64_t new_off,
                         size_t len) {
    for (size_t k = 0; k < len; k++) {
        if (old_off + k < maplen) {
            map[old_off + k] = (uint32_t)(new_off + k);
        }
    }
}

static size_t cv_reloc_width(LinkRelocKind kind) {
    switch (kind) {
    case LINK_R_ADDR64:
        return 8;
    case LINK_R_SECTION:
    case LINK_R_SEG32:
        return 2;
    case LINK_R_FAR32:
        return 6;
    default:
        return 4;
    }
}

/* Replace sec->data / sec->relocs with the rebuilt stream when every kept
 * relocation maps into the new bytes. Returns false without touching sec. */
static bool cv_commit(LinkOutSection *sec, SBuf *out, const uint32_t *map, size_t maplen,
                      const CvDrop *drops, size_t ndrops) {
    size_t nn = 0;
    for (size_t r = 0; r < sec->n_relocs; r++) {
        const LinkReloc *rel = &sec->relocs[r];
        uint32_t off = rel->offset;
        int dropped = 0;
        for (size_t d = 0; d < ndrops; d++) {
            if (off >= drops[d].start && off < drops[d].end) {
                dropped = 1;
                break;
            }
        }
        if (dropped) {
            continue;
        }
        if (off >= maplen || map[off] == CV_UNMAPPED) {
            return false;
        }
        if ((uint64_t)map[off] + cv_reloc_width(rel->kind) > out->len) {
            return false;
        }
        nn++;
    }
    LinkReloc *nr = NULL;
    if (nn > 0) {
        nr = (LinkReloc *)tatum_xmalloc(nn * sizeof *nr);
        size_t k = 0;
        for (size_t r = 0; r < sec->n_relocs; r++) {
            const LinkReloc *rel = &sec->relocs[r];
            uint32_t off = rel->offset;
            int dropped = 0;
            for (size_t d = 0; d < ndrops; d++) {
                if (off >= drops[d].start && off < drops[d].end) {
                    dropped = 1;
                    break;
                }
            }
            if (dropped) {
                continue;
            }
            nr[k] = *rel;
            nr[k].offset = map[off];
            k++;
        }
    }
    for (size_t r = 0; r < sec->n_relocs; r++) {
        const LinkReloc *rel = &sec->relocs[r];
        int dropped = 0;
        for (size_t d = 0; d < ndrops; d++) {
            if (rel->offset >= drops[d].start && rel->offset < drops[d].end) {
                dropped = 1;
                break;
            }
        }
        if (dropped) {
            free(rel->sym);
        }
    }
    free(sec->relocs);
    sec->relocs = nr;
    sec->n_relocs = nn;
    sec->cap_relocs = nn;
    free(sec->data);
    sec->data = (uint8_t *)tatum_xmalloc(out->len ? out->len : 1);
    if (out->len > 0) {
        memcpy(sec->data, out->data, out->len);
    }
    sec->size = out->len;
    return true;
}

static void cv_stream_free(CvStream *s) {
    free(s->names);
    free(s->chks);
    free(s->blocks);
    memset(s, 0, sizeof *s);
}

static bool cv_parse_strtab(const uint8_t *p, size_t sz, CvStream *s) {
    if (sz < 1 || p[0] != 0) {
        return false;
    }
    size_t q = 1;
    while (q < sz) {
        size_t n = 0;
        while (q + n < sz && p[q + n] != 0) {
            n++;
        }
        if (q + n >= sz || n == 0) {
            return false;
        }
        s->names = (CvName *)tatum_xrealloc(s->names, (s->n_names + 1) * sizeof *s->names);
        s->names[s->n_names].s = p + q;
        s->names[s->n_names].len = n;
        s->names[s->n_names].old_off = (uint32_t)q;
        s->n_names++;
        q += n + 1;
    }
    return true;
}

static bool cv_name_off_exists(const CvStream *s, uint32_t old_off) {
    for (size_t i = 0; i < s->n_names; i++) {
        if (s->names[i].old_off == old_off) {
            return true;
        }
    }
    return false;
}

static bool cv_parse_stream(const uint8_t *data, size_t len, uint32_t old_base, uint32_t text_base,
                            CvStream *out) {
    memset(out, 0, sizeof *out);
    if (len < 4 || link_rd32(data) != CV_SIGNATURE) {
        return false;
    }
    out->data = data;
    out->size = len;
    out->old_base = old_base;
    out->text_base = text_base;
    size_t pos = 4;
    while (pos + 8 <= len) {
        uint32_t kind = link_rd32(data + pos);
        uint32_t sz = link_rd32(data + pos + 4);
        size_t pay = pos + 8;
        if ((uint64_t)pay + sz > len) {
            cv_stream_free(out);
            return false;
        }
        const uint8_t *p = data + pay;
        if (kind == CV_SS_STRTAB) {
            if (out->has_f3 || !cv_parse_strtab(p, sz, out)) {
                cv_stream_free(out);
                return false;
            }
            out->has_f3 = 1;
        } else if (kind == CV_SS_FILECHKSMS) {
            if (out->has_f4 || (sz % CV_F4_ENTRY) != 0) {
                cv_stream_free(out);
                return false;
            }
            out->n_chks = sz / CV_F4_ENTRY;
            if (out->n_chks > 0) {
                out->chks = (CvChk *)tatum_xmalloc(out->n_chks * sizeof *out->chks);
                for (size_t i = 0; i < out->n_chks; i++) {
                    out->chks[i].raw = p + i * CV_F4_ENTRY;
                    out->chks[i].old_off = (uint32_t)(i * CV_F4_ENTRY);
                }
            }
            out->has_f4 = 1;
        } else if (kind == CV_SS_LINES) {
            if (out->has_f2 || sz < 12) {
                cv_stream_free(out);
                return false;
            }
            out->has_f2 = 1;
            out->f2_pay_off = (uint32_t)pay;
            memcpy(out->lines_hdr, p, 12);
            size_t q = 12;
            while (q < sz) {
                if (sz - q < 12) {
                    cv_stream_free(out);
                    return false;
                }
                uint32_t f4_off = link_rd32(p + q);
                uint32_t cnt = link_rd32(p + q + 4);
                uint32_t bs = link_rd32(p + q + 8);
                if (bs < 12 || ((bs - 12) & 7u) != 0 || (uint64_t)bs > sz - q) {
                    cv_stream_free(out);
                    return false;
                }
                CvBlock *nb = (CvBlock *)tatum_xrealloc(out->blocks,
                                                        (out->n_blocks + 1) * sizeof *out->blocks);
                out->blocks = nb;
                CvBlock *b = &out->blocks[out->n_blocks++];
                b->f4_off = f4_off;
                b->count_raw = cnt;
                b->block_size = bs;
                b->n_pairs = (bs - 12) / 8;
                b->pairs = p + q + 12;
                q += bs;
            }
        } else if (kind == CV_SS_SYMBOLS) {
            if (out->has_f1) {
                cv_stream_free(out);
                return false;
            }
            out->has_f1 = 1;
            out->syms = p;
            out->syms_len = sz;
            out->f1_pay_off = (uint32_t)pay;
        } else {
            cv_stream_free(out);
            return false;
        }
        pos = (pay + sz + 3u) & ~(size_t)3u;
    }
    if (pos != len) {
        cv_stream_free(out);
        return false;
    }
    for (size_t i = 0; i < out->n_chks; i++) {
        if (!cv_name_off_exists(out, link_rd32(out->chks[i].raw))) {
            cv_stream_free(out);
            return false;
        }
    }
    for (size_t i = 0; i < out->n_blocks; i++) {
        uint32_t old = out->blocks[i].f4_off;
        if (old % CV_F4_ENTRY != 0 || old / CV_F4_ENTRY >= out->n_chks) {
            cv_stream_free(out);
            return false;
        }
    }
    return true;
}

static bool cv_merge_s(LinkImage *img, LinkOutSection *sec, CvStream *st, size_t n) {
    size_t old_size = sec->size;
    uint32_t *map = (uint32_t *)tatum_xmalloc((old_size ? old_size : 1) * sizeof *map);
    for (size_t i = 0; i < old_size; i++) {
        map[i] = CV_UNMAPPED;
    }
    uint32_t **nmap = (uint32_t **)tatum_xmalloc((n ? n : 1) * sizeof *nmap);
    uint32_t **cmap = (uint32_t **)tatum_xmalloc((n ? n : 1) * sizeof *cmap);
    memset(nmap, 0, (n ? n : 1) * sizeof *nmap);
    memset(cmap, 0, (n ? n : 1) * sizeof *cmap);
    typedef struct {
        const uint8_t *s;
        size_t len;
        uint32_t new_off;
    } MName;
    typedef struct {
        uint8_t raw[CV_F4_ENTRY];
    } MChk;
    MName *mn = NULL;
    size_t nmn = 0;
    MChk *mc = NULL;
    size_t nmc = 0;
    SBuf strtab, chks, lin, out;
    sbuf_init(&strtab);
    sbuf_init(&chks);
    sbuf_init(&lin);
    sbuf_init(&out);
    sbuf_putc(&strtab, 0);
    bool ok = false;
    size_t fi = n;
    for (size_t i = 0; i < n; i++) {
        if (st[i].has_f2) {
            fi = i;
            break;
        }
    }
    size_t ndrops = 0;
    for (size_t i = 0; i < n; i++) {
        if (i != fi && st[i].has_f2) {
            ndrops++;
        }
    }
    CvDrop *drops = NULL;
    if (ndrops > 0) {
        drops = (CvDrop *)tatum_xmalloc(ndrops * sizeof *drops);
    }
    for (size_t i = 0; i < n; i++) {
        nmap[i] = (uint32_t *)tatum_xmalloc((st[i].n_names ? st[i].n_names : 1) * sizeof **nmap);
        cmap[i] = (uint32_t *)tatum_xmalloc((st[i].n_chks ? st[i].n_chks : 1) * sizeof **cmap);
    }
    /* STRTAB union. */
    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < st[i].n_names; j++) {
            const CvName *nm = &st[i].names[j];
            uint32_t off = 0;
            int found = 0;
            for (size_t k = 0; k < nmn; k++) {
                if (mn[k].len == nm->len && memcmp(mn[k].s, nm->s, nm->len) == 0) {
                    off = mn[k].new_off;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                off = (uint32_t)strtab.len;
                sbuf_putn(&strtab, (const char *)nm->s, nm->len);
                sbuf_putc(&strtab, 0);
                mn = (MName *)tatum_xrealloc(mn, (nmn + 1) * sizeof *mn);
                mn[nmn].s = nm->s;
                mn[nmn].len = nm->len;
                mn[nmn].new_off = off;
                nmn++;
            }
            nmap[i][j] = off;
        }
    }
    /* FILECHKMS union with remapped NameIndex. */
    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < st[i].n_chks; j++) {
            uint32_t old_name = link_rd32(st[i].chks[j].raw);
            uint32_t new_name = 0;
            int have_name = 0;
            for (size_t k = 0; k < st[i].n_names; k++) {
                if (st[i].names[k].old_off == old_name) {
                    new_name = nmap[i][k];
                    have_name = 1;
                    break;
                }
            }
            if (!have_name) {
                goto done;
            }
            uint8_t e[CV_F4_ENTRY];
            memcpy(e, st[i].chks[j].raw, CV_F4_ENTRY);
            e[0] = (uint8_t)(new_name & 0xffu);
            e[1] = (uint8_t)((new_name >> 8) & 0xffu);
            e[2] = (uint8_t)((new_name >> 16) & 0xffu);
            e[3] = (uint8_t)((new_name >> 24) & 0xffu);
            size_t idx = nmc;
            for (size_t k = 0; k < nmc; k++) {
                if (memcmp(mc[k].raw, e, CV_F4_ENTRY) == 0) {
                    idx = k;
                    break;
                }
            }
            if (idx == nmc) {
                mc = (MChk *)tatum_xrealloc(mc, (nmc + 1) * sizeof *mc);
                memcpy(mc[nmc].raw, e, CV_F4_ENTRY);
                sbuf_putn(&chks, (const char *)e, CV_F4_ENTRY);
                nmc++;
            }
            cmap[i][j] = (uint32_t)(idx * CV_F4_ENTRY);
        }
    }
    /* LINES: one header, one block per input with rebased pair offsets. */
    if (fi < n) {
        uint8_t hdr[12];
        memcpy(hdr, st[fi].lines_hdr, 12);
        uint32_t text_size = 0;
        for (size_t k = 0; k < img->n_secs; k++) {
            if (strcmp(img->secs[k].name, ".text") == 0) {
                text_size = (uint32_t)img->secs[k].size;
                break;
            }
        }
        if (text_size > 0) {
            hdr[8] = (uint8_t)(text_size & 0xffu);
            hdr[9] = (uint8_t)((text_size >> 8) & 0xffu);
            hdr[10] = (uint8_t)((text_size >> 16) & 0xffu);
            hdr[11] = (uint8_t)((text_size >> 24) & 0xffu);
        }
        sbuf_putn(&lin, (const char *)hdr, 12);
        for (size_t i = 0; i < n; i++) {
            for (size_t b = 0; b < st[i].n_blocks; b++) {
                const CvBlock *blk = &st[i].blocks[b];
                uint32_t new_f4 = cmap[i][blk->f4_off / CV_F4_ENTRY];
                cv_put32(&lin, new_f4);
                cv_put32(&lin, blk->count_raw);
                cv_put32(&lin, blk->block_size);
                for (uint32_t k = 0; k < blk->n_pairs; k++) {
                    uint32_t off = link_rd32(blk->pairs + k * 8);
                    uint32_t line = link_rd32(blk->pairs + k * 8 + 4);
                    cv_put32(&lin, off + st[i].text_base);
                    cv_put32(&lin, line);
                }
            }
        }
    }
    /* Emit the canonical stream. */
    cv_put32(&out, CV_SIGNATURE);
    int any_f3 = 0, any_f4 = 0, any_f1 = 0;
    for (size_t i = 0; i < n; i++) {
        any_f3 |= st[i].has_f3;
        any_f4 |= st[i].has_f4;
        any_f1 |= st[i].syms_len > 0;
    }
    if (any_f3) {
        cv_put32(&out, CV_SS_STRTAB);
        cv_put32(&out, (uint32_t)strtab.len);
        sbuf_putn(&out, strtab.data, strtab.len);
        cv_pad4(&out);
    }
    if (any_f4) {
        cv_put32(&out, CV_SS_FILECHKSMS);
        cv_put32(&out, (uint32_t)chks.len);
        if (chks.len > 0) {
            sbuf_putn(&out, chks.data, chks.len);
        }
        cv_pad4(&out);
    }
    if (fi < n) {
        cv_put32(&out, CV_SS_LINES);
        size_t size_at = out.len;
        cv_put32(&out, 0);
        size_t pay = out.len;
        cv_map_range(map, old_size, (uint64_t)st[fi].old_base + st[fi].f2_pay_off, pay, 12);
        sbuf_putn(&out, lin.data, lin.len);
        cv_patch32(&out, size_at, (uint32_t)lin.len);
        cv_pad4(&out);
        size_t di = 0;
        for (size_t i = 0; i < n; i++) {
            if (i != fi && st[i].has_f2) {
                uint32_t start = st[i].old_base + st[i].f2_pay_off;
                drops[di].start = start;
                drops[di].end = start + 8;
                di++;
            }
        }
    }
    if (any_f1) {
        cv_put32(&out, CV_SS_SYMBOLS);
        size_t size_at = out.len;
        cv_put32(&out, 0);
        size_t pay = out.len;
        for (size_t i = 0; i < n; i++) {
            if (st[i].syms_len == 0) {
                continue;
            }
            cv_map_range(map, old_size, (uint64_t)st[i].old_base + st[i].f1_pay_off, out.len,
                         st[i].syms_len);
            sbuf_putn(&out, (const char *)st[i].syms, st[i].syms_len);
        }
        cv_patch32(&out, size_at, (uint32_t)(out.len - pay));
        cv_pad4(&out);
    }
    ok = cv_commit(sec, &out, map, old_size, drops, ndrops);
done:
    free(mn);
    free(mc);
    for (size_t i = 0; i < n; i++) {
        free(nmap[i]);
        free(cmap[i]);
    }
    free(nmap);
    free(cmap);
    free(drops);
    free(map);
    sbuf_free(&strtab);
    sbuf_free(&chks);
    sbuf_free(&lin);
    sbuf_free(&out);
    return ok;
}

static bool cv_parse_t(const uint8_t *data, size_t len, uint32_t old_base, CvTStream *out) {
    if (len < 4 || link_rd32(data) != CV_SIGNATURE) {
        return false;
    }
    size_t pos = 4;
    while (pos < len) {
        if (pos + 2 > len) {
            return false;
        }
        uint16_t ln = link_rd16(data + pos);
        if (ln < 2 || (uint64_t)ln + 2 > len - pos) {
            return false;
        }
        pos += 2 + ln;
    }
    out->data = data;
    out->size = len;
    out->old_base = old_base;
    return pos == len;
}

static bool cv_merge_t(LinkOutSection *sec, CvTStream *st, size_t n) {
    size_t old_size = sec->size;
    uint32_t *map = (uint32_t *)tatum_xmalloc((old_size ? old_size : 1) * sizeof *map);
    for (size_t i = 0; i < old_size; i++) {
        map[i] = CV_UNMAPPED;
    }
    typedef struct {
        uint32_t off;
        uint32_t len;
    } Rec;
    Rec *recs = NULL;
    size_t nrecs = 0;
    SBuf out;
    sbuf_init(&out);
    cv_put32(&out, CV_SIGNATURE);
    for (size_t i = 0; i < n; i++) {
        size_t pos = 4;
        while (pos < st[i].size) {
            size_t total = 2 + link_rd16(st[i].data + pos);
            const uint8_t *rec = st[i].data + pos;
            int dup = 0;
            for (size_t k = 0; k < nrecs; k++) {
                if (recs[k].len == total && memcmp(out.data + recs[k].off, rec, total) == 0) {
                    dup = 1;
                    break;
                }
            }
            if (!dup) {
                uint32_t newoff = (uint32_t)out.len;
                cv_map_range(map, old_size, (uint64_t)st[i].old_base + pos, newoff, total);
                sbuf_putn(&out, (const char *)rec, total);
                recs = (Rec *)tatum_xrealloc(recs, (nrecs + 1) * sizeof *recs);
                recs[nrecs].off = newoff;
                recs[nrecs].len = (uint32_t)total;
                nrecs++;
            }
            pos += total;
        }
    }
    bool ok = cv_commit(sec, &out, map, old_size, NULL, 0);
    free(recs);
    free(map);
    sbuf_free(&out);
    return ok;
}

/* ------------------------------------------------------------- bookkeeping */

void link_cv_chunk_add(LinkImage *img, int sec, uint32_t off, uint32_t size, uint32_t text_base) {
    if (!img || sec < 0) {
        return;
    }
    if (img->n_cv_chunks == img->cap_cv_chunks) {
        size_t ncap = img->cap_cv_chunks ? img->cap_cv_chunks * 2 : 8;
        img->cv_chunks =
            (LinkCvChunk *)tatum_xrealloc(img->cv_chunks, ncap * sizeof *img->cv_chunks);
        img->cap_cv_chunks = ncap;
    }
    LinkCvChunk *ch = &img->cv_chunks[img->n_cv_chunks++];
    ch->sec = (uint32_t)sec;
    ch->off = off;
    ch->size = size;
    ch->text_base = text_base;
}

bool link_cv_seclen_get(const LinkImage *img, uint32_t sec, uint32_t *len) {
    if (!img) {
        return false;
    }
    for (size_t i = 0; i < img->n_cv_lens; i++) {
        if (img->cv_lens[i].sec == sec) {
            *len = img->cv_lens[i].len;
            return true;
        }
    }
    return false;
}

void link_cv_seclen_set(LinkImage *img, uint32_t sec, uint32_t len) {
    if (!img) {
        return;
    }
    for (size_t i = 0; i < img->n_cv_lens; i++) {
        if (img->cv_lens[i].sec == sec) {
            img->cv_lens[i].len = len;
            return;
        }
    }
    if (img->n_cv_lens == img->cap_cv_lens) {
        size_t ncap = img->cap_cv_lens ? img->cap_cv_lens * 2 : 4;
        img->cv_lens = (LinkCvSecLen *)tatum_xrealloc(img->cv_lens, ncap * sizeof *img->cv_lens);
        img->cap_cv_lens = ncap;
    }
    img->cv_lens[img->n_cv_lens].sec = sec;
    img->cv_lens[img->n_cv_lens].len = len;
    img->n_cv_lens++;
}

void link_codeview_merge(LinkImage *img) {
    if (!img || img->n_cv_chunks == 0) {
        return;
    }
    for (size_t c = 0; c < img->n_cv_chunks; c++) {
        uint32_t sec_idx = img->cv_chunks[c].sec;
        int seen = 0;
        for (size_t k = 0; k < c; k++) {
            if (img->cv_chunks[k].sec == sec_idx) {
                seen = 1;
                break;
            }
        }
        if (seen || sec_idx >= img->n_secs) {
            continue;
        }
        LinkOutSection *sec = &img->secs[sec_idx];
        int is_s = strcmp(sec->name, ".debug$S") == 0;
        int is_t = strcmp(sec->name, ".debug$T") == 0;
        if (!is_s && !is_t) {
            continue;
        }
        size_t nchunks = 0;
        for (size_t k = c; k < img->n_cv_chunks; k++) {
            if (img->cv_chunks[k].sec == sec_idx) {
                nchunks++;
            }
        }
        uint32_t prefix = 0;
        if (!link_cv_seclen_get(img, sec_idx, &prefix)) {
            prefix = img->cv_chunks[c].off;
        }
        if (prefix > sec->size) {
            prefix = 0;
        }
        if (is_s) {
            size_t maxs = nchunks + (prefix > 0 ? 1 : 0);
            CvStream *sts = (CvStream *)tatum_xmalloc(maxs * sizeof *sts);
            size_t ns = 0;
            bool ok = true;
            if (prefix > 0) {
                ok = cv_parse_stream(sec->data, prefix, 0, 0, &sts[0]);
                if (ok) {
                    ns = 1;
                }
            }
            for (size_t k = c; ok && k < img->n_cv_chunks; k++) {
                const LinkCvChunk *ch = &img->cv_chunks[k];
                if (ch->sec != sec_idx) {
                    continue;
                }
                if ((uint64_t)ch->off + ch->size > sec->size) {
                    ok = false;
                    break;
                }
                if (!cv_parse_stream(sec->data + ch->off, ch->size, ch->off, ch->text_base,
                                     &sts[ns])) {
                    ok = false;
                    break;
                }
                ns++;
            }
            if (ok && !(ns == 1 && prefix == 0 && nchunks == 1)) {
                cv_merge_s(img, sec, sts, ns);
            }
            for (size_t i = 0; i < ns; i++) {
                cv_stream_free(&sts[i]);
            }
            free(sts);
        } else {
            size_t maxs = nchunks + (prefix > 0 ? 1 : 0);
            CvTStream *sts = (CvTStream *)tatum_xmalloc(maxs * sizeof *sts);
            size_t ns = 0;
            bool ok = true;
            if (prefix > 0) {
                ok = cv_parse_t(sec->data, prefix, 0, &sts[0]);
                if (ok) {
                    ns = 1;
                }
            }
            for (size_t k = c; ok && k < img->n_cv_chunks; k++) {
                const LinkCvChunk *ch = &img->cv_chunks[k];
                if (ch->sec != sec_idx) {
                    continue;
                }
                if ((uint64_t)ch->off + ch->size > sec->size) {
                    ok = false;
                    break;
                }
                if (!cv_parse_t(sec->data + ch->off, ch->size, ch->off, &sts[ns])) {
                    ok = false;
                    break;
                }
                ns++;
            }
            if (ok && !(ns == 1 && prefix == 0 && nchunks == 1)) {
                cv_merge_t(sec, sts, ns);
            }
            free(sts);
        }
        link_cv_seclen_set(img, sec_idx, (uint32_t)sec->size);
    }
    img->n_cv_chunks = 0;
}
