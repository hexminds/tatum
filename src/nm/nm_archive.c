#include "nm_internal.h"

#include "../ar/ar_internal.h"
#include "alloc.h"
#include "compat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool nm_list_file(const char *path, const NmOpts *opts, bool multiple) {
    unsigned char magic[8];
    FILE *file = fopen_utf8(path, "rb");
    if (!file) {
        return nm_elf_list(path, opts);
    }
    size_t n = fread(magic, 1, sizeof magic, file);
    fclose(file);
    if (n >= 2 &&
        ((magic[0] == 0x4c && magic[1] == 0x01) || (magic[0] == 0x64 && magic[1] == 0x86))) {
        return nm_coff_list(path, opts);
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
        if (!nm_elf_list_mem(qualified, entry->data, entry->len, opts,
                             multiple ? qualified : entry->name)) {
            ok = false;
        }
        free(qualified);
    }
    ar_archive_free(&archive);
    return ok;
}
