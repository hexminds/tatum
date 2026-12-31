/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tatum 公共 API（库化预留）。
 * 提供按文件路径与按已打开流两种入口。 */
#ifndef TATUM_TATUM_H
#define TATUM_TATUM_H

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 源文件注释规则。
 * 注释有两种正交划分：
 *   - 形态：行注释（is_block = 0，start 开始直到行尾）与
 *     块注释（is_block = 1，start 开始直到 end 结束，可跨行）；
 *   - 保留性：keep = 1 时注释原文透传到输出；keep = 0 时移除注释。
 * "行注释"并不等同于"可保留注释"。
 * start/end 为 1-3 个可打印 ASCII 字符，以 NUL 结尾（故数组长度 4）。 */
#define TATUM_MAX_COMMENTS 8
#define TATUM_COMMENT_DELIM_MAX 4

/* 预处理上限的内置默认值（可由配置键与 TatumOptions 覆盖） */
#define TATUM_DEFAULT_MAX_DEPTH 256   /* 宏展开递归上限 */
#define TATUM_DEFAULT_MAX_INCLUDE 64  /* %include 嵌套上限 */
#define TATUM_DEFAULT_MAX_REP 1000000 /* %rep 单次迭代上限 */

/* 预处理读入方式（TatumOptions.read_buffer / 配置键 read-buffer，ADR-0096）。
 * 0：现行 fgets 按行读入（默认）；>0：环形缓冲的初始容量（字节），
 * 满且未遇换行时翻倍。上限防止误写超大值导致一次性巨量分配。 */
#define TATUM_DEFAULT_READ_BUFFER 0
#define TATUM_MAX_READ_BUFFER (16u * 1024u * 1024u)

/* 错误条数上限的内置默认值（ADR-0039 D6）。多错误恢复会把「一个文件只报
 * 一条」变成「可能报上千条」，无上限会把有效信息淹掉；要看全量就给
 * --max-errors 0（TatumOptions.max_errors = -1）。 */
#define TATUM_DEFAULT_MAX_ERRORS 20

/* 分支位移策略（TatumOptions.branch_relax / 配置键 branch-relax）。
 * AUTO：迭代收敛到最短可行形式（rel8）；NONE：不做松弛，固定 near（rel32）。 */
#define TATUM_BRANCH_RELAX_AUTO 0
#define TATUM_BRANCH_RELAX_NONE 1

/* 编码择优档位（TatumOptions.opt_level / -O，ADR-0213）。零值是默认的全
 * 择优档，与 NASM -O2 及以上逐字节等价：
 *   FULL：imm8 符号扩展、mov r64 的 32 位立即数形态、jmp/jcc 松弛全开；
 *   NONE（-O0）：不缩符号扩展 imm8，mov r64 只走 movabs，jmp 恒近，
 *                jcc 仍按 rel8 是否放得下选短/近；
 *   IMM （-O1）：缩 imm8，mov r64 仍只走 movabs，jmp 与 jcc 都恒近。
 * 档位是编码选择的上限，与 syntax / compat 正交。 */
#define TATUM_OPT_FULL 0
#define TATUM_OPT_NONE 1
#define TATUM_OPT_IMM 2

/* 收窄点的越界策略（TatumOptions.number_overflow / 配置键 number-overflow，
 * ADR-0068）。只作用于 A 族收窄点（字段宽度固定、截断即语义）：
 * ERROR：报 AS023 并拒收（默认，与 ADR-0031 D2 一致）；
 * WARN ：报 AS241 警告、按字段宽度截断并照常出产物（对齐 NASM 的
 *        number-overflow 语义）。值域参与编码形式选择的 B 族恒为 error。 */
#define TATUM_NUMBER_OVERFLOW_ERROR 0
#define TATUM_NUMBER_OVERFLOW_WARN 1

/* 语法方言（TatumOptions.syntax，ADR-0074）：
 * TATUM：tatum 自己的语言（docs/syntax-v0.1.md），默认；
 * NASM  ：按 NASM 3.02 的字符表与数字规则复刻的兼容方言——`;` 是行注释、
 *         标识符含 `$ # @ ~ ? .`、`$hex`/`0FFh`/`1_000` 等字面量成立，
 *         并接受 `equ` 与 `section .name align=N`。
 * 只影响汇编前端（lang / asm），不影响预处理器。 */
#define TATUM_SYNTAX_TATUM 0
#define TATUM_SYNTAX_NASM 1
/* ASM86：按 Intel ASM86 的字符表与数字规则复刻的兼容方言（ADR-0162）——
 * `;` 是行注释、数字用 H/Q/B/D/T/O 后缀、单引号可包多字符、
 * 接受 `SEGMENT AT`/`PROC`/`ASSUME`/`LABEL`/`EQU`/`OFFSET`/`PTR` 等子集。
 * 只影响汇编前端（lang / asm），不影响预处理器。 */
#define TATUM_SYNTAX_ASM86 2
/* MASM：独立 MASM 兼容方言（ADR-0217）——沿用 ASM86 的词法/表达式/
 * 绝对段内核，并增加 `PUBLIC`/`EXTRN`、`ALIGN`/`EVEN`、`DUP(初值)`、
 * `SEG`/`TYPE`/`LENGTH`/`SIZE` 等基础构造；不强制 16 位。
 * 只影响汇编前端（lang / asm），不影响预处理器。 */
