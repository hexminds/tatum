/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 16 位 DOS OMF 读取、合并与 MZ/COM 写出单元测试（TC-312）。 */

#include "test.h"

#include "diag.h"
#include "link_internal.h"
#include "objfmt/objfmt.h"

#include <stdint.h>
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

static void add_lnames(Buf *b) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = 0;
    n += name8(p + n, "code");
    n += name8(p + n, "CODE");
    n += name8(p + n, "data");
    n += name8(p + n, "DATA");
    rec(b, 0x96, p, n);
}

static void add_segdef(Buf *b, uint16_t len, uint8_t name, uint8_t cls) {
    uint8_t p[6];
    p[0] = 0x28; /* byte 对齐 + public */
    put16(p + 1, len);
    p[3] = name;
    p[4] = cls;
    p[5] = 1;
    rec(b, 0x98, p, 6);
}

static void add_pubdef(Buf *b, uint8_t seg, const char *name, uint16_t off) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = 0; /* group */
    p[n++] = seg;
    n += name8(p + n, name);
    put16(p + n, off);
    n += 2;
    p[n++] = 0; /* type index */
    rec(b, 0x90, p, n);
}

static void add_extdef(Buf *b, const char *n1, const char *n2) {
    uint8_t p[64];
    size_t n = 0;
    n += name8(p + n, n1);
    p[n++] = 0;
    n += name8(p + n, n2);
    p[n++] = 0;
    rec(b, 0x8C, p, n);
}

static void add_ledata(Buf *b, uint8_t seg, uint16_t off, const uint8_t *data, size_t len) {
    uint8_t p[1100];
    p[0] = seg;
    put16(p + 1, off);
    memcpy(p + 3, data, len);
    rec(b, 0xA0, p, len + 3);
}

static void add_fixupp(Buf *b, const uint8_t *p, size_t n) { rec(b, 0x9C, p, n); }

static void add_modend(Buf *b) {
    uint8_t p[1] = {0};
    rec(b, 0x8A, p, 1);
}

/* ---- Microsoft Library 构造（ADR-0223 D14） ------------------------- */

typedef struct {
    const uint8_t *data;
    size_t len;
    const char *name;
    const char *syms[4];
    int n_syms;
} LibSpec;

static void lib_put(Buf *b, const void *p, size_t n) {
    memcpy(b->b + b->n, p, n);
    b->n += n;
}

static void lib_pad(Buf *b, size_t size) {
    if (size & 1) {
        b->b[b->n++] = '\n';
    }
}

static void lib_hdr(Buf *b, const char *name, size_t size) {
    char h[60];
    char sz[24];
    int sn;
    size_t nl = strlen(name);
    memset(h, ' ', sizeof h);
    if (nl > 16) {
        nl = 16;
    }
    memcpy(h, name, nl);
    sn = snprintf(sz, sizeof sz, "%zu", size);
    memcpy(h + 48, sz, (size_t)sn);
    h[58] = '`';
    h[59] = '\n';
    lib_put(b, h, sizeof h);
}

static void put32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static int lib_sym_count(const LibSpec *ms, int n) {
    int c = 0;
    for (int i = 0; i < n; i++) {
        c += ms[i].n_syms;
    }
    return c;
}

static size_t lib_names_len(const LibSpec *ms, int n) {
    size_t total = 0;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < ms[i].n_syms; k++) {
            total += strlen(ms[i].syms[k]) + 1;
        }
    }
    return total;
}

static size_t lib_long_len(const LibSpec *ms, int n) {
    size_t total = 0;
    for (int i = 0; i < n; i++) {
        if (strlen(ms[i].name) > 15) {
            total += strlen(ms[i].name) + 1;
        }
    }
    return total;
}

static size_t lib_first_len(const LibSpec *ms, int n) {
    return 4 + 4 * (size_t)lib_sym_count(ms, n) + lib_names_len(ms, n);
}

static size_t lib_second_len(const LibSpec *ms, int n) {
    return 4 + 4 * (size_t)n + 4 + 2 * (size_t)lib_sym_count(ms, n) + lib_names_len(ms, n);
}

/* kind：0 只写第二链接成员（LE），1 只写第一链接成员（BE），
 * 2 两者都写，3 都不写。bad_off 把第二链接成员的首个成员偏移写成非法值。 */
static size_t lib_members_start(const LibSpec *ms, int n, int kind) {
    size_t off = 8;
    size_t fl = lib_first_len(ms, n);
    size_t sl = lib_second_len(ms, n);
    size_t ll = lib_long_len(ms, n);
    if (kind == 1 || kind == 2) {
        off += 60 + fl + (fl & 1);
    }
    if (kind == 0 || kind == 2) {
        off += 60 + sl + (sl & 1);
    }
    if (ll) {
        off += 60 + ll + (ll & 1);
    }
    return off;
}

static size_t lib_member_off(const LibSpec *ms, int n, int kind, int idx) {
    size_t off = lib_members_start(ms, n, kind);
    for (int i = 0; i < idx; i++) {
        off += 60 + ms[i].len + (ms[i].len & 1);
    }
    return off;
}

static void lib_build(Buf *b, const LibSpec *ms, int n, int kind, bool bad_off) {
    static const char magic[8] = {'!', '<', 'a', 'r', 'c', 'h', '>', '\n'};
    uint8_t t[4];
    size_t long_off[8] = {0};
    size_t lo = 0;
    size_t ll = lib_long_len(ms, n);
    int ns = lib_sym_count(ms, n);

    memset(b, 0, sizeof *b);
    lib_put(b, magic, sizeof magic);
    for (int i = 0; i < n; i++) {
        if (strlen(ms[i].name) > 15) {
            long_off[i] = lo;
            lo += strlen(ms[i].name) + 1;
        }
    }

    if (kind == 1 || kind == 2) {
        size_t len = lib_first_len(ms, n);
        lib_hdr(b, "/", len);
        put32be(t, (uint32_t)ns);
        lib_put(b, t, 4);
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < ms[i].n_syms; k++) {
                put32be(t, (uint32_t)lib_member_off(ms, n, kind, i));
                lib_put(b, t, 4);
            }
        }
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < ms[i].n_syms; k++) {
                lib_put(b, ms[i].syms[k], strlen(ms[i].syms[k]) + 1);
            }
        }
        lib_pad(b, len);
    }

    if (kind == 0 || kind == 2) {
        size_t len = lib_second_len(ms, n);
        lib_hdr(b, "/", len);
        put32le(t, (uint32_t)n);
        lib_put(b, t, 4);
        for (int i = 0; i < n; i++) {
            uint32_t off = (uint32_t)lib_member_off(ms, n, kind, i);
            if (bad_off && i == 0) {
                off = 0x1234;
            }
            put32le(t, off);
            lib_put(b, t, 4);
        }
        put32le(t, (uint32_t)ns);
        lib_put(b, t, 4);
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < ms[i].n_syms; k++) {
                put16(t, (uint16_t)(i + 1));
                lib_put(b, t, 2);
            }
        }
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < ms[i].n_syms; k++) {
                lib_put(b, ms[i].syms[k], strlen(ms[i].syms[k]) + 1);
            }
        }
        lib_pad(b, len);
    }

    if (ll) {
        lib_hdr(b, "//", ll);
        for (int i = 0; i < n; i++) {
            if (strlen(ms[i].name) > 15) {
                lib_put(b, ms[i].name, strlen(ms[i].name) + 1);
            }
        }
        lib_pad(b, ll);
    }

    for (int i = 0; i < n; i++) {
        char name[24];
        if (strlen(ms[i].name) > 15) {
            snprintf(name, sizeof name, "/%zu", long_off[i]);
        } else {
            snprintf(name, sizeof name, "%s", ms[i].name);
        }
        lib_hdr(b, name, ms[i].len);
        lib_put(b, ms[i].data, ms[i].len);
        lib_pad(b, ms[i].len);
    }
}

static const uint8_t code_a[] = {0xB8, 0x00, 0x4C, 0xE8, 0x00, 0x00, 0xBA, 0x00,
                                 0x00, 0xA1, 0x00, 0x00, 0xCD, 0x21, 0xCB};

static void build_a(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 15, 2, 3);
    add_segdef(b, 2, 4, 5);
    add_pubdef(b, 1, "start", 0);
    add_extdef(b, "other", "msg");
    add_ledata(b, 1, 0, code_a, sizeof code_a);
    static const uint8_t fix[] = {0x84, 0x04, 0x56, 0x01, 0xC4, 0x07,
                                  0x56, 0x02, 0xC4, 0x0A, 0x56, 0x02};
    add_fixupp(b, fix, sizeof fix);
    static const uint8_t data[] = {0x34, 0x12};
    add_ledata(b, 2, 0, data, sizeof data);
    add_modend(b);
}

static void build_b(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 1, 2, 3);
    add_segdef(b, 2, 4, 5);
    add_pubdef(b, 1, "other", 0);
    add_pubdef(b, 2, "msg", 0);
    static const uint8_t code[] = {0xCB};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t data[] = {0x78, 0x56};
    add_ledata(b, 2, 0, data, sizeof data);
    add_modend(b);
}

static void add_extdef1(Buf *b, const char *name) {
    uint8_t p[32];
    size_t n = name8(p, name);
    p[n++] = 0; /* type index */
    rec(b, 0x8C, p, n);
}

/* 库中未被引用的成员：定义 unused，data 段 64 字节。 */
static void build_unused(Buf *b) {
    static const uint8_t filler[64] = {
        0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE,
        0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE,
        0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE,
        0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE,
        0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE};
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 64, 4, 5);
    add_pubdef(b, 1, "unused", 0);
    add_ledata(b, 1, 0, filler, sizeof filler);
    add_modend(b);
}

/* 迭代拉取：main 只引用 other；other 模块引用 deep；deep 模块定义 deep。 */
static void build_iter_main(Buf *b) {
    static const uint8_t code[] = {0xE8, 0x00, 0x00, 0xCB};
    static const uint8_t fix[] = {0x84, 0x01, 0x56, 0x01};
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 4, 2, 3);
    add_pubdef(b, 1, "start", 0);
    add_extdef1(b, "other");
    add_ledata(b, 1, 0, code, sizeof code);
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

