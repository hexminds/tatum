/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_PREPROC_H
#define TATUM_PREPROC_H

#include "lexer.h"
#include "macro.h"
#include "pragma.h"
#include "strutil.h"
#include "tatum/tatum.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* 内置默认上限见 tatum.h 的 TATUM_DEFAULT_MAX_*（可由配置键
 * max-depth/max-include/max-rep 与命令行覆盖） */
#define TATUM_USE_PKG_COUNT 6

struct CondFrame;
struct MacroFrame;
struct RepFrame;
struct TraceFrame;
struct MasmState;

/* 上下文栈的一层（ADR-0079 D1）。
 * number 是创建序号，`%$name` 未命中局部宏时降级为标识符
 * `..@<number>.<name>`；locals 是本层 `%define %$name` 的命名空间
 * （大小写敏感，与全局 ms_find 的两趟查找不同）。 */
typedef struct {
    char *name; /* NULL = 匿名上下文 */
    unsigned long number;
    MacroStore *locals;
} PPCtx;

typedef struct {
    MacroStore *macros;  /* 单行宏命名空间（%define 系列、字符串指令） */
    MacroStore *mmacros; /* 多行宏命名空间（%macro 系列） */
    const char *const *include_dirs;
    int n_include_dirs;
    char prefix;                               /* 指令前缀，默认 '%' */
    TatumComment comments[TATUM_MAX_COMMENTS]; /* 注释规则表 */
    int n_comments;                            /* 注释规则条数 */
    int comment_keep_priority;                 /* 非 0：注释冲突时保留性优先 */
    int whitespace_preserve;                   /* 非 0：原地替换，保留原始空白 */
    int empty_ws_drop;                         /* 非 0：空宏展开后删除其后的空白 */
    int comment_nesting;                       /* 非 0：块注释支持嵌套 */
    int max_depth;                             /* 宏展开递归上限 */
    int max_include;                           /* %include 嵌套上限 */
    int max_rep;                               /* %rep 单次迭代上限 */
    int read_buffer;                           /* 环形读缓冲初始容量；0 = 按行读入 */
    unsigned long long max_input_bytes;        /* 单文件输入字节上限；0 = 不限制（ADR-0301） */
    unsigned long long max_line_bytes; /* 单行字节上限（不含换行）；0 = 不限制（ADR-0301） */
    FILE *out;                         /* 文件出口；为 NULL 时写 out_mem */
    SBuf *out_mem;                     /* 内存出口（两段流水线的中间结果，ADR-0071 D3） */
    int include_depth;
    bool fatal;        /* %fatal 置位：立即终止后续处理 */
    bool aliases_off;  /* %aliases off：%defalias 别名不再展开 */
    bool sane_empty;   /* %pragma preproc sane_empty_expansion：只记账，
                        * tatum 的多行宏实参切分只有一种口径（ADR-0078 D5） */
    bool line_changed; /* 当前行是否被展开修改（内部状态） */
    /* 正在展开的宏栈（防止自递归展开） */
    const Macro **exp_stack;
    size_t n_exp, cap_exp;
    /* 条件指令栈（%if 系列） */
    struct CondFrame *conds;
    size_t n_cond, cap_cond;
    /* 多行宏/%rep 执行上下文 */
    struct MacroFrame *mframe;
    struct RepFrame *rep;
    /* 诊断回溯帧（多行宏、单行宏展开与 %rep 迭代） */
    struct TraceFrame *trace;
    unsigned long macro_serial; /* %% 局部标签序号 */
    int cur_line;               /* 当前执行的逻辑行号（__LINE__ 预定义宏） */
    /* %line 的报告用位置（ADR-0078 D6）：只影响诊断/清单/行标记，不影响字节。
     * 作用域是当前文件，pp_do_stream() 进出时清零与还原。 */
    int line_off;         /* 显示行号 = 物理行号 + line_off */
    int line_inc;         /* 每行递增量（%line n+m 的 m，缺省 1） */
    char *line_file;      /* 显示用文件名（%line n file 的 file；NULL = 流名） */
    const char *cur_path; /* 当前在读文件的真实路径（%include 相对搜索用） */
    int64_t counter;      /* 单调递增计数（__COUNTER__ 预定义宏） */
    int bits;             /* 当前模式 16/32/64（%selbits() 用，ADR-0077 D7） */
    /* 标准宏族（ADR-0080）：`__?…?__` 要报的构建期事实 */
    const char *ofmt; /* 输出格式名（"bin"/"elf64"…，`__?OUTPUT_FORMAT?__`） */
    int pass;         /* `__?PASS?__`：3 = 只预处理，2 = 终趟 */
    char *sect;       /* 当前节名（`__?SECT?__`），默认 ".text" */
    /* 会改产物的 `%pragma` 开关（ADR-0094 D6）：由调用方持有、这里只写。
     * NULL 表示没人接收（只预处理，或单元测试直接建 PP），此时 pragma
     * 照常接受但不记状态。 */
    TatumPragmas *pragmas;
    /* smartalign 的宏体在 `%assign` 里要求 `$`/`$$` 的当前值（ADR-0081 D7）。
     * 只在加载 smartalign 后由输出语句做轻量记账，普通路径不用。 */
    int64_t loc;
    /* 标准宏包（ADR-0081）：每个包一个加载标志；masm_loaded 打开
     * MASM `ptr`/`flat` 的记号改写，避免影响通用路径。 */
    bool use_loaded[TATUM_USE_PKG_COUNT];
    bool masm_loaded;
    bool loading_package; /* 正在执行内嵌包源码：NASM 对 %unmacro 未定义不告警 */
    /* 行标记（--line-markers） */
    bool line_markers;
    bool have_last_marker;
    char *last_marker_file;
    char *last_marker_chain; /* 上次标记的展开链文本（空串 = 顶层，ADR-0064） */
    char *last_marker_defs;  /* 上次标记的定义处附注字段（ADR-0098） */
    char *last_marker_ats;   /* 上次标记的调用点附注字段（ADR-0106） */
    int last_marker_line;
    /* 预处理清单（-l，ADR-0070）：非 NULL 时每条输出语句追加一行。
     * 与 line_markers 完全独立——清单要每行的来源，marker 要变化的来源。 */
    SBuf *listing;
    int src_line;        /* 当前输出语句的逻辑行号 */
    char *src_file;      /* 当前输出语句的来源文件 */
    char *src_chain;     /* 当前输出语句的展开链文本（空串 = 顶层） */
    char *list_cur_file; /* 清单里最近一次打出的 `; file` 标记 */
    /* 上下文栈（%push/%pop/%repl，ADR-0079 D1） */
    PPCtx *ctx;
    size_t n_ctx, cap_ctx;
    unsigned long ctx_serial; /* 上下文创建序号（与 macro_serial 独立） */
    /* 栈帧状态（%stacksize/%arg/%local，ADR-0079 D5）：**全局**、不进
     * 上下文帧，与 NASM 的静态变量等价。 */
    int sf_stacksize;   /* 参数/局部量的对齐粒度：flat 4、flat64 8、small/large 2 */
    int sf_argoff;      /* 下一个参数的偏移（%arg 累加，%stacksize 重置） */
    int sf_localoff;    /* 已分配的局部量总和（%local 取负后定义） */
    const char *sf_ptr; /* 基址寄存器名："ebp" / "rbp" / "bp" */
    /* 依赖列表（主输入、%include 与 %depend），保持首次出现顺序并去重 */
    char **deps;
    size_t n_deps, cap_deps;
    /* MASM 方言预处理器（ADR-0231 D3）：masm 非 0 时 exec_line 走
     * preproc_masm.c 的文本层分支；状态惰性创建，NASM 路径不分配。 */
    int masm;
    struct MasmState *masm_state;
} PP;

