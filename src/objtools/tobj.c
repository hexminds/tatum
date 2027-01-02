/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tobj.c — lifecycle and spelling helpers for the object model (ADR-0314).

 * The loaders (objld_*.c) own the decoding; this file owns everything a
 * reporter asks of the model afterwards: destroying it, naming format /
 * machine / symbol classes, finding sections and symbols, and turning a raw
 * relocation type into the spelling printed by `-r`.
 */

#include "objtools/tobj.h"

#include "alloc.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

void tobj_init(Tobj *o) { memset(o, 0, sizeof *o); }

void tobj_free(Tobj *o) {
    if (!o) {
        return;
    }
    for (size_t i = 0; i < o->n_secs; i++) {
        free(o->secs[i].name);
        free(o->secs[i].data);
        free(o->secs[i].relocs);
    }
    free(o->secs);
    for (size_t i = 0; i < o->n_syms; i++) {
        free(o->syms[i].name);
    }
    free(o->syms);
    free(o->phdrs);
    for (size_t i = 0; i < o->n_segs; i++) {
        free(o->segs[i].name);
    }
    free(o->segs);
    free(o->cmds);
    free(o->macho_symtab_raw);
    free(o->macho_strtab_raw);
    free(o->coff_symtab_raw);
    free(o->coff_strtab_raw);
    free(o->pe_dos_stub);
    free(o->pe_opt_raw);
    free(o->omf_module);
    free(o->omf_recs);
    tobj_init(o);
}

const char *tobj_format_name(const Tobj *o) {
    if (!o) {
        return "unknown";
    }
    switch (o->fmt) {
    case TOBJ_FMT_ELF:
        if (o->cpu == TOBJ_CPU_X86_64) {
            return o->bits == 64 ? "elf64-x86-64" : "elf32-x86-64";
        }
        if (o->cpu == TOBJ_CPU_ARM64) {
            return o->bits == 64 ? "elf64-littleaarch64" : "elf32-littleaarch64";
        }
        if (o->cpu == TOBJ_CPU_ARM) {
            return "elf32-littlearm";
        }
        return o->bits == 64 ? "elf64-i386" : "elf32-i386";
    case TOBJ_FMT_COFF:
        if (o->is_pe_image) {
            switch (o->cpu) {
            case TOBJ_CPU_X86_64:
                return "pe-x86-64";
            case TOBJ_CPU_ARM64:
                return "pe-aarch64";
            case TOBJ_CPU_ARM:
                return "pei-arm";
            default:
                return "pei-i386";
            }
        }
        switch (o->cpu) {
        case TOBJ_CPU_X86_64:
            return "coff-x86-64";
        case TOBJ_CPU_ARM64:
            return "coff-aarch64";
        case TOBJ_CPU_ARM:
            return "coff-arm";
        default:
            return "coff-i386";
        }
    case TOBJ_FMT_MACHO: {
        const char *base = NULL;
        switch (o->cpu) {
        case TOBJ_CPU_X86_64:
            base = "mach-o-x86-64";
            break;
        case TOBJ_CPU_ARM64:
            base = "mach-o-arm64";
            break;
        case TOBJ_CPU_ARM:
            base = "mach-o-arm";
            break;
        default:
            base = "mach-o-i386";
            break;
        }
        return base;
    }
    case TOBJ_FMT_OMF:
        return o->bits == 32 ? "omf32" : "omf";
    case TOBJ_FMT_BIN:
        return "binary";
    default:
        return "unknown";
    }
}

const char *tobj_cpu_name(const Tobj *o) {
    if (!o) {
        return "unknown";
    }
    switch (o->cpu) {
    case TOBJ_CPU_I386:
        return "i386";
    case TOBJ_CPU_X86_64:
        return "x86-64";
    case TOBJ_CPU_ARM:
        return "arm";
    case TOBJ_CPU_ARM64:
        return "aarch64";
    default:
        break;
    }
    /* The caller must not keep this pointer beyond the next call, which is
     * fine for the reporters: they print it immediately. */
    static char hold[32];
    snprintf(hold, sizeof hold, "0x%x", o->raw_machine);
    return hold;
}

const char *tobj_bind_name(uint8_t bind) {
    switch (bind) {
    case TOBJ_BIND_LOCAL:
        return "LOCAL";
    case TOBJ_BIND_GLOBAL:
        return "GLOBAL";
    case TOBJ_BIND_WEAK:
        return "WEAK";
    default:
        return "UNKNOWN";
    }
}

