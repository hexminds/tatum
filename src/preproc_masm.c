#include "preproc_internal.h"

#include <ctype.h>

/* preproc_masm.c: MASM 方言预处理器（ADR-0231 D3，TC-328）。
 *
 * 取向：MASM 的宏是**文本替换**——形参按名字代入、`&` 是连接符、`!` 是
 * 转义符、`<>` 是字面量括号。这些在记号层做要来回转换（`&` 与 AND 同形），
 * 所以本模块以**行文本**为输入，先做文本代入，再交回 exec_line 的词法/
 * 渲染路径输出；宏体与重复体仍以原文行数组保存，与 NASM 侧一致。
 *
 * 与 NASM 预处理器并列而不复用（ADR-0231 §3 已否决「改写成 %macro 再交给
 * NASM 预处理器」）：形参模型（命名 vs 位置）、默认值语法、LOCAL 语义与
 * `&` 拼接都不同。
 *
 * 状态隔离：MASM 的宏表、条件栈、循环帧与数值常量表放在独立的 MasmState，
 * 不碰 pp->mmacros；只有**文本等价**刻意复用 pp->macros 的 MK_LAZY 条目，
 * 这样普通行的 pp_expand() 会自动展开它们。 */

/* ================================================================
 * 数据模型
 * ================================================================ */

typedef struct MasmParam {
    char *name;   /* 形参名（声明拼写） */
    char *def;    /* 默认值文本（已剥 `<>`）；NULL = 无默认值 */
    bool  req;    /* `:REQ` */
    bool  vararg; /* `:VARARG`：吸收剩余实参 */
} MasmParam;

typedef struct MasmDef {
    char  *name;      /* 存储键（小写） */
    char  *decl;      /* 声明拼写 */
    MasmParam *params;
    size_t n_params;
    char **lines;     /* 宏体原文（拥有） */
    int   *ln;        /* 宏体逐行行号 */
    size_t n_lines;
    char  *def_file;
    int    def_line;
} MasmDef;

/* 形参 / 循环变量 / 局部量的绑定：名字 → 代入文本 */
typedef struct {
    char *name;
    char *val;
} MasmBind;

typedef enum {
    MF_MACRO,
    MF_LOOP
} MasmFrameKind;

typedef struct MasmFrame {
    struct MasmFrame *prev;
    MasmFrameKind kind;
    const char *name;   /* 诊断用 */
    MasmBind *binds;
    size_t n_binds, cap_binds;
    unsigned long id;
    bool exiting;       /* EXITM 置位 */
} MasmFrame;

/* 数值常量（`EQU`/`=`/`SIZESTR`/`INSTR`）：known = 表达式在本层可求值 */
typedef struct {
    char *name;
    int64_t v;
    bool known;
} MasmNum;

struct MasmState {
    MasmDef **defs;
    size_t n_defs, cap_defs;
    MasmNum *nums;
    size_t n_nums, cap_nums;
    CondFrame *conds;   /* 与 NASM 条件栈同形状，但独立存放 */
    size_t n_conds, cap_conds;
    MasmFrame *frame;
    unsigned long serial; /* LOCAL 唯一名序号 */
};
typedef struct MasmState MasmState;

/* ================================================================
 * 文本工具
 * ================================================================ */

static bool masm_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_' || c == '@' || c == '$' ||
           c == '?';
}

static bool masm_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '@' || c == '$' ||
           c == '?';
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

/* 读一个标识符词；不是标识符开头时返回 p 本身 */
static const char *word_end(const char *p) {
    if (!masm_ident_start(*p)) {
        return p;
    }
    p++;
    while (masm_ident_char(*p)) {
        p++;
    }
    return p;
}

static bool word_is(const char *p, const char *end, const char *lit) {
    size_t n = (size_t)(end - p);
    size_t m = strlen(lit);
    return n == m && strncasecmp(p, lit, m) == 0;
}

/* 词首匹配（不要求整词相同），返回是否命中 */
static bool head_is(const char *p, const char *end, const char *lit) {
    size_t n = (size_t)(end - p);
    size_t m = strlen(lit);
    return n >= m && strncasecmp(p, lit, m) == 0;
}

/* 取 `<>` 字面量内容（剥一层括号，`!x` 解转义）。s 不以 '<' 开头时返回
 * 整段去空白文本（同样解 `!` 转义）。*end_out（可空）返回解析结束位置。 */
static char *angle_text(const char *s, const char **end_out) {
    SBuf b;
    sbuf_init(&b);
    s = skip_ws(s);
    if (*s != '<') {
        const char *e = s + strlen(s);
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) {
            e--;
        }
        for (const char *q = s; q < e; q++) {
            if (*q == '!' && q + 1 < e) {
                q++;
            }
            sbuf_putc(&b, *q);
        }
        if (end_out) {
            *end_out = e;
        }
        return sbuf_steal(&b);
    }
    s++;
    int depth = 1;
    while (*s) {
        if (*s == '!' && s[1]) {
            sbuf_putc(&b, s[1]);
            s += 2;
            continue;
        }
        if (*s == '<') {
            depth++;
            sbuf_putc(&b, *s);
            s++;
            continue;
        }
        if (*s == '>') {
            depth--;
            if (depth == 0) {
                s++;
                break;
            }
            sbuf_putc(&b, *s);
            s++;
            continue;
        }
        sbuf_putc(&b, *s);
        s++;
    }
    if (end_out) {
        *end_out = s;
    }
    return sbuf_steal(&b);
}

/* 顶层逗号切分：`<>` 与引号保护逗号；每项去空白并剥一层 `<>`。
 * quoted 记下该项是否原本写在 `<>` 里——只有**裸**实参才做文本宏展开
 * （MASM 的 `<>` 是「按字面取」）。 */
typedef struct {
    char **v;
    unsigned char *quoted;
    size_t n, cap;
} MasmArgs;

