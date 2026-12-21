#include "lang_exec_internal.h"

#include "lang_asm.h"
#include "lang_cpu_tables.h"
#include "outfile.h"

/* lang_exec_expr.c: 表达式求值、特殊形式与 #expr 调用。 */

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out);

/* ADR-0250 D1/D2: immutable context constants. Expansion-time code may read
 * the target strings; assembly-context-only names are rejected with EX069. */
const char *introspect_string(const Exec *ex, const char *name) {
    if (strcmp(name, "__FILE__") == 0) {
        return ex->file;
    }
    if (strcmp(name, "__ARCH__") == 0) {
        return "x86";
    }
    if (strcmp(name, "__ENDIAN__") == 0) {
        return "little";
    }
    if (strcmp(name, "__ABI__") == 0) {
        int fmt = ex->opt ? ex->opt->format : TATUM_FORMAT_BIN;
        if (fmt == TATUM_FORMAT_WIN64 || fmt == TATUM_FORMAT_WIN32) {
            return "win64";
        }
        if (fmt == TATUM_FORMAT_ELF64 || fmt == TATUM_FORMAT_ELF32 || fmt == TATUM_FORMAT_MACHO64 ||
            fmt == TATUM_FORMAT_MACHO32) {
            return "sysv";
        }
        return "baremetal";
    }
    if (strcmp(name, "__FORMAT__") == 0) {
        int fmt = ex->opt ? ex->opt->format : TATUM_FORMAT_BIN;
        return tatum_format_name(fmt);
    }
    return NULL;
}

bool introspect_assembly_context(const char *name) {
    return strcmp(name, "__BITS__") == 0 || strcmp(name, "__SECTION__") == 0 ||
           strcmp(name, "cpu_has") == 0 || strcmp(name, "sym_kind") == 0 ||
           strcmp(name, "section_of") == 0 || strcmp(name, "__CPU__") == 0 ||
           strcmp(name, "__SECTION_FLAGS__") == 0 || strcmp(name, "__SECTION_ALIGN__") == 0 ||
           strcmp(name, "sym_type") == 0 || strcmp(name, "sym_bind") == 0 ||
           strcmp(name, "sym_vis") == 0 || strcmp(name, "sym_global") == 0 ||
           strcmp(name, "__SECTION_TYPE__") == 0 || strcmp(name, "__SECTION_BITS__") == 0 ||
           strcmp(name, "__ORG__") == 0 || strcmp(name, "__SECTION_SIZE__") == 0 ||
           strcmp(name, "sym_offset") == 0 || strcmp(name, "sym_common_size") == 0 ||
           strcmp(name, "sym_common_align") == 0 || strcmp(name, "sym_private_extern") == 0;
}

/* A string-valued expression is either a string literal or an immutable
 * context constant. Both are compared byte-for-byte in `==`/`!=`; all other
 * operators keep the existing int64-only rules (a string alone is EX020). */
static bool expr_string_value(const Exec *ex, const LangExpr *e, const char **out) {
    if (e->kind == LANG_EXPR_STRING) {
        const char *t = e->u.text;
        size_t n = strlen(t);
        if (n >= 2 && t[0] == '"' && t[n - 1] == '"') {
            *out = t + 1;
            return true;
        }
        return false;
    }
    if (e->kind == LANG_EXPR_IDENT) {
        const char *s = introspect_string(ex, e->u.text);
        if (s) {
            *out = s;
            return true;
        }
    }
    return false;
}

/* Compare two string-valued expressions for `==`/`!=`. Returns false when
 * either side is not a string expression (fall through to integer rules). */
static bool eval_string_compare(const Exec *ex, const LangExpr *e, const char *op, int64_t *out) {
    const char *l = NULL;
    const char *r = NULL;
    size_t ln = 0;
    size_t rn = 0;

    if ((strcmp(op, "==") != 0 && strcmp(op, "!=") != 0) ||
        !expr_string_value(ex, e->u.binary.lhs, &l) ||
        !expr_string_value(ex, e->u.binary.rhs, &r)) {
        return false;
    }
    /* Literals borrow their token text (quoted); constants are NUL-terminated.
     * Trim a trailing quote only for literals. */
    const LangExpr *le = e->u.binary.lhs;
    const LangExpr *re = e->u.binary.rhs;
    ln = strlen(l);
    rn = strlen(r);
    if (le->kind == LANG_EXPR_STRING && ln > 0 && l[ln - 1] == '"') {
        ln--;
    }
    if (re->kind == LANG_EXPR_STRING && rn > 0 && r[rn - 1] == '"') {
        rn--;
    }
    bool eq = ln == rn && memcmp(l, r, ln) == 0;
    *out = strcmp(op, "==") == 0 ? (eq ? 1 : 0) : (eq ? 0 : 1);
    return true;
}

bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!lang_parse_int(e->u.text, out)) {
            return exec_fail(ex, e->line, e->col, "EX018", "invalid integer literal '%s'",
                             e->u.text);
        }
        return true;

    case LANG_EXPR_FLOAT:
        return exec_fail(ex, e->line, e->col, "EX019",
                         "floating-point literal is only allowed in data "
                         "initializers");

    case LANG_EXPR_STRING:
        return exec_fail(ex, e->line, e->col, "EX020",
                         "string literal is not a compile-time value");

    case LANG_EXPR_CURRENT:
        return exec_fail(ex, e->line, e->col, "EX021", "'$' is only available during assembly");

    case LANG_EXPR_IDENT: {
        if (strcmp(e->u.text, "__LINE__") == 0) {
            /* ADR-0080 D2: a macro body reports the call-site line, which is
             * the innermost active expansion frame. */
            *out = ex->n_stack ? ex->stack[ex->n_stack - 1].line : e->line;
            return true;
        }
        const Binding *b = scope_lookup(scope, e->u.text);
        if (!b) {
            if (introspect_assembly_context(e->u.text)) {
                return exec_fail(ex, e->line, e->col, "EX069", "builtin requires assembly context");
            }
            const char *s = introspect_string(ex, e->u.text);
            if (s) {
                return exec_fail(ex, e->line, e->col, "EX020",
                                 "string constant '%s' is only valid in comparisons", e->u.text);
            }
            return exec_fail(ex, e->line, e->col, "EX007", "undefined identifier '%s'", e->u.text);
        }
        return binding_as_value(ex, b, e->line, e->col, out);
    }

    case LANG_EXPR_SCOPE: {
        if (e->u.scope.chained) {
            return exec_fail(ex, e->line, e->col, "EX063",
                             "transitive namespace access is not allowed");
        }
        ImportMod *m = scope_lookup_alias(scope, e->u.scope.ns);
        if (!m) {
            return exec_fail(ex, e->line, e->col, "EX063", "unknown namespace alias '%s'",
                             e->u.scope.ns);
        }
        const Binding *mb = module_find_const(m, e->u.scope.name);
        if (!mb) {
            return exec_fail(ex, e->line, e->col, "EX063", "unknown exported constant '%s::%s'",
                             e->u.scope.ns, e->u.scope.name);
        }
        *out = mb->val.i;
        return true;
    }

    case LANG_EXPR_CALL:
        return eval_call(ex, e, scope, out);

    case LANG_EXPR_WRT:
        return exec_fail(ex, e->line, e->col, "EX022",
                         "'wrt' modifier is only available in the assembler");

    case LANG_EXPR_UNARY: {
        int64_t v;
        if (!eval_expr(ex, e->u.unary.operand, scope, &v)) {
            return false;
        }
        return lang_eval_unary(e->u.unary.op, v, out);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        int64_t l, r;

        if (eval_string_compare(ex, e, op, out)) {
            return true;
        }

        if (!eval_expr(ex, e->u.binary.lhs, scope, &l)) {
            return false;
        }
        /* 逻辑运算短路求值 */
        if (strcmp(op, "&&") == 0) {
            if (l == 0) {
                *out = 0;
                return true;
            }
            if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (strcmp(op, "||") == 0) {
            if (l != 0) {
                *out = 1;
                return true;
            }
            if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
            return false;
        }
        return lang_eval_binary(ex->file, e->line, e->col, op, l, r, out);
    }
    }

    return exec_fail(ex, e->line, e->col, "EX022", "unsupported expression");
}

/* ================================================================
 * #expr 调用
 * ================================================================ */

/* ADR-0243 D3: reserved operand predicates share the D2 classifier. */
static bool operand_pred_class(const char *name, LangOperandClass *want) {
    if (strcmp(name, "is_reg") == 0) {
        *want = LANG_OPERAND_REG;
        return true;
    }
    if (strcmp(name, "is_mem") == 0) {
        *want = LANG_OPERAND_MEM;
        return true;
    }
    if (strcmp(name, "is_imm") == 0) {
        *want = LANG_OPERAND_IMM;
        return true;
    }
    return false;
}

