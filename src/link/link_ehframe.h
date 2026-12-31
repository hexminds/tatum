/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* .eh_frame 合并（ADR-0282 D4）。 */

#ifndef TATUM_LINK_EHFRAME_H
#define TATUM_LINK_EHFRAME_H

#include "link_internal.h"

/* 去重输出 .eh_frame 里的重复 CIE，并重写受影响 FDE 的 CIE 指针。
 * 没有 .eh_frame 或节布局不是本模块认识的形式时原样保留并返回 true。 */
bool link_ehframe_merge(LinkImage *img);

#endif /* TATUM_LINK_EHFRAME_H */
