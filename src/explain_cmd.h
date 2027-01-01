/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_EXPLAIN_CMD_H
#define TATUM_EXPLAIN_CMD_H

/* `tatum --explain` / `--explain-bytes`（TC-527 / ADR-0310）：单条指令的
 * 编码解剖与 CPU 门控报告。公共契约见 ADR-0310 D1–D4。 */

#include <stdint.h>
#include <stdio.h>

#include "theme.h"

/* 两个模式二选一（调用方已保证 text 与 hex 不同时给出）。text 非 NULL 走
 * 内存汇编（syntax 来自 TatumConfig 合并结果由调用方传入），hex 非 NULL 走
 * 十六进制解码（bits 来自 --disasm-bits，base 来自 --base）。
 * 成功返回 0；用法/输入诊断返回 2（与 --disasm 的退出码约定一致）。 */
int explain_run(const char *text, const char *hex, int syntax, int bits, uint64_t base, FILE *out,
                const TatumTheme *theme, int color_out, int color_err);

#endif /* TATUM_EXPLAIN_CMD_H */
