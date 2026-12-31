/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_STRUTIL_H
#define TATUM_STRUTIL_H

#include <stddef.h>

/* 动态字符串缓冲区 */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} SBuf;

void sbuf_init(SBuf *b);
void sbuf_free(SBuf *b);
void sbuf_putc(SBuf *b, char c);
void sbuf_putn(SBuf *b, const char *s, size_t n);
void sbuf_puts(SBuf *b, const char *s);
void sbuf_printf(SBuf *b, const char *fmt, ...);
/* 取出缓冲区内容（调用方负责 free），缓冲区复位 */
char *sbuf_steal(SBuf *b);

char *str_dup(const char *s);
char *str_dup_n(const char *s, size_t n);
char *str_trim_dup(const char *s);
char *str_lower_dup(const char *s);

#endif /* TATUM_STRUTIL_H */
