#include "preproc_internal.h"

/* preproc_directive.c: %include/%depend/%pragma/%line/%note/%use、别名、%clear/%unmacro、MASM 改写。 */


/* 处理 %define 全家桶（define/xdefine/idefine/ixdefine/assign/iassign） */
/* 名字记号的解析结果（ADR-0079 D2）：普通标识符落在全局 `pp->macros`，
 * `%$name` / `%$$name` 落在目标上下文的局部命名空间（大小写敏感）。
 * 返回 1 = 全局，2 = 上下文局部，0 = 形态不合法（调用方报码），
 * -1 = 上下文解析已报错。 */
static int name_target(PP *pp, const char *file, const Tok *t,
                       MacroStore **store, const char **bare) {
    if (t->kind == TK_IDENT) {
        *store = pp->macros;
        *bare = t->text;
        return 1;
    }
    if (t->kind == TK_MREF && mref_is_ctx_name(t->text)) {
        long idx = ctx_resolve(pp, file, t, bare);
        if (idx < 0) {
            return -1;
        }
        *store = pp->ctx[idx].locals;
        return 2;
    }
    return 0;
}

static void handle_define(PP *pp, const char *file, TokVec *tv,
                          MacroKind kind, bool icase, int depth) {
    /* 注释对语义透明：定义行中的行/块注释均不参与形参与宏体解析 */
    tv_strip_comments(tv);
    const char *dname = tv->v[0].text;
    int line = tv->v[0].line;

    MacroStore *store = NULL;
    const char *name = NULL;
    int nk = tv->n < 2 ? 0 : name_target(pp, file, &tv->v[1], &store, &name);
    if (nk <= 0) {
        if (nk == 0) {
            diag_error_c("PP008", file, line, "%%%s requires a macro name",
                         dname);
        }
        return;
    }

    /* 紧邻无空格的参数列表：记录形参名，供宏体中的裸标识符引用。
     * 名字借用 tv 的存储，在本函数结束前有效。 */
    int nparams = 0;
    int paren_decl = 0;
    size_t bi = 2;
    const char **pnames = NULL;
    unsigned char *pmods = NULL;
    unsigned char cur_mod = 0;
    size_t cap_names = 0;
    if (bi < tv->n && tv->v[bi].kind == TK_PUNCT &&
        strcmp(tv->v[bi].text, "(") == 0 && !tv->v[bi].sp_before) {
        paren_decl = 1;
        bi++;
        bool expect_name = true;
        for (;; bi++) {
            if (bi >= tv->n || tv->v[bi].kind == TK_COMMENT) {
                diag_error_c("PP016", file, line,
                             "unterminated parameter list in %%%s", dname);
                free(pnames);
                free(pmods);
                return;
            }
            Tok *t = &tv->v[bi];
            if (t->kind == TK_PUNCT && strcmp(t->text, ")") == 0) {
                if (expect_name && nparams > 0) {
                    diag_error_c("PP017", file, line,
                                 "expected parameter name in %%%s", dname);
                    free(pnames);
                    return;
                }
                bi++;
                break;
            }
            if (!expect_name) {
                if (t->kind == TK_PUNCT && strcmp(t->text, ",") == 0) {
                    expect_name = true;
                    continue;
                }
                /* `a+`：最后一个形参贪婪（手册 5.3.1） */
                if (t->kind == TK_PUNCT && strcmp(t->text, "+") == 0 &&
                    nparams > 0) {
                    pmods[nparams - 1] |= PM_GREEDY;
                    continue;
                }
                diag_error_c("PP018", file, line,
                             "expected ',' or ')' in parameter list");
                free(pnames);
                free(pmods);
                return;
            }
            if (t->kind != TK_IDENT) {
                /* 形参声明可带 `&`/`&&`/`!` 修饰符（手册 5.3.1；%map 的
                 * 例子就写 `%define alpha(&x) x`）。记录在 pmods 上，
                 * 代入时由 substitute_args() 处理。 */
                if (t->kind == TK_PUNCT &&
                    (strcmp(t->text, "&") == 0 ||
                     strcmp(t->text, "&&") == 0 ||
                     strcmp(t->text, "!") == 0)) {
                    if (t->text[0] == '!') {
                        cur_mod |= PM_BANG;
                    } else if (strcmp(t->text, "&&") == 0) {
                        cur_mod |= PM_AMP | PM_AMP2;
                    } else if (cur_mod & PM_AMP) {
                        cur_mod |= PM_AMP2; /* 两个 `&` 记号 = `&&` */
                    } else {
                        cur_mod |= PM_AMP;
                    }
                    continue;
                }
                diag_error_c("PP017", file, line,
                             "expected parameter name in %%%s", dname);
                free(pnames);
                free(pmods);
                return;
            }
            for (int k = 0; k < nparams; k++) {
                if (strcmp(pnames[k], t->text) == 0) {
                    diag_error_c("PP019", file, line,
                                 "duplicate parameter name '%s' in macro '%s'",
                                 t->text, name);
                    free(pnames);
                    return;
                }
            }
            if ((size_t)nparams == cap_names) {
                size_t ncap = cap_names ? cap_names * 2 : 4;
                const char **np =
                    (const char **)realloc(pnames, ncap * sizeof *np);
                if (!np) {
                    free(pnames);
                    diag_oom();
                }
                pnames = np;
                unsigned char *nmod = (unsigned char *)realloc(
                    pmods, ncap * sizeof *pmods);
                if (!nmod) {
                    free(pnames);
                    free(pmods);
                    diag_oom();
                }
                pmods = nmod;
                cap_names = ncap;
            }
            pnames[nparams] = t->text;
            nparams++;
            pmods[nparams - 1] = cur_mod;
            cur_mod = 0;
            expect_name = false;
        }
    }

    /* 构建宏体：丢弃注释与 %dnl 之后的内容；%N 与形参名转为 TK_PARAM */
    TokVec body;
    tv_init(&body);
    for (size_t i = bi; i < tv->n; i++) {
        Tok *t = &tv->v[i];
        if (t->kind == TK_COMMENT) {
            break;
        }
        if (t->kind == TK_MREF && strcasecmp(t->text, "dnl") == 0) {
            break;
        }
        /* `%*?` / `%*??` / `%,` 在词法上是散件（% + * + ? / % + ,），
         * 单行宏体里合成一个记号，语义交给 substitute_args。 */
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            i + 1 < tv->n) {
            const Tok *n1 = &tv->v[i + 1];
            if (n1->kind == TK_PUNCT && strcmp(n1->text, ",") == 0 &&
                !n1->sp_before) {
                Tok mk = {0};
                mk.kind = TK_MREF;
                mk.text = str_dup(",");
                mk.line = t->line;
                mk.col = t->col;
                mk.sp_before = t->sp_before;
                mk.sp_count = t->sp_count;
                mk.ws = t->ws ? str_dup(t->ws) : NULL;
                tv_push(&body, mk);
                i += 1;
                continue;
            }
            if (n1->kind == TK_PUNCT && strcmp(n1->text, "*") == 0 &&
                !n1->sp_before && i + 2 < tv->n) {
                const Tok *n2 = &tv->v[i + 2];
                /* `?` 不是标识符起始字符，词法上按标点给出（`??` 是两个
                 * 标点），三种形态都要收。 */
                bool is_q = (n2->kind == TK_IDENT || n2->kind == TK_PUNCT) &&
                            n2->text[0] == '?' && !n2->sp_before;
                bool qqmark = false;
                size_t eat = 2;
                if (is_q && strcmp(n2->text, "??") == 0) {
                    qqmark = true;
                } else if (is_q && n2->text[1] == '\0' && i + 3 < tv->n) {
                    const Tok *n3 = &tv->v[i + 3];
                    if ((n3->kind == TK_IDENT || n3->kind == TK_PUNCT) &&
                        strcmp(n3->text, "?") == 0 && !n3->sp_before) {
                        qqmark = true;
                        eat = 3;
                    }
                }
                if (is_q) {
                    Tok mk = {0};
                    mk.kind = TK_MREF;
                    mk.text = str_dup(qqmark ? "*??" : "*?");
                    mk.line = t->line;
                    mk.col = t->col;
                    mk.sp_before = t->sp_before;
                    mk.sp_count = t->sp_count;
                    mk.ws = t->ws ? str_dup(t->ws) : NULL;
                    tv_push(&body, mk);
                    i += eat;
                    continue;
                }
            }
        }
        if (t->kind == TK_MREF && all_digits_str(t->text)) {
            long idx = strtol(t->text, NULL, 10);
            if (idx > nparams) {
                diag_error_c_at("PP020", file, t->line, t->col,
                                "parameter %%%ld out of range in macro '%s' "
                                "(%d parameter(s))",
                                idx, name, nparams);
                tv_free(&body);
                free(pnames);
                free(pmods);
                return;
            }
            Tok p = {0};
            p.kind = TK_PARAM;
            p.text = str_dup(t->text);
            p.line = t->line;
            p.col = t->col;
            p.sp_before = t->sp_before;
            p.sp_count = t->sp_count;
            p.ws = t->ws ? str_dup(t->ws) : NULL;
            p.index = (int)idx;
            tv_push(&body, p);
            continue;
        }
        /* 形参名（大小写敏感）在宏体中以裸标识符出现时按参数引用处理；
         * 字符串字面量是 TK_STRING，不受影响。 */
        if (t->kind == TK_IDENT) {
            bool converted = false;
            for (int k = 0; k < nparams; k++) {
                if (strcmp(pnames[k], t->text) == 0) {
                    Tok p = {0};
                    p.kind = TK_PARAM;
                    p.text = str_dup(t->text);
                    p.line = t->line;
                    p.col = t->col;
                    p.sp_before = t->sp_before;
                    p.sp_count = t->sp_count;
                    p.ws = t->ws ? str_dup(t->ws) : NULL;
                    p.index = k + 1;
                    tv_push(&body, p);
                    converted = true;
                    break;
                }
            }
            if (converted) {
                continue;
            }
        }
        tv_push(&body, tok_clone(t));
    }
    free(pnames);

    Macro *m = macro_new(name, kind, icase, nparams);
    m->param_mod = pmods; /* 所有权移交 */
    m->paren_decl = paren_decl;
    tv_free(&m->body);
    m->body = body;

    if (kind == MK_EAGER) {
        /* %xdefine：定义时展开（沿用当前嵌套深度） */
        if (!pp_expand(pp, file, &m->body, depth)) {
            macro_free(m);
            return;
        }
    } else if (kind == MK_NUM) {
        /* %assign / %iassign：展开后求值，只存数值（ADR-0051 D1）。字符常量
         * 同样按 1..8 字节小端打包成整数；折叠成功后在定义点发一条告警
         * 指路——把它当字符串用会静默写出与 NASM 不同的字节（ADR-0051 D2）。 */
        if (!pp_expand(pp, file, &m->body, depth)) {
            macro_free(m);
            return;
        }
        /* 先求值：空常量、超 8 字节、双引号三处校验都在 expr_eval 里，
         * 先判形态会让它们绕过校验。 */
        int64_t val;
        if (pp->use_loaded[1]) { /* smartalign 包加载后才认 `$`/`$$` */
            pp_resolve_here(pp, &m->body);
        }
        if (!expr_eval(&m->body, 0, m->body.n, &val, file)) {
            macro_free(m);
            return;
        }
        if (m->body.n == 1 && m->body.v[0].kind == TK_STRING &&
            expr_charconst_nbytes(m->body.v[0].text) >= 2) {
            /* 只有 ≥2 字节才会「按数值用就丢字节」（`db ch` 丢 'b'）。单字节
             * （`'A'`）折成字符码不丢信息，`%define` 之后字节一样。
             *
             * 单/双引号不处理转义（ADR-0069 D1），所以 `'\n'` 是 2 字节、
             * 也会走到这里——它的原意通常是「换行符」，此时建议改 `%define`
             * 是错的，该指路到反引号常量。 */
            if (strchr(m->body.v[0].text, '\\')) {
                diag_warn_c("PP027", file, line,
                            "character constant %s folded into %lld in "
                            "'%%%s %s'; single quotes do not process escapes, "
                            "so the backslash is a literal byte -- use a "
                            "backquoted constant for the escape",
                            m->body.v[0].text, (long long)val, dname, name);
            } else {
                diag_warn_c("PP027", file, line,
                            "character constant %s folded into %lld in "
                            "'%%%s %s'; use %%define for a string macro",
                            m->body.v[0].text, (long long)val, dname, name);
            }
        }
        m->value = val;
        tv_free(&m->body);
        tv_init(&m->body);
    }

    /* `%assign` 的语义就是可重复赋值（`%rep` 里的计数器），替换旧定义
     * 不告警（ADR-0031 D8）；单行宏（`%define`/`%xdefine` 族）同样静默，
     * 与 NASM 一致（ADR-0040 D2）。 */
    ms_put(store, m);
}

