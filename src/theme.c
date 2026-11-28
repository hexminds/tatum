/* 终端配色与主题（ADR-0103）。
 *
 * 本文件只做三件事：角色表与 SGR 原语、扁平 JSONC 主题解析、显示级
 * 文本分类器。它不碰汇编/反汇编的语义，也不产生诊断。
 *
 * 关闭时（enabled == false）所有原语都退化成「原字节照写」，这是
 * 「管道输出与上色前逐字节相同」的实现基础。 */

#include "theme.h"

#include "compat.h"
#include "lang_asm.h" /* lang_is_register / lang_is_mnemonic：复用汇编器已有表 */

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>

#  include <io.h>
#endif

/* ================================================================
 * 角色表与默认值（ADR-0103 D3）
 * ================================================================ */

/* 顺序必须与 TatumRole 一致；名字即配置键。 */
static const char *const ROLE_NAMES[TATUM_ROLE_COUNT] = {
    "prompt",  "address", "bytes",   "ascii",    "mnemonic", "register",
    "immediate", "keyword", "label", "string",   "comment",  "punct",
    "command", "error",   "warning", "note",     "code",     "hint",
};

/* 默认值优先保证深色与浅色背景都可读：主色只用加粗、青、品红、绿、灰；
 * 地址/字节/标点默认低干扰（空串表示不着色）。
 *
 * `mnemonic` 用**亮蓝**（`94`）而不是「只加粗」：多数终端把 `1` 渲染成
 * 「同色加粗」，在默认前景色上看不出任何变化，等于没上色（2026-11-27
 * 实测：`mov eax` 里 `mov` 看着是白的）。94 与 `keyword` 的 34 同色系
 * 但亮度不同，不依赖加粗是否生效。 */
static const char *const ROLE_DEFAULT[TATUM_ROLE_COUNT] = {
    /* prompt    */ "1;32",
    /* address   */ "90",
    /* bytes     */ "",
    /* ascii     */ "90",
    /* mnemonic  */ "1;94",
    /* register  */ "36",
    /* immediate */ "35",
    /* keyword   */ "1;34",
    /* label     */ "33",
    /* string    */ "32",
    /* comment   */ "2",
    /* punct     */ "",
    /* command   */ "1;36",
    /* error     */ "1;31",
    /* warning   */ "1;33",
    /* note      */ "1;36",
    /* code      */ "2",
    /* hint      */ "90",
};

void theme_defaults(TatumTheme *t) {
    memset(t, 0, sizeof *t);
    for (int r = 0; r < TATUM_ROLE_COUNT; r++) {
        size_t n = strlen(ROLE_DEFAULT[r]);
        memcpy(t->style[r], ROLE_DEFAULT[r], n + 1);
    }
    t->mode = TATUM_COLOR_AUTO;
    t->mode_from_file = 0;
    t->tab_width = THEME_TAB_DEFAULT;
    t->tab_from_file = 0;
}

const char *theme_role_name(TatumRole role) {
    if (role < 0 || role >= TATUM_ROLE_COUNT) {
        return "";
    }
    return ROLE_NAMES[role];
}

int theme_role_from_name(const char *name) {
    for (int r = 0; r < TATUM_ROLE_COUNT; r++) {
        if (strcmp(ROLE_NAMES[r], name) == 0) {
            return r;
        }
    }
    return -1;
}

const char *theme_mode_name(TatumColorMode mode) {
    switch (mode) {
    case TATUM_COLOR_ALWAYS:
        return "always";
    case TATUM_COLOR_NEVER:
        return "never";
    default:
        return "auto";
    }
}

int theme_mode_from_name(const char *name) {
    if (strcmp(name, "auto") == 0) {
        return TATUM_COLOR_AUTO;
    }
    if (strcmp(name, "always") == 0) {
        return TATUM_COLOR_ALWAYS;
    }
    if (strcmp(name, "never") == 0) {
        return TATUM_COLOR_NEVER;
    }
    return -1;
}

/* SGR 只接受 `[0-9;]`、长度 1–31、首尾不为 ';'、不出现 ';;'
 * （ADR-0103 D4：杜绝配置注入 ESC 等控制字符，T-07 同类风险）。 */
