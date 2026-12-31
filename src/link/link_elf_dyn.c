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

/* link_elf_dyn.c：ELF64 ET_DYN 导出表读取与 PLT 导入（ADR-0220）。
 *
 * 有节头时优先读 SHT_DYNSYM；缺节头时经 PT_DYNAMIC 定位 .symtab/.strtab，
 * 用 DT_HASH 或 DT_GNU_HASH 求符号数量。只按名线性查导出，不实现哈希。 */

enum {
    ELF_SHT_DYNSYM = 11,
    ELF_STB_GLOBAL = 1,
    ELF_STB_WEAK = 2,
    ELF_STT_OBJECT = 1,
    ELF_STT_SECTION = 3,
    ELF_STT_FILE = 4,
    ELF_STT_TLS = 6,
    ELF_SHN_UNDEF = 0,
    ELF_SHF_WRITE = 0x1,
    ELF_SHF_ALLOC = 0x2,
    ELF_SHF_EXECINSTR = 0x4,
    ELF_PT_LOAD = 1,
    ELF_PT_DYNAMIC = 2,
    ELF_DT_NULL = 0,
    ELF_DT_NEEDED = 1,
    ELF_DT_PLTRELSZ = 2,
    ELF_DT_PLTGOT = 3,
    ELF_DT_HASH = 4,
    ELF_DT_STRTAB = 5,
    ELF_DT_SYMTAB = 6,
    ELF_DT_RELA = 7,
    ELF_DT_RELASZ = 8,
    ELF_DT_RELAENT = 9,
    ELF_DT_STRSZ = 10,
    ELF_DT_SYMENT = 11,
    ELF_DT_SONAME = 14,
    ELF_DT_PLTREL = 20,
    ELF_DT_JMPREL = 23,
    ELF_DT_BIND_NOW = 24,
    ELF_DT_FLAGS = 30,
    ELF_DT_GNU_HASH = 0x6FFFFEF5
};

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

typedef struct {
    uint64_t offset;
    uint64_t vaddr;
    uint64_t filesz;
    uint64_t memsz;
} ElfSeg;

static bool vaddr_to_off(const ElfSeg *segs, size_t n, uint64_t va, uint64_t *out) {
    for (size_t i = 0; i < n; i++) {
        if (va >= segs[i].vaddr && va < segs[i].vaddr + segs[i].filesz) {
            *out = segs[i].offset + (va - segs[i].vaddr);
            return true;
        }
    }
    return false;
}

static bool lib_add_export(LinkElfLib *lib, const char *name, int type) {
    if (lib->n_exports == lib->cap_exports) {
        size_t cap = lib->cap_exports ? lib->cap_exports * 2 : 64;
        lib->exports = (char **)tatum_xrealloc(lib->exports, cap * sizeof *lib->exports);
        lib->types = (int *)tatum_xrealloc(lib->types, cap * sizeof *lib->types);
        lib->cap_exports = cap;
    }
    lib->exports[lib->n_exports] = str_dup(name);
    lib->types[lib->n_exports] = type;
    lib->n_exports++;
    return true;
}

static void lib_add_syms(LinkElfLib *lib, const uint8_t *data, uint64_t sym_off, uint64_t count,
                         const uint8_t *dynstr, size_t str_size) {
    for (uint64_t i = 1; i < count; i++) {
        const uint8_t *se = data + sym_off + (size_t)i * 24;
        unsigned info = se[4];
        unsigned bind = info >> 4;
        unsigned type = info & 0xF;
        uint16_t shndx = link_rd16(se + 6);
        if ((bind != ELF_STB_GLOBAL && bind != ELF_STB_WEAK) || shndx == ELF_SHN_UNDEF ||
            type == ELF_STT_SECTION || type == ELF_STT_FILE) {
            continue;
        }
        const char *nm = elf_str(dynstr, link_rd32(se + 0), str_size);
        if (!nm || !nm[0]) {
            continue;
        }
        lib_add_export(lib, nm, type == ELF_STT_OBJECT ? 1 : type == ELF_STT_TLS ? 3 : 2);
    }
}

