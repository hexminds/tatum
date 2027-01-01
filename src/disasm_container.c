/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Container-format probe for `tatum --disasm` (ADR-0304 / TC-517).
 *
 * Only C11 standard library (INV-05). All multi-byte reads go through explicit
 * endian helpers and check remaining length before dereferencing; any
 * malformed or truncated recognised header returns 1 so the caller can fall
 * back to flat decoding without crashing.
 */

#include "disasm_container.h"

#include "disasm_symbols.h"

#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const unsigned char *p, int be) {
    return be ? (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1])
              : (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const unsigned char *p, int be) {
    if (be) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
               (uint32_t)p[3];
    }
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const unsigned char *p, int be) {
    if (be) {
        return ((uint64_t)rd32(p, 1) << 32) | (uint64_t)rd32(p + 4, 1);
    }
    return (uint64_t)rd32(p, 0) | ((uint64_t)rd32(p + 4, 0) << 32);
}

static int fits(size_t n, uint64_t off, uint64_t len) {
    return off <= (uint64_t)n && len <= (uint64_t)n - off;
}

static void reset_none(DisasmContainer *c) {
    disasm_symbols_free(&c->symbols);
    free(c->sections);
    memset(c, 0, sizeof *c);
}

static int push_section(DisasmContainer *c, uint64_t va, const unsigned char *data, size_t size) {
    if (c->n_sections == c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 4;
        if (ncap <= c->cap || ncap > (size_t)-1 / sizeof(DisasmContainerSection)) {
            return 1;
        }
        DisasmContainerSection *np =
            (DisasmContainerSection *)realloc(c->sections, ncap * sizeof *np);
        if (!np) {
            return 1;
        }
        c->sections = np;
        c->cap = ncap;
    }
    c->sections[c->n_sections].va = va;
    c->sections[c->n_sections].data = data;
    c->sections[c->n_sections].size = size;
    c->n_sections++;
    return 0;
}

/* ---------------------------------------------------------------- Mach-O */

static int probe_macho(const unsigned char *buf, size_t n, int is64, int be, DisasmContainer *c) {
    size_t hdr = is64 ? 32u : 28u;
    if (n < hdr) {
        return 1;
    }
    uint32_t cputype = rd32(buf + 4, be);
    if (is64 ? cputype != 0x01000007u : cputype != 7u) {
        return 1; /* non-x86 Mach-O: not decodable by this disassembler */
    }
    uint32_t ncmds = rd32(buf + 16, be);
    uint32_t sizeofcmds = rd32(buf + 20, be);
    if (!fits(n, hdr, sizeofcmds) || (uint64_t)ncmds > (uint64_t)sizeofcmds / 8u) {
        return 1;
    }
    c->kind = DISASM_CONTAINER_MACHO;
    c->bits = is64 ? 64 : 32;

    size_t pos = hdr;
    size_t limit = hdr + (size_t)sizeofcmds;
    for (uint32_t i = 0; i < ncmds; i++) {
        if (limit - pos < 8) {
            return 1;
        }
        uint32_t cmd = rd32(buf + pos, be);
        uint32_t cmdsize = rd32(buf + pos + 4, be);
        if (cmdsize < 8 || (uint64_t)cmdsize > (uint64_t)(limit - pos)) {
            return 1;
        }
        uint32_t expect = is64 ? 0x19u : 0x1u; /* LC_SEGMENT_64 / LC_SEGMENT */
        if (cmd == expect) {
            size_t segsz = is64 ? 72u : 56u;
            if ((size_t)cmdsize < segsz) {
                return 1;
            }
            const unsigned char *seg = buf + pos;
            uint32_t nsects = is64 ? rd32(seg + 64, be) : rd32(seg + 48, be);
            size_t secsz = is64 ? 80u : 68u;
            if ((uint64_t)nsects > ((uint64_t)cmdsize - segsz) / secsz) {
                return 1;
            }
            const unsigned char *s = seg + segsz;
            for (uint32_t k = 0; k < nsects; k++, s += secsz) {
                uint32_t flags = rd32(s + (is64 ? 64 : 56), be);
                uint32_t sect_type = flags & 0xffu;
                /* Zerofill sections have no file bytes. */
                if (sect_type == 1u || sect_type == 0xcu || sect_type == 0x12u) {
                    continue;
                }
                uint64_t addr = is64 ? rd64(s + 32, be) : (uint64_t)rd32(s + 32, be);
                uint64_t size = is64 ? rd64(s + 40, be) : (uint64_t)rd32(s + 36, be);
                uint64_t off = (uint64_t)rd32(s + (is64 ? 48 : 40), be);
                int is_text = memcmp(s, "__text", 7) == 0 && memcmp(s + 16, "__TEXT", 7) == 0;
                /* S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS mark code
                 * sections; __TEXT,__text also matches when attributes are absent. */
                int is_code = (flags & (0x80000000u | 0x00000400u)) != 0;
                if (!is_text && !is_code) {
                    continue;
                }
                if (size == 0) {
                    continue;
                }
                if (!fits(n, off, size)) {
                    return 1; /* truncated code section */
                }
                if (push_section(c, addr, buf + (size_t)off, (size_t)size) != 0) {
                    return 1;
                }
            }
        }
        pos += (size_t)cmdsize;
    }
    return c->n_sections == 0 ? 1 : 0;
}

