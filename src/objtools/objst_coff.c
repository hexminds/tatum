/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_coff.c — COFF relocatable object and PE32/PE32+ image emitter for the
 * `Tobj` model (ADR-0314 D3/D5, TC-541 / P31 M3).
 *
 * COFF objects follow `src/lang_obj_coff.c`'s canonical layout:
 *   FileHeader(20) -> SectionHeaders(40*N) -> RawData -> Relocs -> Symtab -> Strtab
 *
 * PE images preserve the DOS stub, Optional Header bytes, section file offsets,
 * and optional COFF symbol table (e.g. from `tatum-link -g`), patching only the
 * header fields owned by `Tobj`.
 */

#include "objtools/objst.h"

#include "alloc.h"
#include "objfmt/objfmt.h"
#include "objtools/objld.h"

#include <stdlib.h>
#include <string.h>

#define COFF_HDR_SIZE 20u
#define COFF_SEC_SIZE 40u
#define COFF_SYM_SIZE 18u
#define COFF_RELOC_SIZE 10u
#define COFF_NAME_MAX 8u

#define IMAGE_SCN_CNT_UNINITIALIZED_DATA 0x00000080u

static uint64_t align_up_u64(uint64_t v, uint64_t a) {
    if (a <= 1) {
        return v;
    }
    uint64_t r = v % a;
    return r ? v + (a - r) : v;
}

static void put_zeroes(SBuf *b, size_t n) {
    static const char z[64] = {0};
    while (n > 0) {
        size_t chunk = n < sizeof z ? n : sizeof z;
        sbuf_putn(b, z, chunk);
        n -= chunk;
    }
}

