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

void lang_symtab_init(LangSymtab *tab) {
    memset(tab->buckets, 0, sizeof tab->buckets);
    tab->n = 0;
}

void lang_symtab_free(LangSymtab *tab) {
    for (size_t i = 0; i < 1024; i++) {
        LangSymNode *node = tab->buckets[i];
        while (node) {
            LangSymNode *next = node->next;
            free(node->sym.name);
            free(node);
            node = next;
        }
        tab->buckets[i] = NULL;
    }
    tab->n = 0;
}

const LangSymbol *lang_symtab_find(const LangSymtab *tab, const char *name) {
    uint64_t h = hash_name(name) % 1024;
    for (LangSymNode *node = tab->buckets[h]; node; node = node->next) {
        if (strcmp(node->sym.name, name) == 0) {
            return &node->sym;
        }
    }
    return NULL;
}

bool lang_symtab_define(LangSymtab *tab, const char *file, const char *name,
                        int section, uint64_t base, uint64_t offset,
                        int line, int col) {
    const LangSymbol *old = lang_symtab_find(tab, name);
    if (old) {
        diag_error_at(file, line, col, "duplicate symbol '%s'", name);
        diag_note_at(file, old->line, old->col,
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

    uint64_t h = hash_name(name) % 1024;
    node->next = tab->buckets[h];
    tab->buckets[h] = node;
    tab->n++;
    return true;
}
