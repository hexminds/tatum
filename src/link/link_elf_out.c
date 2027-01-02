/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "link_ehframe.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h>
#endif

/* link_elf_out.c：ELF64 ET_EXEC 布局、重定位与写出（ADR-0220）。
 *
 * 固定基址；文件偏移与虚拟地址同余（vaddr = image_base + file_off），
 * R+X 段从文件 0 开始，R+W 段从下一个页边界开始。.bss 只计内存大小。
 * 动态链接时追加 .interp/.plt/.got.plt/.dynsym/.dynstr/.rela.plt/.dynamic
 * 与 PT_INTERP/PT_DYNAMIC。 */

enum {
    ELF_SHT_PROGBITS = 1,
    ELF_SHT_SYMTAB = 2,
    ELF_SHT_STRTAB = 3,
    ELF_SHT_RELA = 4,
    ELF_SHT_HASH = 5,
    ELF_SHT_DYNAMIC = 6,
    ELF_SHT_NOBITS = 8,
    ELF_SHT_DYNSYM = 11,
    ELF_SHF_WRITE = 0x1,
    ELF_SHF_ALLOC = 0x2,
    ELF_SHF_EXECINSTR = 0x4,
    ELF_SHF_TLS = 0x400,
    ELF_PT_LOAD = 1,
    ELF_PT_DYNAMIC = 2,
    ELF_PT_INTERP = 3,
    ELF_PT_TLS = 7,
    ELF_PT_GNU_STACK = 0x6474E551,
    ELF_PF_X = 0x1,
    ELF_PF_W = 0x2,
    ELF_PF_R = 0x4
};

static const char *const k_order[] = {
    ".interp",  ".text",     ".plt",     ".rodata", ".eh_frame", ".tatum.symtab", ".tatum.strtab",
    ".data",    ".got",      ".got.plt", ".dynsym", ".dynstr",   ".hash",         ".rela.plt",
    ".rel.plt", ".rela.dyn", ".dynamic", ".tdata",  ".tbss",     ".bss"};
#define ORDER_N (sizeof k_order / sizeof k_order[0])
#define RW_FIRST 7 /* ".data" 在 k_order 中的下标 */

static int sec_by_name(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool elf_dynamic(const LinkImage *img) {
    return img->n_imports > 0 || img->elf_shared || img->elf_pie;
}

/* ADR-0283 D6: .tdata/.tbss form the static TLS block. ELF32 TLS is out of
 * scope, so TLS handling is ELF64-only. */
static bool elf_has_tls(const LinkImage *img) {
    if (img->bits != 64) {
        return false;
    }
    int td = sec_by_name(img, ".tdata");
    int tb = sec_by_name(img, ".tbss");
    return (td >= 0 && img->secs[td].size > 0) || (tb >= 0 && img->secs[tb].size > 0);
}

static bool elf_tls_block(const LinkImage *img, uint32_t *start, uint32_t *filesz, uint32_t *memsz,
                          uint32_t *align) {
    int td = sec_by_name(img, ".tdata");
    int tb = sec_by_name(img, ".tbss");
    if (td >= 0 && img->secs[td].size == 0) {
        td = -1;
    }
    if (tb >= 0 && img->secs[tb].size == 0) {
        tb = -1;
    }
    if (td < 0 && tb < 0) {
        return false;
    }
    uint32_t s = td >= 0 ? img->secs[td].rva : img->secs[tb].rva;
    uint32_t f = td >= 0 ? (uint32_t)img->secs[td].size : 0;
    uint32_t end = td >= 0 ? img->secs[td].rva + (uint32_t)img->secs[td].size : s;
    uint32_t a = 1;
    if (td >= 0 && img->secs[td].align > a) {
        a = img->secs[td].align;
    }
    if (tb >= 0) {
        uint32_t tbe = img->secs[tb].rva + (uint32_t)img->secs[tb].size;
        if (tbe > end) {
            end = tbe;
        }
        if (img->secs[tb].align > a) {
            a = img->secs[tb].align;
        }
    }
    *start = s;
    *filesz = f;
    *memsz = end - s;
    *align = a;
    return true;
}

static void put_ph_any(SBuf *b, bool is32, uint32_t type, uint32_t flags, uint64_t off,
                       uint64_t vaddr, uint64_t paddr, uint64_t filesz, uint64_t memsz,
                       uint64_t align);

static void put_tls_ph(const LinkImage *img, SBuf *out, bool is32, uint64_t load_paddr) {
    uint32_t start = 0, filesz = 0, memsz = 0, align = 1;
    if (!elf_tls_block(img, &start, &filesz, &memsz, &align)) {
        return;
    }
    int td = sec_by_name(img, ".tdata");
    uint64_t off = (td >= 0 && img->secs[td].size > 0) ? img->secs[td].file_off : 0;
    put_ph_any(out, is32, ELF_PT_TLS, ELF_PF_R, off, img->image_base + start, load_paddr + start,
               filesz, memsz, align);
}

/* 按固定顺序收集要写出的节；.text 与有内容的节都保留。
 * --keep-section 节按可写性分别插入 RX 组 .rodata 之后与 RW 组 .data 之后
 * （ADR-0279 D5），不改动无 --keep-section 时的既有顺序。 */
static size_t collect(const LinkImage *img, int *out) {
    bool *used = (bool *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *used);
    memset(used, 0, (img->n_secs ? img->n_secs : 1) * sizeof *used);
    size_t n = 0;
    for (size_t k = 0; k < ORDER_N; k++) {
        int idx = sec_by_name(img, k_order[k]);
        if (idx >= 0 && (img->secs[idx].size > 0 || strcmp(k_order[k], ".text") == 0)) {
            out[n++] = idx;
            used[idx] = true;
        }
        if (k == 3 /* ".rodata" */ || k == RW_FIRST /* ".data" */) {
            bool want_rw = k == RW_FIRST;
            for (size_t j = 0; j < img->n_keep_section; j++) {
                int kidx = sec_by_name(img, img->keep_section[j]);
                if (kidx < 0 || used[kidx] || img->secs[kidx].size == 0) {
                    continue;
                }
                bool kw = (img->secs[kidx].flags & ELF_SHF_WRITE) != 0;
                if (kw == want_rw) {
                    out[n++] = kidx;
                    used[kidx] = true;
                }
            }
        }
    }
    free(used);
    return n;
}

static bool is_rw_name(const LinkImage *img, const char *name) {
    for (size_t k = RW_FIRST; k < ORDER_N; k++) {
        if (strcmp(name, k_order[k]) == 0) {
            return true;
        }
    }
    for (size_t j = 0; j < img->n_keep_section; j++) {
        if (strcmp(img->keep_section[j], name) == 0) {
            int idx = sec_by_name(img, name);
            return idx >= 0 && (img->secs[idx].flags & ELF_SHF_WRITE) != 0;
        }
    }
    return false;
}

static bool has_rw(const LinkImage *img, const int *ord, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (is_rw_name(img, img->secs[ord[i]].name) && img->secs[ord[i]].size > 0) {
            return true;
        }
    }
    return false;
}

static uint32_t phnum_for(const LinkImage *img, bool rw) {
    uint32_t n = 2; /* PT_LOAD(RX) + PT_GNU_STACK */
    if (rw) {
        n++;
    }
    if (img->n_imports > 0) {
        n++; /* PT_INTERP (only with imports; ADR-0280 D4) */
    }
    if (elf_dynamic(img)) {
        n++; /* PT_DYNAMIC */
    }
    if (elf_has_tls(img)) {
        n++; /* PT_TLS (ADR-0283 D6) */
    }
    return n;
}

static bool set_section_offsets(LinkImage *img, const int *ord, size_t n, bool rw, uint32_t *rx_end,
                                uint32_t *rw_start, uint32_t *rw_file_end, uint32_t *rw_mem_end) {
    uint32_t phnum = phnum_for(img, rw);
    uint32_t ehsize = img->bits == 32 ? 52 : 64;
    uint32_t phsize = img->bits == 32 ? 32 : 56;
    uint64_t off = ehsize + (uint64_t)phnum * phsize;
    uint64_t end = off;
    for (size_t i = 0; i < n; i++) {
        LinkOutSection *s = &img->secs[ord[i]];
        if (is_rw_name(img, s->name)) {
            continue;
        }
        uint32_t a = s->align ? s->align : 1;
        off = link_align_up((uint32_t)off, a);
        s->rva = (uint32_t)off;
        s->file_off = (uint32_t)off;
        off += s->size;
        end = off;
    }
    *rx_end = (uint32_t)end;
    uint64_t rw_off = link_align_up((uint32_t)end, 0x1000);
    *rw_start = (uint32_t)rw_off;
    uint64_t mem_end = rw_off;
    uint64_t file_end = rw_off;
    if (rw) {
        for (size_t i = 0; i < n; i++) {
            LinkOutSection *s = &img->secs[ord[i]];
            if (!is_rw_name(img, s->name)) {
                continue;
            }
            uint32_t a = s->align ? s->align : 1;
            uint64_t at = link_align_up((uint32_t)rw_off, a);
            s->rva = (uint32_t)at;
            s->file_off = (uint32_t)at;
            if (s->bss) {
                if (at + s->size > mem_end) {
                    mem_end = at + s->size;
                }
            } else {
                rw_off = at + s->size;
                if (rw_off > mem_end) {
                    mem_end = rw_off;
                }
                file_end = rw_off;
            }
        }
    }
    if (mem_end > 0xFFFFFFFFull || file_end > 0xFFFFFFFFull) {
        diag_error_c("LK008", "tatum-link", 0, "image layout overflows 32 bits");
        return false;
    }
    *rw_file_end = (uint32_t)file_end;
    *rw_mem_end = (uint32_t)mem_end;
    return true;
}

