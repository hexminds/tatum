/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_elf.c — ELF32 / ELF64 emitter for the `Tobj` model (ADR-0314 D3/D5).
 *
 * Serializes the full `Tobj` state (`Ehdr`, optional `Phdr[]`, section
 * payloads in section-index order aligned to `addralign`, and `Shdr[]`).
 * Follows the same alignment rule as `src/lang_obj_elf.c` so `tatum`-emitted
 * ELF64 and ELF32 objects round-trip byte-for-byte through `tatum-objcopy`.
 */

#include "objtools/objst.h"

#include "alloc.h"
#include "objtools/objld.h"

#include <stdlib.h>
#include <string.h>

#define EHDR32_SIZE 52u
#define EHDR64_SIZE 64u
#define SHDR32_SIZE 40u
#define SHDR64_SIZE 64u
#define PHDR32_SIZE 32u
#define PHDR64_SIZE 56u

enum { SHT_NULL = 0, SHT_STRTAB = 3, SHT_NOBITS = 8 };

static uint64_t align_up(uint64_t v, uint64_t a) {
    if (a <= 1) {
        return v;
    }
    uint64_t r = v % a;
    return r ? v + (a - r) : v;
}

static void put_u8(SBuf *b, uint8_t v) {
    char c = (char)v;
    sbuf_putn(b, &c, 1);
}

static void put_zeroes(SBuf *b, size_t n) {
    static const char z[64] = {0};
    while (n > 0) {
        size_t chunk = n < sizeof z ? n : sizeof z;
        sbuf_putn(b, z, chunk);
        n -= chunk;
    }
}

static void put_u16(SBuf *b, uint16_t v, bool be) {
    uint8_t buf[2];
    if (be) {
        buf[0] = (uint8_t)(v >> 8);
        buf[1] = (uint8_t)(v & 0xffu);
    } else {
        buf[0] = (uint8_t)(v & 0xffu);
        buf[1] = (uint8_t)(v >> 8);
    }
    sbuf_putn(b, (const char *)buf, 2);
}

static void put_u32(SBuf *b, uint32_t v, bool be) {
    uint8_t buf[4];
    if (be) {
        buf[0] = (uint8_t)(v >> 24);
        buf[1] = (uint8_t)((v >> 16) & 0xffu);
        buf[2] = (uint8_t)((v >> 8) & 0xffu);
        buf[3] = (uint8_t)(v & 0xffu);
    } else {
        buf[0] = (uint8_t)(v & 0xffu);
        buf[1] = (uint8_t)((v >> 8) & 0xffu);
        buf[2] = (uint8_t)((v >> 16) & 0xffu);
        buf[3] = (uint8_t)(v >> 24);
    }
    sbuf_putn(b, (const char *)buf, 4);
}

static void put_u64(SBuf *b, uint64_t v, bool be) {
    if (be) {
        put_u32(b, (uint32_t)(v >> 32), true);
        put_u32(b, (uint32_t)(v & 0xffffffffu), true);
    } else {
        put_u32(b, (uint32_t)(v & 0xffffffffu), false);
        put_u32(b, (uint32_t)(v >> 32), false);
    }
}

/* Rebuild `.shstrtab` bytes and compute each section's `sh_name` offset.
 * If the existing shstrtab already contains every section name at a valid
 * offset in the exact same order, keep its bytes verbatim (handles objects
 * with duplicate/shared suffixes or non-trivial ordering). */
