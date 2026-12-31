/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "compat.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

/* Separate include block on purpose: shellapi.h needs windows.h first, and
 * clang-format sorts within a block but does not sort across blocks. */
#ifdef _WIN32
#include <shellapi.h>
#include <sys/stat.h>
#else
#include <sys/stat.h>
#endif

FILE *fopen_utf8(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *wp = tatum_utf8_to_wide(path);
    wchar_t *wm = tatum_utf8_to_wide(mode);
    FILE *f = NULL;
    if (wp && wm) {
        f = _wfopen(wp, wm);
    }
    free(wp);
    free(wm);
    return f;
#else
    return fopen(path, mode);
#endif
}

char *tatum_fullpath_utf8(const char *path) {
#ifdef _WIN32
    wchar_t *wp = tatum_utf8_to_wide(path);
    if (!wp) {
        return NULL;
    }
    wchar_t *wabs = _wfullpath(NULL, wp, 0);
    free(wp);
    if (!wabs) {
        return NULL;
    }
    char *abs = tatum_wide_to_utf8(wabs);
    free(wabs);
    return abs;
#else
    return realpath(path, NULL);
#endif
}

bool tatum_stat_isreg(const char *path) {
#ifdef _WIN32
    wchar_t *wp = tatum_utf8_to_wide(path);
    if (!wp) {
        return false;
    }
    struct _stat64 st;
    int rc = _wstat64(wp, &st);
    free(wp);
    return rc == 0 && (st.st_mode & _S_IFREG) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

char **tatum_argv_utf8(int argc, char **argv, int *out_argc) {
#ifdef _WIN32
    int n = 0;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n);
    char **out = NULL;
    if (w && n >= 1) {
        out = (char **)calloc((size_t)n + 1, sizeof(char *));
        if (out) {
            for (int i = 0; i < n; i++) {
                out[i] = tatum_wide_to_utf8(w[i]);
                if (!out[i]) {
                    for (int j = 0; j < i; j++) {
                        free(out[j]);
                    }
                    free(out);
                    out = NULL;
                    break;
                }
            }
        }
    }
    if (w) {
        LocalFree(w);
    }
    if (out) {
        *out_argc = n;
        return out;
    }
    /* 回退：CommandLineToArgvW 失败时，拷贝窄 argv（已是 ANSI 转码、非 ASCII
     * 路径可能已丢），至少保证程序能跑起来。 */
    out = (char **)calloc((size_t)argc + 1, sizeof(char *));
    if (!out) {
        *out_argc = 0;
        return NULL;
    }
    for (int i = 0; i < argc; i++) {
        out[i] = _strdup(argv[i]);
        if (!out[i]) {
            for (int j = 0; j < i; j++) {
                free(out[j]);
            }
            free(out);
            *out_argc = 0;
            return NULL;
        }
    }
    *out_argc = argc;
    return out;
#else
    (void)argc;
    *out_argc = argc;
    return argv;
#endif
}

void tatum_argv_free(char **argv) {
#ifdef _WIN32
    if (!argv) {
        return;
    }
    for (int i = 0; argv[i]; i++) {
        free(argv[i]);
    }
    free(argv);
#else
    (void)argv;
#endif
}

#ifdef _WIN32
wchar_t *tatum_utf8_to_wide(const char *s) {
    if (!s) {
        return NULL;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

char *tatum_wide_to_utf8(const wchar_t *w) {
    if (!w) {
        return NULL;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) {
        return NULL;
    }
    char *s = (char *)malloc((size_t)n);
    if (!s) {
        return NULL;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) <= 0) {
        free(s);
        return NULL;
    }
    return s;
}
#endif
