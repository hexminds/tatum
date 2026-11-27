#include "codeview.h"

#include "diag.h"

#include <stdlib.h>
#include <string.h>

/* CodeView 子节 kind（NASM 3.02 实测） */
#define CV_SS_STRTAB   0xf3
#define CV_SS_FILECHKS 0xf4
#define CV_SS_LINES    0xf2
#define CV_SS_SYMBOLS  0xf1
#define CV_SIGNATURE   4

/* 符号记录 kind */
#define S_OBJNAME 0x1101
#define S_COMPILE2 0x1116
#define S_LABEL32 0x1105

/* 类型记录 kind */
#define LF_ARGLIST   0x1201
#define LF_PROCEDURE 0x1008

typedef struct {
    uint32_t offset;
    uint32_t type;
    uint32_t sym;
    int64_t  addend;
} CvReloc;

typedef struct {
    CvReloc *v;
    size_t   n, cap;
} CvRelocs;

static void put_u8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(unsigned char)v);
}
static void put_u16(SBuf *b, unsigned v) {
    put_u8(b, v & 0xffu);
    put_u8(b, (v >> 8) & 0xffu);
}
static void put_u32(SBuf *b, uint32_t v) {
    put_u16(b, v & 0xffffu);
    put_u16(b, (v >> 16) & 0xffffu);
}
static void put_cstr(SBuf *b, const char *s) {
    if (s) {
        sbuf_putn(b, s, strlen(s));
    }
    put_u8(b, 0);
}

/* 记录一个重定位：offset 为写入前的缓冲长度。 */
static void reloc_at(CvRelocs *rs, size_t offset, uint32_t type,
                     uint32_t sym, int64_t addend) {
    if (rs->n == rs->cap) {
        size_t ncap = rs->cap ? rs->cap * 2 : 16;
        CvReloc *nv = (CvReloc *)realloc(rs->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        rs->v = nv;
        rs->cap = ncap;
    }
    rs->v[rs->n].offset = (uint32_t)offset;
    rs->v[rs->n].type = type;
    rs->v[rs->n].sym = sym;
    rs->v[rs->n].addend = addend;
    rs->n++;
}

static int text_section(const LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        if (strcmp(obj->secs[i].name, ".text") == 0) {
            return (int)i;
        }
    }
    return -1;
}

static uint32_t section_symbol(const LangObj *obj, int sec) {
    for (size_t i = 1; i < obj->n_syms; i++) {
        if (obj->syms[i].section_sym && obj->syms[i].section == sec) {
            return (uint32_t)i;
        }
    }
    return 1;
}

/* 写一个可重定位字段：地址字段 32 位 SECREL，段号字段 16 位 SECTION
 * （ADR-0102 D3；NASM 3.02 的 S_LABEL32 段号只有 2 字节）。 */
static void put_addr_field(SBuf *b, CvRelocs *rs, uint32_t value,
                           uint32_t sym, uint32_t reloc_type) {
    size_t at = b->len;
    put_u32(b, 0);
    reloc_at(rs, at, reloc_type, sym, (int64_t)value);
}

static void put_u16_field(SBuf *b, CvRelocs *rs, uint32_t value,
                          uint32_t sym, uint32_t reloc_type) {
    size_t at = b->len;
    put_u16(b, 0);
    reloc_at(rs, at, reloc_type, sym, (int64_t)value);
}

/* C13 字段重定位类型（ADR-0102 D3）：地址字段 SECREL、段号字段 SECTION。 */
#define CV_REL_SECREL LANG_R_COFF_SECREL
#define CV_REL_SECTION LANG_R_COFF_SECTION

static void pad4(SBuf *b) {
    while ((b->len & 3u) != 0) {
        put_u8(b, 0);
    }
}

/* 子节封装：kind + size（回填）+ payload。 */
static void subsec_begin(SBuf *b, uint32_t kind) {
    put_u32(b, kind);
    put_u32(b, 0); /* size 回填位置 = b->len - 4 */
}
static void subsec_end(SBuf *b) {
    uint32_t size = (uint32_t)(b->len & 0xffffffffu);
    /* begin 后记录的位置由调用方保存，这里用整体长度差回填。见下方宏。 */
    (void)size;
}

