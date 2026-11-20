/* 反汇编器接口（ADR-0053 / docs/design-disassembler.md）。
 *
 * 与汇编器共享 insns.dat 单一数据源，输入字节、输出可被 tatum 重新汇编
 * 出相同字节的文本（往返判据）。首批覆盖传统映射，VEX/EVEX 见第二轮。
 */
#ifndef TATUM_LANG_DISASM_H
#define TATUM_LANG_DISASM_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    /* 单条指令文本（含助记符与操作数，不含地址列与字节列）。
     * 未识别时为 `db 0x..[, 0x..]` 序列。 */
    char text[192];
    /* 消耗的字节数（> 0）。 */
    int len;
    /* 1 = 成功解码；0 = 按 db 退化（未知操作码或截断）。 */
    int known;
    /* 1 = 含 64 位 RIP 相对寻址。这种编码只能由符号产生，tatum 源语言里
     * 没有对应写法（`rip` 不是寄存器），所以往返判据对该条不适用；
     * 上层可据此在输出里标注。 */
    int rip_rel;
} LangDisasmInsn;

/* 反汇编一条指令。avail == 0 时返回 0；否则返回消耗的字节数（> 0）。
 *
 * bits 只接受 16/32/64，其余按 16 处理；base 是这段字节对应镜像的起始
 * 地址（`org` 语义），只影响分支目标的渲染。 */
int lang_disasm_one(const unsigned char *buf, size_t avail, int bits,
                    uint64_t base, LangDisasmInsn *out);

/* 地址列宽（十六进制位数）：16 位 4、32 位 8、64 位 16。 */
int lang_disasm_addr_digits(int bits);

/* 输出一行 `地址  字节  文本`（ADR-0053 D6：`tatum --disasm` 与
 * `tatum-dbg` 的 `U` 必须共用同一个渲染函数，版式只此一处）。
 * rip_rel 为真的行尾追加 `; rip-rel` 标注。 */
void lang_disasm_print_row(FILE *out, int digits, uint64_t addr,
                           const unsigned char *bytes, int len,
                           const LangDisasmInsn *ins);

#endif /* TATUM_LANG_DISASM_H */