static void build_iter_other(Buf *b) {
    static const uint8_t code[] = {0xE8, 0x00, 0x00, 0xCB};
    static const uint8_t fix[] = {0x84, 0x01, 0x56, 0x01};
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 4, 2, 3);
    add_pubdef(b, 1, "other", 0);
    add_extdef1(b, "deep");
    add_ledata(b, 1, 0, code, sizeof code);
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

static void build_iter_deep(Buf *b) {
    static const uint8_t code[] = {0xCB};
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 1, 2, 3);
    add_pubdef(b, 1, "deep", 0);
    add_ledata(b, 1, 0, code, sizeof code);
    add_modend(b);
}

/* 重复定义：被拉取成员除 other 外还定义已存在的 start。 */
static void build_dup(Buf *b) {
    static const uint8_t code[] = {0xCB, 0xCB};
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 2, 2, 3);
    add_pubdef(b, 1, "other", 0);
    add_pubdef(b, 1, "start", 1);
    add_ledata(b, 1, 0, code, sizeof code);
    add_modend(b);
}

static void build_com(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    rec(b, 0x96, names, nn);
    add_segdef(b, 5, 2, 3);
    add_pubdef(b, 1, "start", 0);
    static const uint8_t code[] = {0xB8, 0x00, 0x4C, 0xCD, 0x21};
    add_ledata(b, 1, 0, code, sizeof code);
    add_modend(b);
}

/* 段基址修正：模块 a 的 code 引用外部 ext 与自身 data（LOCAT=2）。 */
static void build_seg_a(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b); /* 0, code, CODE, data, DATA -> 1..5 */
    add_segdef(b, 4, 2, 3);
    add_segdef(b, 2, 4, 5);
    add_pubdef(b, 1, "start", 0);
    add_extdef(b, "ext", "unused");
    static const uint8_t code[4] = {0, 0, 0, 0};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {
        0xC8, 0x00, 0x56, 0x01, /* ext */
        0xC8, 0x02, 0x54, 0x02  /* 段 2 = data */
    };
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

/* 模块 b 在自己的 data 段定义 ext。 */
static void build_seg_b(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "data");
    nn += name8(names + nn, "DATA");
    rec(b, 0x96, names, nn);
    add_segdef(b, 2, 2, 3);
    add_pubdef(b, 1, "ext", 0);
    static const uint8_t data[2] = {0xAA, 0xBB};
    add_ledata(b, 1, 0, data, sizeof data);
    add_modend(b);
}

static void add_lnames_group(Buf *b) {
    uint8_t p[128];
    size_t n = 0;
    p[n++] = 0;
    n += name8(p + n, "code");
    n += name8(p + n, "CODE");
    n += name8(p + n, "data");
    n += name8(p + n, "DATA");
    n += name8(p + n, "bss");
    n += name8(p + n, "BSS");
    n += name8(p + n, "dgroup");
    rec(b, 0x96, p, n);
}

static void add_grpdef(Buf *b, uint8_t name_idx, const uint8_t *segs, size_t cnt) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = name_idx;
    for (size_t i = 0; i < cnt; i++) {
        p[n++] = 0xFF;
        p[n++] = segs[i];
    }
    rec(b, 0x9A, p, n);
}

static void add_pubdef_group(Buf *b, uint8_t group, uint8_t seg, const char *name, uint16_t off) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = group;
    p[n++] = seg;
    n += name8(p + n, name);
    put16(p + n, off);
    n += 2;
    p[n++] = 0;
    rec(b, 0x90, p, n);
}

/* 模块 ga：code/data/bss，组 dgroup = {data,bss}（data 非首节）。
 * 覆盖组 frame、组 target 与跨模块外部组引用。 */
static void build_group_a(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames_group(b); /* 1 空, 2 code, 3 CODE, 4 data, 5 DATA,
                          * 6 bss, 7 BSS, 8 dgroup */
    add_segdef(b, 13, 2, 3);
    add_segdef(b, 4, 4, 5);
    add_segdef(b, 4, 6, 7);
    static const uint8_t members[] = {2, 3};
    add_grpdef(b, 8, members, 2);
    add_pubdef_group(b, 0, 1, "start", 0);
    add_pubdef_group(b, 1, 2, "msg", 2);
    add_pubdef_group(b, 1, 3, "buf", 0);
    add_extdef(b, "extmsg", "unused");
    static const uint8_t code[13] = {0xB8, 0x00, 0x00, 0xBA, 0x00, 0x00, 0x00,
                                     0x00, 0xBA, 0x00, 0x00, 0x00, 0x00};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {
        0xC8, 0x01, 0x55, 0x01,       /* mov ax,dgroup */
        0xC4, 0x04, 0x14, 0x01, 0x03, /* mov dx,buf：frame 组 */
        0xC8, 0x06, 0x55, 0x01,       /* dw SEG buf：组 */
        0xC4, 0x09, 0x56, 0x01,       /* mov dx,extmsg：外部 */
        0xC8, 0x0B, 0x56, 0x01        /* dw SEG extmsg：外部 */
    };
    add_fixupp(b, fix, sizeof fix);
    static const uint8_t data[4] = {0x34, 0x12, 0x78, 0x56};
    add_ledata(b, 2, 0, data, sizeof data);
    add_modend(b);
}

/* 模块 gb：同名 data 节并入 ga 的 data，组按名合并。 */
static void build_group_b(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "data");
    nn += name8(names + nn, "DATA");
    nn += name8(names + nn, "dgroup");
    rec(b, 0x96, names, nn); /* 1 空, 2 data, 3 DATA, 4 dgroup */
    add_segdef(b, 2, 2, 3);
    static const uint8_t members[] = {1};
    add_grpdef(b, 4, members, 1);
    add_pubdef_group(b, 1, 1, "extmsg", 0);
    static const uint8_t data[2] = {0xAA, 0xBB};
    add_ledata(b, 1, 0, data, sizeof data);
    add_modend(b);
}

typedef struct {
    int errors;
    char last_code[8];
} Capture;

static void capture_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
    Capture *c = (Capture *)user;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    if (level > 0) {
        c->errors++;
    }
    snprintf(c->last_code, sizeof c->last_code, "%s", code ? code : "");
}

