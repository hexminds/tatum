/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "opts.h"
#include "version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void strlist_free(StrList *l) {
    for (size_t i = 0; i < l->n; i++) {
        free(l->items[i]);
    }
    free(l->items);
    memset(l, 0, sizeof *l);
}

static bool file_exists(const char *path) {
    FILE *f = fopen_utf8(path, "rb");
    if (f) {
        fclose(f);
        return true;
    }
    return false;
}

static const char *base_name(const char *path) {
    const char *out = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            out = p + 1;
        }
    }
    return out;
}

static bool has_dll_suffix(const char *s) {
    size_t n = strlen(s);
    return n >= 4 && (s[n - 4] == '.') && (s[n - 3] == 'd' || s[n - 3] == 'D') &&
           (s[n - 2] == 'l' || s[n - 2] == 'L') && (s[n - 1] == 'l' || s[n - 1] == 'L');
}

static char *join3(const char *a, const char *b, const char *c) {
    size_t n = strlen(a) + strlen(b) + strlen(c) + 1;
    char *out = (char *)tatum_xmalloc(n);
    snprintf(out, n, "%s%s%s", a, b, c);
    return out;
}

typedef enum { FMT_COFF = 0, FMT_ELF, FMT_MACHO, FMT_OMF } InputFmt;

static bool has_com_suffix(const char *path) {
    const char *b = base_name(path);
    size_t n = strlen(b);
    return n > 4 && b[n - 4] == '.' && (b[n - 3] == 'c' || b[n - 3] == 'C') &&
           (b[n - 2] == 'o' || b[n - 2] == 'O') && (b[n - 1] == 'm' || b[n - 1] == 'M');
}

static InputFmt sniff_format(const char *path) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return FMT_COFF;
    }
    unsigned char m[4];
    size_t got = fread(m, 1, 4, f);
    fclose(f);
    if (got < 4) {
        return FMT_COFF;
    }
    if (m[0] == 0x7F && m[1] == 'E' && m[2] == 'L' && m[3] == 'F') {
        return FMT_ELF;
    }
    /* OMF 首记录固定为 THEADR (0x80)（ADR-0223 D3）。 */
    if (m[0] == 0x80) {
        return FMT_OMF;
    }
    /* 小端 Mach-O（64 位与 32 位都归入 Mach-O，由读取器给出 LK018）。 */
    if ((m[0] == 0xCF && m[1] == 0xFA && m[2] == 0xED && m[3] == 0xFE) ||
        (m[0] == 0xCE && m[1] == 0xFA && m[2] == 0xED && m[3] == 0xFE)) {
        return FMT_MACHO;
    }
    return FMT_COFF;
}

static bool is_elf_class_file(const char *path, unsigned bits) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return false;
    }
    unsigned char m[5];
    size_t got = fread(m, 1, 5, f);
    fclose(f);
    return got == 5 && m[0] == 0x7F && m[1] == 'E' && m[2] == 'L' && m[3] == 'F' &&
           (unsigned)m[4] == (bits == 32 ? 1u : 2u);
}

static unsigned sniff_bits(const char *path) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return 0;
    }
    unsigned char m[64];
    size_t got = fread(m, 1, sizeof m, f);
    fclose(f);
    if (got >= 5 && m[0] == 0x7F && m[1] == 'E' && m[2] == 'L' && m[3] == 'F') {
        return m[4] == 1 ? 32 : m[4] == 2 ? 64 : 0;
    }
    if (got >= 4) {
        uint32_t magic =
            (uint32_t)m[0] | (uint32_t)m[1] << 8 | (uint32_t)m[2] << 16 | (uint32_t)m[3] << 24;
        if (magic == 0xFEEDFACFu) {
            return 64;
        }
        if (magic == 0xFEEDFACEu) {
            return 32;
        }
    }
    if (got >= 1 && m[0] == 0x80) {
        unsigned b = 16;
        (void)link_omf_sniff_bits(path, &b);
        return b;
    }
    if (got >= 2) {
        unsigned machine = m[0] | (unsigned)m[1] << 8;
        if (machine == 0x8664) {
            return 64;
        }
        if (machine == 0x014C) {
            return 32;
        }
    }
    return 0;
}

static char *resolve_elf_lib(const StrList *paths, const char *name, unsigned bits) {
    if (strchr(name, '/') || strchr(name, '\\')) {
        return is_elf_class_file(name, bits) ? str_dup(name) : NULL;
    }
    char *cand[6];
    int nc = 0;
    cand[nc++] = str_dup(name);
    if (!strstr(name, ".so")) {
        size_t n = strlen(name) + 16;
        char *b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "lib%s.so", name);
        cand[nc++] = b;
        b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "lib%s.so.6", name);
        cand[nc++] = b;
        b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "lib%s.so.1", name);
        cand[nc++] = b;
    }
    static const char *const dirs64[] = {
        "/lib64", "/usr/lib64", "/lib/x86_64-linux-gnu", "/usr/lib/x86_64-linux-gnu",
        "/lib",   "/usr/lib"};
    static const char *const dirs32[] = {"/lib/i386-linux-gnu",
                                         "/usr/lib/i386-linux-gnu",
                                         "/lib32",
                                         "/usr/lib32",
                                         "/lib",
                                         "/usr/lib"};
    const char *const *dirs = bits == 32 ? dirs32 : dirs64;
    char *found = NULL;
    for (size_t d = 0; !found && d < paths->n; d++) {
        for (int c = 0; c < nc && !found; c++) {
            char *p = join3(paths->items[d], "/", cand[c]);
            if (is_elf_class_file(p, bits)) {
                found = p;
            } else {
                free(p);
            }
        }
    }
    for (size_t d = 0; !found && d < 6; d++) {
        for (int c = 0; c < nc && !found; c++) {
            char *p = join3(dirs[d], "/", cand[c]);
            if (is_elf_class_file(p, bits)) {
                found = p;
            } else {
                free(p);
            }
        }
    }
    if (!found) {
        for (int c = 0; c < nc && !found; c++) {
            if (is_elf_class_file(cand[c], bits)) {
                found = str_dup(cand[c]);
            }
        }
    }
    for (size_t i = 0; i < (size_t)nc; i++) {
        free(cand[i]);
    }
    return found;
}

/* 静态 ELF64 归档（ADR-0248 D4）：带路径分隔符按路径；否则在 -L 目录与
 * 当前目录依次尝试 `lib<name>.a` 与 `<name>.a`。 */
