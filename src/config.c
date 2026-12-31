/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "config.h"

#include "compat.h"
#include "diag_suppress.h" /* 抑制规格校验（ADR-0057）：与 CLI 共用同一套判据 */
#include "jsonc.h"         /* 扁平 JSONC 扫描原语（TC-266，与 theme.c 共用） */

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONFIG_KEY_MAX 64

/* ---------------- 默认值与字符校验 ---------------- */

/* 默认注释表：行注释 ';'（保留原文）、块注释（起始 "/ *"、结束 "* /"，
 * 移除原文）。必须与 lexer.c 的 lexer_default_comments 保持一致。 */
void config_defaults(TatumConfig *cfg) {
    memset(cfg, 0, sizeof *cfg);
    /* 与 lexer_default_comments 保持一致：四种注释表示方式 */
    cfg->comments[0].is_block = 0;
    cfg->comments[0].keep = 1;
    cfg->comments[0].start[0] = ';';
    cfg->comments[0].start[1] = '\0';

    cfg->comments[1].is_block = 0;
    cfg->comments[1].keep = 0;
    cfg->comments[1].start[0] = ';';
    cfg->comments[1].start[1] = ';';
    cfg->comments[1].start[2] = '\0';

    cfg->comments[2].is_block = 1;
    cfg->comments[2].keep = 1;
    cfg->comments[2].start[0] = '/';
    cfg->comments[2].start[1] = '*';
    cfg->comments[2].start[2] = '\0';
    cfg->comments[2].end[0] = '*';
    cfg->comments[2].end[1] = '/';
    cfg->comments[2].end[2] = '\0';

    cfg->comments[3].is_block = 1;
    cfg->comments[3].keep = 0;
    cfg->comments[3].start[0] = '/';
    cfg->comments[3].start[1] = '*';
    cfg->comments[3].start[2] = '*';
    cfg->comments[3].start[3] = '\0';
    cfg->comments[3].end[0] = '*';
    cfg->comments[3].end[1] = '*';
    cfg->comments[3].end[2] = '/';
    cfg->comments[3].end[3] = '\0';

    cfg->n_comments = 4;
    cfg->directive_prefix = '%';
    cfg->line_markers = 0;
    cfg->comment_keep_priority = 0;
    cfg->whitespace_preserve = 1;
    cfg->empty_ws_drop = 0;
    cfg->comment_nesting = 0;
    cfg->max_depth = TATUM_DEFAULT_MAX_DEPTH;
    cfg->max_include = TATUM_DEFAULT_MAX_INCLUDE;
    cfg->max_rep = TATUM_DEFAULT_MAX_REP;
    cfg->read_buffer = TATUM_DEFAULT_READ_BUFFER;
    cfg->max_input_bytes = 0;
    cfg->max_line_bytes = 0;
    cfg->debug_info = 0;
    cfg->branch_relax = TATUM_BRANCH_RELAX_AUTO;
    cfg->number_overflow = TATUM_NUMBER_OVERFLOW_ERROR;
}

bool config_comment_char_ok(char c) {
    if (c < 0x21 || c > 0x7e) {
        return false;
    }
    if (jsonc_is_alnum(c)) {
        return false;
    }
    switch (c) {
    case '_':
    case '.':
    case '@':
    case '$':
    case '?':
    case '~':
    case '\'':
    case '"':
    case '`':
    case '\\':
        return false;
    default:
        return true;
    }
}

/* 与命令行 -p/--prefix 的既有校验保持一致 */
bool config_prefix_char_ok(char c) {
    if (c < 0x21 || c > 0x7e) {
        return false;
    }
    if (jsonc_is_alnum(c)) {
        return false;
    }
    switch (c) {
    case '_':
    case '.':
    case '@':
    case '$':
    case '#':
    case '?':
    case '~':
    case ';':
    case '\'':
    case '"':
    case '`':
        return false;
    default:
        return true;
    }
}

/* 注释起始/结束符：1-3 个可打印 ASCII 字符 */
static bool delim_ok(const char *s) {
    size_t n = strlen(s);
    if (n < 1 || n > TATUM_COMMENT_DELIM_MAX - 1) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (!config_comment_char_ok(s[i])) {
            return false;
        }
    }
    return true;
}

static void set_error(ConfigError *err, int line, const char *message) {
    if (err) {
        err->line = line;
        (void)snprintf(err->message, sizeof err->message, "%s", message);
    }
}

bool config_comments_valid(const TatumConfig *cfg, ConfigError *err) {
    for (int i = 0; i < cfg->n_comments; i++) {
        if (cfg->comments[i].start[0] == cfg->directive_prefix) {
            set_error(err, 0, "comment delimiter and directive prefix must differ");
            return false;
        }
        for (int j = 0; j < i; j++) {
            if (strcmp(cfg->comments[i].start, cfg->comments[j].start) == 0) {
                set_error(err, 0, "duplicate comment delimiter");
                return false;
            }
        }
    }
    return true;
}

