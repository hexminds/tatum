/* raw-mode 行编辑器与实时语法高亮（ADR-0104）。
 *
 * 分两层：
 *   - **编辑器核心**（`le_init` / `le_apply` / `le_render`）不碰任何平台头，
 *     只接受归一后的 `LeKey`，把「重绘所需的完整字节流」写进一个 `FILE*`。
 *     C 单测用合成键事件驱动它，因此断言的形态与真实终端一致。
 *   - **平台层**（`le_term_init` / `le_restore` / `le_read_key`）只做两件事：
 *     把终端切成 raw 模式并读出一个键、退出时把终端还原。`windows.h` 与
 *     `termios.h` 只出现在 `lineedit_input.c` 的实现分支里，不进任何头文件。
 *
 * 着色只调 `theme_text()`（ADR-0103），不新增选项或诊断码。唯一的角色
 * 例外是 ADR-0110 的 `hint`（粘贴排队行号，默认 `90`），只服务这一处。
 * 任一前置条件不满足时整条退回 `fgets` 行模式，输出与今天逐字节相同。 */
#ifndef TATUM_LINEEDIT_H
#define TATUM_LINEEDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "strutil.h"
#include "theme.h"

/* 历史条数上限（D5）：只在内存里，不落盘。 */
#define LE_HISTORY_MAX 100

/* 待提交队列上限（ADR-0109 §2.4）：粘贴切出的行数。超过后退回落空格合并。 */
#define LE_PEND_MAX 256

/* 键模型（D2）。平台层只产出这几种事件，编辑器核心不做终端解析。 */
typedef enum {
    LE_KEY_NONE = 0,
    LE_KEY_CHAR,      /* `cp` 是 UTF-32 码点 */
    LE_KEY_ENTER,
    LE_KEY_TAB,
    LE_KEY_BACKSPACE,
    LE_KEY_DELETE,
    LE_KEY_LEFT,
    LE_KEY_RIGHT,
    LE_KEY_HOME,
    LE_KEY_END,
    LE_KEY_UP,
    LE_KEY_DOWN,
    LE_KEY_CTRL_A,
    LE_KEY_CTRL_B,
    LE_KEY_CTRL_D,
    LE_KEY_CTRL_E,
    LE_KEY_CTRL_K,
    LE_KEY_CTRL_L,
    LE_KEY_CTRL_U,
    LE_KEY_CTRL_W,
    LE_KEY_CTRL_C,
    LE_KEY_EOF,
    LE_KEY_PASTE_LINE, /* 粘贴态下的行边界（ADR-0109），不进缓冲 */
    LE_KEY_PASTE_END,  /* `ESC[201~`：粘贴结束，队列就位 */
    LE_KEY_UNKNOWN
} LeKeyKind;

typedef struct {
    LeKeyKind kind;
    uint32_t  cp;
} LeKey;

/* `le_apply` 的结果：继续编辑，或一件「行结束了」的事。 */
typedef enum {
    LE_EVENT_NEXT = 0,
    LE_EVENT_SUBMIT,
    LE_EVENT_EOF,
    LE_EVENT_CANCEL
} LeEvent;

/* `le_read_line` 的结果。 */
typedef enum {
    LE_LINE_OK = 0,
    LE_LINE_EOF,
    LE_LINE_CANCEL
} LeLineStatus;

/* 会话内历史环形缓冲：`le_history_get(0)` 是最近一条。 */
typedef struct {
    char *item[LE_HISTORY_MAX];
    int   count;
    int   next; /* 下一次写入的槽位 */
} LeHistory;

void        le_history_init(LeHistory *h);
void        le_history_free(LeHistory *h);
void        le_history_add(LeHistory *h, const char *line);
int         le_history_len(const LeHistory *h);
const char *le_history_get(const LeHistory *h, int idx);

typedef struct {
    SBuf   buf;       /* UTF-8，无结尾 NUL 依赖（SBuf 自己维护） */
    size_t cursor;    /* 字节偏移，恒在码点边界 */
    size_t cap;       /* 插入上限（字节数，含 0 终止位的口径同 DBG_LINE_MAX） */
    bool   truncated; /* 撞过上限（提交时按 DB001 上报） */
    SBuf   draft;     /* 翻历史前的草稿 */
    int    hist_idx;  /* -1 = 当前草稿；>=0 = 历史下标 */
    bool   full_redraw; /* Ctrl-L 请求清屏重绘 */
    int    term_cols; /* 终端宽度，<=0 按 80 列 */
    int    tab_width; /* Tab 制表位宽度（列），来自主题文件的 "tab"，默认 4 */
    int    rows;      /* 上次渲染占用行数（含折行），用于擦除 */
    int    cur_row;   /* 上次渲染后光标所在行 */
    int    cur_col;   /* 上次渲染后光标所在列 */
    /* 待提交队列（ADR-0109）：粘贴切出来的后续行。缓冲区永远只放当前行，
     * 队列只放「已确定、还没轮到编辑」的行；两者都不含 `\n`。 */
    char **pend;      /* 每行一份 NUL 结尾的副本，队首在 [0] */
    int    pend_n;
    int    pend_cap;
    int    pend_dropped; /* 本次粘贴因队满被整行丢弃的行数（ADR-0111） */
    /* 行首位置提示（ADR-0110）：只在「当前行来自粘贴队列」且总数 >= 2 时
     * 显示。`pend_total` 是本次粘贴**已入队**的行数（含队首），`pend_shown`
     * 是当前缓冲行在其中的序号（1 起；0 = 不是排队来的行）。 */
    int    pend_total;
    int    pend_shown;
} LeState;

