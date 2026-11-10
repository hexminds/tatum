#include "lang_obj.h"

#include "diag.h"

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

void lang_obj_add_sym(LangObj *obj, const char *name, int section,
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
    obj->n_syms++;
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

void lang_obj_write_bin(const LangObj *obj, SBuf *out) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->bytes.len > 0) {
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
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

static uint64_t align_up(uint64_t v, uint64_t a) {
    return (v + a - 1) / a * a;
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
            put_u8(out, (unsigned)((s->global ? ELF64_STB_GLOBAL
                                              : ELF64_STB_LOCAL)
                                        << 4) |
                            (s->section_sym ? ELF64_STT_SECTION
                                            : ELF64_STT_NOTYPE));
            put_u8(out, 0); /* st_other */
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