static void test_merge_and_layout(Capture *cap) {
    Buf a, b;
    build_a(&a);
    build_b(&b);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(link_omf_load_mem("b.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.bits, 16);
    CHECK_I64(img.n_secs, 2);
    CHECK_STR(img.secs[0].name, "code");
    CHECK_STR(img.secs[1].name, "data");
    CHECK_I64(img.secs[0].size, 16);
    CHECK_I64(img.secs[1].size, 4);

    int st = link_sym_find(&img, "start");
    int ot = link_sym_find(&img, "other");
    int ms = link_sym_find(&img, "msg");
    CHECK(st >= 0 && ot >= 0 && ms >= 0);
    if (st >= 0 && ot >= 0 && ms >= 0) {
        CHECK_I64(img.syms[st].sec, 0);
        CHECK_I64(img.syms[st].off, 0);
        CHECK_I64(img.syms[ot].sec, 0);
        CHECK_I64(img.syms[ot].off, 15);
        CHECK_I64(img.syms[ms].sec, 1);
        CHECK_I64(img.syms[ms].off, 2);
    }
    CHECK_I64(img.secs[0].n_relocs, 3);
    if (img.secs[0].n_relocs == 3) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_PC16);
        CHECK_I64(img.secs[0].relocs[0].offset, 4);
        CHECK_STR(img.secs[0].relocs[0].sym, "other");
        CHECK_I64(img.secs[0].relocs[1].kind, LINK_R_ABS16);
        CHECK_I64(img.secs[0].relocs[1].offset, 7);
        CHECK_STR(img.secs[0].relocs[1].sym, "msg");
        CHECK_I64(img.secs[0].relocs[2].offset, 10);
    }

    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.entry_sec, 0);
    CHECK_I64(img.entry_off, 0);
    CHECK_I64(img.size_of_image, 20);
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want_code[] = {0xB8, 0x00, 0x4C, 0xE8, 0x09, 0x00, 0xBA, 0x02,
                                        0x00, 0xA1, 0x02, 0x00, 0xCD, 0x21, 0xCB, 0xCB};
    CHECK(memcmp(img.secs[0].data, want_code, sizeof want_code) == 0);
    static const uint8_t want_data[] = {0x34, 0x12, 0x78, 0x56};
    CHECK(memcmp(img.secs[1].data, want_data, sizeof want_data) == 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    CHECK_I64(out.len, 0x200 + 20);
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(h + 0), 0x5A4D);
    CHECK_I64(link_rd16(h + 2), 20);       /* 最后一页字节数 */
    CHECK_I64(link_rd16(h + 4), 2);        /* 页数 */
    CHECK_I64(link_rd16(h + 6), 0);        /* 重定位项数 */
    CHECK_I64(link_rd16(h + 8), 0x20);     /* 头段数 */
    CHECK_I64(link_rd16(h + 0x0A), 0x100); /* minalloc */
    CHECK_I64(link_rd16(h + 0x0C), 0xFFFF);
    CHECK_I64(link_rd16(h + 0x0E), 2); /* SS：镜像末段 + 1 */
    CHECK_I64(link_rd16(h + 0x10), 0x1000);
    CHECK_I64(link_rd16(h + 0x14), 0); /* IP */
    CHECK_I64(link_rd16(h + 0x16), 0); /* CS */
    CHECK_I64(link_rd16(h + 0x18), 0x1C);
    CHECK(memcmp(h + 0x200, want_code, 16) == 0);
    CHECK(memcmp(h + 0x210, want_data, 4) == 0);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_com(Capture *cap) {
    Buf c;
    build_com(&c);
    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("c.obj", c.b, c.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK(link_omf_layout(&img, "start", true));
    CHECK_I64(img.entry_off, 0);
    CHECK(link_omf_relocs_apply(&img, true));
    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, true, &out));
    CHECK_I64(out.len, 5);
    const uint8_t *p = (const uint8_t *)out.data;
    static const uint8_t code[] = {0xB8, 0x00, 0x4C, 0xCD, 0x21};
    CHECK(memcmp(p, code, sizeof code) == 0);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_com_reloc(Capture *cap) {
    /* 段内绝对 16 位偏移在 .COM 中要叠加装入偏移 0x100。 */
    Buf c;
    memset(&c, 0, sizeof c);
    add_theader(&c);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    rec(&c, 0x96, names, nn);
    add_segdef(&c, 5, 2, 3);
    add_pubdef(&c, 1, "start", 0);
    add_pubdef(&c, 1, "msg", 3);
    static const uint8_t code[] = {0xBA, 0x03, 0x00, 0xCD, 0x21};
    add_ledata(&c, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {0xC4, 0x01, 0x54, 0x01};
    add_fixupp(&c, fix, sizeof fix);
    add_modend(&c);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("c.obj", c.b, c.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK(link_omf_layout(&img, "start", true));
    CHECK(link_omf_relocs_apply(&img, true));
    CHECK_I64(img.secs[0].data[1], 0x03);
    CHECK_I64(img.secs[0].data[2], 0x01); /* 0x0103 */
    link_image_free(&img);
}

static void test_seg_fixup(Capture *cap) {
    Buf a, b;
    build_seg_a(&a);
    build_seg_b(&b);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(link_omf_load_mem("b.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_STR(img.secs[0].name, "code");
    CHECK_STR(img.secs[1].name, "data");
    CHECK_I64(img.secs[0].n_relocs, 2);
    if (img.secs[0].n_relocs == 2) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_SEG16);
        CHECK_I64(img.secs[0].relocs[0].offset, 0);
        CHECK_STR(img.secs[0].relocs[0].sym, "ext");
        CHECK_I64(img.secs[0].relocs[1].kind, LINK_R_SEG16);
        CHECK_I64(img.secs[0].relocs[1].offset, 2);
        CHECK(img.secs[0].relocs[1].sym == NULL);
        CHECK_I64(img.secs[0].relocs[1].target_sec, 1);
    }

    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.secs[0].rva, 0);
    CHECK_I64(img.secs[1].rva, 16);
    CHECK_I64(img.size_of_image, 20);
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want_code[] = {0x01, 0x00, 0x01, 0x00};
    CHECK(memcmp(img.secs[0].data, want_code, sizeof want_code) == 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(out.len, 0x200 + 20);
    CHECK_I64(link_rd16(h + 0x06), 2); /* 重定位项数 */
    CHECK_I64(link_rd16(h + 0x08), 0x20);
    CHECK_I64(link_rd16(h + 0x18), 0x1C);
    CHECK_I64(link_rd16(h + 0x1C), 0); /* 项 1：code 内偏移 0、段号 0 */
    CHECK_I64(link_rd16(h + 0x1E), 0);
    CHECK_I64(link_rd16(h + 0x20), 2); /* 项 2：code 内偏移 2、段号 0 */
    CHECK_I64(link_rd16(h + 0x22), 0);
    CHECK(memcmp(h + 0x200, want_code, 4) == 0);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_group(Capture *cap) {
    Buf a, b;
    build_group_a(&a);
    build_group_b(&b);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("ga.obj", a.b, a.n, &img));
    CHECK(link_omf_load_mem("gb.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_groups, 1);
    CHECK_STR(img.groups[0].name, "dgroup");
    CHECK_I64(img.groups[0].n_secs, 2);
    CHECK_I64(img.n_secs, 3);
    CHECK_STR(img.secs[0].name, "code");
    CHECK_STR(img.secs[1].name, "data");
    CHECK_STR(img.secs[2].name, "bss");
    CHECK_I64(img.groups[0].secs[0], 1);
    CHECK_I64(img.groups[0].secs[1], 2);

    CHECK_I64(img.secs[0].n_relocs, 5);
    if (img.secs[0].n_relocs == 5) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_SEG16);
        CHECK_I64(img.secs[0].relocs[0].frame_kind, LINK_FRAME_GROUP);
        CHECK_I64(img.secs[0].relocs[1].kind, LINK_R_ABS16);
        CHECK_I64(img.secs[0].relocs[1].frame_kind, LINK_FRAME_GROUP);
        CHECK_I64(img.secs[0].relocs[1].target_sec, 2);
        CHECK_I64(img.secs[0].relocs[2].kind, LINK_R_SEG16);
        CHECK_I64(img.secs[0].relocs[2].frame_kind, LINK_FRAME_GROUP);
        CHECK_I64(img.secs[0].relocs[3].frame_kind, LINK_FRAME_TARGET);
        CHECK_STR(img.secs[0].relocs[3].sym, "extmsg");
        CHECK_I64(img.secs[0].relocs[4].kind, LINK_R_SEG16);
        CHECK_I64(img.secs[0].relocs[4].frame_kind, LINK_FRAME_TARGET);
        CHECK_STR(img.secs[0].relocs[4].sym, "extmsg");
    }

    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.secs[0].rva, 0);
    CHECK_I64(img.secs[1].rva, 16);
    CHECK_I64(img.secs[2].rva, 32);
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want_code[] = {0xB8, 0x01, 0x00, 0xBA, 0x10, 0x00, 0x01,
                                        0x00, 0xBA, 0x04, 0x00, 0x01, 0x00};
    CHECK(memcmp(img.secs[0].data, want_code, sizeof want_code) == 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(out.len, 0x200 + 36);
    CHECK_I64(link_rd16(h + 0x06), 3); /* 组 target 仍产生 MZ 表项 */
    CHECK_I64(link_rd16(h + 0x1C), 0x01);
    CHECK_I64(link_rd16(h + 0x1E), 0);
    CHECK_I64(link_rd16(h + 0x20), 0x06);
    CHECK_I64(link_rd16(h + 0x22), 0);
    CHECK_I64(link_rd16(h + 0x24), 0x0B);
    CHECK_I64(link_rd16(h + 0x26), 0);
    CHECK(memcmp(h + 0x200, want_code, sizeof want_code) == 0);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_group_reorder(Capture *cap) {
    Buf b;
    memset(&b, 0, sizeof b);
    add_theader(&b);
    uint8_t names[64];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    nn += name8(names + nn, "data");
    nn += name8(names + nn, "DATA");
    nn += name8(names + nn, "bss");
    nn += name8(names + nn, "BSS");
    nn += name8(names + nn, "extra");
    nn += name8(names + nn, "DATA");
    nn += name8(names + nn, "dgroup");
    rec(&b, 0x96, names, nn); /* 1 空 2 code 3 CODE 4 data 5 DATA 6 bss
                               * 7 BSS 8 extra 9 DATA 10 dgroup */
    add_segdef(&b, 1, 2, 3);
    add_segdef(&b, 1, 4, 5);
    add_segdef(&b, 1, 6, 7);
    add_segdef(&b, 1, 8, 9);
    static const uint8_t members[] = {2, 4}; /* data、extra（原下标 1、3） */
    add_grpdef(&b, 10, members, 2);
    add_pubdef_group(&b, 0, 1, "start", 0);
    static const uint8_t code[1] = {0x90};
    add_ledata(&b, 1, 0, code, sizeof code);
    add_modend(&b);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("g.obj", b.b, b.n, &img));
    cap->errors = 0;
    /* 组自动重排（ADR-0223 D10）：data/extra 合成连续块，bss 后移。 */
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_secs, 4);
    CHECK_STR(img.secs[0].name, "code");
    CHECK_STR(img.secs[1].name, "data");
    CHECK_STR(img.secs[2].name, "extra");
    CHECK_STR(img.secs[3].name, "bss");
    CHECK_I64(img.secs[0].rva, 0);
    CHECK_I64(img.secs[1].rva, 16);
    CHECK_I64(img.secs[2].rva, 32);
    CHECK_I64(img.secs[3].rva, 48);
    CHECK_I64(img.groups[0].secs[0], 1);
    CHECK_I64(img.groups[0].secs[1], 2);
    CHECK_I64(link_group_base(&img, 0), 16);
    link_image_free(&img);
}

static void test_mz_reloc_expand(Capture *cap) {
    /* 重定位表超出 512 字节头时按 paragraph 扩展，镜像随头后移。 */
    (void)cap;
    LinkImage img;
    link_image_init(&img, 0);
    img.bits = 16;
    int c = link_section_find_or_add(&img, "code", 0, 16, false);
    CHECK(c >= 0);
    uint8_t body[254];
    memset(body, 0, sizeof body);
    CHECK(link_section_append(&img, c, body, sizeof body, 16));
    CHECK(link_sym_add(&img, "start", c, 0, 1, true) >= 0);
    for (int i = 0; i < 127; i++) {
        CHECK(link_reloc_add(&img, c, LINK_R_SEG16, (uint32_t)(i * 2), 0, NULL, c));
    }
    CHECK(link_omf_layout(&img, "start", false));
    CHECK(link_omf_relocs_apply(&img, false));
    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(h + 0x06), 127);
    CHECK_I64(link_rd16(h + 0x08), 34); /* ceil((0x1C + 4*127) / 16) */
    CHECK_I64(out.len, 34 * 16 + 254);
    CHECK_I64(link_rd16(h + 0x1C + 126 * 4), 252);
    CHECK_I64(link_rd16(h + 0x1C + 126 * 4 + 2), 0);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_com_seg_error(Capture *cap) {
    /* .COM 不能含段基址修正（LK028）。 */
    Buf c;
    memset(&c, 0, sizeof c);
    add_theader(&c);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    rec(&c, 0x96, names, nn);
    add_segdef(&c, 2, 2, 3);
    add_pubdef(&c, 1, "start", 0);
    static const uint8_t code[2] = {0, 0};
    add_ledata(&c, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {0xC8, 0x00, 0x54, 0x01};
    add_fixupp(&c, fix, sizeof fix);
    add_modend(&c);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("c.obj", c.b, c.n, &img));
    CHECK(link_omf_layout(&img, "start", true));
    cap->errors = 0;
    CHECK(!link_omf_relocs_apply(&img, true));
    CHECK_STR(cap->last_code, "LK028");
    link_image_free(&img);
}

/* 16 位远指针（ADR-0229）：单条 LOC=3 在 MZ 中回填偏移与段落号，
 * 选择子字段进入 MZ 重定位表；.COM 拒绝。 */
static void build_far16(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b); /* 0, code, CODE, data, DATA -> 1..5 */
    add_segdef(b, 4, 2, 3);
    add_segdef(b, 8, 4, 5);
    add_pubdef(b, 1, "start", 0);
    static const uint8_t code[5] = {0x9A, 4, 0, 0, 0};
    add_ledata(b, 1, 0, code, sizeof code);
    /* LOC=3、M=1、FRAME=TARGET、P=1、段目标 2。 */
    static const uint8_t fix[] = {0xCC, 0x01, 0x54, 0x02};
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

static void test_far16_link(Capture *cap) {
    Buf a;
    build_far16(&a);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.secs[0].n_relocs, 1);
    if (img.secs[0].n_relocs == 1) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_FAR16);
        CHECK_I64(img.secs[0].relocs[0].offset, 1);
        CHECK(img.secs[0].relocs[0].sym == NULL);
        CHECK_I64(img.secs[0].relocs[0].target_sec, 1);
        CHECK_I64(img.secs[0].relocs[0].addend, 4);
    }
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.secs[1].rva, 16);
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want[] = {0x9A, 4, 0, 1, 0};
    CHECK(memcmp(img.secs[0].data, want, sizeof want) == 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(h + 0x06), 1); /* 选择子字段需要装入段修正 */
    CHECK_I64(link_rd16(h + 0x1C), 3); /* 项在选择子字段：偏移 1 + 2 */
    CHECK_I64(link_rd16(h + 0x1E), 0);
    sbuf_free(&out);
    link_image_free(&img);

    /* .COM 拒绝远指针：装入段不可知。 */
    Buf c;
    memset(&c, 0, sizeof c);
    add_theader(&c);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    rec(&c, 0x96, names, nn);
    add_segdef(&c, 4, 2, 3);
    add_pubdef(&c, 1, "start", 0);
    static const uint8_t ccode[5] = {0x9A, 0, 0, 0, 0};
    add_ledata(&c, 1, 0, ccode, sizeof ccode);
    static const uint8_t cfix[] = {0xCC, 0x01, 0x54, 0x01};
    add_fixupp(&c, cfix, sizeof cfix);
    add_modend(&c);
    LinkImage cimg;
    link_image_init(&cimg, 0);
    CHECK(link_omf_load_mem("c.obj", c.b, c.n, &cimg));
    CHECK(link_omf_layout(&cimg, "start", true));
    cap->errors = 0;
    CHECK(!link_omf_relocs_apply(&cimg, true));
    CHECK_STR(cap->last_code, "LK028");
    link_image_free(&cimg);
    cap->errors = 0;
}

