/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ar_internal.h"

#include "alloc.h"
#include "diag.h"
#include "objfmt/objfmt.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ar_lib.c: Microsoft Library 归档写出与读取（ADR-0226 D3/D4/D6）。
 *
 * 写出两个链接成员（大端/小端）、可选长名表与普通成员；时间、uid、
 * gid、权限固定为 0，成员顺序即命令行顺序，保证逐字节可复现。 */

#define AR_HDR_SIZE 60

static bool ar_bad_archive(const char *file, const char *what) {
    diag_error_c("AR004", file ? file : "tatum-ar", 0, "%s", what);
    return false;
}

static bool ar_bad_build(const char *what) {
    diag_error_c("AR003", "tatum-ar", 0, "%s", what);
    return false;
}

/* ---- 写出 ---------------------------------------------------------- */

static size_t ar_pad(size_t n) { return n & 1u; }

static bool ar_put_decimal10(char *dst, size_t size) {
    char tmp[24];
    int n = snprintf(tmp, sizeof tmp, "%zu", size);
    if (n < 0 || n > 10) {
        return false;
    }
    memcpy(dst, tmp, (size_t)n);
    return true;
}

/* 写 60 字节成员头：field 已含 `/` 或 `//` 等完整 16 字节名字段内容。 */
static bool ar_write_header_raw(SBuf *out, const char *field, size_t size) {
    char h[AR_HDR_SIZE];
    memset(h, ' ', sizeof h);
    size_t nl = strlen(field);
    if (nl > 16) {
        return ar_bad_build("archive member name is too long");
    }
    memcpy(h, field, nl);
    if (!ar_put_decimal10(h + 48, size)) {
        return ar_bad_build("archive member size is too large");
    }
    h[58] = '`';
    h[59] = '\n';
    sbuf_putn(out, h, sizeof h);
    return true;
}

static bool ar_write_header(SBuf *out, const char *name, size_t size) {
    return ar_write_header_raw(out, name, size);
}

static void ar_put_u32be(SBuf *out, uint32_t v) {
    char b[4];
    b[0] = (char)(v >> 24);
    b[1] = (char)(v >> 16);
    b[2] = (char)(v >> 8);
    b[3] = (char)v;
    sbuf_putn(out, b, 4);
}

typedef struct {
    const char *name;
    size_t member;
} ArSymRef;

/* 跨成员同名（AR005）与重复符号（AR006）：先判，后写。 */
static bool ar_check_members(ArMember *members, size_t n_members) {
    for (size_t i = 0; i < n_members; i++) {
        for (size_t j = i + 1; j < n_members; j++) {
            if (strcmp(members[i].name, members[j].name) == 0) {
                diag_error_c("AR005", "tatum-ar", 0, "duplicate archive member name '%s'",
                             members[i].name);
                return false;
            }
        }
    }
    for (size_t i = 0; i < n_members; i++) {
        for (size_t j = 0; j < members[i].n_syms; j++) {
            for (size_t k = 0; k < i; k++) {
                for (size_t l = 0; l < members[k].n_syms; l++) {
                    if (strcmp(members[i].syms[j], members[k].syms[l]) == 0) {
                        diag_error_c("AR006", "tatum-ar", 0,
                                     "public symbol '%s' is defined by both '%s' and '%s'",
                                     members[i].syms[j], members[k].name, members[i].name);
                        return false;
                    }
                }
            }
        }
    }
    if (n_members > 0xFFFFu) {
        return ar_bad_build("too many archive members");
    }
    return true;
}