static bool sgr_valid(const char *s) {
    size_t n = strlen(s);

    if (n == 0) {
        return true; /* 空 = 不着色 */
    }
    if (n > THEME_STYLE_MAX - 1) {
        return false;
    }
    if (s[0] == ';' || s[n - 1] == ';') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || c == ';')) {
            return false;
        }
        if (c == ';' && i + 1 < n && s[i + 1] == ';') {
            return false;
        }
    }
    return true;
}

/* ================================================================
 * 扁平 JSONC 解析（config.c 的子集：无数组/嵌套/数字/布尔）
 * ================================================================ */

typedef struct {
    const char  *p;
    int          line;
    ThemeError  *err;
} TCursor;

static bool tfail(TCursor *c, int line, const char *fmt, ...) {
    if (c->err) {
        va_list ap;
        c->err->line = line;
        va_start(ap, fmt);
        (void)vsnprintf(c->err->message, sizeof c->err->message, fmt, ap);
        va_end(ap);
    }
    return false;
}

/* 跳过空白与注释，维护行号。 */
static bool tskip(TCursor *c) {
    for (;;) {
        char ch = *c->p;
        if (ch == '\n') {
            c->line++;
            c->p++;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\r') {
            c->p++;
            continue;
        }
        if (ch == '/' && c->p[1] == '/') {
            c->p += 2;
            while (*c->p && *c->p != '\n') {
                c->p++;
            }
            continue;
        }
        if (ch == '/' && c->p[1] == '*') {
            int start = c->line;
            c->p += 2;
            while (*c->p && !(*c->p == '*' && c->p[1] == '/')) {
                if (*c->p == '\n') {
                    c->line++;
                }
                c->p++;
            }
            if (!*c->p) {
                return tfail(c, start, "unterminated block comment");
            }
            c->p += 2;
            continue;
        }
        break;
    }
    return true;
}

/* 读一个双引号字符串。主题里只有键名与 SGR/模式值，不支持转义：
 * 出现反斜杠直接拒收，避免「看着像转义其实写进 SGR」的歧义。 */
static bool tstring(TCursor *c, char *buf, size_t cap) {
    int    start = c->line;
    size_t n = 0;

    if (*c->p != '"') {
        return tfail(c, c->line, "expected a string");
    }
    c->p++;
    for (;;) {
        char ch = *c->p;
        if (ch == '\0' || ch == '\n') {
            return tfail(c, start, "unterminated string");
        }
        if (ch == '\\') {
            return tfail(c, c->line,
                         "escape sequences are not supported in theme files");
        }
        if (ch == '"') {
            c->p++;
            break;
        }
        if (n + 1 >= cap) {
            return tfail(c, start, "string too long (max %zu bytes)", cap - 1);
        }
        buf[n++] = ch;
        c->p++;
    }
    buf[n] = '\0';
    return true;
}

/* 应用一个键值对；重复键单独报错（后写覆盖前写会让配置难以推理）。 */
static bool tapply(TCursor *c, int key_line, TatumTheme *t, const char *key,
                   const char *val, unsigned *seen) {
    if (strcmp(key, "tab") == 0) {
        return tfail(c, key_line,
                     "theme key 'tab' expects a number, e.g. \"tab\": 4");
    }
    if (strcmp(key, "color") == 0) {
        int m = theme_mode_from_name(val);
        if (m < 0) {
            return tfail(c, key_line,
                         "invalid color mode '%s' (expected auto, always or "
                         "never)",
                         val);
        }
        if (*seen & 1u) {
            return tfail(c, key_line, "duplicate theme key 'color'");
        }
        *seen |= 1u;
        t->mode = (TatumColorMode)m;
        t->mode_from_file = 1;
        return true;
    }

    int role = theme_role_from_name(key);
    if (role < 0) {
        return tfail(c, key_line, "unknown theme key '%s'", key);
    }
    if (*seen & (1u << (unsigned)(role + 1))) {
        return tfail(c, key_line, "duplicate theme key '%s'", key);
    }
    if (!sgr_valid(val)) {
        return tfail(c, key_line,
                     "invalid SGR parameters '%s' for role '%s' "
                     "(digits and ';' only, no leading/trailing or doubled "
                     "';', at most 31 characters)",
                     val, key);
    }
    *seen |= 1u << (unsigned)(role + 1);
    memcpy(t->style[role], val, strlen(val) + 1);
    return true;
}

/* 数值键（ADR-0103 §7）。目前只有 `tab`：它的值是裸整数，不是字符串。
 * 单独一路是为了不把数字塞进 `val` 再二次解析——那样 `"tab": 4x` 这种
 * 半截数字会先过字符串再在转换时失败，错误行号会指错地方。 */
