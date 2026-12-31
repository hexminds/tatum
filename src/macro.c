/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "macro.h"

#include "diag.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MS_BUCKETS 1024
#define MS_STACK_NAME 128 /* 小写化常用的栈缓冲大小 */

typedef struct MNode {
    struct MNode *next;
    Macro *m; /* 键为 m->name（i 变体已小写化） */
} MNode;

struct MacroStore {
    MNode *buckets[MS_BUCKETS];
    size_t n_icase; /* i 变体宏数量；为 0 时跳过不敏感查找 */
};

/* 把 name 的 ASCII 大写字母转为小写。
 * 名字长度小于 cap 时写入 buf，否则分配堆空间；*is_heap 标识返回值
 * 是否需要调用方释放。 */
static char *lower_name(const char *name, char *buf, size_t cap, bool *is_heap) {
    size_t n = strlen(name);
    char *out;
    if (n < cap) {
        out = buf;
        *is_heap = false;
    } else {
        out = (char *)malloc(n + 1);
        if (!out) {
            diag_oom();
        }
        *is_heap = true;
    }
    for (size_t i = 0; i <= n; i++) {
        char c = name[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    return out;
}

/* FNV-1a */
static unsigned hash_name(const char *s) {
    unsigned h = 2166136261u;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h & (MS_BUCKETS - 1);
}

MacroStore *ms_new(void) {
    MacroStore *ms = (MacroStore *)calloc(1, sizeof(MacroStore));
    if (!ms) {
        diag_oom();
    }
    return ms;
}

void ms_free(MacroStore *ms) {
    if (!ms) {
        return;
    }
    for (int i = 0; i < MS_BUCKETS; i++) {
        MNode *n = ms->buckets[i];
        while (n) {
            MNode *next = n->next;
            macro_free(n->m);
            free(n);
            n = next;
        }
    }
    free(ms);
}

bool ms_put(MacroStore *ms, Macro *m) {
    unsigned b = hash_name(m->name);
    for (MNode *n = ms->buckets[b]; n; n = n->next) {
        if (strcmp(n->m->name, m->name) == 0) {
            /* 替换旧定义；同步维护 i 变体计数 */
            if (n->m->icase && !m->icase) {
                ms->n_icase--;
            } else if (!n->m->icase && m->icase) {
                ms->n_icase++;
            }
            macro_free(n->m);
            n->m = m;
            return true;
        }
    }
    if (m->icase) {
        ms->n_icase++;
    }
    MNode *node = (MNode *)malloc(sizeof(MNode));
    if (!node) {
        diag_oom();
    }
    node->m = m;
    node->next = ms->buckets[b];
    ms->buckets[b] = node;
    return false;
}

/* 两个名字忽略 ASCII 大小写是否相同 */
static bool same_lower_name(const char *a, const char *b) {
    char abuf[MS_STACK_NAME];
    char bbuf[MS_STACK_NAME];
    bool aheap = false;
    bool bheap = false;
    char *al = lower_name(a, abuf, sizeof abuf, &aheap);
    char *bl = lower_name(b, bbuf, sizeof bbuf, &bheap);
    bool same = strcmp(al, bl) == 0;
    if (aheap) {
        free(al);
    }
    if (bheap) {
        free(bl);
    }
    return same;
}

MsPutMultiResult ms_put_multi(MacroStore *ms, Macro *m, int *conflict_min, int *conflict_max) {
    if (conflict_min) {
        *conflict_min = 0;
    }
    if (conflict_max) {
        *conflict_max = 0;
    }

    /* 同一存储键：相同范围视为重定义并替换；范围重叠视为歧义 */
    unsigned b = hash_name(m->name);
    for (MNode *n = ms->buckets[b]; n; n = n->next) {
        if (strcmp(n->m->name, m->name) != 0) {
            continue;
        }
        if (n->m->min_params == m->min_params && n->m->max_params == m->max_params) {
            if (n->m->icase && !m->icase) {
                ms->n_icase--;
            } else if (!n->m->icase && m->icase) {
                ms->n_icase++;
            }
            macro_free(n->m);
            n->m = m;
            return MS_PUT_REPLACED;
        }
        if (n->m->min_params <= m->max_params && m->min_params <= n->m->max_params) {
            if (conflict_min) {
                *conflict_min = n->m->min_params;
            }
            if (conflict_max) {
                *conflict_max = n->m->max_params;
            }
            return MS_PUT_OVERLAP;
        }
    }

    /* 同名但拼写不同：大小写敏感性必须一致，否则同一调用可能命中
     * 多个大小写规则不同的定义。 */
    for (int i = 0; i < MS_BUCKETS; i++) {
        for (MNode *n = ms->buckets[i]; n; n = n->next) {
            if (n->m->icase != m->icase && same_lower_name(n->m->name, m->name)) {
                return MS_PUT_CASE_CONFLICT;
            }
        }
    }

    if (m->icase) {
        ms->n_icase++;
    }
    MNode *node = (MNode *)malloc(sizeof(MNode));
    if (!node) {
        diag_oom();
    }
    node->m = m;
    node->next = ms->buckets[b];
    ms->buckets[b] = node;
    return MS_PUT_ADDED;
}

/* 在指定存储键下按实参个数选择定义；*count 返回该键的定义数量 */
static const Macro *find_by_arity(const MacroStore *ms, const char *key, int nargs, int *count) {
    unsigned b = hash_name(key);
    const Macro *found = NULL;
    int n = 0;
    for (MNode *node = ms->buckets[b]; node; node = node->next) {
        if (strcmp(node->m->name, key) != 0) {
            continue;
        }
        n++;
        if (nargs >= node->m->min_params && nargs <= node->m->max_params) {
            found = node->m;
        }
    }
    *count = n;
    return found;
}

const Macro *ms_find_multi_args(const MacroStore *ms, const char *name, int nargs, int *n_defs) {
    int n = 0;
    const Macro *m = find_by_arity(ms, name, nargs, &n);
    if (n > 0) {
        *n_defs = n;
        return m;
    }
    if (ms->n_icase == 0) {
        *n_defs = 0;
        return NULL;
    }

    /* 大小写不敏感回退：只统计 i 变体定义 */
    char buf[MS_STACK_NAME];
    bool is_heap = false;
    char *lower = lower_name(name, buf, sizeof buf, &is_heap);
    unsigned b = hash_name(lower);
    const Macro *found = NULL;
    int ni = 0;
    for (MNode *node = ms->buckets[b]; node; node = node->next) {
        if (!node->m->icase || strcmp(node->m->name, lower) != 0) {
            continue;
        }
        ni++;
        if (nargs >= node->m->min_params && nargs <= node->m->max_params) {
            found = node->m;
        }
    }
    if (is_heap) {
        free(lower);
    }
    *n_defs = ni;
    return found;
}

const Macro *ms_find(const MacroStore *ms, const char *name) {
    unsigned b = hash_name(name);
    for (MNode *n = ms->buckets[b]; n; n = n->next) {
        if (strcmp(n->m->name, name) == 0) {
            return n->m;
        }
    }
    return NULL;
}

const Macro *ms_find_icase(const MacroStore *ms, const char *name) {
    /* 没有 i 变体宏时无需小写化，避免每次查找分配内存 */
    if (ms->n_icase == 0) {
        return NULL;
    }
    char buf[MS_STACK_NAME];
    bool is_heap = false;
    char *lower = lower_name(name, buf, sizeof buf, &is_heap);
    const Macro *m = ms_find(ms, lower);
    if (is_heap) {
        free(lower);
    }
    /* 大小写敏感宏不参与不敏感查找 */
    if (m && !m->icase) {
        return NULL;
    }
    return m;
}

/* 删除指定存储键下的全部定义（重载一次清除），返回是否删除过 */
static bool remove_key(MacroStore *ms, const char *key) {
    unsigned b = hash_name(key);
    MNode **link = &ms->buckets[b];
    bool removed = false;
    /* The key may be a name owned by the store itself (%undefalias passes
     * m->name) and removing that macro frees it, so compare against a private
     * copy instead of the caller's pointer (BUG-071). */
    char *k = str_dup(key);
    while (*link) {
        if (strcmp((*link)->m->name, k) == 0) {
            MNode *dead = *link;
            *link = dead->next;
            if (dead->m->icase) {
                ms->n_icase--;
            }
            macro_free(dead->m);
            free(dead);
            removed = true;
        } else {
            link = &(*link)->next;
        }
    }
    free(k);
    return removed;
}

bool ms_remove(MacroStore *ms, const char *name) {
    /* 先精确匹配：同名重载全部删除 */
    if (remove_key(ms, name)) {
        return true;
    }
    if (ms->n_icase == 0) {
        return false;
    }
    /* 再按不敏感（小写键）匹配 */
    char buf[MS_STACK_NAME];
    bool is_heap = false;
    char *lower = lower_name(name, buf, sizeof buf, &is_heap);
    bool removed = false;
    if (strcmp(lower, name) != 0) {
        removed = remove_key(ms, lower);
    }
    if (is_heap) {
        free(lower);
    }
    return removed;
}

/* 删除全部非多行宏定义（%clear）：多行宏定义与别名不动。
 * 返回删除条数，调用方按需报告。 */
size_t ms_clear_single(MacroStore *ms) {
    size_t n = 0;
    for (int i = 0; i < MS_BUCKETS; i++) {
        MNode **pp = &ms->buckets[i];
        while (*pp) {
            MNode *nd = *pp;
            if (nd->m->kind == MK_MULTI) {
                pp = &nd->next;
                continue;
            }
            *pp = nd->next;
            if (nd->m->icase) {
                ms->n_icase--;
            }
            macro_free(nd->m);
            free(nd);
            n++;
        }
    }
    return n;
}

/* 只删除别名定义（%clear defalias）。 */
size_t ms_clear_alias(MacroStore *ms) {
    size_t n = 0;
    for (int i = 0; i < MS_BUCKETS; i++) {
        MNode **pp = &ms->buckets[i];
        while (*pp) {
            MNode *nd = *pp;
            if (nd->m->kind != MK_ALIAS) {
                pp = &nd->next;
                continue;
            }
            *pp = nd->next;
            if (nd->m->icase) {
                ms->n_icase--;
            }
            macro_free(nd->m);
            free(nd);
            n++;
        }
    }
    return n;
}

Macro *macro_new(const char *name, MacroKind kind, bool icase, int nparams) {
    Macro *m = (Macro *)calloc(1, sizeof(Macro));
    if (!m) {
        diag_oom();
    }
    m->decl_name = str_dup(name);
    m->target = NULL;
    m->name = icase ? str_lower_dup(name) : str_dup(name);
    m->kind = kind;
    m->icase = icase;
    m->recursive = false;
    m->nparams = nparams;
    m->paren_decl = 0;
    m->param_mod = NULL;
    tv_init(&m->body);
    m->value = 0;
    m->lines = NULL;
    m->line_nos = NULL;
    m->def_file = NULL;
    m->def_off = 0;
    m->n_lines = 0;
    m->min_params = nparams;
    m->max_params = nparams;
    m->greedy = false;
    m->defaults = NULL;
    m->n_defaults = 0;
    return m;
}

void macro_free(Macro *m) {
    if (!m) {
        return;
    }
    free(m->name);
    free(m->decl_name);
    free(m->target);
    tv_free(&m->body);
    for (size_t i = 0; i < m->n_lines; i++) {
        free(m->lines[i]);
    }
    free(m->lines);
    free(m->line_nos);
    free(m->def_file);
    for (size_t i = 0; i < m->n_defaults; i++) {
        tv_free(&m->defaults[i]);
    }
    free(m->defaults);
    free(m->param_mod);
    free(m);
}
