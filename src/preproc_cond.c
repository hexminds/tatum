#include "preproc_internal.h"

/* preproc_cond.c: 条件指令、条件栈与 %exitrep。 */

static const struct {
    const char *name;
    CondKind kind;
    CondArg arg;
} COND_DIRS[] = {{"if", CD_IF, CA_EXPR},
                 {"ifdef", CD_IF, CA_DEF},
                 {"ifndef", CD_IF, CA_NDEF},
                 {"ifidn", CD_IF, CA_IDN},
                 {"ifnidn", CD_IF, CA_NIDN},
                 {"ifidni", CD_IF, CA_IDNI},
                 {"ifnidni", CD_IF, CA_NIDNI},
                 {"ifnum", CD_IF, CA_NUM},
                 {"ifnnum", CD_IF, CA_NNUM},
                 {"ifstr", CD_IF, CA_STR},
                 {"ifnstr", CD_IF, CA_NSTR},
                 {"iftoken", CD_IF, CA_TOKEN},
                 {"ifntoken", CD_IF, CA_NTOKEN},
                 {"ifempty", CD_IF, CA_EMPTY},
                 {"ifnempty", CD_IF, CA_NEMPTY},
                 {"ifctx", CD_IF, CA_CTX},
                 {"ifnctx", CD_IF, CA_NCTX},
                 {"ifenv", CD_IF, CA_ENV},
                 {"ifnenv", CD_IF, CA_NENV},
                 {"ifmacro", CD_IF, CA_MDEF},
                 {"ifnmacro", CD_IF, CA_NMDEF},
                 {"ifdefalias", CD_IF, CA_DEFALIAS},
                 {"ifndefalias", CD_IF, CA_NDEFALIAS},
                 {"ifdirective", CD_IF, CA_DIR},
                 {"ifndirective", CD_IF, CA_NDIR},
                 {"iffile", CD_IF, CA_FILE},
                 {"ifnfile", CD_IF, CA_NFILE},
                 {"ifusable", CD_IF, CA_USABLE},
                 {"ifnusable", CD_IF, CA_NUSABLE},
                 {"ifusing", CD_IF, CA_USING},
                 {"ifnusing", CD_IF, CA_NUSING},
                 {"elifdirective", CD_ELIF, CA_DIR},
                 {"elifndirective", CD_ELIF, CA_NDIR},
                 {"eliffile", CD_ELIF, CA_FILE},
                 {"elifnfile", CD_ELIF, CA_NFILE},
                 {"elifusable", CD_ELIF, CA_USABLE},
                 {"elifnusable", CD_ELIF, CA_NUSABLE},
                 {"elifusing", CD_ELIF, CA_USING},
                 {"elifnusing", CD_ELIF, CA_NUSING},
                 {"elifdefalias", CD_ELIF, CA_DEFALIAS},
                 {"elifndefalias", CD_ELIF, CA_NDEFALIAS},
                 {"elif", CD_ELIF, CA_EXPR},
                 {"elifdef", CD_ELIF, CA_DEF},
                 {"elifndef", CD_ELIF, CA_NDEF},
                 {"elifidn", CD_ELIF, CA_IDN},
                 {"elifnidn", CD_ELIF, CA_NIDN},
                 {"elifidni", CD_ELIF, CA_IDNI},
                 {"elifnidni", CD_ELIF, CA_NIDNI},
                 {"elifnum", CD_ELIF, CA_NUM},
                 {"elifnnum", CD_ELIF, CA_NNUM},
                 {"elifstr", CD_ELIF, CA_STR},
                 {"elifnstr", CD_ELIF, CA_NSTR},
                 {"eliftoken", CD_ELIF, CA_TOKEN},
                 {"elifntoken", CD_ELIF, CA_NTOKEN},
                 {"elifempty", CD_ELIF, CA_EMPTY},
                 {"elifnempty", CD_ELIF, CA_NEMPTY},
                 {"elifctx", CD_ELIF, CA_CTX},
                 {"elifnctx", CD_ELIF, CA_NCTX},
                 {"elifenv", CD_ELIF, CA_ENV},
                 {"elifnenv", CD_ELIF, CA_NENV},
                 {"elifmacro", CD_ELIF, CA_MDEF},
                 {"elifnmacro", CD_ELIF, CA_NMDEF},
                 {"else", CD_ELSE, CA_EXPR},
                 {"endif", CD_ENDIF, CA_EXPR}};