bool ar_lib_build_ms(ArMember *members, size_t n_members, uint8_t **out_buf, size_t *out_len) {
    if (!ar_check_members(members, n_members)) {
        return false;
    }
    size_t n_syms = 0;
    size_t name_bytes = 0;
    for (size_t i = 0; i < n_members; i++) {
        n_syms += members[i].n_syms;
        for (size_t j = 0; j < members[i].n_syms; j++) {
            name_bytes += strlen(members[i].syms[j]) + 1;
        }
    }

    ArSymRef *refs = (ArSymRef *)tatum_xmalloc((n_syms ? n_syms : 1) * sizeof *refs);
    size_t ri = 0;
    for (size_t i = 0; i < n_members; i++) {
        for (size_t j = 0; j < members[i].n_syms; j++) {
            refs[ri].name = members[i].syms[j];
            refs[ri].member = i;
            ri++;
        }
    }

    size_t first_len = 4 + 4 * n_syms + name_bytes;
    size_t second_len = 4 + 4 * n_members + 4 + 2 * n_syms + name_bytes;

    size_t *long_off = (size_t *)tatum_xmalloc((n_members ? n_members : 1) * sizeof *long_off);
    size_t long_len = 0;
    for (size_t i = 0; i < n_members; i++) {
        if (strlen(members[i].name) > 15) {
            long_off[i] = long_len;
            long_len += strlen(members[i].name) + 1;
        } else {
            long_off[i] = (size_t)-1;
        }
    }

    size_t member_hdr_off_size = n_members ? n_members : 1;
    size_t *member_off = (size_t *)tatum_xmalloc(member_hdr_off_size * sizeof *member_off);

    size_t pos = 8;
    pos += AR_HDR_SIZE + first_len + ar_pad(first_len);
    pos += AR_HDR_SIZE + second_len + ar_pad(second_len);
    if (long_len) {
        pos += AR_HDR_SIZE + long_len + ar_pad(long_len);
    }
    for (size_t i = 0; i < n_members; i++) {
        member_off[i] = pos;
        pos += AR_HDR_SIZE + members[i].len + ar_pad(members[i].len);
    }
    if (pos > 0xFFFFFFFFu) {
        free(refs);
        free(long_off);
        free(member_off);
        return ar_bad_build("archive is larger than 4 GiB");
    }

    SBuf out;
    sbuf_init(&out);
    sbuf_putn(&out, "!<arch>\n", 8);

    if (!ar_write_header(&out, "/", first_len)) {
        sbuf_free(&out);
        free(refs);
        free(long_off);
        free(member_off);
        return false;
    }
    ar_put_u32be(&out, (uint32_t)n_syms);
    for (size_t i = 0; i < n_syms; i++) {
        ar_put_u32be(&out, (uint32_t)member_off[refs[i].member]);
    }
    for (size_t i = 0; i < n_syms; i++) {
        sbuf_putn(&out, refs[i].name, strlen(refs[i].name) + 1);
    }
    if (ar_pad(first_len)) {
        sbuf_putc(&out, '\n');
    }

    if (!ar_write_header(&out, "/", second_len)) {
        sbuf_free(&out);
        free(refs);
        free(long_off);
        free(member_off);
        return false;
    }
    objfmt_put_u32(&out, (uint32_t)n_members);
    for (size_t i = 0; i < n_members; i++) {
        objfmt_put_u32(&out, (uint32_t)member_off[i]);
    }
    objfmt_put_u32(&out, (uint32_t)n_syms);
    for (size_t i = 0; i < n_syms; i++) {
        objfmt_put_u16(&out, (uint16_t)(refs[i].member + 1));
    }
    for (size_t i = 0; i < n_syms; i++) {
        sbuf_putn(&out, refs[i].name, strlen(refs[i].name) + 1);
    }
    if (ar_pad(second_len)) {
        sbuf_putc(&out, '\n');
    }

    if (long_len) {
        if (!ar_write_header(&out, "//", long_len)) {
            sbuf_free(&out);
            free(refs);
            free(long_off);
            free(member_off);
            return false;
        }
        for (size_t i = 0; i < n_members; i++) {
            if (long_off[i] != (size_t)-1) {
                sbuf_putn(&out, members[i].name, strlen(members[i].name) + 1);
            }
        }
        if (ar_pad(long_len)) {
            sbuf_putc(&out, '\n');
        }
    }

    for (size_t i = 0; i < n_members; i++) {
        char field[32];
        const char *name = members[i].name;
        if (long_off[i] != (size_t)-1) {
            snprintf(field, sizeof field, "/%zu", long_off[i]);
            name = field;
        }
        if (!ar_write_header(&out, name, members[i].len)) {
            sbuf_free(&out);
            free(refs);
            free(long_off);
            free(member_off);
            return false;
        }
        if (members[i].len) {
            sbuf_putn(&out, (const char *)members[i].data, members[i].len);
        }
        if (ar_pad(members[i].len)) {
            sbuf_putc(&out, '\n');
        }
    }

    free(refs);
    free(long_off);
    free(member_off);
    *out_len = out.len;
    *out_buf = (uint8_t *)sbuf_steal(&out);
    return true;
}

