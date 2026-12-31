/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Console code-page alignment test (TC-147 / ADR-0252).
 *
 * The platform boundary is deliberately asymmetric: stdout/stderr use UCRT's
 * _O_U8TEXT on console handles but never change GetConsoleOutputCP(); stdin is
 * the only stream whose console input code page is switched to CP_UTF8, and
 * only when stdin is actually a console. Redirected streams are left alone.
 *
 * Automated properties:
 *   1. The output code page is unchanged across tatum_console_utf8().
 *   2. The input code page becomes CP_UTF8 only for console stdin; otherwise it
 *      stays at its previous value.
 *   3. The first Windows call returns true (best-effort hint), later calls
 *      return false; POSIX always returns false.
 *
 * Real-terminal rendering and atexit restoration remain manual checks. */

#include "test.h"

#include "console.h"

#include <stdbool.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <io.h>
#include <stdint.h>
#include <stdio.h>

static bool stdin_is_console(void) {
    intptr_t raw = _get_osfhandle(_fileno(stdin));
    DWORD mode = 0;

    return raw != -1 && GetConsoleMode((HANDLE)raw, &mode) != 0;
}

static void codepage_property(void) {
    UINT in_before = GetConsoleCP();
    UINT out_before = GetConsoleOutputCP();
    bool console_in = stdin_is_console();
    bool changed = tatum_console_utf8();
    UINT in_after = GetConsoleCP();
    UINT out_after = GetConsoleOutputCP();

    /* ADR-0252 D3: output is a per-stream mode, never a code-page switch. */
    CHECK(out_after == out_before);
    CHECK(changed);

    if (console_in) {
        CHECK(in_after == CP_UTF8);
    } else {
        CHECK(in_after == in_before);
    }
}
#else
static void codepage_property(void) { CHECK(!tatum_console_utf8()); }
#endif

static void idempotent(void) {
    (void)tatum_console_utf8();
    /* Already initialized: the second and third calls do nothing. */
    CHECK(!tatum_console_utf8());
    CHECK(!tatum_console_utf8());
}

static void run_tests(void) {
    codepage_property();
    idempotent();
}

TEST_MAIN()
