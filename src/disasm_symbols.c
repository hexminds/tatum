/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Symbol-table reader for `tatum --disasm --disasm-symbols` (ADR-0305 / TC-520,
 * ADR-0308 / TC-523, ADR-0309 / TC-524).
 *
 * Reads Mach-O LC_SYMTAB (nlist / nlist_64), ELF SHT_SYMTAB / SHT_DYNSYM,
 * PE/COFF 18-byte symbol records, the PE export directory (named exports of
 * PE32/PE32+ images), and PE CodeView `.debug$S` S_LABEL32 records. Only C11
 * standard library (INV-05); all reads are bounds-checked and malformed tables
 * are ignored silently.
 */

#include "disasm_symbols.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define DISASM_SYM_MAX_NAME 256u
#define DISASM_SYM_MAX_COUNT 200000u

static uint16_t rd16(const unsigned char *p, int be) {
    return be ? (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1])
              : (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const unsigned char *p, int be) {
    if (be) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
               (uint32_t)p[3];
    }
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const unsigned char *p, int be) {
    if (be) {
        return ((uint64_t)rd32(p, 1) << 32) | (uint64_t)rd32(p + 4, 1);
    }
    return (uint64_t)rd32(p, 0) | ((uint64_t)rd32(p + 4, 0) << 32);
}

static int fits(size_t n, uint64_t off, uint64_t len) {
    return off <= (uint64_t)n && len <= (uint64_t)n - off;
}

static int va_in_code(const DisasmContainer *c, uint64_t va) {
    for (size_t i = 0; i < c->n_sections; i++) {
        const DisasmContainerSection *s = &c->sections[i];
        if (va >= s->va && va - s->va < (uint64_t)s->size) {
            return 1;
        }
    }
    return 0;
}

static int name_ok(const unsigned char *p, size_t max_len, size_t *out_len) {
    size_t len = 0;
    while (len < max_len && len < DISASM_SYM_MAX_NAME) {
        unsigned char ch = p[len];
        if (ch == 0) {
            *out_len = len;
            return len > 0;
        }
        if (ch < 0x21 || ch > 0x7e) {
            return 0; /* reject control bytes and non-ASCII */
        }
        len++;
    }
    return 0; /* no NUL terminator within the string table or length cap */
}

static int push_symbol(DisasmSymbolTable *t, uint64_t va, const unsigned char *name, size_t len) {
    if (t->n >= DISASM_SYM_MAX_COUNT) {
        return 0;
    }
    if (t->n == t->cap) {
        size_t ncap = t->cap ? t->cap * 2 : 32;
        if (ncap <= t->cap || ncap > (size_t)-1 / sizeof(DisasmSymbol)) {
            return 1;
        }
        DisasmSymbol *np = (DisasmSymbol *)realloc(t->items, ncap * sizeof *np);
        if (!np) {
            return 1;
        }
        t->items = np;
        t->cap = ncap;
    }
    char *copy = (char *)malloc(len + 1);
    if (!copy) {
        return 1;
    }
    memcpy(copy, name, len);
    copy[len] = '\0';
    t->items[t->n].va = va;
    t->items[t->n].name = copy;
    t->n++;
    return 0;
}

static int cmp_symbol(const void *a, const void *b) {
    const DisasmSymbol *x = (const DisasmSymbol *)a;
    const DisasmSymbol *y = (const DisasmSymbol *)b;
    if (x->va != y->va) {
        return x->va < y->va ? -1 : 1;
    }
    return strcmp(x->name, y->name);
}

/* ---------------------------------------------------------------- Mach-O */

