/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_pool.h"

#include "diag.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* 分块 arena：每块 8 KiB，字符串按块顺序存放，整池一次性释放。
 * 与逐串 malloc 相比，省掉每个串的分配头与 size class 取整——
 * 4 字节的 "mov" 从 32B 降到 4B（ADR-0037 D1）。 */
#define POOL_BLOCK_SIZE 8192u
#define POOL_MIN_SLOTS 256u

typedef struct PoolBlock {
    struct PoolBlock *next;
    size_t used;
    size_t cap;
    char data[1]; /* 实际容量 cap */
} PoolBlock;

typedef struct {
    const char *text; /* NULL = 空槽 */
    size_t len;
    uint64_t hash;
} PoolSlot;

struct LangPool {
    PoolBlock *blocks;
    PoolSlot *slots;
    size_t nslots; /* 2 的幂 */
    size_t n;      /* 已驻留的不同串数 */
    size_t bytes;  /* 已驻留的字节数（不含终结符） */
};

static uint64_t pool_hash(const char *s, size_t n) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    for (size_t i = 0; i < n; i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

LangPool *lang_pool_new(void) {
    LangPool *p = (LangPool *)calloc(1, sizeof *p);
    if (!p) {
        diag_oom();
    }
    return p;
}

void lang_pool_free(LangPool *pool) {
    if (!pool) {
        return;
    }
    PoolBlock *b = pool->blocks;
    while (b) {
        PoolBlock *next = b->next;
        free(b);
        b = next;
    }
    free(pool->slots);
    free(pool);
}

/* 从 arena 取 n 字节（含终结符的空间由调用方计入）。 */
static char *pool_alloc(LangPool *p, size_t n) {
    PoolBlock *b = p->blocks;
    if (!b || b->cap - b->used < n) {
        size_t want = n > POOL_BLOCK_SIZE ? n : POOL_BLOCK_SIZE;
        PoolBlock *nb = (PoolBlock *)malloc(sizeof *nb + want);
        if (!nb) {
            diag_oom();
        }
        nb->used = 0;
        nb->cap = want;
        nb->next = p->blocks;
        p->blocks = nb;
        b = nb;
    }
    char *r = b->data + b->used;
    b->used += n;
    return r;
}

static void pool_rehash(LangPool *p, size_t ns) {
    PoolSlot *slots = (PoolSlot *)calloc(ns, sizeof *slots);
    if (!slots) {
        diag_oom();
    }
    for (size_t k = 0; k < p->nslots; k++) {
        PoolSlot *old = &p->slots[k];
        if (!old->text) {
            continue;
        }
        size_t j = (size_t)(old->hash & (uint64_t)(ns - 1));
        while (slots[j].text) {
            j = (j + 1) & (ns - 1);
        }
        slots[j] = *old;
    }
    free(p->slots);
    p->slots = slots;
    p->nslots = ns;
}

const char *lang_pool_intern(LangPool *pool, const char *s, size_t n) {
    if (pool->nslots == 0) {
        pool_rehash(pool, POOL_MIN_SLOTS);
    }
    uint64_t h = pool_hash(s, n);
    size_t mask = pool->nslots - 1;
    size_t j = (size_t)(h & (uint64_t)mask);
    while (pool->slots[j].text) {
        if (pool->slots[j].hash == h && pool->slots[j].len == n &&
            memcmp(pool->slots[j].text, s, n) == 0) {
            return pool->slots[j].text;
        }
        j = (j + 1) & mask;
    }

    char *dst = pool_alloc(pool, n + 1);
    if (n) {
        memcpy(dst, s, n);
    }
    dst[n] = '\0';
    pool->slots[j].text = dst;
    pool->slots[j].len = n;
    pool->slots[j].hash = h;
    pool->n++;
    pool->bytes += n;

    if (pool->n * 10 > pool->nslots * 7) { /* 装载因子 0.7 */
        pool_rehash(pool, pool->nslots * 2);
    }
    return dst;
}

size_t lang_pool_entries(const LangPool *pool) { return pool ? pool->n : 0; }

size_t lang_pool_bytes(const LangPool *pool) { return pool ? pool->bytes : 0; }
