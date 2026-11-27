#include "lang_obj.h"

#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        diag_oom();
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        diag_oom();
    }
    return r;
}

/* ADR-0093 D4：ELF 的 st_info 绑定位读 `bind`（weak/global/local），类型位
 * 读 `sym_type`；节符号恒为 LOCAL + STT_SECTION。st_other 只有可见性低两位。 */
static unsigned elf_sym_info(const LangObjSym *s) {
    unsigned bind = s->section_sym ? ELF64_STB_LOCAL : (unsigned)s->bind;
    unsigned type = s->section_sym ? ELF64_STT_SECTION : (unsigned)s->sym_type;
    return (bind << 4) | type;
}

static unsigned elf_sym_other(const LangObjSym *s) {
    return s->section_sym ? 0u : (unsigned)s->vis;
}

void lang_obj_init(LangObj *obj) {
    memset(obj, 0, sizeof *obj);
}

void lang_obj_free(LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        LangObjSection *s = &obj->secs[i];
        free(s->name);
        sbuf_free(&s->bytes);
        free(s->relocs);
    }
    free(obj->secs);
    for (size_t i = 0; i < obj->n_syms; i++) {
        free(obj->syms[i].name);
    }
    free(obj->syms);
    free(obj->coff_debug_file);
    memset(obj, 0, sizeof *obj);
}

int lang_obj_add_section(LangObj *obj, const char *name) {
    if (obj->n_secs == obj->cap_secs) {
        size_t ncap = obj->cap_secs ? obj->cap_secs * 2 : 8;
        obj->secs = (LangObjSection *)xrealloc(obj->secs,
                                               ncap * sizeof *obj->secs);
        obj->cap_secs = ncap;
    }
    LangObjSection *s = &obj->secs[obj->n_secs];
    memset(s, 0, sizeof *s);
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->type = LANG_SEC_PROGBITS;
    s->flags = ELF64_SHF_ALLOC;
    s->align = 1;
    sbuf_init(&s->bytes);
    return (int)obj->n_secs++;
}

size_t lang_obj_add_sym(LangObj *obj, const char *name, int section,
                        uint64_t offset, bool global, bool section_sym) {
    if (obj->n_syms == obj->cap_syms) {
        size_t ncap = obj->cap_syms ? obj->cap_syms * 2 : 8;
        obj->syms = (LangObjSym *)xrealloc(obj->syms, ncap * sizeof *obj->syms);
        obj->cap_syms = ncap;
    }
    LangObjSym *s = &obj->syms[obj->n_syms];
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->section = section;
    s->offset = offset;
    s->global = global;
    s->section_sym = section_sym;
    s->sym_type = LANG_SYM_NOTYPE;
    /* ADR-0093 D4：bind 默认由 global 派生；vis/private_extern 由声明覆盖。 */
    s->bind = global ? LANG_BIND_GLOBAL : LANG_BIND_LOCAL;
    s->vis = LANG_VIS_DEFAULT;
    s->private_extern = false;
    return obj->n_syms++;
}

void lang_obj_set_debug_file(LangObj *obj, const char *name) {
    free(obj->coff_debug_file);
    obj->coff_debug_file = NULL;
    if (name && name[0]) {
        obj->coff_debug_file = (char *)xmalloc(strlen(name) + 1);
        strcpy(obj->coff_debug_file, name);
    }
}

void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type,
                        int64_t addend, uint32_t sym) {
    LangObjSection *s = &obj->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 4;
        s->relocs = (LangObjReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    LangObjReloc *r = &s->relocs[s->n_relocs++];
    r->offset = offset;
    r->type = type;
    r->addend = addend;
    r->sym = sym;
}

static uint64_t align_up(uint64_t v, uint64_t a) {
    return (v + a - 1) / a * a;
}

void lang_obj_write_bin(const LangObj *obj, SBuf *out) {
    if (!obj->bin_section_align) {
        for (size_t i = 0; i < obj->n_secs; i++) {
            const LangObjSection *s = &obj->secs[i];
            if (s->bytes.len > 0) {
                sbuf_putn(out, s->bytes.data, s->bytes.len);
            }
        }
        return;
    }

    /* ADR-0082 D4：NASM bin 的节间零填充。地址游标从 org 起算但不写
     * org 字节；nobits 节不占文件字节，也不推动游标（NASM 先把它们
     * 从 progbits 链表摘走）。首节未显式写 align= 时保持 org 原址，
     * 只有后续节才按 align 上取整；显式 align= 的首节按自身对齐抬。 */
    uint64_t addr = obj->org_base; /* 文件游标：最后真正写出的字节末尾 */
    uint64_t pend = obj->org_base; /* 布局游标：含零长节的对齐结果 */
    bool first = true;
    for (size_t i = 0; i < obj->n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_NOBITS) {
            continue;
        }
        uint64_t a = s->align ? s->align : 1;
        uint64_t start = (first && !s->align_declared) ? pend
                                                      : align_up(pend, a);
        if (s->size == 0) {
            /* 零长节推进布局游标但不写字节：pad 留给后面第一个非空节。 */
            pend = start;
            first = false;
            continue;
        }
        for (uint64_t pad = start - addr; pad > 0; pad--) {
            sbuf_putc(out, 0);
        }
        if (s->bytes.len > 0) {
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
        addr = start + s->size;
        pend = addr;
        first = false;
    }
}

/* ---------------- 小端写出 ---------------- */

static void put_u8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(v & 0xFF));
}

static void put_u16(SBuf *b, unsigned v) {
    put_u8(b, v);
    put_u8(b, v >> 8);
}

static void put_u32(SBuf *b, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        put_u8(b, (unsigned)(v >> (8 * i)));
    }
}

static void put_u64(SBuf *b, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        put_u8(b, (unsigned)(v >> (8 * i)));
    }
}

/* ---------------- ELF64 writer ---------------- */