void pp_init(PP *pp, FILE *out);
void pp_destroy(PP *pp);
void pp_set_include_dirs(PP *pp, const char *const *dirs, int n);
/* 构建期事实（ADR-0080）：`__?OUTPUT_FORMAT?__` 与 `__?PASS?__` 取值。
 * 不设时默认 bin / 3（只预处理），单元测试按默认值断言。 */
void pp_set_output_format(PP *pp, const char *name);
void pp_set_pass(PP *pp, int pass);
/* 会改产物的 `%pragma` 接收者（ADR-0094 D6）：NULL = 不记状态。 */
void pp_set_pragmas(PP *pp, TatumPragmas *pragmas);
/* MASM 方言预处理器开关（ADR-0231 D3）：非 0 时按 MASM 的宏/条件/重复块
 * 语法处理；0（默认）保持 NASM 语义。 */
void pp_set_masm(PP *pp, int on);
bool pp_define_cmdline(PP *pp, const char *def); /* "name" 或 "name=value" */
bool pp_process_file(PP *pp, const char *path);
/* 处理已打开的输入流；name 用于诊断与 %include 相对搜索。不关闭 fp。 */
bool pp_process_stream(PP *pp, FILE *fp, const char *name);

/* 以下接口供单元测试与未来库化使用 */

/* 对记号流原地展开；depth 传 0 */
bool pp_expand(PP *pp, const char *file, TokVec *tv, int depth);
/* 若首记号为指令则处理并返回 true（未知指令报错并消费），否则返回 false */
bool pp_directive(PP *pp, const char *file, TokVec *tv);
/* 渲染记号流到字符串（不含换行），记号间空白归一化为单空格 */
void pp_render(const TokVec *tv, char prefix, SBuf *out);
/* 渲染记号流到字符串（不含换行），按记号的原始空白数量输出（原地替换） */
void pp_render_preserve(const TokVec *tv, char prefix, SBuf *out);

#endif /* TATUM_PREPROC_H */