/* ---------------- JSONC 解析 ---------------- */

typedef struct {
    const char *p;
    int line;
    ConfigError *err;
} Cursor;

static bool fail(Cursor *c, int line, const char *fmt, ...) {
    if (c->err) {
        va_list ap;
        c->err->line = line;
        va_start(ap, fmt);
        (void)vsnprintf(c->err->message, sizeof c->err->message, fmt, ap);
        va_end(ap);
    }
    return false;
}

/* 跳过空白与注释；同时维护行号（实现见 jsonc.c，TC-266） */
static bool skip_ws(Cursor *c) {
    int err_line = 0;
    if (jsonc_skip_ws(&c->p, &c->line, &err_line) != JSONC_OK) {
        return fail(c, err_line, "unterminated block comment");
    }
    return true;
}

/* 解析一个 JSON 字符串，内容写入 buf（cap 含结尾 NUL）。
 * *overflow 表示内容超长（buf 仍以 NUL 结束）。 */
static bool parse_string(Cursor *c, char *buf, size_t cap, size_t *len_out, bool *overflow) {
    int start_line = c->line;
    if (*c->p != '"') {
        return fail(c, c->line, "expected a string");
    }
    c->p++;
    size_t len = 0;
    bool ovf = false;
    for (;;) {
        char ch = *c->p;
        if (!ch || ch == '\n') {
            return fail(c, start_line, "unterminated string");
        }
        if (ch == '"') {
            c->p++;
            break;
        }
        char out;
        if (ch == '\\') {
            char esc = c->p[1];
            if (esc == '"' || esc == '\\' || esc == '/') {
                out = esc;
            } else if (esc == 'u') {
                return fail(c, c->line, "\\u escape is not supported");
            } else if (!esc) {
                return fail(c, start_line, "unterminated string");
            } else {
                return fail(c, c->line, "invalid escape sequence '\\%c'", esc);
            }
            c->p += 2;
        } else {
            out = ch;
            c->p++;
        }
        if (len + 1 < cap) {
            buf[len] = out;
        } else {
            ovf = true;
        }
        len++;
    }
    buf[len < cap ? len : cap - 1] = '\0';
    *len_out = len;
    *overflow = ovf;
    return true;
}

/* 匹配关键字且其后不是标识符字符（true/false 值；实现见 jsonc.c） */

/* 配置中的正整数上限：至少 1，最多 1000000000（避免 int 溢出） */
#define CONFIG_INT_MAX 1000000000

static bool parse_positive_int(Cursor *c, const char *key, int *out) {
    int value_line = c->line;
    if (!(*c->p >= '0' && *c->p <= '9')) {
        return fail(c, value_line, "value of '%s' must be an integer", key);
    }
    long long value = 0;
    while (*c->p >= '0' && *c->p <= '9') {
        value = value * 10 + (*c->p - '0');
        if (value > CONFIG_INT_MAX) {
            return fail(c, value_line, "value of '%s' must be between 1 and %d", key,
                        CONFIG_INT_MAX);
        }
        c->p++;
    }
    char next = *c->p;
    if (next == '.' || next == '+' || next == '-' || jsonc_is_alnum(next)) {
        return fail(c, value_line, "value of '%s' must be an integer", key);
    }
    if (value < 1) {
        return fail(c, value_line, "value of '%s' must be between 1 and %d", key, CONFIG_INT_MAX);
    }
    *out = (int)value;
    return true;
}

/* read-buffer 允许 0（按行读入），上限由公共头给出。 */
static bool parse_read_buffer(Cursor *c, int *out) {
    int value_line = c->line;
    if (!(*c->p >= '0' && *c->p <= '9')) {
        return fail(c, value_line, "value of 'read-buffer' must be an integer");
    }
    long long value = 0;
    while (*c->p >= '0' && *c->p <= '9') {
        value = value * 10 + (*c->p - '0');
        if (value > TATUM_MAX_READ_BUFFER) {
            return fail(c, value_line, "value of 'read-buffer' must be between 0 and %u",
                        TATUM_MAX_READ_BUFFER);
        }
        c->p++;
    }
    char next = *c->p;
    if (next == '.' || next == '+' || next == '-' || jsonc_is_alnum(next)) {
        return fail(c, value_line, "value of 'read-buffer' must be an integer");
    }
    *out = (int)value;
    return true;
}

