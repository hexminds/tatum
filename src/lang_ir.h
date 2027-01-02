/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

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
    LangTok *v; /* 元素文本借用驻留池（ADR-0037） */
    size_t n;
    const char *file; /* source file path, interned in LangPool; NULL = primary input */
    int line;
    int col;
    bool owned;             /* true = 数组归本语句；false = 别名 AST 切片（ADR-0038） */
    int exp_id;             /* ADR-0242: 1-based `#macro` invocation node; 0 = not expanded */
    bool is_assert;         /* #assert 零字节节点（ADR-0250 D3） */
    const char *assert_msg; /* raw double-quoted message text, interned in LangPool */
    int assert_sec;         /* pass-1 时断言所在节下标；布局前为 -1 */
    uint64_t assert_off;    /* pass-1 时断言在节内的偏移 */
} LangIrStmt;

/* ADR-0242 D1: one node per native `lang` `#macro` invocation. Strings are
 * interned in LangPool and borrowed; `parent` is the enclosing node id
 * (0 = top level); `exp_id` indexes `v[id - 1]`. */
typedef struct {
    const char *name;
    const char *call_file;
    int call_line, call_col;
    const char *def_file;
    int def_line, def_col;
    int parent;
} LangExpNode;

typedef struct {
    LangExpNode *v;
    size_t n, cap;
} LangExpPool;

/* 源位置标记（ADR-0063）：preproc 的 `%line <行> "<文件>" ["<宏名>"]` 在
 * `pp_line` 这一行声明「此后语句在源里的位置」。`macro` 为 NULL 表示不在
 * 宏体内。文本借用驻留池，不单独释放。
 *
 * 表按 `pp_line` 升序（标记在输入里就按行递增出现）；查询取「`pp_line`
 * 最近的、不超过目标行的那条」。宏体多行共享一个标记，因此**不做行号
 * 插值**——`src_line` 原样返回，这正是「宏体行沿用调用点行号」的口径。 */
/* ADR-0098：`%line` 的 `#def` 三元组，指向宏体里产生/转交诊断的那一行。 */
typedef struct {
    const char *name;
    const char *file;
    int line;
} LangMacroDef;

typedef struct {
    LangMacroDef *v;
    size_t n, cap;
} LangMacroDefs;

/* ADR-0106 D1：`%line` 的 `#at` 三元组，指向某一层宏的**调用点**。
 * 数组按宏帧顺序（inner→outer）排，与链里的宏名一一对应（`@n` 不占位）。 */
typedef struct {
    const char *file;
    int line;
} LangMacroAt;

typedef struct {
    LangMacroAt *v;
    size_t n, cap;
} LangMacroAts;

typedef struct {
    int pp_line;
    int src_line;
    const char *file;
    const char *chain;  /* 显示串 `%m (a.asm:12) <- @2/5`；NULL = 顶层（ADR-0106） */
    bool in_macro;      /* 链里有宏帧；顶层 %rep 的链只有 @n，为 false */
    LangMacroDefs defs; /* 宏体定义坐标，inner→outer（ADR-0098） */
    LangMacroAts ats;   /* 每层宏的调用点，inner→outer（ADR-0106） */
} LangSrcMark;

typedef struct {
    LangSrcMark *v;
    size_t n, cap;
} LangSrcMap;

/* IR 语句硬上限（P27-M5）：与链接器的安全上限同量级，防止 `#repeat` 与
 * 宏展开组合失控时无限追加语句。LangIr.max_stmts 初始化为它；单元测试可
 * 调小该字段以确定性地触发上限。 */
#define LANG_IR_MAX_STMTS 10000000

typedef struct {
    LangIrStmt *v;
    size_t n, cap;
    LangSrcMap srcmap; /* 位置标记（ADR-0063 D4）；空表示输入没带标记 */
    const char **deps; /* resolved #include/#import paths (ADR-0241 D2), interned in LangPool */
    size_t n_deps, cap_deps;
    LangExpPool exp_pool; /* ADR-0242 D1: native `#macro` expansion-chain nodes */
    size_t max_stmts;     /* 语句硬上限（LANG_IR_MAX_STMTS，测试可调小） */
    bool overflow;        /* 已达上限：后续语句丢弃，执行器停止 */
} LangIr;

void lang_ir_init(LangIr *ir);
void lang_ir_free(LangIr *ir);

/* ADR-0242 D1: append an expansion-chain node, returning its 1-based id
 * (0 only when ir is NULL). Strings must already be interned in LangPool;
 * the node array is owned by LangIr and freed in lang_ir_free. */
int lang_exp_push(LangIr *ir, const LangExpNode *node);

/* Resolve an exp_id to its pool node, or NULL when out of range. */
const LangExpNode *lang_exp_node(const LangIr *ir, int exp_id);

/* ADR-0242 D2: thread-local active node bound by the assembler per statement;
 * lang_exp_trace() emits EX015 (inner->outer call sites) followed by PP105
 * (outer->inner definition sites) with the diagnostic remap hook detached. */
void lang_exp_set_active(const LangIr *ir, int exp_id);
void lang_exp_trace(void);

/* True when the currently active `%line` mark already carries macro metadata
 * (in_macro, chain, or non-empty defs); callers then prefer it over the pool. */
bool lang_srcmap_active_has_macro(void);

