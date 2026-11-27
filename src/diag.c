#include "diag.h"

#include "diag_suppress.h" /* 码 → 级别的生成表与规格校验（ADR-0057 D6） */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* 码是必需契约（ADR-0056 D9），渲染恒为 `<level>[<code>]`；
 * 只剩「有无 file / line / col」四个分支。上色只包裹标签与码
 * （ADR-0103 D5），关闭时逐字节等同旧实现。 */
void diag_render_default(FILE *out, const TatumTheme *theme, int enabled,
                         int level, const char *code, const char *file,
                         int line, int col, const char *message) {
    const char *label = level_label(level);
    TatumRole   role = level == DIAG_ERROR     ? TATUM_ROLE_ERROR
                       : level == DIAG_WARNING ? TATUM_ROLE_WARNING
                                               : TATUM_ROLE_NOTE;

    if (!file) {
        fputs("tatum: ", out);
    } else if (col > 0) {
        fprintf(out, "%s:%d:%d: ", file, line, col);
    } else if (line > 0) {
        fprintf(out, "%s:%d: ", file, line);
    } else {
        fprintf(out, "%s: ", file);
    }
    theme_put(out, theme, role, enabled != 0, label);
    fputc('[', out);
    if (code) {
        theme_put(out, theme, TATUM_ROLE_CODE, enabled != 0, code);
    }
    fputs("]: ", out);
    fputs(message, out);
    fputc('\n', out);
}

static void default_sink(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message) {
    (void)user;
    diag_render_default(stderr, NULL, 0, level, code, file, line, col,
                        message);
}

static DIAG_TLS Diag *t_current;
static DIAG_TLS Diag t_fallback;
static DIAG_TLS int t_fallback_ready;
static DIAG_TLS DiagTraceFn t_trace_fn;
static DIAG_TLS void *t_trace_user;
static DIAG_TLS DiagRemapFn t_remap_fn;
static DIAG_TLS void *t_remap_user;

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
    d->n_suppress = 0;
    d->suppressed = 0;
    d->n_supp_slot = 0;
    d->supp_overflow = 0;
    d->warn_error_all = 0;
    d->n_warn_ops = 0;
}

void diag_set_max_errors(Diag *d, int max_errors) {
    d->max_errors = max_errors > 0 ? max_errors : 0;
    d->over_limit = 0;
}

/* ADR-0057 D2：规格为两字母前缀或五字符码，大小写敏感。
 * 校验实现在 diag_suppress.h（static，config.c 也用它）。 */
DiagSuppressStatus diag_add_suppress(Diag *d, const char *spec) {
    DiagSuppressStatus st = diag_suppress_check(spec);
    if (st != DIAG_SUPPRESS_OK) {
        return st;
    }
    for (int i = 0; i < d->n_suppress; i++) {
        if (strcmp(d->suppress[i], spec) == 0) {
            return DIAG_SUPPRESS_OK; /* 三来源并集：重复即无操作 */
        }
    }
    if (d->n_suppress >= DIAG_MAX_SUPPRESS) {
        return DIAG_SUPPRESS_FULL;
    }
    memcpy(d->suppress[d->n_suppress], spec, strlen(spec) + 1);
    d->n_suppress++;
    return DIAG_SUPPRESS_OK;
}

void diag_set_warn_error_all(Diag *d, int on) {
    d->warn_error_all = on ? 1 : 0;
}

DiagWarnStatus diag_add_warn_op(Diag *d, const char *spec, int promote) {
    if (!diag_warn_spec_valid(spec)) {
        return DIAG_WARN_BAD_SPEC;
    }
    for (int i = 0; i < d->n_warn_ops; i++) {
        if (strcmp(d->warn_ops[i].spec, spec) == 0) {
            /* 同级后写覆盖前写（ADR-0100 D4） */
            d->warn_ops[i].promote = promote ? 1 : 0;
            return DIAG_WARN_OK;
        }
    }
    if (d->n_warn_ops >= DIAG_MAX_WARN_ERROR) {
        return DIAG_WARN_FULL;
    }
    DiagWarnOp *op = &d->warn_ops[d->n_warn_ops++];
    size_t n = strlen(spec);
    memcpy(op->spec, spec, n + 1);
    op->promote = promote ? 1 : 0;
    return DIAG_WARN_OK;
}

