/* 终端配色与主题（ADR-0103）。
 *
 * 只做「输出层」的事：角色表、SGR 包裹、扁平 JSONC 主题解析、
 * 颜色模式判定、Tab 制表位宽度，以及一个**显示级**文本分类器
 * （`theme_text`）。
 * 分类错了只影响颜色，不影响字节与诊断——它不是词法器的第二份实现。
 *
 * 关闭（`enabled == false`）时所有原语都是「直接写原字节」，因此管道
 * 与重定向的输出与上色前逐字节相同。 */
#ifndef TATUM_THEME_H
#define TATUM_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* 角色是固定枚举，名字即配置键（ADR-0103 D4）。 */
typedef enum {
    TATUM_ROLE_PROMPT = 0,
    TATUM_ROLE_ADDRESS,
    TATUM_ROLE_BYTES,
    TATUM_ROLE_ASCII,
    TATUM_ROLE_MNEMONIC,
    TATUM_ROLE_REGISTER,
    TATUM_ROLE_IMMEDIATE,
    TATUM_ROLE_KEYWORD,
    TATUM_ROLE_LABEL,
    TATUM_ROLE_STRING,
    TATUM_ROLE_COMMENT,
    TATUM_ROLE_PUNCT,
    TATUM_ROLE_COMMAND,
    TATUM_ROLE_ERROR,
    TATUM_ROLE_WARNING,
    TATUM_ROLE_NOTE,
    TATUM_ROLE_CODE,
    TATUM_ROLE_HINT, /* 交互提示（ADR-0110：粘贴排队行号），追加在末尾，
                      * 现有角色数值不变 */
    TATUM_ROLE_COUNT
} TatumRole;

typedef enum {
    TATUM_COLOR_AUTO = 0,
    TATUM_COLOR_ALWAYS,
    TATUM_COLOR_NEVER
} TatumColorMode;

/* 分类器按「这行是什么」选规则：源码里 `;` 是语句分隔符，反汇编里
 * `; rip-rel` 是注释（ADR-0103 D6 第 7 条）。 */
typedef enum {
    TATUM_TEXT_SOURCE = 0,
    TATUM_TEXT_DISASM
} TatumTextMode;

/* SGR 参数上限：最长 31 字符 + 结尾 NUL（ADR-0103 D4）。 */
#define THEME_STYLE_MAX 32

/* 主题文件的默认名：两个二进制共用，与 `tatum.jsonc` 无关（D2）。 */
#define THEME_DEFAULT_FILE "tatum-theme.jsonc"

/* Tab 展开宽度（ADR-0103 §7）：主题文件里 `"tab": N` 指定，1..16。
 * 默认 4——按「下一个制表位」展开，不是固定插 4 个空格。 */
#define THEME_TAB_DEFAULT 4
#define THEME_TAB_MAX 16

typedef struct {
    char           style[TATUM_ROLE_COUNT][THEME_STYLE_MAX];
    TatumColorMode mode;
    int            mode_from_file; /* 1：主题文件给过 "color" */
    int            tab_width;      /* Tab 制表位宽度（列），1..16 */
    int            tab_from_file;  /* 1：主题文件给过 "tab" */
} TatumTheme;

typedef struct {
    int  line;
    char message[160];
} ThemeError;

typedef enum {
    THEME_OK = 0,
    THEME_NOT_FOUND = -1, /* 打不开（调用方决定是错误还是静默） */
    THEME_ERROR = -2      /* 内容非法，err 里有行号与原因 */
} ThemeStatus;

/* 内置默认主题（D3 表）。 */
void theme_defaults(TatumTheme *t);

const char *theme_role_name(TatumRole role);
/* 未知名字返回 -1。 */
int theme_role_from_name(const char *name);

const char *theme_mode_name(TatumColorMode mode);
/* 未知名字返回 -1。 */
int theme_mode_from_name(const char *name);

/* 读主题文件（UTF-8，可选 BOM）。path 打不开返回 THEME_NOT_FOUND。 */
ThemeStatus theme_load_file(const char *path, TatumTheme *t, ThemeError *err);
/* 解析主题文本；单测与 `--show-colors` 的往返校验都用它。 */
ThemeStatus theme_parse_text(const char *text, TatumTheme *t, ThemeError *err);
/* 打印生效主题（JSONC，可被 theme_parse_text 原样重读）。 */
void theme_print(FILE *out, const TatumTheme *t);

/* 生效模式（D2 优先级）：`--color` 显式值 > 主题文件 "color" >
 * NO_COLOR > CLICOLOR_FORCE > AUTO（其余在这里判定）。 */
TatumColorMode theme_resolve_mode(TatumColorMode cli, bool cli_given,
                                  const TatumTheme *t);

/* 某个流是否输出 SGR。AUTO 看 isatty、TERM=dumb 与 Windows VT；
 * ALWAYS 在 Windows 控制台上若 VT 启用失败则退回 false 并置 *vt_failed。
 * NEVER 恒 false。 */
bool theme_stream_enabled(FILE *stream, TatumColorMode mode, bool *vt_failed);

/* 输出原语。enabled == false 或该角色样式为空时，begin/end 不写任何字节
 * ——保证管道输出恒等。 */
void theme_begin(FILE *out, const TatumTheme *t, TatumRole role,
                 bool enabled);
void theme_end(FILE *out, const TatumTheme *t, TatumRole role, bool enabled);
void theme_putn(FILE *out, const TatumTheme *t, TatumRole role, bool enabled,
                const char *text, size_t n);
void theme_put(FILE *out, const TatumTheme *t, TatumRole role, bool enabled,
               const char *text);

/* 显示级分类器（D6）：把一行文本按角色分段写出。不建 AST、不报诊断、
 * 不分配内存。`enabled == false` 时退化为一次 fputs。 */
void theme_text(FILE *out, const TatumTheme *t, bool enabled,
                TatumTextMode mode, const char *text);

/* 显示级关键字表（D6 第 8 条）：只服务着色，不参与语义。 */
bool theme_is_keyword(const char *word);

#endif /* TATUM_THEME_H */