#define TATUM_SYNTAX_MASM 3

/* 编码兼容性（TatumOptions.compat，ADR-0162 D3）。与 syntax 正交：
 * NONE  ：tatum 的规范编码，默认；
 * ASM86 ：在与 `syntax=asm86` 同时使用时，按 1981 年 Intel ASM86 的
 *         编码习惯选择等价形式（目前实现 `op reg,reg` 的方向位）。
 * 只影响汇编后端的编码选择，不参与词法/语法。 */
#define TATUM_COMPAT_NONE 0
#define TATUM_COMPAT_ASM86 1
/* ASM86 V2.0：在 V1.0 兼容之上再复刻 V2.0 的编码差异（16 位寻址的
 * 符号位移值已知且可用 disp8 时压成 disp8），见 ADR-0163。 */
#define TATUM_COMPAT_ASM86_V2 2

/* 执行模式（TatumOptions.mode，ADR-0260）。零值 = 默认汇编。
 * 展开/预处理流水线由 syntax 决定：
 *   syntax = TATUM               -> 卫生 '#' 展开后汇编
 *   syntax = NASM | MASM | ASM86 -> 文本预处理后内存汇编 */
#define TATUM_MODE_ASSEMBLE 0            /* 默认：汇编为产物 */
#define TATUM_MODE_PREPROCESS 1          /* -E：停在宏/展开阶段 */
#define TATUM_MODE_ASSEMBLE_NO_PREPROC 2 /* --no-preprocess：直接汇编已展开输入 */

/* 输出格式（TatumOptions.format / -f/--format）。仅 lang 前端有效。 */
#define TATUM_FORMAT_BIN 0
#define TATUM_FORMAT_ELF64 1
#define TATUM_FORMAT_WIN64 2   /* COFF AMD64（ADR-0045），仅 bits 64 */
#define TATUM_FORMAT_MACHO64 3 /* Mach-O x86-64（ADR-0047），仅 bits 64 */
#define TATUM_FORMAT_ELF32 4   /* ELF32 i386（ADR-0048），仅 bits 32 */
#define TATUM_FORMAT_WIN32 5   /* COFF i386（ADR-0048），仅 bits 32 */
#define TATUM_FORMAT_MACHO32 6 /* Mach-O i386（ADR-0048），仅 bits 32 */
#define TATUM_FORMAT_OMF 7     /* 16 位 DOS OMF（ADR-0223），仅 bits 16 */

/* 文档注释渲染格式（TatumOptions.emit_doc，ADR-0253 D5）。 */
#define TATUM_DOC_HTML 0
#define TATUM_DOC_MARKDOWN 1
#define TATUM_DOC_JSON 2

typedef struct {
    int is_block;                        /* 0：行注释；1：块注释 */
    int keep;                            /* 非 0：保留原文；0：移除 */
    char start[TATUM_COMMENT_DELIM_MAX]; /* 注释起始符 */
    char end[TATUM_COMMENT_DELIM_MAX];   /* 块注释结束符（行注释为空串） */
} TatumComment;

/* 诊断级别（ADR-0056 D3）。取值是公开契约，不得改动：
 *   ERROR   出现即令 tatum_run_* 返回非 0（CLI 退出码 1）
 *   WARNING 不影响退出码
 *   NOTE    附加说明（如宏展开回溯链），不计入错误/警告计数 */
#define TATUM_DIAG_NOTE (-1)
#define TATUM_DIAG_WARNING 0
#define TATUM_DIAG_ERROR 1

/* 抑制规格表容量（ADR-0057 D3）：TatumOptions.suppress 的上限。 */
#define TATUM_MAX_SUPPRESS 64

/* 诊断接收器。
 * code：稳定错误码（如 "CL005"），恒不为 NULL（ADR-0056 D9）；码表见
 *       docs/diagnostics.md，码一旦发布即不再改含义。
 * file 可为 NULL（表示与具体文件无关，如命令行用法错误）；line/col 为源
 * 位置，col 为 0 表示列号未知；message 不含换行、不含码本身。
 * 回调在调用 tatum_run_* 的线程上同步调用。 */
typedef void (*TatumDiagSink)(void *user, int level, const char *code, const char *file, int line,
                              int col, const char *message);

/* Grouped sub-structs of TatumOptions (ADR-0269 / TC-444).
 * Zero-initialized defaults remain valid for every field (except output.emit_doc,
 * which tatum_options_init() sets to -1). */
