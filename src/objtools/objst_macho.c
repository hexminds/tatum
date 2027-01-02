/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_macho.c — Mach-O 32/64 emitter for the `Tobj` model
 * (ADR-0314 D3/D5, TC-542 / P31 M4).
 *
 * When `o->macho_modified` is false and the raw input bytes are present, the
 * original header/load commands/payloads/relocations/symtab/strtab are copied
 * verbatim for guaranteed byte-identical round-trips (even with LC_DYSYMTAB or
 * other commands containing internal file offsets).
 *
 * When `o->macho_modified` is true (section add/remove/rename/update/align or
 * strip), the emitter rebuilds the Mach-O header, LC_SEGMENT[_64] command,
 * section payloads, relocations, and optional LC_SYMTAB cleanly from `o`.
 */

#include "objtools/objst.h"

#include "alloc.h"
#include "objtools/objld.h"

#include <stdlib.h>
#include <string.h>

#define MH_MAGIC 0xfeedfaceu
#define MH_MAGIC_64 0xfeedfacfu

#define LC_SEGMENT 0x1u
#define LC_SYMTAB 0x2u
#define LC_SEGMENT_64 0x19u

#define S_ZEROFILL 0x1u
#define S_GB_ZEROFILL 0xcu
#define S_TYPE_MASK 0x000000ffu

static void wr_u16_e(uint8_t *p, uint16_t v, bool be) {
    if (be) {
        p[0] = (uint8_t)((v >> 8) & 0xffu);
        p[1] = (uint8_t)(v & 0xffu);
    } else {
        p[0] = (uint8_t)(v & 0xffu);
        p[1] = (uint8_t)((v >> 8) & 0xffu);
    }
}

static void wr_u32_e(uint8_t *p, uint32_t v, bool be) {
    if (be) {
        p[0] = (uint8_t)((v >> 24) & 0xffu);
        p[1] = (uint8_t)((v >> 16) & 0xffu);
        p[2] = (uint8_t)((v >> 8) & 0xffu);
        p[3] = (uint8_t)(v & 0xffu);
    } else {
        p[0] = (uint8_t)(v & 0xffu);
        p[1] = (uint8_t)((v >> 8) & 0xffu);
        p[2] = (uint8_t)((v >> 16) & 0xffu);
        p[3] = (uint8_t)((v >> 24) & 0xffu);
    }
}

static void wr_u64_e(uint8_t *p, uint64_t v, bool be) {
    if (be) {
        wr_u32_e(p, (uint32_t)(v >> 32), true);
        wr_u32_e(p + 4, (uint32_t)(v & 0xffffffffu), true);
    } else {
        wr_u32_e(p, (uint32_t)(v & 0xffffffffu), false);
        wr_u32_e(p + 4, (uint32_t)(v >> 32), false);
    }
}

static void put_zeroes(SBuf *b, size_t n) {
    static const char z[64] = {0};
    while (n > 0) {
        size_t chunk = n < sizeof z ? n : sizeof z;
        sbuf_putn(b, z, chunk);
        n -= chunk;
    }
}

static uint64_t align_up_u64(uint64_t v, uint64_t a) {
    if (a <= 1) {
        return v;
    }
    uint64_t r = v % a;
    return r ? v + (a - r) : v;
}

static bool is_zerofill(const TobjSection *s) {
    uint32_t t = s->raw_flags & S_TYPE_MASK;
    return t == S_ZEROFILL || t == S_GB_ZEROFILL;
}

static void copy_fixed16(uint8_t *dst, const char *src) {
    memset(dst, 0, 16);
    if (!src) {
        return;
    }
    size_t n = strlen(src);
    if (n > 16) {
        n = 16;
    }
    memcpy(dst, src, n);
}

