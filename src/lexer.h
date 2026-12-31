/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LEXER_H
#define TATUM_LEXER_H

#include "tatum/tatum.h"

#include <stdbool.h>
#include <stddef.h>

/* 记号种类 */
typedef enum {
    TK_IDENT,    /* 标识符（单行宏的调用形态） */
    TK_NUMBER,   /* 数字字面量（原文保留） */
    TK_STRING,   /* 字符串/字符常量（含引号原文） */
    TK_MREF,     /* %name —— 指令候选 / 行内元记号 */
    TK_CONCAT,   /* %+ 记号拼接 */
    TK_LITPCT,   /* %% 转义或孤立 % 字面量（text 以 % 开头，不参与展开） */
    TK_PUNCT,    /* 标点/运算符 */
    TK_COMMENT,  /* 行注释：起始符到行尾 */
    TK_BCOMMENT, /* 块注释：起始符到结束符（可跨行） */
    TK_PARAM     /* 宏体中的参数引用（由预处理器生成，index：0=%0 计数，1..N=%N） */
} TokKind;

typedef struct {
    TokKind kind;
    char *text; /* 拥有所有权的原文 */
    int line;
    int def_line; /* 定义处行号：__?LINE?__ 用，普通诊断仍看 line */
    int col;
    int sp_before;  /* 前面是否有空白 */
    int sp_count;   /* 前面原始空白字符数（preserve 渲染模式使用） */
    char *ws;       /* 前面的原始空白文本（preserve 渲染模式使用；可为 NULL） */
    int index;      /* 仅 TK_PARAM 使用 */
    int keep;       /* 仅行/块注释：非 0 表示原文透传到输出 */
    bool no_expand; /* 非 0：本记号不得再作为宏名展开（`%?` 自名用） */
} Tok;

typedef struct {
    Tok *v;
    size_t n, cap;
} TokVec;

void tv_init(TokVec *tv);
void tv_free(TokVec *tv);
void tv_push(TokVec *tv, Tok t);
Tok tok_clone(const Tok *t);
void tv_clone(TokVec *dst, const TokVec *src);
/* 移除 [pos, pos+count) 区间 */
void tv_remove(TokVec *tv, size_t pos, size_t count);
/* 在 pos 处插入 src 全部记号（取得所有权，src 被清空） */
void tv_insert(TokVec *tv, size_t pos, TokVec *src);

/* 记号是否为注释（行注释或块注释） */
bool tok_is_comment(const Tok *t);
/* 移除全部注释记号，并把紧随其后的记号标记为有前导空白，
 * 避免两侧记号在移除中间注释后粘连。 */
void tv_strip_comments(TokVec *tv);
/* 仅移除 keep = 0 的注释记号（保留性配置的渲染前处理） */
void tv_strip_discarded_comments(TokVec *tv);
/* 首个非注释记号的索引；全为注释/空时返回 tv->n */
size_t tv_first_significant(const TokVec *tv);
/* 是否含 keep = 0 的注释记号（决定渲染能否走字节级快速路径） */
bool tv_has_discarded_comment(const TokVec *tv);

/* 词法规则：指令前缀与注释规则表。
 * keep_priority 为 false 时冲突优先选择不可保留规则，为 true 时优先
 * 选择可保留规则；同一优先级别内仍按最长起始符匹配。 */
typedef struct {
    char prefix;
    const TatumComment *comments;
    size_t n_comments;
    bool keep_priority;
    bool block_nesting; /* 块注释是否支持嵌套（默认 false） */
} LexRules;

#define LEX_MAX_NEST 32

/* 增量词法状态：记录当前块注释的嵌套层与各层规则下标 */
typedef struct {
    bool in_block;
    size_t rule;                /* 最外层块注释规则下标 */
    int depth;                  /* 当前嵌套深度；0 表示不在块注释中 */
    size_t stack[LEX_MAX_NEST]; /* 各层块注释规则下标 */
} LexState;

/* 内置默认注释表（4 条）：
 *   ';'   行注释、保留原文
 *   ';;'  行注释、移除原文
 *   "/ *" … "* /"   块注释、保留原文
 *   "/ **" … "** /" 块注释、移除原文
 * 返回条数（写入 out 的前若干项）。 */
size_t lexer_default_comments(TatumComment *out);

/* 逐字符扫描 text（可含 '\n'），把记号追加到 out。
 * out 必须由调用方初始化；同一记录分多段调用时传同一个 out 与 st。
 * line_no 为 text 首字符所在行号；段内换行会递增行号。
 * 返回 true 表示扫描到 text 末尾且不处于块注释内部；
 * 返回 false 表示结尾仍在块注释内部（此时末尾记号为 TK_BCOMMENT）。
 * 非 quiet 模式下未闭合字符串报错并返回 false；
 * quiet 模式下未闭合字符串按到行尾处理。 */
bool lexer_feed(LexState *st, const LexRules *rules, const char *file, int line_no,
                const char *text, bool quiet, TokVec *out);

/* 一次扫描完整文本。open_block 非 NULL 时返回结尾是否仍在块注释内部。
 * 非 quiet 模式下未闭合块注释报 "unterminated block comment"；
 * quiet 模式下不产生诊断（open_block 仍如实返回）。 */
bool lex_text(const LexRules *rules, const char *file, int line_no, const char *text, bool quiet,
              TokVec *out, bool *open_block);

/* 兼容入口：单个行注释符（keep = 1）的整行词法分析。
 * prefix 为指令前缀字符，comment 为行注释符。 */
bool lex_line(const char *file, int line_no, const char *text, char prefix, char comment,
              TokVec *out);
/* 静默词法：不产生任何诊断。 */
bool lex_line_quiet(const char *file, int line_no, const char *text, char prefix, char comment,
                    TokVec *out);

#endif /* TATUM_LEXER_H */
