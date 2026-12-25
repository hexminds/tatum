#include "nm_internal.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool coff_range(size_t off, size_t size, size_t len) {
    return off <= len && size <= len - off;
}

/* The short-name buffer belongs to the caller. Long names borrow the file data. */
static const char *coff_symbol_name(const uint8_t *raw, const uint8_t *strings, size_t size,
                                    char short_name[9]) {
    bool indirect = objfmt_rd32(raw) == 0;
    uint32_t off = indirect ? objfmt_rd32(raw + 4) : 0;
    /* Tatum and NASM also use /decimal offsets in the eight-byte name field. */
    if (raw[0] == '/' && raw[1] >= '0' && raw[1] <= '9') {
        size_t i = 1;
        while (i < 8 && raw[i] >= '0' && raw[i] <= '9') {
            off = off * 10 + (uint32_t)(raw[i++] - '0');
        }
        indirect = i == 8 || raw[i] == 0;
    }
    if (indirect) {
        if (off < 4 || off >= size || !memchr(strings + off, 0, size - off)) {
            return NULL;
        }
        return (const char *)strings + off;
    }
    memcpy(short_name, raw, 8);
    short_name[8] = 0;
    return short_name;
}

static char coff_section_type(uint32_t flags) {
    if (flags & 0x20u) {
        return 'T';
    }
    if (flags & 0x80u) {
        return 'B';
    }
    if (flags & 0x80000000u) {
        return 'D';
    }
    return (flags & 0x40u) ? 'R' : '?';
}

static bool coff_list_mem(const char *path, const uint8_t *data, size_t len, const NmOpts *opts) {
    NmSym *syms = NULL;
    char (*names)[9] = NULL;
    bool ok = false;
    if (len < 20) {
        goto malformed;
    }
    uint16_t machine = objfmt_rd16(data);
    uint16_t sections = objfmt_rd16(data + 2);
    uint32_t symoff = objfmt_rd32(data + 8);
    uint32_t count = objfmt_rd32(data + 12);
    uint16_t optional = objfmt_rd16(data + 16);
    if ((machine != 0x14c && machine != 0x8664) || optional != 0 ||
        !coff_range(20, (size_t)sections * 40, len)) {
        goto malformed;
    }
    if (!count && !symoff) {
        nm_print_symbols(NULL, 0, machine == 0x8664 ? 16 : 8, opts, NULL);
        return true;
    }
    if (symoff < 20 + (size_t)sections * 40 || symoff > len || count > (len - symoff) / 18) {
        goto malformed;
    }
    size_t str_off = symoff + (size_t)count * 18;
    if (!coff_range(str_off, 4, len)) {
        goto malformed;
    }
    uint32_t str_size = objfmt_rd32(data + str_off);
    if (str_size < 4 || !coff_range(str_off, str_size, len)) {
        goto malformed;
    }
    const uint8_t *strings = data + str_off;
    if (count > SIZE_MAX / sizeof *syms || count > SIZE_MAX / sizeof *names) {
        goto malformed;
    }
    syms = (NmSym *)tatum_xmalloc((size_t)count * sizeof *syms);
    names = (char (*)[9])tatum_xmalloc((size_t)count * sizeof *names);
    size_t n = 0;
    for (uint32_t i = 0; i < count;) {
        const uint8_t *record = data + symoff + (size_t)i * 18;
        uint8_t storage = record[16], aux = record[17];
        if (aux > count - i - 1) {
            goto malformed;
        }
        const char *name = coff_symbol_name(record, strings, str_size, names[n]);
        if (!name) {
            goto malformed;
        }
        uint32_t value = objfmt_rd32(record + 8);
        int16_t section = (int16_t)objfmt_rd16(record + 12);
        uint16_t type = objfmt_rd16(record + 14);
        if (section > sections || section < -2) {
            goto malformed;
        }
        bool section_symbol = false;
        if (section > 0 && storage == 3 && value == 0 && type == 0) {
            const uint8_t *sec = data + 20 + (size_t)(section - 1) * 40;
            char sec_name[9];
            const char *sn = coff_symbol_name(sec, strings, str_size, sec_name);
            section_symbol = sn && strcmp(name, sn) == 0;
        }
        if (!section_symbol && section != -2 && (storage == 2 || storage == 3 || storage == 105)) {
            char letter = '?';
            bool defined = section != 0 || value != 0;
            int bind = storage == 3 ? 0 : (storage == 105 ? 2 : 1);
            if (section == 0) {
                letter = value ? 'C' : (bind == 2 ? 'w' : 'U');
            } else if (section == -1) {
                letter = bind == 0 ? 'a' : 'A';
            } else {
                uint32_t flags = objfmt_rd32(data + 20 + (size_t)(section - 1) * 40 + 36);
                letter = coff_section_type(flags);
                if (bind == 0 && letter != '?') {
                    letter = (char)(letter + ('a' - 'A'));
                } else if (bind == 2 && letter != '?') {
                    letter = letter == 'T' ? 'W' : 'V';
                }
            }
            syms[n++] = (NmSym){name, value, 0, bind, letter, defined};
        }
        i += 1u + aux;
    }
    nm_print_symbols(syms, n, machine == 0x8664 ? 16 : 8, opts, NULL);
    ok = true;
    goto done;

malformed:
    diag_error_c("NM003", path, 0, "invalid COFF object");
done:
    free(names);
    free(syms);
    return ok;
}

bool nm_coff_list(const char *path, const NmOpts *opts) {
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
        diag_error_c("NM003", path, 0, "cannot read COFF object");
        return false;
    }
    size_t len = (size_t)length;
    uint8_t *data = (uint8_t *)tatum_xmalloc(len);
    bool read_ok = fread(data, 1, len, file) == len;
    fclose(file);
    bool ok = false;
    if (read_ok) {
        ok = coff_list_mem(path, data, len, opts);
    } else {
        diag_error_c("NM003", path, 0, "cannot read COFF object");
    }
    free(data);
    return ok;
}