/* f3 STRTAB：00 + 源文件路径 + 00。size 恰为 payload 长度。 */
static SBuf make_strtab(const char *name) {
    SBuf b;
    sbuf_init(&b);
    put_u8(&b, 0);
    put_cstr(&b, name);
    return b;
}

/* f4 FILECHKSMS：count(1) + {checksum_kind(0x10) + 16 字节 MD5} + 00 00。
 * 校验和值对调试语义无影响，NASM 写源文件 MD5；这里写固定 0（结构合法）。 */
static SBuf make_filechk(void) {
    SBuf b;
    sbuf_init(&b);
    put_u32(&b, 1);        /* one file */
    put_u16(&b, 0x0110);   /* checksum kind + length: NASM 写 10 01 = 0x0110 */
    for (int i = 0; i < 16; i++) {
        put_u8(&b, 0);
    }
    put_u16(&b, 0);        /* padding */
    return b;
}

/* 符号记录：len(u16, 含 kind 但不含 len 自身) + kind(u16) + data。 */
static void sym_record_begin(SBuf *b, uint16_t kind) {
    put_u16(b, 0); /* len 回填 */
    put_u16(b, kind);
}
static void sym_record_end(SBuf *b, size_t start) {
    uint16_t len = (uint16_t)(b->len - start - 2);
    memcpy(b->data + start, &len, 2);
}

/* 类型记录：len(u16) + kind(u16) + data。 */
static void type_record(SBuf *b, uint16_t kind, const unsigned char *data,
                        size_t n) {
    put_u16(b, (unsigned)(n + 2));
    put_u16(b, kind);
    if (n) {
        sbuf_putn(b, (const char *)data, n);
    }
}

static bool commit_section(LangObj *obj, const char *name, const SBuf *data,
                           const CvRelocs *rs) {
    int idx = lang_obj_add_section(obj, name);
    if (idx < 0) {
        return false;
    }
    LangObjSection *s = &obj->secs[idx];
    s->type = LANG_SEC_PROGBITS;
    s->flags = 0;
    s->align = 1;
    s->size = data->len;
    sbuf_putn(&s->bytes, data->data ? data->data : "", data->len);
    for (size_t i = 0; i < rs->n; i++) {
        lang_obj_add_reloc(obj, idx, rs->v[i].offset, rs->v[i].type,
                           rs->v[i].addend, rs->v[i].sym);
    }
    return true;
}

