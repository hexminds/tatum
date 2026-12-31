/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "nm_internal.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* nm_macho.c: thin little-endian Mach-O 32/64 MH_OBJECT symbol listing
 * (ADR-0283 D8). */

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
#define MACHO_N_WEAK_DEF 0x0080u
#define MACHO_S_ZEROFILL 0x1u
#define MACHO_S_ATTR_PURE_INSTRUCTIONS 0x80000000u
#define MACHO_S_ATTR_SOME_INSTRUCTIONS 0x00000400u

typedef struct {
    char seg[17];
    char sect[17];
    uint32_t flags;
} MachSection;

static bool macho_range(size_t off, size_t size, size_t len) {
    return off <= len && size <= len - off;
}

static void macho_copy_name(char dst[17], const uint8_t *src) {
    memcpy(dst, src, 16);
    dst[16] = '\0';
}

static char macho_section_letter(const MachSection *sec) {
    uint32_t stype = sec->flags & 0xFFu;
    if (strcmp(sec->sect, "__text") == 0 ||
        (sec->flags & (MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS)) != 0) {
        return 'T';
    }
    if (stype == MACHO_S_ZEROFILL || strcmp(sec->sect, "__bss") == 0) {
        return 'B';
    }
    if (strcmp(sec->sect, "__data") == 0 || strcmp(sec->seg, "__DATA") == 0) {
        return 'D';
    }
    return 'R';
}

