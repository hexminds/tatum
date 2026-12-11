#include "link_internal.h"

#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_mz.c: DOS MZ EXE 与 .COM 写出（ADR-0223 D4 / D8 / TC-312）。
 *
 * MZ：头至少 0x20 段（512 字节），重定位表从 0x1C 起；表超出 0x200 字节
 * 时按 paragraph 扩展头，镜像随头后移。各输出节按 16 字节段落对齐。
 * SS = 镜像末段 + 1，SP = 0x1000，minalloc = 0x100，保证合成 4 KiB 栈。
 * 段基址修正（LINK_R_SEG16）写进头内的重定位表：每项 {段内偏移, 段号}。
 * .COM：0x100 字节零前缀 + 单段数据，入口 IP = 0x100 + 入口偏移。 */

#define MZ_HEADER_MIN_PARAS 0x20u
#define MZ_RELOC_OFF 0x1Cu
#define MZ_STACK_BYTES 0x1000u
#define MZ_MIN_ALLOC 0x0100u
#define MZ_MAX_ALLOC 0xFFFFu

static void put_zero(SBuf *out, size_t n) {
    static const char zeros[64] = {0};
    while (n > 0) {
        size_t k = n < sizeof zeros ? n : sizeof zeros;
        sbuf_putn(out, zeros, k);
        n -= k;
    }
}

static void put_section(SBuf *out, const LinkOutSection *s) {
    if (s->size == 0) {
        return;
    }
    if (s->data) {
        sbuf_putn(out, (const char *)s->data, s->size);
    } else {
        put_zero(out, s->size);
    }
}

static size_t mz_reloc_count(const LinkImage *img) {
    size_t n = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            if (s->relocs[r].kind == LINK_R_SEG16 ||
                s->relocs[r].kind == LINK_R_FAR16) {
                n++;
            }
        }
    }
    return n;
}

bool link_mz_build(const LinkImage *img, bool com, SBuf *out) {
    if (!img || !out || img->bits != 16) {
        return false;
    }
    if (com) {
        if (img->n_secs != 1) {
            diag_error_c("LK028", "tatum-link", 0,
                         ".COM output requires exactly one section");
            return false;
        }
        if (img->size_of_image > 0xFF00u) {
            diag_error_c("LK028", "tatum-link", 0,
                         ".COM image exceeds 64 KiB");
            return false;
        }
        /* .COM 文件本身就是装入映像：DOS 把它装到 PSP:0x100，文件里
         * 不能再自带 0x100 前缀（ADR-0223 D4 勘误）。 */
        put_section(out, &img->secs[0]);
        return true;
    }

    if (img->entry_sec < 0 || (size_t)img->entry_sec >= img->n_secs) {
        diag_error_c("LK027", "tatum-link", 0, "MZ entry section is invalid");
        return false;
    }
    uint32_t ss = (img->size_of_image + 15u) / 16u;
    if (ss > 0xFFFFu) {
        diag_error_c("LK027", "tatum-link", 0, "MZ stack segment is out of range");
        return false;
    }

    size_t n_rel = mz_reloc_count(img);
    size_t table_end = MZ_RELOC_OFF + 4u * n_rel;
    uint32_t hdr_paras = MZ_HEADER_MIN_PARAS;
    if (table_end > (size_t)hdr_paras * 16u) {
        hdr_paras = (uint32_t)((table_end + 15u) / 16u);
        if (hdr_paras > 0xFFFFu) {
            diag_error_c("LK027", "tatum-link", 0,
                         "MZ relocation table is too large");
            return false;
        }
    }
    uint32_t hdr_size = hdr_paras * 16u;

    uint8_t *hdr = (uint8_t *)calloc(1, hdr_size);
    if (!hdr) {
        diag_error_c("LK027", "tatum-link", 0, "cannot allocate the MZ header");
        return false;
    }
    uint32_t image = img->size_of_image;
    uint32_t file_size = hdr_size + image;
    link_wr16(hdr + 0x00, 0x5A4D); /* 'MZ' */
    link_wr16(hdr + 0x02, (uint16_t)(file_size % 512u));
    link_wr16(hdr + 0x04, (uint16_t)((file_size + 511u) / 512u));
    link_wr16(hdr + 0x06, (uint16_t)n_rel); /* 重定位项数 */
    link_wr16(hdr + 0x08, (uint16_t)hdr_paras);
    link_wr16(hdr + 0x0A, MZ_MIN_ALLOC);
    link_wr16(hdr + 0x0C, MZ_MAX_ALLOC);
    link_wr16(hdr + 0x0E, (uint16_t)ss);
    link_wr16(hdr + 0x10, MZ_STACK_BYTES);
    link_wr16(hdr + 0x12, 0); /* 校验和 */
    link_wr16(hdr + 0x14, (uint16_t)img->entry_off);
    link_wr16(hdr + 0x16, (uint16_t)(img->secs[img->entry_sec].rva / 16u));
    link_wr16(hdr + 0x18, MZ_RELOC_OFF);
    link_wr16(hdr + 0x1A, 0); /* 覆盖号 */

    size_t at = MZ_RELOC_OFF;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            /* 段基址修正：字段在 rel->offset；16:16 远指针的选择子半条
             * 在偏移字段之后（ADR-0229 D5），装入段由 DOS 加到选择子。 */
            if (s->relocs[r].kind != LINK_R_SEG16 &&
                s->relocs[r].kind != LINK_R_FAR16) {
                continue;
            }
            uint32_t at_off = s->relocs[r].offset +
                              (s->relocs[r].kind == LINK_R_FAR16 ? 2u : 0u);
            link_wr16(hdr + at, (uint16_t)at_off);
            link_wr16(hdr + at + 2, (uint16_t)(s->rva / 16u));
            at += 4;
        }
    }

    sbuf_putn(out, (const char *)hdr, hdr_size);
    free(hdr);
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        size_t sec_at = hdr_size + (size_t)s->rva;
        if (out->len < sec_at) {
            put_zero(out, sec_at - out->len);
        }
        put_section(out, s);
    }
    size_t end = hdr_size + (size_t)image;
    if (out->len < end) {
        put_zero(out, end - out->len);
    }
    return true;
}

bool link_mz_write_file(const LinkImage *img, bool com, const char *path) {
    SBuf out;
    sbuf_init(&out);
    if (!link_mz_build(img, com, &out)) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0,
                     "cannot build MZ image");
        return false;
    }
    FILE *f = fopen(path, "wb");
    if (!f) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0,
                     "cannot open output file");
        return false;
    }
    size_t written = fwrite(out.data, 1, out.len, f);
    bool ok = written == out.len;
    if (fclose(f) != 0) {
        ok = false;
    }
    sbuf_free(&out);
    if (!ok) {
        diag_error_c("LK011", path ? path : "tatum-link", 0,
                     "cannot write output file");
        return false;
    }
    return true;
}
