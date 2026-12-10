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
 * 返回 false。
 *
 * **所有权**：本函数把 toks 的记号数组移交给 out（out->toks），因为
 * 普通语句的记号直接别名词法向量的连续切片（ADR-0038 D1）。因此
 * toks 在本调用后为空，其后的 lang_tokvec_free 是空操作；记号数组由
 * lang_module_free 在最后释放。 */
bool lang_parse(const char *file, LangTokVec *toks, LangModule *out);

/* 把一段记号切片解析为单个表达式 / 单条语句，供执行器处理宏实参与
 * 默认值使用。切片必须在语法上完整（表达式必须吃掉全部记号；语句同理），
 * 空切片报错。成功时 *out 由调用方用 lang_expr_free / lang_stmt_free
 * 释放；失败时保持 NULL 并经 diag 上报。 */
bool lang_parse_expr_tokens(const char *file, const LangTok *v, size_t n,
                            LangExpr **out);

/* ASM86 方言的表达式切片解析（ADR-0162 D2）：与上一函数相同，但把
 * `OFFSET x` 解析为 unary op="offset"（符号值本身已是段内偏移）。 */
bool lang_parse_expr_tokens_asm86(const char *file, const LangTok *v, size_t n,
                                  LangExpr **out);

/* MASM 方言的表达式切片解析（ADR-0217 D3）：在 ASM86 的基础上再把
 * `SEG/TYPE/LENGTH/SIZE` 解析为一元运算。 */
bool lang_parse_expr_tokens_masm(const char *file, const LangTok *v, size_t n,
                                 LangExpr **out);

/* NASM 方言的表达式切片解析（ADR-0223 D7）：把 `SEG` 解析为一元运算，
 * 供 `--syntax nasm` 的段基址引用使用。 */
bool lang_parse_expr_tokens_nasm(const char *file, const LangTok *v, size_t n,
                                 LangExpr **out);

/* 解析切片开头的**一个前缀表达式**，不要求吃完整个切片：成功时 *out 是
 * 表达式、*used 是消耗的记号数，剩余记号留给调用方。供 `times <count>
 * <statement>` 在一条语句内部找分界用（ADR-0073 D1）。空切片报错。 */
bool lang_parse_expr_prefix(const char *file, const LangTok *v, size_t n,
                            LangExpr **out, size_t *used);
bool lang_parse_stmt_tokens(const char *file, const LangTok *v, size_t n,
                            LangStmt **out);

#endif /* TATUM_LANG_PARSER_H */
