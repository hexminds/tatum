#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_macho_dyn.c：Mach-O 动态库导出与导入桩（ADR-0221 D3）。
 *
 * 导出按名线性扫描 LC_SYMTAB 的全部 nlist；N_INDR（libSystem 一类
 * reexport 桩）视作可导入函数。导入只支持函数：生成 6 字节 __stubs
 * 桩与 8 字节 __got 槽，采用立即绑定。 */

enum {
    MACHO_MAGIC_64 = 0xFEEDFACFu,
    MACHO_CPU_TYPE_X86_64 = 0x01000007,
    MACHO_FILETYPE_DYLIB = 6,
    MACHO_FILETYPE_DYLIB_STUB = 9,
    MACHO_LC_SEGMENT_64 = 0x19,
    MACHO_LC_SYMTAB = 0x02,
    MACHO_LC_ID_DYLIB = 0x0D,
    MACHO_SEGMENT_CMD_LEN = 72,
    MACHO_SECTION_LEN = 80,
    MACHO_NLIST_LEN = 16,
    MACHO_S_ATTR_SOME_INSTRUCTIONS = 0x00000400,
    MACHO_S_ATTR_PURE_INSTRUCTIONS = 0x80000000u,
    MACHO_N_STAB = 0xE0,
    MACHO_N_PEXT = 0x10,
    MACHO_N_TYPE = 0x0E,
    MACHO_N_EXT = 0x01,
    MACHO_N_UNDF = 0x00,
    MACHO_N_ABS = 0x02,
    MACHO_N_INDR = 0x0A,
    MACHO_N_SECT = 0x0E,
    MACHO_N_PBUD = 0x0C
};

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

static bool lib_add_export(LinkMachLib *lib, const char *name, int type) {
    if (lib->n_exports == lib->cap_exports) {
        size_t cap = lib->cap_exports ? lib->cap_exports * 2 : 64;
        lib->exports = (char **)tatum_xrealloc(
            lib->exports, cap * sizeof *lib->exports);
        lib->types = (int *)tatum_xrealloc(lib->types,
                                           cap * sizeof *lib->types);
        lib->cap_exports = cap;
    }
    lib->exports[lib->n_exports] = str_dup(name);
    lib->types[lib->n_exports] = type;
    lib->n_exports++;
    return true;
}

/* ---------------- Mach-O 32 dylib 导出读取（ADR-0222 D4） ---------------- */

enum {
    MACHO_MAGIC_32 = 0xFEEDFACEu,
    MACHO_CPU_TYPE_I386 = 7,
    MACHO_LC_SEGMENT = 0x1,
    MACHO_HEADER_LEN_32 = 28,
    MACHO_SEGMENT_CMD_LEN_32 = 56,
    MACHO_SECTION_LEN_32 = 68,
    MACHO_NLIST_LEN_32 = 12
};

