#include "link_internal.h"

#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_mz.c: DOS MZ EXE 与 .COM 写出（ADR-0223 D4 / TC-312）。
 *
 * MZ：头固定 0x20 段（512 字节），镜像从 0x200 开始；各输出节按 16 字节
 * 段落对齐。SS = 镜像末段 + 1，SP = 0x1000，minalloc = 0x100，保证
 * 合成 4 KiB 栈。首批不写重定位表（e_crlc = 0）。
 * .COM：0x100 字节零前缀 + 单段数据，入口 IP = 0x100 + 入口偏移。 */

#define MZ_HEADER_PARAS 0x20u
#define MZ_HEADER_SIZE 0x200u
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
        put_zero(out, 0x100);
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

    uint8_t hdr[MZ_HEADER_SIZE];
    memset(hdr, 0, sizeof hdr);
    uint32_t image = img->size_of_image;
    uint32_t file_size = MZ_HEADER_SIZE + image;
    uint16_t cblp = (uint16_t)(file_size % 512u);
    uint16_t cp = (uint16_t)((file_size + 511u) / 512u);
    link_wr16(hdr + 0x00, 0x5A4D); /* 'MZ' */
    link_wr16(hdr + 0x02, cblp);
    link_wr16(hdr + 0x04, cp);
    link_wr16(hdr + 0x06, 0); /* 重定位项数 */
    link_wr16(hdr + 0x08, MZ_HEADER_PARAS);
    link_wr16(hdr + 0x0A, MZ_MIN_ALLOC);
    link_wr16(hdr + 0x0C, MZ_MAX_ALLOC);
    link_wr16(hdr + 0x0E, (uint16_t)ss);
    link_wr16(hdr + 0x10, MZ_STACK_BYTES);
    link_wr16(hdr + 0x12, 0); /* 校验和 */
    link_wr16(hdr + 0x14, (uint16_t)img->entry_off);
    link_wr16(hdr + 0x16, (uint16_t)(img->secs[img->entry_sec].rva / 16u));
    link_wr16(hdr + 0x18, 0x1C); /* 重定位表偏移 */
    link_wr16(hdr + 0x1A, 0);    /* 覆盖号 */

    sbuf_putn(out, (const char *)hdr, sizeof hdr);
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        size_t at = MZ_HEADER_SIZE + (size_t)s->rva;
        if (out->len < at) {
            put_zero(out, at - out->len);
        }
        put_section(out, s);
    }
    size_t end = MZ_HEADER_SIZE + (size_t)image;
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
