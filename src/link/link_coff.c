/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COFF_MACHINE_AMD64 0x8664
#define COFF_MACHINE_I386 0x014C

enum {
    COFF_SEC_CODE = 0x00000020,
    COFF_SEC_UNINIT = 0x00000080,
    COFF_SEC_LNKREMOVE = 0x00000800,
    COFF_SEC_COMDAT = 0x00001000,
    COFF_SEC_DISCARD = 0x02000000
};

enum {
    COFF_REL_ADDR64 = 0x0001,
    COFF_REL_ADDR32 = 0x0002,
    COFF_REL_ADDR32NB = 0x0003,
    COFF_REL_REL32 = 0x0004,
    COFF_REL_REL32_1 = 0x0005,
    COFF_REL_REL32_2 = 0x0006,
    COFF_REL_REL32_3 = 0x0007,
    COFF_REL_REL32_4 = 0x0008,
    COFF_REL_REL32_5 = 0x0009,
    COFF_REL_SECTION = 0x000A,
    COFF_REL_SECREL = 0x000B,
    /* i386 类型（ADR-0222 D2）。 */
    COFF_REL_I386_DIR32 = 0x0006,
    COFF_REL_I386_DIR32NB = 0x0007,
    COFF_REL_I386_REL32 = 0x0014
};

static bool in_range(size_t off, size_t len, size_t total) {
    return off <= total && len <= total - off;
}

/* COFF 8-byte name (short, <Zeros><Offset>, or "/decimal") via shared objfmt decoder. */
static char *coff_name(const uint8_t *raw, const uint8_t *str, size_t strsize) {
    char short_name[9];
    const char *name = objfmt_coff_name(raw, str, strsize, short_name);
    return name ? str_dup(name) : NULL;
}

static uint32_t coff_align(uint32_t flags) {
    uint32_t a = (flags >> 20) & 0xF;
    if (a == 0) {
        return 1;
    }
    if (a > 0xE) {
        return 8192;
    }
    return 1u << (a - 1);
}

/* -g（ADR-0282 D7）：CodeView 数据节按原名保留、其余 .debug* 仍丢弃。 */
static bool coff_kept_debug(const char *name) {
    return strcmp(name, ".debug$S") == 0 || strcmp(name, ".debug$T") == 0;
}

static bool coff_dropped(const LinkImage *img, const char *name, uint32_t flags) {
    if (img->emit_debug && coff_kept_debug(name)) {
        return false;
    }
    if (flags & (COFF_SEC_LNKREMOVE | COFF_SEC_DISCARD)) {
        return true;
    }
    return strncmp(name, ".debug", 6) == 0 || strncmp(name, ".llvm", 5) == 0 ||
           strcmp(name, ".drectve") == 0;
}

static const char *coff_canon(const char *name, uint32_t flags) {
    if (flags & COFF_SEC_CODE) {
        return ".text";
    }
    if (flags & COFF_SEC_UNINIT) {
        return ".bss";
    }
    if (strncmp(name, ".text", 5) == 0 || strcmp(name, ".code") == 0) {
        return ".text";
    }
    if (strncmp(name, ".rdata", 6) == 0 || strncmp(name, ".rodata", 7) == 0 ||
        strcmp(name, ".const") == 0) {
        return ".rdata";
    }
    if (strncmp(name, ".pdata", 6) == 0) {
        return ".pdata";
    }
    if (strncmp(name, ".xdata", 6) == 0) {
        return ".xdata";
    }
    if (strncmp(name, ".data", 5) == 0) {
        return ".data";
    }
    if (strncmp(name, ".bss", 4) == 0) {
        return ".bss";
    }
    return ".data";
}

static uint32_t out_flags(const char *canon) {
    if (strcmp(canon, ".text") == 0) {
        return 0x60000020u;
    }
    if (strcmp(canon, ".rdata") == 0 || strcmp(canon, ".pdata") == 0 ||
        strcmp(canon, ".xdata") == 0) {
        return 0x40000040u;
    }
    if (strcmp(canon, ".bss") == 0) {
        return 0xC0000080u;
    }
    return 0xC0000040u;
}

