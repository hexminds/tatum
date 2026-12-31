/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Microsoft Library 写出/读取与 OMF 符号收集单元测试（TC-321 / ADR-0226）。 */

#include "test.h"

#include "alloc.h"
#include "ar_internal.h"
#include "diag.h"
#include "strutil.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t b[8192];
    size_t n;
} Buf;

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void rec(Buf *b, uint8_t type, const uint8_t *data, size_t n) {
    unsigned rlen = (unsigned)n + 1;
    unsigned sum = type + (rlen & 0xFF) + ((rlen >> 8) & 0xFF);
    b->b[b->n++] = type;
    b->b[b->n++] = (uint8_t)(rlen & 0xFF);
    b->b[b->n++] = (uint8_t)(rlen >> 8);
    for (size_t i = 0; i < n; i++) {
        sum += data[i];
        b->b[b->n++] = data[i];
    }
    b->b[b->n++] = (uint8_t)((0x100u - (sum & 0xFFu)) & 0xFFu);
}

static size_t name8(uint8_t *p, const char *s) {
    size_t n = strlen(s);
    p[0] = (uint8_t)n;
    memcpy(p + 1, s, n);
    return n + 1;
}

static void add_theader(Buf *b) {
    uint8_t p[16];
    size_t n = name8(p, "a.asm");
    rec(b, 0x80, p, n);
}

static void add_pubdef(Buf *b, const char *name, uint16_t off) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = 0; /* group */
    p[n++] = 1; /* segment */
    n += name8(p + n, name);
    put16(p + n, off);
    n += 2;
    p[n++] = 0; /* type index */
    rec(b, 0x90, p, n);
}

static void add_pubdef32(Buf *b, const char *name, uint32_t off) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = 0;
    p[n++] = 1;
    n += name8(p + n, name);
    p[n++] = (uint8_t)(off & 0xFF);
    p[n++] = (uint8_t)((off >> 8) & 0xFF);
    p[n++] = (uint8_t)((off >> 16) & 0xFF);
    p[n++] = (uint8_t)((off >> 24) & 0xFF);
    p[n++] = 0;
    rec(b, 0x91, p, n);
}

static void add_extdef(Buf *b, const char *name) {
    uint8_t p[64];
    size_t n = name8(p, name);
    p[n++] = 0;
    rec(b, 0x8C, p, n);
}

static void add_comdef(Buf *b, const char *name) {
    uint8_t p[64];
    size_t n = name8(p, name);
    p[n++] = 0;    /* type index */
    p[n++] = 0x61; /* near communal */
    p[n++] = 2;    /* length */
    p[n++] = 2;    /* alignment */
    rec(b, 0xB0, p, n);
}

static void add_modend(Buf *b) {
    uint8_t p[1] = {0};
    rec(b, 0x8A, p, 1);
}

static void make_member(Buf *b, const char *pub, const char *ext, const char *common) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    if (pub) {
        add_pubdef(b, pub, 0);
    }
    if (ext) {
        add_extdef(b, ext);
    }
    if (common) {
        add_comdef(b, common);
    }
    add_modend(b);
}

static void member_copy(ArMember *m, const char *name, const Buf *b) {
    memset(m, 0, sizeof *m);
    m->name = str_dup(name);
    m->data = (uint8_t *)tatum_xmalloc(b->n);
    memcpy(m->data, b->b, b->n);
    m->len = b->n;
}

static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

static unsigned rd32be(const uint8_t *p) {
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | (unsigned)p[3];
}