static bool tapply_int(TCursor *c, int key_line, TatumTheme *t, const char *key,
                       long num, unsigned *seen) {
    const unsigned tab_bit = 1u << 19;

    if (strcmp(key, "tab") != 0) {
        return tfail(c, key_line,
                     "theme key '%s' expects a quoted string, not a number",
                     key);
    }
    if (*seen & tab_bit) {
        return tfail(c, key_line, "duplicate theme key 'tab'");
    }
    if (num < 1 || num > THEME_TAB_MAX) {
        return tfail(c, key_line, "tab width %ld is out of range (1..%d)", num,
                     THEME_TAB_MAX);
    }
    *seen |= tab_bit;
    t->tab_width = (int)num;
    t->tab_from_file = 1;
    return true;
}

ThemeStatus theme_parse_text(const char *text, TatumTheme *t, ThemeError *err) {
    TCursor c;
    unsigned seen = 0;
    char     key[64];
    char     val[64];

    theme_defaults(t);
    if (err) {
        err->line = 0;
        err->message[0] = '\0';
    }
    c.p = text;
    c.line = 1;
    c.err = err;

    /* 可选 UTF-8 BOM（与 tatum.jsonc 同口径）。 */
    if ((unsigned char)c.p[0] == 0xEF && (unsigned char)c.p[1] == 0xBB &&
        (unsigned char)c.p[2] == 0xBF) {
        c.p += 3;
    }
    if (!tskip(&c)) {
        return THEME_ERROR;
    }
    if (*c.p != '{') {
        (void)tfail(&c, c.line, "expected '{' at the start of the theme");
        return THEME_ERROR;
    }
    c.p++;
    if (!tskip(&c)) {
        return THEME_ERROR;
    }
    if (*c.p == '}') {
        c.p++;
    } else {
        for (;;) {
            int key_line = c.line;
            if (!tstring(&c, key, sizeof key)) {
                return THEME_ERROR;
            }
            if (!tskip(&c)) {
                return THEME_ERROR;
            }
            if (*c.p != ':') {
                (void)tfail(&c, c.line, "expected ':' after '%s'", key);
                return THEME_ERROR;
            }
            c.p++;
            if (!tskip(&c)) {
                return THEME_ERROR;
            }
            /* 值有两种形态：带引号的字符串（角色 SGR 与 "color"），
             * 或裸整数（目前只有 "tab"）。 */
            if (*c.p == '"') {
                if (!tstring(&c, val, sizeof val)) {
                    return THEME_ERROR;
                }
                if (!tapply(&c, key_line, t, key, val, &seen)) {
                    return THEME_ERROR;
                }
            } else if (*c.p >= '0' && *c.p <= '9') {
                long num = 0;
                while (*c.p >= '0' && *c.p <= '9') {
                    num = num * 10 + (long)(*c.p - '0');
                    if (num > 1000000) {
                        (void)tfail(&c, key_line, "number too large for '%s'",
                                    key);
                        return THEME_ERROR;
                    }
                    c.p++;
                }
                if (!tapply_int(&c, key_line, t, key, num, &seen)) {
                    return THEME_ERROR;
                }
            } else {
                (void)tfail(&c, c.line,
                            "expected a string or a number after '%s'", key);
                return THEME_ERROR;
            }
            if (!tskip(&c)) {
                return THEME_ERROR;
            }
            if (*c.p == ',') {
                c.p++;
                if (!tskip(&c)) {
                    return THEME_ERROR;
                }
                if (*c.p == '}') { /* 尾逗号 */
                    c.p++;
                    break;
                }
                continue;
            }
            if (*c.p == '}') {
                c.p++;
                break;
            }
            (void)tfail(&c, c.line, "expected ',' or '}' after '%s'", key);
            return THEME_ERROR;
        }
    }

    if (!tskip(&c)) {
        return THEME_ERROR;
    }
    if (*c.p != '\0') {
        (void)tfail(&c, c.line, "trailing content after the theme object");
        return THEME_ERROR;
    }
    return THEME_OK;
}