/* True when the operand carries a comma outside any nested ()/[]/{}. */
static bool has_top_level_comma(const LangTok *v, size_t n) {
    int depth = 0;

    for (size_t i = 0; i < n; i++) {
        if (v[i].kind != LANG_TOK_PUNCT) {
            continue;
        }
        const char *t = v[i].text;
        if (strcmp(t, "(") == 0 || strcmp(t, "[") == 0 || strcmp(t, "{") == 0) {
            depth++;
        } else if (strcmp(t, ")") == 0 || strcmp(t, "]") == 0 || strcmp(t, "}") == 0) {
            if (depth > 0) {
                depth--;
            }
        } else if (depth == 0 && strcmp(t, ",") == 0) {
            return true;
        }
    }
    return false;
}

static bool predicate_arity_fail(Exec *ex, const LangExpr *e) {
    return exec_fail(ex, e->line, e->col, "EX067", "%s() expects one operand", e->u.call.name);
}

/* RAW operand tokens are substituted through the current scope (so macro
 * parameters and #const/#var expand to their token text), then classified
 * with the same classifier as macro argument binding. */
static bool eval_operand_predicate(Exec *ex, const LangExpr *e, Scope *scope, LangOperandClass want,
                                   int64_t *out) {
    LangTok *sub = NULL;
    size_t sn = 0;
    bool hit;

    if (e->u.call.n_raw == 0) {
        return predicate_arity_fail(ex, e);
    }
    if (!subst_tokens(ex, scope, e->u.call.raw, e->u.call.n_raw, &sub, &sn, NULL)) {
        return false;
    }
    if (sn == 0 || has_top_level_comma(sub, sn)) {
        lang_toklist_free(sub, sn);
        return predicate_arity_fail(ex, e);
    }
    hit = lang_operand_classify(sub, sn) == want;
    lang_toklist_free(sub, sn);
    *out = hit ? 1 : 0;
    return true;
}

/* ADR-0250 D1: Tier A query builtins. All take one raw operand slice; values
 * come from the read-only REGS/ISA tables, never from assembler state. */
typedef enum {
    QUERY_IS_LABEL,
    QUERY_OP_SIZE,
    QUERY_REG_CLASS,
    QUERY_REG_ID,
    QUERY_IS_MNEMONIC,
    QUERY_IS_SEGREG
} QueryKind;

static bool query_kind(const char *name, QueryKind *kind) {
    if (!strcmp(name, "is_label")) {
        *kind = QUERY_IS_LABEL;
        return true;
    }
    if (!strcmp(name, "op_size")) {
        *kind = QUERY_OP_SIZE;
        return true;
    }
    if (!strcmp(name, "reg_class")) {
        *kind = QUERY_REG_CLASS;
        return true;
    }
    if (!strcmp(name, "reg_id")) {
        *kind = QUERY_REG_ID;
        return true;
    }
    if (!strcmp(name, "is_mnemonic")) {
        *kind = QUERY_IS_MNEMONIC;
        return true;
    }
    if (!strcmp(name, "is_segment_register")) {
        *kind = QUERY_IS_SEGREG;
        return true;
    }
    return false;
}

static bool eval_query_builtin(Exec *ex, const LangExpr *e, Scope *scope, QueryKind k,
                               int64_t *out) {
    LangTok *sub = NULL;
    size_t sn = 0;

    if (e->u.call.n_raw == 0) {
        return predicate_arity_fail(ex, e);
    }
    if (!subst_tokens(ex, scope, e->u.call.raw, e->u.call.n_raw, &sub, &sn, NULL)) {
        return false;
    }
    if (sn == 0 || has_top_level_comma(sub, sn)) {
        lang_toklist_free(sub, sn);
        return predicate_arity_fail(ex, e);
    }
    /* A query operand is one identifier token; anything else is "not a
     * register/label" and yields 0 (no diagnostic, per ADR-0250 D1). */
    bool single_ident = sn == 1 && sub[0].kind == LANG_TOK_IDENT;
    const char *name = single_ident ? sub[0].text : NULL;
    switch (k) {
    case QUERY_IS_LABEL:
        *out = single_ident && !lang_is_register(name) ? 1 : 0;
        break;
    case QUERY_OP_SIZE:
        /* ADR-0250 D1: operand width in bits (RegDef.width is bytes); 0 for
         * non-registers and widthless special registers. */
        *out = (int64_t)lang_reg_width(name) * 8;
        break;
    case QUERY_REG_CLASS:
        *out = lang_reg_class(name);
        break;
    case QUERY_REG_ID:
        *out = lang_reg_id(name);
        break;
    case QUERY_IS_MNEMONIC:
        *out = single_ident && lang_is_mnemonic(name) ? 1 : 0;
        break;
    case QUERY_IS_SEGREG:
        *out = single_ident && lang_is_segment_register(name) ? 1 : 0;
        break;
    }
    lang_toklist_free(sub, sn);
    return true;
}

