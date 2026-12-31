/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 16 位 DOS OMF writer 单元测试（TC-312 / ADR-0223）。 */

#include "test.h"

#include "diag.h"
#include "lang_obj.h"

#include <stdint.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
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

static void test_group_records(void) {
    /* group → GRPDEF；组内 16 位偏移用 FRAME=1（0x14）；组名与组内
     * `SEG` 的目标是组（0x55）；组内全局符号的 PUBDEF group 字段为组索引
     * （ADR-0223 D9）。 */
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    int b = lang_obj_add_section(&obj, ".bss");
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 8;
    static const uint8_t code[8] = {0xB8, 0, 0, 0xBA, 0, 0, 0, 0};
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    obj.secs[d].size = 2;
    static const uint8_t data[2] = {0x34, 0x12};
    sbuf_putn(&obj.secs[d].bytes, (const char *)data, sizeof data);
    obj.secs[b].type = LANG_SEC_NOBITS;
    obj.secs[b].size = 4;

    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".bss", b, 0, false, true);
    int g = lang_obj_add_group(&obj, "dgroup");
    lang_obj_group_add_sec(&obj, g, d);
    lang_obj_group_add_sec(&obj, g, b);
    size_t gsym = lang_obj_add_sym(&obj, "dgroup", LANG_SEC_GROUP, (uint64_t)g,
                                   false, false);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 2, false, false);
    (void)lang_obj_add_sym(&obj, "pub", d, 0, true, false);

    lang_obj_add_reloc(&obj, t, 1, LANG_R_SEG16, 0, (uint32_t)gsym);
    lang_obj_add_reloc(&obj, t, 4, LANG_R_X86_64_16, 0, (uint32_t)msg);
    lang_obj_add_reloc(&obj, t, 6, LANG_R_SEG16, 0, (uint32_t)msg);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x9A), 1); /* GRPDEF */
    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x96, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x00,
            0x05, '.', 't', 'e', 'x', 't',
            0x04, 'C', 'O', 'D', 'E',
            0x05, '.', 'd', 'a', 't', 'a',
            0x04, 'D', 'A', 'T', 'A',
            0x04, '.', 'b', 's', 's',
            0x03, 'B', 'S', 'S',
            0x06, 'd', 'g', 'r', 'o', 'u', 'p'
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x9A, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x08, 0xFF, 0x02, 0xFF, 0x03};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x90, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x02, 0x03, 'p', 'u', 'b',
                                       0x00, 0x00, 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x9C, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0xC8, 0x01, 0x55, 0x01,       /* mov ax,dgroup：target 组 1 */
            0xC4, 0x04, 0x14, 0x01, 0x02, /* mov dx,msg：frame 组 1，target 段 2 */
            0xC8, 0x06, 0x55, 0x01        /* SEG msg：target 组 1 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0xB8, 0x00, 0x00,
                                       0xBA, 0x02, 0x00, 0x00, 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_common_records(void) {
    /* ADR-0223 D11：common 写 COMDEF(0xB0)，外部索引先 EXTDEF 后 COMDEF。
     * `common buf 16:2` → body `03 buf 00 61 08 02`。 */
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 4;
    static const uint8_t code[4] = {0, 0, 0, 0};
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);

    /* 先声明公共、后声明外部：索引顺序仍应是 ext=1、buf=2。 */
    size_t buf = lang_obj_add_sym(&obj, "buf", -1, 0, true, false);
    obj.syms[buf].common = true;
    obj.syms[buf].common_size = 16;
    obj.syms[buf].common_align = 2;
    obj.syms[buf].bind = LANG_BIND_GLOBAL;
    size_t ext = lang_obj_add_sym(&obj, "ext", -1, 0, true, false);

    lang_obj_add_reloc(&obj, t, 0, LANG_R_X86_64_16, 0, (uint32_t)buf);
    lang_obj_add_reloc(&obj, t, 2, LANG_R_X86_64_16, 0, (uint32_t)ext);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0xB0), 1); /* COMDEF */
    CHECK_I64(count_type(p, n, 0x8C), 1); /* EXTDEF */

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x8C, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x03, 'e', 'x', 't', 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0xB0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x03, 'b', 'u', 'f',
                                       0x00, 0x61, 0x08, 0x02};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x9C, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0xC4, 0x00, 0x56, 0x02, /* dw buf：外部索引 2 = COMDEF */
            0xC4, 0x02, 0x56, 0x01  /* dw ext：外部索引 1 = EXTDEF */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_lidata_flat(void) {
    /* ADR-0223 D13：32 字节 0xAA 重复串写 LIDATA；前后仍为 LEDATA。 */
    LangObj obj;
    lang_obj_init(&obj);
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[d].size = 35;
    sbuf_putc(&obj.secs[d].bytes, 0x00);
    sbuf_putc(&obj.secs[d].bytes, 0x11);
    unsigned char fill = 0xAA;
    for (int i = 0; i < 32; i++) {
        sbuf_putc(&obj.secs[d].bytes, (char)fill);
    }
    sbuf_putc(&obj.secs[d].bytes, 0x7E);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0xA0), 2); /* 前后两段 LEDATA */
    CHECK_I64(count_type(p, n, 0xA2), 1); /* 中间一段 LIDATA */

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0xA2, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x01,             /* SEGDEF 1 */
            0x02, 0x00,       /* 偏移 2 */
            0x20, 0x00,       /* repeat 32 */
            0x00, 0x00,       /* block count 0：字面块 */
            0x01, 0xAA        /* count 1，数据 0xAA */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0x00, 0x11};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_lidata_period(void) {
    /* 双字节周期：40 字节的 34 12 重复串只产一条 LIDATA。 */
    LangObj obj;
    lang_obj_init(&obj);
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[d].size = 40;
    for (int i = 0; i < 20; i++) {
        sbuf_putc(&obj.secs[d].bytes, 0x34);
        sbuf_putc(&obj.secs[d].bytes, 0x12);
    }

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0xA0), 0);
    CHECK_I64(count_type(p, n, 0xA2), 1);
    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0xA2, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x01, 0x00, 0x00,       /* 段 1，偏移 0 */
            0x14, 0x00,             /* repeat 20 */
            0x00, 0x00,             /* block count 0 */
            0x02, 0x34, 0x12        /* 周期 2：34 12 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_lidata_reloc_side(void) {
    /* 重定位字段不进入重复串：0..4 与 6..32 分属 LEDATA/LIDATA。 */
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 32;
    unsigned char fill = 0xAA;
    for (int i = 0; i < 32; i++) {
        sbuf_putc(&obj.secs[t].bytes, (char)fill);
    }
    obj.secs[d].size = 2;
    sbuf_putc(&obj.secs[d].bytes, 0x34);
    sbuf_putc(&obj.secs[d].bytes, 0x12);
    size_t sec_d = lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    lang_obj_add_reloc(&obj, t, 4, LANG_R_X86_64_16, 0, (uint32_t)sec_d);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0xA2), 1);
    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0xA2, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x01, 0x06, 0x00,       /* 段 1，偏移 6 */
            0x1A, 0x00,             /* repeat 26 */
            0x00, 0x00,             /* block count 0 */
            0x01, 0xAA
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x01, 0x00, 0x00, 0xAA, 0xAA, 0xAA, 0xAA, 0x00, 0x00
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x9C, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0xC4, 0x04, 0x54, 0x02};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }
    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 32 位节：SEGDEF 的 P 位、0x9D FIXUPP（LOC=9）与 32 位字段
 * （ADR-0224）。 */
