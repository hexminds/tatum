#include "lang_obj.h"

#include "diag.h"

#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        diag_oom();
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        diag_oom();
    }
    return r;
}

void lang_obj_init(LangObj *obj) {
    memset(obj, 0, sizeof *obj);
}

void lang_obj_free(LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        LangObjSection *s = &obj->secs[i];
        free(s->name);
        sbuf_free(&s->bytes);
        free(s->relocs);
    }
    free(obj->secs);
    for (size_t i = 0; i < obj->n_syms; i++) {
        free(obj->syms[i].name);
    }
    free(obj->syms);
    memset(obj, 0, sizeof *obj);
}

int lang_obj_add_section(LangObj *obj, const char *name) {
    if (obj->n_secs == obj->cap_secs) {
        size_t ncap = obj->cap_secs ? obj->cap_secs * 2 : 8;
        obj->secs = (LangObjSection *)xrealloc(obj->secs,
                                               ncap * sizeof *obj->secs);
        obj->cap_secs = ncap;
    }
    LangObjSection *s = &obj->secs[obj->n_secs];
    memset(s, 0, sizeof *s);
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->type = LANG_SEC_PROGBITS;
    s->flags = ELF64_SHF_ALLOC;
    s->align = 1;
    sbuf_init(&s->bytes);
    return (int)obj->n_secs++;
}

void lang_obj_add_sym(LangObj *obj, const char *name, int section,
                      uint64_t offset, bool global, bool section_sym) {
    if (obj->n_syms == obj->cap_syms) {
        size_t ncap = obj->cap_syms ? obj->cap_syms * 2 : 8;
        obj->syms = (LangObjSym *)xrealloc(obj->syms, ncap * sizeof *obj->syms);
        obj->cap_syms = ncap;
    }
    LangObjSym *s = &obj->syms[obj->n_syms];
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->section = section;
    s->offset = offset;
    s->global = global;
    s->section_sym = section_sym;
    obj->n_syms++;
}

void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type,
                        int64_t addend, uint32_t sym) {
    LangObjSection *s = &obj->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 4;
        s->relocs = (LangObjReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    LangObjReloc *r = &s->relocs[s->n_relocs++];
    r->offset = offset;
    r->type = type;
    r->addend = addend;
    r->sym = sym;
}

void lang_obj_write_bin(const LangObj *obj, SBuf *out) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->bytes.len > 0) {
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
    }
}
