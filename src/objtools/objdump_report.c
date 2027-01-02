/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objdump_report.c — table and listing printers for `tatum-objdump`
 * (ADR-0314 D3/D4, TC-537).
 *
 * Layout rules (manual `docs/reference/tatum-objdump.md` states the same):
 * one item per line, lowercase hex without `0x` inside tables, addresses
 * zero-padded to the width derived from the class (4/8/16 digits), one
 * column header per table, and `(none)` for an empty table so that "empty"
 * and "not printed" stay distinguishable.
 */

#include "objtools/objdump_report.h"

#include "lang_disasm.h"
#include "theme.h"

#include <inttypes.h>
#include <string.h>

static const char *phdr_type_name(uint32_t type) {
    switch (type) {
    case 0:
        return "NULL";
    case 1:
        return "LOAD";
    case 2:
        return "DYNAMIC";
    case 3:
        return "INTERP";
    case 4:
        return "NOTE";
    case 6:
        return "PHDR";
    case 7:
        return "TLS";
    case 0x6474e550:
        return "GNU_EH_FRAME";
    case 0x6474e551:
        return "GNU_STACK";
    case 0x6474e552:
        return "GNU_RELRO";
    case 0x6474e553:
        return "GNU_PROPERTY";
    default:
        return "UNKNOWN";
    }
}

static const char *load_command_name(uint32_t cmd) {
    switch (cmd) {
    case 0x1:
        return "LC_SEGMENT";
    case 0x2:
        return "LC_SYMTAB";
    case 0x3:
        return "LC_SYMSEG";
    case 0x4:
        return "LC_THREAD";
    case 0xb:
        return "LC_DYSYMTAB";
    case 0xc:
        return "LC_LOAD_DYLIB";
    case 0x19:
        return "LC_SEGMENT_64";
    case 0x1d:
        return "LC_CODE_SIGNATURE";
    case 0x22:
        return "LC_DYLD_INFO";
    case 0x80000022:
        return "LC_DYLD_INFO_ONLY";
    case 0x80000028:
        return "LC_MAIN";
    default:
        return "LC_UNKNOWN";
    }
}

static const char *omf_record_name(unsigned type) {
    switch (type) {
    case 0x80:
        return "THEADR";
    case 0x82:
        return "LHEADR";
    case 0x88:
        return "COMENT";
    case 0x8a:
        return "MODEND";
    case 0x8b:
        return "MODEND32";
    case 0x8c:
        return "EXTDEF";
    case 0x90:
        return "PUBDEF";
    case 0x91:
        return "PUBDEF32";
    case 0x96:
        return "LNAMES";
    case 0x98:
        return "SEGDEF";
    case 0x99:
        return "SEGDEF32";
    case 0x9a:
        return "GRPDEF";
    case 0x9c:
        return "FIXUPP";
    case 0x9d:
        return "FIXUPP32";
    case 0xa0:
        return "LEDATA";
    case 0xa1:
        return "LEDATA32";
    case 0xa2:
        return "LIDATA";
    case 0xa3:
        return "LIDATA32";
    case 0xb0:
        return "COMDEF";
    default:
        return "UNKNOWN";
    }
}

static const char *fmt_name(const Tobj *o) { return tobj_format_name(o); }

static const char *cpu_name(const Tobj *o) { return tobj_cpu_name(o); }

static int obj_digits(const Tobj *o, const ObjDumpOptions *opt) {
    int bits = opt->bits ? opt->bits : o->bits;
    if (bits <= 0) {
        bits = 64;
    }
    return lang_disasm_addr_digits(bits);
}

static void print_addr(FILE *out, uint64_t v, int digits) { fprintf(out, "%0*" PRIx64, digits, v); }

static const char *section_name(const Tobj *o, uint32_t idx) {
    if (idx < o->n_secs) {
        return o->secs[idx].name ? o->secs[idx].name : "";
    }
    switch (idx) {
    case TOBJ_SHN_UNDEF:
        return "UNDEF";
    case TOBJ_SHN_ABS:
        return "ABS";
    case TOBJ_SHN_COMMON:
        return "COM";
    default:
        return "?";
    }
}

