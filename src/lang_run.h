#ifndef TATUM_LANG_RUN_H
#define TATUM_LANG_RUN_H

/* 新语言前端的运行入口：读取源码、词法/语法分析、执行并把语句 IR
 * 渲染为规范化汇编文本。诊断由调用方绑定；本函数在入口处重置当前
 * 诊断上下文的计数（与 % 预处理前端一致）。 */

#include "tatum/tatum.h"

#include <stdio.h>

/* 返回 0 表示成功，1 表示失败。output 为 NULL 时写标准输出。 */
int lang_run_stream(FILE *in, const char *input_name, const char *output,
                    const TatumOptions *opt);

#endif /* TATUM_LANG_RUN_H */
