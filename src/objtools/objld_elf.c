/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objld_elf.c — ELF32 / ELF64 reader for the object model (ADR-0314 D3).
 *
 * Reads the file header, program headers, the section table (including the
 * extended-numbering escape), section payloads, both symbol tables and every
 * relocation section. All offsets are bounds-checked before they are used;
 * a failed check reports "008" (truncated header) or "009" (section out of
 * bounds) and leaves `o` to the caller's `tobj_free`.
 */

#include "objtools/objld.h"

#include "alloc.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

#define EHDR32_SIZE 52u
#define EHDR64_SIZE 64u
#define SHDR32_SIZE 40u
#define SHDR64_SIZE 64u
#define SYM32_SIZE 16u
#define SYM64_SIZE 24u
#define PHDR32_SIZE 32u
#define PHDR64_SIZE 56u

enum {
    SHT_NULL = 0,
    SHT_PROGBITS = 1,
    SHT_SYMTAB = 2,
    SHT_STRTAB = 3,
    SHT_RELA = 4,
    SHT_HASH = 5,
    SHT_DYNAMIC = 6,
    SHT_NOTE = 7,
    SHT_NOBITS = 8,
    SHT_REL = 9,
    SHT_SHLIB = 10,
    SHT_DYNSYM = 11,
    SHT_GROUP = 17,
    SHT_SYMTAB_SHNDX = 18
};

enum { SHF_WRITE = 0x1u, SHF_ALLOC = 0x2u, SHF_EXECINSTR = 0x4u, SHF_TLS = 0x400u };

typedef struct {
    const uint8_t *data;
    size_t len;
    bool be;
} ElfRead;

static bool have(const ElfRead *r, uint64_t off, uint64_t n) {
    return off <= r->len && n <= (uint64_t)r->len - off;
}