/* 从 PT_DYNAMIC 的标签里取 SONAME；dyn_off 是 .dynamic 的文件偏移。 */
static const char *dyn_soname(const uint8_t *data, uint64_t dyn_off, uint64_t dyn_size,
                              const uint8_t *dynstr, size_t str_size) {
    for (uint64_t p = 0; p + 16 <= dyn_size; p += 16) {
        uint64_t tag = link_rd64(data + dyn_off + p);
        uint64_t val = link_rd64(data + dyn_off + p + 8);
        if (tag == ELF_DT_NULL) {
            break;
        }
        if (tag == ELF_DT_SONAME) {
            return elf_str(dynstr, (size_t)val, str_size);
        }
    }
    return NULL;
}

static bool gnu_hash_count(const uint8_t *data, size_t len, uint64_t off, uint32_t *out) {
    if (!in_range((size_t)off, 16, len)) {
        return false;
    }
    uint32_t nbuckets = link_rd32(data + off);
    uint32_t symoffset = link_rd32(data + off + 4);
    uint32_t bloom_size = link_rd32(data + off + 8);
    if (bloom_size > 1u << 24 || nbuckets > 1u << 24) {
        return false;
    }
    uint64_t buckets = off + 16 + (uint64_t)bloom_size * 8;
    if (!in_range((size_t)buckets, (size_t)nbuckets * 4, len)) {
        return false;
    }
    uint32_t max_bucket = 0;
    for (uint32_t i = 0; i < nbuckets; i++) {
        uint32_t b = link_rd32(data + buckets + (size_t)i * 4);
        if (b > max_bucket) {
            max_bucket = b;
        }
    }
    if (max_bucket < symoffset) {
        *out = symoffset;
        return true;
    }
    uint64_t chains = buckets + (uint64_t)nbuckets * 4;
    uint64_t idx = max_bucket;
    for (;;) {
        uint64_t at = chains + (idx - symoffset) * 4;
        if (!in_range((size_t)at, 4, len)) {
            return false;
        }
        uint32_t h = link_rd32(data + at);
        idx++;
        if (h & 1u) {
            break;
        }
    }
    if (idx > 10000000ull) {
        return false;
    }
    *out = (uint32_t)idx;
    return true;
}

/* ---------------- ELF32 ET_DYN 导出读取（ADR-0222 D3） ---------------- */

static void lib_add_syms32(LinkElfLib *lib, const uint8_t *data, uint32_t sym_off, uint32_t count,
                           const uint8_t *dynstr, size_t str_size) {
    for (uint32_t i = 1; i < count; i++) {
        const uint8_t *se = data + sym_off + (size_t)i * 16;
        unsigned info = se[12];
        unsigned bind = info >> 4;
        unsigned type = info & 0xF;
        uint16_t shndx = link_rd16(se + 14);
        if ((bind != ELF_STB_GLOBAL && bind != ELF_STB_WEAK) || shndx == ELF_SHN_UNDEF ||
            type == ELF_STT_SECTION || type == ELF_STT_FILE) {
            continue;
        }
        const char *nm = elf_str(dynstr, link_rd32(se + 0), str_size);
        if (!nm || !nm[0]) {
            continue;
        }
        lib_add_export(lib, nm, type == ELF_STT_OBJECT ? 1 : type == ELF_STT_TLS ? 3 : 2);
    }
}

