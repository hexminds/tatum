/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objcopy_main.c — command line, object rewrite pipeline and exit codes of
 * `tatum-objcopy` (ADR-0314 D2/D3/D5, TC-540..TC-543).
 *
 *   tatum-objcopy [options] <infile> [<outfile>]
 *
 * Supported:
 *   - ELF32 / ELF64 lossless same-format rewrite (byte-identical round-trip)
 *   - COFF (win32/win64) & PE32/PE32+ lossless same-format rewrite
 *   - Mach-O 32/64 & OMF 16/32 lossless same-format rewrite
 *   - flat binary, Motorola S-Record (srec), Intel HEX (ihex) output
 *   - section selection/removal/attribute/payload edits (-j, -R, --rename-section,
 *     --set-section-flags, --set-section-alignment, --add-section,
 *     --update-section, --dump-section, --prefix-sections)
 *   - stripping (-S, -g, --strip-unneeded)
 *   - symbol-class & renaming edits (-N, -K, -G, -L, -W, --globalize-symbol,
 *     --strip-unneeded-symbol, --redefine-sym, --redefine-syms, --prefix-symbols)
 *   - entry, address & padding edits (--set-start, --change-addresses,
 *     --change-section-address, --pad-to, --gap-fill)
 *   - PE image header options (--subsystem, --image-base, --file-alignment,
 *     --section-alignment, --major/minor-*-version, --dll-characteristics)
 *
 * Exit codes: 0 success, 1 runtime failure, 2 usage error.
 * Diagnostics go to stderr with the `OC` prefix.
 */

#include "objtools/objld.h"
#include "objtools/objst.h"
#include "objtools/tobj.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "opts.h"
#include "strutil.h"
#include "version.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SHT_NULL = 0,
    SHT_PROGBITS = 1,
    SHT_SYMTAB = 2,
    SHT_STRTAB = 3,
    SHT_RELA = 4,
    SHT_NOBITS = 8,
    SHT_REL = 9,
    SHT_DYNSYM = 11
};

enum { SHF_WRITE = 0x1u, SHF_ALLOC = 0x2u, SHF_EXECINSTR = 0x4u };

#define IMAGE_SCN_CNT_CODE 0x00000020u
#define IMAGE_SCN_CNT_INITIALIZED_DATA 0x00000040u
#define IMAGE_SCN_CNT_UNINITIALIZED_DATA 0x00000080u
#define IMAGE_SCN_ALIGN_MASK 0x00f00000u
#define IMAGE_SCN_MEM_DISCARDABLE 0x02000000u
#define IMAGE_SCN_MEM_EXECUTE 0x20000000u
#define IMAGE_SCN_MEM_READ 0x40000000u
#define IMAGE_SCN_MEM_WRITE 0x80000000u

typedef enum {
    FMT_AUTO = 0,
    FMT_BINARY,
    FMT_ELF32,
    FMT_ELF64,
    FMT_WIN32,
    FMT_WIN64,
    FMT_MACHO32,
    FMT_MACHO64,
    FMT_OMF,
    FMT_SREC,
    FMT_IHEX
} TargetFmt;

typedef struct {
    char **items;
    size_t n, cap;
} StrList;

static void strlist_add(StrList *l, const char *s) {
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        l->items = (char **)tatum_xrealloc(l->items, cap * sizeof *l->items);
        l->cap = cap;
    }
    l->items[l->n++] = str_dup(s);
}

static bool strlist_has(const StrList *l, const char *s) {
    if (!s) {
        return false;
    }
    for (size_t i = 0; i < l->n; i++) {
        if (strcmp(l->items[i], s) == 0) {
            return true;
        }
    }
    return false;
}

static void strlist_free(StrList *l) {
    for (size_t i = 0; i < l->n; i++) {
        free(l->items[i]);
    }
    free(l->items);
    memset(l, 0, sizeof *l);
}

typedef struct {
    StrList strip_syms;
    StrList keep_syms;
    StrList keep_global_syms;
    StrList localize_syms;
    StrList weaken_syms;
    StrList globalize_syms;
    StrList strip_unneeded_syms;
    StrList redefine_ops;
    const char *prefix_symbols;
    const char *prefix_sections;
} SymOps;

static bool symops_has_any(const SymOps *so) {
    return so->strip_syms.n > 0 || so->keep_syms.n > 0 || so->keep_global_syms.n > 0 ||
           so->localize_syms.n > 0 || so->weaken_syms.n > 0 || so->globalize_syms.n > 0 ||
           so->strip_unneeded_syms.n > 0 || so->redefine_ops.n > 0 ||
           (so->prefix_symbols && so->prefix_symbols[0]);
}

static void symops_free(SymOps *so) {
    strlist_free(&so->strip_syms);
    strlist_free(&so->keep_syms);
    strlist_free(&so->keep_global_syms);
    strlist_free(&so->localize_syms);
    strlist_free(&so->weaken_syms);
    strlist_free(&so->globalize_syms);
    strlist_free(&so->strip_unneeded_syms);
    strlist_free(&so->redefine_ops);
    so->prefix_symbols = NULL;
    so->prefix_sections = NULL;
}

static char *trim_ws(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 &&
           (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static bool load_sym_list_arg(StrList *l, const char *arg, const char *ctx) {
    if (!arg || !arg[0]) {
        return false;
    }
    if (arg[0] != '@') {
        strlist_add(l, arg);
        return true;
    }
    const char *path = arg + 1;
    FILE *f = fopen_utf8(path, "r");
    if (!f) {
        diag_error_c("OC004", path, 0, "cannot read symbol list file for %s", ctx);
        return false;
    }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char *t = trim_ws(line);
        if (!t[0] || t[0] == '#') {
            continue;
        }
        strlist_add(l, t);
    }
    fclose(f);
    return true;
}

static bool load_redefine_syms_file(StrList *l, const char *path) {
    FILE *f = fopen_utf8(path, "r");
    if (!f) {
        diag_error_c("OC004", path, 0, "cannot read --redefine-syms file");
        return false;
    }
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        char *t = trim_ws(line);
        if (!t[0] || t[0] == '#') {
            continue;
        }
        char *sep = t;
        while (*sep && *sep != ' ' && *sep != '\t' && *sep != '=') {
            sep++;
        }
        if (sep == t || !*sep) {
            fclose(f);
            diag_error_c("OC001", path, 0, "expected '<old> <new>' in --redefine-syms file");
            return false;
        }
        *sep++ = '\0';
        while (*sep == ' ' || *sep == '\t' || *sep == '=') {
            sep++;
        }
        if (!*sep) {
            fclose(f);
            diag_error_c("OC001", path, 0, "expected '<old> <new>' in --redefine-syms file");
            return false;
        }
        char *entry = (char *)tatum_xmalloc(strlen(t) + strlen(sep) + 2);
        sprintf(entry, "%s=%s", t, sep);
        strlist_add(l, entry);
        free(entry);
    }
    fclose(f);
    return true;
}

static const char *lookup_redefine(const StrList *redefs, const char *name) {
    if (!name || !name[0]) {
        return NULL;
    }
    size_t nlen = strlen(name);
    for (size_t i = 0; i < redefs->n; i++) {
        const char *kv = redefs->items[i];
        if (strncmp(kv, name, nlen) == 0 && kv[nlen] == '=') {
            return kv + nlen + 1;
        }
    }
    return NULL;
}

static void usage(void) {
    tatum_print_version(stdout, "tatum-objcopy");
    printf("Usage: tatum-objcopy [options] <infile> [<outfile>]\n"
           "  -I, --input-target=<fmt>       input format (auto-detected if omitted)\n"
           "  -O, --output-target=<fmt>      output format\n"
           "  -F, --target=<fmt>             set both input and output format\n"
           "  -B, --binary-architecture=<a>  machine for -I binary (i386, x86-64)\n"
           "  -j, --only-section=<name>      copy only the named section (repeatable)\n"
           "  -R, --remove-section=<name>    remove the named section (repeatable)\n"
           "      --rename-section <old>=<new>[,<flags>]\n"
           "                                 rename a section and optionally set flags\n"
           "      --set-section-flags <name>=<flags>\n"
           "                                 set section flags (alloc,load,readonly,code,\n"
           "                                 data,debug,contents,noload)\n"
           "      --set-section-alignment <name>=<align>\n"
           "                                 set section alignment (power of 2)\n"
           "      --add-section <name>=<file>\n"
           "                                 add a section from <file>\n"
           "      --update-section <name>=<file>\n"
           "                                 replace section payload from <file>\n"
           "      --dump-section <name>=<file>\n"
           "                                 write section payload to <file>\n"
           "  -S, --strip-all                remove all symbol and debug information\n"
           "  -g, --strip-debug              remove debugging sections\n"
           "      --strip-unneeded           remove symbols not needed for relocations\n"
           "  -N, --strip-symbol=<sym>       strip symbol (repeatable, or @file)\n"
           "  -K, --keep-symbol=<sym>        keep symbol (repeatable, or @file)\n"
           "  -G, --keep-global-symbol=<sym> keep only listed global symbols (or @file)\n"
           "  -L, --localize-symbol=<sym>    localize symbol (repeatable, or @file)\n"
           "  -W, --weaken-symbol=<sym>      weaken symbol (repeatable, or @file)\n"
           "      --globalize-symbol=<sym>   globalize symbol (repeatable, or @file)\n"
           "      --strip-unneeded-symbol=<sym>\n"
           "                                 strip unneeded symbol (repeatable, or @file)\n"
           "      --redefine-sym <old>=<new> rename a symbol\n"
           "      --redefine-syms=<file>     rename symbols listed in <file>\n"
           "      --prefix-symbols=<str>     add prefix to symbol names\n"
           "      --prefix-sections=<str>    add prefix to section names\n"
           "      --set-start=<addr>         set entry point address (RVA for PE)\n"
           "      --change-addresses=<incr>  add signed increment to entry & section VMAs\n"
           "      --change-section-address <sec><op><val>\n"
           "                                 adjust section VMA (op: =, +, -)\n"
           "      --pad-to=<addr>            pad flat/srec/ihex output up to <addr>\n"
           "      --gap-fill=<byte>          fill byte for gaps and --pad-to (default 0)\n"
           "      --subsystem=<name>[:maj[.min]]\n"
           "                                 set PE subsystem and optional version\n"
           "      --image-base=<addr>        set PE ImageBase\n"
           "      --file-alignment=<val>     set PE FileAlignment (power of 2)\n"
           "      --section-alignment=<val>  set PE SectionAlignment (power of 2)\n"
           "      --major-os-version=<n>     set PE MajorOperatingSystemVersion\n"
           "      --minor-os-version=<n>     set PE MinorOperatingSystemVersion\n"
           "      --major-image-version=<n>  set PE MajorImageVersion\n"
           "      --minor-image-version=<n>  set PE MinorImageVersion\n"
           "      --major-subsystem-version=<n>\n"
           "                                 set PE MajorSubsystemVersion\n"
           "      --minor-subsystem-version=<n>\n"
           "                                 set PE MinorSubsystemVersion\n"
           "      --dll-characteristics=<v>  set PE DllCharacteristics\n"
           "  -p, --preserve-dates           accepted no-op (timestamps untouched)\n"
           "  -i, --info                     list supported object formats\n"
           "      --help                     show this help\n"
           "      --version                  show version\n");
}