/* GNU/SVR4 布局（ADR-0248 D2）：单个 `/` 符号索引（大端）、`//` 长名表
 * （条目 `name/\n`）、成员字段 `name/` 或 `/offset`。 */
static bool ar_lib_build_gnu(ArMember *members, size_t n_members, uint8_t **out_buf,
                             size_t *out_len) {
    if (!ar_check_members(members, n_members)) {
        return false;
    }
    size_t n_syms = 0;
    size_t name_bytes = 0;
    for (size_t i = 0; i < n_members; i++) {
        n_syms += members[i].n_syms;
        for (size_t j = 0; j < members[i].n_syms; j++) {
            name_bytes += strlen(members[i].syms[j]) + 1;
        }
    }

    ArSymRef *refs = (ArSymRef *)tatum_xmalloc((n_syms ? n_syms : 1) * sizeof *refs);
    size_t ri = 0;
    for (size_t i = 0; i < n_members; i++) {
        for (size_t j = 0; j < members[i].n_syms; j++) {
            refs[ri].name = members[i].syms[j];
            refs[ri].member = i;
            ri++;
        }
    }

    size_t first_len = 4 + 4 * n_syms + name_bytes;

    size_t *long_off = (size_t *)tatum_xmalloc((n_members ? n_members : 1) * sizeof *long_off);
    size_t long_len = 0;
    for (size_t i = 0; i < n_members; i++) {
        size_t nl = strlen(members[i].name);
        if (nl > 15) {
            long_off[i] = long_len;
            long_len += nl + 2; /* `name/\n` */
        } else {
            long_off[i] = (size_t)-1;
        }
    }

    size_t *member_off = (size_t *)tatum_xmalloc((n_members ? n_members : 1) * sizeof *member_off);
    size_t pos = 8;
    pos += AR_HDR_SIZE + first_len + ar_pad(first_len);
    if (long_len) {
        pos += AR_HDR_SIZE + long_len + ar_pad(long_len);
    }
    for (size_t i = 0; i < n_members; i++) {
        member_off[i] = pos;
        pos += AR_HDR_SIZE + members[i].len + ar_pad(members[i].len);
    }
    if (pos > 0xFFFFFFFFu) {
        free(refs);
        free(long_off);
        free(member_off);
        return ar_bad_build("archive is larger than 4 GiB");
    }

    SBuf out;
    sbuf_init(&out);
    sbuf_putn(&out, "!<arch>\n", 8);

    if (!ar_write_header(&out, "/", first_len)) {
        sbuf_free(&out);
        free(refs);
        free(long_off);
        free(member_off);
        return false;
    }
    ar_put_u32be(&out, (uint32_t)n_syms);
    for (size_t i = 0; i < n_syms; i++) {
        ar_put_u32be(&out, (uint32_t)member_off[refs[i].member]);
    }
    for (size_t i = 0; i < n_syms; i++) {
        sbuf_putn(&out, refs[i].name, strlen(refs[i].name) + 1);
    }
    if (ar_pad(first_len)) {
        sbuf_putc(&out, '\n');
    }

    if (long_len) {
        if (!ar_write_header(&out, "//", long_len)) {
            sbuf_free(&out);
            free(refs);
            free(long_off);
            free(member_off);
            return false;
        }
        for (size_t i = 0; i < n_members; i++) {
            if (long_off[i] != (size_t)-1) {
                sbuf_putn(&out, members[i].name, strlen(members[i].name));
                sbuf_putn(&out, "/\n", 2);
            }
        }
        if (ar_pad(long_len)) {
            sbuf_putc(&out, '\n');
        }
    }

    for (size_t i = 0; i < n_members; i++) {
        char field[32];
        if (long_off[i] != (size_t)-1) {
            snprintf(field, sizeof field, "/%zu", long_off[i]);
            if (strlen(field) > 16) {
                sbuf_free(&out);
                free(refs);
                free(long_off);
                free(member_off);
                return ar_bad_build("archive long-name table offset is too large");
            }
        } else {
            snprintf(field, sizeof field, "%s/", members[i].name);
        }
        if (!ar_write_header_raw(&out, field, members[i].len)) {
            sbuf_free(&out);
            free(refs);
            free(long_off);
            free(member_off);
            return false;
        }
        if (members[i].len) {
            sbuf_putn(&out, (const char *)members[i].data, members[i].len);
        }
        if (ar_pad(members[i].len)) {
            sbuf_putc(&out, '\n');
        }
    }

    free(refs);
    free(long_off);
    free(member_off);
    *out_len = out.len;
    *out_buf = (uint8_t *)sbuf_steal(&out);
    return true;
}

