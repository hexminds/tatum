#include "lang_obj_internal.h"

/* lang_obj_omf.c: OMF 目标文件写出（ADR-0223 / ADR-0224）。
 *
 * 记录格式（Intel OMF-51 子集，按节位宽选 16/32 位记录）：
 *   type(1) + length(2, 含 checksum) + data + checksum(1)
 * 整条记录的字节和 mod 256 == 0。子集：
 *   THEADR / LNAMES / SEGDEF / PUBDEF / EXTDEF / LEDATA / LIDATA /
 *   FIXUPP / MODEND
 * 段按 paragraph 对齐；LEDATA 每 1 KiB 一条；FIXUPP 写 16 位偏移
 * （M=1）、近 call/jmp 的 PC 相对（M=0），32 位节写 32 位偏移
 * （LOC=9，ADR-0224 D6）。局部符号不发布：FIXUPP 直接指向其所属
 * SEGDEF，目标偏移留在被修正字段里（与 NASM `-f obj` 同形）。 */

#define OMF_THEADR 0x80
#define OMF_MODEND 0x8A
#define OMF_MODEND32 0x8B
#define OMF_EXTDEF 0x8C
#define OMF_PUBDEF 0x90
#define OMF_PUBDEF32 0x91
#define OMF_LNAMES 0x96
#define OMF_SEGDEF 0x98
#define OMF_SEGDEF32 0x99
#define OMF_GRPDEF 0x9A
#define OMF_FIXUPP 0x9C
#define OMF_FIXUPP32 0x9D
#define OMF_LEDATA 0xA0
#define OMF_LEDATA32 0xA1
#define OMF_LIDATA 0xA2
#define OMF_LIDATA32 0xA3
#define OMF_COMDEF 0xB0

#define OMF_LEDATA_MAX 1024

typedef struct {
    char  **v;
    size_t  n, cap;
} OmfNames;

static bool omf_fail(const char *what) {
    diag_error_c("OB004", NULL, 0, "%s", what);
    return false;
}

static void omf_names_free(OmfNames *nl) {
    for (size_t i = 0; i < nl->n; i++) {
        free(nl->v[i]);
    }
    free(nl->v);
    memset(nl, 0, sizeof *nl);
}

/* 返回 1 基下标；index 0 保留给「无」。 */
static int omf_name_add(OmfNames *nl, const char *s) {
    if (!s) {
        s = "";
    }
    for (size_t i = 0; i < nl->n; i++) {
        if (strcmp(nl->v[i], s) == 0) {
            return (int)i + 1;
        }
    }
    if (nl->n == nl->cap) {
        size_t cap = nl->cap ? nl->cap * 2 : 8;
        char **nv = (char **)realloc(nl->v, cap * sizeof *nv);
        if (!nv) {
            return 0;
        }
        nl->v = nv;
        nl->cap = cap;
    }
    nl->v[nl->n] = (char *)obj_xmalloc(strlen(s) + 1);
    strcpy(nl->v[nl->n], s);
    return (int)++nl->n;
}

/* 发一条记录；data 为不含 checksum 的记录体。 */
static bool omf_record(SBuf *out, unsigned type, const SBuf *data) {
    size_t len = data->len + 1;
    if (len > 0xFFFF) {
        return omf_fail("OMF record is longer than 65535 bytes");
    }
    unsigned sum = type + (unsigned)(len & 0xFF) + (unsigned)((len >> 8) & 0xFF);
    for (size_t i = 0; i < data->len; i++) {
        sum += (unsigned char)data->data[i];
    }
    put_u8(out, type);
    put_u16(out, (unsigned)len);
    if (data->len) {
        sbuf_putn(out, data->data, data->len);
    }
    put_u8(out, (unsigned)((0x100u - (sum & 0xFFu)) & 0xFFu));
    return true;
}

static bool omf_put_name(SBuf *b, const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n > 255) {
        return omf_fail("OMF name is longer than 255 bytes");
    }
    put_u8(b, (unsigned)n);
    if (n) {
        sbuf_putn(b, s, n);
    }
    return true;
}

