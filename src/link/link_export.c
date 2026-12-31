/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_export.c: export list and .def subset parser plus the PE
 * IMAGE_EXPORT_DIRECTORY (.edata) builder (ADR-0280 D1/D3, TC-464).
 *
 * The export list is filled before the pipeline runs: --export adds named
 * exports and --def adds PE DLL exports from the MSVC .def subset. Ordinal
 * assignment, duplicate checks and symbol resolution happen in
 * link_export_finalize() (PE only) once all inputs are loaded. */

static bool export_name_valid(const char *s) {
    if (!s || !s[0] || strlen(s) > 255) {
        return false;
    }
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c == 0x7f) {
            return false;
        }
    }
    return true;
}

bool link_export_add(LinkImage *img, const char *name, const char *internal, uint32_t ordinal) {
    if (!export_name_valid(name)) {
        diag_error_c("LK034", "tatum-link", 0, "invalid export name '%s'", name ? name : "");
        return false;
    }
    if (!export_name_valid(internal)) {
        diag_error_c("LK034", "tatum-link", 0, "invalid export symbol '%s'",
                     internal ? internal : "");
        return false;
    }
    if (ordinal > 65535) {
        diag_error_c("LK034", "tatum-link", 0, "invalid export ordinal %u", (unsigned)ordinal);
        return false;
    }
    for (size_t i = 0; i < img->n_exports; i++) {
        if (strcmp(img->exports[i].name, name) == 0) {
            diag_error_c("LK034", "tatum-link", 0, "duplicate export name '%s'", name);
            return false;
        }
        if (ordinal != 0 && img->exports[i].ordinal == ordinal) {
            diag_error_c("LK034", "tatum-link", 0, "duplicate export ordinal %u",
                         (unsigned)ordinal);
            return false;
        }
    }
    if (img->n_exports == img->cap_exports) {
        size_t cap = img->cap_exports ? img->cap_exports * 2 : 8;
        img->exports = (LinkExport *)tatum_xrealloc(img->exports, cap * sizeof *img->exports);
        img->cap_exports = cap;
    }
    LinkExport *e = &img->exports[img->n_exports++];
    e->name = str_dup(name);
    e->internal = str_dup(internal);
    e->ordinal = ordinal;
    return true;
}