static uint16_t rd16(const ElfRead *r, uint64_t off) {
    const uint8_t *p = r->data + off;
    return r->be ? (uint16_t)(((uint16_t)p[0] << 8) | p[1]) : (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const ElfRead *r, uint64_t off) {
    const uint8_t *p = r->data + off;
    if (!r->be) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
               ((uint32_t)p[3] << 24);
    }
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint64_t rd64(const ElfRead *r, uint64_t off) {
    if (!r->be) {
        return (uint64_t)rd32(r, off) | ((uint64_t)rd32(r, off + 4) << 32);
    }
    return ((uint64_t)rd32(r, off) << 32) | (uint64_t)rd32(r, off + 4);
}

/* shdr / sym / phdr views, decoded on demand. */
typedef struct {
    uint32_t name;
    uint32_t type;
    uint64_t flags;
    uint64_t addr;
    uint64_t offset;
    uint64_t size;
    uint32_t link;
    uint32_t info;
    uint64_t addralign;
    uint64_t entsize;
} Shdr;

static bool read_shdr(const ElfRead *r, int bits, uint64_t off, Shdr *sh) {
    size_t size = bits == 64 ? SHDR64_SIZE : SHDR32_SIZE;
    if (!have(r, off, size)) {
        return false;
    }
    memset(sh, 0, sizeof *sh);
    sh->name = rd32(r, off);
    sh->type = rd32(r, off + 4);
    if (bits == 64) {
        sh->flags = rd64(r, off + 8);
        sh->addr = rd64(r, off + 16);
        sh->offset = rd64(r, off + 24);
        sh->size = rd64(r, off + 32);
        sh->link = rd32(r, off + 40);
        sh->info = rd32(r, off + 44);
        sh->addralign = rd64(r, off + 48);
        sh->entsize = rd64(r, off + 56);
    } else {
        sh->flags = rd32(r, off + 8);
        sh->addr = rd32(r, off + 12);
        sh->offset = rd32(r, off + 16);
        sh->size = rd32(r, off + 20);
        sh->link = rd32(r, off + 24);
        sh->info = rd32(r, off + 28);
        sh->addralign = rd32(r, off + 32);
        sh->entsize = rd32(r, off + 36);
    }
    return true;
}

static const char *str_at(const uint8_t *tab, size_t tab_len, uint32_t off) {
    if (!tab || off >= tab_len) {
        return NULL;
    }
    const char *s = (const char *)tab + off;
    size_t left = tab_len - off;
    return memchr(s, '\0', left) ? s : NULL;
}

static uint32_t elf_flags_to_sec(const Shdr *sh, const char *name) {
    uint32_t f = 0;
    if (sh->type == SHT_NOBITS) {
        f |= TOBJ_SEC_BSS;
    }
    if (sh->flags & SHF_EXECINSTR) {
        f |= TOBJ_SEC_CODE;
    }
    if (sh->flags & SHF_ALLOC) {
        if (sh->flags & SHF_WRITE) {
            f |= TOBJ_SEC_DATA;
        } else if (!(f & TOBJ_SEC_CODE)) {
            f |= TOBJ_SEC_RODATA;
        }
    }
    if (sh->flags & SHF_TLS) {
        f |= TOBJ_SEC_TLS;
    }
    switch (sh->type) {
    case SHT_SYMTAB:
    case SHT_STRTAB:
    case SHT_RELA:
    case SHT_REL:
    case SHT_HASH:
    case SHT_DYNAMIC:
    case SHT_DYNSYM:
    case SHT_GROUP:
    case SHT_SYMTAB_SHNDX:
        f |= TOBJ_SEC_INFO;
        break;
    default:
        break;
    }
    if (name && strncmp(name, ".debug", 6) == 0) {
        f |= TOBJ_SEC_DEBUG;
    }
    return f;
}

#define ELF_MAX_SECTIONS 65536u
#define ELF_MAX_SYMBOLS (1u << 24)

bool objld_load_elf(const uint8_t *data, size_t len, Tobj *o, TobjError *err) {
    if (len < 16) {
        objld_fail(err, "008", "truncated ELF identification");
        return false;
    }
    int cls = data[4];
    if (data[0] != 0x7f || data[1] != 'E' || data[2] != 'L' || data[3] != 'F' ||
        (cls != 1 && cls != 2) || (data[5] != 1 && data[5] != 2)) {
        objld_fail(err, "007", "not an ELF object");
        return false;
    }
    ElfRead r = {data, len, data[5] == 2};
    int bits = cls == 2 ? 64 : 32;
    if (!have(&r, 0, bits == 64 ? EHDR64_SIZE : EHDR32_SIZE)) {
        objld_fail(err, "008", "truncated ELF header");
        return false;
    }

    uint16_t e_type = rd16(&r, 16);
    uint16_t e_machine = rd16(&r, 18);
    uint64_t e_entry = bits == 64 ? rd64(&r, 24) : rd32(&r, 24);
    uint64_t e_phoff = bits == 64 ? rd64(&r, 32) : rd32(&r, 28);
    uint64_t e_shoff = bits == 64 ? rd64(&r, 40) : rd32(&r, 32);
    uint32_t e_flags = bits == 64 ? rd32(&r, 48) : rd32(&r, 36);
    uint16_t e_phentsize = rd16(&r, bits == 64 ? 54 : 42);
    uint16_t e_phnum = rd16(&r, bits == 64 ? 56 : 44);
    uint16_t e_shentsize = rd16(&r, bits == 64 ? 58 : 46);
    uint32_t e_shnum = rd16(&r, bits == 64 ? 60 : 48);
    uint32_t e_shstrndx = rd16(&r, bits == 64 ? 62 : 50);

    o->fmt = TOBJ_FMT_ELF;
    o->bits = bits;
    o->big_endian = r.be;
    o->raw_machine = e_machine;
    o->file_flags = e_flags;
    o->entry = e_entry;
    o->elf_type = e_type;
    o->elf_osabi = data[7];
    o->elf_abiversion = data[8];
    o->elf_shstrndx = e_shstrndx;
    o->raw = data;
    o->raw_len = len;
    switch (e_machine) {
    case 3:
        o->cpu = TOBJ_CPU_I386;
        break;
    case 62:
        o->cpu = TOBJ_CPU_X86_64;
        break;
    case 40:
        o->cpu = TOBJ_CPU_ARM;
        break;
    case 183:
        o->cpu = TOBJ_CPU_ARM64;
        break;
    default:
        o->cpu = TOBJ_CPU_UNKNOWN;
        break;
    }

    /* Program headers (`-p` shows them; images are not otherwise needed). */
    if (e_phoff && e_phnum && e_phentsize >= (bits == 64 ? PHDR64_SIZE : PHDR32_SIZE)) {
        for (uint32_t i = 0; i < e_phnum; i++) {
            uint64_t off = e_phoff + (uint64_t)i * e_phentsize;
            if (!have(&r, off, e_phentsize)) {
                break;
            }
            TobjPhdr ph;
            memset(&ph, 0, sizeof ph);
            ph.type = rd32(&r, off);
            if (bits == 64) {
                ph.flags = rd32(&r, off + 4);
                ph.offset = rd64(&r, off + 8);
                ph.vaddr = rd64(&r, off + 16);
                ph.paddr = rd64(&r, off + 24);
                ph.filesz = rd64(&r, off + 32);
                ph.memsz = rd64(&r, off + 40);
                ph.align = rd64(&r, off + 48);
            } else {
                ph.offset = rd32(&r, off + 4);
                ph.vaddr = rd32(&r, off + 8);
                ph.paddr = rd32(&r, off + 12);
                ph.filesz = rd32(&r, off + 16);
                ph.memsz = rd32(&r, off + 20);
                ph.flags = rd32(&r, off + 24);
                ph.align = rd32(&r, off + 28);
            }
            o->phdrs = (TobjPhdr *)tatum_xrealloc(o->phdrs, (o->n_phdrs + 1) * sizeof *o->phdrs);
            o->phdrs[o->n_phdrs++] = ph;
        }
    }

    if (e_shoff == 0) {
        /* Relocatable-with-no-sections is legal but carries nothing to show. */
        return true;
    }
    if (e_shentsize < (bits == 64 ? SHDR64_SIZE : SHDR32_SIZE)) {
        objld_fail(err, "008", "ELF section header entry size %u is too small", e_shentsize);
        return false;
    }

    Shdr sh0;
    if (!read_shdr(&r, bits, e_shoff, &sh0)) {
        objld_fail(err, "008", "ELF section table lies outside the file");
        return false;
    }
    if (e_shnum == 0) {
        e_shnum = (uint32_t)sh0.size; /* extended numbering */
    }
    if (e_shstrndx == TOBJ_SHN_XINDEX) {
        e_shstrndx = sh0.link;
        o->elf_shstrndx = e_shstrndx;
    }
    if (e_shnum == 0) {
        return true;
    }
    if (e_shnum > ELF_MAX_SECTIONS) {
        objld_fail(err, "009", "ELF section count %u exceeds the support limit", e_shnum);
        return false;
    }
    if (!have(&r, e_shoff, (uint64_t)e_shnum * e_shentsize)) {
        objld_fail(err, "008", "ELF section table is truncated");
        return false;
    }

    Shdr *shdrs = (Shdr *)tatum_xmalloc(e_shnum * sizeof *shdrs);
    for (uint32_t i = 0; i < e_shnum; i++) {
        if (!read_shdr(&r, bits, e_shoff + (uint64_t)i * e_shentsize, &shdrs[i])) {
            free(shdrs);
            objld_fail(err, "008", "ELF section header %u is truncated", i);
            return false;
        }
    }

    const uint8_t *strtab = NULL;
    size_t strtab_len = 0;
    if (e_shstrndx < e_shnum && shdrs[e_shstrndx].type == SHT_STRTAB &&
        have(&r, shdrs[e_shstrndx].offset, shdrs[e_shstrndx].size)) {
        strtab = data + shdrs[e_shstrndx].offset;
        strtab_len = (size_t)shdrs[e_shstrndx].size;
    }

    for (uint32_t i = 0; i < e_shnum; i++) {
        TobjSection *s = objld_add_section(o);
        s->type = shdrs[i].type;
        s->raw_flags = (uint32_t)shdrs[i].flags;
        s->addr = shdrs[i].addr;
        s->size = shdrs[i].size;
        s->offset = shdrs[i].offset;
        s->addralign = shdrs[i].addralign;
        s->entsize = shdrs[i].entsize;
        s->link = shdrs[i].link;
        s->info = shdrs[i].info;
        const char *nm = str_at(strtab, strtab_len, shdrs[i].name);
        s->name = str_dup(nm && nm[0] ? nm : (i == 0 ? "" : "(unnamed)"));
        s->flags = elf_flags_to_sec(&shdrs[i], s->name);
        if (shdrs[i].type != SHT_NOBITS && shdrs[i].size > 0) {
            if (!have(&r, shdrs[i].offset, shdrs[i].size)) {
                free(shdrs);
                objld_fail(err, "009", "section '%s' payload lies outside the file", s->name);
                return false;
            }
            s->data = (uint8_t *)tatum_xmalloc((size_t)shdrs[i].size);
            memcpy(s->data, data + shdrs[i].offset, (size_t)shdrs[i].size);
            s->data_len = (size_t)shdrs[i].size;
        }
    }

    /* Symbol tables. `sym_base[i]` is the index of section i's first symbol in
     * the combined list, or TOBJ_SYM_NONE when section i is not a symbol table. */
    uint32_t *sym_base = (uint32_t *)tatum_xmalloc(e_shnum * sizeof *sym_base);
    for (uint32_t i = 0; i < e_shnum; i++) {
        sym_base[i] = TOBJ_SYM_NONE;
    }
    for (uint32_t i = 0; i < e_shnum; i++) {
        const Shdr *sh = &shdrs[i];
        if (sh->type != SHT_SYMTAB && sh->type != SHT_DYNSYM) {
            continue;
        }
        size_t entsize = bits == 64 ? SYM64_SIZE : SYM32_SIZE;
        if (sh->entsize && sh->entsize < entsize) {
            continue; /* malformed: skip rather than guess */
        }
        const uint8_t *stab = NULL;
        size_t stab_len = 0;
        if (sh->link < e_shnum && shdrs[sh->link].type == SHT_STRTAB &&
            have(&r, shdrs[sh->link].offset, shdrs[sh->link].size)) {
            stab = data + shdrs[sh->link].offset;
            stab_len = (size_t)shdrs[sh->link].size;
        }
        uint64_t count = sh->size / entsize;
        if (count > ELF_MAX_SYMBOLS) {
            free(sym_base);
            free(shdrs);
            objld_fail(err, "009", "symbol table %u holds too many entries", i);
            return false;
        }
        sym_base[i] = (uint32_t)o->n_syms;
        for (uint64_t k = 0; k < count; k++) {
            uint64_t off = sh->offset + k * entsize;
            TobjSymbol *sym = objld_add_symbol(o);
            uint32_t name_off;
            uint8_t info, other;
            uint32_t shndx;
            uint64_t value, size;
            if (bits == 64) {
                name_off = rd32(&r, off);
                info = data[off + 4];
                other = data[off + 5];
                shndx = rd16(&r, off + 6);
                value = rd64(&r, off + 8);
                size = rd64(&r, off + 16);
            } else {
                name_off = rd32(&r, off);
                value = rd32(&r, off + 4);
                size = rd32(&r, off + 8);
                info = data[off + 12];
                other = data[off + 13];
                shndx = rd16(&r, off + 14);
            }
            const char *nm = str_at(stab, stab_len, name_off);
            sym->name = str_dup(nm ? nm : "");
            sym->value = value;
            sym->size = size;
            sym->shndx = shndx;
            sym->bind = objld_bind_from_elf((uint8_t)(info >> 4));
            sym->type = objld_type_from_elf((uint8_t)(info & 0xfu));
            sym->vis = objld_vis_from_elf(other);
            sym->other = other;
            sym->raw_type = info;
            sym->table = sh->type == SHT_DYNSYM ? 1 : 0;
        }
    }

    /* Relocations: SHT_REL / SHT_RELA name their target in sh_info and their
     * symbol table in sh_link. */
    for (uint32_t i = 0; i < e_shnum; i++) {
        const Shdr *sh = &shdrs[i];
        if (sh->type != SHT_REL && sh->type != SHT_RELA) {
            continue;
        }
        if (sh->info >= e_shnum) {
            continue;
        }
        TobjSection *target = &o->secs[sh->info];
        size_t entsize = sh->type == SHT_RELA ? (bits == 64 ? 24u : 12u) : (bits == 64 ? 16u : 8u);
        if (sh->entsize && sh->entsize < entsize) {
            continue;
        }
        uint32_t base = sh->link < e_shnum ? sym_base[sh->link] : TOBJ_SYM_NONE;
        uint64_t count = sh->size / entsize;
        if (!have(&r, sh->offset, sh->size)) {
            free(sym_base);
            free(shdrs);
            objld_fail(err, "009", "relocation section '%s' payload lies outside the file",
                       o->secs[i].name);
            return false;
        }
        for (uint64_t k = 0; k < count; k++) {
            uint64_t off = sh->offset + k * entsize;
            TobjReloc *rel = objld_add_reloc(target);
            uint64_t info;
            if (bits == 64) {
                rel->offset = rd64(&r, off);
                info = rd64(&r, off + 8);
            } else {
                rel->offset = rd32(&r, off);
                info = rd32(&r, off + 4);
            }
            uint32_t sym = bits == 64 ? (uint32_t)(info >> 32) : (uint32_t)(info >> 8);
            rel->type = bits == 64 ? (uint32_t)(info & 0xffffffffu) : (uint32_t)(info & 0xffu);
            if (base != TOBJ_SYM_NONE && (size_t)base + sym < o->n_syms) {
                rel->sym = base + sym;
            }
            if (sh->type == SHT_RELA) {
                rel->addend =
                    bits == 64 ? (int64_t)rd64(&r, off + 16) : (int64_t)(int32_t)rd32(&r, off + 8);
                rel->has_addend = true;
            }
        }
    }

    free(sym_base);
    free(shdrs);
    return true;
}