static int collect_macho(const unsigned char *buf, size_t n, int is64, int be,
                         const DisasmContainer *c, DisasmSymbolTable *out) {
    size_t hdr = is64 ? 32u : 28u;
    uint32_t ncmds = rd32(buf + 16, be);
    uint32_t sizeofcmds = rd32(buf + 20, be);
    if (!fits(n, hdr, sizeofcmds) || (uint64_t)ncmds > (uint64_t)sizeofcmds / 8u) {
        return 0;
    }
    size_t limit = hdr + (size_t)sizeofcmds;
    size_t pos = hdr;
    for (uint32_t i = 0; i < ncmds; i++) {
        if (limit - pos < 8) {
            return 0;
        }
        uint32_t cmd = rd32(buf + pos, be);
        uint32_t cmdsize = rd32(buf + pos + 4, be);
        if (cmdsize < 8 || (uint64_t)cmdsize > (uint64_t)(limit - pos)) {
            return 0;
        }
        if (cmd == 0x2u && cmdsize >= 24) {
            uint32_t symoff = rd32(buf + pos + 8, be);
            uint32_t nsyms = rd32(buf + pos + 12, be);
            uint32_t stroff = rd32(buf + pos + 16, be);
            uint32_t strsize = rd32(buf + pos + 20, be);
            uint64_t entsize = is64 ? 16u : 12u;
            if (!fits(n, symoff, (uint64_t)nsyms * entsize) || !fits(n, stroff, strsize)) {
                return 0;
            }
            for (uint32_t k = 0; k < nsyms; k++) {
                const unsigned char *e = buf + symoff + (size_t)k * (size_t)entsize;
                uint32_t strx = rd32(e, be);
                uint8_t ntype = e[4];
                uint64_t va = is64 ? rd64(e + 8, be) : (uint64_t)rd32(e + 8, be);
                /* N_STAB = 0xe0, N_TYPE = 0x0e, N_SECT = 0x0e. */
                if ((ntype & 0xe0u) != 0 || (ntype & 0x0eu) != 0x0eu) {
                    continue;
                }
                if ((uint64_t)strx >= (uint64_t)strsize || !va_in_code(c, va)) {
                    continue;
                }
                size_t len = 0;
                if (!name_ok(buf + stroff + strx, (size_t)strsize - strx, &len)) {
                    continue;
                }
                if (push_symbol(out, va, buf + stroff + strx, len) != 0) {
                    return 1;
                }
            }
            return 0;
        }
        pos += (size_t)cmdsize;
    }
    return 0;
}

/* ------------------------------------------------------------------- ELF */

static int collect_elf(const unsigned char *buf, size_t n, const DisasmContainer *c,
                       DisasmSymbolTable *out) {
    int is64 = buf[4] == 2;
    int be = buf[5] == 2;
    size_t hdrsz = is64 ? 64u : 52u;
    if (n < hdrsz) {
        return 0;
    }
    uint64_t shoff = is64 ? rd64(buf + 40, be) : (uint64_t)rd32(buf + 32, be);
    size_t shentsize = is64 ? rd16(buf + 58, be) : rd16(buf + 46, be);
    size_t shnum = is64 ? rd16(buf + 60, be) : rd16(buf + 48, be);
    size_t minsz = is64 ? 64u : 40u;
    if (shentsize < minsz || !fits(n, shoff, 0) || shnum > (n - (size_t)shoff) / shentsize) {
        return 0;
    }

    size_t sym_idx = shnum;
    for (size_t i = 0; i < shnum; i++) {
        uint32_t type = rd32(buf + shoff + i * shentsize + 4, be);
        if (type == 2u) { /* SHT_SYMTAB preferred */
            sym_idx = i;
            break;
        }
        if (type == 11u && sym_idx == shnum) { /* SHT_DYNSYM fallback */
            sym_idx = i;
        }
    }
    if (sym_idx == shnum) {
        return 0;
    }

    const unsigned char *sh = buf + shoff + sym_idx * shentsize;
    uint64_t symoff = is64 ? rd64(sh + 24, be) : (uint64_t)rd32(sh + 16, be);
    uint64_t symsize = is64 ? rd64(sh + 32, be) : (uint64_t)rd32(sh + 20, be);
    uint32_t link = rd32(sh + (is64 ? 40 : 24), be);
    uint64_t entsize = is64 ? rd64(sh + 56, be) : (uint64_t)rd32(sh + 36, be);
    uint64_t default_ent = is64 ? 24u : 16u;
    if (entsize == 0) {
        entsize = default_ent;
    }
    if (entsize < default_ent || link >= shnum || !fits(n, symoff, symsize)) {
        return 0;
    }
    const unsigned char *strsh = buf + shoff + (size_t)link * shentsize;
    uint64_t stroff = is64 ? rd64(strsh + 24, be) : (uint64_t)rd32(strsh + 16, be);
    uint64_t strsize = is64 ? rd64(strsh + 32, be) : (uint64_t)rd32(strsh + 20, be);
    if (!fits(n, stroff, strsize)) {
        return 0;
    }
    uint64_t count = symsize / entsize;
    if (count > DISASM_SYM_MAX_COUNT) {
        count = DISASM_SYM_MAX_COUNT;
    }
    for (uint64_t k = 0; k < count; k++) {
        const unsigned char *e = buf + symoff + k * entsize;
        uint32_t st_name = rd32(e, be);
        uint8_t info = e[4];
        uint16_t shndx = rd16(e + 6, be);
        uint64_t va = is64 ? rd64(e + 8, be) : (uint64_t)rd32(e + 8, be);
        uint8_t type = info & 0xfu;
        /* STT_FUNC (2) or STT_NOTYPE (0), defined in a real executable section. */
        if ((type != 2u && type != 0u) || shndx == 0 || (size_t)shndx >= shnum) {
            continue;
        }
        const unsigned char *defsh = buf + shoff + (size_t)shndx * shentsize;
        uint64_t def_flags = is64 ? rd64(defsh + 8, be) : (uint64_t)rd32(defsh + 8, be);
        uint64_t def_addr = is64 ? rd64(defsh + 16, be) : (uint64_t)rd32(defsh + 12, be);
        if ((def_flags & 0x4u) == 0) { /* SHF_EXECINSTR */
            continue;
        }
        va = def_addr + va; /* st_value is relative to st_shndx in ET_REL */
        if ((uint64_t)st_name >= strsize || !va_in_code(c, va)) {
            continue;
        }
        size_t len = 0;
        if (!name_ok(buf + stroff + st_name, (size_t)strsize - st_name, &len)) {
            continue;
        }
        if (push_symbol(out, va, buf + stroff + st_name, len) != 0) {
            return 1;
        }
    }
    return 0;
}

