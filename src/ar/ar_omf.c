#include "ar_internal.h"

#include "alloc.h"
#include "diag.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

/* ar_omf.c: OMF 记录框架校验与符号收集（ADR-0226 D5）。
 *
 * 只解析 PUBDEF/COMDEF 的符号名，其它记录按框架跳过；记录接受面
 * （32 位记录、LOC 形态等）由 tatum-link 在拉取成员时继续判定。 */

static bool ar_omf_bad(const char *file, const char *what) {
    diag_error_c("AR002", file ? file : "tatum-ar", 0, "%s", what);
    return false;
}

bool ar_member_add_sym(ArMember *member, const char *name) {
    if (!name || !name[0]) {
        return true;
    }
    for (size_t i = 0; i < member->n_syms; i++) {
        if (strcmp(member->syms[i], name) == 0) {
            return true;
        }
    }
    if (member->n_syms == member->cap_syms) {
        size_t cap = member->cap_syms ? member->cap_syms * 2 : 8;
        member->syms = (char **)tatum_xrealloc(
            member->syms, cap * sizeof *member->syms);
        member->cap_syms = cap;
    }
    member->syms[member->n_syms++] = str_dup(name);
    return true;
}

void ar_member_free(ArMember *member) {
    if (!member) {
        return;
    }
    free(member->name);
    free(member->data);
    for (size_t i = 0; i < member->n_syms; i++) {
        free(member->syms[i]);
    }
    free(member->syms);
    memset(member, 0, sizeof *member);
}

static unsigned ar_rd16(const uint8_t *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8;
}

static bool ar_need(const char *file, size_t pos, size_t n, size_t want,
                    const char *what) {
    if (n - pos < want) {
        return ar_omf_bad(file, what);
    }
    return true;
}

/* 变长索引：< 0x80 一字节；否则 0x80|高 7 位 + 低 8 位。 */
static bool ar_get_index(const char *file, const uint8_t *p, size_t n,
                         size_t *pos, unsigned *v) {
    if (!ar_need(file, *pos, n, 1, "truncated OMF index")) {
        return false;
    }
    uint8_t b = p[(*pos)++];
    if (b & 0x80) {
        if (!ar_need(file, *pos, n, 1, "truncated OMF index")) {
            return false;
        }
        *v = ((unsigned)(b & 0x7F) << 8) | p[(*pos)++];
    } else {
        *v = b;
    }
    return true;
}

static bool ar_get_name(const char *file, const uint8_t *p, size_t n,
                        size_t *pos, char **out) {
    if (!ar_need(file, *pos, n, 1, "truncated OMF name")) {
        return false;
    }
    size_t l = p[(*pos)++];
    if (!ar_need(file, *pos, n, l, "truncated OMF name")) {
        return false;
    }
    *out = str_dup_n((const char *)p + *pos, l);
    *pos += l;
    return true;
}

/* COMDEF 的 communal length / alignment：< 0x80 一字节，
 * 0x81/0x84/0x88 后跟 2/3/4 字节小端（与 link_omf.c 同口径）。 */
static bool ar_get_communal(const char *file, const uint8_t *p, size_t n,
                            size_t *pos, uint32_t *v) {
    if (!ar_need(file, *pos, n, 1, "truncated COMDEF number")) {
        return false;
    }
    uint8_t b = p[(*pos)++];
    if (b == 0x81) {
        if (!ar_need(file, *pos, n, 2, "truncated COMDEF number")) {
            return false;
        }
        *v = ar_rd16(p + *pos);
        *pos += 2;
    } else if (b == 0x84) {
        if (!ar_need(file, *pos, n, 3, "truncated COMDEF number")) {
            return false;
        }
        *v = (uint32_t)p[*pos] | (uint32_t)p[*pos + 1] << 8 |
             (uint32_t)p[*pos + 2] << 16;
        *pos += 3;
    } else if (b == 0x88) {
        if (!ar_need(file, *pos, n, 4, "truncated COMDEF number")) {
            return false;
        }
        *v = (uint32_t)p[*pos] | (uint32_t)p[*pos + 1] << 8 |
             (uint32_t)p[*pos + 2] << 16 | (uint32_t)p[*pos + 3] << 24;
        *pos += 4;
    } else if (b < 0x80) {
        *v = b;
    } else {
        return ar_omf_bad(file, "invalid COMDEF number");
    }
    return true;
}

