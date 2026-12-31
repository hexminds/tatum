/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_ALLOC_H
#define TATUM_ALLOC_H

#include <stddef.h>

/* 全仓唯一的内存分配原语：分配失败经 diag_oom() 终止进程，不返回 NULL。
 * 空尺寸按 1 字节分配，与各模块原有行为一致。 */
void *tatum_xmalloc(size_t n);
void *tatum_xrealloc(void *p, size_t n);

#endif /* TATUM_ALLOC_H */