static void handle_undef(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    MacroStore *store = NULL;
    const char *name = NULL;
    int nk = tv->n < 2 ? 0 : name_target(pp, file, &tv->v[1], &store, &name);
    if (nk <= 0) {
        if (nk == 0) {
            diag_error_c("PP008", file, line, "%%undef requires a macro name");
        }
        return;
    }
    /* 两个命名空间独立存储，同名定义分别删除；上下文局部名只在本层删 */
    bool removed = ms_remove(store, name);
    if (nk == 1 && ms_remove(pp->mmacros, name)) {
        removed = true;
    }
    /* 未定义即无事可删：NASM 静默，这里也不告警（ADR-0040 D3）。 */
    (void)removed;
}


/* %defalias / %idefalias NAME TARGET：宏别名。
 *
 * 别名**不复制宏体**：展开时按 TARGET 的当前定义重定向，因此 TARGET 之后
 * 被重定义或删除，别名跟着变（NASM 5.3.3 的语义）。存储上是一个 MK_ALIAS
 * 条目，target 里只放名字。 */
static void handle_defalias(PP *pp, const char *file, TokVec *tv, bool icase) {
    int line = tv->v[0].line;
    if (tv->n < 3 || tv->v[1].kind != TK_IDENT || tv->v[2].kind != TK_IDENT) {
        diag_error_c("PP008", file, line,
                     "%%%s requires an alias name and a target name",
                     tv->v[0].text);
        return;
    }
    Macro *m = macro_new(tv->v[1].text, MK_ALIAS, icase, 0);
    m->target = str_dup(tv->v[2].text);
    /* 单行宏重定义静默替换：与 NASM 一致（ADR-0040 D2）。 */
    ms_put(pp->macros, m);
}