static bool ar_scan_pubdef(const char *file, ArMember *member,
                           const uint8_t *p, size_t n, bool wide) {
    size_t pos = 0;
    unsigned group = 0, seg = 0;
    if (!ar_get_index(file, p, n, &pos, &group) ||
        !ar_get_index(file, p, n, &pos, &seg)) {
        return false;
    }
    (void)group;
    (void)seg;
    unsigned off_width = wide ? 4u : 2u;
    while (pos < n) {
        char *name = NULL;
        unsigned type = 0;
        if (!ar_get_name(file, p, n, &pos, &name)) {
            return false;
        }
        if (!ar_need(file, pos, n, off_width, "truncated PUBDEF offset")) {
            free(name);
            return false;
        }
        pos += off_width;
        if (!ar_get_index(file, p, n, &pos, &type)) {
            free(name);
            return false;
        }
        (void)type;
        ar_member_add_sym(member, name);
        free(name);
    }
    return true;
}

static bool ar_scan_comdef(const char *file, ArMember *member,
                           const uint8_t *p, size_t n) {
    size_t pos = 0;
    while (pos < n) {
        char *name = NULL;
        unsigned type = 0;
        if (!ar_get_name(file, p, n, &pos, &name)) {
            return false;
        }
        if (!ar_get_index(file, p, n, &pos, &type)) {
            free(name);
            return false;
        }
        (void)type;
        if (!ar_need(file, pos, n, 1, "truncated COMDEF data type")) {
            free(name);
            return false;
        }
        uint8_t dtype = p[pos++];
        /* 只有 near communal 的字段布局是确定的；far communal 由链接器
         * 报 LK025，归档侧同样拒绝，避免按错误宽度跳过后续字段。 */
        if (dtype != 0x61) {
            free(name);
            return ar_omf_bad(
                file, "only near COMDEF symbols (data type 0x61) are supported");
        }
        uint32_t len = 0, align = 0;
        if (!ar_get_communal(file, p, n, &pos, &len) ||
            !ar_get_communal(file, p, n, &pos, &align)) {
            free(name);
            return false;
        }
        ar_member_add_sym(member, name);
        free(name);
    }
    return true;
}

bool ar_omf_scan(const char *path, ArMember *member) {
    const char *file = path ? path : "tatum-ar";
    const uint8_t *data = member->data;
    size_t len = member->len;
    bool seen_header = false;
    bool seen_modend = false;
    size_t pos = 0;

    while (pos < len) {
        if (len - pos < 3) {
            return ar_omf_bad(file, "truncated OMF record header");
        }
        uint8_t type = data[pos];
        if (!(type & 0x80)) {
            return ar_omf_bad(file, "invalid OMF record type");
        }
        unsigned rlen = ar_rd16(data + pos + 1);
        if (rlen < 1 || (size_t)rlen > len - pos - 3) {
            return ar_omf_bad(file, "truncated OMF record");
        }
        const uint8_t *p = data + pos + 3;
        size_t n = rlen - 1;
        uint8_t checksum = p[n];
        if (checksum != 0) {
            unsigned sum = type + (rlen & 0xFF) + ((rlen >> 8) & 0xFF);
            for (size_t i = 0; i < n; i++) {
                sum += p[i];
            }
            sum += checksum;
            if ((sum & 0xFF) != 0) {
                return ar_omf_bad(file, "OMF record checksum mismatch");
            }
        }
        if (!seen_header) {
            if (type != 0x80) {
                return ar_omf_bad(file, "OMF file does not start with THEADR");
            }
            seen_header = true;
        }

        switch (type) {
        case 0x90:
            if (!ar_scan_pubdef(file, member, p, n, false)) {
                return false;
            }
            break;
        case 0x91:
            if (!ar_scan_pubdef(file, member, p, n, true)) {
                return false;
            }
            break;
        case 0xB0:
            if (!ar_scan_comdef(file, member, p, n)) {
                return false;
            }
            break;
        case 0x8A:
        case 0x8B:
            seen_modend = true;
            break;
        default:
            break;
        }
        if (seen_modend) {
            break;
        }
        pos += 3 + rlen;
    }

    if (!seen_modend) {
        return ar_omf_bad(file, "OMF file has no MODEND");
    }
    return true;
}