static bool map_reloc(uint16_t type, bool is64, LinkRelocKind *kind, size_t *width) {
    if (is64) {
        switch (type) {
        case COFF_REL_ADDR64:
            *kind = LINK_R_ADDR64;
            *width = 8;
            return true;
        case COFF_REL_ADDR32:
            *kind = LINK_R_ADDR32;
            *width = 4;
            return true;
        case COFF_REL_ADDR32NB:
            *kind = LINK_R_ADDR32NB;
            *width = 4;
            return true;
        case COFF_REL_REL32:
        case COFF_REL_REL32_1:
        case COFF_REL_REL32_2:
        case COFF_REL_REL32_3:
        case COFF_REL_REL32_4:
        case COFF_REL_REL32_5:
            *kind = LINK_R_REL32;
            *width = 4;
            return true;
        case COFF_REL_SECTION:
            *kind = LINK_R_SECTION;
            *width = 2;
            return true;
        case COFF_REL_SECREL:
            *kind = LINK_R_SECREL;
            *width = 4;
            return true;
        default:
            return false;
        }
    }
    switch (type) {
    case COFF_REL_I386_DIR32:
        *kind = LINK_R_ADDR32;
        *width = 4;
        return true;
    case COFF_REL_I386_DIR32NB:
        *kind = LINK_R_ADDR32NB;
        *width = 4;
        return true;
    case COFF_REL_I386_REL32:
        *kind = LINK_R_REL32;
        *width = 4;
        return true;
    case COFF_REL_SECTION:
        *kind = LINK_R_SECTION;
        *width = 2;
        return true;
    case COFF_REL_SECREL:
        *kind = LINK_R_SECREL;
        *width = 4;
        return true;
    default:
        return false;
    }
}

static void coff_pending_free_node(CoffPending *node) {
    if (!node) {
        return;
    }
    free(node->src);
    for (uint16_t i = 0; i < node->nsec; i++) {
        free(node->secs[i].name);
        free(node->secs[i].leader);
        free(node->secs[i].bytes);
    }
    free(node->secs);
    if (node->syms) {
        for (uint32_t i = 0; i < node->nsyms; i++) {
            free(node->syms[i].name);
        }
        free(node->syms);
    }
    if (node->relocs) {
        for (uint16_t i = 0; i < node->nsec; i++) {
            free(node->relocs[i]);
        }
        free(node->relocs);
    }
    free(node->nrelocs);
    memset(node, 0, sizeof *node);
}

/* Release every queued input (also drops the queue array, which link_image_free
 * does not know about). */
static void coff_pending_clear(LinkImage *img) {
    for (size_t i = 0; i < img->n_pending_coff; i++) {
        coff_pending_free_node(&img->pending_coff[i]);
    }
    free(img->pending_coff);
    img->pending_coff = NULL;
    img->n_pending_coff = 0;
    img->cap_pending_coff = 0;
}

/* Parse one COFF input into a pending node without touching the image. All
 * structural validation happens here; COMDAT selection and merging are deferred
 * to link_coff_flush() (TC-468). */