/* max-input-bytes / max-line-bytes 允许 0（不限制），uint64/unsigned long long 范围。 */
static bool parse_u64_allow_zero(Cursor *c, const char *key, unsigned long long *out) {
    int value_line = c->line;
    if (!(*c->p >= '0' && *c->p <= '9')) {
        return fail(c, value_line, "value of '%s' must be an integer", key);
    }
    unsigned long long value = 0;
    while (*c->p >= '0' && *c->p <= '9') {
        unsigned digit = (unsigned)(*c->p - '0');
        if (value > (ULLONG_MAX - digit) / 10ULL) {
            return fail(c, value_line, "value of '%s' is out of range", key);
        }
        value = value * 10ULL + digit;
        c->p++;
    }
    char next = *c->p;
    if (next == '.' || next == '+' || next == '-' || jsonc_is_alnum(next)) {
        return fail(c, value_line, "value of '%s' must be an integer", key);
    }
    *out = value;
    return true;
}

static bool parse_bool(Cursor *c, bool *out) {
    if (jsonc_match_word(c->p, "true")) {
        c->p += 4;
        *out = true;
        return true;
    }
    if (jsonc_match_word(c->p, "false")) {
        c->p += 5;
        *out = false;
        return true;
    }
    return false;
}

/* 解析注释起始/结束符字符串值 */
static bool parse_delim(Cursor *c, const char *key, char out[TATUM_COMMENT_DELIM_MAX]) {
    int value_line = c->line;
    char value[CONFIG_KEY_MAX];
    size_t vlen = 0;
    bool vovf = false;
    if (*c->p != '"') {
        return fail(c, value_line, "value of '%s' must be a string", key);
    }
    if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
        return false;
    }
    if (vovf || !delim_ok(value)) {
        return fail(c, value_line, "value of '%s' must be 1-3 comment characters", key);
    }
    /* delim_ok() already bounds the value to 1-3 characters; the explicit precision
     * keeps the copy inside the 4-byte delimiter buffer. */
    (void)snprintf(out, TATUM_COMMENT_DELIM_MAX, "%.*s", TATUM_COMMENT_DELIM_MAX - 1, value);
    return true;
}

/* 解析 comments 数组中的单个规则对象 */
static bool parse_comment_entry(Cursor *c, TatumConfig *cfg) {
    int entry_line = c->line;
    if (*c->p != '{') {
        return fail(c, entry_line, "comment entry must be an object");
    }
    c->p++;

    bool have_line = false;
    bool have_start = false;
    bool have_end = false;
    bool have_keep = false;
    bool keep = false;
    char linech[TATUM_COMMENT_DELIM_MAX] = {0};
    char start[TATUM_COMMENT_DELIM_MAX] = {0};
    char end[TATUM_COMMENT_DELIM_MAX] = {0};

    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p == '}') {
        c->p++;
        return fail(c, entry_line, "comment entry requires 'line' or 'start' and 'end'");
    }

    for (;;) {
        char key[CONFIG_KEY_MAX];
        size_t klen = 0;
        bool kovf = false;
        int key_line = c->line;

        if (!skip_ws(c)) {
            return false;
        }
        if (!parse_string(c, key, sizeof key, &klen, &kovf)) {
            return false;
        }
        if (kovf) {
            return fail(c, key_line, "key is too long");
        }

        bool is_line_key = strcmp(key, "line") == 0;
        bool is_start_key = strcmp(key, "start") == 0;
        bool is_end_key = strcmp(key, "end") == 0;
        bool is_keep_key = strcmp(key, "keep") == 0;
        if (!is_line_key && !is_start_key && !is_end_key && !is_keep_key) {
            return fail(c, key_line, "unknown key '%s' in comment entry", key);
        }
        if ((is_line_key && have_line) || (is_start_key && have_start) ||
            (is_end_key && have_end) || (is_keep_key && have_keep)) {
            return fail(c, key_line, "duplicate key '%s' in comment entry", key);
        }

        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p != ':') {
            return fail(c, c->line, "expected ':' after key");
        }
        c->p++;
        if (!skip_ws(c)) {
            return false;
        }

        if (is_keep_key) {
            bool value = false;
            int value_line = c->line;
            if (!parse_bool(c, &value)) {
                return fail(c, value_line, "value of 'keep' must be a boolean");
            }
            keep = value;
            have_keep = true;
        } else {
            char *dst = is_line_key ? linech : (is_start_key ? start : end);
            if (!parse_delim(c, key, dst)) {
                return false;
            }
            if (is_line_key) {
                have_line = true;
            } else if (is_start_key) {
                have_start = true;
            } else {
                have_end = true;
            }
        }

        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p == ',') {
            c->p++;
            if (!skip_ws(c)) {
                return false;
            }
            if (*c->p == '}') {
                c->p++; /* 允许尾逗号 */
                break;
            }
            continue;
        }
        if (*c->p == '}') {
            c->p++;
            break;
        }
        return fail(c, c->line, "expected ',' or '}'");
    }

    TatumComment rule;
    memset(&rule, 0, sizeof rule);
    if (have_line && have_start) {
        return fail(c, entry_line, "comment entry must use either 'line' or 'start'");
    }
    if (have_line) {
        if (have_end) {
            return fail(c, entry_line, "line comment entry must not have 'end'");
        }
        rule.is_block = 0;
        rule.keep = have_keep ? (keep ? 1 : 0) : 1;
        memcpy(rule.start, linech, sizeof rule.start);
    } else if (have_start) {
        if (!have_end) {
            return fail(c, entry_line, "block comment entry requires 'end'");
        }
        rule.is_block = 1;
        rule.keep = have_keep ? (keep ? 1 : 0) : 0;
        memcpy(rule.start, start, sizeof rule.start);
        memcpy(rule.end, end, sizeof rule.end);
    } else {
        return fail(c, entry_line, "comment entry requires 'line' or 'start' and 'end'");
    }

    for (int i = 0; i < cfg->n_comments; i++) {
        if (strcmp(cfg->comments[i].start, rule.start) == 0) {
            return fail(c, entry_line, "duplicate comment delimiter '%s'", rule.start);
        }
    }
    if (cfg->n_comments >= TATUM_MAX_COMMENTS) {
        return fail(c, entry_line, "too many comment entries (at most %d)", TATUM_MAX_COMMENTS);
    }
    cfg->comments[cfg->n_comments++] = rule;
    return true;
}

