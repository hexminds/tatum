/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 新语言执行器（lang_exec）单元测试。
 *
 * 经 lex -> parse -> exec -> IR 渲染走完整前端路径，覆盖作用域与重定义、
 * int64 表达式、#expr/#macro 展开、参数类别、#local 新鲜名、控制流、
 * 上限与错误诊断。普通汇编语句按记号序列渲染，记号之间为单个空格。 */

#include "test.h"

#include "diag.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

/* Last error captured for ADR-0243 diagnostic assertions. */
static char g_err_code[8];
static char g_err_msg[256];
static int g_err_line;
static int g_err_col;

/* 文本驻留池：整份单测共用一个，晚于记号/AST/IR 释放（ADR-0037）。 */
static LangPool *g_pool;

static void quiet_sink(void *user, int level, const char *code, const char *file, int line, int col,
                       const char *message) {
    (void)user;
    (void)file;
    if (level != DIAG_ERROR) {
        return;
    }
    snprintf(g_err_code, sizeof g_err_code, "%s", code ? code : "");
    snprintf(g_err_msg, sizeof g_err_msg, "%s", message ? message : "");
    g_err_line = line;
    g_err_col = col;
}

/* 执行源码并渲染 IR；失败时 out 仍处于已初始化状态。 */
static bool exec_src(const char *src, const TatumOptions *opt, SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec tv;
    LangModule mod;
    LangIr ir;
    bool ok;

    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, opt, g_pool, &ir);
    if (ok) {
        lang_ir_render(&ir, out);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static void exec_ok_opt(const char *src, const TatumOptions *opt, const char *want) {
    SBuf out;
    bool ok = exec_src(src, opt, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
    if (ok) {
        CHECK_STR(out.data ? out.data : "", want);
    }
    sbuf_free(&out);
}

static void exec_ok(const char *src, const char *want) {
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    exec_ok_opt(src, &opt, want);
}

static void exec_fail_opt(const char *src, const TatumOptions *opt) {
    SBuf out;
    bool ok = exec_src(src, opt, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() == 1);
    sbuf_free(&out);
}

static void exec_fail(const char *src) {
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    exec_fail_opt(src, &opt);
}

/* 断言恰好 n 条执行期错误（多错误恢复：一条失败语句只报一条）。 */
static void exec_fail_n(const char *src, int n) {
    TatumOptions opt;
    SBuf out;

    memset(&opt, 0, sizeof opt);
    CHECK(!exec_src(src, &opt, &out));
    CHECK(diag_error_count() == n);
    sbuf_free(&out);
}

/* Assert one execution diagnostic with exact code, message, and position. */
static void exec_fail_diag(const char *src, const char *code, int line, int col, const char *msg) {
    TatumOptions opt;
    SBuf out;

    memset(&opt, 0, sizeof opt);
    memset(g_err_code, 0, sizeof g_err_code);
    memset(g_err_msg, 0, sizeof g_err_msg);
    g_err_line = 0;
    g_err_col = 0;
    CHECK(!exec_src(src, &opt, &out));
    CHECK(diag_error_count() == 1);
    CHECK_STR(g_err_code, code);
    CHECK_I64(g_err_line, line);
    CHECK_I64(g_err_col, col);
    CHECK_STR(g_err_msg, msg);
    sbuf_free(&out);
}

/* 执行源码并保留 IR/AST 供 ADR-0242 展开链池断言使用（调用方释放）。 */
static bool exec_pool_ir(const char *src, LangModule *mod, LangIr *ir) {
    LangLexOptions lex_opt;
    LangTokVec tv;
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, mod)) {
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);
    lang_ir_init(ir);
    return lang_exec("<test>", mod, &opt, g_pool, ir);
}

/* ADR-0242 D1 / TC-386: 原生 #macro 调用记录结构化展开链池，
 * 嵌套语句共享最内层节点并通过 parent 还原外层调用。 */