/* -------------------------------------------------------------- PE / COFF */

static int collect_coff(const unsigned char *buf, size_t n, uint64_t coff_off, int is_pe,
                        const DisasmContainer *c, DisasmSymbolTable *out) {
    if (!fits(n, coff_off, 24)) {
        return 0;
    }
    const unsigned char *hdr = buf + coff_off;
    uint16_t nsec = rd16(hdr + 2, 0);
    uint32_t symoff = rd32(hdr + 8, 0); /* PointerToSymbolTable */
    uint32_t nsyms = rd32(hdr + 12, 0); /* NumberOfSymbols */
    if (nsyms == 0 || symoff == 0) {
        return 0;
    }
    uint64_t symtab_end = (uint64_t)symoff + (uint64_t)nsyms * 18u;
    if (!fits(n, symoff, (uint64_t)nsyms * 18u)) {
        return 0;
    }
    /* String table immediately follows the symbol table: 4-byte length prefix
     * (including itself) followed by NUL-terminated long names. */
    uint64_t strtab = symtab_end;
    uint64_t strsize = 0;
    if (fits(n, strtab, 4)) {
        strsize = rd32(buf + strtab, 0);
        if (strsize < 4 || !fits(n, strtab, strsize)) {
            strsize = 0;
        }
    }

    uint64_t secoff = coff_off + 20u + (uint64_t)rd16(hdr + 16, 0);
    uint64_t image_base = 0;
    if (is_pe) {
        /* Optional header starts at coff_off + 20; magic at +0. */
        const unsigned char *opt = hdr + 20;
        uint16_t magic = fits(n, coff_off + 20u, 32) ? rd16(opt, 0) : 0;
        if (magic == 0x20bu) {
            image_base = rd64(opt + 24, 0);
        } else if (magic == 0x10bu) {
            image_base = (uint64_t)rd32(opt + 28, 0);
        }
    }

    for (uint32_t i = 0; i < nsyms;) {
        size_t pos = (size_t)symoff + (size_t)i * 18u;
        const unsigned char *e = buf + pos;
        const unsigned char *raw_name = e;
        uint32_t value = rd32(e + 8, 0);
        int16_t secnum = (int16_t)rd16(e + 12, 0);
        uint8_t sclass = e[16];
        uint8_t naux = e[17];
        i += 1u + (uint32_t)naux;
        if (secnum <= 0 || (sclass != 2u && sclass != 101u)) {
            continue;
        }
        if ((uint32_t)secnum > nsec || !fits(n, secoff, (uint64_t)nsec * 40u)) {
            continue;
        }
        const unsigned char *sec = buf + secoff + (size_t)(secnum - 1) * 40u;
        uint32_t chars = rd32(sec + 36, 0);
        if ((chars & (0x20u | 0x20000000u)) == 0) {
            continue; /* not an executable section */
        }
        uint64_t va = image_base + (uint64_t)rd32(sec + 12, 0) + (uint64_t)value;
        if (!va_in_code(c, va)) {
            continue;
        }
        size_t len = 0;
        if (raw_name[0] == 0 && raw_name[1] == 0 && raw_name[2] == 0 && raw_name[3] == 0) {
            uint32_t name_off = rd32(raw_name + 4, 0);
            if (!strsize || (uint64_t)name_off >= strsize) {
                continue;
            }
            if (!name_ok(buf + strtab + name_off, (size_t)strsize - name_off, &len)) {
                continue;
            }
            if (push_symbol(out, va, buf + strtab + name_off, len) != 0) {
                return 1;
            }
        } else {
            if (!name_ok(raw_name, 8, &len)) {
                continue;
            }
            if (push_symbol(out, va, raw_name, len) != 0) {
                return 1;
            }
        }
    }
    return 0;
}

