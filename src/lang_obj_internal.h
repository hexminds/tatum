/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_OBJ_INTERNAL_H
#define TATUM_LANG_OBJ_INTERNAL_H

/* 目标文件 writer 内部共享原型（TC-262 拆分后的单一内部头）。
 * 仅供 src/lang_obj*.c 使用；公共契约仍由 lang_obj.h 提供。 */

#include "lang_obj.h"

#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- lang_obj.c ---- */
void *obj_xmalloc(size_t n);
uint64_t align_up(uint64_t v, uint64_t a);

#endif /* TATUM_LANG_OBJ_INTERNAL_H */