/* ------------------------------------------------------------------- ELF */

static int probe_elf(const unsigned char *buf, size_t n, DisasmContainer *c) {
    if (n < 16 || (buf[4] != 1 && buf[4] != 2) || (buf[5] != 1 && buf[5] != 2)) {
        return 1;
    }
    int is64 = buf[4] == 2;
    int be = buf[5] == 2;
    size_t hdrsz = is64 ? 64u : 52u;
    if (n < hdrsz) {
        return 1;
    }
    uint16_t machine = rd16(buf + 18, be);
    if (is64 ? machine != 62u : machine != 3u) {
        return 1; /* non-x86 ELF: not decodable by this disassembler */
    }
    size_t shoff = is64 ? (size_t)rd64(buf + 40, be) : (size_t)rd32(buf + 32, be);
    size_t shentsize = is64 ? rd16(buf + 58, be) : rd16(buf + 46, be);
    size_t shnum = is64 ? rd16(buf + 60, be) : rd16(buf + 48, be);
    size_t minsz = is64 ? 64u : 40u;
    if (shentsize < minsz || !fits(n, shoff, 0)) {
        return 1;
    }
    if (shnum > (n - shoff) / shentsize) {
        return 1;
    }
    c->kind = DISASM_CONTAINER_ELF;
    c->bits = is64 ? 64 : 32;

    for (size_t i = 0; i < shnum; i++) {
        const unsigned char *h = buf + shoff + i * shentsize;
        uint32_t type = rd32(h + 4, be);
        uint64_t flags = is64 ? rd64(h + 8, be) : (uint64_t)rd32(h + 8, be);
        uint64_t addr = is64 ? rd64(h + 16, be) : (uint64_t)rd32(h + 12, be);
        uint64_t off = is64 ? rd64(h + 24, be) : (uint64_t)rd32(h + 16, be);
        uint64_t size = is64 ? rd64(h + 32, be) : (uint64_t)rd32(h + 20, be);
        /* SHT_NOBITS (8) has no file bytes; SHF_EXECINSTR is 0x4. */
        if (type != 8u && (flags & 0x4u) != 0 && size > 0 && fits(n, off, size)) {
            if (push_section(c, addr, buf + (size_t)off, (size_t)size) != 0) {
                return 1;
            }
        }
    }
    return c->n_sections == 0 ? 1 : 0;
}

/* -------------------------------------------------------------- PE / COFF */

static int coff_machine_bits(uint16_t machine) {
    if (machine == 0x8664u) {
        return 64; /* IMAGE_FILE_MACHINE_AMD64 / COFF AMD64 */
    }
    if (machine == 0x014cu) {
        return 32; /* IMAGE_FILE_MACHINE_I386 */
    }
    return 0; /* non-x86 (ARM, IA64, ...) is left to flat decoding */
}

static int push_coff_sections(const unsigned char *buf, size_t n, uint16_t machine, uint16_t nsec,
                              size_t secoff, uint64_t image_base, DisasmContainer *c) {
    int bits = coff_machine_bits(machine);
    if (bits == 0) {
        return 1;
    }
    if (!fits(n, secoff, 0) || (uint64_t)nsec > (uint64_t)(n - secoff) / 40u) {
        return 1;
    }
    c->bits = bits;
    for (uint16_t i = 0; i < nsec; i++) {
        const unsigned char *s = buf + secoff + (size_t)i * 40u;
        uint32_t vsize = rd32(s + 8, 0); /* PE VirtualSize; 0 for COFF objects */
        uint32_t vaddr = rd32(s + 12, 0);
        uint32_t rawsize = rd32(s + 16, 0);
        uint32_t rawptr = rd32(s + 20, 0);
        uint32_t chars = rd32(s + 36, 0);
        /* PE pads SizeOfRawData to FileAlignment; the real code length is
         * VirtualSize. COFF objects leave VirtualSize 0 and use RawSize. */
        uint32_t size = (vsize != 0 && vsize < rawsize) ? vsize : rawsize;
        /* IMAGE_SCN_CNT_CODE (0x20) or IMAGE_SCN_MEM_EXECUTE (0x20000000). */
        if ((chars & (0x20u | 0x20000000u)) != 0 && size > 0 && fits(n, rawptr, size)) {
            uint64_t va = image_base + (uint64_t)vaddr;
            if (push_section(c, va, buf + (size_t)rawptr, (size_t)size) != 0) {
                return 1;
            }
        }
    }
    return c->n_sections == 0 ? 1 : 0;
}

