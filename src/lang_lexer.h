#ifndef TATUM_LANG_LEXER_H
#define TATUM_LANG_LEXER_H

/* tatum 新语言（docs/syntax-v0.1.md）的词法分析。
 *
 * 本模块与现有 % 前缀预处理器使用的 lexer 模块完全独立：它按新语言
 * 的语句边界规则产出记号，供后续解析器使用。当前尚未接入 CLI。
 *
 * 词法约定：
 *   - 标识符：[A-Za-z_][A-Za-z0-9_]*。
 *   - 数字：十进制，或 0x/0X、0b/0B、0o/0O 前缀；不支持分隔符与 $ 前缀；
 *     数字后紧跟标识符字符按非法数字字面量报错。浮点数写作
 *     `digits '.' digits [exp]` 或 `digits exp`（exp 为 e/E 加可选符号
 *     与十进制数字），单独产生 LANG_TOK_FLOAT。
 *   - 字符串：'...' 与 "..."，反斜杠转义下一个字符，不允许跨行；
 *     原文（含引号）保留，转义解码留待求值阶段。
 *   - 注释：// 到行尾；/ * ... * / 可跨行且不嵌套。注释按空白处理，
 *     块注释内部的换行不产生语句边界记号。
 *   - 语句边界：() 与 [] 之外的换行产生 LANG_TOK_NEWLINE；; 产生
 *     LANG_TOK_SEMI；{} 内部的换行仍然产生边界记号。
 *   - 多字符运算符：.. << >> <= >= == != && ||，以及变参后缀 ...。
 */

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    LANG_TOK_EOF,     /* 输入结束 */
    LANG_TOK_NEWLINE, /* 语句边界（() [] 之外的换行） */
    LANG_TOK_SEMI,    /* 同一行内的语句分隔符 ';' */
    LANG_TOK_IDENT,   /* 标识符 */
    LANG_TOK_NUMBER,  /* 整数字面量（原文保留） */
    LANG_TOK_FLOAT,   /* 浮点字面量（原文保留，仅数据伪指令接受） */
    LANG_TOK_STRING,  /* 字符串字面量（含引号原文） */
    LANG_TOK_META,    /* 元语句前缀（默认 '#'） */
    LANG_TOK_PUNCT    /* 标点与运算符 */
} LangTokKind;

typedef struct {
    LangTokKind kind;
    char       *text; /* 拥有所有权的原文 */
    int         line;
    int         col;
} LangTok;

typedef struct {
    LangTok *v;
    size_t   n, cap;
} LangTokVec;

typedef struct {
    char meta_prefix; /* 元语句前缀，0 表示使用默认 '#' */
} LangLexOptions;

void lang_tokvec_init(LangTokVec *tv);
void lang_tokvec_free(LangTokVec *tv);

/* 填入默认词法选项（元语句前缀 '#'）。 */
void lang_lex_options_init(LangLexOptions *opt);

/* 扫描完整源码并把记号追加到 out（out 由调用方初始化）。
 * 成功返回 true，out 以 LANG_TOK_EOF 结尾；词法错误经 diag 上报并
 * 返回 false，此时 out 中保留已扫描到的记号，调用方仍需释放。 */
bool lang_lex(const char *file, const char *text, const LangLexOptions *opt,
              LangTokVec *out);

#endif /* TATUM_LANG_LEXER_H */
