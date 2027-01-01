/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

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

#include "lang_cpu_tables.h"
#include "theme.h"

/* 未识别的原因（ADR-0058 D1/D2）。`known == 1` 时恒为 OK。
 *
 * 四类的处置完全不同，所以上游需要分开上报而不是只知道「没认出来」：
 * 前两类说明这段不是合法 x86，后两类说明是合法 x86 但 tatum 写不出来。
 */
enum {
    LANG_DISASM_OK = 0,      /* 成功解码 */
    LANG_DISASM_UNKNOWN,     /* 没有任何形式匹配（未知操作码） */
    LANG_DISASM_TRUNCATED,   /* 剩余字节不够构成一条指令 */
    LANG_DISASM_PREFIX_ONLY, /* 有前缀但没有操作码 */
    LANG_DISASM_UNENCODABLE  /* 解码成功但 tatum 汇编不回原字节 */
};

typedef struct {
    /* 单条指令文本（含助记符与操作数，不含地址列与字节列）。
     * 未识别时为 `db 0x..[, 0x..]` 序列。 */
    char text[192];
    /* 消耗的字节数（> 0）。 */
    int len;
    /* 1 = 成功解码；0 = 按 db 退化（未知操作码或截断）。 */
    int known;
    /* 未识别的原因，取上面的 LANG_DISASM_* 之一。 */
    int reason;
    /* 1 = 含 64 位 RIP 相对寻址。这种编码只能由符号产生，tatum 源语言里
     * 没有对应写法（`rip` 不是寄存器），所以往返判据对该条不适用；
     * 上层可据此在输出里标注。 */
    int rip_rel;
} LangDisasmInsn;

/* 编码解剖字节段（ADR-0284 D2 / TC-477）：把一条已解码指令消耗的
 * 字节划分成互不重叠的字段，按偏移升序恰好覆盖 [0, len)。 */
#define LANG_DISASM_ANAT_MAX_FIELDS 8
#define LANG_DISASM_ANAT_LEGACY_PREFIX 1
#define LANG_DISASM_ANAT_REX 2
#define LANG_DISASM_ANAT_REX2 3
#define LANG_DISASM_ANAT_VEX 4
#define LANG_DISASM_ANAT_EVEX 5
#define LANG_DISASM_ANAT_XOP 6
#define LANG_DISASM_ANAT_OPCODE 7
#define LANG_DISASM_ANAT_MODRM 8
#define LANG_DISASM_ANAT_SIB 9
#define LANG_DISASM_ANAT_DISP 10
#define LANG_DISASM_ANAT_IMM 11

typedef struct {
    int kind;   /* LANG_DISASM_ANAT_* */
    int offset; /* byte offset from the instruction start */
    int len;    /* byte count (> 0) */
} LangDisasmAnatField;

typedef struct {
    int n_fields;
    LangDisasmAnatField fields[LANG_DISASM_ANAT_MAX_FIELDS];
} LangDisasmAnat;

/* 反汇编一条指令。avail == 0 时返回 0；否则返回消耗的字节数（> 0）。
 *
 * bits 只接受 16/32/64，其余按 16 处理；base 是这段字节对应镜像的起始
 * 地址（`org` 语义），只影响分支目标的渲染。 */
int lang_disasm_one(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                    LangDisasmInsn *out);

/* 与 lang_disasm_one 同契约；anat 非 NULL 时额外输出字节段解剖
 * （known == 0 时 n_fields == 0）。anat 为 NULL 时与 lang_disasm_one
 * 完全等价。 */
int lang_disasm_one_anatomy(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                            LangDisasmInsn *out, LangDisasmAnat *anat);

/* 门控信息（TC-527 / ADR-0310）：命中形式的 ISA 要求与 disp8×N 比例。 */
typedef struct {
    CpuFeat gate; /* 命中形式的 feat 并集（InsnDef.feat | InsnForm.feat）；
                   * 全零 = 不限制（基础指令或手写族无数据行）。 */
    int disp8n;   /* disp8×N 缩放（EVEX 元组导出；未缩放为 1）。 */
} LangDisasmGate;

/* 与 lang_disasm_one_anatomy 同契约；gate 非 NULL 时额外输出命中形式的
 * 门控信息。known == 0 或无形式命中时 gate 为全零 / disp8n == 1。
 * gate 为 NULL 时与 lang_disasm_one_anatomy 完全等价。 */
int lang_disasm_one_gate(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                         LangDisasmInsn *out, LangDisasmAnat *anat, LangDisasmGate *gate);

/* 地址列宽（十六进制位数）：16 位 4、32 位 8、64 位 16。 */
int lang_disasm_addr_digits(int bits);

/* 输出一行 `地址  字节  文本`（ADR-0053 D6：`tatum --disasm` 与
 * `tatum-dbg` 的 `U` 必须共用同一个渲染函数，版式只此一处）。
 * rip_rel 为真的行尾追加 `; rip-rel` 标注。 */
void lang_disasm_print_row(FILE *out, int digits, uint64_t addr, const unsigned char *bytes,
                           int len, const LangDisasmInsn *ins);

/* 带角色的同一版式（ADR-0103 D5）：地址 / 字节 / 文本 / `; rip-rel`
 * 分别套 `address`/`bytes`/分类器/`comment` 角色。
 *
 * **`enabled == false` 时输出与 `lang_disasm_print_row` 逐字节相同**，
 * 这是两条路径一致性的判据（`test_lang_disasm` 用语料逐行比对）。
 * 关闭颜色时调用方仍应走 `print_row` 快路径——本函数供开启时使用，
 * 存在只为「同一版式可被单测证明」这一目的。 */
void lang_disasm_print_row_themed(FILE *out, const TatumTheme *theme, int enabled, int digits,
                                  uint64_t addr, const unsigned char *bytes, int len,
                                  const LangDisasmInsn *ins);

#endif /* TATUM_LANG_DISASM_H */
