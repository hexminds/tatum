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

/* ---------------------------------------------------------------- DLL 读取 */

typedef struct {
    const uint8_t *data;
    size_t len;
    uint32_t nsec;
    size_t shoff;
} PeView;

static bool in_range_safe(size_t off, size_t len, size_t total);

static bool pe_rva_to_off(const PeView *pe, uint32_t rva, size_t *off) {
    if (rva < pe->shoff) {
        *off = rva;
        return true;
    }
    for (uint32_t i = 0; i < pe->nsec; i++) {
        const uint8_t *sh = pe->data + pe->shoff + (size_t)i * 40;
        uint32_t va = link_rd32(sh + 12);
        uint32_t vs = link_rd32(sh + 8);
        uint32_t raw = link_rd32(sh + 20);
        uint32_t rawsz = link_rd32(sh + 16);
        uint32_t span = vs > rawsz ? vs : rawsz;
        if (rva >= va && rva < va + span) {
            *off = (size_t)raw + (rva - va);
            return *off <= pe->len;
        }
    }
    return false;
}

static bool pe_cstr(const PeView *pe, size_t off, const char **out) {
    if (off >= pe->len) {
        return false;
    }
    const uint8_t *p = pe->data + off;
    for (size_t i = 0; off + i < pe->len; i++) {
        if (p[i] == 0) {
            *out = (const char *)p;
            return true;
        }
    }
    return false;
}

static bool dll_add_export(LinkDll *dll, const char *name) {
    if (dll->n_exports == dll->cap_exports) {
        size_t cap = dll->cap_exports ? dll->cap_exports * 2 : 64;
        dll->exports = (char **)tatum_xrealloc(dll->exports, cap * sizeof *dll->exports);
        dll->cap_exports = cap;
    }
    dll->exports[dll->n_exports++] = str_dup(name);
    return true;
}

