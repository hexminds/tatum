/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "nm_internal.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* nm_omf.c: 16/32-bit OMF .obj symbol listing (ADR-0283 D8). */

#define OMF_THEADR 0x80u
#define OMF_EXTDEF 0x8Cu
#define OMF_MODEND 0x8Au
#define OMF_MODEND32 0x8Bu
#define OMF_PUBDEF 0x90u
#define OMF_PUBDEF32 0x91u
#define OMF_LNAMES 0x96u
#define OMF_SEGDEF 0x98u
#define OMF_SEGDEF32 0x99u
#define OMF_COMDEF 0xB0u

typedef struct {
    char **names;
    size_t n, cap;
} OmfNames;

typedef struct {
    char *name;
    char letter;
} OmfSeg;

static bool omf_ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static bool omf_need(size_t pos, size_t n, size_t want) { return pos <= n && want <= n - pos; }

static bool omf_get_index(const uint8_t *p, size_t n, size_t *pos, unsigned *v) {
    return objfmt_omf_get_index(p, n, pos, v) == OBJFMT_OK;
}

static char *omf_get_name(const uint8_t *p, size_t n, size_t *pos) {
    if (!omf_need(*pos, n, 1)) {
        return NULL;
    }
    size_t l = p[(*pos)++];
    if (!omf_need(*pos, n, l)) {
        return NULL;
    }
    char *s = str_dup_n((const char *)p + *pos, l);
    *pos += l;
    return s;
}

static const char *omf_lname(const OmfNames *ln, unsigned idx) {
    if (idx == 0) {
        return "";
    }
    if (idx > ln->n) {
        return NULL;
    }
    return ln->names[idx - 1];
}

static void omf_names_push(OmfNames *ln, char *s) {
    if (ln->n == ln->cap) {
        size_t cap = ln->cap ? ln->cap * 2 : 16;
        ln->names = (char **)tatum_xrealloc(ln->names, cap * sizeof *ln->names);
        ln->cap = cap;
    }
    ln->names[ln->n++] = s;
}

static char omf_seg_letter(const char *name, const char *cls) {
    if (omf_ci_eq(cls, "CODE")) {
        return 'T';
    }
    if (omf_ci_eq(cls, "BSS") || omf_ci_eq(cls, "STACK")) {
        return 'B';
    }
    if (omf_ci_eq(cls, "CONST")) {
        return 'R';
    }
    const char *n = name[0] == '.' ? name + 1 : name;
    if (omf_ci_eq(n, "text") || omf_ci_eq(n, "code")) {
        return 'T';
    }
    if (omf_ci_eq(n, "rdata") || omf_ci_eq(n, "rodata") || omf_ci_eq(n, "const")) {
        return 'R';
    }
    if (omf_ci_eq(n, "bss")) {
        return 'B';
    }
    return 'D';
}

