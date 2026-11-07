#include "diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

/* 当前上下文本应随调用栈传递；为保持现有调用点不变，使用线程局部
 * 指针绑定最近一次 run 的上下文，未绑定时退回默认 stderr 上下文。 */
#if defined(_MSC_VER)
#  define DIAG_TLS __declspec(thread)
#else
#  define DIAG_TLS _Thread_local
#endif

static void default_sink(void *user, int is_error, const char *file, int line,
                         const char *message) {
    (void)user;
    if (file) {
        fprintf(stderr, "%s:%d: %s: %s\n", file, line,
                is_error ? "error" : "warning", message);
    } else {
        fprintf(stderr, "tatum: %s: %s\n", is_error ? "error" : "warning",
                message);
    }
}

static DIAG_TLS Diag *t_current;
static DIAG_TLS Diag t_fallback;
static DIAG_TLS int t_fallback_ready;

static Diag *current_diag(void) {
    if (t_current) {
        return t_current;
    }
    if (!t_fallback_ready) {
        diag_init(&t_fallback, NULL, NULL);
        t_fallback_ready = 1;
    }
    return &t_fallback;
}

void diag_init(Diag *d, DiagSink sink, void *user) {
    d->sink = sink;
    d->user = user;
    d->errors = 0;
    d->warnings = 0;
}

Diag *diag_bind(Diag *d) {
    Diag *prev = t_current;
    t_current = d;
    return prev;
}

void diag_unbind(Diag *prev) {
    t_current = prev;
}

static void report(int is_error, const char *file, int line, const char *fmt,
                   va_list ap) {
    char buf[1024];
    vsnprintf(buf, sizeof(buf), fmt, ap);

    Diag *d = current_diag();
    if (is_error) {
        d->errors++;
    } else {
        d->warnings++;
    }
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, is_error, file, line, buf);
}

void diag_error(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(1, file, line, fmt, ap);
    va_end(ap);
}

void diag_warn(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(0, file, line, fmt, ap);
    va_end(ap);
}

int diag_error_count(void) {
    return current_diag()->errors;
}

void diag_reset(void) {
    Diag *d = current_diag();
    d->errors = 0;
    d->warnings = 0;
}

void diag_oom(void) {
    Diag *d = current_diag();
    d->errors++;
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, 1, NULL, 0, "out of memory");
    exit(2);
}