static void print_info(void) {
    printf("Supported targets:\n"
           "  binary   (read/write flat binary)\n"
           "  elf32    (read/write ELF32)\n"
           "  elf64    (read/write ELF64)\n"
           "  win32    (read/write PE/COFF i386)\n"
           "  win64    (read/write PE/COFF x86-64)\n"
           "  macho32  (read/write Mach-O 32)\n"
           "  macho64  (read/write Mach-O 64)\n"
           "  omf      (read/write OMF 16/32)\n"
           "  srec     (write Motorola S-Record)\n"
           "  ihex     (write Intel HEX)\n");
}

static TargetFmt parse_fmt(const char *s) {
    if (!s) {
        return FMT_AUTO;
    }
    if (strcmp(s, "binary") == 0) {
        return FMT_BINARY;
    }
    if (strcmp(s, "elf32") == 0 || strcmp(s, "elf32-i386") == 0) {
        return FMT_ELF32;
    }
    if (strcmp(s, "elf64") == 0 || strcmp(s, "elf64-x86-64") == 0) {
        return FMT_ELF64;
    }
    if (strcmp(s, "win32") == 0 || strcmp(s, "pe-i386") == 0) {
        return FMT_WIN32;
    }
    if (strcmp(s, "win64") == 0 || strcmp(s, "pe-x86-64") == 0) {
        return FMT_WIN64;
    }
    if (strcmp(s, "macho32") == 0 || strcmp(s, "mach-o-i386") == 0) {
        return FMT_MACHO32;
    }
    if (strcmp(s, "macho64") == 0 || strcmp(s, "mach-o-x86-64") == 0) {
        return FMT_MACHO64;
    }
    if (strcmp(s, "omf") == 0) {
        return FMT_OMF;
    }
    if (strcmp(s, "srec") == 0) {
        return FMT_SREC;
    }
    if (strcmp(s, "ihex") == 0) {
        return FMT_IHEX;
    }
    return FMT_AUTO;
}

static const char *fmt_name(TargetFmt f) {
    switch (f) {
    case FMT_BINARY:
        return "binary";
    case FMT_ELF32:
        return "elf32";
    case FMT_ELF64:
        return "elf64";
    case FMT_WIN32:
        return "win32";
    case FMT_WIN64:
        return "win64";
    case FMT_MACHO32:
        return "macho32";
    case FMT_MACHO64:
        return "macho64";
    case FMT_OMF:
        return "omf";
    case FMT_SREC:
        return "srec";
    case FMT_IHEX:
        return "ihex";
    default:
        return "unknown";
    }
}

static bool split_kv(const char *arg, char **k_out, char **v_out) {
    const char *eq = strchr(arg, '=');
    if (!eq || eq == arg || !eq[1]) {
        return false;
    }
    size_t klen = (size_t)(eq - arg);
    char *k = (char *)tatum_xmalloc(klen + 1);
    memcpy(k, arg, klen);
    k[klen] = '\0';
    *k_out = k;
    *v_out = str_dup(eq + 1);
    return true;
}

static bool parse_elf_sec_flags(const char *spec, uint32_t *raw_flags_out, uint32_t *type_out,
                                uint32_t *norm_flags_out) {
    uint32_t rf = 0;
    uint32_t nf = 0;
    uint32_t tp = SHT_PROGBITS;
    bool saw_readonly = false;
    bool saw_data = false;
    bool saw_noload = false;
    bool saw_contents = false;

    const char *p = spec;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len == 0) {
            return false;
        }
        if (len == 5 && strncmp(p, "alloc", 5) == 0) {
            rf |= SHF_ALLOC;
        } else if (len == 4 && strncmp(p, "load", 4) == 0) {
            saw_contents = true;
        } else if (len == 8 && strncmp(p, "readonly", 8) == 0) {
            saw_readonly = true;
        } else if (len == 4 && strncmp(p, "code", 4) == 0) {
            rf |= SHF_EXECINSTR | SHF_ALLOC;
            nf |= TOBJ_SEC_CODE;
        } else if (len == 4 && strncmp(p, "data", 4) == 0) {
            saw_data = true;
            nf |= TOBJ_SEC_DATA;
        } else if (len == 5 && strncmp(p, "debug", 5) == 0) {
            nf |= TOBJ_SEC_DEBUG;
        } else if (len == 8 && strncmp(p, "contents", 8) == 0) {
            saw_contents = true;
        } else if (len == 6 && strncmp(p, "noload", 6) == 0) {
            saw_noload = true;
        } else {
            return false;
        }
        p = comma ? comma + 1 : p + len;
    }

    if ((saw_data || !saw_readonly) && (rf & SHF_ALLOC) && !(rf & SHF_EXECINSTR)) {
        rf |= SHF_WRITE;
    }
    if (saw_readonly) {
        rf &= ~SHF_WRITE;
    }
    if (saw_noload && !saw_contents) {
        tp = SHT_NOBITS;
        nf |= TOBJ_SEC_BSS;
    } else if (saw_contents) {
        tp = SHT_PROGBITS;
    }

    *raw_flags_out = rf;
    *type_out = tp;
    *norm_flags_out = nf;
    return true;
}

static bool parse_coff_sec_flags(const char *spec, uint32_t existing, uint32_t *raw_flags_out,
                                 uint32_t *norm_flags_out) {
    uint32_t rf = existing & IMAGE_SCN_ALIGN_MASK;
    uint32_t nf = 0;
    bool saw_readonly = false;
    bool saw_data = false;
    bool saw_code = false;
    bool saw_noload = false;
    bool saw_contents = false;

    const char *p = spec;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len == 0) {
            return false;
        }
        if (len == 5 && strncmp(p, "alloc", 5) == 0) {
            /* implied for COFF sections */
        } else if (len == 4 && strncmp(p, "load", 4) == 0) {
            saw_contents = true;
        } else if (len == 8 && strncmp(p, "readonly", 8) == 0) {
            saw_readonly = true;
        } else if (len == 4 && strncmp(p, "code", 4) == 0) {
            saw_code = true;
            rf |= IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
            nf |= TOBJ_SEC_CODE;
        } else if (len == 4 && strncmp(p, "data", 4) == 0) {
            saw_data = true;
            nf |= TOBJ_SEC_DATA;
        } else if (len == 5 && strncmp(p, "debug", 5) == 0) {
            rf |= IMAGE_SCN_MEM_DISCARDABLE | IMAGE_SCN_MEM_READ;
            nf |= TOBJ_SEC_DEBUG | TOBJ_SEC_DISCARD;
        } else if (len == 8 && strncmp(p, "contents", 8) == 0) {
            saw_contents = true;
        } else if (len == 6 && strncmp(p, "noload", 6) == 0) {
            saw_noload = true;
        } else {
            return false;
        }
        p = comma ? comma + 1 : p + len;
    }

    if (saw_noload && !saw_contents) {
        rf |= IMAGE_SCN_CNT_UNINITIALIZED_DATA | IMAGE_SCN_MEM_READ;
        nf |= TOBJ_SEC_BSS;
    } else if (!saw_code && (saw_data || saw_contents || (nf & TOBJ_SEC_DEBUG) != 0)) {
        rf |= IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    } else if (!saw_code) {
        rf |= IMAGE_SCN_MEM_READ;
    }
    if (!saw_readonly && !saw_code && (saw_data || saw_noload)) {
        rf |= IMAGE_SCN_MEM_WRITE;
    }
    if (saw_readonly) {
        rf &= ~IMAGE_SCN_MEM_WRITE;
        if (!saw_code && !saw_noload) {
            nf |= TOBJ_SEC_RODATA;
        }
    }

    *raw_flags_out = rf;
    *norm_flags_out = nf;
    return true;
}

static uint32_t coff_align_flags(uint64_t align) {
    uint32_t shift = 0;
    uint64_t v = 1;
    while (v < align && v < 8192u) {
        v <<= 1;
        shift++;
    }
    return (shift + 1u) << 20;
}

static bool parse_pe_subsystem(const char *s, uint32_t *subsys_out, bool *has_ver_out,
                               uint32_t *maj_out, uint32_t *min_out) {
    *has_ver_out = false;
    const char *colon = strchr(s, ':');
    size_t nlen = colon ? (size_t)(colon - s) : strlen(s);
    if (nlen == 0) {
        return false;
    }
    char name[64];
    if (nlen >= sizeof name) {
        return false;
    }
    memcpy(name, s, nlen);
    name[nlen] = '\0';

    if (strcmp(name, "native") == 0) {
        *subsys_out = 1;
    } else if (strcmp(name, "windows") == 0) {
        *subsys_out = 2;
    } else if (strcmp(name, "console") == 0) {
        *subsys_out = 3;
    } else if (strcmp(name, "posix") == 0) {
        *subsys_out = 7;
    } else if (strcmp(name, "efi_application") == 0) {
        *subsys_out = 10;
    } else if (strcmp(name, "efi_boot_service_driver") == 0) {
        *subsys_out = 11;
    } else if (strcmp(name, "efi_runtime_driver") == 0) {
        *subsys_out = 12;
    } else if (strcmp(name, "efi_rom") == 0) {
        *subsys_out = 13;
    } else if (strcmp(name, "xbox") == 0) {
        *subsys_out = 14;
    } else {
        char *endp = NULL;
        unsigned long long v = strtoull(name, &endp, 0);
        if (!endp || *endp != '\0' || v > 0xffffu) {
            return false;
        }
        *subsys_out = (uint32_t)v;
    }

    if (colon && colon[1]) {
        const char *ver = colon + 1;
        char *endp = NULL;
        unsigned long long maj = strtoull(ver, &endp, 10);
        if (!endp || endp == ver || maj > 0xffffu) {
            return false;
        }
        unsigned long long minv = 0;
        if (*endp == '.') {
            const char *mp = endp + 1;
            minv = strtoull(mp, &endp, 10);
            if (!endp || endp == mp || *endp != '\0' || minv > 0xffffu) {
                return false;
            }
        } else if (*endp != '\0') {
            return false;
        }
        *has_ver_out = true;
        *maj_out = (uint32_t)maj;
        *min_out = (uint32_t)minv;
    }
    return true;
}

static bool parse_u64_arg(const char *s, uint64_t *out) {
    if (!s || !s[0]) {
        return false;
    }
    char *endp = NULL;
    unsigned long long v = strtoull(s, &endp, 0);
    if (!endp || *endp != '\0') {
        return false;
    }
    *out = (uint64_t)v;
    return true;
}

static bool parse_i64_arg(const char *s, int64_t *out) {
    if (!s || !s[0]) {
        return false;
    }
    bool neg = false;
    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }
    uint64_t mag = 0;
    if (!parse_u64_arg(s, &mag)) {
        return false;
    }
    *out = neg ? -(int64_t)mag : (int64_t)mag;
    return true;
}

static bool parse_sec_addr_op(const char *spec, char **sec_out, char *op_out, uint64_t *val_out) {
    if (!spec || !spec[0]) {
        return false;
    }
    const char *p = spec;
    while (*p && *p != '=' && *p != '+' && *p != '-') {
        p++;
    }
    if (p == spec || !*p || !p[1]) {
        return false;
    }
    size_t slen = (size_t)(p - spec);
    char *name = (char *)tatum_xmalloc(slen + 1);
    memcpy(name, spec, slen);
    name[slen] = '\0';
    uint64_t val = 0;
    if (!parse_u64_arg(p + 1, &val)) {
        free(name);
        return false;
    }
    *sec_out = name;
    *op_out = *p;
    *val_out = val;
    return true;
}

