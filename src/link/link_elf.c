/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_elf.c：ELF64 ET_REL 读取（ADR-0220）。
 *
 * 只接受 x86-64、小端、ET_REL。按 sh_flags 把可分配节归并到四个规范输出节：
 * EXECINSTR → .text；WRITE → .data；其余 → .rodata；NOBITS → .bss。
 * 符号表与 RELA 表复用 link_merge.c 的 link_sym_add / link_reloc_add。 */

enum {
    ELF_SHT_NULL = 0,
    ELF_SHT_PROGBITS = 1,
    ELF_SHT_SYMTAB = 2,
    ELF_SHT_STRTAB = 3,
    ELF_SHT_RELA = 4,
    ELF_SHT_NOBITS = 8,
    ELF_SHF_WRITE = 0x1,
    ELF_SHF_ALLOC = 0x2,
    ELF_SHF_EXECINSTR = 0x4,
    ELF_SHF_TLS = 0x400,
    ELF_STB_LOCAL = 0,
    ELF_STB_GLOBAL = 1,
    ELF_STB_WEAK = 2,
    ELF_STT_OBJECT = 1,
    ELF_STT_FUNC = 2,
    ELF_STT_SECTION = 3,
    ELF_STT_TLS = 6,
    ELF_SHN_UNDEF = 0,
    ELF_SHN_ABS = 0xFFF1,
    ELF_SHN_COMMON = 0xFFF2
};

enum {
    ELF_R_X86_64_64 = 1,
    ELF_R_X86_64_PC32 = 2,
    ELF_R_X86_64_GOT32 = 3,
    ELF_R_X86_64_PLT32 = 4,
    ELF_R_X86_64_GOTPCREL = 9,
    ELF_R_X86_64_32 = 10,
    ELF_R_X86_64_32S = 11,
    ELF_R_X86_64_16 = 12,
    ELF_R_X86_64_8 = 14,
    ELF_R_X86_64_TPOFF32 = 23,
    ELF_R_X86_64_GOTOFF64 = 25,
    ELF_R_X86_64_GOTPC32 = 26,
    ELF_R_X86_64_GOT64 = 27,
    ELF_R_X86_64_GOTPCRELX = 41,
    ELF_R_X86_64_REX_GOTPCRELX = 42
};

typedef struct {
    int out;       /* 合并到的输出节；-1 表示未映射 */
    uint64_t base; /* 该输入节在输出节中的起始偏移 */
    uint64_t size; /* 输入节大小 */
} ElfSecMap;

static bool in_range(size_t off, size_t len, size_t total) {
    return off <= total && len <= total - off;
}

static const char *elf_str(const uint8_t *data, size_t off, size_t size) {
    if (off >= size) {
        return NULL;
    }
    const uint8_t *p = data + off;
    if (!memchr(p, 0, size - off)) {
        return NULL;
    }
    return (const char *)p;
}

static unsigned sh_type(const uint8_t *sh) { return link_rd32(sh + 4); }
static uint64_t sh_flags(const uint8_t *sh) { return link_rd64(sh + 8); }
static uint64_t sh_off(const uint8_t *sh) { return link_rd64(sh + 24); }
static uint64_t sh_size(const uint8_t *sh) { return link_rd64(sh + 32); }
static uint32_t sh_link(const uint8_t *sh) { return link_rd32(sh + 40); }
static uint64_t sh_align(const uint8_t *sh) { return link_rd64(sh + 48); }
static uint64_t sh_entsize(const uint8_t *sh) { return link_rd64(sh + 56); }

static const char *elf_canon(const uint8_t *sh) {
    if (sh_type(sh) == ELF_SHT_NOBITS) {
        return ".bss";
    }
    if (sh_flags(sh) & ELF_SHF_EXECINSTR) {
        return ".text";
    }
    if (sh_flags(sh) & ELF_SHF_WRITE) {
        return ".data";
    }
    return ".rodata";
}

static void sym_set_type(LinkImage *img, int idx, unsigned elf_type) {
    if (idx < 0 || idx >= (int)img->n_syms || img->syms[idx].type != 0) {
        return;
    }
    if (elf_type == ELF_STT_OBJECT) {
        img->syms[idx].type = 1;
    } else if (elf_type == ELF_STT_FUNC) {
        img->syms[idx].type = 2;
    } else if (elf_type == ELF_STT_TLS) {
        img->syms[idx].type = ELF_STT_TLS; /* ADR-0283 D5: STT_TLS */
    }
}

