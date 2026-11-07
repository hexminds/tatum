add_library(tatum_core STATIC
    strutil.c
    diag.c
    lexer.c
    macro.c
    expr.c
    preproc.c
)
target_include_directories(tatum_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
)

add_executable(tatum main.c cli.c)
target_link_libraries(tatum PRIVATE tatum_core)
target_compile_definitions(tatum PRIVATE TATUM_VERSION="${PROJECT_VERSION}")