/* ---- Darwin/BSD 布局（ADR-0283 D7） ---- */

static void ar_put_u32le(SBuf *out, uint32_t v) {
    char b[4];
    b[0] = (char)v;
    b[1] = (char)(v >> 8);
    b[2] = (char)(v >> 16);
    b[3] = (char)(v >> 24);
    sbuf_putn(out, b, 4);
}

static bool ar_write_header_bsd(SBuf *out, const char *field, size_t size) {
    char h[AR_HDR_SIZE];
    memset(h, ' ', sizeof h);
    size_t nl = strlen(field);
    if (nl > 16) {
        return ar_bad_build("archive member name is too long");
    }
    memcpy(h, field, nl);
    h[16] = '0'; /* mtime, uid, gid and mode are fixed at 0 for reproducibility */
    h[28] = '0';
    h[34] = '0';
    h[40] = '0';
    if (!ar_put_decimal10(h + 48, size)) {
        return ar_bad_build("archive member size is too large");
    }
    h[58] = '`';
    h[59] = '\n';
    sbuf_putn(out, h, sizeof h);
    return true;
}

static int ar_symref_cmp(const void *a, const void *b) {
    const ArSymRef *x = (const ArSymRef *)a;
    const ArSymRef *y = (const ArSymRef *)b;
    return strcmp(x->name, y->name);
}