static bool reloc_kind(uint32_t type, LinkRelocKind *kind, size_t *width) {
    switch (type) {
    case ELF_R_X86_64_64:
        *kind = LINK_R_ADDR64;
        *width = 8;
        return true;
    case ELF_R_X86_64_PC32:
        *kind = LINK_R_PC32;
        *width = 4;
        return true;
    case ELF_R_X86_64_PLT32:
        *kind = LINK_R_PLT32;
        *width = 4;
        return true;
    case ELF_R_X86_64_32:
        *kind = LINK_R_ADDR32;
        *width = 4;
        return true;
    case ELF_R_X86_64_32S:
        *kind = LINK_R_ABS32S;
        *width = 4;
        return true;
    case ELF_R_X86_64_16:
        *kind = LINK_R_ABS16;
        *width = 2;
        return true;
    case ELF_R_X86_64_8:
        *kind = LINK_R_ABS8;
        *width = 1;
        return true;
    case ELF_R_X86_64_GOTPCREL:
    case ELF_R_X86_64_GOTPCRELX:
    case ELF_R_X86_64_REX_GOTPCRELX:
        *kind = LINK_R_GOTPCREL;
        *width = 4;
        return true;
    case ELF_R_X86_64_GOTPC32:
        *kind = LINK_R_GOTPC32;
        *width = 4;
        return true;
    case ELF_R_X86_64_TPOFF32:
        *kind = LINK_R_TPOFF32;
        *width = 4;
        return true;
    case ELF_R_X86_64_GOTOFF64:
        *kind = LINK_R_GOTOFF64;
        *width = 8;
        return true;
    case ELF_R_X86_64_GOT32:
    case ELF_R_X86_64_GOT64:
        return false; /* 仍不支持（LK016） */
    default:
        return false;
    }
}

/* ---------------- ELF32 (i386) reader，ADR-0222 D3 ---------------- */

enum {
    ELF_R_386_32 = 1,
    ELF_R_386_PC32 = 2,
    ELF_R_386_GOT32 = 3,
    ELF_R_386_PLT32 = 4,
    ELF_R_386_GOTOFF = 9,
    ELF_R_386_GOTPC = 10,
    ELF_R_386_16 = 20,
    ELF_R_386_8 = 22,
    ELF_SHT_REL = 9
};

static unsigned sh32_type(const uint8_t *sh) { return link_rd32(sh + 4); }
static uint32_t sh32_flags(const uint8_t *sh) { return link_rd32(sh + 8); }
static uint32_t sh32_off(const uint8_t *sh) { return link_rd32(sh + 16); }
static uint32_t sh32_size(const uint8_t *sh) { return link_rd32(sh + 20); }
static uint32_t sh32_link(const uint8_t *sh) { return link_rd32(sh + 24); }
static uint32_t sh32_info(const uint8_t *sh) { return link_rd32(sh + 28); }
static uint32_t sh32_align(const uint8_t *sh) { return link_rd32(sh + 32); }
static uint32_t sh32_entsize(const uint8_t *sh) { return link_rd32(sh + 36); }

static bool reloc_kind32(uint32_t type, LinkRelocKind *kind, size_t *width) {
    switch (type) {
    case ELF_R_386_32:
        *kind = LINK_R_ADDR32;
        *width = 4;
        return true;
    case ELF_R_386_PC32:
        *kind = LINK_R_PC32;
        *width = 4;
        return true;
    case ELF_R_386_PLT32:
        *kind = LINK_R_PLT32;
        *width = 4;
        return true;
    case ELF_R_386_16:
        *kind = LINK_R_ABS16;
        *width = 2;
        return true;
    case ELF_R_386_8:
        *kind = LINK_R_ABS8;
        *width = 1;
        return true;
    default:
        return false; /* GOT 系列报 LK016 */
    }
}

