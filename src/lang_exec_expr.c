/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_exec_internal.h"

#include "lang_cpu_tables.h"
#include "lang_float_expr.h"
#include "lang_vocab.h"
#include "outfile.h"

#include <math.h>

/* lang_exec_expr.c: 表达式求值、特殊形式与 #expr 调用。 */

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, LVal *out);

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
        int fmt = ex->opt ? ex->opt->output.format : TATUM_FORMAT_BIN;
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
        int fmt = ex->opt ? ex->opt->output.format : TATUM_FORMAT_BIN;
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

/* ADR-0261 D2：编译期值要么是整数，要么是驻留池字符串。 */
static LVal mk_int(int64_t v) {
    LVal r;
    memset(&r, 0, sizeof r);
    r.kind = LVAL_INT;
    r.i = v;
    return r;
}

static LVal mk_str(Exec *ex, const char *s, size_t n) {
    LVal r;
    memset(&r, 0, sizeof r);
    r.kind = LVAL_STR;
    r.str = lang_pool_intern(ex->pool, s, n);
    r.str_len = n;
    return r;
}

/* ADR-0278 D1：binary64 浮点值。 */
static LVal mk_float(double v) {
    LVal r;
    memset(&r, 0, sizeof r);
    r.kind = LVAL_FLOAT;
    r.f = v;
    return r;
}

/* 数值上下文要求整数：字符串在此报 EX074（ADR-0261 D2 禁止隐式 int↔str），
 * 浮点值报 EX019（ADR-0278 D1：浮点只允许出现在数据初始化器）。 */
static bool expect_int(Exec *ex, const LVal *v, int line, int col, int64_t *out) {
    if (v->kind == LVAL_STR) {
        return exec_fail(ex, line, col, "EX074",
                         "compile-time string used where an integer is required");
    }
    if (v->kind == LVAL_FLOAT) {
        return exec_fail(ex, line, col, "EX019",
                         "floating-point value is only allowed in data initializers");
    }
    *out = v->i;
    return true;
}

static bool type_mismatch(Exec *ex, int line, int col, const char *detail) {
    return exec_fail(ex, line, col, "EX074", "compile-time type mismatch: %s", detail);
}

/* 数值专用求值：结果必须是整数，否则报 EX074（#if/#while/#repeat/#for 范围）。 */
bool eval_expr_int(Exec *ex, const LangExpr *e, Scope *scope, int64_t *out) {
    LVal v;
    if (!eval_expr(ex, e, scope, &v)) {
        return false;
    }
    return expect_int(ex, &v, e->line, e->col, out);
}