static char *resolve_elf_archive(const StrList *paths, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\')) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    char *cand[2];
    size_t n = strlen(name) + 16;
    cand[0] = (char *)tatum_xmalloc(n);
    snprintf(cand[0], n, "lib%s.a", name);
    cand[1] = (char *)tatum_xmalloc(n);
    snprintf(cand[1], n, "%s.a", name);
    char *found = NULL;
    for (size_t d = 0; !found && d < paths->n; d++) {
        for (int c = 0; c < 2 && !found; c++) {
            char *p = join3(paths->items[d], "/", cand[c]);
            if (file_exists(p)) {
                found = p;
            } else {
                free(p);
            }
        }
    }
    for (int c = 0; c < 2 && !found; c++) {
        if (file_exists(cand[c])) {
            found = str_dup(cand[c]);
        }
    }
    free(cand[0]);
    free(cand[1]);
    return found;
}

static char *find_system_tbd(const StrList *paths) {
    const char *sdkroot = getenv("SDKROOT");
    if (sdkroot && sdkroot[0]) {
        char *p = join3(sdkroot, "/usr/lib/", "libSystem.B.tbd");
        if (file_exists(p)) {
            return p;
        }
        free(p);
    }
    static const char *const sdk_dirs[] = {
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk",
        "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/"
        "MacOSX.sdk",
    };
    for (size_t i = 0; i < sizeof sdk_dirs / sizeof sdk_dirs[0]; i++) {
        char *p = join3(sdk_dirs[i], "/usr/lib/", "libSystem.B.tbd");
        if (file_exists(p)) {
            return p;
        }
        free(p);
    }
    for (size_t i = 0; i < paths->n; i++) {
        char *p = join3(paths->items[i], "/", "libSystem.B.tbd");
        if (file_exists(p)) {
            return p;
        }
        free(p);
    }
    return NULL;
}

static char *resolve_macho_lib(const StrList *paths, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\')) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    if (strcmp(name, "system") == 0 || strcmp(name, "System") == 0 ||
        strcmp(name, "libSystem") == 0 || strcmp(name, "libSystem.B.dylib") == 0) {
        /* ADR-0273: macOS 11+ keeps libSystem only in the dyld shared cache;
         * fall back to the SDK text stub when the disk dylib is absent. */
        if (file_exists("/usr/lib/libSystem.B.dylib")) {
            return str_dup("/usr/lib/libSystem.B.dylib");
        }
        return find_system_tbd(paths);
    }
    char *cand[4];
    int nc = 0;
    cand[nc++] = str_dup(name);
    if (!strstr(name, ".dylib")) {
        size_t n = strlen(name) + 16;
        char *b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "%s.dylib", name);
        cand[nc++] = b;
        b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "lib%s.dylib", name);
        cand[nc++] = b;
        b = (char *)tatum_xmalloc(n);
        snprintf(b, n, "lib%s.B.dylib", name);
        cand[nc++] = b;
    }
    static const char *const dirs[] = {"/usr/lib", "/usr/local/lib", "/System/Library/Frameworks"};
    char *found = NULL;
    for (size_t d = 0; !found && d < paths->n; d++) {
        for (int c = 0; c < nc && !found; c++) {
            char *p = join3(paths->items[d], "/", cand[c]);
            if (file_exists(p)) {
                found = p;
            } else {
                free(p);
            }
        }
    }
    for (size_t d = 0; !found && d < sizeof dirs / sizeof dirs[0]; d++) {
        for (int c = 0; c < nc && !found; c++) {
            char *p = join3(dirs[d], "/", cand[c]);
            if (file_exists(p)) {
                found = p;
            } else {
                free(p);
            }
        }
    }
    if (!found) {
        for (int c = 0; c < nc && !found; c++) {
            if (file_exists(cand[c])) {
                found = str_dup(cand[c]);
            }
        }
    }
    for (int i = 0; i < nc; i++) {
        free(cand[i]);
    }
    return found;
}

static char *resolve_dll(const StrList *paths, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\')) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    char *stem = str_dup(name);
    size_t ln = strlen(stem);
    if (ln > 4 && has_dll_suffix(stem)) {
        stem[ln - 4] = '\0';
    }
    for (size_t i = 0; i < paths->n; i++) {
        char *p = join3(paths->items[i], "/", stem);
        char *q = join3(p, ".dll", "");
        bool ok = file_exists(p) || file_exists(q);
        free(p);
        if (ok) {
            if (file_exists(q)) {
                free(stem);
                return q;
            }
            char *res = join3(paths->items[i], "/", stem);
            free(q);
            free(stem);
            return res;
        }
        free(q);
    }
    const char *root = getenv("SystemRoot");
    if (root && root[0]) {
        char *dir = join3(root, "/System32/", stem);
        char *q = join3(dir, ".dll", "");
        bool ok = file_exists(dir) || file_exists(q);
        free(dir);
        if (ok) {
            if (file_exists(q)) {
                free(stem);
                return q;
            }
            char *res = join3(root, "/System32/", stem);
            free(q);
            free(stem);
            return res;
        }
        free(q);
    }
    char *cur = join3(stem, ".dll", "");
    free(stem);
    if (file_exists(cur)) {
        return cur;
    }
    free(cur);
    return NULL;
}

static bool has_lib_suffix(const char *s) {
    size_t n = strlen(s);
    return n >= 4 && s[n - 4] == '.' && (s[n - 3] == 'l' || s[n - 3] == 'L') &&
           (s[n - 2] == 'i' || s[n - 2] == 'I') && (s[n - 1] == 'b' || s[n - 1] == 'B');
}

/* OMF 静态库（ADR-0223 D14）：含路径或 `.lib` 后缀按路径，否则在 -L
 * 目录与当前目录依次尝试 `<name>.lib`、`<name>`。 */
static char *resolve_omf_lib(const StrList *paths, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\') || has_lib_suffix(name)) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    for (size_t i = 0; i < paths->n; i++) {
        char *p = join3(paths->items[i], "/", name);
        char *q = join3(p, ".lib", "");
        if (file_exists(q)) {
            free(p);
            return q;
        }
        if (file_exists(p)) {
            free(q);
            return p;
        }
        free(p);
        free(q);
    }
    char *q = join3(name, ".lib", "");
    if (file_exists(q)) {
        return q;
    }
    free(q);
    if (file_exists(name)) {
        return str_dup(name);
    }
    return NULL;
}

