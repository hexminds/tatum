/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_obj_internal.h"

/* lang_obj_macho.c: Mach-O (macho64/macho32) writer：加载命令、重定位与符号表。 */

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
                         "Mach-O",
                         name + 1, MACHO_NAME_MAX - 1);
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

    uint32_t bits = (s->type == LANG_SEC_NOBITS) ? MACHO_S_ZEROFILL : MACHO_S_REGULAR;
    if (exec && s->type != LANG_SEC_NOBITS) {
        bits |= MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS;
    }
    if (s->n_relocs > 0) {
        bits |= MACHO_S_ATTR_LOC_RELOC | MACHO_S_ATTR_EXT_RELOC;
    }
    *type_bits = bits;
    return true;
}

/* 内部类型 -> (Mach-O 类型, pcrel, length)，ADR-0047 D5。 */
static bool macho_reloc_type(uint32_t type, uint32_t *out_type, bool *pcrel, uint32_t *length) {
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
        objfmt_put_u64(b, v);
    } else {
        objfmt_put_u32(b, (uint32_t)v);
    }
}

/* macho64 与 macho32 共用一份实现：布局顺序、符号排序、节名映射与
 * 重定位顺序完全一致，差别只有头/命令/节头/nlist 的字段宽度与重定位
 * 类型。 */
