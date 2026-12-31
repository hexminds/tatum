/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_CONFIG_H
#define TATUM_CONFIG_H

#include "tatum/tatum.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* 未指定 --config/--no-config 时在当前目录尝试读取的默认配置文件 */
#define CONFIG_DEFAULT_FILE "tatum.jsonc"

/* 配置文件内容（扁平 JSONC 对象）。字段均为内置默认值。 */
typedef struct {
    TatumComment comments[TATUM_MAX_COMMENTS]; /* 注释规则表 */
    int n_comments;                            /* 规则条数 */
    char directive_prefix;                     /* 指令前缀，默认 '%' */
    int line_markers;                          /* 非 0：输出行前写出 %line 标记 */
    int comment_keep_priority;                 /* 非 0：注释冲突时优先可保留规则 */
    int whitespace_preserve;                   /* 非 0：保留原始空白（原地替换） */
    int empty_ws_drop;                         /* 非 0：空宏展开后删除其后的空白 */
    int comment_nesting;                       /* 非 0：块注释支持嵌套 */
    int max_depth;                             /* 宏展开递归上限 */
    int max_include;                           /* %include 嵌套上限 */
    int max_rep;                               /* %rep 单次迭代上限 */
    int read_buffer;                           /* 预处理环形读缓冲容量；
                                                * 0 = 按行读入（ADR-0096） */
    unsigned long long max_input_bytes;        /* 单文件输入字节上限；0 = 不限制（ADR-0301） */
    unsigned long long max_line_bytes;    /* 单行字节上限（不含换行）；0 = 不限制（ADR-0301） */
    int debug_info;                       /* 非 0：输出 DWARF 调试信息
                                           * （ADR-0099 / TC-136） */
    int branch_relax;                     /* 分支位移策略：
                                           * TATUM_BRANCH_RELAX_AUTO/NONE */
    int number_overflow;                  /* 收窄点越界策略（ADR-0068）：
                                           * TATUM_NUMBER_OVERFLOW_ERROR/WARN */
    char suppress[TATUM_MAX_SUPPRESS][6]; /* 抑制规格（ADR-0057）：
                                           * "AS014"（码）或 "AS"（前缀） */
    int n_suppress;                       /* 抑制规格条数 */
} TatumConfig;

typedef enum {
    CONFIG_OK = 0,
    CONFIG_NOT_FOUND, /* 文件不存在（仅 load_file 返回） */
    CONFIG_ERROR      /* 文件无法读取或内容非法 */
} ConfigStatus;

/* 配置错误：line 为 1 起始的行号；与具体行无关时为 0。 */
typedef struct {
    int line;
    char message[256];
} ConfigError;

/* 恢复内置默认配置 */
void config_defaults(TatumConfig *cfg);

/* 读取并解析配置文件。
 * 返回 CONFIG_NOT_FOUND 表示文件不存在（cfg 保持调用前的值）；
 * 返回 CONFIG_ERROR 时 err 中为具体原因。 */
ConfigStatus config_load_file(const char *path, TatumConfig *cfg, ConfigError *err);

/* 解析 JSONC 文本（供单元测试）。text 须以 '\0' 结尾。
 * 支持 // 行注释、块注释、尾逗号与 UTF-8 BOM；不允许 \u 转义。 */
ConfigStatus config_parse_text(const char *text, TatumConfig *cfg, ConfigError *err);

/* 校验注释表：起始符不得重复，起始符首字符不得等于指令前缀。
 * 供命令行覆盖配置后复检。 */
bool config_comments_valid(const TatumConfig *cfg, ConfigError *err);

/* 字符校验：可为单个可打印 ASCII 字符。
 * 注释符额外允许 '#'；指令前缀沿用既有命令行规则。 */
bool config_comment_char_ok(char c);
bool config_prefix_char_ok(char c);

/* 以 JSON 形式输出配置到 fp（格式可被 config_parse_text 重新读取）。
 * 用于 --show-config default/actual。 */
void config_print(FILE *fp, const TatumConfig *cfg);

#endif /* TATUM_CONFIG_H */