static void run_expansion_pool_tests(void) {
    {
        LangModule mod;
        LangIr ir;
        const char *src = "#macro inner(v) {\n" /* 1 */
                          "    db v\n"          /* 2 */
                          "}\n"                 /* 3 */
                          "#macro outer(x) {\n" /* 4 */
                          "    inner(x)\n"      /* 5 */
                          "}\n"                 /* 6 */
                          "outer(0x42)\n";      /* 7 */
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 1);
            CHECK(ir.exp_pool.n == 2);
            if (ir.n == 1 && ir.exp_pool.n == 2) {
                const LangIrStmt *s = &ir.v[0];
                CHECK(s->exp_id > 0 && (size_t)s->exp_id <= ir.exp_pool.n);
                if (s->exp_id > 0 && (size_t)s->exp_id <= ir.exp_pool.n) {
                    const LangExpNode *in = &ir.exp_pool.v[s->exp_id - 1];
                    CHECK(in->name && strcmp(in->name, "inner") == 0);
                    CHECK(in->call_file && strcmp(in->call_file, "<test>") == 0);
                    CHECK(in->call_line == 5 && in->call_col == 5);
                    CHECK(in->def_file && strcmp(in->def_file, "<test>") == 0);
                    CHECK(in->def_line == 1 && in->def_col == 2);
                    CHECK(in->parent > 0 && (size_t)in->parent <= ir.exp_pool.n);
                    if (in->parent > 0 && (size_t)in->parent <= ir.exp_pool.n) {
                        const LangExpNode *out = &ir.exp_pool.v[in->parent - 1];
                        CHECK(out->name && strcmp(out->name, "outer") == 0);
                        CHECK(out->call_line == 7 && out->call_col == 1);
                        CHECK(out->def_line == 4 && out->def_col == 2);
                        CHECK(out->parent == 0);
                    }
                }
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
    {
        LangModule mod;
        LangIr ir;
        const char *src = "#macro emit(v) {\n" /* 1 */
                          "    db v\n"         /* 2 */
                          "}\n"                /* 3 */
                          "emit(1)\n"          /* 4 */
                          "emit(2)\n";         /* 5 */
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 2);
            CHECK(ir.exp_pool.n == 2);
            if (ir.n == 2 && ir.exp_pool.n == 2) {
                int id0 = ir.v[0].exp_id;
                int id1 = ir.v[1].exp_id;
                CHECK(id0 > 0 && id1 > 0 && id0 != id1);
                if (id0 > 0 && id1 > 0 && (size_t)id0 <= ir.exp_pool.n &&
                    (size_t)id1 <= ir.exp_pool.n) {
                    CHECK(ir.exp_pool.v[id0 - 1].call_line == 4);
                    CHECK(ir.exp_pool.v[id1 - 1].call_line == 5);
                }
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
    {
        /* #expr 调用不产出 IR 语句，也不进展开链池。 */
        LangModule mod;
        LangIr ir;
        const char *src = "#expr twice(v: value) = v * 2\n"
                          "#const x = twice(3)\n"
                          "db x\n";
        bool ok = exec_pool_ir(src, &mod, &ir);

        CHECK(ok);
        if (ok) {
            CHECK(ir.n == 1);
            CHECK(ir.exp_pool.n == 0);
            if (ir.n == 1) {
                CHECK(ir.v[0].exp_id == 0);
            }
            lang_ir_free(&ir);
            lang_module_free(&mod);
        }
    }
}

/* ADR-0243 D1-D3 / TC-387: operand parameter categories and predicates. */
static void run_operand_category_tests(void) {
    /* Positive binding: reg/mem/imm substitute the accepted raw token slice. */
    exec_ok("#macro load(dst: reg, src: mem, off: imm) {\n"
            "    mov dst, src\n"
            "    db off\n"
            "}\n"
            "load(rax, [rbp - 8], sym + 4)\n"
            "load(R15, es:[bx], $ - $$)\n"
            "load(rax, fs:[rsi], (1 << 2))\n",
            "mov rax , [ rbp - 8 ]\n"
            "db sym + 4\n"
            "mov R15 , es : [ bx ]\n"
            "db $ - $ $\n"
            "mov rax , fs : [ rsi ]\n"
            "db ( 1 << 2 )\n");

    /* Defaults are caller-scope tokens validated by the same classifier. */
    exec_ok("#macro defaults(dst: reg = rax, src: mem = [rbp], off: imm = 7) {\n"
            "    mov dst, src\n"
            "    db off\n"
            "}\n"
            "defaults()\n"
            "defaults(r15, fs:[rsi], 0x20 + 1)\n",
            "mov rax , [ rbp ]\n"
            "db 7\n"
            "mov r15 , fs : [ rsi ]\n"
            "db 0x20 + 1\n");

    /* Outer parameters forwarded to inner operand parameters are substituted
     * in the caller scope before classification (not classified as names). */
    exec_ok("#macro inner(r: reg, m: mem, i: imm) {\n"
            "    mov r, m\n"
            "    db i\n"
            "}\n"
            "#macro outer(a: reg, b: mem, c: imm) {\n"
            "    inner(a, b, c)\n"
            "}\n"
            "outer(rbx, [rsp + 8], sym - 1)\n",
            "mov rbx , [ rsp + 8 ]\n"
            "db sym - 1\n");

    /* Accepted operand bindings may be substituted more than once. */
    exec_ok("#macro twice(m: mem) {\n"
            "    mov rax, m\n"
            "    mov rbx, m\n"
            "}\n"
            "twice([rbp + 8])\n",
            "mov rax , [ rbp + 8 ]\n"
            "mov rbx , [ rbp + 8 ]\n");

    /* Shared classifier on literal and nested operand shapes. */
    exec_ok("#const a = is_reg(rax)\n"
            "#const b = is_reg(R15)\n"
            "#const c = is_reg(not_a_reg)\n"
            "#const d = is_mem([rbp - 8])\n"
            "#const e = is_mem(es:[bx])\n"
            "#const f = is_mem([rax + (1 << 2)])\n"
            "#const g = is_mem(rax)\n"
            "#const h = is_imm(17)\n"
            "#const i = is_imm(sym + 4)\n"
            "#const j = is_imm($ - $$)\n"
            "#const k = is_imm([rax])\n"
            "#const l = is_imm((1, 2))\n"
            "#const m = is_imm(es:rax)\n"
            "#const n = is_mem(fs:rax)\n"
            "#const o = is_reg((rax))\n"
            "db a, b, c, d, e, f, g, h, i, j, k, l, m, n, o\n",
            "db 1 , 1 , 0 , 1 , 1 , 1 , 0 , 1 , 1 , 1 , 0 , 0 , 0 , 0 , 0\n");

    /* Parameter bindings, #const/#var substitution, #if, and #expr bodies. */
    exec_ok("#macro classify(x: tokens, r: reg) {\n"
            "    #const q_reg = is_reg(x)\n"
            "    #const q_r = is_reg(r)\n"
            "    #const q_mem = is_mem(x)\n"
            "    #const q_imm = is_imm(x)\n"
            "    db q_reg, q_r, q_mem, q_imm\n"
            "}\n"
            "classify([rbp - 8], rax)\n"
            "#const five = 5\n"
            "#const five_imm = is_imm(five)\n"
            "#var v = 6\n"
            "#const v_imm = is_imm(v)\n"
            "#const nested = is_imm((five + 1))\n"
            "#if (is_mem([rax])) {\n"
            "    db 0xAA\n"
            "} #else {\n"
            "    db 0\n"
            "}\n"
            "#expr lit() = is_reg(rcx)\n"
            "#const expr_res = lit()\n"
            "db five_imm, v_imm, nested, expr_res\n",
            "db 0 , 1 , 1 , 0\n"
            "db 0xAA\n"
            "db 1 , 1 , 1 , 1\n");

    /* Default mismatch reports the category error at the call site. */
    exec_fail_diag("#macro bad(v: reg = [rax]) {\n"
                   "    db v\n"
                   "}\n"
                   "bad()\n",
                   "EX064", 4, 1, "parameter 'v' expects a register");
    exec_fail_diag("#macro bad(v: mem = rax) {\n"
                   "    db v\n"
                   "}\n"
                   "bad()\n",
                   "EX065", 4, 1, "parameter 'v' expects a memory operand");
    exec_fail_diag("#macro bad(v: imm = [rax]) {\n"
                   "    db v\n"
                   "}\n"
                   "bad()\n",
                   "EX066", 4, 1, "parameter 'v' expects an immediate operand");

    /* reg rejects memory and immediate operands. */
    exec_fail_diag("#macro need_reg(v: reg) {\n"
                   "    db v\n"
                   "}\n"
                   "need_reg([rbp - 8])\n",
                   "EX064", 4, 1, "parameter 'v' expects a register");
    exec_fail_diag("#macro need_reg(v: reg) {\n"
                   "    db v\n"
                   "}\n"
                   "need_reg(5)\n",
                   "EX064", 4, 1, "parameter 'v' expects a register");

    /* mem rejects registers, immediates, malformed segment prefixes, and
     * trailing tokens after the closing bracket. */
    exec_fail_diag("#macro need_mem(v: mem) {\n"
                   "    db v\n"
                   "}\n"
                   "need_mem(rax)\n",
                   "EX065", 4, 1, "parameter 'v' expects a memory operand");
    exec_fail_diag("#macro need_mem(v: mem) {\n"
                   "    db v\n"
                   "}\n"
                   "need_mem(5)\n",
                   "EX065", 4, 1, "parameter 'v' expects a memory operand");
    exec_fail_diag("#macro need_mem(v: mem) {\n"
                   "    db v\n"
                   "}\n"
                   "need_mem(es:rax)\n",
                   "EX065", 4, 1, "parameter 'v' expects a memory operand");
    exec_fail_diag("#macro need_mem(v: mem) {\n"
                   "    db v\n"
                   "}\n"
                   "need_mem([rax] + 1)\n",
                   "EX065", 4, 1, "parameter 'v' expects a memory operand");

    /* imm rejects registers, memory operands, segment prefixes, and commas
     * even inside parentheses. */
    exec_fail_diag("#macro need_imm(v: imm) {\n"
                   "    db v\n"
                   "}\n"
                   "need_imm([rax])\n",
                   "EX066", 4, 1, "parameter 'v' expects an immediate operand");
    exec_fail_diag("#macro need_imm(v: imm) {\n"
                   "    db v\n"
                   "}\n"
                   "need_imm(rax)\n",
                   "EX066", 4, 1, "parameter 'v' expects an immediate operand");
    exec_fail_diag("#macro need_imm(v: imm) {\n"
                   "    db v\n"
                   "}\n"
                   "need_imm(es:[bx])\n",
                   "EX066", 4, 1, "parameter 'v' expects an immediate operand");
    exec_fail_diag("#macro need_imm(v: imm) {\n"
                   "    db v\n"
                   "}\n"
                   "need_imm((1, 2))\n",
                   "EX066", 4, 1, "parameter 'v' expects an immediate operand");

    /* Predicate argument errors (EX067): empty or top-level comma. */
    exec_fail_diag("#const a = is_reg()\n", "EX067", 1, 12, "is_reg() expects one operand");
    exec_fail_diag("#const a = is_mem(1, 2)\n", "EX067", 1, 12, "is_mem() expects one operand");
    exec_fail_diag("#const a = is_imm(1, 2)\n", "EX067", 1, 12, "is_imm() expects one operand");

    /* A variadic tokens binding introduces a top-level comma into a
     * predicate; the error is attributed to the predicate call inside the
     * macro body and carries the call-site EX015 note. */
    exec_fail_diag("#macro check(xs...) {\n"
                   "    #const c = is_reg(xs)\n"
                   "    db c\n"
                   "}\n"
                   "check(1, 2)\n",
                   "EX067", 2, 16, "is_reg() expects one operand");

    /* A value-class #expr parameter is evaluated to an integer, so predicates
     * see a number token; it remains valid inside #expr bodies. */
    exec_ok("#expr isfive(v: value) = is_imm(v)\n"
            "#const x = isfive(5)\n"
            "db x\n",
            "db 1\n");

    /* A tokens-class #expr parameter remains an expression value (LVAL_EXPR),
     * not raw tokens: applying a predicate to it follows existing EX032. */
    exec_fail_diag("#expr pred_param(v: tokens) = is_imm(v)\n"
                   "#const x = pred_param(5)\n",
                   "EX032", 1, 38, "'v' cannot be substituted as tokens");
}

/* TC-419: the vocabulary leaf module keeps the same macro-argument
 * classification and name predicates for registers, segment registers and
 * mnemonics (including source-level alias mnemonics). */
static void run_vocab_boundary_tests(void) {
    exec_ok("#macro cls(x: tokens) {\n"
            "    #const r = is_reg(x)\n"
            "    #const m = is_mem(x)\n"
            "    #const i = is_imm(x)\n"
            "    db r, m, i\n"
            "}\n"
            "cls(rax)\n"
            "cls(fs:[bx])\n"
            "cls(vfmadd312ps)\n",
            "db 1 , 0 , 0\n"
            "db 0 , 1 , 0\n"
            "db 0 , 0 , 1\n");

    exec_ok("#const a = is_reg(movsxb)\n"
            "#const b = is_mnemonic(movsxb)\n"
            "#const c = is_segment_register(fs)\n"
            "#const d = is_segment_register(rax)\n"
            "db a, b, c, d\n",
            "db 0 , 1 , 1 , 0\n");
}

/* TC-400 / ADR-0250 D1: Tier A expansion-time introspection builtins.
 * Expected values come from tools/regs.dat (width/code/flags), tools/cpus.dat
 * feature keys, and ADR-0080 D2 call-site semantics for source position. */
static void run_tier_a_introspection_tests(void) {
    /* is_label is a shape predicate: a forward label is still a label. */
    exec_ok("#const a = is_label(foo)\n"
            "#const b = is_label(rax)\n"
            "#const c = is_label([rax])\n"
            "#const d = is_label(17)\n"
            "#const e = is_label(Foo)\n"
            "db a, b, c, d, e\n",
            "db 1 , 0 , 0 , 0 , 1\n");

    /* op_size returns the operand width in bits (RegDef.width * 8); 0 means
     * not applicable, including table entries with width 0 (k/mmx) and x87
     * st(i), which is parsed locally and is not in the generated table. */
    exec_ok("#const a = op_size(rax)\n"
            "#const b = op_size(eax)\n"
            "#const c = op_size(ax)\n"
            "#const d = op_size(al)\n"
            "#const e = op_size(xmm0)\n"
            "#const f = op_size(ymm0)\n"
            "#const g = op_size(zmm0)\n"
            "#const h = op_size(k1)\n"
            "#const i = op_size([rax])\n"
            "#const j = op_size(17)\n"
            "dw a, b, c, d, e, f, g, h, i, j\n",
            "dw 64 , 32 , 16 , 8 , 128 , 256 , 512 , 0 , 0 , 0\n");

    /* reg_class: 1 GPR, 2 vector, 3 x87/MMX, 4 mask, 5 segment,
     * 6 control/debug/test/tile, 0 other. */
    exec_ok("#const a = reg_class(rax)\n"
            "#const b = reg_class(xmm0)\n"
            "#const c = reg_class(mm0)\n"
            "#const d = reg_class(k1)\n"
            "#const e = reg_class(es)\n"
            "#const f = reg_class(cr0)\n"
            "#const g = reg_class(17)\n"
            "db a, b, c, d, e, f, g\n",
            "db 1 , 2 , 3 , 4 , 5 , 6 , 0\n");

    /* reg_id is stable across widths of the same register; class and high8
     * discriminators keep unrelated registers distinct. */
    exec_ok("#const a = reg_id(rax) == reg_id(eax)\n"
            "#const b = reg_id(rax) == reg_id(xmm0)\n"
            "#const c = reg_id(al) == reg_id(ah)\n"
            "#const d = reg_id([rax])\n"
            "#const e = reg_id(not_a_reg)\n"
            "db a, b, c, d, e\n",
            "db 1 , 0 , 0 , 0 , 0\n");

    /* is_mnemonic is a pure name-shape predicate over the shared ISA table:
     * one identifier naming a mnemonic, case-insensitive, no capability check,
     * no diagnostic. Non-identifiers (memory, number) yield 0. */
    exec_ok("#const a = is_mnemonic(mov)\n"
            "#const b = is_mnemonic(MOV)\n"
            "#const c = is_mnemonic(nop)\n"
            "#const d = is_mnemonic(rax)\n"
            "#const e = is_mnemonic(not_a_mnemonic)\n"
            "#const f = is_mnemonic([rax])\n"
            "#const g = is_mnemonic(17)\n"
            "db a, b, c, d, e, f, g\n",
            "db 1 , 1 , 1 , 0 , 0 , 0 , 0\n");

    /* is_segment_register mirrors the highlighter's segment-register predicate:
     * one identifier naming a segment register (RegDef.sreg). */
    exec_ok("#const a = is_segment_register(es)\n"
            "#const b = is_segment_register(GS)\n"
            "#const c = is_segment_register(cs)\n"
            "#const d = is_segment_register(rax)\n"
            "#const e = is_segment_register(mov)\n"
            "#const f = is_segment_register(17)\n"
            "#const g = is_segment_register([rax])\n"
            "db a, b, c, d, e, f, g\n",
            "db 1 , 1 , 1 , 0 , 0 , 0 , 0\n");

    /* __LINE__ uses the call site, not the macro definition site. It is an
     * expression builtin (ADR-0250 D1), so it is read in a #const body. */
    exec_ok("#macro here() {\n"
            "    #const here_line = __LINE__\n"
            "    db here_line\n"
            "}\n"
            "here()\n",
            "db 5\n");

    /* Immutable string constants are observable in #if comparisons. */
    exec_ok("#if (__FILE__ == \"<test>\") {\n"
            "    db 1\n"
            "} #else {\n"
            "    db 0\n"
            "}\n",
            "db 1\n");
    exec_ok("#if (__ARCH__ == \"x86\" && __ENDIAN__ == \"little\") {\n"
            "    db 1\n"
            "} #else {\n"
            "    db 0\n"
            "}\n",
            "db 1\n");
    exec_ok("#if (__ABI__ == \"baremetal\") {\n"
            "    db 1\n"
            "} #else {\n"
            "    db 0\n"
            "}\n",
            "db 1\n");

    /* __ABI__ and has_isa are derived from the immutable format baseline. */
    {
        TatumOptions opt;

        memset(&opt, 0, sizeof opt);
        opt.output.format = TATUM_FORMAT_WIN64;
        exec_ok_opt("#if (__ABI__ == \"win64\") {\n"
                    "    db 1\n"
                    "} #else {\n"
                    "    db 0\n"
                    "}\n",
                    &opt, "db 1\n");
        exec_ok_opt("#const a = has_isa(\"sse2\")\n"
                    "#const b = has_isa(\"avx2\")\n"
                    "db a, b\n",
                    &opt, "db 1 , 0\n");
    }
    exec_ok("#const a = has_isa(\"sse2\")\n"
            "db a\n",
            "db 0\n");

    /* Tier A builtins compose with typed macro parameters. Query calls are
     * compile-time expressions, so they are read through #const bindings. */
    exec_ok("#macro emit(r: reg) {\n"
            "    #const sz = op_size(r)\n"
            "    #const cls = reg_class(r)\n"
            "    dw sz, cls\n"
            "}\n"
            "emit(eax)\n"
            "emit(xmm0)\n",
            "dw 32 , 1\n"
            "dw 128 , 2\n");

    /* Arity errors reuse EX067 from ADR-0243. */
    exec_fail_diag("#const a = op_size()\n", "EX067", 1, 12, "op_size() expects one operand");
    exec_fail_diag("#const a = reg_class(rax, rbx)\n", "EX067", 1, 12,
                   "reg_class() expects one operand");
    exec_fail_diag("#const a = is_mnemonic()\n", "EX067", 1, 12,
                   "is_mnemonic() expects one operand");
    exec_fail_diag("#const a = is_segment_register(es, gs)\n", "EX067", 1, 12,
                   "is_segment_register() expects one operand");
    exec_fail_diag("#const a = has_isa()\n", "EX024", 1, 12,
                   "has_isa() expects one string literal");
    exec_fail_diag("#const a = has_isa(\"avx2\", \"sse2\")\n", "EX024", 1, 12,
                   "has_isa() expects one string literal");

    /* An unknown ISA key is rejected at expansion time. */
    exec_fail("#const a = has_isa(\"not_a_feature\")\n");

    /* Tier B/C names cannot steer an expansion-time conditional (ADR-0250 D2/D3). */
    exec_fail_diag("#if (__BITS__ == 64) {\n"
                   "    db 1\n"
                   "} #else {\n"
                   "    db 0\n"
                   "}\n",
                   "EX069", 1, 6, "builtin requires assembly context");

    /* TC-401: the Tier B/C names (ADR-0250 D2/D3) are rejected in
     * expansion-time expressions as well. */
    exec_fail_diag("#if (__SECTION__ == 1) {\n"
                   "    db 1\n"
                   "}\n",
                   "EX069", 1, 6, "builtin requires assembly context");
    exec_fail_diag("#const a = cpu_has(\"avx2\")\n", "EX069", 1, 12,
                   "builtin requires assembly context");
    exec_fail_diag("#const a = sym_kind(x)\n", "EX069", 1, 12, "builtin requires assembly context");
    exec_fail_diag("#const a = section_of(x)\n", "EX069", 1, 12,
                   "builtin requires assembly context");
    exec_fail_diag("#const a = sym_type(x)\n", "EX069", 1, 12, "builtin requires assembly context");
    exec_fail_diag("#const a = sym_bind(x)\n", "EX069", 1, 12, "builtin requires assembly context");
    exec_fail_diag("#const a = sym_vis(x)\n", "EX069", 1, 12, "builtin requires assembly context");
    exec_fail_diag("#const a = sym_global(x)\n", "EX069", 1, 12,
                   "builtin requires assembly context");
    exec_fail_diag("#const a = __SECTION_FLAGS__\n", "EX069", 1, 12,
                   "builtin requires assembly context");
    exec_fail_diag("#const a = __SECTION_ALIGN__\n", "EX069", 1, 12,
                   "builtin requires assembly context");
    exec_fail_diag("#const a = __CPU__\n", "EX069", 1, 12, "builtin requires assembly context");
}

/* P27-M5 / TC-388: IR 语句硬上限。把 max_stmts 调小后，第 3 条语句被丢弃
 * 并只报一条 EX068（位置为溢出语句的源坐标），exec 随即以失败结束。 */
static void run_statement_cap_tests(void) {
    LangLexOptions lex_opt;
    LangTokVec tv;
    LangModule mod;
    LangIr ir;
    TatumOptions opt;

    memset(&opt, 0, sizeof opt);
    memset(g_err_code, 0, sizeof g_err_code);
    memset(g_err_msg, 0, sizeof g_err_msg);
    g_err_line = 0;
    g_err_col = 0;

    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    CHECK(lang_lex("<test>", "nop\nnop\nnop\n", &lex_opt, g_pool, &tv));
    CHECK(lang_parse("<test>", &tv, &mod));
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ir.max_stmts = 2;
    CHECK(!lang_exec("<test>", &mod, &opt, g_pool, &ir));
    CHECK(ir.overflow);
    CHECK(ir.n == 2);
    CHECK(diag_error_count() == 1);
    CHECK_STR(g_err_code, "EX068");
    CHECK_I64(g_err_line, 3);
    CHECK_I64(g_err_col, 1);

    lang_ir_free(&ir);
    lang_module_free(&mod);
}

/* ADR-0261 D2/D3：编译期字符串（LVAL_STR）值、运算符、内建函数与错误路径。 */
static void run_comptime_string_tests(void) {
    /* 双引号串是编译期字符串值，可参与替换输出。 */
    exec_ok("#const x = \"abc\"\n", "");
    exec_ok("#const x = \"abc\"\ndb x, 0\n", "db \"abc\" , 0\n");

    /* `+` 拼接、`==`/`!=`/`=`/`<>` 字节比较。 */
    exec_ok("#const a = \"foo\" + \"bar\"\ndb a\n", "db \"foobar\"\n");
    exec_ok("#const a = \"abc\" == \"abc\"\ndb a\n", "db 1\n");
    exec_ok("#const a = \"abc\" != \"abc\"\ndb a\n", "db 0\n");
    exec_ok("#const a = \"abc\" = \"abc\"\ndb a\n", "db 1\n");
    exec_ok("#const a = \"abc\" <> \"abd\"\ndb a\n", "db 1\n");

    /* 字符串内建函数：str/hex/strlen/substr。 */
    exec_ok("#const a = str(42)\ndb a\n", "db \"42\"\n");
    exec_ok("#const a = str(-1)\ndb a\n", "db \"-1\"\n");
    exec_ok("#const a = str(\"x\")\ndb a\n", "db \"x\"\n");
    exec_ok("#const a = hex(255)\ndb a\n", "db \"ff\"\n");
    exec_ok("#const a = hex(16)\ndb a\n", "db \"10\"\n");
    exec_ok("#const a = strlen(\"hello\")\ndb a\n", "db 5\n");
    exec_ok("#const a = substr(\"hello\", 1, 3)\ndb a\n", "db \"ell\"\n");
    exec_ok("#const a = substr(\"hello\", 0, 5)\ndb a\n", "db \"hello\"\n");

    /* 字符串内建返回的整数可继续参与整数运算。 */
    exec_ok("#const a = strlen(\"hello\") * 2\ndb a\n", "db 10\n");

    /* introspect_string 常量返回字符串值。 */
    exec_ok("#const a = __ARCH__\ndb a\n", "db \"x86\"\n");
    exec_ok("#const a = __ENDIAN__\ndb a\n", "db \"little\"\n");

    /* 拼接结果仍是字符串，可继续参与替换。 */
    exec_ok("#const V = str(1) + \".\" + str(2)\ndb V, 0\n", "db \"1.2\" , 0\n");

    /* ---- 错误路径 ---- */

    /* 字符串用于整数上下文（#if 条件）报 EX074。 */
    exec_fail_diag("#if (\"abc\") {\n    db 0\n}\n", "EX074", 1, 6,
                   "compile-time string used where an integer is required");
    /* 字符串参与算术报 EX074（`-` 仅接受整数）。 */
    exec_fail_diag("#const x = \"abc\" - 1\n", "EX074", 1, 18,
                   "compile-time string used where an integer is required");
    /* 字符串序比较报 EX074。 */
    exec_fail_diag("#const x = \"abc\" < \"abd\"\n", "EX074", 1, 18,
                   "compile-time string used where an integer is required");
    /* 整数与字符串混用拼接/比较报 EX074。 */
    exec_fail_diag("#const x = \"a\" + 1\n", "EX074", 1, 16,
                   "compile-time type mismatch: cannot concatenate integer and string");
    exec_fail_diag("#const x = \"a\" == 1\n", "EX074", 1, 16,
                   "compile-time type mismatch: cannot compare integer and string");
    /* 内建函数实参类型错误报 EX074。 */
    exec_fail_diag("#const x = strlen(5)\n", "EX074", 1, 12,
                   "compile-time type mismatch: strlen() expects a string");
    exec_fail_diag("#const x = hex(\"a\")\n", "EX074", 1, 12,
                   "compile-time type mismatch: hex() expects an integer");
    /* substr 越界报 EX075。 */
    exec_fail_diag("#const x = substr(\"abc\", 0, 4)\n", "EX075", 1, 12,
                   "substr() start or length out of bounds");
    exec_fail_diag("#const x = substr(\"abc\", -1, 1)\n", "EX075", 1, 12,
                   "substr() start or length out of bounds");
    /* 循环范围只接受整数。 */
    exec_fail("#repeat (\"x\") {\n    db 0\n}\n");
}

/* ADR-0278 D1：宏层浮点常量表达式（binary64，tatum 方言）。 */
static void run_float_const_tests(void) {
    /* 字面量绑定为浮点值；替换时渲染成可回读的十进制字面量。 */
    exec_ok("#const x = 1.5\n", "");
    exec_ok("#const x = 1.5\ndb x\n", "db 1.5\n");
    /* 四则运算按 binary64 逐步求值（每个中间值存进 double）。 */
    exec_ok("#const x = 1.5 + 2.5\ndb x\n", "db 4.0\n");
    exec_ok("#const x = 1.5 - 0.5\ndb x\n", "db 1.0\n");
    exec_ok("#const x = 2 * 1.5\ndb x\n", "db 3.0\n");
    exec_ok("#const x = 1.0 / 4.0\ndb x\n", "db 0.25\n");
    /* 17 位有效数字保证 round-trip（0.1 的 binary64 精确值是 ...001）。 */
    exec_ok("#const x = 1.0 / 3.0\ndb x\n", "db 0.33333333333333331\n");
    exec_ok("#const x = 1e20\ndb x\n", "db 1e+20\n");
    /* 一元符号：负值拆成 '-' 记号 + 正字面量（与词法一致），-0.0 保号。 */
    exec_ok("#const x = -(1.5)\ndb x\n", "db - 1.5\n");
    exec_ok("#const x = -0.0\ndb x\n", "db - 0.0\n");
    /* 整数操作数在混用时提升为 binary64。 */
    exec_ok("#const x = 1.5\n#const y = x + 1\ndb y\n", "db 2.5\n");
    exec_ok("#const x = 3 * 1.5\ndb x\n", "db 4.5\n");
    /* #var 可绑定浮点并重新赋值。 */
    exec_ok("#var x = 1.5\nx = x * 2\ndb x\n", "db 3.0\n");
    /* 宏实参替换成浮点字面量后按普通记号输出。 */
    exec_ok("#macro d(v) {\n    dq v\n}\n#const PI = 1.5\nd(2 * PI)\n", "dq 2 * 1.5\n");
    /* str() 渲染规范十进制文本。 */
    exec_ok("#const s = str(1.5)\ndb s\n", "db \"1.5\"\n");

    /* ---- 错误路径 ---- */

    /* 浮点值用在只能求整数的地方报 EX019（文案从 literal 改为 value）。 */
    exec_fail_diag("#const x = 1.5\n#if (x)\n{\n    db 0\n}\n", "EX019", 2, 6,
                   "floating-point value is only allowed in data initializers");
    exec_fail_diag("#repeat (1.5) {\n    db 0\n}\n", "EX019", 1, 10,
                   "floating-point value is only allowed in data initializers");
    /* 除零与非有限结果报 EX081。 */
    exec_fail_diag("#const x = 1.0 / 0.0\n", "EX081", 1, 16,
                   "division by zero in a floating-point constant expression");
    exec_fail_diag("#const x = 1e999\n", "EX081", 1, 12,
                   "floating-point constant expression is not finite");
    exec_fail_diag("#const x = 1e308 * 1e308\n", "EX081", 1, 18,
                   "floating-point constant expression is not finite");
    /* 浮点不支持的运算符（比较/取模/逻辑/按位）报 EX074。 */
    exec_fail_diag("#const x = 1.5 % 2\n", "EX074", 1, 16,
                   "compile-time type mismatch: floating-point operands require + - * /");
    exec_fail_diag("#const x = 1.5 > 1\n", "EX074", 1, 16,
                   "compile-time type mismatch: floating-point operands require + - * /");
    exec_fail_diag("#const x = 1.5\n#const y = x == 1\n", "EX074", 2, 14,
                   "compile-time type mismatch: floating-point operands require + - * /");
    exec_fail_diag("#const x = 1.5\n#const y = ~x\n", "EX074", 2, 12,
                   "compile-time type mismatch: floating-point operands require + - * /");
    exec_fail_diag("#const x = 1.5 && 1\n", "EX074", 1, 16,
                   "compile-time type mismatch: floating-point operands require + - * /");
    /* 内建函数实参类型错误：hex() 只接受整数。 */
    exec_fail_diag("#const x = hex(1.5)\n", "EX074", 1, 12,
                   "compile-time type mismatch: hex() expects an integer");
}

/* TC-502: compact and asymmetric #for range spelling (0..n, n..m, 0 ..n). */
static void run_compact_range_tests(void) {
    /* Compact right endpoint identifier. */
    exec_ok("#const n = 3\n#for (i in 0..n) {\n    db i\n}\n", "db 0\ndb 1\ndb 2\n");
    /* Both endpoints identifiers, no spaces. */
    exec_ok("#const a = 1\n#const b = 4\n#for (i in a..b) {\n    db i\n}\n", "db 1\ndb 2\ndb 3\n");
    /* Left endpoint is parenthesized expression. */
    exec_ok("#const a = 1\n#const n = 4\n#for (i in (a+1)..n) {\n    db i\n}\n", "db 2\ndb 3\n");
    /* Parenthesized range endpoint. */
    exec_ok("#const n = 2\n#for (i in 0..(n)) {\n    db i\n}\n", "db 0\ndb 1\n");
    /* Asymmetric spacing: space before .., none after. */
    exec_ok("#const n = 3\n#for (i in 0 ..n) {\n    db i\n}\n", "db 0\ndb 1\ndb 2\n");
    /* Asymmetric spacing with trailing arithmetic expression. */
    exec_ok("#const n = 2\n#for (i in 0 ..n+1) {\n    db i\n}\n", "db 0\ndb 1\ndb 2\n");
    /* Existing symmetric and right-spaced spellings remain valid. */
    exec_ok("#const n = 2\n#for (i in 0 .. n) {\n    db i\n}\n", "db 0\ndb 1\n");
    exec_ok("#const n = 2\n#for (i in 0.. n) {\n    db i\n}\n", "db 0\ndb 1\n");
    /* Compact range inside a macro using hygienic #ident (..@N.name unaffected). */
    exec_ok(
        "#macro m(n: value) {\n    #for (i in 0..n) {\n        dq #ident(e, i)\n    }\n}\nm(2)\n",
        "dq ..@1.e0\ndq ..@1.e1\n");
}

/* ADR-0261 D1：#ident / #sym 标识符合成、卫生命名空间与错误路径。 */
static void run_ident_sym_tests(void) {
    /* #ident 合成卫生名 ..@<展开序号>.<部件>。 */
    exec_ok("#macro m() {\n    dq #ident(entry, 0)\n}\nm()\n", "dq ..@1.entry0\n");
    /* 同一次展开内部件相同得到同名；不同展开得到不同名。 */
    exec_ok("#macro m() {\n    dq #ident(e, 0)\n    dq #ident(e, 0)\n}\nm()\n",
            "dq ..@1.e0\ndq ..@1.e0\n");
    exec_ok("#macro m() {\n    dq #ident(e, 0)\n}\nm()\nm()\n", "dq ..@1.e0\ndq ..@2.e0\n");
    /* #for 循环变量可作部件：序号按宏展开计，不按迭代计。 */
    exec_ok("#macro m() {\n    #for (i in 0 .. 2) {\n        dq #ident(e, i)\n    }\n}\nm()\n",
            "dq ..@1.e0\ndq ..@1.e1\n");
    /* #sym 合成公开名，无前缀。 */
    exec_ok("#macro m() {\n    dq #sym(b, 1)\n}\nm()\n", "dq b1\n");
    exec_ok("#macro m() {\n    #sym(b, 1):\n        ret\n}\nm()\n", "b1 :\nret\n");
    /* #sym 允许出现在顶层（#ident 不允许）。 */
    exec_ok("#sym(b, 1):\n    ret\n", "b1 :\nret\n");

    /* ---- 错误路径 ---- */

    /* #ident 用在 #macro 体之外报 EX072。 */
    exec_fail_diag("dq #ident(a)\n", "EX072", 1, 4,
                   "'#ident' is only allowed inside a '#macro' body");
    /* 空实参列表报 EX073。 */
    exec_fail_diag("#macro m() {\n    dq #ident()\n}\nm()\n", "EX073", 2, 8,
                   "'#ident' requires at least one argument");
    /* 首部件非标识符报 EX073。 */
    exec_fail_diag("#macro m() {\n    dq #ident(1, 2)\n}\nm()\n", "EX073", 2, 8,
                   "first argument of '#ident' must be an identifier");
    /* 部件既非标识符也非非负整数报 EX073。 */
    exec_fail_diag("#macro m() {\n    dq #ident(a, \"b\")\n}\nm()\n", "EX073", 2, 8,
                   "argument 2 of '#ident' must be a single identifier or non-negative integer");
    /* 尾逗号报 EX073。 */
    exec_fail_diag("#macro m() {\n    dq #ident(a,)\n}\nm()\n", "EX073", 2, 8,
                   "trailing comma in '#ident'");
    /* 负整数不是合法部件报 EX073。 */
    exec_fail_diag("#macro m() {\n    dq #ident(a, -1)\n}\nm()\n", "EX073", 2, 8,
                   "argument 2 of '#ident' must be a single identifier or non-negative integer");
    /* #sym 的实参同样受校验。 */
    exec_fail_diag("#macro m() {\n    dq #sym(a,)\n}\nm()\n", "EX073", 2, 8,
                   "trailing comma in '#sym'");
    /* 合成名超过 255 字节报 EX076。 */
    {
        char part[301];
        char src[512];

        memset(part, 'x', 300);
        part[300] = '\0';
        snprintf(src, sizeof src, "#macro m() {\n    dq #ident(%s)\n}\nm()\n", part);
        exec_fail_diag(src, "EX076", 2, 8, "synthesized identifier exceeds 255 bytes");
    }
}

/* ADR-0276 D2 / TC-458: native #struct compile-time layout and flattened constants. */
static void run_struct_tests(void) {
    /* Natural alignment: fields sit at multiples of their alignment; flattened constants are field
     * offsets. */
    exec_ok("#struct Point { x: dword, y: dword }\n"
            "db Point.x\n"
            "db Point.y\n"
            "db Point.__size__\n"
            "db Point.__align__\n",
            "db 0\n"
            "db 4\n"
            "db 8\n"
            "db 4\n");

    /* Mixed widths: word is 2-byte aligned and lands at offset 2. */
    exec_ok("#struct M { a: byte, b: word, c: dword }\n"
            "db M.a\n"
            "db M.b\n"
            "db M.c\n"
            "db M.__size__\n"
            "db M.__align__\n",
            "db 0\n"
            "db 2\n"
            "db 4\n"
            "db 8\n"
            "db 4\n");

    /* packed: no inter-field padding and struct alignment becomes 1. */
    exec_ok("#struct packed P { a: byte, b: dword, c: byte }\n"
            "db P.a\n"
            "db P.b\n"
            "db P.c\n"
            "db P.__size__\n"
            "db P.__align__\n",
            "db 0\n"
            "db 1\n"
            "db 5\n"
            "db 6\n"
            "db 1\n");

    /* align(N) raises struct alignment: field offsets stay, size rounds up to a multiple of N. */
    exec_ok("#struct align(16) A { x: byte }\n"
            "db A.x\n"
            "db A.__size__\n"
            "db A.__align__\n",
            "db 0\n"
            "db 16\n"
            "db 16\n");

    /* When align(N) is below natural alignment, alignment is max(N, natural alignment). */
    exec_ok("#struct align(2) B { x: dword }\n"
            "db B.__size__\n"
            "db B.__align__\n",
            "db 4\n"
            "db 4\n");

    /* The align(N) argument is a compile-time expression. */
    exec_ok("#const eight = 8\n"
            "#struct align(eight) C { x: dword }\n"
            "db C.__size__\n"
            "db C.__align__\n",
            "db 8\n"
            "db 8\n");

    /* Modifier order is free: align first and packed second also works. */
    exec_ok("#struct align(4) packed D { a: byte, b: dword }\n"
            "db D.a\n"
            "db D.b\n"
            "db D.__size__\n"
            "db D.__align__\n",
            "db 0\n"
            "db 1\n"
            "db 8\n"
            "db 4\n");

    /* tword is 10 bytes and oword is 16 bytes; each aligns to its own width. */
    exec_ok("#struct T { a: tword, b: byte }\n"
            "db T.a\n"
            "db T.b\n"
            "db T.__size__\n"
            "db T.__align__\n",
            "db 0\n"
            "db 10\n"
            "db 20\n"
            "db 10\n");
    exec_ok("#struct O { a: oword, b: byte }\n"
            "db O.a\n"
            "db O.b\n"
            "db O.__size__\n"
            "db O.__align__\n",
            "db 0\n"
            "db 16\n"
            "db 32\n"
            "db 16\n");

    /* Nested struct: full paths are measured relative to the outermost struct's start. */
    exec_ok("#struct Inner { a: byte, b: word }\n"
            "#struct Outer { p: Inner, c: dword }\n"
            "db Outer.p.Inner.a\n"
            "db Outer.p.Inner.b\n"
            "db Outer.c\n"
            "db Outer.__size__\n",
            "db 0\n"
            "db 2\n"
            "db 4\n"
            "db 8\n");

    /* A nested struct's own fields also flatten into offset constants. */
    exec_ok("#struct Inner2 { a: byte }\n"
            "#struct Outer2 { p: Inner2 }\n"
            "db Inner2.a\n"
            "db Outer2.p\n",
            "db 0\n"
            "db 0\n");

    /* sizeof(Name) equals Name.__size__ and also works in operand position. */
    exec_ok("#struct S { x: dword, y: dword }\n"
            "db sizeof(S)\n"
            "db S.__size__\n",
            "db 8\n"
            "db 8\n");

    /* Flattened constants can be used in #const and #if. */
    exec_ok("#struct T2 { x: dword, y: dword }\n"
            "#const off = T2.y\n"
            "#const sz = sizeof(T2)\n"
            "#if (off == 4 && sz == 8) {\n"
            "    db 1\n"
            "} #else {\n"
            "    db 0\n"
            "}\n",
            "db 1\n");

    /* A struct may be named packed or align (not a modifier when '{' follows directly). */
    exec_ok("#struct packed { x: byte }\n"
            "db packed.x\n",
            "db 0\n");

    /* The field list may span multiple lines. */
    exec_ok("#struct Multi {\n"
            "    a: byte,\n"
            "    b: word\n"
            "}\n"
            "db Multi.b\n",
            "db 2\n");

    /* A trailing comma is allowed. */
    exec_ok("#struct Trail { a: byte, }\n"
            "db Trail.a\n",
            "db 0\n");

    /* ---- Error paths ---- */

    /* Unknown field type reports EX077. */
    exec_fail_diag("#struct P { x: nosuch }\n", "EX077", 1, 2, "unknown field type 'nosuch'");
    /* Referencing a not-yet-defined struct also reports EX077. */
    exec_fail_diag("#struct P { x: Q }\n", "EX077", 1, 2, "unknown field type 'Q'");
    /* Duplicate field name reports EX078. */
    exec_fail_diag("#struct P { x: byte, x: word }\n", "EX078", 1, 2,
                   "duplicate field 'x' in struct 'P'");
    /* Self-reference reports EX079. */
    exec_fail_diag("#struct P { x: P }\n", "EX079", 1, 2, "struct 'P' contains itself");
    /* An alignment that is not a positive power of two reports EX080. */
    exec_fail_diag("#struct align(3) P { x: byte }\n", "EX080", 1, 2,
                   "alignment 3 is not a positive power of two");
    exec_fail_diag("#struct align(0) P { x: byte }\n", "EX080", 1, 2,
                   "alignment 0 is not a positive power of two");
    /* Redefinition of a struct with the same name reports EX016. */
    exec_fail_diag("#struct P { x: byte }\n#struct P { y: byte }\n", "EX016", 2, 2,
                   "redefinition of 'P'");
    /* A duplicate modifier is a syntax error. */
    exec_fail_diag("#struct packed packed P { x: byte }\n", "PA004", 1, 16,
                   "duplicate 'packed' modifier");
    /* A qualified name without a matching constant reports EX007. */
    exec_fail_diag("#const a = Nope.field\n", "EX007", 1, 12, "undefined identifier 'Nope.field'");
    /* sizeof with a non-identifier argument reports EX024. */
    exec_fail_diag("#const a = sizeof(1 + 2)\n", "EX024", 1, 12, "sizeof() expects one identifier");
    /* sizeof with an undefined struct name reports EX007. */
    exec_fail_diag("#const a = sizeof(Nope)\n", "EX007", 1, 12, "undefined identifier 'Nope'");

    /* A dotted qualified name that misses the scope falls back to per-token
     * substitution: a macro parameter followed by `.name` expands identically
     * to before qualified names existed (compatibility regression, TC-458). */
    exec_ok("#macro entry(p: ident) {\np.init:\n    ret\n}\nentry(main)\n", "main . init :\nret\n");
    exec_ok("#macro emit(v: value) {\ndb v.tag\n}\nemit(5)\n", "db 5 . tag\n");

    /* Value argument carrying a qualified name: evaluated as one key in the caller scope. */
    exec_ok("#struct Cfg { a: byte, flags: dword }\n"
            "#macro emit(v: value) {\ndb v\n}\nemit(Cfg.flags)\n",
            "db 4\n");

    /* Struct sharing a built-in width name: type refs resolve as width; path binding matches
     * layout. */
    exec_ok("#struct dword { a: byte, b: byte }\n"
            "#struct T { f: dword }\n"
            "db T.f\n"
            "db T.__size__\n",
            "db 0\n"
            "db 4\n");
    exec_fail_diag("#struct dword { a: byte }\n"
                   "#struct T { f: dword }\n"
                   "#const z = T.f.dword.a\n",
                   "EX007", 3, 12, "undefined identifier 'T.f.dword.a'");

    /* Empty struct: size 0, alignment 1. */
    exec_ok("#struct E { }\n"
            "db E.__size__\n"
            "db E.__align__\n",
            "db 0\n"
            "db 1\n");

    /* Field using a reserved name collides with a size/align constant during flattening (EX016). */
    exec_fail_diag("#struct P { __size__: byte }\n", "EX016", 1, 2, "redefinition of 'P.__size__'");
    exec_fail_diag("#struct P { __align__: byte }\n", "EX016", 1, 2,
                   "redefinition of 'P.__align__'");

    /* Struct defined inside a macro body: type registration and sizeof are visible
     * for the whole execution, while constants bind in the macro frame scope;
     * a second expansion with the same name reports EX016. */
    exec_ok("#macro defS() {\n#struct S { x: byte, y: word }\ndb S.y\n}\n"
            "defS()\ndb sizeof(S)\n",
            "db 2\n"
            "db 4\n");
    exec_fail_diag("#macro defS() {\n#struct S { x: byte }\n}\ndefS()\ndefS()\n", "EX016", 2, 2,
                   "redefinition of 'S'");

    /* packed nesting: nested fields sit at packed offsets with no padding and alignment 1. */
    exec_ok("#struct I { a: byte, b: word }\n"
            "#struct packed O { p: I, c: dword }\n"
            "db O.c\n"
            "db O.__size__\n"
            "db O.__align__\n",
            "db 4\n"
            "db 8\n"
            "db 1\n");

    /* Nested struct with align(N): its field alignment is the nested struct's alignment. */
    exec_ok("#struct align(16) I { a: byte }\n"
            "#struct O { p: I, c: byte }\n"
            "db O.c\n"
            "db O.__size__\n"
            "db O.__align__\n",
            "db 16\n"
            "db 32\n"
            "db 16\n");

    /* Three-level nesting: full paths are measured relative to the outermost struct's start. */
    exec_ok("#struct C { g: byte }\n"
            "#struct B { c: C }\n"
            "#struct A { b: B }\n"
            "db A.b.B.c.C.g\n"
            "db A.b.B.c\n"
            "db A.__size__\n",
            "db 0\n"
            "db 0\n"
            "db 1\n");
}

static void run_tests(void) {
    TatumOptions opt;

    g_pool = lang_pool_new();
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    /* ---------------- 空输入与普通语句 ---------------- */

    exec_ok("", "");
    exec_ok("mov rax, rbx\n", "mov rax , rbx\n");

    /* 普通语句只做记号替换，不解析表达式 */
    exec_ok("#const a = 5\ndb a + 1\n", "db 5 + 1\n");

    /* ---------------- int64 表达式 ---------------- */

    exec_ok("#const a = 2 + 3 * 4\ndb a\n", "db 14\n");
    exec_ok("#const a = ~0x0F & 0xFF\ndb a\n", "db 240\n");
    exec_ok("#const a = -8 >> 1\ndb a\n", "db -4\n");
    exec_ok("#const a = 0xFFFFFFFFFFFFFFFF + 1\ndb a\n", "db 0\n");
    exec_ok("#const a = 7 / 2\ndb a\n", "db 3\n");
    exec_ok("#const a = -7 % 2\ndb a\n", "db -1\n");
    exec_ok("#const a = 1 < 2 == 1\ndb a\n", "db 1\n");
    exec_ok("#const a = !0\ndb a\n", "db 1\n");

    /* 逻辑运算短路：右操作数含除零也不会求值 */
    exec_ok("#const a = 0 && (1 / 0)\n"
            "#const b = 1 || (1 / 0)\n"
            "#const c = a + b\n"
            "db c\n",
            "db 1\n");

    /* ---------------- 作用域、#var 与赋值 ---------------- */

    exec_ok("#var n = 0\n"
            "#while (n < 3) {\n"
            "    db n\n"
            "    n = n + 1\n"
            "}\n",
            "db 0\n"
            "db 1\n"
            "db 2\n");

    exec_ok("#repeat (3) {\n"
            "    db 7\n"
            "}\n",
            "db 7\n"
            "db 7\n"
            "db 7\n");

    /* 内层块可遮蔽外层同名，块结束后恢复外层绑定 */
    exec_ok("#const a = 1\n"
            "#if (1) {\n"
            "    #const a = 2\n"
            "    db a\n"
            "}\n"
            "db a\n",
            "db 2\n"
            "db 1\n");

    /* 每个块每次执行拥有新作用域，循环体内重复定义不冲突 */
    exec_ok("#repeat (2) {\n"
            "    #const t = 1\n"
            "    db t\n"
            "}\n",
            "db 1\n"
            "db 1\n");

    /* ---------------- 大作用域的查找索引（ADR-0035 / TC-036） ----------------
     * 第 17 个绑定起改用开放寻址索引，32 槽按装载因子 0.7 翻倍。三件事必须
     * 与线性扫时逐字相同：跨表查找、同层重定义检测、内层遮蔽与回退。 */
    {
        static char src[4096];
        static char want[2048];
        size_t so = 0, wo = 0;

        /* 40 个常量：建表（17）→ 翻倍（24 → 64 槽）→ 继续追加 */
        for (int i = 0; i < 40; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so, "#const K%d = %d\n", i, i * 2);
        }
        for (int i = 0; i < 40; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so, "db K%d\n", i);
            wo += (size_t)snprintf(want + wo, sizeof want - wo, "db %d\n", i * 2);
        }
        exec_ok(src, want);
    }
    {
        /* 大作用域里内层遮蔽：块内 K0 覆盖全局，出块后回退 */
        static char src[4096];
        size_t so = 0;

        for (int i = 0; i < 20; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so, "#const K%d = %d\n", i, i);
        }
        so += (size_t)snprintf(src + so, sizeof src - so,
                               "#if (1) {\n"
                               "    #const K0 = 99\n"
                               "    db K0\n"
                               "}\n"
                               "db K0\n");
        exec_ok(src, "db 99\ndb 0\n");
    }
    {
        /* 大作用域里的重定义仍要报错（索引不能把重复当新项吞掉） */
        static char src[4096];
        size_t so = 0;

        for (int i = 0; i < 20; i++) {
            so += (size_t)snprintf(src + so, sizeof src - so, "#const K%d = %d\n", i, i);
        }
        so += (size_t)snprintf(src + so, sizeof src - so, "#const K5 = 100\n");
        exec_fail(src);
    }

    /* ---------------- 控制流 ---------------- */

    exec_ok("#const v = 2\n"
            "#if (v == 1) {\n"
            "    db 1\n"
            "} #elseif (v == 2) {\n"
            "    db 2\n"
            "} #else {\n"
            "    db 3\n"
            "}\n",
            "db 2\n");

    exec_ok("#var i = 0\n"
            "#while (i < 6) {\n"
            "    i = i + 1\n"
            "    #if (i == 2) {\n"
            "        #continue\n"
            "    }\n"
            "    #if (i == 5) {\n"
            "        #break\n"
            "    }\n"
            "    db i\n"
            "}\n",
            "db 1\n"
            "db 3\n"
            "db 4\n");

    exec_ok("#for (i in 0..8 step 3) {\n"
            "    db i\n"
            "}\n",
            "db 0\n"
            "db 3\n"
            "db 6\n");

    exec_ok("#for (x in [a, b]) {\n"
            "    db x\n"
            "}\n",
            "db a\n"
            "db b\n");

    exec_ok("#macro gen(xs...) {\n"
            "    #for (x in xs) {\n"
            "        db x\n"
            "    }\n"
            "}\n"
            "gen(1, 2, 3)\n",
            "db 1\n"
            "db 2\n"
            "db 3\n");

    /* #return 跳出嵌套循环，立即结束宏并跳过其余语句 */
    exec_ok("#macro m() {\n"
            "    #repeat (2) {\n"
            "        #repeat (2) {\n"
            "            db 9\n"
            "            #return\n"
            "        }\n"
            "    }\n"
            "    db 8\n"
            "}\n"
            "m()\n"
            "db 0\n",
            "db 9\n"
            "db 0\n");

    /* ---------------- #expr ---------------- */

    exec_ok("#expr twice(v: value) = v * 2\n"
            "#const x = twice(5) + 1\n"
            "db x\n",
            "db 11\n");

    exec_ok("#expr add(a: value, b: value = 10) = a + b\n"
            "#const x = add(5)\n"
            "db x\n",
            "db 15\n");

    exec_ok("#expr answer() = 42\n"
            "#const x = answer()\n"
            "db x\n",
            "db 42\n");

    /* 后定义的 #expr 覆盖先前的定义 */
    exec_ok("#expr f() = 1\n"
            "#expr f() = 2\n"
            "#const x = f()\n"
            "db x\n",
            "db 2\n");

    exec_ok("#const flag = defined(foo)\n"
            "#var n = 0\n"
            "#const f2 = defined(n)\n"
            "#macro m() {\n"
            "}\n"
            "#const f3 = is_macro(m)\n"
            "#const f4 = defined(m)\n"
            "db flag\n"
            "db f2\n"
            "db f3\n"
            "db f4\n",
            "db 0\n"
            "db 1\n"
            "db 1\n"
            "db 0\n");

    /* #expr 不参与普通语句的求值，标识符按未绑定保持字面 */
    exec_ok("#expr twice(v: value) = v * 2\n"
            "db twice(5)\n",
            "db twice ( 5 )\n");

    /* ---------------- #macro 与参数类别 ---------------- */

    exec_ok("#macro emit2(a, b) {\n"
            "    db a, b\n"
            "}\n"
            "emit2(1, 2)\n",
            "db 1 , 2\n");

    exec_ok("#macro counter(name: ident, init: value) {\n"
            "    name: .word init\n"
            "}\n"
            "counter(my_ctr, 7)\n",
            "my_ctr : . word 7\n");

    exec_ok("#macro emit(s: stmt) {\n"
            "    s\n"
            "}\n"
            "emit(mov rax, 1)\n",
            "mov rax , 1\n");

    exec_ok("#macro dbg(xs...) {\n"
            "    db xs\n"
            "}\n"
            "dbg(1, 2, 3)\n",
            "db 1 , 2 , 3\n");

    /* 后定义的 #macro 覆盖先前的定义 */
    exec_ok("#macro m() {\n"
            "    db 1\n"
            "}\n"
            "#macro m() {\n"
            "    db 2\n"
            "}\n"
            "m()\n",
            "db 2\n");

    /* 未定义的名字加括号不是宏调用，按普通语句输出 */
    exec_ok("nope(1)\n", "nope ( 1 )\n");

    /* ---------------- 卫生与遮蔽 ---------------- */

    /* 宏帧的父作用域是全局作用域，看不到调用点所在块的局部绑定 */
    exec_ok("#const n = 1\n"
            "#macro show() {\n"
            "    db n\n"
            "}\n"
            "#if (1) {\n"
            "    #const n = 2\n"
            "    show()\n"
            "}\n",
            "db 1\n");

    /* 形参遮蔽全局同名绑定 */
    exec_ok("#const n = 1\n"
            "#macro m(n) {\n"
            "    db n\n"
            "}\n"
            "m(5)\n",
            "db 5\n");

    /* ---------------- #local ---------------- */

    /* 每个声明点在每次展开时获得独立新鲜名 */
    exec_ok("#macro ret_zero() {\n"
            "    #local done\n"
            "    cmp rax, 0\n"
            "    jne done\n"
            "    xor rax, rax\n"
            "done:\n"
            "}\n"
            "ret_zero()\n"
            "ret_zero()\n",
            "cmp rax , 0\n"
            "jne ..@1.done\n"
            "xor rax , rax\n"
            "..@1.done :\n"
            "cmp rax , 0\n"
            "jne ..@2.done\n"
            "xor rax , rax\n"
            "..@2.done :\n");

    /* 同一展开内循环多轮执行，新鲜名保持不变 */
    exec_ok("#macro m() {\n"
            "    #repeat (2) {\n"
            "        #local t\n"
            "        db t\n"
            "    }\n"
            "}\n"
            "m()\n",
            "db ..@1.t\n"
            "db ..@1.t\n");

    /* ---------------- 错误路径 ---------------- */

    exec_fail("#const a = 1\n#const a = 2\n");
    exec_fail("#if (1) {\n    #const a = 1\n    #const a = 2\n}\n");
    exec_fail("#const a = 1\na = 2\n");
    exec_fail("a = 2\n");
    exec_fail("#break\n");
    exec_fail("#continue\n");
    exec_fail("#return\n");
    exec_fail("#local t\n");

    exec_fail("#macro outer() {\n"
              "    #macro inner() {\n"
              "    }\n"
              "}\n"
              "outer()\n");

    exec_fail("#macro m(a) {\n"
              "    #local a\n"
              "    db a\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    #local a\n"
              "    #local a\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    db t\n"
              "    #local t\n"
              "}\n");
    exec_fail("#macro m() {\n"
              "    #if (1) {\n"
              "        #local t\n"
              "        db t\n"
              "    }\n"
              "    db t\n"
              "}\n");

    exec_fail("#macro m(a, b) {\n"
              "    db a\n"
              "}\n"
              "m(1)\n");
    exec_fail("#macro m(a, b) {\n"
              "    db a\n"
              "}\n"
              "m(1, 2, 3)\n");
    exec_fail("#macro m(a, xs...) {\n"
              "    db a\n"
              "}\n"
              "m()\n");

    exec_fail("#macro emit(s: stmt) {\n"
              "    s\n"
              "}\n"
              "emit(mov rax; mov rbx)\n");
    exec_fail("#macro counter(name: ident) {\n"
              "    db name\n"
              "}\n"
              "counter([rbp - 8])\n");

    exec_fail("#const x = nope(1)\n");
    exec_fail("#expr f(a: value) = a\n#const x = f()\n");
    exec_fail("#expr f(xs...) = 1\n#const x = f(1)\n");

    exec_fail("#const x = 1 / 0\n");
    exec_fail("#const x = 0x8000000000000000 / -1\n");
    exec_fail("#const x = 1 << 64\n");
    exec_fail("#const x = 0x10000000000000000\n");

    exec_fail("#repeat (-1) {\n    db 0\n}\n");
    exec_fail("#for (i in 0..4 step 0) {\n    db i\n}\n");

    /* 上限：max_rep 同时约束 repeat 与 while */
    memset(&opt, 0, sizeof opt);
    opt.preproc.max_rep = 3;
    exec_fail_opt("#repeat (4) {\n    db 0\n}\n", &opt);
    exec_fail_opt("#var n = 0\n#while (1) {\n    n = n + 1\n}\n", &opt);

    /* 上限：max_depth 约束递归展开 */
    memset(&opt, 0, sizeof opt);
    opt.preproc.max_depth = 2;
    exec_fail_opt("#macro r() {\n    r()\n}\nr()\n", &opt);

    /* 恢复（ADR-0039 D4）：三处宏元数错误各报一条；紧跟其后的第四条失败
     * 语句也被执行到（否则只有三条）——证明失败没有中断列表遍历 */
    exec_fail_n("#macro m(a) {\n    db a\n}\n"
                "m(1, 2)\nm(3, 4)\nm(5, 6)\nx = 1\n",
                4);

    /* #include error paths (ADR-0241 D1 / TC-384) */
    exec_fail("#include \"\"\n");
    exec_fail("#include \"definitely_missing_tc384.asm\"\n");

    /* ADR-0242 D1 / TC-386 expansion-chain pool */
    run_expansion_pool_tests();

    /* ADR-0243 D1-D3 / TC-387 operand categories and predicates */
    run_operand_category_tests();

    /* ADR-0250 D1 / TC-400 Tier A expansion-time introspection */
    run_tier_a_introspection_tests();

    /* TC-419 shared vocabulary leaf classification */
    run_vocab_boundary_tests();

    /* ADR-0261 D2/D3 / 编译期字符串值与运算符 */
    run_comptime_string_tests();

    /* ADR-0278 D1 / 浮点常量表达式 */
    run_float_const_tests();

    /* ADR-0261 D1 / #ident 与 #sym 标识符合成 */
    run_ident_sym_tests();

    /* TC-502 / compact and asymmetric #for range spelling */
    run_compact_range_tests();

    /* ADR-0276 D2 / TC-458 native #struct layout directive */
    run_struct_tests();

    /* P27-M5 / TC-388 IR statement cap */
    run_statement_cap_tests();

    diag_reset();
    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