#define COND_DIR_COUNT (sizeof COND_DIRS / sizeof COND_DIRS[0])

/* 当前是否处于活动区（未被任何假分支跳过） */
bool pp_active(const PP *pp) { return pp->n_cond == 0 || pp->conds[pp->n_cond - 1].active; }

bool cond_lookup(const char *name, CondKind *kind, CondArg *arg) {
    for (size_t i = 0; i < COND_DIR_COUNT; i++) {
        if (strcasecmp(name, COND_DIRS[i].name) == 0) {
            *kind = COND_DIRS[i].kind;
            *arg = COND_DIRS[i].arg;
            return true;
        }
    }
    return false;
}

static bool cond_push(PP *pp, const char *file, int line, bool parent, bool active) {
    if (pp->n_cond == pp->cap_cond) {
        size_t cap = pp->cap_cond ? pp->cap_cond * 2 : 8;
        CondFrame *p = realloc(pp->conds, cap * sizeof *p);
        if (!p) {
            diag_error_c("PP049", file, line, "out of memory in conditional stack");
            return false;
        }
        pp->conds = p;
        pp->cap_cond = cap;
    }
    CondFrame *f = &pp->conds[pp->n_cond++];
    f->file = file;
    f->line = line;
    f->parent = parent;
    f->active = active;
    f->taken = active;
    f->seen_else = false;
    return true;
}

/* 条件块不得跨文件/宏边界：把栈收缩回 base 并逐一报告未闭合块 */
void cond_check_base(PP *pp, size_t base) {
    while (pp->n_cond > base) {
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        diag_error_c("PP003", f->file, f->line, "unterminated conditional block (missing %%endif)");
        pp->n_cond--;
    }
}

/* 参数末尾（跳过行尾注释记号，行/块注释均视为空白） */
size_t arg_end(const TokVec *tv) {
    size_t e = tv->n;
    while (e > 1 && tok_is_comment(&tv->v[e - 1])) {
        e--;
    }
    return e;
}

static bool macro_defined(const PP *pp, const char *name) {
    /* `%ifdef A` 跟着别名走到真正承载宏体的那一项：NASM 的 `%defalias A B`
     * 在 B 未定义时不算 A 已定义（6.x 包里那个少一个下划线的别名就靠
     * 这条判假）。`%ifdefalias` 另有入口，仍只看别名项本身。 */
    const Macro *m = pp->aliases_off ? NULL : macro_resolve(pp, name);
    if (m && m->kind == MK_ALIAS) {
        m = NULL; /* 成环或目标缺失 */
    }
    return (m != NULL) || ms_find(pp->mmacros, name) != NULL ||
           ms_find_icase(pp->mmacros, name) != NULL;
}

/* %if 表达式：先宏展开，再按 int64 求值 */
/* %if 表达式：先宏展开，再按 int64 求值。negate 供 %isn() 复用（ADR-0077 D8）：
 * 求值失败一律为 false，取反只作用于**求值成功**的结果。 */
bool cond_expr(PP *pp, const char *file, TokVec *tv, bool negate) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    if (sub.n == 0) {
        diag_error_c_at("PP004", file, tv->v[0].line, tv_col(tv, 0),
                        "expected expression in conditional directive");
        tv_free(&sub);
        return false;
    }
    bool ok = pp_expand(pp, file, &sub, 0);
    int64_t v = 0;
    if (ok) {
        ok = expr_eval(&sub, 0, sub.n, &v, file);
    }
    tv_free(&sub);
    return ok && ((v != 0) != negate);
}

