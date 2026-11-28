/* raw-mode 行编辑器与实时语法高亮（ADR-0104）。见 lineedit.h 的分层说明。
 *
 * 三条硬约束：
 *   1. 核心不 `#include` 平台头——`windows.h` / `termios.h` 只出现在本文件
 *      底部的平台分支里，头文件里一个都没有（T-07 与可测性）。
 *   2. 重绘协议固定（ADR-0104 D3）：整行擦除 + 重打，不用增量模型。
 *   3. 着色只调 `theme_text()`（ADR-0103），本文件不新增角色。 */
#include "lineedit.h"

#include "compat.h"

#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 历史（D5）
 * ================================================================ */

void le_history_init(LeHistory *h) {
    memset(h, 0, sizeof *h);
}

void le_history_free(LeHistory *h) {
    for (int i = 0; i < LE_HISTORY_MAX; i++) {
        free(h->item[i]);
        h->item[i] = NULL;
    }
    h->count = 0;
    h->next = 0;
}

void le_history_add(LeHistory *h, const char *line) {
    if (h == NULL || line == NULL || line[0] == '\0') {
        return;
    }
    /* 连续重复不入史（DOS DEBUG 的体感：上下翻不会同一行连着出现两次）。 */
    if (h->count > 0) {
        int last = (h->next + LE_HISTORY_MAX - 1) % LE_HISTORY_MAX;
        if (h->item[last] != NULL && strcmp(h->item[last], line) == 0) {
            return;
        }
    }
    char *copy = str_dup(line);
    if (copy == NULL) {
        return;
    }
    free(h->item[h->next]);
    h->item[h->next] = copy;
    h->next = (h->next + 1) % LE_HISTORY_MAX;
    if (h->count < LE_HISTORY_MAX) {
        h->count++;
    }
}

int le_history_len(const LeHistory *h) { return h == NULL ? 0 : h->count; }

const char *le_history_get(const LeHistory *h, int idx) {
    if (h == NULL || idx < 0 || idx >= h->count) {
        return NULL;
    }
    int slot = (h->next + LE_HISTORY_MAX - 1 - idx) % LE_HISTORY_MAX;
    return h->item[slot];
}

/* ================================================================
 * UTF-8 与显示宽度（D3）
 * ================================================================ */

static int utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* 解码一个码点，返回下一个偏移。非法字节按 1 字节前进并给出 U+FFFD，
 * 这样 `le_apply` 的码点边界永远成立（不劈半）。 */
static size_t utf8_decode(const char *s, size_t n, size_t i, uint32_t *cp) {
    unsigned char c = (unsigned char)s[i];
    int           need;
    uint32_t      v;

    if (c < 0x80) {
        *cp = c;
        return i + 1;
    }
    if ((c & 0xE0) == 0xC0) {
        need = 1;
        v = c & 0x1Fu;
    } else if ((c & 0xF0) == 0xE0) {
        need = 2;
        v = c & 0x0Fu;
    } else if ((c & 0xF8) == 0xF0) {
        need = 3;
        v = c & 0x07u;
    } else {
        *cp = 0xFFFD;
        return i + 1;
    }
    if (i + (size_t)need >= n) {
        *cp = 0xFFFD;
        return i + 1;
    }
    for (int k = 1; k <= need; k++) {
        unsigned char cc = (unsigned char)s[i + (size_t)k];
        if ((cc & 0xC0) != 0x80) {
            *cp = 0xFFFD;
            return i + 1;
        }
        v = (v << 6) | (uint32_t)(cc & 0x3F);
    }
    *cp = v;
    return i + (size_t)need + 1;
}

/* East Asian W/F：记 2 列。表只覆盖影响排版的区段，不追求完整属性库。 */
static const struct {
    uint32_t lo, hi;
} LE_WIDE[] = {
    {0x1100, 0x115F},   /* 谚文字母 */
    {0x2E80, 0x2EFF},   /* CJK 部首补充 */
    {0x2F00, 0x2FDF},   /* 康熙部首 */
    {0x2FF0, 0x303E},   /* 表意文字描述符 + CJK 符号与标点 */
    {0x3041, 0x33FF},   /* 假名、注音、谚文兼容、CJK 兼容 */
    {0x3400, 0x4DBF},   /* CJK 扩展 A */
    {0x4E00, 0x9FFF},   /* CJK 统一表意文字 */
    {0xA000, 0xA4CF},   /* 彝文 */
    {0xA960, 0xA97F},   /* 谚文字母扩展 A */
    {0xAC00, 0xD7A3},   /* 谚文音节 */
    {0xF900, 0xFAFF},   /* CJK 兼容表意文字 */
    {0xFE10, 0xFE19},   /* 竖排标点 */
    {0xFE30, 0xFE6F},   /* CJK 兼容形式 */
    {0xFF00, 0xFF60},   /* 全角 ASCII 与全角标点 */
    {0xFFE0, 0xFFE6},   /* 全角符号 */
    {0x1F300, 0x1F64F}, /* 杂项符号与表情 */
    {0x1F680, 0x1F6FF}, /* 交通与地图符号 */
    {0x1F900, 0x1F9FF}, /* 补充符号与表情 */
    {0x20000, 0x2FFFD}, /* CJK 扩展 B 及以后 */
    {0x30000, 0x3FFFD},
};

/* 组合字符与零宽字符：记 0 列（不吃格）。 */
static const struct {
    uint32_t lo, hi;
} LE_ZERO[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x0610, 0x061A},
    {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x0E31, 0x0E31},
    {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF},
    {0x200B, 0x200F}, {0x20D0, 0x20F0}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F},
};

int le_char_width(uint32_t cp) {
    if (cp < 0x20 || cp == 0x7F) {
        return 0;
    }
    if (cp < 0x300) {
        return 1;
    }
    for (size_t i = 0; i < sizeof LE_ZERO / sizeof LE_ZERO[0]; i++) {
        if (cp >= LE_ZERO[i].lo && cp <= LE_ZERO[i].hi) {
            return 0;
        }
    }
    for (size_t i = 0; i < sizeof LE_WIDE / sizeof LE_WIDE[0]; i++) {
        if (cp >= LE_WIDE[i].lo && cp <= LE_WIDE[i].hi) {
            return 2;
        }
    }
    return 1;
}

int le_text_width(const char *s, size_t n) {
    int    w = 0;
    size_t i = 0;

    if (s == NULL) {
        return 0;
    }
    while (i < n) {
        uint32_t cp;
        i = utf8_decode(s, n, i, &cp);
        w += le_char_width(cp);
    }
    return w;
}

