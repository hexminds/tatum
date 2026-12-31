/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_JSONC_H
#define TATUM_JSONC_H

/* 扁平 JSONC 的底层扫描原语（TC-266）。
 *
 * `config.c` 与 `theme.c` 各自维护一份「跳过空白/注释」与「匹配
 * true/false 关键字」的实现；这两处在两份实现里语义完全一致，抽到这里，
 * 由调用方保留自己的错误结构、文案与行号含义。
 *
 * 字符串解析**不在此列**：配置允许 `\"`/`\\`/`\/` 且超长截断，主题
 * 拒绝一切转义且超长报错——两者是语义差异，不属于重复。 */

#include <stdbool.h>

typedef enum { JSONC_OK = 0, JSONC_ERR_UNTERMINATED_COMMENT } JsoncStatus;

/* 跳过空白、`//` 行注释与块注释（斜杠星号 ... 星号斜杠），并推进 `*line`。
 * 块注释未闭合时返回 JSONC_ERR_UNTERMINATED_COMMENT，并把注释起始行
 * 写入 `*err_line`（可为 NULL）；`*p` 停在文本末尾。 */
JsoncStatus jsonc_skip_ws(const char **p, int *line, int *err_line);

/* 匹配关键字且其后不是标识符字符（`true`/`false` 值）。 */
bool jsonc_match_word(const char *p, const char *word);

/* 与关键字边界同样的字母/数字判据。 */
bool jsonc_is_alnum(char c);

#endif /* TATUM_JSONC_H */
