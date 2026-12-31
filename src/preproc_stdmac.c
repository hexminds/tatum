/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "outfile.h"
#include "preproc_internal.h"

/* preproc_stdmac.c: 内置标准宏与 %use 包。 */

/* ================================================================
 * PP 生命周期
 * ================================================================ */

/* 创建预定义宏条目（MK_BUILTIN，展开时按当前位置求值） */
Macro *pp_builtin_new(const char *name, MacroBuiltin which) {
    Macro *m = macro_new(name, MK_BUILTIN, false, 0);
    m->builtin = which;
    return m;
}

/* ---------------- 标准宏族 `__?…?__`（ADR-0080） ---------------- */

/* NASM 3.02 实际定义的 27 个名字（逐个 `%ifdef` 量过，ADR-0080 §2.1）。
 * 不列 `__?DEBUG_FORMAT?__` / `__?NASM_SNAPSHOT?__` / `__?ENDIAN?__`——
 * 3.02 自身也没定义，补上反而是另一种谎报。 */
static const char *const PP_STDMAC_NAMES[] = {"FILE",
                                              "LINE",
                                              "BITS",
                                              "PTR",
                                              "PASS",
                                              "OUTPUT_FORMAT",
                                              "SECT",
                                              "DEFAULT",
                                              "LIST_OPTIONS",
                                              "LIST_OPTIONS_DEFAULT",
                                              "NASM_LIMITS",
                                              "NASM_VER",
                                              "NASM_MAJOR",
                                              "NASM_MINOR",
                                              "NASM_SUBMINOR",
                                              "NASM_PATCHLEVEL",
                                              "NASM_VERSION_ID",
                                              "DATE",
                                              "DATE_NUM",
                                              "TIME",
                                              "TIME_NUM",
                                              "POSIX_TIME",
                                              "UTC_DATE",
                                              "UTC_DATE_NUM",
                                              "UTC_TIME",
                                              "UTC_TIME_NUM",
                                              "SECTALIGN_ALIGN_UPDATES_SECTION",
                                              NULL};

void pp_register_stdmacs(PP *pp) {
    for (size_t i = 0; PP_STDMAC_NAMES[i]; i++) {
        const char *n = PP_STDMAC_NAMES[i];
        SBuf full;
        sbuf_init(&full);
        sbuf_puts(&full, "__?");
        sbuf_puts(&full, n);
        sbuf_puts(&full, "?__");
        Macro *m = pp_builtin_new(full.data, BUILTIN_STDMAC);
        m->stdmac = n;
        (void)ms_put(pp->macros, m);
        sbuf_free(&full);
    }
}

const UsePkg USE_PKGS[TATUM_USE_PKG_COUNT] = {
    {"altreg", TATUM_USEMAC_ALTREG}, {"smartalign", TATUM_USEMAC_SMARTALIGN},
    {"fp", TATUM_USEMAC_FP},         {"ifunc", TATUM_USEMAC_IFUNC},
    {"masm", TATUM_USEMAC_MASM},     {"vtern", TATUM_USEMAC_VTERN}};

const UsePkg *use_pkg_find(const char *name) {
    if (!name) {
        return NULL;
    }
    for (size_t i = 0; i < TATUM_USE_PKG_COUNT; i++) {
        if (strcasecmp(USE_PKGS[i].name, name) == 0) {
            return &USE_PKGS[i];
        }
    }
    return NULL;
}

void pp_register_pkg_builtins(PP *pp) {
    SBuf full;
    sbuf_init(&full);
#define REG_PKG_BUILTIN(name, which, npar, kind)                                                   \
    do {                                                                                           \
        full.len = 0;                                                                              \
        if (full.data) {                                                                           \
            full.data[0] = '\0';                                                                   \
        }                                                                                          \
        sbuf_puts(&full, "__?");                                                                   \
        sbuf_puts(&full, (name));                                                                  \
        sbuf_puts(&full, "?__");                                                                   \
        Macro *m = pp_builtin_new(full.data, (which));                                             \
        m->nparams = (npar);                                                                       \
        m->stdmac = (kind);                                                                        \
        (void)ms_put(pp->macros, m);                                                               \
    } while (0)

    for (size_t i = 0; PP_FLOATIZE_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_FLOATIZE_NAMES[i], BUILTIN_FLOATIZE, 1, PP_FLOATIZE_NAMES[i]);
    }
    for (size_t i = 0; PP_FLOAT_SPECIAL_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_FLOAT_SPECIAL_NAMES[i], BUILTIN_FLOAT_SPECIAL, 0,
                        PP_FLOAT_SPECIAL_NAMES[i]);
    }
    for (size_t i = 0; PP_ILOG2_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_ILOG2_NAMES[i], BUILTIN_ILOG2, 1, PP_ILOG2_NAMES[i]);
    }
    REG_PKG_BUILTIN("masm_ptr", BUILTIN_MASM_PTR, 0, "masm_ptr");
    REG_PKG_BUILTIN("masm_flat", BUILTIN_MASM_FLAT, 0, "masm_flat");
