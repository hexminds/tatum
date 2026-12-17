#ifndef TATUM_LANG_RUN_H
#define TATUM_LANG_RUN_H

/* 新语言前端的运行入口：读取源码、词法/语法分析、执行并把语句 IR
 * 渲染为规范化汇编文本。诊断由调用方绑定；本函数在入口处重置当前
 * 诊断上下文的计数（与 % 预处理前端一致）。 */

#include "tatum/tatum.h"

#include "lang_asm.h"
#include "pragma.h"
#include "strutil.h"

#include <stdbool.h>
#include <stdio.h>

/* 返回 0 表示成功，1 表示失败。output 为 NULL 时写标准输出。
 * pragmas 是第一段预处理收集到的「会改产物的 `%pragma`」状态（ADR-0094
 * D6）；直接以 lang 前端调用时传 NULL。 */
int lang_run_stream(FILE *in, const char *input_name, const char *output, const TatumOptions *opt,
                    const TatumPragmas *pragmas);

/* 内存版入口：text 是预处理已经产出的中间文本（以 NUL 结尾），本次调用
 * 只借用、不接管所有权。两段流水线用它把第一段的 SBuf 直接交给第二段，
 * 不再经过临时文件。其余语义与 lang_run_stream 完全一致。 */
int lang_run_text(const char *input_name, const char *text, const char *output,
                  const TatumOptions *opt, const TatumPragmas *pragmas);

/* 内存装配结果：flat binary 字节 + 逐语句地址与字节（ADR-0052 D5）。
 * 供交互式前端（`tatum-dbg`）逐行回显；bytes 与 spans 均归本结构所有。 */
typedef struct {
    SBuf bytes;
    LangAsmSpans spans;
} LangRunImage;

void lang_run_image_init(LangRunImage *img);
void lang_run_image_free(LangRunImage *img);

/* 把一段内存里的 lang 源码装配成 flat binary（读内存、写内存，不碰文件）。
 * src 必须以 NUL 结尾；name 只用于诊断。成功返回 true，失败返回 false
 * （诊断已经当前诊断上下文上报，img 保持空状态）。 */
bool lang_run_image(const char *name, const char *src, LangRunImage *img);

#endif /* TATUM_LANG_RUN_H */