static int got_slot_find(const LinkImage *img, const char *sym) {
    if (!sym) {
        return -1;
    }
    for (size_t i = 0; i < img->n_got_entries; i++) {
        if (strcmp(img->got_entries[i].sym, sym) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool elf_got_prepare(LinkImage *img) {
    if (img->bits != 64) {
        return true;
    }
    bool need_got = false;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LinkReloc *rel = &s->relocs[r];
            if (rel->kind == LINK_R_GOTPCREL || rel->kind == LINK_R_GOTPC32 ||
                rel->kind == LINK_R_GOTOFF64) {
                need_got = true;
                if (rel->kind == LINK_R_GOTPCREL && rel->sym && got_slot_find(img, rel->sym) < 0) {
                    if (img->n_got_entries == img->cap_got_entries) {
                        size_t cap = img->cap_got_entries ? img->cap_got_entries * 2 : 8;
                        img->got_entries = (LinkGotEntry *)tatum_xrealloc(
                            img->got_entries, cap * sizeof *img->got_entries);
                        img->cap_got_entries = cap;
                    }
                    LinkGotEntry *ge = &img->got_entries[img->n_got_entries++];
                    ge->sym = str_dup(rel->sym);
                    ge->slot_off = 0;
                }
            }
        }
    }
    if (!need_got) {
        return true;
    }
    int got = link_section_find_or_add(img, ".got", ELF_SHF_WRITE | ELF_SHF_ALLOC, 8, false);
    if (got < 0) {
        diag_error_c("LK008", "tatum-link", 0, "cannot create .got");
        return false;
    }
    for (size_t i = 0; i < img->n_got_entries; i++) {
        uint8_t zero[8] = {0};
        img->got_entries[i].slot_off = (uint32_t)img->secs[got].size;
        if (!link_section_append(img, got, zero, sizeof zero, 8)) {
            diag_error_c("LK008", "tatum-link", 0, "cannot grow .got");
            return false;
        }
    }
    /* Ensure .got has non-zero size when only GOTPC32/GOTOFF64 are used. */
    if (img->secs[got].size == 0) {
        uint8_t zero[8] = {0};
        if (!link_section_append(img, got, zero, sizeof zero, 8)) {
            diag_error_c("LK008", "tatum-link", 0, "cannot grow .got");
            return false;
        }
    }
    return true;
}

/* ---------------- P30 Batch 3B: ET_DYN -shared / -pie (ADR-0280 D4) ---------------- */

#define ELF_R_X86_64_64 1
#define ELF_R_X86_64_GLOB_DAT 6
#define ELF_R_X86_64_RELATIVE 8

typedef enum { ELF_DR_NONE = 0, ELF_DR_RELATIVE, ELF_DR_SYM64, ELF_DR_BAD } ElfDynRelKind;

static int elf_import_index(const LinkImage *img, const char *name) {
    if (!name) {
        return -1;
    }
    for (size_t i = 0; i < img->n_imports; i++) {
        if (img->imports[i].name && strcmp(img->imports[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* ADR-0283 D3: index of a data import (GOT slot + GLOB_DAT), -1 otherwise. */
static int elf_import_data_index(const LinkImage *img, const char *name) {
    if (!name) {
        return -1;
    }
    for (size_t i = 0; i < img->n_imports; i++) {
        if (img->imports[i].data && img->imports[i].name &&
            strcmp(img->imports[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static size_t elf_import_func_count(const LinkImage *img) {
    size_t n = 0;
    for (size_t i = 0; i < img->n_imports; i++) {
        if (!img->imports[i].data) {
            n++;
        }
    }
    return n;
}

static int elf_dyn_export_index(const LinkImage *img, const char *name) {
    if (!name) {
        return -1;
    }
    for (size_t i = 0; i < img->n_dyn_exports; i++) {
        if (strcmp(img->dyn_exports[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool elf_dyn_export_add(LinkImage *img, const char *name, int bind, int type) {
    if (img->n_dyn_exports == img->cap_dyn_exports) {
        size_t cap = img->cap_dyn_exports ? img->cap_dyn_exports * 2 : 8;
        img->dyn_exports =
            (LinkDynExport *)tatum_xrealloc(img->dyn_exports, cap * sizeof *img->dyn_exports);
        img->cap_dyn_exports = cap;
    }
    LinkDynExport *e = &img->dyn_exports[img->n_dyn_exports];
    memset(e, 0, sizeof *e);
    e->name = str_dup(name);
    e->symidx = (uint32_t)(img->n_imports + img->n_dyn_exports + 1);
    e->bind = bind;
    e->type = type;
    img->n_dyn_exports++;
    return true;
}

/* Collect the ELF64 -shared exported symbol set (ADR-0280 D4): the --export
 * list when given, otherwise all STB_GLOBAL/STB_WEAK defined input symbols. */
static bool elf_collect_dyn_exports(LinkImage *img) {
    if (!img->elf_shared) {
        return true;
    }
    if (img->n_exports > 0) {
        for (size_t k = 0; k < img->n_exports; k++) {
            const char *name = img->exports[k].name;
            int si = link_sym_find(img, name);
            if (si < 0 || img->syms[si].sec == -1) {
                diag_error_c("LK010", "tatum-link", 0, "exported symbol '%s' is not defined", name);
                return false;
            }
            const LinkSym *s = &img->syms[si];
            int bind = s->bind == 0 ? 1 : s->bind;
            elf_dyn_export_add(img, name, bind, s->type);
        }
        return true;
    }
    for (size_t i = 0; i < img->n_syms; i++) {
        const LinkSym *s = &img->syms[i];
        if (s->sec == -1) {
            continue;
        }
        if (s->bind == 0) {
            continue;
        }
        if (elf_import_index(img, s->name) >= 0) {
            continue;
        }
        elf_dyn_export_add(img, s->name, s->bind, s->type);
    }
    return true;
}

static ElfDynRelKind elf_classify_dyn_reloc(const LinkImage *img, const LinkReloc *r) {
    if (!(img->elf_shared || img->elf_pie)) {
        return ELF_DR_NONE;
    }
    switch (r->kind) {
    case LINK_R_PC32:
    case LINK_R_PLT32:
    case LINK_R_GOTPC32:
    case LINK_R_GOTOFF64:
    case LINK_R_GOTPCREL:
        return ELF_DR_NONE; /* resolved statically (GOT slots handled separately) */
    case LINK_R_ADDR64:
    case LINK_R_ADDR32:
    case LINK_R_ABS32S: {
        if (img->elf_shared && r->kind == LINK_R_ABS32S) {
            return ELF_DR_BAD; /* no 32-bit dynamic relocation form in -shared */
        }
        if (!r->sym) {
            return ELF_DR_NONE;
        }
        int si = link_sym_find(img, r->sym);
        if (si < 0 || img->syms[si].sec == -1) {
            return ELF_DR_NONE; /* left to the LK005 path in relocs_apply */
        }
        if (elf_import_index(img, r->sym) >= 0) {
            return r->kind == LINK_R_ADDR64 ? ELF_DR_SYM64 : ELF_DR_BAD;
        }
        if (img->elf_pie) {
            return ELF_DR_RELATIVE;
        }
        if (elf_dyn_export_index(img, r->sym) >= 0) {
            return ELF_DR_SYM64;
        }
        return ELF_DR_RELATIVE;
    }
    default:
        return ELF_DR_BAD;
    }
}

static uint32_t elf_sec_shndx(const LinkImage *img, int sec) {
    int ord[ORDER_N];
    size_t n = collect(img, ord);
    for (size_t i = 0; i < n; i++) {
        if (ord[i] == sec) {
            return (uint32_t)(i + 1);
        }
    }
    return 0;
}

static bool elf_append_zeros(LinkImage *img, const char *name, uint32_t flags, uint32_t align,
                             size_t total) {
    int idx = sec_by_name(img, name);
    if (idx < 0) {
        idx = link_section_find_or_add(img, name, flags, align, false);
        if (idx < 0) {
            diag_error_c("LK008", "tatum-link", 0, "cannot create %s", name);
            return false;
        }
    }
    LinkOutSection *s = &img->secs[idx];
    if (s->size < total) {
        if (!link_section_append(img, idx, NULL, total - s->size, align)) {
            diag_error_c("LK008", "tatum-link", 0, "cannot grow %s", name);
            return false;
        }
    }
    return true;
}

/* Size the dynamic sections for -shared/-pie (after imports_resolve and
 * elf_got_prepare, before the layout pass) and validate relocation kinds. */
static bool elf_has_data_import(const LinkImage *img) {
    for (size_t i = 0; i < img->n_imports; i++) {
        if (img->imports[i].data) {
            return true;
        }
    }
    return false;
}

static uint32_t elf_sysv_hash(const char *name) {
    uint32_t h = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        h = (h << 4) + *p;
        uint32_t g = h & 0xF0000000u;
        if (g) {
            h ^= g >> 24;
        }
        h &= ~g;
    }
    return h;
}

static bool elf_dyn_prepare(LinkImage *img) {
    if (!(img->elf_shared || img->elf_pie || elf_has_data_import(img))) {
        return true;
    }
    if (!elf_collect_dyn_exports(img)) {
        return false;
    }
    size_t n_rel = 0;
    size_t n_relative = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            ElfDynRelKind k = elf_classify_dyn_reloc(img, &s->relocs[r]);
            if (k == ELF_DR_BAD) {
                diag_error_c("LK035", "tatum-link", 0,
                             "relocation kind in '%s' cannot be expressed in -shared/-pie output",
                             s->name);
                return false;
            }
            if (k == ELF_DR_RELATIVE || k == ELF_DR_SYM64) {
                n_rel++;
                if (k == ELF_DR_RELATIVE) {
                    n_relative++;
                }
            }
        }
    }
    for (size_t i = 0; i < img->n_got_entries; i++) {
        if (elf_import_data_index(img, img->got_entries[i].sym) >= 0) {
            n_rel++; /* ADR-0283 D3: GLOB_DAT for imported data slots */
        } else if (img->elf_shared && elf_dyn_export_index(img, img->got_entries[i].sym) >= 0) {
            n_rel++;
        }
    }
    img->n_dyn_relocs = n_rel;
    img->n_rela_relative = n_relative;

    size_t n_dynsym = img->n_imports + img->n_dyn_exports + 1;
    size_t dynsym_size = n_dynsym * 24;
    size_t dynstr_size = 1;
    for (size_t i = 0; i < img->n_imports; i++) {
        dynstr_size += strlen(img->imports[i].name) + 1;
    }
    for (size_t i = 0; i < img->n_needed; i++) {
        dynstr_size += strlen(img->needed[i]) + 1;
    }
    for (size_t i = 0; i < img->n_dyn_exports; i++) {
        dynstr_size += strlen(img->dyn_exports[i].name) + 1;
    }
    if (img->soname) {
        dynstr_size += strlen(img->soname) + 1;
    }
    size_t dyn_entries = img->n_needed;
    if (elf_import_func_count(img) > 0) {
        dyn_entries += 4; /* PLTGOT, PLTRELSZ, PLTREL, JMPREL */
    }
    dyn_entries += 4; /* STRTAB, SYMTAB, STRSZ, SYMENT */
    if (img->n_dyn_exports > 0) {
        dyn_entries += 1; /* DT_HASH */
    }
    if (img->soname) {
        dyn_entries += 1; /* DT_SONAME */
    }
    if (img->elf_pie) {
        dyn_entries += 1; /* DT_FLAGS_1 */
    }
    if (n_rel > 0) {
        dyn_entries += 4; /* DT_RELA family */
    }
    dyn_entries += 3; /* DT_BIND_NOW, DT_FLAGS, DT_NULL */
    size_t dyn_size = dyn_entries * 16;

    if (!elf_append_zeros(img, ".dynsym", ELF_SHF_ALLOC, 8, dynsym_size) ||
        !elf_append_zeros(img, ".dynstr", ELF_SHF_ALLOC, 1, dynstr_size) ||
        !elf_append_zeros(img, ".dynamic", ELF_SHF_ALLOC | ELF_SHF_WRITE, 8, dyn_size)) {
        return false;
    }
    if (img->n_dyn_exports > 0) {
        size_t hash_size = (2 + n_dynsym + n_dynsym) * 4;
        if (!elf_append_zeros(img, ".hash", ELF_SHF_ALLOC, 4, hash_size)) {
            return false;
        }
    }
    if (n_rel > 0) {
        if (!elf_append_zeros(img, ".rela.dyn", ELF_SHF_ALLOC, 8, n_rel * 24)) {
            return false;
        }
    }
    return true;
}

bool link_elf_layout(LinkImage *img, const char *entry, const char *interp) {
    if (!link_keep_validate_stems(img)) {
        return false;
    }
    /* ADR-0282 D4：.eh_frame 的重复 CIE 在布局前合并（会缩短节内容，必须先于
     * 段偏移分配）。 */
    if (!link_ehframe_merge(img)) {
        return false;
    }
    /* ADR-0251 D5：动态 ELF 不支持 reflect 元数据（静态链接与边界符号是其前提）。 */
    if (elf_dynamic(img) &&
        (sec_by_name(img, ".tatum.symtab") >= 0 || sec_by_name(img, ".tatum.strtab") >= 0)) {
        diag_error_c("LK009", "tatum-link", 0,
                     "'.tatum.symtab' is not supported with dynamic ELF output");
        return false;
    }
    if (!elf_got_prepare(img)) {
        return false;
    }
    if (img->elf_shared || img->elf_pie || elf_has_data_import(img)) {
        if (!elf_dyn_prepare(img)) {
            return false;
        }
    }
    if (img->n_imports > 0) {
        int ip = sec_by_name(img, ".interp");
        if (ip < 0) {
            const char *path =
                interp && interp[0]
                    ? interp
                    : (img->bits == 32 ? "/lib/ld-linux.so.2" : "/lib64/ld-linux-x86-64.so.2");
            ip = link_section_find_or_add(img, ".interp", ELF_SHF_ALLOC, 1, false);
            if (ip < 0 || !link_section_append(img, ip, path, strlen(path) + 1, 1)) {
                diag_error_c("LK008", "tatum-link", 0, "cannot create .interp");
                return false;
            }
        }
    }
    int ord[ORDER_N];
    size_t n = collect(img, ord);
    bool rw = has_rw(img, ord, n);
    uint32_t rx_end = 0, rw_start = 0, rw_file_end = 0, rw_mem_end = 0;
    if (!set_section_offsets(img, ord, n, rw, &rx_end, &rw_start, &rw_file_end, &rw_mem_end)) {
        return false;
    }
    /* 绝对地址不得超过目标位宽（ADR-0240 D1）：基址接近上限时不得静默回绕。 */
    uint64_t limit = img->bits == 32 ? 0xFFFFFFFFull : UINT64_MAX;
    uint64_t image_end = rw ? rw_mem_end : rx_end;
    if (img->image_base > limit - image_end) {
        diag_error_c("LK008", "tatum-link", 0, "image address overflows %u bits", img->bits);
        return false;
    }
    if (img->has_lma && img->lma_base > limit - image_end) {
        diag_error_c("LK008", "tatum-link", 0, "LMA address overflows %u bits", img->bits);
        return false;
    }
    (void)rx_end;
    (void)rw_start;
    (void)rw_file_end;
    if (!elf_dynamic(img)) {
        if (!link_tatum_merge(img)) {
            return false;
        }
        link_synth_resolve(img);
    }
    if (entry && entry[0]) {
        int si = link_sym_find(img, entry);
        if (si < 0 || img->syms[si].sec < 0) {
            diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined", entry);
            return false;
        }
        const LinkSym *s = &img->syms[si];
        uint64_t off = (uint64_t)img->secs[s->sec].rva + s->off;
        if (off > 0xFFFFFFFFull) {
            diag_error_c("LK008", "tatum-link", 0, "entry address overflows");
            return false;
        }
        img->entry_rva = (uint32_t)off;
    } else if (img->elf_shared) {
        img->entry_rva = 0; /* -shared: e_entry is 0 unless -e is given */
    } else {
        diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined",
                     entry ? entry : "");
        return false;
    }
    return true;
}

bool link_elf_fixup(LinkImage *img) {
    if (!elf_dynamic(img)) {
        return true;
    }
    bool is32 = img->bits == 32;
    size_t slot_sz = is32 ? 4 : 8;
    size_t sym_sz = is32 ? 16 : 24;
    size_t rel_sz = is32 ? 8 : 24;
    size_t dyn_sz = is32 ? 8 : 16;
    int plt = sec_by_name(img, ".plt");
    int got = sec_by_name(img, ".got.plt");
    int dynsym = sec_by_name(img, ".dynsym");
    int dynstr = sec_by_name(img, ".dynstr");
    int rela = sec_by_name(img, is32 ? ".rel.plt" : ".rela.plt");
    int dyn = sec_by_name(img, ".dynamic");
    size_t nfunc = elf_import_func_count(img);
    if (dynsym < 0 || dynstr < 0 || dyn < 0 || (nfunc > 0 && (plt < 0 || got < 0 || rela < 0))) {
        diag_error_c("LK008", "tatum-link", 0, "missing dynamic sections");
        return false;
    }
    size_t n = img->n_imports;
    uint32_t *need_off =
        (uint32_t *)tatum_xmalloc((img->n_needed ? img->n_needed : 1) * sizeof *need_off);
    LinkOutSection *ds = &img->secs[dynstr];
    uint32_t cur = 1;
    ds->data[0] = 0;
    for (size_t i = 0; i < n; i++) {
        LinkImport *imp = &img->imports[i];
        imp->hintname_off = cur;
        size_t len = strlen(imp->name) + 1;
        if ((size_t)cur + len > ds->size) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".dynstr is too small");
            return false;
        }
        memcpy(ds->data + cur, imp->name, len);
        cur += (uint32_t)len;
    }
    for (size_t i = 0; i < img->n_needed; i++) {
        need_off[i] = cur;
        size_t len = strlen(img->needed[i]) + 1;
        if ((size_t)cur + len > ds->size) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".dynstr is too small");
            return false;
        }
        memcpy(ds->data + cur, img->needed[i], len);
        cur += (uint32_t)len;
    }

    /* ADR-0280 D4: exported dynamic symbol names and DT_SONAME. */
    for (size_t k = 0; k < img->n_dyn_exports; k++) {
        LinkDynExport *de = &img->dyn_exports[k];
        de->name_off = cur;
        size_t len = strlen(de->name) + 1;
        if ((size_t)cur + len > ds->size) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".dynstr is too small");
            return false;
        }
        memcpy(ds->data + cur, de->name, len);
        cur += (uint32_t)len;
    }
    uint32_t soname_off = 0;
    if (img->soname) {
        soname_off = cur;
        size_t len = strlen(img->soname) + 1;
        if ((size_t)cur + len > ds->size) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".dynstr is too small");
            return false;
        }
        memcpy(ds->data + cur, img->soname, len);
        cur += (uint32_t)len;
    }

    LinkOutSection *sym = &img->secs[dynsym];
    for (size_t i = 0; i < n; i++) {
        uint8_t *e = sym->data + (i + 1) * sym_sz;
        link_wr32(e + 0, img->imports[i].hintname_off);
        uint8_t styp = img->imports[i].data ? 0x11 : 0x12; /* GLOBAL | OBJECT/FUNC */
        if (is32) {
            link_wr32(e + 4, 0);
            link_wr32(e + 8, 0);
            e[12] = styp;
            e[13] = 0;
            link_wr16(e + 14, 0); /* SHN_UNDEF */
        } else {
            e[4] = styp;
            e[5] = 0;
            link_wr16(e + 6, 0); /* SHN_UNDEF */
            link_wr64(e + 8, 0);
            link_wr64(e + 16, 0);
        }
    }

    /* ADR-0280 D4: exported dynamic symbols (.dynsym, ELF64 only). */
    for (size_t k = 0; k < img->n_dyn_exports && !is32; k++) {
        const LinkDynExport *de = &img->dyn_exports[k];
        uint8_t *e = sym->data + (size_t)de->symidx * sym_sz;
        link_wr32(e + 0, de->name_off);
        int sbind = de->bind == 2 ? 2 : 1; /* STB_WEAK / STB_GLOBAL */
        int styp = de->type == 1 ? 1 : (de->type == 2 ? 2 : 0);
        e[4] = (uint8_t)((sbind << 4) | styp);
        e[5] = 0;
        uint16_t shndx = 0;
        uint64_t value = 0;
        int si = link_sym_find(img, de->name);
        if (si >= 0) {
            const LinkSym *ls = &img->syms[si];
            if (ls->sec == -2) {
                shndx = 0xFFF1; /* SHN_ABS */
                value = ls->off;
            } else if (ls->sec >= 0) {
                shndx = (uint16_t)elf_sec_shndx(img, ls->sec);
                value = link_sym_vma(img, ls);
            }
        }
        link_wr16(e + 6, shndx);
        link_wr64(e + 8, value);
        link_wr64(e + 16, 0);
    }

    /* SysV .hash table for exported dynamic symbols (BUG-096). */
    int hash_idx = sec_by_name(img, ".hash");
    LinkOutSection *hs = hash_idx >= 0 ? &img->secs[hash_idx] : NULL;
    if (hs) {
        uint32_t nchain = (uint32_t)(sym->size / sym_sz);
        uint32_t nbucket = nchain ? nchain : 1;
        if (hs->size < (size_t)(2 + nbucket + nchain) * 4) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".hash is too small");
            return false;
        }
        memset(hs->data, 0, hs->size);
        link_wr32(hs->data + 0, nbucket);
        link_wr32(hs->data + 4, nchain);
        uint8_t *buckets = hs->data + 8;
        uint8_t *chains = buckets + (size_t)nbucket * 4;
        for (size_t k = 0; k < img->n_dyn_exports && !is32; k++) {
            const LinkDynExport *de = &img->dyn_exports[k];
            uint32_t idx = (uint32_t)de->symidx;
            if (idx == 0 || idx >= nchain) {
                continue;
            }
            uint32_t b = elf_sysv_hash(de->name) % nbucket;
            uint32_t prev = link_rd32(buckets + (size_t)b * 4);
            link_wr32(chains + (size_t)idx * 4, prev);
            link_wr32(buckets + (size_t)b * 4, idx);
        }
    }

    LinkOutSection *gt = got >= 0 ? &img->secs[got] : NULL;
    LinkOutSection *rl = NULL;
    if (nfunc > 0) {
        rl = &img->secs[rela];
        LinkOutSection *pt = &img->secs[plt];
        size_t fi = 0;
        for (size_t i = 0; i < n; i++) {
            if (img->imports[i].data) {
                continue;
            }
            uint64_t slot = img->image_base + gt->rva + (fi + 3) * slot_sz;
            uint8_t *e = rl->data + fi * rel_sz;
            if (is32) {
                link_wr32(e + 0, (uint32_t)slot);
                link_wr32(e + 4, ((uint32_t)(i + 1) << 8) | 7); /* JMP_SLOT */
            } else {
                link_wr64(e + 0, slot);
                link_wr64(e + 8, ((uint64_t)(i + 1) << 32) | 7); /* JUMP_SLOT */
                link_wr64(e + 16, 0);
            }

            uint32_t thunk = img->imports[i].thunk_off;
            if ((size_t)thunk + 6 > pt->size) {
                free(need_off);
                diag_error_c("LK008", "tatum-link", 0, ".plt thunk is out of range");
                return false;
            }
            if (is32) {
                if (slot > 0xFFFFFFFFull) {
                    free(need_off);
                    diag_error_c("LK008", "tatum-link", 0, "GOT slot overflows 32 bits");
                    return false;
                }
                link_wr32(pt->data + thunk + 2, (uint32_t)slot);
            } else {
                int64_t disp = (int64_t)slot - (int64_t)(img->image_base + pt->rva + thunk + 6);
                if (disp < INT32_MIN || disp > INT32_MAX) {
                    free(need_off);
                    diag_error_c("LK008", "tatum-link", 0, "PLT displacement overflows");
                    return false;
                }
                link_wr32(pt->data + thunk + 2, (uint32_t)(int32_t)disp);
            }
            fi++;
        }
    }

    /* ADR-0280 D4: .rela.dyn entries. R_X86_64_RELATIVE entries come first so
     * DT_RELACOUNT covers them, then R_X86_64_64, then GLOB_DAT for exported
     * GOT slots. */
    LinkOutSection *rd = NULL;
    if (img->n_dyn_relocs > 0) {
        int rdi = sec_by_name(img, ".rela.dyn");
        if (rdi < 0) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, "missing .rela.dyn section");
            return false;
        }
        rd = &img->secs[rdi];
        size_t pos = 0;
        for (size_t i = 0; i < img->n_secs; i++) {
            LinkOutSection *s = &img->secs[i];
            for (size_t r = 0; r < s->n_relocs; r++) {
                LinkReloc *rel = &s->relocs[r];
                if (elf_classify_dyn_reloc(img, rel) != ELF_DR_RELATIVE) {
                    continue;
                }
                int si = link_sym_find(img, rel->sym);
                if (si < 0) {
                    continue;
                }
                int64_t S = (int64_t)link_sym_vma(img, &img->syms[si]);
                uint64_t field = link_sec_vma(img, (int)i) + rel->offset;
                uint8_t *e = rd->data + pos * 24;
                link_wr64(e + 0, field);
                link_wr64(e + 8, (uint64_t)ELF_R_X86_64_RELATIVE);
                link_wr64(e + 16, (uint64_t)(S + rel->addend));
                pos++;
            }
        }
        for (size_t i = 0; i < img->n_secs; i++) {
            LinkOutSection *s = &img->secs[i];
            for (size_t r = 0; r < s->n_relocs; r++) {
                LinkReloc *rel = &s->relocs[r];
                if (elf_classify_dyn_reloc(img, rel) != ELF_DR_SYM64) {
                    continue;
                }
                uint32_t symidx = 0;
                int imp = elf_import_index(img, rel->sym);
                if (imp >= 0) {
                    symidx = (uint32_t)imp + 1;
                } else {
                    int di = elf_dyn_export_index(img, rel->sym);
                    if (di < 0) {
                        continue;
                    }
                    symidx = img->dyn_exports[di].symidx;
                }
                uint64_t field = link_sec_vma(img, (int)i) + rel->offset;
                uint8_t *e = rd->data + pos * 24;
                link_wr64(e + 0, field);
                link_wr64(e + 8, ((uint64_t)symidx << 32) | ELF_R_X86_64_64);
                link_wr64(e + 16, (uint64_t)rel->addend);
                pos++;
            }
        }
        if (img->n_got_entries > 0) {
            int gi = sec_by_name(img, ".got");
            if (gi >= 0) {
                if (img->elf_shared) {
                    for (size_t k = 0; k < img->n_got_entries; k++) {
                        int di = elf_dyn_export_index(img, img->got_entries[k].sym);
                        if (di < 0) {
                            continue;
                        }
                        uint64_t slot_va =
                            link_sec_vma(img, gi) + (uint64_t)img->got_entries[k].slot_off;
                        uint8_t *e = rd->data + pos * 24;
                        link_wr64(e + 0, slot_va);
                        link_wr64(e + 8, ((uint64_t)img->dyn_exports[di].symidx << 32) |
                                             ELF_R_X86_64_GLOB_DAT);
                        link_wr64(e + 16, 0);
                        pos++;
                    }
                }
                /* ADR-0283 D3: imported data .got slots get R_X86_64_GLOB_DAT. */
                for (size_t k = 0; k < img->n_got_entries; k++) {
                    int imp = elf_import_data_index(img, img->got_entries[k].sym);
                    if (imp < 0) {
                        continue;
                    }
                    uint64_t slot_va =
                        link_sec_vma(img, gi) + (uint64_t)img->got_entries[k].slot_off;
                    uint8_t *e = rd->data + pos * 24;
                    link_wr64(e + 0, slot_va);
                    link_wr64(e + 8, ((uint64_t)(imp + 1) << 32) | ELF_R_X86_64_GLOB_DAT);
                    link_wr64(e + 16, 0);
                    pos++;
                }
            }
        }
        if (pos != img->n_dyn_relocs) {
            free(need_off);
            diag_error_c("LK008", "tatum-link", 0, ".rela.dyn entry count mismatch");
            return false;
        }
    }

    LinkOutSection *dy = &img->secs[dyn];
    uint8_t *d = dy->data;
    size_t p = 0;
#define DYN_ENTRY(tag_, val_)                                                                      \
    do {                                                                                           \
        if (is32) {                                                                                \
            link_wr32(d + p, (uint32_t)(tag_));                                                    \
            link_wr32(d + p + 4, (uint32_t)(val_));                                                \
        } else {                                                                                   \
            link_wr64(d + p, (uint64_t)(tag_));                                                    \
            link_wr64(d + p + 8, (uint64_t)(val_));                                                \
        }                                                                                          \
        p += dyn_sz;                                                                               \
    } while (0)
    for (size_t i = 0; i < img->n_needed; i++) {
        DYN_ENTRY(1 /* DT_NEEDED */, need_off[i]);
    }
    if (img->soname) {
        DYN_ENTRY(14 /* DT_SONAME */, soname_off);
    }
    if (nfunc > 0) {
        DYN_ENTRY(3 /* DT_PLTGOT */, img->image_base + gt->rva);
    }
    DYN_ENTRY(5 /* DT_STRTAB */, img->image_base + ds->rva);
    DYN_ENTRY(6 /* DT_SYMTAB */, img->image_base + sym->rva);
    if (hs) {
        DYN_ENTRY(4 /* DT_HASH */, img->image_base + hs->rva);
    }
    DYN_ENTRY(10 /* DT_STRSZ */, ds->size);
    DYN_ENTRY(11 /* DT_SYMENT */, sym_sz);
    if (nfunc > 0) {
        DYN_ENTRY(2 /* DT_PLTRELSZ */, rl->size);
        DYN_ENTRY(20 /* DT_PLTREL */, is32 ? 17 /* DT_REL */ : 7 /* DT_RELA */);
        DYN_ENTRY(23 /* DT_JMPREL */, img->image_base + rl->rva);
    }
    if (rd) {
        DYN_ENTRY(7 /* DT_RELA */, img->image_base + rd->rva);
        DYN_ENTRY(8 /* DT_RELASZ */, rd->size);
        DYN_ENTRY(9 /* DT_RELAENT */, 24);
        DYN_ENTRY(0x6FFFFFF9 /* DT_RELACOUNT */, img->n_rela_relative);
    }
    if (img->elf_pie) {
        DYN_ENTRY(0x6FFFFFFB /* DT_FLAGS_1 */, 0x08000000 /* DF_1_PIE */);
    }
    DYN_ENTRY(24 /* DT_BIND_NOW */, 0);
    DYN_ENTRY(30 /* DT_FLAGS */, 8 /* DF_BIND_NOW */);
    DYN_ENTRY(0 /* DT_NULL */, 0);
#undef DYN_ENTRY
    if (p > dy->size) {
        free(need_off);
        diag_error_c("LK008", "tatum-link", 0, ".dynamic is too small");
        return false;
    }
    free(need_off);
    return true;
}

