/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld_coff.c — COFF object and PE/COFF image reader (ADR-0314 D3).
 *
 * One decoder for both: a PE image is a COFF header with an optional header
 * and RVAs instead of plain offsets. Objects come straight from the section
 * table; images add the optional header fields `-p` prints (image base,
 * alignments, subsystem, data directories).
 *
 * Symbol names follow COFF's four spellings (inline 8 bytes, NUL-offset,
 * "/<decimal>" and the string table); section names reuse
 * `objfmt_coff_name`.
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "objfmt/objfmt.h"
#include "strutil.h"

#include <string.h>

#define COFF_HDR_SIZE 20u
#define COFF_SEC_SIZE 40u
#define COFF_SYM_SIZE 18u
#define COFF_RELOC_SIZE 10u
#define PE_MAX_DIRS 16u

/* Macros rather than an enum: 0x80000000 does not fit a signed `int`, and
 * MSVC warns about enumerators whose value exceeds the underlying type. */
#define IMAGE_SCN_CNT_CODE 0x00000020u
#define IMAGE_SCN_CNT_INITIALIZED_DATA 0x00000040u
#define IMAGE_SCN_CNT_UNINITIALIZED_DATA 0x00000080u
#define IMAGE_SCN_MEM_DISCARDABLE 0x02000000u
#define IMAGE_SCN_MEM_EXECUTE 0x20000000u
#define IMAGE_SCN_MEM_READ 0x40000000u
#define IMAGE_SCN_MEM_WRITE 0x80000000u

enum {
    IMAGE_SYM_CLASS_END_OF_FUNCTION = 0xff,
    IMAGE_SYM_CLASS_NULL = 0,
    IMAGE_SYM_CLASS_AUTOMATIC = 1,
    IMAGE_SYM_CLASS_EXTERNAL = 2,
    IMAGE_SYM_CLASS_STATIC = 3,
    IMAGE_SYM_CLASS_REGISTER = 4,
    IMAGE_SYM_CLASS_EXTERNAL_DEF = 5,
    IMAGE_SYM_CLASS_LABEL = 6,
    IMAGE_SYM_CLASS_UNDEFINED_LABEL = 7,
    IMAGE_SYM_CLASS_MEMBER_OF_STRUCT = 8,
    IMAGE_SYM_CLASS_ARGUMENT = 9,
    IMAGE_SYM_CLASS_STRUCT_TAG = 10,
    IMAGE_SYM_CLASS_MEMBER_OF_UNION = 11,
    IMAGE_SYM_CLASS_UNION_TAG = 12,
    IMAGE_SYM_CLASS_TYPE_DEFINITION = 13,
    IMAGE_SYM_CLASS_UNDEFINED_STATIC = 14,
    IMAGE_SYM_CLASS_ENUM_TAG = 15,
    IMAGE_SYM_CLASS_MEMBER_OF_ENUM = 16,
    IMAGE_SYM_CLASS_REGISTER_PARAM = 17,
    IMAGE_SYM_CLASS_BIT_FIELD = 18,
    IMAGE_SYM_CLASS_BLOCK = 100,
    IMAGE_SYM_CLASS_FUNCTION = 101,
    IMAGE_SYM_CLASS_END_OF_STRUCT = 102,
    IMAGE_SYM_CLASS_FILE = 103,
    IMAGE_SYM_CLASS_SECTION = 104,
    IMAGE_SYM_CLASS_WEAK_EXTERNAL = 105,
    IMAGE_SYM_CLASS_CLR_TOKEN = 107
};

static bool have(size_t len, uint64_t off, uint64_t n) {
    return off <= len && n <= (uint64_t)len - off;
}

static uint8_t coff_bind(const uint8_t *sym, uint8_t storage) {
    switch (storage) {
    case IMAGE_SYM_CLASS_EXTERNAL:
    case IMAGE_SYM_CLASS_EXTERNAL_DEF:
    case IMAGE_SYM_CLASS_WEAK_EXTERNAL:
        return TOBJ_BIND_GLOBAL;
    default:
        (void)sym;
        return TOBJ_BIND_LOCAL;
    }
}

static uint8_t coff_type(const uint8_t *sym, uint8_t storage) {
    uint16_t type = objfmt_rd16(sym + 14);
    if (storage == IMAGE_SYM_CLASS_FILE) {
        return TOBJ_TYPE_FILE;
    }
    if (storage == IMAGE_SYM_CLASS_SECTION) {
        return TOBJ_TYPE_SECTION;
    }
    if (type & 0x20u) { /* complex type with the function bit set */
        return TOBJ_TYPE_FUNC;
    }
    if (type != 0 || objfmt_rd32(sym + 8) != 0) {
        return TOBJ_TYPE_OBJECT;
    }
    return TOBJ_TYPE_NOTYPE;
}

