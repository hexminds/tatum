/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "objfmt/objfmt.h"

#include <stdbool.h>
#include <string.h>

/* objfmt/objfmt.c: shared object-format primitives (TC-421). */

uint16_t objfmt_rd16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)(p[1] << 8)); }

uint32_t objfmt_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t objfmt_rd64(const uint8_t *p) {
    return (uint64_t)objfmt_rd32(p) | ((uint64_t)objfmt_rd32(p + 4) << 32);
}

void objfmt_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

void objfmt_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

void objfmt_wr64(uint8_t *p, uint64_t v) {
    objfmt_wr32(p, (uint32_t)v);
    objfmt_wr32(p + 4, (uint32_t)(v >> 32));
}

void objfmt_put_u8(SBuf *b, unsigned v) { sbuf_putc(b, (char)(v & 0xFF)); }

void objfmt_put_u16(SBuf *b, unsigned v) {
    uint8_t p[2];
    objfmt_wr16(p, (uint16_t)v);
    sbuf_putn(b, (const char *)p, sizeof p);
}

void objfmt_put_u32(SBuf *b, uint32_t v) {
    uint8_t p[4];
    objfmt_wr32(p, v);
    sbuf_putn(b, (const char *)p, sizeof p);
}

void objfmt_put_u64(SBuf *b, uint64_t v) {
    uint8_t p[8];
    objfmt_wr64(p, v);
    sbuf_putn(b, (const char *)p, sizeof p);
}

ObjfmtStatus objfmt_omf_get_index(const uint8_t *p, size_t n, size_t *pos, unsigned *v) {
    if (n - *pos < 1) {
        return OBJFMT_TRUNCATED;
    }
    uint8_t b = p[(*pos)++];
    if (b & 0x80) {
        if (n - *pos < 1) {
            return OBJFMT_TRUNCATED;
        }
        *v = ((unsigned)(b & 0x7F) << 8) | p[(*pos)++];
    } else {
        *v = b;
    }
    return OBJFMT_OK;
}

ObjfmtStatus objfmt_omf_get_communal(const uint8_t *p, size_t n, size_t *pos, uint32_t *v) {
    if (n - *pos < 1) {
        return OBJFMT_TRUNCATED;
    }
    uint8_t b = p[(*pos)++];
    if (b == 0x81) {
        if (n - *pos < 2) {
            return OBJFMT_TRUNCATED;
        }
        *v = objfmt_rd16(p + *pos);
        *pos += 2;
    } else if (b == 0x84) {
        if (n - *pos < 3) {
            return OBJFMT_TRUNCATED;
        }
        *v = (uint32_t)p[*pos] | ((uint32_t)p[*pos + 1] << 8) | ((uint32_t)p[*pos + 2] << 16);
        *pos += 3;
    } else if (b == 0x88) {
        if (n - *pos < 4) {
            return OBJFMT_TRUNCATED;
        }
        *v = objfmt_rd32(p + *pos);
        *pos += 4;
    } else if (b < 0x80) {
        *v = b;
    } else {
        return OBJFMT_INVALID;
    }
    return OBJFMT_OK;
}

const char *objfmt_coff_name(const uint8_t *raw, const uint8_t *strtab, size_t str_size,
                             char short_name[9]) {
    bool indirect = false;
    uint32_t off = 0;

    if (objfmt_rd32(raw) == 0) {
        off = objfmt_rd32(raw + 4);
        indirect = true;
    } else if (raw[0] == '/' && raw[1] >= '0' && raw[1] <= '9') {
        size_t i = 1;
        while (i < 8 && raw[i] >= '0' && raw[i] <= '9') {
            uint32_t d = (uint32_t)(raw[i] - '0');
            if (off > (UINT32_MAX - d) / 10u) {
                return NULL;
            }
            off = off * 10u + d;
            i++;
        }
        if (i == 8 || raw[i] == 0) {
            indirect = true;
        }
    }

    if (indirect) {
        if (!strtab || off < 4u || (size_t)off >= str_size) {
            return NULL;
        }
        if (!memchr(strtab + off, 0, str_size - (size_t)off)) {
            return NULL;
        }
        return (const char *)(strtab + off);
    }

    memcpy(short_name, raw, 8);
    short_name[8] = '\0';
    return short_name;
}