/* has_isa(name): the requested ISA key must exist in tools/cpus.dat and be
 * contained in the immutable baseline selected by the output format. Mid-file
 * `cpu` directives are intentionally invisible here (ADR-0250 D2 tier split). */
static bool eval_has_isa(Exec *ex, const LangExpr *e, int64_t *out) {
    if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_STRING) {
        return exec_fail(ex, e->line, e->col, "EX024", "has_isa() expects one string literal");
    }
    const char *lit = e->u.call.args[0]->u.text;
    size_t n = strlen(lit);
    if (n < 2 || lit[0] != '"' || lit[n - 1] != '"' || n == 2) {
        return exec_fail(ex, e->line, e->col, "EX024", "has_isa() expects one string literal");
    }
    char key[64];
    if (n - 2 >= sizeof key) {
        return exec_fail(ex, e->line, e->col, "EX028", "unknown ISA feature");
    }
    memcpy(key, lit + 1, n - 2);
    key[n - 2] = '\0';

    const CpuDef *d = cpu_isa_lookup(key);
    if (!d) {
        return exec_fail(ex, e->line, e->col, "EX028", "unknown ISA feature '%s'", key);
    }
    int fmt = ex->opt ? ex->opt->format : TATUM_FORMAT_BIN;
    const char *baseline_name;
    if (fmt == TATUM_FORMAT_WIN64 || fmt == TATUM_FORMAT_ELF64 || fmt == TATUM_FORMAT_MACHO64) {
        baseline_name = "x86-64";
    } else if (fmt == TATUM_FORMAT_ELF32 || fmt == TATUM_FORMAT_WIN32 ||
               fmt == TATUM_FORMAT_MACHO32) {
        baseline_name = "i386";
    } else {
        baseline_name = "i8086";
    }
    const CpuDef *baseline = cpu_isa_lookup(baseline_name);
    CpuFeat have = baseline ? baseline->feat : cpu_feat_zero();
    *out = cpu_feat_contains(have, d->feat) ? 1 : 0;
    return true;
}

static bool eval_special_form(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out) {
    const char *name = e->u.call.name;
    LangOperandClass want;
    QueryKind qk;

    if (operand_pred_class(name, &want)) {
        return eval_operand_predicate(ex, e, scope, want, out);
    }
    if (query_kind(name, &qk)) {
        return eval_query_builtin(ex, e, scope, qk, out);
    }
    if (!strcmp(name, "has_isa")) {
        return eval_has_isa(ex, e, out);
    }
    if (strcmp(name, "defined") != 0 && strcmp(name, "is_macro") != 0) {
        return false;
    }
    if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
        return exec_fail(ex, e->line, e->col, "EX024", "%s() expects one identifier", name);
    }
    const char *arg = e->u.call.args[0]->u.text;
    if (strcmp(name, "defined") == 0) {
        const Binding *b = scope_lookup(scope, arg);
        *out = (b && b->val.kind == LVAL_INT) || find_expr(ex, arg) ? 1 : 0;
    } else {
        *out = find_macro(ex, arg) ? 1 : 0;
    }
    return true;
}