/* ================================================================
 * 状态与键处理（D2）
 * ================================================================ */

void le_init(LeState *st, size_t cap) {
    memset(st, 0, sizeof *st);
    sbuf_init(&st->buf);
    sbuf_init(&st->draft);
    st->cap = cap > 1 ? cap - 1 : 1; /* 与 `fgets(buf, cap)` 同口径：留 1 字节 */
    st->hist_idx = -1;
    st->term_cols = 0;
    st->tab_width = THEME_TAB_DEFAULT;
}

/* ================================================================
 * 待提交队列（ADR-0109）：粘贴切出来的后续行
 * ================================================================ */

/* 压入队尾；队满或分配失败返回 false，调用方据此**整行丢弃**（ADR-0111）。 */
static bool pend_push(LeState *st, const char *s, size_t n) {
    char *copy;

    if (st->pend_n >= LE_PEND_MAX) {
        return false;
    }
    if (st->pend_n == st->pend_cap) {
        int    ncap = st->pend_cap > 0 ? st->pend_cap * 2 : 8;
        char **np;

        if (ncap > LE_PEND_MAX) {
            ncap = LE_PEND_MAX;
        }
        np = (char **)realloc(st->pend, (size_t)ncap * sizeof *np);
        if (np == NULL) {
            return false;
        }
        st->pend = np;
        st->pend_cap = ncap;
    }
    copy = (char *)malloc(n + 1);
    if (copy == NULL) {
        return false;
    }
    if (n > 0) {
        memcpy(copy, s, n);
    }
    copy[n] = '\0';
    st->pend[st->pend_n++] = copy;
    return true;
}

/* 弹出队首，所有权交给调用方；空队列返回 NULL。 */
static char *pend_pop(LeState *st) {
    char *line;

    if (st->pend_n == 0) {
        return NULL;
    }
    line = st->pend[0];
    if (st->pend_n > 1) {
        memmove(st->pend, st->pend + 1,
                (size_t)(st->pend_n - 1) * sizeof *st->pend);
    }
    st->pend_n--;
    return line;
}

/* 丢弃全部待提交行（取消 / EOF / 释放）。容量留着复用。 */
static void pend_flush(LeState *st) {
    for (int i = 0; i < st->pend_n; i++) {
        free(st->pend[i]);
        st->pend[i] = NULL;
    }
    st->pend_n = 0;
    /* 取消 / EOF 是用户主动放弃这批内容，不再报「丢了多少行」（ADR-0111 D4）。 */
    st->pend_dropped = 0;
    /* 行号提示与队列同源：队列没了，序号就没有意义（ADR-0110 D6）。
     * `pend_shown` 刻意**不**在这里清——取消/EOF 之后还要靠它判断「这一行
     * 刚才带过提示」，好把提示从屏幕上擦掉（D7）；它由下一次
     * `le_pending_prefill()`（队空分支）或新的 `PASTE_END` 重置。 */
    st->pend_total = 0;
}

/* 只清当前行：不动队列、不动 `truncated`（提交与换行切分共用）。 */
static void buf_reset(LeState *st) {
    st->buf.len = 0;
    if (st->buf.data != NULL) {
        st->buf.data[0] = '\0';
    }
    st->cursor = 0;
}

void le_free(LeState *st) {
    sbuf_free(&st->buf);
    sbuf_free(&st->draft);
    pend_flush(st);
    free(st->pend);
    st->pend = NULL;
    st->pend_cap = 0;
}

void le_clear(LeState *st) {
    st->buf.len = 0;
    if (st->buf.data != NULL) {
        st->buf.data[0] = '\0';
    }
    st->cursor = 0;
    st->truncated = false;
    st->hist_idx = -1;
    st->draft.len = 0;
    if (st->draft.data != NULL) {
        st->draft.data[0] = '\0';
    }
    /* 提交/取消之后光标已经在新的行首，重绘基准归零。 */
    st->rows = 1;
    st->cur_row = 0;
    st->cur_col = 0;
}

void le_set_term_cols(LeState *st, int cols) { st->term_cols = cols; }

void le_set_tab_width(LeState *st, int cols) {
    if (cols <= 0) {
        cols = THEME_TAB_DEFAULT;
    }
    if (cols > THEME_TAB_MAX) {
        cols = THEME_TAB_MAX;
    }
    st->tab_width = cols;
}

bool le_take_truncated(LeState *st) {
    bool t = st->truncated;
    st->truncated = false;
    return t;
}

/* 光标前一个码点的起点。 */
static size_t prev_cp(const char *s, size_t cur) {
    size_t i = cur;
    if (i == 0) {
        return 0;
    }
    i--;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) {
        i--;
    }
    return i;
}

/* 光标处码点的终点。 */
static size_t next_cp(const char *s, size_t len, size_t cur) {
    if (cur >= len) {
        return len;
    }
    size_t i = cur + 1;
    while (i < len && ((unsigned char)s[i] & 0xC0) == 0x80) {
        i++;
    }
    return i;
}

static void delete_range(LeState *st, size_t from, size_t to) {
    if (to <= from || st->buf.data == NULL) {
        return;
    }
    memmove(st->buf.data + from, st->buf.data + to, st->buf.len - to);
    st->buf.len -= to - from;
    st->buf.data[st->buf.len] = '\0';
    if (st->cursor >= to) {
        st->cursor -= to - from;
    } else if (st->cursor > from) {
        st->cursor = from;
    }
}

static void insert_cp(LeState *st, uint32_t cp) {
    char tmp[4];

    /* 粘贴进来的换行、制表与控制符一律按空格插入：单行编辑器里它们
     * 既不能显示，也不该把一次粘贴拆成多次提交（D4）。 */
    if (cp < 0x20 || cp == 0x7F) {
        cp = ' ';
    }
    int n = utf8_encode(cp, tmp);
    if (st->buf.len + (size_t)n > st->cap) {
        st->truncated = true;
        return;
    }
    size_t old = st->buf.len;
    sbuf_putn(&st->buf, tmp, (size_t)n);
    if (st->cursor < old) {
        memmove(st->buf.data + st->cursor + (size_t)n, st->buf.data + st->cursor,
                old - st->cursor);
        memcpy(st->buf.data + st->cursor, tmp, (size_t)n);
    }
    st->cursor += (size_t)n;
}