/* Is `name` present in the export list (the ELF64 --export filter)? */
bool link_export_name_in_list(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_exports; i++) {
        if (strcmp(img->exports[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* Is `name` exported under this exact name? Used by the ELF64 writer. */
bool link_export_is_named(const LinkImage *img, const char *name) {
    return link_export_name_in_list(img, name);
}

static bool ieq(const char *a, const char *b) {
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static char *trim_ws(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
    return s;
}

static bool parse_u32_dec(const char *s, uint32_t *out) {
    if (!s || !*s) {
        return false;
    }
    uint64_t v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        v = v * 10 + (uint64_t)(*p - '0');
        if (v > 0xFFFFFFFFull) {
            return false;
        }
    }
    *out = (uint32_t)v;
    return true;
}

/* Parse one export entry line of the .def subset (after EXPORTS):
 *   name[=internal][ @ordinal][ DATA]
 * Tokens are whitespace-separated. A forwarded export (an internal name
 * containing '.') reports LK034. */
static bool def_parse_export(LinkImage *img, const char *path, int lineno, char **tok, int ntok) {
    if (ntok < 1) {
        return true;
    }
    char *spec = tok[0];
    char *eq = strchr(spec, '=');
    char *name = spec;
    char *internal = spec;
    if (eq) {
        *eq = '\0';
        internal = eq + 1;
        if (!internal[0]) {
            diag_error_c("LK034", path, lineno, "malformed .def export entry");
            return false;
        }
    }
    if (strchr(internal, '.') != NULL) {
        diag_error_c("LK034", path, lineno, "forwarded export '%s' is not supported", spec);
        return false;
    }
    uint32_t ordinal = 0;
    for (int i = 1; i < ntok; i++) {
        if (tok[i][0] == '@') {
            uint32_t v = 0;
            if (ordinal != 0 || !parse_u32_dec(tok[i] + 1, &v) || v < 1 || v > 65535) {
                diag_error_c("LK034", path, lineno, "invalid export ordinal '%s'", tok[i]);
                return false;
            }
            ordinal = v;
        } else if (ieq(tok[i], "DATA")) {
            /* accepted and ignored: every export is a data-or-code RVA */
        } else {
            diag_error_c("LK034", path, lineno, "unexpected token '%s' in .def export entry",
                         tok[i]);
            return false;
        }
    }
    if (!link_export_add(img, name, internal, ordinal)) {
        return false;
    }
    return true;
}

bool link_export_load_def(LinkImage *img, const char *path) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK034", path ? path : "tatum-link", 0, "cannot open .def file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK034", path ? path : "tatum-link", 0, "cannot read .def file");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || sz > 16 * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK034", path ? path : "tatum-link", 0, "cannot read .def file");
        return false;
    }
    char *text = (char *)tatum_xmalloc((size_t)sz + 1);
    size_t got = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[got] = '\0';

    bool in_exports = false;
    bool ok = true;
    int lineno = 0;
    char *p = text;
    while (ok && p <= text + got) {
        char *line = p;
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = '\0';
            p = nl + 1;
        } else {
            p = text + got + 1;
        }
        lineno++;
        char *semi = strchr(line, ';');
        if (semi) {
            *semi = '\0';
        }
        char *s = trim_ws(line);
        if (!s[0]) {
            continue;
        }
        char *tok[8];
        int ntok = 0;
        for (char *q = strtok(s, " \t\r\n"); q && ntok < 8; q = strtok(NULL, " \t\r\n")) {
            tok[ntok++] = q;
        }
        if (!in_exports) {
            if (ieq(tok[0], "LIBRARY")) {
                continue; /* accepted and ignored for the DLL name */
            }
            if (ieq(tok[0], "EXPORTS")) {
                in_exports = true;
                if (ntok > 1) {
                    ok = def_parse_export(img, path, lineno, tok + 1, ntok - 1);
                }
                continue;
            }
            diag_error_c("LK034", path, lineno, "malformed .def line '%s'", tok[0]);
            ok = false;
            break;
        }
        ok = def_parse_export(img, path, lineno, tok, ntok);
    }
    free(text);
    return ok;
}

/* Assign the lowest unused ordinal starting at 1 to unassigned exports and
 * resolve every internal symbol (undefined -> LK010). */
bool link_export_finalize(LinkImage *img) {
    if (img->exports_finalized) {
        return true;
    }
    for (size_t i = 0; i < img->n_exports; i++) {
        if (img->exports[i].ordinal == 0) {
            uint32_t cand = 1;
            for (;;) {
                bool used = false;
                for (size_t j = 0; j < img->n_exports; j++) {
                    if (img->exports[j].ordinal == cand) {
                        used = true;
                        break;
                    }
                }
                if (!used) {
                    break;
                }
                cand++;
            }
            img->exports[i].ordinal = cand;
        }
    }
    for (size_t i = 0; i < img->n_exports; i++) {
        int si = link_sym_find(img, img->exports[i].internal);
        if (si < 0 || (img->syms[si].sec < 0 && img->syms[si].sec != -2)) {
            diag_error_c("LK010", "tatum-link", 0, "exported symbol '%s' is not defined",
                         img->exports[i].internal);
            return false;
        }
    }
    img->exports_finalized = true;
    return true;
}

static int cmp_edata_name(const void *a, const void *b) {
    const LinkExport *const *x = (const LinkExport *const *)a;
    const LinkExport *const *y = (const LinkExport *const *)b;
    return strcmp((*x)->name, (*y)->name);
}