static int coff_cpu(uint16_t machine) {
    switch (machine) {
    case 0x014cu:
        return TOBJ_CPU_I386;
    case 0x8664u:
        return TOBJ_CPU_X86_64;
    case 0x01c0u:
    case 0x01c2u:
    case 0x01c4u:
        return TOBJ_CPU_ARM;
    case 0xaa64u:
        return TOBJ_CPU_ARM64;
    default:
        return TOBJ_CPU_UNKNOWN;
    }
}

bool objld_load_coff(const uint8_t *data, size_t len, Tobj *o, TobjError *err) {
    size_t hdr = 0;
    bool pe = false;
    uint64_t image_base = 0;
    if (len >= 2 && data[0] == 'M' && data[1] == 'Z') {
        if (!have(len, 0x3c, 4)) {
            objld_fail(err, "008", "truncated DOS header");
            return false;
        }
        uint32_t lfanew = objfmt_rd32(data + 0x3c);
        if (!have(len, lfanew, 24) || memcmp(data + lfanew, "PE\0\0", 4) != 0) {
            objld_fail(err, "007", "MZ file without a PE signature");
            return false;
        }
        hdr = (size_t)lfanew + 4;
        pe = true;
    }
    if (!have(len, hdr, COFF_HDR_SIZE)) {
        objld_fail(err, "008", "truncated COFF header");
        return false;
    }
    const uint8_t *h = data + hdr;
    uint16_t machine = objfmt_rd16(h);
    uint16_t nsec = objfmt_rd16(h + 2);
    uint32_t timestamp = objfmt_rd32(h + 4);
    uint32_t symptr = objfmt_rd32(h + 8);
    uint32_t nsyms = objfmt_rd32(h + 12);
    uint16_t optsize = objfmt_rd16(h + 16);
    uint16_t fflags = objfmt_rd16(h + 18);

    o->fmt = TOBJ_FMT_COFF;
    o->is_pe_image = pe;
    o->raw_machine = machine;
    o->file_flags = fflags;
    o->cpu = coff_cpu(machine);
    o->bits = (machine == 0x8664u || machine == 0xaa64u) ? 64 : 32;
    o->raw = data;
    o->raw_len = len;
    o->coff_timestamp = timestamp;
    o->coff_nsyms = nsyms;
    o->coff_symoff = symptr;

    if (pe) {
        size_t stub_len = hdr - 4; /* e_lfanew */
        o->pe_dos_stub = (uint8_t *)tatum_xmalloc(stub_len);
        memcpy(o->pe_dos_stub, data, stub_len);
        o->pe_dos_stub_len = stub_len;
    }

    size_t sec_off = hdr + COFF_HDR_SIZE + optsize;
    if (pe) {
        if (optsize < 2 || !have(len, hdr + COFF_HDR_SIZE, optsize)) {
            objld_fail(err, "008", "truncated PE optional header");
            return false;
        }
        const uint8_t *opt = data + hdr + COFF_HDR_SIZE;
        o->pe_opt_raw = (uint8_t *)tatum_xmalloc(optsize);
        memcpy(o->pe_opt_raw, opt, optsize);
        o->pe_opt_len = optsize;
        uint16_t magic = objfmt_rd16(opt);
        o->pe_magic = magic;
        if (magic != 0x10bu && magic != 0x20bu) {
            objld_fail(err, "007", "unknown PE optional header magic 0x%x", magic);
            return false;
        }
        o->bits = magic == 0x20bu ? 64 : 32;
        if (magic == 0x10bu) {
            o->entry = objfmt_rd32(opt + 16);
            image_base = objfmt_rd32(opt + 28);
            o->pe_align_section = objfmt_rd32(opt + 32);
            o->pe_align_file = objfmt_rd32(opt + 36);
            o->pe_os_version[0] = objfmt_rd16(opt + 40);
            o->pe_os_version[1] = objfmt_rd16(opt + 42);
            o->pe_image_version[0] = objfmt_rd16(opt + 44);
            o->pe_image_version[1] = objfmt_rd16(opt + 46);
            o->pe_subsys_version[0] = objfmt_rd16(opt + 48);
            o->pe_subsys_version[1] = objfmt_rd16(opt + 50);
            o->pe_subsystem = objfmt_rd16(opt + 68);
            o->pe_dll_chars = objfmt_rd16(opt + 70);
            if (optsize >= 92) {
                o->n_dirs = objfmt_rd32(opt + 92);
            }
            for (size_t d = 0; d < o->n_dirs && d < PE_MAX_DIRS && 96 + d * 8 + 8 <= optsize; d++) {
                o->dirs[d].tag = (uint32_t)d;
                o->dirs[d].addr = objfmt_rd32(opt + 96 + d * 8);
                o->dirs[d].size = objfmt_rd32(opt + 96 + d * 8 + 4);
            }
            if (o->n_dirs > PE_MAX_DIRS) {
                o->n_dirs = PE_MAX_DIRS;
            }
        } else {
            o->entry = objfmt_rd32(opt + 16);
            image_base = objfmt_rd64(opt + 24);
            o->pe_align_section = objfmt_rd32(opt + 32);
            o->pe_align_file = objfmt_rd32(opt + 36);
            o->pe_os_version[0] = objfmt_rd16(opt + 40);
            o->pe_os_version[1] = objfmt_rd16(opt + 42);
            o->pe_image_version[0] = objfmt_rd16(opt + 44);
            o->pe_image_version[1] = objfmt_rd16(opt + 46);
            o->pe_subsys_version[0] = objfmt_rd16(opt + 48);
            o->pe_subsys_version[1] = objfmt_rd16(opt + 50);
            o->pe_subsystem = objfmt_rd16(opt + 68);
            o->pe_dll_chars = objfmt_rd16(opt + 70);
            if (optsize >= 108) {
                o->n_dirs = objfmt_rd32(opt + 108);
            }
            for (size_t d = 0; d < o->n_dirs && d < PE_MAX_DIRS && 112 + d * 8 + 8 <= optsize;
                 d++) {
                o->dirs[d].tag = (uint32_t)d;
                o->dirs[d].addr = objfmt_rd32(opt + 112 + d * 8);
                o->dirs[d].size = objfmt_rd32(opt + 112 + d * 8 + 4);
            }
            if (o->n_dirs > PE_MAX_DIRS) {
                o->n_dirs = PE_MAX_DIRS;
            }
        }
        o->image_base = image_base;
    } else {
        o->image_base = 0;
    }

    if (nsec > 0 && !have(len, sec_off, (uint64_t)nsec * COFF_SEC_SIZE)) {
        objld_fail(err, "008", "COFF section table is truncated");
        return false;
    }

    const uint8_t *strtab = NULL;
    size_t strtab_len = 0;
    if (symptr && nsyms && have(len, (uint64_t)symptr + (uint64_t)nsyms * COFF_SYM_SIZE, 4)) {
        uint64_t stoff = (uint64_t)symptr + (uint64_t)nsyms * COFF_SYM_SIZE;
        uint32_t stsize = objfmt_rd32(data + stoff);
        if (stsize >= 4 && have(len, stoff, stsize)) {
            strtab = data + stoff;
            strtab_len = stsize;
        }
    }

    for (uint16_t i = 0; i < nsec; i++) {
        const uint8_t *sh = data + sec_off + (uint64_t)i * COFF_SEC_SIZE;
        char short_name[9];
        TobjSection *s = objld_add_section(o);
        const char *nm = objfmt_coff_name(sh, strtab, strtab_len, short_name);
        s->name = str_dup(nm ? nm : "(unnamed)");
        uint32_t vsize = objfmt_rd32(sh + 8);
        uint32_t vaddr = objfmt_rd32(sh + 12);
        uint32_t rawsize = objfmt_rd32(sh + 16);
        uint32_t rawptr = objfmt_rd32(sh + 20);
        uint32_t relptr = objfmt_rd32(sh + 24);
        uint32_t lnumptr = objfmt_rd32(sh + 28);
        uint16_t nrel = objfmt_rd16(sh + 32);
        uint16_t nlnum = objfmt_rd16(sh + 34);
        uint32_t chars = objfmt_rd32(sh + 36);
        s->type = chars;
        s->raw_flags = chars;
        s->coff_vsize = vsize;
        s->coff_linenum_off = lnumptr;
        s->coff_n_linenum = nlnum;
        s->addr = (uint64_t)vaddr + (pe ? image_base : 0);
        s->size = pe ? (vsize ? vsize : rawsize) : rawsize;
        s->offset = rawptr;
        s->addralign = 0;
        if (chars & IMAGE_SCN_CNT_UNINITIALIZED_DATA) {
            s->flags |= TOBJ_SEC_BSS;
        }
        if (chars & (IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE)) {
            s->flags |= TOBJ_SEC_CODE;
        }
        if (chars & IMAGE_SCN_CNT_INITIALIZED_DATA) {
            s->flags |= (chars & IMAGE_SCN_MEM_WRITE) ? TOBJ_SEC_DATA : TOBJ_SEC_RODATA;
        } else if (!(s->flags & (TOBJ_SEC_CODE | TOBJ_SEC_BSS)) && (chars & IMAGE_SCN_MEM_READ)) {
            s->flags |= TOBJ_SEC_RODATA;
        }
        if (chars & IMAGE_SCN_MEM_DISCARDABLE) {
            s->flags |= TOBJ_SEC_DISCARD;
        }
        if (strncmp(s->name, ".debug", 6) == 0) {
            s->flags |= TOBJ_SEC_DEBUG;
        }
        if (rawsize && rawptr && have(len, rawptr, rawsize)) {
            s->data = (uint8_t *)tatum_xmalloc(rawsize);
            memcpy(s->data, data + rawptr, rawsize);
            s->data_len = rawsize;
        } else {
            s->data = NULL;
            s->data_len = 0;
            if (s->size == 0) {
                s->size = rawsize;
            }
        }
        if (nrel && relptr && have(len, relptr, (uint64_t)nrel * COFF_RELOC_SIZE)) {
            for (uint16_t k = 0; k < nrel; k++) {
                const uint8_t *re = data + relptr + (uint64_t)k * COFF_RELOC_SIZE;
                TobjReloc *rel = objld_add_reloc(s);
                rel->offset = objfmt_rd32(re);
                rel->sym = objfmt_rd32(re + 4);
                rel->type = objfmt_rd16(re + 8);
            }
        }
    }

    /* Symbols. Auxiliary records are skipped in `o->syms[]` (the reporters
     * never need them), while the raw 18-byte records and string table are
     * preserved verbatim for lossless `tatum-objcopy` round-trips. */
    if (symptr && nsyms && have(len, symptr, (uint64_t)nsyms * COFF_SYM_SIZE)) {
        size_t raw_sym_bytes = (size_t)nsyms * COFF_SYM_SIZE;
        o->coff_symtab_raw = (uint8_t *)tatum_xmalloc(raw_sym_bytes);
        memcpy(o->coff_symtab_raw, data + symptr, raw_sym_bytes);
        o->coff_symtab_n = nsyms;
        if (strtab && strtab_len >= 4) {
            o->coff_strtab_raw = (uint8_t *)tatum_xmalloc(strtab_len);
            memcpy(o->coff_strtab_raw, strtab, strtab_len);
            o->coff_strtab_len = (uint32_t)strtab_len;
        }
        for (uint32_t i = 0; i < nsyms; i++) {
            const uint8_t *sym = data + symptr + (uint64_t)i * COFF_SYM_SIZE;
            char short_name[9];
            uint8_t storage = sym[16];
            const char *nm = objfmt_coff_name(sym, strtab, strtab_len, short_name);
            TobjSymbol *s = objld_add_symbol(o);
            s->name = str_dup(nm ? nm : "");
            s->value = objfmt_rd32(sym + 8);
            int16_t secno = (int16_t)objfmt_rd16(sym + 12);
            if (secno == 0) {
                s->shndx = TOBJ_SHN_UNDEF;
            } else if (secno == -1) {
                s->shndx = TOBJ_SHN_ABS;
            } else if (secno > 0) {
                s->shndx = (uint32_t)secno - 1;
            } else {
                s->shndx = TOBJ_SHN_ABS; /* -2 debug, -3.. reserved */
            }
            s->bind = coff_bind(sym, storage);
            if (storage == IMAGE_SYM_CLASS_WEAK_EXTERNAL) {
                s->bind = TOBJ_BIND_WEAK;
            }
            s->type = coff_type(sym, storage);
            s->vis = TOBJ_VIS_DEFAULT;
            s->other = storage;
            s->raw_type = objfmt_rd16(sym + 14);
            s->table = 0;
            uint8_t naux = sym[17];
            i += naux;
        }
    }

    if (pe) {
        /* The entry is an RVA; the reporters print it as an address. */
        o->entry += image_base;
    }
    return true;
}
