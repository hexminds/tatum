/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_DIAG_SUPPRESS_H
#define TATUM_DIAG_SUPPRESS_H

#include "diag.h"
#include "diag_codes_table.h" /* 生成物：码 → 级别（ADR-0057 D6） */

#include <string.h>

/* 校验一条抑制规格（ADR-0057 D2）：两字母前缀或五字符码，大小写敏感。
 *
 * 写成头文件里的 static 函数，是因为它只查表、不需要 Diag 实例，而
 * config.c 是独立编译的（不链核心库）。diag.c、config.c、cli.c 各带
 * 一份——代价是一张 421 项的表，换掉一个跨模块链接依赖。
 *
 * error 级别不可抑制（D1）：返回 DIAG_SUPPRESS_IS_ERROR，调用方据此报
 * CL017，绝不静默失效。 */
static inline DiagSuppressStatus diag_suppress_check(const char *spec) {
    size_t n = spec ? strlen(spec) : 0;

    if (n == 2) {
        /* 前缀：只要该前缀下有任一条码即合法；error 码不受前缀影响。 */
        for (size_t i = 0; i < DIAG_CODE_TABLE_LEN; i++) {
            const char *c = DIAG_CODE_TABLE[i].code;
            if (c[0] == spec[0] && c[1] == spec[1]) {
                return DIAG_SUPPRESS_OK;
            }
        }
        return DIAG_SUPPRESS_BAD_SPEC;
    }
    if (n != 5) {
        return DIAG_SUPPRESS_BAD_SPEC;
    }
    for (size_t i = 0; i < DIAG_CODE_TABLE_LEN; i++) {
        if (strcmp(DIAG_CODE_TABLE[i].code, spec) == 0) {
            return DIAG_CODE_TABLE[i].level == DIAG_ERROR ? DIAG_SUPPRESS_IS_ERROR
                                                          : DIAG_SUPPRESS_OK;
        }
    }
    return DIAG_SUPPRESS_BAD_SPEC;
}

/* 校验一条 warning 提升规格（ADR-0100 D4）：与抑制规格共用词表，但
 * 必须**至少命中一个 warning 码**——写成 error 码、note 码或只含
 * error/note 的前缀都非法（否则用户以为提升生效了）。不支持大小写折叠，
 * 与 ADR-0057 D2 一致。static inline 的原因同上：cli.c 与 diag.c 共用。 */
static inline int diag_warn_spec_valid(const char *spec) {
    size_t n = spec ? strlen(spec) : 0;

    if (n == 2) {
        for (size_t i = 0; i < DIAG_CODE_TABLE_LEN; i++) {
            const char *c = DIAG_CODE_TABLE[i].code;
            if (c[0] == spec[0] && c[1] == spec[1] && DIAG_CODE_TABLE[i].level == DIAG_WARNING) {
                return 1;
            }
        }
        return 0;
    }
    if (n != 5) {
        return 0;
    }
    for (size_t i = 0; i < DIAG_CODE_TABLE_LEN; i++) {
        if (strcmp(DIAG_CODE_TABLE[i].code, spec) == 0) {
            return DIAG_CODE_TABLE[i].level == DIAG_WARNING;
        }
    }
    return 0;
}

#endif /* TATUM_DIAG_SUPPRESS_H */