/* 解析 comments 数组（允许空数组） */
/* "suppress": ["AS014", "PP"] —— 每项一个规格（ADR-0057 D2）。
 * 校验复用 diag_suppress_check，与 CLI 保持同一套判据。 */
static bool parse_suppress_array(Cursor *c, TatumConfig *cfg, int key_line) {
    if (*c->p != '[') {
        return fail(c, key_line, "value of 'suppress' must be an array");
    }
    c->p++;
    cfg->n_suppress = 0;
    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p == ']') {
        c->p++;
        return true;
    }
    for (;;) {
        char value[CONFIG_KEY_MAX];
        size_t vlen = 0;
        bool vovf = false;
        int value_line = c->line;

        if (*c->p != '"') {
            return fail(c, value_line, "suppress spec must be a string");
        }
        if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
            return false;
        }
        if (vovf) {
            return fail(c, value_line, "suppress spec is too long");
        }
        DiagSuppressStatus st = diag_suppress_check(value);
        if (st == DIAG_SUPPRESS_IS_ERROR) {
            return fail(c, value_line, "suppress '%s': error codes cannot be suppressed", value);
        }
        if (st != DIAG_SUPPRESS_OK) {
            return fail(c, value_line, "invalid suppress spec '%s'", value);
        }
        bool dup = false;
        for (int i = 0; i < cfg->n_suppress; i++) {
            if (strcmp(cfg->suppress[i], value) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            if (cfg->n_suppress >= TATUM_MAX_SUPPRESS) {
                return fail(c, key_line, "too many suppress specs (limit %d)", TATUM_MAX_SUPPRESS);
            }
            memcpy(cfg->suppress[cfg->n_suppress], value, strlen(value) + 1);
            cfg->n_suppress++;
        }
        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p == ',') {
            c->p++;
            if (!skip_ws(c)) {
                return false;
            }
            if (*c->p == ']') {
                c->p++; /* 允许尾逗号 */
                break;
            }
            continue;
        }
        if (*c->p == ']') {
            c->p++;
            break;
        }
        return fail(c, c->line, "expected ',' or ']'");
    }
    return true;
}

static bool parse_comments_array(Cursor *c, TatumConfig *cfg, int key_line) {
    if (*c->p != '[') {
        return fail(c, key_line, "value of 'comments' must be an array");
    }
    c->p++;
    cfg->n_comments = 0;
    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p == ']') {
        c->p++;
        return true;
    }
    for (;;) {
        if (!parse_comment_entry(c, cfg)) {
            return false;
        }
        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p == ',') {
            c->p++;
            if (!skip_ws(c)) {
                return false;
            }
            if (*c->p == ']') {
                c->p++; /* 允许尾逗号 */
                break;
            }
            continue;
        }
        if (*c->p == ']') {
            c->p++;
            break;
        }
        return fail(c, c->line, "expected ',' or ']'");
    }
    return true;
}

typedef enum {
    KEY_COMMENT,
    KEY_COMMENTS,
    KEY_PREFIX,
    KEY_LINE_MARKERS,
    KEY_COMMENT_PRIORITY,
    KEY_WHITESPACE,
    KEY_EMPTY_WS,
    KEY_COMMENT_NESTING,
    KEY_MAX_DEPTH,
    KEY_MAX_INCLUDE,
    KEY_MAX_REP,
    KEY_BRANCH_RELAX,
    KEY_NUMBER_OVERFLOW,
    KEY_READ_BUFFER,
    KEY_MAX_INPUT_BYTES,
    KEY_MAX_LINE_BYTES,
    KEY_DEBUG_INFO,
    KEY_SUPPRESS,
    KEY_UNKNOWN
} KeyKind;

