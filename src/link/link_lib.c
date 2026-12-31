/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_lib.c: Microsoft Library（`!<arch>` 归档）读取与 OMF 按需拉取
 * （ADR-0223 D14）。
 *
 * 只读；成员必须是 16 位 OMF。成员偏移是成员头（60 字节）在文件内的
 * 起点，与 llvm-lib 产物一致。字典优先第二链接成员（小端），缺失时
 * 回退第一链接成员（大端）。 */

#define LIB_HDR_SIZE 60

static bool lib_bad(const char *file, const char *what) {
    diag_error_c("LK029", file ? file : "tatum-link", 0, "%s", what);
    return false;
}

static uint32_t lib_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

static uint32_t lib_le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void lib_grow_members(LinkLib *lib) {
    if (lib->n_members < lib->cap_members) {
        return;
    }
    size_t cap = lib->cap_members ? lib->cap_members * 2 : 8;
    lib->members = (LinkLibMember *)tatum_xrealloc(lib->members, cap * sizeof *lib->members);
    memset(lib->members + lib->cap_members, 0, (cap - lib->cap_members) * sizeof *lib->members);
    lib->cap_members = cap;
}

static bool lib_add_member(LinkLib *lib, const uint8_t *data, size_t len, size_t hdr_off,
                           const char *name) {
    lib_grow_members(lib);
    LinkLibMember *m = &lib->members[lib->n_members++];
    memset(m, 0, sizeof *m);
    m->data = data;
    m->len = len;
    m->hdr_off = hdr_off;
    m->name = str_dup(name ? name : "");
    return true;
}

/* 归档成员头：名 16、日期 12、uid 6、gid 6、权限 8、十进制大小 10、
 * "`\n" 结束。 */
static bool lib_parse_header(const uint8_t *h, const char *file, unsigned *size) {
    unsigned v = 0;
    int nd = 0;
    if (h[58] != '`' || h[59] != '\n') {
        return lib_bad(file, "invalid archive member header");
    }
    for (int i = 48; i < 58; i++) {
        if (h[i] == ' ') {
            continue;
        }
        if (h[i] < '0' || h[i] > '9') {
            return lib_bad(file, "invalid archive member size");
        }
        v = v * 10 + (unsigned)(h[i] - '0');
        if (v > 0x7FFFFFFFu) {
            return lib_bad(file, "archive member size is too large");
        }
        nd++;
    }
    if (nd == 0) {
        return lib_bad(file, "invalid archive member size");
    }
    *size = v;
    return true;
}

static int lib_member_by_off(const LinkLib *lib, uint32_t off) {
    for (size_t i = 0; i < lib->n_members; i++) {
        if (lib->members[i].hdr_off == (size_t)off) {
            return (int)i;
        }
    }
    return -1;
}

static bool lib_map_symbol(const char *file, LinkLib *lib, const char *name, uint32_t off) {
    int mi = lib_member_by_off(lib, off);
    if (mi < 0) {
        return lib_bad(file, "library dictionary references an unknown member");
    }
    /* 同一符号在字典中重复时取首次出现。 */
    for (size_t i = 0; i < lib->n_syms; i++) {
        if (strcmp(lib->syms[i], name) == 0) {
            return true;
        }
    }
    if (lib->n_syms == lib->cap_syms) {
        size_t cap = lib->cap_syms ? lib->cap_syms * 2 : 16;
        lib->syms = (char **)tatum_xrealloc(lib->syms, cap * sizeof *lib->syms);
        lib->sym_member = (int *)tatum_xrealloc(lib->sym_member, cap * sizeof *lib->sym_member);
        lib->cap_syms = cap;
    }
    lib->syms[lib->n_syms] = str_dup(name);
    lib->sym_member[lib->n_syms] = mi;
    lib->n_syms++;
    return true;
}