#undef REG_PKG_BUILTIN
    sbuf_free(&full);
}

static void push_std_tok(TokVec *out, TokKind kind, const char *text, const Tok *at,
                         int sp_before) {
    Tok t = {0};
    t.kind = kind;
    t.text = str_dup(text);
    t.line = at->line;
    t.col = at->col;
    t.sp_before = sp_before;
    t.sp_count = sp_before;
    tv_push(out, t);
}

static void push_std_str(TokVec *out, const char *s, char quote, const Tok *at) {
    SBuf b;
    sbuf_init(&b);
    sbuf_putc(&b, quote);
    sbuf_puts(&b, s);
    sbuf_putc(&b, quote);
    push_std_tok(out, TK_STRING, b.data, at, at->sp_before);
    sbuf_free(&b);
}

/* 取本地时间或 UTC（`__?DATE?__` 族）。拿不到时退化为 1970-01-01。 */
static void stdmac_now(int utc, struct tm *out) {
    time_t t = time(NULL);
    struct tm *p = utc ? gmtime(&t) : localtime(&t);
    if (p) {
        *out = *p;
    } else {
        memset(out, 0, sizeof *out);
        out->tm_year = 70;
        out->tm_mday = 1;
    }
}

void stdmac_expand(PP *pp, const char *file, const char *name, const Tok *at, TokVec *out) {
    struct tm tm;
    char buf[64];

    if (strcmp(name, "FILE") == 0) {
        /* NASM 给的是单引号串；tatum 统一走 string_encode（反引号），
         * `db` 出来的字节相同，`%defstr` 的文本不同（ADR-0080 §4）。 */
        Tok t = {0};
        t.kind = TK_STRING;
        t.text = string_encode(file, strlen(file));
        t.line = at->line;
        t.col = at->col;
        t.sp_before = at->sp_before;
        t.sp_count = at->sp_count;
        t.ws = at->ws ? str_dup(at->ws) : NULL;
        tv_push(out, t);
        return;
    }
    if (strcmp(name, "LINE") == 0) {
        /* 记号自带的行号：宏体里的 `__?LINE?__` 报**定义处**行（实测），
         * 与 `__LINE__` 的调用点语义是两回事（ADR-0080 D2）。 */
        push_num_repl(out, at, at->def_line ? at->def_line : at->line);
        return;
    }
    if (strcmp(name, "BITS") == 0) {
        push_num_repl(out, at, pp->bits);
        return;
    }
    if (strcmp(name, "PTR") == 0) {
        push_std_tok(out, TK_IDENT, pp->bits >= 64 ? "qword" : (pp->bits >= 32 ? "dword" : "word"),
                     at, at->sp_before);
        return;
    }
    if (strcmp(name, "PASS") == 0) {
        push_num_repl(out, at, pp->pass);
        return;
    }
    if (strcmp(name, "OUTPUT_FORMAT") == 0) {
        /* 裸标识符，不是引号串——实测 `db __?OUTPUT_FORMAT?__` 报
         * `symbol 'bin' not defined`。 */
        push_std_tok(out, TK_IDENT, pp->ofmt ? pp->ofmt : "bin", at, at->sp_before);
        return;
    }
    if (strcmp(name, "SECT") == 0) {
        SBuf b;
        sbuf_init(&b);
        sbuf_puts(&b, "[section ");
        sbuf_puts(&b, pp->sect && pp->sect[0] ? pp->sect : ".text");
        sbuf_putc(&b, ']');
        TokVec sub;
        tv_init(&sub);
        if (lex_line_quiet(file, at->line, b.data, pp->prefix, ';', &sub)) {
            for (size_t k = 0; k < sub.n; k++) {
                Tok c = tok_clone(&sub.v[k]);
                c.line = at->line;
                free(c.ws);
                c.ws = NULL;
                c.sp_before = k == 0 ? at->sp_before : (k == 2 ? 1 : 0);
                c.sp_count = c.sp_before;
                tv_push(out, c);
            }
        }
        tv_free(&sub);
        sbuf_free(&b);
        return;
    }
    if (strcmp(name, "DEFAULT") == 0) {
        /* tatum 不支持 `[default]`，恒报默认状态（ADR-0080 §4）。 */
        static const struct {
            const char *text;
            int space;
        } toks[] = {
            {"abs", 0}, {",", 0}, {"fs", 0},  {":", 0}, {"abs", 0},   {",", 0},
            {"gs", 0},  {":", 0}, {"abs", 0}, {",", 0}, {"nobnd", 0},
        };
        for (size_t k = 0; k < sizeof toks / sizeof toks[0]; k++) {
            const char *w = toks[k].text;
            bool punct = w[0] == ',' || w[0] == ':';
            push_std_tok(out, punct ? TK_PUNCT : TK_IDENT, w, at,
                         k == 0 ? at->sp_before : toks[k].space);
        }
        return;
    }
    if (strcmp(name, "LIST_OPTIONS") == 0 || strcmp(name, "LIST_OPTIONS_DEFAULT") == 0) {
        /* tatum 没有 `-l` 子选项，永远是空串（NASM 无选项时同为 `''`）。 */
        push_std_str(out, "", '\'', at);
        return;
    }
    if (strcmp(name, "NASM_LIMITS") == 0) {
        /* 报 tatum 自己的极限名，与 `%limit` 同源（ADR-0080 D4）。 */
        for (size_t k = 0; k < sizeof PP_LIMITS / sizeof PP_LIMITS[0]; k++) {
            if (k) {
                push_std_tok(out, TK_PUNCT, ",", at, 0);
            }
            push_std_str(out, PP_LIMITS[k].name, '\'', at);
        }
        return;
    }
    if (strcmp(name, "NASM_VER") == 0) {
        /* 方言兼容级别，不是 tatum 自身版本（ADR-0080 D3）。 */
        push_std_str(out, "3.02", '"', at);
        return;
    }
    if (strcmp(name, "NASM_MAJOR") == 0) {
        push_num_repl(out, at, 3);
        return;
    }
    if (strcmp(name, "NASM_MINOR") == 0) {
        push_num_repl(out, at, 2);
        return;
    }
    if (strcmp(name, "NASM_SUBMINOR") == 0) {
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "NASM_PATCHLEVEL") == 0) {
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "NASM_VERSION_ID") == 0) {
        push_num_repl(out, at, 0x03020000LL);
        return;
    }
    if (strcmp(name, "SECTALIGN_ALIGN_UPDATES_SECTION") == 0) {
        /* tatum 的 `align` 不顺带 `sectalign`（ADR-0080 §4），所以答 0。 */
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "DATE") == 0 || strcmp(name, "UTC_DATE") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
        push_std_str(out, buf, '"', at);
        return;
    }
    if (strcmp(name, "DATE_NUM") == 0 || strcmp(name, "UTC_DATE_NUM") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%Y%m%d", &tm);
        push_num_repl(out, at, strtoll(buf, NULL, 10));
        return;
    }
    if (strcmp(name, "TIME") == 0 || strcmp(name, "UTC_TIME") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%H:%M:%S", &tm);
        push_std_str(out, buf, '"', at);
        return;
    }
    if (strcmp(name, "TIME_NUM") == 0 || strcmp(name, "UTC_TIME_NUM") == 0) {
        /* `HHMMSS`，不是秒数——实测 17:12:38 → 171238（ADR-0080 §2.1）。 */
        stdmac_now(name[0] == 'U', &tm);
        push_num_repl(out, at, (int64_t)tm.tm_hour * 10000 + (int64_t)tm.tm_min * 100 + tm.tm_sec);
        return;
    }
    if (strcmp(name, "POSIX_TIME") == 0) {
        push_num_repl(out, at, (int64_t)time(NULL));
        return;
    }
    /* 表里没有的名字走不到这里；真到了就当未定义，原样保留调用。 */
    push_std_tok(out, TK_IDENT, at->text, at, at->sp_before);
}