ThemeStatus theme_load_file(const char *path, TatumTheme *t, ThemeError *err) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (err) {
            err->line = 0;
            err->message[0] = '\0';
        }
        return THEME_NOT_FOUND;
    }
    size_t cap = 1u << 12;
    size_t n = 0;
    char  *buf = (char *)malloc(cap);
    if (!buf) {
        fclose(f);
        if (err) {
            err->line = 0;
            (void)snprintf(err->message, sizeof err->message, "out of memory");
        }
        return THEME_ERROR;
    }
    for (;;) {
        if (n + 1 >= cap) {
            size_t ncap = cap * 2;
            char  *nb = (char *)realloc(buf, ncap);
            if (!nb) {
                free(buf);
                fclose(f);
                if (err) {
                    err->line = 0;
                    (void)snprintf(err->message, sizeof err->message,
                                   "out of memory");
                }
                return THEME_ERROR;
            }
            buf = nb;
            cap = ncap;
        }
        size_t got = fread(buf + n, 1, cap - n - 1, f);
        n += got;
        if (got == 0) {
            break;
        }
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        free(buf);
        if (err) {
            err->line = 0;
            (void)snprintf(err->message, sizeof err->message,
                           "read error on '%s'", path);
        }
        return THEME_ERROR;
    }
    buf[n] = '\0';
    ThemeStatus st = theme_parse_text(buf, t, err);
    free(buf);
    return st;
}

void theme_print(FILE *out, const TatumTheme *t) {
    int tab = t->tab_width > 0 ? t->tab_width : THEME_TAB_DEFAULT;

    fputs("{\n", out);
    fputs("  // tatum theme: empty string means \"no styling\"\n", out);
    fprintf(out, "  \"color\": \"%s\",\n", theme_mode_name(t->mode));
    fprintf(out, "  \"tab\": %d,\n", tab);
    for (int r = 0; r < TATUM_ROLE_COUNT; r++) {
        fprintf(out, "  \"%s\": \"%s\"%s\n", ROLE_NAMES[r], t->style[r],
                r + 1 < TATUM_ROLE_COUNT ? "," : "");
    }
    fputs("}\n", out);
}

/* ================================================================
 * 模式判定与终端能力（ADR-0103 D2）
 * ================================================================ */

TatumColorMode theme_resolve_mode(TatumColorMode cli, bool cli_given,
                                  const TatumTheme *t) {
    if (cli_given) {
        return cli;
    }
    if (t && t->mode_from_file) {
        return t->mode;
    }
    /* no-color.org：变量存在且**非空**即关闭（空串视为未设置）。 */
    const char *no = getenv("NO_COLOR");
    if (no && no[0] != '\0') {
        return TATUM_COLOR_NEVER;
    }
    const char *force = getenv("CLICOLOR_FORCE");
    if (force && force[0] != '\0' && strcmp(force, "0") != 0) {
        return TATUM_COLOR_ALWAYS;
    }
    return TATUM_COLOR_AUTO;
}

#ifdef _WIN32
/* 返回 1 = VT 已可用，0 = 不是控制台（重定向），-1 = 是控制台但启用失败。
 * 每次调用都查一次；SetConsoleMode 只在缺失该位时调用。 */
static int vt_status(FILE *f) {
    intptr_t raw = _get_osfhandle(_fileno(f));
    if (raw == -1) {
        return 0;
    }
    HANDLE h = (HANDLE)raw;
    DWORD  mode = 0;
    if (!GetConsoleMode(h, &mode)) {
        return 0;
    }
    if ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0) {
        return 1;
    }
    if (!SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        return -1;
    }
    return 1;
}
#endif

bool theme_stream_enabled(FILE *stream, TatumColorMode mode, bool *vt_failed) {
    if (vt_failed) {
        *vt_failed = false;
    }
    if (mode == TATUM_COLOR_NEVER) {
        return false;
    }
#ifdef _WIN32
    int vt = vt_status(stream);
    if (mode == TATUM_COLOR_ALWAYS) {
        if (vt < 0) {
            if (vt_failed) {
                *vt_failed = true;
            }
            return false;
        }
        return true;
    }
    if (!tatum_isatty(stream)) {
        return false;
    }
    {
        const char *term = getenv("TERM");
        if (term && strcmp(term, "dumb") == 0) {
            return false;
        }
    }
    if (vt < 0) {
        if (vt_failed) {
            *vt_failed = true;
        }
        return false;
    }
    return true;
#else
    if (mode == TATUM_COLOR_ALWAYS) {
        return true;
    }
    if (!tatum_isatty(stream)) {
        return false;
    }
    {
        const char *term = getenv("TERM");
        if (term && strcmp(term, "dumb") == 0) {
            return false;
        }
    }
    return true;
#endif
}

