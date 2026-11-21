/* 批处理反汇编入口（`tatum --disasm`，ADR-0053 D8）。 */
#ifndef TATUM_DISASM_CMD_H
#define TATUM_DISASM_CMD_H

#include <stdint.h>
#include <stdio.h>

/* 把 path 指向的文件按 flat binary 反汇编到 out。
 *
 * path 为 "-" 时读标准输入。bits 取 16/32/64；base 是镜像起始地址
 * （`org` 语义），只影响分支目标的渲染。成功返回 0，读文件失败返回 1。
 *
 * suppress / n_suppress 是**已校验过**的抑制规格（ADR-0058 D5：三来源在
 * cli 侧并集后才进来），用于关掉 DS 诊断；为 NULL 时不抑制。
 * show_suppressed 非 0 时，返回前在 stderr 补一条抑制统计（`CL020`，
 * ADR-0059 D5）——必须在解绑本函数自建的 Diag 之前做，否则计数已丢。 */
int disasm_run_file(const char *path, int bits, uint64_t base, FILE *out,
                    const char *const *suppress, int n_suppress,
                    int show_suppressed);

#endif /* TATUM_DISASM_CMD_H */