/* 执行一次内嵌包源码（ADR-0081 D2）。NASM 把 stdmac 当虚拟 include，
 * 包里的非定义行不进 -E 输出；这里临时换掉出口，宏定义副作用保留。 */
bool pp_load_use_package(PP *pp, const UsePkg *pkg) {
    size_t nlines = 0;
    while (pkg->lines[nlines]) {
        nlines++;
    }
    FILE *sink = tatum_tmpfile();
    if (!sink) {
        diag_error_c("IO007", NULL, 0, "cannot create temporary file for macro package");
        return false;
    }
    SBuf fname;
    sbuf_init(&fname);
    sbuf_puts(&fname, "<use:");
    sbuf_puts(&fname, pkg->name);
    sbuf_puts(&fname, ">");

    FILE *save_out = pp->out;
    SBuf *save_listing = pp->listing;
    bool save_markers = pp->line_markers;
    bool save_changed = pp->line_changed;
    bool save_loading = pp->loading_package;
    int save_line = pp->cur_line;
    const char *save_path = pp->cur_path;

    pp->out = sink;
    pp->listing = NULL;
    pp->line_markers = false;
    pp->loading_package = true;
    Src src;
    src_init_lines(&src, pkg->lines, NULL, nlines, 1, fname.data);
    exec_source(pp, &src, false, 0);
    src_destroy(&src);

    pp->out = save_out;
    pp->listing = save_listing;
    pp->line_markers = save_markers;
    pp->line_changed = save_changed;
    pp->loading_package = save_loading;
    pp->cur_line = save_line;
    pp->cur_path = save_path;
    sbuf_free(&fname);
    fclose(sink);
    return true;
}