static bool write_all_bytes(const char *path, const uint8_t *data, size_t len) {
    FILE *f = fopen_utf8(path, "wb");
    if (!f) {
        return false;
    }
    bool ok = true;
    if (len > 0 && fwrite(data, 1, len, f) != len) {
        ok = false;
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

static bool read_raw_file(const char *path, uint8_t **out, size_t *out_len, bool allow_empty) {
    *out = NULL;
    *out_len = 0;
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return false;
    }
    SBuf b;
    sbuf_init(&b);
    unsigned char chunk[65536];
    for (;;) {
        size_t n = fread(chunk, 1, sizeof chunk, f);
        if (n > 0) {
            sbuf_putn(&b, (const char *)chunk, n);
        }
        if (n < sizeof chunk) {
            break;
        }
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad || (!allow_empty && b.len == 0)) {
        sbuf_free(&b);
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc(b.len ? b.len : 1);
    if (b.len) {
        memcpy(buf, b.data, b.len);
    }
    *out_len = b.len;
    *out = buf;
    sbuf_free(&b);
    return true;
}

static bool is_debug_section_name(const char *name) {
    if (!name) {
        return false;
    }
    return strncmp(name, ".debug", 6) == 0 || strncmp(name, ".zdebug", 7) == 0 ||
           strcmp(name, ".line") == 0;
}

/* Build a minimal ELF32/ELF64 relocatable object wrapping flat binary bytes. */
static bool wrap_bin_as_elf(const uint8_t *data, size_t len, const char *in_path, TargetFmt target,
                            const char *arch, Tobj *o) {
    bool is64 = (target == FMT_ELF64);
    if (arch && arch[0]) {
        if (strcmp(arch, "i386") == 0 || strcmp(arch, "i8086") == 0) {
            is64 = false;
            if (target == FMT_ELF64) {
                is64 = true; /* honor explicit -O elf64 */
            }
        } else if (strcmp(arch, "x86-64") == 0 || strcmp(arch, "x86_64") == 0) {
            if (target == FMT_ELF32) {
                is64 = false;
            } else {
                is64 = true;
            }
        } else {
            diag_error_c("OC001", in_path, 0, "unsupported --binary-architecture '%s'", arch);
            return false;
        }
    }

    tobj_init(o);
    o->fmt = TOBJ_FMT_ELF;
    o->bits = is64 ? 64 : 32;
    o->big_endian = false;
    o->elf_type = 1; /* ET_REL */
    o->raw_machine = is64 ? 62u : 3u;
    o->cpu = is64 ? TOBJ_CPU_X86_64 : TOBJ_CPU_I386;
    o->elf_shstrndx = 2;

    /* Section 0: SHT_NULL */
    TobjSection *s0 = objld_add_section(o);
    s0->name = str_dup("");
    s0->type = SHT_NULL;

    /* Section 1: .data */
    TobjSection *sd = objld_add_section(o);
    sd->name = str_dup(".data");
    sd->type = SHT_PROGBITS;
    sd->raw_flags = SHF_ALLOC | SHF_WRITE;
    sd->flags = TOBJ_SEC_DATA;
    sd->addralign = 1;
    sd->size = (uint64_t)len;
    if (len > 0) {
        sd->data = (uint8_t *)tatum_xmalloc(len);
        memcpy(sd->data, data, len);
        sd->data_len = len;
    }

    /* Section 2: .shstrtab */
    TobjSection *sh = objld_add_section(o);
    sh->name = str_dup(".shstrtab");
    sh->type = SHT_STRTAB;
    sh->flags = TOBJ_SEC_INFO;
    sh->addralign = 1;

    return true;
}

static bool elf_sec_has_reloc_target(const Tobj *o, size_t idx) {
    return o->secs[idx].type == SHT_REL || o->secs[idx].type == SHT_RELA;
}

static int64_t find_section_idx(const Tobj *o, const char *name) {
    size_t start = o->fmt == TOBJ_FMT_ELF ? 1u : 0u;
    for (size_t i = start; i < o->n_secs; i++) {
        if (o->secs[i].name && strcmp(o->secs[i].name, name) == 0) {
            return (int64_t)i;
        }
    }
    return -1;
}

static void free_section_contents(TobjSection *s) {
    free(s->name);
    free(s->data);
    free(s->relocs);
    memset(s, 0, sizeof *s);
}

static void encode_elf_sym_rec(uint8_t *rec, bool is64, bool be, uint32_t name_off, uint8_t info,
                               uint8_t other, uint16_t shndx, uint64_t value, uint64_t size) {
    memset(rec, 0, 24);
    if (is64) {
        if (be) {
            rec[0] = (uint8_t)(name_off >> 24);
            rec[1] = (uint8_t)(name_off >> 16);
            rec[2] = (uint8_t)(name_off >> 8);
            rec[3] = (uint8_t)name_off;
            rec[4] = info;
            rec[5] = other;
            rec[6] = (uint8_t)(shndx >> 8);
            rec[7] = (uint8_t)shndx;
            for (int b = 0; b < 8; b++) {
                rec[8 + b] = (uint8_t)(value >> (56 - b * 8));
                rec[16 + b] = (uint8_t)(size >> (56 - b * 8));
            }
        } else {
            rec[0] = (uint8_t)name_off;
            rec[1] = (uint8_t)(name_off >> 8);
            rec[2] = (uint8_t)(name_off >> 16);
            rec[3] = (uint8_t)(name_off >> 24);
            rec[4] = info;
            rec[5] = other;
            rec[6] = (uint8_t)shndx;
            rec[7] = (uint8_t)(shndx >> 8);
            for (int b = 0; b < 8; b++) {
                rec[8 + b] = (uint8_t)(value >> (b * 8));
                rec[16 + b] = (uint8_t)(size >> (b * 8));
            }
        }
    } else {
        uint32_t val = (uint32_t)value;
        uint32_t sz = (uint32_t)size;
        if (be) {
            rec[0] = (uint8_t)(name_off >> 24);
            rec[1] = (uint8_t)(name_off >> 16);
            rec[2] = (uint8_t)(name_off >> 8);
            rec[3] = (uint8_t)name_off;
            rec[4] = (uint8_t)(val >> 24);
            rec[5] = (uint8_t)(val >> 16);
            rec[6] = (uint8_t)(val >> 8);
            rec[7] = (uint8_t)val;
            rec[8] = (uint8_t)(sz >> 24);
            rec[9] = (uint8_t)(sz >> 16);
            rec[10] = (uint8_t)(sz >> 8);
            rec[11] = (uint8_t)sz;
            rec[12] = info;
            rec[13] = other;
            rec[14] = (uint8_t)(shndx >> 8);
            rec[15] = (uint8_t)shndx;
        } else {
            rec[0] = (uint8_t)name_off;
            rec[1] = (uint8_t)(name_off >> 8);
            rec[2] = (uint8_t)(name_off >> 16);
            rec[3] = (uint8_t)(name_off >> 24);
            rec[4] = (uint8_t)val;
            rec[5] = (uint8_t)(val >> 8);
            rec[6] = (uint8_t)(val >> 16);
            rec[7] = (uint8_t)(val >> 24);
            rec[8] = (uint8_t)sz;
            rec[9] = (uint8_t)(sz >> 8);
            rec[10] = (uint8_t)(sz >> 16);
            rec[11] = (uint8_t)(sz >> 24);
            rec[12] = info;
            rec[13] = other;
            rec[14] = (uint8_t)shndx;
            rec[15] = (uint8_t)(shndx >> 8);
        }
    }
}

/* Rebuild `.symtab` + `.strtab` + any kept `.rela.*`/`.rel.*` sections when
 * sections were removed, `--strip-unneeded` ran, or symbol edits were given. */
static bool elf_compact_sections(Tobj *o, const bool *keep, bool strip_unneeded,
                                 const SymOps *symops, const char *in_path) {
    size_t old_n = o->n_secs;
    uint32_t *sec_map = (uint32_t *)tatum_xmalloc((old_n ? old_n : 1) * sizeof *sec_map);
    memset(sec_map, 0, (old_n ? old_n : 1) * sizeof *sec_map);

    uint32_t new_n = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (keep[i]) {
            sec_map[i] = new_n++;
        }
    }

    /* Rebuild symbol table payload if any SHT_SYMTAB survives. */
    bool is64 = (o->bits == 64);
    bool be = o->big_endian;
    size_t sym_entsize = is64 ? 24u : 16u;

    for (size_t i = 1; i < old_n; i++) {
        if (!keep[i] || o->secs[i].type != SHT_SYMTAB) {
            continue;
        }
        const TobjSection *symsec = &o->secs[i];
        uint32_t str_idx = symsec->link;
        if (str_idx == 0 || str_idx >= old_n || !keep[str_idx]) {
            diag_error_c("OC012", in_path, 0, "symbol table '%s' lost its linked string table",
                         symsec->name ? symsec->name : ".symtab");
            free(sec_map);
            return false;
        }

        /* Collect static symbols (table == 0) in order. */
        size_t n_static = 0;
        for (size_t k = 0; k < o->n_syms; k++) {
            if (o->syms[k].table == 0) {
                n_static++;
            }
        }
        if (n_static == 0) {
            continue;
        }

        /* Mark symbols referenced by surviving relocation sections. */
        bool *reloc_ref = (bool *)tatum_xmalloc(n_static * sizeof *reloc_ref);
        memset(reloc_ref, 0, n_static * sizeof *reloc_ref);
        for (size_t s = 1; s < old_n; s++) {
            if (!keep[s] || !elf_sec_has_reloc_target(o, s)) {
                continue;
            }
            if (o->secs[s].link != i) {
                continue;
            }
            uint32_t tgt = o->secs[s].info;
            if (tgt >= old_n || !keep[tgt]) {
                continue;
            }
            const TobjSection *ts = &o->secs[tgt];
            for (size_t r = 0; r < ts->n_relocs; r++) {
                uint32_t symi = ts->relocs[r].sym;
                if (symi != TOBJ_SYM_NONE && symi < n_static) {
                    reloc_ref[symi] = true;
                }
            }
        }

        bool *keep_sym = (bool *)tatum_xmalloc(n_static * sizeof *keep_sym);
        uint8_t *new_bind = (uint8_t *)tatum_xmalloc(n_static * sizeof *new_bind);
        uint32_t *sym_map = (uint32_t *)tatum_xmalloc(n_static * sizeof *sym_map);
        const TobjSymbol **static_syms =
            (const TobjSymbol **)tatum_xmalloc(n_static * sizeof *static_syms);
        memset(keep_sym, 0, n_static * sizeof *keep_sym);
        memset(new_bind, 0, n_static * sizeof *new_bind);
        memset(sym_map, 0, n_static * sizeof *sym_map);

        /* First pass: decide kept symbols and updated binding. */
        size_t static_idx = 0;
        for (size_t k = 0; k < o->n_syms; k++) {
            const TobjSymbol *sym = &o->syms[k];
            if (sym->table != 0) {
                continue;
            }
            static_syms[static_idx] = sym;
            const char *orig_name = sym->name ? sym->name : "";
            uint8_t bind = sym->bind;
            bool ksym = true;

            if (static_idx == 0) {
                ksym = true; /* STN_UNDEF always kept */
            } else if (sym->shndx > 0 && sym->shndx < TOBJ_SHN_ABS && sym->shndx < old_n &&
                       !keep[sym->shndx]) {
                ksym = false;
            } else {
                bool is_kept = symops && strlist_has(&symops->keep_syms, orig_name);
                if (!is_kept) {
                    if (symops && strlist_has(&symops->strip_syms, orig_name)) {
                        ksym = false;
                    } else if (symops && strlist_has(&symops->strip_unneeded_syms, orig_name) &&
                               !reloc_ref[static_idx]) {
                        ksym = false;
                    } else if (strip_unneeded && sym->bind == TOBJ_BIND_LOCAL &&
                               sym->type != TOBJ_TYPE_FILE && !reloc_ref[static_idx]) {
                        ksym = false;
                    }
                }
                if (ksym && symops && orig_name[0]) {
                    if (symops->keep_global_syms.n > 0 && bind == TOBJ_BIND_GLOBAL &&
                        !strlist_has(&symops->keep_global_syms, orig_name)) {
                        bind = TOBJ_BIND_LOCAL;
                    }
                    if (strlist_has(&symops->localize_syms, orig_name)) {
                        bind = TOBJ_BIND_LOCAL;
                    }
                    if (strlist_has(&symops->weaken_syms, orig_name)) {
                        bind = TOBJ_BIND_WEAK;
                    }
                    if (strlist_has(&symops->globalize_syms, orig_name)) {
                        bind = TOBJ_BIND_GLOBAL;
                    }
                }
            }
            keep_sym[static_idx] = ksym;
            new_bind[static_idx] = bind;
            static_idx++;
        }

        /* Encode new .strtab and .symtab payloads in two passes to uphold
         * ELF's invariant that all STB_LOCAL symbols precede non-local ones. */
        SBuf strb, symb;
        sbuf_init(&strb);
        sbuf_init(&symb);
        char zero = 0;
        sbuf_putn(&strb, &zero, 1);

        uint32_t new_sym_count = 0;
        uint32_t new_local_end = 0;
        for (int pass = 0; pass < 2; pass++) {
            for (size_t idx = 0; idx < n_static; idx++) {
                if (!keep_sym[idx]) {
                    continue;
                }
                bool is_local = (idx == 0) || (new_bind[idx] == TOBJ_BIND_LOCAL);
                if ((pass == 0) != is_local) {
                    continue;
                }
                const TobjSymbol *sym = static_syms[idx];
                const char *orig_name = sym->name ? sym->name : "";
                const char *base_name = orig_name;
                if (symops && symops->redefine_ops.n > 0 && orig_name[0]) {
                    const char *rep = lookup_redefine(&symops->redefine_ops, orig_name);
                    if (rep) {
                        base_name = rep;
                    }
                }
                uint32_t name_off = 0;
                if (base_name[0]) {
                    name_off = (uint32_t)strb.len;
                    bool add_prefix = symops && symops->prefix_symbols &&
                                      symops->prefix_symbols[0] && sym->type != TOBJ_TYPE_FILE &&
                                      sym->type != TOBJ_TYPE_SECTION;
                    if (add_prefix) {
                        sbuf_putn(&strb, symops->prefix_symbols, strlen(symops->prefix_symbols));
                    }
                    sbuf_putn(&strb, base_name, strlen(base_name) + 1);
                }
                uint16_t shndx = (uint16_t)sym->shndx;
                if (sym->shndx > 0 && sym->shndx < TOBJ_SHN_ABS && sym->shndx < old_n) {
                    shndx = (uint16_t)sec_map[sym->shndx];
                }
                uint8_t info = (uint8_t)sym->raw_type;
                if (new_bind[idx] != sym->bind && new_bind[idx] <= TOBJ_BIND_WEAK) {
                    uint8_t elf_bind = new_bind[idx] == TOBJ_BIND_LOCAL
                                           ? 0u
                                           : (new_bind[idx] == TOBJ_BIND_GLOBAL ? 1u : 2u);
                    info = (uint8_t)((elf_bind << 4) | (info & 0x0fu));
                }
                uint8_t rec[24];
                encode_elf_sym_rec(rec, is64, be, name_off, info, sym->other, shndx, sym->value,
                                   sym->size);
                sbuf_putn(&symb, (const char *)rec, sym_entsize);
                sym_map[idx] = new_sym_count++;
                if (is_local) {
                    new_local_end = new_sym_count;
                }
            }
        }
        free(static_syms);
        free(new_bind);

        /* Replace .symtab and .strtab payloads. */
        free(o->secs[i].data);
        o->secs[i].data = (uint8_t *)tatum_xmalloc(symb.len ? symb.len : 1);
        if (symb.len) {
            memcpy(o->secs[i].data, symb.data, symb.len);
        }
        o->secs[i].data_len = symb.len;
        o->secs[i].size = (uint64_t)symb.len;
        o->secs[i].info = new_local_end;

        free(o->secs[str_idx].data);
        o->secs[str_idx].data = (uint8_t *)tatum_xmalloc(strb.len ? strb.len : 1);
        if (strb.len) {
            memcpy(o->secs[str_idx].data, strb.data, strb.len);
        }
        o->secs[str_idx].data_len = strb.len;
        o->secs[str_idx].size = (uint64_t)strb.len;

        /* Update symbol indices inside relocation sections linked to `i`. */
        for (size_t s = 1; s < old_n; s++) {
            if (!keep[s] || !elf_sec_has_reloc_target(o, s) || o->secs[s].link != i) {
                continue;
            }
            TobjSection *rs = &o->secs[s];
            bool is_rela = (rs->type == SHT_RELA);
            size_t rent = is_rela ? (is64 ? 24u : 12u) : (is64 ? 16u : 8u);
            if (!rs->data || rent == 0) {
                continue;
            }
            size_t cnt = rs->data_len / rent;
            for (size_t r = 0; r < cnt; r++) {
                uint8_t *p = rs->data + r * rent;
                if (is64) {
                    uint8_t *info_p = p + 8;
                    uint64_t r_info = 0;
                    if (be) {
                        for (int b = 0; b < 8; b++) {
                            r_info = (r_info << 8) | info_p[b];
                        }
                    } else {
                        for (int b = 7; b >= 0; b--) {
                            r_info = (r_info << 8) | info_p[b];
                        }
                    }
                    uint32_t old_sym = (uint32_t)(r_info >> 32);
                    uint32_t rtype = (uint32_t)(r_info & 0xffffffffu);
                    uint32_t new_sym = old_sym < n_static ? sym_map[old_sym] : old_sym;
                    uint64_t new_info = ((uint64_t)new_sym << 32) | rtype;
                    if (be) {
                        for (int b = 0; b < 8; b++) {
                            info_p[b] = (uint8_t)(new_info >> (56 - b * 8));
                        }
                    } else {
                        for (int b = 0; b < 8; b++) {
                            info_p[b] = (uint8_t)(new_info >> (b * 8));
                        }
                    }
                } else {
                    uint8_t *info_p = p + 4;
                    uint32_t r_info =
                        be ? (((uint32_t)info_p[0] << 24) | ((uint32_t)info_p[1] << 16) |
                              ((uint32_t)info_p[2] << 8) | info_p[3])
                           : ((uint32_t)info_p[0] | ((uint32_t)info_p[1] << 8) |
                              ((uint32_t)info_p[2] << 16) | ((uint32_t)info_p[3] << 24));
                    uint32_t old_sym = r_info >> 8;
                    uint32_t rtype = r_info & 0xffu;
                    uint32_t new_sym = old_sym < n_static ? sym_map[old_sym] : old_sym;
                    uint32_t new_info = (new_sym << 8) | rtype;
                    if (be) {
                        info_p[0] = (uint8_t)(new_info >> 24);
                        info_p[1] = (uint8_t)(new_info >> 16);
                        info_p[2] = (uint8_t)(new_info >> 8);
                        info_p[3] = (uint8_t)new_info;
                    } else {
                        info_p[0] = (uint8_t)new_info;
                        info_p[1] = (uint8_t)(new_info >> 8);
                        info_p[2] = (uint8_t)(new_info >> 16);
                        info_p[3] = (uint8_t)(new_info >> 24);
                    }
                }
            }
        }

        sbuf_free(&strb);
        sbuf_free(&symb);
        free(sym_map);
        free(keep_sym);
        free(reloc_ref);
    }

    /* Compact section array and remap sh_link / sh_info / elf_shstrndx. */
    TobjSection *new_secs = (TobjSection *)tatum_xmalloc((new_n ? new_n : 1) * sizeof *new_secs);
    uint32_t dst = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (!keep[i]) {
            free_section_contents(&o->secs[i]);
            continue;
        }
        TobjSection s = o->secs[i];
        if (s.link > 0 && s.link < old_n) {
            s.link = sec_map[s.link];
        }
        if ((s.type == SHT_REL || s.type == SHT_RELA) && s.info > 0 && s.info < old_n) {
            s.info = sec_map[s.info];
        }
        new_secs[dst++] = s;
    }
    free(o->secs);
    o->secs = new_secs;
    o->n_secs = new_n;
    if (o->elf_shstrndx > 0 && o->elf_shstrndx < old_n) {
        o->elf_shstrndx = sec_map[o->elf_shstrndx];
    }

    free(sec_map);
    return true;
}