static int section_index_of(const Tobj *o, const char *name) {
    for (size_t i = 0; i < o->n_secs; i++) {
        if (o->secs[i].name && strcmp(o->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static bool section_selected(const ObjDumpOptions *opt, const char *name) {
    if (!opt->sections || opt->n_sections == 0) {
        return true;
    }
    for (size_t i = 0; i < opt->n_sections; i++) {
        if (opt->sections[i] && name && strcmp(opt->sections[i], name) == 0) {
            return true;
        }
    }
    return false;
}

static void put_section_flags(FILE *out, const TobjSection *s) {
    const char *sep = "";
    if (s->flags & TOBJ_SEC_CODE) {
        fputs("CODE", out);
        sep = ", ";
    }
    if (s->flags & TOBJ_SEC_DATA) {
        fprintf(out, "%sDATA", sep);
        sep = ", ";
    }
    if (s->flags & TOBJ_SEC_RODATA) {
        fprintf(out, "%sREADONLY", sep);
        sep = ", ";
    }
    if (s->flags & TOBJ_SEC_BSS) {
        fprintf(out, "%sBSS", sep);
        sep = ", ";
    }
    if (s->flags & TOBJ_SEC_DEBUG) {
        fprintf(out, "%sDEBUG", sep);
        sep = ", ";
    }
    if (s->flags & TOBJ_SEC_TLS) {
        fprintf(out, "%sTLS", sep);
        sep = ", ";
    }
    if (sep[0] == '\0') {
        fputs("NONE", out);
    }
}

/* ---------------------------------------------------------------- headers */

static void report_file_headers(FILE *out, const Tobj *o, const char *path,
                                const ObjDumpOptions *opt) {
    int digits = obj_digits(o, opt);
    fprintf(out, "%s:     file format %s\n", path ? path : "-", fmt_name(o));
    fprintf(out, "architecture: %s, flags 0x%08" PRIx32 "\n", cpu_name(o), o->file_flags);
    fputs("start address ", out);
    print_addr(out, o->entry, digits);
    fputc('\n', out);
}

static void report_private_headers(FILE *out, const Tobj *o, const ObjDumpOptions *opt) {
    int digits = obj_digits(o, opt);
    switch (o->fmt) {
    case TOBJ_FMT_ELF:
        fputs("Program headers:\n", out);
        if (o->n_phdrs == 0) {
            fputs("(none)\n", out);
            break;
        }
        fputs("Idx Type       Offset     VirtAddr   FileSiz    MemSiz     Flg Align\n", out);
        for (size_t i = 0; i < o->n_phdrs; i++) {
            const TobjPhdr *p = &o->phdrs[i];
            fprintf(out, "%3zu %-10s %08" PRIx64 " ", i, phdr_type_name(p->type), p->offset);
            print_addr(out, p->vaddr, digits);
            fputc(' ', out);
            print_addr(out, p->filesz, digits);
            fputc(' ', out);
            print_addr(out, p->memsz, digits);
            fprintf(out, "  %c%c%c %" PRIu64 "\n", (p->flags & 4) ? 'R' : '-',
                    (p->flags & 2) ? 'W' : '-', (p->flags & 1) ? 'E' : '-', p->align);
        }
        break;
    case TOBJ_FMT_COFF:
        fprintf(out, "PE magic 0x%04" PRIx32 ", image base 0x%" PRIx64 "\n", o->pe_magic,
                o->image_base);
        fprintf(out, "section alignment 0x%" PRIx32 ", file alignment 0x%" PRIx32 "\n",
                o->pe_align_section, o->pe_align_file);
        fprintf(out, "subsystem 0x%" PRIx32 ", dll characteristics 0x%" PRIx32 "\n",
                o->pe_subsystem, o->pe_dll_chars);
        fprintf(out, "timestamp 0x%08" PRIx32 ", symbols %" PRIu32 " at 0x%" PRIx32 "\n",
                o->coff_timestamp, o->coff_nsyms, o->coff_symoff);
        fputs("Data directories:\n", out);
        if (o->n_dirs == 0) {
            fputs("(none)\n", out);
            break;
        }
        for (size_t i = 0; i < o->n_dirs; i++) {
            fprintf(out, " %2zu 0x%" PRIx64 " size 0x%" PRIx64 "\n", i, o->dirs[i].addr,
                    o->dirs[i].size);
        }
        break;
    case TOBJ_FMT_MACHO:
        fputs("Load commands:\n", out);
        if (o->n_cmds == 0) {
            fputs("(none)\n", out);
            break;
        }
        for (size_t i = 0; i < o->n_cmds; i++) {
            fprintf(out, " %2zu %-14s cmdsize %" PRIu32 "\n", i, load_command_name(o->cmds[i].cmd),
                    o->cmds[i].cmdsize);
        }
        if (o->n_segs) {
            fputs("Segments:\n", out);
            for (size_t i = 0; i < o->n_segs; i++) {
                const TobjSegment *s = &o->segs[i];
                fprintf(out, " %2zu %-12s vm ", i, s->name ? s->name : "");
                print_addr(out, s->vmaddr, digits);
                fputs(" size ", out);
                print_addr(out, s->vmsize, digits);
                fprintf(out, " fileoff 0x%" PRIx64 " filesize 0x%" PRIx64 " nsects %" PRIu32 "\n",
                        s->fileoff, s->filesize, s->nsects);
            }
        }
        break;
    case TOBJ_FMT_OMF:
        fprintf(out, "module %s\n", o->omf_module ? o->omf_module : "(none)");
        fputs("OMF records:\n", out);
        if (o->n_omf_recs == 0) {
            fputs("(none)\n", out);
            break;
        }
        for (size_t i = 0; i < o->n_omf_recs; i++) {
            const TobjOmfRec *r = &o->omf_recs[i];
            fprintf(out, " %08" PRIx32 " %-10s %" PRIu32 "\n", r->offset, omf_record_name(r->type),
                    r->len);
        }
        break;
    case TOBJ_FMT_BIN:
        fputs("Flat binary: no private headers.\n", out);
        break;
    default:
        fputs("(none)\n", out);
        break;
    }
}

static void report_section_headers(FILE *out, const Tobj *o, const ObjDumpOptions *opt) {
    int digits = obj_digits(o, opt);
    fputs("Sections:\n", out);
    bool any = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        if (!section_selected(opt, o->secs[i].name)) {
            continue;
        }
        if (!any) {
            fputs(
                "Idx Name                     Size      VMA               File off  Algn  Flags\n",
                out);
            any = true;
        }
        const TobjSection *s = &o->secs[i];
        fprintf(out, "%3zu %-24s ", i, s->name ? s->name : "");
        print_addr(out, s->size, digits);
        fputs("  ", out);
        print_addr(out, s->addr, digits);
        fprintf(out, "  %08" PRIx64 "  2**%u  ", s->offset,
                s->addralign ? (unsigned)s->addralign : 0u);
        put_section_flags(out, s);
        fputc('\n', out);
    }
    if (!any) {
        fputs("(none)\n", out);
    }
}

/* ---------------------------------------------------------------- symbols */

static char bind_char(const TobjSymbol *s) {
    switch (s->bind) {
    case TOBJ_BIND_LOCAL:
        return 'l';
    case TOBJ_BIND_GLOBAL:
        return 'g';
    case TOBJ_BIND_WEAK:
        return 'w';
    default:
        return '?';
    }
}

static char type_char(const TobjSymbol *s) {
    switch (s->type) {
    case TOBJ_TYPE_FUNC:
        return 'F';
    case TOBJ_TYPE_OBJECT:
        return 'O';
    case TOBJ_TYPE_SECTION:
        return 'S';
    case TOBJ_TYPE_FILE:
        return 'f';
    case TOBJ_TYPE_DEBUG:
        return 'd';
    case TOBJ_TYPE_NOTYPE:
        return ' ';
    default:
        return '?';
    }
}

static void report_symbols(FILE *out, const Tobj *o, const ObjDumpOptions *opt, bool dynamic) {
    int digits = obj_digits(o, opt);
    fputs(dynamic ? "DYNAMIC SYMBOL TABLE:\n" : "SYMBOL TABLE:\n", out);
    bool any = false;
    for (size_t i = 0; i < o->n_syms; i++) {
        const TobjSymbol *s = &o->syms[i];
        if ((s->table != 0) != dynamic) {
            continue;
        }
        /* `-j` narrows the listing to symbols of the named sections; a
         * symbol without a section (UNDEF/ABS/COM) is only listed when no
         * filter was given. */
        if (opt->sections && opt->n_sections) {
            if (s->shndx >= o->n_secs || !section_selected(opt, section_name(o, s->shndx))) {
                continue;
            }
        }
        if (!any) {
            fputs("Value            Flg Type  Section                 Size             Name\n",
                  out);
            any = true;
        }
        print_addr(out, s->value, digits);
        fprintf(out, " %c%c  %-6s %-23s ", bind_char(s), type_char(s), tobj_symtype_name(s->type),
                section_name(o, s->shndx));
        print_addr(out, s->size, digits);
        fprintf(out, " %s\n", s->name ? s->name : "");
    }
    if (!any) {
        fputs("(none)\n", out);
    }
}

/* ------------------------------------------------------------ relocations */

static void report_relocs(FILE *out, const Tobj *o, const ObjDumpOptions *opt) {
    int digits = obj_digits(o, opt);
    bool any = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!section_selected(opt, s->name)) {
            continue;
        }
        if (opt->sections && opt->n_sections && s->n_relocs == 0) {
            continue;
        }
        char name[64];
        fprintf(out, "RELOCATION RECORDS FOR [%s]:\n", s->name ? s->name : "");
        if (s->n_relocs == 0) {
            fputs("(none)\n", out);
            continue;
        }
        fputs("OFFSET           TYPE              VALUE\n", out);
        any = true;
        for (size_t r = 0; r < s->n_relocs; r++) {
            const TobjReloc *rel = &s->relocs[r];
            print_addr(out, rel->offset, digits);
            fprintf(out, " %-17s ", tobj_reloc_name(o, rel->type, name, sizeof name));
            if (rel->sym != TOBJ_SYM_NONE && rel->sym < o->n_syms && o->syms[rel->sym].name) {
                fputs(o->syms[rel->sym].name, out);
            } else if (rel->addend) {
                fprintf(out, "%+" PRId64, rel->addend);
            } else {
                fputc('-', out);
            }
            fputc('\n', out);
        }
    }
    if (!any && !(opt->sections && opt->n_sections)) {
        fputs("(no relocation sections)\n", out);
    }
}

/* ------------------------------------------------------------- hex dumping */

static void report_contents(FILE *out, const Tobj *o, const ObjDumpOptions *opt) {
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!section_selected(opt, s->name)) {
            continue;
        }
        fprintf(out, "Contents of section %s:\n", s->name ? s->name : "");
        if (!s->data || s->data_len == 0) {
            fputs("(none)\n", out);
            continue;
        }
        for (size_t off = 0; off < s->data_len; off += 16) {
            size_t n = s->data_len - off < 16 ? s->data_len - off : 16;
            fprintf(out, " %04zx ", (size_t)s->addr + off);
            for (size_t b = 0; b < 16; b++) {
                if (b < n) {
                    fprintf(out, "%02x", s->data[off + b]);
                } else {
                    fputs("  ", out);
                }
                if (b % 4 == 3) {
                    fputc(' ', out);
                }
            }
            fputc(' ', out);
            for (size_t b = 0; b < n; b++) {
                unsigned char c = s->data[off + b];
                fputc(c >= 0x20 && c < 0x7f ? (int)c : '.', out);
            }
            fputc('\n', out);
        }
    }
}