bool lang_obj_write_elf64(const LangObj *obj, SBuf *out) {
    size_t n_secs = obj->n_secs;
    size_t n_rela = 0;
    size_t i;

    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs > 0) {
            n_rela++;
        }
    }
    size_t symtab_idx = 1 + n_secs + n_rela;
    size_t strtab_idx = symtab_idx + 1;
    size_t shstrtab_idx = strtab_idx + 1;
    size_t n_sh = shstrtab_idx + 1;

    /* 1. 节名在 shstrtab 中的偏移：按节下标顺序（用户节 → .rela.* →
     *    .symtab → .strtab → .shstrtab）；NULL 节名为空，不占字节。 */
    uint32_t *name_off = (uint32_t *)xmalloc(n_sh * sizeof *name_off);
    uint32_t  name_cur = 1;
    name_off[0] = 0;
    for (i = 0; i < n_secs; i++) {
        name_off[1 + i] = name_cur;
        name_cur += (uint32_t)strlen(obj->secs[i].name) + 1;
    }
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            name_off[1 + n_secs + r] = name_cur;
            name_cur += (uint32_t)(5 + strlen(obj->secs[i].name) + 1);
            r++;
        }
    }
    name_off[symtab_idx] = name_cur;
    name_cur += 8; /* ".symtab\0" */
    name_off[strtab_idx] = name_cur;
    name_cur += 8; /* ".strtab\0" */
    name_off[shstrtab_idx] = name_cur;
    name_cur += 10; /* ".shstrtab\0" */
    uint64_t shstrtab_len = name_cur;

    /* 2. 布局：节数据 / .rela.* / .symtab / .strtab / .shstrtab 偏移 */
    uint64_t *data_off =
        (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *data_off);
    uint64_t off = 64; /* ELF header 之后 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        uint64_t a = s->align >= 1 ? s->align : 1;
        if (s->size > 0) {
            off = align_up(off, a);
            data_off[i] = off;
        } else {
            data_off[i] = 0;
        }
        if (s->type == LANG_SEC_PROGBITS) {
            off += s->bytes.len;
        }
    }
    uint64_t *rela_off =
        (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *rela_off);
    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            rela_off[i] = 0;
            continue;
        }
        off = align_up(off, 8);
        rela_off[i] = off;
        off += (uint64_t)obj->secs[i].n_relocs * 24;
    }
    uint64_t symtab_off = align_up(off, 8);
    off = symtab_off + (uint64_t)obj->n_syms * 24;
    uint64_t strtab_off = off;
    /* strtab：首字节是 NULL 符号（syms[0]）的空名，其后按符号顺序
     * 追加 syms[1..] 的名字（不去重、不去空名）。 */
    uint64_t strtab_len = 1;
    for (i = 1; i < obj->n_syms; i++) {
        strtab_len += (uint64_t)strlen(obj->syms[i].name) + 1;
    }
    off += strtab_len;
    uint64_t shstrtab_off = off;
    off += shstrtab_len;
    uint64_t shoff = align_up(off, 8);

    /* 3. ELF header */
    put_u8(out, 0x7F);
    sbuf_puts(out, "ELF");
    put_u8(out, ELF64_ELFCLASS64);
    put_u8(out, ELF64_ELFDATA2LSB);
    put_u8(out, ELF64_EV_CURRENT);
    put_u8(out, 0); /* EI_OSABI */
    for (int k = 0; k < 8; k++) {
        put_u8(out, 0); /* EI_ABIVERSION + padding */
    }
    put_u16(out, ELF64_ET_REL);
    put_u16(out, ELF64_EM_X86_64);
    put_u32(out, 1); /* e_version */
    put_u64(out, 0); /* e_entry */
    put_u64(out, 0); /* e_phoff */
    put_u64(out, shoff);
    put_u32(out, 0); /* e_flags */
    put_u16(out, 64); /* e_ehsize */
    put_u16(out, 0); /* e_phentsize */
    put_u16(out, 0); /* e_phnum */
    put_u16(out, 64); /* e_shentsize */
    put_u16(out, (unsigned)n_sh);
    put_u16(out, (unsigned)shstrtab_idx);

    /* 4. 节数据（nobits 与空节不写文件内容） */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_PROGBITS && s->size > 0) {
            while (out->len < data_off[i]) {
                put_u8(out, 0);
            }
            if (s->bytes.len > 0) {
                sbuf_putn(out, s->bytes.data, s->bytes.len);
            }
        }
    }
    /* .rela.* 数据 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs == 0) {
            continue;
        }
        while (out->len < rela_off[i]) {
            put_u8(out, 0);
        }
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            put_u64(out, rel->offset);
            put_u64(out, ((uint64_t)rel->sym << 32) | rel->type);
            put_u64(out, (uint64_t)rel->addend);
        }
    }
    /* .symtab */
    while (out->len < symtab_off) {
        put_u8(out, 0);
    }
    {
        uint32_t no = 0;
        for (i = 0; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            put_u32(out, no);
            put_u8(out, (unsigned char)elf_sym_info(s));
            put_u8(out, (unsigned char)elf_sym_other(s)); /* st_other */
            put_u16(out, s->section < 0 ? 0 : (unsigned)(s->section + 1));
            put_u64(out, s->offset);
            put_u64(out, 0); /* st_size */
            no += (uint32_t)strlen(s->name) + 1;
        }
    }
    /* .strtab */
    sbuf_putc(out, '\0');
    for (i = 1; i < obj->n_syms; i++) {
        sbuf_puts(out, obj->syms[i].name);
        sbuf_putc(out, '\0');
    }
    /* .shstrtab（与 name_off 同序：用户节 → .rela.* → .symtab 等） */
    sbuf_putc(out, '\0');
    for (i = 0; i < n_secs; i++) {
        sbuf_puts(out, obj->secs[i].name);
        sbuf_putc(out, '\0');
    }
    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            continue;
        }
        sbuf_puts(out, ".rela"); /* ".rela" + 节名（.text → .rela.text） */
        sbuf_puts(out, obj->secs[i].name);
        sbuf_putc(out, '\0');
    }
    sbuf_puts(out, ".symtab");
    sbuf_putc(out, '\0');
    sbuf_puts(out, ".strtab");
    sbuf_putc(out, '\0');
    sbuf_puts(out, ".shstrtab");
    sbuf_putc(out, '\0');

    /* 5. 节头表 */
    while (out->len < shoff) {
        put_u8(out, 0);
    }
    /* [0] NULL 节头 */
    for (int k = 0; k < 64; k++) {
        put_u8(out, 0);
    }
    /* [1..n] 用户节 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        put_u32(out, name_off[1 + i]);
        put_u32(out, (uint32_t)(s->type == LANG_SEC_NOBITS
                                      ? ELF64_SHT_NOBITS
                                      : ELF64_SHT_PROGBITS));
        put_u64(out, s->flags);
        put_u64(out, 0); /* sh_addr */
        put_u64(out, data_off[i]);
        put_u64(out, s->size);
        put_u32(out, 0); /* sh_link */
        put_u32(out, 0); /* sh_info */
        put_u64(out, s->align >= 1 ? s->align : 1);
        put_u64(out, 0); /* sh_entsize */
    }
    /* [n+1..] .rela.* */
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            put_u32(out, name_off[1 + n_secs + r]);
            put_u32(out, ELF64_SHT_RELA);
            put_u64(out, 0); /* sh_flags */
            put_u64(out, 0); /* sh_addr */
            put_u64(out, rela_off[i]);
            put_u64(out, (uint64_t)obj->secs[i].n_relocs * 24);
            put_u32(out, (uint32_t)symtab_idx);
            put_u32(out, (uint32_t)(1 + i)); /* 目标节下标 */
            put_u64(out, 8);
            put_u64(out, 24);
            r++;
        }
    }
    /* .symtab */
    {
        put_u32(out, name_off[symtab_idx]);
        put_u32(out, ELF64_SHT_SYMTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, symtab_off);
        put_u64(out, (uint64_t)obj->n_syms * 24);
        put_u32(out, (uint32_t)strtab_idx);
        /* sh_info = 首个 GLOBAL 符号下标；无 GLOBAL 时 = n_syms */
        uint32_t first_global = (uint32_t)obj->n_syms;
        for (i = 0; i < obj->n_syms; i++) {
            if (obj->syms[i].global) {
                first_global = (uint32_t)i;
                break;
            }
        }
        put_u32(out, first_global);
        put_u64(out, 8);
        put_u64(out, 24);
    }
    /* .strtab shdr */
    {
        put_u32(out, name_off[strtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, strtab_off);
        put_u64(out, strtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u64(out, 1);
        put_u64(out, 0);
    }
    /* .shstrtab shdr */
    {
        put_u32(out, name_off[shstrtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, shstrtab_off);
        put_u64(out, shstrtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u64(out, 1);
        put_u64(out, 0);
    }

    free(data_off);
    free(rela_off);
    free(name_off);
    return true;
}

/* ---------------- ELF32 (i386) writer，ADR-0048 ---------------- */

/* 内部重定位类型（ELF64 编号）-> i386。`64` 无法表达（ELF32 没有 64 位
 * 重定位），由发射阶段拦下（`reloc_type_supported`）；这里返回 0 兜底。 */
static uint32_t elf32_reloc_type(uint32_t type) {
    switch (type) {
    case LANG_R_X86_64_32:
    case LANG_R_X86_64_32S:
        return LANG_R_386_32;
    case LANG_R_X86_64_PC32:
    case LANG_R_X86_64_PLT32:
        return LANG_R_386_PC32;
    case LANG_R_X86_64_GOT32:
        return LANG_R_386_GOT32;
    case LANG_R_ELF32_PLT32:
        return LANG_R_386_PLT32;
    case LANG_R_ELF32_GOTOFF:
        return LANG_R_386_GOTOFF;
    case LANG_R_X86_64_GOTPC32:
        /* `wrt ..gotpc` 的非 PC 相对形态（ADR-0090 D4）。GOTPCREL 没有
         * 32 位对应类型，发射阶段已在 PC 相对上下文拒收。 */
        return LANG_R_386_GOTPC;
    case LANG_R_X86_64_16:
        return LANG_R_386_16;
    case LANG_R_X86_64_8:
        return LANG_R_386_8;
    default:
        return 0;
    }
}

/* REL 的加数宽度：8/16 位字段各 1/2 字节，其余 4 字节。 */
static uint32_t elf32_addend_width(uint32_t elf_type) {
    if (elf_type == LANG_R_386_8) {
        return 1;
    }
    if (elf_type == LANG_R_386_16) {
        return 2;
    }
    return 4;
}

/* 把加数写进被重定位字段（ELF32 的 REL 没有显式加数）。 */
static bool elf32_patch_addend(unsigned char *buf, size_t len, uint32_t off,
                               uint32_t width, int64_t addend) {
    if ((size_t)off + width > len) {
        return false;
    }
    uint64_t v = (uint64_t)addend;
    for (uint32_t i = 0; i < width; i++) {
        buf[off + i] = (unsigned char)((v >> (8 * i)) & 0xFF);
    }
    return true;
}

bool lang_obj_write_elf32(const LangObj *obj, SBuf *out) {
    const size_t n_secs = obj->n_secs;
    size_t       n_rel = 0;
    size_t       i;

    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs > 0) {
            n_rel++;
        }
    }
    size_t symtab_idx = 1 + n_secs + n_rel;
    size_t strtab_idx = symtab_idx + 1;
    size_t shstrtab_idx = strtab_idx + 1;
    size_t n_sh = shstrtab_idx + 1;

    /* 1. 节名偏移（与 shstrtab 同序：用户节 → .rel.* → .symtab 等） */
    uint32_t *name_off = (uint32_t *)xmalloc(n_sh * sizeof *name_off);
    uint32_t  name_cur = 1;
    name_off[0] = 0;
    for (i = 0; i < n_secs; i++) {
        name_off[1 + i] = name_cur;
        name_cur += (uint32_t)strlen(obj->secs[i].name) + 1;
    }
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            name_off[1 + n_secs + r] = name_cur;
            name_cur += (uint32_t)(4 + strlen(obj->secs[i].name) + 1);
            r++;
        }
    }
    name_off[symtab_idx] = name_cur;
    name_cur += 8;
    name_off[strtab_idx] = name_cur;
    name_cur += 8;
    name_off[shstrtab_idx] = name_cur;
    name_cur += 10;
    uint64_t shstrtab_len = name_cur;

    /* 2. 节字节副本：REL 的加数要回填进字段 */
    unsigned char **body =
        (unsigned char **)xmalloc((n_secs ? n_secs : 1) * sizeof *body);
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        body[i] = NULL;
        if (s->type != LANG_SEC_PROGBITS || s->bytes.len == 0) {
            continue;
        }
        body[i] = (unsigned char *)xmalloc(s->bytes.len);
        memcpy(body[i], s->bytes.data, s->bytes.len);
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint32_t            et = elf32_reloc_type(rel->type);
            if (et == 0) {
                diag_error_c("OB001", NULL, 0,
                             "ELF32 has no relocation for internal type %u",
                             rel->type);
                goto fail;
            }
            if (!elf32_patch_addend(body[i], s->bytes.len, rel->offset,
                                    elf32_addend_width(et), rel->addend)) {
                diag_error_c("OB002", NULL, 0,
                             "relocation offset %u is past the end of section "
                             "'%s'",
                             rel->offset, s->name);
                goto fail;
            }
        }
    }

    /* 3. 布局（ELF32 头 52 字节） */
    uint32_t *data_off = (uint32_t *)xmalloc((n_secs ? n_secs : 1) *
                                             sizeof *data_off);
    uint32_t  off = (uint32_t)sizeof(Elf32Ehdr);
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        uint64_t              a = s->align >= 1 ? s->align : 1;
        if (s->size > 0) {
            off = (uint32_t)align_up(off, a);
            data_off[i] = off;
        } else {
            data_off[i] = 0;
        }
        if (s->type == LANG_SEC_PROGBITS) {
            off += (uint32_t)s->bytes.len;
        }
    }
    uint32_t *rel_off = (uint32_t *)xmalloc((n_secs ? n_secs : 1) *
                                            sizeof *rel_off);
    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            rel_off[i] = 0;
            continue;
        }
        off = (uint32_t)align_up(off, 4);
        rel_off[i] = off;
        off += (uint32_t)obj->secs[i].n_relocs * (uint32_t)sizeof(Elf32Rel);
    }
    uint32_t symtab_off = (uint32_t)align_up(off, 4);
    off = symtab_off + (uint32_t)(obj->n_syms * sizeof(Elf32Sym));
    uint32_t strtab_off = off;
    uint32_t strtab_len = 1;
    for (i = 1; i < obj->n_syms; i++) {
        strtab_len += (uint32_t)strlen(obj->syms[i].name) + 1;
    }
    off += strtab_len;
    uint32_t shstr_off = off;
    off += (uint32_t)shstrtab_len;
    uint32_t shoff = (uint32_t)align_up(off, 4);

    /* 4. ELF header */
    put_u8(out, 0x7F);
    sbuf_puts(out, "ELF");
    put_u8(out, ELF32_ELFCLASS32);
    put_u8(out, ELF64_ELFDATA2LSB);
    put_u8(out, ELF64_EV_CURRENT);
    put_u8(out, 0); /* EI_OSABI */
    for (int k = 0; k < 8; k++) {
        put_u8(out, 0); /* EI_ABIVERSION + padding */
    }
    put_u16(out, ELF64_ET_REL);
    put_u16(out, ELF32_EM_386);
    put_u32(out, 1); /* e_version */
    put_u32(out, 0); /* e_entry */
    put_u32(out, 0); /* e_phoff */
    put_u32(out, shoff);
    put_u32(out, 0); /* e_flags */
    put_u16(out, (uint16_t)sizeof(Elf32Ehdr));
    put_u16(out, 0); /* e_phentsize */
    put_u16(out, 0); /* e_phnum */
    put_u16(out, (uint16_t)sizeof(Elf32Shdr));
    put_u16(out, (unsigned)n_sh);
    put_u16(out, (unsigned)shstrtab_idx);

    /* 5. 节数据（已回填加数） */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type != LANG_SEC_PROGBITS || s->size == 0) {
            continue;
        }
        while (out->len < data_off[i]) {
            put_u8(out, 0);
        }
        if (s->bytes.len > 0) {
            sbuf_putn(out, (const char *)body[i], s->bytes.len);
        }
    }
    /* 6. .rel.<name> */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs == 0) {
            continue;
        }
        while (out->len < rel_off[i]) {
            put_u8(out, 0);
        }
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint32_t            et = elf32_reloc_type(rel->type);
            put_u32(out, rel->offset);
            put_u32(out, ((uint32_t)rel->sym << 8) | et);
        }
    }
    /* 7. .symtab */
    while (out->len < symtab_off) {
        put_u8(out, 0);
    }
    {
        uint32_t no = 0;
        for (i = 0; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            put_u32(out, no);
            put_u32(out, (uint32_t)s->offset);
            put_u32(out, 0); /* st_size */
            put_u8(out, (unsigned char)elf_sym_info(s));
            put_u8(out, (unsigned char)elf_sym_other(s)); /* st_other */
            put_u16(out, s->section < 0 ? 0 : (unsigned)(s->section + 1));
            no += (uint32_t)strlen(s->name) + 1;
        }
    }
    /* 8. .strtab / .shstrtab */
    sbuf_putc(out, '\0');
    for (i = 1; i < obj->n_syms; i++) {
        sbuf_puts(out, obj->syms[i].name);
        sbuf_putc(out, '\0');
    }
    sbuf_putc(out, '\0');
    for (i = 0; i < n_secs; i++) {
        sbuf_puts(out, obj->secs[i].name);
        sbuf_putc(out, '\0');
    }
    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            continue;
        }
        sbuf_puts(out, ".rel");
        sbuf_puts(out, obj->secs[i].name);
        sbuf_putc(out, '\0');
    }
    sbuf_puts(out, ".symtab");
    sbuf_putc(out, '\0');
    sbuf_puts(out, ".strtab");
    sbuf_putc(out, '\0');
    sbuf_puts(out, ".shstrtab");
    sbuf_putc(out, '\0');

    /* 9. 节头表（40 字节/项） */
    while (out->len < shoff) {
        put_u8(out, 0);
    }
    for (int k = 0; k < (int)sizeof(Elf32Shdr); k++) {
        put_u8(out, 0); /* NULL 节头 */
    }
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        put_u32(out, name_off[1 + i]);
        put_u32(out, (uint32_t)(s->type == LANG_SEC_NOBITS
                                    ? ELF64_SHT_NOBITS
                                    : ELF64_SHT_PROGBITS));
        put_u32(out, s->flags);
        put_u32(out, 0); /* sh_addr */
        put_u32(out, data_off[i]);
        put_u32(out, (uint32_t)s->size);
        put_u32(out, 0); /* sh_link */
        put_u32(out, 0); /* sh_info */
        put_u32(out, (uint32_t)(s->align >= 1 ? s->align : 1));
        put_u32(out, 0); /* sh_entsize */
    }
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            put_u32(out, name_off[1 + n_secs + r]);
            put_u32(out, ELF32_SHT_REL);
            put_u32(out, 0); /* sh_flags */
            put_u32(out, 0); /* sh_addr */
            put_u32(out, rel_off[i]);
            put_u32(out, (uint32_t)obj->secs[i].n_relocs *
                             (uint32_t)sizeof(Elf32Rel));
            put_u32(out, (uint32_t)symtab_idx);
            put_u32(out, (uint32_t)(1 + i)); /* 目标节下标 */
            put_u32(out, 4);
            put_u32(out, (uint32_t)sizeof(Elf32Rel));
            r++;
        }
    }
    {
        put_u32(out, name_off[symtab_idx]);
        put_u32(out, ELF64_SHT_SYMTAB);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, symtab_off);
        put_u32(out, (uint32_t)(obj->n_syms * sizeof(Elf32Sym)));
        put_u32(out, (uint32_t)strtab_idx);
        uint32_t first_global = (uint32_t)obj->n_syms;
        for (i = 0; i < obj->n_syms; i++) {
            if (obj->syms[i].global) {
                first_global = (uint32_t)i;
                break;
            }
        }
        put_u32(out, first_global);
        put_u32(out, 4);
        put_u32(out, (uint32_t)sizeof(Elf32Sym));
    }
    {
        put_u32(out, name_off[strtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, strtab_off);
        put_u32(out, strtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, 1);
        put_u32(out, 0);
    }
    {
        put_u32(out, name_off[shstrtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, shstr_off);
        put_u32(out, (uint32_t)shstrtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, 1);
        put_u32(out, 0);
    }

    for (i = 0; i < n_secs; i++) {
        free(body[i]);
    }
    free(body);
    free(data_off);
    free(rel_off);
    free(name_off);
    return true;

fail:
    for (i = 0; i < n_secs; i++) {
        free(body[i]);
    }
    free(body);
    free(name_off);
    return false;
}

/* ---------------- COFF (win64) writer ---------------- */

/* 节对齐 -> IMAGE_SCN_ALIGN_*（2 的幂；越界按 8192 截断，与链接器行为
 * 一致：更大的对齐只能靠节内填充表达）。 */
static uint32_t coff_align_bits(uint64_t align) {
    switch (align) {
    case 1:
        return COFF_SCN_ALIGN_1BYTES;
    case 2:
        return COFF_SCN_ALIGN_2BYTES;
    case 4:
        return COFF_SCN_ALIGN_4BYTES;
    case 8:
        return COFF_SCN_ALIGN_8BYTES;
    case 16:
        return COFF_SCN_ALIGN_16BYTES;
    case 32:
        return COFF_SCN_ALIGN_32BYTES;
    case 64:
        return COFF_SCN_ALIGN_64BYTES;
    case 128:
        return COFF_SCN_ALIGN_128BYTES;
    case 256:
        return COFF_SCN_ALIGN_256BYTES;
    case 512:
        return COFF_SCN_ALIGN_512BYTES;
    case 1024:
        return COFF_SCN_ALIGN_1024BYTES;
    case 2048:
        return COFF_SCN_ALIGN_2048BYTES;
    case 4096:
        return COFF_SCN_ALIGN_4096BYTES;
    default:
        return COFF_SCN_ALIGN_8192BYTES;
    }
}

static uint32_t coff_section_flags(const LangObjSection *s) {
    /* CodeView 调试节（ADR-0101 / TC-139）：NASM 实测 flags=0x42100040
     * = MEM_DISCARDABLE(0x02000000) | ALIGN_1BYTES | INIT_DATA | MEM_READ。 */
    if (strcmp(s->name, ".debug$S") == 0 ||
        strcmp(s->name, ".debug$T") == 0) {
        return COFF_SCN_MEM_DISCARDABLE | COFF_SCN_ALIGN_1BYTES |
               COFF_SCN_CNT_INIT_DATA | COFF_SCN_MEM_READ;
    }
    uint32_t f = coff_align_bits(s->align >= 1 ? s->align : 1);
    if (s->type == LANG_SEC_NOBITS) {
        return f | COFF_SCN_CNT_UNINIT_DATA | COFF_SCN_MEM_READ |
               COFF_SCN_MEM_WRITE;
    }
    if ((s->flags & ELF64_SHF_EXECINSTR) != 0) {
        return f | COFF_SCN_CNT_CODE | COFF_SCN_MEM_EXECUTE |
               COFF_SCN_MEM_READ;
    }
    if ((s->flags & ELF64_SHF_WRITE) != 0) {
        return f | COFF_SCN_CNT_INIT_DATA | COFF_SCN_MEM_READ |
               COFF_SCN_MEM_WRITE;
    }
    return f | COFF_SCN_CNT_INIT_DATA | COFF_SCN_MEM_READ;
}

/* 内部重定位类型（ELF 编号）-> COFF。8/16 位无对应类型：返回 false，
 * 由调用方报错（正常路径上发射阶段已拦住，这里是兜底）。 */
static bool coff_reloc_type(uint32_t type, uint16_t *out) {
    switch (type) {
    case LANG_R_X86_64_64:
        *out = COFF_REL_AMD64_ADDR64;
        return true;
    case LANG_R_X86_64_32:
    case LANG_R_X86_64_32S:
        *out = COFF_REL_AMD64_ADDR32;
        return true;
    case LANG_R_X86_64_PC32:
    case LANG_R_X86_64_PLT32:
        *out = COFF_REL_AMD64_REL32;
        return true;
    case LANG_R_COFF_SECTION:
        *out = COFF_REL_AMD64_SECTION;
        return true;
    case LANG_R_COFF_SECREL:
        *out = COFF_REL_AMD64_SECREL;
        return true;
    default:
        return false;
    }
}

/* 内部重定位类型（ELF 编号）-> COFF i386。COFF i386 没有 8/16 位类型
 * （`IMAGE_REL_I386_DIR16/REL16` 存在但 PE 链接器不接受对象文件使用），
 * 发射阶段已拒（ADR-0048 D5），这里是兜底。 */
static bool coff_reloc_type32(uint32_t type, uint16_t *out) {
    switch (type) {
    case LANG_R_X86_64_32:
    case LANG_R_X86_64_32S:
        *out = COFF_REL_I386_DIR32;
        return true;
    case LANG_R_X86_64_PC32:
    case LANG_R_X86_64_PLT32:
        *out = COFF_REL_I386_REL32;
        return true;
    case LANG_R_COFF_SECTION:
        *out = COFF_REL_I386_SECTION;
        return true;
    case LANG_R_COFF_SECREL:
        *out = COFF_REL_I386_SECREL;
        return true;
    default:
        return false;
    }
}

/* COFF REL 没有显式加数字段：加数必须先写回被重定位字节。
 * 字段宽度按重定位类型定：ADDR64 为 8，CodeView SECTION 为 2（NASM
 * 实测 S_LABEL32 的段号字段），其余 4。ADR-0102 D3。 */
static uint32_t coff_addend_width(uint16_t type, bool is64) {
    if (is64 && type == COFF_REL_AMD64_ADDR64) {
        return 8;
    }
    if (type == COFF_REL_AMD64_SECTION || type == COFF_REL_I386_SECTION) {
        return 2;
    }
    return 4;
}

static bool coff_patch_addend(unsigned char *buf, size_t len, uint32_t off,
                              uint32_t width, int64_t addend) {
    if ((size_t)off + width > len) {
        return false;
    }
    uint64_t v = (uint64_t)addend;
    for (uint32_t i = 0; i < width; i++) {
        buf[off + i] = (unsigned char)((v >> (8 * i)) & 0xFF);
    }
    return true;
}

/* 字符串表：开头 4 字节是表长（含自身）。名字按需追加，返回相对表首的
 * 偏移（首个别名恒为 4）。 */
static uint32_t coff_strtab_add(SBuf *tab, const char *name) {
    uint32_t off = (uint32_t)tab->len;
    sbuf_puts(tab, name);
    sbuf_putc(tab, '\0');
    return off;
}

/* win64 与 win32 的磁盘结构完全同形（节头 40 / 符号 18 / 重定位 10），
 * 只有 Machine 与重定位类型不同——共用一份实现，避免两份代码各自漂移。 */
static bool coff_write(const LangObj *obj, SBuf *out, bool is64) {
    const char  *fmt_name = is64 ? "win64" : "win32";
    const size_t n_secs = obj->n_secs;
    const size_t n_ir_syms = obj->n_syms;
    const char  *dbg_file = obj->coff_debug_file;
    const bool   has_file = dbg_file && dbg_file[0];
    const size_t file_syms = has_file ? 2 : 0; /* .file + aux */

    /* ADR-0102 D2：COFF 符号表没有空首项；`-g` 时首条是 .file + aux。 */
    size_t n_user_syms = 0;
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (!obj->syms[i].section_sym) {
            n_user_syms++;
        }
    }
    const size_t n_syms = file_syms + 2 * n_secs + n_user_syms;

    uint32_t *ir2coff =
        (uint32_t *)xmalloc((n_ir_syms ? n_ir_syms : 1) * sizeof *ir2coff);
    for (size_t i = 0; i < n_ir_syms; i++) {
        ir2coff[i] = 0;
    }
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (obj->syms[i].section_sym && obj->syms[i].section >= 0) {
            ir2coff[i] = (uint32_t)(file_syms +
                                    2 * (size_t)obj->syms[i].section);
        }
    }
    {
        uint32_t next = (uint32_t)(file_syms + 2 * n_secs);
        for (size_t i = 1; i < n_ir_syms; i++) {
            if (!obj->syms[i].section_sym) {
                ir2coff[i] = next++;
            }
        }
    }

    SBuf strtab;
    sbuf_init(&strtab);
    put_u32(&strtab, 0);

    uint32_t *sec_name_off =
        (uint32_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *sec_name_off);
    for (size_t i = 0; i < n_secs; i++) {
        const char *nm = obj->secs[i].name;
        sec_name_off[i] =
            strlen(nm) > COFF_SYM_NAME_MAX ? coff_strtab_add(&strtab, nm) : 0;
    }
    uint32_t *sym_name_off =
        (uint32_t *)xmalloc((n_ir_syms ? n_ir_syms : 1) * sizeof *sym_name_off);
    for (size_t i = 0; i < n_ir_syms; i++) {
        sym_name_off[i] = 0;
    }
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (obj->syms[i].section_sym) {
            continue;
        }
        const char *nm = obj->syms[i].name;
        sym_name_off[i] =
            strlen(nm) > COFF_SYM_NAME_MAX ? coff_strtab_add(&strtab, nm) : 0;
    }
    {
        uint32_t total = (uint32_t)strtab.len;
        for (int k = 0; k < 4; k++) {
            strtab.data[k] = (char)((total >> (8 * k)) & 0xFF);
        }
    }

    /* ADR-0102 D3：COFF REL 没有 addend 字段，先按类型把加数写回节字节。 */
    unsigned char **body =
        (unsigned char **)xmalloc((n_secs ? n_secs : 1) * sizeof *body);
    for (size_t i = 0; i < n_secs; i++) {
        body[i] = NULL;
        const LangObjSection *s = &obj->secs[i];
        if (s->type != LANG_SEC_NOBITS && s->bytes.len > 0) {
            body[i] = (unsigned char *)xmalloc(s->bytes.len);
            memcpy(body[i], s->bytes.data, s->bytes.len);
        }
    }
    bool ok = true;
    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (size_t r = 0; ok && r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint16_t            ctype = 0;
            const bool mapped = is64 ? coff_reloc_type(rel->type, &ctype)
                                     : coff_reloc_type32(rel->type, &ctype);
            if (!mapped) {
                diag_error_c("OB001", NULL, 0,
                             "COFF (%s) has no relocation for internal "
                             "type %u",
                             fmt_name, rel->type);
                ok = false;
                break;
            }
            /* ADR-0102 D3：只有 CodeView 的 SECTION/SECREL 字段需要写回
             * 加数；普通 REL32/ADDR32 的加数由 COFF 重定位语义隐含，写了
             * 会改变既有普通对象字节（win64_coff_struct 对拍）。 */
            if (rel->type != LANG_R_COFF_SECTION &&
                rel->type != LANG_R_COFF_SECREL) {
                continue;
            }
            uint32_t width = coff_addend_width(ctype, is64);
            if (!body[i] || !coff_patch_addend(body[i], s->bytes.len,
                                               rel->offset, width,
                                               rel->addend)) {
                diag_error_c("OB002", NULL, 0,
                             "relocation offset %u is past the end of "
                             "section '%s'",
                             rel->offset, s->name);
                ok = false;
                break;
            }
        }
    }
    if (!ok) {
        for (size_t i = 0; i < n_secs; i++) {
            free(body[i]);
        }
        free(body);
        sbuf_free(&strtab);
        free(sec_name_off);
        free(sym_name_off);
        free(ir2coff);
        return false;
    }

    /* 布局：文件头 → 节头表 → 节数据 → 重定位 → 符号表 → 字符串表 */
    const uint64_t hdr_end =
        COFF_FILE_HEADER_LEN + (uint64_t)COFF_SECTION_HDR_LEN * n_secs;

    uint64_t *raw_ptr =
        (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *raw_ptr);
    uint64_t *rel_ptr =
        (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *rel_ptr);

    uint64_t off = hdr_end;
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_PROGBITS && s->bytes.len > 0) {
            raw_ptr[i] = off;
            off += s->bytes.len;
        } else {
            raw_ptr[i] = 0;
        }
    }
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs > 0) {
            rel_ptr[i] = off;
            off += (uint64_t)s->n_relocs * COFF_RELOC_LEN;
        } else {
            rel_ptr[i] = 0;
        }
    }
    const uint64_t symptr = off;
    const uint64_t strptr = symptr + (uint64_t)n_syms * COFF_SYM_LEN;

    put_u16(out, is64 ? COFF_MACHINE_AMD64 : COFF_MACHINE_I386);
    put_u16(out, (unsigned)n_secs);
    put_u32(out, 0);
    put_u32(out, (uint32_t)symptr);
    put_u32(out, (uint32_t)n_syms);
    put_u16(out, 0);
    put_u16(out, 0);

    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (sec_name_off[i] != 0) {
            char tmp[16];
            int  n = snprintf(tmp, sizeof tmp, "/%u", sec_name_off[i]);
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                put_u8(out, k < n ? (unsigned)tmp[k] : 0);
            }
        } else {
            size_t n = strlen(s->name);
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                put_u8(out, k < (int)n ? (unsigned)s->name[k] : 0);
            }
        }
        put_u32(out, 0);
        put_u32(out, 0);
        put_u32(out, (uint32_t)(s->type == LANG_SEC_NOBITS
                                    ? s->size
                                    : s->bytes.len));
        put_u32(out, (uint32_t)raw_ptr[i]);
        put_u32(out, (uint32_t)rel_ptr[i]);
        put_u32(out, 0);
        put_u16(out, (unsigned)(s->n_relocs > 0xFFFFu ? 0xFFFFu
                                                      : s->n_relocs));
        put_u16(out, 0);
        put_u32(out, coff_section_flags(s));
    }

    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_PROGBITS && s->bytes.len > 0 && body[i]) {
            sbuf_putn(out, (const char *)body[i], s->bytes.len);
        }
    }

    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (size_t r = 0; ok && r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint16_t             ctype = 0;
            const bool mapped = is64 ? coff_reloc_type(rel->type, &ctype)
                                     : coff_reloc_type32(rel->type, &ctype);
            if (!mapped) {
                diag_error_c("OB001", NULL, 0,
                             "COFF (%s) has no relocation for internal "
                             "type %u",
                             fmt_name, rel->type);
                ok = false;
                break;
            }
            put_u32(out, rel->offset);
            put_u32(out, ir2coff[rel->sym]);
            put_u16(out, ctype);
        }
    }

    if (ok) {
        if (has_file) {
            const char file_sym_name[] = ".file";
            size_t     n = sizeof file_sym_name - 1;
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                put_u8(out, k < (int)n ? (unsigned)file_sym_name[k] : 0);
            }
            put_u32(out, 0);
            put_u16(out, (unsigned)(int16_t)-2); /* IMAGE_SYM_DEBUG */
            put_u16(out, 0);
            put_u8(out, COFF_SYM_CLASS_DEBUG);
            put_u8(out, 1);
            n = strlen(dbg_file);
            for (int k = 0; k < COFF_SYM_LEN; k++) {
                put_u8(out, (size_t)k < n ? (unsigned)dbg_file[k] : 0);
            }
        }
        for (size_t i = 0; i < n_secs; i++) {
            const LangObjSection *s = &obj->secs[i];
            const char            *nm = s->name;
            size_t                 n = strlen(nm);
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                put_u8(out, k < (int)n ? (unsigned)nm[k] : 0);
            }
            put_u32(out, 0);
            put_u16(out, (unsigned)(i + 1));
            put_u16(out, 0);
            put_u8(out, COFF_SYM_CLASS_STATIC);
            put_u8(out, 1);
            put_u32(out, (uint32_t)s->size);
            put_u16(out, (unsigned)(s->n_relocs > 0xFFFFu ? 0xFFFFu
                                                          : s->n_relocs));
            put_u16(out, 0);
            put_u32(out, 0);
            put_u16(out, 0);
            put_u8(out, 0);
            put_u8(out, 0);
            put_u8(out, 0);
            put_u8(out, 0);
        }
        for (size_t i = 1; i < n_ir_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            if (s->section_sym) {
                continue;
            }
            const char *nm = s->name;
            size_t      n = strlen(nm);
            if (sym_name_off[i] != 0) {
                char tmp[16];
                int  len = snprintf(tmp, sizeof tmp, "/%u", sym_name_off[i]);
                for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                    put_u8(out, k < len ? (unsigned)tmp[k] : 0);
                }
            } else {
                for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                    put_u8(out, k < (int)n ? (unsigned)nm[k] : 0);
                }
            }
            put_u32(out, (uint32_t)s->offset);
            put_u16(out, (unsigned)(s->section < 0 ? 0 : s->section + 1));
            put_u16(out, (unsigned)(s->sym_type == LANG_SYM_FUNC
                                        ? COFF_SYM_DTYPE_FUNCTION
                                        : 0));
            put_u8(out, (unsigned)((s->section < 0 || s->global)
                                       ? COFF_SYM_CLASS_EXTERNAL
                                       : COFF_SYM_CLASS_STATIC));
            put_u8(out, 0);
        }
    }

    if (ok) {
        while (out->len < strptr) {
            put_u8(out, 0);
        }
        sbuf_putn(out, strtab.data, strtab.len);
    }

    for (size_t i = 0; i < n_secs; i++) {
        free(body[i]);
    }
    free(body);
    sbuf_free(&strtab);
    free(sec_name_off);
    free(sym_name_off);
    free(raw_ptr);
    free(rel_ptr);
    free(ir2coff);
    return ok;
}