static void wr_u16_at(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void wr_u32_at(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void wr_u64_at(uint8_t *p, uint64_t v) {
    wr_u32_at(p, (uint32_t)(v & 0xffffffffu));
    wr_u32_at(p + 4, (uint32_t)(v >> 32));
}

static uint32_t find_or_add_str(SBuf *strtab, const char *name) {
    if (strtab->len > 4) {
        size_t pos = 4;
        size_t nlen = strlen(name) + 1;
        while (pos + nlen <= strtab->len) {
            if (memcmp(strtab->data + pos, name, nlen) == 0) {
                return (uint32_t)pos;
            }
            const char *nul = (const char *)memchr(strtab->data + pos, '\0', strtab->len - pos);
            if (!nul) {
                break;
            }
            pos = (size_t)(nul - strtab->data) + 1;
        }
    }
    uint32_t off = (uint32_t)strtab->len;
    sbuf_puts(strtab, name);
    sbuf_putc(strtab, '\0');
    return off;
}

static void emit_coff_sec_name(SBuf *out, const char *name, uint32_t str_off) {
    if (str_off != 0) {
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, str_off);
    } else {
        size_t n = name ? strlen(name) : 0;
        for (size_t k = 0; k < COFF_NAME_MAX; k++) {
            objfmt_put_u8(out, k < n ? (unsigned char)name[k] : 0u);
        }
    }
}

static bool emit_coff_object(const Tobj *o, SBuf *out, TobjError *err) {
    (void)err;
    const size_t n_secs = o->n_secs;
    const uint32_t n_syms = o->coff_symtab_raw ? o->coff_symtab_n : 0;

    SBuf strtab;
    sbuf_init(&strtab);
    if (o->coff_strtab_raw && o->coff_strtab_len >= 4) {
        sbuf_putn(&strtab, (const char *)o->coff_strtab_raw, o->coff_strtab_len);
    } else {
        objfmt_put_u32(&strtab, 4);
    }

    uint32_t *sec_name_off =
        (uint32_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_name_off);
    bool need_strtab = (n_syms > 0) || (o->coff_strtab_raw && o->coff_strtab_len >= 4);
    for (size_t i = 0; i < n_secs; i++) {
        const char *nm = o->secs[i].name ? o->secs[i].name : "";
        if (strlen(nm) > COFF_NAME_MAX) {
            sec_name_off[i] = find_or_add_str(&strtab, nm);
            need_strtab = true;
        } else {
            sec_name_off[i] = 0;
        }
    }
    if (strtab.len >= 4) {
        wr_u32_at((uint8_t *)strtab.data, (uint32_t)strtab.len);
    }

    uint32_t *raw_ptr = (uint32_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *raw_ptr);
    uint32_t *rel_ptr = (uint32_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *rel_ptr);

    uint64_t off = COFF_HDR_SIZE + (uint64_t)n_secs * COFF_SEC_SIZE;
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        bool is_bss = (s->raw_flags & IMAGE_SCN_CNT_UNINITIALIZED_DATA) != 0;
        if (!is_bss && s->data && s->data_len > 0) {
            raw_ptr[i] = (uint32_t)off;
            off += (uint64_t)s->data_len;
        } else {
            raw_ptr[i] = 0;
        }
    }
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (s->n_relocs > 0) {
            rel_ptr[i] = (uint32_t)off;
            off += (uint64_t)s->n_relocs * COFF_RELOC_SIZE;
        } else {
            rel_ptr[i] = 0;
        }
    }
    uint32_t symptr = (n_syms > 0 || o->coff_symoff != 0) ? (uint32_t)off : 0;
    if (n_syms == 0 && !need_strtab) {
        symptr = 0;
    }

    /* COFF file header (20 bytes). */
    objfmt_put_u16(out, (uint16_t)o->raw_machine);
    objfmt_put_u16(out, (uint16_t)n_secs);
    objfmt_put_u32(out, o->coff_timestamp);
    objfmt_put_u32(out, symptr);
    objfmt_put_u32(out, n_syms);
    objfmt_put_u16(out, 0);
    objfmt_put_u16(out, (uint16_t)o->file_flags);

    /* Section headers (40 bytes each). */
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        bool is_bss = (s->raw_flags & IMAGE_SCN_CNT_UNINITIALIZED_DATA) != 0;
        uint32_t raw_size = is_bss ? (uint32_t)s->size : (uint32_t)s->data_len;
        emit_coff_sec_name(out, s->name, sec_name_off[i]);
        objfmt_put_u32(out, s->coff_vsize);
        objfmt_put_u32(out, (uint32_t)s->addr);
        objfmt_put_u32(out, raw_size);
        objfmt_put_u32(out, raw_ptr[i]);
        objfmt_put_u32(out, rel_ptr[i]);
        objfmt_put_u32(out, s->coff_linenum_off);
        objfmt_put_u16(out, (uint16_t)(s->n_relocs > 0xffffu ? 0xffffu : s->n_relocs));
        objfmt_put_u16(out, s->coff_n_linenum);
        objfmt_put_u32(out, s->raw_flags);
    }

    /* Section payloads. */
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        bool is_bss = (s->raw_flags & IMAGE_SCN_CNT_UNINITIALIZED_DATA) != 0;
        if (!is_bss && s->data && s->data_len > 0) {
            sbuf_putn(out, (const char *)s->data, s->data_len);
        }
    }

    /* Relocations. */
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            const TobjReloc *rel = &s->relocs[r];
            objfmt_put_u32(out, (uint32_t)rel->offset);
            objfmt_put_u32(out, rel->sym);
            objfmt_put_u16(out, (uint16_t)rel->type);
        }
    }

    /* Symbol table & string table. */
    if (n_syms > 0) {
        sbuf_putn(out, (const char *)o->coff_symtab_raw, (size_t)n_syms * COFF_SYM_SIZE);
    }
    if (need_strtab && strtab.len >= 4) {
        sbuf_putn(out, strtab.data, strtab.len);
    }

    sbuf_free(&strtab);
    free(sec_name_off);
    free(raw_ptr);
    free(rel_ptr);
    return true;
}

