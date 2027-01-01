/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h>
#endif

/* link_macho_out.c：Mach-O 64 MH_EXECUTE 布局、写出与 ad-hoc 签名
 * （ADR-0221 D2–D4）。
 *
 * 段序 __PAGEZERO → __TEXT → __DATA → __LINKEDIT。文件偏移与虚拟地址
 * 按页对齐；节内用 s->rva 表示相对镜像基址的虚拟偏移，s->file_off 表示
 * 文件偏移（zerofill 节没有文件内容）。动态链接用 __stubs/__got 与
 * LC_DYLD_INFO_ONLY 的立即绑定 opcodes；两种形态都写 ad-hoc 签名。 */

enum {
#define MACHO_MAGIC_64 0xFEEDFACFu
#define MACHO_MAGIC_32 0xFEEDFACEu
    MACHO_CPU_TYPE_X86_64 = 0x01000007,
    MACHO_CPU_SUBTYPE_X86_64_ALL = 3,
    MACHO_CPU_TYPE_I386 = 7,
    MACHO_CPU_SUBTYPE_I386_ALL = 3,
    MACHO_FILETYPE_EXECUTE = 2,
    MACHO_MH_NOUNDEFS = 0x1,
    MACHO_MH_DYLDLINK = 0x4,
    MACHO_MH_TWOLEVEL = 0x80,
    MACHO_LC_SEGMENT_64 = 0x19,
    MACHO_LC_SEGMENT = 0x1,
    MACHO_LC_LOAD_DYLINKER = 0x0E,
    MACHO_LC_LOAD_DYLIB = 0x0C,
#define MACHO_LC_MAIN 0x80000028u
    MACHO_LC_BUILD_VERSION = 0x32,
#define MACHO_LC_DYLD_INFO_ONLY 0x80000022u
    MACHO_LC_SYMTAB = 0x02,
    MACHO_LC_DYSYMTAB = 0x0B,
    MACHO_LC_CODE_SIGNATURE = 0x1D,
    MACHO_N_UNDF = 0x00,
    MACHO_N_SECT = 0x0E,
    MACHO_N_EXT = 0x01,
    MACHO_HEADER_LEN = 32,
    MACHO_HEADER_LEN_32 = 28,
    MACHO_SEGMENT_CMD_LEN = 72,
    MACHO_SEGMENT_CMD_LEN_32 = 56,
    MACHO_SECTION_LEN = 80,
    MACHO_SECTION_LEN_32 = 68,
    MACHO_S_ZEROFILL = 0x01,
#define MACHO_S_ATTR_PURE_INSTRUCTIONS 0x80000000u
    MACHO_S_ATTR_SOME_INSTRUCTIONS = 0x00000400,
    MACHO_PROT_READ = 1,
    MACHO_PROT_WRITE = 2,
    MACHO_PROT_EXEC = 4,
    MACHO_PLATFORM_MACOS = 1,
    MACHO_MIN_OS_11_0 = (11u << 16),
    MACHO_MIN_OS_10_13 = (10u << 16) | (13u << 8)
};

typedef struct {
    int text, rodata, stubs, data, bss, got;
    int has_data;
    uint32_t ncmds;
    uint32_t sizeofcmds;
    uint32_t text_off;
    uint32_t text_end;
    uint32_t text_vmsize;
    uint32_t data_off;
    uint32_t data_file_end;
    uint32_t data_filesize;
    uint32_t data_vmsize;
    uint32_t linkedit_off;    /* file offset of __LINKEDIT */
    uint32_t linkedit_vm_off; /* virtual offset of __LINKEDIT; >= linkedit_off with zerofill */
    uint32_t link_filesize;
    uint32_t link_vmsize;
    uint32_t bind_off;
    uint32_t bind_size;
    uint32_t symoff; /* -g: nlist/nlist_64 array in __LINKEDIT */
    uint32_t nsyms;
    uint32_t stroff; /* -g: string table in __LINKEDIT */
    uint32_t strsize;
    uint32_t ilocalsym; /* -g: LC_DYSYMTAB local/external ranges */
    uint32_t nlocalsym;
    uint32_t iextdefsym;
    uint32_t nextdefsym;
    uint32_t iundefsym; /* -g: undefined external range (ADR-0307) */
    uint32_t nundefsym;
    uint32_t sig_off;
    uint32_t sig_size;
    uint32_t entry_off;
} MachLayout;