/* %undefalias NAME：只删别名，普通宏与多行宏不受影响。 */
static void handle_undefalias(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%undefalias requires an alias name");
        return;
    }
    const Macro *m = ms_find(pp->macros, tv->v[1].text);
    if (!m) {
        m = ms_find_icase(pp->macros, tv->v[1].text);
    }
    if (m && m->kind == MK_ALIAS) {
        ms_remove(pp->macros, m->name);
    }
}


/* %aliases on|off：全局开关。off 时别名按未定义处理（原样留在输出里）。 */
static void handle_aliases(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%aliases requires on or off");
        return;
    }
    if (strcasecmp(tv->v[1].text, "on") == 0) {
        pp->aliases_off = false;
    } else if (strcasecmp(tv->v[1].text, "off") == 0) {
        pp->aliases_off = true;
    } else {
        diag_error_c_at("PP008", file, tv->v[1].line, tv->v[1].col,
                        "%%aliases expects 'on' or 'off'");
    }
}


/* %clear：清空单行宏表；`%clear defalias` 只清别名。
 * 多行宏定义（MK_MULTI）两种情况都不动——NASM 的 %clear 只清单行宏。 */
static void handle_clear(PP *pp, const char *file, TokVec *tv) {
    (void)file;
    if (tv->n >= 2 && tv->v[1].kind == TK_IDENT &&
        strcasecmp(tv->v[1].text, "defalias") == 0) {
        ms_clear_alias(pp->macros);
        return;
    }
    ms_clear_single(pp->macros);
}


/* %unmacro：只删除多行宏命名空间中的定义（与 %undef 的联合删除区分） */
static void handle_unmacro(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%unmacro requires a macro name");
        return;
    }
    bool removed = ms_remove(pp->mmacros, tv->v[1].text);
    if (!removed && !pp->loading_package) {
        diag_warn_c("PP026", file, line, "multi-line macro '%s' is not defined",
                    tv->v[1].text);
    }
}


/* %unimacro：与 %unmacro 同语义（ADR-0076 D6）。计数不参与定位——NASM
 * 也只按名删多行宏定义，签名不匹配时静默成功；「未定义」沿用 %unmacro 的
 * PP026 告警（严格侧）。内嵌包源码里用它清空同名宏，NASM 不告警，故加载
 * 期间同样静默（ADR-0081 D2）。 */