bool objst_emit_macho(const Tobj *o, SBuf *out, TobjError *err) {
    if (!o || o->fmt != TOBJ_FMT_MACHO) {
        objld_fail(err, "010", "object is not Mach-O");
        return false;
    }
    if (o->bits != 32 && o->bits != 64) {
        objld_fail(err, "010", "unsupported Mach-O width %d", o->bits);
        return false;
    }

    /* Lossless fast path for unmodified copies: preserves every byte including
     * unknown load commands with internal offsets (LC_DYSYMTAB, etc.). */
    if (!o->macho_modified && o->raw && o->raw_len > 0) {
        sbuf_putn(out, (const char *)o->raw, o->raw_len);
        return true;
    }

    bool is64 = (o->bits == 64);
    bool be = o->big_endian;
    size_t hdr_size = is64 ? 32u : 28u;
    size_t seg_hdr_size = is64 ? 72u : 56u;
    size_t sec_hdr_size = is64 ? 80u : 68u;
    size_t nl_size = is64 ? 16u : 12u;

    /* Preserve non-segment, non-symtab load commands verbatim (excluding
     * LC_DYSYMTAB if symbols were stripped, so we don't leave dangling offsets). */
    bool has_symtab = (o->macho_symtab_n > 0 && o->macho_symtab_raw != NULL);
    uint32_t ncmds = 0;
    uint32_t sizeofcmds = 0;

    uint32_t seg_cmdsize = (uint32_t)(seg_hdr_size + o->n_secs * sec_hdr_size);
    ncmds += 1;
    sizeofcmds += seg_cmdsize;

    if (has_symtab) {
        ncmds += 1;
        sizeofcmds += 24u;
    }

    for (size_t i = 0; i < o->n_cmds; i++) {
        uint32_t c = o->cmds[i].cmd;
        if (c == LC_SEGMENT || c == LC_SEGMENT_64 || c == LC_SYMTAB) {
            continue;
        }
        /* LC_DYSYMTAB (0xb) points into symtab/strtab; drop when stripped. */
        if (c == 0xbu && !has_symtab) {
            continue;
        }
        ncmds += 1;
        sizeofcmds += o->cmds[i].cmdsize;
    }

    uint64_t data_base = hdr_size + sizeofcmds;
    uint64_t cursor = data_base;

    size_t sec_arr_n = o->n_secs ? o->n_secs : 1;
    uint64_t *sec_off = (uint64_t *)tatum_xmalloc(sec_arr_n * sizeof *sec_off);
    uint64_t *sec_reloff = (uint64_t *)tatum_xmalloc(sec_arr_n * sizeof *sec_reloff);
    memset(sec_off, 0, sec_arr_n * sizeof *sec_off);
    memset(sec_reloff, 0, sec_arr_n * sizeof *sec_reloff);

    uint64_t seg_vmaddr = 0;
    uint64_t seg_vmsize = 0;
    bool have_vmaddr = false;

    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!have_vmaddr) {
            seg_vmaddr = s->addr;
            have_vmaddr = true;
        } else if (s->addr < seg_vmaddr) {
            seg_vmaddr = s->addr;
        }
        uint64_t end = s->addr + s->size;
        if (end > seg_vmsize) {
            seg_vmsize = end;
        }
        if (is_zerofill(s) || !s->data || s->data_len == 0) {
            sec_off[i] = 0;
            continue;
        }
        uint64_t al = s->macho_align_pow < 31u ? (1ull << s->macho_align_pow) : 1ull;
        if (s->addralign > al) {
            al = s->addralign;
        }
        cursor = align_up_u64(cursor, al);
        sec_off[i] = cursor;
        cursor += s->data_len;
    }
    if (seg_vmsize >= seg_vmaddr) {
        seg_vmsize -= seg_vmaddr;
    }
    uint64_t seg_filesize = cursor - data_base;

    /* Relocations */
    cursor = align_up_u64(cursor, 4u);
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (s->n_relocs == 0) {
            sec_reloff[i] = 0;
            continue;
        }
        sec_reloff[i] = cursor;
        cursor += (uint64_t)s->n_relocs * 8u;
    }

    /* Symbol table & string table */
    uint32_t symoff = 0;
    uint32_t stroff = 0;
    uint32_t strsize = 0;
    if (has_symtab) {
        cursor = align_up_u64(cursor, is64 ? 8u : 4u);
        symoff = (uint32_t)cursor;
        cursor += (uint64_t)o->macho_symtab_n * nl_size;
        stroff = (uint32_t)cursor;
        strsize = o->macho_strtab_len ? o->macho_strtab_len : 1u;
        cursor += strsize;
    }

    /* 1. Mach-O header */
    uint8_t hdr[32];
    memset(hdr, 0, sizeof hdr);
    wr_u32_e(hdr + 0, is64 ? MH_MAGIC_64 : MH_MAGIC, be);
    wr_u32_e(hdr + 4, o->raw_machine, be);
    wr_u32_e(hdr + 8, o->macho_cpusubtype, be);
    wr_u32_e(hdr + 12, o->macho_filetype ? o->macho_filetype : 1u, be);
    wr_u32_e(hdr + 16, ncmds, be);
    wr_u32_e(hdr + 20, sizeofcmds, be);
    wr_u32_e(hdr + 24, o->macho_flags, be);
    sbuf_putn(out, (const char *)hdr, hdr_size);

    /* 2. LC_SEGMENT / LC_SEGMENT_64 */
    uint8_t seg[72];
    memset(seg, 0, sizeof seg);
    wr_u32_e(seg + 0, is64 ? LC_SEGMENT_64 : LC_SEGMENT, be);
    wr_u32_e(seg + 4, seg_cmdsize, be);
    if (o->n_segs > 0 && o->segs[0].name) {
        copy_fixed16(seg + 8, o->segs[0].name);
    }
    uint32_t maxprot = o->n_segs > 0 ? o->segs[0].maxprot : 7u;
    uint32_t initprot = o->n_segs > 0 ? o->segs[0].initprot : 7u;
    uint32_t segflags = o->n_segs > 0 ? o->segs[0].flags : 0u;
    if (is64) {
        wr_u64_e(seg + 24, seg_vmaddr, be);
        wr_u64_e(seg + 32, seg_vmsize, be);
        wr_u64_e(seg + 40, data_base, be);
        wr_u64_e(seg + 48, seg_filesize, be);
        wr_u32_e(seg + 56, maxprot, be);
        wr_u32_e(seg + 60, initprot, be);
        wr_u32_e(seg + 64, (uint32_t)o->n_secs, be);
        wr_u32_e(seg + 68, segflags, be);
    } else {
        wr_u32_e(seg + 24, (uint32_t)seg_vmaddr, be);
        wr_u32_e(seg + 28, (uint32_t)seg_vmsize, be);
        wr_u32_e(seg + 32, (uint32_t)data_base, be);
        wr_u32_e(seg + 36, (uint32_t)seg_filesize, be);
        wr_u32_e(seg + 40, maxprot, be);
        wr_u32_e(seg + 44, initprot, be);
        wr_u32_e(seg + 48, (uint32_t)o->n_secs, be);
        wr_u32_e(seg + 52, segflags, be);
    }
    sbuf_putn(out, (const char *)seg, seg_hdr_size);

    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        uint8_t sh[80];
        memset(sh, 0, sizeof sh);
        copy_fixed16(sh + 0, s->name);
        copy_fixed16(sh + 16, s->macho_segname[0] ? s->macho_segname : "__TEXT");
        if (is64) {
            wr_u64_e(sh + 32, s->addr, be);
            wr_u64_e(sh + 40, s->size, be);
            wr_u32_e(sh + 48, (uint32_t)sec_off[i], be);
            wr_u32_e(sh + 52, s->macho_align_pow, be);
            wr_u32_e(sh + 56, (uint32_t)sec_reloff[i], be);
            wr_u32_e(sh + 60, (uint32_t)s->n_relocs, be);
            wr_u32_e(sh + 64, s->raw_flags, be);
            wr_u32_e(sh + 68, s->macho_reserved1, be);
            wr_u32_e(sh + 72, s->macho_reserved2, be);
            wr_u32_e(sh + 76, s->macho_reserved3, be);
        } else {
            wr_u32_e(sh + 32, (uint32_t)s->addr, be);
            wr_u32_e(sh + 36, (uint32_t)s->size, be);
            wr_u32_e(sh + 40, (uint32_t)sec_off[i], be);
            wr_u32_e(sh + 44, s->macho_align_pow, be);
            wr_u32_e(sh + 48, (uint32_t)sec_reloff[i], be);
            wr_u32_e(sh + 52, (uint32_t)s->n_relocs, be);
            wr_u32_e(sh + 56, s->raw_flags, be);
            wr_u32_e(sh + 60, s->macho_reserved1, be);
            wr_u32_e(sh + 64, s->macho_reserved2, be);
        }
        sbuf_putn(out, (const char *)sh, sec_hdr_size);
    }

    /* 3. Other preserved load commands */
    for (size_t i = 0; i < o->n_cmds; i++) {
        uint32_t c = o->cmds[i].cmd;
        if (c == LC_SEGMENT || c == LC_SEGMENT_64 || c == LC_SYMTAB) {
            continue;
        }
        if (c == 0xbu && !has_symtab) {
            continue;
        }
        sbuf_putn(out, (const char *)o->cmds[i].raw, o->cmds[i].cmdsize);
    }

    /* 4. LC_SYMTAB */
    if (has_symtab) {
        uint8_t st[24];
        memset(st, 0, sizeof st);
        wr_u32_e(st + 0, LC_SYMTAB, be);
        wr_u32_e(st + 4, 24u, be);
        wr_u32_e(st + 8, symoff, be);
        wr_u32_e(st + 12, o->macho_symtab_n, be);
        wr_u32_e(st + 16, stroff, be);
        wr_u32_e(st + 20, strsize, be);
        sbuf_putn(out, (const char *)st, 24u);
    }

    /* 5. Section payloads */
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!sec_off[i]) {
            continue;
        }
        if (out->len < sec_off[i]) {
            put_zeroes(out, (size_t)(sec_off[i] - out->len));
        }
        sbuf_putn(out, (const char *)s->data, s->data_len);
    }

    /* 6. Relocations */
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!sec_reloff[i]) {
            continue;
        }
        if (out->len < sec_reloff[i]) {
            put_zeroes(out, (size_t)(sec_reloff[i] - out->len));
        }
        for (size_t q = 0; q < s->n_relocs; q++) {
            const TobjReloc *rel = &s->relocs[q];
            uint8_t re[8];
            uint32_t word1 =
                rel->has_macho_raw
                    ? rel->macho_raw_word1
                    : (((rel->type & 0xfu) << 28) | ((rel->sym != TOBJ_SYM_NONE ? 1u : 0u) << 27) |
                       ((rel->sym != TOBJ_SYM_NONE ? rel->sym : (uint32_t)rel->addend) &
                        0x00ffffffu));
            wr_u32_e(re + 0, (uint32_t)rel->offset, be);
            wr_u32_e(re + 4, word1, be);
            sbuf_putn(out, (const char *)re, 8u);
        }
    }

    /* 7. Symbol table & string table */
    if (has_symtab) {
        if (out->len < symoff) {
            put_zeroes(out, (size_t)(symoff - out->len));
        }
        sbuf_putn(out, (const char *)o->macho_symtab_raw, (size_t)o->macho_symtab_n * nl_size);
        if (out->len < stroff) {
            put_zeroes(out, (size_t)(stroff - out->len));
        }
        if (o->macho_strtab_raw && o->macho_strtab_len > 0) {
            sbuf_putn(out, (const char *)o->macho_strtab_raw, o->macho_strtab_len);
        } else {
            put_zeroes(out, 1u);
        }
    }

    free(sec_off);
    free(sec_reloff);
    return true;
}
