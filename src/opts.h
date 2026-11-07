#ifndef TATUM_OPTS_H
#define TATUM_OPTS_H

#include <stdbool.h>

#define OPT_ERRBUF 512

/* 单个选项声明。name 为长选项名（不含 "--"）；short_name 为 0 表示
 * 没有短选项；has_arg 表示该选项必须带一个参数。 */
typedef struct {
    const char *name;
    char        short_name;
    bool        has_arg;
} OptSpec;

/* 解析器状态。调用方只需在开始时 init，之后反复调用 opt_next。 */
typedef struct {
    int             argc;
    char          **argv;
    const OptSpec  *specs;
    int             n_specs;
    int             index;       /* 下一个待处理的 argv 下标 */
    bool            end_of_opts; /* 已遇到 "--" */
    const char     *cluster;     /* 当前短选项簇的剩余部分 */
    char            errbuf[OPT_ERRBUF];
} OptParser;

typedef enum {
    OPT_OPTION,  /* 命中一个选项 */
    OPT_OPERAND, /* 位置参数（含单独的 "-"） */
    OPT_ERROR,   /* 解析错误，详见 result->error */
    OPT_END      /* 参数耗尽 */
} OptEvent;

typedef struct {
    OptEvent    kind;
    char        opt;     /* 短选项字符；纯长选项为 0 */
    const char *name;    /* 规范长选项名；纯短选项为 NULL */
    const char *arg;     /* 选项参数（has_arg 时为非 NULL） */
    const char *operand; /* 位置参数文本 */
    const char *error;   /* 错误消息，不含程序名前缀 */
} OptResult;

/* GNU 风格解析：
 *   -a -b -ab      短选项可聚簇
 *   -aVALUE        短选项参数可粘连
 *   --name=value   长选项参数可用 '=' 给出
 *   --name value   长选项参数也可分离给出
 *   --name         长选项支持唯一前缀缩写
 *   --             结束选项解析，其后一律视为位置参数
 *   -              作为位置参数返回（通常表示标准输入）
 * 选项与位置参数可以交错出现（GNU 排列语义）。 */
void opt_parser_init(OptParser *p, int argc, char **argv,
                     const OptSpec *specs, int n_specs);
OptEvent opt_next(OptParser *p, OptResult *out);

#endif /* TATUM_OPTS_H */