static void usage(void) {
    tatum_print_version(stdout, "tatum-link");
    printf(
        "Usage: tatum-link [options] object...\n"
        "  -o <file>                 output executable\n"
        "  -e <symbol>               entry symbol\n"
        "  -l <name>                 library: DLL / shared object / static .lib (repeatable)\n"
        "  -L <dir>                  library search directory (repeatable)\n"
        "  --subsystem <name>        console (default), windows, efi_application,\n"
        "                            efi_boot_service_driver or efi_runtime_driver (PE only)\n"
        "  --image-base <address>    64-bit defaults: 0x140000000 (PE) / 0x400000 (ELF)\n"
        "                            / 0x100000000 (Mach-O); 32-bit: 0x400000 /\n"
        "                            0x08048000 / 0x1000\n"
        "  --lma-base <address>      ELF static only: physical load address\n"
        "                            (PT_LOAD p_paddr); defaults to --image-base\n"
        "  --dynamic-linker <path>   ELF interpreter\n"
        "                            default /lib64/ld-linux-x86-64.so.2 (64-bit)\n"
        "                            /lib/ld-linux.so.2 (32-bit)\n"
        "  --oformat <fmt>           output format; only 'binary' (flat raw image)\n"
        "  --target=kex              static KEX v2 from AMD64 COFF; requires --image-base and -e\n"
        "  --section-first <name>    place section first, keep its name (repeatable,\n"
        "                            binary output only)\n"
        "  -T, --script <file>       declarative linker script (static ELF or binary)\n"
        "  --keep-section <name>     retain named input section with __start_/__stop_\n"
        "                            boundaries (repeatable)\n"
        "  -g, --emit-symtab         emit .debug_* sections and .symtab/.strtab\n"
        "                            (static ELF or PE); native LC_SYMTAB for Mach-O\n"
        "  -shared                   PE: emit DLL with .edata exports; ELF64: ET_DYN\n"
        "                            shared object; implies --reloc for PE\n"
        "  -pie                      ELF64 only: ET_DYN position-independent executable\n"
        "  --reloc                   PE only: emit .reloc base relocation table (ASLR)\n"
        "  --export <name>           export symbol (repeatable; PE DLL or ELF64 -shared)\n"
        "  --def <file>              PE DLL exports from an MSVC .def subset (with -shared)\n"
        "  --soname <name>           ELF64 -shared/-pie: DT_SONAME string\n"
        "  -h, --help                show this help\n"
        "  --version                 show version\n");
}

static bool parse_u64(const char *s, uint64_t *out) {
    char *end = NULL;
    unsigned long long v = strtoull(s, &end, 0);
    if (!s[0] || !end || *end != '\0') {
        return false;
    }
    *out = (uint64_t)v;
    return true;
}

/* 命令行选项与默认值（TC-422：从 link_main_run 拆出的选项载体）。 */
typedef struct {
    StrList inputs;
    StrList libs;
    StrList paths;
    StrList section_first;
    StrList keep_section;
    const char *output;
    const char *entry;
    const char *script;
    uint64_t image_base;
    uint64_t lma_base;
    uint16_t subsystem;
    const char *dynamic_linker;
    bool image_base_given;
    bool lma_base_given;
    bool subsystem_given;
    bool dynamic_linker_given;
    bool binary_output;
    bool kex_output;
    bool emit_debug;
    bool shared;          /* -shared: PE DLL or ELF64 ET_DYN shared object */
    bool pie;             /* -pie: ELF64 ET_DYN executable */
    bool reloc;           /* --reloc: PE base relocation table */
    StrList export_names; /* --export (repeatable, order-preserving) */
    const char *def_file; /* --def */
    const char *soname;   /* --soname */
    bool soname_given;
} LinkCli;

static void link_cli_init(LinkCli *o) {
    memset(o, 0, sizeof *o);
    o->image_base = 0x140000000ull;
    o->subsystem = 3;
    o->dynamic_linker = "/lib64/ld-linux-x86-64.so.2";
}

static void link_cli_free(LinkCli *o) {
    strlist_free(&o->inputs);
    strlist_free(&o->libs);
    strlist_free(&o->paths);
    strlist_free(&o->section_first);
    strlist_free(&o->keep_section);
    strlist_free(&o->export_names);
}

/* 解析命令行。返回 0 = 继续，3 = 已输出帮助/版本（调用方按成功退出），
 * 2 = 用法错误。 */
static int link_cli_parse_argv(LinkCli *o, int argc, char **argv) {
    static const OptSpec specs[] = {
        {"output", 'o', true},      {"entry", 'e', true},        {"library", 'l', true},
        {"libpath", 'L', true},     {"subsystem", 0, true},      {"image-base", 0, true},
        {"lma-base", 0, true},      {"dynamic-linker", 0, true}, {"oformat", 0, true},
        {"section-first", 0, true}, {"keep-section", 0, true},   {"emit-symtab", 'g', false},
        {"help", 'h', false},       {"version", 0, false},       {"target", 0, true},
        {"script", 'T', true},      {"shared", 0, false},        {"pie", 0, false},
        {"reloc", 0, false},        {"export", 0, true},         {"def", 0, true},
        {"soname", 0, true},
    };

    OptParser p;
    opt_parser_init(&p, argc, argv, specs, (int)(sizeof specs / sizeof specs[0]));
    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&p, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_error_c("LK009", "tatum-link", 0, "%s", r.error ? r.error : "bad option");
            return 2;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&o->inputs, r.operand);
            continue;
        }
        const char *name = r.name ? r.name : "";
        if (strcmp(name, "help") == 0) {
            usage();
            return 3;
        }
        if (strcmp(name, "version") == 0) {
            tatum_print_version(stdout, "tatum-link");
            return 3;
        }
        if (strcmp(name, "output") == 0) {
            o->output = r.arg;
        } else if (strcmp(name, "entry") == 0) {
            o->entry = r.arg;
        } else if (strcmp(name, "library") == 0) {
            strlist_add(&o->libs, r.arg);
        } else if (strcmp(name, "libpath") == 0) {
            strlist_add(&o->paths, r.arg);
        } else if (strcmp(name, "subsystem") == 0) {
            static const struct {
                const char *name;
                uint16_t code;
            } table[] = {
                {"console", 3},
                {"windows", 2},
                {"efi_application", 10},
                {"efi_boot_service_driver", 11},
                {"efi_runtime_driver", 12},
            };
            o->subsystem_given = true;
            bool found = false;
            for (size_t k = 0; k < sizeof table / sizeof table[0]; k++) {
                if (strcmp(r.arg, table[k].name) == 0) {
                    o->subsystem = table[k].code;
                    found = true;
                    break;
                }
            }
            if (!found) {
                diag_error_c("LK009", "tatum-link", 0, "unknown subsystem '%s'", r.arg);
                return 2;
            }
        } else if (strcmp(name, "image-base") == 0) {
            if (!parse_u64(r.arg, &o->image_base)) {
                diag_error_c("LK009", "tatum-link", 0, "invalid image base '%s'", r.arg);
                return 2;
            }
            o->image_base_given = true;
        } else if (strcmp(name, "lma-base") == 0) {
            if (!parse_u64(r.arg, &o->lma_base)) {
                diag_error_c("LK009", "tatum-link", 0, "invalid LMA base '%s'", r.arg);
                return 2;
            }
            o->lma_base_given = true;
        } else if (strcmp(name, "dynamic-linker") == 0) {
            o->dynamic_linker = r.arg;
            o->dynamic_linker_given = true;
        } else if (strcmp(name, "target") == 0) {
            if (strcmp(r.arg, "kex") != 0) {
                diag_error_c("LK009", "tatum-link", 0, "unknown target '%s'", r.arg);
                return 2;
            }
            o->kex_output = true;
        } else if (strcmp(name, "oformat") == 0) {
            if (strcmp(r.arg, "binary") != 0) {
                diag_error_c("LK009", "tatum-link", 0, "unknown output format '%s'", r.arg);
                return 2;
            }
            o->binary_output = true;
        } else if (strcmp(name, "section-first") == 0) {
            strlist_add(&o->section_first, r.arg);
        } else if (strcmp(name, "keep-section") == 0) {
            if (!r.arg || !r.arg[0] || strlen(r.arg) > 255) {
                diag_error_c("LK009", "tatum-link", 0, "invalid --keep-section name");
                return 2;
            }
            for (const char *p = r.arg; *p; p++) {
                unsigned char c = (unsigned char)*p;
                if (c <= ' ' || c == 0x7F) {
                    diag_error_c("LK009", "tatum-link", 0, "invalid --keep-section name '%s'",
                                 r.arg);
                    return 2;
                }
            }
            bool dup = false;
            for (size_t i = 0; i < o->keep_section.n; i++) {
                if (strcmp(o->keep_section.items[i], r.arg) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                strlist_add(&o->keep_section, r.arg);
            }
        } else if (strcmp(name, "script") == 0) {
            if (o->script) {
                diag_error_c("LK009", "tatum-link", 0, "only one -T/--script is allowed");
                return 2;
            }
            o->script = r.arg;
        } else if (strcmp(name, "emit-symtab") == 0) {
            o->emit_debug = true;
        } else if (strcmp(name, "shared") == 0) {
            o->shared = true;
        } else if (strcmp(name, "pie") == 0) {
            o->pie = true;
        } else if (strcmp(name, "reloc") == 0) {
            o->reloc = true;
        } else if (strcmp(name, "export") == 0) {
            if (!r.arg || !r.arg[0]) {
                diag_error_c("LK034", "tatum-link", 0, "invalid --export name");
                return 2;
            }
            strlist_add(&o->export_names, r.arg);
        } else if (strcmp(name, "def") == 0) {
            o->def_file = r.arg;
        } else if (strcmp(name, "soname") == 0) {
            o->soname = r.arg;
            o->soname_given = true;
        }
    }
    return 0;
}