/* ----------------------------------------------------------- disassembly */

static void disassemble_section(FILE *out, const Tobj *o, const TobjSection *s,
                                const ObjDumpOptions *opt, int enabled) {
    TatumTheme theme;
    theme_defaults(&theme);
    int bits = opt->bits ? opt->bits : o->bits;
    int digits = lang_disasm_addr_digits(bits);
    uint64_t base = opt->base_given ? opt->base : s->addr;
    fprintf(out, "Disassembly of section %s:\n\n", s->name ? s->name : "");
    size_t off = 0;
    while (off < s->data_len) {
        LangDisasmInsn ins;
        memset(&ins, 0, sizeof ins);
        int len = lang_disasm_one(s->data + off, s->data_len - off, bits, base + off, &ins);
        if (len <= 0 || (size_t)len > s->data_len - off) {
            len = 1;
        }
        if (enabled) {
            lang_disasm_print_row_themed(out, &theme, 1, digits, base + off, s->data + off, len,
                                         &ins);
        } else {
            lang_disasm_print_row(out, digits, base + off, s->data + off, len, &ins);
        }
        off += (size_t)len;
    }
    fputc('\n', out);
}

static void report_disassembly(FILE *out, const Tobj *o, const ObjDumpOptions *opt, int enabled) {
    bool any = false;
    for (size_t i = 0; i < o->n_secs; i++) {
        const TobjSection *s = &o->secs[i];
        if (!s->data || s->data_len == 0) {
            continue;
        }
        if (opt->disasm_section) {
            if (!s->name || strcmp(s->name, opt->disasm_section) != 0) {
                continue;
            }
        } else if (!opt->disassemble_all && (s->flags & TOBJ_SEC_CODE) == 0) {
            continue;
        } else if (!section_selected(opt, s->name)) {
            continue;
        }
        disassemble_section(out, o, s, opt, enabled);
        any = true;
    }
    if (!any) {
        fputs("(no section to disassemble)\n", out);
    }
}