static bool elf32_load(const char *src, const uint8_t *data, size_t len, LinkImage *img) {
    if (len < 52) {
        diag_error_c("LK012", src, 0, "file is too small to be an ELF32 object");
        return false;
    }
    if (data[4] != 1 || data[5] != 1) {
        diag_error_c("LK012", src, 0, "unsupported ELF class or byte order (need ELF32 LE)");
        return false;
    }
    if (link_rd16(data + 16) != 1 || link_rd16(data + 18) != 3) {
        diag_error_c("LK012", src, 0, "unsupported ELF type or machine (need ET_REL i386)");
        return false;
    }
    uint32_t shoff = link_rd32(data + 32);
    uint16_t shentsize = link_rd16(data + 46);
    uint16_t shnum = link_rd16(data + 48);
    if (shentsize < 40 || shnum == 0 || !in_range(shoff, (size_t)shnum * shentsize, len)) {
        diag_error_c("LK012", src, 0, "section header table is out of range");
        return false;
    }

    ElfSecMap *map = (ElfSecMap *)tatum_xmalloc((size_t)shnum * sizeof *map);
    memset(map, 0, (size_t)shnum * sizeof *map);
    for (size_t i = 0; i < shnum; i++) {
        map[i].out = -1;
    }

    /* 真实节名无条件解析（与 ELF64 读路径一致）：--section-first /
     * --keep-section / -T / -g 需要它，ADR-0282 的 .eh_frame 保留名也需要。 */
    const uint8_t *shstr = NULL;
    size_t shstr_size = 0;
    {
        uint16_t shstrndx = link_rd16(data + 50);
        if (shstrndx != 0 && shstrndx < shnum &&
            in_range(shoff, (size_t)shstrndx * shentsize + shentsize, len)) {
            const uint8_t *ssh = data + shoff + (size_t)shstrndx * shentsize;
            uint32_t so = sh32_off(ssh);
            uint32_t ss = sh32_size(ssh);
            if (in_range(so, ss, len)) {
                shstr = data + so;
                shstr_size = ss;
            }
        }
    }

    /* 1. 可分配节归并。 */
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * shentsize;
        unsigned type = sh32_type(sh);
        if (type != ELF_SHT_PROGBITS && type != ELF_SHT_NOBITS) {
            continue;
        }
        if (!(sh32_flags(sh) & ELF_SHF_ALLOC)) {
            continue;
        }
        uint32_t size = sh32_size(sh);
        if (type == ELF_SHT_PROGBITS && !in_range(sh32_off(sh), size, len)) {
            diag_error_c("LK012", src, 0, "section %u is out of range", (unsigned)i);
            free(map);
            return false;
        }
        uint32_t align = sh32_align(sh);
        if (align == 0) {
            align = 1;
        }
        bool bss = type == ELF_SHT_NOBITS;
        const char *canon = elf_canon(sh);
        const char *in_name = shstr ? elf_str(shstr, link_rd32(sh), shstr_size) : NULL;
        int out = -1;
        if (img->script_mode) {
            int routed = link_script_route(img, in_name, canon);
            if (routed >= 0) {
                if (!link_script_claim(img, routed, sh32_flags(sh), align, bss)) {
                    free(map);
                    return false;
                }
                out = routed;
            }
        }
        if (out < 0) {
            if (in_name && link_sec_keep_name(img, in_name)) {
                canon = in_name;
            }
            out = link_section_find_or_add(img, canon, sh32_flags(sh), align, bss);
        }
        uint64_t base = link_align_up((uint32_t)img->secs[out].size, align);
        if (!link_section_append(img, out, bss ? NULL : data + sh32_off(sh), size, align)) {
            diag_error_c("LK012", src, 0, "cannot merge section %u", (unsigned)i);
            free(map);
            return false;
        }
        map[i].out = out;
        map[i].base = base;
        map[i].size = size;
    }

    /* 1b. 调试节映射（ADR-0247 D4 / ADR-0282 D6）：-g 时保留非可分配的
     * .debug_* PROGBITS 节，其 .rel/.rela.debug_* 在重定位阶段按常规流程应用。 */
    if (img->emit_debug) {
        for (uint16_t i = 1; i < shnum; i++) {
            const uint8_t *sh = data + shoff + (size_t)i * shentsize;
            if (sh32_type(sh) != ELF_SHT_PROGBITS || (sh32_flags(sh) & ELF_SHF_ALLOC)) {
                continue;
            }
            const char *in_name = shstr ? elf_str(shstr, link_rd32(sh), shstr_size) : NULL;
            if (!in_name || strncmp(in_name, ".debug_", 7) != 0) {
                continue;
            }
            uint32_t size = sh32_size(sh);
            if (!in_range(sh32_off(sh), size, len)) {
                diag_error_c("LK012", src, 0, "debug section '%s' is out of range", in_name);
                free(map);
                return false;
            }
            int out = link_section_find_or_add(img, in_name, 0, 1, false);
            if (out < 0) {
                free(map);
                return false;
            }
            img->secs[out].debug = true;
            uint64_t base = link_align_up((uint32_t)img->secs[out].size, 1);
            if (!link_section_append(img, out, data + sh32_off(sh), size, 1)) {
                diag_error_c("LK012", src, 0, "cannot merge debug section '%s'", in_name);
                free(map);
                return false;
            }
            map[i].out = out;
            map[i].base = base;
            map[i].size = size;
        }
    }

    /* 2. 符号表。 */
    int symtab = -1;
    for (uint16_t i = 1; i < shnum; i++) {
        if (sh32_type(data + shoff + (size_t)i * shentsize) == ELF_SHT_SYMTAB) {
            symtab = i;
            break;
        }
    }
    if (symtab < 0) {
        diag_error_c("LK012", src, 0, "missing .symtab");
        free(map);
        return false;
    }
    const uint8_t *symsh = data + shoff + (size_t)symtab * shentsize;
    uint32_t strndx = sh32_link(symsh);
    uint32_t sym_entsize = sh32_entsize(symsh);
    if (sym_entsize < 16) {
        sym_entsize = 16;
    }
    if (strndx == 0 || strndx >= shnum ||
        sh32_type(data + shoff + (size_t)strndx * shentsize) != ELF_SHT_STRTAB) {
        diag_error_c("LK012", src, 0, "symbol string table is invalid");
        free(map);
        return false;
    }
    const uint8_t *strsh = data + shoff + (size_t)strndx * shentsize;
    uint32_t str_off = sh32_off(strsh);
    uint32_t str_size = sh32_size(strsh);
    if (!in_range(str_off, str_size, len) || !in_range(sh32_off(symsh), sh32_size(symsh), len)) {
        diag_error_c("LK012", src, 0, "symbol table is out of range");
        free(map);
        return false;
    }
    uint32_t nsyms = sh32_size(symsh) / sym_entsize;
    if (nsyms > 10000000u) {
        diag_error_c("LK012", src, 0, "symbol table is too large");
        free(map);
        return false;
    }
    const uint8_t *strtab = data + str_off;
    char **sym_names = (char **)tatum_xmalloc((nsyms ? nsyms : 1) * sizeof *sym_names);
    memset(sym_names, 0, (nsyms ? nsyms : 1) * sizeof *sym_names);
    unsigned obj_index = img->n_inputs;

    for (uint32_t i = 1; i < nsyms; i++) {
        const uint8_t *se = data + sh32_off(symsh) + (size_t)i * sym_entsize;
        unsigned info = se[12];
        unsigned bind = info >> 4;
        unsigned type = info & 0xF;
        uint16_t shndx = link_rd16(se + 14);
        uint32_t value = link_rd32(se + 4);
        uint32_t size = link_rd32(se + 8);
        const char *sname = elf_str(strtab, link_rd32(se + 0), str_size);
        if (!sname) {
            sname = "";
        }
        if (type == ELF_STT_SECTION) {
            continue;
        }
        int linkbind = bind == ELF_STB_WEAK ? 2 : bind == ELF_STB_GLOBAL ? 1 : 0;
        char *key = NULL;
        int idx = -1;
        int dsec = -1;
        uint64_t doff = 0;
        if (shndx == ELF_SHN_UNDEF) {
            if (!sname[0]) {
                continue;
            }
            key = linkbind == 0 ? link_sym_local_name(obj_index, i) : str_dup(sname);
            idx = link_sym_add(img, key, -1, 0, linkbind, false);
        } else if (shndx == ELF_SHN_ABS) {
            dsec = -2;
            doff = value;
            key = linkbind == 0 ? link_sym_local_name(obj_index, i) : str_dup(sname);
            idx = link_sym_add(img, key, -2, value, linkbind, linkbind != 2);
        } else if (shndx == ELF_SHN_COMMON) {
            uint32_t align = value ? value : 1;
            int bss =
                link_section_find_or_add(img, ".bss", ELF_SHF_ALLOC | ELF_SHF_WRITE, align, true);
            uint64_t base = link_align_up((uint32_t)img->secs[bss].size, align);
            if (!link_section_append(img, bss, NULL, size, align)) {
                diag_error_c("LK012", src, 0, "common symbol '%s' is too large", sname);
                goto fail;
            }
            dsec = bss;
            doff = base;
            key = linkbind == 0 ? link_sym_local_name(obj_index, i) : str_dup(sname);
            idx = link_sym_add(img, key, bss, base, linkbind != 2 ? 1 : 2, linkbind != 2);
        } else if (shndx < shnum && map[shndx].out >= 0) {
            dsec = map[shndx].out;
            doff = map[shndx].base + value;
            key = linkbind == 0 ? link_sym_local_name(obj_index, i) : str_dup(sname);
            idx = link_sym_add(img, key, map[shndx].out, map[shndx].base + value, linkbind,
                               linkbind != 2);
        } else {
            continue;
        }
        if (idx < 0) {
            free(key);
            goto fail;
        }
        sym_set_type(img, idx, type);
        if (img->emit_debug && sname[0]) {
            link_dbg_sym_add(img, sname, dsec, doff, linkbind, (int)type, size);
        }
        sym_names[i] = key;
    }

    /* 3. REL / RELA 表。 */
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * shentsize;
        unsigned st = sh32_type(sh);
        bool rela = st == ELF_SHT_RELA;
        if (st != ELF_SHT_REL && !rela) {
            continue;
        }
        uint32_t target = sh32_info(sh);
        if (target == 0 || target >= shnum || map[target].out < 0) {
            continue;
        }
        uint32_t entsize = sh32_entsize(sh);
        uint32_t need = rela ? 12 : 8;
        if (entsize < need) {
            entsize = need;
        }
        uint32_t count = sh32_size(sh) / entsize;
        if (!in_range(sh32_off(sh), sh32_size(sh), len)) {
            diag_error_c("LK012", src, 0, "relocation table is out of range");
            goto fail;
        }
        for (uint32_t r = 0; r < count; r++) {
            const uint8_t *re = data + sh32_off(sh) + (size_t)r * entsize;
            uint32_t r_off = link_rd32(re + 0);
            uint32_t r_info = link_rd32(re + 4);
            uint32_t symidx = r_info >> 8;
            uint32_t rtype = r_info & 0xFFu;
            LinkRelocKind kind;
            size_t width = 0;
            if (!reloc_kind32(rtype, &kind, &width)) {
                diag_error_c("LK016", src, 0, "unsupported ELF relocation type %u",
                             (unsigned)rtype);
                goto fail;
            }
            if ((uint64_t)r_off + width > map[target].size) {
                diag_error_c("LK012", src, 0, "relocation offset is past section end");
                goto fail;
            }
            int64_t addend;
            if (rela) {
                addend = (int32_t)link_rd32(re + 8);
            } else {
                LinkOutSection *os = &img->secs[map[target].out];
                uint64_t at = map[target].base + r_off;
                if (os->bss || !os->data || at + width > os->size) {
                    diag_error_c("LK012", src, 0, "relocation field is not writable");
                    goto fail;
                }
                switch (width) {
                case 1:
                    addend = (int8_t)os->data[at];
                    break;
                case 2:
                    addend = (int16_t)link_rd16(os->data + at);
                    break;
                default:
                    addend = (int32_t)link_rd32(os->data + at);
                    break;
                }
            }
            char *sym = NULL;
            int target_sec = -1;
            if (symidx == 0 || symidx >= nsyms) {
                diag_error_c("LK012", src, 0, "relocation references an invalid symbol");
                goto fail;
            }
            const uint8_t *se = data + sh32_off(symsh) + (size_t)symidx * sym_entsize;
            unsigned stype = se[12] & 0xF;
            uint16_t shndx = link_rd16(se + 14);
            if (stype == ELF_STT_SECTION) {
                if (shndx >= shnum || map[shndx].out < 0) {
                    diag_error_c("LK012", src, 0, "relocation references an unmapped section");
                    goto fail;
                }
                target_sec = map[shndx].out;
                addend += (int64_t)map[shndx].base;
            } else {
                sym = sym_names[symidx];
                if (!sym) {
                    diag_error_c("LK012", src, 0, "relocation references an invalid symbol");
                    goto fail;
                }
            }
            if (!link_reloc_add(img, map[target].out, kind, (uint32_t)(map[target].base + r_off),
                                addend, sym, target_sec)) {
                diag_error_c("LK012", src, 0, "cannot record relocation in section '%s'",
                             img->secs[map[target].out].name);
                goto fail;
            }
            if (sym) {
                int si = link_sym_find(img, sym);
                if (si >= 0) {
                    img->syms[si].used = true;
                }
            }
        }
    }

    for (uint32_t i = 0; i < nsyms; i++) {
        free(sym_names[i]);
    }
    free(sym_names);
    free(map);
    img->n_inputs++;
    return true;