/* %ifdef / %ifndef 的宏名要求恰好一个标识符 */
static bool cond_defined(PP *pp, const char *file, TokVec *tv, const char *dir, bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one macro name", dir);
        return false;
    }
    const Tok *t = &tv->v[1];
    if (t->kind != TK_IDENT && t->kind != TK_MREF) {
        diag_error_c_at("PP005", file, t->line, t->col, "%%%s expects a macro name", dir);
        return false;
    }
    bool exists = macro_defined(pp, t->text);
    /* 预处理器函数在 `%` 前缀命名空间里（实测 %isdef(%strlen)=1、
     * %isdef(strlen)=0），故只对 TK_MREF 拼写认账（ADR-0077 D8）。 */
    if (!exists && t->kind == TK_MREF && ppfunc_lookup(t->text)) {
        exists = true;
    }
    return want_defined ? exists : !exists;
}

/* %ifdefalias / %ifndefalias：只认 MK_ALIAS 条目（普通宏不算）。 */
static bool cond_alias(PP *pp, const char *file, TokVec *tv, const char *dir, bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one alias name", dir);
        return false;
    }
    const Macro *m = ms_find(pp->macros, tv->v[1].text);
    if (!m) {
        m = ms_find_icase(pp->macros, tv->v[1].text);
    }
    bool exists = (m != NULL && m->kind == MK_ALIAS);
    return want_defined ? exists : !exists;
}

/* %ifctx / %ifnctx：与上下文栈顶名字比较（大小写敏感） */
static bool cond_ctx(PP *pp, const char *file, TokVec *tv, const char *dir, bool want_same) {
    size_t end = arg_end(tv);
    if (end != 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c_at("PP006", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one context name", dir);
        return false;
    }
    const char *cur = pp->n_ctx > 0 ? pp->ctx[pp->n_ctx - 1].name : NULL;
    bool same = cur != NULL && strcmp(cur, tv->v[1].text) == 0;
    return want_same ? same : !same;
}

/* %ifenv / %ifnenv：判断环境变量存在且非空。名字必须是单个标识符，
 * 不做宏展开；存在性由平台 getenv 决定。 */
static bool cond_env(const char *file, TokVec *tv, const char *dir, bool want_set) {
    size_t end = arg_end(tv);
    if (end != 2 || (tv->v[1].kind != TK_IDENT && tv->v[1].kind != TK_MREF)) {
        diag_error_c_at("PP006", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one environment variable name", dir);
        return false;
    }
    const char *val = getenv(tv->v[1].text);
    bool set = val != NULL && val[0] != '\0';
    return want_set ? set : !set;
}

/* %ifmacro / %ifnmacro：判断多行宏是否存在（含 %imacro 的不敏感定义）。
 * 参数恰好一个标识符；不展开。 */
static bool cond_macro(const PP *pp, const char *file, TokVec *tv, const char *dir,
                       bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2 || (tv->v[1].kind != TK_IDENT && tv->v[1].kind != TK_MREF)) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one macro name", dir);
        return false;
    }
    bool exists = ms_find(pp->mmacros, tv->v[1].text) != NULL ||
                  ms_find_icase(pp->mmacros, tv->v[1].text) != NULL;
    return want_defined ? exists : !exists;
}

void tv_slice(const TokVec *src, size_t begin, size_t end, TokVec *dst) {
    tv_init(dst);
    for (size_t i = begin; i < end; i++) {
        tv_push(dst, tok_clone(&src->v[i]));
    }
}

/* %ifidn / %ifnidn / %ifidni / %ifnidni：顶层逗号分隔两个记号序列，
 * 两侧先宏展开再按 want_same 极性比较；参数不合法或展开失败一律为假 */