static void add_comdef(Buf *b, const char *name, uint32_t count, uint32_t align) {
    uint8_t p[64];
    size_t n = 0;
    n += name8(p + n, name);
    p[n++] = 0;    /* type index */
    p[n++] = 0x61; /* near communal */
    if (count < 0x80) {
        p[n++] = (uint8_t)count;
    } else if (count <= 0xFFFF) {
        p[n++] = 0x81;
        put16(p + n, (uint16_t)count);
        n += 2;
    } else {
        p[n++] = 0x88;
        put32le(p + n, count);
        n += 4;
    }
    if (align < 0x80) {
        p[n++] = (uint8_t)align;
    } else {
        p[n++] = 0x81;
        put16(p + n, (uint16_t)align);
        n += 2;
    }
    rec(b, 0xB0, p, n);
}

/* ca：code 段内 dw buf（外部索引 2 = COMDEF），另有未用 EXTDEF。
 * COMDEF 故意写在 EXTDEF 之前，验证索引空间与记录顺序无关。 */
static void build_common_a(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b); /* 1 空, 2 code, 3 CODE, 4 data, 5 DATA */
    add_segdef(b, 4, 2, 3);
    add_pubdef(b, 1, "start", 0);
    add_comdef(b, "buf", 2, 4); /* 8 字节、对齐 4 */
    /* 单条 EXTDEF：外部索引 1；公共 buf 因此是索引 2。 */
    uint8_t ep[16];
    size_t en = name8(ep, "unused");
    ep[en++] = 0;
    rec(b, 0x8C, ep, en);
    static const uint8_t code[4] = {0, 0, 0, 0};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {0xC4, 0x00, 0x56, 0x02};
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

/* cb：只声明更大的同名公共，验证取最大 size/最严对齐。 */
static void build_common_b(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_comdef(b, "buf", 2, 8); /* 16 字节、对齐 8 */
    add_modend(b);
}

/* cc：真实定义 buf，验证真实定义优先。 */
static void build_common_def(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "data");
    nn += name8(names + nn, "DATA");
    rec(b, 0x96, names, nn);
    add_segdef(b, 2, 2, 3);
    add_pubdef(b, 1, "buf", 0);
    static const uint8_t data[2] = {0xAA, 0xBB};
    add_ledata(b, 1, 0, data, sizeof data);
    add_modend(b);
}

static void test_common_merge(Capture *cap) {
    Buf a, b;
    build_common_a(&a);
    build_common_b(&b);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("ca.obj", a.b, a.n, &img));
    CHECK(link_omf_load_mem("cb.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);

    int buf = link_sym_find(&img, "buf");
    CHECK(buf >= 0);
    if (buf >= 0) {
        CHECK(img.syms[buf].common);
        CHECK_I64(img.syms[buf].common_size, 16); /* max(8, 16) */
        CHECK_I64(img.syms[buf].common_align, 8); /* max(4, 8) */
        CHECK_I64(img.syms[buf].sec, -1);
    }
    /* FIXUPP 的外部索引 2 指到 COMDEF（记录顺序无关）。 */
    CHECK_I64(img.secs[0].n_relocs, 1);
    if (img.secs[0].n_relocs == 1) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_ABS16);
        CHECK_STR(img.secs[0].relocs[0].sym, "buf");
    }

    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.n_secs, 2);
    CHECK_STR(img.secs[0].name, "code");
    CHECK_STR(img.secs[1].name, ".common");
    CHECK(img.secs[1].bss);
    CHECK_I64(img.secs[1].size, 16);
    CHECK_I64(img.secs[1].rva, 16);
    CHECK_I64(img.size_of_image, 32);
    if (buf >= 0) {
        CHECK_I64(img.syms[buf].sec, 1);
        CHECK_I64(img.syms[buf].off, 0);
    }
    CHECK(link_omf_relocs_apply(&img, false));
    CHECK_I64(img.secs[0].data[0], 0);
    CHECK_I64(img.secs[0].data[1], 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    CHECK_I64(out.len, 0x200 + 32);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_common_real_def(Capture *cap) {
    Buf a, d;
    build_common_a(&a);
    build_common_def(&d);

    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("ca.obj", a.b, a.n, &img));
    CHECK(link_omf_load_mem("cc.obj", d.b, d.n, &img));
    CHECK_I64(cap->errors, 0);

    int buf = link_sym_find(&img, "buf");
    CHECK(buf >= 0);
    if (buf >= 0) {
        CHECK(!img.syms[buf].common); /* 真实定义取代公共 */
        CHECK_I64(img.syms[buf].sec, 1);
        CHECK_I64(img.syms[buf].off, 0);
    }
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.n_secs, 2); /* 不再创建 .common */
    CHECK_STR(img.secs[1].name, "data");
    CHECK(link_omf_relocs_apply(&img, false));
    CHECK_I64(img.secs[0].data[0], 0);
    CHECK_I64(img.secs[0].data[1], 0);
    link_image_free(&img);
}

static void test_common_com_error(Capture *cap) {
    Buf a;
    build_common_a(&a);
    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("ca.obj", a.b, a.n, &img));
    cap->errors = 0;
    CHECK(!link_omf_layout(&img, "start", true));
    CHECK_STR(cap->last_code, "LK028");
    link_image_free(&img);
}

/* cg：唯一组 dgroup = {data,bss}，公共 buf 由 code 引用（ADR-0223 D12）。 */
static void build_common_group(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames_group(b); /* 1 空, 2 code, 3 CODE, 4 data, 5 DATA,
                          * 6 bss, 7 BSS, 8 dgroup */
    add_segdef(b, 4, 2, 3);
    add_segdef(b, 2, 4, 5);
    add_segdef(b, 2, 6, 7);
    static const uint8_t members[] = {2, 3};
    add_grpdef(b, 8, members, 2);
    add_pubdef_group(b, 0, 1, "start", 0);
    add_comdef(b, "buf", 2, 2); /* 4 字节、对齐 2 */
    static const uint8_t code[4] = {0, 0, 0, 0};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {
        0xC4, 0x00, 0x56, 0x01, /* mov dx,buf：外部目标、frame 目标 */
        0xC8, 0x02, 0x56, 0x01  /* mov ax,SEG buf */
    };
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

static void test_common_group_join(Capture *cap) {
    Buf g;
    build_common_group(&g);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("cg.obj", g.b, g.n, &img));
    CHECK_I64(cap->errors, 0);
    int buf = link_sym_find(&img, "buf");
    CHECK(buf >= 0);
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_secs, 4);
    CHECK_STR(img.secs[3].name, ".common");
    CHECK_I64(img.secs[3].size, 4);
    CHECK_I64(img.secs[3].rva, 48);
    CHECK_I64(img.groups[0].n_secs, 3);
    CHECK_I64(link_group_of_sec(&img, 3), 0);
    CHECK_I64(link_group_base(&img, 0), 16);
    if (buf >= 0) {
        CHECK_I64(img.syms[buf].sec, 3);
        CHECK_I64(img.syms[buf].off, 0);
    }
    CHECK(link_omf_relocs_apply(&img, false));
    CHECK_I64(img.secs[0].data[0], 32); /* .common 相对组基址 */
    CHECK_I64(img.secs[0].data[1], 0);
    CHECK_I64(img.secs[0].data[2], 1); /* 组段落值 */
    CHECK_I64(img.secs[0].data[3], 0);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_mz_build(&img, false, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(h + 0x06), 1); /* SEG buf 产生 1 条表项 */
    CHECK_I64(link_rd16(h + 0x1C), 2);
    CHECK_I64(link_rd16(h + 0x1E), 0);
    sbuf_free(&out);
    link_image_free(&img);
}

