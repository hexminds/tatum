#ifndef TATUM_LANG_PARSER_H
#define TATUM_LANG_PARSER_H

/* tatum 新语言（docs/syntax-v0.1.md）的语法分析。
 *
 * 输入为 lang_lex 产出的记号序列，输出模块级语法树；本模块不执行
 * 任何语句，也不接入 CLI。
 */

#include "lang_ast.h"
#include "lang_lexer.h"

#include <stdbool.h>

/* 解析 toks 并填充 out。out 由本函数初始化；成功时由调用方用
 * lang_module_free 释放，失败时保持为空。语法错误经 diag 上报并
 * 返回 false。 */
bool lang_parse(const char *file, const LangTokVec *toks, LangModule *out);

#endif /* TATUM_LANG_PARSER_H */