/* GNU ld style -shared / -pie are single-dash long options (ADR-0280 D1):
 * normalise them to --shared / --pie for the common option parser. */
static int link_cli_parse(LinkCli *o, int argc, char **argv) {
    char **av = (char **)tatum_xmalloc((size_t)(argc > 0 ? argc : 1) * sizeof *av);
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "-shared") == 0) {
            av[i] = (char *)"--shared";
        } else if (strcmp(argv[i], "-pie") == 0) {
            av[i] = (char *)"--pie";
        } else {
            av[i] = argv[i];
        }
    }
    int rc = link_cli_parse_argv(o, argc, av);
    free(av);
    return rc;
}

/* 校验选项组合并补出格式相关的默认值。返回 0 = 继续，1 = 输入混合，
 * 2 = 用法错误；`*fmt_out`/`*bits_out` 来自第一个输入。 */
static int link_cli_validate(LinkCli *o, InputFmt *fmt_out, unsigned *bits_out) {
    bool usage_error = false;
    if (!o->output) {
        diag_error_c("LK009", "tatum-link", 0, "missing -o output");
        usage_error = true;
    } else if (!o->entry && !o->binary_output && !o->script && !o->shared) {
        diag_error_c("LK009", "tatum-link", 0, "missing -e entry symbol");
        usage_error = true;
    } else if (o->inputs.n == 0) {
        diag_error_c("LK001", "tatum-link", 0, "no input object files");
        usage_error = true;
    }
    if (usage_error) {
        return 2;
    }

    InputFmt fmt = sniff_format(o->inputs.items[0]);
    unsigned bits = sniff_bits(o->inputs.items[0]);
    *fmt_out = fmt;
    *bits_out = bits;
    bool mixed = false;
    for (size_t i = 1; i < o->inputs.n; i++) {
        if (sniff_format(o->inputs.items[i]) != fmt) {
            diag_error_c("LK013", "tatum-link", 0,
                         "cannot mix COFF, ELF, Mach-O and OMF object files");
            mixed = true;
            break;
        }
    }
    if (mixed) {
        return 1;
    }
    /* P30 Batch 3B gating (ADR-0280 D1): -shared / -pie / --reloc / --export /
     * --def / --soname option combinations. */
    {
        bool newopts = o->shared || o->pie || o->reloc || o->export_names.n > 0 || o->def_file ||
                       o->soname_given;
        if (newopts) {
            if (o->shared && o->pie) {
                diag_error_c("LK009", "tatum-link", 0, "-shared and -pie are mutually exclusive");
                usage_error = true;
            }
            if (fmt == FMT_MACHO || fmt == FMT_OMF || o->kex_output || o->binary_output ||
                o->script || o->keep_section.n > 0) {
                diag_error_c("LK009", "tatum-link", 0,
                             "-shared, -pie, --reloc, --export, --def and --soname are not valid "
                             "for this output format or mode");
                usage_error = true;
            }
            if (fmt == FMT_ELF && (o->reloc || o->def_file)) {
                diag_error_c("LK009", "tatum-link", 0,
                             "--reloc and --def are only valid for PE output");
                usage_error = true;
            }
            if (o->pie && !(fmt == FMT_ELF && bits == 64)) {
                diag_error_c("LK009", "tatum-link", 0, "-pie is only valid for 64-bit ELF output");
                usage_error = true;
            }
            if (fmt == FMT_COFF && o->soname_given) {
                diag_error_c("LK009", "tatum-link", 0, "--soname is only valid for ELF output");
                usage_error = true;
            }
            if (fmt == FMT_ELF && o->soname_given && !(o->shared || o->pie)) {
                diag_error_c("LK009", "tatum-link", 0,
                             "--soname requires ELF64 -shared or -pie output");
                usage_error = true;
            }
            if (o->shared && fmt == FMT_ELF && bits != 64) {
                diag_error_c("LK009", "tatum-link", 0, "-shared on ELF requires 64-bit ELF output");
                usage_error = true;
            }
            if (o->def_file && !(fmt == FMT_COFF && o->shared)) {
                diag_error_c("LK009", "tatum-link", 0, "--def requires PE -shared output");
                usage_error = true;
            }
            if (o->export_names.n > 0 && !(o->shared && (fmt == FMT_COFF || fmt == FMT_ELF))) {
                diag_error_c("LK009", "tatum-link", 0,
                             "--export requires PE -shared or ELF64 -shared output");
                usage_error = true;
            }
            if ((o->shared || o->pie || o->reloc) &&
                (o->lma_base_given || o->section_first.n > 0)) {
                diag_error_c("LK009", "tatum-link", 0,
                             "--lma-base and --section-first cannot be combined with -shared, -pie "
                             "or --reloc");
                usage_error = true;
            }
            if (o->soname_given) {
                bool bad = !o->soname || !o->soname[0] || strlen(o->soname) > 255;
                if (!bad) {
                    for (const char *sp = o->soname; *sp; sp++) {
                        unsigned char c = (unsigned char)*sp;
                        if (c <= 0x20 || c == 0x7f) {
                            bad = true;
                            break;
                        }
                    }
                }
                if (bad) {
                    diag_error_c("LK034", "tatum-link", 0, "invalid --soname '%s'",
                                 o->soname ? o->soname : "");
                    usage_error = true;
                }
            }
        }
    }
    if (o->kex_output &&
        (fmt != FMT_COFF || bits != 64 || !o->image_base_given || (o->image_base & 0xFFF) ||
         o->image_base < 0x1000 || o->image_base >= 0x0000800000000000ull || o->binary_output ||
         o->libs.n || o->paths.n || o->subsystem_given || o->lma_base_given ||
         o->dynamic_linker_given || o->emit_debug || o->section_first.n)) {
        diag_error_c(
            "LK009", "tatum-link", 0,
            "--target=kex requires AMD64 COFF, a page-aligned user image base and static options");
        return 2;
    }
    if (o->script || o->keep_section.n > 0) {
        bool fmt_allowed =
            fmt == FMT_ELF || (o->binary_output && (fmt == FMT_ELF || fmt == FMT_COFF));
        if (!fmt_allowed || o->libs.n > 0 || o->dynamic_linker_given || o->kex_output) {
            diag_error_c("LK009", "tatum-link", 0,
                         "-T/--script and --keep-section require static ELF or binary output with "
                         "ELF/COFF objects");
            usage_error = true;
        } else if (o->script && (o->emit_debug || o->lma_base_given || o->section_first.n > 0 ||
                                 o->subsystem_given)) {
            diag_error_c("LK009", "tatum-link", 0,
                         "-T/--script cannot be combined with -g, --lma-base, --section-first or "
                         "--subsystem");
            usage_error = true;
        }
    }
    if (fmt == FMT_ELF && o->subsystem_given) {
        diag_error_c("LK009", "tatum-link", 0, "--subsystem is only valid for PE output");
        usage_error = true;
    }
    if (fmt == FMT_MACHO && o->subsystem_given) {
        diag_error_c("LK009", "tatum-link", 0, "--subsystem is only valid for PE output");
        usage_error = true;
    }
    if (fmt == FMT_MACHO && o->dynamic_linker_given) {
        diag_error_c("LK009", "tatum-link", 0, "--dynamic-linker is only valid for ELF output");
        usage_error = true;
    }
    if (fmt != FMT_ELF && o->lma_base_given) {
        diag_error_c("LK009", "tatum-link", 0, "--lma-base is only valid for ELF output");
        usage_error = true;
    }
    if (fmt == FMT_ELF && o->lma_base_given && o->libs.n > 0) {
        diag_error_c("LK009", "tatum-link", 0, "--lma-base is only valid for static ELF output");
        usage_error = true;
    }
    if (o->emit_debug && fmt != FMT_ELF && fmt != FMT_COFF && fmt != FMT_MACHO) {
        diag_error_c("LK009", "tatum-link", 0,
                     "--emit-symtab is only valid for ELF, PE or Mach-O output");
        usage_error = true;
    }
    if (o->emit_debug && o->libs.n > 0 && fmt != FMT_MACHO) {
        diag_error_c("LK009", "tatum-link", 0,
                     "--emit-symtab is only valid for static ELF or PE output");
        usage_error = true;
    }
    if (o->emit_debug && o->binary_output) {
        diag_error_c("LK009", "tatum-link", 0, "--emit-symtab is not valid with --oformat=binary");
        usage_error = true;
    }
    if (fmt == FMT_OMF) {
        if (o->dynamic_linker_given ||
            (bits == 16 && (o->subsystem_given || o->image_base_given))) {
            diag_error_c("LK009", "tatum-link", 0,
                         "OMF output does not accept --subsystem, "
                         "--dynamic-linker or --image-base");
            usage_error = true;
        } else if (bits == 32 && has_com_suffix(o->output)) {
            diag_error_c("LK009", "tatum-link", 0, ".com output is only valid for 16-bit OMF");
            usage_error = true;
        }
    }
    if (!usage_error && !o->binary_output && o->section_first.n > 0) {
        diag_error_c("LK009", "tatum-link", 0,
                     "--section-first is only valid for --oformat=binary");
        usage_error = true;
    }
    if (!usage_error && o->binary_output && (fmt == FMT_MACHO || fmt == FMT_OMF)) {
        diag_error_c("LK009", "tatum-link", 0,
                     "--oformat=binary accepts only ELF and COFF objects");
        usage_error = true;
    }
    if (!usage_error && o->binary_output && o->libs.n > 0) {
        diag_error_c("LK009", "tatum-link", 0, "--oformat=binary does not accept -l libraries");
        usage_error = true;
    }
    if (!usage_error && o->binary_output && o->dynamic_linker_given) {
        diag_error_c("LK009", "tatum-link", 0, "--oformat=binary does not accept --dynamic-linker");
        usage_error = true;
    }
    if (!usage_error && o->binary_output && o->subsystem_given) {
        diag_error_c("LK009", "tatum-link", 0, "--oformat=binary does not accept --subsystem");
        usage_error = true;
    }
    if (!usage_error && o->binary_output && o->lma_base_given) {
        diag_error_c("LK009", "tatum-link", 0, "--oformat=binary does not accept --lma-base");
        usage_error = true;
    }
    if (!usage_error && !o->image_base_given) {
        if (o->binary_output) {
            o->image_base = 0;
        } else if (fmt == FMT_ELF && (o->shared || o->pie)) {
            o->image_base = 0; /* ADR-0280 D4: load-address-relative ET_DYN */
        } else if (fmt == FMT_COFF) {
            o->image_base = bits == 32 ? 0x400000 : 0x140000000ull;
        } else if (fmt == FMT_ELF) {
            o->image_base = bits == 32 ? 0x08048000 : 0x400000;
        } else if (fmt == FMT_OMF) {
            o->image_base = 0x400000;
        } else {
            o->image_base = bits == 32 ? 0x1000 : 0x100000000ull;
        }
    }
    if (!usage_error && !o->binary_output && fmt == FMT_ELF && bits == 32 &&
        !o->dynamic_linker_given) {
        o->dynamic_linker = "/lib/ld-linux.so.2";
    }
    if (!usage_error && !o->binary_output && (fmt == FMT_COFF || fmt == FMT_OMF) && bits == 32 &&
        o->image_base > 0xFFFFFFFFull) {
        diag_error_c("LK009", "tatum-link", 0, "PE32 image base must fit in 32 bits");
        usage_error = true;
    }
    if (!usage_error && !o->binary_output && fmt == FMT_ELF && (o->image_base & 0xFFF) != 0) {
        diag_error_c("LK009", "tatum-link", 0, "ELF image base must be 4 KiB aligned");
        usage_error = true;
    }
    if (!usage_error && fmt == FMT_MACHO &&
        ((o->image_base & 0xFFF) != 0 || o->image_base < 0x1000)) {
        diag_error_c("LK009", "tatum-link", 0,
                     "Mach-O image base must be nonzero and 4 KiB aligned");
        usage_error = true;
    }
    return usage_error ? 2 : 0;
}

