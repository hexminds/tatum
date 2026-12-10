/* 16 位 DOS OMF writer 单元测试（TC-312 / ADR-0223）。 */

#include "test.h"

#include "diag.h"
#include "lang_obj.h"

#include <stdint.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static bool next_record(const uint8_t *d, size_t n, size_t *pos, uint8_t *type,
                        const uint8_t **payload, size_t *plen) {
    if (*pos + 3 > n) {
        return false;
    }
    unsigned rlen = rd16(d + *pos + 1);
    if (rlen < 1 || (size_t)rlen > n - *pos - 3) {
        return false;
    }
    *type = d[*pos];
    *payload = d + *pos + 3;
    *plen = rlen - 1;
    unsigned sum = d[*pos] + (rlen & 0xFF) + ((rlen >> 8) & 0xFF);
    for (size_t i = 0; i < *plen; i++) {
        sum += (*payload)[i];
    }
    sum += (*payload)[*plen];
    if ((sum & 0xFF) != 0) {
        return false;
    }
    *pos += 3 + rlen;
    return true;
}

static size_t count_type(const uint8_t *d, size_t n, uint8_t want) {
    size_t pos = 0, count = 0;
    uint8_t type;
    const uint8_t *p;
    size_t plen;
    while (next_record(d, n, &pos, &type, &p, &plen)) {
        if (type == want) {
            count++;
        }
    }
    return count;
}

static const uint8_t *find_type(const uint8_t *d, size_t n, uint8_t want,
                                size_t *plen) {
    size_t pos = 0;
    uint8_t type;
    const uint8_t *p;
    while (next_record(d, n, &pos, &type, &p, plen)) {
        if (type == want) {
            return p;
        }
    }
    return NULL;
}

static void build_two_sections(LangObj *obj) {
    static const uint8_t code[] = {
        0xB8, 0x00, 0x4C,             /* mov ax,0x4C00 */
        0xE8, 0x00, 0x00,             /* call other */
        0xBA, 0x00, 0x00,             /* mov dx,msg */
        0xA1, 0x00, 0x00,             /* mov ax,[msg] */
        0xCD, 0x21,                   /* int 0x21 */
        0xCB                          /* retf */
    };
    static const uint8_t data[] = {0x34, 0x12};

    lang_obj_init(obj);
    int t = lang_obj_add_section(obj, ".text");
    int d = lang_obj_add_section(obj, ".data");
    obj->secs[t].flags = ELF64_SHF_EXECINSTR;
    obj->secs[t].size = sizeof code;
    sbuf_putn(&obj->secs[t].bytes, (const char *)code, sizeof code);
    obj->secs[d].size = sizeof data;
    sbuf_putn(&obj->secs[d].bytes, (const char *)data, sizeof data);

    size_t sec_t = lang_obj_add_sym(obj, ".text", t, 0, false, true);
    size_t sec_d = lang_obj_add_sym(obj, ".data", d, 0, false, true);
    size_t start = lang_obj_add_sym(obj, "start", t, 0, true, false);
    size_t other = lang_obj_add_sym(obj, "other", -1, 0, true, false);
    size_t msg = lang_obj_add_sym(obj, "msg", -1, 0, true, false);

    (void)sec_t;
    (void)sec_d;
    (void)start;
    lang_obj_add_reloc(obj, t, 4, LANG_R_X86_64_PLT32, -2, (uint32_t)other);
    lang_obj_add_reloc(obj, t, 7, LANG_R_X86_64_16, 0, (uint32_t)msg);
    lang_obj_add_reloc(obj, t, 10, LANG_R_X86_64_16, 0, (uint32_t)msg);
    /* 局部/段目标：FIXUPP 直接指向 SEGDEF。 */
    lang_obj_add_reloc(obj, t, 13, LANG_R_X86_64_16, 0, (uint32_t)sec_d);
}

