/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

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
#include "lang_obj.h"
#include "lang_pool.h"
#include "lang_vocab.h"
#include "strutil.h"

#include <stdbool.h>

/* 一条语句在输出中的位置与字节（ADR-0052 D5）。
 *
 * 数据源与 `-l` 清单同一份布局记录，因此 addr 与清单里的地址列同算法：
 * org 基址 + 段文件偏移 + 段内偏移。bytes 是**本模块分配的副本**（所有权
 * 随 spans 走，由 lang_asm_spans_free 释放）：调用方常在上层立即释放 obj，
 * 若这里指向节缓冲就会拿到悬垂指针。不产出字节的语句（`bits`、`org`、
 * 单独标签等）len = 0、bytes = NULL。 */
typedef struct {
    int line;                   /* 源行号（1 基） */
    int sec;                    /* 节下标；-1 表示该语句不在任何段内 */
    uint64_t addr;              /* 语句地址 */
    uint32_t len;               /* 实际写出的字节数 */
    uint64_t sec_off;           /* 段缓冲内字节起点（内部字段，ADR-0281 byte_offset 用） */
    const unsigned char *bytes; /* 字节起点；len = 0 时为 NULL */
} LangAsmSpan;

typedef struct {
    LangAsmSpan *v;
    size_t n, cap;
} LangAsmSpans;

/* 调用方必须先整体零初始化（`LangAsmOptions opt; memset(&opt, 0, sizeof opt);`）
 * 再逐字段赋值：本结构会长出新字段，逐个赋值会让未写的字段带着栈垃圾
 * 走进汇编器（2026-11-20 加 `spans` 时就踩过这条——批量路径少一次 memset，
 * 结果把它当成非 NULL 的收集请求，直接段错误）。 */