fail:
    for (uint32_t i = 0; i < nsyms; i++) {
        free(sym_names[i]);
    }
    free(sym_names);
    free(map);
    return false;
}

bool link_elf_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img) {
    const char *src = name ? name : "tatum-link";
    if (!data || len < 52 ||
        memcmp(data,
               "\x7f"
               "ELF",
               4) != 0) {
        diag_error_c("LK012", src, 0, "not an ELF object");
        return false;
    }
    if (data[4] == 1) {
        if (img->bits == 0) {
            img->bits = 32;
        } else if (img->bits != 32) {
            diag_error_c("LK023", src, 0, "cannot mix 64-bit and 32-bit objects");
            return false;
        }
        return elf32_load(src, data, len, img);
    }
    if (data[4] != 2 || data[5] != 1) {
        diag_error_c("LK012", src, 0, "unsupported ELF class or byte order (need ELF32/ELF64 LE)");
        return false;
    }
    if (img->bits == 0) {
        img->bits = 64;
    } else if (img->bits != 64) {
        diag_error_c("LK023", src, 0, "cannot mix 64-bit and 32-bit objects");
        return false;
    }
    if (link_rd16(data + 16) != 1 || link_rd16(data + 18) != 62) {
        diag_error_c("LK012", src, 0, "unsupported ELF type or machine (need ET_REL x86-64)");
        return false;
    }
    uint64_t shoff = link_rd64(data + 40);
    uint16_t shentsize = link_rd16(data + 58);
    uint16_t shnum = link_rd16(data + 60);
    if (shentsize < 64 || shnum == 0 || !in_range((size_t)shoff, (size_t)shnum * shentsize, len)) {
        diag_error_c("LK012", src, 0, "section header table is out of range");
        return false;
    }

    ElfSecMap *map = (ElfSecMap *)tatum_xmalloc((size_t)shnum * sizeof *map);
    memset(map, 0, (size_t)shnum * sizeof *map);
    for (size_t i = 0; i < shnum; i++) {
        map[i].out = -1;
    }

    /* 节名字符串表：--section-first（ADR-0246 D4）、-g（ADR-0247）与
     * .tatum.* 保留名（ADR-0251）都需要真实节名，所以无条件解析。 */
    const uint8_t *shstr = NULL;
    size_t shstr_size = 0;
    {
        uint16_t shstrndx = link_rd16(data + 62);
        if (shstrndx != 0 && shstrndx < shnum &&
            in_range((size_t)shoff, (size_t)shstrndx * shentsize + shentsize, len)) {
            const uint8_t *ssh = data + shoff + (size_t)shstrndx * shentsize;
            uint64_t so = sh_off(ssh);
            uint64_t ss = sh_size(ssh);
            if (so <= len && ss <= len - so) {
                shstr = data + so;
                shstr_size = (size_t)ss;
            }
        }
    }

    /* 1. 可分配节归并。 */
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * shentsize;
        unsigned type = sh_type(sh);
        if (type != ELF_SHT_PROGBITS && type != ELF_SHT_NOBITS) {
            continue;
        }
        if (!(sh_flags(sh) & ELF_SHF_ALLOC)) {
            continue;
        }
        uint64_t size = sh_size(sh);
        if (size > 0xFFFFFFFFull) {
            diag_error_c("LK012", src, 0, "section %u is too large", (unsigned)i);
            free(map);
            return false;
        }
        if (type == ELF_SHT_PROGBITS && !in_range((size_t)sh_off(sh), (size_t)size, len)) {
            diag_error_c("LK012", src, 0, "section %u is out of range", (unsigned)i);
            free(map);
            return false;
        }
        uint32_t align = (uint32_t)sh_align(sh);
        if (align == 0) {
            align = 1;
        }
        bool bss = type == ELF_SHT_NOBITS;
        const char *canon = elf_canon(sh);
        /* ADR-0283 D6: keep SHF_TLS inputs as .tdata/.tbss instead of folding. */
        if (sh_flags(sh) & ELF_SHF_TLS) {
            canon = bss ? ".tbss" : ".tdata";
        }
        const char *in_name = shstr ? elf_str(shstr, link_rd32(sh), shstr_size) : NULL;
        int out = -1;
        if (img->script_mode) {
            int routed = link_script_route(img, in_name, canon);
            if (routed >= 0) {
                if (!link_script_claim(img, routed, (uint32_t)sh_flags(sh), align, bss)) {
                    free(map);
                    return false;
                }
                out = routed;
            }
        }
        if (out < 0) {
            if (in_name && link_sec_keep_name(img, in_name)) {
                canon = in_name;
            }
            out = link_section_find_or_add(img, canon, (uint32_t)sh_flags(sh), align, bss);
        }
        if (out < 0) {
            free(map);
            return false;
        }
        uint64_t base = link_align_up((uint32_t)img->secs[out].size, align);
        if (!link_section_append(img, out, bss ? NULL : data + sh_off(sh), (size_t)size, align)) {
            diag_error_c("LK012", src, 0, "cannot merge section %u", (unsigned)i);
            free(map);
            return false;
        }
        map[i].out = out;
        map[i].base = base;
        map[i].size = size;
    }

    /* 1b. 调试节映射（ADR-0247 D4）：-g 时保留非可分配的 .debug_* PROGBITS
     * 节，其 .rela.debug_* 在重定位阶段按常规流程应用。 */
    if (img->emit_debug) {
        for (uint16_t i = 1; i < shnum; i++) {
            const uint8_t *sh = data + shoff + (size_t)i * shentsize;
            if (sh_type(sh) != ELF_SHT_PROGBITS || (sh_flags(sh) & ELF_SHF_ALLOC)) {
                continue;
            }
            const char *in_name = shstr ? elf_str(shstr, link_rd32(sh), shstr_size) : NULL;
            if (!in_name || strncmp(in_name, ".debug_", 7) != 0) {
                continue;
            }
            uint64_t size = sh_size(sh);
            if (size > 0xFFFFFFFFull || !in_range((size_t)sh_off(sh), (size_t)size, len)) {
                diag_error_c("LK012", src, 0, "debug section '%s' is out of range", in_name);
                free(map);
                return false;
            }
            int out = link_section_find_or_add(img, in_name, 0, 1, false);
            if (out < 0) {
                free(map);
                return false;
            }
            img->secs[out].debug = true;
            uint64_t base = link_align_up((uint32_t)img->secs[out].size, 1);
            if (!link_section_append(img, out, data + sh_off(sh), (size_t)size, 1)) {
                diag_error_c("LK012", src, 0, "cannot merge debug section '%s'", in_name);
                free(map);
                return false;
            }
            map[i].out = out;
            map[i].base = base;
            map[i].size = size;
        }
    }

    /* 2. 符号表。 */
    int symtab = -1;
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * shentsize;
        if (sh_type(sh) == ELF_SHT_SYMTAB) {
            symtab = i;
            break;
        }
    }
    if (symtab < 0) {
        diag_error_c("LK012", src, 0, "missing .symtab");
        free(map);
        return false;
    }
    const uint8_t *symsh = data + shoff + (size_t)symtab * shentsize;
    uint32_t strndx = sh_link(symsh);
    uint64_t sym_entsize = sh_entsize(symsh);
    if (sym_entsize < 24) {
        sym_entsize = 24;
    }
    if (strndx == 0 || strndx >= shnum ||
        sh_type(data + shoff + (size_t)strndx * shentsize) != ELF_SHT_STRTAB) {
        diag_error_c("LK012", src, 0, "symbol string table is invalid");
        free(map);
        return false;
    }
    const uint8_t *strsh = data + shoff + (size_t)strndx * shentsize;
    uint64_t str_off = sh_off(strsh);
    uint64_t str_size = sh_size(strsh);
    if (!in_range((size_t)str_off, (size_t)str_size, len)) {
        diag_error_c("LK012", src, 0, "symbol string table is out of range");
        free(map);
        return false;
    }
    if (sh_type(symsh) != ELF_SHT_SYMTAB ||
        !in_range((size_t)sh_off(symsh), (size_t)sh_size(symsh), len)) {
        diag_error_c("LK012", src, 0, "symbol table is out of range");
        free(map);
        return false;
    }
    uint64_t nsyms = sh_size(symsh) / sym_entsize;
    if (nsyms > 10000000ull) {
        diag_error_c("LK012", src, 0, "symbol table is too large");
        free(map);
        return false;
    }
    const uint8_t *strtab = data + str_off;
    char **sym_names = (char **)tatum_xmalloc((size_t)(nsyms ? nsyms : 1) * sizeof *sym_names);
    memset(sym_names, 0, (size_t)(nsyms ? nsyms : 1) * sizeof *sym_names);
    unsigned obj_index = img->n_inputs;

    for (uint64_t i = 1; i < nsyms; i++) {
        const uint8_t *se = data + sh_off(symsh) + (size_t)i * sym_entsize;
        unsigned info = se[4];
        unsigned bind = info >> 4;
        unsigned type = info & 0xF;
        uint16_t shndx = link_rd16(se + 6);
        uint64_t value = link_rd64(se + 8);
        uint64_t size = link_rd64(se + 16);
        const char *sname = elf_str(strtab, link_rd32(se + 0), (size_t)str_size);
        if (!sname) {
            sname = "";
        }
        if (type == ELF_STT_SECTION) {
            continue; /* 节符号在重定位里直接换算 */
        }
        int linkbind = bind == ELF_STB_WEAK ? 2 : bind == ELF_STB_GLOBAL ? 1 : 0;
        char *key = NULL;
        int idx = -1;
        int dsec = -1;
        uint64_t doff = 0;
        if (shndx == ELF_SHN_UNDEF) {
            if (!sname[0]) {
                continue;
            }
            key = linkbind == 0 ? link_sym_local_name(obj_index, (unsigned)i) : str_dup(sname);
            idx = link_sym_add(img, key, -1, 0, linkbind, false);
        } else if (shndx == ELF_SHN_ABS) {
            dsec = -2;
            doff = value;
            key = linkbind == 0 ? link_sym_local_name(obj_index, (unsigned)i) : str_dup(sname);
            idx = link_sym_add(img, key, -2, value, linkbind, linkbind != 2);
        } else if (shndx == ELF_SHN_COMMON) {
            uint32_t align = (uint32_t)(value ? value : 1);
            int bss =
                link_section_find_or_add(img, ".bss", ELF_SHF_ALLOC | ELF_SHF_WRITE, align, true);
            uint64_t base = link_align_up((uint32_t)img->secs[bss].size, align);
            if (size > 0xFFFFFFFFull || !link_section_append(img, bss, NULL, (size_t)size, align)) {
                diag_error_c("LK012", src, 0, "common symbol '%s' is too large", sname);
                goto fail;
            }
            dsec = bss;
            doff = base;
            key = linkbind == 0 ? link_sym_local_name(obj_index, (unsigned)i) : str_dup(sname);
            idx = link_sym_add(img, key, bss, base, linkbind != 2 ? 1 : 2, linkbind != 2);
        } else if (shndx < shnum && map[shndx].out >= 0) {
            dsec = map[shndx].out;
            doff = map[shndx].base + value;
            key = linkbind == 0 ? link_sym_local_name(obj_index, (unsigned)i) : str_dup(sname);
            idx = link_sym_add(img, key, map[shndx].out, map[shndx].base + value, linkbind,
                               linkbind != 2);
        } else {
            continue; /* 非可分配节里的符号不参与链接 */
        }
        if (idx < 0) {
            free(key);
            goto fail;
        }
        sym_set_type(img, idx, type);
        if (img->emit_debug && sname[0]) {
            link_dbg_sym_add(img, sname, dsec, doff, linkbind, (int)type, size);
        }
        sym_names[i] = key;
    }

    /* 3. RELA 表。 */
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * shentsize;
        if (sh_type(sh) != ELF_SHT_RELA) {
            continue;
        }
        uint32_t target = link_rd32(sh + 44); /* sh_info */
        if (target == 0 || target >= shnum || map[target].out < 0) {
            continue; /* 目标节未参与链接 */
        }
        uint64_t entsize = sh_entsize(sh);
        if (entsize < 24) {
            entsize = 24;
        }
        uint64_t count = sh_size(sh) / entsize;
        if (!in_range((size_t)sh_off(sh), (size_t)sh_size(sh), len)) {
            diag_error_c("LK012", src, 0, "relocation table is out of range");
            goto fail;
        }
        for (uint64_t r = 0; r < count; r++) {
            const uint8_t *re = data + sh_off(sh) + (size_t)r * entsize;
            uint64_t r_off = link_rd64(re + 0);
            uint64_t r_info = link_rd64(re + 8);
            int64_t addend = (int64_t)link_rd64(re + 16);
            uint32_t symidx = (uint32_t)(r_info >> 32);
            uint32_t rtype = (uint32_t)(r_info & 0xFFFFFFFFu);
            LinkRelocKind kind;
            size_t width = 0;
            if (!reloc_kind(rtype, &kind, &width)) {
                diag_error_c("LK016", src, 0, "unsupported ELF relocation type %u",
                             (unsigned)rtype);
                goto fail;
            }
            if (r_off + width > map[target].size) {
                diag_error_c("LK012", src, 0, "relocation offset is past section end");
                goto fail;
            }
            char *sym = NULL;
            int target_sec = -1;
            if (symidx == 0 || symidx >= nsyms) {
                diag_error_c("LK012", src, 0, "relocation references an invalid symbol");
                goto fail;
            }
            const uint8_t *se = data + sh_off(symsh) + (size_t)symidx * sym_entsize;
            unsigned stype = se[4] & 0xF;
            uint16_t shndx = link_rd16(se + 6);
            if (stype == ELF_STT_SECTION) {
                if (shndx >= shnum || map[shndx].out < 0) {
                    diag_error_c("LK012", src, 0, "relocation references an unmapped section");
                    goto fail;
                }
                target_sec = map[shndx].out;
                addend += (int64_t)map[shndx].base;
            } else {
                sym = sym_names[symidx];
                if (!sym) {
                    diag_error_c("LK012", src, 0, "relocation references an invalid symbol");
                    goto fail;
                }
            }
            if (!link_reloc_add(img, map[target].out, kind, (uint32_t)(map[target].base + r_off),
                                addend, sym, target_sec)) {
                diag_error_c("LK012", src, 0, "cannot record relocation in section '%s'",
                             img->secs[map[target].out].name);
                goto fail;
            }
            if (sym) {
                int si = link_sym_find(img, sym);
                if (si >= 0) {
                    img->syms[si].used = true;
                }
            }
        }
    }

    for (uint64_t i = 0; i < nsyms; i++) {
        free(sym_names[i]);
    }
    free(sym_names);
    free(map);
    img->n_inputs++;
    return true;

fail:
    for (uint64_t i = 0; i < nsyms; i++) {
        free(sym_names[i]);
    }
    free(sym_names);
    free(map);
    return false;
}

bool link_elf_load_file(const char *path, LinkImage *img) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK002", path, 0, "cannot open object file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot seek object file");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot size object file");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        diag_error_c("LK002", path, 0, "cannot read object file");
        return false;
    }
    bool ok = link_elf_load_mem(path, buf, got, img);
    free(buf);
    return ok;
}