static KeyKind key_kind(const char *key) {
    if (strcmp(key, "comment") == 0) {
        return KEY_COMMENT;
    }
    if (strcmp(key, "comments") == 0) {
        return KEY_COMMENTS;
    }
    if (strcmp(key, "directive-prefix") == 0) {
        return KEY_PREFIX;
    }
    if (strcmp(key, "line-markers") == 0) {
        return KEY_LINE_MARKERS;
    }
    if (strcmp(key, "debug-info") == 0) {
        return KEY_DEBUG_INFO;
    }
    if (strcmp(key, "comment-priority") == 0) {
        return KEY_COMMENT_PRIORITY;
    }
    if (strcmp(key, "whitespace") == 0) {
        return KEY_WHITESPACE;
    }
    if (strcmp(key, "empty-ws") == 0) {
        return KEY_EMPTY_WS;
    }
    if (strcmp(key, "comment-nesting") == 0) {
        return KEY_COMMENT_NESTING;
    }
    if (strcmp(key, "max-depth") == 0) {
        return KEY_MAX_DEPTH;
    }
    if (strcmp(key, "max-include") == 0) {
        return KEY_MAX_INCLUDE;
    }
    if (strcmp(key, "max-rep") == 0) {
        return KEY_MAX_REP;
    }
    if (strcmp(key, "branch-relax") == 0) {
        return KEY_BRANCH_RELAX;
    }
    if (strcmp(key, "number-overflow") == 0) {
        return KEY_NUMBER_OVERFLOW;
    }
    if (strcmp(key, "read-buffer") == 0) {
        return KEY_READ_BUFFER;
    }
    if (strcmp(key, "max-input-bytes") == 0) {
        return KEY_MAX_INPUT_BYTES;
    }
    if (strcmp(key, "max-line-bytes") == 0) {
        return KEY_MAX_LINE_BYTES;
    }
    if (strcmp(key, "suppress") == 0) {
        return KEY_SUPPRESS;
    }
    return KEY_UNKNOWN;
}

/* 旧键 "comment"：改写首条行注释规则（不存在时追加一条保留的行注释） */
static bool apply_comment_char(Cursor *c, TatumConfig *cfg, int value_line, char ch) {
    if (!config_comment_char_ok(ch)) {
        return fail(c, value_line, "invalid comment character '%c'", ch);
    }
    for (int i = 0; i < cfg->n_comments; i++) {
        if (!cfg->comments[i].is_block) {
            cfg->comments[i].start[0] = ch;
            cfg->comments[i].start[1] = '\0';
            return true;
        }
    }
    if (cfg->n_comments >= TATUM_MAX_COMMENTS) {
        return fail(c, value_line, "too many comment entries (at most %d)", TATUM_MAX_COMMENTS);
    }
    TatumComment *r = &cfg->comments[cfg->n_comments++];
    memset(r, 0, sizeof *r);
    r->is_block = 0;
    r->keep = 1;
    r->start[0] = ch;
    r->start[1] = '\0';
    return true;
}

