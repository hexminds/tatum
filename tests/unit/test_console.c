/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Console code-page alignment test (TC-147 / BUG-095 / TC-539).
 *
 * When attached to a real Windows console, tatum_console_utf8() switches the
 * console output code page to CP_UTF8 (never _O_U8TEXT, which fastfails on
 * narrow stdio under MSVC UCRT) and switches the input code page to CP_UTF8
 * when stdin is a console; both are restored via atexit. Redirected streams
 * are left alone.
 *
 * Automated properties:
 *   1. Output code page becomes CP_UTF8 iff any standard stream is a console.
 *   2. Input code page becomes CP_UTF8 iff stdin is a console.
 *   3. Narrow stdio writes to stdout/stderr succeed after initialization.
 *   4. Subsequent calls return false; POSIX always returns false.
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

static bool stream_is_console(FILE *f) {
    intptr_t raw = _get_osfhandle(_fileno(f));
    DWORD mode = 0;

    return raw != -1 && GetConsoleMode((HANDLE)raw, &mode) != 0;
}

static void codepage_property(void) {
    UINT in_before = GetConsoleCP();
    UINT out_before = GetConsoleOutputCP();
    bool console_in = stream_is_console(stdin);
    bool console_any = console_in || stream_is_console(stdout) || stream_is_console(stderr);
    (void)tatum_console_utf8();
    UINT in_after = GetConsoleCP();
    UINT out_after = GetConsoleOutputCP();

    /* BUG-095 / TC-539: narrow stdio must remain valid after console init. */
    CHECK(fputs("", stdout) >= 0);
    CHECK(fputs("", stderr) >= 0);

    if (console_any) {
        CHECK(out_after == CP_UTF8);
    } else {
        CHECK(out_after == out_before);
    }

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
