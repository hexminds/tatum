/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_OUTFILE_H
#define TATUM_OUTFILE_H

/* 输出格式的规范名（`TATUM_FORMAT_*` → "bin"/"elf64"/…）。放在这里而不是
 * CLI 里，是因为预处理器也要用：`__?OUTPUT_FORMAT?__` 报的就是它
 * （ADR-0080 D1），而预处理器属于核心库、不链接 CLI。未知值回落 "bin"。 */
const char *tatum_format_name(int format);

/* 输出文件的共享工具：同文件判定、同目录临时路径、原子替换与整段写入。
 * 供 % 前缀预处理器与新语言前端共用，避免重复实现平台相关逻辑。 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* 判断两个路径是否指向同一文件；无法判断时返回 false。要求两个路径都已
 * 存在（POSIX 按 dev/inode、Windows 按规范化路径），因此不能用于「目标
 * 文件尚未创建」的场景。 */
bool outfile_same(const char *a, const char *b);

/* 判断两个路径是否会落到同一个文件，目标不存在时也有效：先按 outfile_same
 * 判定，无法判定再比较规范化后的名字（Windows 用 _fullpath、POSIX 去掉
 * 前导 "./" 后按字面比较）。用于「输出与清单不能同名」这类写前校验。 */
bool outfile_same_path(const char *a, const char *b);

/* 同目录临时输出路径：<output>.tmp；调用方负责 free。 */
char *outfile_temp_path(const char *output);

/* 用临时文件替换目标文件。Windows 使用 MoveFileExW 原子替换；POSIX 的
 * rename 本身即为原子替换。失败时不删除目标文件。 */
bool outfile_commit(const char *temp, const char *output);

/* 将 data[0..len) 写入 output；output 为 NULL 时写标准输出。
 * 失败时经 diag 上报并返回 false；成功后才替换已有目标文件。 */
bool outfile_write_text(const char *output, const char *data, size_t len);

/* 与 outfile_write_text 相同，但按二进制写出：文件以 "wb" 打开，
 * Windows 下标准输出先切换为二进制模式，避免换行转换破坏内容。 */
bool outfile_write_binary(const char *output, const void *data, size_t len);

/* 创建自动清理的临时可读/写二进制流：Windows 走 GetTempPathA +
 * FILE_FLAG_DELETE_ON_CLOSE，避免 UCRT tmpfile() 在非提权/CreateProcessA 下
 * 试图写盘符根目录触发 IO007。 */
FILE *tatum_tmpfile(void);
FILE *tatum_tmpfile_near(const char *hint_path);

#endif /* TATUM_OUTFILE_H */
