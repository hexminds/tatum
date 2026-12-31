/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_DOC_H
#define TATUM_LANG_DOC_H

/* lang 前端文档注释模型与渲染（ADR-0253）。
 *
 * LangDocVec 由词法侧通道填充；本模块把它与 LangModule 的声明对齐成
 * LangDocModel，再渲染为 JSON / Markdown / HTML。文本借用 LangPool，
 * 模型只拥有数组；释放顺序必须早于池。 */

#include "lang_ast.h"
#include "lang_lexer.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    LANG_DOC_CONST,
    LANG_DOC_VAR,
    LANG_DOC_EXPR,
    LANG_DOC_MACRO,
    LANG_DOC_LABEL,
    LANG_DOC_NOTE,
    LANG_DOC_STRUCT /* native #struct declaration (ADR-0277) */
} LangDocItemKind;

typedef struct {
    const char *name;
    const char *cls; /* NULL = 未标注类别 */
    const char *desc;
} LangDocParam;

/* One #struct source field (ADR-0277 D2); strings borrow the AST/intern pool. */
typedef struct {
    const char *name;
    const char *type;
} LangDocField;

typedef struct {
    const char *key;
    const char *text;
} LangDocTag;

typedef struct {
    LangDocItemKind kind;
    const char *name;
    int line;
    int col;
    const char *brief;
    const char *value_type;
    const char *return_type;
    const char *return_desc;
    const char *author;
    const char *version;
    const char *since;
    const char *license;
    const char *copyright;
    const char *commit;
    const char *vcs_tag;
    const char *branch;
    const char *ci;
    const char *todo;
    const char *bug;
    const char *warning;
    const char *example;
    const char *repo;
    const char *url;
    const char *issue;
    const char *pr;
    const char *workflow;
    const char *job;
    LangDocParam *params;
    size_t n_params;
    LangDocTag *tags;
    size_t n_tags;
    LangDocField *fields; /* heap-owned array on LANG_DOC_STRUCT items, else NULL */
    size_t n_fields;
} LangDocItem;

typedef struct {
    const char *module;
    LangDocItem *v;
    size_t n, cap;
    LangPool *pool; /* 借用，不释放 */
} LangDocModel;

/* 把文档 span 与 AST 声明对齐； orphan / 标签不一致按 DC001–DC003 报 warning。 */
bool lang_doc_build(const char *module, const LangDocVec *docs, const LangModule *m, LangPool *pool,
                    LangDocModel *out);

void lang_doc_model_free(LangDocModel *model);

void lang_doc_render_json(const LangDocModel *model, SBuf *out);
void lang_doc_render_markdown(const LangDocModel *model, SBuf *out);
void lang_doc_render_html(const LangDocModel *model, SBuf *out);

#endif /* TATUM_LANG_DOC_H */