/* Translate a PE RVA plus byte length to a file offset through the section
 * table. `len` bytes must exist in the containing section's raw data and in
 * the file. Returns 1 on success. */
static int pe_rva_to_off(const unsigned char *buf, size_t n, uint64_t secoff, uint16_t nsec,
                         uint32_t rva, uint64_t len, uint64_t *out_off) {
    if (!fits(n, secoff, (uint64_t)nsec * 40u)) {
        return 0;
    }
    for (uint16_t i = 0; i < nsec; i++) {
        const unsigned char *s = buf + secoff + (size_t)i * 40u;
        uint32_t vsize = rd32(s + 8, 0);
        uint32_t vaddr = rd32(s + 12, 0);
        uint32_t rawsize = rd32(s + 16, 0);
        uint32_t rawptr = rd32(s + 20, 0);
        uint32_t span = vsize > rawsize ? vsize : rawsize;
        if ((uint64_t)rva < (uint64_t)vaddr || (uint64_t)rva - vaddr >= (uint64_t)span) {
            continue;
        }
        uint64_t delta = (uint64_t)rva - vaddr;
        if (delta > (uint64_t)rawsize || len > (uint64_t)rawsize - delta) {
            return 0;
        }
        uint64_t off = (uint64_t)rawptr + delta;
        if (off > (uint64_t)n || len > (uint64_t)n - off) {
            return 0;
        }
        *out_off = off;
        return 1;
    }
    return 0;
}

/* Optional-header magic and image base (`0x10b` PE32 / `0x20b` PE32+); returns
 * the magic or 0 when unsupported. Caller validated optsz and buffer bounds. */
static uint16_t pe_opt_image_base(const unsigned char *opt, uint16_t optsz, uint64_t *base) {
    if (optsz < 32) {
        return 0;
    }
    uint16_t magic = rd16(opt, 0);
    if (magic == 0x20bu) {
        *base = rd64(opt + 24, 0);
    } else if (magic == 0x10bu) {
        *base = (uint64_t)rd32(opt + 28, 0);
    } else {
        return 0;
    }
    return magic;
}

/* ADR-0308: named exports from the PE export directory (data directory 0).
 * Ordinal-only exports carry no name and are skipped; forwarders (RVA inside
 * the export directory itself) and data exports (RVA outside code sections)
 * are dropped by `va_in_code`. Appended after COFF symbol-table entries; the
 * global sort/dedup in disasm_symbols_collect() merges both sources. */