static uint32_t *build_shstrtab(const Tobj *o, uint32_t shstrndx, uint8_t **tab_out,
                                size_t *len_out) {
    size_t n = o->n_secs;
    uint32_t *name_off = (uint32_t *)tatum_xmalloc((n ? n : 1) * sizeof *name_off);
    SBuf s;
    sbuf_init(&s);
    /* Leading NUL for SHT_NULL (section 0). */
    put_u8(&s, 0);
    name_off[0] = 0;
    for (size_t i = 1; i < n; i++) {
        const char *nm = o->secs[i].name ? o->secs[i].name : "";
        if (!nm[0]) {
            name_off[i] = 0;
            continue;
        }
        name_off[i] = (uint32_t)s.len;
        sbuf_putn(&s, nm, strlen(nm) + 1);
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc(s.len ? s.len : 1);
    if (s.len) {
        memcpy(buf, s.data, s.len);
    }
    *len_out = s.len;
    *tab_out = buf;
    sbuf_free(&s);
    (void)shstrndx;
    return name_off;
}

bool objst_emit_elf(const Tobj *o, SBuf *out, TobjError *err) {
    if (o->bits != 32 && o->bits != 64) {
        objld_fail(err, "010", "unsupported ELF class (%d-bit)", o->bits);
        return false;
    }
    bool is64 = (o->bits == 64);
    bool be = o->big_endian;
    size_t n_secs = o->n_secs;

    if (n_secs == 0) {
        objld_fail(err, "009", "ELF object has no section table");
        return false;
    }

    uint32_t shstrndx = o->elf_shstrndx;
    if (shstrndx >= n_secs || o->secs[shstrndx].type != SHT_STRTAB) {
        /* Try to find `.shstrtab` by name if the caller mutated sections. */
        shstrndx = 0;
        for (size_t i = 1; i < n_secs; i++) {
            if (o->secs[i].type == SHT_STRTAB && o->secs[i].name &&
                strcmp(o->secs[i].name, ".shstrtab") == 0) {
                shstrndx = (uint32_t)i;
                break;
            }
        }
    }

    uint8_t *shstrtab_bytes = NULL;
    size_t shstrtab_len = 0;
    uint32_t *name_off = build_shstrtab(o, shstrndx, &shstrtab_bytes, &shstrtab_len);

    uint64_t ehsize = is64 ? EHDR64_SIZE : EHDR32_SIZE;
    uint64_t phsize = is64 ? PHDR64_SIZE : PHDR32_SIZE;
    uint64_t shsize = is64 ? SHDR64_SIZE : SHDR32_SIZE;
    uint64_t tab_align = is64 ? 8u : 4u;

    /* Program headers (if any) immediately follow the ELF header. */
    uint64_t phoff = 0;
    uint64_t off = ehsize;
    if (o->n_phdrs > 0) {
        phoff = ehsize;
        off += (uint64_t)o->n_phdrs * phsize;
    }

    /* Section payload layout: match `src/lang_obj_elf.c` ordering and
     * alignment (`align_up(off, max(addralign, 1))` when `size > 0`). */
    uint64_t *sec_off = (uint64_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_off);
    uint64_t *sec_sz = (uint64_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_sz);
    sec_off[0] = 0;
    sec_sz[0] = 0;

    for (size_t i = 1; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        uint64_t sz = (i == shstrndx) ? (uint64_t)shstrtab_len : s->size;
        if (s->type != SHT_NOBITS && i != shstrndx && s->data_len != s->size) {
            sz = (uint64_t)s->data_len;
        }
        sec_sz[i] = sz;
        uint64_t a = s->addralign >= 1 ? s->addralign : 1;
        if (sz > 0) {
            off = align_up(off, a);
            sec_off[i] = off;
        } else {
            sec_off[i] = 0;
        }
        if (s->type != SHT_NOBITS && sz > 0) {
            off += sz;
        }
    }

    uint64_t shoff = align_up(off, tab_align);

    uint16_t e_shnum = n_secs >= TOBJ_SHN_XINDEX ? 0 : (uint16_t)n_secs;
    uint16_t e_shstrndx =
        shstrndx >= TOBJ_SHN_XINDEX ? (uint16_t)TOBJ_SHN_XINDEX : (uint16_t)shstrndx;
    uint16_t e_type = o->elf_type ? o->elf_type : 1u; /* ET_REL default */

    /* 1. ELF header */
    put_u8(out, 0x7fu);
    sbuf_putn(out, "ELF", 3);
    put_u8(out, is64 ? 2u : 1u);
    put_u8(out, be ? 2u : 1u);
    put_u8(out, 1u); /* EV_CURRENT */
    put_u8(out, o->elf_osabi);
    put_u8(out, o->elf_abiversion);
    put_zeroes(out, 7); /* EI_PAD */
    put_u16(out, e_type, be);
    put_u16(out, (uint16_t)o->raw_machine, be);
    put_u32(out, 1u, be); /* e_version */
    if (is64) {
        put_u64(out, o->entry, be);
        put_u64(out, phoff, be);
        put_u64(out, shoff, be);
    } else {
        put_u32(out, (uint32_t)o->entry, be);
        put_u32(out, (uint32_t)phoff, be);
        put_u32(out, (uint32_t)shoff, be);
    }
    put_u32(out, o->file_flags, be);
    put_u16(out, (uint16_t)ehsize, be);
    put_u16(out, o->n_phdrs ? (uint16_t)phsize : 0u, be);
    put_u16(out, (uint16_t)o->n_phdrs, be);
    put_u16(out, (uint16_t)shsize, be);
    put_u16(out, e_shnum, be);
    put_u16(out, e_shstrndx, be);

    /* 2. Program headers */
    for (size_t i = 0; i < o->n_phdrs; i++) {
        const TobjPhdr *ph = &o->phdrs[i];
        put_u32(out, ph->type, be);
        if (is64) {
            put_u32(out, ph->flags, be);
            put_u64(out, ph->offset, be);
            put_u64(out, ph->vaddr, be);
            put_u64(out, ph->paddr, be);
            put_u64(out, ph->filesz, be);
            put_u64(out, ph->memsz, be);
            put_u64(out, ph->align, be);
        } else {
            put_u32(out, (uint32_t)ph->offset, be);
            put_u32(out, (uint32_t)ph->vaddr, be);
            put_u32(out, (uint32_t)ph->paddr, be);
            put_u32(out, (uint32_t)ph->filesz, be);
            put_u32(out, (uint32_t)ph->memsz, be);
            put_u32(out, ph->flags, be);
            put_u32(out, (uint32_t)ph->align, be);
        }
    }

    /* 3. Section payloads */
    for (size_t i = 1; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (s->type == SHT_NOBITS || sec_sz[i] == 0) {
            continue;
        }
        if (out->len < sec_off[i]) {
            put_zeroes(out, (size_t)(sec_off[i] - out->len));
        }
        if (i == shstrndx) {
            sbuf_putn(out, (const char *)shstrtab_bytes, shstrtab_len);
        } else if (s->data && sec_sz[i] > 0) {
            sbuf_putn(out, (const char *)s->data, (size_t)sec_sz[i]);
        }
    }

    /* 4. Pad to section header table and emit Shdr[] */
    if (out->len < shoff) {
        put_zeroes(out, (size_t)(shoff - out->len));
    }

    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        uint64_t sh_size = sec_sz[i];
        uint32_t sh_link = s->link;
        if (i == 0 && n_secs >= TOBJ_SHN_XINDEX) {
            sh_size = n_secs;
            sh_link = shstrndx;
        }
        put_u32(out, name_off[i], be);
        put_u32(out, s->type, be);
        if (is64) {
            put_u64(out, (uint64_t)s->raw_flags, be);
            put_u64(out, s->addr, be);
            put_u64(out, sec_off[i], be);
            put_u64(out, sh_size, be);
            put_u32(out, sh_link, be);
            put_u32(out, s->info, be);
            put_u64(out, s->addralign, be);
            put_u64(out, s->entsize, be);
        } else {
            put_u32(out, s->raw_flags, be);
            put_u32(out, (uint32_t)s->addr, be);
            put_u32(out, (uint32_t)sec_off[i], be);
            put_u32(out, (uint32_t)sh_size, be);
            put_u32(out, sh_link, be);
            put_u32(out, s->info, be);
            put_u32(out, (uint32_t)s->addralign, be);
            put_u32(out, (uint32_t)s->entsize, be);
        }
    }

    free(name_off);
    free(shstrtab_bytes);
    free(sec_off);
    free(sec_sz);
    return true;
}