static bool elf32_lib_load(const char *src, const uint8_t *data, size_t len, LinkElfLib *out) {
    memset(out, 0, sizeof *out);
    out->name = str_dup(src ? src : "tatum-link");
    if (!data || len < 52) {
        diag_error_c("LK014", out->name, 0, "file is too small to be an ELF");
        return false;
    }
    if (data[4] != 1 || data[5] != 1 || link_rd16(data + 16) != 3 || link_rd16(data + 18) != 3) {
        diag_error_c("LK014", out->name, 0,
                     "unsupported shared object (need ELF32 LE ET_DYN i386)");
        return false;
    }
    uint32_t shoff = link_rd32(data + 32);
    uint16_t shentsize = link_rd16(data + 46);
    uint16_t shnum = link_rd16(data + 48);
    bool have_sh = shoff != 0 && shnum != 0 && shentsize >= 40 &&
                   in_range(shoff, (size_t)shnum * shentsize, len);

    if (have_sh) {
        int dynsym = -1;
        for (uint16_t i = 1; i < shnum; i++) {
            if (link_rd32(data + shoff + (size_t)i * shentsize + 4) == ELF_SHT_DYNSYM) {
                dynsym = i;
                break;
            }
        }
        if (dynsym > 0) {
            const uint8_t *sh = data + shoff + (size_t)dynsym * shentsize;
            uint32_t strndx = link_rd32(sh + 24);
            uint32_t entsize = link_rd32(sh + 36);
            if (entsize < 16) {
                entsize = 16;
            }
            uint32_t sym_off = link_rd32(sh + 16);
            uint32_t sym_size = link_rd32(sh + 20);
            if (strndx == 0 || strndx >= shnum || !in_range(sym_off, sym_size, len)) {
                diag_error_c("LK014", out->name, 0, "dynamic symbol table is invalid");
                return false;
            }
            const uint8_t *strsh = data + shoff + (size_t)strndx * shentsize;
            uint32_t str_off = link_rd32(strsh + 16);
            uint32_t str_size = link_rd32(strsh + 20);
            if (!in_range(str_off, str_size, len)) {
                diag_error_c("LK014", out->name, 0, "dynamic string table is out of range");
                return false;
            }
            lib_add_syms32(out, data, sym_off, sym_size / entsize, data + str_off, str_size);
            for (uint16_t i = 1; i < shnum; i++) {
                const uint8_t *dsh = data + shoff + (size_t)i * shentsize;
                if (link_rd32(dsh + 4) != 6 /* SHT_DYNAMIC */) {
                    continue;
                }
                uint32_t dyn_off = link_rd32(dsh + 16);
                uint32_t dyn_size = link_rd32(dsh + 20);
                for (uint32_t p = 0; p + 8 <= dyn_size; p += 8) {
                    uint32_t tag = link_rd32(data + dyn_off + p);
                    uint32_t val = link_rd32(data + dyn_off + p + 4);
                    if (tag == ELF_DT_NULL) {
                        break;
                    }
                    if (tag == ELF_DT_SONAME) {
                        const char *nm = elf_str(data + str_off, val, str_size);
                        if (nm && nm[0]) {
                            free(out->name);
                            out->name = str_dup(nm);
                        }
                        break;
                    }
                }
                break;
            }
            return true;
        }
    }

    /* 无节头：走 PT_DYNAMIC。 */
    uint32_t phoff = link_rd32(data + 28);
    uint16_t phentsize = link_rd16(data + 42);
    uint16_t phnum = link_rd16(data + 44);
    if (phentsize < 32 || phnum == 0 || !in_range(phoff, (size_t)phnum * phentsize, len)) {
        diag_error_c("LK014", out->name, 0, "program headers are invalid");
        return false;
    }
    ElfSeg *segs = (ElfSeg *)tatum_xmalloc((size_t)phnum * sizeof *segs);
    size_t nseg = 0;
    uint64_t dyn_off = 0, dyn_size = 0;
    bool have_dyn = false;
    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t *ph = data + phoff + (size_t)i * phentsize;
        uint32_t type = link_rd32(ph + 0);
        if (type == ELF_PT_LOAD) {
            segs[nseg].offset = link_rd32(ph + 4);
            segs[nseg].vaddr = link_rd32(ph + 8);
            segs[nseg].filesz = link_rd32(ph + 16);
            segs[nseg].memsz = link_rd32(ph + 20);
            nseg++;
        } else if (type == ELF_PT_DYNAMIC) {
            dyn_off = link_rd32(ph + 4);
            dyn_size = link_rd32(ph + 16);
            have_dyn = true;
        }
    }
    if (!have_dyn || !in_range((size_t)dyn_off, (size_t)dyn_size, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "missing PT_DYNAMIC");
        return false;
    }
    uint64_t strtab_va = 0, symtab_va = 0, str_size = 0;
    uint64_t hash_va = 0, gnu_va = 0;
    bool have_hash = false, have_gnu = false;
    for (uint64_t p = 0; p + 8 <= dyn_size; p += 8) {
        uint32_t tag = link_rd32(data + dyn_off + p);
        uint32_t val = link_rd32(data + dyn_off + p + 4);
        if (tag == ELF_DT_NULL) {
            break;
        }
        switch (tag) {
        case ELF_DT_STRTAB:
            strtab_va = val;
            break;
        case ELF_DT_SYMTAB:
            symtab_va = val;
            break;
        case ELF_DT_STRSZ:
            str_size = val;
            break;
        case ELF_DT_HASH:
            hash_va = val;
            have_hash = true;
            break;
        case ELF_DT_GNU_HASH:
            gnu_va = val;
            have_gnu = true;
            break;
        default:
            break;
        }
    }
    uint64_t sym_off = 0, str_off = 0;
    if (!strtab_va || !symtab_va || !str_size || !vaddr_to_off(segs, nseg, strtab_va, &str_off) ||
        !vaddr_to_off(segs, nseg, symtab_va, &sym_off) ||
        !in_range((size_t)str_off, (size_t)str_size, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "dynamic tables are invalid");
        return false;
    }
    uint32_t count = 0;
    if (have_hash) {
        uint64_t hash_off;
        if (!vaddr_to_off(segs, nseg, hash_va, &hash_off) || !in_range((size_t)hash_off, 8, len)) {
            free(segs);
            diag_error_c("LK014", out->name, 0, "DT_HASH is invalid");
            return false;
        }
        count = link_rd32(data + hash_off + 4);
    } else if (have_gnu) {
        uint64_t gnu_off;
        if (!vaddr_to_off(segs, nseg, gnu_va, &gnu_off) || !in_range((size_t)gnu_off, 16, len)) {
            free(segs);
            diag_error_c("LK014", out->name, 0, "DT_GNU_HASH is invalid");
            return false;
        }
        uint32_t nbuckets = link_rd32(data + gnu_off);
        uint32_t symoffset = link_rd32(data + gnu_off + 4);
        uint32_t bloom_size = link_rd32(data + gnu_off + 8);
        uint64_t buckets = gnu_off + 16 + (uint64_t)bloom_size * 4;
        if (bloom_size > (1u << 24) || nbuckets > (1u << 24) ||
            !in_range((size_t)buckets, (size_t)nbuckets * 4, len)) {
            free(segs);
            diag_error_c("LK014", out->name, 0, "DT_GNU_HASH is invalid");
            return false;
        }
        uint32_t max_bucket = 0;
        for (uint32_t b = 0; b < nbuckets; b++) {
            uint32_t v = link_rd32(data + buckets + (size_t)b * 4);
            if (v > max_bucket) {
                max_bucket = v;
            }
        }
        if (max_bucket < symoffset) {
            count = symoffset;
        } else {
            uint64_t chains = buckets + (uint64_t)nbuckets * 4;
            uint64_t idx = max_bucket;
            for (;;) {
                uint64_t at = chains + (idx - symoffset) * 4;
                if (!in_range((size_t)at, 4, len)) {
                    free(segs);
                    diag_error_c("LK014", out->name, 0, "DT_GNU_HASH is invalid");
                    return false;
                }
                uint32_t h = link_rd32(data + at);
                idx++;
                if (h & 1u) {
                    break;
                }
            }
            count = (uint32_t)idx;
        }
    } else if (str_off > sym_off) {
        count = (uint32_t)((str_off - sym_off) / 16);
    }
    if (count == 0 || !in_range((size_t)sym_off, (size_t)count * 16, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "cannot determine symbol count");
        return false;
    }
    lib_add_syms32(out, data, (uint32_t)sym_off, count, data + str_off, (size_t)str_size);
    free(segs);
    return true;
}