static void macho_compact_sections(Tobj *o, const bool *keep, bool strip_all) {
    size_t old_n = o->n_secs;
    uint32_t *sec_map = (uint32_t *)tatum_xmalloc((old_n ? old_n : 1) * sizeof *sec_map);
    size_t new_n = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (keep[i]) {
            sec_map[i] = (uint32_t)new_n++;
        } else {
            sec_map[i] = 0xffffffffu;
        }
    }

    bool is64 = (o->bits == 64);
    size_t nl_size = is64 ? 16u : 12u;
    if (strip_all) {
        free(o->macho_symtab_raw);
        o->macho_symtab_raw = NULL;
        o->macho_symtab_n = 0;
        free(o->macho_strtab_raw);
        o->macho_strtab_raw = NULL;
        o->macho_strtab_len = 0;
        for (size_t i = 0; i < old_n; i++) {
            free(o->secs[i].relocs);
            o->secs[i].relocs = NULL;
            o->secs[i].n_relocs = 0;
        }
    } else if (o->macho_symtab_raw && o->macho_symtab_n > 0) {
        for (uint32_t i = 0; i < o->macho_symtab_n; i++) {
            uint8_t *nl = o->macho_symtab_raw + (size_t)i * nl_size;
            uint8_t ntype = nl[4];
            if ((ntype & 0x0eu) == 0x0eu && nl[5] >= 1) {
                uint32_t old_idx = (uint32_t)nl[5] - 1u;
                if (old_idx < old_n && sec_map[old_idx] != 0xffffffffu) {
                    nl[5] = (uint8_t)(sec_map[old_idx] + 1u);
                } else if (old_idx < old_n) {
                    /* Removed section: mark symbol N_UNDF. */
                    nl[4] = (uint8_t)(ntype & ~0x0eu);
                    nl[5] = 0;
                }
            }
        }
    }

    size_t dst = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (keep[i]) {
            if (dst != i) {
                o->secs[dst] = o->secs[i];
            }
            dst++;
        } else {
            free(o->secs[i].name);
            free(o->secs[i].data);
            free(o->secs[i].relocs);
        }
    }
    o->n_secs = new_n;
    o->macho_modified = true;
    free(sec_map);
}