/* 把 #expr 的实参/默认值绑定到参数。默认值在调用点求值。 */
static bool bind_expr_param(Exec *ex, Scope *frame, Scope *caller, const LangParam *p,
                            const LangExpr *arg, int line, int col) {
    LVal val;
    bool owns_arg = false;

    memset(&val, 0, sizeof val);
    if (!arg) {
        LangExpr *def_expr = NULL;
        if (p->n_defaults == 0) {
            return exec_fail(ex, line, col, "EX025", "missing argument for parameter '%s'",
                             p->name);
        }
        if (!lang_parse_expr_tokens(ex->file, p->defaults, p->n_defaults, &def_expr)) {
            return false;
        }
        arg = def_expr;
        owns_arg = true;
    }

    switch (p->cls) {
    case LANG_PARAM_VALUE: {
        int64_t v;
        bool ok = eval_expr(ex, arg, caller, &v);
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        if (!ok) {
            return false;
        }
        val.kind = LVAL_INT;
        val.i = v;
        break;
    }
    case LANG_PARAM_TOKENS:
        val.kind = LVAL_EXPR;
        val.expr = arg;
        val.env = caller;
        val.expr_owned = owns_arg;
        break;
    case LANG_PARAM_IDENT:
        if (arg->kind != LANG_EXPR_IDENT) {
            if (owns_arg) {
                lang_expr_free((LangExpr *)arg);
            }
            return exec_fail(ex, line, col, "EX026", "parameter '%s' expects an identifier",
                             p->name);
        }
        val.kind = LVAL_NAME;
        val.text = arg->u.text;
        val.env = caller;
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        break;
    case LANG_PARAM_STMT:
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        return exec_fail(ex, line, col, "EX027",
                         "parameter '%s' expects a statement, which is not "
                         "valid in an expression",
                         p->name);
    case LANG_PARAM_REG:
    case LANG_PARAM_MEM:
    case LANG_PARAM_IMM:
        /* Rejected at parse time with PA026 (ADR-0243 D1); defensive only. */
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        return exec_fail(ex, line, col, "EX022", "unsupported parameter class");
    }
    return define_value(ex, frame, p->name, true, val, line, col);
}

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out) {
    const char *ns = e->u.call.ns;
    const char *name = e->u.call.name;
    const LangParam *params;
    size_t n_params;
    size_t n_required = 0;
    size_t n_fixed;
    bool variadic = false;
    const LangStmt *def;
    const ExprDef *d = NULL;
    size_t n_args = e->u.call.n_args;

    if (e->u.call.chained) {
        return exec_fail(ex, e->line, e->col, "EX063",
                         "transitive namespace access is not allowed");
    }
    if (ns) {
        ImportMod *m = scope_lookup_alias(scope, ns);
        if (!m) {
            return exec_fail(ex, e->line, e->col, "EX063", "unknown namespace alias '%s'", ns);
        }
        d = module_find_expr(m, name);
        if (!d) {
            return exec_fail(ex, e->line, e->col, "EX063", "unknown exported #expr '%s::%s'", ns,
                             name);
        }
    } else {
        LangOperandClass pred;
        QueryKind qk;
        if (strcmp(name, "defined") == 0 || strcmp(name, "is_macro") == 0 ||
            !strcmp(name, "has_isa") || operand_pred_class(name, &pred) || query_kind(name, &qk)) {
            return eval_special_form(ex, e, scope, out);
        }
        if (introspect_assembly_context(name)) {
            return exec_fail(ex, e->line, e->col, "EX069", "builtin requires assembly context");
        }
        d = find_expr(ex, name);
        if (!d) {
            return exec_fail(ex, e->line, e->col, "EX028", "undefined function '%s'", name);
        }
    }
    def = d->def;
    params = def->u.expr_def.params;
    n_params = def->u.expr_def.n_params;
    n_fixed = n_params;
    for (size_t i = 0; i < n_params; i++) {
        if (params[i].variadic) {
            variadic = true;
            n_fixed = i;
        } else if (params[i].n_defaults == 0) {
            n_required++;
        }
    }
    if (variadic) {
        if (n_args < n_required) {
            return exec_fail(ex, e->line, e->col, "EX029",
                             "#expr '%s' expects at least %zu argument(s), "
                             "got %zu",
                             name, n_required, n_args);
        }
    } else if (n_args < n_required || n_args > n_fixed) {
        return exec_fail(ex, e->line, e->col, "EX029",
                         "#expr '%s' expects %zu..%zu argument(s), got %zu", name, n_required,
                         n_fixed, n_args);
    }

    if (!push_frame(ex, name, true, e->line, e->col)) {
        return false;
    }

    Scope frame;
    scope_init(&frame, d->home_scope ? d->home_scope : &ex->global);
    bool ok = true;
    for (size_t i = 0; i < n_fixed && ok; i++) {
        const LangExpr *arg = i < n_args ? e->u.call.args[i] : NULL;
        ok = bind_expr_param(ex, &frame, scope, &params[i], arg, e->line, e->col);
    }
    if (ok && variadic) {
        ok = exec_fail(ex, e->line, e->col, "EX030",
                       "variadic parameter '%s' is not supported in #expr", params[n_fixed].name);
    }

    if (ok) {
        ImportMod *saved = ex->cur_mod;
        ex->cur_mod = d->owner;
        ok = eval_expr(ex, def->u.expr_def.value, &frame, out);
        ex->cur_mod = saved;
    }
    scope_free(&frame);
    pop_frame(ex);
    return ok;
}
