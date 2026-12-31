/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "nm_internal.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "link_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* nm_elf.c：ELF64/ELF32 重定位目标文件的符号表列印（ADR-0262 / TC-416）。
 *
 * 复用 src/link/link_elf.c 的读路径：置 emit_debug 打开 .symtab 登记，
 * link_elf_load_file 填充 LinkImage.dbg_syms（保留真实符号名与 st_size），
 * 本文件只做类型映射、过滤、排序与打印。 */

enum { ELFCLASS32 = 1, ELFCLASS64 = 2 };

/* ADR-0262 D4：绑定 × 节类 → GNU nm 兼容字母。 */
static char nm_type_for(const LinkImage *img, const LinkDbgSym *s) {
    if (s->sec == -1) {
        return 'U';
    }
    if (s->sec == -2) {
        return s->bind == 0 ? 'a' : 'A';
    }
    char base;
    const char *name = img->secs[s->sec].name;
    if (strcmp(name, ".text") == 0) {
        base = 'T';
    } else if (strcmp(name, ".data") == 0 || strcmp(name, ".tdata") == 0) {
        base = 'D'; /* ADR-0283 D8: .tdata → D/d */
    } else if (strcmp(name, ".bss") == 0 || strcmp(name, ".tbss") == 0) {
        base = 'B'; /* ADR-0283 D8: .tbss → B/b */
    } else if (strcmp(name, ".rodata") == 0) {
        base = 'R';
    } else {
        return '?';
    }
    if (s->bind == 2) {
        return base == 'T' ? 'W' : 'V'; /* 弱函数 / 弱对象 */
    }
    if (s->bind == 0) {
        return (char)(base + ('a' - 'A'));
    }
    return base;
}

static int nm_cmp_name(const void *a, const void *b) {
    const NmSym *x = (const NmSym *)a;
    const NmSym *y = (const NmSym *)b;
    return strcmp(x->name, y->name);
}

static int nm_cmp_addr(const void *a, const void *b) {
    const NmSym *x = (const NmSym *)a;
    const NmSym *y = (const NmSym *)b;
    if (x->defined != y->defined) {
        return x->defined ? -1 : 1; /* 已定义在前，未定义殿后 */
    }
    if (x->defined && x->addr != y->addr) {
        return x->addr < y->addr ? -1 : 1;
    }
    return strcmp(x->name, y->name);
}

static void nm_print_sym(const NmSym *s, const NmOpts *opts, unsigned width) {
    if (s->defined) {
        printf("%0*llx", (int)width, (unsigned long long)s->addr);
    } else {
        printf("%*s", (int)width, "");
    }
    if (opts->print_size && s->defined) {
        printf(" %0*llx", (int)width, (unsigned long long)s->size);
    }
    printf(" %c %s\n", s->type, s->name);
}

void nm_print_symbols(NmSym *syms, size_t count, unsigned width, const NmOpts *opts,
                      const char *header) {
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        if ((opts->extern_only && syms[i].bind == 0) || (opts->undefined_only && syms[i].defined)) {
            continue;
        }
        syms[n++] = syms[i];
    }
    if (n > 1) {
        qsort(syms, n, sizeof *syms, opts->numeric_sort ? nm_cmp_addr : nm_cmp_name);
    }
    if (header) {
        printf("%s:\n", header);
    }
    for (size_t i = 0; i < n; i++) {
        nm_print_sym(&syms[i], opts, width);
    }
}

static void nm_print_image(LinkImage *img, const NmOpts *opts, const char *header) {
    NmSym *syms = (NmSym *)tatum_xmalloc(sizeof *syms * img->n_dbg_syms);
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        const LinkDbgSym *d = &img->dbg_syms[i];
        syms[i] = (NmSym){d->name, d->off, d->size, d->bind, nm_type_for(img, d), d->sec != -1};
    }
    nm_print_symbols(syms, img->n_dbg_syms, img->bits == 64 ? 16 : 8, opts, header);
    free(syms);
}

bool nm_elf_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                     const char *header) {
    if (len < 5 || memcmp(data,
                          "\x7f"
                          "ELF",
                          4) != 0) {
        diag_error_c("NM003", name, 0, "Invalid x86 ELF, COFF, Mach-O or OMF relocatable object");
        return false;
    }
    if (data[4] != ELFCLASS64 && data[4] != ELFCLASS32) {
        diag_error_c("NM004", name, 0, "unsupported ELF class");
        return false;
    }
    LinkImage img;
    link_image_init(&img, 0);
    img.emit_debug = true;
    bool ok = link_elf_load_mem(name, data, len, &img);
    if (ok) {
        nm_print_image(&img, opts, header);
    }
    link_image_free(&img);
    return ok;
}

bool nm_elf_list(const char *path, const NmOpts *opts) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("NM002", path, 0, "cannot open input file");
        return false;
    }

    unsigned char hdr[5];
    size_t rd = fread(hdr, 1, sizeof hdr, f);
    fclose(f);

    if (rd < 5 || hdr[0] != 0x7F || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') {
        diag_error_c("NM003", path, 0, "Invalid x86 ELF, COFF, Mach-O or OMF relocatable object");
        return false;
    }
    if (hdr[4] != ELFCLASS64 && hdr[4] != ELFCLASS32) {
        diag_error_c("NM004", path, 0, "unsupported ELF class");
        return false;
    }

    LinkImage img;
    link_image_init(&img, 0);
    /* 打开 .symtab 登记：link_elf.c 仅在此模式下保留真实符号名与 st_size。 */
    img.emit_debug = true;

    if (!link_elf_load_file(path, &img)) {
        link_image_free(&img);
        return false;
    }

    nm_print_image(&img, opts, NULL);
    link_image_free(&img);
    return true;
}
