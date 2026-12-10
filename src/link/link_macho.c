#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_macho.c：Mach-O 64 MH_OBJECT 读取（ADR-0221 D1）。
 *
 * 只接受小端 x86-64 MH_OBJECT。节按 (segname, sectname) 与属性归并到四个
 * 规范输出节；重定位只接受本仓 writer 产生的 UNSIGNED/SIGNED/BRANCH。
 * pcrel 字段值在读取时归一化为 addend = A - 4，供通用公式 S + A - P 使用。 */

enum {
    MACHO_MAGIC_64 = 0xFEEDFACFu,
    MACHO_CPU_TYPE_X86_64 = 0x01000007,
    MACHO_CPU_SUBTYPE_X86_64_ALL = 3,
    MACHO_FILETYPE_OBJECT = 1,
    MACHO_LC_SEGMENT_64 = 0x19,
    MACHO_LC_SYMTAB = 0x02,
    MACHO_HEADER_LEN = 32,
    MACHO_SEGMENT_CMD_LEN = 72,
    MACHO_SECTION_LEN = 80,
    MACHO_NLIST_LEN = 16,
    MACHO_RELOC_LEN = 8,
    MACHO_S_ZEROFILL = 0x01,
    MACHO_S_ATTR_DEBUG = 0x02000000u,
    MACHO_S_ATTR_SOME_INSTRUCTIONS = 0x00000400,
    MACHO_S_ATTR_PURE_INSTRUCTIONS = 0x80000000u,
    MACHO_N_STAB = 0xE0,
    MACHO_N_PEXT = 0x10,
    MACHO_N_TYPE = 0x0E,
    MACHO_N_EXT = 0x01,
    MACHO_N_UNDF = 0x00,
    MACHO_N_ABS = 0x02,
    MACHO_N_SECT = 0x0E,
    MACHO_N_WEAK_REF = 0x0040,
    MACHO_N_WEAK_DEF = 0x0080,
    MACHO_X86_64_RELOC_UNSIGNED = 0,
    MACHO_X86_64_RELOC_SIGNED = 1,
    MACHO_X86_64_RELOC_BRANCH = 2
};

typedef struct {
    int      out;  /* 合并到的输出节；-1 表示未映射（调试节等） */
    uint64_t base; /* 该输入节在输出节中的起始偏移 */
    uint64_t size;
    uint64_t addr; /* 输入节在对象内的地址，用于换算 n_value */
} MachSecMap;

static bool in_range(size_t off, size_t len, size_t total) {
    return off <= total && len <= total - off;
}

static const char *macho_str(const uint8_t *tab, size_t off, size_t size) {
    if (off >= size) {
        return NULL;
    }
    if (!memchr(tab + off, 0, size - off)) {
        return NULL;
    }
    return (const char *)(tab + off);
}

static void name_copy(char out[17], const uint8_t *p) {
    memcpy(out, p, 16);
    out[16] = '\0';
}

static bool is_debug_section(const char *seg, const char *sect, uint32_t flags) {
    (void)sect;
    return (flags & MACHO_S_ATTR_DEBUG) != 0 || strcmp(seg, "__DWARF") == 0;
}

static const char *macho_canon(const char *seg, const char *sect,
                               uint32_t flags) {
    if (strcmp(seg, "__TEXT") == 0 && strcmp(sect, "__text") == 0) {
        return ".text";
    }
    if (strcmp(seg, "__TEXT") == 0 && strcmp(sect, "__const") == 0) {
        return ".rodata";
    }
    if (strcmp(seg, "__DATA") == 0 && strcmp(sect, "__data") == 0) {
        return ".data";
    }
    if (strcmp(seg, "__DATA") == 0 && strcmp(sect, "__bss") == 0) {
        return ".bss";
    }
    if ((flags & 0xFF) == MACHO_S_ZEROFILL) {
        return ".bss";
    }
    if ((flags & (MACHO_S_ATTR_PURE_INSTRUCTIONS |
                  MACHO_S_ATTR_SOME_INSTRUCTIONS)) != 0) {
        return ".text";
    }
    if (strcmp(seg, "__TEXT") == 0) {
        return ".rodata";
    }
    return ".data";
}