typedef struct TatumPreprocOptions {
    const char *const *include_dirs; /* %include / #include / incbin search directories (-I) */
    int n_include_dirs;
    const char *const *defines; /* predefined macros (-D), "name" or "name=value" */
    int n_defines;
    int emit_line_markers;              /* non-zero: emit %line source markers */
    char prefix;                        /* directive prefix character, 0 = default '%' */
    char comment;                       /* legacy single line-comment char, 0 = default ';' */
    const TatumComment *comments;       /* comment rule table; NULL = built-in defaults */
    int n_comments;                     /* number of comment rules (max TATUM_MAX_COMMENTS) */
    int comment_keep_priority;          /* non-zero: keepable wins on delimiter conflict */
    int whitespace_preserve;            /* non-zero: preserve original inter-token whitespace */
    int empty_ws_drop;                  /* non-zero: drop trailing whitespace after empty macro */
    int comment_nesting;                /* non-zero: allow nested block comments */
    int max_depth;                      /* macro recursion limit; 0 = TATUM_DEFAULT_MAX_DEPTH */
    int max_include;                    /* include nesting limit; 0 = TATUM_DEFAULT_MAX_INCLUDE */
    int max_rep;                        /* %rep/#repeat limit; 0 = TATUM_DEFAULT_MAX_REP */
    int read_buffer;                    /* ring-buffer initial bytes; 0 = line reads */
    unsigned long long max_input_bytes; /* max bytes per input file; 0 = unlimited (ADR-0301) */
    unsigned long long max_line_bytes;  /* max bytes per line excl. EOL; 0 = unlimited (ADR-0301) */
} TatumPreprocOptions;

typedef struct TatumAsmOptions {
    int branch_relax;    /* TATUM_BRANCH_RELAX_AUTO (0) or NONE */
    int opt_level;       /* TATUM_OPT_FULL (0), NONE (-O0), or IMM (-O1) */
    int number_overflow; /* TATUM_NUMBER_OVERFLOW_ERROR (0) or WARN */
    int compat;          /* TATUM_COMPAT_NONE (0), ASM86, or ASM86_V2 */
    unsigned long long rom_size;
    int rom_fill;
    int rom_fill_set;
    int rom_checksum;
} TatumAsmOptions;

typedef struct TatumOutputOptions {
    int format;             /* TATUM_FORMAT_BIN (0) / ELF* / WIN* / MACHO* / OMF */
    int debug_info;         /* non-zero: emit DWARF / CodeView line tables (-g) */
    int emit_asm;           /* non-zero: dump normalized statement IR text */
    int dump_tokens;        /* non-zero: dump lexer token stream and exit */
    int emit_doc;           /* -1: off; otherwise TATUM_DOC_HTML / MARKDOWN / JSON */
    int emit_dependencies;  /* non-zero: emit Make rule only (-M) */
    int emit_dep_file;      /* non-zero: assemble and emit .d file (-MD, ADR-0267) */
    const char *dep_file;   /* -MF <file>: explicit dependency output path */
    const char *dep_target; /* -MT <target>: explicit Make rule target */
    const char *list_file;  /* NULL: none; "-" = stdout */
} TatumOutputOptions;

typedef struct TatumDiagOptions {
    int max_errors; /* 0 = TATUM_DEFAULT_MAX_ERRORS, -1 = unlimited */
    const char *const *suppress;
    int n_suppress;
    int warn_error;
    const char *const *warn_error_specs;
    int n_warn_error_specs;
    int show_suppressed;
    TatumDiagSink sink; /* NULL = stderr */
    void *user;         /* passed through to sink */
} TatumDiagOptions;

typedef struct TatumOptions {
    size_t struct_size; /* 0 = current version, or sizeof(TatumOptions) via tatum_options_init() */
    int mode;           /* TATUM_MODE_ASSEMBLE (0), PREPROCESS (-E), ASSEMBLE_NO_PREPROC */
    int syntax;         /* TATUM_SYNTAX_TATUM (0), NASM, ASM86, MASM */
    TatumPreprocOptions preproc;
    TatumAsmOptions asm_opt;
    TatumOutputOptions output;
    TatumDiagOptions diag;
} TatumOptions;

/* Zero-initialize opt, set struct_size = sizeof(TatumOptions), and disable emit_doc (-1). */
void tatum_options_init(TatumOptions *opt);

/* 处理 input 源文件，宏展开结果写入 output（NULL 表示 stdout）。
 * opt->mode 选择执行模式：零值汇编为产物；TATUM_MODE_PREPROCESS
 * 停在宏/展开阶段；TATUM_MODE_ASSEMBLE_NO_PREPROC 直接汇编已展开输入。
 * 展开/预处理流水线由 opt->syntax 决定（ADR-0260）。
 * 输出先写入同目录临时文件，成功后才替换 output；失败时不会破坏已有
 * 的 output。input 与 output 指向同一文件时直接报错。
 * 返回 0 表示成功；非 0 表示出现诊断错误。
 * 内存分配失败属于致命错误：经 diag_sink 报告一条 "out of memory" 后
 * 以退出码 2 终止进程，不会返回。 */
int tatum_run_file(const char *input, const char *output, const TatumOptions *opt);

/* 处理已打开的输入流。input_name 用于诊断输出与 %include 的相对搜索
 * （命令行以 "-" 输入时传 "<stdin>"）。不关闭 input。
 * 返回 0 表示成功；非 0 表示出现诊断错误。
 * 内存分配失败的处理方式同 tatum_run_file。 */
int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt);

#ifdef __cplusplus
}
#endif
#endif /* TATUM_TATUM_H */