/* 把整个缓冲区换成 `text`，光标落到行尾（翻历史用）。 */
static void replace_all(LeState *st, const char *text) {
    st->buf.len = 0;
    if (st->buf.data != NULL) {
        st->buf.data[0] = '\0';
    }
    st->cursor = 0;
    if (text != NULL && text[0] != '\0') {
        size_t n = strlen(text);
        if (n > st->cap) {
            n = st->cap;
        }
        sbuf_putn(&st->buf, text, n);
        st->cursor = n;
    }
}

static void history_up(LeState *st, LeHistory *h) {
    int len = le_history_len(h);
    if (len == 0) {
        return;
    }
    if (st->hist_idx == -1) {
        /* 先存草稿：翻过头还能按 `↓` 回到这次敲的内容。 */
        st->draft.len = 0;
        if (st->draft.data != NULL) {
            st->draft.data[0] = '\0';
        }
        if (st->buf.len > 0) {
            sbuf_putn(&st->draft, st->buf.data, st->buf.len);
        }
        st->hist_idx = 0;
    } else if (st->hist_idx + 1 < len) {
        st->hist_idx++;
    } else {
        return;
    }
    replace_all(st, le_history_get(h, st->hist_idx));
}

static void history_down(LeState *st, LeHistory *h) {
    if (st->hist_idx < 0) {
        return;
    }
    if (st->hist_idx == 0) {
        st->hist_idx = -1;
        replace_all(st, st->draft.data != NULL ? st->draft.data : "");
        return;
    }
    st->hist_idx--;
    replace_all(st, le_history_get(h, st->hist_idx));
}

bool le_pending_prefill(LeState *st) {
    char *line;

    if (st == NULL) {
        return false;
    }
    /* 队列耗尽：粘贴上下文结束，行号提示跟着消失（ADR-0110 D6）。 */
    if (st->pend_n == 0) {
        st->pend_total = 0;
        st->pend_shown = 0;
        return false;
    }
    /* 只在行首预填：缓冲里已有内容时不动它，免得把用户正在敲的字吞掉。 */
    if (st->buf.len != 0) {
        return false;
    }
    line = pend_pop(st);
    if (line == NULL) {
        return false;
    }
    replace_all(st, line);
    free(line);
    /* 序号跟着队首推进；初值由 `PASTE_END` 置 1，这里兜一层防越界。 */
    st->pend_shown = st->pend_shown < 1 ? 1 : st->pend_shown + 1;
    return true;
}

int le_pending_count(const LeState *st) {
    return st != NULL ? st->pend_n : 0;
}

int le_pending_take_dropped(LeState *st) {
    int n;

    if (st == NULL) {
        return 0;
    }
    n = st->pend_dropped;
    st->pend_dropped = 0;
    return n;
}

LeEvent le_apply(LeState *st, LeKey key, LeHistory *hist) {
    switch (key.kind) {
    case LE_KEY_CHAR:
        insert_cp(st, key.cp);
        break;
    case LE_KEY_ENTER:
        return LE_EVENT_SUBMIT;
    case LE_KEY_TAB: {
        /* 制表位展开（ADR-0103 §7 / TC-144）：按**显示列**算下一个
         * 制表位，宽字符占 2 列，所以不能按字节数算。缓冲里落的是空格
         * 而不是 `\t`——汇编器的制表符只是空白，落空格让 `trim_line`
         * 与列宽计算都保持单一实现。 */
        int w = st->tab_width > 0 ? st->tab_width : THEME_TAB_DEFAULT;
        int col = le_text_width(st->buf.data, st->cursor);
        int n = w - (col % w);
        for (int i = 0; i < n; i++) {
            insert_cp(st, ' ');
        }
        break;
    }
    case LE_KEY_BACKSPACE:
        if (st->cursor > 0) {
            delete_range(st, prev_cp(st->buf.data, st->cursor), st->cursor);
        }
        break;
    case LE_KEY_DELETE:
        if (st->cursor < st->buf.len) {
            delete_range(st, st->cursor,
                         next_cp(st->buf.data, st->buf.len, st->cursor));
        }
        break;
    case LE_KEY_LEFT:
    case LE_KEY_CTRL_B:
        st->cursor = prev_cp(st->buf.data, st->cursor);
        break;
    case LE_KEY_RIGHT:
        st->cursor = next_cp(st->buf.data, st->buf.len, st->cursor);
        break;
    case LE_KEY_HOME:
    case LE_KEY_CTRL_A:
        st->cursor = 0;
        break;
    case LE_KEY_END:
    case LE_KEY_CTRL_E:
        st->cursor = st->buf.len;
        break;
    case LE_KEY_CTRL_K:
        delete_range(st, st->cursor, st->buf.len);
        break;
    case LE_KEY_CTRL_U:
        delete_range(st, 0, st->cursor);
        break;
    case LE_KEY_CTRL_W: {
        size_t end = st->cursor;
        size_t i = end;
        while (i > 0 && st->buf.data[i - 1] == ' ') {
            i--;
        }
        while (i > 0 && st->buf.data[i - 1] != ' ') {
            i--;
        }
        delete_range(st, i, end);
        break;
    }
    case LE_KEY_CTRL_L:
        st->full_redraw = true;
        break;
    case LE_KEY_UP:
        history_up(st, hist);
        break;
    case LE_KEY_DOWN:
        history_down(st, hist);
        break;
    case LE_KEY_CTRL_C:
        pend_flush(st);
        return LE_EVENT_CANCEL;
    case LE_KEY_CTRL_D:
        if (st->buf.len == 0) {
            pend_flush(st);
            return LE_EVENT_EOF;
        }
        if (st->cursor < st->buf.len) {
            delete_range(st, st->cursor,
                         next_cp(st->buf.data, st->buf.len, st->cursor));
        }
        break;
    case LE_KEY_EOF:
        pend_flush(st);
        return LE_EVENT_EOF;
    case LE_KEY_PASTE_LINE:
        /* 行边界（ADR-0109）：当前行整行入队，缓冲让给下一行。空行不入队
         * ——`A` 模式里一次空提交就是「退出汇编」，粘贴带的空行不该触发它。
         * 队满则整行丢弃（ADR-0111 D1）：以前退回「落空格合并」，那条路径
         * 会把后半个粘贴连成一行、还抢在已排队的行前面提交（BUG-030）。 */
        if (st->buf.len > 0) {
            if (!pend_push(st, st->buf.data, st->buf.len)) {
                st->pend_dropped++;
                buf_reset(st);
                break;
            }
            st->pend_total++; /* 分母只数真正入队的行（ADR-0110 D1） */
        }
        buf_reset(st);
        break;
    case LE_KEY_PASTE_END:
        /* 粘贴结束：最后一段入队，再把队首放回缓冲——用户眼前是第一行，
         * 其余各行按 Enter 逐条浮出（预填在 `le_read_line` 入口）。饱和时
         * 也照样回填（ADR-0111 D2）：队里那批行是本次粘贴的开头，先让它们
         * 走，提交顺序才与粘贴顺序一致。 */
        if (st->pend_n > 0) {
            char *head;

            if (st->buf.len > 0) {
                if (!pend_push(st, st->buf.data, st->buf.len)) {
                    st->pend_dropped++; /* 最后一段也没挤进去 */
                    buf_reset(st);
                } else {
                    st->pend_total++;
                }
            }
            head = pend_pop(st);
            if (head != NULL) {
                replace_all(st, head);
                free(head);
                st->pend_shown = 1; /* 队首就是第 1 行（ADR-0110） */
            }
        }
        break;
    case LE_KEY_NONE:
    case LE_KEY_UNKNOWN:
    default:
        break;
    }
    return LE_EVENT_NEXT;
}

