/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_ast.h"

#include <stdlib.h>

/* 记号文本借用驻留池（ADR-0037）：只释放数组，逐项文本由池统一回收。 */
void lang_toklist_free(LangTok *v, size_t n) {
    (void)n;
    free(v);
}

void lang_expr_free(LangExpr *e) {
    if (!e) {
        return;
    }
    /* 文本字段（u.text、call.name、op）借用池，不在此释放（ADR-0037） */
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
    case LANG_EXPR_FLOAT:
    case LANG_EXPR_STRING:
    case LANG_EXPR_IDENT:
    case LANG_EXPR_CURRENT:
    case LANG_EXPR_SECBASE:
        break;
    case LANG_EXPR_CALL:
        for (size_t i = 0; i < e->u.call.n_args; i++) {
            lang_expr_free(e->u.call.args[i]);
        }
        free(e->u.call.args);
        free(e->u.call.raw); /* ADR-0243 D3: raw predicate operand array */
        break;
    case LANG_EXPR_WRT:
        lang_expr_free(e->u.wrt.expr);
        break;
    case LANG_EXPR_UNARY:
        lang_expr_free(e->u.unary.operand);
        break;
    case LANG_EXPR_BINARY:
        lang_expr_free(e->u.binary.lhs);
        lang_expr_free(e->u.binary.rhs);
        break;
    case LANG_EXPR_MEMBER:
        lang_expr_free(e->u.member.base);
        break;
    case LANG_EXPR_SCOPE:
        break;
    case LANG_EXPR_QUALIFIED:
        free(e->u.qualified.parts); /* ADR-0276 D2: segment array owned by this node */
        break;
    }
    free(e);
}

void lang_params_free(LangParam *params, size_t n) {
    if (!params) {
        return;
    }
    for (size_t i = 0; i < n; i++) {
        lang_toklist_free(params[i].defaults, params[i].n_defaults);
    }
    free(params);
}

static void seq_free(LangSeq *seq) {
    switch (seq->kind) {
    case LANG_SEQ_LIST:
        for (size_t i = 0; i < seq->n_elems; i++) {
            lang_toklist_free(seq->elems[i].v, seq->elems[i].n);
        }
        free(seq->elems);
        break;
    case LANG_SEQ_RANGE:
        lang_expr_free(seq->start);
        lang_expr_free(seq->stop);
        lang_expr_free(seq->step);
        break;
    case LANG_SEQ_SOURCE:
        lang_expr_free(seq->source);
        break;
    }
}

static void stmt_list_free(LangStmtList *list) {
    for (size_t i = 0; i < list->n; i++) {
        lang_stmt_free(list->v[i]);
    }
    free(list->v);
    list->v = NULL;
    list->n = 0;
}

void lang_stmt_free(LangStmt *s) {
    if (!s) {
        return;
    }
    switch (s->kind) {
    case LANG_STMT_CONST:
    case LANG_STMT_VAR:
    case LANG_STMT_ASSIGN:
        lang_expr_free(s->u.binding.value);
        break;
    case LANG_STMT_EXPR_DEF:
        lang_params_free(s->u.expr_def.params, s->u.expr_def.n_params);
        lang_expr_free(s->u.expr_def.value);
        break;
    case LANG_STMT_MACRO_DEF:
        lang_params_free(s->u.macro_def.params, s->u.macro_def.n_params);
        stmt_list_free(&s->u.macro_def.body);
        break;
    case LANG_STMT_LOCAL:
        free(s->u.local.names);
        break;
    case LANG_STMT_IF:
        lang_expr_free(s->u.if_stmt.cond);
        stmt_list_free(&s->u.if_stmt.then_body);
        stmt_list_free(&s->u.if_stmt.else_body);
        break;
    case LANG_STMT_WHILE:
        lang_expr_free(s->u.while_stmt.cond);
        stmt_list_free(&s->u.while_stmt.body);
        break;
    case LANG_STMT_REPEAT:
        lang_expr_free(s->u.repeat_stmt.count);
        stmt_list_free(&s->u.repeat_stmt.body);
        break;
    case LANG_STMT_FOR:
        seq_free(&s->u.for_stmt.seq);
        stmt_list_free(&s->u.for_stmt.body);
        break;
    case LANG_STMT_BREAK:
    case LANG_STMT_CONTINUE:
    case LANG_STMT_RETURN:
    case LANG_STMT_INCLUDE:
    case LANG_STMT_IMPORT:
        break;
    case LANG_STMT_ASSERT:
        free((void *)s->u.assert_stmt.cond);
        break;
    case LANG_STMT_STRUCT:
        lang_expr_free(s->u.struct_decl.align_expr);
        free(s->u.struct_decl.fields);
        break;
    case LANG_STMT_RAW:
        /* 只有语句实参（lang_parse_stmt_tokens）的数组归本节点；
         * 模块解析出的普通语句别名 m->toks，由 lang_module_free 释放。 */
        if (s->u.raw.owned) {
            free((void *)s->u.raw.v);
        }
        break;
    }
    free(s);
}

void lang_module_init(LangModule *m) {
    m->v = NULL;
    m->n = 0;
    m->toks = NULL;
    m->n_toks = 0;
}

void lang_module_free(LangModule *m) {
    for (size_t i = 0; i < m->n; i++) {
        lang_stmt_free(m->v[i]);
    }
    free(m->v);
    free(m->toks); /* 语句的切片指向这里，故最后释放（ADR-0038 D5） */
    m->v = NULL;
    m->n = 0;
    m->toks = NULL;
    m->n_toks = 0;
}
