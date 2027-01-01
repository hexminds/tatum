/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_CLI_INTERNAL_H
#define TATUM_CLI_INTERNAL_H

/* 命令行前端的跨阶段共享模型（TC-265）。
 *
 * `cli_main` 被拆成参数解析、配置合并、运行分派三个阶段；三个阶段之间
 * 只通过本文件的 `CliArgs` 传递状态。公共入口仍是 `cli.h` 的 `cli_main`。 */

#include "cli.h"

#include "config.h"
#include "diag_suppress.h"
#include "tatum/tatum.h"
#include "theme.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* 带样式的诊断 sink（ADR-0103 D5）：格式由 diag_render_default 独家决定，
 * 关闭时与默认 sink 逐字节相同。user 指向本文件的 CliDiagCtx。 */
typedef struct {
    const TatumTheme *theme;
    int enabled;
} CliDiagCtx;

/* 警告提升的 CLI 累积状态（ADR-0100 D1/D4）。规格字串带前导 '-' 表示
 * 取消提升；全局档 last-write-wins，规格级精确码覆盖前缀。 */
typedef struct {
    int all; /* -1：未指定；0：-Wno-error；1：-Werror */
    char specs[TATUM_MAX_SUPPRESS][7];
    int n_specs;
} WarnCli;

/* cli_main 各阶段共享的状态；字段名沿用拆分前的局部变量名。 */
typedef struct {
    const char *input;
    const char *output;
    const char **incdirs;
    int n_incdirs;
    const char **defines;
    int n_defines;
    bool line_markers;
    bool debug_info;
    bool dependencies;
    bool emit_dep_file;                 /* -MD: assemble and emit .d file (ADR-0267) */
    const char *dep_file;               /* -MF <file> */
    const char *dep_target;             /* -MT <target> */
    char prefix;                        /* 0 表示命令行未指定，沿用配置文件/默认 */
    char comment;                       /* 0 表示命令行未指定 */
    int comment_keep_priority;          /* -1 表示命令行未指定 */
    int whitespace_preserve;            /* -1 表示命令行未指定 */
    int empty_ws_drop;                  /* -1 表示命令行未指定 */
    int comment_nesting;                /* -1 表示命令行未指定 */
    int max_depth;                      /* 0 表示命令行未指定 */
    int max_include;                    /* 0 表示命令行未指定 */
    int max_rep;                        /* 0 表示命令行未指定 */
    int max_errors;                     /* 0 表示命令行未指定 */
    int read_buffer;                    /* -1 表示命令行未指定；0 = 按行读入 */
    unsigned long long max_input_bytes; /* 单文件输入字节上限；0 = 不限制 */
    bool max_input_bytes_set;
    unsigned long long max_line_bytes; /* 单行字节上限（不含换行）；0 = 不限制 */
    bool max_line_bytes_set;
    char suppress_cli[TATUM_MAX_SUPPRESS][6]; /* --suppress 累积（ADR-0057） */
    int n_suppress_cli;
    WarnCli warn_cli;            /* -W/-w 提升层（ADR-0100） */
    int branch_relax;            /* -1 表示命令行未指定 */
    int opt_level;               /* -O 档位：TATUM_OPT_FULL（0，默认）、
                                  * TATUM_OPT_NONE（-O0）或 TATUM_OPT_IMM
                                  * （-O1），ADR-0213 */
    int number_overflow;         /* -1 表示命令行未指定 */
    int syntax;                  /* 语法方言（ADR-0074），默认 tatum */
    int compat;                  /* 编码兼容（ADR-0162 D3），默认无 */
    unsigned long long rom_size; /* ASM86 ROM 映像（ADR-0162） */
    int rom_fill;                /* -1 = 未指定 */
    int rom_checksum;
    int show_config; /* 0=无，1=默认配置，2=实际配置 */
    int color_mode;  /* 配色（ADR-0103 D2） */
    bool color_given;
    const char *theme_path;
    bool no_theme;
    bool show_colors;
    bool show_suppressed; /* ADR-0059：末尾补一条抑制统计 */
    bool preprocess_only; /* -E/--preprocess：停在宏展开阶段（ADR-0260 D4） */
    bool no_preprocess;   /* --no-preprocess：汇编已展开输入（nasm/masm/asm86） */
    bool emit_asm;
    bool dump_tokens;
    int emit_doc; /* -1：关闭；否则 TATUM_DOC_* （ADR-0253 D5） */
    const char *list_file;
    char *derived_output; /* 派生产物名（ADR-0072 D2），需 free */
    bool output_stdout;   /* -o - ：用户点名要 stdout，不派生 */
    bool disasm;
    bool disasm_flat;          /* --disasm-flat: force flat-binary decoding (ADR-0304) */
    bool disasm_symbols;       /* --disasm-symbols: opt-in label rows (ADR-0305) */
    bool disasm_bits_explicit; /* --disasm-bits supplied: implies flat mode */
    bool disasm_base_explicit; /* --base supplied: implies flat mode */
    int disasm_bits;
    uint64_t disasm_base;
    const char *explain_text;  /* --explain: inline one-instruction text (NULL = off, ADR-0310) */
    const char *explain_bytes; /* --explain-bytes: hex byte string (NULL = off, ADR-0310) */
    bool report_isa;        /* --report-isa: minimum-ISA audit report mode (NULL = off, ADR-0311) */
    const char *target_cpu; /* --target-cpu <name>: audit target model (requires --report-isa) */
    int format;
    const char *opt_level_arg; /* -O 的原始取值，最后生效（ADR-0091） */
    const char *config_path;
    bool no_config;

    /* 配置合并阶段产出 */
    TatumTheme theme;
    CliDiagCtx diag_ctx;
    TatumConfig cfg;
    bool color_out;
    bool color_err;
} CliArgs;

/* 把 CliArgs 置为拆分前 cli_main 局部变量的初值。 */
void cli_args_init(CliArgs *a);

/* 阶段 1：遍历选项表、累积字段并做与合并无关的用法校验。
 * 返回 -1 表示继续；>= 0 表示最终退出码（已输出对应文本/诊断）。 */
int cli_parse_args(CliArgs *a, int argc, char **argv);

/* 阶段 2：主题/配色、配置文件加载与「命令行 > 文件 > 默认」合并、
 * `--show-config`。返回语义同上。 */
int cli_resolve_config(CliArgs *a);

/* 阶段 3：反汇编执行、前端归一化、输出名派生、前端用法校验与运行分派。
 * 返回语义同上。 */
int cli_run(CliArgs *a);

/* 由 cli_args.c 提供、cli_config.c 复用的抑制规格工具（ADR-0057）。 */
void usage(FILE *out);
DiagSuppressStatus parse_suppress_value(const char *arg, char (*dst)[6], int *n, char *bad,
                                        size_t badlen);
DiagSuppressStatus merge_suppress(TatumConfig *cfg, char (*src)[6], int n);
void report_suppress_error(DiagSuppressStatus st, const char *bad);

#endif /* TATUM_CLI_INTERNAL_H */