static int sec_by_name(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static uint32_t align8(uint32_t v) { return link_align_up(v, 8); }

static uint32_t log2_align(uint32_t a) {
    uint32_t n = 0;
    if (a == 0) {
        return 0;
    }
    while (a > 1 && n < 31) {
        a >>= 1;
        n++;
    }
    return n;
}

static uint32_t str_cmd_size(uint32_t base, const char *s) {
    return align8(base + (uint32_t)strlen(s) + 1);
}

/* CodeDirectory 版本 0x20100 的固定头 + 标识串 + 5 个特殊槽。 */
#define CD_HEADER 48u
#define CD_IDENT 12u /* "tatum-link\0" 补到 4 字节 */
#define CD_SPECIALS 5u
#define CD_VERSION 0x20100u

static uint32_t sig_size_for(uint32_t code_limit) {
    uint32_t ncode = (code_limit + 0xFFFu) / 0x1000u;
    uint32_t cd = CD_HEADER + CD_IDENT + CD_SPECIALS * 32u + ncode * 32u;
    uint32_t raw = 12u + 3u * 8u + cd + 12u + 12u;
    return link_align_up(raw, 16);
}

static void put_zero(SBuf *b, size_t n) {
    static const char zeros[16] = {0};
    while (n > 0) {
        size_t k = n > sizeof zeros ? sizeof zeros : n;
        sbuf_putn(b, zeros, k);
        n -= k;
    }
}

static void put_segment(SBuf *b, const char *name, uint64_t vmaddr, uint64_t vmsize,
                        uint64_t fileoff, uint64_t filesize, uint32_t maxprot, uint32_t initprot,
                        uint32_t nsects, uint32_t flags) {
    uint8_t p[MACHO_SEGMENT_CMD_LEN];
    memset(p, 0, sizeof p);
    link_wr32(p + 0, MACHO_LC_SEGMENT_64);
    link_wr32(p + 4, MACHO_SEGMENT_CMD_LEN + nsects * MACHO_SECTION_LEN);
    memcpy(p + 8, name, strlen(name) > 15 ? 15 : strlen(name));
    link_wr64(p + 24, vmaddr);
    link_wr64(p + 32, vmsize);
    link_wr64(p + 40, fileoff);
    link_wr64(p + 48, filesize);
    link_wr32(p + 56, maxprot);
    link_wr32(p + 60, initprot);
    link_wr32(p + 64, nsects);
    link_wr32(p + 68, flags);
    sbuf_putn(b, (const char *)p, sizeof p);
}

static void put_section(SBuf *b, const char *sect, const char *seg, uint64_t addr, uint64_t size,
                        uint32_t offset, uint32_t align, uint32_t flags) {
    uint8_t p[MACHO_SECTION_LEN];
    memset(p, 0, sizeof p);
    memcpy(p + 0, sect, strlen(sect) > 15 ? 15 : strlen(sect));
    memcpy(p + 16, seg, strlen(seg) > 15 ? 15 : strlen(seg));
    link_wr64(p + 32, addr);
    link_wr64(p + 40, size);
    link_wr32(p + 48, offset);
    link_wr32(p + 52, log2_align(align));
    link_wr32(p + 64, flags);
    sbuf_putn(b, (const char *)p, sizeof p);
}

static void put_segment32(SBuf *b, const char *name, uint32_t vmaddr, uint32_t vmsize,
                          uint32_t fileoff, uint32_t filesize, uint32_t maxprot, uint32_t initprot,
                          uint32_t nsects, uint32_t flags) {
    uint8_t p[MACHO_SEGMENT_CMD_LEN_32];
    memset(p, 0, sizeof p);
    link_wr32(p + 0, MACHO_LC_SEGMENT);
    link_wr32(p + 4, MACHO_SEGMENT_CMD_LEN_32 + nsects * MACHO_SECTION_LEN_32);
    memcpy(p + 8, name, strlen(name) > 15 ? 15 : strlen(name));
    link_wr32(p + 24, vmaddr);
    link_wr32(p + 28, vmsize);
    link_wr32(p + 32, fileoff);
    link_wr32(p + 36, filesize);
    link_wr32(p + 40, maxprot);
    link_wr32(p + 44, initprot);
    link_wr32(p + 48, nsects);
    link_wr32(p + 52, flags);
    sbuf_putn(b, (const char *)p, sizeof p);
}

static void put_section32(SBuf *b, const char *sect, const char *seg, uint32_t addr, uint32_t size,
                          uint32_t offset, uint32_t align, uint32_t flags) {
    uint8_t p[MACHO_SECTION_LEN_32];
    memset(p, 0, sizeof p);
    memcpy(p + 0, sect, strlen(sect) > 15 ? 15 : strlen(sect));
    memcpy(p + 16, seg, strlen(seg) > 15 ? 15 : strlen(seg));
    link_wr32(p + 32, addr);
    link_wr32(p + 36, size);
    link_wr32(p + 40, offset);
    link_wr32(p + 44, log2_align(align));
    link_wr32(p + 56, flags);
    sbuf_putn(b, (const char *)p, sizeof p);
}

static void put_segment_any(SBuf *b, bool is32, const char *name, uint64_t vmaddr, uint64_t vmsize,
                            uint64_t fileoff, uint64_t filesize, uint32_t maxprot,
                            uint32_t initprot, uint32_t nsects, uint32_t flags) {
    if (is32) {
        put_segment32(b, name, (uint32_t)vmaddr, (uint32_t)vmsize, (uint32_t)fileoff,
                      (uint32_t)filesize, maxprot, initprot, nsects, flags);
    } else {
        put_segment(b, name, vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, flags);
    }
}

static void put_section_any(SBuf *b, bool is32, const char *sect, const char *seg, uint64_t addr,
                            uint64_t size, uint32_t offset, uint32_t align, uint32_t flags) {
    if (is32) {
        put_section32(b, sect, seg, (uint32_t)addr, (uint32_t)size, offset, align, flags);
    } else {
        put_section(b, sect, seg, addr, size, offset, align, flags);
    }
}

static void put_byte(SBuf *b, unsigned v) { sbuf_putc(b, (char)(v & 0xFFu)); }

static void bind_uleb(SBuf *b, uint64_t v) {
    do {
        uint8_t byte = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v != 0) {
            byte |= 0x80;
        }
        sbuf_putc(b, (char)byte);
    } while (v != 0);
}

static int needed_ordinal(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_needed; i++) {
        if (strcmp(img->needed[i], name) == 0) {
            return (int)i + 1;
        }
    }
    return -1;
}

/* 生成立即绑定 opcodes（ADR-0221 D3）。 */
static bool make_bind(LinkImage *img, const MachLayout *L) {
    free(img->bind_data);
    img->bind_data = NULL;
    img->bind_size = 0;
    if (img->n_imports == 0) {
        return true;
    }
    int got = L->got;
    if (got < 0 || !L->has_data) {
        diag_error_c("LK022", "tatum-link", 0, "missing __got for imports");
        return false;
    }
    SBuf b;
    sbuf_init(&b);
    for (size_t i = 0; i < img->n_imports; i++) {
        const LinkImport *imp = &img->imports[i];
        int ord = needed_ordinal(img, imp->dll);
        if (ord <= 0) {
            sbuf_free(&b);
            diag_error_c("LK022", "tatum-link", 0, "import '%s' has no dylib ordinal", imp->name);
            return false;
        }
        if (ord <= 15) {
            sbuf_putc(&b, (char)(0x10 | ord));
        } else {
            sbuf_putc(&b, (char)0x20);
            bind_uleb(&b, (uint64_t)ord);
        }
        sbuf_putc(&b, (char)0x40); /* SET_SYMBOL_TRAILING_FLAGS_IMM */
        sbuf_puts(&b, imp->name);
        sbuf_putc(&b, '\0');
        sbuf_putc(&b, (char)(0x50 | 1)); /* SET_TYPE_IMM(POINTER) */
        sbuf_putc(&b, (char)(0x70 | 2)); /* SET_SEGMENT_AND_OFFSET_ULEB */
        bind_uleb(&b, (uint64_t)img->secs[got].rva + imp->iat_off - L->data_off);
        put_byte(&b, 0x90); /* DO_BIND */
    }
    sbuf_putc(&b, '\0'); /* DONE */
    img->bind_data = (uint8_t *)tatum_xmalloc(b.len ? b.len : 1);
    memcpy(img->bind_data, b.data, b.len);
    img->bind_size = b.len;
    sbuf_free(&b);
    return true;
}

