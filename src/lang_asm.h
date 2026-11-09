#ifndef TATUM_LANG_ASM_H
#define TATUM_LANG_ASM_H

/* tatum 新语言的汇编器（docs/syntax-v0.1.md 第 9 节）。
 *
 * 两趟处理语句 IR：第一趟收集标签定义并累计每条语句的大小（分支在
 * auto 模式下迭代松弛），第二趟求值操作数表达式并写出字节。输出为
 * flat binary：各段按首次出现顺序拼接，段内按语句顺序，段间无填充。
 *
 * 支持 db/dw/dd/dq、float/double、org、section、cpu 能力设置、
 * 标签定义，以及 x86-64 常用整数子集指令（mov/add/sub/and/or/xor/
 * cmp/test/inc/dec/neg/not/lea/push/pop/jmp/jcc/call/ret/nop/int/
 * syscall 等）。诊断经当前绑定的 Diag 上下文上报。 */

#include "lang_ir.h"
#include "strutil.h"

#include <stdbool.h>

typedef struct {
    /* 分支位移策略：0 = 自动松弛到最短形式（默认）；1 = 固定 near。 */
    int branch_relax;
} LangAsmOptions;

/* 汇编 ir，把 flat binary 字节追加到 out（out 由调用方初始化）。
 * opt 为 NULL 时按默认选项（自动松弛）处理。
 * 失败时经 diag 上报并返回 false，out 中已写入的部分内容无效，
 * 仍由调用方释放。 */
bool lang_asm_assemble(const char *file, const LangIr *ir,
                       const LangAsmOptions *opt, SBuf *out);

#endif /* TATUM_LANG_ASM_H */