bool lang_obj_write_win64(const LangObj *obj, SBuf *out) {
    return coff_write(obj, out, true);
}

bool lang_obj_write_win32(const LangObj *obj, SBuf *out) {
    return coff_write(obj, out, false);
}

/* ================================================================
 * Mach-O (macho64) writer（ADR-0047）
 * ================================================================ */

/* 节名映射（ADR-0047 D4）。已知四个名字走公认映射，其余按
 * 「__DATA 段的 __<name>」自动落位——不做静默截断：两个不同的节撞成
 * 同一个名字会让链接结果错得没有痕迹。返回 false 表示名字过长。 */
static bool macho_section_names(const LangObjSection *s, char sect[MACHO_NAME_MAX],
                                char seg[MACHO_NAME_MAX], uint32_t *type_bits) {
    bool exec = (s->flags & ELF64_SHF_EXECINSTR) != 0;
    const char *name = s->name;
    const char *sect_full = NULL;
    const char *seg_full = NULL;
    char buf[MACHO_NAME_MAX];
    bool is_debug = false;

    if (strcmp(name, ".text") == 0) {
        sect_full = "__text";
        seg_full = "__TEXT";
    } else if (strcmp(name, ".data") == 0) {
        sect_full = "__data";
        seg_full = "__DATA";
    } else if (strcmp(name, ".bss") == 0) {
        sect_full = "__bss";
        seg_full = "__DATA";
    } else if (strcmp(name, ".rodata") == 0) {
        sect_full = "__const";
        seg_full = "__TEXT";
    } else if (strncmp(name, ".debug_", 7) == 0) {
        /* DWARF 调试节（ADR-0101 / TC-138）：NASM 把 .debug_* 落成
         * __DWARF 段的 __debug_*，flags=S_ATTR_DEBUG，且不带重定位位。 */
        int n = snprintf(buf, sizeof buf, "__%s", name + 1);
        if (n < 0 || n >= MACHO_NAME_MAX) {
            diag_error_c("OB003", NULL, 0,
                         "section name '__%s' is longer than %d characters in "
                         "Mach-O", name + 1, MACHO_NAME_MAX - 1);
            return false;
        }
        sect_full = buf;
        seg_full = "__DWARF";
        is_debug = true;
    }

    if (sect_full == NULL) {
        /* 自动映射：去掉前导点，加 "__" 前缀 */
        if (name[0] == '.') {
            name++;
        }
        int n = snprintf(buf, sizeof buf, "__%s", name);
        if (n < 0 || n >= MACHO_NAME_MAX) {
            diag_error_c("OB003", NULL, 0,
                         "section name '__%s' is longer than %d characters in "
                         "Mach-O",
                         name, MACHO_NAME_MAX - 1);
            return false;
        }
        sect_full = buf;
        seg_full = exec ? "__TEXT" : "__DATA";
    }

    memset(sect, 0, MACHO_NAME_MAX);
    memset(seg, 0, MACHO_NAME_MAX);
    memcpy(sect, sect_full, strlen(sect_full));
    memcpy(seg, seg_full, strlen(seg_full));

    if (is_debug) {
        *type_bits = MACHO_S_ATTR_DEBUG;
        return true;
    }

    uint32_t bits = (s->type == LANG_SEC_NOBITS) ? MACHO_S_ZEROFILL
                                                 : MACHO_S_REGULAR;
    if (exec && s->type != LANG_SEC_NOBITS) {
        bits |= MACHO_S_ATTR_PURE_INSTRUCTIONS |
                MACHO_S_ATTR_SOME_INSTRUCTIONS;
    }
    if (s->n_relocs > 0) {
        bits |= MACHO_S_ATTR_LOC_RELOC | MACHO_S_ATTR_EXT_RELOC;
    }
    *type_bits = bits;
    return true;
}