void le_init(LeState *st, size_t cap);
void le_free(LeState *st);
/* 清空缓冲区与光标（提交或取消之后调用），保留 cap 与终端宽度。 */
void le_clear(LeState *st);
void le_set_term_cols(LeState *st, int cols);
/* Tab 制表位宽度（列，1..16）。超出范围钳到边界，<=0 恢复默认 4。
 * 数值来自主题文件的 `"tab"`（ADR-0103 §7），由调用方在 `le_init`
 * 之后灌进来——编辑器核心不读配置文件。 */
void le_set_tab_width(LeState *st, int cols);
/* 取出并清除「撞上限」标记。 */
bool le_take_truncated(LeState *st);

/* 键处理（D2 表）。`hist` 可为 NULL（不接历史）。 */
LeEvent le_apply(LeState *st, LeKey key, LeHistory *hist);

/* 待提交队列（ADR-0109）。缓冲为空时取队首填入缓冲（整行替换、光标落
 * 行尾，与翻历史回填同一视觉），返回是否真的填入；`le_pending_count`
 * 只读队列长度，供调试与单测断言。 */
bool le_pending_prefill(LeState *st);
int  le_pending_count(const LeState *st);
/* 取出并清零「本次粘贴被丢弃的行数」（ADR-0111 D3）。队满之后的行整行
 * 丢弃，前端据此发一条 `DB011`；`Ctrl-C` / EOF 已把计数清掉，读回 0。 */
int  le_pending_take_dropped(LeState *st);

/* 显示宽度（D3）：东亚 W/F 记 2 列，组合字符与控制符记 0 列。
 * 不调 `wcwidth`（Windows 上没有，且各平台表不一致）。 */
int le_char_width(uint32_t cp);
int le_text_width(const char *s, size_t n);

/* 整行重绘（D3）：把提示符与着色后的缓冲区写进 `out`，并把光标移回
 * 逻辑插入点。`st` 里的 `rows`/`cur_row`/`cur_col` 会随之更新——下一次
 * 重绘靠它们回到本次渲染的起点。
 *
 * `command_line` 为真时把行首标识符按 `command` 角色着色（命令表的
 * 命令字母与 `O`/`B`/`W` 的参数行同族），其余仍走 `theme_text()`。
 * `color` 为假时不写任何 SGR（该形态只用于单测固定协议，真实运行不
 * 会走到——关闭颜色就整条退回 `fgets`）。 */
void le_render(FILE *out, LeState *st, const char *prompt, int command_line,
               const TatumTheme *theme, int color);

/* ================================================================
 * 平台层
 * ================================================================ */

/* 字节流解析器（ADR-0108）：POSIX 的 `read()` 与 Windows 的 VT
 * `ReadFile()` 共用同一份 ESC/UTF-8/括号粘贴判据，不再写第二份。
 * `reader` 返回 1 = 读到一个字节、0 = EOF、-1 = 读错误。 */
typedef int (*LeByteReader)(void *ctx, unsigned char *out);
/* 清空解析器状态（粘贴标记、ESC 半成品、UTF-8 半成品、回填队列）。
 * 切换终端模式或单测注入新流时调用。 */
void le_input_reset(void);
/* 从字节流读出一个归一后的键；返回值同 `le_read_key`。 */
int le_read_key_stream(LeKey *key, LeByteReader reader, void *ctx);

/* 当前终端列数；取不到返回 0。编辑器核心重绘时用它决定换行位置。 */
int term_cols_now(void);

/* 把 stdin/stdout 切到 raw 模式并开启括号粘贴。失败返回 false，
 * 调用方应整条退回行模式。成功时会注册 `atexit` 兜底还原。 */
bool le_term_init(void);
/* 还原终端（幂等）：关闭括号粘贴、恢复控制台/termios 原状态。 */
void le_restore(void);

/* 读一个键：1 = 有键，0 = 输入结束，-1 = 读错误。 */
int le_read_key(LeKey *key);

/* 一次完整的行读取：循环「重绘 → 读键 → 处理」，直到提交/取消/EOF。
 * `out` 收下 UTF-8 文本（未去尾部空白，去留由调用方定，与 `fgets`
 * 口径一致）。缓冲满时拒绝再插入并置 `truncated`。 */
LeLineStatus le_read_line(LeState *st, LeHistory *hist, const char *prompt,
                          int command_line, const TatumTheme *theme, int color,
                          char *out, size_t outcap);

#endif /* TATUM_LINEEDIT_H */