bool eval_expr(Exec *ex, const LangExpr *e, Scope *scope, LVal *out) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER: {
        int64_t v;
        if (!lang_parse_int(e->u.text, &v)) {
            return exec_fail(ex, e->line, e->col, "EX018", "invalid integer literal '%s'",
                             e->u.text);
        }
        *out = mk_int(v);
        return true;
    }

    case LANG_EXPR_FLOAT: {
        /* ADR-0278 D1：浮点字面量求值为 binary64；非有限值（如 1e999）
         * 在宏层即报 EX081。 */
        double d;
        if (!lang_float_parse_literal(e->u.text, &d)) {
            return exec_fail(ex, e->line, e->col, "EX074",
                             "compile-time type mismatch: invalid floating-point literal '%s'",
                             e->u.text);
        }
        if (!isfinite(d)) {
            return exec_fail(ex, e->line, e->col, "EX081",
                             "floating-point constant expression is not finite");
        }
        *out = mk_float(d);
        return true;
    }

    case LANG_EXPR_STRING: {
        /* ADR-0261 D2：双引号串是编译期字符串值（单引号字符常量在此仍
         * 保持 EX020，与既有语义一致）。 */
        const char *t = e->u.text;
        size_t n = strlen(t);
        if (n >= 2 && t[0] == '"' && t[n - 1] == '"') {
            *out = mk_str(ex, t + 1, n - 2);
            return true;
        }
        return exec_fail(ex, e->line, e->col, "EX020",
                         "string literal is not a compile-time value");
    }

    case LANG_EXPR_CURRENT:
        return exec_fail(ex, e->line, e->col, "EX021", "'$' is only available during assembly");

    case LANG_EXPR_IDENT: {
        if (strcmp(e->u.text, "__LINE__") == 0) {
            /* ADR-0080 D2: a macro body reports the call-site line, which is
             * the innermost active expansion frame. */
            *out = mk_int(ex->n_stack ? ex->stack[ex->n_stack - 1].line : e->line);
            return true;
        }
        const Binding *b = scope_lookup(scope, e->u.text);
        if (!b) {
            if (introspect_assembly_context(e->u.text)) {
                return exec_fail(ex, e->line, e->col, "EX069", "builtin requires assembly context");
            }
            const char *s = introspect_string(ex, e->u.text);
            if (s) {
                *out = mk_str(ex, s, strlen(s));
                return true;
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
        return binding_as_value(ex, mb, e->line, e->col, out);
    }

    case LANG_EXPR_QUALIFIED: {
        /* ADR-0276 D2: a dotted qualified name is one scope key ("A.b.c"). */
        SBuf key;
        const Binding *b;
        bool ok;

        sbuf_init(&key);
        exec_qualified_key(&key, e->u.qualified.parts, e->u.qualified.n_parts);
        b = scope_lookup(scope, key.data ? key.data : "");
        if (!b) {
            ok = exec_fail(ex, e->line, e->col, "EX007", "undefined identifier '%s'",
                           key.data ? key.data : "");
            sbuf_free(&key);
            return ok;
        }
        sbuf_free(&key);
        return binding_as_value(ex, b, e->line, e->col, out);
    }

    case LANG_EXPR_CALL:
        return eval_call(ex, e, scope, out);

    case LANG_EXPR_WRT:
        return exec_fail(ex, e->line, e->col, "EX022",
                         "'wrt' modifier is only available in the assembler");

    case LANG_EXPR_UNARY: {
        LVal v;
        int64_t iv = 0, r = 0;
        if (!eval_expr(ex, e->u.unary.operand, scope, &v)) {
            return false;
        }
        /* ADR-0278 D1：浮点一元运算只收 + / -。 */
        if (v.kind == LVAL_FLOAT) {
            double fv = 0;
            switch (lang_float_unary(e->u.unary.op, v.f, &fv)) {
            case LANG_FLOAT_OK:
                *out = mk_float(fv);
                return true;
            case LANG_FLOAT_NONFINITE:
                return exec_fail(ex, e->line, e->col, "EX081",
                                 "floating-point constant expression is not finite");
            default:
                return type_mismatch(ex, e->line, e->col,
                                     "floating-point operands require + - * /");
            }
        }
        if (!expect_int(ex, &v, e->line, e->col, &iv)) {
            return false;
        }
        if (!lang_eval_unary(e->u.unary.op, iv, &r)) {
            return false;
        }
        *out = mk_int(r);
        return true;
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        LVal l, r;

        if (!eval_expr(ex, e->u.binary.lhs, scope, &l)) {
            return false;
        }
        /* 逻辑运算短路求值（只接受整数，字符串报 EX074）。 */
        if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
            int64_t li = 0;
            /* ADR-0278 D1：浮点不参与逻辑运算（EX074，不是 EX019）。 */
            if (l.kind == LVAL_FLOAT) {
                return type_mismatch(ex, e->line, e->col,
                                     "floating-point operands require + - * /");
            }
            if (!expect_int(ex, &l, e->line, e->col, &li)) {
                return false;
            }
            if (strcmp(op, "&&") == 0) {
                if (li == 0) {
                    *out = mk_int(0);
                    return true;
                }
            } else if (li != 0) {
                *out = mk_int(1);
                return true;
            }
            if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
                return false;
            }
            int64_t ri = 0;
            if (!expect_int(ex, &r, e->line, e->col, &ri)) {
                return false;
            }
            *out = mk_int(strcmp(op, "&&") == 0 ? (ri != 0 ? 1 : 0) : 1);
            return true;
        }

        if (!eval_expr(ex, e->u.binary.rhs, scope, &r)) {
            return false;
        }

        /* ADR-0261 D3：字符串 `+`（拼接）、`==`/`!=`（字节比较）。 */
        if (strcmp(op, "+") == 0 && (l.kind == LVAL_STR || r.kind == LVAL_STR)) {
            if (l.kind != LVAL_STR || r.kind != LVAL_STR) {
                return type_mismatch(ex, e->line, e->col, "cannot concatenate integer and string");
            }
            size_t total = l.str_len + r.str_len;
            if (total > 65536) {
                return exec_fail(ex, e->line, e->col, "EX076",
                                 "compile-time string exceeds 65536 bytes");
            }
            SBuf b;
            sbuf_init(&b);
            sbuf_putn(&b, l.str, l.str_len);
            sbuf_putn(&b, r.str, r.str_len);
            *out = mk_str(ex, b.data ? b.data : "", total);
            sbuf_free(&b);
            return true;
        }
        if ((strcmp(op, "==") == 0 || strcmp(op, "!=") == 0 || strcmp(op, "=") == 0 ||
             strcmp(op, "<>") == 0) &&
            (l.kind == LVAL_STR || r.kind == LVAL_STR)) {
            if (l.kind != LVAL_STR || r.kind != LVAL_STR) {
                return type_mismatch(ex, e->line, e->col, "cannot compare integer and string");
            }
            bool eq = l.str_len == r.str_len && memcmp(l.str, r.str, l.str_len) == 0;
            bool neg = strcmp(op, "!=") == 0 || strcmp(op, "<>") == 0;
            *out = mk_int(neg ? (eq ? 0 : 1) : (eq ? 1 : 0));
            return true;
        }

        /* ADR-0278 D1：任一操作数是浮点就走 binary64 路径；只有 + - * /
         * 可用，整数操作数在此提升。 */
        if (l.kind == LVAL_FLOAT || r.kind == LVAL_FLOAT) {
            double a, bv, res = 0;
            if (l.kind == LVAL_STR || r.kind == LVAL_STR) {
                return type_mismatch(ex, e->line, e->col,
                                     "cannot mix string and floating-point operands");
            }
            a = l.kind == LVAL_FLOAT ? l.f : (double)l.i;
            bv = r.kind == LVAL_FLOAT ? r.f : (double)r.i;
            switch (lang_float_binary(op, a, bv, &res)) {
            case LANG_FLOAT_OK:
                *out = mk_float(res);
                return true;
            case LANG_FLOAT_DIV_ZERO:
                return exec_fail(ex, e->line, e->col, "EX081",
                                 "division by zero in a floating-point constant expression");
            case LANG_FLOAT_NONFINITE:
                return exec_fail(ex, e->line, e->col, "EX081",
                                 "floating-point constant expression is not finite");
            default:
                return type_mismatch(ex, e->line, e->col,
                                     "floating-point operands require + - * /");
            }
        }

        /* 其余运算符（算术/位/移位/序比较）只接受整数。 */
        int64_t li = 0, ri = 0, res = 0;
        if (!expect_int(ex, &l, e->line, e->col, &li)) {
            return false;
        }
        if (!expect_int(ex, &r, e->line, e->col, &ri)) {
            return false;
        }
        if (!lang_eval_binary(ex->file, e->line, e->col, op, li, ri, &res)) {
            return false;
        }
        *out = mk_int(res);
        return true;
    }
    default:
        return exec_fail(ex, e->line, e->col, "EX022", "unsupported expression");
    }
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
                                   LVal *out) {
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
    *out = mk_int(hit ? 1 : 0);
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

static bool eval_query_builtin(Exec *ex, const LangExpr *e, Scope *scope, QueryKind k, LVal *out) {
    LangTok *sub = NULL;
    size_t sn = 0;
    int64_t res = 0;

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
        res = single_ident && !lang_is_register(name) ? 1 : 0;
        break;
    case QUERY_OP_SIZE:
        /* ADR-0250 D1: operand width in bits (RegDef.width is bytes); 0 for
         * non-registers and widthless special registers. */
        res = (int64_t)lang_reg_width(name) * 8;
        break;
    case QUERY_REG_CLASS:
        res = lang_reg_class(name);
        break;
    case QUERY_REG_ID:
        res = lang_reg_id(name);
        break;
    case QUERY_IS_MNEMONIC:
        res = single_ident && lang_is_mnemonic(name) ? 1 : 0;
        break;
    case QUERY_IS_SEGREG:
        res = single_ident && lang_is_segment_register(name) ? 1 : 0;
        break;
    }
    lang_toklist_free(sub, sn);
    *out = mk_int(res);
    return true;
}

