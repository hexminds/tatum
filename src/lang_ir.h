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

/* 源位置标记（ADR-0063）：preproc 的 `%line <行> "<文件>" ["<宏名>"]` 在
 * `pp_line` 这一行声明「此后语句在源里的位置」。`macro` 为 NULL 表示不在
 * 宏体内。文本借用驻留池，不单独释放。
 *
 * 表按 `pp_line` 升序（标记在输入里就按行递增出现）；查询取「`pp_line`
 * 最近的、不超过目标行的那条」。宏体多行共享一个标记，因此**不做行号
 * 插值**——`src_line` 原样返回，这正是「宏体行沿用调用点行号」的口径。 */
typedef struct {
    int         pp_line;
    int         src_line;
    const char *file;
    const char *chain;    /* 显示串 `%m <- @2 <- %outer`；NULL = 顶层（ADR-0064） */
    bool        in_macro; /* 链里有宏帧；顶层 %rep 的链只有 @n，为 false */
} LangSrcMark;

typedef struct {
    LangSrcMark *v;
    size_t       n, cap;
} LangSrcMap;

typedef struct {
    LangIrStmt *v;
    size_t      n, cap;
    LangSrcMap  srcmap; /* 位置标记（ADR-0063 D4）；空表示输入没带标记 */
} LangIr;

void lang_ir_init(LangIr *ir);
void lang_ir_free(LangIr *ir);

/* 位置标记表（只在带 `%line` 的输入上非空）。 */
void lang_srcmap_push(LangSrcMap *m, int pp_line, int src_line,
                      const char *file, const char *chain, bool in_macro);

/* 目标 `.pp` 行对应的标记；没有（或表为空）返回 NULL。 */
const LangSrcMark *lang_srcmap_find(const LangSrcMap *m, int pp_line);

/* 追加一条语句并接管 toks 的所有权（n 为 0 时不追加，直接释放）。 */
void lang_ir_push(LangIr *ir, LangTok *toks, size_t n, int line, int col);

/* 追加一条**别名**语句：数组归调用方（通常是 LangModule.toks），IR 不释放
 * 它。要求该数组晚于 ir 释放（ADR-0038 D5）。 */
void lang_ir_push_slice(LangIr *ir, const LangTok *toks, size_t n, int line,
                        int col);

/* 渲染为规范化汇编文本：每条语句一行，记号之间以单个空格分隔。 */
void lang_ir_render(const LangIr *ir, SBuf *out);

#endif /* TATUM_LANG_IR_H */
