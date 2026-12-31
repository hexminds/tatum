/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "jsonc.h"

#include <string.h>

bool jsonc_is_alnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

JsoncStatus jsonc_skip_ws(const char **pp, int *line, int *err_line) {
    const char *p = *pp;
    for (;;) {
        char ch = *p;
        if (ch == '\n') {
            (*line)++;
            p++;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\r') {
            p++;
            continue;
        }
        if (ch == '/' && p[1] == '/') {
            p += 2;
            while (*p && *p != '\n') {
                p++;
            }
            continue;
        }
        if (ch == '/' && p[1] == '*') {
            int start = *line;
            p += 2;
            while (*p && !(*p == '*' && p[1] == '/')) {
                if (*p == '\n') {
                    (*line)++;
                }
                p++;
            }
            if (!*p) {
                *pp = p;
                if (err_line) {
                    *err_line = start;
                }
                return JSONC_ERR_UNTERMINATED_COMMENT;
            }
            p += 2;
            continue;
        }
        break;
    }
    *pp = p;
    return JSONC_OK;
}

bool jsonc_match_word(const char *p, const char *word) {
    size_t n = strlen(word);
    if (strncmp(p, word, n) != 0) {
        return false;
    }
    char next = p[n];
    return !(next == '_' || jsonc_is_alnum(next));
}