static void coff_compact_sections(Tobj *o, const bool *keep, bool strip_all) {
    size_t old_n = o->n_secs;
    uint32_t *sec_map = (uint32_t *)tatum_xmalloc((old_n ? old_n : 1) * sizeof *sec_map);
    size_t new_n = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (keep[i]) {
            sec_map[i] = (uint32_t)new_n++;
        } else {
            sec_map[i] = 0xffffffffu;
        }
    }

    if (strip_all) {
        free(o->coff_symtab_raw);
        o->coff_symtab_raw = NULL;
        o->coff_symtab_n = 0;
        free(o->coff_strtab_raw);
        o->coff_strtab_raw = NULL;
        o->coff_strtab_len = 0;
        o->coff_symoff = 0;
        o->coff_nsyms = 0;
    } else if (o->coff_symtab_raw && o->coff_symtab_n > 0) {
        for (uint32_t i = 0; i < o->coff_symtab_n; i++) {
            uint8_t *sym = o->coff_symtab_raw + (size_t)i * 18u;
            int16_t secno = (int16_t)((uint16_t)sym[12] | ((uint16_t)sym[13] << 8));
            uint8_t naux = sym[17];
            if (secno > 0 && (size_t)(secno - 1) < old_n) {
                uint32_t mapped = sec_map[(size_t)(secno - 1)];
                if (mapped != 0xffffffffu) {
                    uint16_t new_secno = (uint16_t)(mapped + 1u);
                    sym[12] = (uint8_t)(new_secno & 0xffu);
                    sym[13] = (uint8_t)((new_secno >> 8) & 0xffu);
                } else {
                    sym[12] = 0;
                    sym[13] = 0;
                    sym[16] = 0; /* IMAGE_SYM_CLASS_NULL */
                }
            }
            i += naux;
        }
    }

    TobjSection *new_secs = (TobjSection *)tatum_xmalloc((new_n ? new_n : 1) * sizeof *new_secs);
    size_t dst = 0;
    for (size_t i = 0; i < old_n; i++) {
        if (!keep[i]) {
            free_section_contents(&o->secs[i]);
            continue;
        }
        TobjSection s = o->secs[i];
        if (strip_all && s.relocs) {
            free(s.relocs);
            s.relocs = NULL;
            s.n_relocs = 0;
        }
        new_secs[dst++] = s;
    }
    free(o->secs);
    o->secs = new_secs;
    o->n_secs = new_n;
    free(sec_map);
}

static bool is_power_of_two(uint64_t v) { return v > 0 && (v & (v - 1)) == 0; }

static void report_obj_error(const char *path, const TobjError *err) {
    const char *msg = err->message[0] ? err->message : "object error";
    if (strcmp(err->code, "004") == 0) {
        diag_error_c("OC004", path, 0, "%s", msg);
    } else if (strcmp(err->code, "006") == 0) {
        diag_error_c("OC006", path, 0, "%s", msg);
    } else if (strcmp(err->code, "008") == 0) {
        diag_error_c("OC008", path, 0, "%s", msg);
    } else if (strcmp(err->code, "009") == 0) {
        diag_error_c("OC009", path, 0, "%s", msg);
    } else if (strcmp(err->code, "010") == 0) {
        diag_error_c("OC010", path, 0, "%s", msg);
    } else if (strcmp(err->code, "012") == 0) {
        diag_error_c("OC012", path, 0, "%s", msg);
    } else {
        diag_error_c("OC007", path, 0, "%s", msg);
    }
}

