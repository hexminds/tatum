/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 批处理反汇编入口（`tatum --disasm`，ADR-0053 D8）。 */
#ifndef TATUM_DISASM_CMD_H
#define TATUM_DISASM_CMD_H

#include <stdint.h>
#include <stdio.h>

#include "theme.h"

/* 把 path 指向的文件按 flat binary 反汇编到 out。
 *
 * path 为 "-" 时读标准输入。bits 取 16/32/64；base 是镜像起始地址
 * （`org` 语义），只影响分支目标的渲染。成功返回 0，读文件失败返回 1。
 *
 * suppress / n_suppress 是**已校验过**的抑制规格（ADR-0058 D5：三来源在
 * cli 侧并集后才进来），用于关掉 DS 诊断；为 NULL 时不抑制。
 * show_suppressed 非 0 时，返回前在 stderr 补一条抑制统计（`CL020`，
 * ADR-0059 D5）——必须在解绑本函数自建的 Diag 之前做，否则计数已丢。
 *
 * theme 为 NULL 或 color_out/color_err 为 0 时输出与上色前逐字节相同
 * （ADR-0103 D5）：`--disasm` 的行仍走 `print_row` 快路径，诊断仍走
 * 无样式渲染。 */
int disasm_run_file(const char *path, int bits, uint64_t base, FILE *out,
                    const char *const *suppress, int n_suppress, int show_suppressed,
                    const TatumTheme *theme, int color_out, int color_err);

/* Variant with per-file input-byte ceiling (0 = unlimited, ADR-0301). */
int disasm_run_file_limited(const char *path, int bits, uint64_t base, FILE *out,
                            const char *const *suppress, int n_suppress, int show_suppressed,
                            const TatumTheme *theme, int color_out, int color_err,
                            unsigned long long max_input_bytes);

/* Container-aware entry for `tatum --disasm` (ADR-0304 / TC-517).
 *
 * When `flat_mode` is 0 and the input starts with a recognised Mach-O / ELF /
 * PE(COFF) magic, decodes executable code sections at the container's width
 * and virtual addresses. Otherwise (including malformed container headers and
 * when `flat_mode` is non-zero) behaves exactly like `disasm_run_file_limited`.
 * When `show_symbols` is non-zero, emits plain `ADDR  NAME:` label rows before
 * the instruction at each symbol address (ADR-0305 / TC-520). */
int disasm_run_auto_limited(const char *path, int flat_mode, int show_symbols, int bits,
                            uint64_t base, FILE *out, const char *const *suppress, int n_suppress,
                            int show_suppressed, const TatumTheme *theme, int color_out,
                            int color_err, unsigned long long max_input_bytes);

#endif /* TATUM_DISASM_CMD_H */
