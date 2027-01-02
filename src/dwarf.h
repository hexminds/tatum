/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_DWARF_H
#define TATUM_DWARF_H

/* DWARF 调试节编码（ADR-0099 / ADR-0101）。两种 flavor：
 *   ELF32/64：DWARF 3，节 .debug_{abbrev,info,line,aranges}，
 *             地址字段走重定位、writer 生成 .rela.*（TC-136）；
 *   Mach-O 32/64：DWARF 2，节 __debug_{abbrev,info,line,str} 落 __DWARF 段，
 *             字符串用 DW_FORM_strp，地址写 .text 节内偏移、**不挂重定位**
 *             （NASM 3.02 实测 4 节 nreloc 全 0，TC-138 / ADR-0101 D2）。
 * 调试节作为普通 LangObjSection 追加；坐标来自 LangAsmSpans + LangSrcMap，
 * 不解析源码文本，也不新立 `%line` 判据。 */

#include "lang_asm.h"
#include "lang_obj.h"
#include "strutil.h"

#include <stdbool.h>

/* ELF：成功返回 true 且 obj 追加 4 个 .debug_* 节；失败不修改 obj。
 * spans 可为 NULL（此时只生成 CU 与空行表）。ir 提供语句行号解析
 * （`lang_ir_debug_line`，ADR-0242 D4），可为 NULL。name 为输入路径；
 * CU DW_AT_name 与单条 file_names 表项取首个产出字节的 .text 语句所辖
 * `%line` 标记的文件名（`lang_ir_debug_file`，ADR-0099 D3），无标记时回退
 * 到 name。 */
bool dwarf_emit_elf(LangObj *obj, const LangAsmSpans *spans, const LangIr *ir, const char *name,
                    bool is64);

/* Mach-O：成功返回 true 且 obj 追加 4 个 __debug_* 节（无重定位）。
 * spans 可为 NULL。 */
bool dwarf_emit_macho(LangObj *obj, const LangAsmSpans *spans, const LangIr *ir, const char *name,
                      bool is64);

#endif /* TATUM_DWARF_H */