/* 内部类型 -> (Mach-O 类型, pcrel, length)，ADR-0047 D5。 */
static bool macho_reloc_type(uint32_t type, uint32_t *out_type, bool *pcrel,
                             uint32_t *length) {
    switch (type) {
    case LANG_R_X86_64_64:
        *out_type = MACHO_X86_64_RELOC_UNSIGNED;
        *pcrel = false;
        *length = MACHO_RELOC_LEN_8;
        return true;
    case LANG_R_X86_64_PC32:
        *out_type = MACHO_X86_64_RELOC_SIGNED;
        *pcrel = true;
        *length = MACHO_RELOC_LEN_4;
        return true;
    case LANG_R_X86_64_PLT32:
        *out_type = MACHO_X86_64_RELOC_BRANCH;
        *pcrel = true;
        *length = MACHO_RELOC_LEN_4;
        return true;
    default:
        return false; /* 32/32S/8/16 在发射阶段已被拒（ADR-0047 D5） */
    }
}

/* 内部类型 -> (pcrel, length)。Mach-O i386 只有 VANILLA(0)，语义全在
 * pcrel/length 里（ADR-0048 D6）。与 macho64 相反，**32 位绝对地址合法**。 */
static bool macho_reloc_type32(uint32_t type, bool *pcrel, uint32_t *length) {
    switch (type) {
    case LANG_R_X86_64_32:
    case LANG_R_X86_64_32S:
        *pcrel = false;
        *length = MACHO_RELOC_LEN_4;
        return true;
    case LANG_R_X86_64_PC32:
    case LANG_R_X86_64_PLT32:
        *pcrel = true;
        *length = MACHO_RELOC_LEN_4;
        return true;
    case LANG_R_X86_64_16:
        *pcrel = false;
        *length = MACHO_RELOC_LEN_2;
        return true;
    case LANG_R_X86_64_8:
        *pcrel = false;
        *length = MACHO_RELOC_LEN_1;
        return true;
    default:
        return false; /* R_X86_64_64 在发射阶段已被拒（ADR-0048 D4） */
    }
}