/* ================================================================
 * 渲染（D3）
 * ================================================================ */

/* 从 `start` 起、在列 `*col` 开始的一行能装到哪：返回视觉行结束偏移。
 * 宽字符宁可整字换行，不在列边界劈开（终端的做法）。 */
static size_t seg_end(const char *s, size_t n, size_t start, int cols,
                      int *col) {
    size_t i = start;
    int    c = *col;

    while (i < n) {
        uint32_t cp;
        size_t   j = utf8_decode(s, n, i, &cp);
        int      w = le_char_width(cp);
        if (w > 0 && c + w > cols) {
            break;
        }
        c += w;
        i = j;
    }
    *col = c;
    return i;
}

/* 一次排版：占用行数 + 光标所在 (行, 列)。emit 阶段必须用同一套规则，
 * 否则多行擦除会错行。
 *
 * `prefix_cols` 是行首前缀（提示符 + 行号提示，见 ADR-0110）的显示宽度，
 * 也是内容的起始列——排版与 emit 共用它，折行点才不会两处算错。 */
static void layout(const LeState *st, int cols, int prefix_cols, int *rows,
                   int *crow, int *ccol) {
    const char *s = st->buf.data != NULL ? st->buf.data : "";
    size_t      n = st->buf.len;
    size_t      i = 0;
    int         row = 0, col = prefix_cols;
    int         cr = 0, cc = 0;
    bool        done = false;

    for (;;) {
        if (i >= n) {
            if (col >= cols) {
                row++;
                col = 0;
            }
            if (!done) {
                cr = row;
                cc = col;
            }
            break;
        }
        uint32_t cp;
        size_t   j = utf8_decode(s, n, i, &cp);
        int      w = le_char_width(cp);
        if (w > 0 && col + w > cols) {
            row++;
            col = 0;
        }
        if (!done && st->cursor == i) {
            cr = row;
            cc = col;
            done = true;
        }
        col += w;
        i = j;
    }
    *rows = row + 1;
    *crow = cr;
    *ccol = cc;
}

/* 写一段文本。只有第一段（`start == 0`）着色：折行后的续段重新分类
 * 会把长注释的尾巴染成代码色，宁可保持纯文本（见任务卡偏离项）。 */
static void emit_text(FILE *out, const TatumTheme *theme, int color,
                      int command_line, char *s, size_t start, size_t end) {
    if (!color || start > 0) {
        fwrite(s + start, 1, end - start, out);
        return;
    }
    /* `theme_text` 只吃 NUL 结尾串：临时截断（SBuf 保证有位置）。 */
    char saved = s[end];
    s[end] = '\0';
    if (command_line) {
        size_t k = 0;
        while (s[k] == ' ' || s[k] == '\t') {
            k++;
        }
        size_t w = k;
        while (w < end &&
               (s[w] == '_' || s[w] == '.' ||
                (s[w] >= '0' && s[w] <= '9') ||
                (s[w] >= 'a' && s[w] <= 'z') ||
                (s[w] >= 'A' && s[w] <= 'Z'))) {
            w++;
        }
        if (w > k) {
            fwrite(s, 1, k, out);
            theme_putn(out, theme, TATUM_ROLE_COMMAND, true, s + k, w - k);
            theme_text(out, theme, true, TATUM_TEXT_SOURCE, s + w);
            s[end] = saved;
            return;
        }
    }
    theme_text(out, theme, true, TATUM_TEXT_SOURCE, s);
    s[end] = saved;
}

void le_render(FILE *out, LeState *st, const char *prompt, int command_line,
               const TatumTheme *theme, int color) {
    int         cols = st->term_cols > 0 ? st->term_cols : 80;
    const char *s = st->buf.data != NULL ? st->buf.data : "";
    size_t      n = st->buf.len;
    const char *pr = prompt != NULL ? prompt : "";
    int         prompt_cols = le_text_width(pr, strlen(pr));
    char        hint[24];
    int         hint_cols = 0;
    int         prefix_cols;
    int         rows = 1, crow = 0, ccol = 0;

    /* 行首位置提示（ADR-0110）：只在「当前行来自粘贴队列」且总数 >= 2 时
     * 出现。窄终端上前缀会把内容区挤光时就干脆不显示——`seg_end()` 在
     * 起点列已满时返回不前进的偏移，`le_render` 的主循环会空转。 */
    hint[0] = '\0';
    if (st->pend_total >= 2 && st->pend_shown > 0) {
        snprintf(hint, sizeof hint, "%d/%d ", st->pend_shown, st->pend_total);
        hint_cols = le_text_width(hint, strlen(hint));
        if (prompt_cols + hint_cols >= cols) {
            hint[0] = '\0';
            hint_cols = 0;
        }
    }
    prefix_cols = prompt_cols + hint_cols;

    if (st->full_redraw) {
        fputs("\x1b[2J\x1b[H", out);
        st->full_redraw = false;
        st->rows = 1;
        st->cur_row = 0;
        st->cur_col = 0;
    }
    int old_rows = st->rows;

    layout(st, cols, prefix_cols, &rows, &crow, &ccol);

    /* 回到本次渲染的起点，再整行重打（D3）。 */
    if (st->cur_row > 0) {
        fprintf(out, "\x1b[%dA", st->cur_row);
    }
    fputc('\r', out);

    /* 旧画面比新内容高时，只清新内容覆盖的行会留下残影（BUG-027）。
     * 先按旧行数逐行清干净再回到首行；单行画面无需额外序列。 */
    if (old_rows > 1) {
        for (int r = 0; r < old_rows; r++) {
            fputs("\x1b[K", out);
            if (r + 1 < old_rows) {
                fputs("\r\n", out);
            }
        }
        fprintf(out, "\x1b[%dA", old_rows - 1);
        fputc('\r', out);
    }

    size_t pos = 0;
    int    col = prefix_cols;
    int    row = 0;
    bool   first = true;

    for (;;) {
        size_t e = seg_end(s, n, pos, cols, &col);
        if (first) {
            theme_put(out, theme, TATUM_ROLE_PROMPT, color != 0, pr);
            if (hint[0] != '\0') {
                /* 提示只在视觉第一行出现，续段与提示符同待遇（D3）。 */
                theme_put(out, theme, TATUM_ROLE_HINT, color != 0, hint);
            }
            first = false;
        }
        if (e > pos) {
            emit_text(out, theme, color, command_line, (char *)s, pos, e);
        }
        fputs("\x1b[K", out);
        row++;
        if (e >= n) {
            /* 恰好填满一行时终端处于「待折行」，补一个真换行把它落实，
             * 否则光标定位会差一行。 */
            if (col >= cols) {
                fputs("\r\n\x1b[K", out);
                row++;
            }
            break;
        }
        fputs("\r\n", out);
        pos = e;
        col = 0;
    }

    int up = row - 1 - crow;
    if (up > 0) {
        fprintf(out, "\x1b[%dA", up);
    }
    fputc('\r', out);
    if (ccol > 0) {
        fprintf(out, "\x1b[%dC", ccol);
    }
    fflush(out);

    st->rows = row;
    st->cur_row = crow;
    st->cur_col = ccol;
}

