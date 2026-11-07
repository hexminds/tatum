#ifndef TATUM_DIAG_H
#define TATUM_DIAG_H

/* 诊断接收器：is_error 非 0 表示错误，否则为警告。
 * file 可为 NULL；message 不含换行。 */
typedef void (*DiagSink)(void *user, int is_error, const char *file,
                         int line, const char *message);

/* 诊断上下文。每次 tatum_run_* 调用使用独立实例，避免全局状态。 */
typedef struct Diag {
    DiagSink sink;  /* NULL：输出到 stderr */
    void *user;
    int errors;
    int warnings;
} Diag;

void diag_init(Diag *d, DiagSink sink, void *user);

/* 绑定/恢复当前线程的诊断上下文；diag_bind 返回之前绑定的上下文。 */
Diag *diag_bind(Diag *d);
void diag_unbind(Diag *prev);

/* 诊断输出：file:line: error/warning: message */
void diag_error(const char *file, int line, const char *fmt, ...);
void diag_warn(const char *file, int line, const char *fmt, ...);
int  diag_error_count(void);
void diag_reset(void);

/* 内存分配失败：经当前诊断上下文报告后以退出码 2 终止（不返回）。 */
void diag_oom(void);

#endif /* TATUM_DIAG_H */
