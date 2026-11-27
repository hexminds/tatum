#include "console.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static bool g_done;      /* 只做一次：之后的调用不再动代码页 */
static bool g_have_out;  /* 输出代码页是否被本模块改过（决定要不要恢复） */
static bool g_have_in;
static UINT g_saved_out;
static UINT g_saved_in;

static void console_restore(void) {
    if (g_have_out) {
        SetConsoleOutputCP(g_saved_out);
        g_have_out = false;
    }
    if (g_have_in) {
        SetConsoleCP(g_saved_in);
        g_have_in = false;
    }
}

/* 流是否连的是控制台：`GetConsoleMode` 能拿到模式即是。
 * 重定向到文件/管道时 `_get_osfhandle` 给的是文件句柄，该调用失败。 */
static bool stream_is_console(FILE *f) {
    intptr_t raw = _get_osfhandle(_fileno(f));
    DWORD    mode = 0;

    if (raw == -1) {
        return false;
    }
    return GetConsoleMode((HANDLE)raw, &mode) != 0;
}

bool tatum_console_utf8(void) {
    bool changed = false;

    if (g_done) {
        return false;
    }
    g_done = true;

    /* 代码页是**控制台**的状态，不是某个流的属性：三个标准流里只要有一个
     * 挂在控制台上，切换就作用在同一个控制台上。这样 stdout 被重定向、
     * stderr 仍在控制台时（`tatum x.asm > out.bin` 报错）也覆盖得到。 */
    if (stream_is_console(stdout) || stream_is_console(stderr) ||
        stream_is_console(stdin)) {
        UINT cp = GetConsoleOutputCP();
        if (cp != CP_UTF8 && SetConsoleOutputCP(CP_UTF8) != 0) {
            g_saved_out = cp;
            g_have_out = true;
            changed = true;
        }
    }
    /* 输入侧只为 `fgets` 回退路径：raw 模式走 `ReadConsoleInputW`，拿到的是
     * UTF-16 码元，与代码页无关；行模式下控制台按输入代码页把按键换成字节，
     * 不切就会把 GBK 字节喂给按 UTF-8 解析的前端。 */
    if (stream_is_console(stdin)) {
        UINT cp = GetConsoleCP();
        if (cp != CP_UTF8 && SetConsoleCP(CP_UTF8) != 0) {
            g_saved_in = cp;
            g_have_in = true;
            changed = true;
        }
    }

    if (changed) {
        atexit(console_restore);
    }
    return changed;
}

#else /* POSIX */

/* 终端就是字节流：我们写的 UTF-8 字节原样到达，由终端与 locale 决定怎么
 * 显示。改 locale 或 `stty` 不是汇编器的职责，故什么都不做。 */
bool tatum_console_utf8(void) {
    return false;
}

#endif