static bool macho32_lib_load(const char *name, const uint8_t *data, size_t len,
                             LinkMachLib *out) {
    (void)name;
    if (link_rd32(data + 4) != MACHO_CPU_TYPE_I386 ||
        (link_rd32(data + 12) != MACHO_FILETYPE_DYLIB &&
         link_rd32(data + 12) != MACHO_FILETYPE_DYLIB_STUB)) {
        diag_error_c("LK019", out->name, 0,
                     "unsupported dynamic library (need i386 MH_DYLIB)");
        return false;
    }
    uint32_t ncmds = link_rd32(data + 16);
    uint32_t sizeofcmds = link_rd32(data + 20);
    if (ncmds > 4096 || !in_range(MACHO_HEADER_LEN_32, sizeofcmds, len)) {
        diag_error_c("LK019", out->name, 0, "load commands are out of range");
        return false;
    }
    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    size_t total_sections = 0;
    size_t off = MACHO_HEADER_LEN_32;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (!in_range(off, 8, len)) {
            diag_error_c("LK019", out->name, 0, "truncated load command");
            return false;
        }
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmdsize < 8 || !in_range(off, cmdsize, len)) {
            diag_error_c("LK019", out->name, 0, "invalid load command size");
            return false;
        }
        if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                diag_error_c("LK019", out->name, 0, "short LC_SYMTAB");
                return false;
            }
            symoff = link_rd32(data + off + 8);
            nsyms = link_rd32(data + off + 12);
            stroff = link_rd32(data + off + 16);
            strsize = link_rd32(data + off + 20);
            have_symtab = true;
        } else if (cmd == MACHO_LC_SEGMENT) {
            if (cmdsize < MACHO_SEGMENT_CMD_LEN_32) {
                diag_error_c("LK019", out->name, 0, "short LC_SEGMENT");
                return false;
            }
            uint32_t nsects = link_rd32(data + off + 48);
            if ((uint64_t)nsects * MACHO_SECTION_LEN_32 >
                (uint64_t)cmdsize - MACHO_SEGMENT_CMD_LEN_32) {
                diag_error_c("LK019", out->name, 0,
                             "section table is out of range");
                return false;
            }
            total_sections += nsects;
        } else if (cmd == MACHO_LC_ID_DYLIB) {
            if (cmdsize >= 24) {
                uint32_t noff = link_rd32(data + off + 8);
                const char *inst = macho_str(data + off, noff, cmdsize);
                if (inst && inst[0]) {
                    free(out->name);
                    out->name = str_dup(inst);
                }
            }
        }
        off += cmdsize;
    }
    if (!have_symtab) {
        diag_error_c("LK019", out->name, 0, "missing LC_SYMTAB");
        return false;
    }
    if (!in_range(symoff, (size_t)nsyms * MACHO_NLIST_LEN_32, len) ||
        !in_range(stroff, strsize, len)) {
        diag_error_c("LK019", out->name, 0, "symbol table is out of range");
        return false;
    }

    bool *code = (bool *)tatum_xmalloc(
        (total_sections ? total_sections : 1) * sizeof *code);
    memset(code, 0, (total_sections ? total_sections : 1) * sizeof *code);
    size_t si = 0;
    off = MACHO_HEADER_LEN_32;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SEGMENT) {
            uint32_t nsects = link_rd32(data + off + 48);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN_32;
            for (uint32_t s = 0; s < nsects; s++, si++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN_32;
                char sect[17], seg[17];
                memcpy(sect, p + 0, 16);
                sect[16] = '\0';
                memcpy(seg, p + 16, 16);
                seg[16] = '\0';
                uint32_t flags = link_rd32(p + 56);
                bool is_code =
                    (flags & (MACHO_S_ATTR_PURE_INSTRUCTIONS |
                              MACHO_S_ATTR_SOME_INSTRUCTIONS)) != 0 ||
                    (strcmp(seg, "__TEXT") == 0 &&
                     (strcmp(sect, "__text") == 0 ||
                      strcmp(sect, "__stubs") == 0 ||
                      strcmp(sect, "__stub_helper") == 0));
                code[si] = is_code;
            }
        }
        off += cmdsize;
    }

    const uint8_t *strtab = data + stroff;
    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *se = data + symoff + (size_t)i * MACHO_NLIST_LEN_32;
        uint32_t strx = link_rd32(se + 0);
        unsigned ntype = se[4];
        unsigned nsect = se[5];
        if (ntype & MACHO_N_STAB) {
            continue;
        }
        if (!(ntype & MACHO_N_EXT) || (ntype & MACHO_N_PEXT)) {
            continue;
        }
        unsigned type = ntype & MACHO_N_TYPE;
        if (type == MACHO_N_UNDF || type == MACHO_N_PBUD) {
            continue;
        }
        const char *sname = macho_str(strtab, strx, strsize);
        if (!sname || !sname[0]) {
            continue;
        }
        int kind;
        if (type == MACHO_N_INDR) {
            kind = 2;
        } else if (type == MACHO_N_ABS) {
            kind = 1;
        } else if (type == MACHO_N_SECT) {
            kind = (nsect >= 1 && nsect <= total_sections && code[nsect - 1])
                       ? 2
                       : 1;
        } else {
            continue;
        }
        lib_add_export(out, sname, kind);
    }
    free(code);
    return true;
}

