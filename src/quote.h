/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_QUOTE_H
#define TATUM_QUOTE_H

#include <stdbool.h>
#include <stddef.h>

/* 引号字面量的解码状态（ADR-0069 D4：全仓唯一实现）。
 *
 * 语义按 NASM §3.4.2：单引号与双引号**不处理**任何转义，反引号处理
 * C 风格转义。词法层的切分规则与这里一致——单/双引号遇同引号即结束，
 * 没有双写逃逸。 */
typedef enum {
    QUOTE_OK = 0,
    QUOTE_ERR_SHORT,          /* 不足两侧引号，或首字符不是引号 */
    QUOTE_ERR_ESCAPE_EOL,     /* 反引号串尾部孤立反斜杠 */
    QUOTE_ERR_BAD_HEX,        /* \x 后没有十六进制位 */
    QUOTE_ERR_BAD_UNICODE,    /* \u/\U 后无位，或码点为代理区/超范围 */
    QUOTE_ERR_UNKNOWN_ESCAPE, /* 未定义的转义（NASM 静默取字符，我们报错） */
    QUOTE_ERR_NO_SPACE        /* 输出缓冲不足 */
} QuoteStatus;

typedef struct {
    QuoteStatus status;
    size_t off; /* 出错位置在 lit 内的字节偏移（供调用方换算列号） */
    char esc;   /* 触发 QUOTE_ERR_UNKNOWN_ESCAPE 的字符 */
} QuoteErr;

/* 解码 lit[0, len) 这个含首尾引号的字面量。out 至少需要 len 字节容量：
 * 最短的转义序列是 2 字符出 1 字节，\uHHHH 是 6 字符最多出 3 字节，
 * \UHHHHHHHH 是 10 字符最多出 4 字节，均不膨胀。*n 返回解码后字节数。
 * 失败时 *n 无意义，err（可为 NULL）带状态与偏移。 */
QuoteStatus quote_decode(const char *lit, size_t len, unsigned char *out, size_t cap, size_t *n,
                         QuoteErr *err);

/* lit 是否以反引号开头（即是否走转义语义）。 */
bool quote_is_backtick(const char *lit);

/* 把一个**已校验**的码点编码成 UTF-8，最多写 4 字节，返回字节数。
 * 代理区与超范围判断由调用方负责（quote_decode 在编码前已拒收）。 */
size_t quote_utf8_encode(unsigned cp, unsigned char *out);

#endif
