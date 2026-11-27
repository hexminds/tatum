#ifndef TATUM_DIAG_H
#define TATUM_DIAG_H

#include "tatum/tatum.h"
#include "theme.h"

/* 诊断级别：取值来自公共头（ADR-0056 D3），此处只做短名别名。
 * note 是附加说明（如宏展开回溯链），不计入错误/警告计数。 */
enum {
    DIAG_NOTE = TATUM_DIAG_NOTE,
    DIAG_WARNING = TATUM_DIAG_WARNING,
    DIAG_ERROR = TATUM_DIAG_ERROR
};

/* 诊断接收器：level 为 DIAG_ERROR / DIAG_WARNING / DIAG_NOTE 之一；
 * code 为稳定错误码（如 "CL005"）——**恒不为 NULL**（ADR-0056 D9）；
 * file 可为 NULL；line/col 为源位置（col 为 0 表示未知）；message
 * 不含换行。 */
typedef void (*DiagSink)(void *user, int level, const char *code,
                         const char *file, int line, int col,
                         const char *message);

/* 抑制规格上限（ADR-0057 D2/D3）：三来源并集后不得超过此数。 */
#define DIAG_MAX_SUPPRESS TATUM_MAX_SUPPRESS

/* 抑制统计里能记住的「不同码」个数（ADR-0059 D4）。真实运行时极少超过
 * 个位数，32 是防爆上界；超出只累加总数并在汇总末尾标 +N more codes。 */
#define DIAG_SUPPRESS_SLOTS 32

/* 抑制统计的一格：命中的码与次数（ADR-0059 D4：按命中的码，不按规格）。 */
typedef struct {
    char code[6]; /* 码最长 5 字符 + 结束符 */
    int  n;
} DiagSuppSlot;

/* 抑制规格的校验结果（ADR-0057 D1/D2）。 */
typedef enum {
    DIAG_SUPPRESS_OK = 0,
    DIAG_SUPPRESS_BAD_SPEC = -1,    /* 长度不是 2/5、大小写不符、未登记 */
    DIAG_SUPPRESS_IS_ERROR = -2,    /* 码级别是 error，不可抑制（CL017） */
    DIAG_SUPPRESS_FULL = -3         /* 表满（CL019） */
} DiagSuppressStatus;

/* 警告提升规格上限（ADR-0100 D4）：与抑制表共用一个容量常量。 */
#define DIAG_MAX_WARN_ERROR TATUM_MAX_SUPPRESS

/* 一条提升/取消提升操作；spec 为两位前缀或五位码。 */
typedef struct {
    char spec[6];
    int  promote; /* 1：-Werror=<spec>；0：-Wno-error=<spec> */
} DiagWarnOp;

typedef enum {
    DIAG_WARN_OK = 0,
    DIAG_WARN_BAD_SPEC = -1, /* 未登记或不指向 warning（CL023） */
    DIAG_WARN_FULL = -2      /* 规格表满（CL023） */
} DiagWarnStatus;

/* 码 → 级别的表项：由 src/diag_codes_table.h（生成物）实例化。 */
typedef struct {
    const char *code;
    int         level;
} DiagCodeEntry;

/* 默认诊断渲染（ADR-0103 D5）：格式只此一处。
 *
 * `enabled == false`（或 theme 为 NULL）时输出与上色前逐字节相同——
 * `tatum` 的 golden、管道输出都靠这一条。开启时只包裹 `error` 标签与
 * `[CODE]` 里的码，位置前缀与消息正文保持原样。 */
void diag_render_default(FILE *out, const TatumTheme *theme, int enabled,
                         int level, const char *code, const char *file,
                         int line, int col, const char *message);

/* 诊断上下文。每次 tatum_run_* 调用使用独立实例，避免全局状态。 */
typedef struct Diag {
    DiagSink sink;  /* NULL：输出到 stderr */
    void *user;
    int errors;
    int warnings;
    /* 错误条数上限（ADR-0039 D6）：0 表示不限制（默认，供库内与单测使用，
     * 真正的默认值由 TatumOptions.max_errors 决定）。达到上限后仍计数，
     * 但只额外输出一条 "too many errors (limit N), stopping"。 */
    int max_errors;
    int over_limit; /* 已达到上限：后续错误不再输出 */
    /* 抑制表（ADR-0057）：每项为 "AS014"（精确码）或 "AS"（前缀）。
     * 只作用于 warning/note；被抑制的诊断完全丢弃，只在此计数。 */
    char suppress[DIAG_MAX_SUPPRESS][6];
    int  n_suppress;
    int  suppressed;
    /* 被丢弃的诊断按码分档（ADR-0059 D4）。按值嵌入、不动态分配：
     * Diag 有栈上实例（preproc.c:bind_diag）与文件级实例（dbg.c:g_diag）。 */
    DiagSuppSlot supp_slot[DIAG_SUPPRESS_SLOTS];
    int          n_supp_slot;
    int          supp_overflow; /* 槽满后无法分档的条数 */
    /* 警告提升（ADR-0100 D4）：全局布尔 + 有序规格覆盖表。
     * 抑制判定先于提升，note 永不提升。 */
    int        warn_error_all;
    DiagWarnOp warn_ops[DIAG_MAX_WARN_ERROR];
    int        n_warn_ops;
} Diag;