bool link_macho_lib_load_mem(const char *name, const uint8_t *data, size_t len,
                             LinkMachLib *out) {
    memset(out, 0, sizeof *out);
    out->name = str_dup(name ? name : "");
    if (data && len >= 28 && link_rd32(data) == MACHO_MAGIC_32) {
        return macho32_lib_load(name, data, len, out);
    }
    if (!data || len < 32 || link_rd32(data) != MACHO_MAGIC_64) {
        diag_error_c("LK019", out->name, 0, "not a Mach-O dynamic library");
        return false;
    }
    uint32_t filetype = link_rd32(data + 12);
    if (link_rd32(data + 4) != MACHO_CPU_TYPE_X86_64 ||
        (filetype != MACHO_FILETYPE_DYLIB &&
         filetype != MACHO_FILETYPE_DYLIB_STUB)) {
        diag_error_c("LK019", out->name, 0,
                     "unsupported dynamic library (need x86-64 MH_DYLIB)");
        return false;
    }
    uint32_t ncmds = link_rd32(data + 16);
    uint32_t sizeofcmds = link_rd32(data + 20);
    if (ncmds > 4096 || !in_range(32, sizeofcmds, len)) {
        diag_error_c("LK019", out->name, 0, "load commands are out of range");
        return false;
    }

    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    size_t total_sections = 0;
    size_t off = 32;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (!in_range(off, 8, len)) {
            diag_error_c("LK019", out->name, 0, "truncated load command");
            return false;
        }
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmdsize < 8 || !in_range(off, cmdsize, len)) {
            diag_error_c("LK019", out->name, 0, "invalid load command size");
            return false;
        }
        if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                diag_error_c("LK019", out->name, 0, "short LC_SYMTAB");
                return false;
            }
            symoff = link_rd32(data + off + 8);
            nsyms = link_rd32(data + off + 12);
            stroff = link_rd32(data + off + 16);
            strsize = link_rd32(data + off + 20);
            have_symtab = true;
        } else if (cmd == MACHO_LC_SEGMENT_64) {
            if (cmdsize < MACHO_SEGMENT_CMD_LEN) {
                diag_error_c("LK019", out->name, 0, "short LC_SEGMENT_64");
                return false;
            }
            uint32_t nsects = link_rd32(data + off + 64);
            if ((uint64_t)nsects * MACHO_SECTION_LEN >
                (uint64_t)cmdsize - MACHO_SEGMENT_CMD_LEN) {
                diag_error_c("LK019", out->name, 0,
                             "section table is out of range");
                return false;
            }
            total_sections += nsects;
        } else if (cmd == MACHO_LC_ID_DYLIB) {
            if (cmdsize >= 24) {
                uint32_t noff = link_rd32(data + off + 8);
                const char *inst = macho_str(data + off, noff, cmdsize);
                if (inst && inst[0]) {
                    free(out->name);
                    out->name = str_dup(inst);
                }
            }
        }
        off += cmdsize;
    }

    if (!have_symtab) {
        diag_error_c("LK019", out->name, 0, "missing LC_SYMTAB");
        return false;
    }
    if (!in_range(symoff, (size_t)nsyms * MACHO_NLIST_LEN, len) ||
        !in_range(stroff, strsize, len)) {
        diag_error_c("LK019", out->name, 0, "symbol table is out of range");
        return false;
    }

    /* 节号 → 是否代码节。节号是加载命令里节出现的顺序（1 基）。 */
    bool *code = (bool *)tatum_xmalloc(
        (total_sections ? total_sections : 1) * sizeof *code);
    memset(code, 0, (total_sections ? total_sections : 1) * sizeof *code);
    size_t si = 0;
    off = 32;
    for (uint32_t c = 0; c < ncmds; c++) {
        uint32_t cmd = link_rd32(data + off);
        uint32_t cmdsize = link_rd32(data + off + 4);
        if (cmd == MACHO_LC_SEGMENT_64) {
            uint32_t nsects = link_rd32(data + off + 64);
            const uint8_t *sh = data + off + MACHO_SEGMENT_CMD_LEN;
            for (uint32_t s = 0; s < nsects; s++, si++) {
                const uint8_t *p = sh + (size_t)s * MACHO_SECTION_LEN;
                char sect[17], seg[17];
                memcpy(sect, p + 0, 16);
                sect[16] = '\0';
                memcpy(seg, p + 16, 16);
                seg[16] = '\0';
                uint32_t flags = link_rd32(p + 64);
                bool is_code =
                    (flags & (MACHO_S_ATTR_PURE_INSTRUCTIONS |
                              MACHO_S_ATTR_SOME_INSTRUCTIONS)) != 0 ||
                    (strcmp(seg, "__TEXT") == 0 &&
                     (strcmp(sect, "__text") == 0 ||
                      strcmp(sect, "__stubs") == 0 ||
                      strcmp(sect, "__stub_helper") == 0));
                code[si] = is_code;
            }
        }
        off += cmdsize;
    }

    const uint8_t *strtab = data + stroff;
    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *se = data + symoff + (size_t)i * MACHO_NLIST_LEN;
        uint32_t strx = link_rd32(se + 0);
        unsigned ntype = se[4];
        unsigned nsect = se[5];
        if (ntype & MACHO_N_STAB) {
            continue;
        }
        if (!(ntype & MACHO_N_EXT) || (ntype & MACHO_N_PEXT)) {
            continue;
        }
        unsigned type = ntype & MACHO_N_TYPE;
        if (type == MACHO_N_UNDF || type == MACHO_N_PBUD) {
            continue;
        }
        const char *sname = macho_str(strtab, strx, strsize);
        if (!sname || !sname[0]) {
            continue;
        }
        int kind;
        if (type == MACHO_N_INDR) {
            kind = 2; /* reexport 桩：按函数处理（ADR-0221 D3 的 libSystem） */
        } else if (type == MACHO_N_ABS) {
            kind = 1;
        } else if (type == MACHO_N_SECT) {
            kind = (nsect >= 1 && nsect <= total_sections && code[nsect - 1])
                       ? 2
                       : 1;
        } else {
            continue;
        }
        lib_add_export(out, sname, kind);
    }
    free(code);
    return true;
}