/* 变长索引：< 0x80 一字节；否则 0x80|高 7 位 + 低 8 位。 */
static bool omf_put_index(SBuf *b, unsigned idx) {
    if (idx == 0 || idx > 0x7FFF) {
        return omf_fail("OMF index is out of range");
    }
    if (idx < 0x80) {
        put_u8(b, idx);
    } else {
        put_u8(b, 0x80u | ((idx >> 8) & 0x7Fu));
        put_u8(b, idx & 0xFFu);
    }
    return true;
}

/* COMDEF 的 communal length / segment alignment（ADR-0223 D11、
 * ADR-0224 D7）：< 0x80 一字节；否则 0x81/0x84/0x88 + 2/3/4 字节小端。 */
static bool omf_put_communal(SBuf *b, unsigned v) {
    if (v < 0x80) {
        put_u8(b, v);
    } else if (v <= 0xFFFF) {
        put_u8(b, 0x81);
        put_u16(b, v);
    } else if (v <= 0xFFFFFF) {
        put_u8(b, 0x84);
        put_u8(b, v & 0xFFu);
        put_u8(b, (v >> 8) & 0xFFu);
        put_u8(b, (v >> 16) & 0xFFu);
    } else {
        put_u8(b, 0x88);
        put_u32(b, (uint32_t)v);
    }
    return true;
}

/* 被修正字段的字节数（ADR-0224 D6）：16 位偏移/段基址 2 字节，
 * 32 位绝对/自相对 4 字节；16 位节的近 call/jmp 仍是 2 字节。 */
static unsigned omf_reloc_width(const LangObjSection *s,
                                const LangObjReloc *r) {
    unsigned bits = s->bits ? s->bits : 16;
    switch (r->type) {
    case LANG_R_X86_64_16:
    case LANG_R_SEG16:
        return 2;
    case LANG_R_SEG32:
        return 4; /* 32 位段基址字段（ADR-0230） */
    case LANG_R_X86_64_32:
    case LANG_R_X86_64_32S:
        return 4;
    case LANG_R_FAR16:
        return 4; /* 2 字节偏移 + 2 字节选择子（ADR-0229） */
    case LANG_R_FAR32:
        return 6; /* 4 字节偏移 + 2 字节选择子 */
    case LANG_R_X86_64_PLT32:
        return bits == 32 ? 4 : 2;
    default:
        return 2;
    }
}

static const char *omf_class(const LangObjSection *s) {
    if (s->type == LANG_SEC_NOBITS) {
        return "BSS";
    }
    if (s->flags & ELF64_SHF_EXECINSTR) {
        return "CODE";
    }
    return "DATA";
}

static const char *omf_seg_name(const LangObjSection *s, size_t idx, char *tmp,
                                size_t cap) {
    if (s->name && s->name[0]) {
        return s->name;
    }
    snprintf(tmp, cap, "SEG%u", (unsigned)idx);
    return tmp;
}

/* FIXUPP 目标是否是外部符号。 */
static bool omf_reloc_target(const LangObj *obj, const LangObjReloc *r,
                             unsigned *seg_idx, unsigned *ext_idx,
                             const unsigned *ext_map, size_t n_ext) {
    if (r->sym >= obj->n_syms || !obj->syms[r->sym].name ||
        !obj->syms[r->sym].name[0]) {
        return omf_fail("OMF relocation has an invalid symbol index");
    }
    const LangObjSym *sym = &obj->syms[r->sym];
    if (sym->section_sym || sym->section >= 0) {
        *seg_idx = (unsigned)sym->section + 1u;
        return true;
    }
    if (r->sym >= n_ext || ext_map[r->sym] == 0) {
        return omf_fail("OMF relocation targets an unpublished external symbol");
    }
    *ext_idx = ext_map[r->sym];
    return true;
}

#define OMF_LIDATA_MIN_RUN 8
#define OMF_LIDATA_MAX_PERIOD 4

/* 在块内寻找以 start 起、周期 1–4 字节的最长重复串（ADR-0223 D13）。
 * locked 标记重定位字段，重复串不得覆盖；展开长度必须达到阈值且为
 * 周期的整数倍。 */
