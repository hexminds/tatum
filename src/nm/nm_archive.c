/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "nm_internal.h"

#include "../ar/ar_internal.h"
#include "alloc.h"
#include "compat.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* nm_archive.c: standalone file and archive member dispatch by content magic
 * (ADR-0283 D8): ELF, COFF, Mach-O and OMF. */

static bool nm_is_coff(const uint8_t *data, size_t len) {
    return len >= 2 &&
           ((data[0] == 0x4c && data[1] == 0x01) || (data[0] == 0x64 && data[1] == 0x86));
}

static bool nm_is_macho(const uint8_t *data, size_t len) {
    if (len < 4) {
        return false;
    }
    uint32_t magic = objfmt_rd32(data);
    return magic == 0xFEEDFACFu || magic == 0xFEEDFACEu;
}

static bool nm_is_elf(const uint8_t *data, size_t len) {
    return len >= 4 && memcmp(data,
                              "\x7f"
                              "ELF",
                              4) == 0;
}

static bool nm_is_omf(const uint8_t *data, size_t len) { return len >= 1 && data[0] == 0x80; }

static bool nm_list_member(const char *qualified, const char *entry_name, const uint8_t *data,
                           size_t len, const NmOpts *opts, bool multiple) {
    const char *header = multiple ? qualified : entry_name;
    if (nm_is_elf(data, len)) {
        return nm_elf_list_mem(qualified, data, len, opts, header);
    }
    if (nm_is_coff(data, len)) {
        return nm_coff_list_mem(qualified, data, len, opts, header);
    }
    if (nm_is_macho(data, len)) {
        return nm_macho_list_mem(qualified, data, len, opts, header);
    }
    if (nm_is_omf(data, len)) {
        return nm_omf_list_mem(qualified, data, len, opts, header);
    }
    return nm_elf_list_mem(qualified, data, len, opts, header); /* emits NM003 */
}

bool nm_list_file(const char *path, const NmOpts *opts, bool multiple) {
    unsigned char magic[8];
    FILE *file = fopen_utf8(path, "rb");
    if (!file) {
        return nm_elf_list(path, opts);
    }
    size_t n = fread(magic, 1, sizeof magic, file);
    fclose(file);
    if (nm_is_coff(magic, n)) {
        return nm_coff_list(path, opts);
    }
    if (nm_is_macho(magic, n)) {
        return nm_macho_list(path, opts);
    }
    if (nm_is_omf(magic, n)) {
        return nm_omf_list(path, opts);
    }
    if (n != sizeof magic || memcmp(magic, "!<arch>\n", sizeof magic) != 0) {
        return nm_elf_list(path, opts);
    }

    ArArchive archive = {0};
    if (!ar_lib_parse_file(path, &archive)) {
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < archive.n_entries; i++) {
        const ArEntry *entry = &archive.entries[i];
        size_t size = strlen(path) + strlen(entry->name) + 2;
        char *qualified = (char *)tatum_xmalloc(size);
        snprintf(qualified, size, "%s:%s", path, entry->name);
        if (!nm_list_member(qualified, entry->name, entry->data, entry->len, opts, multiple)) {
            ok = false;
        }
        free(qualified);
    }
    ar_archive_free(&archive);
    return ok;
}
