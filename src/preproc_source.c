/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "preproc_internal.h"

/* preproc_source.c: 环形读缓冲、逻辑行与源读取。 */

/* 从逻辑偏移 off 起的一段连续有效字节（至多到环尾或 used 末尾）。 */
static size_t ring_segment(const Src *s, size_t off, const char **p) {
    size_t i = (s->ring_head + off) % s->ring_cap;
    *p = s->ring + i;
    size_t n = s->ring_used - off;
    size_t to_end = s->ring_cap - i;
    return n < to_end ? n : to_end;
}

static bool ring_find_nl(const Src *s, size_t *off_out) {
    size_t off = 0;
    while (off < s->ring_used) {
        const char *p;
        size_t n = ring_segment(s, off, &p);
        const char *q = (const char *)memchr(p, '\n', n);
        if (q) {
            *off_out = off + (size_t)(q - p);
            return true;
        }
        off += n;
    }
    return false;
}

/* 把 [0, off) 追加到 out，并丢掉这段与紧随其后的 '\n'。 */
static void ring_take(Src *s, size_t off, SBuf *out) {
    size_t done = 0;
    while (done < off) {
        const char *p;
        size_t n = ring_segment(s, done, &p);
        size_t want = off - done;
        if (n > want) {
            n = want;
        }
        sbuf_putn(out, p, n);
        done += n;
    }
    size_t drop = off + 1;
    s->ring_head = (s->ring_head + drop) % s->ring_cap;
    s->ring_used -= drop;
    if (s->ring_used == 0) {
        s->ring_tail = s->ring_head;
    }
}

/* 一次 fread 填满空闲区，允许回绕到 0 继续填第二段；不搬移已有字节。 */
static size_t ring_fill(Src *s) {
    size_t free_n = s->ring_cap - s->ring_used;
    if (free_n == 0) {
        return 0;
    }
    size_t first = s->ring_cap - s->ring_tail;
    if (first > free_n) {
        first = free_n;
    }
    size_t n1 = fread(s->ring + s->ring_tail, 1, first, s->fp);
    s->bytes_read += (unsigned long long)n1;
    if (s->max_input_bytes > 0 && s->bytes_read > s->max_input_bytes) {
        s->limit_failed = true;
        diag_error_c("IO008", s->path, s->cur + 1,
                     "input file exceeds --max-input-bytes limit (%llu bytes)", s->max_input_bytes);
        return 0;
    }
    s->ring_tail = (s->ring_tail + n1) % s->ring_cap;
    s->ring_used += n1;
    if (n1 < first) {
        return n1;
    }
    size_t second = free_n - first;
    if (second == 0) {
        return n1;
    }
    size_t n2 = fread(s->ring + s->ring_tail, 1, second, s->fp);
    s->bytes_read += (unsigned long long)n2;
    if (s->max_input_bytes > 0 && s->bytes_read > s->max_input_bytes) {
        s->limit_failed = true;
        diag_error_c("IO008", s->path, s->cur + 1,
                     "input file exceeds --max-input-bytes limit (%llu bytes)", s->max_input_bytes);
        return 0;
    }
    s->ring_tail = (s->ring_tail + n2) % s->ring_cap;
    s->ring_used += n2;
    return n1 + n2;
}

/* 环已满仍无换行：容量翻倍，把有效区线性化到新缓冲的 [0, used)。 */
static void ring_grow(Src *s) {
    if (s->ring_cap > (size_t)-1 / 2) {
        diag_oom();
    }
    size_t ncap = s->ring_cap * 2;
    char *nd = (char *)malloc(ncap);
    if (!nd) {
        diag_oom();
    }
    size_t done = 0;
    while (done < s->ring_used) {
        const char *p;
        size_t n = ring_segment(s, done, &p);
        size_t want = s->ring_used - done;
        if (n > want) {
            n = want;
        }
        memcpy(nd + done, p, n);
        done += n;
    }
    free(s->ring);
    s->ring = nd;
    s->ring_cap = ncap;
    s->ring_head = 0;
    s->ring_tail = s->ring_used % ncap;
}

/* 默认按行路径：与 ADR-0096 之前逐字节一致。 */
static bool read_logical_line_line(Src *s, int *start) {
    FILE *fp = s->fp;
    SBuf *out = &s->buf;
    int *cur = &s->cur;
    out->len = 0;
    if (out->data) {
        out->data[0] = '\0';
    }
    *start = *cur + 1;

    char buf[4096];
    bool first = true;

    for (;;) {
        bool eof = false;
        for (;;) {
            if (!fgets(buf, sizeof buf, fp)) {
                eof = true;
                break;
            }
            size_t l = strlen(buf);
            s->bytes_read += (unsigned long long)l;
            if (s->max_input_bytes > 0 && s->bytes_read > s->max_input_bytes) {
                s->limit_failed = true;
                diag_error_c("IO008", s->path, *cur + 1,
                             "input file exceeds --max-input-bytes limit (%llu bytes)",
                             s->max_input_bytes);
                return false;
            }
            sbuf_putn(out, buf, l);
            if (l > 0 && buf[l - 1] == '\n') {
                break;
            }
        }
        (*cur)++;

        while (out->len > 0 &&
               (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == '\r')) {
            out->data[--out->len] = '\0';
        }
        if (s->max_line_bytes > 0 && (unsigned long long)out->len > s->max_line_bytes) {
            s->limit_failed = true;
            diag_error_c("IO009", s->path, *cur,
                         "input line exceeds --max-line-bytes limit (%llu bytes)",
                         s->max_line_bytes);
            return false;
        }

        if (eof) {
            if (first && out->len == 0) {
                return false;
            }
            return true;
        }

        if (out->len > 0 && out->data[out->len - 1] == '\\') {
            out->data[--out->len] = '\0';
            first = false;
            continue;
        }
        return true;
    }
}