/* cm：两个组 g1/g2；公共符号不应并入任何组（ADR-0223 D12 的反例）。 */
static void build_common_multi_group(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    uint8_t names[64];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    nn += name8(names + nn, "data");
    nn += name8(names + nn, "DATA");
    nn += name8(names + nn, "bss");
    nn += name8(names + nn, "BSS");
    nn += name8(names + nn, "g1");
    nn += name8(names + nn, "g2");
    rec(b, 0x96, names, nn); /* 1 空 2 code 3 CODE 4 data 5 DATA
                              * 6 bss 7 BSS 8 g1 9 g2 */
    add_segdef(b, 4, 2, 3);
    add_segdef(b, 2, 4, 5);
    add_segdef(b, 2, 6, 7);
    static const uint8_t m1[] = {2};
    static const uint8_t m2[] = {3};
    add_grpdef(b, 8, m1, 1);
    add_grpdef(b, 9, m2, 1);
    add_pubdef_group(b, 0, 1, "start", 0);
    add_comdef(b, "buf", 2, 2);
    static const uint8_t code[2] = {0, 0};
    add_ledata(b, 1, 0, code, sizeof code);
    static const uint8_t fix[] = {0xC4, 0x00, 0x56, 0x01};
    add_fixupp(b, fix, sizeof fix);
    add_modend(b);
}

static void test_common_multi_group(Capture *cap) {
    Buf g;
    build_common_multi_group(&g);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("cm.obj", g.b, g.n, &img));
    CHECK_I64(cap->errors, 0);
    int buf = link_sym_find(&img, "buf");
    CHECK(buf >= 0);
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_groups, 2);
    CHECK_I64(img.n_secs, 4);
    CHECK_STR(img.secs[3].name, ".common");
    CHECK_I64(img.secs[3].rva, 48);
    CHECK_I64(link_group_of_sec(&img, 3), -1);
    CHECK_I64(img.groups[0].n_secs, 1);
    CHECK_I64(img.groups[1].n_secs, 1);
    if (buf >= 0) {
        CHECK_I64(img.syms[buf].sec, 3);
        CHECK_I64(img.syms[buf].off, 0);
    }
    CHECK(link_omf_relocs_apply(&img, false));
    CHECK_I64(img.secs[0].data[0], 0); /* 独立 .common：节内偏移 0 */
    CHECK_I64(img.secs[0].data[1], 0);
    link_image_free(&img);
}

static void add_lidata(Buf *b, uint8_t seg, uint16_t off, const uint8_t *block, size_t n) {
    uint8_t p[1024];
    p[0] = seg;
    put16(p + 1, off);
    memcpy(p + 3, block, n);
    rec(b, 0xA2, p, n + 3);
}

static void build_lidata_mod(Buf *b, const uint8_t *blk, size_t n) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames(b);
    add_segdef(b, 16, 2, 3);
    add_lidata(b, 1, 0, blk, n);
    add_modend(b);
}

static void test_lidata(Capture *cap) {
    /* ADR-0223 D13：两个顶层平铺块展开 8 字节，紧随 FIXUPP 按展开后的
     * 偏移 2 定位，回填目标段（段 2，rva 16）的 16 位偏移。 */
    static const uint8_t blk[] = {0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
                                  0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00};
    Buf b;
    memset(&b, 0, sizeof b);
    add_theader(&b);
    add_lnames(&b);
    add_segdef(&b, 16, 2, 3);
    add_segdef(&b, 16, 4, 5);
    add_pubdef(&b, 1, "start", 0);
    add_lidata(&b, 1, 0, blk, sizeof blk);
    static const uint8_t fix[] = {0xC4, 0x02, 0x50, 0x02, 0x04, 0x00};
    add_fixupp(&b, fix, sizeof fix);
    add_modend(&b);

    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("lid.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.secs[0].size, 16);
    CHECK_I64(img.secs[0].n_relocs, 1);
    if (img.secs[0].n_relocs == 1) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_ABS16);
        CHECK_I64(img.secs[0].relocs[0].offset, 2);
        CHECK_I64(img.secs[0].relocs[0].target_sec, 1);
    }
    CHECK(link_omf_layout(&img, "start", false));
    CHECK(link_omf_relocs_apply(&img, false));
    CHECK_I64(img.secs[0].data[0], 0);
    CHECK_I64(img.secs[0].data[2], 0x04);
    CHECK_I64(img.secs[0].data[3], 0x00);
    CHECK_I64(img.secs[0].data[6], 0);
    link_image_free(&img);
}

static void test_lidata_nested(Capture *cap) {
    /* 嵌套块：顶层 repeat 2 + 2 个子块，各 repeat 3，展开 12 字节。 */
    static const uint8_t blk[] = {0x02, 0x00, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00,
                                  0x01, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x01, 0xBB};
    Buf b;
    build_lidata_mod(&b, blk, sizeof blk);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("lidn.obj", b.b, b.n, &img));
    CHECK_I64(cap->errors, 0);
    static const uint8_t want[] = {0xAA, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB,
                                   0xAA, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB};
    CHECK_I64(img.secs[0].size, 16);
    CHECK(memcmp(img.secs[0].data, want, sizeof want) == 0);
    link_image_free(&img);
}

static void test_lidata_errors(Capture *cap) {
    LinkImage img;
    Buf b;

    /* repeat 为 0 -> LK024。 */
    static const uint8_t zero_repeat[] = {0x00, 0x00, 0x00, 0x00, 0x01, 0xAA};
    build_lidata_mod(&b, zero_repeat, sizeof zero_repeat);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lid0.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 字面块 count 为 0 -> LK024。 */
    static const uint8_t zero_count[] = {0x01, 0x00, 0x00, 0x00, 0x00};
    build_lidata_mod(&b, zero_count, sizeof zero_count);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lidc.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 字面数据截断 -> LK024。 */
    static const uint8_t trunc[] = {0x01, 0x00, 0x00, 0x00, 0x02, 0xAA};
    build_lidata_mod(&b, trunc, sizeof trunc);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lidtr.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 展开超过 64 KiB -> LK024。 */
    static const uint8_t big[] = {0xFF, 0xFF, 0x00, 0x00, 0x02, 0xAA, 0xBB};
    build_lidata_mod(&b, big, sizeof big);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lidbig.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 目标为 BSS 段 -> LK024。 */
    uint8_t names[64];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "bss");
    nn += name8(names + nn, "BSS");
    static const uint8_t blk[] = {0x01, 0x00, 0x00, 0x00, 0x01, 0xAA};
    memset(&b, 0, sizeof b);
    add_theader(&b);
    rec(&b, 0x96, names, nn);
    add_segdef(&b, 16, 2, 3);
    add_lidata(&b, 1, 0, blk, sizeof blk);
    add_modend(&b);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lidbss.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 嵌套超过 32 层 -> LK024。 */
    uint8_t deep[512];
    size_t dn = 0;
    deep[dn++] = 0x01;
    deep[dn++] = 0x00;
    deep[dn++] = 0x00;
    deep[dn++] = 0x00;
    deep[dn++] = 0x01;
    deep[dn++] = 0xAA;
    for (int i = 0; i < 34; i++) {
        memmove(deep + 4, deep, dn);
        deep[0] = 0x01;
        deep[1] = 0x00;
        deep[2] = 0x01;
        deep[3] = 0x00;
        dn += 4;
    }
    build_lidata_mod(&b, deep, dn);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("lidd.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);
}

static void test_lib_pull(Capture *cap) {
    Buf a, b, unused, lib;
    build_a(&a);
    build_b(&b);
    build_unused(&unused);
    LibSpec ms[2];
    memset(ms, 0, sizeof ms);
    ms[0].data = unused.b;
    ms[0].len = unused.n;
    ms[0].name = "unused.obj";
    ms[0].syms[0] = "unused";
    ms[0].n_syms = 1;
    ms[1].data = b.b;
    ms[1].len = b.n;
    ms[1].name = "b.obj";
    ms[1].syms[0] = "other";
    ms[1].syms[1] = "msg";
    ms[1].n_syms = 2;
    lib_build(&lib, ms, 2, 2, false);

    LinkLib l;
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("lib.lib", lib.b, lib.n, &l));
    CHECK_I64(l.n_members, 2);
    CHECK_I64(l.n_syms, 3);
    CHECK(!l.members[0].loaded && !l.members[1].loaded);

    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(link_lib_resolve_omf(&img, &l, 1));
    CHECK_I64(cap->errors, 0);
    /* 只拉定义 other/msg 的成员；unused 成员不进入镜像。 */
    CHECK_I64(img.n_inputs, 2);
    CHECK(l.members[1].loaded);
    CHECK(!l.members[0].loaded);
    CHECK_I64(img.n_secs, 2);
    CHECK_I64(img.secs[0].size, 16);
    CHECK_I64(img.secs[1].size, 4);

    CHECK(link_omf_layout(&img, "start", false));
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want_code[] = {0xB8, 0x00, 0x4C, 0xE8, 0x09, 0x00, 0xBA, 0x02,
                                        0x00, 0xA1, 0x02, 0x00, 0xCD, 0x21, 0xCB, 0xCB};
    CHECK(memcmp(img.secs[0].data, want_code, sizeof want_code) == 0);
    static const uint8_t want_data[] = {0x34, 0x12, 0x78, 0x56};
    CHECK(memcmp(img.secs[1].data, want_data, sizeof want_data) == 0);
    link_image_free(&img);
    link_lib_free(&l);
}

static void test_lib_iterate(Capture *cap) {
    Buf mainb, otherb, deepb, lib;
    build_iter_main(&mainb);
    build_iter_other(&otherb);
    build_iter_deep(&deepb);
    LibSpec ms[2];
    memset(ms, 0, sizeof ms);
    /* deep 排在 other 之前：第一轮扫描时 deep 尚未未定义，必须第二轮拉取。 */
    ms[0].data = deepb.b;
    ms[0].len = deepb.n;
    ms[0].name = "deep.obj";
    ms[0].syms[0] = "deep";
    ms[0].n_syms = 1;
    ms[1].data = otherb.b;
    ms[1].len = otherb.n;
    ms[1].name = "other.obj";
    ms[1].syms[0] = "other";
    ms[1].n_syms = 1;
    lib_build(&lib, ms, 2, 0, false);

    LinkLib l;
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("iter.lib", lib.b, lib.n, &l));
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("m.obj", mainb.b, mainb.n, &img));
    CHECK(link_lib_resolve_omf(&img, &l, 1));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_inputs, 3);
    CHECK(l.members[0].loaded && l.members[1].loaded);

    int ot = link_sym_find(&img, "other");
    int dp = link_sym_find(&img, "deep");
    CHECK(ot >= 0 && dp >= 0);
    if (ot >= 0 && dp >= 0) {
        CHECK_I64(img.syms[ot].sec, 0);
        CHECK_I64(img.syms[ot].off, 4);
        CHECK_I64(img.syms[dp].sec, 0);
        CHECK_I64(img.syms[dp].off, 8);
    }
    CHECK(link_omf_layout(&img, "start", false));
    CHECK_I64(img.size_of_image, 9);
    CHECK(link_omf_relocs_apply(&img, false));
    static const uint8_t want[] = {0xE8, 0x01, 0x00, 0xCB, 0xE8, 0x01, 0x00, 0xCB, 0xCB};
    CHECK(memcmp(img.secs[0].data, want, sizeof want) == 0);
    link_image_free(&img);
    link_lib_free(&l);
}