static bool ar_lib_build_bsd(ArMember *members, size_t n_members, uint8_t **out_buf,
                             size_t *out_len) {
    if (!ar_check_members(members, n_members)) {
        return false;
    }
    size_t n_syms = 0;
    size_t strtab_len = 0;
    for (size_t i = 0; i < n_members; i++) {
        n_syms += members[i].n_syms;
        for (size_t j = 0; j < members[i].n_syms; j++) {
            strtab_len += strlen(members[i].syms[j]) + 1;
        }
    }
    ArSymRef *refs = (ArSymRef *)tatum_xmalloc((n_syms ? n_syms : 1) * sizeof *refs);
    size_t ri = 0;
    for (size_t i = 0; i < n_members; i++) {
        for (size_t j = 0; j < members[i].n_syms; j++) {
            refs[ri].name = members[i].syms[j];
            refs[ri].member = i;
            ri++;
        }
    }
    qsort(refs, n_syms, sizeof *refs, ar_symref_cmp);

    char *strtab = (char *)tatum_xmalloc(strtab_len ? strtab_len : 1);
    uint32_t *strx = (uint32_t *)tatum_xmalloc((n_syms ? n_syms : 1) * sizeof *strx);
    size_t sp = 0;
    for (size_t i = 0; i < n_syms; i++) {
        strx[i] = (uint32_t)sp;
        size_t nl = strlen(refs[i].name) + 1;
        memcpy(strtab + sp, refs[i].name, nl);
        sp += nl;
    }
    size_t index_len = 4 + 8 * n_syms + 4 + strtab_len;

    /* 先算每个成员的头部偏移（成员头起点按 8 字节对齐）。 */
    size_t *member_off = (size_t *)tatum_xmalloc((n_members ? n_members : 1) * sizeof *member_off);
    size_t pos = 8 + AR_HDR_SIZE + index_len;
    pos += (8 - (pos % 8)) % 8;
    for (size_t i = 0; i < n_members; i++) {
        member_off[i] = pos;
        size_t nl = strlen(members[i].name);
        size_t stored = nl <= 16 ? members[i].len : nl + members[i].len;
        pos += AR_HDR_SIZE + stored;
        pos += (8 - (pos % 8)) % 8;
    }
    if (pos > 0xFFFFFFFFu) {
        free(refs);
        free(strtab);
        free(strx);
        free(member_off);
        return ar_bad_build("archive is larger than 4 GiB");
    }

    SBuf out;
    sbuf_init(&out);
    sbuf_putn(&out, "!<arch>\n", 8);
    if (!ar_write_header_bsd(&out, "__.SYMDEF SORTED", index_len)) {
        goto fail;
    }
    ar_put_u32le(&out, (uint32_t)(8 * n_syms));
    for (size_t i = 0; i < n_syms; i++) {
        ar_put_u32le(&out, strx[i]);
        ar_put_u32le(&out, (uint32_t)member_off[refs[i].member]);
    }
    ar_put_u32le(&out, (uint32_t)strtab_len);
    if (strtab_len) {
        sbuf_putn(&out, strtab, strtab_len);
    }
    while (out.len % 8 != 0) {
        sbuf_putc(&out, '\n');
    }

    for (size_t i = 0; i < n_members; i++) {
        size_t nl = strlen(members[i].name);
        char field[32];
        if (nl <= 16) {
            memcpy(field, members[i].name, nl);
            field[nl] = '\0';
            if (!ar_write_header_bsd(&out, field, members[i].len)) {
                goto fail;
            }
        } else {
            snprintf(field, sizeof field, "#1/%zu", nl);
            if (!ar_write_header_bsd(&out, field, nl + members[i].len)) {
                goto fail;
            }
            sbuf_putn(&out, members[i].name, nl);
        }
        if (members[i].len) {
            sbuf_putn(&out, (const char *)members[i].data, members[i].len);
        }
        while (out.len % 8 != 0) {
            sbuf_putc(&out, '\n');
        }
    }

    free(refs);
    free(strtab);
    free(strx);
    free(member_off);
    *out_len = out.len;
    *out_buf = (uint8_t *)sbuf_steal(&out);
    return true;

fail:
    sbuf_free(&out);
    free(refs);
    free(strtab);
    free(strx);
    free(member_off);
    return false;
}

bool ar_lib_build(ArMember *members, size_t n_members, ArKind kind, uint8_t **out,
                  size_t *out_len) {
    if (kind == AR_KIND_ELF) {
        return ar_lib_build_gnu(members, n_members, out, out_len);
    }
    if (kind == AR_KIND_MACHO) {
        return ar_lib_build_bsd(members, n_members, out, out_len);
    }
    return ar_lib_build_ms(members, n_members, out, out_len);
}

/* ---- 读取 ---------------------------------------------------------- */

static bool ar_add_entry(ArArchive *a, char *name, const uint8_t *data, size_t len) {
    if (a->n_entries == a->cap_entries) {
        size_t cap = a->cap_entries ? a->cap_entries * 2 : 8;
        a->entries = (ArEntry *)tatum_xrealloc(a->entries, cap * sizeof *a->entries);
        a->cap_entries = cap;
    }
    ArEntry *e = &a->entries[a->n_entries++];
    e->name = name;
    e->data = data;
    e->len = len;
    return true;
}

bool ar_member_name_safe(const char *name) {
    if (!name || !name[0]) {
        return false;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return false;
    }
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') {
            return false;
        }
    }
    return true;
}

static bool ar_parse_num(const uint8_t *h, unsigned *out) {
    unsigned v = 0;
    int nd = 0;
    for (int i = 48; i < 58; i++) {
        if (h[i] == ' ') {
            continue;
        }
        if (h[i] < '0' || h[i] > '9') {
            return false;
        }
        v = v * 10 + (unsigned)(h[i] - '0');
        if (v > 0x7FFFFFFFu) {
            return false;
        }
        nd++;
    }
    if (nd == 0) {
        return false;
    }
    *out = v;
    return true;
}

