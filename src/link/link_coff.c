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

typedef struct {
    char *name;
    uint32_t size;
    uint32_t raw_ptr;
    uint32_t rel_ptr;
    uint32_t virt_size;
    uint16_t nrel;
    uint32_t flags;
    bool bss;
    bool dropped;
    int merged;
    uint64_t base;
} CSection;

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

static bool coff_dropped(const char *name, uint32_t flags) {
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

bool link_coff_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img) {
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

    CSection *cs = (CSection *)tatum_xmalloc((nsec ? (size_t)nsec : 1) * sizeof *cs);
    memset(cs, 0, (nsec ? (size_t)nsec : 1) * sizeof *cs);

    bool ok = true;
    for (uint16_t i = 0; ok && i < nsec; i++) {
        const uint8_t *sh = data + shoff + (size_t)i * 40;
        cs[i].name = coff_name(sh, strtab, strsize);
        if (!cs[i].name) {
            diag_error_c("LK002", src, 0, "bad section name");
            ok = false;
            break;
        }
        cs[i].virt_size = link_rd32(sh + 8);
        cs[i].size = link_rd32(sh + 16);
        cs[i].raw_ptr = link_rd32(sh + 20);
        cs[i].rel_ptr = link_rd32(sh + 24);
        cs[i].nrel = link_rd16(sh + 32);
        cs[i].flags = link_rd32(sh + 36);
        cs[i].bss = (cs[i].flags & COFF_SEC_UNINIT) != 0 || cs[i].raw_ptr == 0;
        if (cs[i].bss && cs[i].size == 0) {
            cs[i].size = cs[i].virt_size;
        }
        if (!cs[i].bss && cs[i].size > 0 && !in_range(cs[i].raw_ptr, cs[i].size, len)) {
            diag_error_c("LK002", src, 0, "section '%s' raw data is out of range", cs[i].name);
            ok = false;
            break;
        }
        if (cs[i].nrel > 0 && !in_range(cs[i].rel_ptr, (size_t)cs[i].nrel * 10, len)) {
            diag_error_c("LK002", src, 0, "section '%s' relocation table is out of range",
                         cs[i].name);
            ok = false;
            break;
        }
        if (coff_dropped(cs[i].name, cs[i].flags)) {
            cs[i].dropped = true;
            cs[i].merged = -1;
            continue;
        }
        if (img->kex && cs[i].size && (cs[i].flags & 0xA0000000u) == 0xA0000000u) {
            diag_error_c("LK008", src, 0, "KEX section '%s' is writable and executable",
                         cs[i].name);
            ok = false;
            break;
        }
    }

    /* COMDAT selection rules (IMAGE_SCN_LNK_COMDAT, ADR-0270 Slice C / TC-447):
     * 1=NODUPLICATES (let link_sym_add report LK004), 2=ANY (drop dup),
     * 3=SAME_SIZE (drop iff size matches else LK004), 4=EXACT_MATCH (drop iff
     * size and bytes match else LK004), 5=ASSOCIATIVE (drop iff assoc section
     * is dropped), 6=LARGEST (keep larger; redirect leader symbol if newer is
     * strictly larger). */
    bool *comdat_replace = NULL;
    if (ok && nsyms > 0) {
        size_t nsc = nsec ? (size_t)nsec : 1;
        uint8_t *comdat_sel = (uint8_t *)tatum_xmalloc(nsc * sizeof *comdat_sel);
        uint16_t *comdat_assoc = (uint16_t *)tatum_xmalloc(nsc * sizeof *comdat_assoc);
        char **comdat_sym = (char **)tatum_xmalloc(nsc * sizeof *comdat_sym);
        comdat_replace = (bool *)tatum_xmalloc(nsc * sizeof *comdat_replace);
        memset(comdat_sel, 0, nsc * sizeof *comdat_sel);
        memset(comdat_assoc, 0, nsc * sizeof *comdat_assoc);
        memset(comdat_sym, 0, nsc * sizeof *comdat_sym);
        memset(comdat_replace, 0, nsc * sizeof *comdat_replace);
        for (uint32_t i = 0; i < nsyms;) {
            const uint8_t *ent = data + symoff + (size_t)i * 18;
            uint8_t naux = ent[17];
            if ((size_t)i + 1 + naux > nsyms) {
                break;
            }
            int16_t secnum = (int16_t)link_rd16(ent + 12);
            uint8_t storage = ent[16];
            if (secnum > 0 && (uint16_t)secnum <= nsec &&
                (cs[secnum - 1].flags & COFF_SEC_COMDAT)) {
                size_t si_sec = (size_t)(secnum - 1);
                if (storage == 3 && naux >= 1 && comdat_sel[si_sec] == 0) {
                    const uint8_t *aux = ent + 18;
                    comdat_assoc[si_sec] = link_rd16(aux + 12);
                    comdat_sel[si_sec] = aux[14];
                } else if (storage == 2 && !comdat_sym[si_sec]) {
                    comdat_sym[si_sec] = coff_name(ent, strtab, strsize);
                }
            }
            i += 1 + naux;
        }
        for (uint16_t i = 0; ok && i < nsec; i++) {
            if (!(cs[i].flags & COFF_SEC_COMDAT) || cs[i].dropped || !comdat_sym[i]) {
                continue;
            }
            uint8_t sel = comdat_sel[i];
            if (sel == 1 || sel == 5) {
                continue; /* NODUPLICATES reports LK004 in link_sym_add; ASSOCIATIVE handled below
                           */
            }
            int existing = link_sym_find(img, comdat_sym[i]);
            int rec_idx = -1;
            for (size_t c = 0; c < img->n_comdats; c++) {
                if (strcmp(img->comdats[c].name, comdat_sym[i]) == 0) {
                    rec_idx = (int)c;
                    break;
                }
            }
            if (existing >= 0 && img->syms[existing].sec >= 0) {
                if (rec_idx >= 0) {
                    LinkComdat *rec = &img->comdats[rec_idx];
                    if (sel == 3 && cs[i].size != rec->size) {
                        diag_error_c("LK004", src, 0, "COMDAT '%s' size mismatch (%u vs %u)",
                                     comdat_sym[i], (unsigned)cs[i].size, (unsigned)rec->size);
                        ok = false;
                        break;
                    }
                    if (sel == 4) {
                        bool same_sz = cs[i].size == rec->size;
                        bool same_bytes = false;
                        if (same_sz) {
                            if (cs[i].bss || cs[i].size == 0) {
                                same_bytes = (rec->data == NULL);
                            } else if (rec->data) {
                                same_bytes =
                                    memcmp(data + cs[i].raw_ptr, rec->data, cs[i].size) == 0;
                            }
                        }
                        if (!same_sz || !same_bytes) {
                            diag_error_c("LK004", src, 0, "COMDAT '%s' content mismatch",
                                         comdat_sym[i]);
                            ok = false;
                            break;
                        }
                    }
                    if (sel == 6 && cs[i].size > rec->size) {
                        rec->size = cs[i].size;
                        free(rec->data);
                        rec->data = NULL;
                        if (!cs[i].bss && cs[i].size > 0) {
                            rec->data = (uint8_t *)tatum_xmalloc(cs[i].size);
                            memcpy(rec->data, data + cs[i].raw_ptr, cs[i].size);
                        }
                        comdat_replace[i] = true;
                        continue;
                    }
                }
                cs[i].dropped = true;
                cs[i].merged = -1;
            } else if (rec_idx < 0) {
                if (img->n_comdats == img->cap_comdats) {
                    size_t cap = img->cap_comdats ? img->cap_comdats * 2 : 8;
                    img->comdats =
                        (LinkComdat *)tatum_xrealloc(img->comdats, cap * sizeof *img->comdats);
                    img->cap_comdats = cap;
                }
                LinkComdat *rec = &img->comdats[img->n_comdats++];
                rec->name = str_dup(comdat_sym[i]);
                rec->sel = sel;
                rec->size = cs[i].size;
                rec->data = NULL;
                if (!cs[i].bss && cs[i].size > 0) {
                    rec->data = (uint8_t *)tatum_xmalloc(cs[i].size);
                    memcpy(rec->data, data + cs[i].raw_ptr, cs[i].size);
                }
            }
        }
        /* Propagate drops to IMAGE_COMDAT_SELECT_ASSOCIATIVE(5) sections. */
        if (ok) {
            bool changed = true;
            while (changed) {
                changed = false;
                for (uint16_t i = 0; i < nsec; i++) {
                    if (cs[i].dropped || !(cs[i].flags & COFF_SEC_COMDAT) || comdat_sel[i] != 5) {
                        continue;
                    }
                    uint16_t a = comdat_assoc[i];
                    if (a > 0 && a <= nsec && cs[a - 1].dropped) {
                        cs[i].dropped = true;
                        cs[i].merged = -1;
                        changed = true;
                    }
                }
            }
        }
        for (uint16_t i = 0; i < nsec; i++) {
            free(comdat_sym[i]);
        }
        free(comdat_sym);
        free(comdat_assoc);
        free(comdat_sel);
    }

    for (uint16_t i = 0; ok && i < nsec; i++) {
        if (cs[i].dropped) {
            continue;
        }
        const char *canon = coff_canon(cs[i].name, cs[i].flags);
        if (link_sec_is_first(img, cs[i].name)) {
            canon = cs[i].name;
        }
        uint32_t align = coff_align(cs[i].flags);
        int merged = link_section_find_or_add(img, canon, out_flags(canon), align, cs[i].bss);
        cs[i].merged = merged;
        cs[i].base = link_align_up((uint32_t)img->secs[merged].size, align);
        if (!link_section_append(img, merged, cs[i].bss ? NULL : data + cs[i].raw_ptr, cs[i].size,
                                 align)) {
            diag_error_c("LK008", src, 0, "section '%s' is too large", cs[i].name);
            ok = false;
            break;
        }
    }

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

    for (uint32_t i = 0; ok && i < nsyms;) {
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
        sym_sec[i] = secnum;

        if (secnum > 0) {
            if ((uint16_t)secnum > nsec) {
                diag_error_c("LK002", src, 0, "symbol '%s' has invalid section %d", symname,
                             (int)secnum);
                free(symname);
                ok = false;
                break;
            }
            const CSection *sec = &cs[secnum - 1];
            if (sec->dropped) {
                free(symname);
                i += 1 + naux;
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
                if (global && comdat_replace && comdat_replace[secnum - 1]) {
                    int existing = link_sym_find(img, key);
                    if (existing >= 0) {
                        img->syms[existing].sec = sec->merged;
                        img->syms[existing].off = sec->base + value;
                        keys[i] = key;
                        free(symname);
                        i += 1 + naux;
                        continue;
                    }
                }
                if (link_sym_add(img, key, sec->merged, sec->base + value, bind, global) < 0) {
                    free(key);
                    free(symname);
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
                    free(symname);
                    ok = false;
                    break;
                }
                if (link_sym_add(img, symname, bss, base, 1, true) < 0) {
                    free(symname);
                    ok = false;
                    break;
                }
            } else if (link_sym_add(img, symname, -1, 0, weak ? 2 : 1, false) < 0) {
                free(symname);
                ok = false;
                break;
            }
            keys[i] = str_dup(symname);
        } else if (secnum == -1) {
            char *key = storage == 3 ? link_sym_local_name(img->n_inputs, i) : str_dup(symname);
            if (link_sym_add(img, key, -2, value, storage == 3 ? 0 : 1, storage == 2) < 0) {
                free(key);
                free(symname);
                ok = false;
                break;
            }
            keys[i] = key;
        }
        free(symname);
        i += 1 + naux;
    }

    for (uint16_t i = 0; ok && i < nsec; i++) {
        if (cs[i].merged < 0 || cs[i].nrel == 0) {
            continue;
        }
        if (cs[i].bss) {
            diag_error_c("LK008", src, 0, "relocations in uninitialized section '%s'", cs[i].name);
            ok = false;
            break;
        }
        for (uint16_t r = 0; ok && r < cs[i].nrel; r++) {
            const uint8_t *rp = data + cs[i].rel_ptr + (size_t)r * 10;
            uint32_t vaddr = link_rd32(rp + 0);
            uint32_t symidx = link_rd32(rp + 4);
            uint16_t type = link_rd16(rp + 8);
            LinkRelocKind kind;
            size_t width = 0;
            if (!map_reloc(type, is64, &kind, &width)) {
                diag_error_c("LK008", src, 0, "unsupported COFF relocation type 0x%04x", type);
                ok = false;
                break;
            }
            if (symidx >= nsyms || vaddr + width > cs[i].size) {
                diag_error_c("LK002", src, 0, "bad relocation in section '%s'", cs[i].name);
                ok = false;
                break;
            }
            LinkOutSection *ms = &img->secs[cs[i].merged];
            uint64_t at = cs[i].base + vaddr;
            if (at + width > ms->size) {
                diag_error_c("LK008", src, 0, "relocation outside section '%s'", cs[i].name);
                ok = false;
                break;
            }
            int64_t addend = 0;
            if (width == 8) {
                addend = (int64_t)link_rd64(ms->data + at);
            } else if (width == 4) {
                addend = (int32_t)link_rd32(ms->data + at);
                if (is64 && type >= COFF_REL_REL32_1 && type <= COFF_REL_REL32_5) {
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
                if (ssec <= 0 || (uint16_t)ssec > nsec || cs[ssec - 1].merged < 0) {
                    continue;
                }
                if (kind == LINK_R_SECTION || kind == LINK_R_SECREL) {
                    target_sec = cs[ssec - 1].merged;
                } else {
                    char tmp[64];
                    snprintf(tmp, sizeof tmp, "@sec.%u.%u", img->n_inputs, (unsigned)symidx);
                    owned_key = str_dup(tmp);
                    key = owned_key;
                    if (link_sym_add(img, key, cs[ssec - 1].merged, cs[ssec - 1].base, 0, false) <
                        0) {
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
            if (!link_reloc_add(img, cs[i].merged, kind, (uint32_t)(cs[i].base + vaddr), addend,
                                key, target_sec)) {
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
    free(comdat_replace);
    for (uint16_t i = 0; i < nsec; i++) {
        free(cs[i].name);
    }
    free(cs);

    if (ok) {
        img->n_inputs++;
    }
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