static bool omf_find_repeat(const uint8_t *chunk, size_t n, size_t start,
                            const bool *locked, unsigned *period,
                            size_t *span) {
    size_t best = 0;
    unsigned best_p = 0;
    for (unsigned p = 1; p <= OMF_LIDATA_MAX_PERIOD && start + p <= n; p++) {
        bool overlap = false;
        for (unsigned j = 0; j < p; j++) {
            if (locked[start + j]) {
                overlap = true;
                break;
            }
        }
        if (overlap) {
            break; /* 更长的周期同样覆盖该锁定字节 */
        }
        size_t k = start + p;
        while (k < n && !locked[k] &&
               chunk[k] == chunk[start + (k - start) % p]) {
            k++;
        }
        size_t s = k - start;
        s -= s % p;
        if (s > best) {
            best = s;
            best_p = p;
        }
    }
    if (best < OMF_LIDATA_MIN_RUN) {
        return false;
    }
    *period = best_p;
    *span = best;
    return true;
}

static bool omf_emit_ledata(SBuf *out, unsigned seg_idx, size_t off,
                            unsigned bits, const uint8_t *data, size_t len,
                            SBuf *rec) {
    sbuf_free(rec);
    sbuf_init(rec);
    if (!omf_put_index(rec, seg_idx)) {
        return false;
    }
    bool wide = off > 0xFFFF;
    if (wide && bits != 32) {
        return omf_fail("OMF data offset exceeds 16 bits in a 16-bit segment");
    }
    if (wide) {
        put_u32(rec, (uint32_t)off);
    } else {
        put_u16(rec, (unsigned)off);
    }
    sbuf_putn(rec, (const char *)data, len);
    return omf_record(out, wide ? OMF_LEDATA32 : OMF_LEDATA, rec);
}

/* 平铺字面块：Repeat Count + Block Count=0 + count + 周期字节。
 * 32 位记录的 Repeat Count 为 4 字节（ADR-0224 D4）。 */
static bool omf_emit_lidata(SBuf *out, unsigned seg_idx, size_t off,
                            unsigned bits, unsigned repeat, const uint8_t *pat,
                            unsigned period, SBuf *rec) {
    sbuf_free(rec);
    sbuf_init(rec);
    if (!omf_put_index(rec, seg_idx)) {
        return false;
    }
    bool wide = off > 0xFFFF;
    if (wide && bits != 32) {
        return omf_fail("OMF data offset exceeds 16 bits in a 16-bit segment");
    }
    if (wide) {
        put_u32(rec, (uint32_t)off);
        put_u32(rec, repeat);
    } else {
        put_u16(rec, (unsigned)off);
        put_u16(rec, repeat);
    }
    put_u16(rec, 0);
    put_u8(rec, period);
    sbuf_putn(rec, (const char *)pat, period);
    return omf_record(out, wide ? OMF_LIDATA32 : OMF_LIDATA, rec);
}

