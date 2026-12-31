/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 引号字面量的唯一解码实现（ADR-0069）。
 *
 * NASM 的语义是「转义属于反引号」而不是「转义属于引号」：
 *   'a\nb'  -> a \ n b   （4 字节）
 *   "a\nb"  -> a \ n b   （4 字节）
 *   `a\nb`  -> a LF b    （3 字节）
 * 单/双引号内也没有双写逃逸，`db 'it''s'` 在 NASM 是词法错误。
 *
 * 反引号转义集合（实测 NASM 3.02，见 ADR-0069 §2）：
 *   \\ \' \" \` \?            单字符
 *   \a \b \e \f \n \r \t \v   07 08 1B 0C 0A 0D 09 0B
 *   \NNN  （0-7 开头，最多 3 位）八进制，取低 8 位（\400 = 0）
 *   \xH / \xHH                 十六进制，吃 1..2 位
 *   \uHHHH                     码点 -> UTF-8，吃 1..4 位
 *   \UHHHHHHHH                 码点 -> UTF-8，吃 1..8 位
 *
 * 严格侧偏离（ADR-0069 D5）：未知转义、零位数值转义、代理区与超范围
 * 码点一律报错，NASM 三者都静默通过。 */

#include "quote.h"

static int hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

size_t quote_utf8_encode(unsigned cp, unsigned char *o) {
    if (cp < 0x80) {
        o[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = (unsigned char)(0xC0 | (cp >> 6));
        o[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = (unsigned char)(0xE0 | (cp >> 12));
        o[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        o[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (unsigned char)(0xF0 | (cp >> 18));
    o[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
    o[3] = (unsigned char)(0x80 | (cp & 0x3F));
    return 4;
}

bool quote_is_backtick(const char *lit) { return lit && lit[0] == '`'; }

QuoteStatus quote_decode(const char *lit, size_t len, unsigned char *out, size_t cap, size_t *n,
                         QuoteErr *err) {
    QuoteErr e = {QUOTE_OK, 0, 0};
    size_t k = 0;

    if (n) {
        *n = 0;
    }
    if (!lit || len < 2) {
        e.status = QUOTE_ERR_SHORT;
        if (err) {
            *err = e;
        }
        return QUOTE_ERR_SHORT;
    }
    const char open = lit[0];
    if (open != '\'' && open != '"' && open != '`') {
        e.status = QUOTE_ERR_SHORT;
        if (err) {
            *err = e;
        }
        return QUOTE_ERR_SHORT;
    }
    if (lit[len - 1] != open) {
        e.status = QUOTE_ERR_SHORT;
        if (err) {
            *err = e;
        }
        return QUOTE_ERR_SHORT;
    }

    const bool esc = (open == '`');
    size_t i = 1;

    while (i < len - 1) {
        unsigned char c = (unsigned char)lit[i];

        if (!esc || c != '\\') {
            if (k >= cap) {
                e.status = QUOTE_ERR_NO_SPACE;
                e.off = i;
                if (err) {
                    *err = e;
                }
                return QUOTE_ERR_NO_SPACE;
            }
            out[k++] = c;
            i++;
            continue;
        }

        /* 反引号串里的转义。esc_off 指向反斜杠本身。 */
        size_t esc_off = i;
        i++; /* 跳过反斜杠 */
        if (i >= len - 1) {
            e.status = QUOTE_ERR_ESCAPE_EOL;
            e.off = esc_off;
            if (err) {
                *err = e;
            }
            return QUOTE_ERR_ESCAPE_EOL;
        }
        const char x = lit[i++];

        unsigned char tmp[4];
        size_t tn = 0;

        switch (x) {
        case '\\':
        case '\'':
        case '"':
        case '`':
        case '?':
            tmp[0] = (unsigned char)x;
            tn = 1;
            break;
        case 'a':
            tmp[0] = 0x07;
            tn = 1;
            break;
        case 'b':
            tmp[0] = 0x08;
            tn = 1;
            break;
        case 'e':
            tmp[0] = 0x1B;
            tn = 1;
            break;
        case 'f':
            tmp[0] = 0x0C;
            tn = 1;
            break;
        case 'n':
            tmp[0] = 0x0A;
            tn = 1;
            break;
        case 'r':
            tmp[0] = 0x0D;
            tn = 1;
            break;
        case 't':
            tmp[0] = 0x09;
            tn = 1;
            break;
        case 'v':
            tmp[0] = 0x0B;
            tn = 1;
            break;
        case 'x': {
            unsigned v = 0;
            int cnt = 0;
            while (cnt < 2 && i < len - 1 && hex_val((unsigned char)lit[i]) >= 0) {
                v = v * 16 + (unsigned)(hex_val((unsigned char)lit[i]));
                i++;
                cnt++;
            }
            if (cnt == 0) {
                e.status = QUOTE_ERR_BAD_HEX;
                e.off = esc_off;
                if (err) {
                    *err = e;
                }
                return QUOTE_ERR_BAD_HEX;
            }
            tmp[0] = (unsigned char)v;
            tn = 1;
            break;
        }
        case 'u':
        case 'U': {
            size_t maxd = (x == 'u') ? 4 : 8;
            unsigned v = 0;
            int cnt = 0;
            while ((size_t)cnt < maxd && i < len - 1 && hex_val((unsigned char)lit[i]) >= 0) {
                v = v * 16 + (unsigned)(hex_val((unsigned char)lit[i]));
                i++;
                cnt++;
            }
            if (cnt == 0 || v > 0x10FFFFu || (v >= 0xD800u && v <= 0xDFFFu)) {
                e.status = QUOTE_ERR_BAD_UNICODE;
                e.off = esc_off;
                if (err) {
                    *err = e;
                }
                return QUOTE_ERR_BAD_UNICODE;
            }
            tn = quote_utf8_encode(v, tmp);
            break;
        }
        default:
            if (x >= '0' && x <= '7') {
                unsigned v = (unsigned)(x - '0');
                int cnt = 1;
                while (cnt < 3 && i < len - 1 && lit[i] >= '0' && lit[i] <= '7') {
                    v = v * 8 + (unsigned)(lit[i] - '0');
                    i++;
                    cnt++;
                }
                tmp[0] = (unsigned char)(v & 0xFF); /* 与 NASM 一致：取低 8 位 */
                tn = 1;
            } else {
                e.status = QUOTE_ERR_UNKNOWN_ESCAPE;
                e.off = esc_off;
                e.esc = x;
                if (err) {
                    *err = e;
                }
                return QUOTE_ERR_UNKNOWN_ESCAPE;
            }
            break;
        }

        if (k + tn > cap) {
            e.status = QUOTE_ERR_NO_SPACE;
            e.off = esc_off;
            if (err) {
                *err = e;
            }
            return QUOTE_ERR_NO_SPACE;
        }
        for (size_t j = 0; j < tn; j++) {
            out[k++] = tmp[j];
        }
    }

    if (n) {
        *n = k;
    }
    if (err) {
        *err = e;
    }
    return QUOTE_OK;
}
