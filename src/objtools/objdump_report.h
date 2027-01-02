/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objdump_report.h — the single printer of `tatum-objdump` (ADR-0314 D3,
 * TC-537). Everything here reads `Tobj` and writes to `out`; nothing parses
 * and nothing writes files.
 */

#ifndef TATUM_OBJDUMP_REPORT_H
#define TATUM_OBJDUMP_REPORT_H

#include "objtools/tobj.h"
#include "theme.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    bool disassemble;     /* -d */
    bool disassemble_all; /* -D */
    bool section_headers; /* -h */
    bool all_headers;     /* -x */
    bool file_headers;    /* -f */
    bool private_headers; /* -p */
    bool syms;            /* -t */
    bool dynamic_syms;    /* -T */
    bool reloc;           /* -r */
    bool dynamic_reloc;   /* -R */
    bool full_contents;   /* -s */

    const char *disasm_section;  /* --disassemble=<name>; NULL = every code section */
    const char *const *sections; /* -j filters, NULL-terminated; NULL = all */
    size_t n_sections;

    int bits;      /* --bits override, 0 = from the file */
    uint64_t base; /* --base */
    bool base_given;

    TatumColorMode color;
} ObjDumpOptions;

/* True when the option set prints anything (used to validate usage). */
bool objdump_wants_anything(const ObjDumpOptions *opt);

/* Print the whole report for one loaded object. */
void objdump_report(FILE *out, const Tobj *o, const char *path, const ObjDumpOptions *opt);

/* `Member <name>:` banner for archive members. */
void objdump_member_banner(FILE *out, const char *name);

#endif /* TATUM_OBJDUMP_REPORT_H */