static bool coff_parse(const char *name, const uint8_t *data, size_t len, LinkImage *img,
                       CoffPending *out) {
    memset(out, 0, sizeof *out);
    const char *src = name ? name : "tatum-link";
    img->coff = true;
    if (!data || len < 20) {
        diag_error_c("LK002", src, 0, "file is too small to be a COFF object");
        return false;
    }
    uint16_t machine = link_rd16(data + 0);
    uint16_t nsec = link_rd16(data + 2);
    uint32_t symoff = link_rd32(data + 8);
    uint32_t nsyms = link_rd32(data + 12);
    uint16_t optsz = link_rd16(data + 16);

    bool is64;
    if (machine == COFF_MACHINE_AMD64) {
        is64 = true;
    } else if (machine == COFF_MACHINE_I386) {
        is64 = false;
    } else {
        diag_error_c("LK003", src, 0,
                     "unsupported COFF machine 0x%04x "
                     "(need AMD64 0x8664 or I386 0x014C)",
                     (unsigned)machine);
        return false;
    }
    unsigned bits = is64 ? 64u : 32u;
    if (img->bits == 0) {
        img->bits = bits;
    } else if (img->bits != bits) {
        diag_error_c("LK023", src, 0, "cannot mix %u-bit and %u-bit object files", img->bits, bits);
        return false;
    }
    size_t shoff = 20 + (size_t)optsz;
    if (!in_range(shoff, (size_t)nsec * 40, len)) {
        diag_error_c("LK002", src, 0, "section header table is out of range");
        return false;
    }

    const uint8_t *strtab = NULL;
    size_t strsize = 0;
    if (nsyms > 0) {
        size_t symend = (size_t)symoff + (size_t)nsyms * 18;
        if (!in_range(symoff, (size_t)nsyms * 18, len)) {
            diag_error_c("LK002", src, 0, "symbol table is out of range");
            return false;
        }
        if (symend + 4 <= len) {
            uint32_t sz = link_rd32(data + symend);
            if (sz >= 4 && sz <= len - symend) {
                strtab = data + symend;
                strsize = sz;
            }
        }
    }

    out->src = str_dup(src);
    out->is64 = is64;
    out->nsec = nsec;
    size_t nsc = nsec ? (size_t)nsec : 1;
    out->secs = (CoffPendSec *)tatum_xmalloc(nsc * sizeof *out->secs);
    memset(out->secs, 0, nsc * sizeof *out->secs);
    out->relocs = (CoffPendReloc **)tatum_xmalloc(nsc * sizeof *out->relocs);
    memset(out->relocs, 0, nsc * sizeof *out->relocs);
    out->nrelocs = (size_t *)tatum_xmalloc(nsc * sizeof *out->nrelocs);
    memset(out->nrelocs, 0, nsc * sizeof *out->nrelocs);

    bool ok = true;
    for (uint16_t i = 0; ok && i < nsec; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * 40;
        CoffPendSec *sec = &out->secs[i];
        sec->merged = -1;
        sec->name = coff_name(sh, strtab, strsize);
        if (!sec->name) {
            diag_error_c("LK002", src, 0, "bad section name");
            ok = false;
            break;
        }
        uint32_t virt_size = link_rd32(sh + 8);
        uint32_t raw_ptr = link_rd32(sh + 20);
        uint32_t rel_ptr = link_rd32(sh + 24);
        uint16_t nrel = link_rd16(sh + 32);
        sec->size = link_rd32(sh + 16);
        sec->flags = link_rd32(sh + 36);
        sec->bss = (sec->flags & COFF_SEC_UNINIT) != 0 || raw_ptr == 0;
        if (sec->bss && sec->size == 0) {
            sec->size = virt_size;
        }
        if (!sec->bss && sec->size > 0 && !in_range(raw_ptr, sec->size, len)) {
            diag_error_c("LK002", src, 0, "section '%s' raw data is out of range", sec->name);
            ok = false;
            break;
        }
        if (nrel > 0 && !in_range(rel_ptr, (size_t)nrel * 10, len)) {
            diag_error_c("LK002", src, 0, "section '%s' relocation table is out of range",
                         sec->name);
            ok = false;
            break;
        }
        if (coff_dropped(img, sec->name, sec->flags)) {
            sec->dropped = true;
            continue;
        }
        if (img->kex && sec->size && (sec->flags & 0xA0000000u) == 0xA0000000u) {
            diag_error_c("LK008", src, 0, "KEX section '%s' is writable and executable", sec->name);
            ok = false;
            break;
        }
        sec->comdat = (sec->flags & COFF_SEC_COMDAT) != 0;
        if (!sec->bss && sec->size > 0) {
            sec->bytes = (uint8_t *)tatum_xmalloc(sec->size);
            memcpy(sec->bytes, data + raw_ptr, sec->size);
        }
        if (nrel > 0) {
            out->relocs[i] = (CoffPendReloc *)tatum_xmalloc((size_t)nrel * sizeof *out->relocs[i]);
            out->nrelocs[i] = nrel;
            for (uint16_t r = 0; r < nrel; r++) {
                const uint8_t *rp = data + rel_ptr + (size_t)r * 10;
                out->relocs[i][r].vaddr = link_rd32(rp + 0);
                out->relocs[i][r].symidx = link_rd32(rp + 4);
                out->relocs[i][r].type = link_rd16(rp + 8);
            }
        }
    }

    /* Symbol table: decode names, validate section numbers, and capture COMDAT
     * selection/leader metadata (IMAGE_SCN_LNK_COMDAT, ADR-0270 Slice C). */
    if (ok && nsyms > 0) {
        out->nsyms = nsyms;
        out->syms = (CoffPendSym *)tatum_xmalloc((size_t)nsyms * sizeof *out->syms);
        memset(out->syms, 0, (size_t)nsyms * sizeof *out->syms);
        for (uint32_t i = 0; i < nsyms;) {
            const uint8_t *ent = data + symoff + (size_t)i * 18;
            uint8_t naux = ent[17];
            if ((size_t)i + 1 + naux > nsyms) {
                diag_error_c("LK002", src, 0, "symbol aux entries are out of range");
                ok = false;
                break;
            }
            char *symname = coff_name(ent, strtab, strsize);
            if (!symname) {
                diag_error_c("LK002", src, 0, "bad symbol name");
                ok = false;
                break;
            }
            uint32_t value = link_rd32(ent + 8);
            int16_t secnum = (int16_t)link_rd16(ent + 12);
            uint16_t type = link_rd16(ent + 14);
            uint8_t storage = ent[16];
            if (secnum > 0 && (uint16_t)secnum > nsec) {
                diag_error_c("LK002", src, 0, "symbol '%s' has invalid section %d", symname,
                             (int)secnum);
                free(symname);
                ok = false;
                break;
            }
            CoffPendSym *ps = &out->syms[i];
            ps->name = symname;
            ps->value = value;
            ps->secnum = secnum;
            ps->type = type;
            ps->storage = storage;
            ps->primary = true;
            if (secnum > 0) {
                CoffPendSec *sec = &out->secs[secnum - 1];
                if (sec->flags & COFF_SEC_COMDAT) {
                    if (storage == 3 && naux >= 1 && sec->sel == 0) {
                        const uint8_t *aux = ent + 18;
                        sec->assoc = link_rd16(aux + 12);
                        sec->sel = aux[14];
                    } else if (storage == 2 && !sec->leader) {
                        sec->leader = str_dup(symname);
                    }
                }
            }
            i += 1 + naux;
        }
    }

    if (ok) {
        if (img->n_pending_coff == img->cap_pending_coff) {
            size_t cap = img->cap_pending_coff ? img->cap_pending_coff * 2 : 4;
            img->pending_coff =
                (CoffPending *)tatum_xrealloc(img->pending_coff, cap * sizeof *img->pending_coff);
            img->cap_pending_coff = cap;
        }
        img->pending_coff[img->n_pending_coff++] = *out;
        memset(out, 0, sizeof *out);
        return true;
    }
    coff_pending_free_node(out);
    return false;
}