static void handle_unimacro(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%unimacro requires a macro name");
        return;
    }
    bool removed = ms_remove(pp->mmacros, tv->v[1].text);
    if (!removed && !pp->loading_package) {
        diag_warn_c("PP026", file, line,
                    "multi-line macro '%s' is not defined", tv->v[1].text);
    }
}


/* ---------------- %include ---------------- */

/* 取路径的目录部分（最后一个 / 或 \ 之前），无分隔符时返回 "." */
static char *dir_of(const char *path) {
    const char *sep = strrchr(path, '/');
    const char *bsep = strrchr(path, '\\');
    if (bsep && (!sep || bsep > sep)) {
        sep = bsep;
    }
    if (!sep) {
        return str_dup(".");
    }
    return str_dup_n(path, (size_t)(sep - path));
}

bool file_exists(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        return false;
    }
    fclose(fp);
    return true;
}


/* 是否为绝对路径：POSIX 以 / 开头；Windows 另接受 \ 与盘符形式 */
static bool is_absolute_path(const char *path) {
    if (!path || !*path) {
        return false;
    }
#ifdef _WIN32
    if (path[0] == '/' || path[0] == '\\') {
        return true;
    }
    if (((path[0] >= 'A' && path[0] <= 'Z') ||
         (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':') {
        return true;
    }
#endif
    return path[0] == '/';
}


/* 搜索顺序：绝对路径直接使用；相对路径按当前文件目录 → -I 目录 */
static char *find_include(PP *pp, const char *cur_file, const char *name) {
    if (is_absolute_path(name)) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    /* `%line` 改的是**显示名**，不是真实路径：相对搜索仍按实际在读的文件
     * 所在目录（ADR-0078 D6）。 */
    char *dir = dir_of(pp->cur_path ? pp->cur_path : cur_file);
    SBuf cand;
    sbuf_init(&cand);
    sbuf_printf(&cand, "%s/%s", dir, name);
    free(dir);
    char *path = sbuf_steal(&cand);
    if (file_exists(path)) {
        return path;
    }
    free(path);

    for (int i = 0; i < pp->n_include_dirs; i++) {
        sbuf_init(&cand);
        sbuf_printf(&cand, "%s/%s", pp->include_dirs[i], name);
        path = sbuf_steal(&cand);
        if (file_exists(path)) {
            return path;
        }
        free(path);
    }
    return NULL;
}


/* MASM 的 `INCLUDE` 复用同一套搜索顺序（ADR-0231 D3）。 */
char *pp_find_include(PP *pp, const char *cur_file, const char *name) {
    return find_include(pp, cur_file, name);
}


/* 解析文件类指令的单个字符串参数：字符串常量，或展开为单个字符串常量的
 * 宏。成功时 *name_out 为解码后的文件名（调用方负责 free）。 */
static bool parse_file_arg(PP *pp, const char *file, TokVec *tv, int depth,
                           const char *dir_name, char **name_out) {
    int line = tv->v[0].line;
    if (tv->n < 2) {
        diag_error_c("PP050", file, line, "%%%s requires a quoted file name",
                     dir_name);
        return false;
    }
    TokVec arg;
    tv_slice(tv, 1, 2, &arg);
    if (arg.v[0].kind != TK_STRING && !pp_expand(pp, file, &arg, depth)) {
        tv_free(&arg);
        return false;
    }
    if (arg.n != 1 || arg.v[0].kind != TK_STRING) {
        diag_error_c("PP050", file, line, "%%%s requires a quoted file name",
                     dir_name);
        tv_free(&arg);
        return false;
    }
    size_t len = 0;
    *name_out = string_decode(file, &arg.v[0], &len);
    tv_free(&arg);
    return *name_out != NULL;
}

static void handle_include(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->v[0].line;
    char *name = NULL;
    if (!parse_file_arg(pp, file, tv, depth, "include", &name)) {
        return;
    }

    if (pp->include_depth >= pp->max_include) {
        diag_error_c("PP051", file, line, "%%include nesting exceeds %d levels",
                     pp->max_include);
        free(name);
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP052", file, line, "include file '%s' not found", name);
        free(name);
        return;
    }
    pp->include_depth++;
    pp_do_file(pp, path);
    pp->include_depth--;
    free(path);
    free(name);
}


/* %depend：按 %include 的搜索顺序定位文件并记录依赖，但不包含其内容 */
static void handle_depend(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->v[0].line;
    char *name = NULL;
    if (!parse_file_arg(pp, file, tv, depth, "depend", &name)) {
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP053", file, line, "depend file '%s' not found", name);
        free(name);
        return;
    }
    dep_add(pp, path);
    free(path);
    free(name);
}


/* ---------------- %pathsearch ---------------- */

/* %pathsearch NAME "file"：按 %include 的顺序查找文件，
 * 定义单行宏 NAME 为找到的完整路径（反引号字符串常量）。 */
static void handle_pathsearch(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    if (end != 3 || tv->v[1].kind != TK_IDENT ||
        tv->v[2].kind != TK_STRING) {
        diag_error_c("PP054", file, line,
                     "%%pathsearch expects a macro name and a quoted file name");
        return;
    }
    size_t len = 0;
    char *name = string_decode(file, &tv->v[2], &len);
    if (!name) {
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP055", file, line, "pathsearch file '%s' not found", name);
        free(name);
        return;
    }
    define_str_macro(pp, file, line, tv->v[1].text, path, strlen(path),
                     false);
    free(path);
    free(name);
}


/* %error / %warning：消息中的宏会被展开，空消息使用默认文本 */
static void handle_user_diag(PP *pp, const char *file, TokVec *tv,
                             bool is_error, const char *fallback) {
    int line = tv->v[0].line;
    int col = tv->v[0].col;
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    size_t end = sub.n;
    while (end > 0 && tok_is_comment(&sub.v[end - 1])) {
        end--;
    }
    tv_remove(&sub, end, sub.n - end);
    if (!pp_expand(pp, file, &sub, 0)) {
        /* 宏展开失败已报告：不再渲染或追加用户诊断 */
        tv_free(&sub);
        return;
    }

    SBuf sb;
    sbuf_init(&sb);
    pp_render(&sub, pp->prefix, &sb);
    tv_free(&sub);

    const char *msg = sb.data ? sb.data : "";
    while (*msg == ' ' || *msg == '\t') {
        msg++;
    }
    if (*msg == '\0') {
        msg = fallback;
    }
    if (is_error) {
        diag_error_c_at("PP071", file, line, col, "%s", msg);
    } else {
        diag_warn_c_at("PP072", file, line, col, "%s", msg);
    }
    sbuf_free(&sb);
}


/* `%note <msg>`（手册 5.12）：只往清单里写一行，控制台与错误输出都没有。
 * 消息走与 `%error`/`%warning` 相同的渲染路径（不加引号时单行宏会被展开），
 * 实测 `%note val is W` → `note: val is 42`。没有清单时是纯粹的 no-op
 * （NASM 同样什么都不输出）。汇编清单不渲染 note 行，见 ADR-0078 D4。 */
static void handle_note(PP *pp, const char *file, TokVec *tv) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    size_t end = sub.n;
    while (end > 0 && tok_is_comment(&sub.v[end - 1])) {
        end--;
    }
    tv_remove(&sub, end, sub.n - end);
    /* 整个消息就是一个字符串常量时按字符串语义取文本（NASM 的清单里是
     * `note: plain`，不是 `note: "plain"`） */
    char *decoded = NULL;
    if (sub.n == 1 && sub.v[0].kind == TK_STRING) {
        size_t dn = 0;
        decoded = string_decode(file, &sub.v[0], &dn);
        if (!decoded) {
            tv_free(&sub);
            return;
        }
    }
    if (!pp_expand(pp, file, &sub, 0)) {
        tv_free(&sub);
        free(decoded);
        return;
    }
    SBuf sb;
    sbuf_init(&sb);
    if (decoded) {
        sbuf_puts(&sb, decoded);
    } else {
        pp_render(&sub, pp->prefix, &sb);
    }
    tv_free(&sub);
    free(decoded);
    const char *msg = sb.data ? sb.data : "";
    while (*msg == ' ' || *msg == '\t') {
        msg++;
    }
    if (pp->listing) {
        sbuf_puts(pp->listing, "; note: ");
        sbuf_puts(pp->listing, msg);
        sbuf_putc(pp->listing, '\n');
    }
    sbuf_free(&sb);
}


/* 命名空间是不是**当前** Mach-O 格式的 pragma 设施（ADR-0094 D3）：通用
 * 名 `macho` 通吃 macho32/macho64，带位宽的名字只在同名格式下成立。
 * 大小写不敏感（NASM 用 nasm_stricmp）。非 macho 格式一律不认，于是
 * `bin`/`elf64` 下同一个 pragma 静默无效——与实测一致。 */
static bool pragma_ns_is_macho(const PP *pp, const char *ns) {
    bool macho = pp->ofmt && (strcmp(pp->ofmt, "macho32") == 0 ||
                              strcmp(pp->ofmt, "macho64") == 0);
    if (!macho) {
        return false;
    }
    return strcasecmp(ns, "macho") == 0 || strcasecmp(ns, pp->ofmt) == 0;
}


/* `%pragma macho …`（ADR-0094 D1/D5）：目前只有 `subsections_via_symbols`
 * 会改产物（Mach-O 头 flags 0x2000，并关闭跳转短形择优）。未知子指令
 * 静默；只有命名空间没有子指令时 NASM 3.02 直接崩（实测 0xC0000005），
 * 复刻崩溃没有意义，按静默处理。 */
static void handle_pragma_macho(PP *pp, const char *file, TokVec *tv,
                                size_t end) {
    if (end < 3 || tv->v[2].kind != TK_IDENT) {
        return;
    }
    if (strcasecmp(tv->v[2].text, "subsections_via_symbols") != 0) {
        return;
    }
    if (end > 3) {
        diag_error_c_at("PP104", file, tv->v[3].line, tv->v[3].col,
                        "%%pragma %s subsections_via_symbols takes no argument",
                        tv->v[1].text);
        return;
    }
    if (pp->pragmas) {
        pp->pragmas->macho_subsections_via_symbols = true;
    }
}


/* `%pragma <namespace> <directive> [args…]`（手册 5.13）。**未知的 pragma
 * 不是错误**——这是手册明确写下的定位（前向兼容的开关面），与 tatum 其它
 * 「未知即报错」的口径相反，照抄。已实现的命名空间见 ADR-0078 D5；
 * 会改产物的 macho 命名空间见 ADR-0094。 */
static void handle_pragma(PP *pp, const char *file, TokVec *tv) {
    size_t end = arg_end(tv);
    if (end < 2) {
        return; /* 空 pragma：静默（实测 NASM 也给不出诊断） */
    }
    const Tok *ns = &tv->v[1];
    if (ns->kind != TK_IDENT) {
        return;
    }
    if (strcasecmp(ns->text, "ignore") == 0) {
        return;
    }
    if (strcasecmp(ns->text, "preproc") == 0) {
        if (end >= 3 && tv->v[2].kind == TK_IDENT &&
            strcasecmp(tv->v[2].text, "sane_empty_expansion") == 0) {
            pp->sane_empty = true;
        }
        return;
    }
    if (pragma_ns_is_macho(pp, ns->text)) {
        handle_pragma_macho(pp, file, tv, end);
        return;
    }
    if (strcasecmp(ns->text, "limit") != 0) {
        return; /* asm/list/output/debug/格式名：接受并忽略 */
    }
    if (end < 4 || tv->v[2].kind != TK_IDENT) {
        return;
    }
    const char *key = tv->v[2].text;
    const Tok  *val = &tv->v[3];
    if (val->kind != TK_NUMBER || !all_digits_str(val->text)) {
        diag_error_c_at("PP088", file, val->line, val->col,
                        "%%pragma limit expects a decimal value, got '%s'",
                        val->text);
        return;
    }
    long long v = strtoll(val->text, NULL, 10);
    if (strcasecmp(key, "rep") == 0) {
        pp->max_rep = v > INT_MAX ? INT_MAX : (int)v;
    } else if (strcasecmp(key, "macro-levels") == 0) {
        pp->max_depth = v > INT_MAX ? INT_MAX : (int)v;
    } else if (strcasecmp(key, "include") == 0) {
        pp->max_include = v > INT_MAX ? INT_MAX : (int)v;
    }
    /* 未知键静默忽略：NASM 同样不报错（实测 `%pragma limit nosuch 5`） */
}


/* `%line n[+m] [file]`（手册 5.14.1）：只改**报告**用的行号与文件名，
 * 与字节无关。`n` 是本行对应到原文件的行号，其后每行加 `m`（缺省 1）；
 * `%line 100+0` 让后续所有行同号（实测）。文件名可为引号串，其后的实参
 * 忽略（手册明说）。行号可以是 0。作用域是当前文件——`%include` 进新文件
 * 时由 `pp_do_stream()` 清零并还原（ADR-0078 D6）。 */
static void handle_line(PP *pp, const char *file, TokVec *tv) {
    size_t end = arg_end(tv);
    if (end < 2 || tv->v[1].kind != TK_NUMBER ||
        !all_digits_str(tv->v[1].text)) {
        diag_error_c_at("PP086", file, tv->v[0].line, tv->v[0].col,
                        "`%%line' expects a line number");
        return;
    }
    long base = strtol(tv->v[1].text, NULL, 10);
    long inc = 1;
    size_t k = 2;
    if (k + 1 < end && tv->v[k].kind == TK_PUNCT &&
        strcmp(tv->v[k].text, "+") == 0 && tv->v[k + 1].kind == TK_NUMBER &&
        all_digits_str(tv->v[k + 1].text)) {
        inc = strtol(tv->v[k + 1].text, NULL, 10);
        k += 2;
    }
    if (k < end && tv->v[k].kind == TK_STRING) {
        size_t n = 0;
        char  *nm = string_decode(file, &tv->v[k], &n);
        if (!nm) {
            return; /* 转义错误已由 string_decode 报出 */
        }
        free(pp->line_file);
        pp->line_file = nm;
    }
    /* 记号的 `line` 已经是**显示行号**（exec_line 传进去的就是它），故偏移要
     * 相对当前偏移再算一层：off_new 使下一行显示为 base + m（后缀那一步
     * `off += inc - 1` 由 exec_source 统一做）。 */
    pp->line_off = (int)(base - tv->v[0].line + pp->line_off);
    pp->line_inc = (int)(inc < 0 ? 0 : inc);
    pp->cur_line = (int)base;
}


/* `%use <package>`：包名大小写不敏感，可裸写或带引号（ADR-0081 D1）。 */
static void handle_use(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    if (!pp_expand(pp, file, &sub, depth)) {
        tv_free(&sub);
        return;
    }
    if (sub.n < 1) {
        diag_error_c_at("PP098", file, line, col, "`%%use' expects a package name");
        tv_free(&sub);
        return;
    }
    const Tok *t = &sub.v[0];
    char *name = NULL;
    if (t->kind == TK_STRING) {
        size_t n = 0;
        name = string_decode(file, t, &n);
        if (!name) {
            tv_free(&sub);
            return;
        }
    } else if (t->kind == TK_IDENT) {
        name = str_dup(t->text);
    } else {
        diag_error_c_at("PP098", file, line, col,
                        "`%%use' expects a package name");
        tv_free(&sub);
        return;
    }
    if (sub.n > 1) {
        diag_warn_c_at("PP100", file, line, col,
                       "trailing garbage after `%%use' ignored");
    }
    const UsePkg *pkg = use_pkg_find(name);
    if (!pkg) {
        diag_error_c_at("PP099", file, line, col,
                        "unknown `%%use' package: `%s'", name);
    } else {
        size_t idx = (size_t)(pkg - USE_PKGS);
        if (!pp->use_loaded[idx]) {
            pp->use_loaded[idx] = true;
            if (strcmp(pkg->name, "masm") == 0) {
                pp->masm_loaded = true;
            }
            (void)pp_load_use_package(pp, pkg);
        }
    }
    free(name);
    tv_free(&sub);
}


/* 若首记号为指令则处理并返回 true（未知指令报错并消费），否则返回 false */
bool pp_directive_depth(PP *pp, const char *file, TokVec *tv,
                               int depth) {
    Tok *d = &tv->v[0];
    if (d->kind != TK_MREF) {
        return false;
    }
    const char *name = d->text;

    if (mref_is_ctx_name(name)) {
        /* `%$name` / `%$$name` 是上下文局部名而非指令：落回普通语句路径，
         * 由 pp_expand 解析（ADR-0079 D2）。 */
        return false;
    }

    if (pp_cond_directive(pp, file, tv)) {
        return true;
    }

    if (strcasecmp(name, "define") == 0) {
        handle_define(pp, file, tv, MK_LAZY, false, depth);
    } else if (strcasecmp(name, "xdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, false, depth);
    } else if (strcasecmp(name, "idefine") == 0) {
        handle_define(pp, file, tv, MK_LAZY, true, depth);
    } else if (strcasecmp(name, "ixdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, true, depth);
    } else if (strcasecmp(name, "assign") == 0) {
        handle_define(pp, file, tv, MK_NUM, false, depth);
    } else if (strcasecmp(name, "iassign") == 0) {
        handle_define(pp, file, tv, MK_NUM, true, depth);
    } else if (strcasecmp(name, "undef") == 0) {
        handle_undef(pp, file, tv);
    } else if (strcasecmp(name, "defalias") == 0) {
        handle_defalias(pp, file, tv, false);
    } else if (strcasecmp(name, "idefalias") == 0) {
        handle_defalias(pp, file, tv, true);
    } else if (strcasecmp(name, "undefalias") == 0) {
        handle_undefalias(pp, file, tv);
    } else if (strcasecmp(name, "aliases") == 0) {
        handle_aliases(pp, file, tv);
    } else if (strcasecmp(name, "clear") == 0) {
        handle_clear(pp, file, tv);
    } else if (strcasecmp(name, "unmacro") == 0) {
        handle_unmacro(pp, file, tv);
    } else if (strcasecmp(name, "unimacro") == 0) {
        handle_unimacro(pp, file, tv);
    } else if (strcasecmp(name, "include") == 0) {
        handle_include(pp, file, tv, depth);
    } else if (strcasecmp(name, "use") == 0) {
        handle_use(pp, file, tv, depth);
    } else if (strcasecmp(name, "depend") == 0) {
        handle_depend(pp, file, tv, depth);
    } else if (strcasecmp(name, "error") == 0) {
        handle_user_diag(pp, file, tv, true, "user error");
    } else if (strcasecmp(name, "warning") == 0) {
        handle_user_diag(pp, file, tv, false, "user warning");
    } else if (strcasecmp(name, "fatal") == 0) {
        handle_user_diag(pp, file, tv, true, "user fatal");
        pp->fatal = true;
    } else if (strcasecmp(name, "pathsearch") == 0) {
        handle_pathsearch(pp, file, tv);
    } else if (strcasecmp(name, "note") == 0) {
        handle_note(pp, file, tv);
    } else if (strcasecmp(name, "pragma") == 0) {
        handle_pragma(pp, file, tv);
    } else if (strcasecmp(name, "line") == 0) {
        handle_line(pp, file, tv);
    } else if (strcasecmp(name, "rotate") == 0) {
        handle_rotate(pp, file, tv);
    } else if (strcasecmp(name, "local") == 0) {
        handle_local(pp, file, tv);
    } else if (strcasecmp(name, "stacksize") == 0) {
        handle_stacksize(pp, file, tv);
    } else if (strcasecmp(name, "arg") == 0) {
        handle_arg(pp, file, tv);
    } else if (strcasecmp(name, "exitrep") == 0) {
        handle_exitrep(pp, file, tv);
    } else if (strcasecmp(name, "exitmacro") == 0) {
        handle_exitmacro(pp, file, tv);
    } else if (strcasecmp(name, "push") == 0) {
        handle_push(pp, file, tv);
    } else if (strcasecmp(name, "pop") == 0) {
        handle_pop(pp, file, tv);
    } else if (strcasecmp(name, "repl") == 0) {
        handle_repl(pp, file, tv);
    } else if (strcasecmp(name, "defstr") == 0) {
        handle_defstr(pp, file, tv, false);
    } else if (strcasecmp(name, "idefstr") == 0) {
        handle_defstr(pp, file, tv, true);
    } else if (strcasecmp(name, "deftok") == 0) {
        handle_deftok(pp, file, tv, false);
    } else if (strcasecmp(name, "ideftok") == 0) {
        handle_deftok(pp, file, tv, true);
    } else if (strcasecmp(name, "strcat") == 0) {
        handle_strcat(pp, file, tv);
    } else if (strcasecmp(name, "strlen") == 0) {
        handle_strlen(pp, file, tv);
    } else if (strcasecmp(name, "substr") == 0) {
        handle_substr(pp, file, tv);
    } else if (strcasecmp(name, "endmacro") == 0) {
        diag_error_c_at("PP022", file, d->line, d->col,
                        "%%endmacro without matching %%macro");
    } else if (strcasecmp(name, "endrep") == 0) {
        diag_error_c_at("PP069", file, d->line, d->col,
                        "%%endrep without matching %%rep");
    } else {
        diag_error_c_at("PP070", file, d->line, d->col, "unknown directive '%c%s'",
                        pp->prefix, name);
    }
    return true;
}

bool pp_directive(PP *pp, const char *file, TokVec *tv) {
    return pp_directive_depth(pp, file, tv, 0);
}


/* %dnl 预扫描：剥离该记号起的全部内容；位于行首则整行无输出 */
bool strip_dnl(PP *pp, TokVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        if (tv->v[i].kind == TK_MREF &&
            strcasecmp(tv->v[i].text, "dnl") == 0) {
            if (i == 0) {
                return false;
            }
            tv_remove(tv, i, tv->n - i);
            pp->line_changed = true;
            break;
        }
    }
    return true;
}


/* `%use masm` 之后 `PTR`/`FLAT` 是表达式 token（ADR-0081 D7）。tatum 没有
 * 表达式 token 层，故在普通展开完成后做一次记号改写：
 * `dword ptr flat:foo` → `dword [foo]`，`flat:` 单独出现时删掉。
 * 只在 masm 包加载后生效，通用路径不受影响。 */
static bool masm_punct(const Tok *t, const char *s) {
    return t && t->kind == TK_PUNCT && strcmp(t->text, s) == 0;
}

static bool masm_mark(const Tok *t, const char *s) {
    return t && t->kind == TK_IDENT && strcmp(t->text, s) == 0;
}

static Tok masm_bracket(const char *s, const Tok *ref) {
    Tok t = {0};
    t.kind = TK_PUNCT;
    t.text = str_dup(s);
    t.line = ref->line;
    t.col = ref->col;
    t.sp_before = 1;
    t.sp_count = 1;
    return t;
}

void masm_rewrite(PP *pp, TokVec *tv) {
    if (!pp->masm_loaded) {
        return;
    }
    bool changed = false;

    for (size_t i = 0; i + 1 < tv->n;) {
        if (masm_mark(&tv->v[i], "__tatum_masm_flat__") &&
            masm_punct(&tv->v[i + 1], ":")) {
            tv_remove(tv, i, 2);
            changed = true;
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < tv->n;) {
        if (!masm_mark(&tv->v[i], "__tatum_masm_ptr__")) {
            i++;
            continue;
        }
        tv_remove(tv, i, 1);
        changed = true;
        if (i >= tv->n || masm_punct(&tv->v[i], "[")) {
            continue; /* SIZE [expr] 本身已是内存形式 */
        }
        size_t end = i;
        int depth = 0;
        while (end < tv->n) {
            const Tok *t = &tv->v[end];
            if (tok_is_comment(t)) {
                break;
            }
            if (masm_punct(t, "(") || masm_punct(t, "[")) {
                depth++;
            } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 && masm_punct(t, ",")) {
                break;
            }
            end++;
        }
        if (end <= i) {
            continue;
        }
        TokVec one;
        tv_init(&one);
        Tok lb = masm_bracket("[", &tv->v[i]);
        tv_push(&one, lb);
        tv_insert(tv, i, &one);
        if (i + 1 < tv->n) {
            free(tv->v[i + 1].ws);
            tv->v[i + 1].ws = NULL;
            tv->v[i + 1].sp_before = 0;
            tv->v[i + 1].sp_count = 0;
        }
        tv_init(&one);
        Tok rb = masm_bracket("]", &tv->v[i]);
        rb.sp_before = 0;
        tv_push(&one, rb);
        tv_insert(tv, end + 1, &one);
        i = end + 2;
    }
    if (changed) {
        pp->line_changed = true;
    }
}


/* 只为 smartalign 记账 `$`/`$$`：宏体里的 `%assign` 在汇编之前就要 pad。
 * 覆盖 db/dw/dd/dq、res 系列、align、times、nop、jmp 这些宏体会发出的语句；
 * 不追求完整汇编器语义（ADR-0081 D7）。 */
static int pp_data_width(const char *s) {
    static const struct { const char *n; int w; } W[] = {
        {"db", 1}, {"resb", 1}, {"nop", 1},
        {"dw", 2}, {"resw", 2},
        {"dd", 4}, {"resd", 4}, {"float", 4},
        {"dq", 8}, {"resq", 8}, {"double", 8},
        {"jmp", 2}, {NULL, 0}
    };
    for (size_t i = 0; W[i].n; i++) {
        if (strcasecmp(s, W[i].n) == 0) {
            return W[i].w;
        }
    }
    return 0;
}

static bool pp_is_data_head(const Tok *t) {
    return t && t->kind == TK_IDENT && pp_data_width(t->text) > 0;
}

void pp_track_location(PP *pp, const TokVec *tv) {
    if (!pp->use_loaded[1]) { /* smartalign 未加载 */
        return;
    }
    size_t head = tv_first_significant(tv);
    if (head >= tv->n) {
        return;
    }
    int64_t count = 1;
    if (tv->v[head].kind == TK_IDENT &&
        strcasecmp(tv->v[head].text, "times") == 0) {
        int depth = 0;
        size_t j = head + 1;
        for (; j < tv->n; j++) {
            const Tok *t = &tv->v[j];
            if (tok_is_comment(t)) {
                break;
            }
            if (masm_punct(t, "(") || masm_punct(t, "[")) {
                depth++;
            } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 &&
                       (pp_is_data_head(t) || masm_punct(t, ","))) {
                break;
            }
        }
        TokVec e;
        tv_init(&e);
        for (size_t k = head + 1; k < j; k++) {
            tv_push(&e, tok_clone(&tv->v[k]));
        }
        pp_resolve_here(pp, &e);
        int64_t n = 0;
        if (e.n && expr_eval(&e, 0, e.n, &n, NULL)) {
            count = n > 0 ? n : 0;
        }
        tv_free(&e);
        head = j;
        if (head < tv->n && masm_punct(&tv->v[head], ",")) {
            head++;
        }
    }
    if (head >= tv->n || tv->v[head].kind != TK_IDENT) {
        return;
    }
    const char *name = tv->v[head].text;
    if (strcasecmp(name, "align") == 0 || strcasecmp(name, "alignb") == 0) {
        for (size_t j = head + 1; j < tv->n; j++) {
            if (tv->v[j].kind == TK_NUMBER) {
                int64_t n = strtoll(tv->v[j].text, NULL, 0);
                if (n > 0) {
                    pp->loc = ((pp->loc + n - 1) / n) * n;
                }
                break;
            }
        }
        return;
    }
    int width = pp_data_width(name);
    if (width == 0) {
        return;
    }
    int64_t items = 1;
    int depth = 0;
    for (size_t j = head + 1; j < tv->n; j++) {
        const Tok *t = &tv->v[j];
        if (tok_is_comment(t)) {
            break;
        }
        if (masm_punct(t, "(") || masm_punct(t, "[")) {
            depth++;
        } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
            if (depth > 0) {
                depth--;
            }
        } else if (depth == 0 && masm_punct(t, ",")) {
            items++;
        }
    }
    pp->loc += count * items * width;
}
