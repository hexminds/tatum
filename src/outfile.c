#include "outfile.h"

#include "diag.h"
#include "strutil.h"
#include "tatum/tatum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

bool outfile_same(const char *a, const char *b) {
    if (!a || !b || !*a || !*b) {
        return false;
    }
#ifdef _WIN32
    /* Windows 的 stat 不提供可靠的 inode，改用规范化路径比较 */
    struct _stat64 sa;
    struct _stat64 sb;
    if (_stat64(a, &sa) != 0 || _stat64(b, &sb) != 0) {
        return false;
    }
    char *fa = _fullpath(NULL, a, 0);
    char *fb = _fullpath(NULL, b, 0);
    bool same = fa && fb && _stricmp(fa, fb) == 0;
    free(fa);
    free(fb);
    return same;
#else
    struct stat sa;
    struct stat sb;
    if (stat(a, &sa) != 0 || stat(b, &sb) != 0) {
        return false;
    }
    return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

#ifndef _WIN32
/* 去掉前导 "./"（可重复）后的路径，用于比较尚未创建的文件名。 */
static const char *skip_dot_slash(const char *p) {
    while (p[0] == '.' && p[1] == '/') {
        p += 2;
    }
    return p;
}
#endif

bool outfile_same_path(const char *a, const char *b) {
    if (!a || !b || !*a || !*b) {
        return false;
    }
    if (outfile_same(a, b)) {
        return true;
    }
    /* 两者至少有一个尚不存在：只能按规范化后的名字比较，否则首次输出时
     * 同名保护会失效（清单会覆盖刚写好的二进制）。 */
#ifdef _WIN32
    char *fa = _fullpath(NULL, a, 0);
    char *fb = _fullpath(NULL, b, 0);
    bool same = fa && fb && _stricmp(fa, fb) == 0;
    free(fa);
    free(fb);
    return same;
#else
    return strcmp(skip_dot_slash(a), skip_dot_slash(b)) == 0;
#endif
}

char *outfile_temp_path(const char *output) {
    SBuf b;
    sbuf_init(&b);
    sbuf_puts(&b, output);
    sbuf_puts(&b, ".tmp");
    return sbuf_steal(&b);
}

#ifdef _WIN32
/* 将窄路径转换为宽路径；失败返回 NULL。 */
static wchar_t *win_wide_path(const char *path) {
    int n = MultiByteToWideChar(CP_ACP, 0, path, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) {
        diag_oom();
    }
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}
#endif

bool outfile_commit(const char *temp, const char *output) {
#ifdef _WIN32
    wchar_t *wt = win_wide_path(temp);
    wchar_t *wo = win_wide_path(output);
    bool ok = false;
    if (wt && wo) {
        ok = MoveFileExW(wt, wo, MOVEFILE_REPLACE_EXISTING) != 0;
    }
    free(wt);
    free(wo);
    return ok;
#else
    return rename(temp, output) == 0;
#endif
}

bool outfile_write_text(const char *output, const char *data, size_t len) {
    if (!output) {
        if ((len > 0 && fwrite(data, 1, len, stdout) != len) || fflush(stdout) != 0) {
            diag_error_c("IO002", NULL, 0, "cannot write to standard output");
            return false;
        }
        return true;
    }

    char *temp = outfile_temp_path(output);
    FILE *f = fopen(temp, "w");
    if (!f) {
        diag_error_c("IO003", NULL, 0, "cannot open output file '%s'", output);
        free(temp);
        return false;
    }
    bool ok = len == 0 || fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0) {
        ok = false;
    }
    if (ok && !outfile_commit(temp, output)) {
        ok = false;
    }
    if (!ok) {
        diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
        remove(temp);
    }
    free(temp);
    return ok;
}

bool outfile_write_binary(const char *output, const void *data, size_t len) {
    if (!output) {
#ifdef _WIN32
        /* 标准输出默认为文本模式，会把 \n 转换为 \r\n */
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        if ((len > 0 && fwrite(data, 1, len, stdout) != len) || fflush(stdout) != 0) {
            diag_error_c("IO002", NULL, 0, "cannot write to standard output");
            return false;
        }
        return true;
    }

    char *temp = outfile_temp_path(output);
    FILE *f = fopen(temp, "wb");
    if (!f) {
        diag_error_c("IO003", NULL, 0, "cannot open output file '%s'", output);
        free(temp);
        return false;
    }
    bool ok = len == 0 || fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0) {
        ok = false;
    }
    if (ok && !outfile_commit(temp, output)) {
        ok = false;
    }
    if (!ok) {
        diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
        remove(temp);
    }
    free(temp);
    return ok;
}

const char *tatum_format_name(int format) {
    switch (format) {
    case TATUM_FORMAT_ELF64:
        return "elf64";
    case TATUM_FORMAT_WIN64:
        return "win64";
    case TATUM_FORMAT_MACHO64:
        return "macho64";
    case TATUM_FORMAT_ELF32:
        return "elf32";
    case TATUM_FORMAT_WIN32:
        return "win32";
    case TATUM_FORMAT_MACHO32:
        return "macho32";
    case TATUM_FORMAT_OMF:
        return "omf";
    case TATUM_FORMAT_BIN:
    default:
        return "bin";
    }
}

#ifdef _WIN32
static FILE *win_tmpfile_in_dir(const char *dir) {
    if (!dir || !dir[0]) {
        return NULL;
    }
    char path[MAX_PATH];
    if (GetTempFileNameA(dir, "tat", 0, path) == 0) {
        return NULL;
    }
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileA(path);
        return NULL;
    }
    int fd = _open_osfhandle((intptr_t)h, _O_RDWR | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
        return NULL;
    }
    FILE *f = _fdopen(fd, "w+b");
    if (!f) {
        _close(fd);
        return NULL;
    }
    return f;
}
#endif

FILE *tatum_tmpfile_near(const char *hint_path) {
#ifdef _WIN32
    char dir[MAX_PATH];
    DWORD n = GetTempPathA((DWORD)sizeof dir, dir);
    if (n > 0 && n < sizeof dir) {
        FILE *f = win_tmpfile_in_dir(dir);
        if (f) {
            return f;
        }
    }
    if (hint_path && hint_path[0]) {
        const char *slash = strrchr(hint_path, '/');
        const char *bslash = strrchr(hint_path, '\\');
        const char *sep = (!slash || (bslash && bslash > slash)) ? bslash : slash;
        if (sep && (size_t)(sep - hint_path) < sizeof dir) {
            size_t dlen = (size_t)(sep - hint_path);
            if (dlen > 0) {
                memcpy(dir, hint_path, dlen);
                dir[dlen] = '\0';
                FILE *f = win_tmpfile_in_dir(dir);
                if (f) {
                    return f;
                }
            }
        }
    }
    FILE *cur = win_tmpfile_in_dir(".");
    if (cur) {
        return cur;
    }
    return tmpfile();
#else
    (void)hint_path;
    return tmpfile();
#endif
}

FILE *tatum_tmpfile(void) { return tatum_tmpfile_near(NULL); }