static bool export_target_rva(const LinkImage *img, const LinkExport *e, uint32_t *out) {
    int si = link_sym_find(img, e->internal);
    if (si < 0) {
        return false;
    }
    const LinkSym *sym = &img->syms[si];
    uint64_t v;
    if (sym->sec == -2) {
        v = sym->off;
    } else if (sym->sec >= 0) {
        v = (uint64_t)img->secs[sym->sec].rva + sym->off;
    } else {
        return false;
    }
    if (v > 0xFFFFFFFFull) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

/* Build the .edata section: IMAGE_EXPORT_DIRECTORY (40 bytes) followed by
 * EAT, ENPT, EORDT and the DLL/export name strings (ADR-0280 D3). The
 * section's rva must already be assigned by the layout pass. */
bool link_pe_edata_build(LinkImage *img) {
    int idx = -1;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".edata") == 0) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        diag_error_c("LK008", "tatum-link", 0, "missing .edata section");
        return false;
    }
    LinkOutSection *s = &img->secs[idx];
    uint32_t rva = s->rva;
    size_t n = img->n_exports;

    uint32_t base = 1;
    uint32_t max_ord = 0;
    if (n > 0) {
        base = img->exports[0].ordinal;
        for (size_t i = 1; i < n; i++) {
            if (img->exports[i].ordinal < base) {
                base = img->exports[i].ordinal;
            }
        }
        for (size_t i = 0; i < n; i++) {
            if (img->exports[i].ordinal > max_ord) {
                max_ord = img->exports[i].ordinal;
            }
        }
    }
    size_t n_slots = n > 0 ? (size_t)(max_ord - base) + 1 : 0;
    const char *dll = img->pe_dll_name ? img->pe_dll_name : "tatum.dll";
    size_t dll_len = strlen(dll) + 1;

    const LinkExport **sorted = NULL;
    if (n > 0) {
        sorted = (const LinkExport **)tatum_xmalloc(n * sizeof *sorted);
        for (size_t i = 0; i < n; i++) {
            sorted[i] = &img->exports[i];
        }
        qsort(sorted, n, sizeof *sorted, cmp_edata_name);
    }

    size_t off_dir = 0;
    size_t off_eat = 40;
    size_t off_enpt = off_eat + n_slots * 4;
    size_t off_eordt = off_enpt + n * 4;
    size_t off_str = off_eordt + n * 2;
    size_t off_dll = off_str;
    size_t off_names = off_dll + dll_len;
    size_t total = off_names;
    for (size_t i = 0; i < n; i++) {
        total += strlen(sorted[i]->name) + 1;
    }

    uint8_t *buf = (uint8_t *)tatum_xmalloc(total ? total : 1);
    memset(buf, 0, total ? total : 1);

    /* IMAGE_EXPORT_DIRECTORY (40 bytes). */
    link_wr32(buf + off_dir + 0, 0);                          /* Characteristics */
    link_wr32(buf + off_dir + 4, 0);                          /* TimeDateStamp */
    link_wr16(buf + off_dir + 8, 0);                          /* MajorVersion */
    link_wr16(buf + off_dir + 10, 0);                         /* MinorVersion */
    link_wr32(buf + off_dir + 12, rva + (uint32_t)off_dll);   /* Name */
    link_wr32(buf + off_dir + 16, base);                      /* Base */
    link_wr32(buf + off_dir + 20, (uint32_t)n_slots);         /* NumberOfFunctions */
    link_wr32(buf + off_dir + 24, (uint32_t)n);               /* NumberOfNames */
    link_wr32(buf + off_dir + 28, rva + (uint32_t)off_eat);   /* AddressOfFunctions */
    link_wr32(buf + off_dir + 32, rva + (uint32_t)off_enpt);  /* AddressOfNames */
    link_wr32(buf + off_dir + 36, rva + (uint32_t)off_eordt); /* AddressOfNameOrdinals */

    for (size_t i = 0; i < n; i++) {
        uint32_t target = 0;
        if (!export_target_rva(img, &img->exports[i], &target)) {
            free(buf);
            free(sorted);
            diag_error_c("LK034", "tatum-link", 0, "export '%s' has no usable address",
                         img->exports[i].name);
            return false;
        }
        size_t slot = (size_t)(img->exports[i].ordinal - base);
        link_wr32(buf + off_eat + slot * 4, target);
    }
    size_t cur = off_names;
    for (size_t i = 0; i < n; i++) {
        link_wr32(buf + off_enpt + i * 4, rva + (uint32_t)cur);
        link_wr16(buf + off_eordt + i * 2, (uint16_t)(sorted[i]->ordinal - base));
        size_t len = strlen(sorted[i]->name) + 1;
        memcpy(buf + cur, sorted[i]->name, len);
        cur += len;
    }
    memcpy(buf + off_dll, dll, dll_len);

    free(sorted);
    free(s->data);
    s->data = buf;
    s->size = total;
    return true;
}
