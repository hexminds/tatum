#include "ar_internal.h"

#include "diag.h"

#include <stdio.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)(p[1] << 8)); }

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool bad_coff(const char *path, const char *msg) {
    diag_error_c("AR002", path ? path : "tatum-ar", 0, "%s", msg);
    return false;
}

bool ar_coff_scan(const char *path, ArMember *member) {
    const uint8_t *buf = member->data;
    size_t len = member->len;
    if (!buf || len < 20) {
        return bad_coff(path, "truncated COFF object header");
    }
    uint16_t machine = rd16(buf + 0);
    if (machine != 0x8664u && machine != 0x014Cu) {
        return bad_coff(path, "unsupported COFF machine type");
    }
    uint16_t nsec = rd16(buf + 2);
    uint32_t symoff = rd32(buf + 8);
    uint32_t nsyms = rd32(buf + 12);
    uint16_t optsz = rd16(buf + 16);
    if (20 + (size_t)optsz > len || (size_t)nsec * 40 > len - (20 + (size_t)optsz)) {
        return bad_coff(path, "COFF section table is out of range");
    }
    if (nsyms == 0) {
        return true;
    }
    if ((size_t)symoff > len || (size_t)nsyms * 18 > len - (size_t)symoff) {
        return bad_coff(path, "COFF symbol table is out of range");
    }
    size_t str_off = (size_t)symoff + (size_t)nsyms * 18;
    const uint8_t *strtab = NULL;
    uint32_t str_sz = 0;
    if (str_off + 4 <= len) {
        str_sz = rd32(buf + str_off);
        if (str_sz >= 4 && str_off + str_sz <= len) {
            strtab = buf + str_off;
        }
    }
    for (uint32_t i = 0; i < nsyms; i++) {
        const uint8_t *sym = buf + (size_t)symoff + (size_t)i * 18;
        uint32_t val = rd32(sym + 8);
        int16_t sec = (int16_t)rd16(sym + 12);
        uint8_t sclass = sym[16];
        uint8_t naux = sym[17];
        if (sclass == 2 && (sec > 0 || sec == -1 || (sec == 0 && val > 0))) {
            char short_name[9];
            const char *name = NULL;
            if (rd32(sym + 0) != 0) {
                memcpy(short_name, sym, 8);
                short_name[8] = '\0';
                name = short_name;
            } else {
                uint32_t off = rd32(sym + 4);
                if (!strtab || off < 4 || off >= str_sz) {
                    return bad_coff(path, "COFF symbol name offset is out of range");
                }
                const char *p = (const char *)(strtab + off);
                size_t max = str_sz - off;
                size_t sl = 0;
                while (sl < max && p[sl]) {
                    sl++;
                }
                if (sl == max) {
                    return bad_coff(path, "unterminated COFF string table entry");
                }
                name = p;
            }
            if (name[0] && !ar_member_add_sym(member, name)) {
                return false;
            }
        }
        if ((uint32_t)naux > nsyms - 1 - i) {
            return bad_coff(path, "COFF auxiliary symbol count is out of range");
        }
        i += naux;
    }
    return true;
}

bool ar_member_scan(const char *path, ArMember *member, ArKind *kind) {
    if (!member || !member->data || member->len < 1) {
        return bad_coff(path, "empty object file");
    }
    ArKind detected = AR_KIND_NONE;
    if (member->data[0] == 0x80) {
        detected = AR_KIND_OMF;
    } else if (member->len >= 4 && memcmp(member->data,
                                          "\x7f"
                                          "ELF",
                                          4) == 0) {
        detected = AR_KIND_ELF;
    } else if (member->len >= 20 &&
               (rd16(member->data) == 0x8664u || rd16(member->data) == 0x014Cu)) {
        detected = AR_KIND_COFF;
    } else {
        return bad_coff(path, "input is neither OMF, COFF nor ELF64 object");
    }
    if (kind && *kind != AR_KIND_NONE && *kind != detected) {
        diag_error_c("AR008", path ? path : "tatum-ar", 0,
                     "cannot mix OMF, COFF and ELF64 members in one archive");
        return false;
    }
    if (kind) {
        *kind = detected;
    }
    if (detected == AR_KIND_OMF) {
        return ar_omf_scan(path, member);
    }
    if (detected == AR_KIND_ELF) {
        return ar_elf_scan(path, member);
    }
    return ar_coff_scan(path, member);
}