bool link_coff_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img) {
    CoffPending node;
    if (coff_parse(name, data, len, img, &node)) {
        return true;
    }
    /* The link is aborted by the caller; drop any inputs queued before this one. */
    coff_pending_clear(img);
    return false;
}

static int coff_comdat_find(const LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_comdats; i++) {
        if (strcmp(img->comdats[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* Whether merging pending inputs [0, upto_node) would have defined `name` in
 * img->syms with sec >= 0, which is what the eager selection loop tested. */
static bool coff_pending_name_defined(const LinkImage *img, size_t upto_node, const char *name) {
    for (size_t n = 0; n < upto_node && n < img->n_pending_coff; n++) {
        const CoffPending *node = &img->pending_coff[n];
        for (uint32_t i = 0; i < node->nsyms; i++) {
            const CoffPendSym *ps = &node->syms[i];
            if (!ps->primary) {
                continue;
            }
            if (ps->secnum > 0) {
                if ((uint16_t)ps->secnum > node->nsec) {
                    continue;
                }
                const CoffPendSec *sec = &node->secs[ps->secnum - 1];
                if (sec->dropped) {
                    continue;
                }
                if ((ps->storage == 2 || ps->storage == 105) && strcmp(ps->name, name) == 0) {
                    return true;
                }
            } else if (ps->secnum == 0 && ps->storage == 2 && ps->value > 0 &&
                       strcmp(ps->name, name) == 0) {
                return true;
            }
        }
    }
    return false;
}

static LinkComdat *coff_comdat_add(LinkImage *img, const char *name, uint8_t sel,
                                   CoffPendSec *sec) {
    if (img->n_comdats == img->cap_comdats) {
        size_t cap = img->cap_comdats ? img->cap_comdats * 2 : 8;
        img->comdats = (LinkComdat *)tatum_xrealloc(img->comdats, cap * sizeof *img->comdats);
        img->cap_comdats = cap;
    }
    LinkComdat *rec = &img->comdats[img->n_comdats++];
    memset(rec, 0, sizeof *rec);
    rec->name = str_dup(name);
    rec->sel = sel;
    rec->size = sec->size;
    if (!sec->bss && sec->size > 0 && sec->bytes) {
        rec->data = (uint8_t *)tatum_xmalloc(sec->size);
        memcpy(rec->data, sec->bytes, sec->size);
    }
    rec->winner = sec;
    return rec;
}

static void coff_propagate_assoc(CoffPending *node) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint16_t i = 0; i < node->nsec; i++) {
            CoffPendSec *sec = &node->secs[i];
            if (sec->dropped || !sec->comdat || sec->sel != 5) {
                continue;
            }
            uint16_t a = sec->assoc;
            if (a > 0 && a <= node->nsec && node->secs[a - 1].dropped) {
                sec->dropped = true;
                sec->merged = -1;
                changed = true;
            }
        }
    }
}

/* COMDAT selection rules (IMAGE_SCN_LNK_COMDAT, ADR-0270 Slice C / TC-447):
 * 1=NODUPLICATES (let link_sym_add report LK004), 2=ANY (drop dup),
 * 3=SAME_SIZE (drop iff size matches else LK004), 4=EXACT_MATCH (drop iff
 * size and bytes match else LK004), 5=ASSOCIATIVE (drop iff assoc section
 * is dropped), 6=LARGEST (keep larger; the losing copy is dropped before any
 * section is merged). Runs over all pending inputs before the merge phase. */
static bool coff_select(LinkImage *img) {
    for (size_t n = 0; n < img->n_pending_coff; n++) {
        CoffPending *node = &img->pending_coff[n];
        const char *src = node->src;
        for (uint16_t i = 0; i < node->nsec; i++) {
            CoffPendSec *sec = &node->secs[i];
            if (!sec->comdat || sec->dropped || !sec->leader) {
                continue;
            }
            uint8_t sel = sec->sel;
            if (sel == 1 || sel == 5) {
                continue;
            }
            bool defined = coff_pending_name_defined(img, n, sec->leader);
            int rec_idx = coff_comdat_find(img, sec->leader);
            if (defined) {
                if (rec_idx >= 0) {
                    LinkComdat *rec = &img->comdats[rec_idx];
                    if (sel == 3 && sec->size != rec->size) {
                        diag_error_c("LK004", src, 0, "COMDAT '%s' size mismatch (%u vs %u)",
                                     sec->leader, (unsigned)sec->size, (unsigned)rec->size);
                        return false;
                    }
                    if (sel == 4) {
                        bool same_sz = sec->size == rec->size;
                        bool same_bytes = false;
                        if (same_sz) {
                            if (sec->bss || sec->size == 0) {
                                same_bytes = (rec->data == NULL);
                            } else if (rec->data) {
                                same_bytes =
                                    sec->bytes && memcmp(sec->bytes, rec->data, sec->size) == 0;
                            }
                        }
                        if (!same_sz || !same_bytes) {
                            diag_error_c("LK004", src, 0, "COMDAT '%s' content mismatch",
                                         sec->leader);
                            return false;
                        }
                    }
                    if (sel == 6 && sec->size > rec->size) {
                        rec->size = sec->size;
                        free(rec->data);
                        rec->data = NULL;
                        if (!sec->bss && sec->size > 0 && sec->bytes) {
                            rec->data = (uint8_t *)tatum_xmalloc(sec->size);
                            memcpy(rec->data, sec->bytes, sec->size);
                        }
                        if (rec->winner) {
                            /* Deferred case: drop the earlier copy before layout. */
                            rec->winner->dropped = true;
                            rec->winner->merged = -1;
                        } else {
                            /* Earlier copy was already merged (archive member, BUG-073
                             * boundary): redirect its leader to this section instead. */
                            sec->replace_leader = true;
                        }
                        rec->winner = sec;
                        continue;
                    }
                }
                sec->dropped = true;
                sec->merged = -1;
            } else if (rec_idx < 0) {
                coff_comdat_add(img, sec->leader, sel, sec);
            }
        }
        /* Propagate drops to IMAGE_COMDAT_SELECT_ASSOCIATIVE(5) sections before
         * the next input's definition lookup. */
        coff_propagate_assoc(node);
    }
    /* A later LARGEST winner may have dropped an earlier primary whose
     * associative sections were kept; propagate once more across all inputs. */
    for (size_t n = 0; n < img->n_pending_coff; n++) {
        coff_propagate_assoc(&img->pending_coff[n]);
    }
    return true;
}

static bool coff_merge_node(LinkImage *img, CoffPending *node) {
    const char *src = node->src;
    bool ok = true;

    for (uint16_t i = 0; ok && i < node->nsec; i++) {
        CoffPendSec *sec = &node->secs[i];
        if (sec->dropped) {
            continue;
        }
        const char *canon = coff_canon(sec->name, sec->flags);
        uint32_t align = coff_align(sec->flags);
        int merged = -1;
        if (img->script_mode) {
            int routed = link_script_route(img, sec->name, canon);
            if (routed >= 0) {
                if (!link_script_claim(img, routed, out_flags(canon), align, sec->bss)) {
                    ok = false;
                    break;
                }
                merged = routed;
            }
        }
        if (merged < 0) {
            if (img->emit_debug && coff_kept_debug(sec->name)) {
                /* CodeView 数据节（ADR-0282 D7）：原名输出，PE 写出时按
                 * IMAGE_SCN_CNT_INITIALIZED_DATA|MEM_READ|LNK_INFO 落节。 */
                merged = link_section_find_or_add(img, sec->name, 0x40000240u, align, false);
            } else if (link_sec_keep_name(img, sec->name)) {
                canon = sec->name;
            }
        }
        if (merged < 0) {
            merged = link_section_find_or_add(img, canon, out_flags(canon), align, sec->bss);
        }
        sec->merged = merged;
        sec->base = link_align_up((uint32_t)img->secs[merged].size, align);
        if (!link_section_append(img, merged, sec->bss ? NULL : sec->bytes, sec->size, align)) {
            diag_error_c("LK008", src, 0, "section '%s' is too large", sec->name);
            ok = false;
            break;
        }
    }

    if (ok && img->emit_debug) {
        uint32_t text_base = 0;
        for (uint16_t j = 0; j < node->nsec; j++) {
            if (node->secs[j].merged >= 0 && strcmp(node->secs[j].name, ".text") == 0) {
                text_base = (uint32_t)node->secs[j].base;
                break;
            }
        }
        for (uint16_t j = 0; j < node->nsec; j++) {
            CoffPendSec *sec = &node->secs[j];
            if (sec->merged >= 0 && sec->size > 0 && coff_kept_debug(sec->name)) {
                link_cv_chunk_add(img, sec->merged, (uint32_t)sec->base, sec->size, text_base);
            }
        }
    }

    uint32_t nsyms = node->nsyms;
    char **keys = NULL;
    bool *is_sec = NULL;
    int16_t *sym_sec = NULL;
    if (ok && nsyms > 0) {
        keys = (char **)tatum_xmalloc((size_t)nsyms * sizeof *keys);
        is_sec = (bool *)tatum_xmalloc((size_t)nsyms * sizeof *is_sec);
        sym_sec = (int16_t *)tatum_xmalloc((size_t)nsyms * sizeof *sym_sec);
        memset(keys, 0, (size_t)nsyms * sizeof *keys);
        memset(is_sec, 0, (size_t)nsyms * sizeof *is_sec);
        memset(sym_sec, 0, (size_t)nsyms * sizeof *sym_sec);
    }

    for (uint32_t i = 0; ok && i < nsyms; i++) {
        CoffPendSym *ps = &node->syms[i];
        if (!ps->primary) {
            continue;
        }
        const char *symname = ps->name;
        uint32_t value = ps->value;
        int16_t secnum = ps->secnum;
        uint16_t type = ps->type;
        uint8_t storage = ps->storage;
        sym_sec[i] = secnum;

        if (secnum > 0) {
            CoffPendSec *sec = &node->secs[secnum - 1];
            if (sec->dropped) {
                continue;
            }
            bool section_sym =
                storage == 3 && value == 0 && type == 0 && strcmp(symname, sec->name) == 0;
            if (section_sym) {
                is_sec[i] = true;
            } else {
                bool global = storage == 2;
                bool weak = storage == 105;
                char *key =
                    (global || weak) ? str_dup(symname) : link_sym_local_name(img->n_inputs, i);
                int bind = weak ? 2 : (global ? 1 : 0);
                if (global && sec->replace_leader) {
                    int existing = link_sym_find(img, key);
                    if (existing >= 0) {
                        img->syms[existing].sec = sec->merged;
                        img->syms[existing].off = sec->base + value;
                        keys[i] = key;
                        continue;
                    }
                }
                if (link_sym_add(img, key, sec->merged, sec->base + value, bind, global) < 0) {
                    free(key);
                    ok = false;
                    break;
                }
                keys[i] = key;
            }
        } else if (secnum == 0) {
            bool global = storage == 2;
            bool weak = storage == 105;
            if (value > 0 && global) {
                /* COMMON：分配未初始化空间。 */
                int bss = link_section_find_or_add(img, ".bss", 0xC0000080u, 16, true);
                uint64_t base = link_align_up((uint32_t)img->secs[bss].size, 16);
                if (!link_section_append(img, bss, NULL, value, 16)) {
                    ok = false;
                    break;
                }
                if (link_sym_add(img, symname, bss, base, 1, true) < 0) {
                    ok = false;
                    break;
                }
            } else if (link_sym_add(img, symname, -1, 0, weak ? 2 : 1, false) < 0) {
                ok = false;
                break;
            }
            keys[i] = str_dup(symname);
        } else if (secnum == -1) {
            char *key = storage == 3 ? link_sym_local_name(img->n_inputs, i) : str_dup(symname);
            if (link_sym_add(img, key, -2, value, storage == 3 ? 0 : 1, storage == 2) < 0) {
                free(key);
                ok = false;
                break;
            }
            keys[i] = key;
        }
    }

    for (uint16_t i = 0; ok && i < node->nsec; i++) {
        CoffPendSec *sec = &node->secs[i];
        if (sec->merged < 0 || node->nrelocs[i] == 0) {
            continue;
        }
        if (sec->bss) {
            diag_error_c("LK008", src, 0, "relocations in uninitialized section '%s'", sec->name);
            ok = false;
            break;
        }
        for (size_t r = 0; ok && r < node->nrelocs[i]; r++) {
            const CoffPendReloc *pr = &node->relocs[i][r];
            uint32_t vaddr = pr->vaddr;
            uint32_t symidx = pr->symidx;
            uint16_t type = pr->type;
            LinkRelocKind kind;
            size_t width = 0;
            if (!map_reloc(type, node->is64, &kind, &width)) {
                diag_error_c("LK008", src, 0, "unsupported COFF relocation type 0x%04x", type);
                ok = false;
                break;
            }
            if (symidx >= nsyms || vaddr + width > sec->size) {
                diag_error_c("LK002", src, 0, "bad relocation in section '%s'", sec->name);
                ok = false;
                break;
            }
            LinkOutSection *ms = &img->secs[sec->merged];
            uint64_t at = sec->base + vaddr;
            if (at + width > ms->size) {
                diag_error_c("LK008", src, 0, "relocation outside section '%s'", sec->name);
                ok = false;
                break;
            }
            int64_t addend = 0;
            if (width == 8) {
                addend = (int64_t)link_rd64(ms->data + at);
            } else if (width == 4) {
                addend = (int32_t)link_rd32(ms->data + at);
                if (node->is64 && type >= COFF_REL_REL32_1 && type <= COFF_REL_REL32_5) {
                    addend -= (int64_t)(type - COFF_REL_REL32);
                }
            } else {
                addend = (int16_t)link_rd16(ms->data + at);
            }

            char *key = keys ? keys[symidx] : NULL;
            char *owned_key = NULL;
            int target_sec = -1;
            if (!key && is_sec && is_sec[symidx]) {
                int16_t ssec = sym_sec[symidx];
                if (ssec <= 0 || (uint16_t)ssec > node->nsec || node->secs[ssec - 1].merged < 0) {
                    continue;
                }
                if (kind == LINK_R_SECTION || kind == LINK_R_SECREL) {
                    target_sec = node->secs[ssec - 1].merged;
                    if (kind == LINK_R_SECREL) {
                        /* Section-symbol SECREL: the field carries the offset inside
                         * the input section; add that section's merged base. */
                        addend += (int64_t)node->secs[ssec - 1].base;
                    }
                } else {
                    char tmp[64];
                    snprintf(tmp, sizeof tmp, "@sec.%u.%u", img->n_inputs, (unsigned)symidx);
                    owned_key = str_dup(tmp);
                    key = owned_key;
                    if (link_sym_add(img, key, node->secs[ssec - 1].merged,
                                     node->secs[ssec - 1].base, 0, false) < 0) {
                        free(owned_key);
                        ok = false;
                        break;
                    }
                }
            }
            if (!key && target_sec < 0) {
                free(owned_key);
                continue; /* 调试符号或已丢弃节 */
            }
            if (key) {
                int si = link_sym_find(img, key);
                if (si >= 0) {
                    img->syms[si].used = true;
                }
            }
            if (!link_reloc_add(img, sec->merged, kind, (uint32_t)(sec->base + vaddr), addend, key,
                                target_sec)) {
                free(owned_key);
                ok = false;
                break;
            }
            free(owned_key);
        }
    }

    if (keys) {
        for (uint32_t i = 0; i < nsyms; i++) {
            free(keys[i]);
        }
        free(keys);
    }
    free(is_sec);
    free(sym_sec);

    if (ok) {
        img->n_inputs++;
    }
    return ok;
}

bool link_coff_flush(LinkImage *img) {
    if (!img || img->n_pending_coff == 0) {
        return true;
    }
    bool ok = coff_select(img);
    for (size_t n = 0; ok && n < img->n_pending_coff; n++) {
        ok = coff_merge_node(img, &img->pending_coff[n]);
    }
    if (ok) {
        link_codeview_merge(img);
    }
    /* Winners point into pending nodes that are about to be freed. */
    for (size_t i = 0; i < img->n_comdats; i++) {
        img->comdats[i].winner = NULL;
    }
    coff_pending_clear(img);
    return ok;
}

bool link_coff_load_file(const char *path, LinkImage *img) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        diag_error_c("LK002", path, 0, "cannot open object file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot seek object file");
        return false;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot size object file");
        return false;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        diag_error_c("LK002", path, 0, "cannot rewind object file");
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)sz ? (size_t)sz : 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        diag_error_c("LK002", path, 0, "cannot read object file");
        return false;
    }
    bool ok = link_coff_load_mem(path, buf, got, img);
    free(buf);
    return ok;
}
