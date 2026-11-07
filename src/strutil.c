#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SBUF_INIT_CAP 64

void sbuf_init(SBuf *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void sbuf_free(SBuf *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static void sbuf_reserve(SBuf *b, size_t extra) {
    if (b->len + extra + 1 <= b->cap) {
        return;
    }
    size_t ncap = b->cap ? b->cap : SBUF_INIT_CAP;
    while (ncap < b->len + extra + 1) {
        ncap *= 2;
    }
    char *nd = (char *)realloc(b->data, ncap);
    if (!nd) {
        fprintf(stderr, "tatum: out of memory\n");
        exit(2);
    }
    b->data = nd;
    b->cap = ncap;
}

void sbuf_putc(SBuf *b, char c) {
    sbuf_reserve(b, 1);
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

void sbuf_putn(SBuf *b, const char *s, size_t n) {
    sbuf_reserve(b, n);
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void sbuf_puts(SBuf *b, const char *s) {
    sbuf_putn(b, s, strlen(s));
}

void sbuf_printf(SBuf *b, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        return;
    }
    sbuf_reserve(b, (size_t)need);
    vsnprintf(b->data + b->len, b->cap - b->len, fmt, ap2);
    va_end(ap2);
    b->len += (size_t)need;
}

char *sbuf_steal(SBuf *b) {
    if (!b->data) {
        /* 空缓冲区也返回可释放的字符串 */
        char *s = (char *)malloc(1);
        if (!s) {
            fprintf(stderr, "tatum: out of memory\n");
            exit(2);
        }
        s[0] = '\0';
        return s;
    }
    char *s = b->data;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return s;
}

char *str_dup(const char *s) {
    return str_dup_n(s, strlen(s));
}

char *str_dup_n(const char *s, size_t n) {
    char *d = (char *)malloc(n + 1);
    if (!d) {
        fprintf(stderr, "tatum: out of memory\n");
        exit(2);
    }
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

char *str_trim_dup(const char *s) {
    const char *begin = s;
    while (*begin == ' ' || *begin == '\t') {
        begin++;
    }
    size_t n = strlen(begin);
    while (n > 0 && (begin[n - 1] == ' ' || begin[n - 1] == '\t')) {
        n--;
    }
    return str_dup_n(begin, n);
}

char *str_lower_dup(const char *s) {
    size_t n = strlen(s);
    char *d = str_dup_n(s, n);
    for (size_t i = 0; i < n; i++) {
        if (d[i] >= 'A' && d[i] <= 'Z') {
            d[i] = (char)(d[i] - 'A' + 'a');
        }
    }
    return d;
}