static bool cond_idn(PP *pp, const char *file, TokVec *tv, const char *dir, bool icase,
                     bool want_same) {
    size_t end = arg_end(tv);
    size_t comma = (size_t)-1;
    int depth = 0;
    for (size_t i = 1; i < end; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind != TK_PUNCT) {
            continue;
        }
        if (strcmp(t->text, "(") == 0 || strcmp(t->text, "[") == 0 || strcmp(t->text, "{") == 0) {
            depth++;
        } else if (strcmp(t->text, ")") == 0 || strcmp(t->text, "]") == 0 ||
                   strcmp(t->text, "}") == 0) {
            if (depth > 0) {
                depth--;
            }
        } else if (strcmp(t->text, ",") == 0 && depth == 0) {
            comma = i;
            break;
        }
    }
    if (comma == (size_t)-1) {
        diag_error_c_at("PP007", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects two arguments separated by ','", dir);
        return false;
    }

    TokVec left;
    TokVec right;
    tv_slice(tv, 1, comma, &left);
    tv_slice(tv, comma + 1, end, &right);
    bool ok = pp_expand(pp, file, &left, 0) && pp_expand(pp, file, &right, 0);
    bool same = ok && tokvs_equal(&left, &right, icase);
    tv_free(&left);
    tv_free(&right);
    return ok && same == want_same;
}

/* ---------------- %ifdirective / %iffile（ADR-0078） ---------------- */

/* 预处理器指令名表（不含 '%'）。同步源：`pp_directive_depth()` 的分派链、
 * `COND_DIRS[]`（条件指令另走 cond_lookup）、`exec_line()` 的
 * `%macro`/`%imacro`/`%rmacro`/`%irmacro`/`%rep` 分支、`strip_dnl()` 的
 * `%dnl`。**新增指令时必须同时改这里**，否则 `%ifdirective` 会答 0
 * （ADR-0078 D2 的漂移风险就是这么来的）。 */
static const char *const PP_DIR_NAMES[] = {
    "define",   "xdefine",   "idefine",    "ixdefine", "assign",  "iassign",    "undef",
    "defalias", "idefalias", "undefalias", "aliases",  "clear",   "unmacro",    "unimacro",
    "include",  "depend",    "error",      "warning",  "fatal",   "pathsearch", "rotate",
    "local",    "exitrep",   "exitmacro",  "push",     "pop",     "repl",       "defstr",
    "idefstr",  "deftok",    "ideftok",    "strcat",   "strlen",  "substr",     "endmacro",
    "endrep",   "macro",     "imacro",     "rmacro",   "irmacro", "rep",        "dnl",
    "pragma",   "line",      "note",       "use",      NULL};

/* 汇编伪指令名表。同步源是 `lang_asm.c` 的 `asm_body()` 分派链。
 * `equ` 单列——它是 `name equ expr` 的第二个记号，不在分派链上；
 * `times` **不列**——它是语句前缀，NASM 3.02 的 `%ifdirective times` 也是 0。 */
static const char *const ASM_DIR_NAMES[] = {
    "db",     "dw",        "dd",     "dq",     "dt",      "do",    "dy",       "dz",
    "resb",   "resw",      "resd",   "resq",   "rest",    "reso",  "resy",     "resz",
    "float",  "double",    "global", "extern", "type",    "org",   "section",  "align",
    "alignb", "sectalign", "bits",   "cpu",    "default", "struc", "endstruc", "istruc",
    "at",     "iend",      "equ",    "incbin", "reflect", NULL};

static bool dir_in_list(const char *const *list, const char *name) {
    for (size_t i = 0; list[i]; i++) {
        if (strcasecmp(list[i], name) == 0) {
            return true;
        }
    }
    return false;
}

/* 名字是否为预处理器指令（不带 '%'）：条件指令在 COND_DIRS 里，其余在表里 */
static bool dir_is_preproc(const char *name) {
    CondKind k;
    CondArg a;
    if (cond_lookup(name, &k, &a)) {
        return true;
    }
    return dir_in_list(PP_DIR_NAMES, name);
}