const char *tobj_symtype_name(uint8_t type) {
    switch (type) {
    case TOBJ_TYPE_NOTYPE:
        return "NOTYPE";
    case TOBJ_TYPE_OBJECT:
        return "OBJECT";
    case TOBJ_TYPE_FUNC:
        return "FUNC";
    case TOBJ_TYPE_SECTION:
        return "SECTION";
    case TOBJ_TYPE_FILE:
        return "FILE";
    case TOBJ_TYPE_DEBUG:
        return "DEBUG";
    default:
        return "UNKNOWN";
    }
}

const char *tobj_vis_name(uint8_t vis) {
    switch (vis) {
    case TOBJ_VIS_DEFAULT:
        return "DEFAULT";
    case TOBJ_VIS_HIDDEN:
        return "HIDDEN";
    case TOBJ_VIS_PROTECTED:
        return "PROTECTED";
    case TOBJ_VIS_INTERNAL:
        return "INTERNAL";
    default:
        return "UNKNOWN";
    }
}

const TobjSection *tobj_section(const Tobj *o, uint32_t idx) {
    if (!o || idx >= o->n_secs) {
        return NULL;
    }
    return &o->secs[idx];
}

const char *tobj_section_name(const Tobj *o, uint32_t idx) {
    const TobjSection *s = tobj_section(o, idx);
    return s && s->name ? s->name : "(none)";
}

bool tobj_section_is_code(const Tobj *o, uint32_t idx) {
    const TobjSection *s = tobj_section(o, idx);
    return s && (s->flags & TOBJ_SEC_CODE) != 0 && s->data != NULL;
}

const TobjSymbol *tobj_symbol(const Tobj *o, uint32_t idx) {
    if (!o || idx >= o->n_syms) {
        return NULL;
    }
    return &o->syms[idx];
}

/* ---- relocation spellings ------------------------------------------------ */

static const char *const ELF64_RELOC_NAMES[] = {
    "NONE",         "64",           "PC32",      "GOT32",      "PLT32",
    "COPY",         "GLOB_DAT",     "JUMP_SLOT", "RELATIVE",   "GOTPCREL",
    "32",           "32S",          "16",        "PC16",       "8",
    "PC8",          "DTPMOD64",     "DTPOFF64",  "TPOFF64",    "TLSGD",
    "TLSLD",        "DTPOFF32",     "GOTTPOFF",  "TPOFF32",    "PC64",
    "GOTOFF64",     "GOTPC32",      "GOT64",     "GOTPCREL64", "GOTPC64",
    "GOTPLT64",     "PLTOFF64",     "SIZE32",    "SIZE64",     "GOTPC32_TLSDESC",
    "TLSDESC_CALL", "TLSDESC",      "IRELATIVE", "RELATIVE64", NULL,
    "GOTPCRELX",    "REX_GOTPCRELX"};

static const char *const ELF32_RELOC_NAMES[] = {"NONE",     "32",     "PC32",     "GOT32",
                                                "PLT32",    "COPY",   "GLOB_DAT", "JMP_SLOT",
                                                "RELATIVE", "GOTOFF", "GOTPC"};

static const char *const COFF_RELOC_NAMES[] = {
    "ABSOLUTE", "ADDR32",  "ADDR32NB", "SECREL",  "SECREL",   "REL32",
    "DIR32",    "DIR32NB", "SEG12",    "SECTION", "SECREL7",  "TOKEN",
    "SECREL7",  "SREL32",  "PAIR",     "SSPAN32", "SECREL16", "SREL16"};

static const char *const MACHO_RELOC_NAMES[] = {
    "VANILLA", "PAIR",       "SECTDIFF", "LOCAL_SECTDIFF", "PB_LA_PTR", "BRANCH", "GOT_LOAD",
    "GOT",     "SUBTRACTOR", "SIGNED_1", "SIGNED_2",       "SIGNED_4",  "TLV"};

static const char *const OMF_LOCAT_NAMES[] = {"OFF8",     "OFF16",        "BASE16",    "PTR16:16",
                                              "OFF8_HI",  "OFF16_LOADER", "UNKNOWN6",  "UNKNOWN7",
                                              "UNKNOWN8", "OFF32",        "UNKNOWN10", "PTR16:32"};

