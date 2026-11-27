/* 控制台代码页对齐的单测（TC-147，修 BUG-026）。
 *
 * 被测的是一条**环境适配**：把 Windows 控制台的输出/输入代码页切到 UTF-8，
 * 且对重定向的流一点不碰。它的可见效果（中文不再乱码）只能在真控制台里
 * 人工验证，这里能钉住的是可自动化的三条性质：
 *
 *   1. 调用前后 `GetConsoleOutputCP()` 要么不变、要么正好变成 `CP_UTF8`，
 *      绝不出现「改成别的代码页」。测试进程是否挂着控制台由运行环境决定
 *      （CTest 的 stdout 是管道，但 stdin 可能仍是控制台），所以不能写死
 *      期望值。
 *   2. 幂等：重复调用返回 `false`——返回值语义是「**本次**是否改了代码页」，
 *      不是「现在是不是 UTF-8」。
 *   3. POSIX 上恒为 `false`（终端就是字节流，编码由 locale 决定）。
 *
 * 不在覆盖范围内：`atexit` 的恢复路径与真实渲染效果，归真终端人工验收。 */

#include "test.h"

#include "console.h"

#include <stdbool.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

static void codepage_property(void) {
#if defined(_WIN32)
    UINT before = GetConsoleOutputCP();
    bool changed = tatum_console_utf8();
    UINT after = GetConsoleOutputCP();

    /* 只允许两种结果：没动，或切到 UTF-8。 */
    CHECK(after == before || after == CP_UTF8);
    /* 返回值与实际状态必须一致：说改了，就必须真的改成 UTF-8。 */
    if (changed) {
        CHECK(after == CP_UTF8);
    }
#else
    CHECK(!tatum_console_utf8());
#endif
}

static void idempotent(void) {
    (void)tatum_console_utf8();
    /* 已做过：第二、第三次都不再改动。 */
    CHECK(!tatum_console_utf8());
    CHECK(!tatum_console_utf8());
}

static void run_tests(void) {
    codepage_property();
    idempotent();
}

TEST_MAIN()
