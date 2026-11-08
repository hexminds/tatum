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
static char *lower_name(const char *name, char *buf, size_t cap,
                        bool *is_heap) {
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

bool ms_remove(MacroStore *ms, const char *name) {
    /* 先精确匹配 */
    unsigned b = hash_name(name);
    MNode **link = &ms->buckets[b];
    while (*link) {
        if (strcmp((*link)->m->name, name) == 0) {
            MNode *dead = *link;
            *link = dead->next;
            if (dead->m->icase) {
                ms->n_icase--;
            }
            macro_free(dead->m);
            free(dead);
            return true;
        }
        link = &(*link)->next;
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
        b = hash_name(lower);
        link = &ms->buckets[b];
        while (*link) {
            if (strcmp((*link)->m->name, lower) == 0) {
                MNode *dead = *link;
                *link = dead->next;
                if (dead->m->icase) {
                    ms->n_icase--;
                }
                macro_free(dead->m);
                free(dead);
                removed = true;
                break;
            }
            link = &(*link)->next;
        }
    }
    if (is_heap) {
        free(lower);
    }
    return removed;
}

Macro *macro_new(const char *name, MacroKind kind, bool icase, int nparams) {
    Macro *m = (Macro *)calloc(1, sizeof(Macro));
    if (!m) {
        diag_oom();
    }
    m->decl_name = str_dup(name);
    m->name = icase ? str_lower_dup(name) : str_dup(name);
    m->kind = kind;
    m->icase = icase;
    m->recursive = false;
    m->nparams = nparams;
    m->paren_decl = 0;
    tv_init(&m->body);
    m->value = 0;
    m->lines = NULL;
    m->n_lines = 0;
    m->min_params = nparams;
    m->max_params = nparams;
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
    tv_free(&m->body);
    for (size_t i = 0; i < m->n_lines; i++) {
        free(m->lines[i]);
    }
    free(m->lines);
    for (size_t i = 0; i < m->n_defaults; i++) {
        tv_free(&m->defaults[i]);
    }
    free(m->defaults);
    free(m);
}
