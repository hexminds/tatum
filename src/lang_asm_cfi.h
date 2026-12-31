/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* .cfi_* 指令族（ADR-0282 D2/D3）。
 *
 * 只在 NASM 方言 + ELF 对象格式下可用：产出 ELF .eh_frame 的 CIE/FDE，
 * 供链接器合并进最终映像。PE 的 unwind 仍走 MASM `PROC FRAME` 路径
 * （ADR-0282 D5）。 */

#ifndef TATUM_LANG_ASM_CFI_H
#define TATUM_LANG_ASM_CFI_H

#include "lang_asm_internal.h"

/* 词首是否 .cfi_（大小写不敏感）。 */
bool lang_asm_cfi_word(const char *w);

/* 处理一条 .cfi_* 语句。返回 false 表示已报错。 */
bool lang_asm_cfi_stmt(Asm *a, const LangIrStmt *s, size_t body);

/* 汇编收尾：帧未闭合时报错（第二趟结束后调用）。 */
bool lang_asm_cfi_finish(Asm *a);

/* 释放 CFI 状态里的缓冲。 */
void lang_asm_cfi_free(Asm *a);

#endif /* TATUM_LANG_ASM_CFI_H */
