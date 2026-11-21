#include "lang_symbol.h"

#include "diag.h"

#include <stdlib.h>
#include <string.h>

static uint64_t hash_name(const char *s) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    for (; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    return h;
}

/* 桶数：初始 1024，装载因子 1 时翻倍（ADR-0033 D1）。 */
#define SYMTAB_MIN_BUCKETS 1024u

void lang_symtab_init(LangSymtab *tab) {
    tab->nbuckets = SYMTAB_MIN_BUCKETS;
    tab->buckets = (LangSymNode **)calloc(tab->nbuckets,
                                          sizeof *tab->buckets);
    if (!tab->buckets) {
        diag_oom();
    }
    tab->n = 0;
}

void lang_symtab_free(LangSymtab *tab) {
    for (size_t i = 0; i < tab->nbuckets; i++) {
        LangSymNode *node = tab->buckets[i];
        while (node) {
            LangSymNode *next = node->next;
            free(node->sym.name);
            free(node);
            node = next;
        }
        tab->buckets[i] = NULL;
    }
    free(tab->buckets);
    tab->buckets = NULL;
    tab->nbuckets = 0;
    tab->n = 0;
}

const LangSymbol *lang_symtab_find(const LangSymtab *tab, const char *name) {
    uint64_t h = hash_name(name) % tab->nbuckets;
    for (LangSymNode *node = tab->buckets[h]; node; node = node->next) {
        if (strcmp(node->sym.name, name) == 0) {
            return &node->sym;
        }
    }
    return NULL;
}

/* 桶数翻倍并重挂链。节点不复制——只按名字重算桶位。 */
static void rehash(LangSymtab *tab) {
    size_t        nb = tab->nbuckets * 2;
    LangSymNode **nbuckets = (LangSymNode **)calloc(nb, sizeof *nbuckets);
    if (!nbuckets) {
        diag_oom();
    }
    for (size_t i = 0; i < tab->nbuckets; i++) {
        LangSymNode *node = tab->buckets[i];
        while (node) {
            LangSymNode *next = node->next;
            uint64_t     h = hash_name(node->sym.name) % nb;
            node->next = nbuckets[h];
            nbuckets[h] = node;
            node = next;
        }
    }
    free(tab->buckets);
    tab->buckets = nbuckets;
    tab->nbuckets = nb;
}

bool lang_symtab_define(LangSymtab *tab, const char *file, const char *name,
                        int section, uint64_t base, uint64_t offset,
                        int line, int col) {
    const LangSymbol *old = lang_symtab_find(tab, name);
    if (old) {
        diag_error_c_at("SY001", file, line, col, "duplicate symbol '%s'",
                        name);
        diag_note_c_at("SY002", file, old->line, old->col,
                       "previous definition of '%s' was here", name);
        return false;
    }

    LangSymNode *node = (LangSymNode *)malloc(sizeof *node);
    if (!node) {
        diag_oom();
    }
    node->sym.name = (char *)malloc(strlen(name) + 1);
    if (!node->sym.name) {
        diag_oom();
    }
    strcpy(node->sym.name, name);
    node->sym.section = section;
    node->sym.base = base;
    node->sym.offset = offset;
    node->sym.line = line;
    node->sym.col = col;

    uint64_t h = hash_name(name) % tab->nbuckets;
    node->next = tab->buckets[h];
    tab->buckets[h] = node;
    tab->n++;
    if (tab->n > tab->nbuckets) {
        rehash(tab);
    }
    return true;
}
