/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <string.h>

#define KEX_PAGE 4096u
#define KEX_USER_END UINT64_C(0x0000800000000000)

static uint64_t kex_align(uint64_t n, uint32_t alignment) {
    return (n + alignment - 1) & ~((uint64_t)alignment - 1);
}

static int kex_class(const LinkOutSection *s) {
    if (s->flags & 0x20000000u) {
        return 0;
    }
    return (s->flags & 0x80000000u) ? 2 : 1;
}

bool link_kex_layout(LinkImage *img, const char *entry, LinkKexLayout *layout) {
    static const uint32_t perms[] = {5, 1, 3};
    uint64_t cursor = KEX_PAGE;
    memset(layout, 0, sizeof *layout);
    for (size_t i = 0; i < img->n_syms; i++) {
        if (img->syms[i].sec == -1 && img->syms[i].strong) {
            diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'", img->syms[i].name);
            return false;
        }
    }
    for (int cls = 0; cls < 3; cls++) {
        LinkKexSegment seg = {0};
        seg.flags = perms[cls];
        cursor = kex_align(cursor, KEX_PAGE);
        seg.offset = cursor;
        seg.vaddr = img->image_base + cursor;
        for (int bss = 0; bss < 2; bss++) {
            for (size_t i = 0; i < img->n_secs; i++) {
                LinkOutSection *s = &img->secs[i];
                if (!s->size || s->debug || kex_class(s) != cls || s->bss != (bss != 0)) {
                    continue;
                }
                if ((s->flags & 0xA0000000u) == 0xA0000000u || (s->bss && cls != 2) ||
                    s->align > KEX_PAGE || (s->align && (s->align & (s->align - 1)))) {
                    diag_error_c("LK008", "tatum-link", 0, "invalid KEX section '%s'", s->name);
                    return false;
                }
                for (size_t r = 0; r < s->n_relocs; r++) {
                    LinkReloc *rel = &s->relocs[r];
                    if (rel->kind != LINK_R_REL32) {
                        diag_error_c("LK008", "tatum-link", 0,
                                     "KEX requires RIP-relative relocations in '%s'", s->name);
                        return false;
                    }
                    int si = link_sym_find(img, rel->sym);
                    if (si < 0 || img->syms[si].sec < 0) {
                        diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'",
                                     rel->sym ? rel->sym : "?");
                        return false;
                    }
                }
                cursor = kex_align(cursor, s->align ? s->align : 1);
                if (cursor > UINT32_MAX || s->size > UINT32_MAX - cursor ||
                    img->image_base >= KEX_USER_END - cursor - s->size) {
                    diag_error_c("LK008", "tatum-link", 0, "KEX image exceeds user address space");
                    return false;
                }
                s->rva = (uint32_t)cursor;
                cursor += s->size;
                if (!s->bss) {
                    seg.file_size = cursor - seg.offset;
                }
                seg.mem_size = cursor - seg.offset;
            }
        }
        if (seg.mem_size) {
            layout->segments[layout->count++] = seg;
        }
    }
    int si = link_sym_find(img, entry);
    if (si < 0 || img->syms[si].sec < 0 || kex_class(&img->secs[img->syms[si].sec]) != 0 ||
        img->syms[si].off >= img->secs[img->syms[si].sec].size) {
        diag_error_c("LK010", "tatum-link", 0, "KEX entry '%s' is not in executable code", entry);
        return false;
    }
    layout->entry = img->image_base + img->secs[img->syms[si].sec].rva + img->syms[si].off;
    return true;
}

static uint32_t kex_crc32(const uint8_t *p, size_t n) {
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static bool kex_write_zeros(FILE *f, uint64_t n) {
    static const uint8_t zeros[4096] = {0};
    while (n) {
        size_t chunk = n > sizeof zeros ? sizeof zeros : (size_t)n;
        if (fwrite(zeros, 1, chunk, f) != chunk) {
            return false;
        }
        n -= chunk;
    }
    return true;
}

bool link_kex_write_file(const LinkImage *img, const LinkKexLayout *layout, const char *path) {
    uint8_t header[72] = {0};
    link_wr32(header, 0x58454B7Fu);
    link_wr16(header + 4, 2);
    link_wr16(header + 8, 1);
    link_wr16(header + 10, 1);
    link_wr32(header + 12, 0x32);
    link_wr64(header + 16, layout->entry);
    link_wr64(header + 24, 72);
    link_wr32(header + 32, (uint32_t)layout->count);
    link_wr32(header + 36, 48);
    link_wr64(header + 40, 72 + 48 * layout->count);
    link_wr32(header + 52, 24);
    link_wr64(header + 56, img->image_base);
    link_wr32(header + 64, 12);
    link_wr32(header + 68, kex_crc32(header, sizeof header));
    FILE *f = fopen_utf8(path, "wb");
    if (!f) {
        diag_error_c("LK011", path, 0, "cannot open output file");
        return false;
    }
    bool ok = fwrite(header, 1, sizeof header, f) == sizeof header;
    for (size_t i = 0; ok && i < layout->count; i++) {
        const LinkKexSegment *s = &layout->segments[i];
        uint8_t record[48] = {0};
        link_wr32(record, 1);
        link_wr32(record + 4, s->flags);
        link_wr64(record + 8, s->offset);
        link_wr64(record + 16, s->vaddr);
        link_wr64(record + 24, s->file_size);
        link_wr64(record + 32, s->mem_size);
        link_wr64(record + 40, KEX_PAGE);
        ok = fwrite(record, 1, sizeof record, f) == sizeof record;
    }
    uint64_t pos = 72 + 48 * layout->count;
    for (size_t g = 0; ok && g < layout->count; g++) {
        const LinkKexSegment *seg = &layout->segments[g];
        if (!seg->file_size) {
            continue;
        }
        ok = kex_write_zeros(f, seg->offset - pos);
        pos = seg->offset;
        /* Sections are stored in input order, so select them by their laid-out RVA. */
        while (ok && pos < seg->offset + seg->file_size) {
            const LinkOutSection *next = NULL;
            for (size_t i = 0; i < img->n_secs; i++) {
                const LinkOutSection *s = &img->secs[i];
                if (!s->bss && !s->debug && s->size && s->rva >= pos &&
                    s->rva < seg->offset + seg->file_size && (!next || s->rva < next->rva)) {
                    next = s;
                }
            }
            if (!next) {
                ok = false;
                break;
            }
            ok = kex_write_zeros(f, next->rva - pos) &&
                 fwrite(next->data, 1, next->size, f) == next->size;
            pos = (uint64_t)next->rva + next->size;
        }
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    if (!ok) {
        diag_error_c("LK011", path, 0, "cannot write output file");
    }
    return ok;
}
