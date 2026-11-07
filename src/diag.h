#ifndef TATUM_DIAG_H
#define TATUM_DIAG_H

/* 诊断输出：file:line: error/warning: message */
void diag_error(const char *file, int line, const char *fmt, ...);
void diag_warn(const char *file, int line, const char *fmt, ...);
int  diag_error_count(void);
void diag_reset(void);

#endif /* TATUM_DIAG_H */