/* 读取以 NUL 结尾的符号名；越界报 LK029。 */
static bool lib_next_name(const char *file, const uint8_t *p, size_t n, size_t *pos,
                          const char **out) {
    if (*pos >= n) {
        return lib_bad(file, "truncated library symbol name");
    }
    const char *s = (const char *)p + *pos;
    size_t max = n - *pos;
    size_t len = 0;
    while (len < max && s[len]) {
        len++;
    }
    if (len == max) {
        return lib_bad(file, "truncated library symbol name");
    }
    *out = s;
    *pos += len + 1;
    return true;
}

static bool lib_parse_first_linker(const char *file, LinkLib *lib, const uint8_t *p, size_t n) {
    if (n < 4) {
        return lib_bad(file, "truncated first linker member");
    }
    uint32_t cnt = lib_be32(p);
    if (cnt > (n - 4) / 4) {
        return lib_bad(file, "truncated first linker member");
    }
    size_t pos = 4 + 4 * (size_t)cnt;
    for (uint32_t i = 0; i < cnt; i++) {
        const char *name = NULL;
        uint32_t off = lib_be32(p + 4 + 4 * (size_t)i);
        if (!lib_next_name(file, p, n, &pos, &name)) {
            return false;
        }
        if (!lib_map_symbol(file, lib, name, off)) {
            return false;
        }
    }
    return true;
}

static bool lib_parse_second_linker(const char *file, LinkLib *lib, const uint8_t *p, size_t n) {
    if (n < 8) {
        return lib_bad(file, "truncated second linker member");
    }
    uint32_t nmemb = lib_le32(p);
    if (nmemb > (n - 8) / 4) {
        return lib_bad(file, "truncated second linker member");
    }
    size_t pos = 4 + 4 * (size_t)nmemb;
    if (pos + 4 > n) {
        return lib_bad(file, "truncated second linker member");
    }
    uint32_t nsym = lib_le32(p + pos);
    pos += 4;
    if (nsym > (n - pos) / 2) {
        return lib_bad(file, "truncated second linker member");
    }
    const uint8_t *idx = p + pos;
    pos += 2 * (size_t)nsym;
    for (uint32_t i = 0; i < nsym; i++) {
        uint16_t mi = (uint16_t)(idx[2 * i] | (unsigned)idx[2 * i + 1] << 8);
        const char *name = NULL;
        if (mi == 0 || mi > nmemb) {
            return lib_bad(file, "library symbol index is out of range");
        }
        if (!lib_next_name(file, p, n, &pos, &name)) {
            return false;
        }
        if (!lib_map_symbol(file, lib, name, lib_le32(p + 4 + 4 * (size_t)(mi - 1)))) {
            return false;
        }
    }
    return true;
}

/* 只有一个 `/` 成员时无法按出现顺序区分第一/第二链接成员：先按第二
 * （小端）结构做无诊断探测，失败再按第一（大端）解析。 */
static bool lib_second_ok(const LinkLib *lib, const uint8_t *p, size_t n) {
    if (n < 8) {
        return false;
    }
    uint32_t nmemb = lib_le32(p);
    if (nmemb == 0 || nmemb > (n - 8) / 4) {
        return false;
    }
    size_t pos = 4 + 4 * (size_t)nmemb;
    if (pos + 4 > n) {
        return false;
    }
    uint32_t nsym = lib_le32(p + pos);
    pos += 4;
    if (nsym > (n - pos) / 2) {
        return false;
    }
    const uint8_t *idx = p + pos;
    pos += 2 * (size_t)nsym;
    for (uint32_t i = 0; i < nsym; i++) {
        uint16_t mi = (uint16_t)(idx[2 * i] | (unsigned)idx[2 * i + 1] << 8);
        if (mi == 0 || mi > nmemb) {
            return false;
        }
        if (lib_member_by_off(lib, lib_le32(p + 4 + 4 * (size_t)(mi - 1))) < 0) {
            return false;
        }
    }
    for (uint32_t i = 0; i < nsym; i++) {
        if (pos >= n) {
            return false;
        }
        while (pos < n && p[pos]) {
            pos++;
        }
        if (pos == n) {
            return false;
        }
        pos++;
    }
    return pos == n;
}

