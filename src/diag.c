#include "diag.h"

#include <stdarg.h>
#include <stdio.h>

static int g_error_count = 0;

static void diag_vprint(const char *file, int line, const char *kind,
                        const char *fmt, va_list ap) {
    if (file) {
        fprintf(stderr, "%s:%d: %s: ", file, line, kind);
    } else {
        fprintf(stderr, "tatum: %s: ", kind);
    }
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void diag_error(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_vprint(file, line, "error", fmt, ap);
    va_end(ap);
    g_error_count++;
}

void diag_warn(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_vprint(file, line, "warning", fmt, ap);
    va_end(ap);
}

int diag_error_count(void) {
    return g_error_count;
}

void diag_reset(void) {
    g_error_count = 0;
}