/* 行结束时把这一行重画成「无行号提示」的样子（ADR-0110 D7）。
 *
 * 提示描述的是「正在编辑的排队行」，提交 / `Ctrl-C` / EOF 之后就不成立了；
 * 不重画它就会跟着这一行留在屏幕上，被当成内容的一部分。普通行
 * （`pend_shown <= 0`）零额外输出；取消路径下 `pend_total` 已被
 * `pend_flush()` 清零，所以这里重绘出来本来就没有提示。 */
static void render_without_hint(LeState *st, const char *prompt,
                                int command_line, const TatumTheme *theme,
                                int color) {
    int shown = st->pend_shown;

    if (shown <= 0) {
        return;
    }
    st->pend_shown = 0;
    le_render(stdout, st, prompt, command_line, theme, color);
    st->pend_shown = shown;
}

/* ================================================================
 * ESC 序列匹配（两平台共用）：平台层只负责把字符喂进来
 * ================================================================ */

typedef struct {
    char buf[8];
    int  n;
    bool active;
} EscMatcher;

typedef enum {
    ESC_PENDING = 0,
    ESC_KEY,
    ESC_PASTE_ON,
    ESC_PASTE_OFF,
    ESC_BAD
} EscResult;

static const struct {
    const char *seq;
    LeKeyKind   kind;
    int         paste; /* 0 无 / 1 开 / 2 关 */
} ESC_TABLE[] = {
    {"[A", LE_KEY_UP, 0},     {"[B", LE_KEY_DOWN, 0},
    {"[C", LE_KEY_RIGHT, 0},  {"[D", LE_KEY_LEFT, 0},
    {"[H", LE_KEY_HOME, 0},   {"[F", LE_KEY_END, 0},
    {"[1~", LE_KEY_HOME, 0},  {"[7~", LE_KEY_HOME, 0},
    {"[4~", LE_KEY_END, 0},   {"[8~", LE_KEY_END, 0},
    {"[3~", LE_KEY_DELETE, 0},
    {"OA", LE_KEY_UP, 0},     {"OB", LE_KEY_DOWN, 0},
    {"OC", LE_KEY_RIGHT, 0},  {"OD", LE_KEY_LEFT, 0},
    {"OH", LE_KEY_HOME, 0},   {"OF", LE_KEY_END, 0},
    {"[200~", LE_KEY_NONE, 1}, {"[201~", LE_KEY_NONE, 2},
};

static void esc_start(EscMatcher *m) {
    m->active = true;
    m->n = 0;
}

static EscResult esc_feed(EscMatcher *m, char c, LeKey *key) {
    bool prefix = false;

    if (m->n >= (int)sizeof m->buf) {
        return ESC_BAD;
    }
    m->buf[m->n++] = c;
    for (size_t i = 0; i < sizeof ESC_TABLE / sizeof ESC_TABLE[0]; i++) {
        const char *seq = ESC_TABLE[i].seq;
        if (strncmp(seq, m->buf, (size_t)m->n) != 0) {
            continue;
        }
        if ((int)strlen(seq) == m->n) {
            m->active = false;
            if (ESC_TABLE[i].paste == 1) {
                return ESC_PASTE_ON;
            }
            if (ESC_TABLE[i].paste == 2) {
                return ESC_PASTE_OFF;
            }
            key->kind = ESC_TABLE[i].kind;
            key->cp = 0;
            return ESC_KEY;
        }
        prefix = true;
    }
    return prefix ? ESC_PENDING : ESC_BAD;
}

/* ================================================================
 * 平台层
 * ================================================================ */

/* 回填队列：一次坏序列可能吐出多个字符，也可能一次粘贴吐出一串键。 */
#define LE_PENDING_MAX 32

typedef struct {
    LeKey q[LE_PENDING_MAX];
    int   head;
    int   count;
} Pending;

static void pending_push(Pending *p, LeKey k) {
    if (p->count >= LE_PENDING_MAX) {
        return;
    }
    p->q[(p->head + p->count) % LE_PENDING_MAX] = k;
    p->count++;
}

static bool pending_pop(Pending *p, LeKey *k) {
    if (p->count == 0) {
        return false;
    }
    *k = p->q[p->head];
    p->head = (p->head + 1) % LE_PENDING_MAX;
    p->count--;
    return true;
}

static LeKey char_key(uint32_t cp) {
    LeKey k;
    k.kind = LE_KEY_CHAR;
    k.cp = cp;
    return k;
}

static bool          g_raw;
static bool          g_atexit_done;
static EscMatcher    g_esc;
static bool          g_paste;
static unsigned char g_paste_nl; /* 上一个粘贴内换行字节（CRLF/LFCR 配对用） */
static Pending       g_pend;