static void test_lib_first_linker(Capture *cap) {
    Buf a, b, lib;
    build_a(&a);
    build_b(&b);
    LibSpec ms[1];
    memset(ms, 0, sizeof ms);
    ms[0].data = b.b;
    ms[0].len = b.n;
    ms[0].name = "b.obj";
    ms[0].syms[0] = "other";
    ms[0].syms[1] = "msg";
    ms[0].n_syms = 2;
    lib_build(&lib, ms, 1, 1, false);

    LinkLib l;
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("first.lib", lib.b, lib.n, &l));
    CHECK_I64(l.n_syms, 2);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(link_lib_resolve_omf(&img, &l, 1));
    CHECK_I64(cap->errors, 0);
    int ot = link_sym_find(&img, "other");
    int msym = link_sym_find(&img, "msg");
    CHECK(ot >= 0 && msym >= 0);
    link_image_free(&img);
    link_lib_free(&l);
}

static void test_lib_longnames(Capture *cap) {
    static const char *const long_name = "omf16_long_member_name.obj";
    Buf a, b, lib;
    build_a(&a);
    build_b(&b);
    LibSpec ms[1];
    memset(ms, 0, sizeof ms);
    ms[0].data = b.b;
    ms[0].len = b.n;
    ms[0].name = long_name;
    ms[0].syms[0] = "other";
    ms[0].syms[1] = "msg";
    ms[0].n_syms = 2;
    lib_build(&lib, ms, 1, 2, false);

    LinkLib l;
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("long.lib", lib.b, lib.n, &l));
    CHECK_I64(l.n_members, 1);
    CHECK_STR(l.members[0].name, long_name);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(link_lib_resolve_omf(&img, &l, 1));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.n_inputs, 2);
    link_image_free(&img);
    link_lib_free(&l);
}

static void test_lib_errors(Capture *cap) {
    Buf a, b, lib;
    build_a(&a);
    build_b(&b);
    LinkLib l;
    LinkImage img;

    /* 坏魔数。 */
    memset(&l, 0, sizeof l);
    cap->errors = 0;
    CHECK(!link_lib_load_mem("bad.lib", (const uint8_t *)"!<ar", 4, &l));
    CHECK_STR(cap->last_code, "LK029");
    link_lib_free(&l);

    /* 成员头截断。 */
    LibSpec ms[1];
    memset(ms, 0, sizeof ms);
    ms[0].data = b.b;
    ms[0].len = b.n;
    ms[0].name = "b.obj";
    ms[0].syms[0] = "other";
    ms[0].n_syms = 1;
    lib_build(&lib, ms, 1, 2, false);
    memset(&l, 0, sizeof l);
    cap->errors = 0;
    CHECK(!link_lib_load_mem("cut.lib", lib.b, 30, &l));
    CHECK_STR(cap->last_code, "LK029");
    link_lib_free(&l);

    /* 字典成员偏移非法。 */
    lib_build(&lib, ms, 1, 2, true);
    memset(&l, 0, sizeof l);
    cap->errors = 0;
    CHECK(!link_lib_load_mem("off.lib", lib.b, lib.n, &l));
    CHECK_STR(cap->last_code, "LK029");
    link_lib_free(&l);

    /* 没有链接成员，字典不可用。 */
    lib_build(&lib, ms, 1, 3, false);
    memset(&l, 0, sizeof l);
    cap->errors = 0;
    CHECK(!link_lib_load_mem("nolink.lib", lib.b, lib.n, &l));
    CHECK_STR(cap->last_code, "LK029");
    link_lib_free(&l);

    /* 被拉取成员不是 16 位 OMF -> LK030。 */
    static const uint8_t junk[] = {'n', 'o', 't', 'o', 'm', 'f'};
    memset(ms, 0, sizeof ms);
    ms[0].data = junk;
    ms[0].len = sizeof junk;
    ms[0].name = "junk.obj";
    ms[0].syms[0] = "other";
    ms[0].syms[1] = "msg";
    ms[0].n_syms = 2;
    lib_build(&lib, ms, 1, 0, false);
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("junk.lib", lib.b, lib.n, &l));
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(!link_lib_resolve_omf(&img, &l, 1));
    CHECK_STR(cap->last_code, "LK030");
    link_image_free(&img);
    link_lib_free(&l);

    /* 被拉取成员重复定义 start -> LK004。 */
    Buf dup;
    build_dup(&dup);
    memset(ms, 0, sizeof ms);
    ms[0].data = dup.b;
    ms[0].len = dup.n;
    ms[0].name = "dup.obj";
    ms[0].syms[0] = "other";
    ms[0].syms[1] = "start";
    ms[0].n_syms = 2;
    lib_build(&lib, ms, 1, 0, false);
    memset(&l, 0, sizeof l);
    CHECK(link_lib_load_mem("dup.lib", lib.b, lib.n, &l));
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK(!link_lib_resolve_omf(&img, &l, 1));
    CHECK_STR(cap->last_code, "LK004");
    link_image_free(&img);
    link_lib_free(&l);
}

static void test_errors(Capture *cap) {
    Buf a;
    build_a(&a);

    /* 校验和损坏 -> LK024。 */
    Buf bad = a;
    bad.b[bad.n - 1] ^= 0xFF;
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("bad.obj", bad.b, bad.n, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* 缺 MODEND -> LK024。 */
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("trunc.obj", a.b, a.n - 5, &img));
    CHECK_STR(cap->last_code, "LK024");
    link_image_free(&img);

    /* THREAD 子记录 -> LK025。 */
    Buf th;
    memset(&th, 0, sizeof th);
    add_theader(&th);
    uint8_t names[32];
    size_t nn = 0;
    names[nn++] = 0;
    nn += name8(names + nn, "code");
    nn += name8(names + nn, "CODE");
    rec(&th, 0x96, names, nn);
    add_segdef(&th, 2, 2, 3);
    static const uint8_t two[2] = {0, 0};
    add_ledata(&th, 1, 0, two, 2);
    static const uint8_t thread[] = {0x00};
    add_fixupp(&th, thread, sizeof thread);
    add_modend(&th);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("thread.obj", th.b, th.n, &img));
    CHECK_STR(cap->last_code, "LK025");
    link_image_free(&img);

    /* 段基址修正带目标位移（P=0）-> LK026。 */
    Buf seg;
    memset(&seg, 0, sizeof seg);
    add_theader(&seg);
    rec(&seg, 0x96, names, nn);
    add_segdef(&seg, 2, 2, 3);
    add_ledata(&seg, 1, 0, two, 2);
    static const uint8_t basefix[] = {0xC8, 0x00, 0x52, 0x01, 0x00, 0x00};
    add_fixupp(&seg, basefix, sizeof basefix);
    add_modend(&seg);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("seg.obj", seg.b, seg.n, &img));
    CHECK_STR(cap->last_code, "LK026");
    link_image_free(&img);

    /* 多段 .COM -> LK028。 */
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    cap->errors = 0;
    CHECK(!link_omf_layout(&img, "start", true));
    CHECK_STR(cap->last_code, "LK028");
    link_image_free(&img);

    /* 16 位 OMF 与 64 位镜像混用 -> LK013。 */
    link_image_init(&img, 0);
    img.bits = 64;
    cap->errors = 0;
    CHECK(!link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK_STR(cap->last_code, "LK013");
    link_image_free(&img);
}

/* ---- 32 位 OMF（ADR-0225） ------------------------------------------ */

static void add_lnames32(Buf *b) {
    uint8_t p[80];
    size_t n = 0;
    p[n++] = 0;
    n += name8(p + n, "code");
    n += name8(p + n, "CODE");
    n += name8(p + n, "data");
    n += name8(p + n, "DATA");
    n += name8(p + n, "bss");
    n += name8(p + n, "BSS");
    n += name8(p + n, "const");
    n += name8(p + n, "CONST");
    n += name8(p + n, "stack");
    n += name8(p + n, "STACK");
    n += name8(p + n, "odd");
    n += name8(p + n, "ODD");
    rec(b, 0x96, p, n);
}

static void add_segdef32(Buf *b, uint32_t len, uint8_t name, uint8_t cls, bool wide) {
    uint8_t p[8];
    p[0] = 0x69; /* A=3、C=2、P=1 */
    size_t n;
    if (wide) {
        put32le(p + 1, len);
        n = 5;
    } else {
        put16(p + 1, (uint16_t)len);
        n = 3;
    }
    p[n++] = name;
    p[n++] = cls;
    p[n++] = 1;
    rec(b, wide ? 0x99 : 0x98, p, n);
}

static void add_pubdef32(Buf *b, uint8_t seg, const char *name, uint32_t off, bool wide) {
    uint8_t p[64];
    size_t n = 0;
    p[n++] = 0;
    p[n++] = seg;
    n += name8(p + n, name);
    if (wide) {
        put32le(p + n, off);
        n += 4;
    } else {
        put16(p + n, (uint16_t)off);
        n += 2;
    }
    p[n++] = 0;
    rec(b, wide ? 0x91 : 0x90, p, n);
}

static void add_extdef_one(Buf *b, const char *name) {
    uint8_t p[64];
    size_t n = name8(p, name);
    p[n++] = 0;
    rec(b, 0x8C, p, n);
}

static void add_ledata32(Buf *b, uint8_t seg, uint32_t off, const uint8_t *data, size_t len,
                         bool wide) {
    uint8_t p[1100];
    p[0] = seg;
    size_t n;
    if (wide) {
        put32le(p + 1, off);
        n = 5;
    } else {
        put16(p + 1, (uint16_t)off);
        n = 3;
    }
    memcpy(p + n, data, len);
    rec(b, wide ? 0xA1 : 0xA0, p, len + n);
}

