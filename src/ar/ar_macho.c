/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ar_internal.h"

#include "diag.h"
#include "objfmt/objfmt.h"

#include <string.h>

/* ar_macho.c: thin little-endian Mach-O 32/64 MH_OBJECT validation and
 * defined-external symbol collection (ADR-0283 D7). */

#define MACHO_MAGIC_32 0xFEEDFACEu
#define MACHO_MAGIC_64 0xFEEDFACFu
#define MACHO_CPU_X86 7u
#define MACHO_CPU_X86_64 0x01000007u
#define MACHO_FILE_OBJECT 1u
#define MACHO_LC_SEGMENT 0x1u
#define MACHO_LC_SEGMENT_64 0x19u
#define MACHO_LC_SYMTAB 0x2u
#define MACHO_N_STAB 0xE0u
#define MACHO_N_TYPE 0x0Eu
#define MACHO_N_EXT 0x01u
#define MACHO_N_UNDF 0x00u
#define MACHO_N_ABS 0x02u
#define MACHO_N_SECT 0x0Eu

static bool bad_macho(const char *path, const char *msg) {
    diag_error_c("AR002", path ? path : "tatum-ar", 0, "%s", msg);
    return false;
}

bool ar_macho_scan(const char *path, ArMember *member) {
    const uint8_t *buf = member->data;
    size_t len = member->len;
    if (!buf || len < 28) {
        return bad_macho(path, "truncated Mach-O object header");
    }
    uint32_t magic = objfmt_rd32(buf + 0);
    bool is64;
    if (magic == MACHO_MAGIC_64) {
        is64 = true;
    } else if (magic == MACHO_MAGIC_32) {
        is64 = false;
    } else {
        return bad_macho(path, "unsupported Mach-O magic (need thin little-endian x86)");
    }
    size_t hdr = is64 ? 32 : 28;
    if (len < hdr) {
        return bad_macho(path, "truncated Mach-O object header");
    }
    uint32_t cputype = objfmt_rd32(buf + 4);
    if (cputype != (is64 ? MACHO_CPU_X86_64 : MACHO_CPU_X86)) {
        return bad_macho(path, "unsupported Mach-O CPU type (need x86)");
    }
    if (objfmt_rd32(buf + 12) != MACHO_FILE_OBJECT) {
        return bad_macho(path, "Mach-O input is not MH_OBJECT");
    }
    uint32_t ncmds = objfmt_rd32(buf + 16);
    uint32_t sizeofcmds = objfmt_rd32(buf + 20);
    if ((uint64_t)hdr + sizeofcmds > len) {
        return bad_macho(path, "Mach-O load commands are out of range");
    }

    uint32_t total_sections = 0;
    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    size_t off = hdr;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (off + 8 > hdr + sizeofcmds) {
            return bad_macho(path, "truncated Mach-O load command");
        }
        uint32_t cmd = objfmt_rd32(buf + off);
        uint32_t cmdsize = objfmt_rd32(buf + off + 4);
        if (cmdsize < 8 || off + cmdsize > hdr + sizeofcmds) {
            return bad_macho(path, "Mach-O load command size is out of range");
        }
        if (cmd == MACHO_LC_SEGMENT_64) {
            if (cmdsize < 72) {
                return bad_macho(path, "truncated LC_SEGMENT_64");
            }
            uint32_t nsects = objfmt_rd32(buf + off + 64);
            if ((uint64_t)nsects * 80 > (uint64_t)cmdsize - 72) {
                return bad_macho(path, "LC_SEGMENT_64 section count is out of range");
            }
            total_sections += nsects;
        } else if (cmd == MACHO_LC_SEGMENT) {
            if (cmdsize < 56) {
                return bad_macho(path, "truncated LC_SEGMENT");
            }
            uint32_t nsects = objfmt_rd32(buf + off + 48);
            if ((uint64_t)nsects * 68 > (uint64_t)cmdsize - 56) {
                return bad_macho(path, "LC_SEGMENT section count is out of range");
            }
            total_sections += nsects;
        } else if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                return bad_macho(path, "truncated LC_SYMTAB");
            }
            symoff = objfmt_rd32(buf + off + 8);
            nsyms = objfmt_rd32(buf + off + 12);
            stroff = objfmt_rd32(buf + off + 16);
            strsize = objfmt_rd32(buf + off + 20);
            have_symtab = true;
        }
        off += cmdsize;
    }
    if (!have_symtab) {
        return bad_macho(path, "Mach-O object has no symbol table");
    }
    size_t entsize = is64 ? 16 : 12;
    if ((uint64_t)symoff > len || (uint64_t)nsyms * entsize > len - symoff) {
        return bad_macho(path, "Mach-O symbol table is out of range");
    }
    if ((uint64_t)stroff > len || (uint64_t)strsize > len - stroff) {
        return bad_macho(path, "Mach-O string table is out of range");
    }
    const uint8_t *strtab = buf + stroff;
    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *nl = buf + symoff + (size_t)i * entsize;
        uint32_t n_strx = objfmt_rd32(nl + 0);
        uint8_t n_type = nl[4];
        uint8_t n_sect = nl[5];
        if (n_type & MACHO_N_STAB) {
            continue;
        }
        if (!(n_type & MACHO_N_EXT)) {
            continue;
        }
        uint8_t type = n_type & MACHO_N_TYPE;
        if (type == MACHO_N_UNDF) {
            continue;
        }
        if (type != MACHO_N_SECT && type != MACHO_N_ABS) {
            continue;
        }
        if (type == MACHO_N_SECT && (n_sect == 0 || n_sect > total_sections)) {
            return bad_macho(path, "Mach-O symbol section index is out of range");
        }
        if (n_strx >= strsize) {
            return bad_macho(path, "Mach-O symbol name offset is out of range");
        }
        const char *name = (const char *)strtab + n_strx;
        size_t max = (size_t)(strsize - n_strx);
        size_t sl = 0;
        while (sl < max && name[sl]) {
            sl++;
        }
        if (sl == max) {
            return bad_macho(path, "Mach-O symbol name is not terminated");
        }
        if (!name[0]) {
            continue;
        }
        if (!ar_member_add_sym(member, name)) {
            return false;
        }
    }
    return true;
}
