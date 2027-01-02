/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld_macho.c — Mach-O 32/64 reader for the object model (ADR-0314 D3).
 *
 * Handles MH_OBJECT, MH_EXECUTE and MH_DYLIB (the load-command walk is the
 * same). Load commands are preserved verbatim in `o->cmds` so `-p` can dump
 * commands the model does not interpret; sections, segments and both symbol
 * tables are decoded. FAT/universal containers are rejected with "012"
 * (ADR-0314 D6: no fat handling).
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "objfmt/objfmt.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

#define MH_MAGIC 0xfeedfaceu
#define MH_CIGAM 0xcefaedfeu
#define MH_MAGIC_64 0xfeedfacfu
#define MH_CIGAM_64 0xcffaedfeu
#define FAT_MAGIC 0xcafebabeu
#define FAT_CIGAM 0xbebafecau

#define LC_SEGMENT 0x1u
#define LC_SYMTAB 0x2u
#define LC_DYSYMTAB 0xbu
#define LC_SEGMENT_64 0x19u
#define LC_MAIN 0x80000028u

#define S_ZEROFILL 0x1u
#define S_GB_ZEROFILL 0xcu
#define S_ATTR_DEBUG 0x02000000u
#define S_ATTR_PURE_INSTRUCTIONS 0x80000000u
#define S_ATTR_SOME_INSTRUCTIONS 0x00000400u
#define S_TYPE_MASK 0x000000ffu

enum { N_STAB = 0xe0, N_PEXT = 0x10, N_TYPE = 0x0e, N_EXT = 0x01 };
enum { N_UNDF = 0x0, N_ABS = 0x2, N_SECT = 0xe, N_PBUD = 0xc, N_INDR = 0xa };

typedef struct {
    const uint8_t *data;
    size_t len;
    bool swap; /* file byte order differs from the host (both LE here) */
} MachRead;

static bool have(size_t len, uint64_t off, uint64_t n) {
    return off <= len && n <= (uint64_t)len - off;
}

/* `swap == true` means the file is big-endian; both supported hosts are
 * little-endian, so the swapped path assembles the value by hand. */
static uint32_t rd32(const MachRead *r, uint64_t off) {
    const uint8_t *p = r->data + off;
    if (r->swap) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    }
    return objfmt_rd32(p);
}

static uint16_t rd16(const MachRead *r, uint64_t off) {
    const uint8_t *p = r->data + off;
    if (r->swap) {
        return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
    }
    return objfmt_rd16(p);
}

static uint64_t rd64(const MachRead *r, uint64_t off) {
    const uint8_t *p = r->data + off;
    if (r->swap) {
        return ((uint64_t)rd32(r, off) << 32) | (uint64_t)rd32(r, off + 4);
    }
    return objfmt_rd64(p);
}

static char *fixed_name(const uint8_t *p, size_t n) {
    size_t k = 0;
    while (k < n && p[k]) {
        k++;
    }
    return str_dup_n((const char *)p, k);
}

static uint32_t macho_sec_flags(const uint8_t *sect, uint32_t flags, const char *segname) {
    uint32_t f = 0;
    uint32_t type = flags & S_TYPE_MASK;
    if (type == S_ZEROFILL || type == S_GB_ZEROFILL) {
        f |= TOBJ_SEC_BSS;
    }
    if (flags & (S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS)) {
        f |= TOBJ_SEC_CODE;
    }
    if (flags & S_ATTR_DEBUG) {
        f |= TOBJ_SEC_DEBUG;
    }
    if (!(f & (TOBJ_SEC_CODE | TOBJ_SEC_BSS))) {
        if (strcmp(segname, "__DATA") == 0 || strcmp(segname, "__DATA_CONST") == 0) {
            f |= TOBJ_SEC_DATA;
        } else if (!(flags & S_ATTR_DEBUG)) {
            f |= TOBJ_SEC_RODATA;
        }
    }
    (void)sect;
    return f;
}