static bool parse_object(Cursor *c, TatumConfig *cfg) {
    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p != '{') {
        return fail(c, c->line, "expected '{'");
    }
    c->p++;

    bool seen_comment = false;
    bool seen_comments = false;
    bool seen_prefix = false;
    bool seen_markers = false;
    bool seen_debug_info = false;
    bool seen_priority = false;
    bool seen_whitespace = false;
    bool seen_empty_ws = false;
    bool seen_nesting = false;
    bool seen_max_depth = false;
    bool seen_max_include = false;
    bool seen_max_rep = false;
    bool seen_read_buffer = false;
    bool seen_max_input_bytes = false;
    bool seen_max_line_bytes = false;
    bool seen_branch_relax = false;
    bool seen_number_overflow = false;
    bool seen_suppress = false;
    int comment_line = 0; /* 注释表相关的最近一行，用于前缀冲突诊断 */

    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p == '}') {
        c->p++;
        goto finish;
    }

    for (;;) {
        char key[CONFIG_KEY_MAX];
        size_t klen = 0;
        bool kovf = false;
        int key_line = c->line;

        if (!skip_ws(c)) {
            return false;
        }
        if (!parse_string(c, key, sizeof key, &klen, &kovf)) {
            return false;
        }
        if (kovf) {
            return fail(c, key_line, "key is too long");
        }
        KeyKind kind = key_kind(key);
        if (kind == KEY_UNKNOWN) {
            return fail(c, key_line, "unknown key '%s'", key);
        }
        if (kind == KEY_COMMENT && seen_comment) {
            return fail(c, key_line, "duplicate key 'comment'");
        }
        if (kind == KEY_COMMENTS && seen_comments) {
            return fail(c, key_line, "duplicate key 'comments'");
        }
        if (kind == KEY_PREFIX && seen_prefix) {
            return fail(c, key_line, "duplicate key 'directive-prefix'");
        }
        if (kind == KEY_LINE_MARKERS && seen_markers) {
            return fail(c, key_line, "duplicate key 'line-markers'");
        }
        if (kind == KEY_DEBUG_INFO && seen_debug_info) {
            return fail(c, key_line, "duplicate key 'debug-info'");
        }
        if (kind == KEY_COMMENT_PRIORITY && seen_priority) {
            return fail(c, key_line, "duplicate key 'comment-priority'");
        }
        if (kind == KEY_WHITESPACE && seen_whitespace) {
            return fail(c, key_line, "duplicate key 'whitespace'");
        }
        if (kind == KEY_EMPTY_WS && seen_empty_ws) {
            return fail(c, key_line, "duplicate key 'empty-ws'");
        }
        if (kind == KEY_COMMENT_NESTING && seen_nesting) {
            return fail(c, key_line, "duplicate key 'comment-nesting'");
        }
        if (kind == KEY_MAX_DEPTH && seen_max_depth) {
            return fail(c, key_line, "duplicate key 'max-depth'");
        }
        if (kind == KEY_MAX_INCLUDE && seen_max_include) {
            return fail(c, key_line, "duplicate key 'max-include'");
        }
        if (kind == KEY_MAX_REP && seen_max_rep) {
            return fail(c, key_line, "duplicate key 'max-rep'");
        }
        if (kind == KEY_READ_BUFFER && seen_read_buffer) {
            return fail(c, key_line, "duplicate key 'read-buffer'");
        }
        if (kind == KEY_MAX_INPUT_BYTES && seen_max_input_bytes) {
            return fail(c, key_line, "duplicate key 'max-input-bytes'");
        }
        if (kind == KEY_MAX_LINE_BYTES && seen_max_line_bytes) {
            return fail(c, key_line, "duplicate key 'max-line-bytes'");
        }
        if (kind == KEY_BRANCH_RELAX && seen_branch_relax) {
            return fail(c, key_line, "duplicate key 'branch-relax'");
        }
        if (kind == KEY_NUMBER_OVERFLOW && seen_number_overflow) {
            return fail(c, key_line, "duplicate key 'number-overflow'");
        }
        if (kind == KEY_SUPPRESS && seen_suppress) {
            return fail(c, key_line, "duplicate key 'suppress'");
        }
        if ((kind == KEY_COMMENT && seen_comments) || (kind == KEY_COMMENTS && seen_comment)) {
            return fail(c, key_line, "'comment' and 'comments' are mutually exclusive");
        }

        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p != ':') {
            return fail(c, c->line, "expected ':' after key");
        }
        c->p++;
        if (!skip_ws(c)) {
            return false;
        }
        int value_line = c->line;

        if (kind == KEY_LINE_MARKERS) {
            bool value = false;
            if (!parse_bool(c, &value)) {
                return fail(c, value_line, "value of 'line-markers' must be a boolean");
            }
            cfg->line_markers = value ? 1 : 0;
            seen_markers = true;
        } else if (kind == KEY_DEBUG_INFO) {
            bool value = false;
            if (!parse_bool(c, &value)) {
                return fail(c, value_line, "value of 'debug-info' must be a boolean");
            }
            cfg->debug_info = value ? 1 : 0;
            seen_debug_info = true;
        } else if (kind == KEY_COMMENTS) {
            if (!parse_comments_array(c, cfg, key_line)) {
                return false;
            }
            seen_comments = true;
            comment_line = key_line;
        } else if (kind == KEY_COMMENT) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || vlen != 1) {
                return fail(c, value_line, "value of '%s' must be a single character", key);
            }
            if (!apply_comment_char(c, cfg, value_line, value[0])) {
                return false;
            }
            seen_comment = true;
            comment_line = value_line;
        } else if (kind == KEY_COMMENT_PRIORITY) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || (strcmp(value, "keep") != 0 && strcmp(value, "discard") != 0)) {
                return fail(c, value_line,
                            "invalid value of 'comment-priority' "
                            "(expected 'keep' or 'discard')");
            }
            cfg->comment_keep_priority = strcmp(value, "keep") == 0;
            seen_priority = true;
        } else if (kind == KEY_WHITESPACE) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || (strcmp(value, "normalize") != 0 && strcmp(value, "preserve") != 0)) {
                return fail(c, value_line,
                            "invalid value of 'whitespace' "
                            "(expected 'normalize' or 'preserve')");
            }
            cfg->whitespace_preserve = strcmp(value, "preserve") == 0;
            seen_whitespace = true;
        } else if (kind == KEY_EMPTY_WS) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || (strcmp(value, "keep") != 0 && strcmp(value, "drop") != 0)) {
                return fail(c, value_line,
                            "invalid value of 'empty-ws' "
                            "(expected 'keep' or 'drop')");
            }
            cfg->empty_ws_drop = strcmp(value, "drop") == 0;
            seen_empty_ws = true;
        } else if (kind == KEY_COMMENT_NESTING) {
            bool value = false;
            if (!parse_bool(c, &value)) {
                return fail(c, value_line, "value of 'comment-nesting' must be a boolean");
            }
            cfg->comment_nesting = value ? 1 : 0;
            seen_nesting = true;
        } else if (kind == KEY_MAX_DEPTH) {
            if (!parse_positive_int(c, "max-depth", &cfg->max_depth)) {
                return false;
            }
            seen_max_depth = true;
        } else if (kind == KEY_MAX_INCLUDE) {
            if (!parse_positive_int(c, "max-include", &cfg->max_include)) {
                return false;
            }
            seen_max_include = true;
        } else if (kind == KEY_MAX_REP) {
            if (!parse_positive_int(c, "max-rep", &cfg->max_rep)) {
                return false;
            }
            seen_max_rep = true;
        } else if (kind == KEY_READ_BUFFER) {
            if (!parse_read_buffer(c, &cfg->read_buffer)) {
                return false;
            }
            seen_read_buffer = true;
        } else if (kind == KEY_MAX_INPUT_BYTES) {
            if (!parse_u64_allow_zero(c, "max-input-bytes", &cfg->max_input_bytes)) {
                return false;
            }
            seen_max_input_bytes = true;
        } else if (kind == KEY_MAX_LINE_BYTES) {
            if (!parse_u64_allow_zero(c, "max-line-bytes", &cfg->max_line_bytes)) {
                return false;
            }
            seen_max_line_bytes = true;
        } else if (kind == KEY_BRANCH_RELAX) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || (strcmp(value, "auto") != 0 && strcmp(value, "none") != 0)) {
                return fail(c, value_line,
                            "invalid value of 'branch-relax' "
                            "(expected 'auto' or 'none')");
            }
            cfg->branch_relax =
                strcmp(value, "none") == 0 ? TATUM_BRANCH_RELAX_NONE : TATUM_BRANCH_RELAX_AUTO;
            seen_branch_relax = true;
        } else if (kind == KEY_NUMBER_OVERFLOW) {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || (strcmp(value, "error") != 0 && strcmp(value, "warn") != 0)) {
                return fail(c, value_line,
                            "invalid value of 'number-overflow' "
                            "(expected 'error' or 'warn')");
            }
            cfg->number_overflow = strcmp(value, "warn") == 0 ? TATUM_NUMBER_OVERFLOW_WARN
                                                              : TATUM_NUMBER_OVERFLOW_ERROR;
            seen_number_overflow = true;
        } else if (kind == KEY_SUPPRESS) {
            if (!parse_suppress_array(c, cfg, key_line)) {
                return false;
            }
            seen_suppress = true;
        } else {
            char value[CONFIG_KEY_MAX];
            size_t vlen = 0;
            bool vovf = false;
            if (*c->p != '"') {
                return fail(c, value_line, "value of '%s' must be a string", key);
            }
            if (!parse_string(c, value, sizeof value, &vlen, &vovf)) {
                return false;
            }
            if (vovf || vlen != 1) {
                return fail(c, value_line, "value of '%s' must be a single character", key);
            }
            if (!config_prefix_char_ok(value[0])) {
                return fail(c, value_line, "invalid directive prefix character '%c'", value[0]);
            }
            cfg->directive_prefix = value[0];
            seen_prefix = true;
        }

        if (!skip_ws(c)) {
            return false;
        }
        if (*c->p == ',') {
            c->p++;
            if (!skip_ws(c)) {
                return false;
            }
            if (*c->p == '}') {
                c->p++; /* 允许尾逗号 */
                break;
            }
            continue;
        }
        if (*c->p == '}') {
            c->p++;
            break;
        }
        return fail(c, c->line, "expected ',' or '}'");
    }