const char *tobj_reloc_name(const Tobj *o, uint32_t type, char *buf, size_t cap) {
    static char hold[64];
    const char *name = NULL;
    switch (o ? o->fmt : TOBJ_FMT_NONE) {
    case TOBJ_FMT_ELF: {
        const char *const *tbl = o->bits == 64 ? ELF64_RELOC_NAMES : ELF32_RELOC_NAMES;
        size_t n = o->bits == 64 ? sizeof ELF64_RELOC_NAMES / sizeof ELF64_RELOC_NAMES[0]
                                 : sizeof ELF32_RELOC_NAMES / sizeof ELF32_RELOC_NAMES[0];
        if (type < n) {
            name = tbl[type];
            if (name && o->bits == 64) {
                snprintf(hold, sizeof hold, "R_X86_64_%s", name);
                return hold;
            }
            if (name) {
                snprintf(hold, sizeof hold, "R_386_%s", name);
                return hold;
            }
        }
        break;
    }
    case TOBJ_FMT_COFF:
        if (type < sizeof COFF_RELOC_NAMES / sizeof COFF_RELOC_NAMES[0]) {
            snprintf(hold, sizeof hold, "IMAGE_REL_%s", COFF_RELOC_NAMES[type]);
            return hold;
        }
        break;
    case TOBJ_FMT_MACHO:
        if (o->bits == 64) {
            static const char *const MACHO64_RELOC_NAMES[] = {
                "UNSIGNED",   "SIGNED",   "BRANCH",   "GOT_LOAD", "GOT",
                "SUBTRACTOR", "SIGNED_1", "SIGNED_2", "SIGNED_4", "TLV"};
            if (type < sizeof MACHO64_RELOC_NAMES / sizeof MACHO64_RELOC_NAMES[0]) {
                snprintf(hold, sizeof hold, "X86_64_RELOC_%s", MACHO64_RELOC_NAMES[type]);
                return hold;
            }
        } else if (type < sizeof MACHO_RELOC_NAMES / sizeof MACHO_RELOC_NAMES[0]) {
            snprintf(hold, sizeof hold, "MACHO_%s", MACHO_RELOC_NAMES[type]);
            return hold;
        }
        break;
    case TOBJ_FMT_OMF:
        if (type < sizeof OMF_LOCAT_NAMES / sizeof OMF_LOCAT_NAMES[0]) {
            snprintf(hold, sizeof hold, "OMF_%s", OMF_LOCAT_NAMES[type]);
            return hold;
        }
        break;
    case TOBJ_FMT_BIN:
        return "none";
    default:
        return "unknown";
    }
    if (buf && cap) {
        snprintf(buf, cap, "%s type 0x%x", tobj_format_name(o), (unsigned)type);
        return buf;
    }
    snprintf(hold, sizeof hold, "type 0x%x", (unsigned)type);
    return hold;
}

/* ---- detection ---------------------------------------------------------- */

static bool has_prefix(const uint8_t *data, size_t len, const char *magic, size_t n) {
    return len >= n && memcmp(data, magic, n) == 0;
}

TobjFormat tobj_detect(const uint8_t *data, size_t len) {
    if (!data || len < 4) {
        return TOBJ_FMT_NONE;
    }
    /* Archives are handled by the caller (they fan out to their members). */
    if (has_prefix(data, len, "!<arch>\n", 8)) {
        return TOBJ_FMT_NONE;
    }
    if (has_prefix(data, len,
                   "\x7f"
                   "ELF",
                   4)) {
        return TOBJ_FMT_ELF;
    }
    if (has_prefix(data, len, "MZ", 2)) {
        return TOBJ_FMT_COFF; /* PE image: the COFF loader validates e_lfanew */
    }
    /* Mach-O 32/64, either byte order; FAT images are rejected by the loader
     * with OD012 (ADR-0314 D6: no fat/universal handling). */
    if (len >= 4) {
        uint32_t be = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
                      ((uint32_t)data[2] << 8) | data[3];
        if (be == 0xfeedfaceu || be == 0xfeedfacfu || be == 0xcefaedfeu || be == 0xcffaedfeu) {
            return TOBJ_FMT_MACHO;
        }
        if (be == 0xcafebabeu || be == 0xbebafecau) {
            return TOBJ_FMT_MACHO; /* FAT: detected, then rejected as OD012 */
        }
    }
    /* OMF: records start with a type byte >= 0x80 followed by a length word. */
    if (data[0] == 0x80 && len >= 4) {
        uint32_t reclen = (uint32_t)data[1] | ((uint32_t)data[2] << 8);
        if (reclen >= 1 && reclen + 3 <= len) {
            return TOBJ_FMT_OMF;
        }
    }
    /* COFF relocatable object: known machine word + plausible section table. */
    if (len >= 20) {
        uint16_t machine = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
        uint16_t nsec = (uint16_t)data[2] | ((uint16_t)data[3] << 8);
        uint16_t optsize = (uint16_t)data[16] | ((uint16_t)data[17] << 8);
        if ((machine == 0x014cu || machine == 0x8664u || machine == 0x01c0u || machine == 0x01c2u ||
             machine == 0x01c4u || machine == 0xaa64u) &&
            nsec > 0 && (size_t)20 + optsize + (size_t)nsec * 40 <= len) {
            return TOBJ_FMT_COFF;
        }
    }
    return TOBJ_FMT_BIN;
}