/* 写 [start, end) 内的重定位；FIXUPP 必须紧随其数据记录。 */
static bool omf_emit_fixups(SBuf *out, const LangObj *obj,
                            const LangObjSection *s, size_t start, size_t end,
                            const unsigned *ext_map, const int *sec_group) {
    SBuf fixes;
    sbuf_init(&fixes);
    unsigned bits = s->bits ? s->bits : 16;
    bool wide = bits == 32;
    bool ok = true;
    for (size_t r = 0; ok && r < s->n_relocs; r++) {
        const LangObjReloc *rel = &s->relocs[r];
        if (rel->offset < start || rel->offset >= end) {
            continue;
        }
        uint32_t d = rel->offset - (uint32_t)start;
        const LangObjSym *rs = &obj->syms[rel->sym];
        bool is_group_sym = rs->section == LANG_SEC_GROUP;
        bool is_far = rel->type == LANG_R_FAR16 || rel->type == LANG_R_FAR32;
        if (is_far && is_group_sym) {
            ok = omf_fail("OMF far pointer target cannot be a group");
            break;
        }
        bool external = !rs->section_sym && rs->section == -1;
        unsigned seg_idx = 0, ext_idx = 0;
        if (!is_group_sym &&
            !omf_reloc_target(obj, rel, &seg_idx, &ext_idx, ext_map,
                              obj->n_syms)) {
            ok = false;
            break;
        }
        /* 目标节所属组（组内偏移以组为 frame，ADR-0223 D9）。 */
        int sg = (!external && !is_group_sym && rs->section >= 0)
                     ? sec_group[rs->section]
                     : -1;
        /* PLT32 的内部加数是 `字段值 − 字段宽度`；OMF 自相对修正自己会
         * 减同一宽度，所以目标位移要还原成 `符号偏移 + 字段值`。 */
        int64_t tvalue = (rs->section_sym ? 0 : (int64_t)rs->offset) +
                         rel->addend +
                         (rel->type == LANG_R_X86_64_PLT32 ? (wide ? 4 : 2)
                                                           : 0);
        unsigned m, locat;
        if (rel->type == LANG_R_X86_64_16) {
            m = 1; /* segment-relative 16-bit offset */
            locat = 1;
        } else if (rel->type == LANG_R_X86_64_32 ||
                   rel->type == LANG_R_X86_64_32S) {
            m = 1;     /* segment-relative 32-bit offset */
            locat = 9; /* ADR-0224 D6 */
        } else if (rel->type == LANG_R_X86_64_PLT32) {
            m = 0; /* self-relative displacement */
            locat = wide ? 9 : 1;
        } else if (rel->type == LANG_R_SEG16 || rel->type == LANG_R_SEG32) {
            m = 1; /* segment-relative */
            /* 16 位基址 LOC=2（ADR-0223 D7/D9）；32 位基址 LOC=13
             * （ADR-0230）。 */
            locat = rel->type == LANG_R_SEG32 ? 13 : 2;
        } else if (rel->type == LANG_R_FAR16 || rel->type == LANG_R_FAR32) {
            m = 1; /* 远指针：段相对偏移 + 选择子（ADR-0229） */
            locat = rel->type == LANG_R_FAR32 ? 11 : 3;
        } else {
            ok = omf_fail("OMF relocation type is not supported");
            break;
        }
        put_u8(&fixes, 0x80u | (m ? 0x40u : 0u) |
                             (locat << 2) | ((d >> 8) & 3u));
        put_u8(&fixes, d & 0xFFu);
        if (rel->type == LANG_R_X86_64_PLT32 && !external) {
            /* F=0，FRAME=5，T=0，P=0（带目标位移），TARGT=0 段。 */
            put_u8(&fixes, 0x50);
            if (!omf_put_index(&fixes, seg_idx)) {
                ok = false;
                break;
            }
            if (wide) {
                if (tvalue < 0 || tvalue > 0xFFFFFFFFll) {
                    ok = omf_fail("OMF target offset exceeds 32 bits");
                    break;
                }
                put_u32(&fixes, (uint32_t)tvalue);
            } else {
                if (tvalue < 0 || tvalue > 0xFFFF) {
                    ok = omf_fail("OMF target offset exceeds 16 bits");
                    break;
                }
                put_u16(&fixes, (unsigned)tvalue);
            }
        } else if (rel->type == LANG_R_X86_64_16 && is_group_sym) {
            /* 裸组名作 16 位值：target 为组（FRAME=5，TARGT=1）。 */
            put_u8(&fixes, 0x55);
            ok = omf_put_index(&fixes, (unsigned)rs->offset + 1);
        } else if (rel->type == LANG_R_X86_64_16 && sg >= 0) {
            /* 组内 16 位偏移：FRAME=1 组，target 仍为节。 */
            put_u8(&fixes, 0x14);
            ok = omf_put_index(&fixes, (unsigned)sg + 1) &&
                 omf_put_index(&fixes, seg_idx);
        } else if (rel->type == LANG_R_SEG16 || rel->type == LANG_R_SEG32) {
            /* 段基址：组名/组内符号的 target 改为组（0x55），
             * 其余沿用段（0x54）或外部（0x56）。32 位基址只有段/外部
             * 形式（ADR-0230）。 */
            if (rel->type == LANG_R_SEG32 && is_group_sym) {
                ok = omf_fail(
                    "OMF 32-bit segment-base target cannot be a group");
                break;
            }
            if (is_group_sym) {
                put_u8(&fixes, 0x55);
                ok = omf_put_index(&fixes, (unsigned)rs->offset + 1);
            } else if (sg >= 0) {
                put_u8(&fixes, 0x55);
                ok = omf_put_index(&fixes, (unsigned)sg + 1);
            } else {
                put_u8(&fixes, external ? 0x56u : 0x54u);
                ok = omf_put_index(&fixes, external ? ext_idx : seg_idx);
            }
        } else {
            /* 普通偏移（无组）：FRAME=5，TARGT=2 外部 / 0 段。 */
            put_u8(&fixes, external ? 0x56u : 0x54u);
            ok = omf_put_index(&fixes, external ? ext_idx : seg_idx);
        }
    }
    if (ok && fixes.len > 0) {
        ok = omf_record(out, wide ? OMF_FIXUPP32 : OMF_FIXUPP, &fixes);
    }
    sbuf_free(&fixes);
    return ok;
}

