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

static const char *level_label(int level) {
    switch (level) {
    case DIAG_ERROR:
        return "error";
    case DIAG_WARNING:
        return "warning";
    default:
        return "note";
    }
}

static void default_sink(void *user, int level, const char *file, int line,
                         int col, const char *message) {
    (void)user;
    if (file) {
        if (col > 0) {
            fprintf(stderr, "%s:%d:%d: %s: %s\n", file, line, col,
                    level_label(level), message);
        } else {
            fprintf(stderr, "%s:%d: %s: %s\n", file, line, level_label(level),
                    message);
        }
    } else {
        fprintf(stderr, "tatum: %s: %s\n", level_label(level), message);
    }
}

static DIAG_TLS Diag *t_current;
static DIAG_TLS Diag t_fallback;
static DIAG_TLS int t_fallback_ready;
static DIAG_TLS DiagTraceFn t_trace_fn;
static DIAG_TLS void *t_trace_user;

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

void diag_set_trace(DiagTraceFn fn, void *user) {
    t_trace_fn = fn;
    t_trace_user = user;
}

static void report(int level, const char *file, int line, int col,
                   const char *fmt, va_list ap) {
    /* 先写入栈缓冲；消息超长时按需要长度分配堆缓冲，避免截断。 */
    char stack_buf[1024];
    size_t size = sizeof stack_buf;
    char *buf = stack_buf;

    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(stack_buf, size, fmt, ap2);
    va_end(ap2);

    if (n < 0 || (size_t)n >= size) {
        /* 旧版 MSVC 截断时返回 -1，按双倍缓冲重试 */
        size = n < 0 ? size * 2 : (size_t)n + 1;
        buf = (char *)malloc(size);
        if (buf) {
            va_list ap3;
            va_copy(ap3, ap);
            vsnprintf(buf, size, fmt, ap3);
            va_end(ap3);
        } else {
            buf = stack_buf; /* 分配失败时退回截断消息 */
        }
    }

    Diag *d = current_diag();
    if (level == DIAG_ERROR) {
        d->errors++;
    } else if (level == DIAG_WARNING) {
        d->warnings++;
    }
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, level, file, line, col, buf);

    if (buf != stack_buf) {
        free(buf);
    }

    /* 错误/警告上报后输出附加上下文（如宏展开回溯链）；note 不触发 */
    if (level != DIAG_NOTE && t_trace_fn) {
        t_trace_fn(t_trace_user);
    }
}

void diag_error(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_warn(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_note(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_error_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_warn_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_note_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, file, line, col, fmt, ap);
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
    sink(d->user, DIAG_ERROR, NULL, 0, 0, "out of memory");
    exit(2);
}
