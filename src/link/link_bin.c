/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_bin.c：平二进制输出（ADR-0246）。
 *
 * 无 ELF/PE 头、无节表、无符号表。image_base 固定为文件起点的内存地址
 * （默认 0），文件偏移与 RVA 完全重合：非 .bss 节的 file_off == rva。
 * 节按 --section-first 列表优先、其余按 .text → .rodata/.rdata →
 * .tatum.symtab/.tatum.strtab → .data → .bss 的固定顺序排列，.bss 只占内存
 * 不写文件字节。 */

static int bin_sec_by_name(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static uint64_t bin_align_up(uint64_t v, uint32_t a) {
    if (a == 0) {
        return v;
    }
    return (v + a - 1) / a * a;
}

static void bin_put_zero(SBuf *out, size_t n) {
    static const char zeros[16] = {0};
    while (n > 0) {
        size_t k = n > sizeof zeros ? sizeof zeros : n;
        sbuf_putn(out, zeros, k);
        n -= k;
    }
}

/* 收集要写出的节下标（按布局顺序）；空节不占空间、不写出。 */
static size_t bin_collect(const LinkImage *img, size_t *order) {
    static const char *const fixed[] = {".text",         ".rodata", ".rdata", ".tatum.symtab",
                                        ".tatum.strtab", ".data",   ".bss"};
    bool *used = (bool *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *used);
    memset(used, 0, (img->n_secs ? img->n_secs : 1) * sizeof *used);
    size_t n = 0;
    /* 1. --section-first 列表，按命令行顺序，置于所有固定节之前。 */
    for (size_t f = 0; f < img->n_section_first; f++) {
        for (size_t i = 0; i < img->n_secs; i++) {
            if (!used[i] && img->secs[i].size > 0 &&
                strcmp(img->secs[i].name, img->section_first[f]) == 0) {
                order[n++] = i;
                used[i] = true;
            }
        }
    }
    /* 2. 固定四节折叠顺序（.rodata 与 .rdata 二选一，都列出无副作用）。 */
    for (size_t f = 0; f < sizeof fixed / sizeof fixed[0]; f++) {
        for (size_t i = 0; i < img->n_secs; i++) {
            if (!used[i] && img->secs[i].size > 0 && strcmp(img->secs[i].name, fixed[f]) == 0) {
                order[n++] = i;
                used[i] = true;
            }
        }
    }
    /* 3. --keep-section 列表，按命令行顺序置于其余兜底节之前（ADR-0279 D5）。 */
    for (size_t f = 0; f < img->n_keep_section; f++) {
        for (size_t i = 0; i < img->n_secs; i++) {
            if (!used[i] && img->secs[i].size > 0 &&
                strcmp(img->secs[i].name, img->keep_section[f]) == 0) {
                order[n++] = i;
                used[i] = true;
            }
        }
    }
    /* 4. 其余非空节，按出现顺序兜底。 */
    for (size_t i = 0; i < img->n_secs; i++) {
        if (!used[i] && img->secs[i].size > 0) {
            order[n++] = i;
            used[i] = true;
        }
    }
    free(used);
    return n;
}

bool link_bin_layout(LinkImage *img, const char *entry) {
    if (img->script_mode) {
        return link_script_bin_layout(img, entry);
    }
    if (!link_keep_validate_stems(img)) {
        return false;
    }
    /* --section-first 名字必须命中某个输入节，否则响亮报错（ADR-0246 D4）。 */
    for (size_t f = 0; f < img->n_section_first; f++) {
        if (bin_sec_by_name(img, img->section_first[f]) < 0) {
            diag_error_c("LK009", "tatum-link", 0,
                         "section '%s' requested by --section-first not found",
                         img->section_first[f]);
            return false;
        }
    }
    size_t *order = (size_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *order);
    size_t n = bin_collect(img, order);
    img->size_of_headers = 0;
    uint64_t cursor = 0;
    for (size_t k = 0; k < n; k++) {
        LinkOutSection *s = &img->secs[order[k]];
        uint64_t rva = bin_align_up(cursor, s->align);
        if (rva > 0xFFFFFFFFull || rva + s->size > 0xFFFFFFFFull) {
            diag_error_c("LK008", "tatum-link", 0, "image layout overflows 32 bits");
            free(order);
            return false;
        }
        s->rva = (uint32_t)rva;
        if (s->bss) {
            s->file_off = 0;
            s->raw_size = 0;
        } else {
            s->file_off = (uint32_t)rva;
            s->raw_size = (uint32_t)s->size;
        }
        cursor = rva + s->size;
    }
    img->size_of_image = (uint32_t)cursor;
    /* 绝对地址不得超过目标位宽（ADR-0240 D1）。 */
    uint64_t limit = img->bits == 32 ? 0xFFFFFFFFull : UINT64_MAX;
    if (img->image_base > limit - img->size_of_image) {
        diag_error_c("LK008", "tatum-link", 0, "image address overflows %u bits", img->bits);
        free(order);
        return false;
    }
    /* 布局后合并 reflect 元数据并解析边界符号（ADR-0251 / ADR-0245）；binary 恒为静态链接。 */
    if (!link_tatum_merge(img)) {
        free(order);
        return false;
    }
    link_synth_resolve(img);
    if (entry) {
        int si = link_sym_find(img, entry);
        if (si < 0 || img->syms[si].sec < 0) {
            diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined", entry);
            free(order);
            return false;
        }
        const LinkSym *s = &img->syms[si];
        uint64_t rva = (uint64_t)img->secs[s->sec].rva + s->off;
        if (rva > 0xFFFFFFFFull) {
            diag_error_c("LK008", "tatum-link", 0, "entry address overflows");
            free(order);
            return false;
        }
        img->entry_rva = (uint32_t)rva;
    }
    free(order);
    return true;
}

bool link_bin_build(const LinkImage *img, SBuf *out) {
    if (img->script_mode) {
        return link_script_bin_build(img, out);
    }
    size_t *order = (size_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *order);
    size_t n = bin_collect(img, order);
    uint32_t written = 0;
    for (size_t k = 0; k < n; k++) {
        LinkOutSection *s = &img->secs[order[k]];
        if (s->bss) {
            continue; /* .bss 只占内存，不写文件字节（ADR-0246 D3）。 */
        }
        if (s->file_off > written) {
            bin_put_zero(out, (size_t)(s->file_off - written));
        }
        sbuf_putn(out, (const char *)s->data, s->size);
        written = s->file_off + (uint32_t)s->size;
    }
    free(order);
    return true;
}

bool link_bin_write_file(const LinkImage *img, const char *path) {
    SBuf out;
    sbuf_init(&out);
    if (!link_bin_build(img, &out)) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot build binary image");
        return false;
    }
    FILE *f = fopen_utf8(path, "wb");
    if (!f) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot open output file");
        return false;
    }
    size_t written = fwrite(out.data, 1, out.len, f);
    bool ok = written == out.len;
    if (fclose(f) != 0) {
        ok = false;
    }
    sbuf_free(&out);
    if (!ok) {
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot write output file");
        return false;
    }
    return true;
}