static bool macho_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                           const char *header) {
    NmSym *syms = NULL;
    MachSection *secs = NULL;
    bool ok = false;
    if (len < 28) {
        goto malformed;
    }
    uint32_t magic = objfmt_rd32(data);
    bool is64;
    if (magic == MACHO_MAGIC_64) {
        is64 = true;
    } else if (magic == MACHO_MAGIC_32) {
        is64 = false;
    } else if (magic == 0xCAFEBABEu || magic == 0xBEBAFECAu || magic == 0xCEFAEDFEu ||
               magic == 0xCFFAEDFEu) {
        diag_error_c("NM004", name, 0,
                     "unsupported Mach-O format (need thin little-endian x86 MH_OBJECT)");
        return false;
    } else {
        goto malformed;
    }
    size_t hdr = is64 ? 32 : 28;
    if (len < hdr) {
        goto malformed;
    }
    uint32_t cputype = objfmt_rd32(data + 4);
    if (cputype != (is64 ? MACHO_CPU_X86_64 : MACHO_CPU_X86) ||
        objfmt_rd32(data + 12) != MACHO_FILE_OBJECT) {
        diag_error_c("NM004", name, 0,
                     "unsupported Mach-O CPU type or file type (need x86 MH_OBJECT)");
        return false;
    }
    uint32_t ncmds = objfmt_rd32(data + 16);
    uint32_t sizeofcmds = objfmt_rd32(data + 20);
    if (!macho_range(hdr, sizeofcmds, len)) {
        goto malformed;
    }

    size_t nsecs = 0, capsecs = 0;
    bool have_symtab = false;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    size_t off = hdr;
    for (uint32_t c = 0; c < ncmds; c++) {
        if (off + 8 > hdr + sizeofcmds) {
            goto malformed;
        }
        uint32_t cmd = objfmt_rd32(data + off);
        uint32_t cmdsize = objfmt_rd32(data + off + 4);
        if (cmdsize < 8 || off + cmdsize > hdr + sizeofcmds) {
            goto malformed;
        }
        if (cmd == MACHO_LC_SEGMENT_64) {
            if (cmdsize < 72) {
                goto malformed;
            }
            uint32_t nsects = objfmt_rd32(data + off + 64);
            if ((uint64_t)nsects * 80 > (uint64_t)cmdsize - 72) {
                goto malformed;
            }
            if (nsecs + nsects > capsecs) {
                size_t cap = nsecs + nsects;
                secs = (MachSection *)tatum_xrealloc(secs, cap * sizeof *secs);
                capsecs = cap;
            }
            const uint8_t *p = data + off + 72;
            for (uint32_t s = 0; s < nsects; s++, p += 80) {
                MachSection *ms = &secs[nsecs++];
                macho_copy_name(ms->sect, p + 0);
                macho_copy_name(ms->seg, p + 16);
                ms->flags = objfmt_rd32(p + 64);
            }
        } else if (cmd == MACHO_LC_SEGMENT) {
            if (cmdsize < 56) {
                goto malformed;
            }
            uint32_t nsects = objfmt_rd32(data + off + 48);
            if ((uint64_t)nsects * 68 > (uint64_t)cmdsize - 56) {
                goto malformed;
            }
            if (nsecs + nsects > capsecs) {
                size_t cap = nsecs + nsects;
                secs = (MachSection *)tatum_xrealloc(secs, cap * sizeof *secs);
                capsecs = cap;
            }
            const uint8_t *p = data + off + 56;
            for (uint32_t s = 0; s < nsects; s++, p += 68) {
                MachSection *ms = &secs[nsecs++];
                macho_copy_name(ms->sect, p + 0);
                macho_copy_name(ms->seg, p + 16);
                ms->flags = objfmt_rd32(p + 56);
            }
        } else if (cmd == MACHO_LC_SYMTAB) {
            if (cmdsize < 24) {
                goto malformed;
            }
            symoff = objfmt_rd32(data + off + 8);
            nsyms = objfmt_rd32(data + off + 12);
            stroff = objfmt_rd32(data + off + 16);
            strsize = objfmt_rd32(data + off + 20);
            have_symtab = true;
        }
        off += cmdsize;
    }
    if (!have_symtab) {
        goto malformed;
    }
    size_t entsize = is64 ? 16 : 12;
    if (!macho_range(symoff, (size_t)nsyms * entsize, len) || !macho_range(stroff, strsize, len)) {
        goto malformed;
    }
    if ((uint64_t)nsyms * sizeof *syms > (uint64_t)SIZE_MAX) {
        goto malformed;
    }
    syms = (NmSym *)tatum_xmalloc((nsyms ? nsyms : 1) * sizeof *syms);
    const uint8_t *strtab = data + stroff;
    size_t n = 0;
    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *nl = data + symoff + (size_t)i * entsize;
        uint32_t n_strx = objfmt_rd32(nl + 0);
        uint8_t n_type = nl[4];
        uint8_t n_sect = nl[5];
        uint16_t n_desc = objfmt_rd16(nl + 6);
        uint64_t n_value = is64 ? objfmt_rd64(nl + 8) : (uint64_t)objfmt_rd32(nl + 8);
        if (n_type & MACHO_N_STAB) {
            continue;
        }
        if (n_strx >= strsize) {
            goto malformed;
        }
        const char *sname = (const char *)strtab + n_strx;
        size_t max = (size_t)(strsize - n_strx);
        size_t sl = 0;
        while (sl < max && sname[sl]) {
            sl++;
        }
        if (sl == max) {
            goto malformed;
        }
        if (!sname[0]) {
            continue;
        }
        bool ext = (n_type & MACHO_N_EXT) != 0;
        bool weak_def = (n_desc & MACHO_N_WEAK_DEF) != 0;
        int bind = ext ? (weak_def ? 2 : 1) : 0;
        uint8_t type = n_type & MACHO_N_TYPE;
        char letter = '?';
        bool defined = true;
        uint64_t addr = n_value;
        if (type == MACHO_N_UNDF) {
            letter = n_value ? 'C' : 'U';
            defined = n_value != 0;
        } else if (type == MACHO_N_ABS) {
            letter = bind == 0 ? 'a' : 'A';
        } else if (type == MACHO_N_SECT) {
            if (n_sect == 0 || n_sect > nsecs) {
                goto malformed;
            }
            char base = macho_section_letter(&secs[n_sect - 1]);
            if (base == '?') {
                letter = '?';
            } else if (bind == 2) {
                letter = base == 'T' ? 'W' : 'V';
            } else if (bind == 0) {
                letter = (char)(base + ('a' - 'A'));
            } else {
                letter = base;
            }
        } else {
            letter = '?';
        }
        syms[n++] = (NmSym){sname, addr, 0, bind, letter, defined};
    }
    nm_print_symbols(syms, n, is64 ? 16 : 8, opts, header);
    ok = true;
    goto done;

malformed:
    diag_error_c("NM003", name, 0, "Invalid x86 ELF, COFF, Mach-O or OMF relocatable object");
done:
    free(secs);
    free(syms);
    return ok;
}

bool nm_macho_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                       const char *header) {
    return macho_list_mem(name, data, len, opts, header);
}

bool nm_macho_list(const char *path, const NmOpts *opts) {
    FILE *file = fopen_utf8(path, "rb");
    if (!file) {
        diag_error_c("NM002", path, 0, "cannot open input file");
        return false;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    if (length < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        diag_error_c("NM003", path, 0, "cannot read Mach-O object");
        return false;
    }
    size_t len = (size_t)length;
    uint8_t *data = (uint8_t *)tatum_xmalloc(len ? len : 1);
    bool read_ok = fread(data, 1, len, file) == len;
    fclose(file);
    bool ok = false;
    if (read_ok) {
        ok = macho_list_mem(path, data, len, opts, NULL);
    } else {
        diag_error_c("NM003", path, 0, "cannot read Mach-O object");
    }
    free(data);
    return ok;
}
