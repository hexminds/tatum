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

/* code 非 NULL 时渲染为 `<level>[<code>]`；NULL 时退回旧格式（ADR-0056 D2）。 */
static void default_sink(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message) {
    (void)user;
    if (code) {
        if (file) {
            if (col > 0) {
                fprintf(stderr, "%s:%d:%d: %s[%s]: %s\n", file, line, col,
                        level_label(level), code, message);
            } else if (line > 0) {
                fprintf(stderr, "%s:%d: %s[%s]: %s\n", file, line,
                        level_label(level), code, message);
            } else {
                fprintf(stderr, "%s: %s[%s]: %s\n", file, level_label(level),
                        code, message);
            }
        } else {
            fprintf(stderr, "tatum: %s[%s]: %s\n", level_label(level), code,
                    message);
        }
        return;
    }
    if (file) {
        if (col > 0) {
            fprintf(stderr, "%s:%d:%d: %s: %s\n", file, line, col,
                    level_label(level), message);
        } else if (line > 0) {
            fprintf(stderr, "%s:%d: %s: %s\n", file, line, level_label(level),
                    message);
        } else {
            fprintf(stderr, "%s: %s: %s\n", file, level_label(level), message);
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
    d->max_errors = 0; /* 不限制；默认值由 TatumOptions.max_errors 决定 */
    d->over_limit = 0;
}

void diag_set_max_errors(Diag *d, int max_errors) {
    d->max_errors = max_errors > 0 ? max_errors : 0;
    d->over_limit = 0;
}

int diag_over_limit(void) {
    return current_diag()->over_limit;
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

/* 交给 sink 并按需触发回溯钩子：计数已在 report 里处理。 */
static void emit(Diag *d, int level, const char *code, const char *file,
                 int line, int col, const char *msg) {
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, level, code, file, line, col, msg);

    /* 错误/警告上报后输出附加上下文（如宏展开回溯链）；note 不触发 */
    if (level != DIAG_NOTE && t_trace_fn) {
        t_trace_fn(t_trace_user);
    }
}

/* 达到错误上限时补一条终止说明（不计入错误数，也不再触发回溯钩子）。
 * 这条说明描述诊断机制本身而非输入问题，因此不带错误码。 */
static void report_limit(Diag *d, const char *file, int line, int col) {
    char msg[96];
    DiagSink sink = d->sink ? d->sink : default_sink;

    snprintf(msg, sizeof msg, "too many errors (limit %d), stopping",
             d->max_errors);
    sink(d->user, DIAG_ERROR, NULL, file, line, col, msg);
}

static void report(int level, const char *code, const char *file, int line,
                   int col, const char *fmt, va_list ap) {
    Diag *d = current_diag();

    /* 错误上限（ADR-0039 D6）：超限后仍计数，但不再格式化与输出。 */
    if (level == DIAG_ERROR) {
        if (d->over_limit) {
            d->errors++;
            return;
        }
        if (d->max_errors > 0 && d->errors >= d->max_errors) {
            d->over_limit = 1;
            d->errors++;
            report_limit(d, file, line, col);
            return;
        }
        d->errors++;
    } else if (level == DIAG_WARNING) {
        d->warnings++;
    }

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

    emit(d, level, code, file, line, col, buf);

    if (buf != stack_buf) {
        free(buf);
    }
}

void diag_error(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, NULL, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_warn(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, NULL, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_note(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, NULL, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_error_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, NULL, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_warn_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, NULL, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_note_at(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, NULL, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_error_c(const char *code, const char *file, int line,
                  const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, code, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_warn_c(const char *code, const char *file, int line,
                 const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, code, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_note_c(const char *code, const char *file, int line,
                 const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, code, file, line, 0, fmt, ap);
    va_end(ap);
}

void diag_error_c_at(const char *code, const char *file, int line, int col,
                     const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, code, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_warn_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_WARNING, code, file, line, col, fmt, ap);
    va_end(ap);
}

void diag_note_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_NOTE, code, file, line, col, fmt, ap);
    va_end(ap);
}

/* 工具级诊断：无文件上下文，渲染为 `tatum: error[CL005]: msg`。 */
void diag_tool_error_c(const char *code, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report(DIAG_ERROR, code, NULL, 0, 0, fmt, ap);
    va_end(ap);
}

int diag_error_count(void) {
    return current_diag()->errors;
}

void diag_reset(void) {
    Diag *d = current_diag();
    d->errors = 0;
    d->warnings = 0;
    d->over_limit = 0; /* max_errors 属于配置，不随计数复位 */
}

void diag_oom(void) {
    Diag *d = current_diag();
    d->errors++;
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, DIAG_ERROR, "IO001", NULL, 0, 0, "out of memory");
    exit(2);
}