/* 提升判定（ADR-0100 D4）：精确码优先于前缀，同级取最后一次。
 * 只对 warning 调用；调用方已先做完抑制判定。 */
static int warn_is_error(const Diag *d, const char *diag_code) {
    size_t n = strlen(diag_code);
    int    promote = d->warn_error_all;

    /* 先扫前缀级，再扫精确码级；精确级命中会覆盖前缀级结果。 */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < d->n_warn_ops; i++) {
            const char *spec = d->warn_ops[i].spec;
            size_t m = strlen(spec);
            if ((m == 5) != pass) {
                continue;
            }
            if ((m == 2 && diag_code[0] == spec[0] &&
                 diag_code[1] == spec[1]) ||
                (m == 5 && m == n && memcmp(spec, diag_code, n) == 0)) {
                promote = d->warn_ops[i].promote;
            }
        }
    }
    return promote;
}

/* 命中精确码或前缀（ADR-0057 D2）。表最多 64 项，运行时诊断条数很少。 */
static int is_suppressed(const Diag *d, const char *code) {
    size_t n = strlen(code);

    for (int i = 0; i < d->n_suppress; i++) {
        const char *spec = d->suppress[i];
        size_t m = strlen(spec);
        if (m == 2) {
            if (code[0] == spec[0] && code[1] == spec[1]) {
                return 1;
            }
        } else if (m == n && memcmp(spec, code, n) == 0) {
            return 1;
        }
    }
    return 0;
}

int diag_over_limit(void) {
    return current_diag()->over_limit;
}

/* 记一格抑制统计（ADR-0059 D4）：按**命中的码**分档，不按用户写的规格。
 * 线性查槽，槽位数上限 32，运行时诊断条数很少，代价可忽略。 */
