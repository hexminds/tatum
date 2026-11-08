/* tatum 公共 API（库化预留）。
 * 提供按文件路径与按已打开流两种入口。 */
#ifndef TATUM_TATUM_H
#define TATUM_TATUM_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 诊断接收器：level 为 1（错误）/ 0（警告）/ -1（附注 note，如宏展开
 * 回溯链；不计入错误/警告计数）。
 * file 可为 NULL（表示与具体文件无关）；message 不含换行。
 * 回调在调用 tatum_run_* 的线程上同步调用。 */
typedef void (*TatumDiagSink)(void *user, int level, const char *file,
                              int line, const char *message);

typedef struct TatumOptions {
    const char *const *include_dirs; /* %include 搜索目录（-I） */
    int n_include_dirs;
    const char *const *defines;      /* 预定义宏（-D），"name" 或 "name=value" */
    int n_defines;
    int emit_line_markers;           /* 非 0：输出行前写出 %line 源位置标记 */
    int emit_dependencies;           /* 非 0：只输出 Make 依赖规则，不输出展开文本 */
    char prefix;                     /* 指令前缀，默认 '%' */
    TatumDiagSink diag_sink;         /* NULL：诊断输出到 stderr */
    void *diag_user;                 /* 原样传给 diag_sink 的用户指针 */
} TatumOptions;

/* 处理 input 源文件，宏展开结果写入 output（NULL 表示 stdout）。
 * 输出先写入同目录临时文件，成功后才替换 output；失败时不会破坏已有
 * 的 output。input 与 output 指向同一文件时直接报错。
 * 返回 0 表示成功；非 0 表示出现诊断错误。
 * 内存分配失败属于致命错误：经 diag_sink 报告一条 "out of memory" 后
 * 以退出码 2 终止进程，不会返回。 */
int tatum_run_file(const char *input, const char *output, const TatumOptions *opt);

/* 处理已打开的输入流。input_name 用于诊断输出与 %include 的相对搜索
 * （命令行以 "-" 输入时传 "<stdin>"）。不关闭 input。
 * 返回 0 表示成功；非 0 表示出现诊断错误。
 * 内存分配失败的处理方式同 tatum_run_file。 */
int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt);

#ifdef __cplusplus
}
#endif
#endif /* TATUM_TATUM_H */