/* ADR-0242 D4: single debug line resolver for statement `stmt_index`:
 * matching `%line` src_line > 0, else outermost call line for macro-expanded
 * statements, else the statement's own line. */
int lang_ir_debug_line(const LangIr *ir, size_t stmt_index);

/* ADR-0099 D3: source file carried by the `%line` marker governing statement
 * `stmt_index` (interned in LangPool), or NULL when no marker with a non-empty
 * file name applies. Companion to lang_ir_debug_line(); same single
 * lang_srcmap_find() criterion (ADR-0097 §3). */
const char *lang_ir_debug_file(const LangIr *ir, size_t stmt_index);

/* Stamp the most recently appended statement with an expansion node id. */
void lang_ir_set_exp(LangIr *ir, int exp_id);

/* 位置标记表（只在带 `%line` 的输入上非空）。 */
void lang_srcmap_push(LangSrcMap *m, int pp_line, int src_line, const char *file, const char *chain,
                      bool in_macro, const LangMacroDef *defs, size_t n_defs,
                      const LangMacroAt *ats, size_t n_ats);

/* 清空位置表（连 `defs`/`ats` 数组一起释放；字符串借用 LangPool，不单独
 * free）。 */
void lang_srcmap_clear(LangSrcMap *m);

/* 目标 `.pp` 行对应的标记；没有（或表为空）返回 NULL。 */
const LangSrcMark *lang_srcmap_find(const LangSrcMap *m, int pp_line);

/* ADR-0098：诊断重映射命中时记下当前标记；trace 钩子调用
 * `lang_srdefs_trace()` 发 PP105。线程局部，与 diag 的钩子同生命周期。
 * 放在这里是因为 `lang_exec` 与 `lang_run` 分阶段共用同一个 trace 槽。 */
void lang_srcmap_set_active(const LangSrcMark *mk);
void lang_srdefs_trace(void);

/* 按行扫一遍记号流，把 `%line` 标记建成位置表（ADR-0095 D2）。**必须在
 * parse 之前调用**——parse 阶段的 `PA…` 诊断也要查这张表。标记独占一行，
 * 所以取「同行、到换行或分号为止」的切口就够，不需要完整语句切分。遇到
 * 形态不对的标记就**停止建表**（后面一行都不再映射），把报错留给执行器：
 * `AS240` 只在那一处发。 */
void lang_srcmap_build(const LangTokVec *tv, LangPool *pool, LangSrcMap *map);

/* 追加一条语句并接管 toks 的所有权（n 为 0 时不追加，直接释放）。 */
void lang_ir_push(LangIr *ir, LangTok *toks, size_t n, int line, int col);
void lang_ir_push_at(LangIr *ir, const char *file, LangTok *toks, size_t n, int line, int col);

/* 追加一条**别名**语句：数组归调用方（通常是 LangModule.toks），IR 不释放
 * 它。要求该数组晚于 ir 释放（ADR-0038 D5）。 */
void lang_ir_push_slice(LangIr *ir, const LangTok *toks, size_t n, int line, int col);
void lang_ir_push_slice_at(LangIr *ir, const char *file, const LangTok *toks, size_t n, int line,
                           int col);

/* 追加一条 #assert 节点（ADR-0250 D3）：接管 toks 所有权，零字节、不发射。 */
void lang_ir_push_assert_at(LangIr *ir, const char *file, LangTok *toks, size_t n, const char *msg,
                            int line, int col);

/* Record a deduplicated dependency path (interned in LangPool) for -M output (ADR-0241 D2). */
void lang_ir_add_dep(LangIr *ir, const char *path);

/* 标记（`%line`）语句的解析状态（ADR-0095 D3）。判据只有这一份：建表
 * 阶段（`lang_run`）与执行器（`lang_exec`）都走 `lang_srcmark_parse()`，
 * 免得「表里没有、执行器认」这种漂移。 */
typedef enum {
    LANG_SRCMARK_NOT_MARKER = 0, /* 不是标记语句，调用方照常处理 */
    LANG_SRCMARK_OK,             /* 解析成功，out 有效 */
    LANG_SRCMARK_BAD             /* 是标记但形态不对，err 里有现成文案 */
} LangSrcMarkStatus;

/* 一条语句是否长得像标记（`%` + 标识符 `line`，大小写不敏感）。 */
bool lang_srcmark_looks_like(const LangTok *v, size_t n);

/* 解析一条标记语句，v/n 为**一条语句**的记号切片。
 *
 * 成功时把 `src_line`/`file`/`chain`/`in_macro` 写进 out（文本驻留 pool，
 * `out->pp_line` 由调用方填）。失败（`LANG_SRCMARK_BAD`）时把
 * `malformed source marker: …` 的**完整文案**写进 err、出错记号的下标写进
 * `bad_idx`；两个出参都可为 NULL（只关心成败的调用方传 NULL）。 */
LangSrcMarkStatus lang_srcmark_parse(const LangTok *v, size_t n, LangPool *pool, LangSrcMark *out,
                                     size_t *bad_idx, SBuf *err);

/* 渲染为规范化汇编文本：每条语句一行，记号之间以单个空格分隔。 */
void lang_ir_render(const LangIr *ir, SBuf *out);

#endif /* TATUM_LANG_IR_H */