/* ================================================================
 * SGR 原语
 * ================================================================ */

static bool role_active(const TatumTheme *t, TatumRole role, bool enabled) {
    return enabled && t && role >= 0 && role < TATUM_ROLE_COUNT &&
           t->style[role][0] != '\0';
}

void theme_begin(FILE *out, const TatumTheme *t, TatumRole role,
                 bool enabled) {
    if (!role_active(t, role, enabled)) {
        return;
    }
    fputs("\x1b[", out);
    fputs(t->style[role], out);
    fputc('m', out);
}

void theme_end(FILE *out, const TatumTheme *t, TatumRole role, bool enabled) {
    if (!role_active(t, role, enabled)) {
        return;
    }
    fputs("\x1b[0m", out);
}

void theme_putn(FILE *out, const TatumTheme *t, TatumRole role, bool enabled,
                const char *text, size_t n) {
    if (!role_active(t, role, enabled)) {
        (void)fwrite(text, 1, n, out);
        return;
    }
    theme_begin(out, t, role, enabled);
    (void)fwrite(text, 1, n, out);
    theme_end(out, t, role, enabled);
}

void theme_put(FILE *out, const TatumTheme *t, TatumRole role, bool enabled,
               const char *text) {
    theme_putn(out, t, role, enabled, text, strlen(text));
}

/* ================================================================
 * 显示级分类器（ADR-0103 D6）
 * ================================================================ */

/* 显示级关键字表：只列结构性词，不参与语义。语言新增伪指令时同步
 * 本表（TC-142 的 Python 用例覆盖代表性行；分类错了只影响颜色）。 */
static const char *const KEYWORDS[] = {
    "bits",   "org",    "section", "global", "extern",  "cpu",
    "align",  "default", "times",  "equ",    "incbin",
    "db",     "dw",     "dd",      "dq",     "dt",      "do",
    "dy",     "dz",     "float",   "double",
    "resb",   "resw",   "resd",    "resq",   "rest",    "reso",
    "resy",   "resz",
    "byte",   "word",   "dword",   "qword",  "tword",   "oword",
    "yword",  "zword",
    "rel",    "abs",    "far",     "near",   "short",   "strict",
    "use16",  "use32",  "use64",
};

bool theme_is_keyword(const char *word) {
    for (size_t i = 0; i < sizeof KEYWORDS / sizeof KEYWORDS[0]; i++) {
        if (strcasecmp(KEYWORDS[i], word) == 0) {
            return true;
        }
    }
    return false;
}

/* 指令前缀：它们出现在语句首，但真正的助记符在后面，所以碰到它们
 * 不清「语句首」标志。 */
static bool is_prefix_word(const char *w) {
    return strcasecmp(w, "rep") == 0 || strcasecmp(w, "repe") == 0 ||
           strcasecmp(w, "repz") == 0 || strcasecmp(w, "repne") == 0 ||
           strcasecmp(w, "repnz") == 0 || strcasecmp(w, "lock") == 0;
}

static bool ident_start(unsigned char c) {
    return isalpha((int)c) != 0 || c == '_';
}

static bool ident_char(unsigned char c) {
    return isalnum((int)c) != 0 || c == '_' || c == '.';
}

static void put_span(FILE *out, const TatumTheme *t, bool enabled,
                     TatumRole role, const char *s, size_t n) {
    theme_putn(out, t, role, enabled, s, n);
}