bool link_dll_load_mem(const char *name, const uint8_t *data, size_t len, LinkDll *out) {
    memset(out, 0, sizeof *out);
    out->name = str_dup(name ? name : "");
    if (!data || len < 0x40) {
        diag_error_c("LK006", out->name, 0, "file is too small to be a PE");
        return false;
    }
    if (data[0] != 'M' || data[1] != 'Z') {
        diag_error_c("LK006", out->name, 0, "missing MZ signature");
        return false;
    }
    uint32_t pe_off = link_rd32(data + 0x3C);
    if (!in_range_safe(pe_off, 24, len)) {
        diag_error_c("LK006", out->name, 0, "PE header is out of range");
        return false;
    }
    if (memcmp(data + pe_off, "PE\0\0", 4) != 0) {
        diag_error_c("LK006", out->name, 0, "missing PE signature");
        return false;
    }
    const uint8_t *coff = data + pe_off + 4;
    uint16_t nsec = link_rd16(coff + 2);
    uint16_t optsz = link_rd16(coff + 16);
    size_t opt = (size_t)pe_off + 24;
    if (!in_range_safe(opt, optsz, len) || optsz < 32) {
        diag_error_c("LK006", out->name, 0, "optional header is out of range");
        return false;
    }
    uint16_t magic = link_rd16(data + opt);
    size_t dd;
    size_t ndirs_off;
    if (magic == 0x20B) {
        dd = opt + 112;
        ndirs_off = opt + 108;
    } else if (magic == 0x10B) {
        dd = opt + 96;
        ndirs_off = opt + 92;
    } else {
        diag_error_c("LK006", out->name, 0, "unsupported optional header magic 0x%04x",
                     (unsigned)magic);
        return false;
    }
    if (dd + 16 > opt + optsz) {
        diag_error_c("LK006", out->name, 0, "data directory is out of range");
        return false;
    }
    uint32_t ndirs = link_rd32(data + ndirs_off);
    if (ndirs < 1) {
        return true; /* 没有导出表：视为空 DLL */
    }
    uint32_t exp_rva = link_rd32(data + dd + 0);
    uint32_t exp_size = link_rd32(data + dd + 4);
    if (exp_rva == 0 || exp_size == 0) {
        return true;
    }
    PeView pe = {data, len, nsec, opt + optsz};
    if (!in_range_safe(pe.shoff, (size_t)nsec * 40, len)) {
        diag_error_c("LK006", out->name, 0, "section table is out of range");
        return false;
    }
    size_t exp_off;
    if (!pe_rva_to_off(&pe, exp_rva, &exp_off) || !in_range_safe(exp_off, 40, len)) {
        diag_error_c("LK007", out->name, 0, "export directory is invalid");
        return false;
    }
    const uint8_t *ed = data + exp_off;
    uint32_t nfuncs = link_rd32(ed + 20);
    uint32_t nnames = link_rd32(ed + 24);
    uint32_t a_funcs = link_rd32(ed + 28);
    uint32_t a_names = link_rd32(ed + 32);
    uint32_t a_ords = link_rd32(ed + 36);
    if (nnames > 1000000u || nfuncs > 1000000u) {
        diag_error_c("LK007", out->name, 0, "export table is too large");
        return false;
    }
    size_t f_off, n_off, o_off;
    if (!pe_rva_to_off(&pe, a_funcs, &f_off) || !pe_rva_to_off(&pe, a_names, &n_off) ||
        !pe_rva_to_off(&pe, a_ords, &o_off) || !in_range_safe(f_off, (size_t)nfuncs * 4, len) ||
        !in_range_safe(n_off, (size_t)nnames * 4, len) ||
        !in_range_safe(o_off, (size_t)nnames * 2, len)) {
        diag_error_c("LK007", out->name, 0, "export table is out of range");
        return false;
    }
    for (uint32_t i = 0; i < nnames; i++) {
        uint32_t name_rva = link_rd32(data + n_off + (size_t)i * 4);
        size_t name_off;
        const char *sym;
        if (!pe_rva_to_off(&pe, name_rva, &name_off) || !pe_cstr(&pe, name_off, &sym)) {
            diag_error_c("LK007", out->name, 0, "export name %u is invalid", (unsigned)i);
            return false;
        }
        uint16_t ord = link_rd16(data + o_off + (size_t)i * 2);
        if (ord >= nfuncs) {
            diag_error_c("LK007", out->name, 0, "export ordinal %u is out of range", (unsigned)ord);
            return false;
        }
        uint32_t fn_rva = link_rd32(data + f_off + (size_t)ord * 4);
        if (fn_rva == 0) {
            continue;
        }
        if (fn_rva >= exp_rva && fn_rva < exp_rva + exp_size) {
            /* 转发导出：加载器会自行解析，这里只校验字符串存在。 */
            size_t fwd_off;
            const char *fwd;
            if (!pe_rva_to_off(&pe, fn_rva, &fwd_off) || !pe_cstr(&pe, fwd_off, &fwd)) {
                diag_error_c("LK007", out->name, 0, "forwarder for '%s' is invalid", sym);
                return false;
            }
        }
        dll_add_export(out, sym);
    }
    return true;
}

/* 局部小工具：避免依赖 link_coff.c 的 static in_range。 */
static bool in_range_safe(size_t off, size_t len, size_t total) {
    return off <= total && len <= total - off;
}

bool link_dll_load_file(const char *path, const char *name, LinkDll *out) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK006", path, 0, "cannot open DLL");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK006", path, 0, "cannot seek DLL");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK006", path, 0, "cannot size DLL");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        diag_error_c("LK006", path, 0, "cannot read DLL");
        return false;
    }
    bool ok = link_dll_load_mem(name ? name : path, buf, got, out);
    if (ok) {
        out->path = str_dup(path);
    }
    free(buf);
    return ok;
}

void link_dll_free(LinkDll *dll) {
    if (!dll) {
        return;
    }
    free(dll->path);
    free(dll->name);
    for (size_t i = 0; i < dll->n_exports; i++) {
        free(dll->exports[i]);
    }
    free(dll->exports);
    memset(dll, 0, sizeof *dll);
}