/* 按选项初始化 LinkImage（LMA、调试节、--section-first、--keep-section 与 -T）。 */
static bool link_prepare_image(LinkCli *o, LinkImage *img, InputFmt fmt) {
    link_image_init(img, o->image_base);
    if (o->shared) {
        if (fmt == FMT_COFF) {
            img->pe_shared = true;
            img->pe_reloc = true; /* -shared implies --reloc for PE (ADR-0280 D1) */
        } else if (fmt == FMT_ELF) {
            img->elf_shared = true;
        }
    }
    if (o->pie) {
        img->elf_pie = true;
    }
    if (o->reloc) {
        img->pe_reloc = true;
    }
    if (img->elf_shared || img->elf_pie) {
        if (o->soname) {
            img->soname = str_dup(o->soname);
        } else if (img->elf_shared) {
            img->soname = str_dup(base_name(o->output));
        }
    }
    if (img->pe_shared) {
        const char *bn = base_name(o->output);
        img->pe_dll_name = has_dll_suffix(bn) ? str_dup(bn) : join3(bn, ".dll", "");
    }
    for (size_t i = 0; i < o->export_names.n; i++) {
        if (!link_export_add(img, o->export_names.items[i], o->export_names.items[i], 0)) {
            return false;
        }
    }
    if (o->def_file) {
        if (!link_export_load_def(img, o->def_file)) {
            return false;
        }
    }
    if (o->lma_base_given) {
        img->lma_base = o->lma_base;
        img->has_lma = true;
    }
    if (o->emit_debug) {
        img->emit_debug = true;
    }
    if (o->binary_output && o->section_first.n > 0) {
        img->n_section_first = o->section_first.n;
        img->section_first =
            (char **)tatum_xmalloc(o->section_first.n * sizeof *img->section_first);
        for (size_t i = 0; i < o->section_first.n; i++) {
            img->section_first[i] = str_dup(o->section_first.items[i]);
        }
    }
    for (size_t i = 0; i < o->keep_section.n; i++) {
        if (!link_keep_section_add(img, o->keep_section.items[i])) {
            return false;
        }
    }
    if (o->script) {
        if (!link_script_load(o->script, img)) {
            return false;
        }
        if (!link_script_precreate(img)) {
            return false;
        }
    }
    return true;
}

