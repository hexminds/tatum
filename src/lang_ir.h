#ifndef TATUM_LANG_IR_H
#define TATUM_LANG_IR_H

/* tatum 新语言的语句 IR。
 *
 * 执行器把宏展开结果收集为按源顺序排列的语句节点；当前尚未实现编码器，
 * 普通汇编语句以原始记号序列（RAW）保存，标签与指令语义留待后续阶段。
 * `--emit-asm` 只做诊断转储：每条语句一行，记号之间以单个空格分隔。
 */

#include "lang_lexer.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    LangTok *v;   /* 元素文本借用驻留池（ADR-0037） */
    size_t   n;
    int      line;
    int      col;
    bool     owned; /* true = 数组归本语句；false = 别名 AST 切片（ADR-0038） */
} LangIrStmt;

typedef struct {
    LangIrStmt *v;
    size_t      n, cap;
} LangIr;

void lang_ir_init(LangIr *ir);
void lang_ir_free(LangIr *ir);

/* 追加一条语句并接管 toks 的所有权（n 为 0 时不追加，直接释放）。 */
void lang_ir_push(LangIr *ir, LangTok *toks, size_t n, int line, int col);

/* 追加一条**别名**语句：数组归调用方（通常是 LangModule.toks），IR 不释放
 * 它。要求该数组晚于 ir 释放（ADR-0038 D5）。 */
void lang_ir_push_slice(LangIr *ir, const LangTok *toks, size_t n, int line,
                        int col);

/* 渲染为规范化汇编文本：每条语句一行，记号之间以单个空格分隔。 */
void lang_ir_render(const LangIr *ir, SBuf *out);

#endif /* TATUM_LANG_IR_H */