static unsigned rd32le(const uint8_t *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

typedef struct {
    char name[17];
    size_t size;
    size_t data_off;
} Hdr;

static void read_hdr(const uint8_t *ar, size_t off, Hdr *h) {
    memcpy(h->name, ar + off, 16);
    h->name[16] = '\0';
    size_t n = strlen(h->name);
    while (n > 0 && h->name[n - 1] == ' ') {
        h->name[--n] = '\0';
    }
    unsigned size = 0;
    for (int i = 0; i < 10; i++) {
        char c = (char)ar[off + 48 + (size_t)i];
        if (c >= '0' && c <= '9') {
            size = size * 10 + (unsigned)(c - '0');
        }
    }
    h->size = size;
    h->data_off = off + 60;
}

static size_t next_off(size_t off, size_t size) { return off + 60 + size + (size & 1); }

static void test_build_and_parse(void) {
    Buf a, b, c;
    make_member(&a, "foo", "ext1", "bar");
    make_member(&b, "baz", NULL, NULL);
    make_member(&c, "qux", NULL, NULL);

    ArMember members[3];
    member_copy(&members[0], "a.obj", &a);
    member_copy(&members[1], "b.obj", &b);
    member_copy(&members[2], "long_member_name.obj", &c);
    CHECK(ar_omf_scan("a.obj", &members[0]));
    CHECK(ar_omf_scan("b.obj", &members[1]));
    CHECK(ar_omf_scan("long_member_name.obj", &members[2]));

    uint8_t *ar = NULL;
    size_t ar_len = 0;
    CHECK(ar_lib_build(members, 3, AR_KIND_OMF, &ar, &ar_len));
    CHECK(ar_len > 8);
    CHECK(memcmp(ar, "!<arch>\n", 8) == 0);

    Hdr first, second, longh, m1, m2, m3;
    read_hdr(ar, 8, &first);
    CHECK_STR(first.name, "/");
    CHECK_I64(first.size, 4 + 4 * 4 + 4 + 4 + 4 + 4); /* foo bar baz qux */

    const uint8_t *fp = ar + first.data_off;
    CHECK_I64(rd32be(fp), 4);
    unsigned off_foo = rd32be(fp + 4);
    unsigned off_bar = rd32be(fp + 8);
    unsigned off_baz = rd32be(fp + 12);
    unsigned off_qux = rd32be(fp + 16);
    CHECK_I64(off_foo, off_bar); /* foo/bar 同属第一个成员 */
    CHECK(off_baz != off_foo);
    CHECK(off_qux != off_baz);
    const char *names = (const char *)fp + 4 + 4 * 4;
    CHECK_STR(names, "foo");
    CHECK_STR(names + 4, "bar");
    CHECK_STR(names + 8, "baz");
    CHECK_STR(names + 12, "qux");

    read_hdr(ar, next_off(8, first.size), &second);
    CHECK_STR(second.name, "/");
    const uint8_t *sp = ar + second.data_off;
    CHECK_I64(rd32le(sp), 3); /* 成员数 */
    CHECK_I64(rd32le(sp + 4), off_foo);
    CHECK_I64(rd32le(sp + 8), off_baz);
    CHECK_I64(rd32le(sp + 12), off_qux);
    CHECK_I64(rd32le(sp + 16), 4); /* 符号数 */
    CHECK_I64(rd16(sp + 20), 1);
    CHECK_I64(rd16(sp + 22), 1);
    CHECK_I64(rd16(sp + 24), 2);
    CHECK_I64(rd16(sp + 26), 3);

    read_hdr(ar, next_off(next_off(8, first.size), second.size), &longh);
    CHECK_STR(longh.name, "//");
    CHECK_I64(longh.size, strlen("long_member_name.obj") + 1);
    CHECK_STR((const char *)ar + longh.data_off, "long_member_name.obj");

    read_hdr(ar, off_foo, &m1);
    read_hdr(ar, off_baz, &m2);
    read_hdr(ar, off_qux, &m3);
    CHECK_STR(m1.name, "a.obj");
    CHECK_STR(m2.name, "b.obj");
    CHECK_STR(m3.name, "/0");
    CHECK_I64(off_foo, next_off(next_off(next_off(8, first.size), second.size), longh.size));
    CHECK_I64(m1.size, a.n);
    CHECK(memcmp(ar + m1.data_off, a.b, a.n) == 0);
    CHECK_I64(m2.size, b.n);
    CHECK(memcmp(ar + m2.data_off, b.b, b.n) == 0);
    CHECK_I64(m3.size, c.n);
    CHECK(memcmp(ar + m3.data_off, c.b, c.n) == 0);

    ArArchive parsed;
    CHECK(ar_lib_parse_mem("test.lib", ar, ar_len, &parsed));
    CHECK_I64(parsed.n_entries, 3);
    CHECK_STR(parsed.entries[0].name, "a.obj");
    CHECK_STR(parsed.entries[1].name, "b.obj");
    CHECK_STR(parsed.entries[2].name, "long_member_name.obj");
    CHECK_I64(parsed.entries[2].len, c.n);
    CHECK(memcmp(parsed.entries[2].data, c.b, c.n) == 0);
    ar_archive_free(&parsed);

    /* 同一批输入重建必须逐字节相同。 */
    uint8_t *ar2 = NULL;
    size_t ar2_len = 0;
    CHECK(ar_lib_build(members, 3, AR_KIND_OMF, &ar2, &ar2_len));
    CHECK_I64(ar2_len, ar_len);
    CHECK(memcmp(ar2, ar, ar_len) == 0);
    free(ar2);
    free(ar);

    for (size_t i = 0; i < 3; i++) {
        ar_member_free(&members[i]);
    }
}

/* 空归档（删空后写出，ADR-0227 D4）：全局头 + 两个链接成员，共 140 字节。 */
static void test_empty_archive(void) {
    uint8_t *ar = NULL;
    size_t ar_len = 0;
    CHECK(ar_lib_build(NULL, 0, AR_KIND_OMF, &ar, &ar_len));
    CHECK_I64(ar_len, 8 + 60 + 4 + 60 + 8);
    CHECK(memcmp(ar, "!<arch>\n", 8) == 0);

    Hdr first, second;
    read_hdr(ar, 8, &first);
    CHECK_STR(first.name, "/");
    CHECK_I64(first.size, 4);
    CHECK_I64(rd32be(ar + first.data_off), 0);

    read_hdr(ar, next_off(8, first.size), &second);
    CHECK_STR(second.name, "/");
    CHECK_I64(second.size, 8);
    CHECK_I64(rd32le(ar + second.data_off), 0);
    CHECK_I64(rd32le(ar + second.data_off + 4), 0);

    ArArchive parsed;
    CHECK(ar_lib_parse_mem("empty.lib", ar, ar_len, &parsed));
    CHECK_I64(parsed.n_entries, 0);
    ar_archive_free(&parsed);
    free(ar);
}

/* 解析既有归档后按条目重建（合并路径，ADR-0227 D3）：字节与原件一致。 */
static void test_rebuild_after_parse(void) {
    Buf a, b;
    make_member(&a, "foo", NULL, NULL);
    make_member(&b, "baz", NULL, NULL);

    ArMember members[2];
    member_copy(&members[0], "a.obj", &a);
    member_copy(&members[1], "long_member_name.obj", &b);
    CHECK(ar_omf_scan("a.obj", &members[0]));
    CHECK(ar_omf_scan("long_member_name.obj", &members[1]));

    uint8_t *ar = NULL;
    size_t ar_len = 0;
    CHECK(ar_lib_build(members, 2, AR_KIND_OMF, &ar, &ar_len));

    ArArchive parsed;
    CHECK(ar_lib_parse_mem("x.lib", ar, ar_len, &parsed));
    CHECK_I64(parsed.n_entries, 2);

    ArMember rebuilt[2];
    memset(rebuilt, 0, sizeof rebuilt);
    for (size_t i = 0; i < parsed.n_entries; i++) {
        const ArEntry *e = &parsed.entries[i];
        rebuilt[i].name = str_dup(e->name);
        rebuilt[i].data = (uint8_t *)tatum_xmalloc(e->len ? e->len : 1);
        memcpy(rebuilt[i].data, e->data, e->len);
        rebuilt[i].len = e->len;
        CHECK(ar_omf_scan(e->name, &rebuilt[i]));
    }

    uint8_t *ar2 = NULL;
    size_t ar2_len = 0;
    CHECK(ar_lib_build(rebuilt, 2, AR_KIND_OMF, &ar2, &ar2_len));
    CHECK_I64(ar2_len, ar_len);
    CHECK(memcmp(ar2, ar, ar_len) == 0);

    for (size_t i = 0; i < 2; i++) {
        ar_member_free(&rebuilt[i]);
        ar_member_free(&members[i]);
    }
    ar_archive_free(&parsed);
    free(ar2);
    free(ar);
}

static void test_omf_scan(void) {
    Buf b;
    make_member(&b, "pub", "ref", "com");
    ArMember m;
    member_copy(&m, "x.obj", &b);
    CHECK(ar_omf_scan("x.obj", &m));
    CHECK_I64(m.n_syms, 2); /* PUBDEF + COMDEF；EXTDEF 是引用，不入索引 */
    CHECK_STR(m.syms[0], "pub");
    CHECK_STR(m.syms[1], "com");
    ar_member_free(&m);

    /* 32 位 PUBDEF。 */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    add_pubdef32(&b, "wide", 0x10000);
    add_modend(&b);
    member_copy(&m, "w.obj", &b);
    CHECK(ar_omf_scan("w.obj", &m));
    CHECK_I64(m.n_syms, 1);
    CHECK_STR(m.syms[0], "wide");
    ar_member_free(&m);

    /* 同一成员内重复符号只记一次。 */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    add_pubdef(&b, "dup", 0);
    add_pubdef(&b, "dup", 4);
    add_modend(&b);
    member_copy(&m, "d.obj", &b);
    CHECK(ar_omf_scan("d.obj", &m));
    CHECK_I64(m.n_syms, 1);
    ar_member_free(&m);

    /* 校验和错误。 */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    add_pubdef(&b, "foo", 0);
    add_modend(&b);
    b.b[b.n - 1] ^= 0xFF;
    member_copy(&m, "c.obj", &b);
    int before = diag_error_count();
    CHECK(!ar_omf_scan("c.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    /* 缺 MODEND。 */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    add_pubdef(&b, "foo", 0);
    member_copy(&m, "n.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("n.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    /* 首记录不是 THEADR。 */
    memset(&b, 0, sizeof b);
    add_pubdef(&b, "foo", 0);
    add_modend(&b);
    member_copy(&m, "h.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("h.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    /* far COMDEF（0x62）字段布局不确定，拒绝。 */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    {
        uint8_t p[32];
        size_t n = name8(p, "farcom");
        p[n++] = 0;
        p[n++] = 0x62;
        p[n++] = 1;
        rec(&b, 0xB0, p, n);
    }
    add_modend(&b);
    member_copy(&m, "f.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("f.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    /* TC-421: truncated index and communal boundaries (shared decoders). */
    memset(&b, 0, sizeof b);
    add_theader(&b);
    {
        uint8_t p[32];
        p[0] = 0; /* group */
        p[1] = 1; /* seg */
        size_t n = 2;
        n += name8(p + n, "trunc");
        p[n++] = 0; /* offset */
        p[n++] = 0;
        p[n++] = 0x80; /* two-byte type index, second byte missing */
        rec(&b, 0x90, p, n);
    }
    add_modend(&b);
    member_copy(&m, "ti.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("ti.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    memset(&b, 0, sizeof b);
    add_theader(&b);
    {
        uint8_t p[32];
        size_t n = name8(p, "com");
        p[n++] = 0;    /* type index */
        p[n++] = 0x61; /* near communal */
        p[n++] = 0x81; /* two-byte length, only one byte present */
        p[n++] = 0x00;
        rec(&b, 0xB0, p, n);
    }
    add_modend(&b);
    member_copy(&m, "tc.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("tc.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    memset(&b, 0, sizeof b);
    add_theader(&b);
    {
        uint8_t p[32];
        size_t n = name8(p, "badcom");
        p[n++] = 0;
        p[n++] = 0x61;
        p[n++] = 0x80; /* invalid communal length marker */
        p[n++] = 1;
        rec(&b, 0xB0, p, n);
    }
    add_modend(&b);
    member_copy(&m, "ic.obj", &b);
    before = diag_error_count();
    CHECK(!ar_omf_scan("ic.obj", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);
}

static void test_duplicates(void) {
    Buf a, b;
    make_member(&a, "same", NULL, NULL);
    make_member(&b, "other", NULL, NULL);

    ArMember members[2];
    member_copy(&members[0], "same.obj", &a);
    member_copy(&members[1], "same.obj", &b);
    uint8_t *ar = NULL;
    size_t ar_len = 0;
    int before = diag_error_count();
    CHECK(!ar_lib_build(members, 2, AR_KIND_OMF, &ar, &ar_len));
    CHECK(diag_error_count() > before);
    CHECK(ar == NULL);
    ar_member_free(&members[0]);
    ar_member_free(&members[1]);

    make_member(&a, "same", NULL, NULL);
    make_member(&b, "same", NULL, NULL);
    member_copy(&members[0], "a.obj", &a);
    member_copy(&members[1], "b.obj", &b);
    CHECK(ar_omf_scan("a.obj", &members[0]));
    CHECK(ar_omf_scan("b.obj", &members[1]));
    before = diag_error_count();
    CHECK(!ar_lib_build(members, 2, AR_KIND_OMF, &ar, &ar_len));
    CHECK(diag_error_count() > before);
    ar_member_free(&members[0]);
    ar_member_free(&members[1]);
}

static void test_names_and_parse_errors(void) {
    CHECK(!ar_member_name_safe(""));
    CHECK(!ar_member_name_safe("."));
    CHECK(!ar_member_name_safe(".."));
    CHECK(!ar_member_name_safe("../x.obj"));
    CHECK(!ar_member_name_safe("dir/x.obj"));
    CHECK(!ar_member_name_safe("dir\\x.obj"));
    CHECK(!ar_member_name_safe("c:x.obj"));
    CHECK(ar_member_name_safe("x.obj"));

    ArArchive a;
    int before = diag_error_count();
    CHECK(!ar_lib_parse_mem("bad.lib", (const uint8_t *)"hello", 5, &a));
    CHECK(diag_error_count() > before);

    static const uint8_t trunc[] = "!<arch>\nshort";
    before = diag_error_count();
    CHECK(!ar_lib_parse_mem("bad.lib", trunc, sizeof trunc - 1, &a));
    CHECK(diag_error_count() > before);
}

static void test_coff_scan(void) {
    uint8_t obj[0x100];
    memset(obj, 0, sizeof obj);
    /* COFF64 header: AMD64, 1 section, 2 symbols (coff_fn defined in sec 1, undef_fn external). */
    obj[0] = 0x64;
    obj[1] = 0x86;
    obj[2] = 1;
    obj[8] = 0x40; /* symoff */
    obj[12] = 2;   /* nsyms */
    memcpy(obj + 20, ".text\0\0\0", 8);
    /* sym 0 at 0x40: "coff_fn" sec=1, class=2 */
    memcpy(obj + 0x40, "coff_fn\0", 8);
    obj[0x40 + 12] = 1;
    obj[0x40 + 16] = 2;
    /* sym 1 at 0x52: "undef_fn" sec=0, class=2 */
    memcpy(obj + 0x52, "undef_fn", 8);
    obj[0x52 + 16] = 2;
    obj[0x64] = 4; /* string table size = 4 */

    ArMember m;
    memset(&m, 0, sizeof m);
    m.name = str_dup("c.obj");
    m.data = (uint8_t *)tatum_xmalloc(0x68);
    memcpy(m.data, obj, 0x68);
    m.len = 0x68;
    ArKind kind = AR_KIND_NONE;
    CHECK(ar_member_scan("c.obj", &m, &kind));
    CHECK_I64(kind, AR_KIND_COFF);
    CHECK_I64(m.n_syms, 1);
    CHECK(strcmp(m.syms[0], "coff_fn") == 0);
    ar_member_free(&m);
}

/* 生成最小 ELF64 ET_REL：SHT_SYMTAB（foo 全局、wk 弱，均定义；ext 未定义；
 * loc 局部）与字符串表（ADR-0248 D1）。返回长度。 */
static size_t build_elf64_rel(uint8_t *buf) {
    memset(buf, 0, 1024);
    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 2; /* ELFCLASS64 */
    buf[5] = 1; /* ELFDATA2LSB */
    buf[6] = 1;
    put16(buf + 16, 1);  /* ET_REL */
    put16(buf + 18, 62); /* EM_X86_64 */
    put16(buf + 20, 1);
    const size_t symoff = 128, str_off = 256, shoff = 272;
    put16(buf + 52, 64);
    put16(buf + 58, 64);
    put16(buf + 60, 3);
    buf[40] = (uint8_t)shoff;
    buf[41] = (uint8_t)(shoff >> 8);
    /* 符号表：null + foo + wk + ext + loc。 */
    const struct {
        const char *name;
        unsigned bind, type;
        unsigned shndx;
    } syms[] = {{"foo", 1, 2, 1}, {"wk", 2, 0, 1}, {"ext", 1, 0, 0}, {"loc", 0, 1, 1}};
    size_t sp = 1;
    for (size_t i = 0; i < 4; i++) {
        uint8_t *s = buf + symoff + (i + 1) * 24;
        s[0] = (uint8_t)sp;
        s[4] = (uint8_t)((syms[i].bind << 4) | syms[i].type);
        put16(s + 6, (uint16_t)syms[i].shndx);
        memcpy(buf + str_off + sp, syms[i].name, strlen(syms[i].name) + 1);
        sp += strlen(syms[i].name) + 1;
    }
    uint8_t *symsh = buf + shoff + 64;
    symsh[4] = 2; /* SHT_SYMTAB */
    symsh[24] = (uint8_t)symoff;
    symsh[32] = 5 * 24;
    symsh[40] = 2; /* sh_link -> strtab */
    symsh[48] = 8;
    symsh[56] = 24;
    uint8_t *strsh = buf + shoff + 128;
    strsh[4] = 3;                 /* SHT_STRTAB */
    strsh[24] = (uint8_t)str_off; /* 256 → 低字节 0，故写 64 位地址需拆字节 */
    strsh[25] = (uint8_t)(str_off >> 8);
    strsh[32] = (uint8_t)(sp);
    strsh[48] = 1;
    return shoff + 3 * 64;
}

static void elf_member(ArMember *m, const char *name, const uint8_t *elf, size_t len) {
    memset(m, 0, sizeof *m);
    m->name = str_dup(name);
    m->data = (uint8_t *)tatum_xmalloc(len);
    memcpy(m->data, elf, len);
    m->len = len;
}

static void test_elf_scan(void) {
    uint8_t elf[1024];
    size_t len = build_elf64_rel(elf);
    ArMember m;
    elf_member(&m, "e.o", elf, len);
    ArKind kind = AR_KIND_NONE;
    CHECK(ar_member_scan("e.o", &m, &kind));
    CHECK_I64(kind, AR_KIND_ELF);
    CHECK_I64(m.n_syms, 2);
    CHECK_STR(m.syms[0], "foo");
    CHECK_STR(m.syms[1], "wk");

    /* 混放 OMF 成员报 AR008。 */
    Buf b;
    make_member(&b, "pub", NULL, NULL);
    ArMember omf;
    member_copy(&omf, "o.obj", &b);
    int before = diag_error_count();
    CHECK(!ar_member_scan("o.obj", &omf, &kind));
    CHECK(diag_error_count() > before);
    ar_member_free(&omf);
    ar_member_free(&m);

    /* ELF32 或截断的 ELF 拒绝为 AR002。 */
    elf[4] = 1;
    elf_member(&m, "e32.o", elf, len);
    before = diag_error_count();
    CHECK(!ar_elf_scan("e32.o", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);

    elf[4] = 2;
    elf_member(&m, "trunc.o", elf, 40);
    before = diag_error_count();
    CHECK(!ar_elf_scan("trunc.o", &m));
    CHECK(diag_error_count() > before);
    ar_member_free(&m);
}

static void test_elf_build_and_parse(void) {
    uint8_t elf[1024];
    size_t len = build_elf64_rel(elf);
    ArMember members[2];
    elf_member(&members[0], "a.o", elf, len);
    elf_member(&members[1], "long_member_name.o", elf, len);
    CHECK(ar_elf_scan("a.o", &members[0]));
    CHECK(ar_elf_scan("long_member_name.o", &members[1]));
    /* 第二个成员不导出符号，避开 AR006 跨成员重复符号。 */
    for (size_t i = 0; i < members[1].n_syms; i++) {
        free(members[1].syms[i]);
    }
    members[1].n_syms = 0;

    uint8_t *ar = NULL;
    size_t ar_len = 0;
    CHECK(ar_lib_build(members, 2, AR_KIND_ELF, &ar, &ar_len));
    CHECK(ar_len > 8);
    CHECK(memcmp(ar, "!<arch>\n", 8) == 0);

    Hdr idx, lng, m1, m2;
    read_hdr(ar, 8, &idx);
    CHECK_STR(idx.name, "/");
    CHECK_I64(idx.size, 4 + 4 * 2 + 7); /* foo + wk */
    const uint8_t *fp = ar + idx.data_off;
    CHECK_I64(rd32be(fp), 2);
    unsigned off0 = rd32be(fp + 4), off1 = rd32be(fp + 8);
    CHECK_I64(off0, off1);
    const char *names = (const char *)fp + 4 + 8;
    CHECK_STR(names, "foo");
    CHECK_STR(names + 4, "wk");

    read_hdr(ar, next_off(8, idx.size), &lng);
    CHECK_STR(lng.name, "//");
    CHECK_I64(lng.size, strlen("long_member_name.o") + 2);
    CHECK(memcmp(ar + lng.data_off, "long_member_name.o/\n", lng.size) == 0);

    unsigned off2 = (unsigned)next_off(off0, len);
    read_hdr(ar, off0, &m1);
    read_hdr(ar, off2, &m2);
    CHECK_STR(m1.name, "a.o/");
    CHECK_STR(m2.name, "/0");
    CHECK_I64(off0, next_off(next_off(8, idx.size), lng.size));
    CHECK_I64(m1.size, len);
    CHECK(memcmp(ar + m1.data_off, elf, len) == 0);
    CHECK_I64(m2.size, len);

    ArArchive parsed;
    CHECK(ar_lib_parse_mem("libx.a", ar, ar_len, &parsed));
    CHECK(parsed.gnu);
    CHECK_I64(parsed.n_entries, 2);
    CHECK_STR(parsed.entries[0].name, "a.o");
    CHECK_STR(parsed.entries[1].name, "long_member_name.o");
    CHECK_I64(parsed.entries[1].len, len);
    CHECK(memcmp(parsed.entries[1].data, elf, len) == 0);
    ar_archive_free(&parsed);

    /* 同一批输入重建逐字节相同。 */
    uint8_t *ar2 = NULL;
    size_t ar2_len = 0;
    CHECK(ar_lib_build(members, 2, AR_KIND_ELF, &ar2, &ar2_len));
    CHECK_I64(ar2_len, ar_len);
    CHECK(memcmp(ar2, ar, ar_len) == 0);
    free(ar2);
    free(ar);

    /* 空 ELF 归档：仅全局头 + 单 `/` 成员（大小 4）。 */
    uint8_t *ear = NULL;
    size_t e_len = 0;
    CHECK(ar_lib_build(NULL, 0, AR_KIND_ELF, &ear, &e_len));
    CHECK_I64(e_len, 8 + 60 + 4);
    Hdr eh;
    read_hdr(ear, 8, &eh);
    CHECK_STR(eh.name, "/");
    CHECK_I64(eh.size, 4);
    ArArchive ep;
    CHECK(ar_lib_parse_mem("empty.a", ear, e_len, &ep));
    CHECK(ep.gnu);
    CHECK_I64(ep.n_entries, 0);
    ar_archive_free(&ep);
    free(ear);

    for (size_t i = 0; i < 2; i++) {
        ar_member_free(&members[i]);
    }
}

/* TC-435 (BUG-065): ar must resolve legacy "/N" long symbol names into the string
 * table just like tatum-link and tatum-nm, not index "/N" as a short name. */
static void test_coff_slash_long_symbol_scan(void) {
    uint8_t obj[0x100];
    memset(obj, 0, sizeof obj);
    obj[0] = 0x64;
    obj[1] = 0x86; /* Machine = AMD64 */
    obj[2] = 1;    /* NumberOfSections = 1 */
    obj[8] = 0x40; /* PointerToSymbolTable */
    obj[12] = 1;   /* NumberOfSymbols = 1 */
    memcpy(obj + 20, ".text\0\0\0", 8);
    /* Symbol 0: "/4" -> string table offset 4 ("long_archive_fn"), sec=1, EXTERNAL. */
    obj[0x40] = '/';
    obj[0x41] = '4';
    obj[0x40 + 12] = 1; /* SectionNumber = 1 */
    obj[0x40 + 16] = 2; /* IMAGE_SYM_CLASS_EXTERNAL */
    const char *long_name = "long_archive_fn";
    size_t nlen = strlen(long_name);
    size_t str_off = 0x40 + 18; /* 0x52 */
    uint32_t str_sz = (uint32_t)(4 + nlen + 1);
    obj[str_off] = (uint8_t)(str_sz & 0xFF);
    memcpy(obj + str_off + 4, long_name, nlen + 1);
    size_t total = str_off + (size_t)str_sz;

    ArMember m;
    memset(&m, 0, sizeof m);
    m.name = str_dup("slash.obj");
    m.data = (uint8_t *)tatum_xmalloc(total);
    memcpy(m.data, obj, total);
    m.len = total;
    ArKind kind = AR_KIND_NONE;
    CHECK(ar_member_scan("slash.obj", &m, &kind));
    CHECK_I64(kind, AR_KIND_COFF);
    CHECK_I64(m.n_syms, 1);
    if (m.n_syms == 1) {
        CHECK_STR(m.syms[0], "long_archive_fn");
    }
    ar_member_free(&m);
}

static void run_tests(void) {
    Diag d;
    diag_init(&d, NULL, NULL);
    diag_bind(&d);
    test_build_and_parse();
    test_empty_archive();
    test_rebuild_after_parse();
    test_omf_scan();
    test_coff_scan();
    test_coff_slash_long_symbol_scan();
    test_duplicates();
    test_names_and_parse_errors();
    test_elf_scan();
    test_elf_build_and_parse();
}

TEST_MAIN()