/* 解析 `/` 与 `//` 之外成员的 16 字节名字段：裁剪尾随空格与 GNU 风格
 * 尾 `/`。长名引用 `/数字` 留到长名表已知后再解析。 */
static char *ar_field_name(const uint8_t *h, const char *file) {
    char raw[17];
    memcpy(raw, h, 16);
    raw[16] = '\0';
    size_t rn = strlen(raw);
    while (rn > 0 && raw[rn - 1] == ' ') {
        raw[--rn] = '\0';
    }
    if (rn > 1 && raw[rn - 1] == '/') {
        raw[--rn] = '\0';
    }
    if (rn == 0) {
        ar_bad_archive(file, "empty archive member name");
        return NULL;
    }
    return str_dup(raw);
}

static bool ar_resolve_long_names(ArArchive *a, const uint8_t *longdata, size_t longlen,
                                  const char *file) {
    for (size_t i = 0; i < a->n_entries; i++) {
        ArEntry *e = &a->entries[i];
        if (e->name[0] != '/' || e->name[1] < '0' || e->name[1] > '9') {
            continue;
        }
        size_t off = 0;
        for (const char *p = e->name + 1; *p; p++) {
            if (*p < '0' || *p > '9') {
                return ar_bad_archive(file, "invalid archive long name reference");
            }
            off = off * 10 + (size_t)(*p - '0');
            if (off > longlen) {
                return ar_bad_archive(file, "archive long name offset is out of range");
            }
        }
        if (!longdata || off >= longlen) {
            return ar_bad_archive(file, "archive long name table is missing");
        }
        const char *name = (const char *)longdata + off;
        size_t max = longlen - off;
        size_t n = 0;
        while (n < max) {
            if (name[n] == '\0') {
                break;
            }
            if (name[n] == '/' && n + 1 < max && name[n + 1] == '\n') {
                break;
            }
            n++;
        }
        if (n == max) {
            return ar_bad_archive(file, "truncated archive long name");
        }
        char *copy = str_dup_n(name, n);
        free(e->name);
        e->name = copy;
    }
    return true;
}

