/* 批处理反汇编入口（`tatum --disasm`，ADR-0053 D8）。 */
#ifndef TATUM_DISASM_CMD_H
#define TATUM_DISASM_CMD_H

#include <stdint.h>
#include <stdio.h>

/* 把 path 指向的文件按 flat binary 反汇编到 out。
 *
 * path 为 "-" 时读标准输入。bits 取 16/32/64；base 是镜像起始地址
 * （`org` 语义），只影响分支目标的渲染。成功返回 0，读文件失败返回 1。 */
int disasm_run_file(const char *path, int bits, uint64_t base, FILE *out);

#endif /* TATUM_DISASM_CMD_H */