bool lang_obj_write_omf(const LangObj *obj, SBuf *out) {
    if (!obj || !out) {
        return false;
    }
    OmfNames names = {0};
    if (omf_name_add(&names, "") != 1) {
        omf_names_free(&names);
        return false;
    }

    size_t n_secs = obj->n_secs;
    unsigned *seg_name = (unsigned *)obj_xmalloc((n_secs ? n_secs : 1) *
                                                 sizeof *seg_name);
    unsigned *seg_class = (unsigned *)obj_xmalloc((n_secs ? n_secs : 1) *
                                                  sizeof *seg_class);
    size_t n_groups = obj->n_groups;
    unsigned *grp_name = (unsigned *)obj_xmalloc((n_groups ? n_groups : 1) *
                                                 sizeof *grp_name);
    bool ok = true;
    bool any32 = false;
    for (size_t i = 0; ok && i < n_secs; i++) {
        char tmp[32];
        const char *nm = omf_seg_name(&obj->secs[i], i, tmp, sizeof tmp);
        unsigned bits = obj->secs[i].bits ? obj->secs[i].bits : 16;
        seg_name[i] = (unsigned)omf_name_add(&names, nm);
        seg_class[i] = (unsigned)omf_name_add(&names, omf_class(&obj->secs[i]));
        if (seg_name[i] == 0 || seg_class[i] == 0) {
            ok = false;
        }
        if (bits != 16 && bits != 32) {
            ok = omf_fail("OMF section bit width must be 16 or 32");
        } else if (bits == 32) {
            any32 = true;
        }
        if (ok && obj->secs[i].size > 0xFFFFFFFFu) {
            ok = omf_fail("OMF segment is larger than 4294967295 bytes");
        } else if (ok && bits != 32 && obj->secs[i].size > 0xFFFF) {
            ok = omf_fail("OMF segment is larger than 65535 bytes");
        }
    }
    for (size_t i = 0; ok && i < n_groups; i++) {
        grp_name[i] = (unsigned)omf_name_add(&names, obj->groups[i].name);
        if (grp_name[i] == 0) {
            ok = false;
        }
    }
    /* 节 → 组下标（0 基）；-1 表示不属于任何组。 */
    int *sec_group = (int *)obj_xmalloc((n_secs ? n_secs : 1) *
                                        sizeof *sec_group);
    for (size_t i = 0; i < n_secs; i++) {
        sec_group[i] = -1;
    }
    for (size_t g = 0; g < n_groups; g++) {
        for (size_t k = 0; k < obj->groups[g].n_secs; k++) {
            int si = obj->groups[g].secs[k];
            if (si >= 0 && (size_t)si < n_secs) {
                sec_group[si] = (int)g;
            }
        }
    }

    /* 外部索引空间（ADR-0223 D11）：先全部 EXTDEF、后全部 COMDEF，
     * 与声明顺序无关；FIXUPP 的 target 使用合并后的序号。 */
    unsigned *ext_map = (unsigned *)obj_xmalloc((obj->n_syms ? obj->n_syms : 1) *
                                                sizeof *ext_map);
    memset(ext_map, 0, obj->n_syms * sizeof *ext_map);
    unsigned n_ext = 0;
    unsigned n_common = 0;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (size_t i = 0; i < obj->n_syms; i++) {
            const LangObjSym *sym = &obj->syms[i];
            if (sym->section_sym || sym->section != -1 || !sym->name ||
                !sym->name[0]) {
                continue;
            }
            if ((pass == 1) != sym->common) {
                continue;
            }
            if (++n_ext > 0x7FFF) {
                ok = omf_fail("too many OMF external symbols");
                break;
            }
            ext_map[i] = n_ext;
            if (pass == 1) {
                n_common++;
            }
        }
    }

    SBuf rec;
    sbuf_init(&rec);

    /* THEADR：模块名固定 "tatum"（入口与模块名由链接器 -e 决定）。 */
    if (ok) {
        sbuf_putc(&rec, 5);
        sbuf_putn(&rec, "tatum", 5);
        ok = omf_record(out, OMF_THEADR, &rec);
    }

    /* LNAMES。 */
    if (ok) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        for (size_t i = 0; ok && i < names.n; i++) {
            ok = omf_put_name(&rec, names.v[i]);
        }
        if (ok) {
            ok = omf_record(out, OMF_LNAMES, &rec);
        }
    }

    /* SEGDEF：ACBP=0x68/0x69（paragraph 对齐、public 组合、P=use32），
     * 长度/名字/class/overlay；段长超过 16 位时用 SEGDEF32（ADR-0224 D3）。 */
    for (size_t i = 0; ok && i < n_secs; i++) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        unsigned bits = obj->secs[i].bits ? obj->secs[i].bits : 16;
        uint64_t size = obj->secs[i].size;
        bool wide = size > 0xFFFF;
        put_u8(&rec, bits == 32 ? 0x69u : 0x68u);
        if (wide) {
            put_u32(&rec, (uint32_t)size);
        } else {
            put_u16(&rec, (unsigned)size);
        }
        ok = omf_put_index(&rec, seg_name[i]) &&
             omf_put_index(&rec, seg_class[i]) &&
             omf_put_index(&rec, 1); /* overlay：空名 */
        if (ok) {
            ok = omf_record(out, wide ? OMF_SEGDEF32 : OMF_SEGDEF, &rec);
        }
    }

    /* GRPDEF：组名 LNAMES 索引 + 每个成员 `0xFF + SEGDEF 索引`
     * （ADR-0223 D9，与 NASM 3.02 `-f obj` 实测同形）。 */
    for (size_t g = 0; ok && g < n_groups; g++) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        ok = omf_put_index(&rec, grp_name[g]);
        for (size_t k = 0; ok && k < obj->groups[g].n_secs; k++) {
            int si = obj->groups[g].secs[k];
            if (si < 0 || (size_t)si >= n_secs) {
                ok = omf_fail("OMF group member is not a section");
                break;
            }
            put_u8(&rec, 0xFF); /* 段索引分量 */
            ok = omf_put_index(&rec, (unsigned)si + 1);
        }
        if (ok) {
            ok = omf_record(out, OMF_GRPDEF, &rec);
        }
    }

    /* PUBDEF：每个段一条，列出该段的全局已定义符号；任一偏移超过
     * 16 位时整条用 PUBDEF32（ADR-0224 D5）。 */
    for (size_t si = 0; ok && si < n_secs; si++) {
        size_t first = 0;
        uint64_t max_off = 0;
        bool any = false;
        for (size_t i = 0; i < obj->n_syms; i++) {
            const LangObjSym *sym = &obj->syms[i];
            if (sym->name && sym->name[0] && !sym->section_sym && sym->global &&
                !sym->private_extern && sym->section == (int)si) {
                if (!any) {
                    first = i;
                }
                if (sym->offset > max_off) {
                    max_off = sym->offset;
                }
                any = true;
            }
        }
        if (!any) {
            continue;
        }
        unsigned bits = obj->secs[si].bits ? obj->secs[si].bits : 16;
        bool wide = max_off > 0xFFFF;
        if (wide && bits != 32) {
            sbuf_free(&rec);
            return omf_fail("OMF public symbol offset exceeds 16 bits");
        }
        sbuf_free(&rec);
        sbuf_init(&rec);
        /* group 字段：组索引（1 基），无组为 0（ADR-0223 D9）。 */
        unsigned pub_group = sec_group[si] >= 0 ? (unsigned)sec_group[si] + 1 : 0;
        if (pub_group > 0xFF) {
            sbuf_free(&rec);
            return omf_fail("too many OMF groups");
        }
        put_u8(&rec, pub_group);
        if (!omf_put_index(&rec, (unsigned)si + 1)) {
            sbuf_free(&rec);
            return false;
        }
        for (size_t i = first; ok && i < obj->n_syms; i++) {
            const LangObjSym *sym = &obj->syms[i];
            if (!sym->name || !sym->name[0] || sym->section_sym || !sym->global ||
                sym->private_extern || sym->section != (int)si) {
                continue;
            }
            if (sym->offset > (wide ? 0xFFFFFFFFu : 0xFFFFu)) {
                ok = omf_fail(wide
                                  ? "OMF public symbol offset exceeds 32 bits"
                                  : "OMF public symbol offset exceeds 16 bits");
                break;
            }
            ok = omf_put_name(&rec, sym->name);
            if (ok) {
                if (wide) {
                    put_u32(&rec, (uint32_t)sym->offset);
                } else {
                    put_u16(&rec, (unsigned)sym->offset);
                }
                put_u8(&rec, 0); /* type index */
            }
        }
        if (ok) {
            ok = omf_record(out, wide ? OMF_PUBDEF32 : OMF_PUBDEF, &rec);
        }
    }

    /* EXTDEF。 */
    if (ok && n_ext > n_common) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        for (size_t i = 0; ok && i < obj->n_syms; i++) {
            if (ext_map[i] == 0 || obj->syms[i].common) {
                continue;
            }
            ok = omf_put_name(&rec, obj->syms[i].name);
            if (ok) {
                put_u8(&rec, 0); /* type index */
            }
        }
        if (ok) {
            ok = omf_record(out, OMF_EXTDEF, &rec);
        }
    }

    /* COMDEF（ADR-0223 D11）：near 公共符号 + 对齐。
     * body = name + type index 0 + data type 0x61 + length + alignment。 */
    if (ok && n_common > 0) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        for (size_t i = 0; ok && i < obj->n_syms; i++) {
            const LangObjSym *sym = &obj->syms[i];
            if (!sym->common || sym->section_sym || sym->section != -1 ||
                !sym->name || !sym->name[0]) {
                continue;
            }
            uint32_t align = sym->common_align ? sym->common_align : 1;
            uint32_t size = sym->common_size;
            uint32_t size_limit = any32 ? 0xFFFFFFFFu : 0xFFFFu;
            if (size == 0 || size > size_limit || align > 0xFFFF ||
                (align & (align - 1)) != 0 || size % align != 0) {
                ok = omf_fail("OMF common symbol size/alignment is invalid");
                break;
            }
            ok = omf_put_name(&rec, sym->name);
            if (ok) {
                put_u8(&rec, 0);    /* type index */
                put_u8(&rec, 0x61); /* near communal */
                ok = omf_put_communal(&rec, size / align);
            }
            if (ok) {
                ok = omf_put_communal(&rec, align);
            }
        }
        if (ok) {
            ok = omf_record(out, OMF_COMDEF, &rec);
        }
    }

    /* LEDATA + FIXUPP。 */
    for (size_t si = 0; ok && si < n_secs; si++) {
        const LangObjSection *s = &obj->secs[si];
        if (s->type == LANG_SEC_NOBITS || s->size == 0) {
            continue;
        }
        unsigned sbits = s->bits ? s->bits : 16;
        size_t pos = 0;
        while (ok && pos < (size_t)s->size) {
            size_t end = pos + OMF_LEDATA_MAX;
            if (end > s->size) {
                end = (size_t)s->size;
            }
            /* 不让被修正字段跨 1 KiB 块边界；宽度按节位宽与重定位
             * 类型取 2 或 4 字节（ADR-0224 D6）。 */
            bool moved = true;
            while (moved) {
                moved = false;
                for (size_t r = 0; r < s->n_relocs; r++) {
                    size_t ro = s->relocs[r].offset;
                    size_t rw = omf_reloc_width(s, &s->relocs[r]);
                    if (ro >= pos && ro < end && ro + rw > end) {
                        end = ro;
                        moved = true;
                    }
                }
            }
            if (end <= pos) {
                ok = omf_fail("OMF LEDATA chunk cannot be split");
                break;
            }

            uint8_t chunk[OMF_LEDATA_MAX];
            bool locked[OMF_LEDATA_MAX];
            memset(locked, 0, end - pos);

            /* 本文件内定义的符号走段目标：绝对修正把“符号偏移 + 加数”
             * 写进字段（NASM 同形），PC 相对则清空字段、把目标偏移放进
             * FIXUPP 的 Target Displacement。外部符号保持字段加数，
             * 由链接期按符号偏移求解。 */
            for (size_t k = pos; k < end; k++) {
                chunk[k - pos] = k < s->bytes.len
                                     ? (unsigned char)s->bytes.data[k]
                                     : 0;
            }
            for (size_t r = 0; r < s->n_relocs; r++) {
                const LangObjReloc *rel = &s->relocs[r];
                if (rel->offset < pos || rel->offset >= end) {
                    continue;
                }
                uint32_t o = rel->offset - (uint32_t)pos;
                size_t rw = omf_reloc_width(s, rel);
                /* 被修正字段不得进入 LIDATA 重复串。 */
                for (size_t w = 0; w < rw; w++) {
                    locked[o + w] = true;
                }
                if (rel->sym >= obj->n_syms) {
                    continue;
                }
                const LangObjSym *rs = &obj->syms[rel->sym];
                if (!rs->name || !rs->name[0] || rs->section < 0) {
                    continue;
                }
                /* 只有绝对修正把目标偏移写进字段；PC 相对字段清零。
                 * 远指针写偏移半、选择子半保持 0（ADR-0229 D3）。 */
                int64_t v = rel->addend +
                            (rs->section_sym ? 0 : (int64_t)rs->offset);
                if (rel->type == LANG_R_X86_64_16 ||
                    rel->type == LANG_R_FAR16) {
                    chunk[o] = (uint8_t)(v & 0xFF);
                    chunk[o + 1] = (uint8_t)((v >> 8) & 0xFF);
                } else if (rel->type == LANG_R_X86_64_32 ||
                           rel->type == LANG_R_X86_64_32S ||
                           rel->type == LANG_R_FAR32) {
                    chunk[o] = (uint8_t)(v & 0xFF);
                    chunk[o + 1] = (uint8_t)((v >> 8) & 0xFF);
                    chunk[o + 2] = (uint8_t)((v >> 16) & 0xFF);
                    chunk[o + 3] = (uint8_t)((v >> 24) & 0xFF);
                } else {
                    for (size_t w = 0; w < rw; w++) {
                        chunk[o + w] = 0;
                    }
                }
            }

            /* 块内按重复串切分（ADR-0223 D13）：无重复区的字节仍走
             * LEDATA；重复串写 LIDATA，FIXUPP 紧随各自的数据记录。 */
            size_t lit = pos;
            size_t k = pos;
            while (ok && k < end) {
                if (locked[k - pos]) {
                    k++;
                    continue;
                }
                unsigned period = 0;
                size_t span = 0;
                if (!omf_find_repeat(chunk, end - pos, k - pos, locked,
                                     &period, &span)) {
                    k++;
                    continue;
                }
                if (k > lit) {
                    ok = omf_emit_ledata(out, (unsigned)si + 1, lit, sbits,
                                         chunk + (lit - pos), k - lit, &rec) &&
                         omf_emit_fixups(out, obj, s, lit, k, ext_map,
                                         sec_group);
                }
                if (ok) {
                    ok = omf_emit_lidata(out, (unsigned)si + 1, k, sbits,
                                         (unsigned)(span / period),
                                         chunk + (k - pos), period, &rec);
                }
                k += span;
                lit = k;
            }
            if (ok && lit < end) {
                ok = omf_emit_ledata(out, (unsigned)si + 1, lit, sbits,
                                     chunk + (lit - pos), end - lit, &rec) &&
                     omf_emit_fixups(out, obj, s, lit, end, ext_map,
                                     sec_group);
            }
            pos = end;
        }
    }

    /* MODEND：无起始地址；含 32 位节时用 MODEND32（ADR-0224 D7）。 */
    if (ok) {
        sbuf_free(&rec);
        sbuf_init(&rec);
        put_u8(&rec, 0);
        ok = omf_record(out, any32 ? OMF_MODEND32 : OMF_MODEND, &rec);
    }

    sbuf_free(&rec);
    free(sec_group);
    free(grp_name);
    free(ext_map);
    free(seg_class);
    free(seg_name);
    omf_names_free(&names);
    return ok;
}