bool link_elf_relocs_apply(LinkImage *img) {
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            LinkReloc *rel = &s->relocs[r];
            size_t width = (rel->kind == LINK_R_ADDR64 || rel->kind == LINK_R_GOTOFF64) ? 8
                           : rel->kind == LINK_R_ABS16                                  ? 2
                           : rel->kind == LINK_R_ABS8                                   ? 1
                                                                                        : 4;
            if (!s->data || (uint64_t)rel->offset + width > s->size) {
                diag_error_c("LK008", "tatum-link", 0, "relocation outside section '%s'", s->name);
                return false;
            }
            int64_t base = (int64_t)img->image_base;
            bool imported_data =
                rel->kind == LINK_R_GOTPCREL && elf_import_data_index(img, rel->sym) >= 0;
            int64_t S;
            if (rel->target_sec >= 0) {
                S = (int64_t)link_sec_vma(img, rel->target_sec);
            } else if (imported_data) {
                S = 0; /* slot is filled by the dynamic loader (ADR-0283 D3) */
            } else {
                int si = link_sym_find(img, rel->sym);
                if (si < 0 || img->syms[si].sec == -1) {
                    diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'",
                                 rel->sym ? rel->sym : "?");
                    return false;
                }
                S = (int64_t)link_sym_vma(img, &img->syms[si]);
            }
            int64_t P = (int64_t)(link_sec_vma(img, (int)i) + rel->offset);
            uint8_t *field = s->data + rel->offset;
            switch (rel->kind) {
            case LINK_R_ADDR64:
                link_wr64(field, (uint64_t)(S + rel->addend));
                break;
            case LINK_R_ADDR32: {
                int64_t v = S + rel->addend;
                if (v < 0 || v > 0xFFFFFFFFll) {
                    diag_error_c("LK008", "tatum-link", 0,
                                 "32-bit absolute relocation overflows in '%s'", s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)v);
                break;
            }
            case LINK_R_ABS32S: {
                int64_t v = S + rel->addend;
                if (v < INT32_MIN || v > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "32S relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)v);
                break;
            }
            case LINK_R_ABS16: {
                int64_t v = S + rel->addend;
                if (v < INT16_MIN || v > UINT16_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "16-bit relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr16(field, (uint16_t)v);
                break;
            }
            case LINK_R_ABS8: {
                int64_t v = S + rel->addend;
                if (v < INT8_MIN || v > UINT8_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "8-bit relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                field[0] = (uint8_t)v;
                break;
            }
            case LINK_R_PC32:
            case LINK_R_PLT32: {
                int64_t v = S + rel->addend - P;
                if (v < INT32_MIN || v > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0,
                                 "PC-relative relocation overflows in '%s'", s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)v);
                break;
            }
            case LINK_R_GOTPCREL: {
                int got_sec = sec_by_name(img, ".got");
                int ge_idx = got_slot_find(img, rel->sym);
                if (got_sec < 0 || ge_idx < 0) {
                    diag_error_c("LK008", "tatum-link", 0, "missing .got slot for '%s'",
                                 rel->sym ? rel->sym : "?");
                    return false;
                }
                uint32_t slot_off = img->got_entries[ge_idx].slot_off;
                if (!imported_data) {
                    link_wr64(img->secs[got_sec].data + slot_off, (uint64_t)S);
                }
                int64_t got_slot_va = base + img->secs[got_sec].rva + (int64_t)slot_off;
                int64_t v = got_slot_va + rel->addend - P;
                if (v < INT32_MIN || v > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "GOTPCREL relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)v);
                break;
            }
            case LINK_R_GOTPC32: {
                int got_sec = sec_by_name(img, ".got");
                if (got_sec < 0) {
                    diag_error_c("LK008", "tatum-link", 0, "missing .got for GOTPC32");
                    return false;
                }
                int64_t got_va = base + img->secs[got_sec].rva;
                int64_t v = got_va + rel->addend - P;
                if (v < INT32_MIN || v > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "GOTPC32 relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)v);
                break;
            }
            case LINK_R_GOTOFF64: {
                int got_sec = sec_by_name(img, ".got");
                if (got_sec < 0) {
                    diag_error_c("LK008", "tatum-link", 0, "missing .got for GOTOFF64");
                    return false;
                }
                int64_t got_va = base + img->secs[got_sec].rva;
                link_wr64(field, (uint64_t)(S + rel->addend - got_va));
                break;
            }
            case LINK_R_TPOFF32: {
                /* ADR-0283 D6: local-exec TLS, variant II. */
                if (img->elf_shared) {
                    diag_error_c("LK035", "tatum-link", 0,
                                 "local-exec TLS relocation is not allowed in shared output");
                    return false;
                }
                int tsec = -1;
                if (rel->target_sec >= 0) {
                    tsec = rel->target_sec;
                } else {
                    int si = link_sym_find(img, rel->sym);
                    if (si >= 0) {
                        if (img->syms[si].sec == -1) {
                            if (elf_import_index(img, rel->sym) >= 0) {
                                diag_error_c("LK017", "tatum-link", 0,
                                             "TLS symbol '%s' cannot be imported", rel->sym);
                                return false;
                            }
                        } else {
                            tsec = img->syms[si].sec;
                        }
                    }
                }
                if (tsec < 0 || (img->secs[tsec].flags & ELF_SHF_TLS) == 0) {
                    diag_error_c("LK008", "tatum-link", 0,
                                 "TPOFF32 target '%s' is not in a TLS section",
                                 rel->sym ? rel->sym : "?");
                    return false;
                }
                uint32_t tstart = 0, filesz = 0, memsz = 0, talign = 1;
                if (!elf_tls_block(img, &tstart, &filesz, &memsz, &talign)) {
                    diag_error_c("LK008", "tatum-link", 0, "TPOFF32 requires a TLS block");
                    return false;
                }
                int64_t tls_end = (int64_t)link_align_up(memsz, talign ? talign : 1);
                int64_t tpoff = (S + rel->addend) - (base + (int64_t)tstart) - tls_end;
                if (tpoff < INT32_MIN || tpoff > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "TPOFF32 relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)tpoff);
                break;
            }
            default:
                diag_error_c("LK016", "tatum-link", 0, "unsupported relocation in '%s'", s->name);
                return false;
            }
        }
    }
    return true;
}

static void put_zero(SBuf *b, size_t n) {
    static const char zeros[16] = {0};
    while (n > 0) {
        size_t k = n > sizeof zeros ? sizeof zeros : n;
        sbuf_putn(b, zeros, k);
        n -= k;
    }
}

static void put_ph(SBuf *b, uint32_t type, uint32_t flags, uint64_t off, uint64_t vaddr,
                   uint64_t paddr, uint64_t filesz, uint64_t memsz, uint64_t align) {
    uint8_t ph[56];
    memset(ph, 0, sizeof ph);
    link_wr32(ph + 0, type);
    link_wr32(ph + 4, flags);
    link_wr64(ph + 8, off);
    link_wr64(ph + 16, vaddr);
    link_wr64(ph + 24, paddr);
    link_wr64(ph + 32, filesz);
    link_wr64(ph + 40, memsz);
    link_wr64(ph + 48, align);
    sbuf_putn(b, (const char *)ph, sizeof ph);
}

static void put_ph32(SBuf *b, uint32_t type, uint32_t flags, uint32_t off, uint32_t vaddr,
                     uint32_t paddr, uint32_t filesz, uint32_t memsz, uint32_t align) {
    uint8_t ph[32];
    memset(ph, 0, sizeof ph);
    link_wr32(ph + 0, type);
    link_wr32(ph + 4, off);
    link_wr32(ph + 8, vaddr);
    link_wr32(ph + 12, paddr);
    link_wr32(ph + 16, filesz);
    link_wr32(ph + 20, memsz);
    link_wr32(ph + 24, flags);
    link_wr32(ph + 28, align);
    sbuf_putn(b, (const char *)ph, sizeof ph);
}

static void put_ph_any(SBuf *b, bool is32, uint32_t type, uint32_t flags, uint64_t off,
                       uint64_t vaddr, uint64_t paddr, uint64_t filesz, uint64_t memsz,
                       uint64_t align) {
    if (is32) {
        put_ph32(b, type, flags, (uint32_t)off, (uint32_t)vaddr, (uint32_t)paddr, (uint32_t)filesz,
                 (uint32_t)memsz, (uint32_t)align);
    } else {
        put_ph(b, type, flags, off, vaddr, paddr, filesz, memsz, align);
    }
}

static void put_dbg_sym(SBuf *b, const LinkImage *img, const LinkDbgSym *s, uint32_t name,
                        const uint32_t *shidx, bool is32) {
    uint8_t e[24];
    memset(e, 0, sizeof e);
    uint64_t value;
    uint16_t shndx;
    if (s->sec >= 0) {
        value = img->image_base + img->secs[s->sec].rva + s->off;
        shndx = shidx[s->sec] ? (uint16_t)shidx[s->sec] : 0xFFF1 /* SHN_ABS */;
    } else if (s->sec == -2) {
        value = s->off;
        shndx = 0xFFF1; /* SHN_ABS */
    } else {
        value = 0;
        shndx = 0; /* SHN_UNDEF */
    }
    if (is32) {
        /* Elf32_Sym：st_name/value/size 在前、info/other/shndx 在后（16 字节）。 */
        link_wr32(e + 0, name);
        link_wr32(e + 4, (uint32_t)value);
        link_wr32(e + 8, (uint32_t)s->size);
        e[12] = (uint8_t)((s->bind << 4) | (s->type & 0xF));
        link_wr16(e + 14, shndx);
        sbuf_putn(b, (const char *)e, 16);
        return;
    }
    link_wr32(e + 0, name);
    e[4] = (uint8_t)((s->bind << 4) | (s->type & 0xF));
    link_wr16(e + 6, shndx);
    link_wr64(e + 8, value);
    link_wr64(e + 16, s->size);
    sbuf_putn(b, (const char *)e, sizeof e);
}

static bool link_elf_build_debug(const LinkImage *img, SBuf *out) {
    int ord[ORDER_N];
    size_t n = collect(img, ord);
    bool rw = has_rw(img, ord, n);
    uint32_t rx_end = 0, rw_start = 0, rw_file_end = 0, rw_mem_end = 0;
    {
        LinkImage *mutable_img = (LinkImage *)img;
        if (!set_section_offsets(mutable_img, ord, n, rw, &rx_end, &rw_start, &rw_file_end,
                                 &rw_mem_end)) {
            return false;
        }
    }
    uint32_t phnum = phnum_for(img, rw);
    bool is32 = img->bits == 32;
    size_t symsz = is32 ? 16 : 24;
    size_t shsz = is32 ? 40 : 64;

    /* 调试节（.debug_* 非可分配节）。 */
    int *dord = (int *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *dord);
    size_t nd = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (img->secs[i].debug) {
            dord[nd++] = (int)i;
        }
    }

    /* 输出节 → 节头下标。 */
    uint32_t *shidx = (uint32_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *shidx);
    memset(shidx, 0, (img->n_secs ? img->n_secs : 1) * sizeof *shidx);
    for (size_t i = 0; i < n; i++) {
        shidx[ord[i]] = (uint32_t)(i + 1);
    }
    for (size_t i = 0; i < nd; i++) {
        shidx[dord[i]] = (uint32_t)(n + i + 1);
    }
    uint32_t strtab_idx = (uint32_t)(n + nd + 2);
    uint32_t shstr_idx = (uint32_t)(n + nd + 3);

    /* 节名表。 */
    SBuf shstr;
    sbuf_init(&shstr);
    sbuf_putc(&shstr, '\0');
    uint32_t *name_off = (uint32_t *)tatum_xmalloc((n + nd ? n + nd : 1) * sizeof *name_off);
    for (size_t i = 0; i < n; i++) {
        name_off[i] = (uint32_t)shstr.len;
        sbuf_puts(&shstr, img->secs[ord[i]].name);
        sbuf_putc(&shstr, '\0');
    }
    for (size_t i = 0; i < nd; i++) {
        name_off[n + i] = (uint32_t)shstr.len;
        sbuf_puts(&shstr, img->secs[dord[i]].name);
        sbuf_putc(&shstr, '\0');
    }
    uint32_t symtab_name = (uint32_t)shstr.len;
    sbuf_puts(&shstr, ".symtab");
    sbuf_putc(&shstr, '\0');
    uint32_t strtab_name = (uint32_t)shstr.len;
    sbuf_puts(&shstr, ".strtab");
    sbuf_putc(&shstr, '\0');
    uint32_t shstr_name = (uint32_t)shstr.len;
    sbuf_puts(&shstr, ".shstrtab");
    sbuf_putc(&shstr, '\0');

    /* .strtab（去重）与 .symtab。 */
    SBuf strtab, symtab;
    sbuf_init(&strtab);
    sbuf_init(&symtab);
    sbuf_putc(&strtab, '\0');
    uint32_t *sym_name_off =
        (uint32_t *)tatum_xmalloc((img->n_dbg_syms ? img->n_dbg_syms : 1) * sizeof *sym_name_off);
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        const char *nm = img->dbg_syms[i].name;
        uint32_t noff = 0;
        bool found = false;
        for (size_t j = 0; j < i; j++) {
            if (strcmp(img->dbg_syms[j].name, nm) == 0) {
                noff = sym_name_off[j];
                found = true;
                break;
            }
        }
        if (!found) {
            noff = (uint32_t)strtab.len;
            sbuf_puts(&strtab, nm);
            sbuf_putc(&strtab, '\0');
        }
        sym_name_off[i] = noff;
    }
    uint8_t sym0[24];
    memset(sym0, 0, sizeof sym0);
    sbuf_putn(&symtab, (const char *)sym0, symsz);
    size_t n_local = 0;
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        const LinkDbgSym *s = &img->dbg_syms[i];
        if (s->bind != 0) {
            continue;
        }
        put_dbg_sym(&symtab, img, s, sym_name_off[i], shidx, is32);
        n_local++;
    }
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        const LinkDbgSym *s = &img->dbg_syms[i];
        if (s->bind == 0) {
            continue;
        }
        put_dbg_sym(&symtab, img, s, sym_name_off[i], shidx, is32);
    }
    uint32_t symtab_info = (uint32_t)(n_local + 1);

    /* 文件偏移：alloc 段之后依次放调试节、.symtab、.strtab、.shstrtab、节头。 */
    uint64_t data_end = rw ? rw_file_end : rx_end;
    uint64_t cur = data_end;
    for (size_t i = 0; i < nd; i++) {
        LinkOutSection *s = &img->secs[dord[i]];
        s->rva = 0;
        s->file_off = (uint32_t)cur;
        s->raw_size = (uint32_t)s->size;
        cur += s->size;
    }
    uint64_t symtab_off = cur;
    uint64_t strtab_off = symtab_off + symtab.len;
    uint64_t shstr_off = strtab_off + strtab.len;
    uint64_t shoff = link_align_up((uint32_t)(shstr_off + shstr.len), 8);

    uint16_t nsh = (uint16_t)(n + nd + 4); /* NULL + alloc + debug + symtab + strtab + shstrtab */
    uint8_t eh[64];
    size_t eh_len;
    memset(eh, 0, sizeof eh);
    eh[0] = 0x7F;
    eh[1] = 'E';
    eh[2] = 'L';
    eh[3] = 'F';
    if (is32) {
        eh[4] = 1; /* ELFCLASS32 */
        eh[5] = 1; /* ELFDATA2LSB */
        eh[6] = 1; /* EV_CURRENT */
        link_wr16(eh + 16, 2);
        link_wr16(eh + 18, 3); /* EM_386 */
        link_wr32(eh + 20, 1);
        link_wr32(eh + 24, (uint32_t)(img->image_base + img->entry_rva));
        link_wr32(eh + 28, 52);
        link_wr32(eh + 32, (uint32_t)shoff);
        link_wr32(eh + 36, 0);
        link_wr16(eh + 40, 52);
        link_wr16(eh + 42, 32);
        link_wr16(eh + 44, (uint16_t)phnum);
        link_wr16(eh + 46, 40);
        link_wr16(eh + 48, nsh);
        link_wr16(eh + 50, (uint16_t)shstr_idx);
        eh_len = 52;
    } else {
        eh[4] = 2;              /* ELFCLASS64 */
        eh[5] = 1;              /* ELFDATA2LSB */
        eh[6] = 1;              /* EV_CURRENT */
        link_wr16(eh + 16, 2);  /* ET_EXEC */
        link_wr16(eh + 18, 62); /* EM_X86_64 */
        link_wr32(eh + 20, 1);
        link_wr64(eh + 24, img->image_base + img->entry_rva);
        link_wr64(eh + 32, 64);
        link_wr64(eh + 40, shoff);
        link_wr32(eh + 48, 0);
        link_wr16(eh + 52, 64);
        link_wr16(eh + 54, 56);
        link_wr16(eh + 56, (uint16_t)phnum);
        link_wr16(eh + 58, 64);
        link_wr16(eh + 60, nsh);
        link_wr16(eh + 62, (uint16_t)shstr_idx);
        eh_len = 64;
    }
    sbuf_putn(out, (const char *)eh, eh_len);

    uint64_t load_paddr = img->has_lma ? img->lma_base : img->image_base;
    int interp = sec_by_name(img, ".interp");
    int dyn = sec_by_name(img, ".dynamic");
    if (elf_dynamic(img) && interp >= 0) {
        const LinkOutSection *s = &img->secs[interp];
        put_ph_any(out, is32, ELF_PT_INTERP, ELF_PF_R, s->file_off, img->image_base + s->rva,
                   img->image_base + s->rva, s->size, s->size, 1);
    }
    put_ph_any(out, is32, ELF_PT_LOAD, ELF_PF_R | ELF_PF_X, 0, img->image_base, load_paddr, rx_end,
               rx_end, 0x1000);
    if (rw) {
        put_ph_any(out, is32, ELF_PT_LOAD, ELF_PF_R | ELF_PF_W, rw_start,
                   img->image_base + rw_start, load_paddr + rw_start, rw_file_end - rw_start,
                   rw_mem_end - rw_start, 0x1000);
    }
    if (elf_dynamic(img) && dyn >= 0) {
        const LinkOutSection *s = &img->secs[dyn];
        put_ph_any(out, is32, ELF_PT_DYNAMIC, ELF_PF_R | ELF_PF_W, s->file_off,
                   img->image_base + s->rva, img->image_base + s->rva, s->size, s->size,
                   is32 ? 4 : 8);
    }
    if (elf_has_tls(img)) {
        put_tls_ph(img, out, is32, load_paddr);
    }
    put_ph_any(out, is32, ELF_PT_GNU_STACK, ELF_PF_R | ELF_PF_W, 0, 0, 0, 0, 0, 0x10);

    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *s = &img->secs[ord[i]];
        /* NOBITS 节不占文件字节：其 file_off 只是内存布局里的对齐位置，
         * 不能拿它向文件流填充（否则会越过 rw_file_end 把后续节挤偏，
         * BUG-093）。 */
        if (s->bss) {
            continue;
        }
        if (out->len > s->file_off) {
            goto fail;
        }
        if (out->len < s->file_off) {
            put_zero(out, s->file_off - out->len);
        }
        if (s->size > 0) {
            sbuf_putn(out, (const char *)s->data, s->size);
        }
    }
    for (size_t i = 0; i < nd; i++) {
        const LinkOutSection *s = &img->secs[dord[i]];
        if (out->len > s->file_off) {
            goto fail;
        }
        if (out->len < s->file_off) {
            put_zero(out, s->file_off - out->len);
        }
        if (s->size > 0) {
            sbuf_putn(out, (const char *)s->data, s->size);
        }
    }
    put_zero(out, symtab_off > out->len ? symtab_off - out->len : 0);
    sbuf_putn(out, symtab.data ? symtab.data : "", symtab.len);
    put_zero(out, strtab_off > out->len ? strtab_off - out->len : 0);
    sbuf_putn(out, strtab.data ? strtab.data : "", strtab.len);
    put_zero(out, shstr_off > out->len ? shstr_off - out->len : 0);
    sbuf_putn(out, shstr.data ? shstr.data : "", shstr.len);
    put_zero(out, shoff > out->len ? shoff - out->len : 0);

    uint8_t sh[64];
    memset(sh, 0, sizeof sh);
    sbuf_putn(out, (const char *)sh, shsz); /* NULL 节头 */
    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *s = &img->secs[ord[i]];
        memset(sh, 0, sizeof sh);
        link_wr32(sh + 0, name_off[i]);
        uint32_t type = s->bss ? ELF_SHT_NOBITS : ELF_SHT_PROGBITS;
        link_wr32(sh + 4, type);
        if (is32) {
            link_wr32(sh + 8, s->flags);
            link_wr32(sh + 12, (uint32_t)(img->image_base + s->rva));
            link_wr32(sh + 16, s->file_off);
            link_wr32(sh + 20, (uint32_t)s->size);
            link_wr32(sh + 32, s->align ? s->align : 1);
        } else {
            link_wr64(sh + 8, s->flags);
            link_wr64(sh + 16, img->image_base + s->rva);
            link_wr64(sh + 24, s->file_off);
            link_wr64(sh + 32, s->size);
            link_wr64(sh + 48, s->align ? s->align : 1);
        }
        sbuf_putn(out, (const char *)sh, shsz);
    }
    for (size_t i = 0; i < nd; i++) {
        const LinkOutSection *s = &img->secs[dord[i]];
        memset(sh, 0, sizeof sh);
        link_wr32(sh + 0, name_off[n + i]);
        link_wr32(sh + 4, ELF_SHT_PROGBITS);
        if (is32) {
            link_wr32(sh + 16, s->file_off);
            link_wr32(sh + 20, (uint32_t)s->size);
            link_wr32(sh + 32, 1);
        } else {
            link_wr64(sh + 24, s->file_off);
            link_wr64(sh + 32, s->size);
            link_wr64(sh + 48, 1);
        }
        sbuf_putn(out, (const char *)sh, shsz);
    }
    memset(sh, 0, sizeof sh);
    link_wr32(sh + 0, symtab_name);
    link_wr32(sh + 4, ELF_SHT_SYMTAB);
    if (is32) {
        link_wr32(sh + 16, (uint32_t)symtab_off);
        link_wr32(sh + 20, (uint32_t)symtab.len);
        link_wr32(sh + 24, strtab_idx);
        link_wr32(sh + 28, symtab_info);
        link_wr32(sh + 32, 4);
        link_wr32(sh + 36, (uint32_t)symsz);
    } else {
        link_wr64(sh + 24, symtab_off);
        link_wr64(sh + 32, symtab.len);
        link_wr32(sh + 40, strtab_idx);
        link_wr32(sh + 44, symtab_info);
        link_wr64(sh + 48, 8);
        link_wr64(sh + 56, symsz);
    }
    sbuf_putn(out, (const char *)sh, shsz);

    memset(sh, 0, sizeof sh);
    link_wr32(sh + 0, strtab_name);
    link_wr32(sh + 4, ELF_SHT_STRTAB);
    if (is32) {
        link_wr32(sh + 16, (uint32_t)strtab_off);
        link_wr32(sh + 20, (uint32_t)strtab.len);
        link_wr32(sh + 32, 1);
    } else {
        link_wr64(sh + 24, strtab_off);
        link_wr64(sh + 32, strtab.len);
        link_wr64(sh + 48, 1);
    }
    sbuf_putn(out, (const char *)sh, shsz);

    memset(sh, 0, sizeof sh);
    link_wr32(sh + 0, shstr_name);
    link_wr32(sh + 4, ELF_SHT_STRTAB);
    if (is32) {
        link_wr32(sh + 16, (uint32_t)shstr_off);
        link_wr32(sh + 20, (uint32_t)shstr.len);
        link_wr32(sh + 32, 1);
    } else {
        link_wr64(sh + 24, shstr_off);
        link_wr64(sh + 32, shstr.len);
        link_wr64(sh + 48, 1);
    }
    sbuf_putn(out, (const char *)sh, shsz);

    free(sym_name_off);
    free(name_off);
    free(shidx);
    free(dord);
    sbuf_free(&symtab);
    sbuf_free(&strtab);
    sbuf_free(&shstr);
    return true;