static uint32_t macho_align_log2(uint64_t align) {
    uint32_t n = 0;
    while (align > 1 && n < 15) {
        align >>= 1;
        n++;
    }
    return n;
}

/* 重定位按 addr 升序写出（ADR-0047 D4）。发射顺序通常已升序，但「一个
 * 语句发多条重定位」与自动松弛都不保证，这里显式排一次。用插入排序是为了
 * **稳定**：同一 offset 上的多条（如 R_X86_64_64 紧跟 32 位补齐）必须保持
 * 发射顺序，否则链接器看到的成对记录会颠倒。 */
static void macho_reloc_order(const LangObjSection *s, size_t *ord) {
    for (size_t i = 0; i < s->n_relocs; i++) {
        ord[i] = i;
    }
    for (size_t i = 1; i < s->n_relocs; i++) {
        size_t v = ord[i];
        size_t j = i;
        while (j > 0 && s->relocs[ord[j - 1]].offset > s->relocs[v].offset) {
            ord[j] = ord[j - 1];
            j--;
        }
        ord[j] = v;
    }
}

/* 地址宽度随格式变：macho32 的地址/偏移字段是 4 字节。 */
static void put_ptr(SBuf *b, uint64_t v, bool is64) {
    if (is64) {
        put_u64(b, v);
    } else {
        put_u32(b, (uint32_t)v);
    }
}