bool link_elf_lib_load_mem(const char *name, const uint8_t *data, size_t len, LinkElfLib *out) {
    if (data && len >= 5 &&
        memcmp(data,
               "\x7f"
               "ELF",
               4) == 0 &&
        data[4] == 1) {
        return elf32_lib_load(name, data, len, out);
    }
    memset(out, 0, sizeof *out);
    out->name = str_dup(name ? name : "");
    if (!data || len < 64 ||
        memcmp(data,
               "\x7f"
               "ELF",
               4) != 0) {
        diag_error_c("LK014", out->name, 0, "not an ELF64 shared object");
        return false;
    }
    if (data[4] != 2 || data[5] != 1 || link_rd16(data + 16) != 3 || link_rd16(data + 18) != 62) {
        diag_error_c("LK014", out->name, 0,
                     "unsupported shared object (need ELF64 LE ET_DYN x86-64)");
        return false;
    }
    uint64_t shoff = link_rd64(data + 40);
    uint16_t shentsize = link_rd16(data + 58);
    uint16_t shnum = link_rd16(data + 60);
    bool have_sh = shoff != 0 && shnum != 0 && shentsize >= 64 &&
                   in_range((size_t)shoff, (size_t)shnum * shentsize, len);

    if (have_sh) {
        int dynsym = -1;
        for (uint16_t i = 1; i < shnum; i++) {
            const uint8_t *sh = data + shoff + (size_t)i * shentsize;
            if (link_rd32(sh + 4) == ELF_SHT_DYNSYM) {
                dynsym = i;
                break;
            }
        }
        if (dynsym > 0) {
            const uint8_t *sh = data + shoff + (size_t)dynsym * shentsize;
            uint32_t strndx = link_rd32(sh + 40);
            uint64_t entsize = link_rd64(sh + 56);
            if (entsize < 24) {
                entsize = 24;
            }
            uint64_t sym_off = link_rd64(sh + 24);
            uint64_t sym_size = link_rd64(sh + 32);
            if (strndx == 0 || strndx >= shnum ||
                !in_range((size_t)sym_off, (size_t)sym_size, len)) {
                diag_error_c("LK014", out->name, 0, "dynamic symbol table is invalid");
                return false;
            }
            const uint8_t *strsh = data + shoff + (size_t)strndx * shentsize;
            uint64_t str_off = link_rd64(strsh + 24);
            uint64_t str_size = link_rd64(strsh + 32);
            if (!in_range((size_t)str_off, (size_t)str_size, len)) {
                diag_error_c("LK014", out->name, 0, "dynamic string table is out of range");
                return false;
            }
            uint64_t count = sym_size / entsize;
            lib_add_syms(out, data, sym_off, count, data + str_off, (size_t)str_size);
            /* SONAME 仍从 .dynamic 取；没有节头时也无所谓。 */
            for (uint16_t i = 1; i < shnum; i++) {
                const uint8_t *dsh = data + shoff + (size_t)i * shentsize;
                if (link_rd32(dsh + 4) != 6 /* SHT_DYNAMIC */) {
                    continue;
                }
                const char *soname = dyn_soname(data, link_rd64(dsh + 24), link_rd64(dsh + 32),
                                                data + str_off, (size_t)str_size);
                if (soname && soname[0]) {
                    free(out->name);
                    out->name = str_dup(soname);
                }
                break;
            }
            return true;
        }
    }

    /* 没有节头（或有节头但无 .dynsym）：走 PT_DYNAMIC。 */
    uint64_t phoff = link_rd64(data + 32);
    uint16_t phentsize = link_rd16(data + 54);
    uint16_t phnum = link_rd16(data + 56);
    if (phentsize < 56 || phnum == 0 || !in_range((size_t)phoff, (size_t)phnum * phentsize, len)) {
        diag_error_c("LK014", out->name, 0, "program headers are invalid");
        return false;
    }
    ElfSeg *segs = (ElfSeg *)tatum_xmalloc((size_t)phnum * sizeof *segs);
    size_t nseg = 0;
    uint64_t dyn_off = 0, dyn_size = 0;
    bool have_dyn = false;
    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t *ph = data + phoff + (size_t)i * phentsize;
        uint32_t type = link_rd32(ph + 0);
        if (type == ELF_PT_LOAD) {
            segs[nseg].offset = link_rd64(ph + 8);
            segs[nseg].vaddr = link_rd64(ph + 16);
            segs[nseg].filesz = link_rd64(ph + 32);
            segs[nseg].memsz = link_rd64(ph + 40);
            nseg++;
        } else if (type == ELF_PT_DYNAMIC) {
            dyn_off = link_rd64(ph + 8);
            dyn_size = link_rd64(ph + 32);
            have_dyn = true;
        }
    }
    if (!have_dyn || !in_range((size_t)dyn_off, (size_t)dyn_size, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "missing PT_DYNAMIC");
        return false;
    }
    uint64_t strtab_va = 0, symtab_va = 0, str_size = 0;
    uint64_t hash_va = 0, gnu_va = 0;
    uint64_t soname_off = 0;
    bool have_hash = false, have_gnu = false, have_soname = false;
    for (uint64_t p = 0; p + 16 <= dyn_size; p += 16) {
        uint64_t tag = link_rd64(data + dyn_off + p);
        uint64_t val = link_rd64(data + dyn_off + p + 8);
        if (tag == ELF_DT_NULL) {
            break;
        }
        switch (tag) {
        case ELF_DT_STRTAB:
            strtab_va = val;
            break;
        case ELF_DT_SYMTAB:
            symtab_va = val;
            break;
        case ELF_DT_STRSZ:
            str_size = val;
            break;
        case ELF_DT_HASH:
            hash_va = val;
            have_hash = true;
            break;
        case ELF_DT_GNU_HASH:
            gnu_va = val;
            have_gnu = true;
            break;
        case ELF_DT_SONAME:
            soname_off = val;
            have_soname = true;
            break;
        default:
            break;
        }
    }
    uint64_t sym_off = 0, str_off = 0;
    if (!strtab_va || !symtab_va || !str_size || !vaddr_to_off(segs, nseg, strtab_va, &str_off) ||
        !vaddr_to_off(segs, nseg, symtab_va, &sym_off) ||
        !in_range((size_t)str_off, (size_t)str_size, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "dynamic tables are invalid");
        return false;
    }
    uint32_t count = 0;
    if (have_hash) {
        uint64_t hash_off;
        if (!vaddr_to_off(segs, nseg, hash_va, &hash_off) || !in_range((size_t)hash_off, 8, len)) {
            free(segs);
            diag_error_c("LK014", out->name, 0, "DT_HASH is invalid");
            return false;
        }
        count = link_rd32(data + hash_off + 4);
    } else if (have_gnu) {
        uint64_t gnu_off;
        if (!vaddr_to_off(segs, nseg, gnu_va, &gnu_off) ||
            !gnu_hash_count(data, len, gnu_off, &count)) {
            free(segs);
            diag_error_c("LK014", out->name, 0, "DT_GNU_HASH is invalid");
            return false;
        }
    } else if (str_off > sym_off) {
        count = (uint32_t)((str_off - sym_off) / 24);
    }
    if (count == 0 || !in_range((size_t)sym_off, (size_t)count * 24, len)) {
        free(segs);
        diag_error_c("LK014", out->name, 0, "cannot determine symbol count");
        return false;
    }
    if (have_soname) {
        const char *soname = elf_str(data + str_off, (size_t)soname_off, (size_t)str_size);
        if (soname && soname[0]) {
            free(out->name);
            out->name = str_dup(soname);
        }
    }
    lib_add_syms(out, data, sym_off, count, data + str_off, (size_t)str_size);
    free(segs);
    return true;
}