int main(int argc, char **argv) {
    static const OptSpec specs[] = {
        {"input-target", 'I', true},
        {"output-target", 'O', true},
        {"target", 'F', true},
        {"binary-architecture", 'B', true},
        {"only-section", 'j', true},
        {"remove-section", 'R', true},
        {"rename-section", 0, true},
        {"set-section-flags", 0, true},
        {"set-section-alignment", 0, true},
        {"add-section", 0, true},
        {"update-section", 0, true},
        {"dump-section", 0, true},
        {"strip-all", 'S', false},
        {"strip-debug", 'g', false},
        {"strip-unneeded", 0, false},
        {"strip-symbol", 'N', true},
        {"keep-symbol", 'K', true},
        {"keep-global-symbol", 'G', true},
        {"localize-symbol", 'L', true},
        {"weaken-symbol", 'W', true},
        {"globalize-symbol", 0, true},
        {"strip-unneeded-symbol", 0, true},
        {"redefine-sym", 0, true},
        {"redefine-syms", 0, true},
        {"prefix-symbols", 0, true},
        {"prefix-sections", 0, true},
        {"set-start", 0, true},
        {"change-addresses", 0, true},
        {"change-section-address", 0, true},
        {"pad-to", 0, true},
        {"gap-fill", 0, true},
        {"subsystem", 0, true},
        {"image-base", 0, true},
        {"file-alignment", 0, true},
        {"section-alignment", 0, true},
        {"major-os-version", 0, true},
        {"minor-os-version", 0, true},
        {"major-image-version", 0, true},
        {"minor-image-version", 0, true},
        {"major-subsystem-version", 0, true},
        {"minor-subsystem-version", 0, true},
        {"dll-characteristics", 0, true},
        {"preserve-dates", 'p', false},
        {"info", 'i', false},
        {"help", 0, false},
        {"version", 0, false},
    };
    const int n_specs = (int)(sizeof specs / sizeof specs[0]);

    TargetFmt in_fmt = FMT_AUTO;
    TargetFmt out_fmt = FMT_AUTO;
    bool target_given = false;
    TargetFmt target_val = FMT_AUTO;
    const char *bin_arch = NULL;
    StrList only_secs = {0};
    StrList rem_secs = {0};
    StrList rename_ops = {0};
    StrList flag_ops = {0};
    StrList align_ops = {0};
    StrList add_ops = {0};
    StrList update_ops = {0};
    StrList dump_ops = {0};
    bool strip_all = false;
    bool strip_debug = false;
    bool strip_unneeded = false;
    SymOps symops;
    memset(&symops, 0, sizeof symops);
    bool has_set_start = false;
    uint64_t set_start_val = 0;
    bool has_change_addrs = false;
    int64_t change_addrs_val = 0;
    StrList sec_addr_ops = {0};
    bool has_pad_to = false;
    uint64_t pad_to_val = 0;
    uint8_t gap_fill_val = 0;
    const char *pe_subsystem_arg = NULL;
    bool has_image_base = false;
    uint64_t image_base_val = 0;
    bool has_file_align = false;
    uint64_t file_align_val = 0;
    bool has_sec_align = false;
    uint64_t sec_align_val = 0;
    bool has_maj_os = false, has_min_os = false;
    uint64_t maj_os_val = 0, min_os_val = 0;
    bool has_maj_img = false, has_min_img = false;
    uint64_t maj_img_val = 0, min_img_val = 0;
    bool has_maj_sub = false, has_min_sub = false;
    uint64_t maj_sub_val = 0, min_sub_val = 0;
    bool has_dll_chars = false;
    uint64_t dll_chars_val = 0;
    bool show_info = false;
    StrList pos = {0};
    int rc = 1;

    OptParser parser;
    opt_parser_init(&parser, argc, argv, specs, n_specs);
    OptResult res;
    OptEvent ev;
    while ((ev = opt_next(&parser, &res)) != OPT_END) {
        if (ev == OPT_ERROR) {
            diag_error_c("OC001", "tatum-objcopy", 0, "%s",
                         res.error ? res.error : "invalid option");
            strlist_free(&only_secs);
            strlist_free(&rem_secs);
            strlist_free(&rename_ops);
            strlist_free(&flag_ops);
            strlist_free(&align_ops);
            strlist_free(&add_ops);
            strlist_free(&update_ops);
            strlist_free(&dump_ops);
            strlist_free(&sec_addr_ops);
            symops_free(&symops);
            strlist_free(&pos);
            return 2;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&pos, res.operand);
            continue;
        }
        const char *nm = res.name;
        if (strcmp(nm, "help") == 0) {
            usage();
            return 0;
        }
        if (strcmp(nm, "version") == 0) {
            tatum_print_version(stdout, "tatum-objcopy");
            return 0;
        }
        if (strcmp(nm, "info") == 0) {
            show_info = true;
        } else if (strcmp(nm, "input-target") == 0) {
            in_fmt = parse_fmt(res.arg);
            if (in_fmt == FMT_AUTO) {
                diag_error_c("OC001", "tatum-objcopy", 0, "unknown input target '%s'", res.arg);
                return 2;
            }
        } else if (strcmp(nm, "output-target") == 0) {
            out_fmt = parse_fmt(res.arg);
            if (out_fmt == FMT_AUTO) {
                diag_error_c("OC001", "tatum-objcopy", 0, "unknown output target '%s'", res.arg);
                return 2;
            }
        } else if (strcmp(nm, "target") == 0) {
            TargetFmt f = parse_fmt(res.arg);
            if (f == FMT_AUTO) {
                diag_error_c("OC001", "tatum-objcopy", 0, "unknown target '%s'", res.arg);
                return 2;
            }
            target_given = true;
            target_val = f;
            in_fmt = f;
            out_fmt = f;
        } else if (strcmp(nm, "binary-architecture") == 0) {
            bin_arch = res.arg;
        } else if (strcmp(nm, "only-section") == 0) {
            strlist_add(&only_secs, res.arg);
        } else if (strcmp(nm, "remove-section") == 0) {
            strlist_add(&rem_secs, res.arg);
        } else if (strcmp(nm, "rename-section") == 0) {
            strlist_add(&rename_ops, res.arg);
        } else if (strcmp(nm, "set-section-flags") == 0) {
            strlist_add(&flag_ops, res.arg);
        } else if (strcmp(nm, "set-section-alignment") == 0) {
            strlist_add(&align_ops, res.arg);
        } else if (strcmp(nm, "add-section") == 0) {
            strlist_add(&add_ops, res.arg);
        } else if (strcmp(nm, "update-section") == 0) {
            strlist_add(&update_ops, res.arg);
        } else if (strcmp(nm, "dump-section") == 0) {
            strlist_add(&dump_ops, res.arg);
        } else if (strcmp(nm, "strip-all") == 0) {
            strip_all = true;
        } else if (strcmp(nm, "strip-debug") == 0) {
            strip_debug = true;
        } else if (strcmp(nm, "strip-unneeded") == 0) {
            strip_unneeded = true;
        } else if (strcmp(nm, "strip-symbol") == 0) {
            if (!load_sym_list_arg(&symops.strip_syms, res.arg, "-N/--strip-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "keep-symbol") == 0) {
            if (!load_sym_list_arg(&symops.keep_syms, res.arg, "-K/--keep-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "keep-global-symbol") == 0) {
            if (!load_sym_list_arg(&symops.keep_global_syms, res.arg, "-G/--keep-global-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "localize-symbol") == 0) {
            if (!load_sym_list_arg(&symops.localize_syms, res.arg, "-L/--localize-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "weaken-symbol") == 0) {
            if (!load_sym_list_arg(&symops.weaken_syms, res.arg, "-W/--weaken-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "globalize-symbol") == 0) {
            if (!load_sym_list_arg(&symops.globalize_syms, res.arg, "--globalize-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "strip-unneeded-symbol") == 0) {
            if (!load_sym_list_arg(&symops.strip_unneeded_syms, res.arg,
                                   "--strip-unneeded-symbol")) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "redefine-sym") == 0) {
            char *k = NULL, *v = NULL;
            if (!split_kv(res.arg, &k, &v)) {
                diag_error_c("OC001", "tatum-objcopy", 0,
                             "expected <old>=<new> for --redefine-sym");
                rc = 2;
                goto cleanup_lists;
            }
            free(k);
            free(v);
            strlist_add(&symops.redefine_ops, res.arg);
        } else if (strcmp(nm, "redefine-syms") == 0) {
            if (!load_redefine_syms_file(&symops.redefine_ops, res.arg)) {
                rc = 1;
                goto cleanup_lists;
            }
        } else if (strcmp(nm, "prefix-symbols") == 0) {
            symops.prefix_symbols = res.arg;
        } else if (strcmp(nm, "prefix-sections") == 0) {
            symops.prefix_sections = res.arg;
        } else if (strcmp(nm, "set-start") == 0) {
            if (!parse_u64_arg(res.arg, &set_start_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --set-start value '%s'",
                             res.arg);
                rc = 2;
                goto cleanup_lists;
            }
            has_set_start = true;
        } else if (strcmp(nm, "change-addresses") == 0) {
            if (!parse_i64_arg(res.arg, &change_addrs_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --change-addresses value '%s'",
                             res.arg);
                rc = 2;
                goto cleanup_lists;
            }
            has_change_addrs = true;
        } else if (strcmp(nm, "change-section-address") == 0) {
            strlist_add(&sec_addr_ops, res.arg);
        } else if (strcmp(nm, "pad-to") == 0) {
            if (!parse_u64_arg(res.arg, &pad_to_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --pad-to value '%s'", res.arg);
                rc = 2;
                goto cleanup_lists;
            }
            has_pad_to = true;
        } else if (strcmp(nm, "gap-fill") == 0) {
            uint64_t gf = 0;
            if (!parse_u64_arg(res.arg, &gf) || gf > 0xffu) {
                diag_error_c("OC001", "tatum-objcopy", 0,
                             "invalid --gap-fill value '%s' (must be 0..255)", res.arg);
                rc = 2;
                goto cleanup_lists;
            }
            gap_fill_val = (uint8_t)gf;
        } else if (strcmp(nm, "subsystem") == 0) {
            pe_subsystem_arg = res.arg;
        } else if (strcmp(nm, "image-base") == 0) {
            if (!parse_u64_arg(res.arg, &image_base_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --image-base value '%s'",
                             res.arg);
                return 2;
            }
            has_image_base = true;
        } else if (strcmp(nm, "file-alignment") == 0) {
            if (!parse_u64_arg(res.arg, &file_align_val) || !is_power_of_two(file_align_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0,
                             "invalid --file-alignment '%s' (must be a power of 2)", res.arg);
                return 2;
            }
            has_file_align = true;
        } else if (strcmp(nm, "section-alignment") == 0) {
            if (!parse_u64_arg(res.arg, &sec_align_val) || !is_power_of_two(sec_align_val)) {
                diag_error_c("OC001", "tatum-objcopy", 0,
                             "invalid --section-alignment '%s' (must be a power of 2)", res.arg);
                return 2;
            }
            has_sec_align = true;
        } else if (strcmp(nm, "major-os-version") == 0) {
            if (!parse_u64_arg(res.arg, &maj_os_val) || maj_os_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --major-os-version '%s'",
                             res.arg);
                return 2;
            }
            has_maj_os = true;
        } else if (strcmp(nm, "minor-os-version") == 0) {
            if (!parse_u64_arg(res.arg, &min_os_val) || min_os_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --minor-os-version '%s'",
                             res.arg);
                return 2;
            }
            has_min_os = true;
        } else if (strcmp(nm, "major-image-version") == 0) {
            if (!parse_u64_arg(res.arg, &maj_img_val) || maj_img_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --major-image-version '%s'",
                             res.arg);
                return 2;
            }
            has_maj_img = true;
        } else if (strcmp(nm, "minor-image-version") == 0) {
            if (!parse_u64_arg(res.arg, &min_img_val) || min_img_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --minor-image-version '%s'",
                             res.arg);
                return 2;
            }
            has_min_img = true;
        } else if (strcmp(nm, "major-subsystem-version") == 0) {
            if (!parse_u64_arg(res.arg, &maj_sub_val) || maj_sub_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --major-subsystem-version '%s'",
                             res.arg);
                return 2;
            }
            has_maj_sub = true;
        } else if (strcmp(nm, "minor-subsystem-version") == 0) {
            if (!parse_u64_arg(res.arg, &min_sub_val) || min_sub_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --minor-subsystem-version '%s'",
                             res.arg);
                return 2;
            }
            has_min_sub = true;
        } else if (strcmp(nm, "dll-characteristics") == 0) {
            if (!parse_u64_arg(res.arg, &dll_chars_val) || dll_chars_val > 0xffffu) {
                diag_error_c("OC001", "tatum-objcopy", 0, "invalid --dll-characteristics '%s'",
                             res.arg);
                return 2;
            }
            has_dll_chars = true;
        } else if (strcmp(nm, "preserve-dates") == 0) {
            /* documented no-op */
        }
    }

    if (target_given && (in_fmt != target_val || out_fmt != target_val)) {
        diag_error_c("OC003", "tatum-objcopy", 0,
                     "-F/--target conflicts with -I/--input-target or -O/--output-target");
        strlist_free(&only_secs);
        strlist_free(&rem_secs);
        strlist_free(&rename_ops);
        strlist_free(&flag_ops);
        strlist_free(&align_ops);
        strlist_free(&add_ops);
        strlist_free(&update_ops);
        strlist_free(&dump_ops);
        strlist_free(&pos);
        return 2;
    }

    if (show_info) {
        print_info();
        strlist_free(&only_secs);
        strlist_free(&rem_secs);
        strlist_free(&rename_ops);
        strlist_free(&flag_ops);
        strlist_free(&align_ops);
        strlist_free(&add_ops);
        strlist_free(&update_ops);
        strlist_free(&dump_ops);
        strlist_free(&pos);
        return 0;
    }

    if (pos.n == 0) {
        diag_error_c("OC002", "<cli>", 0, "missing input file");
        strlist_free(&only_secs);
        strlist_free(&rem_secs);
        strlist_free(&rename_ops);
        strlist_free(&flag_ops);
        strlist_free(&align_ops);
        strlist_free(&add_ops);
        strlist_free(&update_ops);
        strlist_free(&dump_ops);
        strlist_free(&pos);
        return 2;
    }
    if (pos.n > 2) {
        diag_error_c("OC001", "<cli>", 0, "too many positional arguments");
        strlist_free(&only_secs);
        strlist_free(&rem_secs);
        strlist_free(&rename_ops);
        strlist_free(&flag_ops);
        strlist_free(&align_ops);
        strlist_free(&add_ops);
        strlist_free(&update_ops);
        strlist_free(&dump_ops);
        strlist_free(&pos);
        return 2;
    }

    const char *in_path = pos.items[0];
    const char *out_path = pos.n == 2 ? pos.items[1] : in_path;

    uint8_t *raw = NULL;
    size_t raw_len = 0;
    TobjError err;
    memset(&err, 0, sizeof err);
    if (!objld_read_file(in_path, &raw, &raw_len, &err)) {
        report_obj_error(in_path, &err);
        goto cleanup_lists;
    }

    if (objld_is_archive(raw, raw_len)) {
        diag_error_c("OC011", in_path, 0, "archive rewriting is out of scope (use tatum-ar)");
        free(raw);
        goto cleanup_lists;
    }

    Tobj o;
    tobj_init(&o);
    if (in_fmt == FMT_BINARY) {
        if (out_fmt == FMT_AUTO) {
            out_fmt = FMT_BINARY;
        }
        if (out_fmt == FMT_ELF32 || out_fmt == FMT_ELF64) {
            if (!wrap_bin_as_elf(raw, raw_len, in_path, out_fmt, bin_arch, &o)) {
                free(raw);
                goto cleanup_lists;
            }
        } else if (out_fmt == FMT_BINARY || out_fmt == FMT_SREC || out_fmt == FMT_IHEX) {
            if (!objld_load_bin(raw, raw_len, in_path, &o, &err)) {
                report_obj_error(in_path, &err);
                tobj_free(&o);
                free(raw);
                goto cleanup_lists;
            }
        } else {
            diag_error_c("OC010", in_path, 0, "unsupported output target '%s' for binary input",
                         fmt_name(out_fmt));
            free(raw);
            goto cleanup_lists;
        }
    } else {
        if (!objld_load(raw, raw_len, in_path, &o, &err)) {
            report_obj_error(in_path, &err);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
    }

    /* Validate target format compatibility (M2: ELF/bin, M3: PE/COFF, M4: Mach-O/OMF). */
    if (out_fmt == FMT_AUTO) {
        if (o.fmt == TOBJ_FMT_ELF) {
            out_fmt = o.bits == 64 ? FMT_ELF64 : FMT_ELF32;
        } else if (o.fmt == TOBJ_FMT_COFF) {
            out_fmt = o.bits == 64 ? FMT_WIN64 : FMT_WIN32;
        } else if (o.fmt == TOBJ_FMT_MACHO) {
            out_fmt = o.bits == 64 ? FMT_MACHO64 : FMT_MACHO32;
        } else if (o.fmt == TOBJ_FMT_OMF) {
            out_fmt = FMT_OMF;
        } else if (o.fmt == TOBJ_FMT_BIN) {
            out_fmt = FMT_BINARY;
        } else {
            diag_error_c("OC010", in_path, 0, "output target '%s' is not yet implemented",
                         tobj_format_name(&o));
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
    }

    /* srec / ihex accept any loaded container (same loadable-section rules as binary). */

    if ((out_fmt == FMT_ELF32 || out_fmt == FMT_ELF64) && o.fmt != TOBJ_FMT_ELF) {
        diag_error_c("OC010", in_path, 0, "cross-format conversion from '%s' to '%s' is rejected",
                     tobj_format_name(&o), fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if (o.fmt == TOBJ_FMT_ELF &&
        ((out_fmt == FMT_ELF32 && o.bits != 32) || (out_fmt == FMT_ELF64 && o.bits != 64))) {
        diag_error_c("OC010", in_path, 0, "cannot convert %d-bit ELF to '%s' (same-width ELF only)",
                     o.bits, fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if ((out_fmt == FMT_WIN32 || out_fmt == FMT_WIN64) && o.fmt != TOBJ_FMT_COFF) {
        diag_error_c("OC010", in_path, 0, "cross-format conversion from '%s' to '%s' is rejected",
                     tobj_format_name(&o), fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if (o.fmt == TOBJ_FMT_COFF &&
        ((out_fmt == FMT_WIN32 && o.bits != 32) || (out_fmt == FMT_WIN64 && o.bits != 64))) {
        diag_error_c("OC010", in_path, 0,
                     "cannot convert %d-bit COFF/PE to '%s' (same-width COFF/PE only)", o.bits,
                     fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if ((out_fmt == FMT_MACHO32 || out_fmt == FMT_MACHO64) && o.fmt != TOBJ_FMT_MACHO) {
        diag_error_c("OC010", in_path, 0, "cross-format conversion from '%s' to '%s' is rejected",
                     tobj_format_name(&o), fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if (o.fmt == TOBJ_FMT_MACHO &&
        ((out_fmt == FMT_MACHO32 && o.bits != 32) || (out_fmt == FMT_MACHO64 && o.bits != 64))) {
        diag_error_c("OC010", in_path, 0,
                     "cannot convert %d-bit Mach-O to '%s' (same-width Mach-O only)", o.bits,
                     fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }
    if (out_fmt == FMT_OMF && o.fmt != TOBJ_FMT_OMF) {
        diag_error_c("OC010", in_path, 0, "cross-format conversion from '%s' to '%s' is rejected",
                     tobj_format_name(&o), fmt_name(out_fmt));
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }

    /* 1. --dump-section (runs before removals/edits). */
    for (size_t i = 0; i < dump_ops.n; i++) {
        char *sec_name = NULL, *dump_path = NULL;
        if (!split_kv(dump_ops.items[i], &sec_name, &dump_path)) {
            diag_error_c("OC001", in_path, 0, "expected <section>=<file> for --dump-section");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        int64_t idx = find_section_idx(&o, sec_name);
        if (idx < 0) {
            diag_error_c("OC009", in_path, 0, "section '%s' not found", sec_name);
            free(sec_name);
            free(dump_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        const TobjSection *s = &o.secs[idx];
        if (!write_all_bytes(dump_path, s->data ? s->data : (const uint8_t *)"", s->data_len)) {
            diag_error_c("OC005", dump_path, 0, "cannot write dumped section '%s'", sec_name);
            free(sec_name);
            free(dump_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        free(sec_name);
        free(dump_path);
    }

    /* 2. --update-section */
    for (size_t i = 0; i < update_ops.n; i++) {
        char *sec_name = NULL, *src_path = NULL;
        if (!split_kv(update_ops.items[i], &sec_name, &src_path)) {
            diag_error_c("OC001", in_path, 0, "expected <section>=<file> for --update-section");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        int64_t idx = find_section_idx(&o, sec_name);
        if (idx < 0) {
            diag_error_c("OC009", in_path, 0, "section '%s' not found for --update-section",
                         sec_name);
            free(sec_name);
            free(src_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        uint8_t *buf = NULL;
        size_t buf_len = 0;
        if (!read_raw_file(src_path, &buf, &buf_len, true)) {
            diag_error_c("OC004", src_path, 0, "cannot read section payload file");
            free(sec_name);
            free(src_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        free(o.secs[idx].data);
        o.secs[idx].data = buf;
        o.secs[idx].data_len = buf_len;
        o.secs[idx].size = (uint64_t)buf_len;
        if (o.fmt == TOBJ_FMT_ELF && o.secs[idx].type == SHT_NOBITS) {
            o.secs[idx].type = SHT_PROGBITS;
        } else if (o.fmt == TOBJ_FMT_COFF) {
            if (o.is_pe_image) {
                o.secs[idx].coff_vsize = (uint32_t)buf_len;
            }
            if (o.secs[idx].raw_flags & IMAGE_SCN_CNT_UNINITIALIZED_DATA) {
                o.secs[idx].raw_flags &= ~IMAGE_SCN_CNT_UNINITIALIZED_DATA;
                o.secs[idx].raw_flags |= IMAGE_SCN_CNT_INITIALIZED_DATA;
            }
        } else if (o.fmt == TOBJ_FMT_MACHO) {
            o.macho_modified = true;
            if ((o.secs[idx].raw_flags & 0xffu) == 0x1u ||
                (o.secs[idx].raw_flags & 0xffu) == 0xcu) {
                o.secs[idx].raw_flags &= ~0xffu;
            }
        } else if (o.fmt == TOBJ_FMT_OMF) {
            o.omf_modified = true;
        }
        free(sec_name);
        free(src_path);
    }

    /* 3. --add-section */
    for (size_t i = 0; i < add_ops.n; i++) {
        char *sec_name = NULL, *src_path = NULL;
        if (!split_kv(add_ops.items[i], &sec_name, &src_path)) {
            diag_error_c("OC001", in_path, 0, "expected <section>=<file> for --add-section");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        if (find_section_idx(&o, sec_name) >= 0) {
            diag_error_c("OC009", in_path, 0, "section '%s' already exists", sec_name);
            free(sec_name);
            free(src_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        uint8_t *buf = NULL;
        size_t buf_len = 0;
        if (!read_raw_file(src_path, &buf, &buf_len, true)) {
            diag_error_c("OC004", src_path, 0, "cannot read section payload file");
            free(sec_name);
            free(src_path);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        TobjSection *ns = objld_add_section(&o);
        ns->name = sec_name;
        if (o.fmt == TOBJ_FMT_COFF) {
            ns->raw_flags = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
            ns->type = ns->raw_flags;
            ns->flags = TOBJ_SEC_RODATA;
            ns->coff_vsize = o.is_pe_image ? (uint32_t)buf_len : 0u;
        } else if (o.fmt == TOBJ_FMT_MACHO) {
            memcpy(ns->macho_segname, "__DATA", 7);
            ns->macho_align_pow = 0;
            ns->raw_flags = 0;
            ns->type = 0;
            ns->flags = TOBJ_SEC_DATA;
            o.macho_modified = true;
        } else if (o.fmt == TOBJ_FMT_OMF) {
            ns->type = 0;
            ns->raw_flags = 0;
            ns->flags = TOBJ_SEC_DATA;
            o.omf_modified = true;
        } else {
            ns->type = SHT_PROGBITS;
            ns->raw_flags = 0;
            ns->flags = 0;
        }
        ns->addralign = 1;
        ns->size = (uint64_t)buf_len;
        ns->data = buf;
        ns->data_len = buf_len;
        free(src_path);
    }

    /* 4. --rename-section <old>=<new>[,<flags>] */
    for (size_t i = 0; i < rename_ops.n; i++) {
        char *old_name = NULL, *rhs = NULL;
        if (!split_kv(rename_ops.items[i], &old_name, &rhs)) {
            diag_error_c("OC001", in_path, 0,
                         "expected <old>=<new>[,<flags>] for --rename-section");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        char *comma = strchr(rhs, ',');
        char *new_name = rhs;
        char *flags_str = NULL;
        if (comma) {
            *comma = '\0';
            flags_str = comma + 1;
        }
        int64_t idx = find_section_idx(&o, old_name);
        if (idx >= 0) {
            free(o.secs[idx].name);
            o.secs[idx].name = str_dup(new_name);
            if (o.fmt == TOBJ_FMT_MACHO) {
                o.macho_modified = true;
            } else if (o.fmt == TOBJ_FMT_OMF) {
                o.omf_modified = true;
            }
            if (flags_str && flags_str[0]) {
                if (o.fmt == TOBJ_FMT_COFF) {
                    uint32_t rf = 0, nf = 0;
                    if (!parse_coff_sec_flags(flags_str, o.secs[idx].raw_flags, &rf, &nf)) {
                        diag_error_c("OC001", in_path, 0, "invalid section flags '%s'", flags_str);
                        free(old_name);
                        free(rhs);
                        tobj_free(&o);
                        free(raw);
                        rc = 2;
                        goto cleanup_lists;
                    }
                    o.secs[idx].raw_flags = rf;
                    o.secs[idx].type = rf;
                    o.secs[idx].flags = nf;
                } else {
                    uint32_t rf = 0, tp = 0, nf = 0;
                    if (!parse_elf_sec_flags(flags_str, &rf, &tp, &nf)) {
                        diag_error_c("OC001", in_path, 0, "invalid section flags '%s'", flags_str);
                        free(old_name);
                        free(rhs);
                        tobj_free(&o);
                        free(raw);
                        rc = 2;
                        goto cleanup_lists;
                    }
                    o.secs[idx].raw_flags = rf;
                    o.secs[idx].type = tp;
                    o.secs[idx].flags = nf;
                }
            }
        }
        free(old_name);
        free(rhs);
    }

    /* 5. --set-section-flags <name>=<flags> */
    for (size_t i = 0; i < flag_ops.n; i++) {
        char *sec_name = NULL, *flags_str = NULL;
        if (!split_kv(flag_ops.items[i], &sec_name, &flags_str)) {
            diag_error_c("OC001", in_path, 0, "expected <name>=<flags> for --set-section-flags");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        int64_t idx = find_section_idx(&o, sec_name);
        if (idx >= 0) {
            if (o.fmt == TOBJ_FMT_COFF) {
                uint32_t rf = 0, nf = 0;
                if (!parse_coff_sec_flags(flags_str, o.secs[idx].raw_flags, &rf, &nf)) {
                    diag_error_c("OC001", in_path, 0, "invalid section flags '%s'", flags_str);
                    free(sec_name);
                    free(flags_str);
                    tobj_free(&o);
                    free(raw);
                    rc = 2;
                    goto cleanup_lists;
                }
                o.secs[idx].raw_flags = rf;
                o.secs[idx].type = rf;
                o.secs[idx].flags = nf;
            } else {
                uint32_t rf = 0, tp = 0, nf = 0;
                if (!parse_elf_sec_flags(flags_str, &rf, &tp, &nf)) {
                    diag_error_c("OC001", in_path, 0, "invalid section flags '%s'", flags_str);
                    free(sec_name);
                    free(flags_str);
                    tobj_free(&o);
                    free(raw);
                    rc = 2;
                    goto cleanup_lists;
                }
                o.secs[idx].raw_flags = rf;
                o.secs[idx].type = tp;
                o.secs[idx].flags = nf;
            }
        }
        free(sec_name);
        free(flags_str);
    }

    /* 6. --set-section-alignment <name>=<align> */
    for (size_t i = 0; i < align_ops.n; i++) {
        char *sec_name = NULL, *val_str = NULL;
        if (!split_kv(align_ops.items[i], &sec_name, &val_str)) {
            diag_error_c("OC001", in_path, 0,
                         "expected <name>=<align> for --set-section-alignment");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        char *endp = NULL;
        unsigned long long align = strtoull(val_str, &endp, 0);
        if (!endp || *endp != '\0' || !is_power_of_two((uint64_t)align)) {
            diag_error_c("OC001", in_path, 0,
                         "invalid alignment '%s' (must be a positive power of 2)", val_str);
            free(sec_name);
            free(val_str);
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        int64_t idx = find_section_idx(&o, sec_name);
        if (idx >= 0) {
            o.secs[idx].addralign = (uint64_t)align;
            if (o.fmt == TOBJ_FMT_COFF) {
                o.secs[idx].raw_flags =
                    (o.secs[idx].raw_flags & ~IMAGE_SCN_ALIGN_MASK) | coff_align_flags(align);
                o.secs[idx].type = o.secs[idx].raw_flags;
            } else if (o.fmt == TOBJ_FMT_MACHO) {
                uint32_t p2 = 0;
                uint64_t a = (uint64_t)align;
                while (a > 1) {
                    a >>= 1;
                    p2++;
                }
                o.secs[idx].macho_align_pow = p2;
                o.macho_modified = true;
            } else if (o.fmt == TOBJ_FMT_OMF) {
                o.omf_modified = true;
            }
        }
        free(sec_name);
        free(val_str);
    }

    /* 7. Section selection (-j / -R), stripping (-S / -g / --strip-unneeded),
     *    symbol-class edits, and --prefix-sections. */
    bool need_sym_ops = symops_has_any(&symops);
    if (need_sym_ops && o.fmt != TOBJ_FMT_ELF) {
        diag_error_c("OC010", in_path, 0,
                     "symbol-class operations are supported for ELF objects only");
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }

    if (symops.prefix_sections && symops.prefix_sections[0]) {
        const char *pfx = symops.prefix_sections;
        size_t plen = strlen(pfx);
        if (o.fmt == TOBJ_FMT_OMF) {
            o.omf_modified = true;
        } else {
            size_t start = o.fmt == TOBJ_FMT_ELF ? 1u : 0u;
            for (size_t i = start; i < o.n_secs; i++) {
                const char *nm2 = o.secs[i].name;
                if (!nm2 || !nm2[0]) {
                    continue;
                }
                if (o.fmt == TOBJ_FMT_ELF) {
                    if (i == o.elf_shstrndx || o.secs[i].type == SHT_SYMTAB ||
                        o.secs[i].type == SHT_STRTAB) {
                        continue;
                    }
                    if (strncmp(nm2, ".rela.", 6) == 0) {
                        char *nn = (char *)tatum_xmalloc(6 + plen + strlen(nm2 + 6) + 1);
                        sprintf(nn, ".rela.%s%s", pfx, nm2 + 6);
                        free(o.secs[i].name);
                        o.secs[i].name = nn;
                        continue;
                    }
                    if (strncmp(nm2, ".rel.", 5) == 0) {
                        char *nn = (char *)tatum_xmalloc(5 + plen + strlen(nm2 + 5) + 1);
                        sprintf(nn, ".rel.%s%s", pfx, nm2 + 5);
                        free(o.secs[i].name);
                        o.secs[i].name = nn;
                        continue;
                    }
                }
                char *nn = (char *)tatum_xmalloc(plen + strlen(nm2) + 1);
                sprintf(nn, "%s%s", pfx, nm2);
                free(o.secs[i].name);
                o.secs[i].name = nn;
                if (o.fmt == TOBJ_FMT_MACHO) {
                    o.macho_modified = true;
                }
            }
        }
    }

    bool need_filter =
        only_secs.n > 0 || rem_secs.n > 0 || strip_all || strip_debug || strip_unneeded;
    if (o.fmt == TOBJ_FMT_ELF && (need_filter || need_sym_ops)) {
        bool *keep = (bool *)tatum_xmalloc((o.n_secs ? o.n_secs : 1) * sizeof *keep);
        for (size_t i = 0; i < o.n_secs; i++) {
            keep[i] = true;
        }
        if (o.n_secs > 0) {
            keep[0] = true; /* SHT_NULL */
        }

        uint32_t shstrndx = o.elf_shstrndx;
        for (size_t i = 1; i < o.n_secs; i++) {
            const TobjSection *s = &o.secs[i];
            if (i == shstrndx) {
                keep[i] = true;
                continue;
            }
            if (only_secs.n > 0) {
                bool is_meta = (s->type == SHT_SYMTAB || s->type == SHT_STRTAB ||
                                s->type == SHT_REL || s->type == SHT_RELA);
                if (!is_meta && !strlist_has(&only_secs, s->name)) {
                    keep[i] = false;
                }
            }
            if (rem_secs.n > 0 && strlist_has(&rem_secs, s->name)) {
                keep[i] = false;
            }
            if ((strip_debug || strip_all || strip_unneeded) && is_debug_section_name(s->name)) {
                keep[i] = false;
            }
            if (strip_all) {
                if (s->type == SHT_SYMTAB || s->type == SHT_REL || s->type == SHT_RELA) {
                    keep[i] = false;
                }
                if (s->type == SHT_STRTAB && i != shstrndx &&
                    (!s->name || strcmp(s->name, ".dynstr") != 0)) {
                    keep[i] = false;
                }
            }
        }

        /* Drop orphan relocation sections targeting removed sections. */
        for (size_t i = 1; i < o.n_secs; i++) {
            if (!keep[i] || !elf_sec_has_reloc_target(&o, i)) {
                continue;
            }
            uint32_t tgt = o.secs[i].info;
            if (tgt > 0 && tgt < o.n_secs && !keep[tgt]) {
                keep[i] = false;
            }
            uint32_t lnk = o.secs[i].link;
            if (lnk > 0 && lnk < o.n_secs && !keep[lnk]) {
                keep[i] = false;
            }
        }

        /* When `-j` is used without symbols referenced, keep .symtab and remap cleanly. */
        if (!elf_compact_sections(&o, keep, strip_unneeded, need_sym_ops ? &symops : NULL,
                                  in_path)) {
            free(keep);
            tobj_free(&o);
            free(raw);
            goto cleanup_lists;
        }
        free(keep);
    } else if (o.fmt == TOBJ_FMT_COFF && need_filter) {
        bool *keep = (bool *)tatum_xmalloc((o.n_secs ? o.n_secs : 1) * sizeof *keep);
        for (size_t i = 0; i < o.n_secs; i++) {
            keep[i] = true;
            const TobjSection *s = &o.secs[i];
            if (only_secs.n > 0 && !strlist_has(&only_secs, s->name)) {
                keep[i] = false;
            }
            if (rem_secs.n > 0 && strlist_has(&rem_secs, s->name)) {
                keep[i] = false;
            }
            if ((strip_debug || strip_all || strip_unneeded) && is_debug_section_name(s->name)) {
                keep[i] = false;
            }
        }
        coff_compact_sections(&o, keep, strip_all);
        free(keep);
    } else if (o.fmt == TOBJ_FMT_MACHO && need_filter) {
        bool *keep = (bool *)tatum_xmalloc((o.n_secs ? o.n_secs : 1) * sizeof *keep);
        for (size_t i = 0; i < o.n_secs; i++) {
            keep[i] = true;
            const TobjSection *s = &o.secs[i];
            if (only_secs.n > 0 && !strlist_has(&only_secs, s->name)) {
                keep[i] = false;
            }
            if (rem_secs.n > 0 && strlist_has(&rem_secs, s->name)) {
                keep[i] = false;
            }
            if ((strip_debug || strip_all || strip_unneeded) && is_debug_section_name(s->name)) {
                keep[i] = false;
            }
        }
        macho_compact_sections(&o, keep, strip_all);
        free(keep);
    } else if (o.fmt == TOBJ_FMT_OMF && need_filter) {
        o.omf_modified = true;
    } else if (o.fmt == TOBJ_FMT_BIN && (only_secs.n > 0 || rem_secs.n > 0)) {
        for (size_t i = 0; i < o.n_secs; i++) {
            if (only_secs.n > 0 && !strlist_has(&only_secs, o.secs[i].name)) {
                o.secs[i].data_len = 0;
                o.secs[i].size = 0;
            }
            if (rem_secs.n > 0 && strlist_has(&rem_secs, o.secs[i].name)) {
                o.secs[i].data_len = 0;
                o.secs[i].size = 0;
            }
        }
    }

    /* 7b. Entry point & PE optional header edits. */
    if (has_image_base && o.is_pe_image) {
        uint64_t old_base = o.image_base;
        for (size_t i = 0; i < o.n_secs; i++) {
            uint64_t rva = o.secs[i].addr >= old_base ? o.secs[i].addr - old_base : o.secs[i].addr;
            o.secs[i].addr = image_base_val + rva;
        }
        uint64_t entry_rva = o.entry >= old_base ? o.entry - old_base : o.entry;
        o.image_base = image_base_val;
        o.entry = image_base_val + entry_rva;
    }
    if (has_set_start) {
        if (o.is_pe_image) {
            o.entry = o.image_base + set_start_val;
        } else {
            o.entry = set_start_val;
        }
    }
    for (size_t i = 0; i < sec_addr_ops.n; i++) {
        char *sec_name = NULL;
        char op = 0;
        uint64_t val = 0;
        if (!parse_sec_addr_op(sec_addr_ops.items[i], &sec_name, &op, &val)) {
            diag_error_c("OC001", in_path, 0,
                         "expected <sec>=<val>, <sec>+<val>, or <sec>-<val> for "
                         "--change-section-address");
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        int64_t idx = find_section_idx(&o, sec_name);
        if (idx >= 0) {
            if (op == '=') {
                o.secs[idx].addr = val;
            } else if (op == '+') {
                o.secs[idx].addr += val;
            } else if (op == '-') {
                o.secs[idx].addr -= val;
            }
        }
        free(sec_name);
    }
    if (has_change_addrs) {
        int64_t delta = change_addrs_val;
        o.entry = (uint64_t)((int64_t)o.entry + delta);
        for (size_t i = 0; i < o.n_secs; i++) {
            if (o.fmt == TOBJ_FMT_ELF && (o.secs[i].raw_flags & SHF_ALLOC) == 0) {
                continue;
            }
            o.secs[i].addr = (uint64_t)((int64_t)o.secs[i].addr + delta);
        }
    }
    if (pe_subsystem_arg && o.is_pe_image) {
        uint32_t subsys = 0, maj = 0, minv = 0;
        bool has_ver = false;
        if (!parse_pe_subsystem(pe_subsystem_arg, &subsys, &has_ver, &maj, &minv)) {
            diag_error_c("OC001", in_path, 0, "invalid --subsystem value '%s'", pe_subsystem_arg);
            tobj_free(&o);
            free(raw);
            rc = 2;
            goto cleanup_lists;
        }
        o.pe_subsystem = subsys;
        if (has_ver) {
            o.pe_subsys_version[0] = maj;
            o.pe_subsys_version[1] = minv;
        }
    }
    if (has_file_align && o.is_pe_image) {
        o.pe_align_file = (uint32_t)file_align_val;
    }
    if (has_sec_align && o.is_pe_image) {
        o.pe_align_section = (uint32_t)sec_align_val;
    }
    if (has_maj_os && o.is_pe_image) {
        o.pe_os_version[0] = (uint32_t)maj_os_val;
    }
    if (has_min_os && o.is_pe_image) {
        o.pe_os_version[1] = (uint32_t)min_os_val;
    }
    if (has_maj_img && o.is_pe_image) {
        o.pe_image_version[0] = (uint32_t)maj_img_val;
    }
    if (has_min_img && o.is_pe_image) {
        o.pe_image_version[1] = (uint32_t)min_img_val;
    }
    if (has_maj_sub && o.is_pe_image) {
        o.pe_subsys_version[0] = (uint32_t)maj_sub_val;
    }
    if (has_min_sub && o.is_pe_image) {
        o.pe_subsys_version[1] = (uint32_t)min_sub_val;
    }
    if (has_dll_chars && o.is_pe_image) {
        o.pe_dll_chars = (uint32_t)dll_chars_val;
    }

    /* 8. Emit output. */
    ObjEmitOpts emit_opts;
    emit_opts.has_pad_to = has_pad_to;
    emit_opts.pad_to = pad_to_val;
    emit_opts.gap_fill = gap_fill_val;

    SBuf out;
    sbuf_init(&out);
    bool emitted = false;
    if (out_fmt == FMT_ELF32 || out_fmt == FMT_ELF64) {
        emitted = objst_emit_elf(&o, &out, &err);
    } else if (out_fmt == FMT_WIN32 || out_fmt == FMT_WIN64) {
        emitted = objst_emit_coff(&o, &out, &err);
    } else if (out_fmt == FMT_MACHO32 || out_fmt == FMT_MACHO64) {
        emitted = objst_emit_macho(&o, &out, &err);
    } else if (out_fmt == FMT_OMF) {
        emitted = objst_emit_omf(&o, &out, &err);
    } else if (out_fmt == FMT_BINARY) {
        emitted = objst_emit_bin_opts(&o, &emit_opts, &out, &err);
    } else if (out_fmt == FMT_SREC) {
        emitted = objst_emit_srec(&o, &emit_opts, &out, &err);
    } else if (out_fmt == FMT_IHEX) {
        emitted = objst_emit_ihex(&o, &emit_opts, &out, &err);
    }
    if (!emitted) {
        report_obj_error(in_path, &err);
        sbuf_free(&out);
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }

    if (!write_all_bytes(out_path, (const uint8_t *)(out.data ? out.data : ""), out.len)) {
        diag_error_c("OC005", out_path, 0, "cannot write output file");
        sbuf_free(&out);
        tobj_free(&o);
        free(raw);
        goto cleanup_lists;
    }

    sbuf_free(&out);
    tobj_free(&o);
    free(raw);
    rc = 0;

cleanup_lists:
    strlist_free(&only_secs);
    strlist_free(&rem_secs);
    strlist_free(&rename_ops);
    strlist_free(&flag_ops);
    strlist_free(&align_ops);
    strlist_free(&add_ops);
    strlist_free(&update_ops);
    strlist_free(&dump_ops);
    strlist_free(&sec_addr_ops);
    symops_free(&symops);
    strlist_free(&pos);
    return rc;
}