/* macho64 与 macho32 共用一份实现：布局顺序、符号排序、节名映射与
 * 重定位顺序完全一致，差别只有头/命令/节头/nlist 的字段宽度与重定位
 * 类型。 */
static bool macho_write(const LangObj *obj, SBuf *out, bool is64) {
    size_t        n_secs = obj->n_secs;
    const uint32_t hdr_len   = is64 ? (uint32_t)MACHO_HEADER_LEN
                                    : (uint32_t)MACHO_HEADER_LEN_32;
    const uint32_t seg_cmd   = is64 ? (uint32_t)MACHO_SEGMENT_CMD_LEN
                                    : (uint32_t)MACHO_SEGMENT_CMD_LEN_32;
    const uint32_t sec_len   = is64 ? (uint32_t)MACHO_SECTION_LEN
                                    : (uint32_t)MACHO_SECTION_LEN_32;
    const uint32_t nlist_len = is64 ? (uint32_t)MACHO_NLIST_LEN
                                    : (uint32_t)MACHO_NLIST_LEN_32;
    const char    *fmt_name = is64 ? "macho64" : "macho32";

    /* 符号表：只收用户符号（Mach-O 没有节符号的概念） */
    size_t n_user = 0;
    for (size_t i = 1; i < obj->n_syms; i++) {
        if (!obj->syms[i].section_sym) {
            n_user++;
        }
    }
    bool has_symtab = n_user > 0;

    /* 符号顺序：本地定义 → 全局定义 → 未定义（ADR-0047 D6）。
     * macho_idx 把 IR 下标映射成 Mach-O 符号表下标。 */
    int *macho_idx = (int *)xmalloc(obj->n_syms * sizeof *macho_idx);
    for (size_t i = 0; i < obj->n_syms; i++) {
        macho_idx[i] = -1;
    }
    uint32_t next_sym = 0;
    for (int pass = 0; pass < 3; pass++) {
        for (size_t i = 1; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            if (s->section_sym) {
                continue;
            }
            bool undef = s->section < 0;
            bool want = (pass == 0) ? (!undef && !s->global)
                      : (pass == 1) ? (!undef && s->global)
                                    : undef;
            if (want) {
                macho_idx[i] = (int)next_sym++;
            }
        }
    }

    /* 节地址与文件偏移（ADR-0047 D3）：addr 与 offset 都按节对齐上抬，
     * 一个在地址空间、一个在文件里，段内的映射关系因此保持一致。 */
    uint64_t *sec_addr = (uint64_t *)xmalloc((n_secs ? n_secs : 1) *
                                             sizeof *sec_addr);
    uint32_t *sec_off = (uint32_t *)xmalloc((n_secs ? n_secs : 1) *
                                            sizeof *sec_off);
    char (*sec_name)[MACHO_NAME_MAX] =
        (char(*)[MACHO_NAME_MAX])xmalloc((n_secs ? n_secs : 1) *
                                         MACHO_NAME_MAX);
    char (*seg_name)[MACHO_NAME_MAX] =
        (char(*)[MACHO_NAME_MAX])xmalloc((n_secs ? n_secs : 1) *
                                         MACHO_NAME_MAX);
    uint32_t *sec_flags = (uint32_t *)xmalloc((n_secs ? n_secs : 1) *
                                              sizeof *sec_flags);

    bool ok = true;
    uint32_t seg_cmdsize = seg_cmd + (uint32_t)(sec_len * n_secs);
    uint32_t sizeofcmds = seg_cmdsize + (has_symtab ? MACHO_SYMTAB_CMD_LEN : 0);

    uint64_t addr = 0;
    uint64_t foff = hdr_len + sizeofcmds;
    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (!macho_section_names(s, sec_name[i], seg_name[i],
                                 &sec_flags[i])) {
            ok = false;
            break;
        }
        uint64_t al = s->align >= 1 ? s->align : 1;
        addr = align_up(addr, al);
        sec_addr[i] = addr;
        addr += s->size;
        if (s->type == LANG_SEC_NOBITS) {
            sec_off[i] = 0;
        } else {
            foff = align_up(foff, al);
            sec_off[i] = (uint32_t)foff;
            foff += s->bytes.len;
        }
    }
    uint64_t vmsize = addr;
    uint64_t filesize = foff - (hdr_len + sizeofcmds);

    /* 重定位与符号表位置 */
    uint64_t rel_base = foff;
    uint32_t *sec_reloff = (uint32_t *)xmalloc((n_secs ? n_secs : 1) *
                                               sizeof *sec_reloff);
    uint64_t rel_cur = rel_base;
    for (size_t i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            sec_reloff[i] = 0;
        } else {
            sec_reloff[i] = (uint32_t)rel_cur;
            rel_cur += (uint64_t)obj->secs[i].n_relocs * MACHO_RELOC_LEN;
        }
    }
    uint64_t sym_off = rel_cur;
    uint64_t str_off = sym_off + (uint64_t)n_user * nlist_len;
    uint64_t str_size = 1; /* 首字节 \0 */
    for (size_t i = 1; i < obj->n_syms; i++) {
        if (!obj->syms[i].section_sym) {
            str_size += (uint64_t)strlen(obj->syms[i].name) + 1;
        }
    }

    if (!ok) {
        free(macho_idx);
        free(sec_addr);
        free(sec_off);
        free(sec_name);
        free(seg_name);
        free(sec_flags);
        free(sec_reloff);
        return false;
    }

    /* 1. 头 */
    put_u32(out, is64 ? MACHO_MAGIC_64 : MACHO_MAGIC_32);
    put_u32(out, (uint32_t)(is64 ? MACHO_CPU_TYPE_X86_64 : MACHO_CPU_TYPE_I386));
    put_u32(out, (uint32_t)(is64 ? MACHO_CPU_SUBTYPE_X86_64_ALL
                                 : MACHO_CPU_SUBTYPE_I386_ALL));
    put_u32(out, MACHO_FILETYPE_OBJECT);
    put_u32(out, has_symtab ? 2u : 1u); /* ncmds */
    put_u32(out, sizeofcmds);
    /* 头 flags：只有 `%pragma macho subsections_via_symbols` 会置位
     * （ADR-0094 D1），其余情况恒为 0。 */
    put_u32(out, obj->macho_subsections_via_symbols
                     ? (uint32_t)MACHO_MH_SUBSECTIONS_VIA_SYMBOLS
                     : 0u);
    if (is64) {
        put_u32(out, 0); /* reserved：32 位头没有这个字段 */
    }

    /* 2. LC_SEGMENT_64 / LC_SEGMENT + 节头 */
    put_u32(out, is64 ? (uint32_t)MACHO_LC_SEGMENT_64
                      : (uint32_t)MACHO_LC_SEGMENT);
    put_u32(out, seg_cmdsize);
    for (int k = 0; k < MACHO_NAME_MAX; k++) {
        put_u8(out, 0); /* segname 为空（MH_OBJECT 惯例） */
    }
    put_ptr(out, 0, is64); /* vmaddr */
    put_ptr(out, vmsize, is64);
    put_ptr(out, hdr_len + sizeofcmds, is64); /* fileoff */
    put_ptr(out, filesize, is64);
    put_u32(out, 7); /* maxprot: rwx */
    put_u32(out, 7); /* initprot */
    put_u32(out, (uint32_t)n_secs);
    put_u32(out, 0); /* flags */

    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (int k = 0; k < MACHO_NAME_MAX; k++) {
            put_u8(out, (unsigned char)sec_name[i][k]);
        }
        for (int k = 0; k < MACHO_NAME_MAX; k++) {
            put_u8(out, (unsigned char)seg_name[i][k]);
        }
        put_ptr(out, sec_addr[i], is64);
        put_ptr(out, s->size, is64);
        put_u32(out, sec_off[i]);
        put_u32(out, macho_align_log2(s->align >= 1 ? s->align : 1));
        put_u32(out, sec_reloff[i]);
        put_u32(out, (uint32_t)s->n_relocs);
        put_u32(out, sec_flags[i]);
        put_u32(out, 0); /* reserved1 */
        put_u32(out, 0); /* reserved2 */
        if (is64) {
            put_u32(out, 0); /* reserved3：32 位节头没有 */
        }
    }

    /* 3. LC_SYMTAB（无符号时省略，ADR-0047 D6） */
    if (has_symtab) {
        put_u32(out, MACHO_LC_SYMTAB);
        put_u32(out, MACHO_SYMTAB_CMD_LEN);
        put_u32(out, (uint32_t)sym_off);
        put_u32(out, (uint32_t)n_user);
        put_u32(out, (uint32_t)str_off);
        put_u32(out, (uint32_t)str_size);
    }

    /* 4. 节数据（zerofill 不写；节偏移已含对齐填充） */
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_NOBITS || s->bytes.len == 0) {
            continue;
        }
        while (out->len < sec_off[i]) {
            put_u8(out, 0);
        }
        sbuf_putn(out, s->bytes.data, s->bytes.len);
    }

    /* 5. 重定位：r_address 为节内偏移；目标为节符号时走「本地」形式
     * （extern = 0，高 8 位放节号），ADR-0047 D5。 */
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs == 0) {
            continue;
        }
        while (out->len < sec_reloff[i]) {
            put_u8(out, 0);
        }
        size_t *ord = (size_t *)xmalloc(s->n_relocs * sizeof *ord);
        macho_reloc_order(s, ord);
        for (size_t k = 0; k < s->n_relocs; k++) {
            const LangObjReloc *rel = &s->relocs[ord[k]];
            uint32_t             rtype = 0;
            bool                 pcrel = false;
            uint32_t             length = 0;
            /* 64 位用 X86_64_RELOC_* 区分类型；i386 只有 VANILLA(0)，
             * 语义全在 pcrel/length（ADR-0048 D6）。 */
            const bool mapped =
                is64 ? macho_reloc_type(rel->type, &rtype, &pcrel, &length)
                     : macho_reloc_type32(rel->type, &pcrel, &length);
            if (!mapped) {
                diag_error_c("OB001", NULL, 0,
                             "Mach-O (%s) has no relocation for internal "
                             "type %u",
                             fmt_name, rel->type);
                ok = false;
                break;
            }
            const LangObjSym *tgt = &obj->syms[rel->sym];
            uint32_t          field = 0;
            bool              ext = true;
            if (tgt->section_sym) {
                ext = false; /* 本地：高 8 位是节号（1 基） */
                field = (uint32_t)(tgt->section + 1) & 0xFFu;
            } else {
                field = (uint32_t)macho_idx[rel->sym] & 0xFFFFFFu;
            }
            put_u32(out, rel->offset);
            put_u32(out, field | (pcrel ? 1u << 24 : 0) |
                              (length & 3u) << 25 | (ext ? 1u << 27 : 0) |
                              (rtype & 0xFu) << 28);
        }
        free(ord);
        if (!ok) {
            break;
        }
    }

    /* 6. 符号表 + 字符串表 */
    if (ok && has_symtab) {
        while (out->len < sym_off) {
            put_u8(out, 0);
        }
        /* 字符串表先算偏移：名字按符号表顺序追加，以 \0 开头 */
        uint32_t *strx = (uint32_t *)xmalloc(obj->n_syms * sizeof *strx);
        uint32_t  cur = 1; /* 首个字节是 \0 */
        for (int pass = 0; pass < 3; pass++) {
            for (size_t i = 1; i < obj->n_syms; i++) {
                if (obj->syms[i].section_sym) {
                    continue;
                }
                bool undef = obj->syms[i].section < 0;
                bool want = (pass == 0) ? (!undef && !obj->syms[i].global)
                          : (pass == 1) ? (!undef && obj->syms[i].global)
                                        : undef;
                if (want) {
                    strx[i] = cur;
                    cur += (uint32_t)strlen(obj->syms[i].name) + 1;
                }
            }
        }
        for (int pass = 0; pass < 3; pass++) {
            for (size_t i = 1; i < obj->n_syms; i++) {
                const LangObjSym *s = &obj->syms[i];
                if (s->section_sym) {
                    continue;
                }
                bool undef = s->section < 0;
                bool want = (pass == 0) ? (!undef && !s->global)
                          : (pass == 1) ? (!undef && s->global)
                                        : undef;
                if (!want) {
                    continue;
                }
                put_u32(out, strx[i]);
                /* ADR-0093：`private_extern` 只在已定义符号上置 N_PEXT
                 * （NASM 实测未定义符号仍是 N_UNDF|N_EXT）。 */
                put_u8(out, (unsigned char)(undef
                             ? (MACHO_N_UNDF | MACHO_N_EXT)
                             : (MACHO_N_SECT |
                                (s->global ? MACHO_N_EXT : 0) |
                                (s->private_extern ? MACHO_N_PEXT : 0))));
                put_u8(out, (unsigned)(undef ? 0 : s->section + 1));
                put_u16(out, 0); /* n_desc */
                /* n_value 是对象内的地址（节地址 + 节内偏移） */
                put_ptr(out, undef ? 0 : sec_addr[s->section] + s->offset,
                        is64);
            }
        }
        /* 字符串表 */
        while (out->len < str_off) {
            put_u8(out, 0);
        }
        sbuf_putc(out, '\0');
        for (int pass = 0; pass < 3; pass++) {
            for (size_t i = 1; i < obj->n_syms; i++) {
                if (obj->syms[i].section_sym) {
                    continue;
                }
                bool undef = obj->syms[i].section < 0;
                bool want = (pass == 0) ? (!undef && !obj->syms[i].global)
                          : (pass == 1) ? (!undef && obj->syms[i].global)
                                        : undef;
                if (want) {
                    sbuf_puts(out, obj->syms[i].name);
                    sbuf_putc(out, '\0');
                }
            }
        }
        free(strx);
    }

    free(macho_idx);
    free(sec_addr);
    free(sec_off);
    free(sec_name);
    free(seg_name);
    free(sec_flags);
    free(sec_reloff);
    return ok;
}

bool lang_obj_write_macho64(const LangObj *obj, SBuf *out) {
    return macho_write(obj, out, true);
}

bool lang_obj_write_macho32(const LangObj *obj, SBuf *out) {
    return macho_write(obj, out, false);
}