bool ar_lib_parse_mem(const char *name, const uint8_t *data, size_t len, ArArchive *out) {
    const char *file = name ? name : "tatum-ar";
    memset(out, 0, sizeof *out);
    if (len < 8 || memcmp(data, "!<arch>\n", 8) != 0) {
        return ar_bad_archive(file, "not an archive");
    }
    out->buf = (uint8_t *)tatum_xmalloc(len ? len : 1);
    memcpy(out->buf, data, len);
    out->size = len;

    const uint8_t *longdata = NULL;
    size_t longlen = 0;
    size_t n_slash = 0;
    bool bsd = false;
    size_t pos = 8;
    while (pos < out->size) {
        if (out->size - pos < AR_HDR_SIZE) {
            return ar_bad_archive(file, "truncated archive member header");
        }
        const uint8_t *h = out->buf + pos;
        if (h[58] != '`' || h[59] != '\n') {
            return ar_bad_archive(file, "invalid archive member header");
        }
        unsigned msize = 0;
        if (!ar_parse_num(h, &msize)) {
            return ar_bad_archive(file, "invalid archive member size");
        }
        if ((size_t)msize > out->size - pos - AR_HDR_SIZE) {
            return ar_bad_archive(file, "archive member exceeds file size");
        }
        const uint8_t *mdata = out->buf + pos + AR_HDR_SIZE;

        char raw[17];
        memcpy(raw, h, 16);
        raw[16] = '\0';
        size_t rn = strlen(raw);
        while (rn > 0 && raw[rn - 1] == ' ') {
            raw[--rn] = '\0';
        }
        if (strcmp(raw, "/") == 0) {
            /* 链接成员：内容不对外暴露；个数决定容器布局（ADR-0248 D3）。 */
            n_slash++;
        } else if (strcmp(raw, "//") == 0) {
            longdata = mdata;
            longlen = msize;
        } else if (strncmp(raw, "#1/", 3) == 0) {
            /* Darwin/BSD 长名：名字字节前置在成员数据前（ADR-0283 D7）。 */
            if (raw[3] < '0' || raw[3] > '9') {
                return ar_bad_archive(file, "invalid BSD archive long name length");
            }
            size_t nlen = 0;
            for (const char *q = raw + 3; *q; q++) {
                if (*q < '0' || *q > '9') {
                    return ar_bad_archive(file, "invalid BSD archive long name length");
                }
                nlen = nlen * 10 + (size_t)(*q - '0');
                if (nlen > msize) {
                    return ar_bad_archive(file, "BSD archive long name exceeds member size");
                }
            }
            if (nlen == 0 || nlen > msize) {
                return ar_bad_archive(file, "invalid BSD archive long name length");
            }
            bsd = true;
            size_t nl = 0;
            while (nl < nlen && mdata[nl] != '\0') {
                nl++;
            }
            if (nl == 0) {
                return ar_bad_archive(file, "empty archive member name");
            }
            char *mname = str_dup_n((const char *)mdata, nl);
            if (strcmp(mname, "__.SYMDEF") == 0 || strcmp(mname, "__.SYMDEF SORTED") == 0) {
                free(mname);
            } else if (!ar_add_entry(out, mname, mdata + nlen, msize - nlen)) {
                free(mname);
                return false;
            }
        } else if (strcmp(raw, "__.SYMDEF") == 0 || strcmp(raw, "__.SYMDEF SORTED") == 0) {
            bsd = true; /* BSD 符号索引成员：对 t/x 隐藏 */
        } else {
            char *mname = ar_field_name(h, file);
            if (!mname || !ar_add_entry(out, mname, mdata, msize)) {
                free(mname);
                return false;
            }
        }

        /* 成员间填充：兼容 2 字节（GNU/MS）与 8 字节（Darwin/BSD）对齐。 */
        size_t next = pos + AR_HDR_SIZE + (size_t)msize;
        if (next == out->size) {
            pos = next;
            break;
        }
        if (out->size - next <= 7) {
            bool only_pad = true;
            for (size_t k = next; k < out->size; k++) {
                if (out->buf[k] != '\n' && out->buf[k] != '\0') {
                    only_pad = false;
                    break;
                }
            }
            if (only_pad) {
                pos = out->size;
                break;
            }
        }
        size_t found = (size_t)-1;
        for (size_t k = 0; k <= 7 && next + k + AR_HDR_SIZE <= out->size; k++) {
            const uint8_t *nh = out->buf + next + k;
            unsigned nsz = 0;
            if (nh[58] == '`' && nh[59] == '\n' && ar_parse_num(nh, &nsz)) {
                found = next + k;
                break;
            }
        }
        if (found == (size_t)-1) {
            return ar_bad_archive(file, "invalid archive member header");
        }
        pos = found;
    }

    out->gnu = n_slash == 1;
    out->bsd = bsd;
    if (!ar_resolve_long_names(out, longdata, longlen, file)) {
        return false;
    }
    return true;
}

static bool ar_read_file(const char *path, uint8_t **out, size_t *out_len) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)n ? (size_t)n : 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) {
        free(buf);
        return false;
    }
    *out = buf;
    *out_len = (size_t)n;
    return true;
}

bool ar_lib_parse_file(const char *path, ArArchive *out) {
    uint8_t *data = NULL;
    size_t len = 0;
    if (!ar_read_file(path, &data, &len)) {
        return ar_bad_archive(path, "cannot open archive file");
    }
    bool ok = ar_lib_parse_mem(path, data, len, out);
    free(data);
    if (!ok) {
        ar_archive_free(out);
    }
    return ok;
}

void ar_archive_free(ArArchive *archive) {
    if (!archive) {
        return;
    }
    for (size_t i = 0; i < archive->n_entries; i++) {
        free(archive->entries[i].name);
    }
    free(archive->entries);
    free(archive->buf);
    memset(archive, 0, sizeof *archive);
}
