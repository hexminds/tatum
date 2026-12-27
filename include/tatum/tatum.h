/* tatum 公共 API（库化预留）。
 * 提供按文件路径与按已打开流两种入口。 */
#ifndef TATUM_TATUM_H
#define TATUM_TATUM_H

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

typedef struct TatumOptions {
    const char *const *include_dirs; /* %include 搜索目录（-I） */
    int n_include_dirs;
    const char *const *defines; /* 预定义宏（-D），"name" 或 "name=value" */
    int n_defines;
    int emit_line_markers;        /* 非 0：输出行前写出 %line 源位置标记 */
    int emit_dependencies;        /* 非 0：只输出 Make 依赖规则，不输出展开文本 */
    int emit_dep_file;            /* non-zero: assemble and emit .d file (-MD, ADR-0267) */
    const char *dep_file;         /* -MF <file>: explicit dependency output path */
    const char *dep_target;       /* -MT <target>: explicit Make rule target */
    char prefix;                  /* 指令前缀，默认 '%' */
    char comment;                 /* 源文件行注释符，默认 ';'（0 表示默认）
                                   * 仅改写首条行注释规则；与 comments 同用时
                                   * comments 优先 */
    const TatumComment *comments; /* 注释规则表；NULL 时使用内置默认 */
    int n_comments;               /* 规则表条数（最多 TATUM_MAX_COMMENTS） */
    int comment_keep_priority;    /* 非 0：起始符冲突时优先可保留规则；
                                   * 0：优先不可保留规则（默认） */
    int whitespace_preserve;      /* 非 0：原地替换，保留记号间原始空白；
                                   * 0：记号间空白归一化为单空格。
                                   * 命令行/配置默认 preserve（1） */
    int empty_ws_drop;            /* 非 0：空宏展开且前后均有空白时删除其后
                                   * 的空白（保留前导空白）；0：两者都保留
                                   * （默认） */
    int comment_nesting;          /* 非 0：块注释支持嵌套，内层起始/结束符
                                   * 成对匹配；0：块注释不嵌套（默认） */
    int max_depth;                /* 宏展开递归上限；0 表示内置默认
                                   * （TATUM_DEFAULT_MAX_DEPTH） */
    int max_include;              /* %include 嵌套上限；0 表示内置默认
                                   * （TATUM_DEFAULT_MAX_INCLUDE） */
    int max_rep;                  /* %rep 单次迭代上限；0 表示内置默认
                                   * （TATUM_DEFAULT_MAX_REP） */
    int read_buffer;              /* 预处理环形读缓冲初始容量（字节）；
                                   * 0 = 按行读入（默认，ADR-0096），
                                   * 1…TATUM_MAX_READ_BUFFER = 流模式 */
    int debug_info;               /* 非 0：ELF32/ELF64 输出 DWARF 3
                                   * 调试信息（ADR-0099 / TC-136） */
    int max_errors;               /* 错误条数上限；0 表示内置默认
                                   * （TATUM_DEFAULT_MAX_ERRORS），
                                   * -1 表示不限制（ADR-0039 D6） */
    int branch_relax;             /* TATUM_BRANCH_RELAX_AUTO（0，默认）或
                                   * TATUM_BRANCH_RELAX_NONE，仅 lang 前端 */
    int opt_level;                /* TATUM_OPT_FULL（0，默认，全择优）、
                                   * TATUM_OPT_NONE（-O0）或
                                   * TATUM_OPT_IMM（-O1），仅 lang 前端
                                   * （ADR-0213） */
    int number_overflow;          /* TATUM_NUMBER_OVERFLOW_ERROR（0，默认）
                                   * 或 TATUM_NUMBER_OVERFLOW_WARN，仅
                                   * lang 前端（ADR-0068） */
    int mode;                     /* TATUM_MODE_ASSEMBLE（零值，默认）、
                                   * TATUM_MODE_PREPROCESS（-E）或
                                   * TATUM_MODE_ASSEMBLE_NO_PREPROC
                                   * （--no-preprocess，ADR-0260） */
    int syntax;                   /* TATUM_SYNTAX_TATUM（零值，默认）、
                                   * TATUM_SYNTAX_NASM 或
                                   * TATUM_SYNTAX_ASM86，仅汇编前端
                                   * （ADR-0074/0162） */
    int compat;                   /* TATUM_COMPAT_NONE（零值，默认）或
                                   * TATUM_COMPAT_ASM86：后端编码兼容
                                   * （ADR-0162 D3），与 syntax 正交 */
    /* ASM86 绝对段 ROM 映像（ADR-0162 D4，仅 `-f bin` + syntax=asm86）。
     * rom_size 为 0：紧凑输出 [最小初始化地址, 最大结束地址]；
     * rom_fill_set 为 0 时有 rom_size 用 0xFF、否则用 0x00；
     * rom_checksum 非 0：末字节写成其余字节和的二进制补码。 */
    unsigned long long rom_size;
    int rom_fill;
    int rom_fill_set;
    int rom_checksum;
    int emit_asm;                /* 非 0：lang 前端把语句 IR 渲染为规范化
                                  * 汇编文本；0：汇编为 flat binary（默认） */
    int dump_tokens;             /* 非 0：lang 前端词法后转储记号流
                                  * （调试），不继续解析与汇编 */
    int emit_doc;                /* -1：关闭；否则 TATUM_DOC_HTML / MARKDOWN / JSON
                                  * （ADR-0253 D5），仅 lang 前端有效 */
    int format;                  /* TATUM_FORMAT_BIN（默认）、
                                  * TATUM_FORMAT_ELF64 / WIN64 / MACHO64
                                  * 或 ELF32 / WIN32 / MACHO32 / OMF（后七
                                  * 个仅 lang 前端；64 位三格式要求
                                  * bits 64，32 位三格式要求 bits 32，
                                  * OMF 要求 bits 16） */
    const char *list_file;       /* NULL：不产清单；非 NULL 时把 lang
                                  * 前端的清单（listing）写入该文件，
                                  * "-" 表示标准输出 */
    const char *const *suppress; /* 抑制规格表（ADR-0057）：每项为码
                                  * "AS014" 或前缀 "AS"；只对 warning 与
                                  * note 生效，error 码不可抑制 */
    int n_suppress;              /* 抑制规格条数 */
    /* 警告提升（ADR-0100 / TC-137）：warn_error 非 0 时把所有 warning
     * 提升为 error；warn_error_specs 每项为 "PP072"（提升）或 "-PP072"
     * （取消提升），按出现顺序覆盖，精确码优先于两位前缀。抑制先于
     * 提升；note 永不提升。NULL/0 表示不提升。 */
    int warn_error;
    const char *const *warn_error_specs;
    int n_warn_error_specs;
    int show_suppressed;     /* 非 0：运行末尾补一条抑制统计 note
                              * （CL020，ADR-0059），说明丢弃了多少条、
                              * 分别是哪些码；被抑制的诊断仍然丢弃 */
    TatumDiagSink diag_sink; /* NULL：诊断输出到 stderr */
    void *diag_user;         /* 原样传给 diag_sink 的用户指针 */
} TatumOptions;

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
