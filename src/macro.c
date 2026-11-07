#include "macro.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MS_BUCKETS 1024

typedef struct MNode {
    struct MNode *next;
    Macro *m; /* 键为 m->name（i 变体已小写化） */
} MNode;

struct MacroStore {
    MNode *buckets[MS_BUCKETS];
};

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
        fprintf(stderr, "tatum: out of memory\n");
        exit(2);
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
            /* 替换旧定义 */
            macro_free(n->m);
            n->m = m;
            return true;
        }
    }
    MNode *node = (MNode *)malloc(sizeof(MNode));
    if (!node) {
        fprintf(stderr, "tatum: out of memory\n");
        exit(2);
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
    char *lower = str_lower_dup(name);
    const Macro *m = ms_find(ms, lower);
    free(lower);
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
            macro_free(dead->m);
            free(dead);
            return true;
        }
        link = &(*link)->next;
    }
    /* 再按不敏感（小写键）匹配 */
    char *lower = str_lower_dup(name);
    if (strcmp(lower, name) != 0) {
        b = hash_name(lower);
        link = &ms->buckets[b];
        while (*link) {
            if (strcmp((*link)->m->name, lower) == 0) {
                MNode *dead = *link;
                *link = dead->next;
                macro_free(dead->m);
                free(dead);
                free(lower);
                return true;
            }
            link = &(*link)->next;
        }
    }
    free(lower);
    return false;
}

Macro *macro_new(const char *name, MacroKind kind, bool icase, int nparams) {
    Macro *m = (Macro *)calloc(1, sizeof(Macro));
    if (!m) {
        fprintf(stderr, "tatum: out of memory\n");
        exit(2);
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
