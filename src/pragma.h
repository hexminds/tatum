/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_PRAGMA_H
#define TATUM_PRAGMA_H

#include <stdbool.h>
#include <stddef.h>

/* `%pragma` 里**会改产物**的开关（ADR-0094 D6）。
 *
 * 预处理与汇编是两段（ADR-0071 D3），中间的临时流只带文本，`%pragma` 在
 * 第一段就被消费掉了。所以这类状态必须由 `run_pipeline()` 显式带过第二段，
 * 不能靠「第二段再扫一遍」或全局变量。
 *
 * 目前只有一项：Mach-O 的 `subsections_via_symbols`（头 flags 置位，并按
 * NASM 语义关闭跳转短形择优）。另带 -MD 模式下第一段收集的依赖路径表
 * （ADR-0267）。 */
typedef struct {
    bool macho_subsections_via_symbols;
    char **deps;
    size_t n_deps;
} TatumPragmas;

#endif /* TATUM_PRAGMA_H */