bool objld_load_macho(const uint8_t *data, size_t len, Tobj *o, TobjError *err) {
    if (len < 28) {
        objld_fail(err, "008", "truncated Mach-O header");
        return false;
    }
    uint32_t be_magic =
        ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
    MachRead r = {data, len, false};
    bool is64 = false;
    switch (be_magic) {
    case MH_MAGIC:
        is64 = false;
        r.swap = true;
        break;
    case MH_CIGAM:
        is64 = false;
        break;
    case MH_MAGIC_64:
        is64 = true;
        r.swap = true;
        break;
    case MH_CIGAM_64:
        is64 = true;
        break;
    case FAT_MAGIC:
    case FAT_CIGAM:
        objld_fail(err, "012", "fat/universal Mach-O containers are not supported");
        return false;
    default:
        objld_fail(err, "007", "not a Mach-O object");
        return false;
    }
    size_t hdr_size = is64 ? 32 : 28;
    if (!have(len, 0, hdr_size)) {
        objld_fail(err, "008", "truncated Mach-O header");
        return false;
    }
    uint32_t cputype = rd32(&r, 4);
    uint32_t cpusubtype = rd32(&r, 8);
    uint32_t filetype = rd32(&r, 12);
    uint32_t ncmds = rd32(&r, 16);
    uint32_t sizeofcmds = rd32(&r, 20);
    uint32_t flags = rd32(&r, 24);

    o->fmt = TOBJ_FMT_MACHO;
    o->bits = is64 ? 64 : 32;
    o->big_endian = r.swap;
    o->raw_machine = cputype;
    o->macho_cpusubtype = cpusubtype;
    o->macho_filetype = filetype;
    o->macho_flags = flags;
    o->raw = data;
    o->raw_len = len;
    o->cpu = cputype == 7
                 ? TOBJ_CPU_I386
                 : (cputype == 0x01000007u
                        ? TOBJ_CPU_X86_64
                        : (cputype == 12
                               ? TOBJ_CPU_ARM
                               : (cputype == 0x0100000cu ? TOBJ_CPU_ARM64 : TOBJ_CPU_UNKNOWN)));

    if (ncmds > 4096 || !have(len, hdr_size, sizeofcmds)) {
        objld_fail(err, "008", "Mach-O load command area is truncated");
        return false;
    }

    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    bool has_symtab = false;
    uint32_t main_entryoff = 0;
    bool has_main = false;

    uint64_t off = hdr_size;
    for (uint32_t i = 0; i < ncmds; i++) {
        if (!have(len, off, 8)) {
            objld_fail(err, "008", "load command %u is truncated", i);
            return false;
        }
        uint32_t cmd = rd32(&r, off);
        uint32_t cmdsize = rd32(&r, off + 4);
        if (cmdsize < 8 || !have(len, off, cmdsize)) {
            objld_fail(err, "008", "load command %u has an invalid size", i);
            return false;
        }
        o->cmds = (TobjLoadCmd *)tatum_xrealloc(o->cmds, (o->n_cmds + 1) * sizeof *o->cmds);
        o->cmds[o->n_cmds].cmd = cmd;
        o->cmds[o->n_cmds].cmdsize = cmdsize;
        o->cmds[o->n_cmds].raw = data + off;
        o->n_cmds++;

        if (cmd == LC_SEGMENT || cmd == LC_SEGMENT_64) {
            bool seg64 = cmd == LC_SEGMENT_64;
            size_t seg_hdr = seg64 ? 72u : 56u;
            size_t sec_size = seg64 ? 80u : 68u;
            if (cmdsize < seg_hdr) {
                objld_fail(err, "008", "segment command %u is truncated", i);
                return false;
            }
            TobjSegment seg;
            memset(&seg, 0, sizeof seg);
            seg.name = fixed_name(data + off + 8, 16);
            if (seg64) {
                seg.vmaddr = rd64(&r, off + 24);
                seg.vmsize = rd64(&r, off + 32);
                seg.fileoff = rd64(&r, off + 40);
                seg.filesize = rd64(&r, off + 48);
                seg.maxprot = rd32(&r, off + 56);
                seg.initprot = rd32(&r, off + 60);
                seg.nsects = rd32(&r, off + 64);
                seg.flags = rd32(&r, off + 68);
            } else {
                seg.vmaddr = rd32(&r, off + 24);
                seg.vmsize = rd32(&r, off + 28);
                seg.fileoff = rd32(&r, off + 32);
                seg.filesize = rd32(&r, off + 36);
                seg.maxprot = rd32(&r, off + 40);
                seg.initprot = rd32(&r, off + 44);
                seg.nsects = rd32(&r, off + 48);
                seg.flags = rd32(&r, off + 52);
            }
            if ((uint64_t)seg_hdr + (uint64_t)seg.nsects * sec_size > cmdsize) {
                objld_fail(err, "008", "segment command %u overruns its sections", i);
                return false;
            }
            uint32_t nsects = seg.nsects;
            uint64_t so = off + seg_hdr;
            for (uint32_t k = 0; k < nsects; k++, so += sec_size) {
                TobjSection *s = objld_add_section(o);
                uint8_t sectname[17];
                memcpy(sectname, data + so, 16);
                sectname[16] = 0;
                s->name = fixed_name(data + so, 16);
                uint64_t addr, size;
                uint32_t foffset, align, reloff, nreloc, sflags;
                uint32_t res1, res2, res3 = 0;
                if (seg64) {
                    addr = rd64(&r, so + 32);
                    size = rd64(&r, so + 40);
                    foffset = rd32(&r, so + 48);
                    align = rd32(&r, so + 52);
                    reloff = rd32(&r, so + 56);
                    nreloc = rd32(&r, so + 60);
                    sflags = rd32(&r, so + 64);
                    res1 = rd32(&r, so + 68);
                    res2 = rd32(&r, so + 72);
                    res3 = rd32(&r, so + 76);
                } else {
                    addr = rd32(&r, so + 32);
                    size = rd32(&r, so + 36);
                    foffset = rd32(&r, so + 40);
                    align = rd32(&r, so + 44);
                    reloff = rd32(&r, so + 48);
                    nreloc = rd32(&r, so + 52);
                    sflags = rd32(&r, so + 56);
                    res1 = rd32(&r, so + 60);
                    res2 = rd32(&r, so + 64);
                }
                char segname[17];
                memcpy(segname, data + so + 16, 16);
                segname[16] = 0;
                if (!s->name[0]) {
                    free(s->name);
                    s->name = str_dup(segname);
                }
                memcpy(s->macho_segname, segname, 17);
                s->macho_align_pow = align;
                s->macho_reloff = reloff;
                s->macho_reserved1 = res1;
                s->macho_reserved2 = res2;
                s->macho_reserved3 = res3;
                s->type = sflags;
                s->raw_flags = sflags;
                s->addr = addr;
                s->size = size;
                s->offset = foffset;
                s->addralign = align ? (1u << align) : 0;
                s->flags = macho_sec_flags(data + so, sflags, segname);
                uint32_t zero_fill =
                    (sflags & S_TYPE_MASK) == S_ZEROFILL || (sflags & S_TYPE_MASK) == S_GB_ZEROFILL;
                if (!zero_fill && size && foffset && have(len, foffset, size)) {
                    s->data = (uint8_t *)tatum_xmalloc((size_t)size);
                    memcpy(s->data, data + foffset, (size_t)size);
                    s->data_len = (size_t)size;
                }
                if (nreloc && reloff && have(len, reloff, (uint64_t)nreloc * 8)) {
                    for (uint32_t q = 0; q < nreloc; q++) {
                        uint64_t ro = (uint64_t)reloff + (uint64_t)q * 8;
                        uint32_t word0 = rd32(&r, ro);
                        uint32_t word1 = rd32(&r, ro + 4);
                        TobjReloc *rel = objld_add_reloc(s);
                        rel->offset = word0;
                        rel->macho_raw_word1 = word1;
                        rel->has_macho_raw = true;
                        /* Packed relocation word: symbolnum:24, pcrel:1,
                         * length:2, extern:1, type:4. */
                        uint32_t symnum = word1 & 0x00ffffffu;
                        bool is_extern = (word1 >> 27) & 1u;
                        rel->type = (word1 >> 28) & 0xfu;
                        /* Extern relocations name a symbol-table index; local
                         * ones carry a section ordinal in `addend`. */
                        rel->sym = is_extern ? symnum : TOBJ_SYM_NONE;
                        rel->addend = is_extern ? 0 : (int64_t)symnum;
                        rel->has_addend = false;
                    }
                }
            }
            o->segs = (TobjSegment *)tatum_xrealloc(o->segs, (o->n_segs + 1) * sizeof *o->segs);
            o->segs[o->n_segs++] = seg;
        } else if (cmd == LC_SYMTAB) {
            if (cmdsize < 24) {
                objld_fail(err, "008", "LC_SYMTAB is truncated");
                return false;
            }
            symoff = rd32(&r, off + 8);
            nsyms = rd32(&r, off + 12);
            stroff = rd32(&r, off + 16);
            strsize = rd32(&r, off + 20);
            has_symtab = true;
        } else if (cmd == LC_MAIN) {
            if (cmdsize >= 16) {
                main_entryoff = rd32(&r, off + 8);
                has_main = true;
            }
        }
        off += cmdsize;
    }

    if (has_symtab && nsyms) {
        size_t nl_size = is64 ? 16u : 12u;
        if (!have(len, symoff, (uint64_t)nsyms * nl_size) || !have(len, stroff, strsize)) {
            objld_fail(err, "009", "Mach-O symbol table lies outside the file");
            return false;
        }
        size_t symtab_bytes = (size_t)nsyms * nl_size;
        o->macho_symtab_raw = (uint8_t *)tatum_xmalloc(symtab_bytes ? symtab_bytes : 1);
        memcpy(o->macho_symtab_raw, data + symoff, symtab_bytes);
        o->macho_symtab_n = nsyms;
        if (strsize) {
            o->macho_strtab_raw = (uint8_t *)tatum_xmalloc(strsize);
            memcpy(o->macho_strtab_raw, data + stroff, strsize);
            o->macho_strtab_len = strsize;
        }
        const uint8_t *strtab = data + stroff;
        for (uint32_t i = 0; i < nsyms; i++) {
            uint64_t no = (uint64_t)symoff + (uint64_t)i * nl_size;
            uint32_t strx = rd32(&r, no);
            uint8_t ntype = data[no + 4];
            uint8_t nsect = data[no + 5];
            uint16_t ndesc = rd16(&r, no + 6);
            uint64_t nvalue = is64 ? rd64(&r, no + 8) : rd32(&r, no + 8);
            TobjSymbol *s = objld_add_symbol(o);
            const char *nm = NULL;
            if (strx < strsize) {
                const char *p = (const char *)strtab + strx;
                if (memchr(p, '\0', strsize - strx)) {
                    nm = p;
                }
            }
            s->name = str_dup(nm ? nm : "");
            s->value = nvalue;
            s->size = 0;
            uint8_t base = ntype & N_TYPE;
            if (base == N_UNDF && nvalue == 0) {
                s->shndx = TOBJ_SHN_UNDEF;
            } else if (base == N_ABS) {
                s->shndx = TOBJ_SHN_ABS;
            } else if (base == N_SECT && nsect >= 1) {
                s->shndx = (uint32_t)nsect - 1;
            } else {
                s->shndx = TOBJ_SHN_UNDEF;
            }
            if (ntype & N_EXT) {
                s->bind = TOBJ_BIND_GLOBAL;
            } else {
                s->bind = TOBJ_BIND_LOCAL;
            }
            if (ntype & N_PEXT) {
                s->vis = TOBJ_VIS_HIDDEN;
            } else {
                s->vis = TOBJ_VIS_DEFAULT;
            }
            if (ntype & N_STAB) {
                s->type = TOBJ_TYPE_DEBUG;
                s->bind = TOBJ_BIND_LOCAL;
                s->vis = TOBJ_VIS_DEFAULT;
            } else if (base == N_SECT && s->shndx < o->n_secs &&
                       (o->secs[s->shndx].flags & TOBJ_SEC_CODE)) {
                s->type = TOBJ_TYPE_FUNC;
            } else if (base == N_SECT) {
                s->type = TOBJ_TYPE_OBJECT;
            } else {
                s->type = TOBJ_TYPE_NOTYPE;
            }
            s->other = (uint8_t)((ndesc >> 8) & 0xff);
            s->raw_type = ntype;
            s->table = 0;
        }
    }

    if (has_main && main_entryoff) {
        for (size_t i = 0; i < o->n_segs; i++) {
            const TobjSegment *seg = &o->segs[i];
            if ((uint64_t)main_entryoff >= seg->fileoff &&
                (uint64_t)main_entryoff < seg->fileoff + seg->filesize) {
                o->entry = seg->vmaddr + ((uint64_t)main_entryoff - seg->fileoff);
                break;
            }
        }
    }
    return true;
}