bool link_dll_has(const LinkDll *dll, const char *sym) {
    if (!dll || !sym) {
        return false;
    }
    for (size_t i = 0; i < dll->n_exports; i++) {
        if (strcmp(dll->exports[i], sym) == 0) {
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------- 导入布局 */

static size_t group_count(const LinkImage *img) {
    size_t n = 0;
    for (size_t i = 0; i < img->n_imports; i++) {
        bool seen = false;
        for (size_t j = 0; j < i; j++) {
            if (strcmp(img->imports[j].dll, img->imports[i].dll) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            n++;
        }
    }
    return n;
}

/* 按 DLL 分组后的第 g 个组名。 */
static const char *group_dll(const LinkImage *img, size_t g) {
    size_t cur = 0;
    for (size_t i = 0; i < img->n_imports; i++) {
        bool seen = false;
        for (size_t j = 0; j < i; j++) {
            if (strcmp(img->imports[j].dll, img->imports[i].dll) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            if (cur == g) {
                return img->imports[i].dll;
            }
            cur++;
        }
    }
    return NULL;
}

static bool import_layout(LinkImage *img) {
    if (img->n_imports == 0) {
        return true;
    }
    size_t slot = img->bits == 32 ? 4 : 8;
    size_t ng = group_count(img);
    uint32_t cursor = (uint32_t)((ng + 1) * 20);
    img->import_dir_off = 0;
    img->import_dir_size = cursor;

    for (size_t g = 0; g < ng; g++) {
        const char *dll = group_dll(img, g);
        for (size_t i = 0; i < img->n_imports; i++) {
            if (strcmp(img->imports[i].dll, dll) != 0) {
                continue;
            }
            img->imports[i].desc_off = (uint32_t)(g * 20);
            img->imports[i].ilt_off = cursor;
            cursor += (uint32_t)slot;
        }
        cursor += (uint32_t)slot; /* ILT 终止项 */
    }
    img->iat_off = cursor;
    for (size_t g = 0; g < ng; g++) {
        const char *dll = group_dll(img, g);
        for (size_t i = 0; i < img->n_imports; i++) {
            if (strcmp(img->imports[i].dll, dll) != 0) {
                continue;
            }
            img->imports[i].iat_off = cursor;
            cursor += (uint32_t)slot;
        }
        cursor += (uint32_t)slot; /* IAT 终止项 */
    }
    img->iat_size = cursor - img->iat_off;

    cursor = link_align_up(cursor, 2);
    for (size_t i = 0; i < img->n_imports; i++) {
        if (img->imports[i].by_ordinal) {
            img->imports[i].hintname_off = 0;
            continue;
        }
        img->imports[i].hintname_off = cursor;
        uint32_t len = (uint32_t)strlen(img->imports[i].name) + 3;
        cursor += link_align_up(len, 2);
    }
    for (size_t g = 0; g < ng; g++) {
        const char *dll = group_dll(img, g);
        uint32_t off = cursor;
        for (size_t i = 0; i < img->n_imports; i++) {
            if (strcmp(img->imports[i].dll, dll) == 0) {
                img->imports[i].dllname_off = off;
            }
        }
        cursor += (uint32_t)strlen(dll) + 1;
    }

    int idata = link_section_find_or_add(img, ".idata", 0xC0000040u, 4, false);
    if (!link_section_append(img, idata, NULL, cursor, 4)) {
        diag_error_c("LK008", "tatum-link", 0, "import table is too large");
        return false;
    }
    return true;
}

static LinkImport *import_new(LinkImage *img, const char *dll_name, const char *name) {
    if (img->n_imports == img->cap_imports) {
        size_t cap = img->cap_imports ? img->cap_imports * 2 : 16;
        img->imports = (LinkImport *)tatum_xrealloc(img->imports, cap * sizeof *img->imports);
        memset(img->imports + img->cap_imports, 0, (cap - img->cap_imports) * sizeof *img->imports);
        img->cap_imports = cap;
    }
    LinkImport *imp = &img->imports[img->n_imports++];
    memset(imp, 0, sizeof *imp);
    imp->dll = str_dup(dll_name);
    imp->name = str_dup(name ? name : "");
    imp->sym_idx = -1;
    return imp;
}

bool link_add_import(LinkImage *img, LinkSym *s, const char *dll_name, const char *export_name) {
    int text = link_section_find_or_add(img, ".text", 0x60000020u, 16, false);
    uint32_t thunk = link_align_up((uint32_t)img->secs[text].size, 16);
    const uint8_t stub[6] = {0xFF, 0x25, 0, 0, 0, 0};
    if (!link_section_append(img, text, stub, sizeof stub, 16)) {
        diag_error_c("LK008", "tatum-link", 0, "cannot grow .text");
        return false;
    }
    LinkImport *imp = import_new(img, dll_name, export_name ? export_name : s->name);
    imp->hint = 0;
    imp->by_ordinal = false;
    imp->thunk_off = thunk;
    s->sec = text;
    s->off = thunk;
    return true;
}

/* ADR-0283 D2: __imp_<name> resolves to the .idata IAT slot, no code thunk. */
static bool link_add_import_data(LinkImage *img, LinkSym *s, const char *dll_name,
                                 const char *export_name) {
    LinkImport *imp = import_new(img, dll_name, export_name);
    imp->data = true;
    imp->sym_idx = (int)(s - img->syms);
    return true;
}

bool link_add_import_ordinal(LinkImage *img, LinkSym *s, const char *dll_name, uint16_t ordinal) {
    if (!link_add_import(img, s, dll_name, "")) {
        return false;
    }
    LinkImport *imp = &img->imports[img->n_imports - 1];
    free(imp->name);
    imp->name = str_dup("");
    imp->hint = (uint32_t)ordinal;
    imp->by_ordinal = true;
    return true;
}

bool link_imports_resolve(LinkImage *img, LinkDll *dlls, size_t n_dlls) {
    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (s->sec != -1 || !s->used || (s->synth && img->coff)) {
            continue; /* PE 边界符号由布局后解析，不参与导入（ADR-0245） */
        }
        bool imp_prefix = strncmp(s->name, "__imp_", 6) == 0;
        const char *lookup = imp_prefix ? s->name + 6 : s->name;
        LinkDll *hit = NULL;
        for (size_t d = 0; d < n_dlls; d++) {
            if (link_dll_has(&dlls[d], lookup)) {
                hit = &dlls[d];
                break;
            }
        }
        if (!hit) {
            diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'", s->name);
            return false;
        }
        bool ok = imp_prefix ? link_add_import_data(img, s, hit->name, lookup)
                             : link_add_import(img, s, hit->name, s->name);
        if (!ok) {
            return false;
        }
    }
    if (!import_layout(img)) {
        return false;
    }
    /* ADR-0283 D2: __imp_ data symbols take the .idata IAT slot address. */
    int idata = -1;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".idata") == 0) {
            idata = (int)i;
            break;
        }
    }
    for (size_t i = 0; i < img->n_imports; i++) {
        const LinkImport *imp = &img->imports[i];
        if (imp->data && imp->sym_idx >= 0 && (size_t)imp->sym_idx < img->n_syms && idata >= 0) {
            img->syms[imp->sym_idx].sec = idata;
            img->syms[imp->sym_idx].off = imp->iat_off;
        }
    }
    return true;
}

bool link_import_fixup(LinkImage *img) {
    if (img->n_imports == 0) {
        return true;
    }
    int text = -1, idata = -1;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".text") == 0) {
            text = (int)i;
        } else if (strcmp(img->secs[i].name, ".idata") == 0) {
            idata = (int)i;
        }
    }
    if (text < 0 || idata < 0) {
        diag_error_c("LK008", "tatum-link", 0, "missing .text or .idata");
        return false;
    }
    LinkOutSection *ts = &img->secs[text];
    LinkOutSection *ids = &img->secs[idata];
    for (size_t i = 0; i < img->n_imports; i++) {
        LinkImport *imp = &img->imports[i];
        if ((size_t)imp->ilt_off + (img->bits == 32 ? 4u : 8u) > ids->size ||
            (size_t)imp->iat_off + (img->bits == 32 ? 4u : 8u) > ids->size) {
            diag_error_c("LK008", "tatum-link", 0, "import slot is out of range");
            return false;
        }
        if (imp->by_ordinal) {
            if (img->bits == 32) {
                uint32_t entry = 0x80000000u | (imp->hint & 0xFFFFu);
                link_wr32(ids->data + imp->ilt_off, entry);
                link_wr32(ids->data + imp->iat_off, entry);
            } else {
                uint64_t entry = 0x8000000000000000ull | (uint64_t)(imp->hint & 0xFFFFu);
                link_wr64(ids->data + imp->ilt_off, entry);
                link_wr64(ids->data + imp->iat_off, entry);
            }
        } else {
            if ((size_t)imp->hintname_off + 2 + strlen(imp->name) + 1 > ids->size) {
                diag_error_c("LK008", "tatum-link", 0, "import name is out of range");
                return false;
            }
            uint8_t *hn = ids->data + imp->hintname_off;
            link_wr16(hn, (uint16_t)imp->hint);
            memcpy(hn + 2, imp->name, strlen(imp->name) + 1);

            /* ILT/IAT 槽存 hint/name 的 RVA（不是 VA）。 */
            uint64_t hint_rva = ids->rva + imp->hintname_off;
            if (img->bits == 32) {
                link_wr32(ids->data + imp->ilt_off, (uint32_t)hint_rva);
                link_wr32(ids->data + imp->iat_off, (uint32_t)hint_rva);
            } else {
                link_wr64(ids->data + imp->ilt_off, hint_rva);
                link_wr64(ids->data + imp->iat_off, hint_rva);
            }
        }

        if (imp->data) {
            continue; /* no .text thunk for data imports (ADR-0283 D2) */
        }
        uint64_t iat_va = img->image_base + ids->rva + imp->iat_off;
        if ((size_t)imp->thunk_off + 6 > ts->size) {
            diag_error_c("LK008", "tatum-link", 0, "import thunk is out of range");
            return false;
        }
        if (img->bits == 32) {
            /* PE32：FF 25 后跟 IAT 的绝对 VA。 */
            if (iat_va > 0xFFFFFFFFull) {
                diag_error_c("LK008", "tatum-link", 0, "import address is out of range");
                return false;
            }
            link_wr32(ts->data + imp->thunk_off + 2, (uint32_t)iat_va);
        } else {
            uint64_t thunk_va = img->image_base + ts->rva + imp->thunk_off;
            int64_t disp = (int64_t)iat_va - (int64_t)(thunk_va + 6);
            if (disp < INT32_MIN || disp > INT32_MAX) {
                diag_error_c("LK008", "tatum-link", 0, "import thunk is out of range");
                return false;
            }
            link_wr32(ts->data + imp->thunk_off + 2, (uint32_t)(int32_t)disp);
        }
    }
    size_t ng = group_count(img);
    for (size_t g = 0; g < ng; g++) {
        const char *dll = group_dll(img, g);
        for (size_t i = 0; i < img->n_imports; i++) {
            LinkImport *imp = &img->imports[i];
            if (strcmp(imp->dll, dll) != 0) {
                continue;
            }
            uint8_t *d = ids->data + imp->desc_off;
            link_wr32(d + 0, ids->rva + imp->ilt_off);
            link_wr32(d + 12, ids->rva + imp->dllname_off);
            link_wr32(d + 16, ids->rva + imp->iat_off);
            break;
        }
    }
    for (size_t g = 0; g < ng; g++) {
        const char *dll = group_dll(img, g);
        for (size_t i = 0; i < img->n_imports; i++) {
            if (strcmp(img->imports[i].dll, dll) == 0) {
                uint8_t *id = ids->data + img->imports[i].dllname_off;
                memcpy(id, dll, strlen(dll) + 1);
                break;
            }
        }
    }
    return true;
}