/* UTF-8 多字节半成品。放在共享区（ADR-0108）：POSIX 的 `read()` 与
 * Windows 的 VT `ReadFile()` 走同一份解码，Windows 的 native 代理对
 * 路径另有自己的 `g_high_surrogate`。 */
static unsigned char g_u8[4];
static int            g_u8n;
static int            g_u8need;

void le_input_reset(void) {
    g_esc.active = false;
    g_esc.n = 0;
    g_paste = false;
    g_paste_nl = 0;
    g_pend.head = 0;
    g_pend.count = 0;
    g_u8n = 0;
    g_u8need = 0;
}

/* 字节流 → 键的唯一实现（ADR-0108 D2）。判据与历史行为一致：ESC 序列先喂
 * `esc_feed()`，其次 UTF-8 续字节，再次 ASCII 控制键，最后是非法字节丢弃。
 * 粘贴期内除 DEL 外一律当字符，换行因此不提交。相对 POSIX 旧实现只动了
 * UTF-8 码点组装（BUG-029）与 Windows 侧的 Ctrl-Z（见下面的 `case 0x1A`）。 */
int le_read_key_stream(LeKey *key, LeByteReader reader, void *ctx) {
    for (;;) {
        if (pending_pop(&g_pend, key)) {
            return 1;
        }
        unsigned char c = 0;
        int           r = reader(ctx, &c);
        if (r == 0) {
            return 0;
        }
        if (r < 0) {
            return -1;
        }
        if (g_esc.active) {
            LeKey     m;
            EscResult er = esc_feed(&g_esc, (char)c, &m);
            if (er == ESC_PENDING) {
                continue;
            }
            if (er == ESC_KEY) {
                *key = m;
                return 1;
            }
            if (er == ESC_PASTE_ON) {
                g_paste = true;
                continue;
            }
            if (er == ESC_PASTE_OFF) {
                g_paste = false;
                g_paste_nl = 0;
                /* 粘贴结束要告诉编辑器核心（ADR-0109）：它据此把最后一段
                 * 入队、再把队首放回缓冲。此前这一支只翻状态、不产键。 */
                key->kind = LE_KEY_PASTE_END;
                key->cp = 0;
                return 1;
            }
            /* 坏序列：丢掉 ESC，把后面已收的字符当普通字符回填。 */
            g_esc.active = false;
            for (int i = 0; i < g_esc.n; i++) {
                pending_push(&g_pend, char_key((uint32_t)g_esc.buf[i]));
            }
            continue;
        }
        if (c == 0x1B) {
            g_paste_nl = 0;
            esc_start(&g_esc);
            continue;
        }
        if (g_u8n > 0) {
            g_u8[g_u8n++] = c;
            if (g_u8n < g_u8need) {
                continue;
            }
            /* 首字节只取有效位、不再移位：下面的循环已经每个续字节移 6 位。
             * 旧实现多移了一次（2 字节 <<6、3 字节 <<12、4 字节 <<18），
             * 每个非 ASCII 码点都被放大成越界值（`中` 0x4E2D → 0x4000E2D），
             * 见 BUG-029。 */
            uint32_t cp = 0;
            if (g_u8need == 2) {
                cp = (uint32_t)g_u8[0] & 0x1Fu;
            } else if (g_u8need == 3) {
                cp = (uint32_t)g_u8[0] & 0x0Fu;
            } else {
                cp = (uint32_t)g_u8[0] & 0x07u;
            }
            for (int i = 1; i < g_u8need; i++) {
                cp = (cp << 6) | ((uint32_t)g_u8[i] & 0x3Fu);
            }
            g_u8n = 0;
            *key = char_key(cp);
            return 1;
        }
        if (c < 0x80) {
            if (g_paste) {
                if (c == 0x7F) {
                    continue;
                }
                if (c == 0x0D || c == 0x0A) {
                    /* 粘贴内的换行是行边界（ADR-0109）：CRLF / LFCR 这类成对
                     * 序列只算一个边界，避免凭空多出空行。 */
                    if (g_paste_nl != 0 && g_paste_nl != c) {
                        g_paste_nl = 0;
                        continue;
                    }
                    g_paste_nl = c;
                    key->kind = LE_KEY_PASTE_LINE;
                    key->cp = 0;
                    return 1;
                }
                g_paste_nl = 0;
                *key = char_key((uint32_t)c);
                return 1;
            }
            switch (c) {
            case 0x01:
                key->kind = LE_KEY_CTRL_A;
                break;
            case 0x02:
                key->kind = LE_KEY_CTRL_B;
                break;
            case 0x03:
                key->kind = LE_KEY_CTRL_C;
                break;
            case 0x04:
                key->kind = LE_KEY_CTRL_D;
                break;
            case 0x05:
                key->kind = LE_KEY_CTRL_E;
                break;
            case 0x0B:
                key->kind = LE_KEY_CTRL_K;
                break;
            case 0x0C:
                key->kind = LE_KEY_CTRL_L;
                break;
            case 0x15:
                key->kind = LE_KEY_CTRL_U;
                break;
            case 0x17:
                key->kind = LE_KEY_CTRL_W;
                break;
            case 0x1A:
#if defined(_WIN32)
                /* cmd/pwsh 的习惯：Ctrl-Z 是 EOF（ADR-0104 D8）。native 路径
                 * 一直这么绑，换成字节流后不能丢——ADR-0108 §5 要求 Ctrl 键
                 * 口径沿用。 */
                key->kind = LE_KEY_EOF;
                break;
#else
                continue; /* POSIX 上 Ctrl-Z 不绑动作，保持原样 */
#endif
            case 0x0D:
            case 0x0A:
                key->kind = LE_KEY_ENTER;
                break;
            case 0x09:
                key->kind = LE_KEY_TAB;
                break;
            case 0x08:
            case 0x7F:
                key->kind = LE_KEY_BACKSPACE;
                break;
            default:
                if (c >= 0x20) {
                    *key = char_key((uint32_t)c);
                    return 1;
                }
                continue;
            }
            key->cp = 0;
            return 1;
        }
        if ((c & 0xE0) == 0xC0) {
            g_u8need = 2;
        } else if ((c & 0xF0) == 0xE0) {
            g_u8need = 3;
        } else if ((c & 0xF8) == 0xF0) {
            g_u8need = 4;
        } else {
            continue; /* 非法首字节：丢弃 */
        }
        g_u8[0] = c;
        g_u8n = 1;
    }
}

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