static void add_fixupp32(Buf *b, const uint8_t *p, size_t n) { rec(b, 0x9D, p, n); }

static void add_modend32(Buf *b) {
    uint8_t p[1] = {0};
    rec(b, 0x8B, p, 1);
}

static void build_32app(Buf *b) {
    memset(b, 0, sizeof *b);
    add_theader(b);
    add_lnames32(b);
    add_segdef32(b, 16, 1, 2, true); /* .text（0x99） */
    add_segdef32(b, 8, 2, 4, false); /* .data（0x98 窄记录） */
    add_extdef_one(b, "other");
    add_pubdef32(b, 1, "start", 0, true);
    add_pubdef32(b, 1, "other", 8, false);
    static const uint8_t call[5] = {0xE8, 0, 0, 0, 0};
    add_ledata32(b, 1, 0, call, sizeof call, true);
    /* LOC=9、M=0、FRAME=TARGET、P=1、外部目标 1；data_off=1 跳过操作码。 */
    static const uint8_t fixcall[] = {0xA4, 0x01, 0x56, 0x01};
    add_fixupp32(b, fixcall, sizeof fixcall);
    static const uint8_t ptr[4] = {4, 0, 0, 0};
    add_ledata32(b, 2, 0, ptr, sizeof ptr, false);
    /* LOC=9、M=1、FRAME=TARGET、P=1、段目标 2。 */
    static const uint8_t fixptr[] = {0xE4, 0x00, 0x54, 0x02};
    add_fixupp32(b, fixptr, sizeof fixptr);
    add_modend32(b);
}

static void test_omf32_load_and_pe(Capture *cap) {
    Buf a;
    build_32app(&a);
    LinkImage img;
    link_image_init(&img, 0x400000);
    cap->errors = 0;
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.bits, 32);
    CHECK_I64(img.n_secs, 2);
    CHECK_STR(img.secs[0].name, ".text");
    CHECK_STR(img.secs[1].name, ".data");
    CHECK_I64(img.secs[0].size, 16);
    CHECK_I64(img.secs[1].size, 8);
    int st = link_sym_find(&img, "start");
    CHECK(st >= 0 && img.syms[st].sec == 0 && img.syms[st].off == 0);
    int ot = link_sym_find(&img, "other");
    CHECK(ot >= 0 && img.syms[ot].sec == 0 && img.syms[ot].off == 8);
    CHECK_I64(img.secs[0].n_relocs, 1);
    CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_REL32);
    CHECK_STR(img.secs[0].relocs[0].sym, "other");
    CHECK_I64(img.secs[1].n_relocs, 1);
    CHECK_I64(img.secs[1].relocs[0].kind, LINK_R_ADDR32);
    CHECK(img.secs[1].relocs[0].sym == NULL);
    CHECK_I64(img.secs[1].relocs[0].target_sec, 1);
    CHECK_I64(img.secs[1].relocs[0].addend, 4);

    CHECK(link_omf32_alloc_commons(&img, "a.obj"));
    CHECK(link_layout(&img, "start"));
    CHECK_I64(img.entry_sec, 0);
    CHECK_I64(img.entry_off, 0);
    CHECK(link_relocs_apply(&img));
    CHECK_I64(link_rd32(img.secs[0].data + 1), 3);
    CHECK_I64(link_rd32(img.secs[1].data), (int64_t)0x400000 + (int64_t)img.secs[1].rva + 4);

    SBuf out;
    sbuf_init(&out);
    CHECK(link_pe_build(&img, 3, &out));
    const uint8_t *h = (const uint8_t *)out.data;
    CHECK_I64(link_rd16(h), 0x5A4D);
    uint32_t pe = link_rd32(h + 0x3C);
    CHECK(memcmp(h + pe, "PE\0\0", 4) == 0);
    CHECK_I64(link_rd16(h + pe + 4), 0x014C);
    CHECK_I64(link_rd16(h + pe + 24), 0x10B);
    CHECK_I64(link_rd32(h + pe + 24 + 16), 0x1000);
    CHECK_I64(link_rd32(h + pe + 24 + 28), 0x400000);
    sbuf_free(&out);
    link_image_free(&img);
}

static void test_omf32_mixed_sections(Capture *cap) {
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 4, 1, 2, false);
    add_segdef(&m, 4, 1, 2); /* P=0 */
    add_modend(&m);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK025");
    link_image_free(&img);
}

static void test_omf32_mixed_links(Capture *cap) {
    Buf a, b;
    build_a(&a); /* 16 位 */
    build_32app(&b);
    LinkImage img;
    link_image_init(&img, 0);
    CHECK(link_omf_load_mem("a.obj", a.b, a.n, &img));
    CHECK_I64(img.bits, 16);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("b.obj", b.b, b.n, &img));
    CHECK_STR(cap->last_code, "LK023");
    link_image_free(&img);
}

static void test_omf32_bad_fixups(Capture *cap) {
    /* LOC=1 在 32 位模块中拒绝。 */
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 8, 1, 2, true);
    static const uint8_t code[4] = {0, 0, 0, 0};
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t bad_loc[] = {0x84, 0x00, 0x54, 0x01};
    add_fixupp32(&m, bad_loc, sizeof bad_loc);
    add_modend32(&m);
    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK025");
    link_image_free(&img);

    /* 显式 frame 在 32 位模块中对段内目标仍拒绝（外部目标例外，
     * NASM 远调用的偏移半用显式段 frame，ADR-0229 D4）。 */
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 8, 1, 2, true);
    add_segdef32(&m, 8, 2, 4, true);
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t bad_frame[] = {0xE4, 0x00, 0x04, 0x01, 0x02};
    add_fixupp32(&m, bad_frame, sizeof bad_frame);
    add_modend32(&m);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK026");
    link_image_free(&img);
}

/* 32 位远指针（ADR-0229）：单条 LOC=11 → LINK_R_FAR32，偏移写 VA、
 * 选择子写 0。 */
static void test_omf32_far_single(Capture *cap) {
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 16, 1, 2, true);
    add_segdef32(&m, 8, 2, 4, true);
    add_pubdef32(&m, 1, "start", 0, true);
    static const uint8_t code[7] = {0x9A, 4, 0, 0, 0, 0, 0};
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    /* LOC=11、M=1、FRAME=TARGET、P=1、段目标 2。 */
    static const uint8_t fix[] = {0xEC, 0x01, 0x54, 0x02};
    add_fixupp32(&m, fix, sizeof fix);
    add_modend32(&m);

    LinkImage img;
    link_image_init(&img, 0x400000);
    cap->errors = 0;
    CHECK(link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.secs[0].n_relocs, 1);
    if (img.secs[0].n_relocs == 1) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_FAR32);
        CHECK_I64(img.secs[0].relocs[0].offset, 1);
        CHECK(img.secs[0].relocs[0].sym == NULL);
        CHECK_I64(img.secs[0].relocs[0].target_sec, 1);
        CHECK_I64(img.secs[0].relocs[0].addend, 4);
    }
    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));
    CHECK_I64(link_rd32(img.secs[0].data + 1), (int64_t)0x400000 + (int64_t)img.secs[1].rva + 4);
    CHECK_I64(link_rd16(img.secs[0].data + 5), 0);
    link_image_free(&img);
}

/* NASM 拆条（ADR-0229 D4）：LOC=9 + LOC=2 与单条 LOC=11 等价；
 * 外部目标的偏移半允许显式 frame。 */
static void test_omf32_far_split(Capture *cap) {
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 16, 1, 2, true);
    add_segdef32(&m, 8, 2, 4, true);
    add_extdef_one(&m, "other");
    add_pubdef32(&m, 1, "start", 0, true);
    add_pubdef32(&m, 1, "other", 8, true);
    static const uint8_t code[16] = {0x9A, 0, 0, 0, 0, 0, 0, /* call far other（外部） */
                                     0x9A, 4, 0, 0, 0, 0, 0, /* call far target（段内，偏移 4） */
                                     0};
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t fix[] = {
        0xE4, 0x01, 0x06, 0x01, 0x01, /* LOC=9，外部，frame=段 1 */
        0xC8, 0x05, 0x54, 0x01,       /* LOC=2，选择子半条 */
        0xE4, 0x08, 0x54, 0x02,       /* LOC=9，段内目标 2 */
        0xC8, 0x0C, 0x54, 0x02        /* LOC=2，选择子半条 */
    };
    add_fixupp32(&m, fix, sizeof fix);
    add_modend32(&m);

    LinkImage img;
    link_image_init(&img, 0x400000);
    cap->errors = 0;
    CHECK(link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.secs[0].n_relocs, 4);
    if (img.secs[0].n_relocs == 4) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_ADDR32);
        CHECK_STR(img.secs[0].relocs[0].sym, "other");
        CHECK_I64(img.secs[0].relocs[1].kind, LINK_R_SEG32);
        CHECK_I64(img.secs[0].relocs[2].kind, LINK_R_ADDR32);
        CHECK(img.secs[0].relocs[2].sym == NULL);
        CHECK_I64(img.secs[0].relocs[3].kind, LINK_R_SEG32);
    }
    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));
    CHECK_I64(link_rd32(img.secs[0].data + 1), (int64_t)0x400000 + (int64_t)img.secs[0].rva + 8);
    CHECK_I64(link_rd16(img.secs[0].data + 5), 0);
    CHECK_I64(link_rd32(img.secs[0].data + 8), (int64_t)0x400000 + (int64_t)img.secs[1].rva + 4);
    CHECK_I64(link_rd16(img.secs[0].data + 12), 0);
    link_image_free(&img);
}

/* 32 位段基址（ADR-0230）：单条 LOC=13 → LINK_R_BASE32，PE32 写 4
 * 字节 0；与 NASM 的 LOC=2 零扩展形态并存。 */