void link_lib_free(LinkLib *lib) {
    if (!lib) {
        return;
    }
    for (size_t i = 0; i < lib->n_members; i++) {
        free(lib->members[i].name);
    }
    free(lib->members);
    for (size_t i = 0; i < lib->n_syms; i++) {
        free(lib->syms[i]);
    }
    free(lib->syms);
    free(lib->sym_member);
    free(lib->buf);
    free(lib->path);
    memset(lib, 0, sizeof *lib);
}

bool link_lib_load_mem(const char *name, const uint8_t *data, size_t len, LinkLib *out) {
    const char *file = name ? name : "tatum-link";
    memset(out, 0, sizeof *out);
    if (len < 8 || memcmp(data, "!<arch>\n", 8) != 0) {
        return lib_bad(file, "not an archive");
    }
    out->buf = (uint8_t *)tatum_xmalloc(len ? len : 1);
    memcpy(out->buf, data, len);
    out->size = len;
    out->path = str_dup(file);

    const uint8_t *longdata = NULL;
    size_t longlen = 0;
    size_t first_off = 0, first_len = 0;
    size_t second_off = 0, second_len = 0;
    int n_slash = 0;
    size_t pos = 8;

    while (pos < out->size) {
        if (out->size - pos < LIB_HDR_SIZE) {
            return lib_bad(file, "truncated archive member header");
        }
        const uint8_t *h = out->buf + pos;
        unsigned msize = 0;
        if (!lib_parse_header(h, file, &msize)) {
            return false;
        }
        if ((size_t)msize > out->size - pos - LIB_HDR_SIZE) {
            return lib_bad(file, "archive member exceeds file size");
        }
        char raw[17];
        size_t rn;
        memcpy(raw, h, 16);
        raw[16] = '\0';
        rn = strlen(raw);
        while (rn > 0 && raw[rn - 1] == ' ') {
            raw[--rn] = '\0';
        }
        const uint8_t *mdata = out->buf + pos + LIB_HDR_SIZE;
        if (strcmp(raw, "/") == 0) {
            if (n_slash == 0) {
                first_off = pos + LIB_HDR_SIZE;
                first_len = msize;
            } else if (n_slash == 1) {
                second_off = pos + LIB_HDR_SIZE;
                second_len = msize;
            }
            n_slash++;
        } else if (strcmp(raw, "//") == 0) {
            longdata = mdata;
            longlen = msize;
        } else {
            /* GNU 风格尾 `/`；MS/LLVM 的普通名没有。 */
            if (rn > 1 && raw[rn - 1] == '/') {
                raw[--rn] = '\0';
            }
            if (!lib_add_member(out, mdata, msize, pos, raw)) {
                return false;
            }
        }
        pos += LIB_HDR_SIZE + (size_t)msize + ((size_t)msize & 1);
    }

    /* 解析长名表引用（`/<十进制偏移>`）。 */
    for (size_t i = 0; i < out->n_members; i++) {
        LinkLibMember *m = &out->members[i];
        if (m->name[0] != '/' || m->name[1] < '0' || m->name[1] > '9') {
            continue;
        }
        char *end = NULL;
        unsigned long loff = strtoul(m->name + 1, &end, 10);
        if (!end || *end != '\0' || !longdata || loff >= longlen) {
            return lib_bad(file, "library long name offset is out of range");
        }
        const char *s = (const char *)longdata + loff;
        size_t max = longlen - loff;
        size_t nl = 0;
        while (nl < max) {
            if (s[nl] == '\0') {
                break;
            }
            if (s[nl] == '/' && nl + 1 < max && s[nl + 1] == '\n') {
                break; /* GNU/SVR4 长名条目 `name/\n`（ADR-0248 D3） */
            }
            nl++;
        }
        if (nl == max) {
            return lib_bad(file, "library long name is not terminated");
        }
        free(m->name);
        m->name = str_dup_n(s, nl);
    }

    if (n_slash == 0) {
        return lib_bad(file, "library has no linker member");
    }
    if (n_slash >= 2) {
        if (!lib_parse_second_linker(file, out, out->buf + second_off, second_len)) {
            return false;
        }
    } else if (lib_second_ok(out, out->buf + first_off, first_len)) {
        if (!lib_parse_second_linker(file, out, out->buf + first_off, first_len)) {
            return false;
        }
    } else {
        if (!lib_parse_first_linker(file, out, out->buf + first_off, first_len)) {
            return false;
        }
    }
    return true;
}