bool codeview_emit_win(LangObj *obj, const LangAsmSpans *spans,
                       const LangSrcMap *srcmap, const char *name, bool is64) {
    static const CvRelocs empty = {0};
    (void)is64;
    (void)srcmap;

    if (!obj || !name) {
        return false;
    }
    lang_obj_set_debug_file(obj, name); /* ADR-0102 D2：COFF `.file` */
    int text_sec = text_section(obj);
    if (text_sec < 0) {
        return false;
    }
    uint32_t text_sym = section_symbol(obj, text_sec);
    uint64_t text_size = obj->secs[text_sec].size;

    SBuf s;
    CvRelocs rs;
    sbuf_init(&s);
    memset(&rs, 0, sizeof rs);
    put_u32(&s, CV_SIGNATURE);

    /* --- f3 STRTAB --- */
    {
        SBuf p = make_strtab(name);
        put_u32(&s, CV_SS_STRTAB);
        put_u32(&s, (uint32_t)p.len);
        sbuf_putn(&s, p.data, p.len);
        pad4(&s);
        sbuf_free(&p);
    }
    /* --- f4 FILECHKSMS --- */
    {
        SBuf p = make_filechk();
        put_u32(&s, CV_SS_FILECHKS);
        put_u32(&s, (uint32_t)p.len);
        sbuf_putn(&s, p.data, p.len);
        pad4(&s);
        sbuf_free(&p);
    }
    /* --- f2 LINES（C13；ADR-0102 D3） --- */
    {
        put_u32(&s, CV_SS_LINES);
        size_t size_at = s.len;
        put_u32(&s, 0);
        put_addr_field(&s, &rs, 0, text_sym, CV_REL_SECREL);
        put_addr_field(&s, &rs, 0, text_sym, CV_REL_SECTION);
        put_u32(&s, (uint32_t)text_size); /* section size */

        size_t n_lines = 0;
        if (spans) {
            for (size_t i = 0; i < spans->n; i++) {
                const LangAsmSpan *sp = &spans->v[i];
                if (sp->len > 0 && sp->sec == text_sec) {
                    n_lines++;
                }
            }
        }
        size_t block_size = 16 + 4 * n_lines +
                            (n_lines ? 4 * (n_lines - 1) : 0);
        put_u32(&s, 0);                  /* line block header word0 */
        put_u32(&s, 2);                  /* NameIndex: f3 中的源文件 */
        put_u32(&s, (uint32_t)block_size); /* BlockSize */
        put_u32(&s, 0);                  /* flags */

        bool first = true;
        if (spans) {
            for (size_t i = 0; i < spans->n; i++) {
                const LangAsmSpan *sp = &spans->v[i];
                if (sp->len == 0 || sp->sec != text_sec) {
                    continue;
                }
                int src_line = sp->line;
                if (srcmap) {
                    const LangSrcMark *mk = lang_srcmap_find(srcmap, sp->line);
                    if (mk && mk->src_line > 0) {
                        src_line = mk->src_line;
                    }
                }
                if (!first) {
                    put_u32(&s, (uint32_t)sp->addr); /* 段内地址增量 */
                }
                put_u32(&s, 0x80000000u | (uint32_t)src_line);
                first = false;
            }
        }
        uint32_t sz = (uint32_t)(s.len - size_at - 4);
        memcpy(s.data + size_at, &sz, 4);
        pad4(&s);
    }
    /* --- f1 SYMBOLS --- */
    {
        put_u32(&s, CV_SS_SYMBOLS);
        size_t size_at = s.len;
        put_u32(&s, 0);

        /* S_OBJNAME: signature(u32=0) + name */
        size_t rec = s.len;
        sym_record_begin(&s, S_OBJNAME);
        put_u32(&s, 0);
        put_cstr(&s, name);
        sym_record_end(&s, rec);

        /* S_COMPILE2: flags/machine/version/producer（NASM 3.02 布局） */
        rec = s.len;
        sym_record_begin(&s, S_COMPILE2);
        put_u32(&s, 0x4e);
        put_u32(&s, 0x00d0);
        put_u32(&s, 0);
        put_u16(&s, 3); put_u16(&s, 2); put_u32(&s, 0);
        put_cstr(&s, "Tatum");
        sym_record_end(&s, rec);

        /* S_LABEL32: flags(u32) + offset(u32, SECREL) + segment(u16, SECTION) */
        for (size_t i = 1; i < obj->n_syms; i++) {
            const LangObjSym *sym = &obj->syms[i];
            if (sym->section_sym || sym->section != text_sec) {
                continue;
            }
            rec = s.len;
            sym_record_begin(&s, S_LABEL32);
            put_u32(&s, 0);
            put_addr_field(&s, &rs, (uint32_t)sym->offset, text_sym,
                           CV_REL_SECREL);
            put_u16_field(&s, &rs, 0, text_sym, CV_REL_SECTION);
            put_cstr(&s, sym->name);
            sym_record_end(&s, rec);
        }
        uint32_t sz = (uint32_t)(s.len - size_at - 4);
        memcpy(s.data + size_at, &sz, 4);
        pad4(&s);
    }

    /* .debug$T: LF_ARGLIST(0) + LF_PROCEDURE(void()) */
    SBuf t;
    sbuf_init(&t);
    put_u32(&t, CV_SIGNATURE);
    {
        static const unsigned char arglist[] = {0, 0, 0, 0};
        type_record(&t, LF_ARGLIST, arglist, sizeof arglist);
        static const unsigned char proc[] = {
            3, 0, 0, 0,     /* return type: T_VOID */
            0,              /* calling convention: near C */
            0,              /* options */
            0, 0,           /* parameter count */
            0x00, 0x10, 0, 0 /* arg list index: 0x1000 (LF_ARGLIST) */
        };
        type_record(&t, LF_PROCEDURE, proc, sizeof proc);
    }

    bool ok = commit_section(obj, ".debug$S", &s, &rs) &&
              commit_section(obj, ".debug$T", &t, &empty);

    sbuf_free(&s);
    sbuf_free(&t);
    free(rs.v);
    return ok;
}