static void test_bits32_records(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 32;
    obj.secs[d].bits = 32;
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    obj.secs[t].size = 10;
    static const uint8_t code[10] = {0xE8, 0, 0, 0, 0, 0xA1, 0, 0, 0, 0};
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    obj.secs[d].size = 6;
    static const uint8_t data[6] = {0, 0, 0, 0, 0x11, 0x22};
    sbuf_putn(&obj.secs[d].bytes, (const char *)data, sizeof data);

    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    (void)lang_obj_add_sym(&obj, "entry", t, 0, true, false);
    size_t next = lang_obj_add_sym(&obj, "next", -1, 0, true, false);
    size_t var = lang_obj_add_sym(&obj, "var", -1, 0, true, false);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 4, false, false);
    lang_obj_add_reloc(&obj, t, 1, LANG_R_X86_64_PLT32, -4, (uint32_t)next);
    lang_obj_add_reloc(&obj, t, 6, LANG_R_X86_64_32, 0, (uint32_t)var);
    lang_obj_add_reloc(&obj, d, 0, LANG_R_X86_64_32, 0, (uint32_t)msg);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x98), 2);
    CHECK_I64(count_type(p, n, 0x99), 0);
    CHECK_I64(count_type(p, n, 0x90), 1);
    CHECK_I64(count_type(p, n, 0x91), 0);
    CHECK_I64(count_type(p, n, 0xA0), 2);
    CHECK_I64(count_type(p, n, 0x9C), 0);
    CHECK_I64(count_type(p, n, 0x9D), 2);
    CHECK_I64(count_type(p, n, 0x8A), 0);
    CHECK_I64(count_type(p, n, 0x8B), 1);

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x98, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x69, 0x0A, 0x00, 0x02, 0x03, 0x01};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }

    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0xE8, 0x00, 0x00,
                                       0x00, 0x00, 0xA1, 0x00, 0x00, 0x00,
                                       0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }

    r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0xA4, 0x01, 0x56, 0x01, /* 外部 next：LOC=9，M=0 */
            0xE4, 0x06, 0x56, 0x02  /* 外部 var：LOC=9，M=1 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }

    /* 第二个 LEDATA 是 .data：内部绝对 32 位把符号偏移 4 写进字段。 */
    size_t pos = 0;
    uint8_t type;
    const uint8_t *q;
    int ledata = 0;
    while (next_record(p, n, &pos, &type, &q, &plen)) {
        if (type != 0xA0 || ++ledata != 2) {
            continue;
        }
        static const uint8_t want[] = {0x02, 0x00, 0x00, 0x04, 0x00,
                                       0x00, 0x00, 0x11, 0x22};
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(q, want, sizeof want) == 0);
    }
    r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 段长、公共符号偏移与数据偏移超过 16 位：0x99/0x91/0xA1/0xA3。 */