/* ADR-0306 D2/D3 + ADR-0307 D2: synthesize a native nlist/nlist_64 array and
 * string table from LinkDbgSym (populated by link_macho.c under -g) plus the
 * undefined imports. Order is locals, external/weak defined, then undefined
 * external entries so LC_DYSYMTAB splits them at contiguous boundaries. */
static bool symtab_name_ok(const char *name) {
    if (!name || !name[0] || strlen(name) > 255) {
        return false;
    }
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        if (*p < 0x20u || *p > 0x7Eu) {
            return false;
        }
    }
    return true;
}

static uint32_t strtab_add(SBuf *strs, const char *name) {
    size_t k = 1;
    while (k < strs->len) {
        if (strcmp(strs->data + k, name) == 0) {
            return (uint32_t)k;
        }
        k += strlen(strs->data + k) + 1;
    }
    uint32_t strx = (uint32_t)strs->len;
    sbuf_putn(strs, name, strlen(name) + 1);
    return strx;
}

static bool build_macho_symtab(const LinkImage *img, MachLayout *L, SBuf *syms, SBuf *strs) {
    int *sec_map = (int *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *sec_map);
    for (size_t i = 0; i < img->n_secs; i++) {
        sec_map[i] = 0;
    }
    int nsect = 0;
    const int out_secs[6] = {L->text, L->rodata, L->stubs, L->data, L->bss, L->got};
    for (int i = 0; i < 6; i++) {
        int s = out_secs[i];
        if (s >= 0 && (size_t)s < img->n_secs) {
            sec_map[s] = ++nsect;
        }
    }
    sbuf_putc(strs, 0);
    uint32_t nlocalsym = 0, nextdefsym = 0, nundefsym = 0;
    bool is32 = img->bits == 32;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < img->n_dbg_syms; i++) {
            const LinkDbgSym *s = &img->dbg_syms[i];
            if ((s->bind == 0 ? 0 : 1) != pass) {
                continue;
            }
            if (s->sec < 0 || (size_t)s->sec >= img->n_secs || !sec_map[s->sec] ||
                !symtab_name_ok(s->name)) {
                continue;
            }
            uint32_t strx = strtab_add(strs, s->name);
            uint64_t val = img->image_base + img->secs[s->sec].rva + s->off;
            if (is32 && val > 0xFFFFFFFFull) {
                free(sec_map);
                diag_error_c("LK022", "tatum-link", 0, "Mach-O symbol value overflows 32 bits");
                return false;
            }
            uint8_t ntype = (uint8_t)(MACHO_N_SECT | (s->bind != 0 ? MACHO_N_EXT : 0));
            objfmt_put_u32(syms, strx);
            put_byte(syms, ntype);
            put_byte(syms, (unsigned)sec_map[s->sec]);
            put_byte(syms, 0); /* n_desc low */
            put_byte(syms, 0); /* n_desc high */
            if (is32) {
                objfmt_put_u32(syms, (uint32_t)val);
            } else {
                objfmt_put_u64(syms, val);
            }
            if (pass == 0) {
                nlocalsym++;
            } else {
                nextdefsym++;
            }
        }
    }
    /* ADR-0307 D2: undefined external entries follow the defined groups. The
     * n_desc library ordinal is the 1-based LC_LOAD_DYLIB order used by
     * make_bind(); make_bind() already reports LK022 when an import has none. */
    for (size_t i = 0; i < img->n_imports; i++) {
        const LinkImport *imp = &img->imports[i];
        if (!symtab_name_ok(imp->name)) {
            continue;
        }
        bool dup = false;
        for (size_t j = 0; j < i; j++) {
            if (img->imports[j].name && strcmp(img->imports[j].name, imp->name) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        int ord = needed_ordinal(img, imp->dll);
        if (ord <= 0) {
            continue;
        }
        uint32_t strx = strtab_add(strs, imp->name);
        objfmt_put_u32(syms, strx);
        put_byte(syms, (unsigned)(MACHO_N_UNDF | MACHO_N_EXT));
        put_byte(syms, 0);                      /* n_sect = NO_SECT */
        put_byte(syms, 0);                      /* n_desc low */
        put_byte(syms, (unsigned)(ord & 0xFF)); /* n_desc high: library ordinal */
        if (is32) {
            objfmt_put_u32(syms, 0);
        } else {
            objfmt_put_u64(syms, 0);
        }
        nundefsym++;
    }
    free(sec_map);
    L->nsyms = nlocalsym + nextdefsym + nundefsym;
    L->strsize = (uint32_t)strs->len;
    L->ilocalsym = 0;
    L->nlocalsym = nlocalsym;
    L->iextdefsym = nlocalsym;
    L->nextdefsym = nextdefsym;
    /* Keep iundefsym zero when there are no undefined entries so static -g
     * output stays byte-identical to ADR-0306. */
    L->iundefsym = nundefsym ? nlocalsym + nextdefsym : 0;
    L->nundefsym = nundefsym;
    return true;
}

static bool compute_layout(LinkImage *img, MachLayout *L) {
    memset(L, 0, sizeof *L);
    L->text = sec_by_name(img, ".text");
    L->rodata = sec_by_name(img, ".rodata");
    L->stubs = sec_by_name(img, ".stubs");
    L->data = sec_by_name(img, ".data");
    L->bss = sec_by_name(img, ".bss");
    L->got = sec_by_name(img, ".got");

    bool has_text = L->text >= 0 && img->secs[L->text].size > 0;
    bool has_ro = L->rodata >= 0 && img->secs[L->rodata].size > 0;
    bool has_stubs = L->stubs >= 0 && img->secs[L->stubs].size > 0;
    bool has_data = L->data >= 0 && img->secs[L->data].size > 0;
    bool has_bss = L->bss >= 0 && img->secs[L->bss].size > 0;
    bool has_got = L->got >= 0 && img->secs[L->got].size > 0;
    L->has_data = has_data || has_bss || has_got;

    uint32_t text_nsects = (has_text ? 1u : 0u) + (has_ro ? 1u : 0u) + (has_stubs ? 1u : 0u);
    uint32_t data_nsects = (has_data ? 1u : 0u) + (has_bss ? 1u : 0u) + (has_got ? 1u : 0u);

    bool is32 = img->bits == 32;
    uint32_t seglen = is32 ? MACHO_SEGMENT_CMD_LEN_32 : MACHO_SEGMENT_CMD_LEN;
    uint32_t seclen = is32 ? MACHO_SECTION_LEN_32 : MACHO_SECTION_LEN;
    uint32_t ncmds = 3; /* PAGEZERO + TEXT + LINKEDIT */
    if (L->has_data) {
        ncmds++;
    }
    ncmds += 3; /* dylinker + main + build version */
    ncmds += (uint32_t)img->n_needed;
    ncmds++; /* LC_DYLD_INFO_ONLY (ADR-0272: required by dyld even with no imports) */
    ncmds++; /* LC_DYSYMTAB (ADR-0272: required by dyld next) */
    ncmds++; /* LC_SYMTAB (ADR-0272: otool requires it with LC_DYSYMTAB) */
    if (img->n_imports == 0) {
        ncmds++; /* LC_LOAD_DYLIB libSystem.B.dylib for LC_MAIN (ADR-0272) */
    }
    ncmds++; /* LC_CODE_SIGNATURE */
    uint32_t sizeofcmds = seglen * 2 + text_nsects * seclen;
    if (L->has_data) {
        sizeofcmds += seglen + data_nsects * seclen;
    }
    sizeofcmds += seglen; /* __LINKEDIT */
    sizeofcmds += str_cmd_size(12, "/usr/lib/dyld");
    sizeofcmds += 24; /* LC_MAIN */
    sizeofcmds += 24; /* LC_BUILD_VERSION */
    for (size_t i = 0; i < img->n_needed; i++) {
        sizeofcmds += str_cmd_size(24, img->needed[i]);
    }
    sizeofcmds += 48; /* LC_DYLD_INFO_ONLY (ADR-0272) */
    sizeofcmds += 80; /* LC_DYSYMTAB (ADR-0272) */
    sizeofcmds += 24; /* LC_SYMTAB (ADR-0272) */
    if (img->n_imports == 0) {
        sizeofcmds += str_cmd_size(24, "/usr/lib/libSystem.B.dylib");
    }
    sizeofcmds += 16; /* LC_CODE_SIGNATURE */

    L->ncmds = ncmds;
    L->sizeofcmds = sizeofcmds;

    uint32_t header = (is32 ? MACHO_HEADER_LEN_32 : MACHO_HEADER_LEN) + sizeofcmds;
    uint32_t text_align = has_text ? img->secs[L->text].align : 16;
    if (text_align < 16) {
        text_align = 16;
    }
    L->text_off = link_align_up(header, text_align);
    uint32_t cur = L->text_off;
    if (has_text) {
        img->secs[L->text].rva = cur;
        img->secs[L->text].file_off = cur;
        cur += (uint32_t)img->secs[L->text].size;
    }
    if (has_ro) {
        uint32_t a = img->secs[L->rodata].align ? img->secs[L->rodata].align : 1;
        cur = link_align_up(cur, a);
        img->secs[L->rodata].rva = cur;
        img->secs[L->rodata].file_off = cur;
        cur += (uint32_t)img->secs[L->rodata].size;
    }
    if (has_stubs) {
        cur = link_align_up(cur, 2);
        img->secs[L->stubs].rva = cur;
        img->secs[L->stubs].file_off = cur;
        cur += (uint32_t)img->secs[L->stubs].size;
    }
    L->text_end = cur;
    L->text_vmsize = link_align_up(cur, 0x1000);

    L->data_off = L->text_vmsize;
    uint32_t vm = L->data_off;
    uint32_t file = L->data_off;
    L->data_file_end = file;
    if (has_data) {
        uint32_t a = img->secs[L->data].align ? img->secs[L->data].align : 1;
        vm = link_align_up(vm, a);
        file = link_align_up(file, a);
        img->secs[L->data].rva = vm;
        img->secs[L->data].file_off = file;
        vm += (uint32_t)img->secs[L->data].size;
        file += (uint32_t)img->secs[L->data].size;
        L->data_file_end = file;
    }
    if (has_bss) {
        uint32_t a = img->secs[L->bss].align ? img->secs[L->bss].align : 1;
        vm = link_align_up(vm, a);
        img->secs[L->bss].rva = vm;
        img->secs[L->bss].file_off = 0;
        vm += (uint32_t)img->secs[L->bss].size;
    }
    if (has_got) {
        uint32_t got_align = is32 ? 4 : 8;
        vm = link_align_up(vm, got_align);
        file = link_align_up(L->data_file_end, got_align);
        img->secs[L->got].rva = vm;
        img->secs[L->got].file_off = file;
        vm += (uint32_t)img->secs[L->got].size;
        file += (uint32_t)img->secs[L->got].size;
        L->data_file_end = file;
    }
    if (L->has_data) {
        L->data_filesize = link_align_up(L->data_file_end - L->data_off, 0x1000);
        L->data_vmsize = link_align_up(vm - L->data_off, 0x1000);
    }

    L->linkedit_off = L->has_data ? L->data_off + L->data_filesize : L->text_vmsize;
    /* Zerofill (__bss) bytes live only in vmsize, so the virtual address of
     * __LINKEDIT advances past them while its file offset follows the data
     * bytes; otherwise __LINKEDIT would overlap __DATA (matum TC-0187). */
    L->linkedit_vm_off = L->has_data ? L->data_off + L->data_vmsize : L->text_vmsize;
    L->bind_off = L->linkedit_off;
    if (!make_bind(img, L)) {
        return false;
    }
    L->bind_size = (uint32_t)img->bind_size;
    if (img->emit_debug) {
        SBuf syms, strs;
        sbuf_init(&syms);
        sbuf_init(&strs);
        if (!build_macho_symtab(img, L, &syms, &strs)) {
            sbuf_free(&syms);
            sbuf_free(&strs);
            return false;
        }
        L->symoff = link_align_up(L->linkedit_off + L->bind_size, 8);
        L->stroff = L->symoff + (uint32_t)syms.len;
        L->strsize = L->nsyms ? (uint32_t)strs.len : 0;
        sbuf_free(&syms);
        sbuf_free(&strs);
        L->sig_off = link_align_up(L->stroff + L->strsize, 16);
    } else {
        L->sig_off = link_align_up(L->linkedit_off + L->bind_size, 16);
    }
    L->sig_size = sig_size_for(L->sig_off);
    L->link_filesize = L->sig_off + L->sig_size - L->linkedit_off;
    L->link_vmsize = link_align_up(L->link_filesize, 0x1000);
    img->sig_off = L->sig_off;
    img->sig_size = L->sig_size;

    if (L->text_off > 0xFFFFFFFFu || L->data_file_end > 0xFFFFFFFFu || L->sig_off > 0xFFFFFFFFu ||
        L->linkedit_off > 0xFFFFFFFFu || L->linkedit_vm_off > 0xFFFFFFFFu ||
        L->data_vmsize > 0xFFFFFFFFu || L->symoff > 0xFFFFFFFFu || L->stroff > 0xFFFFFFFFu ||
        L->stroff + L->strsize > 0xFFFFFFFFu) {
        diag_error_c("LK022", "tatum-link", 0, "Mach-O layout overflows 32 bits");
        return false;
    }
    return true;
}

static bool entry_offset(const LinkImage *img, const char *entry, uint32_t *out) {
    int si = link_sym_find(img, entry);
    if (si < 0 || img->syms[si].sec < 0) {
        diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined", entry);
        return false;
    }
    const LinkSym *s = &img->syms[si];
    const LinkOutSection *sec = &img->secs[s->sec];
    if (sec->bss || s->off > sec->size) {
        diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' has no file-backed address",
                     entry);
        return false;
    }
    uint64_t off = (uint64_t)sec->file_off + s->off;
    if (off > 0xFFFFFFFFull) {
        diag_error_c("LK022", "tatum-link", 0, "entry offset overflows");
        return false;
    }
    *out = (uint32_t)off;
    return true;
}