typedef struct {
    /* 分支位移策略：0 = 自动松弛到最短形式（默认）；1 = 固定 near。 */
    int branch_relax;
    /* 编码择优档位（ADR-0213）：TATUM_OPT_FULL（0，默认全择优）、
     * TATUM_OPT_NONE（-O0）或 TATUM_OPT_IMM（-O1）。档位是编码选择的
     * 上限，与 branch_relax（显式全近开关）叠加：两者任一要求近形即近形。 */
    int opt_level;
    /* 收窄点越界策略（ADR-0068）：0 = 报错拒收（默认）；1 = 警告并截断。
     * 只影响 A 族（字段宽度固定）；B 族（值域参与形式选择）恒为错误。 */
    int number_overflow;
    /* `times` 单条语句的重复上限（ADR-0073 D4）：0 = 用公共默认
     * TATUM_DEFAULT_MAX_REP；与 `%rep`/`#repeat` 共用 `--max-rep` 口径。 */
    int max_rep;
    /* 非 0：按 NASM 方言汇编（ADR-0074 D3）——`equ`、`section .name align=N`、
     * 裸内存默认 byte、`align` 默认填 0x90、`d16` 取模式默认宽度。 */
    int nasm;
    /* 非 0：按 ASM86/MASM 方言汇编（ADR-0162）。影响 `;` 之外的语法子集、
     * 裸数据符号的「内存」默认、`SEGMENT AT` 绝对段与 `OFFSET` 取值。 */
    int asm86;
    /* 非 0：按 MASM 方言汇编（ADR-0217）。asm86 同时为真，表示沿用
     * ASM86 的词法/表达式/绝对段内核；本字段只打开 MASM 扩展构造。 */
    int masm;
    /* 非 0：后端编码按 ASM86 兼容习惯选择等价形式（ADR-0162 D3），
     * 与 asm86（词法/语法方言）正交。目前只影响 `op reg,reg` 的方向位。 */
    int compat_asm86;
    /* ASM86 绝对段的 ROM 映像（ADR-0162 D4）：rom_size 为 0 时按
     * [最小初始化地址, 最大结束地址] 紧凑输出；非 0 时必须是 2 的幂，
     * 窗口起点按 min/N*N 下取整。rom_fill_set 为 0 时，有 rom_size 用
     * 0xFF、无 rom_size 用 0x00。rom_checksum 非 0 时把末字节写成
     * 「其余字节和的二进制补码」。 */
    uint64_t rom_size;
    int rom_fill;
    int rom_fill_set;
    int rom_checksum;
    /* `incbin` 的文件搜索目录（ADR-0085 D4）：先按字面路径找，再依次
     * 尝试这些目录。借用 TatumOptions 的数组，调用方保证生命周期。 */
    const char *const *include_dirs;
    int n_include_dirs;
    /* 输出格式：LANG_FMT_BIN（默认）或 LANG_FMT_ELF64。 */
    LangAsmFormat format;
    /* 非 NULL 时：成功汇编后把清单（listing）文本追加到该缓冲区。
     * 由调用方初始化缓冲区；失败时不写入。 */
    SBuf *listing;
    /* 非 NULL 时：成功汇编后按语句顺序导出地址与字节（ADR-0052 D5，
     * 供交互式前端逐行回显）。数组由本模块分配，用
     * lang_asm_spans_free 释放；失败时不写入。 */
    LangAsmSpans *spans;
    /* `[map]`（ADR-0212 / TC-300）：非 NULL 时收集映射文本（仅当源码
     * 出现 `[map]`）。`map_path_out` 非 NULL 时写回路径，NULL = stdout；
     * `output_name` 供表头使用，NULL 记作 "-"。调用方负责写文件。 */
    SBuf *map;
    const char **map_path_out;
    const char *output_name;
    /* 非 0：Mach-O 的 `%pragma macho subsections_via_symbols` 生效
     * （ADR-0094 D1/D2）。两个效果：写 MH_SUBSECTIONS_VIA_SYMBOLS 到对象
     * 头；按 NASM 语义关闭跳转短形择优（所有 `jmp`/`jcc` 走近形，显式
     * `short`/`near`、`call`、`loop`/`jcxz` 不受影响）。 */
    int macho_subsections_via_symbols;
    /* Optional IR dependency sink (ADR-0266): when non-NULL, asm_incbin records
     * each resolved incbin asset path into deps_ir->deps. */
    LangIr *deps_ir;
    /* `--report-isa` 收集器（TC-531 / ADR-0311）：非 NULL 时第二趟把每条
     * 产生字节的语句记入门控或手写未决桶；其余路径零开销不激活。 */
    struct IsaAuditCollector *audit;
} LangAsmOptions;

/* Resolve an incbin path against src_file's directory (when relative), literal path,
 * and -I search directories (ADR-0266). Returns heap-allocated resolved path or NULL. */
char *lang_incbin_resolve(const char *src_file, const char *name, const char *const *include_dirs,
                          int n_include_dirs);

/* Scan IR statements for incbin directives and record resolved asset paths into ir->deps
 * for -M dependency emission (ADR-0266). */
void lang_ir_collect_incbin_deps(LangIr *ir, const char *src_file, const char *const *include_dirs,
                                 int n_include_dirs, LangPool *pool);

/* 释放 spans 收集到的数组及每条语句的字节副本。可重复调用。 */
void lang_asm_spans_free(LangAsmSpans *spans);

/* 汇编 ir，产出目标对象中间表示 obj（obj 由调用方初始化；成功时由
 * 调用方用 lang_obj_free 释放，失败时 obj 保持为空状态）。
 * opt 为 NULL 时按默认选项（bin、自动松弛）处理。
 * pool 提供局部引用合并（`主标.局部`）所需的驻留空间，必须与 ir 同寿。
 * flat binary 字节经 lang_obj_write_bin 得到，与既有输出逐字节一致。 */
bool lang_asm_assemble(const char *file, LangIr *ir, const LangAsmOptions *opt, LangPool *pool,
                       LangObj *obj);

/* The register/mnemonic vocabulary (lang_is_register, lang_is_mnemonic,
 * lang_is_segment_register, lang_reg_width, lang_reg_class, lang_reg_id)
 * lives in lang_vocab.h (TC-419) and is re-exported here so existing
 * assembler-header consumers keep compiling. */

#endif /* TATUM_LANG_ASM_H */