static void test_bits32_wide_offsets(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int b = lang_obj_add_section(&obj, ".big");
    int r = lang_obj_add_section(&obj, ".rep");
    obj.secs[b].bits = 32;
    obj.secs[b].size = 0x10008;
    obj.secs[r].bits = 32;
    obj.secs[r].size = 0x10008;
    for (size_t i = 0; i < 0x10008; i++) {
        sbuf_putc(&obj.secs[b].bytes, 0);
    }
    for (size_t i = 0; i < 8; i++) {
        obj.secs[b].bytes.data[0x10000 + i] = (char)(i + 1);
    }
    (void)lang_obj_add_sym(&obj, ".big", b, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".rep", r, 0, false, true);
    (void)lang_obj_add_sym(&obj, "small", b, 0, true, false);
    (void)lang_obj_add_sym(&obj, "large", b, 0x10000, true, false);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x99), 2);
    CHECK_I64(count_type(p, n, 0x91), 1);
    CHECK_I64(count_type(p, n, 0xA1), 1);
    CHECK_I64(count_type(p, n, 0xA3), 1);
    CHECK_I64(count_type(p, n, 0x8B), 1);

    size_t plen = 0;
    const uint8_t *q = find_type(p, n, 0x99, &plen);
    CHECK(q != NULL);
    if (q) {
        CHECK_I64(q[0], 0x69);
        CHECK_I64(rd32(q + 1), 0x10008);
    }

    q = find_type(p, n, 0x91, &plen);
    CHECK(q != NULL);
    if (q) {
        static const uint8_t head[] = {0x00, 0x01, 0x05};
        CHECK(plen > 20);
        CHECK(memcmp(q, head, sizeof head) == 0);
        CHECK_I64(rd32(q + 19), 0x10000); /* large 的 4 字节偏移 */
    }

    q = find_type(p, n, 0xA1, &plen);
    CHECK(q != NULL);
    if (q) {
        CHECK_I64(q[0], 0x01);
        CHECK_I64(rd32(q + 1), 0x10000);
        CHECK_I64(q[5], 1);
        CHECK_I64(q[12], 8);
    }

    q = find_type(p, n, 0xA3, &plen);
    CHECK(q != NULL);
    if (q) {
        CHECK_I64(q[0], 0x02); /* .rep 是第二个段 */
        CHECK_I64(rd32(q + 1), 0x10000);
        CHECK_I64(rd32(q + 5), 8); /* 最后一个 8 字节块 */
        CHECK_I64(rd16(q + 9), 0);
        CHECK_I64(q[11], 1);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 同一模块 16/32 位节并存：P 位逐节选择，MODEND 用 32 位形式。 */
static void test_bits32_mixed(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 16;
    obj.secs[t].size = 1;
    const unsigned char nop = 0x90;
    sbuf_putc(&obj.secs[t].bytes, (char)nop);
    obj.secs[d].bits = 32;
    obj.secs[d].size = 1;
    sbuf_putc(&obj.secs[d].bytes, (char)nop);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x98), 2);
    CHECK_I64(count_type(p, n, 0x99), 0);
    CHECK_I64(count_type(p, n, 0x8B), 1);

    size_t plen = 0;
    size_t pos = 0;
    uint8_t type;
    const uint8_t *q;
    int seg = 0;
    while (next_record(p, n, &pos, &type, &q, &plen)) {
        if (type == 0x98 && seg++ == 1) {
            CHECK_I64(q[0], 0x69);
            CHECK_I64(rd16(q + 1), 1);
        }
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 远指针重定位（ADR-0229）：32 位节写单条 LOC=11、16 位节写单条
 * LOC=3；偏移字段＝符号偏移 + 加数，选择子字段写 0，P=1。 */
static void test_far_fixups(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 32;
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    static const uint8_t code[] = {
        0x9A, 0, 0, 0, 0, 0, 0, /* call far msg：偏移 1，6 字节 */
        0xEA, 0, 0, 0, 0, 0, 0  /* jmp far ext：偏移 8，6 字节 */
    };
    obj.secs[t].size = sizeof code;
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    obj.secs[d].bits = 32;
    obj.secs[d].size = 6;
    for (int i = 0; i < 6; i++) {
        sbuf_putc(&obj.secs[d].bytes, 0);
    }
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 2, false, false);
    size_t ext = lang_obj_add_sym(&obj, "ext", -1, 0, true, false);
    lang_obj_add_reloc(&obj, t, 1, LANG_R_FAR32, 0, (uint32_t)msg);
    lang_obj_add_reloc(&obj, t, 8, LANG_R_FAR32, 0, (uint32_t)ext);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x9D), 1);
    CHECK_I64(count_type(p, n, 0x9C), 0);

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0xEC, 0x01, 0x54, 0x02, /* 内部 msg：LOC=11，M=1，P=1 */
            0xEC, 0x08, 0x56, 0x01  /* 外部 ext：LOC=11，M=1，P=1 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(r, want, sizeof want) == 0);
    }

    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0x01, 0x00, 0x00,
            0x9A, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xEA, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
        };
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(r, want, sizeof want) == 0);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 16 位节的远指针写 LOC=3（FIXUPP 0x9C、4 字节指针）。 */
static void test_far16_fixup(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 16;
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    static const uint8_t code[] = {0x9A, 0, 0, 0, 0};
    obj.secs[t].size = sizeof code;
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    obj.secs[d].bits = 16;
    obj.secs[d].size = 6;
    for (int i = 0; i < 6; i++) {
        sbuf_putc(&obj.secs[d].bytes, 0);
    }
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 4, false, false);
    lang_obj_add_reloc(&obj, t, 1, LANG_R_FAR16, 0, (uint32_t)msg);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x9C), 1);
    CHECK_I64(count_type(p, n, 0x9D), 0);

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x9C, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0xCC, 0x01, 0x54, 0x02};
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(r, want, sizeof want) == 0);
    }

    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x00, 0x00,
                                       0x9A, 0x04, 0x00, 0x00, 0x00};
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(r, want, sizeof want) == 0);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 6 字节指针不得跨 1 KiB 块：分块点前移到指针起点。 */
static void test_far_chunk_boundary(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 32;
    obj.secs[t].size = 1030;
    for (size_t i = 0; i < 1030; i++) {
        sbuf_putc(&obj.secs[t].bytes, (char)(0xA0 + i % 5));
    }
    obj.secs[d].bits = 32;
    obj.secs[d].size = 2;
    sbuf_putc(&obj.secs[d].bytes, 0);
    sbuf_putc(&obj.secs[d].bytes, 0);
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 0, false, false);
    lang_obj_add_reloc(&obj, t, 1022, LANG_R_FAR32, 0, (uint32_t)msg);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    size_t pos = 0;
    uint8_t type;
    const uint8_t *q;
    size_t plen;
    size_t offs[4] = {0};
    size_t lens[4] = {0};
    int ledata = 0;
    while (next_record(p, n, &pos, &type, &q, &plen)) {
        if (type != 0xA0 || q[0] != 1 || ledata >= 4) {
            continue;
        }
        offs[ledata] = rd16(q + 1);
        lens[ledata] = plen - 3;
        ledata++;
    }
    CHECK_I64(ledata, 2);
    if (ledata == 2) {
        CHECK_I64(offs[0], 0);
        CHECK_I64(lens[0], 1022);
        CHECK_I64(offs[1], 1022);
        CHECK_I64(lens[1], 8);
    }

    const uint8_t *r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);
    if (r) {
        CHECK_I64(r[1], 0); /* 指针起点即第二个 LEDATA 的块内偏移 0 */
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 32 位段基址（ADR-0230）：4 字节字段写 LOC=13、M=1、P=1，字段 0；
 * 内部目标 0x54、外部目标 0x56。 */
static void test_bits32_seg32_loc13(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 32;
    obj.secs[t].flags = ELF64_SHF_EXECINSTR;
    static const uint8_t code[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    obj.secs[t].size = sizeof code;
    sbuf_putn(&obj.secs[t].bytes, (const char *)code, sizeof code);
    obj.secs[d].bits = 32;
    obj.secs[d].size = 4;
    for (int i = 0; i < 4; i++) {
        sbuf_putc(&obj.secs[d].bytes, 0);
    }
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 0, true, false);
    size_t ext = lang_obj_add_sym(&obj, "ext", -1, 0, true, false);
    lang_obj_add_reloc(&obj, t, 0, LANG_R_SEG32, 0, (uint32_t)msg);
    lang_obj_add_reloc(&obj, t, 4, LANG_R_SEG32, 0, (uint32_t)ext);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    CHECK_I64(count_type(p, n, 0x9D), 1);
    CHECK_I64(count_type(p, n, 0x9C), 0);

    size_t plen = 0;
    const uint8_t *r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {
            0xF4, 0x00, 0x54, 0x02, /* 内部 msg：LOC=13，M=1，P=1 */
            0xF4, 0x04, 0x56, 0x01  /* 外部 ext：LOC=13，M=1，P=1 */
        };
        CHECK_I64(plen, sizeof want);
        CHECK(r && memcmp(r, want, sizeof want) == 0);
    }

    r = find_type(p, n, 0xA0, &plen);
    CHECK(r != NULL);
    if (r) {
        static const uint8_t want[] = {0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
        CHECK_I64(plen, sizeof want);
        CHECK(memcmp(r, want, sizeof want) == 0);
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

/* 4 字节段基址字段不得跨 1 KiB 块：分块点前移到字段起点。 */
static void test_bits32_seg32_chunk(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int t = lang_obj_add_section(&obj, ".text");
    int d = lang_obj_add_section(&obj, ".data");
    obj.secs[t].bits = 32;
    obj.secs[t].size = 1030;
    for (size_t i = 0; i < 1030; i++) {
        sbuf_putc(&obj.secs[t].bytes, (char)(0xA0 + i % 5));
    }
    obj.secs[d].bits = 32;
    obj.secs[d].size = 4;
    for (int i = 0; i < 4; i++) {
        sbuf_putc(&obj.secs[d].bytes, 0);
    }
    (void)lang_obj_add_sym(&obj, ".text", t, 0, false, true);
    (void)lang_obj_add_sym(&obj, ".data", d, 0, false, true);
    size_t msg = lang_obj_add_sym(&obj, "msg", d, 0, false, false);
    lang_obj_add_reloc(&obj, t, 1022, LANG_R_SEG32, 0, (uint32_t)msg);

    SBuf out;
    sbuf_init(&out);
    CHECK(lang_obj_write_omf(&obj, &out));
    const uint8_t *p = (const uint8_t *)out.data;
    size_t n = out.len;

    size_t pos = 0;
    uint8_t type;
    const uint8_t *q;
    size_t plen;
    size_t offs[4] = {0};
    size_t lens[4] = {0};
    int ledata = 0;
    while (next_record(p, n, &pos, &type, &q, &plen)) {
        if (type != 0xA0 || q[0] != 1 || ledata >= 4) {
            continue;
        }
        offs[ledata] = rd16(q + 1);
        lens[ledata] = plen - 3;
        ledata++;
    }
    CHECK_I64(ledata, 2);
    if (ledata == 2) {
        CHECK_I64(offs[0], 0);
        CHECK_I64(lens[0], 1022);
        CHECK_I64(offs[1], 1022);
        CHECK_I64(lens[1], 8);
    }

    const uint8_t *r = find_type(p, n, 0x9D, &plen);
    CHECK(r != NULL);
    if (r) {
        CHECK_I64(r[0], 0xF4);
        CHECK_I64(r[1], 0); /* 字段起点即第二个 LEDATA 的块内偏移 0 */
    }

    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void run_tests(void) {
    test_records();
    test_chunking();
    test_local_branch();
    test_seg_fixup();
    test_group_records();
    test_common_records();
    test_lidata_flat();
    test_lidata_period();
    test_lidata_reloc_side();
    test_bits32_records();
    test_bits32_wide_offsets();
    test_bits32_mixed();
    test_far_fixups();
    test_far16_fixup();
    test_far_chunk_boundary();
    test_bits32_seg32_loc13();
    test_bits32_seg32_chunk();
}

TEST_MAIN()