static void test_omf32_seg32_loc13(Capture *cap) {
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 16, 1, 2, true);
    add_segdef32(&m, 8, 2, 4, true);
    add_extdef_one(&m, "other");
    add_pubdef32(&m, 1, "start", 0, true);
    add_pubdef32(&m, 1, "other", 8, true);
    static const uint8_t code[8] = {0};
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t fix[] = {
        0xF4, 0x00, 0x54, 0x02, /* LOC=13，段内目标 2 */
        0xF4, 0x04, 0x56, 0x01  /* LOC=13，外部目标 1 */
    };
    add_fixupp32(&m, fix, sizeof fix);
    add_modend32(&m);

    LinkImage img;
    link_image_init(&img, 0x400000);
    cap->errors = 0;
    CHECK(link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.secs[0].n_relocs, 2);
    if (img.secs[0].n_relocs == 2) {
        CHECK_I64(img.secs[0].relocs[0].kind, LINK_R_BASE32);
        CHECK(img.secs[0].relocs[0].sym == NULL);
        CHECK_I64(img.secs[0].relocs[0].target_sec, 1);
        CHECK_I64(img.secs[0].relocs[0].addend, 0);
        CHECK_I64(img.secs[0].relocs[1].kind, LINK_R_BASE32);
        CHECK_STR(img.secs[0].relocs[1].sym, "other");
        CHECK_I64(img.secs[0].relocs[1].addend, 0);
    }
    CHECK(link_layout(&img, "start"));
    CHECK(link_relocs_apply(&img));
    CHECK_I64(link_rd32(img.secs[0].data), 0);
    CHECK_I64(link_rd32(img.secs[0].data + 4), 0);
    link_image_free(&img);
}

/* LOC=13 的负例：M=0、P=0、显式段 frame、16 位模块。 */
static void test_omf32_seg32_bad(Capture *cap) {
    static const uint8_t code[8] = {0};
    LinkImage img;

    /* M=0：段基址必须段相对。 */
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 8, 1, 2, true);
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t bad_m[] = {0xB4, 0x00, 0x54, 0x01};
    add_fixupp32(&m, bad_m, sizeof bad_m);
    add_modend32(&m);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK026");
    link_image_free(&img);

    /* P=0：不接受目标位移。 */
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 8, 1, 2, true);
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t bad_p[] = {0xF4, 0x00, 0x50, 0x01, 0, 0, 0, 0};
    add_fixupp32(&m, bad_p, sizeof bad_p);
    add_modend32(&m);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK026");
    link_image_free(&img);

    /* 显式段 frame 对段内目标拒绝。 */
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 8, 1, 2, true);
    add_segdef32(&m, 8, 2, 4, true);
    add_ledata32(&m, 1, 0, code, sizeof code, true);
    static const uint8_t bad_frame[] = {0xF4, 0x00, 0x04, 0x01, 0x02};
    add_fixupp32(&m, bad_frame, sizeof bad_frame);
    add_modend32(&m);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_STR(cap->last_code, "LK026");
    link_image_free(&img);

    /* 16 位模块不接受 LOC=13。 */
    Buf w;
    memset(&w, 0, sizeof w);
    add_theader(&w);
    add_lnames(&w);
    add_segdef(&w, 8, 1, 2);
    add_ledata(&w, 1, 0, code, 8);
    static const uint8_t bad16[] = {0xF4, 0x00, 0x54, 0x01};
    add_fixupp(&w, bad16, sizeof bad16);
    add_modend(&w);
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(!link_omf_load_mem("m.obj", w.b, w.n, &img));
    CHECK_STR(cap->last_code, "LK025");
    link_image_free(&img);
}

static void test_omf32_commons_and_mapping(Capture *cap) {
    Buf m;
    memset(&m, 0, sizeof m);
    add_theader(&m);
    add_lnames32(&m);
    add_segdef32(&m, 4, 1, 2, true);   /* code → .text */
    add_segdef32(&m, 8, 5, 8, true);   /* const → .rdata */
    add_segdef32(&m, 8, 3, 6, true);   /* bss → .bss */
    add_segdef32(&m, 4, 9, 10, true);  /* stack → .bss */
    add_segdef32(&m, 4, 2, 4, true);   /* data → .data */
    add_segdef32(&m, 4, 11, 12, true); /* odd → .data */
    add_comdef(&m, "big", 0x10001, 1);
    add_comdef(&m, "aligned", 16, 16);
    add_modend32(&m);

    LinkImage img;
    link_image_init(&img, 0);
    cap->errors = 0;
    CHECK(link_omf_load_mem("m.obj", m.b, m.n, &img));
    CHECK_I64(cap->errors, 0);
    CHECK_I64(img.bits, 32);
    CHECK_I64(img.n_secs, 4);
    CHECK_STR(img.secs[0].name, ".text");
    CHECK_STR(img.secs[1].name, ".rdata");
    CHECK_STR(img.secs[2].name, ".bss");
    CHECK_STR(img.secs[3].name, ".data");
    CHECK_I64(img.secs[2].size, 20);

    CHECK(link_omf32_alloc_commons(&img, "m.obj"));
    int big = link_sym_find(&img, "big");
    int aligned = link_sym_find(&img, "aligned");
    CHECK(big >= 0 && aligned >= 0);
    CHECK_I64(img.syms[big].sec, 2);
    CHECK_I64(img.syms[big].off, 20);
    CHECK(!img.syms[big].common);
    CHECK_I64(img.syms[aligned].sec, 2);
    CHECK_I64(img.syms[aligned].off, 0x10020);
    CHECK_I64(img.secs[2].size, 0x10120);
    link_image_free(&img);
}

/* Shared object-format primitives (TC-421): boundary cases for the OMF
 * variable-length index and the COMDEF communal number decoders. */
static void test_shared_objfmt_primitives(void) {
    size_t pos = 0;
    unsigned v = 0;

    /* Index: one byte below 0x80. */
    const uint8_t idx_one[] = {0x7F};
    pos = 0;
    v = 0;
    CHECK(objfmt_omf_get_index(idx_one, sizeof idx_one, &pos, &v) == OBJFMT_OK);
    CHECK_I64(pos, 1);
    CHECK_I64(v, 0x7F);

    /* Index 0x7FFF: the largest two-byte form. */
    const uint8_t idx_max[] = {0xFF, 0xFF};
    pos = 0;
    v = 0;
    CHECK(objfmt_omf_get_index(idx_max, sizeof idx_max, &pos, &v) == OBJFMT_OK);
    CHECK_I64(pos, 2);
    CHECK_I64(v, 0x7FFF);

    /* Truncated one-byte index. */
    pos = 0;
    CHECK(objfmt_omf_get_index(idx_one, 0, &pos, &v) == OBJFMT_TRUNCATED);
    CHECK_I64(pos, 0);

    /* Truncated two-byte index: high bit set, no second byte. */
    const uint8_t idx_short[] = {0x80};
    pos = 0;
    CHECK(objfmt_omf_get_index(idx_short, sizeof idx_short, &pos, &v) == OBJFMT_TRUNCATED);
    CHECK_I64(pos, 1);

    /* Communal number: one byte below 0x80. */
    const uint8_t com_one[] = {0x7F};
    uint32_t n = 0;
    pos = 0;
    CHECK(objfmt_omf_get_communal(com_one, sizeof com_one, &pos, &n) == OBJFMT_OK);
    CHECK_I64(pos, 1);
    CHECK_I64(n, 0x7F);

    /* 0x81 / 0x84 / 0x88: 2 / 3 / 4 little-endian bytes. */
    const uint8_t com2[] = {0x81, 0x34, 0x12};
    pos = 0;
    CHECK(objfmt_omf_get_communal(com2, sizeof com2, &pos, &n) == OBJFMT_OK);
    CHECK_I64(n, 0x1234);
    const uint8_t com3[] = {0x84, 0x56, 0x34, 0x12};
    pos = 0;
    CHECK(objfmt_omf_get_communal(com3, sizeof com3, &pos, &n) == OBJFMT_OK);
    CHECK_I64(n, 0x123456);
    const uint8_t com4[] = {0x88, 0x78, 0x56, 0x34, 0x12};
    pos = 0;
    CHECK(objfmt_omf_get_communal(com4, sizeof com4, &pos, &n) == OBJFMT_OK);
    CHECK_I64(n, 0x12345678);

    /* Truncated multi-byte communal number. */
    pos = 0;
    CHECK(objfmt_omf_get_communal(com2, 2, &pos, &n) == OBJFMT_TRUNCATED);
    CHECK_I64(pos, 1);

    /* High bit set but not one of 0x81/0x84/0x88. */
    const uint8_t com_bad[] = {0x80};
    pos = 0;
    CHECK(objfmt_omf_get_communal(com_bad, sizeof com_bad, &pos, &n) == OBJFMT_INVALID);

    /* Little-endian byte-array primitives. */
    uint8_t w16[2], w32[4], w64[8];
    objfmt_wr16(w16, 0x1234);
    objfmt_wr32(w32, 0x12345678u);
    objfmt_wr64(w64, 0x0123456789ABCDEFull);
    CHECK_I64(objfmt_rd16(w16), 0x1234);
    CHECK_I64(objfmt_rd32(w32), 0x12345678u);
    CHECK(objfmt_rd64(w64) == 0x0123456789ABCDEFull);
}

static void run_tests(void) {
    Capture cap;
    memset(&cap, 0, sizeof cap);
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);
    test_merge_and_layout(&cap);
    test_com(&cap);
    test_com_reloc(&cap);
    test_seg_fixup(&cap);
    test_far16_link(&cap);
    test_group(&cap);
    test_group_reorder(&cap);
    test_common_merge(&cap);
    test_common_real_def(&cap);
    test_common_com_error(&cap);
    test_common_group_join(&cap);
    test_common_multi_group(&cap);
    test_lidata(&cap);
    test_lidata_nested(&cap);
    test_lidata_errors(&cap);
    test_mz_reloc_expand(&cap);
    test_com_seg_error(&cap);
    test_lib_pull(&cap);
    test_lib_iterate(&cap);
    test_lib_first_linker(&cap);
    test_lib_longnames(&cap);
    test_lib_errors(&cap);
    test_errors(&cap);
    test_omf32_load_and_pe(&cap);
    test_omf32_mixed_sections(&cap);
    test_omf32_mixed_links(&cap);
    test_omf32_bad_fixups(&cap);
    test_omf32_far_single(&cap);
    test_omf32_far_split(&cap);
    test_omf32_seg32_loc13(&cap);
    test_omf32_seg32_bad(&cap);
    test_omf32_commons_and_mapping(&cap);
    test_shared_objfmt_primitives();
    diag_unbind(prev);
}

TEST_MAIN()