void diag_init(Diag *d, DiagSink sink, void *user);

/* 设置错误条数上限；0 表示不限制。清 over_limit。 */
void diag_set_max_errors(Diag *d, int max_errors);

/* 校验一条抑制规格（ADR-0057 D2）：定义见 diag_suppress.h（static，
 * 不依赖 Diag 实例，config.c 可独立编译）。 */

/* 把一条规格加入抑制表；重复规格视为成功（幂等）。 */
DiagSuppressStatus diag_add_suppress(Diag *d, const char *spec);

/* 警告提升配置（ADR-0100）：diag_set_warn_error_all 设全局档；
 * diag_add_warn_op 按出现顺序追加一条提升/取消提升规格。规格必须
 * 至少命中一个 warning 码，否则返回 DIAG_WARN_BAD_SPEC。 */
void diag_set_warn_error_all(Diag *d, int on);
DiagWarnStatus diag_add_warn_op(Diag *d, const char *spec, int promote);

/* 是否已达错误上限：恢复循环据此提前结束（ADR-0039 D6）。 */
int  diag_over_limit(void);

/* 绑定/恢复当前线程的诊断上下文；diag_bind 返回之前绑定的上下文。 */
Diag *diag_bind(Diag *d);
void diag_unbind(Diag *prev);

/* 诊断输出：file:line:col: error[CODE]: message（col 为 0 时省略列号；
 * note 不计数）。码是必需契约（ADR-0056 D9），带码形式是唯一形态；
 * 内部调用点一律走下面的 `_c` 系列。 */
void diag_error_c(const char *code, const char *file, int line,
                  const char *fmt, ...);
void diag_warn_c(const char *code, const char *file, int line,
                 const char *fmt, ...);
void diag_note_c(const char *code, const char *file, int line,
                 const char *fmt, ...);
void diag_error_c_at(const char *code, const char *file, int line, int col,
                     const char *fmt, ...);
void diag_warn_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...);
void diag_note_c_at(const char *code, const char *file, int line, int col,
                    const char *fmt, ...);

/* 无文件上下文的工具级诊断（CLI 用法错误）：渲染为 tatum: error[CL005]: msg */
void diag_tool_error_c(const char *code, const char *fmt, ...);

int  diag_error_count(void);
/* 已输出的 warning 条数（不含被抑制的）：反汇编的按类聚合用它判断
 * 「首条是否真的发出去了」（ADR-0058 D4）。 */
int  diag_warning_count(void);
/* 输出抑制统计汇总（ADR-0059 D2/D3）：一行 note（CL020），只在确实丢弃过
 * 诊断时输出。**绕过抑制表**——否则 `--suppress CL` 会把自查本身关掉。
 * 由各出口在自己解绑 Diag 之前调用：批处理在 tatum_run_*、反汇编在
 * disasm_run_file。 */
void diag_report_suppressed(void);
void diag_reset(void);

/* 回溯钩子：每次错误/警告上报之后调用（note 不触发），用于输出宏展开
 * 回溯链等附加上下文；钩子内可调用 diag_note。线程局部，传 NULL 清除。
 * 预处理器在 PP 存活期间占用该钩子（pp_init 注册，pp_destroy 清除）。 */
typedef void (*DiagTraceFn)(void *user);
void diag_set_trace(DiagTraceFn fn, void *user);

/* 位置重映射：诊断上报前把 (file, line, col) 就地换成源坐标（ADR-0095）。
 * 只在 lang 阶段用——中间流带 `%line` 标记，诊断默认拿到的是中间流行号。
 * 钩子**不必**修改全部三项：不映射就把原值留回去。线程局部，传 NULL 清除；
 * `diag_reset()` 也会清除（库内连跑两次不会串味）。 */
typedef void (*DiagRemapFn)(void *user, const char **file, int *line, int *col);
void diag_set_remap(DiagRemapFn fn, void *user);
/* 取回当前钩子（ADR-0098）：附注已经是源坐标，发出前要暂时摘掉重映射，
 * 发完原样装回，避免同一条 note 被二次映射。 */
void diag_get_remap(DiagRemapFn *fn, void **user);

/* 内存分配失败：经当前诊断上下文报告后以退出码 2 终止（不返回）。 */
void diag_oom(void);

#endif /* TATUM_DIAG_H */