static int collect_pe_exports(const unsigned char *buf, size_t n, uint64_t coff_off,
                              const DisasmContainer *c, DisasmSymbolTable *out) {
    const unsigned char *hdr = buf + coff_off;
    uint16_t nsec = rd16(hdr + 2, 0);
    uint16_t optsz = rd16(hdr + 16, 0);
    if (optsz < 32 || !fits(n, coff_off + 20u, optsz)) {
        return 0;
    }
    const unsigned char *opt = hdr + 20;
    uint64_t image_base = 0;
    uint16_t magic = pe_opt_image_base(opt, optsz, &image_base);
    uint32_t nent_off = 0, dd_off = 0;
    if (magic == 0x20bu) { /* PE32+ */
        nent_off = 108;
        dd_off = 112;
    } else if (magic == 0x10bu) { /* PE32 */
        nent_off = 92;
        dd_off = 96;
    } else {
        return 0;
    }
    if ((uint32_t)optsz < dd_off + 8u || rd32(opt + nent_off, 0) < 1) {
        return 0;
    }
    uint32_t exp_rva = rd32(opt + dd_off, 0);
    uint32_t exp_size = rd32(opt + dd_off + 4, 0);
    if (exp_rva == 0) {
        return 0;
    }
    uint64_t secoff = coff_off + 20u + (uint64_t)optsz;
    uint64_t ed_off = 0;
    if (!pe_rva_to_off(buf, n, secoff, nsec, exp_rva, 40u, &ed_off)) {
        return 0;
    }
    const unsigned char *ed = buf + ed_off;
    uint32_t nfunc = rd32(ed + 20, 0);
    uint32_t nnames = rd32(ed + 24, 0);
    uint32_t af_rva = rd32(ed + 28, 0);
    uint32_t an_rva = rd32(ed + 32, 0);
    uint32_t ao_rva = rd32(ed + 36, 0);
    if (nfunc == 0 || nnames == 0) {
        return 0;
    }
    uint64_t af_off = 0, an_off = 0, ao_off = 0;
    if (!pe_rva_to_off(buf, n, secoff, nsec, af_rva, (uint64_t)nfunc * 4u, &af_off) ||
        !pe_rva_to_off(buf, n, secoff, nsec, an_rva, (uint64_t)nnames * 4u, &an_off) ||
        !pe_rva_to_off(buf, n, secoff, nsec, ao_rva, (uint64_t)nnames * 2u, &ao_off)) {
        return 0;
    }
    uint64_t exp_end = (uint64_t)exp_rva + (uint64_t)exp_size;
    for (uint32_t k = 0; k < nnames; k++) {
        uint16_t idx = rd16(buf + ao_off + (size_t)k * 2u, 0);
        if ((uint32_t)idx >= nfunc) {
            continue;
        }
        uint32_t func_rva = rd32(buf + af_off + (size_t)idx * 4u, 0);
        if (func_rva == 0) {
            continue;
        }
        if ((uint64_t)func_rva >= (uint64_t)exp_rva && (uint64_t)func_rva < exp_end) {
            continue; /* forwarded export string, not code */
        }
        uint64_t va = image_base + (uint64_t)func_rva;
        if (!va_in_code(c, va)) {
            continue; /* data export or out-of-image RVA */
        }
        uint32_t name_rva = rd32(buf + an_off + (size_t)k * 4u, 0);
        uint64_t name_off = 0;
        if (!pe_rva_to_off(buf, n, secoff, nsec, name_rva, 1u, &name_off)) {
            continue;
        }
        size_t len = 0;
        if (!name_ok(buf + name_off, n - (size_t)name_off, &len)) {
            continue;
        }
        if (push_symbol(out, va, buf + name_off, len) != 0) {
            return 1;
        }
    }
    return 0;
}

/* ADR-0309: CodeView 8 `S_LABEL32` records from the PE `.debug$S` section.
 * Only function labels whose VA lands in a code section are kept; the record
 * name is NUL-terminated inside the record and validated by `name_ok`. */
static int collect_cv_symbols(const unsigned char *p, size_t len, uint64_t image_base,
                              const unsigned char *buf, uint64_t secoff, uint16_t nsec,
                              const DisasmContainer *c, DisasmSymbolTable *out) {
    size_t q = 0;
    while (q + 4 <= len) {
        uint16_t reclen = rd16(p + q, 0); /* record bytes after this 16-bit field */
        uint32_t total = (uint32_t)reclen + 2u;
        if (reclen < 2u || (uint64_t)total > (uint64_t)(len - q)) {
            break;
        }
        const unsigned char *rec = p + q;
        /* S_LABEL32 (0x1105), canonical layout (BUG-092): offset:u32 (SECREL),
         * segment:u16, flags:u8, name at record offset 11. */
        if (rd16(rec + 2, 0) == 0x1105u && total >= 12u) {
            size_t nlen = 0;
            uint16_t segment = rd16(rec + 8, 0);
            uint32_t offset = rd32(rec + 4, 0);
            if (segment >= 1u && segment <= nsec && name_ok(rec + 11, (size_t)total - 11u, &nlen)) {
                const unsigned char *sec = buf + secoff + (size_t)(segment - 1u) * 40u;
                uint64_t va = image_base + (uint64_t)rd32(sec + 12, 0) + (uint64_t)offset;
                if (va_in_code(c, va) && push_symbol(out, va, rec + 11, nlen) != 0) {
                    return 1;
                }
            }
        }
        q += total;
    }
    return 0;
}