/* has_isa(name): the requested ISA key must exist in tools/cpus.dat and be
 * contained in the immutable baseline selected by the output format. Mid-file
 * `cpu` directives are intentionally invisible here (ADR-0250 D2 tier split). */
static bool eval_has_isa(Exec *ex, const LangExpr *e, LVal *out) {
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
    int fmt = ex->opt ? ex->opt->output.format : TATUM_FORMAT_BIN;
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
    *out = mk_int(cpu_feat_contains(have, d->feat) ? 1 : 0);
    return true;
}

/* ADR-0261 D3：纯编译期字符串内建（str/hex/strlen/substr）。 */
static bool eval_string_builtin(Exec *ex, const LangExpr *e, Scope *scope, LVal *out) {
    const char *name = e->u.call.name;
    LangExpr **a = e->u.call.args;
    size_t na = e->u.call.n_args;

    if (strcmp(name, "str") == 0) {
        LVal v;
        if (na != 1) {
            return exec_fail(ex, e->line, e->col, "EX024", "str() expects one argument");
        }
        if (!eval_expr(ex, a[0], scope, &v)) {
            return false;
        }
        if (v.kind == LVAL_STR) { /* 恒等：str(s) == s */
            *out = v;
            return true;
        }
        if (v.kind == LVAL_FLOAT) {
            /* ADR-0278 D1：浮点按规范十进制文本渲染（与替换口径一致）。 */
            char fbuf[40];
            size_t fn = lang_float_format(v.f, fbuf, sizeof fbuf);
            *out = mk_str(ex, fbuf, fn);
            return true;
        }
        char tmp[24];
        snprintf(tmp, sizeof tmp, "%lld", (long long)v.i);
        *out = mk_str(ex, tmp, strlen(tmp));
        return true;
    }
    if (strcmp(name, "hex") == 0) {
        LVal v;
        if (na != 1) {
            return exec_fail(ex, e->line, e->col, "EX024", "hex() expects one argument");
        }
        if (!eval_expr(ex, a[0], scope, &v)) {
            return false;
        }
        if (v.kind != LVAL_INT) {
            return type_mismatch(ex, e->line, e->col, "hex() expects an integer");
        }
        char tmp[24];
        snprintf(tmp, sizeof tmp, "%llx", (unsigned long long)v.i);
        *out = mk_str(ex, tmp, strlen(tmp));
        return true;
    }
    if (strcmp(name, "strlen") == 0) {
        LVal v;
        if (na != 1) {
            return exec_fail(ex, e->line, e->col, "EX024", "strlen() expects one argument");
        }
        if (!eval_expr(ex, a[0], scope, &v)) {
            return false;
        }
        if (v.kind != LVAL_STR) {
            return type_mismatch(ex, e->line, e->col, "strlen() expects a string");
        }
        *out = mk_int((int64_t)v.str_len);
        return true;
    }
    if (strcmp(name, "substr") == 0) {
        LVal s, sv, lv;
        if (na != 3) {
            return exec_fail(ex, e->line, e->col, "EX024", "substr() expects three arguments");
        }
        if (!eval_expr(ex, a[0], scope, &s) || !eval_expr(ex, a[1], scope, &sv) ||
            !eval_expr(ex, a[2], scope, &lv)) {
            return false;
        }
        if (s.kind != LVAL_STR) {
            return type_mismatch(ex, e->line, e->col, "substr() expects a string first argument");
        }
        if (sv.kind != LVAL_INT || lv.kind != LVAL_INT) {
            return type_mismatch(ex, e->line, e->col, "substr() expects integer start and length");
        }
        int64_t start = sv.i;
        int64_t len = lv.i;
        if (start < 0 || len < 0 || (uint64_t)start + (uint64_t)len > s.str_len) {
            return exec_fail(ex, e->line, e->col, "EX075",
                             "substr() start or length out of bounds");
        }
        *out = mk_str(ex, s.str + start, (size_t)len);
        return true;
    }
    return false;
}

