/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_COMPAT_H
#define TATUM_COMPAT_H

/* 跨平台兼容层 */
#include <stdbool.h>
#include <stdio.h>

#ifdef _WIN32
#include <io.h>
#include <string.h>
#include <wchar.h>
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <strings.h>
#include <unistd.h>
#endif

/* 流是否连终端。交互式前端（`tatum-dbg`）只用它决定要不要打印提示符：
 * 管道输入时输出必须是纯结果，否则脚本无法逐行比对（ADR-0052 D6）。 */
static inline int tatum_isatty(FILE *f) {
#ifdef _WIN32
    return _isatty(_fileno(f));
#else
    return isatty(fileno(f));
#endif
}

/* ==== UTF-8 路径与命令行（ADR-0252）====
 *
 * 内部一切路径/文本都是 UTF-8 字节。这些封装把「UTF-8 ↔ 平台原生」的转码
 * 收敛到一处：Windows 下窄字节 ANSI 接口（fopen / _fullpath / _stat64 /
 * main 的 argv）会按 ANSI 代码页（936）解释，非 ASCII 路径在入口即丢字符，
 * 必须绕到宽接口再按 CP_UTF8 转；POSIX 下路径本就是 UTF-8 字节，直接透传。 */

/* 以 UTF-8 路径打开文件。Windows 下转宽走 _wfopen，POSIX 直接 fopen。 */
FILE *fopen_utf8(const char *path, const char *mode);

/* 取规范化绝对路径（UTF-8）。返回 malloc 分配的字符串，失败返回 NULL，
 * 调用方 free。Windows 用 _wfullpath，POSIX 用 realpath。 */
char *tatum_fullpath_utf8(const char *path);

/* path 是否存在且为普通文件。Windows 用 _wstat64，POSIX 用 stat。 */
bool tatum_stat_isreg(const char *path);

/* 以 UTF-8 取命令行参数。Windows 用 GetCommandLineW + CommandLineToArgvW
 * 转 UTF-8（绕过窄 main 的 ANSI 转换）；POSIX 下 argv 本就是 UTF-8，原样
 * 返回。*out_argc 填参数个数。返回的 argv 必须用 tatum_argv_free 释放
 * （Windows 上是新分配的数组，POSIX 上是原 argv，free 为空操作）。 */
char **tatum_argv_utf8(int argc, char **argv, int *out_argc);
void tatum_argv_free(char **argv);

#ifdef _WIN32
/* UTF-8 窄字符串 <-> UTF-16 宽字符串。返回 malloc 分配的缓冲区（含结尾
 * NUL），失败返回 NULL，调用方 free。供需宽 API（MoveFileExW 等）的调用点
 * 使用。 */
wchar_t *tatum_utf8_to_wide(const char *s);
char *tatum_wide_to_utf8(const wchar_t *w);
#endif

#endif /* TATUM_COMPAT_H */