/* 环形流路径：语义与按行路径相同，物理行计数、剥 \r、续行与 EOF 一致。 */
static bool read_logical_line_stream(Src *s, int *start) {
    SBuf *out = &s->buf;
    out->len = 0;
    if (out->data) {
        out->data[0] = '\0';
    }
    *start = s->cur + 1;
    bool first = true;

    for (;;) {
        size_t nl = 0;
        if (ring_find_nl(s, &nl)) {
            ring_take(s, nl, out); /* '\n' 本身不入 out，与剥尾效果相同 */
            s->cur++;
            while (out->len > 0 &&
                   (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == '\r')) {
                out->data[--out->len] = '\0';
            }
            if (s->max_line_bytes > 0 && (unsigned long long)out->len > s->max_line_bytes) {
                s->limit_failed = true;
                diag_error_c("IO009", s->path, s->cur,
                             "input line exceeds --max-line-bytes limit (%llu bytes)",
                             s->max_line_bytes);
                return false;
            }
            if (out->len > 0 && out->data[out->len - 1] == '\\') {
                out->data[--out->len] = '\0';
                first = false;
                continue;
            }
            return true;
        }
        if (s->ring_used == s->ring_cap) {
            ring_grow(s);
        }
        if (ring_fill(s) == 0) {
            if (s->limit_failed) {
                return false;
            }
            if (first && s->ring_used == 0) {
                return false;
            }
            size_t done = 0;
            while (done < s->ring_used) {
                const char *p;
                size_t n = ring_segment(s, done, &p);
                sbuf_putn(out, p, n);
                done += n;
            }
            s->ring_head = 0;
            s->ring_tail = 0;
            s->ring_used = 0;
            while (out->len > 0 &&
                   (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == '\r')) {
                out->data[--out->len] = '\0';
            }
            if (s->max_line_bytes > 0 && (unsigned long long)out->len > s->max_line_bytes) {
                s->limit_failed = true;
                diag_error_c("IO009", s->path, s->cur + 1,
                             "input line exceeds --max-line-bytes limit (%llu bytes)",
                             s->max_line_bytes);
                return false;
            }
            return true;
        }
    }
}

/* 读取一个逻辑行（以 \ 结尾的物理行续接）。
 * *start 返回逻辑行起始行号；返回 false 表示 EOF。 */
static bool read_logical_line(Src *s, int *start) {
    return s->ring ? read_logical_line_stream(s, start) : read_logical_line_line(s, start);
}

/* ================================================================
 * 多行宏执行引擎
 * ================================================================ */

void src_init_file(Src *s, FILE *fp, const char *path, const LexRules *rules, int read_buffer) {
    memset(s, 0, sizeof *s);
    s->fp = fp;
    s->path = path;
    s->file = path;
    s->rules = rules;
    sbuf_init(&s->buf);
    if (read_buffer > 0) {
        s->ring = (char *)malloc((size_t)read_buffer);
        if (!s->ring) {
            diag_oom();
        }
        s->ring_cap = (size_t)read_buffer;
    }
}

void src_set_limits(Src *s, unsigned long long max_input_bytes, unsigned long long max_line_bytes) {
    s->max_input_bytes = max_input_bytes;
    s->max_line_bytes = max_line_bytes;
}

void src_init_lines(Src *s, const char *const *lines, const int *line_nums, size_t n, int line,
                    const char *file) {
    memset(s, 0, sizeof *s);
    s->lines = lines;
    s->line_nums = line_nums;
    s->nlines = n;
    s->mem_line = line;
    s->file = file;
}

void src_destroy(Src *s) {
    if (s->fp) {
        sbuf_free(&s->buf);
        free(s->ring);
    }
}

bool src_next(Src *s, int *line_no, char **out) {
    if (s->fp) {
        int start = 0;
        if (!read_logical_line(s, &start)) {
            return false;
        }
        SBuf rec;
        sbuf_init(&rec);
        sbuf_putn(&rec, s->buf.data ? s->buf.data : "", s->buf.len);

        /* 逐字符探询：块注释跨行时把后续逻辑行并入同一记录 */
        TokVec probe;
        tv_init(&probe);
        LexState st;
        memset(&st, 0, sizeof st);
        bool complete =
            lexer_feed(&st, s->rules, s->path, start, rec.data ? rec.data : "", true, &probe);
        while (!complete) {
            int nstart = 0;
            if (!read_logical_line(s, &nstart)) {
                break; /* EOF：交给上层报告未闭合块注释 */
            }
            sbuf_putc(&rec, '\n');
            sbuf_putn(&rec, s->buf.data ? s->buf.data : "", s->buf.len);
            complete = lexer_feed(&st, s->rules, s->path, nstart, s->buf.data ? s->buf.data : "",
                                  true, &probe);
        }
        tv_free(&probe);
        *line_no = start;
        *out = str_dup(rec.data ? rec.data : "");
        sbuf_free(&rec);
        return true;
    }
    if (s->ip >= s->nlines) {
        return false;
    }
    *line_no = s->line_nums ? s->line_nums[s->ip] : s->mem_line;
    *out = str_dup(s->lines[s->ip++]);
    return true;
}