static int collect_pe_codeview(const unsigned char *buf, size_t n, uint64_t coff_off,
                               const DisasmContainer *c, DisasmSymbolTable *out) {
    if (!fits(n, coff_off, 20)) {
        return 0;
    }
    const unsigned char *hdr = buf + coff_off;
    uint16_t nsec = rd16(hdr + 2, 0);
    uint16_t optsz = rd16(hdr + 16, 0);
    if (optsz < 32 || !fits(n, coff_off + 20u, optsz)) {
        return 0;
    }
    uint64_t image_base = 0;
    if (pe_opt_image_base(hdr + 20, optsz, &image_base) == 0) {
        return 0;
    }
    uint64_t secoff = coff_off + 20u + (uint64_t)optsz;
    if (!fits(n, secoff, (uint64_t)nsec * 40u)) {
        return 0;
    }
    for (uint16_t i = 0; i < nsec; i++) {
        const unsigned char *s = buf + secoff + (size_t)i * 40u;
        if (memcmp(s, ".debug$S", 8) != 0) {
            continue;
        }
        uint32_t vsize = rd32(s + 8, 0);
        uint32_t rawsize = rd32(s + 16, 0);
        uint32_t rawptr = rd32(s + 20, 0);
        uint64_t seclen = rawsize;
        if (vsize && (uint64_t)vsize < seclen) {
            seclen = (uint64_t)vsize;
        }
        if (seclen < 8u || !fits(n, rawptr, seclen)) {
            continue;
        }
        const unsigned char *blob = buf + rawptr;
        if (rd32(blob, 0) != 4u) { /* CV_SIGNATURE */
            continue;
        }
        size_t pos = 4;
        while (pos + 8 <= (size_t)seclen) {
            uint32_t kind = rd32(blob + pos, 0);
            uint32_t size = rd32(blob + pos + 4, 0);
            if ((uint64_t)size > (uint64_t)seclen - pos - 8u) {
                break;
            }
            if (kind == 0xf1u) { /* SYMBOLS subsection */
                int rc =
                    collect_cv_symbols(blob + pos + 8, size, image_base, buf, secoff, nsec, c, out);
                if (rc != 0) {
                    return rc;
                }
            }
            uint64_t next = ((uint64_t)pos + 8u + size + 3u) & ~(uint64_t)3u;
            if (next <= pos || next >= (uint64_t)seclen) {
                break;
            }
            pos = (size_t)next;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ entry */

int disasm_symbols_collect(const unsigned char *buf, size_t n, const DisasmContainer *c,
                           DisasmSymbolTable *out) {
    memset(out, 0, sizeof *out);
    if (!buf || !c || c->kind == DISASM_CONTAINER_NONE || c->n_sections == 0) {
        return 0;
    }
    int rc = 0;
    switch (c->kind) {
    case DISASM_CONTAINER_MACHO: {
        int is64 = (buf[0] == 0xCF && buf[1] == 0xFA);
        int be = (buf[0] == 0xFE);
        if (n < (is64 ? 32u : 28u)) {
            return 0;
        }
        rc = collect_macho(buf, n, is64, be, c, out);
        break;
    }
    case DISASM_CONTAINER_ELF:
        rc = collect_elf(buf, n, c, out);
        break;
    case DISASM_CONTAINER_PE: {
        uint32_t pe = rd32(buf + 0x3c, 0);
        rc = collect_coff(buf, n, (uint64_t)pe + 4u, 1, c, out);
        if (rc == 0) {
            rc = collect_pe_exports(buf, n, (uint64_t)pe + 4u, c, out);
        }
        if (rc == 0) {
            rc = collect_pe_codeview(buf, n, (uint64_t)pe + 4u, c, out);
        }
        break;
    }
    case DISASM_CONTAINER_COFF:
        rc = collect_coff(buf, n, 0, 0, c, out);
        break;
    default:
        break;
    }
    if (rc != 0) {
        disasm_symbols_free(out);
        return 1;
    }
    if (out->n > 1) {
        qsort(out->items, out->n, sizeof *out->items, cmp_symbol);
        size_t w = 1;
        for (size_t i = 1; i < out->n; i++) {
            if (out->items[i].va == out->items[w - 1].va &&
                strcmp(out->items[i].name, out->items[w - 1].name) == 0) {
                free(out->items[i].name);
            } else {
                out->items[w++] = out->items[i];
            }
        }
        out->n = w;
    }
    return 0;
}

void disasm_symbols_free(DisasmSymbolTable *t) {
    for (size_t i = 0; i < t->n; i++) {
        free(t->items[i].name);
    }
    free(t->items);
    memset(t, 0, sizeof *t);
}