static bool emit_pe_image(const Tobj *o, SBuf *out, TobjError *err) {
    if (!o->pe_dos_stub || o->pe_dos_stub_len < 0x40 || !o->pe_opt_raw || o->pe_opt_len < 72) {
        objld_fail(err, "007", "PE image is missing DOS stub or optional header");
        return false;
    }

    const size_t n_secs = o->n_secs;
    const uint16_t opt_len = o->pe_opt_len;
    const bool is64 = (o->pe_magic == 0x20bu);
    const uint32_t file_align = o->pe_align_file ? o->pe_align_file : 512u;
    const uint32_t sec_align = o->pe_align_section ? o->pe_align_section : 4096u;

    uint8_t *opt = (uint8_t *)tatum_xmalloc(opt_len);
    memcpy(opt, o->pe_opt_raw, opt_len);

    uint64_t hdr_end = (uint64_t)o->pe_dos_stub_len + 4u + COFF_HDR_SIZE + opt_len +
                       (uint64_t)n_secs * COFF_SEC_SIZE;
    uint32_t size_of_headers = objfmt_rd32(opt + 60);
    if (size_of_headers < hdr_end || (size_of_headers % file_align) != 0) {
        size_of_headers = (uint32_t)align_up_u64(hdr_end, file_align);
    }

    /* Check whether existing section offsets are already valid and non-overlapping. */
    uint32_t *raw_ptr = (uint32_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *raw_ptr);
    bool keep_offsets = true;
    uint64_t prev_end = size_of_headers;
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!s->data || s->data_len == 0) {
            raw_ptr[i] = 0;
            continue;
        }
        if (s->offset < prev_end || (s->offset % file_align) != 0) {
            keep_offsets = false;
            break;
        }
        raw_ptr[i] = (uint32_t)s->offset;
        prev_end = s->offset + s->data_len;
    }
    if (!keep_offsets) {
        uint64_t cur = size_of_headers;
        for (size_t i = 0; i < n_secs; i++) {
            const TobjSection *s = &o->secs[i];
            if (!s->data || s->data_len == 0) {
                raw_ptr[i] = 0;
                continue;
            }
            cur = align_up_u64(cur, file_align);
            raw_ptr[i] = (uint32_t)cur;
            cur += s->data_len;
        }
    }

    /* Recompute SizeOfImage if any section exceeds the current value. */
    uint32_t size_of_image = objfmt_rd32(opt + 56);
    uint64_t max_rva = size_of_headers;
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        uint64_t rva = s->addr >= o->image_base ? s->addr - o->image_base : s->addr;
        uint64_t span = s->coff_vsize ? s->coff_vsize : (s->size ? s->size : s->data_len);
        if (rva + span > max_rva) {
            max_rva = rva + span;
        }
    }
    uint32_t need_image = (uint32_t)align_up_u64(max_rva, sec_align);
    if (size_of_image < need_image) {
        size_of_image = need_image;
    }

    /* Patch controlled PE Optional Header fields. */
    uint32_t entry_rva =
        o->entry >= o->image_base ? (uint32_t)(o->entry - o->image_base) : (uint32_t)o->entry;
    wr_u32_at(opt + 16, entry_rva);
    if (is64) {
        wr_u64_at(opt + 24, o->image_base);
    } else {
        wr_u32_at(opt + 28, (uint32_t)o->image_base);
    }
    wr_u32_at(opt + 32, sec_align);
    wr_u32_at(opt + 36, file_align);
    wr_u16_at(opt + 40, (uint16_t)o->pe_os_version[0]);
    wr_u16_at(opt + 42, (uint16_t)o->pe_os_version[1]);
    wr_u16_at(opt + 44, (uint16_t)o->pe_image_version[0]);
    wr_u16_at(opt + 46, (uint16_t)o->pe_image_version[1]);
    wr_u16_at(opt + 48, (uint16_t)o->pe_subsys_version[0]);
    wr_u16_at(opt + 50, (uint16_t)o->pe_subsys_version[1]);
    wr_u32_at(opt + 56, size_of_image);
    wr_u32_at(opt + 60, size_of_headers);
    wr_u16_at(opt + 68, (uint16_t)o->pe_subsystem);
    wr_u16_at(opt + 70, (uint16_t)o->pe_dll_chars);

    /* String table for any PE section names > 8 bytes. */
    SBuf strtab;
    sbuf_init(&strtab);
    if (o->coff_strtab_raw && o->coff_strtab_len >= 4) {
        sbuf_putn(&strtab, (const char *)o->coff_strtab_raw, o->coff_strtab_len);
    } else {
        objfmt_put_u32(&strtab, 4);
    }
    uint32_t *sec_name_off =
        (uint32_t *)tatum_xmalloc((n_secs ? n_secs : 1) * sizeof *sec_name_off);
    for (size_t i = 0; i < n_secs; i++) {
        const char *nm = o->secs[i].name ? o->secs[i].name : "";
        sec_name_off[i] = strlen(nm) > COFF_NAME_MAX ? find_or_add_str(&strtab, nm) : 0;
    }
    if (strtab.len >= 4) {
        wr_u32_at((uint8_t *)strtab.data, (uint32_t)strtab.len);
    }

    uint32_t n_syms = o->coff_symtab_raw ? o->coff_symtab_n : 0;
    uint32_t symptr = 0;
    uint64_t data_end = size_of_headers;
    for (size_t i = 0; i < n_secs; i++) {
        if (raw_ptr[i] && o->secs[i].data_len) {
            uint64_t end = (uint64_t)raw_ptr[i] + o->secs[i].data_len;
            if (end > data_end) {
                data_end = end;
            }
        }
    }
    if (n_syms > 0) {
        if (o->coff_symoff >= data_end) {
            symptr = o->coff_symoff;
        } else {
            symptr = (uint32_t)data_end;
        }
    }

    /* DOS stub + PE signature. */
    sbuf_putn(out, (const char *)o->pe_dos_stub, o->pe_dos_stub_len);
    wr_u32_at((uint8_t *)out->data + 0x3c, (uint32_t)o->pe_dos_stub_len);
    sbuf_putn(out, "PE\0\0", 4);

    /* COFF header. */
    objfmt_put_u16(out, (uint16_t)o->raw_machine);
    objfmt_put_u16(out, (uint16_t)n_secs);
    objfmt_put_u32(out, o->coff_timestamp);
    objfmt_put_u32(out, symptr);
    objfmt_put_u32(out, n_syms);
    objfmt_put_u16(out, opt_len);
    objfmt_put_u16(out, (uint16_t)o->file_flags);

    /* Optional header. */
    sbuf_putn(out, (const char *)opt, opt_len);

    /* Section headers. */
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        uint32_t rva =
            s->addr >= o->image_base ? (uint32_t)(s->addr - o->image_base) : (uint32_t)s->addr;
        uint32_t raw_size =
            s->data && s->data_len > 0 ? (uint32_t)align_up_u64(s->data_len, file_align) : 0u;
        /* Preserve exact SizeOfRawData if unpadded payload matches stored size. */
        if (s->data && s->data_len > 0) {
            raw_size = (uint32_t)s->data_len;
        }
        emit_coff_sec_name(out, s->name, sec_name_off[i]);
        objfmt_put_u32(out, s->coff_vsize);
        objfmt_put_u32(out, rva);
        objfmt_put_u32(out, raw_size);
        objfmt_put_u32(out, raw_ptr[i]);
        objfmt_put_u32(out, 0);
        objfmt_put_u32(out, s->coff_linenum_off);
        objfmt_put_u16(out, 0);
        objfmt_put_u16(out, s->coff_n_linenum);
        objfmt_put_u32(out, s->raw_flags);
    }

    if (out->len < size_of_headers) {
        put_zeroes(out, (size_t)size_of_headers - out->len);
    }

    /* Section payloads at their file offsets. */
    for (size_t i = 0; i < n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!raw_ptr[i] || !s->data || s->data_len == 0) {
            continue;
        }
        if (out->len < raw_ptr[i]) {
            put_zeroes(out, (size_t)raw_ptr[i] - out->len);
        }
        sbuf_putn(out, (const char *)s->data, s->data_len);
    }

    /* Optional COFF symbol table + string table. */
    if (n_syms > 0) {
        if (out->len < symptr) {
            put_zeroes(out, (size_t)symptr - out->len);
        }
        sbuf_putn(out, (const char *)o->coff_symtab_raw, (size_t)n_syms * COFF_SYM_SIZE);
        if (strtab.len >= 4) {
            sbuf_putn(out, strtab.data, strtab.len);
        }
    }

    sbuf_free(&strtab);
    free(sec_name_off);
    free(raw_ptr);
    free(opt);
    return true;
}

bool objst_emit_coff(const Tobj *o, SBuf *out, TobjError *err) {
    if (!o || o->fmt != TOBJ_FMT_COFF) {
        objld_fail(err, "007", "objst_emit_coff called with non-COFF object");
        return false;
    }
    if (o->is_pe_image) {
        return emit_pe_image(o, out, err);
    }
    return emit_coff_object(o, out, err);
}
