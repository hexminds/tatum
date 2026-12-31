/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_LEXER_H
#define TATUM_LANG_LEXER_H

/* tatum 新语言（docs/syntax-v0.1.md）的词法分析。
 *
 * 本模块与现有 % 前缀预处理器使用的 lexer 模块完全独立：它按新语言
 * 的语句边界规则产出记号，供解析器使用（--syntax=tatum 默认方言接入 CLI）。
 * 形式化 DFA（单计数器自动机）见 docs/syntax-v0.1.md §2.5。
 *
 * 词法约定：
 *   - 标识符：[A-Za-z_][A-Za-z0-9_]*。
 *   - 数字：十进制，或 0x/0X、0b/0B、0o/0O 前缀；不支持分隔符与 $ 前缀；
 *     数字后紧跟标识符字符按非法数字字面量报错。十进制整数可带 1toN
 *     广播后缀（如 1to16，供 {1to16} 装饰符使用），整体收为单个数字
 *     记号。浮点数写作 `digits '.' digits [exp]` 或 `digits exp`
 *     （exp 为 e/E 加可选符号与十进制数字），单独产生 LANG_TOK_FLOAT。
 *   - 字符串：'...' 与 "..."，反斜杠转义下一个字符，不允许跨行；
 *     原文（含引号）保留，转义解码留待求值阶段。
 *   - 注释：// 到行尾；/ * ... * / 可跨行且不嵌套。注释按空白处理，
 *     块注释内部的换行不产生语句边界记号。
 *   - 语句边界：() 与 [] 共用一个深度计数器 d；d==0 时换行产生
 *     LANG_TOK_NEWLINE（() 与 [] 内换行不产生）；; 产生 LANG_TOK_SEMI；
 *     {} 不参与计数，内部换行仍然产生边界记号。
 *   - 多字符运算符：.. << >> <= >= == != && ||、`::`（LANG_TOK_SCOPE），
 *     以及变参后缀 ...。
 */

#include "lang_pool.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    LANG_TOK_EOF,     /* 输入结束 */
    LANG_TOK_NEWLINE, /* 语句边界（() [] 之外的换行） */
    LANG_TOK_SEMI,    /* 同一行内的语句分隔符 ';' */
    LANG_TOK_IDENT,   /* 标识符 */
    LANG_TOK_NUMBER,  /* 整数字面量（原文保留） */
    LANG_TOK_FLOAT,   /* 浮点字面量（原文保留，仅数据伪指令接受） */
    LANG_TOK_STRING,  /* 字符串字面量（含引号原文） */
    LANG_TOK_META,    /* 元语句前缀（默认 '#'） */
    LANG_TOK_PUNCT,   /* 标点与运算符 */
    LANG_TOK_SCOPE    /* `::` 静态命名空间限定符（ADR-0241 D3.1） */
} LangTokKind;

typedef struct {
    LangTokKind kind;
    const char *text; /* 借用驻留池（ADR-0037），不释放 */
    int line;
    int col;
} LangTok;

typedef struct {
    LangTok *v;
    size_t n, cap;
    /* 方言标记（ADR-0231 D2）：MASM 下 `name = expr` 是等价伪指令而不是
     * tatum 语言的赋值语句，解析器据此分类语句。 */
    int masm;
} LangTokVec;

/* 文档注释片段（ADR-0253 D2）：由词法侧通道记录，不进入记号流。
 * text 借用 LangPool，line/col 为文档注释起始符（斜杠双星号或三斜杠）
 * 的起点，end_* 为结束符起点。 */
typedef struct {
    int line;
    int col;
    int end_line;
    int end_col;
    int is_block; /* 1 = block form, 0 = line form */
    const char *text;
} LangDoc;

typedef struct {
    LangDoc *v;
    size_t n, cap;
} LangDocVec;

void lang_docvec_init(LangDocVec *docs);
void lang_docvec_free(LangDocVec *docs);

typedef struct {
    char meta_prefix;  /* 元语句前缀，0 表示使用默认 '#' */
    bool meta_enabled; /* 非 0：识别并产出 META 记号；为 0 时 '#' 不触发元语句
                        * （ADR-0260 D2：nasm/masm/asm86 禁用原生 '#' 宏，
                        * '#' 按方言规则当普通字符扫） */
    bool nasm;         /* 非 0：按 NASM 方言词法扫描（ADR-0074 D2） */
    bool asm86;        /* 非 0：按 ASM86 方言词法扫描（ADR-0162） */
    bool masm;         /* 非 0：按 MASM 方言词法扫描（ADR-0217）；asm86 同时为真 */
    /* ADR-0097 D1：仅供 lang_run 建早表时的静默试扫；库调用方必须保持
     * false，否则会丢掉 LX001–LX004 诊断。 */
    bool quiet;
    LangDocVec *docs; /* 非 NULL 时记录文档注释 span，默认为 NULL */
} LangLexOptions;

void lang_tokvec_init(LangTokVec *tv);
void lang_tokvec_free(LangTokVec *tv);

/* 填入默认词法选项（元语句前缀 '#'）。 */
void lang_lex_options_init(LangLexOptions *opt);

/* 按 NASM 规则解码整数字面量（ADR-0074 D2）：前缀 `0<字母>` 与 `$`、后缀
 * `<字母>`、`_` 分隔符；进制字母表照 NASM 的 radix_letter（b/y=2、o/q=8、
 * h/x=16、d/t=10），前缀与后缀同时出现时取较大基数。整串必须被吃掉且每
 * 位数在基数范围内，否则返回 false（由调用方报非法字面量）。 */
bool lang_parse_int_nasm(const char *text, int64_t *out);

/* 按 MASM 规则解码整数字面量（ADR-0162）：默认十进制，后缀 H/Q/B/D/T/O
 * 指定十六/八/二/十/十进制；前导 0 不改变进制。整串必须被吃掉且每位数
 * 在基数范围内，否则返回 false（由调用方报非法字面量）。 */
bool lang_parse_int_asm86(const char *text, int64_t *out);

/* 扫描完整源码并把记号追加到 out（out 由调用方初始化）。记号文本驻留
 * 在 pool 里并在记号生命周期内借用它，因此 pool 必须晚于 out 释放。
 * 成功返回 true，out 以 LANG_TOK_EOF 结尾；词法错误经 diag 上报并
 * 返回 false，此时 out 中保留已扫描到的记号，调用方仍需释放。 */
bool lang_lex(const char *file, const char *text, const LangLexOptions *opt, LangPool *pool,
              LangTokVec *out);

/* 调试转储：把记号流渲染为每记号一行的文本（--dump-tokens）。
 * 格式：<line>:<col> <KIND> "<escaped text>"；KIND 取 IDENT / NUMBER /
 * FLOAT / STRING / META / SEMI / PUNCT / SCOPE / NEWLINE / EOF；转义 \\ \"
 * \n \r \t，其余字节原样。EOF 行形如 "<line>:<col> EOF \"\""。 */
void lang_lex_dump_tokens(const LangTokVec *tv, SBuf *out);

#endif /* TATUM_LANG_LEXER_H */