static void args_push(MasmArgs *a, char *s, int quoted) {
    if (a->n == a->cap) {
        size_t cap = a->cap ? a->cap * 2 : 4;
        char **nv = (char **)realloc(a->v, cap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        a->v = nv;
        unsigned char *nq =
            (unsigned char *)realloc(a->quoted, cap * sizeof *nq);
        if (!nq) {
            diag_oom();
        }
        a->quoted = nq;
        a->cap = cap;
    }
    a->v[a->n] = s;
    a->quoted[a->n] = (unsigned char)quoted;
    a->n++;
}

static void args_split(const char *s, MasmArgs *out) {
    memset(out, 0, sizeof *out);
    const char *p = s;
    const char *start = p;
    int depth = 0;
    char quote = 0;
    for (;;) {
        char c = *p;
        if (quote) {
            if (c == '!' && p[1]) {
                p += 2;
                continue;
            }
            if (c == quote) {
                quote = 0;
            }
            if (c == '\0') {
                break;
            }
            p++;
            continue;
        }
        if (c == '\'' || c == '"') {
            quote = c;
            p++;
            continue;
        }
        if (c == '<') {
            depth++;
            p++;
            continue;
        }
        if (c == '>') {
            if (depth > 0) {
                depth--;
            }
            p++;
            continue;
        }
        if ((c == ',' && depth == 0) || c == '\0') {
            const char *e = p;
            char *item;
            int quoted = 0;
            if (c == '\0') {
                quoted = (*skip_ws(start) == '<');
                item = angle_text(start, NULL);
            } else {
                SBuf b;
                sbuf_init(&b);
                sbuf_putn(&b, start, (size_t)(e - start));
                char *raw = sbuf_steal(&b);
                const char *rs = skip_ws(raw ? raw : "");
                quoted = (*rs == '<');
                item = angle_text(rs, NULL);
                free(raw);
            }
            args_push(out, item, quoted);
            if (c == '\0') {
                break;
            }
            p++;
            start = p;
            continue;
        }
        p++;
    }
    if (out->n == 1 && out->v[0] && out->v[0][0] == '\0') {
        free(out->v[0]);
        out->v[0] = NULL;
        out->n = 0;
    }
}

static void args_free_all(MasmArgs *a) {
    for (size_t i = 0; i < a->n; i++) {
        free(a->v[i]);
    }
    free(a->v);
    free(a->quoted);
    a->v = NULL;
    a->quoted = NULL;
    a->n = 0;
    a->cap = 0;
}

/* ================================================================
 * 宏表与常量表
 * ================================================================ */

static void def_free(MasmDef *d) {
    if (!d) {
        return;
    }
    free(d->name);
    free(d->decl);
    for (size_t i = 0; i < d->n_params; i++) {
        free(d->params[i].name);
        free(d->params[i].def);
    }
    free(d->params);
    for (size_t i = 0; i < d->n_lines; i++) {
        free(d->lines[i]);
    }
    free(d->lines);
    free(d->ln);
    free(d->def_file);
    free(d);
}

static MasmDef *def_find(const MasmState *st, const char *name, size_t len) {
    if (!st) {
        return NULL;
    }
    for (size_t i = st->n_defs; i > 0; i--) {
        MasmDef *d = st->defs[i - 1];
        if (strlen(d->name) == len && strncasecmp(d->name, name, len) == 0) {
            return d;
        }
    }
    return NULL;
}

static void def_put(MasmState *st, MasmDef *d) {
    for (size_t i = 0; i < st->n_defs; i++) {
        if (strcmp(st->defs[i]->name, d->name) == 0) {
            def_free(st->defs[i]);
            st->defs[i] = d;
            return;
        }
    }
    if (st->n_defs == st->cap_defs) {
        size_t cap = st->cap_defs ? st->cap_defs * 2 : 8;
        MasmDef **nv = (MasmDef **)realloc(st->defs, cap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        st->defs = nv;
        st->cap_defs = cap;
    }
    st->defs[st->n_defs++] = d;
}

static void def_remove(MasmState *st, const char *name) {
    for (size_t i = 0; i < st->n_defs; i++) {
        if (strcasecmp(st->defs[i]->name, name) == 0) {
            def_free(st->defs[i]);
            memmove(&st->defs[i], &st->defs[i + 1],
                    (st->n_defs - i - 1) * sizeof *st->defs);
            st->n_defs--;
            return;
        }
    }
}

static const MasmNum *num_find(const MasmState *st, const char *name,
                               size_t len) {
    if (!st) {
        return NULL;
    }
    for (size_t i = st->n_nums; i > 0; i--) {
        const MasmNum *n = &st->nums[i - 1];
        if (strlen(n->name) == len && strncasecmp(n->name, name, len) == 0) {
            return n;
        }
    }
    return NULL;
}

static void num_set(MasmState *st, const char *name, size_t len, int64_t v,
                    bool known) {
    for (size_t i = 0; i < st->n_nums; i++) {
        if (strlen(st->nums[i].name) == len &&
            strncasecmp(st->nums[i].name, name, len) == 0) {
            st->nums[i].v = v;
            st->nums[i].known = known;
            return;
        }
    }
    if (st->n_nums == st->cap_nums) {
        size_t cap = st->cap_nums ? st->cap_nums * 2 : 8;
        MasmNum *nv = (MasmNum *)realloc(st->nums, cap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        st->nums = nv;
        st->cap_nums = cap;
    }
    st->nums[st->n_nums].name = str_dup_n(name, len);
    st->nums[st->n_nums].v = v;
    st->nums[st->n_nums].known = known;
    st->n_nums++;
}

static void num_remove(MasmState *st, const char *name) {
    for (size_t i = 0; i < st->n_nums; i++) {
        if (strcasecmp(st->nums[i].name, name) == 0) {
            free(st->nums[i].name);
            memmove(&st->nums[i], &st->nums[i + 1],
                    (st->n_nums - i - 1) * sizeof *st->nums);
            st->n_nums--;
            return;
        }
    }
}

/* ================================================================
 * 表达式求值（MASM 的 EQ/NE/LT/LE/GT/GE、AND/OR/XOR/NOT/MOD/SHL/SHR）
 *
 * 不复用 expr_eval()：它的语义是 NASM 的 C 风格运算符，且不认裸标识符。
 * ================================================================ */

typedef struct {
    PP *pp;
    const char *p;
    bool err;
} MExpr;

static int64_t me_or(MExpr *e);

static bool me_kw(MExpr *e, const char *w) {
    while (*e->p == ' ' || *e->p == '\t') {
        e->p++;
    }
    size_t n = strlen(w);
    if (strncasecmp(e->p, w, n) != 0) {
        return false;
    }
    if (masm_ident_char(e->p[n])) {
        return false;
    }
    e->p += n;
    return true;
}

static int me_digit_val(char c) {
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

/* MASM 数值字面量：十进制、`0FFh`、`1010b`/`y`、`777o`/`q`、`10d`/`t`，
 * 以及 tatum 既有的 `0x` 前缀（扩展，便于同一份源两种方言都能读）。 */
static int64_t me_number(MExpr *e) {
    const char *d = e->p;
    if (d[0] == '0' && (d[1] == 'x' || d[1] == 'X')) {
        e->p += 2;
        uint64_t v = 0;
        int n = 0;
        while (isxdigit((unsigned char)*e->p)) {
            v = v * 16u + (uint64_t)me_digit_val(*e->p);
            e->p++;
            n++;
        }
        if (n == 0) {
            e->err = true;
        }
        return (int64_t)v;
    }
    while (isalnum((unsigned char)*e->p) || *e->p == '_') {
        e->p++;
    }
    size_t n = (size_t)(e->p - d);
    int radix = 10;
    size_t ndig = n;
    char suf = (char)tolower((unsigned char)d[n - 1]);
    if (n > 1 && (suf == 'h' || suf == 'o' || suf == 'q' || suf == 'b' ||
                  suf == 'y' || suf == 'd' || suf == 't')) {
        radix = suf == 'h' ? 16
                : (suf == 'o' || suf == 'q') ? 8
                : (suf == 'b' || suf == 'y') ? 2
                                             : 10;
        ndig = n - 1;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < ndig; i++) {
        int dv = me_digit_val(d[i]);
        if (dv < 0 || dv >= radix) {
            e->err = true;
            return 0;
        }
        v = v * (uint64_t)radix + (uint64_t)dv;
    }
    return (int64_t)v;
}

static bool num_value(PP *pp, const char *name, size_t len, int64_t *out) {
    const MasmState *st = pp->masm_state;
    if (len == 4 && strncasecmp(name, "TRUE", 4) == 0) {
        *out = -1;
        return true;
    }
    if (len == 5 && strncasecmp(name, "FALSE", 5) == 0) {
        *out = 0;
        return true;
    }
    const MasmNum *n = num_find(st, name, len);
    if (n && n->known) {
        *out = n->v;
        return true;
    }
    return false;
}

static int64_t me_primary(MExpr *e) {
    while (*e->p == ' ' || *e->p == '\t') {
        e->p++;
    }
    if (*e->p == '(') {
        e->p++;
        int64_t v = me_or(e);
        while (*e->p == ' ' || *e->p == '\t') {
            e->p++;
        }
        if (*e->p == ')') {
            e->p++;
        } else {
            e->err = true;
        }
        return v;
    }
    if (*e->p == '\'') {
        const char *s = e->p + 1;
        int64_t v = 0;
        int n = 0;
        while (*s && *s != '\'' && n < 8) {
            v = (v << 8) | (int64_t)(unsigned char)*s;
            s++;
            n++;
        }
        if (*s == '\'') {
            e->p = s + 1;
            return v;
        }
        e->err = true;
        return 0;
    }
    if (isdigit((unsigned char)*e->p)) {
        return me_number(e);
    }
    if (masm_ident_start(*e->p)) {
        const char *we = word_end(e->p);
        int64_t v = 0;
        bool ok = num_value(e->pp, e->p, (size_t)(we - e->p), &v);
        e->p = we;
        if (!ok) {
            e->err = true;
            return 0;
        }
        return v;
    }
    e->err = true;
    return 0;
}

static int64_t me_unary(MExpr *e) {
    while (*e->p == ' ' || *e->p == '\t') {
        e->p++;
    }
    if (*e->p == '-') {
        e->p++;
        return -me_unary(e);
    }
    if (*e->p == '+') {
        e->p++;
        return me_unary(e);
    }
    return me_primary(e);
}

static int64_t me_mul(MExpr *e) {
    int64_t v = me_unary(e);
    for (;;) {
        if (*e->p == '*') {
            e->p++;
            v = (int64_t)((uint64_t)v * (uint64_t)me_unary(e));
        } else if (*e->p == '/') {
            e->p++;
            int64_t r = me_unary(e);
            if (r == 0) {
                e->err = true;
                return 0;
            }
            v /= r;
        } else if (me_kw(e, "MOD")) {
            int64_t r = me_unary(e);
            if (r == 0) {
                e->err = true;
                return 0;
            }
            v %= r;
        } else if (me_kw(e, "SHL")) {
            v = (int64_t)((uint64_t)v << (me_unary(e) & 63));
        } else if (me_kw(e, "SHR")) {
            v = (int64_t)((uint64_t)v >> (me_unary(e) & 63));
        } else {
            break;
        }
    }
    return v;
}

static int64_t me_add(MExpr *e) {
    int64_t v = me_mul(e);
    for (;;) {
        if (*e->p == '+') {
            e->p++;
            v += me_mul(e);
        } else if (*e->p == '-') {
            e->p++;
            v -= me_mul(e);
        } else {
            break;
        }
    }
    return v;
}

static int64_t me_rel(MExpr *e) {
    int64_t v = me_add(e);
    for (;;) {
        int64_t r;
        if (me_kw(e, "EQ")) {
            r = me_add(e);
            v = (v == r) ? -1 : 0;
        } else if (me_kw(e, "NE")) {
            r = me_add(e);
            v = (v != r) ? -1 : 0;
        } else if (me_kw(e, "LT")) {
            r = me_add(e);
            v = (v < r) ? -1 : 0;
        } else if (me_kw(e, "LE")) {
            r = me_add(e);
            v = (v <= r) ? -1 : 0;
        } else if (me_kw(e, "GT")) {
            r = me_add(e);
            v = (v > r) ? -1 : 0;
        } else if (me_kw(e, "GE")) {
            r = me_add(e);
            v = (v >= r) ? -1 : 0;
        } else {
            break;
        }
    }
    return v;
}

static int64_t me_not(MExpr *e) {
    if (me_kw(e, "NOT")) {
        return ~me_not(e);
    }
    return me_rel(e);
}

static int64_t me_and(MExpr *e) {
    int64_t v = me_not(e);
    while (me_kw(e, "AND")) {
        v &= me_not(e);
    }
    return v;
}

static int64_t me_or(MExpr *e) {
    int64_t v = me_and(e);
    for (;;) {
        if (me_kw(e, "OR")) {
            v |= me_and(e);
        } else if (me_kw(e, "XOR")) {
            v ^= me_and(e);
        } else {
            break;
        }
    }
    return v;
}

/* 先把文本宏展开（MASM 的条件里可以直接写文本等价的名字），再求值 */
static char *expand_single(PP *pp, const char *file, int line,
                           const char *text) {
    TokVec tv;
    if (!pp_lex(pp, file, line, text, true, &tv)) {
        tv_free(&tv);
        return NULL;
    }
    if (!pp_expand(pp, file, &tv, 0)) {
        tv_free(&tv);
        return NULL;
    }
    SBuf b;
    sbuf_init(&b);
    pp_render(&tv, pp->prefix, &b);
    tv_free(&tv);
    return sbuf_steal(&b);
}

/* 裸实参的文本宏展开：MASM 的参数扫描会把文本等价代进去，而 `<>` 里的
 * 文本按字面取（args_split 的 quoted 标记区分两者）。 */
static void args_expand(PP *pp, const char *file, int line, MasmArgs *a) {
    for (size_t i = 0; i < a->n; i++) {
        if (a->quoted[i] || !a->v[i]) {
            continue;
        }
        char *e = expand_single(pp, file, line, a->v[i]);
        if (e) {
            free(a->v[i]);
            a->v[i] = e;
        }
    }
}

static bool masm_eval(PP *pp, const char *file, int line, const char *text,
                      int64_t *out) {    char *exp = expand_single(pp, file, line, text);
    const char *use = exp ? exp : text;
    MExpr e;
    e.pp = pp;
    e.p = use;
    e.err = false;
    int64_t v = me_or(&e);
    while (*e.p == ' ' || *e.p == '\t') {
        e.p++;
    }
    bool ok = !e.err && *e.p == '\0';
    free(exp);
    if (ok) {
        *out = v;
    }
    return ok;
}

/* ================================================================
 * 绑定与文本代入
 * ================================================================ */

static void bind_add(MasmFrame *f, const char *name, const char *val) {
    if (f->n_binds == f->cap_binds) {
        size_t cap = f->cap_binds ? f->cap_binds * 2 : 8;
        MasmBind *nv = (MasmBind *)realloc(f->binds, cap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        f->binds = nv;
        f->cap_binds = cap;
    }
    f->binds[f->n_binds].name = str_dup(name);
    f->binds[f->n_binds].val = str_dup(val ? val : "");
    f->n_binds++;
}

static void frame_free(MasmFrame *f) {
    for (size_t i = 0; i < f->n_binds; i++) {
        free(f->binds[i].name);
        free(f->binds[i].val);
    }
    free(f->binds);
    f->binds = NULL;
    f->n_binds = 0;
    f->cap_binds = 0;
}

static const char *bind_lookup(const MasmState *st, const char *name,
                               size_t len) {
    for (const MasmFrame *f = st->frame; f; f = f->prev) {
        for (size_t i = f->n_binds; i > 0; i--) {
            const MasmBind *b = &f->binds[i - 1];
            if (strlen(b->name) == len &&
                strncasecmp(b->name, name, len) == 0) {
                return b->val;
            }
        }
    }
    return NULL;
}

/* 行文本的形参代入：命名形参、`&` 连接、`!` 转义、字符串与注释保护。
 * 恒返回非 NULL 字符串（可能为空）。 */
static char *masm_subst(const MasmState *st, const char *text) {
    SBuf out;
    sbuf_init(&out);
    size_t i = 0;
    while (text[i]) {
        char c = text[i];
        if (c == ';') {
            sbuf_puts(&out, text + i);
            break;
        }
        if (c == '\'' || c == '"') {
            char q = c;
            sbuf_putc(&out, c);
            i++;
            while (text[i]) {
                if (text[i] == '!' && text[i + 1]) {
                    sbuf_putc(&out, text[i]);
                    sbuf_putc(&out, text[i + 1]);
                    i += 2;
                    continue;
                }
                sbuf_putc(&out, text[i]);
                if (text[i] == q) {
                    i++;
                    break;
                }
                i++;
            }
            continue;
        }
        if (c == '!') {
            if (text[i + 1]) {
                sbuf_putc(&out, text[i + 1]);
                i += 2;
            } else {
                i++;
            }
            continue;
        }
        if (c == '&') {
            /* `&` 只在紧邻形参时是连接符；否则原样保留（AND 运算等） */
            const char *w = text + i + 1;
            const char *we = word_end(w);
            if (we > w && bind_lookup(st, w, (size_t)(we - w))) {
                i++;
                continue;
            }
            sbuf_putc(&out, c);
            i++;
            continue;
        }
        if (masm_ident_start(c)) {
            const char *we = word_end(text + i);
            size_t len = (size_t)(we - (text + i));
            const char *val = bind_lookup(st, text + i, len);
            if (val) {
                sbuf_puts(&out, val);
                i += len;
                if (text[i] == '&') {
                    i++;
                }
            } else {
                sbuf_putn(&out, text + i, len);
                i += len;
            }
            continue;
        }
        sbuf_putc(&out, c);
        i++;
    }
    char *r = sbuf_steal(&out);
    return r ? r : str_dup("");
}

/* ================================================================
 * 宏定义与展开
 * ================================================================ */

static void params_free(MasmParam *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        free(p[i].name);
        free(p[i].def);
    }
    free(p);
}

/* `p1, p2:REQ, p3:=<d>, p4:VARARG` */
static bool parse_params(const char *s, MasmParam **out, size_t *n_out,
                         const char *file, int line) {
    MasmArgs a;
    args_split(s, &a);
    MasmParam *ps = (MasmParam *)calloc(a.n ? a.n : 1, sizeof *ps);
    if (!ps) {
        diag_oom();
    }
    bool ok = true;
    size_t n = 0;
    for (size_t i = 0; i < a.n; i++) {
        const char *t = skip_ws(a.v[i] ? a.v[i] : "");
        const char *e = word_end(t);
        if (e == t) {
            diag_error_c("AS287", file, line,
                         "macro parameter %lu has no name", (unsigned long)i + 1);
            ok = false;
            break;
        }
        ps[n].name = str_dup_n(t, (size_t)(e - t));
        const char *r = skip_ws(e);
        if (*r == ':') {
            r++;
            if (*r == '=') {
                r++;
                const char *vend = NULL;
                ps[n].def = angle_text(r, &vend);
                r = vend ? vend : r;
            } else {
                const char *re = word_end(r);
                if (word_is(r, re, "req")) {
                    ps[n].req = true;
                } else if (word_is(r, re, "vararg")) {
                    ps[n].vararg = true;
                } else {
                    diag_error_c("AS287", file, line,
                                 "unknown modifier in macro parameter '%s'",
                                 ps[n].name);
                    ok = false;
                    break;
                }
                r = skip_ws(re);
            }
        }
        if (ok && *r != '\0') {
            diag_error_c("AS287", file, line,
                         "unexpected text after macro parameter '%s'",
                         ps[n].name);
            ok = false;
            break;
        }
        n++;
    }
    args_free_all(&a);
    if (!ok) {
        params_free(ps, n + 1);
        return false;
    }
    *out = ps;
    *n_out = n;
    return true;
}

/* 捕获到匹配的 ENDM（不含结束行）。`name MACRO` 也算开启一层。 */
static bool masm_capture(PP *pp, Src *src, const char *file, int line,
                         StrVec *out) {
    int depth = 1;
    for (;;) {
        int ln = 0;
        char *t = NULL;
        if (!src_next(src, &ln, &t)) {
            diag_error_c("AS287", file, line,
                         "unterminated MACRO/REPT block (missing ENDM)");
            return false;
        }
        const char *p = skip_ws(t);
        const char *e = word_end(p);
        bool close = word_is(p, e, "endm");
        bool open = word_is(p, e, "rept") || word_is(p, e, "repeat") ||
                    word_is(p, e, "irp") || word_is(p, e, "irpc") ||
                    word_is(p, e, "while") || word_is(p, e, "macro");
        if (!open && e > p) {
            /* `name MACRO` / `name ENDM` 形态 */
            const char *w = skip_ws(e);
            const char *we = word_end(w);
            if (word_is(w, we, "macro")) {
                open = true;
            } else if (word_is(w, we, "endm")) {
                close = true;
            }
        }
        if (close) {
            depth--;
            if (depth == 0) {
                free(t);
                return true;
            }
        } else if (open) {
            depth++;
        }
        strvec_push(out, t, ln);
    }
}

static void masm_define(PP *pp, Src *src, const char *file, int line,
                        const char *name, size_t name_len,
                        const char *param_text) {
    MasmState *st = pp->masm_state;
    MasmParam *params = NULL;
    size_t n_params = 0;
    bool ok = parse_params(param_text, &params, &n_params, file, line);
    StrVec body;
    strvec_init(&body);
    if (!masm_capture(pp, src, file, line, &body)) {
        strvec_free(&body);
        if (ok) {
            params_free(params, n_params);
        }
        return;
    }
    if (!ok) {
        strvec_free(&body);
        return;
    }
    for (size_t i = 0; i + 1 < n_params; i++) {
        if (params[i].vararg) {
            diag_error_c("AS287", file, line,
                         "only the last macro parameter may be :VARARG");
            params_free(params, n_params);
            strvec_free(&body);
            return;
        }
    }
    MasmDef *d = (MasmDef *)calloc(1, sizeof *d);
    if (!d) {
        diag_oom();
    }
    char *key = str_dup_n(name, name_len);
    d->name = str_lower_dup(key);
    d->decl = key;
    d->params = params;
    d->n_params = n_params;
    d->lines = body.v;
    d->ln = body.ln;
    d->n_lines = body.n;
    d->def_file = str_dup(file);
    d->def_line = line;
    body.v = NULL;
    body.ln = NULL;
    body.n = 0;
    def_put(st, d);
}

/* 文本等价：把 `<>` 里的文本词法化为 MK_LAZY 宏体，普通行的 pp_expand
 * 会自动展开它（ADR-0231 D4）。 */
static void define_text(PP *pp, const char *file, int line, const char *name,
                        size_t len, const char *text) {
    char *key = str_dup_n(name, len);
    Macro *m = macro_new(key, MK_LAZY, true, 0);
    free(key);
    if (!pp_lex(pp, file, line, text ? text : "", true, &m->body)) {
        tv_free(&m->body);
        tv_init(&m->body);
    }
    ms_put(pp->macros, m);
}

static void masm_invoke(PP *pp, const char *file, int line, MasmDef *def,
                        const char *args_text, int depth) {
    MasmState *st = pp->masm_state;
    if (depth >= pp->max_depth) {
        diag_error_c("PP033", file, line,
                     "macro expansion depth exceeds %d (recursive macro?)",
                     pp->max_depth);
        return;
    }
    for (const MasmFrame *f = st->frame; f; f = f->prev) {
        if (f->kind == MF_MACRO && f->name && strcmp(f->name, def->name) == 0) {
            diag_error_c("PP032", file, line,
                         "recursive invocation of macro '%s'", def->decl);
            return;
        }
    }

    MasmArgs a;
    args_split(args_text ? args_text : "", &a);
    args_expand(pp, file, line, &a);

    size_t fixed = def->n_params;
    bool vararg = fixed > 0 && def->params[fixed - 1].vararg;
    size_t fixed_n = vararg ? fixed - 1 : fixed;
    if (a.n > fixed_n && !vararg) {
        diag_error_c("AS287", file, line,
                     "macro '%s' expects %lu argument(s), got %lu", def->decl,
                     (unsigned long)fixed_n, (unsigned long)a.n);
        args_free_all(&a);
        return;
    }

    MasmFrame mf;
    memset(&mf, 0, sizeof mf);
    mf.prev = st->frame;
    mf.kind = MF_MACRO;
    mf.name = def->name;
    mf.id = ++st->serial;

    bool ok = true;
    for (size_t i = 0; i < fixed_n && ok; i++) {
        const char *val = NULL;
        if (i < a.n) {
            val = a.v[i] ? a.v[i] : "";
        } else if (def->params[i].def) {
            val = def->params[i].def;
        } else if (def->params[i].req) {
            diag_error_c("AS287", file, line,
                         ":REQ parameter '%s' of macro '%s' has no argument",
                         def->params[i].name, def->decl);
            ok = false;
            break;
        } else {
            val = "";
        }
        bind_add(&mf, def->params[i].name, val);
    }
    if (ok && vararg) {
        SBuf b;
        sbuf_init(&b);
        for (size_t i = fixed_n; i < a.n; i++) {
            if (i > fixed_n) {
                sbuf_puts(&b, ", ");
            }
            sbuf_puts(&b, a.v[i] ? a.v[i] : "");
        }
        char *v = sbuf_steal(&b);
        bind_add(&mf, def->params[fixed - 1].name, v ? v : "");
        free(v);
    }
    args_free_all(&a);
    if (!ok) {
        frame_free(&mf);
        return;
    }

    st->frame = &mf;
    TraceFrame tf;
    memset(&tf, 0, sizeof tf);
    tf.prev = pp->trace;
    tf.name = def->decl;
    tf.file = file;
    tf.line = line;
    tf.def_file = def->def_file;
    tf.def_line = def->def_line;
    tf.single = false;
    pp->trace = &tf;

    Src bs;
    src_init_lines(&bs, (const char *const *)def->lines, def->ln, def->n_lines,
                   line, file);
    exec_source(pp, &bs, false, depth + 1);
    src_destroy(&bs);

    pp->trace = tf.prev;
    st->frame = mf.prev;
    frame_free(&mf);
}

/* ================================================================
 * 条件汇编
 * ================================================================ */

static bool masm_defined(PP *pp, const char *name, size_t len) {
    MasmState *st = pp->masm_state;
    if (num_find(st, name, len) || def_find(st, name, len)) {
        return true;
    }
    char *tmp = str_dup_n(name, len);
    bool found = ms_find(pp->macros, tmp) != NULL ||
                 ms_find_icase(pp->macros, tmp) != NULL;
    free(tmp);
    return found;
}

static bool is_blank(const char *s) {
    for (; *s; s++) {
        if (*s != ' ' && *s != '\t') {
            return false;
        }
    }
    return true;
}

/* 条件指令的基名求值。base ∈ if/ife/ifdef/ifndef/ifb/ifnb/ifidn/ifidni */
static bool cond_value(PP *pp, const char *file, int line, const char *base,
                       const char *rest, bool *out) {
    if (strcmp(base, "ifdef") == 0 || strcmp(base, "ifndef") == 0) {
        const char *p = skip_ws(rest);
        const char *e = word_end(p);
        if (e == p) {
            diag_error_c("AS288", file, line,
                         "IFDEF/IFNDEF requires a symbol name");
            return false;
        }
        bool def = masm_defined(pp, p, (size_t)(e - p));
        *out = strcmp(base, "ifdef") == 0 ? def : !def;
        return true;
    }
    if (strcmp(base, "ifb") == 0 || strcmp(base, "ifnb") == 0) {
        char *t = angle_text(rest, NULL);
        bool blank = is_blank(t ? t : "");
        free(t);
        *out = strcmp(base, "ifb") == 0 ? blank : !blank;
        return true;
    }
    if (strcmp(base, "ifidn") == 0 || strcmp(base, "ifidni") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        args_expand(pp, file, line, &a);
        if (a.n != 2) {
            diag_error_c("AS288", file, line,
                         "IFIDN/IFIDNI requires two <text> arguments");
            args_free_all(&a);
            return false;
        }
        bool icase = strcmp(base, "ifidni") == 0;
        int cmp = icase ? strcasecmp(a.v[0], a.v[1]) : strcmp(a.v[0], a.v[1]);
        *out = cmp == 0;
        args_free_all(&a);
        return true;
    }
    int64_t v = 0;
    if (!masm_eval(pp, file, line, rest, &v)) {
        diag_error_c("AS288", file, line,
                     "conditional expression is not a constant: %s", rest);
        return false;
    }
    *out = strcmp(base, "ife") == 0 ? (v == 0) : (v != 0);
    return true;
}

static void cond_push(PP *pp, const char *file, int line, bool parent,
                      bool active) {
    MasmState *st = pp->masm_state;
    if (st->n_conds == st->cap_conds) {
        size_t cap = st->cap_conds ? st->cap_conds * 2 : 8;
        CondFrame *p = (CondFrame *)realloc(st->conds, cap * sizeof *p);
        if (!p) {
            diag_oom();
        }
        st->conds = p;
        st->cap_conds = cap;
    }
    CondFrame *f = &st->conds[st->n_conds++];
    f->file = file;
    f->line = line;
    f->parent = parent;
    f->active = active;
    f->taken = active;
    f->seen_else = false;
}

/* 条件指令名 → 基名（elseifdef → ifdef 等）；不是条件指令返回 false。 */
static bool is_cond_word(const char *p, const char *e) {
    static const char *const heads[] = {
        "if",    "ife",   "ifdef", "ifndef", "ifb",   "ifnb",  "ifidn",
        "ifidni", "else", "elseif", "elseife", "elseifdef", "elseifndef",
        "elseifb", "elseifnb", "elseifidn", "elseifidni", "endif"};
    for (size_t i = 0; i < sizeof heads / sizeof heads[0]; i++) {
        if (word_is(p, e, heads[i])) {
            return true;
        }
    }
    return false;
}

/* 处理一条条件指令。head 已确定为 is_cond_word() 命中。 */
static void masm_cond(PP *pp, const char *file, int line, const char *head,
                      const char *rest) {
    MasmState *st = pp->masm_state;
    if (strcmp(head, "endif") == 0) {
        if (st->n_conds == 0) {
            diag_error_c("AS287", file, line, "ENDIF without IF");
            return;
        }
        st->n_conds--;
        return;
    }
    if (strcmp(head, "else") == 0) {
        if (st->n_conds == 0) {
            diag_error_c("AS287", file, line, "ELSE without IF");
            return;
        }
        CondFrame *f = &st->conds[st->n_conds - 1];
        if (f->seen_else) {
            diag_error_c("AS287", file, line, "duplicate ELSE");
        }
        f->seen_else = true;
        if (f->taken) {
            f->active = false;
        } else {
            f->active = f->parent;
            f->taken = f->parent;
        }
        return;
    }

    const char *base = head;
    bool elseif = head_is(head, head + strlen(head), "elseif");
    if (elseif) {
        base = head + 4; /* elseifdef → def；elseife → e；elseif → "" */
        if (*base == '\0') {
            base = "if";
        } else if (strcmp(base, "e") == 0) {
            base = "ife";
        } else if (strcmp(base, "def") == 0) {
            base = "ifdef";
        } else if (strcmp(base, "ndef") == 0) {
            base = "ifndef";
        } else if (strcmp(base, "b") == 0) {
            base = "ifb";
        } else if (strcmp(base, "nb") == 0) {
            base = "ifnb";
        } else if (strcmp(base, "idn") == 0) {
            base = "ifidn";
        } else if (strcmp(base, "idni") == 0) {
            base = "ifidni";
        }
    }

    bool parent = elseif ? (st->n_conds > 0 ? st->conds[st->n_conds - 1].active
                                            : true)
                         : masm_active(pp);
    if (elseif) {
        if (st->n_conds == 0) {
            diag_error_c("AS287", file, line, "ELSEIF without IF");
            return;
        }
        CondFrame *f = &st->conds[st->n_conds - 1];
        parent = f->parent;
        if (f->taken || !parent || f->seen_else) {
            f->active = false;
            return;
        }
        bool v = false;
        if (!cond_value(pp, file, line, base, rest, &v)) {
            f->active = false;
            return;
        }
        f->active = v;
        if (v) {
            f->taken = true;
        }
        return;
    }

    bool v = false;
    if (parent && !cond_value(pp, file, line, base, rest, &v)) {
        v = false;
    }
    cond_push(pp, file, line, parent, parent && v);
}

bool masm_active(const PP *pp) {
    const MasmState *st = pp->masm_state;
    return !st || st->n_conds == 0 || st->conds[st->n_conds - 1].active;
}

size_t masm_cond_depth(const PP *pp) {
    return pp->masm_state ? pp->masm_state->n_conds : 0;
}

/* 文件结束：本文件未闭合的 IF 报错并弹出（条件块不得跨文件）。 */
void masm_cond_check_base(PP *pp, size_t base) {
    MasmState *st = pp->masm_state;
    if (!st) {
        return;
    }
    while (st->n_conds > base) {
        CondFrame *f = &st->conds[st->n_conds - 1];
        diag_error_c("AS287", f->file, f->line,
                     "unterminated conditional block (missing ENDIF)");
        st->n_conds--;
    }
}

bool masm_exiting(const PP *pp) {
    const MasmState *st = pp->masm_state;
    return st && st->frame && st->frame->exiting;
}

void masm_skip_line(PP *pp, const char *file, int line, const char *text) {
    const char *p = skip_ws(text);
    const char *e = word_end(p);
    if (e == p || !is_cond_word(p, e)) {
        return;
    }
    char *head = str_dup_n(p, (size_t)(e - p));
    for (char *q = head; *q; q++) {
        *q = (char)tolower((unsigned char)*q);
    }
    masm_cond(pp, file, line, head, skip_ws(e));
    free(head);
}

/* ================================================================
 * 重复块
 * ================================================================ */

static void run_body(PP *pp, const StrVec *body, const char *file, int line,
                     int depth) {
    Src bs;
    src_init_lines(&bs, (const char *const *)body->v, body->ln, body->n, line,
                   file);
    exec_source(pp, &bs, false, depth + 1);
    src_destroy(&bs);
}

static void masm_loop(PP *pp, Src *src, const char *file, int line,
                      const char *head, const char *rest, int depth) {
    MasmState *st = pp->masm_state;
    StrVec body;
    strvec_init(&body);
    if (!masm_capture(pp, src, file, line, &body)) {
        strvec_free(&body);
        return;
    }
    if (depth >= pp->max_depth) {
        diag_error_c("PP033", file, line,
                     "macro expansion depth exceeds %d (recursive macro?)",
                     pp->max_depth);
        strvec_free(&body);
        return;
    }

    MasmFrame mf;
    memset(&mf, 0, sizeof mf);
    mf.prev = st->frame;
    mf.kind = MF_LOOP;
    mf.name = head;
    mf.id = ++st->serial;

    if (strcmp(head, "rept") == 0 || strcmp(head, "repeat") == 0) {
        int64_t n = 0;
        if (!masm_eval(pp, file, line, rest, &n)) {
            diag_error_c("AS288", file, line,
                         "REPT count is not a constant: %s", rest);
            frame_free(&mf);
            strvec_free(&body);
            return;
        }
        if (n < 0) {
            diag_error_c("AS287", file, line, "negative REPT count");
            frame_free(&mf);
            strvec_free(&body);
            return;
        }
        if (pp->max_rep > 0 && n > pp->max_rep) {
            diag_error_c("AS287", file, line,
                         "REPT iteration count %lld exceeds limit %d",
                         (long long)n, pp->max_rep);
            frame_free(&mf);
            strvec_free(&body);
            return;
        }
        st->frame = &mf;
        for (int64_t i = 0; i < n && !mf.exiting && !pp->fatal; i++) {
            run_body(pp, &body, file, line, depth);
        }
        st->frame = mf.prev;
    } else if (strcmp(head, "while") == 0) {
        st->frame = &mf;
        int64_t guard = 0;
        for (;;) {
            int64_t v = 0;
            if (!masm_eval(pp, file, line, rest, &v)) {
                diag_error_c("AS288", file, line,
                             "WHILE condition is not a constant: %s", rest);
                break;
            }
            if (v == 0) {
                break;
            }
            if (pp->max_rep > 0 && ++guard > pp->max_rep) {
                diag_error_c("AS287", file, line,
                             "WHILE exceeds %d iterations", pp->max_rep);
                break;
            }
            run_body(pp, &body, file, line, depth);
            if (mf.exiting || pp->fatal) {
                break;
            }
        }
        st->frame = mf.prev;
    } else {
        /* IRP/IRPC：`var,<list>` 或 `var,<text>` */
        const char *p = skip_ws(rest);
        const char *e = word_end(p);
        if (e == p) {
            diag_error_c("AS287", file, line,
                         "%s requires a parameter name", head);
            frame_free(&mf);
            strvec_free(&body);
            return;
        }
        char *var = str_dup_n(p, (size_t)(e - p));
        const char *q = skip_ws(e);
        if (*q == ',') {
            q++;
        }
        char *list = angle_text(q, NULL);
        st->frame = &mf;
        if (strcmp(head, "irp") == 0) {
            MasmArgs a;
            args_split(list ? list : "", &a);
            for (size_t i = 0; i < a.n && !mf.exiting && !pp->fatal; i++) {
                size_t base = mf.n_binds;
                bind_add(&mf, var, a.v[i] ? a.v[i] : "");
                run_body(pp, &body, file, line, depth);
                /* 只回收本轮的绑定：体内 LOCAL 会往同一帧追加 */
                while (mf.n_binds > base) {
                    free(mf.binds[mf.n_binds - 1].name);
                    free(mf.binds[mf.n_binds - 1].val);
                    mf.n_binds--;
                }
            }
            args_free_all(&a);
        } else {
            for (const char *c = list ? list : ""; *c && !mf.exiting; c++) {
                char one[2] = {*c, '\0'};
                size_t base = mf.n_binds;
                bind_add(&mf, var, one);
                run_body(pp, &body, file, line, depth);
                while (mf.n_binds > base) {
                    free(mf.binds[mf.n_binds - 1].name);
                    free(mf.binds[mf.n_binds - 1].val);
                    mf.n_binds--;
                }
            }
        }
        st->frame = mf.prev;
        free(list);
        free(var);
    }

    frame_free(&mf);
    strvec_free(&body);
}

/* ================================================================
 * 文本等价与包含
 * ================================================================ */

static void masm_text_directive(PP *pp, const char *file, int line,
                                const char *name, size_t name_len,
                                const char *dir, const char *rest) {
    MasmState *st = pp->masm_state;
    if (strcmp(dir, "textequ") == 0) {
        char *t = angle_text(rest, NULL);
        define_text(pp, file, line, name, name_len, t ? t : "");
        free(t);
        return;
    }
    if (strcmp(dir, "catstr") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        args_expand(pp, file, line, &a);
        SBuf b;
        sbuf_init(&b);
        for (size_t i = 0; i < a.n; i++) {
            sbuf_puts(&b, a.v[i] ? a.v[i] : "");
        }
        char *t = sbuf_steal(&b);
        define_text(pp, file, line, name, name_len, t ? t : "");
        free(t);
        args_free_all(&a);
        return;
    }
    if (strcmp(dir, "substr") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        args_expand(pp, file, line, &a);
        if (a.n < 2) {
            diag_error_c("AS287", file, line,
                         "SUBSTR requires <text>, start [, length]");
            args_free_all(&a);
            return;
        }
        int64_t start = 0;
        int64_t len = -1;
        bool ok = masm_eval(pp, file, line, a.v[1] ? a.v[1] : "", &start);
        if (ok && a.n > 2) {
            ok = masm_eval(pp, file, line, a.v[2] ? a.v[2] : "", &len);
        }
        const char *src = a.v[0] ? a.v[0] : "";
        int64_t slen = (int64_t)strlen(src);
        if (!ok || start < 1 || start > slen + 1) {
            diag_error_c("AS287", file, line, "SUBSTR range is invalid");
            args_free_all(&a);
            return;
        }
        if (len < 0 || start - 1 + len > slen) {
            len = slen - (start - 1);
        }
        char *t = str_dup_n(src + (start - 1), (size_t)len);
        define_text(pp, file, line, name, name_len, t);
        free(t);
        args_free_all(&a);
        return;
    }
    if (strcmp(dir, "sizestr") == 0) {
        char *t = angle_text(rest, NULL);
        int64_t n = (int64_t)strlen(t ? t : "");
        char buf[32];
        snprintf(buf, sizeof buf, "%lld", (long long)n);
        define_text(pp, file, line, name, name_len, buf);
        num_set(st, name, name_len, n, true);
        free(t);
        return;
    }
    if (strcmp(dir, "instr") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        args_expand(pp, file, line, &a);
        int64_t start = 1;
        size_t si = 0;
        bool ok = true;
        if (a.n >= 3) {
            ok = masm_eval(pp, file, line, a.v[0] ? a.v[0] : "", &start);
            si = 1;
        }
        int64_t pos = 0;
        if (ok && a.n - si >= 2) {
            const char *hay = a.v[si] ? a.v[si] : "";
            const char *needle = a.v[si + 1] ? a.v[si + 1] : "";
            int64_t hlen = (int64_t)strlen(hay);
            if (start >= 1 && start <= hlen + 1) {
                const char *hit = strstr(hay + (start - 1), needle);
                if (hit) {
                    pos = (int64_t)(hit - hay) + 1;
                }
            }
        } else {
            ok = false;
        }
        if (!ok) {
            diag_error_c("AS287", file, line,
                         "INSTR requires [start,] <text>, <substring>");
            args_free_all(&a);
            return;
        }
        char buf[32];
        snprintf(buf, sizeof buf, "%lld", (long long)pos);
        define_text(pp, file, line, name, name_len, buf);
        num_set(st, name, name_len, pos, true);
        args_free_all(&a);
        return;
    }
}

static void masm_include(PP *pp, const char *file, int line, const char *rest) {
    const char *p = skip_ws(rest);
    char *name = NULL;
    if (*p == '<') {
        name = angle_text(p, NULL);
    } else if (*p == '"' || *p == '\'') {
        char q = *p;
        p++;
        const char *e = strchr(p, q);
        name = e ? str_dup_n(p, (size_t)(e - p)) : str_dup(p);
    } else {
        const char *e = p;
        while (*e && *e != ' ' && *e != '\t' && *e != ';') {
            e++;
        }
        name = str_dup_n(p, (size_t)(e - p));
    }
    if (!name || !*name) {
        diag_error_c("AS287", file, line, "INCLUDE requires a file name");
        free(name);
        return;
    }
    if (pp->include_depth >= pp->max_include) {
        diag_error_c("PP051", file, line,
                     "%%include nesting exceeds %d levels", pp->max_include);
        free(name);
        return;
    }
    char *path = pp_find_include(pp, file, name);
    if (!path) {
        diag_error_c("AS287", file, line, "include file '%s' not found", name);
        free(name);
        return;
    }
    pp->include_depth++;
    pp_do_file(pp, path);
    pp->include_depth--;
    free(path);
    free(name);
}

/* ================================================================
 * .ERR 族
 * ================================================================ */

static void masm_err_directive(PP *pp, const char *file, int line,
                               const char *head, const char *rest) {
    const char *msg = skip_ws(rest);
    bool fire = false;
    bool checked = true;
    if (strcmp(head, ".err") == 0) {
        fire = true;
    } else if (strcmp(head, ".erre") == 0 || strcmp(head, ".errnz") == 0) {
        int64_t v = 0;
        if (!masm_eval(pp, file, line, rest, &v)) {
            diag_error_c("AS288", file, line,
                         "%s expression is not a constant", head);
            return;
        }
        fire = strcmp(head, ".erre") == 0 ? (v == 0) : (v != 0);
    } else if (strcmp(head, ".errdef") == 0 || strcmp(head, ".errndef") == 0) {
        const char *p = skip_ws(rest);
        const char *e = word_end(p);
        if (e == p) {
            diag_error_c("AS287", file, line, "%s requires a symbol name", head);
            return;
        }
        bool def = masm_defined(pp, p, (size_t)(e - p));
        fire = strcmp(head, ".errdef") == 0 ? def : !def;
    } else if (strcmp(head, ".errb") == 0 || strcmp(head, ".errnb") == 0) {
        char *t = angle_text(rest, NULL);
        bool blank = is_blank(t ? t : "");
        fire = strcmp(head, ".errb") == 0 ? blank : !blank;
        free(t);
    } else if (strcmp(head, ".erridn") == 0 ||
               strcmp(head, ".erridni") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        if (a.n != 2) {
            diag_error_c("AS287", file, line,
                         "%s requires two <text> arguments", head);
            args_free_all(&a);
            return;
        }
        bool icase = strcmp(head, ".erridni") == 0;
        int cmp = icase ? strcasecmp(a.v[0], a.v[1]) : strcmp(a.v[0], a.v[1]);
        fire = cmp == 0;
        args_free_all(&a);
    } else if (strcmp(head, ".err1") == 0 || strcmp(head, ".err2") == 0) {
        int want = strcmp(head, ".err1") == 0 ? 1 : 2;
        fire = pp->pass == want;
        checked = true;
    }
    if (!checked) {
        return;
    }
    if (fire) {
        diag_error_c("AS286", file, line, "%s: %s", head,
                     *msg ? msg : "error directive triggered");
    }
}

/* ================================================================
 * 行入口
 * ================================================================ */

/* 判断 `name EQU <text>` 这类「名字 + 文本伪指令」的形态 */
static bool text_dir_name(const char *p, const char *e, const char **dir) {
    static const char *const names[] = {"textequ", "catstr", "substr",
                                        "sizestr", "instr"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (word_is(p, e, names[i])) {
            *dir = names[i];
            return true;
        }
    }
    return false;
}

MasmResult masm_line(PP *pp, Src *src, const char *file, int line,
                     const char *text, int depth, char **subst) {
    MasmState *st = pp->masm_state;
    *subst = NULL;

    const char *line_text = text;
    if (st->frame) {
        char *sub = masm_subst(st, text);
        *subst = sub;
        line_text = sub;
    }

    const char *p = skip_ws(line_text);
    if (*p == '\0' || *p == ';') {
        return MASM_PASS;
    }
    const char *he = word_end(p);
    /* `.ERR` 族与 `.MODEL` 一样以 `.` 起头：`.` 不是标识符首字符，
     * 但伪指令名要从 `.` 之后读（否则整行会落到汇编层报 AS282）。 */
    if (he == p && *p == '.' && masm_ident_start(p[1])) {
        he = word_end(p + 1);
    }
    if (he == p) {
        return MASM_PASS;
    }
    size_t hlen = (size_t)(he - p);
    const char *after = skip_ws(he);

    /* 标签前缀：`lbl: macroname args` 的标签先单独成行 */
    if (*after == ':') {
        const char *p2 = skip_ws(after + 1);
        const char *e2 = word_end(p2);
        if (e2 > p2) {
            MasmDef *d = def_find(st, p2, (size_t)(e2 - p2));
            if (d) {
                char *lbl = str_dup_n(line_text, (size_t)(after - line_text) + 1);
                pp_emit_line(pp, file, line, lbl);
                free(lbl);
                masm_invoke(pp, file, line, d, e2, depth);
                return MASM_HANDLED;
            }
        }
        return MASM_PASS;
    }

    char *head = str_dup_n(p, hlen);
    for (char *q = head; *q; q++) {
        *q = (char)tolower((unsigned char)*q);
    }
    const char *rest = after;

    /* 1. 条件汇编 */
    if (is_cond_word(p, he)) {
        masm_cond(pp, file, line, head, rest);
        free(head);
        return MASM_HANDLED;
    }

    /* 2. 重复块 */
    if (strcmp(head, "rept") == 0 || strcmp(head, "repeat") == 0 ||
        strcmp(head, "irp") == 0 || strcmp(head, "irpc") == 0 ||
        strcmp(head, "while") == 0) {
        masm_loop(pp, src, file, line, head, rest, depth);
        free(head);
        return MASM_HANDLED;
    }

    /* 3. 文件包含 / 删除 / 提前返回 / 局部量 */
    if (strcmp(head, "include") == 0) {
        masm_include(pp, file, line, rest);
        free(head);
        return MASM_HANDLED;
    }
    if (strcmp(head, "purge") == 0) {
        MasmArgs a;
        args_split(rest, &a);
        for (size_t i = 0; i < a.n; i++) {
            char *n = str_trim_dup(a.v[i] ? a.v[i] : "");
            def_remove(st, n);
            ms_remove(pp->macros, n);
            num_remove(st, n);
            free(n);
        }
        args_free_all(&a);
        free(head);
        return MASM_HANDLED;
    }
    if (strcmp(head, "exitm") == 0) {
        if (!st->frame) {
            diag_error_c("AS287", file, line, "EXITM outside a macro");
        } else {
            st->frame->exiting = true;
        }
        free(head);
        return MASM_HANDLED;
    }
    if (strcmp(head, "local") == 0) {
        if (!st->frame) {
            diag_error_c("AS287", file, line, "LOCAL outside a macro");
            free(head);
            return MASM_HANDLED;
        }
        MasmArgs a;
        args_split(rest, &a);
        for (size_t i = 0; i < a.n; i++) {
            char *n = str_trim_dup(a.v[i] ? a.v[i] : "");
            if (*n) {
                char gen[96];
                /* 唯一名不能用 `?` 开头：tatum 的词法把 `?` 当数字字面量
                 * 前缀（LX003）。`@@L` 与 B2 的 `@@~N` 一样不会与用户
                 * 标识符相撞，且 masm_rewrite_anon() 只改写裸 `@@`。 */
                snprintf(gen, sizeof gen, "@@L%lu_%s", st->frame->id, n);
                bind_add(st->frame, n, gen);
            }
            free(n);
        }
        args_free_all(&a);
        free(head);
        return MASM_HANDLED;
    }
    if (strcmp(head, "endm") == 0) {
        diag_error_c("AS287", file, line, "ENDM without a matching block");
        free(head);
        return MASM_HANDLED;
    }
    if (strcmp(head, "macro") == 0) {
        diag_error_c("AS287", file, line, "MACRO requires a name");
        free(head);
        return MASM_HANDLED;
    }

    /* 4. .ERR 族 */
    if (head[0] == '.' && strncmp(head, ".err", 4) == 0) {
        masm_err_directive(pp, file, line, head, rest);
        free(head);
        return MASM_HANDLED;
    }

    /* 5. 名字 + 伪指令形态 */
    const char *w1 = after;
    const char *w1e = word_end(w1);
    if (word_is(w1, w1e, "macro")) {
        masm_define(pp, src, file, line, p, hlen, w1e);
        free(head);
        return MASM_HANDLED;
    }
    if (word_is(w1, w1e, "equ")) {
        const char *v = skip_ws(w1e);
        if (*v == '<') {
            char *t = angle_text(v, NULL);
            define_text(pp, file, line, p, hlen, t ? t : "");
            num_set(st, p, hlen, 0, false);
            free(t);
            free(head);
            return MASM_HANDLED;
        }
        int64_t val = 0;
        bool known = masm_eval(pp, file, line, v, &val);
        num_set(st, p, hlen, val, known);
        free(head);
        return MASM_PASS; /* 数值 EQU 由汇编层处理（B2 既有语义） */
    }
    {
        const char *dir = NULL;
        if (text_dir_name(w1, w1e, &dir)) {
            masm_text_directive(pp, file, line, p, hlen, dir, skip_ws(w1e));
            free(head);
            return MASM_HANDLED;
        }
    }
    if (*w1 == '=' && w1[1] != '=') {
        int64_t val = 0;
        bool known = masm_eval(pp, file, line, skip_ws(w1 + 1), &val);
        num_set(st, p, hlen, val, known);
        free(head);
        return MASM_PASS; /* `=` 由汇编层处理（TC-327） */
    }

    /* 6. 宏调用 */
    MasmDef *d = def_find(st, p, hlen);
    if (d) {
        masm_invoke(pp, file, line, d, after, depth);
        free(head);
        return MASM_HANDLED;
    }

    free(head);
    return MASM_PASS;
}

/* ================================================================
 * 生命周期
 * ================================================================ */

void masm_free(PP *pp) {
    MasmState *st = pp->masm_state;
    if (!st) {
        return;
    }
    for (size_t i = 0; i < st->n_defs; i++) {
        def_free(st->defs[i]);
    }
    free(st->defs);
    for (size_t i = 0; i < st->n_nums; i++) {
        free(st->nums[i].name);
    }
    free(st->nums);
    free(st->conds);
    free(st);
    pp->masm_state = NULL;
}

void masm_state_init(PP *pp) {
    if (pp->masm_state) {
        return;
    }
    MasmState *st = (MasmState *)calloc(1, sizeof *st);
    if (!st) {
        diag_oom();
    }
    pp->masm_state = st;
}