static bool macho_write(const LangObj *obj, SBuf *out, bool is64) {
    size_t n_secs = obj->n_secs;
    const uint32_t hdr_len = is64 ? (uint32_t)MACHO_HEADER_LEN : (uint32_t)MACHO_HEADER_LEN_32;
    const uint32_t seg_cmd =
        is64 ? (uint32_t)MACHO_SEGMENT_CMD_LEN : (uint32_t)MACHO_SEGMENT_CMD_LEN_32;
    const uint32_t sec_len = is64 ? (uint32_t)MACHO_SECTION_LEN : (uint32_t)MACHO_SECTION_LEN_32;
    const uint32_t nlist_len = is64 ? (uint32_t)MACHO_NLIST_LEN : (uint32_t)MACHO_NLIST_LEN_32;
    const char *fmt_name = is64 ? "macho64" : "macho32";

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
    int *macho_idx = (int *)obj_xmalloc(obj->n_syms * sizeof *macho_idx);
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
            bool want = (pass == 0)   ? (!undef && !s->global)
                        : (pass == 1) ? (!undef && s->global)
                                      : undef;
            if (want) {
                macho_idx[i] = (int)next_sym++;
            }
        }
    }

    /* 节地址与文件偏移（ADR-0047 D3）：addr 与 offset 都按节对齐上抬，
     * 一个在地址空间、一个在文件里，段内的映射关系因此保持一致。 */
    uint64_t *sec_addr = (uint64_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_addr);
    uint32_t *sec_off = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_off);
    char (*sec_name)[MACHO_NAME_MAX] =
        (char (*)[MACHO_NAME_MAX])obj_xmalloc((n_secs ? n_secs : 1) * MACHO_NAME_MAX);
    char (*seg_name)[MACHO_NAME_MAX] =
        (char (*)[MACHO_NAME_MAX])obj_xmalloc((n_secs ? n_secs : 1) * MACHO_NAME_MAX);
    uint32_t *sec_flags = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_flags);

    bool ok = true;
    uint32_t seg_cmdsize = seg_cmd + (uint32_t)(sec_len * n_secs);
    uint32_t sizeofcmds = seg_cmdsize + (has_symtab ? MACHO_SYMTAB_CMD_LEN : 0);

    uint64_t addr = 0;
    /* ADR-0271 D1: align the segment's fileoff up to the largest section
     * alignment so the leading padding is part of neither filesize nor the
     * virtual/file mapping offset. */
    uint64_t max_align = 1;
    for (size_t i = 0; i < n_secs; i++) {
        uint64_t al = obj->secs[i].align >= 1 ? obj->secs[i].align : 1;
        if (al > max_align) {
            max_align = al;
        }
    }
    uint64_t seg_fileoff = align_up(hdr_len + sizeofcmds, max_align);
    uint64_t foff = seg_fileoff;
    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (!macho_section_names(s, sec_name[i], seg_name[i], &sec_flags[i])) {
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
    uint64_t filesize = foff - seg_fileoff;

    /* 重定位与符号表位置 */
    uint64_t rel_base = foff;
    uint32_t *sec_reloff = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_reloff);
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

    /* BUG-075: Mach-O relocations carry no addend field; the linker reads
     * the section field and subtracts 4 for PC-relative relocations
     * (src/link/link_macho.c). resolve_rip_fixes() stores
     * addend = field - 4 - tail, so the section field must carry
     * field - tail = rel->addend + 4. tail == 0 leaves existing bytes
     * unchanged. Work on a per-section copy to keep obj->secs immutable. */
    unsigned char **body = (unsigned char **)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *body);
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        body[i] = NULL;
        if (s->type != LANG_SEC_NOBITS && s->bytes.len > 0) {
            body[i] = (unsigned char *)obj_xmalloc(s->bytes.len);
            memcpy(body[i], s->bytes.data, s->bytes.len);
        }
    }
    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (size_t r = 0; ok && r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint32_t rtype = 0;
            bool pcrel = false;
            uint32_t length = 0;
            if (!(is64 ? macho_reloc_type(rel->type, &rtype, &pcrel, &length)
                       : macho_reloc_type32(rel->type, &pcrel, &length))) {
                continue; /* unmapped type is reported in step 5 */
            }
            if (!pcrel || length != MACHO_RELOC_LEN_4 ||
                (rel->type != LANG_R_X86_64_PC32 && rel->type != LANG_R_X86_64_PLT32)) {
                continue;
            }
            int64_t want = rel->addend + 4;
            if (!body[i] || (size_t)rel->offset + 4 > s->bytes.len || want < INT32_MIN ||
                want > INT32_MAX) {
                diag_error_c("OB002", NULL, 0,
                             "PC32 addend out of range for relocation offset %u in section '%s'",
                             rel->offset, s->name);
                ok = false;
                break;
            }
            int32_t cur = (int32_t)((uint32_t)body[i][rel->offset] |
                                    ((uint32_t)body[i][rel->offset + 1] << 8) |
                                    ((uint32_t)body[i][rel->offset + 2] << 16) |
                                    ((uint32_t)body[i][rel->offset + 3] << 24));
            if (cur != (int32_t)want) {
                body[i][rel->offset + 0] = (unsigned char)(want & 0xFF);
                body[i][rel->offset + 1] = (unsigned char)((want >> 8) & 0xFF);
                body[i][rel->offset + 2] = (unsigned char)((want >> 16) & 0xFF);
                body[i][rel->offset + 3] = (unsigned char)((want >> 24) & 0xFF);
            }
        }
    }
    if (!ok) {
        for (size_t i = 0; i < n_secs; i++) {
            free(body[i]);
        }
        free(body);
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
    objfmt_put_u32(out, is64 ? MACHO_MAGIC_64 : MACHO_MAGIC_32);
    objfmt_put_u32(out, (uint32_t)(is64 ? MACHO_CPU_TYPE_X86_64 : MACHO_CPU_TYPE_I386));
    objfmt_put_u32(out,
                   (uint32_t)(is64 ? MACHO_CPU_SUBTYPE_X86_64_ALL : MACHO_CPU_SUBTYPE_I386_ALL));
    objfmt_put_u32(out, MACHO_FILETYPE_OBJECT);
    objfmt_put_u32(out, has_symtab ? 2u : 1u); /* ncmds */
    objfmt_put_u32(out, sizeofcmds);
    /* 头 flags：只有 `%pragma macho subsections_via_symbols` 会置位
     * （ADR-0094 D1），其余情况恒为 0。 */
    objfmt_put_u32(
        out, obj->macho_subsections_via_symbols ? (uint32_t)MACHO_MH_SUBSECTIONS_VIA_SYMBOLS : 0u);
    if (is64) {
        objfmt_put_u32(out, 0); /* reserved：32 位头没有这个字段 */
    }

    /* 2. LC_SEGMENT_64 / LC_SEGMENT + 节头 */
    objfmt_put_u32(out, is64 ? (uint32_t)MACHO_LC_SEGMENT_64 : (uint32_t)MACHO_LC_SEGMENT);
    objfmt_put_u32(out, seg_cmdsize);
    for (int k = 0; k < MACHO_NAME_MAX; k++) {
        objfmt_put_u8(out, 0); /* segname 为空（MH_OBJECT 惯例） */
    }
    put_ptr(out, 0, is64); /* vmaddr */
    put_ptr(out, vmsize, is64);
    put_ptr(out, seg_fileoff, is64); /* fileoff（ADR-0271 D1） */
    put_ptr(out, filesize, is64);
    objfmt_put_u32(out, 7); /* maxprot: rwx */
    objfmt_put_u32(out, 7); /* initprot */
    objfmt_put_u32(out, (uint32_t)n_secs);
    objfmt_put_u32(out, 0); /* flags */

    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (int k = 0; k < MACHO_NAME_MAX; k++) {
            objfmt_put_u8(out, (unsigned char)sec_name[i][k]);
        }
        for (int k = 0; k < MACHO_NAME_MAX; k++) {
            objfmt_put_u8(out, (unsigned char)seg_name[i][k]);
        }
        put_ptr(out, sec_addr[i], is64);
        put_ptr(out, s->size, is64);
        objfmt_put_u32(out, sec_off[i]);
        objfmt_put_u32(out, macho_align_log2(s->align >= 1 ? s->align : 1));
        objfmt_put_u32(out, sec_reloff[i]);
        objfmt_put_u32(out, (uint32_t)s->n_relocs);
        objfmt_put_u32(out, sec_flags[i]);
        objfmt_put_u32(out, 0); /* reserved1 */
        objfmt_put_u32(out, 0); /* reserved2 */
        if (is64) {
            objfmt_put_u32(out, 0); /* reserved3：32 位节头没有 */
        }
    }

    /* 3. LC_SYMTAB（无符号时省略，ADR-0047 D6） */
    if (has_symtab) {
        objfmt_put_u32(out, MACHO_LC_SYMTAB);
        objfmt_put_u32(out, MACHO_SYMTAB_CMD_LEN);
        objfmt_put_u32(out, (uint32_t)sym_off);
        objfmt_put_u32(out, (uint32_t)n_user);
        objfmt_put_u32(out, (uint32_t)str_off);
        objfmt_put_u32(out, (uint32_t)str_size);
    }

    /* 4. 节数据（zerofill 不写；节偏移已含对齐填充） */
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_NOBITS || s->bytes.len == 0) {
            continue;
        }
        while (out->len < sec_off[i]) {
            objfmt_put_u8(out, 0);
        }
        sbuf_putn(out, body[i] ? (const char *)body[i] : s->bytes.data, s->bytes.len);
    }

    /* 5. 重定位：r_address 为节内偏移；目标为节符号时走「本地」形式
     * （extern = 0，高 8 位放节号），ADR-0047 D5。 */
    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs == 0) {
            continue;
        }
        while (out->len < sec_reloff[i]) {
            objfmt_put_u8(out, 0);
        }
        size_t *ord = (size_t *)obj_xmalloc(s->n_relocs * sizeof *ord);
        macho_reloc_order(s, ord);
        for (size_t k = 0; k < s->n_relocs; k++) {
            const LangObjReloc *rel = &s->relocs[ord[k]];
            uint32_t rtype = 0;
            bool pcrel = false;
            uint32_t length = 0;
            /* 64 位用 X86_64_RELOC_* 区分类型；i386 只有 VANILLA(0)，
             * 语义全在 pcrel/length（ADR-0048 D6）。 */
            const bool mapped = is64 ? macho_reloc_type(rel->type, &rtype, &pcrel, &length)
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
            uint32_t field = 0;
            bool ext = true;
            if (tgt->section_sym) {
                ext = false; /* 本地：高 8 位是节号（1 基） */
                field = (uint32_t)(tgt->section + 1) & 0xFFu;
            } else {
                field = (uint32_t)macho_idx[rel->sym] & 0xFFFFFFu;
            }
            objfmt_put_u32(out, rel->offset);
            objfmt_put_u32(out, field | (pcrel ? 1u << 24 : 0) | (length & 3u) << 25 |
                                    (ext ? 1u << 27 : 0) | (rtype & 0xFu) << 28);
        }
        free(ord);
        if (!ok) {
            break;
        }
    }

    /* 6. 符号表 + 字符串表 */
    if (ok && has_symtab) {
        while (out->len < sym_off) {
            objfmt_put_u8(out, 0);
        }
        /* 字符串表先算偏移：名字按符号表顺序追加，以 \0 开头 */
        uint32_t *strx = (uint32_t *)obj_xmalloc(obj->n_syms * sizeof *strx);
        uint32_t cur = 1; /* 首个字节是 \0 */
        for (int pass = 0; pass < 3; pass++) {
            for (size_t i = 1; i < obj->n_syms; i++) {
                if (obj->syms[i].section_sym) {
                    continue;
                }
                bool undef = obj->syms[i].section < 0;
                bool want = (pass == 0)   ? (!undef && !obj->syms[i].global)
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
                bool want = (pass == 0)   ? (!undef && !s->global)
                            : (pass == 1) ? (!undef && s->global)
                                          : undef;
                if (!want) {
                    continue;
                }
                objfmt_put_u32(out, strx[i]);
                /* ADR-0093：`private_extern` 只在已定义符号上置 N_PEXT
                 * （NASM 实测未定义符号仍是 N_UNDF|N_EXT）。 */
                objfmt_put_u8(
                    out, (unsigned char)(undef ? (MACHO_N_UNDF | MACHO_N_EXT)
                                               : (MACHO_N_SECT | (s->global ? MACHO_N_EXT : 0) |
                                                  (s->private_extern ? MACHO_N_PEXT : 0))));
                objfmt_put_u8(out, (unsigned)(undef ? 0 : s->section + 1));
                objfmt_put_u16(out, 0); /* n_desc */
                /* n_value 是对象内的地址（节地址 + 节内偏移） */
                put_ptr(out, undef ? 0 : sec_addr[s->section] + s->offset, is64);
            }
        }
        /* 字符串表 */
        while (out->len < str_off) {
            objfmt_put_u8(out, 0);
        }
        sbuf_putc(out, '\0');
        for (int pass = 0; pass < 3; pass++) {
            for (size_t i = 1; i < obj->n_syms; i++) {
                if (obj->syms[i].section_sym) {
                    continue;
                }
                bool undef = obj->syms[i].section < 0;
                bool want = (pass == 0)   ? (!undef && !obj->syms[i].global)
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

    for (size_t i = 0; i < n_secs; i++) {
        free(body[i]);
    }
    free(body);
    free(macho_idx);
    free(sec_addr);
    free(sec_off);
    free(sec_name);
    free(seg_name);
    free(sec_flags);
    free(sec_reloff);
    return ok;
}

bool lang_obj_write_macho64(const LangObj *obj, SBuf *out) { return macho_write(obj, out, true); }

bool lang_obj_write_macho32(const LangObj *obj, SBuf *out) { return macho_write(obj, out, false); }
