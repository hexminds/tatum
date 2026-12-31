/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_obj_internal.h"

/* lang_obj_elf.c: ELF64/ELF32 writer：节布局、符号/重定位表。
 * 小端写出原语在共享模块 objfmt（TC-421）。 */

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
    uint32_t *name_off = (uint32_t *)obj_xmalloc(n_sh * sizeof *name_off);
    uint32_t name_cur = 1;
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
    uint64_t *data_off = (uint64_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *data_off);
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
    uint64_t *rela_off = (uint64_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *rela_off);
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
    objfmt_put_u8(out, 0x7F);
    sbuf_puts(out, "ELF");
    objfmt_put_u8(out, ELF64_ELFCLASS64);
    objfmt_put_u8(out, ELF64_ELFDATA2LSB);
    objfmt_put_u8(out, ELF64_EV_CURRENT);
    objfmt_put_u8(out, 0); /* EI_OSABI */
    for (int k = 0; k < 8; k++) {
        objfmt_put_u8(out, 0); /* EI_ABIVERSION + padding */
    }
    objfmt_put_u16(out, ELF64_ET_REL);
    objfmt_put_u16(out, ELF64_EM_X86_64);
    objfmt_put_u32(out, 1); /* e_version */
    objfmt_put_u64(out, 0); /* e_entry */
    objfmt_put_u64(out, 0); /* e_phoff */
    objfmt_put_u64(out, shoff);
    objfmt_put_u32(out, 0);  /* e_flags */
    objfmt_put_u16(out, 64); /* e_ehsize */
    objfmt_put_u16(out, 0);  /* e_phentsize */
    objfmt_put_u16(out, 0);  /* e_phnum */
    objfmt_put_u16(out, 64); /* e_shentsize */
    objfmt_put_u16(out, (unsigned)n_sh);
    objfmt_put_u16(out, (unsigned)shstrtab_idx);

    /* 4. 节数据（nobits 与空节不写文件内容） */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_PROGBITS && s->size > 0) {
            while (out->len < data_off[i]) {
                objfmt_put_u8(out, 0);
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
            objfmt_put_u8(out, 0);
        }
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            objfmt_put_u64(out, rel->offset);
            objfmt_put_u64(out, ((uint64_t)rel->sym << 32) | rel->type);
            objfmt_put_u64(out, (uint64_t)rel->addend);
        }
    }
    /* .symtab */
    while (out->len < symtab_off) {
        objfmt_put_u8(out, 0);
    }
    {
        uint32_t no = 0;
        for (i = 0; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            objfmt_put_u32(out, no);
            objfmt_put_u8(out, (unsigned char)elf_sym_info(s));
            objfmt_put_u8(out, (unsigned char)elf_sym_other(s)); /* st_other */
            objfmt_put_u16(out, s->section < 0 ? 0 : (unsigned)(s->section + 1));
            objfmt_put_u64(out, s->offset);
            objfmt_put_u64(out, 0); /* st_size */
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
        objfmt_put_u8(out, 0);
    }
    /* [0] NULL 节头 */
    for (int k = 0; k < 64; k++) {
        objfmt_put_u8(out, 0);
    }
    /* [1..n] 用户节 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        objfmt_put_u32(out, name_off[1 + i]);
        objfmt_put_u32(
            out, (uint32_t)(s->type == LANG_SEC_NOBITS ? ELF64_SHT_NOBITS : ELF64_SHT_PROGBITS));
        objfmt_put_u64(out, s->flags);
        objfmt_put_u64(out, 0); /* sh_addr */
        objfmt_put_u64(out, data_off[i]);
        objfmt_put_u64(out, s->size);
        objfmt_put_u32(out, 0); /* sh_link */
        objfmt_put_u32(out, 0); /* sh_info */
        objfmt_put_u64(out, s->align >= 1 ? s->align : 1);
        objfmt_put_u64(out, 0); /* sh_entsize */
    }
    /* [n+1..] .rela.* */
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            objfmt_put_u32(out, name_off[1 + n_secs + r]);
            objfmt_put_u32(out, ELF64_SHT_RELA);
            objfmt_put_u64(out, 0); /* sh_flags */
            objfmt_put_u64(out, 0); /* sh_addr */
            objfmt_put_u64(out, rela_off[i]);
            objfmt_put_u64(out, (uint64_t)obj->secs[i].n_relocs * 24);
            objfmt_put_u32(out, (uint32_t)symtab_idx);
            objfmt_put_u32(out, (uint32_t)(1 + i)); /* 目标节下标 */
            objfmt_put_u64(out, 8);
            objfmt_put_u64(out, 24);
            r++;
        }
    }
    /* .symtab */
    {
        objfmt_put_u32(out, name_off[symtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_SYMTAB);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, symtab_off);
        objfmt_put_u64(out, (uint64_t)obj->n_syms * 24);
        objfmt_put_u32(out, (uint32_t)strtab_idx);
        /* sh_info = 首个 GLOBAL 符号下标；无 GLOBAL 时 = n_syms */
        uint32_t first_global = (uint32_t)obj->n_syms;
        for (i = 0; i < obj->n_syms; i++) {
            if (obj->syms[i].global) {
                first_global = (uint32_t)i;
                break;
            }
        }
        objfmt_put_u32(out, first_global);
        objfmt_put_u64(out, 8);
        objfmt_put_u64(out, 24);
    }
    /* .strtab shdr */
    {
        objfmt_put_u32(out, name_off[strtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_STRTAB);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, strtab_off);
        objfmt_put_u64(out, strtab_len);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u64(out, 1);
        objfmt_put_u64(out, 0);
    }
    /* .shstrtab shdr */
    {
        objfmt_put_u32(out, name_off[shstrtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_STRTAB);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, 0);
        objfmt_put_u64(out, shstrtab_off);
        objfmt_put_u64(out, shstrtab_len);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u64(out, 1);
        objfmt_put_u64(out, 0);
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
static bool elf32_patch_addend(unsigned char *buf, size_t len, uint32_t off, uint32_t width,
                               int64_t addend) {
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
    size_t n_rel = 0;
    size_t i;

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
    uint32_t *name_off = (uint32_t *)obj_xmalloc(n_sh * sizeof *name_off);
    uint32_t name_cur = 1;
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
    unsigned char **body = (unsigned char **)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *body);
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        body[i] = NULL;
        if (s->type != LANG_SEC_PROGBITS || s->bytes.len == 0) {
            continue;
        }
        body[i] = (unsigned char *)obj_xmalloc(s->bytes.len);
        memcpy(body[i], s->bytes.data, s->bytes.len);
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint32_t et = elf32_reloc_type(rel->type);
            if (et == 0) {
                diag_error_c("OB001", NULL, 0, "ELF32 has no relocation for internal type %u",
                             rel->type);
                goto fail;
            }
            if (!elf32_patch_addend(body[i], s->bytes.len, rel->offset, elf32_addend_width(et),
                                    rel->addend)) {
                diag_error_c("OB002", NULL, 0,
                             "relocation offset %u is past the end of section "
                             "'%s'",
                             rel->offset, s->name);
                goto fail;
            }
        }
    }

    /* 3. 布局（ELF32 头 52 字节） */
    uint32_t *data_off = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *data_off);
    uint32_t off = (uint32_t)sizeof(Elf32Ehdr);
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        uint64_t a = s->align >= 1 ? s->align : 1;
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
    uint32_t *rel_off = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *rel_off);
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
    objfmt_put_u8(out, 0x7F);
    sbuf_puts(out, "ELF");
    objfmt_put_u8(out, ELF32_ELFCLASS32);
    objfmt_put_u8(out, ELF64_ELFDATA2LSB);
    objfmt_put_u8(out, ELF64_EV_CURRENT);
    objfmt_put_u8(out, 0); /* EI_OSABI */
    for (int k = 0; k < 8; k++) {
        objfmt_put_u8(out, 0); /* EI_ABIVERSION + padding */
    }
    objfmt_put_u16(out, ELF64_ET_REL);
    objfmt_put_u16(out, ELF32_EM_386);
    objfmt_put_u32(out, 1); /* e_version */
    objfmt_put_u32(out, 0); /* e_entry */
    objfmt_put_u32(out, 0); /* e_phoff */
    objfmt_put_u32(out, shoff);
    objfmt_put_u32(out, 0); /* e_flags */
    objfmt_put_u16(out, (uint16_t)sizeof(Elf32Ehdr));
    objfmt_put_u16(out, 0); /* e_phentsize */
    objfmt_put_u16(out, 0); /* e_phnum */
    objfmt_put_u16(out, (uint16_t)sizeof(Elf32Shdr));
    objfmt_put_u16(out, (unsigned)n_sh);
    objfmt_put_u16(out, (unsigned)shstrtab_idx);

    /* 5. 节数据（已回填加数） */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type != LANG_SEC_PROGBITS || s->size == 0) {
            continue;
        }
        while (out->len < data_off[i]) {
            objfmt_put_u8(out, 0);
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
            objfmt_put_u8(out, 0);
        }
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint32_t et = elf32_reloc_type(rel->type);
            objfmt_put_u32(out, rel->offset);
            objfmt_put_u32(out, ((uint32_t)rel->sym << 8) | et);
        }
    }
    /* 7. .symtab */
    while (out->len < symtab_off) {
        objfmt_put_u8(out, 0);
    }
    {
        uint32_t no = 0;
        for (i = 0; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            objfmt_put_u32(out, no);
            objfmt_put_u32(out, (uint32_t)s->offset);
            objfmt_put_u32(out, 0); /* st_size */
            objfmt_put_u8(out, (unsigned char)elf_sym_info(s));
            objfmt_put_u8(out, (unsigned char)elf_sym_other(s)); /* st_other */
            objfmt_put_u16(out, s->section < 0 ? 0 : (unsigned)(s->section + 1));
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
        objfmt_put_u8(out, 0);
    }
    for (int k = 0; k < (int)sizeof(Elf32Shdr); k++) {
        objfmt_put_u8(out, 0); /* NULL 节头 */
    }
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        objfmt_put_u32(out, name_off[1 + i]);
        objfmt_put_u32(
            out, (uint32_t)(s->type == LANG_SEC_NOBITS ? ELF64_SHT_NOBITS : ELF64_SHT_PROGBITS));
        objfmt_put_u32(out, s->flags);
        objfmt_put_u32(out, 0); /* sh_addr */
        objfmt_put_u32(out, data_off[i]);
        objfmt_put_u32(out, (uint32_t)s->size);
        objfmt_put_u32(out, 0); /* sh_link */
        objfmt_put_u32(out, 0); /* sh_info */
        objfmt_put_u32(out, (uint32_t)(s->align >= 1 ? s->align : 1));
        objfmt_put_u32(out, 0); /* sh_entsize */
    }
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            objfmt_put_u32(out, name_off[1 + n_secs + r]);
            objfmt_put_u32(out, ELF32_SHT_REL);
            objfmt_put_u32(out, 0); /* sh_flags */
            objfmt_put_u32(out, 0); /* sh_addr */
            objfmt_put_u32(out, rel_off[i]);
            objfmt_put_u32(out, (uint32_t)obj->secs[i].n_relocs * (uint32_t)sizeof(Elf32Rel));
            objfmt_put_u32(out, (uint32_t)symtab_idx);
            objfmt_put_u32(out, (uint32_t)(1 + i)); /* 目标节下标 */
            objfmt_put_u32(out, 4);
            objfmt_put_u32(out, (uint32_t)sizeof(Elf32Rel));
            r++;
        }
    }
    {
        objfmt_put_u32(out, name_off[symtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_SYMTAB);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, symtab_off);
        objfmt_put_u32(out, (uint32_t)(obj->n_syms * sizeof(Elf32Sym)));
        objfmt_put_u32(out, (uint32_t)strtab_idx);
        uint32_t first_global = (uint32_t)obj->n_syms;
        for (i = 0; i < obj->n_syms; i++) {
            if (obj->syms[i].global) {
                first_global = (uint32_t)i;
                break;
            }
        }
        objfmt_put_u32(out, first_global);
        objfmt_put_u32(out, 4);
        objfmt_put_u32(out, (uint32_t)sizeof(Elf32Sym));
    }
    {
        objfmt_put_u32(out, name_off[strtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_STRTAB);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, strtab_off);
        objfmt_put_u32(out, strtab_len);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 1);
        objfmt_put_u32(out, 0);
    }
    {
        objfmt_put_u32(out, name_off[shstrtab_idx]);
        objfmt_put_u32(out, ELF64_SHT_STRTAB);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, shstr_off);
        objfmt_put_u32(out, (uint32_t)shstrtab_len);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 1);
        objfmt_put_u32(out, 0);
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