static bool omf_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                         const char *header) {
    OmfNames lnames = {0};
    OmfSeg *segs = NULL;
    size_t n_segs = 0, cap_segs = 0;
    NmSym *syms = NULL;
    size_t n_syms = 0, cap_syms = 0;
    char **owned = NULL;
    size_t n_owned = 0, cap_owned = 0;
    bool seen_header = false, seen_modend = false, any32 = false;
    bool ok = false;
    size_t pos = 0;

    while (pos < len) {
        if (len - pos < 3) {
            goto malformed;
        }
        uint8_t type = data[pos];
        if (!(type & 0x80)) {
            goto malformed;
        }
        unsigned rlen = objfmt_rd16(data + pos + 1);
        if (rlen < 1 || (size_t)rlen > len - pos - 3) {
            goto malformed;
        }
        const uint8_t *p = data + pos + 3;
        size_t n = rlen - 1;
        uint8_t checksum = p[n];
        if (checksum != 0) {
            unsigned sum = type + (rlen & 0xFF) + ((rlen >> 8) & 0xFF);
            for (size_t i = 0; i < n; i++) {
                sum += p[i];
            }
            sum += checksum;
            if ((sum & 0xFF) != 0) {
                goto malformed;
            }
        }
        if (!seen_header) {
            if (type != OMF_THEADR) {
                goto malformed;
            }
            seen_header = true;
        }
        if (type == OMF_LNAMES) {
            size_t q = 0;
            while (q < n) {
                char *s = omf_get_name(p, n, &q);
                if (!s) {
                    goto malformed;
                }
                omf_names_push(&lnames, s);
            }
        } else if (type == OMF_SEGDEF || type == OMF_SEGDEF32) {
            bool wide_rec = type == OMF_SEGDEF32;
            size_t hdr = wide_rec ? 5 : 3;
            if (n < hdr) {
                goto malformed;
            }
            uint8_t acbp = p[0];
            if (acbp & 1) {
                any32 = true;
            }
            size_t q = hdr;
            unsigned name_idx = 0, class_idx = 0, overlay_idx = 0;
            if (!omf_get_index(p, n, &q, &name_idx) || !omf_get_index(p, n, &q, &class_idx) ||
                !omf_get_index(p, n, &q, &overlay_idx)) {
                goto malformed;
            }
            (void)overlay_idx;
            const char *seg_name = omf_lname(&lnames, name_idx);
            const char *seg_cls = omf_lname(&lnames, class_idx);
            if (!seg_name || !seg_cls) {
                goto malformed;
            }
            if (n_segs == cap_segs) {
                size_t cap = cap_segs ? cap_segs * 2 : 16;
                segs = (OmfSeg *)tatum_xrealloc(segs, cap * sizeof *segs);
                cap_segs = cap;
            }
            segs[n_segs].name = str_dup(seg_name);
            segs[n_segs].letter = omf_seg_letter(seg_name, seg_cls);
            n_segs++;
        } else if (type == OMF_EXTDEF) {
            size_t q = 0;
            while (q < n) {
                char *s = omf_get_name(p, n, &q);
                unsigned type_idx = 0;
                if (!s || !omf_get_index(p, n, &q, &type_idx)) {
                    goto malformed;
                }
                if (n_owned == cap_owned) {
                    size_t cap = cap_owned ? cap_owned * 2 : 16;
                    owned = (char **)tatum_xrealloc(owned, cap * sizeof *owned);
                    cap_owned = cap;
                }
                owned[n_owned++] = s;
                if (n_syms == cap_syms) {
                    size_t cap = cap_syms ? cap_syms * 2 : 16;
                    syms = (NmSym *)tatum_xrealloc(syms, cap * sizeof *syms);
                    cap_syms = cap;
                }
                syms[n_syms++] = (NmSym){s, 0, 0, 1, 'U', false};
            }
        } else if (type == OMF_PUBDEF || type == OMF_PUBDEF32) {
            bool wide_rec = type == OMF_PUBDEF32;
            size_t off_width = wide_rec ? 4 : 2;
            size_t q = 0;
            unsigned group = 0, seg_idx = 0;
            if (!omf_get_index(p, n, &q, &group) || !omf_get_index(p, n, &q, &seg_idx)) {
                goto malformed;
            }
            (void)group;
            if (seg_idx > n_segs) {
                goto malformed;
            }
            while (q < n) {
                char *s = omf_get_name(p, n, &q);
                if (!s) {
                    goto malformed;
                }
                if (!omf_need(q, n, off_width)) {
                    goto malformed;
                }
                uint64_t off = wide_rec ? objfmt_rd32(p + q) : objfmt_rd16(p + q);
                q += off_width;
                unsigned type_idx = 0;
                if (!omf_get_index(p, n, &q, &type_idx)) {
                    goto malformed;
                }
                if (n_owned == cap_owned) {
                    size_t cap = cap_owned ? cap_owned * 2 : 16;
                    owned = (char **)tatum_xrealloc(owned, cap * sizeof *owned);
                    cap_owned = cap;
                }
                owned[n_owned++] = s;
                char letter = seg_idx == 0 ? 'A' : segs[seg_idx - 1].letter;
                if (n_syms == cap_syms) {
                    size_t cap = cap_syms ? cap_syms * 2 : 16;
                    syms = (NmSym *)tatum_xrealloc(syms, cap * sizeof *syms);
                    cap_syms = cap;
                }
                syms[n_syms++] = (NmSym){s, off, 0, 1, letter, true};
            }
        } else if (type == OMF_COMDEF) {
            size_t q = 0;
            while (q < n) {
                char *s = omf_get_name(p, n, &q);
                unsigned type_idx = 0;
                if (!s || !omf_get_index(p, n, &q, &type_idx) || !omf_need(q, n, 1)) {
                    goto malformed;
                }
                uint8_t dtype = p[q++];
                if (dtype != 0x61) {
                    goto malformed;
                }
                uint32_t clen = 0, align = 0;
                if (objfmt_omf_get_communal(p, n, &q, &clen) != OBJFMT_OK ||
                    objfmt_omf_get_communal(p, n, &q, &align) != OBJFMT_OK) {
                    goto malformed;
                }
                if (n_owned == cap_owned) {
                    size_t cap = cap_owned ? cap_owned * 2 : 16;
                    owned = (char **)tatum_xrealloc(owned, cap * sizeof *owned);
                    cap_owned = cap;
                }
                owned[n_owned++] = s;
                if (n_syms == cap_syms) {
                    size_t cap = cap_syms ? cap_syms * 2 : 16;
                    syms = (NmSym *)tatum_xrealloc(syms, cap * sizeof *syms);
                    cap_syms = cap;
                }
                syms[n_syms++] = (NmSym){s, (uint64_t)clen * align, 0, 1, 'C', true};
            }
        } else if (type == OMF_MODEND || type == OMF_MODEND32) {
            seen_modend = true;
            break;
        }
        pos += 3 + rlen;
    }
    if (!seen_header || !seen_modend) {
        goto malformed;
    }
    nm_print_symbols(syms, n_syms, any32 ? 8 : 4, opts, header);
    ok = true;
    goto done;

malformed:
    diag_error_c("NM003", name, 0, "Invalid x86 ELF, COFF, Mach-O or OMF relocatable object");
done:
    for (size_t i = 0; i < lnames.n; i++) {
        free(lnames.names[i]);
    }
    free(lnames.names);
    for (size_t i = 0; i < n_segs; i++) {
        free(segs[i].name);
    }
    free(segs);
    for (size_t i = 0; i < n_owned; i++) {
        free(owned[i]);
    }
    free(owned);
    free(syms);
    return ok;
}

bool nm_omf_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                     const char *header) {
    return omf_list_mem(name, data, len, opts, header);
}

bool nm_omf_list(const char *path, const NmOpts *opts) {
    FILE *file = fopen_utf8(path, "rb");
    if (!file) {
        diag_error_c("NM002", path, 0, "cannot open input file");
        return false;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    if (length < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        diag_error_c("NM003", path, 0, "cannot read OMF object");
        return false;
    }
    size_t len = (size_t)length;
    uint8_t *data = (uint8_t *)tatum_xmalloc(len ? len : 1);
    bool read_ok = fread(data, 1, len, file) == len;
    fclose(file);
    bool ok = false;
    if (read_ok) {
        ok = omf_list_mem(path, data, len, opts, NULL);
    } else {
        diag_error_c("NM003", path, 0, "cannot read OMF object");
    }
    free(data);
    return ok;
}