/* 旧 SDK 的 wincon.h 没有这个标志（ADR-0108 §3）：值取自
 * 《SetConsoleMode》文档，硬编码不影响新 SDK。 */
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

static HANDLE g_in;
static DWORD  g_saved_mode;
static WCHAR  g_high_surrogate;
/* VT 字节路径是否启用（ADR-0108 D1）：`le_term_init()` 设置成功才为真，
 * 为假时退回 native `ReadConsoleInputW`，两条路径不同时读同一个句柄。 */
static bool g_vt_input;

static int term_cols_now(void) {
    CONSOLE_SCREEN_BUFFER_INFO bi;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h != INVALID_HANDLE_VALUE && h != NULL &&
        GetConsoleScreenBufferInfo(h, &bi)) {
        int w = (int)(bi.srWindow.Right - bi.srWindow.Left) + 1;
        if (w > 0) {
            return w;
        }
    }
    return 0;
}

bool le_term_init(void) {
    if (g_raw) {
        return true;
    }
    g_in = GetStdHandle(STD_INPUT_HANDLE);
    if (g_in == INVALID_HANDLE_VALUE || g_in == NULL) {
        return false;
    }
    if (!GetConsoleMode(g_in, &g_saved_mode)) {
        return false;
    }
    /* 关行输入、回显与 Ctrl-C 的预处理：Ctrl-C 要以键事件的形式到达，
     * 由编辑器决定「丢弃当前行」而不是让系统杀掉进程（D8）。 */
    DWORD mode = g_saved_mode &
                 ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT |
                   ENABLE_PROCESSED_INPUT);
    /* 括号粘贴只在 VT 输入模式下成立（ADR-0108 §2.3/§2.4）：标记走
     * 字节流、native 键事件里看不到。能开就开，开不了保持原行为。 */
    g_vt_input = false;
    if (SetConsoleMode(g_in, mode | ENABLE_VIRTUAL_TERMINAL_INPUT)) {
        g_vt_input = true;
    } else if (!SetConsoleMode(g_in, mode)) {
        return false;
    }
    g_raw = true;
    g_high_surrogate = 0;
    le_input_reset();
    if (!g_atexit_done) {
        atexit(le_restore);
        g_atexit_done = true;
    }
    fputs("\x1b[?2004h", stdout);
    fflush(stdout);
    return true;
}

void le_restore(void) {
    if (!g_raw) {
        return;
    }
    fputs("\x1b[?2004l", stdout);
    fflush(stdout);
    SetConsoleMode(g_in, g_saved_mode);
    g_raw = false;
}

/* CONIN$ 的字节源（ADR-0108 D1）：VT 模式下 `ReadFile` 按输入代码页
 * 交付字节；`tatum_console_utf8()`（TC-147）已把控制台输入 CP 切到
 * 65001，因此非 ASCII 到达这里就是 UTF-8 序列，与 POSIX 分支共用同一份
 * 解码。读失败如实返回 -1，绝不当成空行提交（ADR-0108 §5）。 */
static int vt_byte_reader(void *ctx, unsigned char *out) {
    (void)ctx;
    DWORD got = 0;
    if (!ReadFile(g_in, out, 1, &got, NULL)) {
        return -1;
    }
    return got > 0 ? 1 : 0;
}

/* native 回退路径（不支持 VT 输入的终端）：`ReadConsoleInputW` 的键事件。
 * 这条路径拿不到括号粘贴标记，BUG-028 的多行粘贴现象在此如实保留。 */
static int read_key_native(LeKey *key) {
    INPUT_RECORD rec;
    DWORD        got = 0;

    for (;;) {
        if (pending_pop(&g_pend, key)) {
            return 1;
        }
        if (!ReadConsoleInputW(g_in, &rec, 1, &got)) {
            return g_raw ? -1 : 0;
        }
        if (got == 0) {
            return 0;
        }
        if (rec.EventType != KEY_EVENT) {
            continue;
        }
        KEY_EVENT_RECORD e = rec.Event.KeyEvent;
        if (!e.bKeyDown) {
            continue;
        }
        WORD  vk = e.wVirtualKeyCode;
        DWORD cs = e.dwControlKeyState;
        bool  ctrl = (cs & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        WCHAR ch = e.uChar.UnicodeChar;

        /* 粘贴标记以字面 ESC 序列的形式出现在键流里，与 POSIX 共用匹配器。 */
        if (g_esc.active) {
            if (ch != 0) {
                LeKey    m;
                EscResult r = esc_feed(&g_esc, (char)ch, &m);
                if (r == ESC_PENDING) {
                    continue;
                }
                if (r == ESC_KEY) {
                    *key = m;
                    return 1;
                }
                if (r == ESC_PASTE_ON) {
                    g_paste = true;
                    continue;
                }
                if (r == ESC_PASTE_OFF) {
                    g_paste = false;
                    continue;
                }
                g_esc.active = false;
                for (int i = 0; i < g_esc.n; i++) {
                    pending_push(&g_pend, char_key((uint32_t)g_esc.buf[i]));
                }
                continue;
            }
            g_esc.active = false;
        }
        if (ch == 0x1B) {
            esc_start(&g_esc);
            continue;
        }
        if (vk == VK_ESCAPE) {
            continue; /* 单独的 ESC（无字符）不做任何事 */
        }

        switch (vk) {
        case VK_RETURN:
            if (g_paste) {
                *key = char_key('\n');
            } else {
                key->kind = LE_KEY_ENTER;
                key->cp = 0;
            }
            return 1;
        case VK_BACK:
            key->kind = LE_KEY_BACKSPACE;
            key->cp = 0;
            return 1;
        case VK_TAB:
            if (g_paste) {
                *key = char_key('\t');
            } else {
                key->kind = LE_KEY_TAB;
                key->cp = 0;
            }
            return 1;
        case VK_LEFT:
            key->kind = LE_KEY_LEFT;
            key->cp = 0;
            return 1;
        case VK_RIGHT:
            key->kind = LE_KEY_RIGHT;
            key->cp = 0;
            return 1;
        case VK_UP:
            key->kind = LE_KEY_UP;
            key->cp = 0;
            return 1;
        case VK_DOWN:
            key->kind = LE_KEY_DOWN;
            key->cp = 0;
            return 1;
        case VK_HOME:
            key->kind = LE_KEY_HOME;
            key->cp = 0;
            return 1;
        case VK_END:
            key->kind = LE_KEY_END;
            key->cp = 0;
            return 1;
        case VK_DELETE:
            key->kind = LE_KEY_DELETE;
            key->cp = 0;
            return 1;
        default:
            break;
        }
        if (ctrl) {
            switch (vk) {
            case 'A':
                key->kind = LE_KEY_CTRL_A;
                break;
            case 'B':
                key->kind = LE_KEY_CTRL_B;
                break;
            case 'C':
                key->kind = LE_KEY_CTRL_C;
                break;
            case 'D':
                key->kind = LE_KEY_CTRL_D;
                break;
            case 'E':
                key->kind = LE_KEY_CTRL_E;
                break;
            case 'K':
                key->kind = LE_KEY_CTRL_K;
                break;
            case 'L':
                key->kind = LE_KEY_CTRL_L;
                break;
            case 'U':
                key->kind = LE_KEY_CTRL_U;
                break;
            case 'W':
                key->kind = LE_KEY_CTRL_W;
                break;
            case 'Z':
                /* Windows 没有 Ctrl-D 的习惯，Ctrl-Z 当 EOF（与 cmd 一致）。 */
                key->kind = LE_KEY_EOF;
                break;
            default:
                continue;
            }
            key->cp = 0;
            return 1;
        }
        if (ch == 0) {
            continue;
        }
        /* 非 BMP 字符以代理对到达：配对后再编码。 */
        if (ch >= 0xD800 && ch <= 0xDBFF) {
            g_high_surrogate = ch;
            continue;
        }
        if (ch >= 0xDC00 && ch <= 0xDFFF) {
            if (g_high_surrogate != 0) {
                uint32_t cp = 0x10000u +
                              (((uint32_t)g_high_surrogate - 0xD800u) << 10) +
                              ((uint32_t)ch - 0xDC00u);
                g_high_surrogate = 0;
                *key = char_key(cp);
                return 1;
            }
            continue;
        }
        *key = char_key((uint32_t)ch);
        return 1;
    }
}

int le_read_key(LeKey *key) {
    if (g_vt_input) {
        return le_read_key_stream(key, vt_byte_reader, NULL);
    }
    return read_key_native(key);
}

#else /* POSIX */

#include <errno.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios g_saved_term;

static int term_cols_now(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return (int)ws.ws_col;
    }
    return 0;
}