bool link_macho_layout(LinkImage *img, const char *entry) {
    MachLayout L;
    if (!compute_layout(img, &L)) {
        return false;
    }
    if (!entry_offset(img, entry, &L.entry_off)) {
        return false;
    }
    img->entry_rva = L.entry_off;
    return true;
}

bool link_macho_fixup(LinkImage *img) {
    if (img->n_imports == 0) {
        return true;
    }
    bool have_stub = false;
    for (size_t i = 0; i < img->n_imports; i++) {
        if (!img->imports[i].data) {
            have_stub = true;
            break;
        }
    }
    int stubs = sec_by_name(img, ".stubs");
    int got = sec_by_name(img, ".got");
    if (got < 0 || (have_stub && stubs < 0)) {
        diag_error_c("LK022", "tatum-link", 0, "missing __stubs/__got");
        return false;
    }
    LinkOutSection *st = stubs >= 0 ? &img->secs[stubs] : NULL;
    LinkOutSection *gt = &img->secs[got];
    bool is32 = img->bits == 32;
    size_t slot = is32 ? 4 : 8;
    for (size_t i = 0; i < img->n_imports; i++) {
        LinkImport *imp = &img->imports[i];
        if (imp->data) {
            if ((uint64_t)imp->iat_off + slot > gt->size) {
                diag_error_c("LK022", "tatum-link", 0, "import slot is outside its section");
                return false;
            }
            continue;
        }
        if ((uint64_t)imp->thunk_off + 6 > st->size || (uint64_t)imp->iat_off + slot > gt->size ||
            !st->data) {
            diag_error_c("LK022", "tatum-link", 0, "import slot is outside its section");
            return false;
        }
        int64_t target = (int64_t)img->image_base + gt->rva + imp->iat_off;
        if (is32) {
            if (target > 0xFFFFFFFFll) {
                diag_error_c("LK022", "tatum-link", 0, "__got slot overflows 32 bits");
                return false;
            }
            link_wr32(st->data + imp->thunk_off + 2, (uint32_t)target);
        } else {
            int64_t P = (int64_t)img->image_base + st->rva + imp->thunk_off + 6;
            int64_t disp = target - P;
            if (disp < INT32_MIN || disp > INT32_MAX) {
                diag_error_c("LK022", "tatum-link", 0, "__stubs displacement overflows");
                return false;
            }
            link_wr32(st->data + imp->thunk_off + 2, (uint32_t)(int32_t)disp);
        }
    }
    return true;
}

