/* tatum-link 节合并与符号解析单元测试（TC-308）。 */

#include "test.h"

#include "diag.h"
#include "link_internal.h"

#include <string.h>

typedef struct {
    const char *name;
    uint32_t    value;
    uint16_t    sec;
    uint8_t     storage;
} SymDef;

typedef struct {
    uint32_t off;
    uint32_t sym;
    uint16_t type;
} RelDef;

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void put_name8(uint8_t *p, const char *s) {
    size_t n = strlen(s);
    memset(p, 0, 8);
    memcpy(p, s, n > 8 ? 8 : n);
}
static size_t align4(size_t v) { return (v + 3) & ~(size_t)3; }

static size_t build_obj(uint8_t *buf, const uint8_t *code, size_t code_len,
                        const SymDef *syms, int nsyms,
                        const RelDef *rels, int nrels) {
    memset(buf, 0, 512);
    const size_t raw = 60;
    const size_t rel = raw + code_len;
    const size_t symoff = align4(rel + (size_t)nrels * 10);
    const size_t strtab = symoff + (size_t)nsyms * 18;

    put16(buf + 0, 0x8664);
    put16(buf + 2, 1);
    put32(buf + 8, (uint32_t)symoff);
    put32(buf + 12, (uint32_t)nsyms);
    put16(buf + 16, 0);

    uint8_t *sh = buf + 20;
    put_name8(sh + 0, ".text");
    put32(sh + 16, (uint32_t)code_len);
    put32(sh + 20, (uint32_t)raw);
    put32(sh + 24, (uint32_t)rel);
    put16(sh + 32, (uint16_t)nrels);
    put32(sh + 36, 0x60500020u);

    memcpy(buf + raw, code, code_len);
    for (int i = 0; i < nrels; i++) {
        uint8_t *p = buf + rel + (size_t)i * 10;
        put32(p, rels[i].off);
        put32(p + 4, rels[i].sym);
        put16(p + 8, rels[i].type);
    }
    for (int i = 0; i < nsyms; i++) {
        uint8_t *p = buf + symoff + (size_t)i * 18;
        put_name8(p, syms[i].name);
        put32(p + 8, syms[i].value);
        put16(p + 12, syms[i].sec);
        put16(p + 14, 0);
        p[16] = syms[i].storage;
        p[17] = 0;
    }
    put32(buf + strtab, 4);
    return strtab + 4;
}

typedef struct {
    int  errors;
    char last_code[8];
} Capture;

static void capture_sink(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message) {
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

static void test_merge(void) {
    uint8_t  a[512], b[512];
    const uint8_t code_a[] = {0xC3};
    const uint8_t code_b[] = {0xE8, 0, 0, 0, 0};
    const SymDef sym_a[] = {{"start", 0, 1, 2}};
    const SymDef sym_b[] = {{"foo", 0, 1, 2}, {"start", 0, 0, 2}};
    const RelDef rel_b[] = {{1, 1, 0x0004}};
    size_t len_a = build_obj(a, code_a, sizeof code_a, sym_a, 1, NULL, 0);
    size_t len_b =
        build_obj(b, code_b, sizeof code_b, sym_b, 2, rel_b, 1);

    LinkImage img;
    Capture cap = {0};
    Diag    d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    link_image_init(&img, 0x140000000);
    CHECK(link_coff_load_mem("a.obj", a, len_a, &img));
    CHECK(link_coff_load_mem("b.obj", b, len_b, &img));
    CHECK_I64(img.n_inputs, 2);
    CHECK_I64(img.n_secs, 1);
    if (img.n_secs == 1) {
        CHECK_I64(img.secs[0].size, 21); /* 1 字节 + 对齐到 16 + 5 字节 */
        CHECK_I64(img.secs[0].n_relocs, 1);
        if (img.secs[0].n_relocs == 1) {
            CHECK_I64(img.secs[0].relocs[0].offset, 17);
            CHECK_STR(img.secs[0].relocs[0].sym, "start");
        }
    }
    int s = link_sym_find(&img, "start");
    int f = link_sym_find(&img, "foo");
    CHECK(s >= 0 && f >= 0);
    if (s >= 0 && f >= 0) {
        CHECK_I64(img.syms[s].off, 0);
        CHECK_I64(img.syms[f].off, 16);
        CHECK_I64(img.syms[s].sec, 0);
    }
    CHECK_I64(cap.errors, 0);
    link_image_free(&img);

    /* 重复强定义：LK004。 */
    LinkImage dup;
    link_image_init(&dup, 0x140000000);
    CHECK(link_coff_load_mem("a.obj", a, len_a, &dup));
    CHECK(!link_coff_load_mem("c.obj", a, len_a, &dup));
    CHECK_STR(cap.last_code, "LK004");
    link_image_free(&dup);

    /* 未定义且无导入源：LK005。 */
    LinkImage undef;
    link_image_init(&undef, 0x140000000);
    CHECK(link_coff_load_mem("b.obj", b, len_b, &undef));
    CHECK(!link_imports_resolve(&undef, NULL, 0));
    CHECK_STR(cap.last_code, "LK005");
    link_image_free(&undef);

    diag_unbind(prev);
}

static void run_tests(void) {
    test_merge();
}

TEST_MAIN()
