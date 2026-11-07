#ifndef TATUM_LEXER_H
#define TATUM_LEXER_H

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
    TK_COMMENT,  /* ; 到行尾 */
    TK_PARAM     /* 宏体中的参数引用（由预处理器生成，index：0=%0 计数，1..N=%N） */
} TokKind;

typedef struct {
    TokKind kind;
    char   *text;      /* 拥有所有权的原文 */
    int     line;
    int     col;
    int     sp_before; /* 前面是否有空白 */
    int     index;     /* 仅 TK_PARAM 使用 */
} Tok;

typedef struct {
    Tok   *v;
    size_t n, cap;
} TokVec;

void tv_init(TokVec *tv);
void tv_free(TokVec *tv);
void tv_push(TokVec *tv, Tok t);
Tok  tok_clone(const Tok *t);
void tv_clone(TokVec *dst, const TokVec *src);
/* 移除 [pos, pos+count) 区间 */
void tv_remove(TokVec *tv, size_t pos, size_t count);
/* 在 pos 处插入 src 全部记号（取得所有权，src 被清空） */
void tv_insert(TokVec *tv, size_t pos, TokVec *src);

/* 将一个逻辑行切分为记号（out 由本函数初始化）。
 * prefix 为指令前缀字符（默认 '%'，预留可配置）。
 * 失败（如字符串未闭合）返回 false 并产生诊断。 */
bool lex_line(const char *file, int line_no, const char *text,
              char prefix, TokVec *out);

/* 静默词法：用于被跳过的条件区块，不产生任何诊断。
 * 未闭合字符串按到行尾处理并返回 true。 */
bool lex_line_quiet(const char *file, int line_no, const char *text,
                    char prefix, TokVec *out);

#endif /* TATUM_LEXER_H */