/* ----------------------------------------------------------------- public */

bool objdump_wants_anything(const ObjDumpOptions *opt) {
    return opt->disassemble || opt->disassemble_all || opt->section_headers || opt->all_headers ||
           opt->file_headers || opt->private_headers || opt->syms || opt->dynamic_syms ||
           opt->reloc || opt->dynamic_reloc || opt->full_contents || opt->disasm_section != NULL;
}

void objdump_member_banner(FILE *out, const char *name) {
    fprintf(out, "\nMember %s:\n\n", name ? name : "");
}

void objdump_report(FILE *out, const Tobj *o, const char *path, const ObjDumpOptions *opt) {
    TatumTheme theme;
    theme_defaults(&theme);
    bool vt_failed = false;
    int enabled = theme_stream_enabled(stdout, opt->color, &vt_failed) ? 1 : 0;
    (void)vt_failed;

    if (opt->file_headers || opt->all_headers) {
        report_file_headers(out, o, path, opt);
    }
    if (opt->private_headers || opt->all_headers) {
        report_private_headers(out, o, opt);
    }
    if (opt->section_headers || opt->all_headers) {
        report_section_headers(out, o, opt);
    }
    if (opt->syms || opt->all_headers) {
        report_symbols(out, o, opt, false);
    }
    if (opt->dynamic_syms) {
        report_symbols(out, o, opt, true);
    }
    if (opt->reloc || opt->all_headers) {
        report_relocs(out, o, opt);
    }
    if (opt->dynamic_reloc) {
        report_relocs(out, o, opt);
    }
    if (opt->full_contents) {
        report_contents(out, o, opt);
    }
    if (opt->disassemble || opt->disassemble_all || opt->disasm_section) {
        report_disassembly(out, o, opt, enabled);
    }
    (void)section_index_of;
}