/* `%ifdirective` / `%isdirective()`：已展开的第一个记号是预处理器指令
 * （记号种类 TK_MREF，`%` 前缀已剥）或汇编伪指令（裸标识符）。
 * 引号串先解码再判（手册 5.7.10：`%ifdirective "%ifndef"` 等价于不带引号）。
 * **只看第一个记号**：多记号静默取首个（实测 `%ifdirective %define x` → 1、
 * `%ifdirective x %define` → 0，两边都不告警）。 */
static bool cond_dir(PP *pp, const char *file, const TokVec *sub, bool negate) {
    bool r = false;
    if (sub->n > 0) {
        const Tok *t = &sub->v[0];
        if (t->kind == TK_MREF) {
            r = dir_is_preproc(t->text);
        } else if (t->kind == TK_IDENT) {
            r = dir_in_list(ASM_DIR_NAMES, t->text);
        } else if (t->kind == TK_STRING) {
            size_t n = 0;
            char *s = string_decode(file, t, &n);
            if (!s) {
                return false; /* 转义错误已由 string_decode 报出 */
            }
            if (s[0] == pp->prefix) {
                r = dir_is_preproc(s + 1);
            } else {
                r = dir_in_list(ASM_DIR_NAMES, s);
            }
            free(s);
        }
    }
    return negate ? !r : r;
}

/* 文件存在且是普通文件。不能只看 fopen：目录在 Windows 上打不开、在类 Unix
 * 上能打开，两种平台会给出不同答案（`%iffile "sub/"` 实测是 0）。 */
static bool file_is_readable(const char *path) {
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(path, &st) != 0) {
        return false;
    }
    return (st.st_mode & _S_IFREG) != 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) {
        return false;
    }
    return S_ISREG(st.st_mode);
#endif
}

/* `%iffile` / `%isfile()`：实参必须是引号字符串（手册 5.7.12：**不搜索**
 * include 路径，要搜就用 `%pathsearch()` 包一层）。多余记号告警 `PP089`
 * 后忽略——与 NASM 的 `pp-trailing` 一致。 */
static bool cond_file(const char *file, const char *dir, const TokVec *tv, const TokVec *sub,
                      bool negate) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    if (sub->n < 1 || sub->v[0].kind != TK_STRING) {
        diag_error_c_at("PP087", file, line, col, "`%%%s' expects a file name", dir);
        return false;
    }
    if (sub->n > 1) {
        diag_warn_c_at("PP089", file, line, col, "trailing garbage after `%%%s' ignored", dir);
    }
    size_t n = 0;
    char *path = string_decode(file, &sub->v[0], &n);
    if (!path) {
        return false;
    }
    bool found = file_is_readable(path);
    free(path);
    return negate ? !found : found;
}

/* `%ifusable`/`%ifusing` 与对应函数/负向形态（ADR-0081 D3）。
 * 包名先宏展开，裸标识符或引号串都收；多余记号告警后忽略。 */
static bool cond_use_pkg(PP *pp, const char *file, const TokVec *tv, const TokVec *sub, bool loaded,
                         bool negate, const char *dir) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    if (sub->n < 1) {
        diag_error_c_at("PP098", file, line, col, "`%%%s' expects a package name", dir);
        return false;
    }
    const Tok *t = &sub->v[0];
    char *name = NULL;
    if (t->kind == TK_STRING) {
        size_t n = 0;
        name = string_decode(file, t, &n);
        if (!name) {
            return false;
        }
    } else if (t->kind == TK_IDENT) {
        name = str_dup(t->text);
    } else {
        diag_error_c_at("PP098", file, line, col, "`%%%s' expects a package name", dir);
        return false;
    }
    if (sub->n > 1) {
        diag_warn_c_at("PP100", file, line, col, "trailing garbage after `%%%s' ignored", dir);
    }
    const UsePkg *pkg = use_pkg_find(name);
    bool r = false;
    if (pkg) {
        size_t idx = (size_t)(pkg - USE_PKGS);
        r = loaded ? pp->use_loaded[idx] : true;
    }
    free(name);
    return negate ? !r : r;
}