static void supp_count(Diag *d, const char *code) {
    for (int i = 0; i < d->n_supp_slot; i++) {
        if (strcmp(d->supp_slot[i].code, code) == 0) {
            d->supp_slot[i].n++;
            return;
        }
    }
    if (d->n_supp_slot >= DIAG_SUPPRESS_SLOTS) {
        d->supp_overflow++; /* 分档满了：只累加总数，汇总末尾标 +N more codes */
        return;
    }
    DiagSuppSlot *s = &d->supp_slot[d->n_supp_slot++];
    size_t        n = strlen(code);
    if (n > sizeof s->code - 1) {
        n = sizeof s->code - 1;
    }
    memcpy(s->code, code, n);
    s->code[n] = '\0';
    s->n = 1;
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

void diag_set_remap(DiagRemapFn fn, void *user) {
    t_remap_fn = fn;
    t_remap_user = user;
}

void diag_get_remap(DiagRemapFn *fn, void **user) {
    if (fn) {
        *fn = t_remap_fn;
    }
    if (user) {
        *user = t_remap_user;
    }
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
 * 它由 --max-errors 选项触发，属「选项生效导致截断」而非输入问题，
 * 因此归 CL016（ADR-0056 D9 / TC-080）。 */
static void report_limit(Diag *d, const char *file, int line, int col) {
    char msg[96];
    DiagSink sink = d->sink ? d->sink : default_sink;

    snprintf(msg, sizeof msg, "too many errors (limit %d), stopping",
             d->max_errors);
    sink(d->user, DIAG_ERROR, "CL016", file, line, col, msg);
}

static void report(int level, const char *code, const char *file, int line,
                   int col, const char *fmt, va_list ap) {
    Diag *d = current_diag();

    /* 码是必需契约（ADR-0056 D9）：走到这里说明有新调用点漏改，
     * 用内部错误码兜底，绝不退回无码形态。 */
    if (!code) {
        code = "CL014";
    }

    /* 位置重映射（ADR-0095 D1）：lang 阶段把中间流行号换成源坐标。钩子是
     * 线程局部的，只在装配阶段的 lang 侧装；放在抑制判定之前，保证
     * report_limit() 与 sink 看到的是同一份位置。 */
    if (t_remap_fn) {
        t_remap_fn(t_remap_user, &file, &line, &col);
    }

    /* 按码抑制（ADR-0057 D4）：只作用于 warning/note，完全丢弃——
     * 不计数、不触发回溯钩子、不进 sink。丢弃条数按码分档留给
     * `--show-suppressed` 的汇总（ADR-0059 D4）。 */
    if (level != DIAG_ERROR && is_suppressed(d, code)) {
        d->suppressed++;
        supp_count(d, code);
        return;
    }

    /* 警告提升（ADR-0100 D4）：抑制之后、计数之前改级别，码与文案不变。
     * 于是错误上限、回溯钩子、退出码看到的都是提升后的 error。 */
    if (level == DIAG_WARNING && warn_is_error(d, code)) {
        level = DIAG_ERROR;
    }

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

/* 已输出的 warning 条数：反汇编的聚合据此判断某类「首条」是否真的发出去了
 * ——被抑制的诊断在 report() 里就被丢弃，计数不增（ADR-0058 D4）。 */
int diag_warning_count(void) {
    return current_diag()->warnings;
}

/* 抑制统计汇总（ADR-0059 D2/D3）：一行 note，只在确实丢弃过诊断时输出。
 * 直接走 emit()，**不过 report() 的抑制判定**——否则 `--suppress CL`
 * 会把自查本身也关掉，形成「为什么看不见统计」与「为什么看不见诊断」
 * 的死结。 */
void diag_report_suppressed(void) {
    Diag  *d = current_diag();
    char   msg[768];
    int    w;

    if (d->suppressed <= 0) {
        return;
    }
    w = snprintf(msg, sizeof msg, "suppressed %d diagnostic%s", d->suppressed,
                 d->suppressed == 1 ? "" : "s");
    size_t h = w > 0 ? (size_t)w : 0;

    for (int i = 0; i < d->n_supp_slot && h < sizeof msg; i++) {
        w = snprintf(msg + h, sizeof msg - h, "%s%s x%d", i ? ", " : ": ",
                     d->supp_slot[i].code, d->supp_slot[i].n);
        if (w < 0 || (size_t)w >= sizeof msg - h) {
            break;
        }
        h += (size_t)w;
    }
    if (d->supp_overflow > 0 && h < sizeof msg) {
        w = snprintf(msg + h, sizeof msg - h, "%s+%d more code%s",
                     d->n_supp_slot > 0 ? ", " : ": ", d->supp_overflow,
                     d->supp_overflow == 1 ? "" : "s");
        if (w > 0 && (size_t)w < sizeof msg - h) {
            h += (size_t)w;
        }
    }
    emit(d, DIAG_NOTE, "CL020", NULL, 0, 0, msg);
}

void diag_reset(void) {
    Diag *d = current_diag();
    d->errors = 0;
    d->warnings = 0;
    d->over_limit = 0; /* max_errors 属于配置，不随计数复位 */
    /* 抑制计数同属「本次运行的计数」，一并复位 */
    d->suppressed = 0;
    d->n_supp_slot = 0;
    d->supp_overflow = 0;
    /* 位置重映射也属于「本轮运行的状态」：库内连跑两次时，上一轮装了钩子
     * 却没清干净，会把下一次诊断映射到旧表上（ADR-0095 D1）。 */
    t_remap_fn = NULL;
    t_remap_user = NULL;
    /* 回溯钩子同理（ADR-0098）：pp 与 lang 分阶段复用同一个槽，
     * 上一轮没清干净会把附注挂到这一轮的诊断上。 */
    t_trace_fn = NULL;
    t_trace_user = NULL;
}

void diag_oom(void) {
    Diag *d = current_diag();
    d->errors++;
    DiagSink sink = d->sink ? d->sink : default_sink;
    sink(d->user, DIAG_ERROR, "IO001", NULL, 0, 0, "out of memory");
    exit(2);
}
