/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "console.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static bool g_done;    /* 只做一次：之后的调用不再动代码页 */
static bool g_have_in; /* 输入代码页是否被本模块改过（决定要不要恢复） */
static UINT g_saved_in;

static void console_restore(void) {
    if (g_have_in) {
        SetConsoleCP(g_saved_in);
        g_have_in = false;
    }
}

/* 流是否连的是控制台：`GetConsoleMode` 能拿到模式即是。
 * 重定向到文件/管道时 `_get_osfhandle` 给的是文件句柄，该调用失败。 */
static bool stream_is_console(FILE *f) {
    intptr_t raw = _get_osfhandle(_fileno(f));
    DWORD mode = 0;

    if (raw == -1) {
        return false;
    }
    return GetConsoleMode((HANDLE)raw, &mode) != 0;
}

bool tatum_console_utf8(void) {
    if (g_done) {
        return false;
    }
    g_done = true;

    /* 输出侧（ADR-0252）：只对**真正挂在控制台上**的 stdout/stderr 切
     * UCRT 的 `_O_U8TEXT`。控制台句柄下 CRT 把 UTF-8 窄字节转 UTF-16 走
     * `WriteConsoleW`（显示与代码页无关，936/65001 都正确，且不改输出代码
     * 页）；重定向/管道的句柄**不设模式**，原样输出 UTF-8 字节——同时绕开
     * UCRT 的 `_O_U8TEXT` 写入路径（旧版 UCRT 对非控制台句柄走这条路径会
     * 在 `corecrt_internal_stdio.h` 的写入函数里崩溃）。 */
    if (stream_is_console(stdout)) {
        (void)_setmode(_fileno(stdout), _O_U8TEXT);
    }
    if (stream_is_console(stderr)) {
        (void)_setmode(_fileno(stderr), _O_U8TEXT);
    }

    /* 输入侧：raw 模式走 `ReadConsoleInputW`（UTF-16，与代码页无关），但
     * VT 字节路径 `ReadFile` 与行模式 `fgets` 回退都按**输入代码页**把按键
     * 换成字节；不切 65001 就会把 GBK 字节喂给按 UTF-8 解析的前端。这仍是
     * 控制台全局状态，故记录原值并在退出时恢复（进程被强杀时无法恢复，与
     * 旧实现相同的既有局限）。 */
    if (stream_is_console(stdin)) {
        UINT cp = GetConsoleCP();
        if (cp != CP_UTF8 && SetConsoleCP(CP_UTF8) != 0) {
            g_saved_in = cp;
            g_have_in = true;
        }
    }

    if (g_have_in) {
        atexit(console_restore);
    }
    return true;
}

#else /* POSIX */

/* 终端就是字节流：我们写的 UTF-8 字节原样到达，由终端与 locale 决定怎么
 * 显示。改 locale 或 `stty` 不是汇编器的职责，故什么都不做。 */
bool tatum_console_utf8(void) { return false; }

#endif