/* -T 下静态 ELF 必须有 -e 或脚本 ENTRY（ADR-0279 D1）。 */
static bool link_script_entry_check(const LinkCli *o, const LinkImage *img) {
    if (o->script && !o->binary_output && !o->entry && !link_script_has_entry(img->script)) {
        diag_error_c("LK009", "tatum-link", 0,
                     "-T requires -e or ENTRY() in the linker script for ELF output");
        return false;
    }
    return true;
}

/* --oformat=binary + ELF 输入。 */
static bool link_run_bin_elf(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_elf_load_file(o->inputs.items[i], img);
    }
    if (ok) {
        ok = link_elf_imports_resolve(img, NULL, 0);
    }
    if (ok) {
        ok = link_bin_layout(img, o->entry);
    }
    if (ok) {
        ok = link_elf_relocs_apply(img);
    }
    if (ok) {
        ok = link_bin_write_file(img, o->output);
    }
    return ok;
}

/* --oformat=binary + COFF 输入。 */
static bool link_run_bin_coff(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_coff_load_file(o->inputs.items[i], img);
    }
    if (ok) {
        ok = link_coff_flush(img);
    }
    if (ok) {
        ok = link_imports_resolve(img, NULL, 0);
    }
    if (ok) {
        ok = link_bin_layout(img, o->entry);
    }
    if (ok) {
        ok = link_relocs_apply(img);
    }
    if (ok) {
        ok = link_bin_write_file(img, o->output);
    }
    return ok;
}

/* 32 位 OMF 输入 → PE32。 */
static bool link_run_omf32(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_omf_load_file(o->inputs.items[i], img);
    }
    LinkLib *olibs = NULL;
    size_t n_olibs = 0;
    LinkDll *dlls = NULL;
    size_t n_dlls = 0;
    if (ok && o->libs.n > 0) {
        olibs = (LinkLib *)tatum_xmalloc(o->libs.n * sizeof *olibs);
        memset(olibs, 0, o->libs.n * sizeof *olibs);
        dlls = (LinkDll *)tatum_xmalloc(o->libs.n * sizeof *dlls);
        memset(dlls, 0, o->libs.n * sizeof *dlls);
        for (size_t i = 0; ok && i < o->libs.n; i++) {
            if (has_dll_suffix(o->libs.items[i])) {
                char *path = resolve_dll(&o->paths, o->libs.items[i]);
                if (!path) {
                    diag_error_c("LK006", o->libs.items[i], 0, "cannot find import DLL");
                    ok = false;
                    break;
                }
                const char *bn = base_name(path);
                char *dllname = str_dup(bn);
                if (!has_dll_suffix(dllname)) {
                    char *with = join3(dllname, ".dll", "");
                    free(dllname);
                    dllname = with;
                }
                ok = link_dll_load_file(path, dllname, &dlls[n_dlls]);
                free(dllname);
                free(path);
                if (ok) {
                    n_dlls++;
                } else {
                    link_dll_free(&dlls[n_dlls]);
                }
            } else {
                char *path = resolve_omf_lib(&o->paths, o->libs.items[i]);
                if (!path) {
                    diag_error_c("LK029", o->libs.items[i], 0, "cannot find static library");
                    ok = false;
                    break;
                }
                ok = link_lib_load_file(path, &olibs[n_olibs]);
                free(path);
                if (ok) {
                    n_olibs++;
                } else {
                    link_lib_free(&olibs[n_olibs]);
                }
            }
        }
    }
    if (ok) {
        ok = link_lib_resolve_omf(img, olibs, n_olibs);
    }
    if (ok) {
        ok = link_omf32_alloc_commons(img, "tatum-link");
    }
    if (ok) {
        ok = link_imports_resolve(img, dlls, n_dlls);
    }
    if (ok) {
        ok = link_layout(img, o->entry);
    }
    if (ok) {
        ok = link_import_fixup(img);
    }
    if (ok) {
        ok = link_relocs_apply(img);
    }
    if (ok) {
        ok = link_pe_write_file(img, o->subsystem, o->output);
    }
    for (size_t i = 0; i < n_olibs; i++) {
        link_lib_free(&olibs[i]);
    }
    free(olibs);
    for (size_t i = 0; i < n_dlls; i++) {
        link_dll_free(&dlls[i]);
    }
    free(dlls);
    return ok;
}

