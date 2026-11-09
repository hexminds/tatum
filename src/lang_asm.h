#ifndef TATUM_LANG_ASM_H
#define TATUM_LANG_ASM_H

/* tatum 新语言的汇编器（docs/syntax-v0.1.md 第 9 节）。
 *
 * 两趟处理语句 IR：第一趟收集标签定义并累计每条语句的大小，第二趟
 * 求值数据伪指令的操作数表达式并写出字节。输出为 flat binary：各段
 * 按首次出现顺序拼接，段内按语句顺序，段间无填充。
 *
 * 本期只支持 db/dw/dd/dq、org、section 与标签定义；指令语句报
 * `unsupported instruction`。诊断经当前绑定的 Diag 上下文上报。 */

#include "lang_ir.h"
#include "strutil.h"

#include <stdbool.h>

/* 汇编 ir，把 flat binary 字节追加到 out（out 由调用方初始化）。
 * 失败时经 diag 上报并返回 false，out 中已写入的部分内容无效，
 * 仍由调用方释放。 */
bool lang_asm_assemble(const char *file, const LangIr *ir, SBuf *out);

#endif /* TATUM_LANG_ASM_H */
