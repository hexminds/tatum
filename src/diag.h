#ifndef TATUM_DIAG_H
#define TATUM_DIAG_H

#include "tatum/tatum.h"

/* 诊断级别：取值来自公共头（ADR-0056 D3），此处只做短名别名。
 * note 是附加说明（如宏展开回溯链），不计入错误/警告计数。 */
enum {
    DIAG_NOTE = TATUM_DIAG_NOTE,
    DIAG_WARNING = TATUM_DIAG_WARNING,
    DIAG_ERROR = TATUM_DIAG_ERROR
};

/* 诊断接收器：level 为 DIAG_ERROR / DIAG_WARNING / DIAG_NOTE 之一；
 * code 为稳定错误码（如 "CL005"），NULL 表示尚未打码（ADR-0056 D2）。
 * file 可为 NULL；line/col 为源位置（col 为 0 表示未知）；message
 * 不含换行。 */
typedef void (*DiagSink)(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message);

/* 诊断上下文。每次 tatum_run_* 调用使用独立实例，避免全局状态。 */
typedef struct Diag {
    DiagSink sink;  /* NULL：输出到 stderr */
    void *user;
    int errors;
    int warnings;
    /* 错误条数上限（ADR-0039 D6）：0 表示不限制（默认，供库内与单测使用，
     * 真正的默认值由 TatumOptions.max_errors 决定）。达到上限后仍计数，
     * 但只额外输出一条 "too many errors (limit N), stopping"。 */
    int max_errors;
    int over_limit; /* 已达到上限：后续错误不再输出 */
} Diag;

void diag_init(Diag *d, DiagSink sink, void *user);

/* 设置错误条数上限；0 表示不限制。清 over_limit。 */
void diag_set_max_errors(Diag *d, int max_errors);

/* 是否已达错误上限：恢复循环据此提前结束（ADR-0039 D6）。 */
int  diag_over_limit(void);

/* 绑定/恢复当前线程的诊断上下文；diag_bind 返回之前绑定的上下文。 */
Diag *diag_bind(Diag *d);
void diag_unbind(Diag *prev);

/* 诊断输出：file:line:col: error/warning/note: message（col 为 0 时
 * 省略列号；note 不计数）。带码形式渲染为 error[CL005]: message。 */
void diag_error(const char *file, int line, const char *fmt, ...);
void diag_warn(const char *file, int line, const char *fmt, ...);
void diag_note(const char *file, int line, const char *fmt, ...);
void diag_error_at(const char *file, int line, int col, const char *fmt, ...);
void diag_warn_at(const char *file, int line, int col, const char *fmt, ...);
void diag_note_at(const char *file, int line, int col, const char *fmt, ...);

/* 带稳定错误码的变体（ADR-0056 D1/D2）。code 必须是 src/diag_codes.def
 * 中登记过的码，用字符串字面量传入；未打码的诊断继续用上面的旧接口，
 * 输出格式不变。 */
void diag_error_c(const char *code, const char *file, int line,
                  const char *fmt, ...);
void diag_warn_c(const char *code, const char *file, int line,
                 const char *fmt, ...);
void diag_note_c(const char *code, const char *file, int line,
                 const char *fmt, ...);
void diag_error_c_at(const char *code, const char *file, int line, int col,
                     const char *fmt, ...);
void diag_warn_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...);
void diag_note_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...);

/* 无文件上下文的工具级诊断（CLI 用法错误）：渲染为 tatum: error[CL005]: msg */
void diag_tool_error_c(const char *code, const char *fmt, ...);

int  diag_error_count(void);
void diag_reset(void);

/* 回溯钩子：每次错误/警告上报之后调用（note 不触发），用于输出宏展开
 * 回溯链等附加上下文；钩子内可调用 diag_note。线程局部，传 NULL 清除。
 * 预处理器在 PP 存活期间占用该钩子（pp_init 注册，pp_destroy 清除）。 */
typedef void (*DiagTraceFn)(void *user);
void diag_set_trace(DiagTraceFn fn, void *user);

/* 内存分配失败：经当前诊断上下文报告后以退出码 2 终止（不返回）。 */
void diag_oom(void);

#endif /* TATUM_DIAG_H */