static int64_t read_field(const uint8_t *p, size_t width) {
    switch (width) {
    case 1:
        return (int8_t)p[0];
    case 2:
        return (int16_t)link_rd16(p);
    case 4:
        return (int32_t)link_rd32(p);
    case 8:
        return (int64_t)link_rd64(p);
    default:
        return 0;
    }
}

/* ---------------- Mach-O 32 MH_OBJECT 读取（ADR-0222 D4） ---------------- */

enum {
    MACHO_MAGIC_32 = 0xFEEDFACEu,
    MACHO_CPU_TYPE_I386 = 7,
    MACHO_CPU_SUBTYPE_I386_ALL = 3,
    MACHO_LC_SEGMENT = 0x1,
    MACHO_HEADER_LEN_32 = 28,
    MACHO_SEGMENT_CMD_LEN_32 = 56,
    MACHO_SECTION_LEN_32 = 68,
    MACHO_NLIST_LEN_32 = 12
};

static bool macho32_load_mem(const char *src, const uint8_t *data, size_t len,
                             LinkImage *img) {
    if (len < MACHO_HEADER_LEN_32) {
        diag_error_c("LK018", src, 0, "file is too small to be a Mach-O object");
        return false;
    }
    if (link_rd32(data + 4) != MACHO_CPU_TYPE_I386 ||
        link_rd32(data + 8) != MACHO_CPU_SUBTYPE_I386_ALL ||
        link_rd32(data + 12) != MACHO_FILETYPE_OBJECT) {
        diag_error_c("LK018", src, 0,
                     "unsupported Mach-O object (need i386 MH_OBJECT)");
        return false;
    }
    uint32_t ncmds = link_rd32(data + 16);
    uint32_t sizeofcmds = link_rd32(data + 20);
    if (ncmds > 4096 || !in_range(MACHO_HEADER_LEN_32, sizeofcmds, len)) {
        diag_error_c("LK018", src, 0, "load commands are out of range");
        return false;
    }

    size_t total_sections = 0;
    size_t off = MACHO_HEADER_LEN_32;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (!in_range(off, 8, len)) {
            diag_error_c("LK018", src, 0, "truncated load command");
            return false;
        }
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmdsize < 8 || !in_range(off, cmdsize, len)) {
            diag_error_c("LK018", src, 0, "invalid load command size");
            return false;
        }
        if (cmd == MACHO_LC_SEGMENT) {
            if (cmdsize < MACHO_SEGMENT_CMD_LEN_32) {
                diag_error_c("LK018", src, 0, "short LC_SEGMENT");
                return false;
            }
            uint32_t nsects = link_rd32(data + off + 48);
            if ((uint64_t)nsects * MACHO_SECTION_LEN_32 >
                (uint64_t)cmdsize - MACHO_SEGMENT_CMD_LEN_32) {
                diag_error_c("LK018", src, 0, "section table is out of range");
                return false;
            }
            total_sections += nsects;
        }
        off += cmdsize;
    }
    if (total_sections > 65535) {
        diag_error_c("LK018", src, 0, "too many sections");
        return false;
    }
    size_t nsec = total_sections;

    MachSecMap *map =
        (MachSecMap *)tatum_xmalloc((nsec ? nsec : 1) * sizeof *map);
    memset(map, 0, (nsec ? nsec : 1) * sizeof *map);
    for (size_t i = 0; i < nsec; i++) {
        map[i].out = -1;
    }

    size_t sec_index = 0;
    off = MACHO_HEADER_LEN_32;
    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                diag_error_c("LK018", src, 0, "short LC_SYMTAB");
                free(map);
                return false;
            }
            symoff = link_rd32(data + off + 8);
            nsyms = link_rd32(data + off + 12);
            stroff = link_rd32(data + off + 16);
            strsize = link_rd32(data + off + 20);
            have_symtab = true;
        } else if (cmd == MACHO_LC_SEGMENT) {
            uint32_t nsects = link_rd32(data + off + 48);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN_32;
            for (uint32_t s = 0; s < nsects; s++, sec_index++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN_32;
                char sect[17], seg[17];
                name_copy(sect, p + 0);
                name_copy(seg, p + 16);
                uint32_t addr = link_rd32(p + 32);
                uint32_t size = link_rd32(p + 36);
                uint32_t fileoff = link_rd32(p + 40);
                uint32_t align_log2 = link_rd32(p + 44);
                uint32_t flags = link_rd32(p + 56);
                bool bss = (flags & 0xFF) == MACHO_S_ZEROFILL;
                map[sec_index].addr = addr;
                map[sec_index].size = size;
                if (is_debug_section(seg, sect, flags)) {
                    continue;
                }
                if (!bss && !in_range(fileoff, size, len)) {
                    diag_error_c("LK018", src, 0,
                                 "section '%s' is out of range", sect);
                    free(map);
                    return false;
                }
                uint32_t align = align_log2 < 31 ? (1u << align_log2) : 1u;
                if (align == 0) {
                    align = 1;
                }
                const char *canon = macho_canon(seg, sect, flags);
                int out = link_section_find_or_add(img, canon, 0, align, bss);
                if (out < 0) {
                    free(map);
                    return false;
                }
                uint64_t base = link_align_up((uint32_t)img->secs[out].size,
                                              align);
                if (!link_section_append(img, out,
                                         bss ? NULL : data + fileoff, size,
                                         align)) {
                    diag_error_c("LK018", src, 0, "cannot merge section '%s'",
                                 sect);
                    free(map);
                    return false;
                }
                map[sec_index].out = out;
                map[sec_index].base = base;
            }
        }
        off += cmdsize;
    }

    if (!have_symtab) {
        diag_error_c("LK018", src, 0, "missing LC_SYMTAB");
        free(map);
        return false;
    }
    if (!in_range(symoff, (size_t)nsyms * MACHO_NLIST_LEN_32, len) ||
        !in_range(stroff, strsize, len)) {
        diag_error_c("LK018", src, 0, "symbol table is out of range");
        free(map);
        return false;
    }

    char **sym_names =
        (char **)tatum_xmalloc((nsyms ? nsyms : 1) * sizeof *sym_names);
    memset(sym_names, 0, (nsyms ? nsyms : 1) * sizeof *sym_names);
    unsigned obj_index = img->n_inputs;
    const uint8_t *strtab = data + stroff;

    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *se = data + symoff + (size_t)i * MACHO_NLIST_LEN_32;
        uint32_t strx = link_rd32(se + 0);
        unsigned ntype = se[4];
        unsigned nsect = se[5];
        uint16_t ndesc = link_rd16(se + 6);
        uint32_t value = link_rd32(se + 8);
        if (ntype & MACHO_N_STAB) {
            continue;
        }
        const char *sname = macho_str(strtab, strx, strsize);
        if (!sname) {
            continue;
        }
        unsigned type = ntype & MACHO_N_TYPE;
        bool ext = (ntype & MACHO_N_EXT) != 0;
        bool weak_ref = (ndesc & MACHO_N_WEAK_REF) != 0;
        bool weak_def = (ndesc & MACHO_N_WEAK_DEF) != 0;
        char *key = NULL;
        int idx = -1;
        int bind = ext ? 1 : 0;

        if (type == MACHO_N_UNDF) {
            if (!sname[0]) {
                continue;
            }
            if (value == 0) {
                if (weak_ref) {
                    bind = 2;
                }
                key = bind == 0 ? link_sym_local_name(obj_index, i)
                                : str_dup(sname);
                idx = link_sym_add(img, key, -1, 0, bind, false);
            } else {
                uint32_t align_log2 = (uint32_t)((ndesc >> 8) & 0xF);
                uint32_t align = align_log2 < 31 ? (1u << align_log2) : 1u;
                if (align == 0) {
                    align = 1;
                }
                int bss = link_section_find_or_add(img, ".bss", 0, align, true);
                uint64_t base = link_align_up((uint32_t)img->secs[bss].size,
                                              align);
                if (!link_section_append(img, bss, NULL, value, align)) {
                    diag_error_c("LK018", src, 0,
                                 "common symbol '%s' is too large", sname);
                    goto fail;
                }
                key = ext ? str_dup(sname)
                          : link_sym_local_name(obj_index, i);
                idx = link_sym_add(img, key, bss, base, weak_def ? 2 : bind,
                                   !weak_def);
            }
        } else if (type == MACHO_N_ABS) {
            key = ext ? str_dup(sname) : link_sym_local_name(obj_index, i);
            idx = link_sym_add(img, key, -2, value, weak_def ? 2 : bind,
                               !weak_def);
        } else if (type == MACHO_N_SECT) {
            if (nsect == 0 || nsect - 1 >= nsec ||
                map[nsect - 1].out < 0) {
                continue;
            }
            if (value < map[nsect - 1].addr ||
                value - map[nsect - 1].addr > map[nsect - 1].size) {
                diag_error_c("LK018", src, 0,
                             "symbol '%s' is outside its section", sname);
                goto fail;
            }
            uint64_t at = map[nsect - 1].base +
                          (value - map[nsect - 1].addr);
            key = ext ? str_dup(sname) : link_sym_local_name(obj_index, i);
            idx = link_sym_add(img, key, map[nsect - 1].out, at,
                               weak_def ? 2 : bind, !weak_def);
        } else {
            continue;
        }
        if (idx < 0) {
            free(key);
            goto fail;
        }
        sym_names[i] = key;
    }

    sec_index = 0;
    off = MACHO_HEADER_LEN_32;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SEGMENT) {
            uint32_t nsects = link_rd32(data + off + 48);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN_32;
            for (uint32_t s = 0; s < nsects; s++, sec_index++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN_32;
                uint32_t reloff = link_rd32(p + 48);
                uint32_t nreloc = link_rd32(p + 52);
                if (nreloc == 0 || map[sec_index].out < 0) {
                    continue;
                }
                if (!in_range(reloff, (size_t)nreloc * MACHO_RELOC_LEN,
                              len)) {
                    diag_error_c("LK021", src, 0,
                                 "relocation table is out of range");
                    goto fail;
                }
                LinkOutSection *out = &img->secs[map[sec_index].out];
                for (uint32_t r = 0; r < nreloc; r++) {
                    const uint8_t *re =
                        data + reloff + (size_t)r * MACHO_RELOC_LEN;
                    int32_t raddr = (int32_t)link_rd32(re + 0);
                    uint32_t word = link_rd32(re + 4);
                    uint32_t symnum = word & 0xFFFFFFu;
                    bool pcrel = ((word >> 24) & 1u) != 0;
                    unsigned length = (word >> 25) & 3u;
                    bool ext = ((word >> 27) & 1u) != 0;
                    unsigned rtype = (word >> 28) & 0xFu;
                    size_t width = (size_t)1 << length;
                    LinkRelocKind kind;
                    if (rtype != 0) {
                        diag_error_c("LK021", src, 0,
                                     "unsupported Mach-O relocation type %u",
                                     rtype);
                        goto fail;
                    }
                    if (!pcrel && length == 2) {
                        kind = LINK_R_ADDR32;
                    } else if (!pcrel && length == 1) {
                        kind = LINK_R_ABS16;
                    } else if (!pcrel && length == 0) {
                        kind = LINK_R_ABS8;
                    } else if (pcrel && length == 2) {
                        kind = LINK_R_PC32;
                    } else {
                        diag_error_c("LK021", src, 0,
                                     "unsupported Mach-O relocation width");
                        goto fail;
                    }
                    if (raddr < 0 ||
                        (uint64_t)raddr + width > map[sec_index].size) {
                        diag_error_c("LK021", src, 0,
                                     "relocation offset is past section end");
                        goto fail;
                    }
                    uint64_t at = map[sec_index].base + (uint64_t)raddr;
                    if (out->bss || !out->data || at + width > out->size) {
                        diag_error_c("LK021", src, 0,
                                     "relocation field is not writable");
                        goto fail;
                    }
                    int64_t addend = read_field(out->data + at, width);
                    if (pcrel) {
                        addend -= 4;
                    }
                    char *sym = NULL;
                    int target_sec = -1;
                    if (ext) {
                        if (symnum >= nsyms || !sym_names[symnum]) {
                            diag_error_c("LK021", src, 0,
                                         "relocation references an invalid "
                                         "symbol");
                            goto fail;
                        }
                        sym = sym_names[symnum];
                    } else {
                        if (symnum == 0 || symnum - 1 >= nsec ||
                            map[symnum - 1].out < 0) {
                            diag_error_c("LK021", src, 0,
                                         "relocation references an unmapped "
                                         "section");
                            goto fail;
                        }
                        target_sec = map[symnum - 1].out;
                        addend += (int64_t)map[symnum - 1].base;
                    }
                    if (!link_reloc_add(img, map[sec_index].out, kind,
                                        (uint32_t)at, addend, sym,
                                        target_sec)) {
                        diag_error_c("LK021", src, 0,
                                     "cannot record relocation");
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
        }
        off += cmdsize;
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

bool link_macho_load_mem(const char *name, const uint8_t *data, size_t len,
                         LinkImage *img) {
    const char *src = name ? name : "tatum-link";
    if (!data || len < 4) {
        diag_error_c("LK018", src, 0, "not a Mach-O object");
        return false;
    }
    uint32_t magic = link_rd32(data);
    if (magic == MACHO_MAGIC_32) {
        if (img->bits == 0) {
            img->bits = 32;
        } else if (img->bits != 32) {
            diag_error_c("LK023", src, 0, "cannot mix 64-bit and 32-bit objects");
            return false;
        }
        return macho32_load_mem(src, data, len, img);
    }
    if (magic != MACHO_MAGIC_64 || len < MACHO_HEADER_LEN) {
        diag_error_c("LK018", src, 0, "not a Mach-O object");
        return false;
    }
    if (img->bits == 0) {
        img->bits = 64;
    } else if (img->bits != 64) {
        diag_error_c("LK023", src, 0, "cannot mix 64-bit and 32-bit objects");
        return false;
    }
    if (link_rd32(data + 4) != MACHO_CPU_TYPE_X86_64 ||
        link_rd32(data + 8) != MACHO_CPU_SUBTYPE_X86_64_ALL ||
        link_rd32(data + 12) != MACHO_FILETYPE_OBJECT) {
        diag_error_c("LK018", src, 0,
                     "unsupported Mach-O object (need x86-64 MH_OBJECT)");
        return false;
    }
    uint32_t ncmds = link_rd32(data + 16);
    uint32_t sizeofcmds = link_rd32(data + 20);
    if (ncmds > 4096 ||
        !in_range(MACHO_HEADER_LEN, sizeofcmds, len)) {
        diag_error_c("LK018", src, 0, "load commands are out of range");
        return false;
    }

    /* 1. 统计节数并记录每个 LC_SEGMENT_64 的节表位置。 */
    size_t nsec = 0;
    uint32_t total_sections = 0;
    size_t off = MACHO_HEADER_LEN;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (!in_range(off, 8, len)) {
            diag_error_c("LK018", src, 0, "truncated load command");
            return false;
        }
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmdsize < 8 || !in_range(off, cmdsize, len)) {
            diag_error_c("LK018", src, 0, "invalid load command size");
            return false;
        }
        if (cmd == MACHO_LC_SEGMENT_64) {
            if (cmdsize < MACHO_SEGMENT_CMD_LEN) {
                diag_error_c("LK018", src, 0, "short LC_SEGMENT_64");
                return false;
            }
            uint32_t nsects = link_rd32(data + off + 64);
            if ((uint64_t)nsects * MACHO_SECTION_LEN >
                (uint64_t)cmdsize - MACHO_SEGMENT_CMD_LEN) {
                diag_error_c("LK018", src, 0, "section table is out of range");
                return false;
            }
            total_sections += nsects;
        }
        off += cmdsize;
    }
    if (total_sections > 65535) {
        diag_error_c("LK018", src, 0, "too many sections");
        return false;
    }
    nsec = total_sections;

    MachSecMap *map =
        (MachSecMap *)tatum_xmalloc((nsec ? nsec : 1) * sizeof *map);
    memset(map, 0, (nsec ? nsec : 1) * sizeof *map);
    for (size_t i = 0; i < nsec; i++) {
        map[i].out = -1;
    }

    /* 2. 归并可加载节。 */
    size_t sec_index = 0;
    off = MACHO_HEADER_LEN;
    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                diag_error_c("LK018", src, 0, "short LC_SYMTAB");
                free(map);
                return false;
            }
            symoff = link_rd32(data + off + 8);
            nsyms = link_rd32(data + off + 12);
            stroff = link_rd32(data + off + 16);
            strsize = link_rd32(data + off + 20);
            have_symtab = true;
        } else if (cmd == MACHO_LC_SEGMENT_64) {
            uint32_t nsects = link_rd32(data + off + 64);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN;
            for (uint32_t s = 0; s < nsects; s++, sec_index++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN;
                char sect[17], seg[17];
                name_copy(sect, p + 0);
                name_copy(seg, p + 16);
                uint64_t addr = link_rd64(p + 32);
                uint64_t size = link_rd64(p + 40);
                uint32_t fileoff = link_rd32(p + 48);
                uint32_t align_log2 = link_rd32(p + 52);
                uint32_t flags = link_rd32(p + 64);
                bool bss = (flags & 0xFF) == MACHO_S_ZEROFILL;
                map[sec_index].addr = addr;
                map[sec_index].size = size;
                if (is_debug_section(seg, sect, flags)) {
                    continue;
                }
                if (size > 0xFFFFFFFFull) {
                    diag_error_c("LK018", src, 0, "section '%s' is too large",
                                 sect);
                    free(map);
                    return false;
                }
                if (!bss && !in_range(fileoff, (size_t)size, len)) {
                    diag_error_c("LK018", src, 0,
                                 "section '%s' is out of range", sect);
                    free(map);
                    return false;
                }
                uint32_t align = align_log2 < 31 ? (1u << align_log2) : 1u;
                if (align == 0) {
                    align = 1;
                }
                const char *canon = macho_canon(seg, sect, flags);
                int out = link_section_find_or_add(img, canon, 0, align, bss);
                if (out < 0) {
                    free(map);
                    return false;
                }
                uint64_t base = link_align_up((uint32_t)img->secs[out].size,
                                              align);
                if (!link_section_append(img, out,
                                         bss ? NULL : data + fileoff,
                                         (size_t)size, align)) {
                    diag_error_c("LK018", src, 0, "cannot merge section '%s'",
                                 sect);
                    free(map);
                    return false;
                }
                map[sec_index].out = out;
                map[sec_index].base = base;
            }
        }
        off += cmdsize;
    }

    if (!have_symtab) {
        diag_error_c("LK018", src, 0, "missing LC_SYMTAB");
        free(map);
        return false;
    }
    if (!in_range(symoff, (size_t)nsyms * MACHO_NLIST_LEN, len) ||
        !in_range(stroff, strsize, len)) {
        diag_error_c("LK018", src, 0, "symbol table is out of range");
        free(map);
        return false;
    }

    /* 3. 符号表。 */
    char **sym_names =
        (char **)tatum_xmalloc((nsyms ? nsyms : 1) * sizeof *sym_names);
    memset(sym_names, 0, (nsyms ? nsyms : 1) * sizeof *sym_names);
    unsigned obj_index = img->n_inputs;
    const uint8_t *strtab = data + stroff;

    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *se = data + symoff + (size_t)i * MACHO_NLIST_LEN;
        uint32_t strx = link_rd32(se + 0);
        unsigned ntype = se[4];
        unsigned nsect = se[5];
        uint16_t ndesc = link_rd16(se + 6);
        uint64_t value = link_rd64(se + 8);
        if (ntype & MACHO_N_STAB) {
            continue;
        }
        const char *sname = macho_str(strtab, strx, strsize);
        if (!sname) {
            continue;
        }
        unsigned type = ntype & MACHO_N_TYPE;
        bool ext = (ntype & MACHO_N_EXT) != 0;
        bool weak_ref = (ndesc & MACHO_N_WEAK_REF) != 0;
        bool weak_def = (ndesc & MACHO_N_WEAK_DEF) != 0;
        char *key = NULL;
        int idx = -1;
        int bind = ext ? 1 : 0;

        if (type == MACHO_N_UNDF) {
            if (!sname[0]) {
                continue;
            }
            if (value == 0) {
                if (weak_ref) {
                    bind = 2;
                }
                key = bind == 0 ? link_sym_local_name(obj_index, i)
                                : str_dup(sname);
                idx = link_sym_add(img, key, -1, 0, bind, false);
            } else {
                /* 公共符号：n_value 是大小，n_desc 高位是对齐的 log2。 */
                uint32_t align_log2 = (uint32_t)((ndesc >> 8) & 0xF);
                uint32_t align = align_log2 < 31 ? (1u << align_log2) : 1u;
                if (align == 0) {
                    align = 1;
                }
                if (value > 0xFFFFFFFFull) {
                    diag_error_c("LK018", src, 0,
                                 "common symbol '%s' is too large", sname);
                    goto fail;
                }
                int bss = link_section_find_or_add(img, ".bss", 0, align, true);
                uint64_t base = link_align_up((uint32_t)img->secs[bss].size,
                                              align);
                if (!link_section_append(img, bss, NULL, (size_t)value,
                                         align)) {
                    diag_error_c("LK018", src, 0,
                                 "common symbol '%s' is too large", sname);
                    goto fail;
                }
                key = ext ? str_dup(sname)
                          : link_sym_local_name(obj_index, i);
                idx = link_sym_add(img, key, bss, base, weak_def ? 2 : bind,
                                   !weak_def);
            }
        } else if (type == MACHO_N_ABS) {
            key = ext ? str_dup(sname) : link_sym_local_name(obj_index, i);
            idx = link_sym_add(img, key, -2, value, weak_def ? 2 : bind,
                               !weak_def);
        } else if (type == MACHO_N_SECT) {
            if (nsect == 0 || nsect - 1 >= nsec ||
                map[nsect - 1].out < 0) {
                continue; /* 调试节或非可加载节里的符号不参与链接 */
            }
            if (value < map[nsect - 1].addr ||
                value - map[nsect - 1].addr > map[nsect - 1].size) {
                diag_error_c("LK018", src, 0,
                             "symbol '%s' is outside its section", sname);
                goto fail;
            }
            uint64_t at = map[nsect - 1].base +
                          (value - map[nsect - 1].addr);
            key = ext ? str_dup(sname) : link_sym_local_name(obj_index, i);
            idx = link_sym_add(img, key, map[nsect - 1].out, at,
                               weak_def ? 2 : bind, !weak_def);
        } else {
            continue; /* N_INDR 等对象内不出现 */
        }
        if (idx < 0) {
            free(key);
            goto fail;
        }
        sym_names[i] = key;
    }

    /* 4. 重定位表。 */
    sec_index = 0;
    off = MACHO_HEADER_LEN;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SEGMENT_64) {
            uint32_t nsects = link_rd32(data + off + 64);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN;
            for (uint32_t s = 0; s < nsects; s++, sec_index++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN;
                uint32_t reloff = link_rd32(p + 56);
                uint32_t nreloc = link_rd32(p + 60);
                if (nreloc == 0 || map[sec_index].out < 0) {
                    continue;
                }
                if (!in_range(reloff, (size_t)nreloc * MACHO_RELOC_LEN,
                              len)) {
                    diag_error_c("LK021", src, 0,
                                 "relocation table is out of range");
                    goto fail;
                }
                LinkOutSection *out = &img->secs[map[sec_index].out];
                for (uint32_t r = 0; r < nreloc; r++) {
                    const uint8_t *re =
                        data + reloff + (size_t)r * MACHO_RELOC_LEN;
                    int32_t raddr = (int32_t)link_rd32(re + 0);
                    uint32_t word = link_rd32(re + 4);
                    uint32_t symnum = word & 0xFFFFFFu;
                    bool pcrel = ((word >> 24) & 1u) != 0;
                    unsigned length = (word >> 25) & 3u;
                    bool ext = ((word >> 27) & 1u) != 0;
                    unsigned rtype = (word >> 28) & 0xFu;
                    size_t width = (size_t)1 << length;
                    LinkRelocKind kind;
                    if (rtype == MACHO_X86_64_RELOC_UNSIGNED && !pcrel &&
                        length == 3) {
                        kind = LINK_R_ADDR64;
                    } else if ((rtype == MACHO_X86_64_RELOC_SIGNED ||
                                rtype == MACHO_X86_64_RELOC_BRANCH) &&
                               pcrel && length == 2) {
                        kind = LINK_R_PC32;
                    } else {
                        diag_error_c("LK021", src, 0,
                                     "unsupported Mach-O relocation type %u",
                                     rtype);
                        goto fail;
                    }
                    if (raddr < 0 ||
                        (uint64_t)raddr + width > map[sec_index].size) {
                        diag_error_c("LK021", src, 0,
                                     "relocation offset is past section end");
                        goto fail;
                    }
                    uint64_t at = map[sec_index].base + (uint64_t)raddr;
                    if (out->bss || !out->data || at + width > out->size) {
                        diag_error_c("LK021", src, 0,
                                     "relocation field is not writable");
                        goto fail;
                    }
                    int64_t addend = read_field(out->data + at, width);
                    if (pcrel) {
                        addend -= 4;
                    }
                    char *sym = NULL;
                    int target_sec = -1;
                    if (ext) {
                        if (symnum >= nsyms || !sym_names[symnum]) {
                            diag_error_c("LK021", src, 0,
                                         "relocation references an invalid "
                                         "symbol");
                            goto fail;
                        }
                        sym = sym_names[symnum];
                    } else {
                        if (symnum == 0 || symnum - 1 >= nsec ||
                            map[symnum - 1].out < 0) {
                            diag_error_c("LK021", src, 0,
                                         "relocation references an unmapped "
                                         "section");
                            goto fail;
                        }
                        target_sec = map[symnum - 1].out;
                        addend += (int64_t)map[symnum - 1].base;
                    }
                    if (!link_reloc_add(img, map[sec_index].out, kind,
                                        (uint32_t)at, addend, sym,
                                        target_sec)) {
                        diag_error_c("LK021", src, 0,
                                     "cannot record relocation");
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
        }
        off += cmdsize;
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

bool link_macho_load_file(const char *path, LinkImage *img) {
    FILE *f = fopen(path, "rb");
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
    bool ok = link_macho_load_mem(path, buf, got, img);
    free(buf);
    return ok;
}