bool link_macho_relocs_apply(LinkImage *img) {
    /* Mach-O 读取阶段已把符号与加数归一化为通用形式，直接复用 ELF 的
     * S + A / S + A - P 回填逻辑。 */
    return link_elf_relocs_apply(img);
}

/* --------------------------------------------------------------- 签名 */

static void build_signature(const SBuf *file, uint32_t sig_off, SBuf *sig) {
    uint32_t ncode = (sig_off + 0xFFFu) / 0x1000u;
    uint32_t cd_len = CD_HEADER + CD_IDENT + CD_SPECIALS * 32u + ncode * 32u;

    uint8_t req[12] = {0};
    link_wr32(req, 0xFADE0C01u);
    link_wr32(req + 4, 12);
    uint8_t ent[12] = {0};
    link_wr32(ent, 0xFADE7171u);
    link_wr32(ent + 4, 12);

    SBuf cd;
    sbuf_init(&cd);
    objfmt_put_u32(&cd, 0xFADE0C02u);                              /* magic */
    objfmt_put_u32(&cd, cd_len);                                   /* length */
    objfmt_put_u32(&cd, CD_VERSION);                               /* version */
    objfmt_put_u32(&cd, 2);                                        /* flags = CS_ADHOC */
    objfmt_put_u32(&cd, CD_HEADER + CD_IDENT + CD_SPECIALS * 32u); /* hashOffset */
    objfmt_put_u32(&cd, CD_HEADER);                                /* identOffset */
    objfmt_put_u32(&cd, CD_SPECIALS);                              /* nSpecialSlots */
    objfmt_put_u32(&cd, ncode);                                    /* nCodeSlots */
    objfmt_put_u32(&cd, sig_off);                                  /* codeLimit */
    sbuf_putc(&cd, 32);                                            /* hashSize */
    sbuf_putc(&cd, 2);                                             /* hashType = SHA-256 */
    sbuf_putc(&cd, 0);                                             /* platform */
    sbuf_putc(&cd, 12);                                            /* pageSize = 4 KiB */
    objfmt_put_u32(&cd, 0);                                        /* spare2 */
    objfmt_put_u32(&cd, 0);                                        /* scatterOffset */
    static const char ident[CD_IDENT] = "tatum-link";
    sbuf_putn(&cd, ident, CD_IDENT);

    /* 特殊槽按内存升序：-5 entitlements、-4 空、-3 空、-2 requirements、
     * -1 空。 */
    uint8_t h[32];
    link_sha256(ent, sizeof ent, h);
    sbuf_putn(&cd, (const char *)h, 32);
    memset(h, 0, sizeof h);
    sbuf_putn(&cd, (const char *)h, 32);
    sbuf_putn(&cd, (const char *)h, 32);
    link_sha256(req, sizeof req, h);
    sbuf_putn(&cd, (const char *)h, 32);
    memset(h, 0, sizeof h);
    sbuf_putn(&cd, (const char *)h, 32);

    for (uint32_t p = 0; p < ncode; p++) {
        uint32_t start = p * 0x1000u;
        uint32_t len = sig_off - start;
        if (len > 0x1000u) {
            len = 0x1000u;
        }
        link_sha256((const uint8_t *)file->data + start, len, h);
        sbuf_putn(&cd, (const char *)h, 32);
    }

    uint32_t total = sig_size_for(sig_off);
    objfmt_put_u32(sig, 0xFADE0CC0u); /* SuperBlob */
    objfmt_put_u32(sig, total);
    objfmt_put_u32(sig, 3);
    objfmt_put_u32(sig, 0); /* CodeDirectory */
    objfmt_put_u32(sig, 36);
    objfmt_put_u32(sig, 2); /* Requirements */
    objfmt_put_u32(sig, 36 + cd_len);
    objfmt_put_u32(sig, 5); /* Entitlements */
    objfmt_put_u32(sig, 36 + cd_len + 12);
    sbuf_putn(sig, cd.data, cd.len);
    sbuf_putn(sig, (const char *)req, sizeof req);
    sbuf_putn(sig, (const char *)ent, sizeof ent);
    sbuf_free(&cd);
}