/* %ifnum / %ifstr / %iftoken / %ifempty（及各自负向形式）：参数先宏展开，
 * 再判断形状，negate 取反结果；展开失败一律为假（与极性无关） */
static bool cond_kind(PP *pp, const char *file, TokVec *tv, CondArg arg, bool negate,
                      const char *dir) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    bool ok = pp_expand(pp, file, &sub, 0);
    bool r = false;
    bool neg_done = false; /* 极性已在子判定里处理过 */
    if (ok) {
        switch (arg) {
        case CA_DIR:
            r = cond_dir(pp, file, &sub, negate);
            neg_done = true;
            break;
        case CA_FILE:
            r = cond_file(file, dir, tv, &sub, negate);
            neg_done = true;
            break;
        case CA_USABLE:
            r = cond_use_pkg(pp, file, tv, &sub, false, negate, dir);
            neg_done = true;
            break;
        case CA_NUSABLE:
            r = cond_use_pkg(pp, file, tv, &sub, false, !negate, dir);
            neg_done = true;
            break;
        case CA_USING:
            r = cond_use_pkg(pp, file, tv, &sub, true, negate, dir);
            neg_done = true;
            break;
        case CA_NUSING:
            r = cond_use_pkg(pp, file, tv, &sub, true, !negate, dir);
            neg_done = true;
            break;
        case CA_NUM: {
            /* 手册 5.7.7：`%ifnum` 认「可带正负号的整数常量」，不是表达式。
             * `-1` 在记号层面是 `-` + `1` 两个记号，故先剥一层符号
             * （实测 `%isnum(-12)`/`%isnum(+12)` 均为 1，ADR-0077 D8）。 */
            size_t k = 0;
            if (sub.n > 0 && sub.v[0].kind == TK_PUNCT &&
                (strcmp(sub.v[0].text, "-") == 0 || strcmp(sub.v[0].text, "+") == 0)) {
                k = 1;
            }
            r = sub.n == k + 1 && sub.v[k].kind == TK_NUMBER;
            break;
        }
        case CA_STR:
            r = sub.n == 1 && sub.v[0].kind == TK_STRING;
            break;
        case CA_TOKEN:
            r = sub.n == 1;
            break;
        case CA_EMPTY:
            r = sub.n == 0;
            break;
        default:
            break;
        }
        if (negate && !neg_done) {
            r = !r;
        }
    }
    tv_free(&sub);
    return r;
}