/* 16 位 OMF 输入 → MZ EXE / .COM。 */
static bool link_run_omf16(LinkCli *o, LinkImage *img) {
    bool ok = true;
    bool com = has_com_suffix(o->output);
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_omf_load_file(o->inputs.items[i], img);
    }
    LinkLib *olibs = NULL;
    size_t n_olibs = 0;
    if (ok && o->libs.n > 0) {
        olibs = (LinkLib *)tatum_xmalloc(o->libs.n * sizeof *olibs);
        memset(olibs, 0, o->libs.n * sizeof *olibs);
        for (size_t i = 0; ok && i < o->libs.n; i++) {
            char *path = resolve_omf_lib(&o->paths, o->libs.items[i]);
            if (!path) {
                diag_error_c("LK029", o->libs.items[i], 0, "cannot find static library");
                ok = false;
                break;
            }
            ok = link_lib_load_file(path, &olibs[n_olibs]);
            free(path);
            if (ok) {
                n_olibs++;
            } else {
                link_lib_free(&olibs[n_olibs]);
            }
        }
    }
    if (ok) {
        ok = link_lib_resolve_omf(img, olibs, n_olibs);
    }
    if (ok) {
        ok = link_omf_layout(img, o->entry, com);
    }
    if (ok) {
        ok = link_omf_relocs_apply(img, com);
    }
    if (ok) {
        ok = link_mz_write_file(img, com, o->output);
    }
    for (size_t i = 0; i < n_olibs; i++) {
        link_lib_free(&olibs[i]);
    }
    free(olibs);
    return ok;
}

/* ELF 输入 → ELF 可执行文件。 */
static bool link_run_elf(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_elf_load_file(o->inputs.items[i], img);
    }
    LinkElfLib *elibs = NULL;
    size_t n_elibs = 0;
    LinkLib *alibs = NULL;
    size_t n_alibs = 0;
    if (ok && o->libs.n > 0) {
        elibs = (LinkElfLib *)tatum_xmalloc(o->libs.n * sizeof *elibs);
        memset(elibs, 0, o->libs.n * sizeof *elibs);
        alibs = (LinkLib *)tatum_xmalloc(o->libs.n * sizeof *alibs);
        memset(alibs, 0, o->libs.n * sizeof *alibs);
        for (size_t i = 0; ok && i < o->libs.n; i++) {
            char *path = resolve_elf_lib(&o->paths, o->libs.items[i], img->bits);
            if (path) {
                const char *bn = base_name(path);
                ok = link_elf_lib_load_file(path, bn, &elibs[n_elibs]);
                free(path);
                if (ok) {
                    n_elibs++;
                } else {
                    link_elf_lib_free(&elibs[n_elibs]);
                }
                continue;
            }
            char *apath = (img->bits == 64 || img->bits == 32)
                              ? resolve_elf_archive(&o->paths, o->libs.items[i])
                              : NULL;
            if (apath) {
                ok = link_lib_load_file(apath, &alibs[n_alibs]);
                free(apath);
                if (ok) {
                    n_alibs++;
                } else {
                    link_lib_free(&alibs[n_alibs]);
                }
                continue;
            }
            diag_error_c("LK014", o->libs.items[i], 0,
                         "cannot find shared object or static archive");
            ok = false;
            break;
        }
    }
    if (ok) {
        ok = link_lib_resolve_elf(img, alibs, n_alibs);
    }
    if (ok) {
        ok = link_elf_imports_resolve(img, elibs, n_elibs);
    }
    if (ok) {
        ok = link_elf_layout(img, o->entry, o->dynamic_linker);
    }
    if (ok) {
        ok = link_elf_fixup(img);
    }
    if (ok) {
        ok = link_elf_relocs_apply(img);
    }
    if (ok) {
        ok = link_elf_write_file(img, o->output);
    }
    for (size_t i = 0; i < n_elibs; i++) {
        link_elf_lib_free(&elibs[i]);
    }
    free(elibs);
    for (size_t i = 0; i < n_alibs; i++) {
        link_lib_free(&alibs[i]);
    }
    free(alibs);
    return ok;
}

/* Mach-O 输入 → Mach-O 可执行文件。 */
static bool link_run_macho(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_macho_load_file(o->inputs.items[i], img);
    }
    LinkMachLib *mlibs = NULL;
    size_t n_mlibs = 0;
    if (ok && o->libs.n > 0) {
        mlibs = (LinkMachLib *)tatum_xmalloc(o->libs.n * sizeof *mlibs);
        memset(mlibs, 0, o->libs.n * sizeof *mlibs);
        for (size_t i = 0; ok && i < o->libs.n; i++) {
            char *path = resolve_macho_lib(&o->paths, o->libs.items[i]);
            if (!path) {
                diag_error_c("LK019", o->libs.items[i], 0, "cannot find dynamic library");
                ok = false;
                break;
            }
            ok = link_macho_lib_load_file(path, path, &mlibs[n_mlibs]);
            free(path);
            if (ok) {
                n_mlibs++;
            } else {
                link_macho_lib_free(&mlibs[n_mlibs]);
            }
        }
    }
    if (ok) {
        ok = link_macho_imports_resolve(img, mlibs, n_mlibs);
    }
    if (ok) {
        ok = link_macho_layout(img, o->entry);
    }
    if (ok) {
        ok = link_macho_fixup(img);
    }
    if (ok) {
        ok = link_macho_relocs_apply(img);
    }
    if (ok) {
        ok = link_macho_write_file(img, o->output);
    }
    for (size_t i = 0; i < n_mlibs; i++) {
        link_macho_lib_free(&mlibs[i]);
    }
    free(mlibs);
    return ok;
}