/* --------------------------------------------------------------- 写出 */

static void put_dylinker(SBuf *b) {
    static const char path[] = "/usr/lib/dyld";
    uint32_t size = str_cmd_size(12, path);
    objfmt_put_u32(b, MACHO_LC_LOAD_DYLINKER);
    objfmt_put_u32(b, size);
    objfmt_put_u32(b, 12);
    sbuf_putn(b, path, strlen(path) + 1);
    put_zero(b, size - 12 - (strlen(path) + 1));
}

static void put_dylib(SBuf *b, const char *name, uint32_t size) {
    objfmt_put_u32(b, MACHO_LC_LOAD_DYLIB);
    objfmt_put_u32(b, size);
    objfmt_put_u32(b, 24);
    objfmt_put_u32(b, 0);        /* timestamp */
    objfmt_put_u32(b, 0x10000u); /* current_version */
    objfmt_put_u32(b, 0x10000u); /* compatibility_version */
    sbuf_putn(b, name, strlen(name) + 1);
    put_zero(b, size - 24 - (strlen(name) + 1));
}

bool link_macho_build(const LinkImage *img, SBuf *out) {
    LinkImage *mutable_img = (LinkImage *)img;
    MachLayout L;
    if (!compute_layout(mutable_img, &L)) {
        return false;
    }
    uint32_t entry = img->entry_rva;
    if (entry == 0) {
        diag_error_c("LK022", "tatum-link", 0, "layout must run before building the image");
        return false;
    }
    bool has_text = L.text >= 0 && img->secs[L.text].size > 0;
    bool has_ro = L.rodata >= 0 && img->secs[L.rodata].size > 0;
    bool has_stubs = L.stubs >= 0 && img->secs[L.stubs].size > 0;
    bool has_data = L.data >= 0 && img->secs[L.data].size > 0;
    bool has_bss = L.bss >= 0 && img->secs[L.bss].size > 0;
    bool has_got = L.got >= 0 && img->secs[L.got].size > 0;
    uint32_t text_nsects = (has_text ? 1u : 0u) + (has_ro ? 1u : 0u) + (has_stubs ? 1u : 0u);
    uint32_t data_nsects = (has_data ? 1u : 0u) + (has_bss ? 1u : 0u) + (has_got ? 1u : 0u);

    uint32_t flags = MACHO_MH_NOUNDEFS;
    if (img->n_imports > 0) {
        flags |= MACHO_MH_DYLDLINK | MACHO_MH_TWOLEVEL;
    }
    bool is32 = img->bits == 32;
    if (is32) {
        objfmt_put_u32(out, (uint32_t)MACHO_MAGIC_32);
        objfmt_put_u32(out, MACHO_CPU_TYPE_I386);
        objfmt_put_u32(out, MACHO_CPU_SUBTYPE_I386_ALL);
        objfmt_put_u32(out, MACHO_FILETYPE_EXECUTE);
        objfmt_put_u32(out, L.ncmds);
        objfmt_put_u32(out, L.sizeofcmds);
        objfmt_put_u32(out, flags);
    } else {
        objfmt_put_u32(out, (uint32_t)MACHO_MAGIC_64);
        objfmt_put_u32(out, MACHO_CPU_TYPE_X86_64);
        objfmt_put_u32(out, MACHO_CPU_SUBTYPE_X86_64_ALL);
        objfmt_put_u32(out, MACHO_FILETYPE_EXECUTE);
        objfmt_put_u32(out, L.ncmds);
        objfmt_put_u32(out, L.sizeofcmds);
        objfmt_put_u32(out, flags);
        objfmt_put_u32(out, 0);
    }

    put_segment_any(out, is32, "__PAGEZERO", 0, img->image_base, 0, 0, 0, 0, 0, 0);
    put_segment_any(out, is32, "__TEXT", img->image_base, L.text_vmsize, 0, L.text_vmsize,
                    MACHO_PROT_READ | MACHO_PROT_EXEC, MACHO_PROT_READ | MACHO_PROT_EXEC,
                    text_nsects, 0);
    if (has_text) {
        const LinkOutSection *s = &img->secs[L.text];
        put_section_any(
            out, is32, "__text", "__TEXT", img->image_base + s->rva, s->size, s->file_off, s->align,
            (uint32_t)(MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS));
    }
    if (has_ro) {
        const LinkOutSection *s = &img->secs[L.rodata];
        put_section_any(out, is32, "__const", "__TEXT", img->image_base + s->rva, s->size,
                        s->file_off, s->align, 0);
    }
    if (has_stubs) {
        const LinkOutSection *s = &img->secs[L.stubs];
        put_section_any(
            out, is32, "__stubs", "__TEXT", img->image_base + s->rva, s->size, s->file_off,
            s->align, (uint32_t)(MACHO_S_ATTR_PURE_INSTRUCTIONS | MACHO_S_ATTR_SOME_INSTRUCTIONS));
    }
    if (L.has_data) {
        put_segment_any(out, is32, "__DATA", img->image_base + L.data_off, L.data_vmsize,
                        L.data_off, L.data_filesize, MACHO_PROT_READ | MACHO_PROT_WRITE,
                        MACHO_PROT_READ | MACHO_PROT_WRITE, data_nsects, 0);
        if (has_data) {
            const LinkOutSection *s = &img->secs[L.data];
            put_section_any(out, is32, "__data", "__DATA", img->image_base + s->rva, s->size,
                            s->file_off, s->align, 0);
        }
        if (has_bss) {
            const LinkOutSection *s = &img->secs[L.bss];
            put_section_any(out, is32, "__bss", "__DATA", img->image_base + s->rva, s->size, 0,
                            s->align, MACHO_S_ZEROFILL);
        }
        if (has_got) {
            const LinkOutSection *s = &img->secs[L.got];
            put_section_any(out, is32, "__got", "__DATA", img->image_base + s->rva, s->size,
                            s->file_off, s->align, 0);
        }
    }
    put_segment_any(out, is32, "__LINKEDIT", img->image_base + L.linkedit_vm_off, L.link_vmsize,
                    L.linkedit_off, L.link_filesize, MACHO_PROT_READ, MACHO_PROT_READ, 0, 0);

    put_dylinker(out);
    if (img->n_imports == 0) {
        /* ADR-0272: macOS dyld requires libSystem's libdyld support for
         * LC_MAIN; declaring libSystem.B.dylib adds no bind opcodes. */
        put_dylib(out, "/usr/lib/libSystem.B.dylib",
                  str_cmd_size(24, "/usr/lib/libSystem.B.dylib"));
    }
    objfmt_put_u32(out, (uint32_t)MACHO_LC_MAIN);
    objfmt_put_u32(out, 24);
    objfmt_put_u64(out, entry);
    objfmt_put_u64(out, 0);
    objfmt_put_u32(out, MACHO_LC_BUILD_VERSION);
    objfmt_put_u32(out, 24);
    objfmt_put_u32(out, MACHO_PLATFORM_MACOS);
    objfmt_put_u32(out, is32 ? MACHO_MIN_OS_10_13 : MACHO_MIN_OS_11_0);
    objfmt_put_u32(out, is32 ? MACHO_MIN_OS_10_13 : MACHO_MIN_OS_11_0);
    objfmt_put_u32(out, 0);
    for (size_t i = 0; i < img->n_needed; i++) {
        put_dylib(out, img->needed[i], str_cmd_size(24, img->needed[i]));
    }
    /* ADR-0272: dyld requires LC_SYMTAB, LC_DYLD_INFO or
     * LC_DYLD_CHAINED_FIXUPS even for a static MH_EXECUTE. Always emit an
     * LC_DYLD_INFO_ONLY; its ten fields are all zero when there are no imports. */
    objfmt_put_u32(out, (uint32_t)MACHO_LC_DYLD_INFO_ONLY);
    objfmt_put_u32(out, 48);
    objfmt_put_u32(out, 0);                                   /* rebase_off */
    objfmt_put_u32(out, 0);                                   /* rebase_size */
    objfmt_put_u32(out, img->n_imports > 0 ? L.bind_off : 0); /* bind_off */
    objfmt_put_u32(out, L.bind_size);                         /* bind_size */
    objfmt_put_u32(out, 0);                                   /* weak_bind_off */
    objfmt_put_u32(out, 0);                                   /* weak_bind_size */
    objfmt_put_u32(out, 0);                                   /* lazy_bind_off */
    objfmt_put_u32(out, 0);                                   /* lazy_bind_size */
    objfmt_put_u32(out, 0);                                   /* export_off */
    objfmt_put_u32(out, 0);                                   /* export_size */
    /* ADR-0272: otool rejects LC_DYSYMTAB unless LC_SYMTAB precedes it.
     * ADR-0306: -g fills both commands with the native symbol table. */
    objfmt_put_u32(out, (uint32_t)MACHO_LC_SYMTAB);
    objfmt_put_u32(out, 24);
    objfmt_put_u32(out, img->emit_debug ? L.symoff : 0);
    objfmt_put_u32(out, img->emit_debug ? L.nsyms : 0);
    objfmt_put_u32(out, img->emit_debug ? L.stroff : 0);
    objfmt_put_u32(out, img->emit_debug ? L.strsize : 0);
    /* ADR-0272: dyld next requires LC_DYSYMTAB (80 bytes); all-zero for a
     * symbol-less static image. */
    objfmt_put_u32(out, (uint32_t)MACHO_LC_DYSYMTAB);
    objfmt_put_u32(out, 80);
    if (img->emit_debug) {
        objfmt_put_u32(out, L.ilocalsym);
        objfmt_put_u32(out, L.nlocalsym);
        objfmt_put_u32(out, L.iextdefsym);
        objfmt_put_u32(out, L.nextdefsym);
        objfmt_put_u32(out, L.iundefsym);
        objfmt_put_u32(out, L.nundefsym);
        for (int i = 0; i < 12; i++) {
            objfmt_put_u32(out, 0);
        }
    } else {
        for (int i = 0; i < 18; i++) {
            objfmt_put_u32(out, 0);
        }
    }
    objfmt_put_u32(out, MACHO_LC_CODE_SIGNATURE);
    objfmt_put_u32(out, 16);
    objfmt_put_u32(out, L.sig_off);
    objfmt_put_u32(out, L.sig_size);

    /* 节数据：文件布局里 __TEXT 从 0 开始，__DATA 在页边界。 */
    if (has_text) {
        const LinkOutSection *s = &img->secs[L.text];
        if (out->len > s->file_off) {
            diag_error_c("LK022", "tatum-link", 0, "section '%s' overlaps earlier output", s->name);
            return false;
        }
        put_zero(out, s->file_off - out->len);
        sbuf_putn(out, (const char *)s->data, s->size);
    }
    if (has_ro) {
        const LinkOutSection *s = &img->secs[L.rodata];
        if (out->len > s->file_off) {
            diag_error_c("LK022", "tatum-link", 0, "section '%s' overlaps earlier output", s->name);
            return false;
        }
        put_zero(out, s->file_off - out->len);
        sbuf_putn(out, (const char *)s->data, s->size);
    }
    if (has_stubs) {
        const LinkOutSection *s = &img->secs[L.stubs];
        if (out->len > s->file_off) {
            diag_error_c("LK022", "tatum-link", 0, "section '%s' overlaps earlier output", s->name);
            return false;
        }
        put_zero(out, s->file_off - out->len);
        sbuf_putn(out, (const char *)s->data, s->size);
    }
    if (out->len < L.data_off) {
        put_zero(out, L.data_off - out->len);
    }
    if (has_data) {
        const LinkOutSection *s = &img->secs[L.data];
        if (out->len > s->file_off) {
            diag_error_c("LK022", "tatum-link", 0, "section '%s' overlaps earlier output", s->name);
            return false;
        }
        put_zero(out, s->file_off - out->len);
        sbuf_putn(out, (const char *)s->data, s->size);
    }
    if (has_got) {
        const LinkOutSection *s = &img->secs[L.got];
        if (out->len > s->file_off) {
            diag_error_c("LK022", "tatum-link", 0, "section '%s' overlaps earlier output", s->name);
            return false;
        }
        put_zero(out, s->file_off - out->len);
        sbuf_putn(out, (const char *)s->data, s->size);
    }
    if (out->len < L.linkedit_off) {
        put_zero(out, L.linkedit_off - out->len);
    }
    if (L.bind_size > 0) {
        sbuf_putn(out, (const char *)img->bind_data, L.bind_size);
    }
    if (img->emit_debug) {
        SBuf syms, strs;
        sbuf_init(&syms);
        sbuf_init(&strs);
        if (!build_macho_symtab(img, &L, &syms, &strs)) {
            sbuf_free(&syms);
            sbuf_free(&strs);
            return false;
        }
        if (out->len < L.symoff) {
            put_zero(out, L.symoff - out->len);
        }
        if (out->len != L.symoff) {
            sbuf_free(&syms);
            sbuf_free(&strs);
            diag_error_c("LK022", "tatum-link", 0, "symbol table offset mismatch");
            return false;
        }
        sbuf_putn(out, syms.data, syms.len);
        sbuf_putn(out, strs.data, strs.len);
        sbuf_free(&syms);
        sbuf_free(&strs);
    }
    if (out->len < L.sig_off) {
        put_zero(out, L.sig_off - out->len);
    }
    if (out->len != L.sig_off) {
        diag_error_c("LK022", "tatum-link", 0, "signature offset mismatch");
        return false;
    }
    SBuf sig;
    sbuf_init(&sig);
    build_signature(out, L.sig_off, &sig);
    if (sig.len > L.sig_size) {
        sbuf_free(&sig);
        diag_error_c("LK022", "tatum-link", 0, "signature size mismatch");
        return false;
    }
    sbuf_putn(out, sig.data, sig.len);
    put_zero(out, L.sig_size - sig.len);
    sbuf_free(&sig);
    return true;
}

bool link_macho_write_file(const LinkImage *img, const char *path) {
    SBuf out;
    sbuf_init(&out);
    if (!link_macho_build(img, &out)) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot build Mach-O image");
        return false;
    }
    FILE *f = fopen_utf8(path, "wb");
    if (!f) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot open output file");
        return false;
    }
    size_t written = fwrite(out.data, 1, out.len, f);
    bool ok = written == out.len;
    if (fclose(f) != 0) {
        ok = false;
    }
    sbuf_free(&out);
    if (!ok) {
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot write output file");
        return false;
    }
#ifndef _WIN32
    (void)chmod(path, 0755);
#endif
    return true;
}