bool link_elf_lib_load_file(const char *path, const char *name, LinkElfLib *out) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK014", path, 0, "cannot open shared object");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK014", path, 0, "cannot seek shared object");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK014", path, 0, "cannot size shared object");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        memset(out, 0, sizeof *out);
        out->name = str_dup(name ? name : path);
        diag_error_c("LK014", path, 0, "cannot read shared object");
        return false;
    }
    bool ok = link_elf_lib_load_mem(name ? name : path, buf, got, out);
    if (ok) {
        out->path = str_dup(path);
    }
    free(buf);
    return ok;
}

void link_elf_lib_free(LinkElfLib *lib) {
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

bool link_elf_lib_has(const LinkElfLib *lib, const char *sym, int *type) {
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

/* ------------------------------------------------------------- 导入解析 */

static int sec_by_name(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* ADR-0283 D3: an STT_OBJECT import is accepted only when every reference is
 * GOT-family (LINK_R_GOTPCREL) and at least one reference exists. */
static bool elf_refs_all_gotpcrel(const LinkImage *img, const char *name) {
    size_t n = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LinkReloc *rel = &s->relocs[r];
            if (rel->target_sec >= 0 || !rel->sym || strcmp(rel->sym, name) != 0) {
                continue;
            }
            if (rel->kind != LINK_R_GOTPCREL) {
                return false;
            }
            n++;
        }
    }
    return n > 0;
}

static bool elf_import_append(LinkImage *img, const char *dll, const char *name, bool data,
                              uint32_t thunk, uint32_t iat_off) {
    if (img->n_imports == img->cap_imports) {
        size_t cap = img->cap_imports ? img->cap_imports * 2 : 16;
        img->imports = (LinkImport *)tatum_xrealloc(img->imports, cap * sizeof *img->imports);
        memset(img->imports + img->cap_imports, 0, (cap - img->cap_imports) * sizeof *img->imports);
        img->cap_imports = cap;
    }
    LinkImport *imp = &img->imports[img->n_imports++];
    memset(imp, 0, sizeof *imp);
    imp->dll = str_dup(dll);
    imp->name = str_dup(name);
    imp->data = data;
    imp->sym_idx = -1;
    imp->thunk_off = thunk;
    imp->iat_off = iat_off;
    return true;
}

bool link_elf_imports_resolve(LinkImage *img, LinkElfLib *libs, size_t n_libs) {
    int plt = sec_by_name(img, ".plt");
    size_t n_func = 0;
    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (s->sec != -1 || !s->used || (s->synth && n_libs == 0)) {
            continue; /* 静态 ELF 的边界符号不参与导入（ADR-0245） */
        }
        size_t hit = 0;
        bool found = false;
        int type = 0;
        for (size_t d = 0; d < n_libs; d++) {
            if (link_elf_lib_has(&libs[d], s->name, &type)) {
                hit = d;
                found = true;
                break;
            }
        }
        if (!found) {
            diag_error_c(n_libs > 0 ? "LK015" : "LK005", "tatum-link", 0, "undefined symbol '%s'",
                         s->name);
            return false;
        }
        if (type == 1) {
            if (img->bits == 32) {
                diag_error_c("LK017", libs[hit].name, 0,
                             "ELF32 data or TLS symbol '%s' cannot be imported", s->name);
                return false;
            }
            if (!elf_refs_all_gotpcrel(img, s->name)) {
                diag_error_c("LK017", libs[hit].name, 0,
                             "data symbol '%s' must be referenced only through GOTPCREL", s->name);
                return false;
            }
            /* ADR-0283 D3: .got slot + R_X86_64_GLOB_DAT, no PLT thunk. */
            elf_import_append(img, libs[hit].name, s->name, true, 0, 0);
            link_image_add_needed(img, libs[hit].name);
            continue;
        }
        if (type == 3) {
            diag_error_c("LK017", libs[hit].name, 0, "TLS symbol '%s' cannot be imported", s->name);
            return false;
        }
        if (plt < 0) {
            plt =
                link_section_find_or_add(img, ".plt", ELF_SHF_ALLOC | ELF_SHF_EXECINSTR, 16, false);
            if (plt < 0) {
                return false;
            }
        }
        uint32_t thunk = link_align_up((uint32_t)img->secs[plt].size, 16);
        const uint8_t stub[6] = {0xFF, 0x25, 0, 0, 0, 0};
        if (!link_section_append(img, plt, stub, sizeof stub, 16)) {
            diag_error_c("LK008", "tatum-link", 0, "cannot grow .plt");
            return false;
        }
        /* .got.plt 前 3 个是保留槽（ADR-0220 D3）。 */
        size_t slot = img->bits == 32 ? 4 : 8;
        uint32_t iat_off = (uint32_t)((n_func + 3) * slot);
        elf_import_append(img, libs[hit].name, s->name, false, thunk, iat_off);
        n_func++;
        s->sec = plt;
        s->off = thunk;
        link_image_add_needed(img, libs[hit].name);
    }
    if (img->n_imports == 0) {
        return true;
    }

    size_t n = img->n_imports;
    size_t dynstr_size = 1;
    for (size_t i = 0; i < n; i++) {
        dynstr_size += strlen(img->imports[i].name) + 1;
    }
    for (size_t i = 0; i < img->n_needed; i++) {
        dynstr_size += strlen(img->needed[i]) + 1;
    }
    bool is32 = img->bits == 32;
    size_t slot = is32 ? 4 : 8;
    size_t symsz = is32 ? 16 : 24;
    size_t relsz = is32 ? 8 : 24;
    size_t dynsz = is32 ? 8 : 16;
    struct {
        const char *name;
        size_t size;
        uint32_t flags;
        uint32_t align;
    } secs[] = {
        {".got.plt", n_func > 0 ? (n_func + 3) * slot : 0, ELF_SHF_ALLOC | ELF_SHF_WRITE,
         (uint32_t)slot},
        {".dynsym", (n + 1) * symsz, ELF_SHF_ALLOC, (uint32_t)slot},
        {".dynstr", dynstr_size, ELF_SHF_ALLOC, 1},
        {is32 ? ".rel.plt" : ".rela.plt", n_func * relsz, ELF_SHF_ALLOC, (uint32_t)slot},
        {".dynamic", (img->n_needed + 7 + (n_func > 0 ? 4 : 0)) * dynsz,
         ELF_SHF_ALLOC | ELF_SHF_WRITE, (uint32_t)slot},
    };
    for (size_t i = 0; i < sizeof secs / sizeof secs[0]; i++) {
        if (secs[i].size == 0) {
            continue; /* data-only imports have no PLT family sections */
        }
        int idx = link_section_find_or_add(img, secs[i].name, secs[i].flags, secs[i].align, false);
        if (idx < 0 || !link_section_append(img, idx, NULL, secs[i].size, secs[i].align)) {
            diag_error_c("LK008", "tatum-link", 0, "cannot create %s", secs[i].name);
            return false;
        }
    }
    return true;
}