finish:
    for (int i = 0; i < cfg->n_comments; i++) {
        if (cfg->comments[i].start[0] == cfg->directive_prefix) {
            return fail(c, comment_line, "comment delimiter and directive prefix must differ");
        }
    }

    if (!skip_ws(c)) {
        return false;
    }
    if (*c->p != '\0') {
        return fail(c, c->line, "unexpected trailing characters");
    }
    return true;
}

ConfigStatus config_parse_text(const char *text, TatumConfig *cfg, ConfigError *err) {
    if (err) {
        err->line = 0;
        err->message[0] = '\0';
    }

    /* 可选 UTF-8 BOM */
    if (text[0] == '\xEF' && text[1] == '\xBB' && text[2] == '\xBF') {
        text += 3;
    }

    TatumConfig tmp;
    config_defaults(&tmp);
    Cursor c;
    c.p = text;
    c.line = 1;
    c.err = err;
    if (!parse_object(&c, &tmp)) {
        return CONFIG_ERROR;
    }
    *cfg = tmp;
    return CONFIG_OK;
}

ConfigStatus config_load_file(const char *path, TatumConfig *cfg, ConfigError *err) {
    if (err) {
        err->line = 0;
        err->message[0] = '\0';
    }

    FILE *fp = fopen_utf8(path, "rb");
    if (!fp) {
        if (errno == ENOENT) {
            return CONFIG_NOT_FOUND;
        }
        set_error(err, 0, "cannot open configuration file");
        return CONFIG_ERROR;
    }

    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        (void)fclose(fp);
        set_error(err, 0, "out of memory");
        return CONFIG_ERROR;
    }

    for (;;) {
        if (len == cap) {
            size_t ncap = cap * 2;
            char *nb = (char *)realloc(buf, ncap);
            if (!nb) {
                free(buf);
                (void)fclose(fp);
                set_error(err, 0, "out of memory");
                return CONFIG_ERROR;
            }
            buf = nb;
            cap = ncap;
        }
        size_t got = fread(buf + len, 1, cap - len, fp);
        len += got;
        if (got == 0) {
            if (ferror(fp)) {
                free(buf);
                (void)fclose(fp);
                set_error(err, 0, "cannot read configuration file");
                return CONFIG_ERROR;
            }
            break;
        }
    }
    (void)fclose(fp);
    buf[len] = '\0';

    ConfigStatus status = config_parse_text(buf, cfg, err);
    free(buf);
    return status;
}