/* COFF 输入 → PE。 */
static bool link_run_pe(LinkCli *o, LinkImage *img) {
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = link_coff_load_file(o->inputs.items[i], img);
    }
    if (ok) {
        ok = link_coff_flush(img);
    }

    LinkLib *clibs = NULL;
    size_t n_clibs = 0;
    LinkDll *dlls = NULL;
    size_t n_dlls = 0;
    if (ok && o->libs.n > 0) {
        clibs = (LinkLib *)tatum_xmalloc(o->libs.n * sizeof *clibs);
        memset(clibs, 0, o->libs.n * sizeof *clibs);
        dlls = (LinkDll *)tatum_xmalloc(o->libs.n * sizeof *dlls);
        memset(dlls, 0, o->libs.n * sizeof *dlls);
        for (size_t i = 0; ok && i < o->libs.n; i++) {
            char *libpath = has_dll_suffix(o->libs.items[i])
                                ? NULL
                                : resolve_omf_lib(&o->paths, o->libs.items[i]);
            if (libpath) {
                ok = link_lib_load_file(libpath, &clibs[n_clibs]);
                free(libpath);
                if (ok) {
                    n_clibs++;
                } else {
                    link_lib_free(&clibs[n_clibs]);
                }
                continue;
            }
            if (has_lib_suffix(o->libs.items[i])) {
                diag_error_c("LK029", o->libs.items[i], 0, "cannot find static library");
                ok = false;
                break;
            }
            char *path = resolve_dll(&o->paths, o->libs.items[i]);
            if (!path) {
                diag_error_c("LK006", o->libs.items[i], 0, "cannot find import DLL");
                ok = false;
                break;
            }
            const char *bn = base_name(path);
            char *dllname = str_dup(bn);
            if (!has_dll_suffix(dllname)) {
                char *with = join3(dllname, ".dll", "");
                free(dllname);
                dllname = with;
            }
            ok = link_dll_load_file(path, dllname, &dlls[n_dlls]);
            free(dllname);
            free(path);
            if (ok) {
                n_dlls++;
            } else {
                link_dll_free(&dlls[n_dlls]);
            }
        }
    }

    if (ok) {
        ok = link_lib_resolve_coff(img, clibs, n_clibs);
    }
    if (ok) {
        ok = link_imports_resolve(img, dlls, n_dlls);
    }
    if (ok) {
        ok = link_layout(img, o->entry);
    }
    if (ok) {
        ok = link_import_fixup(img);
    }
    if (ok) {
        ok = link_relocs_apply(img);
    }
    if (ok) {
        ok = link_pe_write_file(img, o->subsystem, o->output);
    }
    for (size_t i = 0; i < n_clibs; i++) {
        link_lib_free(&clibs[i]);
    }
    free(clibs);
    for (size_t i = 0; i < n_dlls; i++) {
        link_dll_free(&dlls[i]);
    }
    free(dlls);
    return ok;
}

/* Declarative linker script pipeline (ADR-0279 D6/D7). */
static bool link_run_script(LinkCli *o, LinkImage *img, InputFmt fmt) {
    bool coff = fmt == FMT_COFF;
    bool ok = true;
    for (size_t i = 0; ok && i < o->inputs.n; i++) {
        ok = coff ? link_coff_load_file(o->inputs.items[i], img)
                  : link_elf_load_file(o->inputs.items[i], img);
    }
    if (ok && coff) {
        ok = link_coff_flush(img);
    }
    if (ok) {
        if (o->binary_output) {
            ok = link_script_bin_layout(img, o->entry);
        } else {
            ok = link_script_layout(img, o->entry);
        }
    }
    if (ok) {
        ok = link_tatum_merge(img);
        if (ok) {
            link_synth_resolve(img);
        }
    }
    if (ok) {
        ok = coff ? link_imports_resolve(img, NULL, 0) : link_elf_imports_resolve(img, NULL, 0);
    }
    if (ok) {
        ok = coff ? link_relocs_apply(img) : link_elf_relocs_apply(img);
    }
    if (ok) {
        ok = o->binary_output ? link_bin_write_file(img, o->output)
                              : link_elf_write_file(img, o->output);
    }
    return ok;
}

/* 按输入格式分发到对应的链接流水线。 */
static bool link_dispatch(LinkCli *o, LinkImage *img, InputFmt fmt, unsigned bits) {
    if (img->script_mode) {
        return link_run_script(o, img, fmt);
    }
    if (o->kex_output) {
        bool ok = true;
        img->kex = true;
        for (size_t i = 0; ok && i < o->inputs.n; i++) {
            ok = link_coff_load_file(o->inputs.items[i], img);
        }
        if (ok) {
            ok = link_coff_flush(img);
        }
        LinkKexLayout layout;
        memset(&layout, 0, sizeof layout);
        if (ok) {
            ok = link_kex_layout(img, o->entry, &layout);
        }
        if (ok) {
            ok = link_relocs_apply(img);
        }
        if (ok) {
            ok = link_kex_write_file(img, &layout, o->output);
        }
        return ok;
    }
    if (o->binary_output && fmt == FMT_ELF) {
        return link_run_bin_elf(o, img);
    }
    if (o->binary_output) {
        return link_run_bin_coff(o, img);
    }
    if (fmt == FMT_OMF && bits == 32) {
        return link_run_omf32(o, img);
    }
    if (fmt == FMT_OMF) {
        return link_run_omf16(o, img);
    }
    if (fmt == FMT_ELF) {
        return link_run_elf(o, img);
    }
    if (fmt == FMT_MACHO) {
        return link_run_macho(o, img);
    }
    return link_run_pe(o, img);
}

static int link_main_run(int argc, char **argv) {
    Diag d;
    diag_init(&d, NULL, NULL);
    Diag *prev = diag_bind(&d);

    LinkCli o;
    link_cli_init(&o);
    int rc = link_cli_parse(&o, argc, argv);
    InputFmt fmt = FMT_COFF;
    unsigned bits = 0;
    if (rc == 0) {
        rc = link_cli_validate(&o, &fmt, &bits);
    }
    if (rc == 0) {
        LinkImage img;
        if (!link_prepare_image(&o, &img, fmt)) {
            rc = (diag_error_count() > 0) ? 1 : 2;
        } else if (!link_script_entry_check(&o, &img)) {
            rc = 2;
            link_image_free(&img);
        } else {
            bool ok = link_dispatch(&o, &img, fmt, bits);
            link_image_free(&img);
            rc = ok ? 0 : 1;
        }
    } else if (rc == 3) {
        /* 帮助/版本已打印：按成功退出。 */
        rc = 0;
    }

    link_cli_free(&o);
    if (rc == 0 && diag_error_count() > 0) {
        rc = 1;
    }
    diag_unbind(prev);
    return rc;
}

int main(int argc, char **argv) {
    int n = 0;
    char **av = tatum_argv_utf8(argc, argv, &n);
    int rc = link_main_run(n, av);
    tatum_argv_free(av);
    return rc;
}