static void test_records(void) {
    LangObj obj;
    build_two_sections(&obj);
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *d = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(d, n, 0x80), 1); /* THEADR */
    CHECK_I64(count_type(d, n, 0x96), 1); /* LNAMES */
    CHECK_I64(count_type(d, n, 0x98), 2); /* SEGDEF */
    CHECK_I64(count_type(d, n, 0x90), 1); /* PUBDEF */
    CHECK_I64(count_type(d, n, 0x8C), 1); /* EXTDEF */
    CHECK_I64(count_type(d, n, 0xA0), 2); /* LEDATA */
    CHECK_I64(count_type(d, n, 0x9C), 1); /* FIXUPP */
    CHECK_I64(count_type(d, n, 0x8A), 1); /* MODEND */

    size_t plen = 0;
    const uint8_t *p = find_type(d, n, 0x96, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0x00,
            0x05, '.', 't', 'e', 'x', 't',
            0x04, 'C', 'O', 'D', 'E',
            0x05, '.', 'd', 'a', 't', 'a',
            0x04, 'D', 'A', 'T', 'A'
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }

    p = find_type(d, n, 0x98, &plen);
    CHECK(p != NULL);
    if (p) {
        CHECK_I64(plen, 6);
        CHECK_I64(p[0], 0x68);          /* paragraph + public */
        CHECK_I64(rd16(p + 1), 15);     /* 段长 */
        CHECK_I64(p[3], 2);             /* .text 名 */
        CHECK_I64(p[4], 3);             /* CODE 类 */
        CHECK_I64(p[5], 1);             /* overlay 空名 */
    }

    p = find_type(d, n, 0x90, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0x00, 0x01, 0x05, 's', 't', 'a', 'r', 't', 0x00, 0x00, 0x00
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }

    p = find_type(d, n, 0x8C, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0x05, 'o', 't', 'h', 'e', 'r', 0x00,
            0x03, 'm', 's', 'g', 0x00
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }

    p = find_type(d, n, 0x9C, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0x84, 0x04, 0x56, 0x01, /* call other：self-relative，EXTDEF 1 */
            0xC4, 0x07, 0x56, 0x02, /* mov dx,msg：16 位偏移，EXTDEF 2 */
            0xC4, 0x0A, 0x56, 0x02, /* mov ax,[msg] */
            0xC4, 0x0D, 0x54, 0x02  /* 段目标 .data：FIXDAT=0x54 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_chunking(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int s = lang_obj_add_section(&obj, ".text");
    obj.secs[s].size = 1500;
    for (int i = 0; i < 1500; i++) {
        sbuf_putc(&obj.secs[s].bytes, (char)(i & 0xFF));
    }
    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *d = (const uint8_t *)out.data;
    size_t n = out.len;

    size_t pos = 0;
    uint8_t type;
    const uint8_t *p;
    size_t plen;
    int ledata = 0;
    while (next_record(d, n, &pos, &type, &p, &plen)) {
        if (type != 0xA0) {
            continue;
        }
        CHECK_I64(p[0], 1);
        if (ledata == 0) {
            CHECK_I64(rd16(p + 1), 0);
            CHECK_I64(plen - 3, 1024);
        } else if (ledata == 1) {
            CHECK_I64(rd16(p + 1), 1024);
            CHECK_I64(plen - 3, 476);
        }
        ledata++;
    }
    CHECK_I64(ledata, 2);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_local_branch(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 3;
    static const uint8_t code[] = {0xE8, 0x00, 0x00};
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    size_t sub = lang_obj_add_sym(&obj, "sub", t, 0, false, false);
    lang_obj_add_reloc(&obj, t, 1, LANG_R_X86_64_PLT32, -2, (uint32_t)sub);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *d = (const uint8_t *)out.data;
    size_t n = out.len;
    size_t plen = 0;
    const uint8_t *p = find_type(d, n, 0x9C, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0x84, 0x01, 0x50, 0x01, 0x00, 0x00
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }
    p = find_type(d, n, 0xA0, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0xE8, 0x00, 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_seg_fixup(void) {
    /* `SEG sym`：字段写 0，FIXUPP 用 LOCAT=2（M=1）；本地段目标 0x54、
     * 外部符号 0x56（ADR-0223 D7）。 */
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 4;
    static const uint8_t zeros[4] = {0};
    sbuf_putn(&obj.secs[t].bytes, (const char *)zeros, sizeof zeros);
    obj.secs[d].size = 2;
    sbuf_putn(&obj.secs[d].bytes, (const char *)zeros, 2);
    size_t sec_d = lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t ext = lang_obj_add_sym(&obj, "ext", -1, 0, true, false);
    lang_obj_add_reloc(&obj, t, 0, LANG_R_SEG16, 0, (uint32_t)ext);
    lang_obj_add_reloc(&obj, t, 2, LANG_R_SEG16, 0, (uint32_t)sec_d);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *data = (const uint8_t *)out.data;
    size_t n = out.len;
    size_t plen = 0;
    const uint8_t *p = find_type(data, n, 0x9C, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {
            0xC8, 0x00, 0x56, 0x01, /* 外部符号：LOCAT=2，EXTDEF 1 */
            0xC8, 0x02, 0x54, 0x02  /* 本地 .data：LOCAT=2，SEGDEF 2 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }
    p = find_type(data, n, 0xA0, &plen);
    CHECK(p != NULL);
    if (p) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(p && memcmp(p, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void run_tests(void) {
    test_records();
    test_chunking();
    test_local_branch();
    test_seg_fixup();
}

TEST_MAIN()
