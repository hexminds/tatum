/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_obj_internal.h"

/* lang_obj_coff.c: COFF (win64/win32) writer：节头、重定位、符号与字符串表。 */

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
    /* ADR-0278 D2：COMDAT 节在基础属性上 OR 上 LNK_COMDAT（0x1000）。 */
    uint32_t comdat = s->comdat_sel ? COFF_SCN_LNK_COMDAT : 0;
    /* CodeView 调试节（ADR-0101 / TC-139）：NASM 实测 flags=0x42100040
     * = MEM_DISCARDABLE(0x02000000) | ALIGN_1BYTES | INIT_DATA | MEM_READ。 */
    if (strcmp(s->name, ".debug$S") == 0 || strcmp(s->name, ".debug$T") == 0) {
        return COFF_SCN_MEM_DISCARDABLE | COFF_SCN_ALIGN_1BYTES | COFF_SCN_CNT_INIT_DATA |
               COFF_SCN_MEM_READ;
    }
    uint32_t f = coff_align_bits(s->align >= 1 ? s->align : 1) | comdat;
    if (s->type == LANG_SEC_NOBITS) {
        return f | COFF_SCN_CNT_UNINIT_DATA | COFF_SCN_MEM_READ | COFF_SCN_MEM_WRITE;
    }
    if ((s->flags & ELF64_SHF_EXECINSTR) != 0) {
        return f | COFF_SCN_CNT_CODE | COFF_SCN_MEM_EXECUTE | COFF_SCN_MEM_READ;
    }
    if ((s->flags & ELF64_SHF_WRITE) != 0) {
        return f | COFF_SCN_CNT_INIT_DATA | COFF_SCN_MEM_READ | COFF_SCN_MEM_WRITE;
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
    case LANG_R_COFF_ADDR32NB:
        *out = COFF_REL_AMD64_ADDR32NB;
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
    case LANG_R_COFF_ADDR32NB:
        *out = 0x0007; /* IMAGE_REL_I386_DIR32NB */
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

static bool coff_patch_addend(unsigned char *buf, size_t len, uint32_t off, uint32_t width,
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
    const char *fmt_name = is64 ? "win64" : "win32";
    const size_t n_secs = obj->n_secs;
    const size_t n_ir_syms = obj->n_syms;
    const char *dbg_file = obj->coff_debug_file;
    const bool has_file = dbg_file && dbg_file[0];
    const size_t file_syms = has_file ? 2 : 0; /* .file + aux */

    /* ADR-0102 D2：COFF 符号表没有空首项；`-g` 时首条是 .file + aux。 */
    size_t n_user_syms = 0;
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (!obj->syms[i].section_sym) {
            n_user_syms++;
        }
    }
    const size_t n_syms = file_syms + 2 * n_secs + n_user_syms;

    uint32_t *ir2coff = (uint32_t *)obj_xmalloc((n_ir_syms ? n_ir_syms : 1) * sizeof *ir2coff);
    for (size_t i = 0; i < n_ir_syms; i++) {
        ir2coff[i] = 0;
    }
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (obj->syms[i].section_sym && obj->syms[i].section >= 0) {
            ir2coff[i] = (uint32_t)(file_syms + 2 * (size_t)obj->syms[i].section);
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
    objfmt_put_u32(&strtab, 0);

    uint32_t *sec_name_off = (uint32_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_name_off);
    for (size_t i = 0; i < n_secs; i++) {
        const char *nm = obj->secs[i].name;
        sec_name_off[i] = strlen(nm) > COFF_SYM_NAME_MAX ? coff_strtab_add(&strtab, nm) : 0;
    }
    uint32_t *sym_name_off =
        (uint32_t *)obj_xmalloc((n_ir_syms ? n_ir_syms : 1) * sizeof *sym_name_off);
    for (size_t i = 0; i < n_ir_syms; i++) {
        sym_name_off[i] = 0;
    }
    for (size_t i = 1; i < n_ir_syms; i++) {
        if (obj->syms[i].section_sym) {
            continue;
        }
        const char *nm = obj->syms[i].name;
        sym_name_off[i] = strlen(nm) > COFF_SYM_NAME_MAX ? coff_strtab_add(&strtab, nm) : 0;
    }
    {
        uint32_t total = (uint32_t)strtab.len;
        for (int k = 0; k < 4; k++) {
            strtab.data[k] = (char)((total >> (8 * k)) & 0xFF);
        }
    }

    /* ADR-0102 D3：COFF REL 没有 addend 字段，先按类型把加数写回节字节。 */
    unsigned char **body = (unsigned char **)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *body);
    for (size_t i = 0; i < n_secs; i++) {
        body[i] = NULL;
        const LangObjSection *s = &obj->secs[i];
        if (s->type != LANG_SEC_NOBITS && s->bytes.len > 0) {
            body[i] = (unsigned char *)obj_xmalloc(s->bytes.len);
            memcpy(body[i], s->bytes.data, s->bytes.len);
        }
    }
    bool ok = true;
    for (size_t i = 0; ok && i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        for (size_t r = 0; ok && r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            uint16_t ctype = 0;
            const bool mapped =
                is64 ? coff_reloc_type(rel->type, &ctype) : coff_reloc_type32(rel->type, &ctype);
            if (!mapped) {
                diag_error_c("OB001", NULL, 0,
                             "COFF (%s) has no relocation for internal "
                             "type %u",
                             fmt_name, rel->type);
                ok = false;
                break;
            }
            if (is64 && rel->type == LANG_R_X86_64_PC32 && body[i] &&
                (size_t)rel->offset + 4 <= s->bytes.len) {
                const unsigned char *p = body[i] + rel->offset;
                int32_t disp = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                                         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
                int64_t tail = ((int64_t)disp - 4) - rel->addend;
                if (tail >= 1 && tail <= 5) {
                    ctype = (uint16_t)(COFF_REL_AMD64_REL32 + tail);
                }
            }
            /* ADR-0102 D3：只有 CodeView 的 SECTION/SECREL 字段需要写回
             * 加数；普通 REL32/ADDR32 的加数由 COFF 重定位语义隐含，写了
             * 会改变既有普通对象字节（win64_coff_struct 对拍）。 */
            if (rel->type != LANG_R_COFF_SECTION && rel->type != LANG_R_COFF_SECREL &&
                rel->type != LANG_R_COFF_ADDR32NB) {
                continue;
            }
            uint32_t width = coff_addend_width(ctype, is64);
            if (!body[i] ||
                !coff_patch_addend(body[i], s->bytes.len, rel->offset, width, rel->addend)) {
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
    const uint64_t hdr_end = COFF_FILE_HEADER_LEN + (uint64_t)COFF_SECTION_HDR_LEN * n_secs;

    uint64_t *raw_ptr = (uint64_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *raw_ptr);
    uint64_t *rel_ptr = (uint64_t *)obj_xmalloc((n_secs ? n_secs : 1) * sizeof *rel_ptr);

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

    objfmt_put_u16(out, is64 ? COFF_MACHINE_AMD64 : COFF_MACHINE_I386);
    objfmt_put_u16(out, (unsigned)n_secs);
    objfmt_put_u32(out, 0);
    objfmt_put_u32(out, (uint32_t)symptr);
    objfmt_put_u32(out, (uint32_t)n_syms);
    objfmt_put_u16(out, 0);
    objfmt_put_u16(out, 0);

    for (size_t i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (sec_name_off[i] != 0) {
            objfmt_put_u32(out, 0);               /* Zeros = 0 */
            objfmt_put_u32(out, sec_name_off[i]); /* Offset, LE */
        } else {
            size_t n = strlen(s->name);
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                objfmt_put_u8(out, k < (int)n ? (unsigned)s->name[k] : 0);
            }
        }
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, (uint32_t)(s->type == LANG_SEC_NOBITS ? s->size : s->bytes.len));
        objfmt_put_u32(out, (uint32_t)raw_ptr[i]);
        objfmt_put_u32(out, (uint32_t)rel_ptr[i]);
        objfmt_put_u32(out, 0);
        objfmt_put_u16(out, (unsigned)(s->n_relocs > 0xFFFFu ? 0xFFFFu : s->n_relocs));
        objfmt_put_u16(out, 0);
        objfmt_put_u32(out, coff_section_flags(s));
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
            uint16_t ctype = 0;
            const bool mapped =
                is64 ? coff_reloc_type(rel->type, &ctype) : coff_reloc_type32(rel->type, &ctype);
            if (!mapped) {
                diag_error_c("OB001", NULL, 0,
                             "COFF (%s) has no relocation for internal "
                             "type %u",
                             fmt_name, rel->type);
                ok = false;
                break;
            }
            if (is64 && rel->type == LANG_R_X86_64_PC32 && body[i] &&
                (size_t)rel->offset + 4 <= s->bytes.len) {
                const unsigned char *p = body[i] + rel->offset;
                int32_t disp = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                                         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
                int64_t tail = ((int64_t)disp - 4) - rel->addend;
                if (tail >= 1 && tail <= 5) {
                    ctype = (uint16_t)(COFF_REL_AMD64_REL32 + tail);
                }
            }
            objfmt_put_u32(out, rel->offset);
            objfmt_put_u32(out, ir2coff[rel->sym]);
            objfmt_put_u16(out, ctype);
        }
    }

    if (ok) {
        if (has_file) {
            const char file_sym_name[] = ".file";
            size_t n = sizeof file_sym_name - 1;
            for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                objfmt_put_u8(out, k < (int)n ? (unsigned)file_sym_name[k] : 0);
            }
            objfmt_put_u32(out, 0);
            objfmt_put_u16(out, (unsigned)(int16_t)-2); /* IMAGE_SYM_DEBUG */
            objfmt_put_u16(out, 0);
            objfmt_put_u8(out, COFF_SYM_CLASS_DEBUG);
            objfmt_put_u8(out, 1);
            n = strlen(dbg_file);
            for (int k = 0; k < COFF_SYM_LEN; k++) {
                objfmt_put_u8(out, (size_t)k < n ? (unsigned)dbg_file[k] : 0);
            }
        }
        for (size_t i = 0; i < n_secs; i++) {
            const LangObjSection *s = &obj->secs[i];
            if (sec_name_off[i] != 0) {
                objfmt_put_u32(out, 0);               /* Zeros = 0 */
                objfmt_put_u32(out, sec_name_off[i]); /* Offset, LE */
            } else {
                const char *nm = s->name;
                size_t n = strlen(nm);
                for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                    objfmt_put_u8(out, k < (int)n ? (unsigned)nm[k] : 0);
                }
            }
            objfmt_put_u32(out, 0);
            objfmt_put_u16(out, (unsigned)(i + 1));
            objfmt_put_u16(out, 0);
            objfmt_put_u8(out, COFF_SYM_CLASS_STATIC);
            objfmt_put_u8(out, 1);
            objfmt_put_u32(out, (uint32_t)s->size);
            objfmt_put_u16(out, (unsigned)(s->n_relocs > 0xFFFFu ? 0xFFFFu : s->n_relocs));
            objfmt_put_u16(out, 0);
            objfmt_put_u32(out, 0);
            objfmt_put_u16(out, s->comdat_assoc); /* Number：assoc 时 1 起始的关联节号 */
            objfmt_put_u8(out, s->comdat_sel);    /* Selection：0 表示非 COMDAT */
            objfmt_put_u8(out, 0);
            objfmt_put_u8(out, 0);
            objfmt_put_u8(out, 0);
        }
        for (size_t i = 1; i < n_ir_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            if (s->section_sym) {
                continue;
            }
            const char *nm = s->name;
            size_t n = strlen(nm);
            if (sym_name_off[i] != 0) {
                objfmt_put_u32(out, 0);               /* Zeros = 0 */
                objfmt_put_u32(out, sym_name_off[i]); /* Offset, LE */
            } else {
                for (int k = 0; k < COFF_SYM_NAME_MAX; k++) {
                    objfmt_put_u8(out, k < (int)n ? (unsigned)nm[k] : 0);
                }
            }
            objfmt_put_u32(out, (uint32_t)s->offset);
            objfmt_put_u16(out, (unsigned)(s->section < 0 ? 0 : s->section + 1));
            objfmt_put_u16(out,
                           (unsigned)(s->sym_type == LANG_SYM_FUNC ? COFF_SYM_DTYPE_FUNCTION : 0));
            objfmt_put_u8(out, (unsigned)((s->section < 0 || s->global) ? COFF_SYM_CLASS_EXTERNAL
                                                                        : COFF_SYM_CLASS_STATIC));
            objfmt_put_u8(out, 0);
        }
    }

    if (ok) {
        while (out->len < strptr) {
            objfmt_put_u8(out, 0);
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

bool lang_obj_write_win64(const LangObj *obj, SBuf *out) { return coff_write(obj, out, true); }

bool lang_obj_write_win32(const LangObj *obj, SBuf *out) { return coff_write(obj, out, false); }
