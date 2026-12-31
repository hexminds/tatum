/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_CODEVIEW_H
#define TATUM_CODEVIEW_H

/* CodeView 8 调试节编码（ADR-0101 / TC-139），照 NASM 3.02 实测：
 * .debug$S = signature(4) + 子节序列{kind:u32,size:u32,payload}：
 *   f3 STRTAB、f4 FILECHKSMS、f2 LINES、f1 SYMBOLS；
 * .debug$T = signature(4) + 类型记录{len:u16,kind:u16,data}：
 *   LF_ARGLIST(0x1201) + LF_PROCEDURE(0x1008)。
 * 坐标来自 LangAsmSpans + LangSrcMap；地址字段走 LangObj 重定位。 */

#include "lang_asm.h"
#include "lang_obj.h"
#include "strutil.h"

#include <stdbool.h>

/* 成功返回 true 且 obj 追加 .debug$S / .debug$T；失败不改 obj。
 * spans 可为 NULL。ir 提供语句行号解析（`lang_ir_debug_line`，ADR-0242 D4）。 */
bool codeview_emit_win(LangObj *obj, const LangAsmSpans *spans, const LangIr *ir, const char *name,
                       bool is64);

#endif /* TATUM_CODEVIEW_H */