bool link_lib_load_file(const char *path, LinkLib *out) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK029", path, 0, "cannot open library file");
        memset(out, 0, sizeof *out);
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK029", path, 0, "cannot seek library file");
        memset(out, 0, sizeof *out);
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK029", path, 0, "cannot size library file");
        memset(out, 0, sizeof *out);
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        diag_error_c("LK029", path, 0, "cannot read library file");
        memset(out, 0, sizeof *out);
        return false;
    }
    bool ok = link_lib_load_mem(path, buf, got, out);
    free(buf);
    return ok;
}

bool link_lib_resolve_omf(LinkImage *img, LinkLib *libs, size_t n_libs) {
    if (!img || (img->bits != 16 && img->bits != 32)) {
        return true;
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < n_libs; i++) {
            LinkLib *lib = &libs[i];
            for (size_t s = 0; s < lib->n_syms; s++) {
                int mi = lib->sym_member[s];
                if (mi < 0 || (size_t)mi >= lib->n_members) {
                    continue;
                }
                LinkLibMember *m = &lib->members[mi];
                if (m->loaded) {
                    continue;
                }
                int si = link_sym_find(img, lib->syms[s]);
                if (si < 0 || img->syms[si].sec != -1 || img->syms[si].common) {
                    continue;
                }
                m->loaded = true;
                if (m->len < 1 || m->data[0] != 0x80) {
                    diag_error_c("LK030", m->name[0] ? m->name : lib->path, 0,
                                 "library member is not OMF");
                    return false;
                }
                if (!link_omf_load_mem(m->name, m->data, m->len, img)) {
                    return false;
                }
                changed = true;
            }
        }
    }
    return true;
}

static bool coff_short_import(LinkImage *img, LinkSym *sym, const uint8_t *data, size_t len,
                              const char *who) {
    if (len < 20) {
        return lib_bad(who, "truncated COFF short import");
    }
    uint16_t machine = link_rd16(data + 6);
    uint16_t want = img->bits == 64 ? 0x8664u : 0x014Cu;
    if (machine != want) {
        return lib_bad(who, "COFF import library machine mismatch");
    }
    uint16_t ord_hint = link_rd16(data + 16);
    uint16_t flags = link_rd16(data + 18);
    unsigned name_type = (unsigned)((flags >> 2) & 7u);
    size_t pos = 20;
    const char *imp_sym = NULL;
    const char *dll_name = NULL;
    if (!lib_next_name(who, data, len, &pos, &imp_sym) ||
        !lib_next_name(who, data, len, &pos, &dll_name)) {
        return false;
    }
    if (name_type == 0) {
        return link_add_import_ordinal(img, sym, dll_name, ord_hint);
    }
    const char *exp_name = imp_sym;
    char *owned = NULL;
    /* IMPORT_OBJECT_NAME_NOPREFIX(2) / UNDECORATE(3): 去掉 32 位前导 '_' 与 '@n'。 */
    if (name_type == 2 || name_type == 3) {
        const char *s = exp_name;
        if (s[0] == '_' || s[0] == '@' || s[0] == '?') {
            s++;
        }
        owned = str_dup(s);
        if (name_type == 3) {
            char *at = strchr(owned, '@');
            if (at) {
                *at = '\0';
            }
        }
        exp_name = owned;
    }
    bool ok = link_add_import(img, sym, dll_name, exp_name);
    if (ok && img->n_imports > 0) {
        img->imports[img->n_imports - 1].hint = (uint32_t)ord_hint;
    }
    free(owned);
    return ok;
}

