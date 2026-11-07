/* tatum 公共 API（库化预留）。
 * M1 仅提供 tatum_run_file；行标记与前缀可配置为预留字段。 */
#ifndef TATUM_TATUM_H
#define TATUM_TATUM_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TatumOptions {
    const char *const *include_dirs; /* %include 搜索目录（-I） */
    int n_include_dirs;
    const char *const *defines;      /* 预定义宏（-D），"name" 或 "name=value" */
    int n_defines;
    int emit_line_markers;           /* 非 0：输出行前写出 %line 源位置标记 */
    char prefix;                     /* 指令前缀，默认 '%' */
} TatumOptions;

/* 处理 input 源文件，宏展开结果写入 output（NULL 表示 stdout）。
 * 返回 0 表示成功；非 0 表示出现诊断错误。 */
int tatum_run_file(const char *input, const char *output, const TatumOptions *opt);

#ifdef __cplusplus
}
#endif
#endif /* TATUM_TATUM_H */
