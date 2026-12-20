#include "test.h"

#include "diag.h"
#include "lang_ast.h"
#include "lang_doc.h"
#include "lang_lexer.h"
#include "lang_parser.h"
#include "lang_pool.h"
#include "strutil.h"

#include <string.h>

static LangPool *g_pool;

static const char *g_src =
    "/**\n"
    " * @brief Brief of A.\n"
    " * @type int64\n"
    " */\n"
    "#const A = 1\n";

static void test_span_capture(void) {
    LangLexOptions opt;
    LangDocVec docs;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    lang_docvec_init(&docs);
    opt.docs = &docs;
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", g_src, &opt, g_pool, &tv));
    CHECK(docs.n == 1);
    if (docs.n == 1) {
        CHECK(docs.v[0].is_block == 1);
        CHECK(docs.v[0].line == 1);
        CHECK(docs.v[0].end_line == 4);
        CHECK(strstr(docs.v[0].text, "@brief Brief of A.") != NULL);
    }
    lang_tokvec_free(&tv);
    lang_docvec_free(&docs);
}

static void test_line_doc_capture(void) {
    const char *src = "/// line brief\n#const B = 2\n";
    LangLexOptions opt;
    LangDocVec docs;
    LangTokVec tv;

    lang_lex_options_init(&opt);
    lang_docvec_init(&docs);
    opt.docs = &docs;
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(docs.n == 1);
    if (docs.n == 1) {
        CHECK(docs.v[0].is_block == 0);
        CHECK(docs.v[0].line == 1);
        CHECK_STR(docs.v[0].text, " line brief");
    }
    lang_tokvec_free(&tv);
    lang_docvec_free(&docs);
}

static void test_token_stream_unchanged(void) {
    LangLexOptions a;
    LangLexOptions b;
    LangDocVec docs;
    LangTokVec tv_a;
    LangTokVec tv_b;
    SBuf out_a;
    SBuf out_b;

    lang_lex_options_init(&a);
    lang_lex_options_init(&b);
    lang_docvec_init(&docs);
    a.docs = &docs;
    lang_tokvec_init(&tv_a);
    lang_tokvec_init(&tv_b);
    CHECK(lang_lex("<test>", g_src, &a, g_pool, &tv_a));
    CHECK(lang_lex("<test>", g_src, &b, g_pool, &tv_b));

    sbuf_init(&out_a);
    sbuf_init(&out_b);
    lang_lex_dump_tokens(&tv_a, &out_a);
    lang_lex_dump_tokens(&tv_b, &out_b);
    CHECK(strcmp(out_a.data, out_b.data) == 0);

    sbuf_free(&out_a);
    sbuf_free(&out_b);
    lang_tokvec_free(&tv_a);
    lang_tokvec_free(&tv_b);
    lang_docvec_free(&docs);
}

static void test_build_and_render(void) {
    LangLexOptions opt;
    LangDocVec docs;
    LangTokVec tv;
    LangModule m;
    LangDocModel model;
    SBuf json;

    lang_lex_options_init(&opt);
    lang_docvec_init(&docs);
    opt.docs = &docs;
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", g_src, &opt, g_pool, &tv));
    CHECK(lang_parse("<test>", &tv, &m));

    CHECK(lang_doc_build("<test>", &docs, &m, g_pool, &model));
    CHECK(model.n == 1);
    if (model.n == 1) {
        CHECK(model.v[0].kind == LANG_DOC_CONST);
        CHECK_STR(model.v[0].name, "A");
        CHECK_STR(model.v[0].brief, "Brief of A.");
        CHECK_STR(model.v[0].value_type, "int64");
        CHECK_I64(model.v[0].line, 5);
    }

    sbuf_init(&json);
    lang_doc_render_json(&model, &json);
    CHECK(strstr(json.data, "\"kind\": \"const\"") != NULL);
    CHECK(strstr(json.data, "\"name\": \"A\"") != NULL);
    sbuf_free(&json);

    lang_doc_model_free(&model);
    lang_module_free(&m);
    lang_tokvec_free(&tv);
    lang_docvec_free(&docs);
}

static void test_validation(void) {
    const char *src =
        "/**\n"
        " * @param ghost: value  not declared\n"
        " */\n"
        "#expr f(a) = a\n"
        "/**\n"
        " * @return int64 macro has no result\n"
        " */\n"
        "#macro g() {\n"
        "    nop\n"
        "}\n";
    LangLexOptions opt;
    LangDocVec docs;
    LangTokVec tv;
    LangModule m;
    LangDocModel model;

    lang_lex_options_init(&opt);
    lang_docvec_init(&docs);
    opt.docs = &docs;
    lang_tokvec_init(&tv);
    CHECK(lang_lex("<test>", src, &opt, g_pool, &tv));
    CHECK(lang_parse("<test>", &tv, &m));

    diag_reset();
    CHECK(lang_doc_build("<test>", &docs, &m, g_pool, &model));
    CHECK(diag_warning_count() == 2);
    diag_reset();

    lang_doc_model_free(&model);
    lang_module_free(&m);
    lang_tokvec_free(&tv);
    lang_docvec_free(&docs);
}

static void run_tests(void) {
    g_pool = lang_pool_new();
    test_span_capture();
    test_line_doc_capture();
    test_token_stream_unchanged();
    test_build_and_render();
    test_validation();
    lang_pool_free(g_pool);
    g_pool = NULL;
}

TEST_MAIN()