void theme_text(FILE *out, const TatumTheme *t, bool enabled,
                TatumTextMode mode, const char *text) {
    if (!text) {
        return;
    }
    if (!enabled) {
        fputs(text, out);
        return;
    }

    const char *p = text;
    bool        stmt_start = true;

    while (*p) {
        unsigned char c = (unsigned char)*p;

        if (c == ' ' || c == '\t') {
            fputc(c, out);
            p++;
            continue;
        }

        /* 注释：行注释与块注释都在这里起（D6 第 1 条），直到行尾。 */
        if (c == '/' && p[1] == '/') {
            put_span(out, t, enabled, TATUM_ROLE_COMMENT, p, strlen(p));
            return;
        }
        if (c == '/' && p[1] == '*') {
            put_span(out, t, enabled, TATUM_ROLE_COMMENT, p, strlen(p));
            return;
        }

        /* 字符串：单双引号，反斜杠跳过下一个字符（D6 第 2 条）。 */
        if (c == '\'' || c == '"') {
            const char *q = p + 1;
            while (*q) {
                if (*q == '\\' && q[1] != '\0') {
                    q += 2;
                    continue;
                }
                if ((unsigned char)*q == c) {
                    q++;
                    break;
                }
                q++;
            }
            put_span(out, t, enabled, TATUM_ROLE_STRING, p, (size_t)(q - p));
            p = q;
            stmt_start = false;
            continue;
        }

        /* `;`：源码里是语句分隔符（D6 第 7 条），反汇编里是注释起点。 */
        if (c == ';') {
            if (mode == TATUM_TEXT_DISASM) {
                put_span(out, t, enabled, TATUM_ROLE_COMMENT, p, strlen(p));
                return;
            }
            put_span(out, t, enabled, TATUM_ROLE_PUNCT, p, 1);
            p++;
            stmt_start = true;
            continue;
        }

        /* `#` 元前缀与其后的标识符整体算关键字（D6 第 5 条）。 */
        if (c == '#') {
            const char *q = p + 1;
            while (*q && ident_char((unsigned char)*q)) {
                q++;
            }
            put_span(out, t, enabled, TATUM_ROLE_KEYWORD, p, (size_t)(q - p));
            p = q;
            stmt_start = false;
            continue;
        }

        /* 数字：0x/0b/0o、十进制、浮点，以及 `1to16` 这类「数字+字母」
         * 整体按立即数处理（D6 第 3 条）。 */
        if (isdigit((int)c) ||
            (c == '.' && isdigit((int)(unsigned char)p[1]))) {
            const char *q = p;
            if (q[0] == '0' && (q[1] == 'x' || q[1] == 'X' || q[1] == 'b' ||
                                q[1] == 'B' || q[1] == 'o' || q[1] == 'O')) {
                q += 2;
            }
            while (*q && (isalnum((int)(unsigned char)*q) || *q == '.' ||
                          *q == '_')) {
                q++;
            }
            put_span(out, t, enabled, TATUM_ROLE_IMMEDIATE, p, (size_t)(q - p));
            p = q;
            stmt_start = false;
            continue;
        }

        /* 标识符与 `.local` 形态的局部标签（D6 第 4 条）。 */
        {
            size_t dot = (c == '.' && (ident_start((unsigned char)p[1]) != 0))
                             ? 1u
                             : 0u;
            if (ident_start(c) || dot) {
                const char *q = p + dot;
                while (*q && ident_char((unsigned char)*q)) {
                    q++;
                }
                char   word[48];
                size_t n = 0;
                for (const char *r = p; r < q && n + 1 < sizeof word; r++) {
                    word[n++] = *r;
                }
                word[n] = '\0';

                const char *e = q;
                while (*e == ' ' || *e == '\t') {
                    e++;
                }
                bool is_def = (*e == ':');

                TatumRole role;
                bool      keep_start = false;
                if (lang_is_register(word)) {
                    /* `es:`/`fs:` 先按寄存器命中，不当标签定义。 */
                    role = TATUM_ROLE_REGISTER;
                } else if (stmt_start && is_prefix_word(word)) {
                    role = TATUM_ROLE_MNEMONIC;
                    keep_start = true;
                } else if (stmt_start && lang_is_mnemonic(word)) {
                    role = TATUM_ROLE_MNEMONIC;
                } else if (is_def) {
                    /* 标签定义不算「语句已开始」：`start: mov ax, 1` 里
                     * 的 mov 仍是语句首，要按助记符着色。 */
                    role = TATUM_ROLE_LABEL;
                    keep_start = true;
                } else if (theme_is_keyword(word)) {
                    role = TATUM_ROLE_KEYWORD;
                } else {
                    role = TATUM_ROLE_LABEL; /* 引用 */
                }
                put_span(out, t, enabled, role, p, (size_t)(q - p));
                p = q;
                stmt_start = keep_start;
                continue;
            }
        }

        /* 其余标点/运算符：一次一个字节（非 ASCII 字节同样落到这里，
         * 保持原样输出，不破坏 UTF-8 序列）。 */
        put_span(out, t, enabled, TATUM_ROLE_PUNCT, p, 1);
        p++;
    }
}