fail:
    free(sym_name_off);
    free(name_off);
    free(shidx);
    free(dord);
    sbuf_free(&symtab);
    sbuf_free(&strtab);
    sbuf_free(&shstr);
    return false;
}

bool link_elf_build(const LinkImage *img, SBuf *out) {
    if (img->script_mode) {
        return link_elf_build_script(img, out);
    }
    if (img->emit_debug) {
        return link_elf_build_debug(img, out);
    }
    int ord[ORDER_N];
    size_t n = collect(img, ord);
    bool rw = has_rw(img, ord, n);
    uint32_t rx_end = 0, rw_start = 0, rw_file_end = 0, rw_mem_end = 0;
    {
        /* 复用布局计算，但不改布局（重复计算不会改变已分配的偏移）。 */
        LinkImage *mutable_img = (LinkImage *)img;
        if (!set_section_offsets(mutable_img, ord, n, rw, &rx_end, &rw_start, &rw_file_end,
                                 &rw_mem_end)) {
            return false;
        }
    }
    uint32_t phnum = phnum_for(img, rw);
    int interp = sec_by_name(img, ".interp");
    int dyn = sec_by_name(img, ".dynamic");

    /* 节名表。 */
    SBuf shstr;
    sbuf_init(&shstr);
    sbuf_putc(&shstr, '\0');
    uint32_t *name_off = (uint32_t *)tatum_xmalloc((n ? n : 1) * sizeof *name_off);
    for (size_t i = 0; i < n; i++) {
        name_off[i] = (uint32_t)shstr.len;
        sbuf_puts(&shstr, img->secs[ord[i]].name);
        sbuf_putc(&shstr, '\0');
    }
    uint32_t shstr_name = (uint32_t)shstr.len;
    sbuf_puts(&shstr, ".shstrtab");
    sbuf_putc(&shstr, '\0');

    bool is32 = img->bits == 32;
    uint64_t data_end = rw ? rw_file_end : rx_end;
    uint64_t shstr_off = data_end;
    uint64_t shoff = link_align_up((uint32_t)(shstr_off + shstr.len), is32 ? 4 : 8);

    uint16_t nsh = (uint16_t)(n + 2);                           /* NULL + 节 + .shstrtab */
    uint16_t etype = (img->elf_shared || img->elf_pie) ? 3 : 2; /* ET_DYN / ET_EXEC */
    uint8_t eh[64];
    size_t eh_len;
    memset(eh, 0, sizeof eh);
    eh[0] = 0x7F;
    eh[1] = 'E';
    eh[2] = 'L';
    eh[3] = 'F';
    if (is32) {
        eh[4] = 1; /* ELFCLASS32 */
        eh[5] = 1; /* ELFDATA2LSB */
        eh[6] = 1; /* EV_CURRENT */
        link_wr16(eh + 16, etype);
        link_wr16(eh + 18, 3); /* EM_386 */
        link_wr32(eh + 20, 1);
        link_wr32(eh + 24, (uint32_t)(img->image_base + img->entry_rva));
        link_wr32(eh + 28, 52);
        link_wr32(eh + 32, (uint32_t)shoff);
        link_wr32(eh + 36, 0);
        link_wr16(eh + 40, 52);
        link_wr16(eh + 42, 32);
        link_wr16(eh + 44, (uint16_t)phnum);
        link_wr16(eh + 46, 40);
        link_wr16(eh + 48, nsh);
        link_wr16(eh + 50, (uint16_t)(n + 1));
        eh_len = 52;
    } else {
        eh[4] = 2; /* ELFCLASS64 */
        eh[5] = 1; /* ELFDATA2LSB */
        eh[6] = 1; /* EV_CURRENT */
        link_wr16(eh + 16, etype);
        link_wr16(eh + 18, 62); /* EM_X86_64 */
        link_wr32(eh + 20, 1);
        link_wr64(eh + 24, img->image_base + img->entry_rva);
        link_wr64(eh + 32, 64);
        link_wr64(eh + 40, shoff);
        link_wr32(eh + 48, 0);
        link_wr16(eh + 52, 64);
        link_wr16(eh + 54, 56);
        link_wr16(eh + 56, (uint16_t)phnum);
        link_wr16(eh + 58, 64);
        link_wr16(eh + 60, nsh);
        link_wr16(eh + 62, (uint16_t)(n + 1)); /* .shstrtab 的下标 */
        eh_len = 64;
    }
    sbuf_putn(out, (const char *)eh, eh_len);

    uint64_t load_paddr = img->has_lma ? img->lma_base : img->image_base;
    if (elf_dynamic(img) && interp >= 0) {
        const LinkOutSection *s = &img->secs[interp];
        put_ph_any(out, is32, ELF_PT_INTERP, ELF_PF_R, s->file_off, img->image_base + s->rva,
                   img->image_base + s->rva, s->size, s->size, 1);
    }
    put_ph_any(out, is32, ELF_PT_LOAD, ELF_PF_R | ELF_PF_X, 0, img->image_base, load_paddr, rx_end,
               rx_end, 0x1000);
    if (rw) {
        put_ph_any(out, is32, ELF_PT_LOAD, ELF_PF_R | ELF_PF_W, rw_start,
                   img->image_base + rw_start, load_paddr + rw_start, rw_file_end - rw_start,
                   rw_mem_end - rw_start, 0x1000);
    }
    if (elf_dynamic(img) && dyn >= 0) {
        const LinkOutSection *s = &img->secs[dyn];
        put_ph_any(out, is32, ELF_PT_DYNAMIC, ELF_PF_R | ELF_PF_W, s->file_off,
                   img->image_base + s->rva, img->image_base + s->rva, s->size, s->size,
                   is32 ? 4 : 8);
    }
    if (elf_has_tls(img)) {
        put_tls_ph(img, out, is32, load_paddr);
    }
    put_ph_any(out, is32, ELF_PT_GNU_STACK, ELF_PF_R | ELF_PF_W, 0, 0, 0, 0, 0, 0x10);

    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *s = &img->secs[ord[i]];
        /* NOBITS 节不占文件字节（与 debug 路径同规则，BUG-093）。 */
        if (s->bss) {
            continue;
        }
        if (out->len > s->file_off) {
            free(name_off);
            sbuf_free(&shstr);
            return false;
        }
        if (out->len < s->file_off) {
            put_zero(out, s->file_off - out->len);
        }
        if (s->size > 0) {
            sbuf_putn(out, (const char *)s->data, s->size);
        }
    }
    put_zero(out, shstr_off > out->len ? shstr_off - out->len : 0);
    sbuf_putn(out, shstr.data ? shstr.data : "", shstr.len);
    put_zero(out, shoff > out->len ? shoff - out->len : 0);

    uint32_t *shidx = (uint32_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *shidx);
    memset(shidx, 0, (img->n_secs ? img->n_secs : 1) * sizeof *shidx);
    for (size_t i = 0; i < n; i++) {
        shidx[ord[i]] = (uint32_t)(i + 1);
    }
    int dynsym = sec_by_name(img, ".dynsym");
    int dynstr = sec_by_name(img, ".dynstr");

    uint8_t sh[64];
    size_t shsz = is32 ? 40 : 64;
    memset(sh, 0, sizeof sh);
    sbuf_putn(out, (const char *)sh, shsz); /* NULL 节头 */
    for (size_t i = 0; i < n; i++) {
        const LinkOutSection *s = &img->secs[ord[i]];
        memset(sh, 0, sizeof sh);
        link_wr32(sh + 0, name_off[i]);
        uint32_t type = ELF_SHT_PROGBITS;
        uint32_t link = 0, info = 0;
        uint64_t entsize = 0;
        if (s->bss) {
            type = ELF_SHT_NOBITS;
        } else if (strcmp(s->name, ".dynsym") == 0) {
            type = ELF_SHT_DYNSYM;
            link = dynstr >= 0 ? shidx[dynstr] : 0;
            info = 1;
            entsize = is32 ? 16 : 24;
        } else if (strcmp(s->name, ".dynstr") == 0) {
            type = ELF_SHT_STRTAB;
        } else if (strcmp(s->name, ".hash") == 0) {
            type = ELF_SHT_HASH;
            link = dynsym >= 0 ? shidx[dynsym] : 0;
            entsize = 4;
        } else if (strcmp(s->name, ".rela.plt") == 0) {
            type = ELF_SHT_RELA;
            link = dynsym >= 0 ? shidx[dynsym] : 0;
            entsize = 24;
        } else if (strcmp(s->name, ".rela.dyn") == 0) {
            type = ELF_SHT_RELA;
            link = dynsym >= 0 ? shidx[dynsym] : 0;
            entsize = 24;
        } else if (strcmp(s->name, ".rel.plt") == 0) {
            type = 9; /* SHT_REL */
            link = dynsym >= 0 ? shidx[dynsym] : 0;
            entsize = 8;
        } else if (strcmp(s->name, ".dynamic") == 0) {
            type = ELF_SHT_DYNAMIC;
            link = dynstr >= 0 ? shidx[dynstr] : 0;
            entsize = is32 ? 8 : 16;
        }
        link_wr32(sh + 4, type);
        if (is32) {
            link_wr32(sh + 8, s->flags);
            link_wr32(sh + 12, (uint32_t)(img->image_base + s->rva));
            link_wr32(sh + 16, s->file_off);
            link_wr32(sh + 20, (uint32_t)s->size);
            link_wr32(sh + 24, link);
            link_wr32(sh + 28, info);
            link_wr32(sh + 32, s->align ? s->align : 1);
            link_wr32(sh + 36, (uint32_t)entsize);
        } else {
            link_wr64(sh + 8, s->flags);
            link_wr64(sh + 16, img->image_base + s->rva);
            link_wr64(sh + 24, s->file_off);
            link_wr64(sh + 32, s->size);
            link_wr32(sh + 40, link);
            link_wr32(sh + 44, info);
            link_wr64(sh + 48, s->align ? s->align : 1);
            link_wr64(sh + 56, entsize);
        }
        sbuf_putn(out, (const char *)sh, shsz);
    }
    memset(sh, 0, sizeof sh);
    link_wr32(sh + 0, shstr_name);
    link_wr32(sh + 4, ELF_SHT_STRTAB);
    if (is32) {
        link_wr32(sh + 16, (uint32_t)shstr_off);
        link_wr32(sh + 20, (uint32_t)shstr.len);
        link_wr32(sh + 32, 1);
    } else {
        link_wr64(sh + 24, shstr_off);
        link_wr64(sh + 32, shstr.len);
        link_wr64(sh + 48, 1);
    }
    sbuf_putn(out, (const char *)sh, shsz);

    free(shidx);
    free(name_off);
    sbuf_free(&shstr);
    return true;
}

bool link_elf_write_file(const LinkImage *img, const char *path) {
    SBuf out;
    sbuf_init(&out);
    if (!link_elf_build(img, &out)) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot build ELF image");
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
    /* fopen 新建文件不带执行位；可执行产物需要能直接运行。 */
    (void)chmod(path, 0755);
#endif
    return true;
}