bool link_macho_lib_load_file(const char *path, const char *name,
                              LinkMachLib *out) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK019", path, 0, "cannot open dynamic library");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK019", path, 0, "cannot seek dynamic library");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK019", path, 0, "cannot size dynamic library");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK019", path, 0, "cannot read dynamic library");
        return false;
    }
    bool ok = link_macho_lib_load_mem(name ? name : path, buf, got, out);
    if (ok) {
        out->path = str_dup(path);
    }
    free(buf);
    return ok;
}

void link_macho_lib_free(LinkMachLib *lib) {
    if (!lib) {
        return;
    }
    free(lib->path);
    free(lib->name);
    for (size_t i = 0; i < lib->n_exports; i++) {
        free(lib->exports[i]);
    }
    free(lib->exports);
    free(lib->types);
    memset(lib, 0, sizeof *lib);
}

bool link_macho_lib_has(const LinkMachLib *lib, const char *sym, int *type) {
    if (!lib || !sym) {
        return false;
    }
    for (size_t i = 0; i < lib->n_exports; i++) {
        if (strcmp(lib->exports[i], sym) == 0) {
            if (type) {
                *type = lib->types[i];
            }
            return true;
        }
    }
    return false;
}

bool link_macho_imports_resolve(LinkImage *img, LinkMachLib *libs,
                                size_t n_libs) {
    int stubs = -1;
    int got = -1;
    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (s->sec != -1 || !s->used) {
            continue;
        }
        size_t hit = 0;
        bool found = false;
        int type = 0;
        for (size_t d = 0; d < n_libs; d++) {
            if (link_macho_lib_has(&libs[d], s->name, &type)) {
                hit = d;
                found = true;
                break;
            }
        }
        if (!found) {
            diag_error_c(n_libs > 0 ? "LK020" : "LK005", "tatum-link", 0,
                         "undefined symbol '%s'", s->name);
            return false;
        }
        if (type == 1 || type == 3) {
            diag_error_c("LK017", libs[hit].name, 0,
                         "data or TLS symbol '%s' cannot be imported",
                         s->name);
            return false;
        }
        if (stubs < 0) {
            stubs = link_section_find_or_add(img, ".stubs", 0, 2, false);
            if (stubs < 0) {
                return false;
            }
        }
        size_t slot = img->bits == 32 ? 4 : 8;
        if (got < 0) {
            got = link_section_find_or_add(img, ".got", 0, (uint32_t)slot,
                                           false);
            if (got < 0) {
                return false;
            }
        }
        uint32_t thunk = link_align_up((uint32_t)img->secs[stubs].size, 2);
        const uint8_t stub[6] = {0xFF, 0x25, 0, 0, 0, 0};
        if (!link_section_append(img, stubs, stub, sizeof stub, 2)) {
            diag_error_c("LK022", "tatum-link", 0, "cannot grow __stubs");
            return false;
        }
        uint32_t slot_off =
            link_align_up((uint32_t)img->secs[got].size, (uint32_t)slot);
        if (!link_section_append(img, got, NULL, slot, (uint32_t)slot)) {
            diag_error_c("LK022", "tatum-link", 0, "cannot grow __got");
            return false;
        }
        if (img->n_imports == img->cap_imports) {
            size_t cap = img->cap_imports ? img->cap_imports * 2 : 16;
            img->imports = (LinkImport *)tatum_xrealloc(
                img->imports, cap * sizeof *img->imports);
            memset(img->imports + img->cap_imports, 0,
                   (cap - img->cap_imports) * sizeof *img->imports);
            img->cap_imports = cap;
        }
        LinkImport *imp = &img->imports[img->n_imports];
        memset(imp, 0, sizeof *imp);
        imp->dll = str_dup(libs[hit].name);
        imp->name = str_dup(s->name);
        imp->thunk_off = thunk;
        imp->iat_off = slot_off;
        img->n_imports++;
        s->sec = stubs;
        s->off = thunk;
        link_image_add_needed(img, libs[hit].name);
    }
    return true;
}