/* ---------------- 配置输出 ---------------- */

/* 输出 JSON 字符串字面量；配置字符限可打印 ASCII，控制字符做防御性转义 */
static void print_json_str(FILE *fp, const char *s) {
    fputc('"', fp);
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\') {
            fputc('\\', fp);
            fputc((int)c, fp);
        } else if (c < 0x20) {
            fprintf(fp, "\\u%04x", c);
        } else {
            fputc((int)c, fp);
        }
    }
    fputc('"', fp);
}

void config_print(FILE *fp, const TatumConfig *cfg) {
    fputs("{\n  \"comments\": [", fp);
    for (int i = 0; i < cfg->n_comments; i++) {
        const TatumComment *c = &cfg->comments[i];
        fputs(i ? ",\n    " : "\n    ", fp);
        if (c->is_block) {
            fputs("{ \"start\": ", fp);
            print_json_str(fp, c->start);
            fputs(", \"end\": ", fp);
            print_json_str(fp, c->end);
        } else {
            fputs("{ \"line\": ", fp);
            print_json_str(fp, c->start);
        }
        fputs(", \"keep\": ", fp);
        fputs(c->keep ? "true" : "false", fp);
        fputs(" }", fp);
    }
    fputs(cfg->n_comments > 0 ? "\n  ],\n" : "],\n", fp);
    char prefix[2];
    prefix[0] = cfg->directive_prefix;
    prefix[1] = '\0';
    fputs("  \"directive-prefix\": ", fp);
    print_json_str(fp, prefix);
    fputs(",\n  \"line-markers\": ", fp);
    fputs(cfg->line_markers ? "true" : "false", fp);
    fputs(",\n  \"debug-info\": ", fp);
    fputs(cfg->debug_info ? "true" : "false", fp);
    fputs(",\n  \"comment-priority\": ", fp);
    fputs(cfg->comment_keep_priority ? "\"keep\"" : "\"discard\"", fp);
    fputs(",\n  \"whitespace\": ", fp);
    fputs(cfg->whitespace_preserve ? "\"preserve\"" : "\"normalize\"", fp);
    fputs(",\n  \"empty-ws\": ", fp);
    fputs(cfg->empty_ws_drop ? "\"drop\"" : "\"keep\"", fp);
    fputs(",\n  \"comment-nesting\": ", fp);
    fputs(cfg->comment_nesting ? "true" : "false", fp);
    fprintf(fp, ",\n  \"max-depth\": %d,\n  \"max-include\": %d", cfg->max_depth, cfg->max_include);
    fprintf(fp, ",\n  \"max-rep\": %d", cfg->max_rep);
    fprintf(fp, ",\n  \"read-buffer\": %d", cfg->read_buffer);
    fprintf(fp, ",\n  \"max-input-bytes\": %llu", cfg->max_input_bytes);
    fprintf(fp, ",\n  \"max-line-bytes\": %llu", cfg->max_line_bytes);
    fprintf(fp, ",\n  \"branch-relax\": \"%s\"",
            cfg->branch_relax == TATUM_BRANCH_RELAX_NONE ? "none" : "auto");
    fprintf(fp, ",\n  \"number-overflow\": \"%s\"",
            cfg->number_overflow == TATUM_NUMBER_OVERFLOW_WARN ? "warn" : "error");
    fputs(",\n  \"suppress\": [", fp);
    for (int i = 0; i < cfg->n_suppress; i++) {
        if (i > 0) {
            fputs(", ", fp);
        }
        print_json_str(fp, cfg->suppress[i]);
    }
    fputs("]\n}\n", fp);
}