bool cond_eval(PP *pp, const char *file, TokVec *tv, CondArg arg, const char *dir) {
    switch (arg) {
    case CA_EXPR:
        return cond_expr(pp, file, tv, false);
    case CA_DEF:
        return cond_defined(pp, file, tv, dir, true);
    case CA_NDEF:
        return cond_defined(pp, file, tv, dir, false);
    case CA_IDN:
        return cond_idn(pp, file, tv, dir, false, true);
    case CA_NIDN:
        return cond_idn(pp, file, tv, dir, false, false);
    case CA_IDNI:
        return cond_idn(pp, file, tv, dir, true, true);
    case CA_NIDNI:
        return cond_idn(pp, file, tv, dir, true, false);
    case CA_NUM:
        return cond_kind(pp, file, tv, CA_NUM, false, dir);
    case CA_NNUM:
        return cond_kind(pp, file, tv, CA_NUM, true, dir);
    case CA_STR:
        return cond_kind(pp, file, tv, CA_STR, false, dir);
    case CA_NSTR:
        return cond_kind(pp, file, tv, CA_STR, true, dir);
    case CA_TOKEN:
        return cond_kind(pp, file, tv, CA_TOKEN, false, dir);
    case CA_NTOKEN:
        return cond_kind(pp, file, tv, CA_TOKEN, true, dir);
    case CA_EMPTY:
        return cond_kind(pp, file, tv, CA_EMPTY, false, dir);
    case CA_NEMPTY:
        return cond_kind(pp, file, tv, CA_EMPTY, true, dir);
    case CA_DIR:
        return cond_kind(pp, file, tv, CA_DIR, false, dir);
    case CA_NDIR:
        return cond_kind(pp, file, tv, CA_DIR, true, dir);
    case CA_FILE:
        return cond_kind(pp, file, tv, CA_FILE, false, dir);
    case CA_NFILE:
        return cond_kind(pp, file, tv, CA_FILE, true, dir);
    case CA_USABLE:
    case CA_NUSABLE:
    case CA_USING:
    case CA_NUSING:
        return cond_kind(pp, file, tv, arg, false, dir);
    case CA_CTX:
        return cond_ctx(pp, file, tv, dir, true);
    case CA_NCTX:
        return cond_ctx(pp, file, tv, dir, false);
    case CA_ENV:
        return cond_env(file, tv, dir, true);
    case CA_NENV:
        return cond_env(file, tv, dir, false);
    case CA_MDEF:
        return cond_macro(pp, file, tv, dir, true);
    case CA_NMDEF:
        return cond_macro(pp, file, tv, dir, false);
    case CA_DEFALIAS:
        return cond_alias(pp, file, tv, dir, true);
    case CA_NDEFALIAS:
        return cond_alias(pp, file, tv, dir, false);
    }
    return false;
}

static void cond_handle(PP *pp, const char *file, TokVec *tv, CondKind kind, CondArg arg,
                        const char *dir) {
    int line = tv->v[0].line;

    switch (kind) {
    case CD_IF: {
        bool parent = pp_active(pp);
        bool value = false;
        if (parent) {
            int before = diag_error_count();
            value = cond_eval(pp, file, tv, arg, dir);
            if (diag_error_count() > before) {
                /* 条件参数非法：不压帧，避免 EOF 处再报未闭合的级联错误 */
                return;
            }
        }
        if (!cond_push(pp, file, line, parent, value)) {
            return;
        }
        break;
    }
    case CD_ELIF: {
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%%s without matching %%if", dir);
            return;
        }
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        if (f->seen_else) {
            diag_error_c("PP002", file, line, "%%%s after %%else", dir);
            return;
        }
        if (f->parent && !f->taken) {
            bool value = cond_eval(pp, file, tv, arg, dir);
            f->active = value;
            f->taken = value;
        } else {
            f->active = false;
        }
        break;
    }
    case CD_ELSE: {
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%else without matching %%if");
            return;
        }
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        if (f->seen_else) {
            diag_error_c("PP002", file, line, "%%else after %%else");
            return;
        }
        f->seen_else = true;
        f->active = f->parent && !f->taken;
        f->taken = true;
        break;
    }
    case CD_ENDIF:
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%endif without matching %%if");
            return;
        }
        pp->n_cond--;
        break;
    }
}

/* 若首记号是条件指令则处理并返回 true */
bool pp_cond_directive(PP *pp, const char *file, TokVec *tv) {
    if (tv->n == 0 || tv->v[0].kind != TK_MREF) {
        return false;
    }
    CondKind kind;
    CondArg arg;
    if (!cond_lookup(tv->v[0].text, &kind, &arg)) {
        return false;
    }
    cond_handle(pp, file, tv, kind, arg, tv->v[0].text);
    return true;
}

void handle_exitrep(PP *pp, const char *file, TokVec *tv) {
    if (!pp->rep) {
        diag_error_c_at("PP043", file, tv->v[0].line, tv_col(tv, 0),
                        "%%exitrep outside of a %%rep block");
        return;
    }
    pp->rep->exit = true;
}