/* ADR-0276 D2: sizeof(Name) returns the struct size in bytes. */
static bool eval_sizeof_builtin(Exec *ex, const LangExpr *e, LVal *out) {
    const LangStructInfo *info;

    if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
        return exec_fail(ex, e->line, e->col, "EX024", "sizeof() expects one identifier");
    }
    info = struct_find(ex, e->u.call.args[0]->u.text);
    if (!info) {
        return exec_fail(ex, e->line, e->col, "EX007", "undefined identifier '%s'",
                         e->u.call.args[0]->u.text);
    }
    *out = mk_int(info->size);
    return true;
}

static bool eval_special_form(Exec *ex, const LangExpr *e, Scope *scope, LVal *out) {
    const char *name = e->u.call.name;
    LangOperandClass want;
    QueryKind qk;

    if (strcmp(name, "sizeof") == 0) {
        return eval_sizeof_builtin(ex, e, out);
    }
    if (operand_pred_class(name, &want)) {
        return eval_operand_predicate(ex, e, scope, want, out);
    }
    if (query_kind(name, &qk)) {
        return eval_query_builtin(ex, e, scope, qk, out);
    }
    if (!strcmp(name, "has_isa")) {
        return eval_has_isa(ex, e, out);
    }
    if (!strcmp(name, "str") || !strcmp(name, "hex") || !strcmp(name, "strlen") ||
        !strcmp(name, "substr")) {
        return eval_string_builtin(ex, e, scope, out);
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
        *out = mk_int((b && b->val.kind == LVAL_INT) || find_expr(ex, arg) ? 1 : 0);
    } else {
        *out = mk_int(find_macro(ex, arg) ? 1 : 0);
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
        if (!lang_parse_expr_tokens_tatum(ex->file, p->defaults, p->n_defaults, &def_expr)) {
            return false;
        }
        arg = def_expr;
        owns_arg = true;
    }

    switch (p->cls) {
    case LANG_PARAM_VALUE: {
        LVal v;
        bool ok = eval_expr(ex, arg, caller, &v);
        if (owns_arg) {
            lang_expr_free((LangExpr *)arg);
        }
        if (!ok) {
            return false;
        }
        val = v;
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

static bool eval_call(Exec *ex, const LangExpr *e, Scope *scope, LVal *out) {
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
            !strcmp(name, "has_isa") || !strcmp(name, "str") || !strcmp(name, "hex") ||
            !strcmp(name, "strlen") || !strcmp(name, "substr") || !strcmp(name, "sizeof") ||
            operand_pred_class(name, &pred) || query_kind(name, &qk)) {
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