bool le_term_init(void) {
    if (g_raw) {
        return true;
    }
    if (isatty(STDIN_FILENO) == 0 || isatty(STDOUT_FILENO) == 0) {
        return false;
    }
    if (tcgetattr(STDIN_FILENO, &g_saved_term) != 0) {
        return false;
    }
    struct termios raw = g_saved_term;
    /* cfmakeraw 的等价设置：关掉行规程、回显与 ISIG，让 Ctrl-C 以字节
     * 0x03 到达；关 ICRNL 以免回车被折成 '\n'（两者都是 ENTER，但要分清
     * 是粘贴还是提交，所以保留原字节）。 */
    raw.c_lflag &= (tcflag_t) ~(ICANON | ECHO | ISIG | IEXTEN);
    raw.c_iflag &= (tcflag_t) ~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) {
        return false;
    }
    g_raw = true;
    le_input_reset();
    if (!g_atexit_done) {
        atexit(le_restore);
        g_atexit_done = true;
    }
    fputs("\x1b[?2004h", stdout);
    fflush(stdout);
    return true;
}

void le_restore(void) {
    if (!g_raw) {
        return;
    }
    fputs("\x1b[?2004l", stdout);
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_saved_term);
    g_raw = false;
}

/* stdin 的字节源：把 EINTR 当重试，其余错误如实上报（ADR-0108 D2）。 */
static int stdin_byte_reader(void *ctx, unsigned char *out) {
    (void)ctx;
    for (;;) {
        ssize_t got = read(STDIN_FILENO, out, 1);
        if (got == 1) {
            return 1;
        }
        if (got == 0) {
            return 0;
        }
        if (errno == EINTR) {
            continue;
        }
        return -1;
    }
}

int le_read_key(LeKey *key) {
    return le_read_key_stream(key, stdin_byte_reader, NULL);
}

#endif

/* ================================================================
 * 一次完整的行读取
 * ================================================================ */

LeLineStatus le_read_line(LeState *st, LeHistory *hist, const char *prompt,
                          int command_line, const TatumTheme *theme, int color,
                          char *out, size_t outcap) {
    /* 粘贴排队（ADR-0109）：上一条提交后，待提交行的队首在这里就位——
     * 用户眼前就是「下一条」，按 Enter 即可提交。 */
    (void)le_pending_prefill(st);

    for (;;) {
        /* 行编辑期间窗口可能变窄：每次重绘前重取列宽（BUG-027）。 */
        int cols = term_cols_now();
        if (cols > 0) {
            le_set_term_cols(st, cols);
        }
        le_render(stdout, st, prompt, command_line, theme, color);

        LeKey k;
        int   r = le_read_key(&k);
        if (r == 0) {
            fputc('\n', stdout);
            fflush(stdout);
            pend_flush(st);
            return LE_LINE_EOF;
        }
        if (r < 0) {
            le_clear(st);
            pend_flush(st);
            return LE_LINE_EOF;
        }

        LeEvent ev = le_apply(st, k, hist);
        if (ev == LE_EVENT_SUBMIT) {
            /* 这一行会留在屏幕上，行号提示只描述「正在编辑」（ADR-0110 D7）：
             * 换行前重绘一次去掉它，否则历史行里会累积 `1/3` `2/3` 这类已
             * 不再成立的序号，看着像内容的一部分。 */
            render_without_hint(st, prompt, command_line, theme, color);
            fputc('\n', stdout);
            fflush(stdout);
            size_t n = st->buf.len;
            if (n + 1 > outcap) {
                n = outcap > 0 ? outcap - 1 : 0;
            }
            if (n > 0 && st->buf.data != NULL) {
                memcpy(out, st->buf.data, n);
            }
            if (outcap > 0) {
                out[n] = '\0';
            }
            le_clear(st);
            return LE_LINE_OK;
        }
        if (ev == LE_EVENT_EOF) {
            render_without_hint(st, prompt, command_line, theme, color);
            fputc('\n', stdout);
            fflush(stdout);
            le_clear(st);
            return LE_LINE_EOF;
        }
        if (ev == LE_EVENT_CANCEL) {
            render_without_hint(st, prompt, command_line, theme, color);
            fputs("^C\n", stdout);
            fflush(stdout);
            le_clear(st);
            return LE_LINE_CANCEL;
        }
    }
}