static int probe_pe(const unsigned char *buf, size_t n, DisasmContainer *c) {
    if (n < 0x40 || buf[0] != 'M' || buf[1] != 'Z') {
        return 1;
    }
    uint32_t pe = rd32(buf + 0x3c, 0);
    if (!fits(n, pe, 24) || memcmp(buf + (size_t)pe, "PE\0\0", 4) != 0) {
        return 1;
    }
    const unsigned char *coff = buf + (size_t)pe + 4;
    uint16_t machine = rd16(coff, 0);
    int bits = coff_machine_bits(machine);
    if (bits == 0) {
        return 1;
    }
    uint16_t nsec = rd16(coff + 2, 0);
    uint16_t optsz = rd16(coff + 16, 0);
    if (optsz < 32 || !fits(n, (uint64_t)pe + 24u, optsz)) {
        return 1;
    }
    const unsigned char *opt = coff + 20;
    uint16_t magic = rd16(opt, 0);
    uint64_t image_base = 0;
    if (magic == 0x20bu && bits == 64) { /* PE32+ */
        image_base = rd64(opt + 24, 0);
    } else if (magic == 0x10bu && bits == 32) { /* PE32 */
        image_base = (uint64_t)rd32(opt + 28, 0);
    } else {
        return 1;
    }
    c->kind = DISASM_CONTAINER_PE;
    return push_coff_sections(buf, n, machine, nsec, (size_t)(pe + 24u + optsz), image_base, c);
}

static int probe_coff(const unsigned char *buf, size_t n, DisasmContainer *c) {
    if (n < 20) {
        return 1;
    }
    uint16_t machine = rd16(buf, 0);
    if (coff_machine_bits(machine) == 0) {
        return 1;
    }
    uint16_t nsec = rd16(buf + 2, 0);
    uint16_t optsz = rd16(buf + 16, 0);
    c->kind = DISASM_CONTAINER_COFF;
    return push_coff_sections(buf, n, machine, nsec, 20u + (size_t)optsz, 0, c);
}

/* ------------------------------------------------------------------ entry */

int disasm_container_probe(const unsigned char *buf, size_t n, DisasmContainer *out) {
    memset(out, 0, sizeof *out);
    if (!buf || n < 4) {
        return 0;
    }
    int rc = 1;
    if (buf[0] == 0xCF && buf[1] == 0xFA && buf[2] == 0xED && buf[3] == 0xFE) {
        rc = probe_macho(buf, n, 1, 0, out);
    } else if (buf[0] == 0xFE && buf[1] == 0xED && buf[2] == 0xFA && buf[3] == 0xCF) {
        rc = probe_macho(buf, n, 1, 1, out);
    } else if (buf[0] == 0xCE && buf[1] == 0xFA && buf[2] == 0xED && buf[3] == 0xFE) {
        rc = probe_macho(buf, n, 0, 0, out);
    } else if (buf[0] == 0xFE && buf[1] == 0xED && buf[2] == 0xFA && buf[3] == 0xCE) {
        rc = probe_macho(buf, n, 0, 1, out);
    } else if (buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        rc = probe_elf(buf, n, out);
    } else if (buf[0] == 'M' && buf[1] == 'Z') {
        rc = probe_pe(buf, n, out);
    } else if (coff_machine_bits(rd16(buf, 0)) != 0) {
        rc = probe_coff(buf, n, out);
    } else {
        return 0; /* NONE: flat binary */
    }
    if (rc == 0 && disasm_symbols_collect(buf, n, out, &out->symbols) != 0) {
        rc = 1;
    }
    if (rc != 0) {
        reset_none(out);
    }
    return rc;
}

void disasm_container_free(DisasmContainer *c) {
    disasm_symbols_free(&c->symbols);
    free(c->sections);
    memset(c, 0, sizeof *c);
}