/* ELF64 静态归档按需拉取（ADR-0248 D5）：反复扫描各库符号表，若索引符号
 * 是未定义且被重定位引用（used）、非公共，则拉取其所在成员并读入
 * LinkImage，直到不动点。 */
bool link_lib_resolve_elf(LinkImage *img, LinkLib *libs, size_t n_libs) {
    if (!img || (img->bits != 32 && img->bits != 64)) {
        return true;
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < n_libs; i++) {
            LinkLib *lib = &libs[i];
            for (size_t s = 0; s < lib->n_syms; s++) {
                int mi = lib->sym_member[s];
                if (mi < 0 || (size_t)mi >= lib->n_members) {
                    continue;
                }
                LinkLibMember *m = &lib->members[mi];
                if (m->loaded) {
                    continue;
                }
                int si = link_sym_find(img, lib->syms[s]);
                if (si < 0 || img->syms[si].sec != -1 || !img->syms[si].used ||
                    img->syms[si].common) {
                    continue;
                }
                const char *who = m->name[0] ? m->name : lib->path;
                bool ok_hdr = false;
                if (img->bits == 64) {
                    ok_hdr = m->len >= 64 &&
                             memcmp(m->data,
                                    "\x7f"
                                    "ELF",
                                    4) == 0 &&
                             m->data[4] == 2 && m->data[5] == 1 && link_rd16(m->data + 16) == 1 &&
                             link_rd16(m->data + 18) == 62;
                } else {
                    ok_hdr = m->len >= 52 &&
                             memcmp(m->data,
                                    "\x7f"
                                    "ELF",
                                    4) == 0 &&
                             m->data[4] == 1 && m->data[5] == 1 && link_rd16(m->data + 16) == 1 &&
                             link_rd16(m->data + 18) == 3;
                }
                if (!ok_hdr) {
                    diag_error_c("LK030", who, 0,
                                 img->bits == 64 ? "library member is not an ELF64 ET_REL object"
                                                 : "library member is not an ELF32 ET_REL object");
                    return false;
                }
                m->loaded = true;
                if (!link_elf_load_mem(who, m->data, m->len, img)) {
                    return false;
                }
                changed = true;
            }
        }
    }
    return true;
}

bool link_lib_resolve_coff(LinkImage *img, LinkLib *libs, size_t n_libs) {
    if (!img || (img->bits != 32 && img->bits != 64)) {
        return true;
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < n_libs; i++) {
            LinkLib *lib = &libs[i];
            for (size_t s = 0; s < lib->n_syms; s++) {
                int mi = lib->sym_member[s];
                if (mi < 0 || (size_t)mi >= lib->n_members) {
                    continue;
                }
                LinkLibMember *m = &lib->members[mi];
                if (m->loaded) {
                    continue;
                }
                int si = link_sym_find(img, lib->syms[s]);
                if (si < 0 || img->syms[si].sec != -1 || !img->syms[si].used ||
                    img->syms[si].common) {
                    continue;
                }
                m->loaded = true;
                const char *who = m->name[0] ? m->name : lib->path;
                if (m->len >= 20 && link_rd16(m->data) == 0x0000u &&
                    link_rd16(m->data + 2) == 0xFFFFu) {
                    if (!coff_short_import(img, &img->syms[si], m->data, m->len, who)) {
                        return false;
                    }
                    changed = true;
                } else if (m->len >= 20 &&
                           (link_rd16(m->data) == 0x8664u || link_rd16(m->data) == 0x014Cu)) {
                    if (!link_coff_load_mem(who, m->data, m->len, img)) {
                        return false;
                    }
                    /* Merge each member immediately so later resolution rounds
                     * see its symbols (TC-468 archive-member boundary). */
                    if (!link_coff_flush(img)) {
                        return false;
                    }
                    changed = true;
                } else {
                    diag_error_c("LK030", who, 0, "library member is not COFF");
                    return false;
                }
            }
        }
    }
    return true;
}
