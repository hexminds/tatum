/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* raw-mode 行编辑器的单测（ADR-0104 / TC-143）。
 *
 * 平台层（`le_term_init` / `le_read_key`）不在覆盖范围内——它需要真终端，
 * 由人工在 Windows Terminal / conhost / xterm 上验证（卡里的证据级验收）。
 * 这里用合成键事件驱动 `le_apply`，再用 `le_render` 把重绘字节流写进
 * tmpfile 后逐字节比对：重绘协议是**本实现的确定契约**，改了就得同步改
 * 这里的期望值。 */

#include "test.h"

#include "lineedit.h"
#include "theme.h"

#include <stdio.h>
#include <string.h>

/* 把一次重绘读进缓冲区。 */
static size_t render(LeState *st, const char *prompt, int command_line,
                     const TatumTheme *t, int color, char *out, size_t cap) {
    FILE  *f = tmpfile();
    size_t n;

    if (!f) {
        out[0] = '\0';
        return 0;
    }
    le_render(f, st, prompt, command_line, t, color);
    rewind(f);
    n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return n;
}

/* 去掉 SGR（`ESC [ 数字/分号 m`），保留光标控制序列。 */
static size_t strip_sgr(const char *in, char *out, size_t cap) {
    size_t o = 0;

    for (size_t i = 0; in[i] != '\0' && o + 1 < cap; i++) {
        if ((unsigned char)in[i] == 0x1B && in[i + 1] == '[') {
            size_t j = i + 2;
            while (in[j] == ';' || (in[j] >= '0' && in[j] <= '9')) {
                j++;
            }
            if (in[j] == 'm') {
                i = j;
                continue;
            }
        }
        out[o++] = in[i];
    }
    out[o] = '\0';
    return o;
}

static LeKey key(LeKeyKind k) {
    LeKey r;
    r.kind = k;
    r.cp = 0;
    return r;
}

static LeKey chr(uint32_t cp) {
    LeKey r;
    r.kind = LE_KEY_CHAR;
    r.cp = cp;
    return r;
}

static void type_text(LeState *st, const char *s) {
    for (size_t i = 0; s[i] != '\0'; i++) {
        le_apply(st, chr((unsigned char)s[i]), NULL);
    }
}

static void text_of(const LeState *st, char *out, size_t cap) {
    size_t n = st->buf.len;
    if (n + 1 > cap) {
        n = cap - 1;
    }
    if (n > 0 && st->buf.data != NULL) {
        memcpy(out, st->buf.data, n);
    }
    out[n] = '\0';
}

/* ------------------------------------------------------------------ */

static void history_basics(void) {
    LeHistory h;
    char      buf[32];

    le_history_init(&h);
    CHECK(le_history_len(&h) == 0);

    le_history_add(&h, "");
    CHECK(le_history_len(&h) == 0);

    le_history_add(&h, "one");
    le_history_add(&h, "two");
    le_history_add(&h, "two"); /* 连续重复不入史 */
    CHECK(le_history_len(&h) == 2);
    CHECK_STR(le_history_get(&h, 0), "two");
    CHECK_STR(le_history_get(&h, 1), "one");
    CHECK(le_history_get(&h, 2) == NULL);
    CHECK(le_history_get(&h, -1) == NULL);

    /* 环形：灌满 + 溢出后仍是最近 100 条。 */
    for (int i = 0; i < 105; i++) {
        snprintf(buf, sizeof buf, "l%d", i);
        le_history_add(&h, buf);
    }
    CHECK(le_history_len(&h) == LE_HISTORY_MAX);
    CHECK_STR(le_history_get(&h, 0), "l104");
    CHECK_STR(le_history_get(&h, 99), "l5");

    le_history_free(&h);
    CHECK(h.count == 0);
}

static void width_table(void) {
    CHECK(le_char_width('a') == 1);
    CHECK(le_char_width(' ') == 1);
    CHECK(le_char_width(0x4E2D) == 2); /* 中 */
    CHECK(le_char_width(0x30A2) == 2); /* ア */
    CHECK(le_char_width(0xAC00) == 2); /* 가 */
    CHECK(le_char_width(0xFF21) == 2); /* Ａ */
    CHECK(le_char_width(0x0301) == 0); /* 组合尖音符 */
    CHECK(le_char_width('\t') == 0);
    CHECK(le_char_width(0x7F) == 0);

    CHECK(le_text_width("abc", 3) == 3);
    CHECK(le_text_width("a\xE4\xB8\xAD", 4) == 3);
    CHECK(le_text_width("", 0) == 0);
    /* 非法 UTF-8 按 1 字节前进（不劈半、不越界）。 */
    CHECK(le_text_width("\xFF", 1) == 1);
}

static void insert_and_move(void) {
    LeState st;
    char    buf[32];

    le_init(&st, sizeof buf);
    type_text(&st, "abc");
    CHECK(st.buf.len == 3);
    CHECK(st.cursor == 3);

    le_apply(&st, key(LE_KEY_LEFT), NULL);
    CHECK(st.cursor == 2);
    le_apply(&st, chr('X'), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "abXc");
    CHECK(st.cursor == 3);

    le_apply(&st, key(LE_KEY_HOME), NULL);
    CHECK(st.cursor == 0);
    le_apply(&st, chr('1'), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "1abXc");

    le_apply(&st, key(LE_KEY_END), NULL);
    CHECK(st.cursor == st.buf.len);
    le_apply(&st, key(LE_KEY_RIGHT), NULL);
    CHECK(st.cursor == st.buf.len); /* 行尾右移不越界 */

    le_free(&st);
}

static void backspace_delete_codepoint(void) {
    LeState st;

    le_init(&st, 64);
    /* 中文 = 3 字节：退格必须整字删，不能劈成半个码点。 */
    le_apply(&st, chr(0x4E2D), NULL);
    le_apply(&st, chr(0x6587), NULL);
    CHECK(st.buf.len == 6);
    le_apply(&st, key(LE_KEY_BACKSPACE), NULL);
    CHECK(st.buf.len == 3);
    CHECK(st.cursor == 3);
    le_apply(&st, key(LE_KEY_HOME), NULL);
    le_apply(&st, key(LE_KEY_DELETE), NULL);
    CHECK(st.buf.len == 0);
    le_apply(&st, key(LE_KEY_BACKSPACE), NULL); /* 空行退格是空操作 */
    CHECK(st.buf.len == 0);
    le_apply(&st, key(LE_KEY_DELETE), NULL);
    CHECK(st.buf.len == 0);
    le_free(&st);
}

static void ctrl_kill_family(void) {
    LeState st;
    char    buf[32];

    le_init(&st, sizeof buf);
    type_text(&st, "a b c");
    le_apply(&st, key(LE_KEY_CTRL_W), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "a b ");
    le_apply(&st, key(LE_KEY_CTRL_U), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "");

    type_text(&st, "abcd");
    le_apply(&st, key(LE_KEY_LEFT), NULL);
    le_apply(&st, key(LE_KEY_LEFT), NULL);
    le_apply(&st, key(LE_KEY_CTRL_K), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "ab");
    CHECK(st.cursor == 2);

    /* Ctrl-W 先跳过行尾空白，再删掉一个词。 */
    type_text(&st, " xy  ");
    le_apply(&st, key(LE_KEY_CTRL_W), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "ab ");
    le_free(&st);
}

static void submit_and_eof(void) {
    LeState st;

    le_init(&st, 16);
    CHECK(le_apply(&st, key(LE_KEY_ENTER), NULL) == LE_EVENT_SUBMIT);

    /* 空行 Ctrl-D = EOF；非空 Ctrl-D = 删光标处的字。 */
    CHECK(le_apply(&st, key(LE_KEY_CTRL_D), NULL) == LE_EVENT_EOF);
    le_apply(&st, chr('a'), NULL);
    le_apply(&st, chr('b'), NULL);
    le_apply(&st, key(LE_KEY_HOME), NULL);
    CHECK(le_apply(&st, key(LE_KEY_CTRL_D), NULL) == LE_EVENT_NEXT);
    CHECK(st.buf.len == 1);
    CHECK(st.cursor == 0);

    CHECK(le_apply(&st, key(LE_KEY_CTRL_C), NULL) == LE_EVENT_CANCEL);
    CHECK(le_apply(&st, key(LE_KEY_CTRL_L), NULL) == LE_EVENT_NEXT);
    CHECK(st.full_redraw);
    le_free(&st);
}

static void history_navigation(void) {
    LeState   st;
    LeHistory h;
    char      buf[32];

    le_history_init(&h);
    le_history_add(&h, "one");
    le_history_add(&h, "two");

    le_init(&st, sizeof buf);
    type_text(&st, "draft");

    le_apply(&st, key(LE_KEY_UP), &h);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "two");
    CHECK(st.cursor == 3);

    le_apply(&st, key(LE_KEY_UP), &h);
    CHECK_STR(st.buf.data, "one");
    le_apply(&st, key(LE_KEY_UP), &h); /* 到顶不越界 */
    CHECK_STR(st.buf.data, "one");

    le_apply(&st, key(LE_KEY_DOWN), &h);
    CHECK_STR(st.buf.data, "two");
    le_apply(&st, key(LE_KEY_DOWN), &h); /* 回到草稿 */
    CHECK_STR(st.buf.data, "draft");
    le_apply(&st, key(LE_KEY_DOWN), &h); /* 已在草稿：空操作 */
    CHECK_STR(st.buf.data, "draft");

    /* 空历史时上下翻是空操作。 */
    LeHistory empty;
    le_history_init(&empty);
    le_apply(&st, key(LE_KEY_END), NULL);
    le_apply(&st, key(LE_KEY_CTRL_U), NULL);
    CHECK(st.buf.len == 0);
    le_apply(&st, key(LE_KEY_DOWN), NULL); /* 空历史：仍是空操作 */
    CHECK(st.buf.len == 0);

    le_free(&st);
    le_history_free(&h);
    le_history_free(&empty);
}

static void truncation_is_reported(void) {
    LeState st;

    le_init(&st, 4); /* 最多 3 字节：与 `fgets(buf, 4)` 同口径 */
    type_text(&st, "abcd");
    CHECK(st.buf.len == 3);
    CHECK(st.truncated);
    CHECK(le_take_truncated(&st));
    CHECK(!le_take_truncated(&st));
    le_free(&st);
}

static void control_chars_become_spaces(void) {
    LeState st;

    le_init(&st, 32);
    /* 粘贴进来的换行/制表按空格插入，不能把一次粘贴拆成多次提交。 */
    le_apply(&st, chr('\n'), NULL);
    le_apply(&st, chr('\t'), NULL);
    le_apply(&st, chr(0x7F), NULL);
    CHECK(st.buf.len == 3);
    CHECK_STR(st.buf.data, "   ");
    le_free(&st);
}

/* Tab 展开成「下一个制表位」（ADR-0103 §7）：按显示列算，不按字节算。 */
static void tab_advances_to_next_stop(void) {
    LeState st;
    char    buf[64];

    le_init(&st, 64);
    CHECK_I64(st.tab_width, 4); /* 默认 4 列 */
    le_apply(&st, key(LE_KEY_TAB), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "    "); /* 行首落满一格 */

    /* 行中按列对齐：第 2 列补 2 格。 */
    le_clear(&st);
    type_text(&st, "ab");
    le_apply(&st, key(LE_KEY_TAB), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "ab  ");

    /* 正好停在制表位上：再走完整一格。 */
    le_apply(&st, key(LE_KEY_TAB), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "ab      ");

    /* 宽字符占 2 列：`中` 之后补 2 格，不是 3 格（字节数会算错）。 */
    le_clear(&st);
    le_apply(&st, chr(0x4E2D), NULL);
    le_apply(&st, key(LE_KEY_TAB), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "中  ");

    /* 主题文件的 `"tab": 8` 经 `le_set_tab_width` 进来。 */
    le_clear(&st);
    le_set_tab_width(&st, 8);
    le_apply(&st, key(LE_KEY_TAB), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "        ");

    /* 越界钳到 1..16；<=0 回默认值。 */
    le_set_tab_width(&st, 0);
    CHECK_I64(st.tab_width, 4);
    le_set_tab_width(&st, -3);
    CHECK_I64(st.tab_width, 4);
    le_set_tab_width(&st, 99);
    CHECK_I64(st.tab_width, 16);
    le_free(&st);

    /* 撞到插入上限就停，并置「截断」（与其它插入一致）。 */
    le_init(&st, 5); /* 最多 4 字节 */
    le_set_tab_width(&st, 8);
    le_apply(&st, key(LE_KEY_TAB), NULL);
    CHECK(st.buf.len == 4);
    CHECK(le_take_truncated(&st));
    le_free(&st);
}

static void render_plain_single_row(void) {
    LeState      st;
    char         out[256];
    TatumTheme   th;

    theme_defaults(&th);
    le_init(&st, 32);
    le_set_term_cols(&st, 80);
    type_text(&st, "abc");

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- abc\x1b[K\r\x1b[5C");
    CHECK(st.rows == 1);
    CHECK(st.cur_row == 0);
    CHECK(st.cur_col == 5);

    /* 光标在行中：只在最后一处 `ESC[<n>C` 上不同。 */
    le_apply(&st, key(LE_KEY_HOME), NULL);
    le_apply(&st, key(LE_KEY_RIGHT), NULL);
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- abc\x1b[K\r\x1b[3C");
    CHECK(st.cur_col == 3);

    /* 空行：提示符 + 擦除 + 回到第 2 列。 */
    le_apply(&st, key(LE_KEY_END), NULL);
    le_apply(&st, key(LE_KEY_CTRL_U), NULL);
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- \x1b[K\r\x1b[2C");

    le_free(&st);
}

static void render_wraps_at_terminal_width(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 10);
    type_text(&st, "abcdefgh"); /* 2 列提示符 + 8 列 = 正好 10 */

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    /* 填满一行时补一个真换行，光标落到下一行行首。 */
    CHECK_STR(out, "\r- abcdefgh\x1b[K\r\n\x1b[K\r");
    CHECK(st.rows == 2);
    CHECK(st.cur_row == 1);
    CHECK(st.cur_col == 0);

    le_free(&st);
}

static void render_wraps_wide_chars_whole(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 6);
    /* 2 列提示符 + 三个 2 列汉字：第三个整字换行，不在列边界劈开。 */
    le_apply(&st, chr(0x4E2D), NULL);
    le_apply(&st, chr(0x6587), NULL);
    le_apply(&st, chr(0x5B57), NULL);

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- \xE4\xB8\xAD\xE6\x96\x87\x1b[K\r\n"
                   "\xE5\xAD\x97\x1b[K\r\x1b[2C");
    CHECK(st.rows == 2);
    CHECK(st.cur_row == 1);
    CHECK(st.cur_col == 2);

    le_free(&st);
}

static void render_moves_up_by_previous_rows(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 10);
    type_text(&st, "abcdefgh");

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK(st.cur_row == 1);
    /* 第二次重绘先从当前行上移 1 行回到本次渲染的起点。 */
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK(out[0] == '\r' || (unsigned char)out[0] == 0x1B);
    CHECK_STR(out, "\x1b[1A\r\x1b[K\r\n\x1b[K\x1b[1A\r"
                   "- abcdefgh\x1b[K\r\n\x1b[K\r");

    le_free(&st);
}

static void render_clears_stale_rows_when_shorter(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 10);
    type_text(&st, "abcdefgh"); /* 2 列提示符 + 8 列 = 正好 2 行 */
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK(st.rows == 2);
    CHECK(st.cur_row == 1);

    le_apply(&st, key(LE_KEY_CTRL_U), NULL);
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    /* 旧画面的两行先按 ESC[K 清除，再画新内容。 */
    CHECK_STR(out, "\x1b[1A\r\x1b[K\r\n\x1b[K\x1b[1A\r- \x1b[K\r\x1b[2C");
    CHECK(st.rows == 1);
    CHECK(st.cur_row == 0);
    CHECK(st.cur_col == 2);

    /* 单行 → 单行不走清行序列，既有字节流保持不变。 */
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- \x1b[K\r\x1b[2C");

    le_free(&st);
}

static void render_full_redraw_clears_screen(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 32);
    le_set_term_cols(&st, 80);
    type_text(&st, "nop");
    le_apply(&st, key(LE_KEY_CTRL_L), NULL);

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\x1b[2J\x1b[H\r- nop\x1b[K\r\x1b[5C");
    CHECK(!st.full_redraw);

    le_free(&st);
}

static void render_colors_the_line(void) {
    LeState    st;
    char       out[1024];
    char       plain[1024];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    type_text(&st, "mov ax, 1");

    render(&st, "- ", 0, &th, 1, out, sizeof out);
    CHECK(strstr(out, "\x1b[1;94m") != NULL); /* 助记符默认样式 "1;94" */
    CHECK(strstr(out, "\x1b[36m") != NULL);   /* 寄存器默认样式 "36" */
    strip_sgr(out, plain, sizeof plain);
    CHECK_STR(plain, "\r- mov ax, 1\x1b[K\r\x1b[11C");

    /* 关闭着色：字节流里没有任何 SGR（光标控制序列仍在，它们不是颜色）。 */
    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK(strstr(out, "\x1b[1;94m") == NULL);
    CHECK(strstr(out, "\x1b[36m") == NULL);
    CHECK_STR(out, "\r- mov ax, 1\x1b[K\r\x1b[11C");

    le_free(&st);
}

static void render_colors_command_word(void) {
    LeState    st;
    char       out[1024];
    char       plain[1024];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    type_text(&st, "d 100");

    render(&st, "- ", 1, &th, 1, out, sizeof out);
    CHECK(strstr(out, "\x1b[1;36m") != NULL); /* command 角色默认样式 */
    strip_sgr(out, plain, sizeof plain);
    CHECK_STR(plain, "\r- d 100\x1b[K\r\x1b[7C");

    le_free(&st);
}

static void render_plain_when_color_off_on_wrap(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 10);
    type_text(&st, "mov ax,bx"); /* 9 列 + 2 列提示符 = 11 > 10 */

    render(&st, "- ", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r- mov ax,b\x1b[K\r\nx\x1b[K\r\x1b[1C");
    CHECK(st.rows == 2);

    le_free(&st);
}

/* ---- 共享字节流解析器（ADR-0108 / TC-152） ---- */

typedef struct {
    const unsigned char *data;
    size_t len;
    size_t pos;
} ByteStream;

static int stream_reader(void *ctx, unsigned char *out) {
    ByteStream *s = (ByteStream *)ctx;
    if (s->pos >= s->len) {
        return 0;
    }
    *out = s->data[s->pos++];
    return 1;
}

static LeKey next_stream_key(ByteStream *s) {
    LeKey k;
    k.kind = LE_KEY_UNKNOWN;
    k.cp = 0;
    CHECK(le_read_key_stream(&k, stream_reader, s) == 1);
    return k;
}

static void expect_key(ByteStream *s, LeKeyKind kind, uint32_t cp) {
    LeKey k = next_stream_key(s);
    CHECK(k.kind == kind);
    if (kind == LE_KEY_CHAR) {
        CHECK_I64(k.cp, cp);
    }
}

static void stream_bracketed_paste_keeps_lines(void) {
    static const unsigned char in[] =
        "\x1b[200~db 1\r\ndb 2\x1b[201~\r";
    ByteStream s = { in, sizeof in - 1, 0 };
    LeKey      k;

    le_input_reset();
    expect_key(&s, LE_KEY_CHAR, 'd');
    expect_key(&s, LE_KEY_CHAR, 'b');
    expect_key(&s, LE_KEY_CHAR, ' ');
    expect_key(&s, LE_KEY_CHAR, '1');
    /* 粘贴内的 CR/LF 是行边界（ADR-0109），由编辑器切行，不再落成空格。 */
    expect_key(&s, LE_KEY_PASTE_LINE, 0);
    expect_key(&s, LE_KEY_CHAR, 'd');
    expect_key(&s, LE_KEY_CHAR, 'b');
    expect_key(&s, LE_KEY_CHAR, ' ');
    expect_key(&s, LE_KEY_CHAR, '2');
    expect_key(&s, LE_KEY_PASTE_END, 0);
    /* 退出粘贴后，同一个 CR 恢复成 ENTER。 */
    expect_key(&s, LE_KEY_ENTER, 0);
    CHECK(le_read_key_stream(&k, stream_reader, &s) == 0);
}

static void stream_paste_line_boundaries(void) {
    /* `\r\n` 合并成一个边界；`\n\r` 同理；`\r\r` 是两个边界。 */
    static const unsigned char in[] =
        "\x1b[200~a\r\nb\n\rc\r\rd\x1b[201~";
    ByteStream s = { in, sizeof in - 1, 0 };
    LeKey      k;

    le_input_reset();
    expect_key(&s, LE_KEY_CHAR, 'a');
    expect_key(&s, LE_KEY_PASTE_LINE, 0);
    expect_key(&s, LE_KEY_CHAR, 'b');
    expect_key(&s, LE_KEY_PASTE_LINE, 0);
    expect_key(&s, LE_KEY_CHAR, 'c');
    expect_key(&s, LE_KEY_PASTE_LINE, 0);
    expect_key(&s, LE_KEY_PASTE_LINE, 0);
    expect_key(&s, LE_KEY_CHAR, 'd');
    expect_key(&s, LE_KEY_PASTE_END, 0);
    CHECK(le_read_key_stream(&k, stream_reader, &s) == 0);
}

/* ---- 待提交队列（ADR-0109 / TC-153） ---- */

static void paste_queue_and_prefill(void) {
    LeState st;
    char    buf[32];

    le_init(&st, 64);
    type_text(&st, "mov ax, 1");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "mov bx, 2");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "add ax, bx");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);

    /* 粘贴结束时缓冲显示第一行，其余按原序排队。 */
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "mov ax, 1");
    CHECK(st.cursor == st.buf.len);
    CHECK(le_pending_count(&st) == 2);

    /* 提交第一行；队列不动，下一次读行入口预填第二行。 */
    CHECK(le_apply(&st, key(LE_KEY_ENTER), NULL) == LE_EVENT_SUBMIT);
    le_clear(&st);
    CHECK(le_pending_count(&st) == 2);
    CHECK(le_pending_prefill(&st));
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "mov bx, 2");
    CHECK(st.cursor == st.buf.len);
    CHECK(le_pending_count(&st) == 1);

    /* 缓冲非空时不预填（预填只在行首发生）。 */
    CHECK(!le_pending_prefill(&st));
    CHECK(le_pending_count(&st) == 1);

    le_clear(&st);
    CHECK(le_pending_prefill(&st));
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "add ax, bx");
    CHECK(le_pending_count(&st) == 0);
    CHECK(!le_pending_prefill(&st));

    le_free(&st);
}

static void paste_drops_blank_lines(void) {
    /* `A` 模式里空行是「退出汇编」，粘贴带的空行不能变成一次空提交。 */
    LeState st;
    char    buf[32];

    le_init(&st, 64);
    type_text(&st, "a");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL); /* 空行 */
    type_text(&st, "b");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);

    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "a");
    CHECK(le_pending_count(&st) == 1);

    le_clear(&st);
    CHECK(le_pending_prefill(&st));
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "b");

    le_free(&st);
}

static void paste_queue_cap_drops_rest_keeps_order(void) {
    LeState    st;
    char       buf[32];
    char       out[256];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    for (int i = 0; i < LE_PEND_MAX; i++) {
        type_text(&st, "x");
        le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    }
    CHECK(le_pending_count(&st) == LE_PEND_MAX);
    CHECK(st.pend_total == LE_PEND_MAX);
    CHECK(le_pending_take_dropped(&st) == 0);

    /* 队满：这一行**整行丢弃**，不再退回「落空格合并」（ADR-0111 D1、
     * BUG-030——旧行为把后半截连成一行、还抢在已排队的行前面提交）。 */
    type_text(&st, "y");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "");
    CHECK(le_pending_count(&st) == LE_PEND_MAX);

    /* 饱和之后每一行都丢，缓冲区保持为空。 */
    type_text(&st, "z");
    type_text(&st, "w");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "");
    CHECK(le_pending_take_dropped(&st) == 2);
    CHECK(le_pending_take_dropped(&st) == 0); /* 读后清零 */

    /* `PASTE_END` 一律回填队首（D2）：用户眼前是第 1 行，不是合并出来的
     * 尾段；提交顺序与粘贴顺序一致。 */
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);
    text_of(&st, buf, sizeof buf);
    CHECK_STR(buf, "x");
    CHECK(st.pend_shown == 1);
    CHECK(st.pend_total == LE_PEND_MAX);
    CHECK(le_pending_count(&st) == LE_PEND_MAX - 1);

    /* 提示分母停在 256，序号从 1 起：`1/256 ` 占 6 列，光标落在第 8 列。 */
    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r1/256 x\x1b[K\r\x1b[7C");

    le_free(&st);
}

static void paste_queue_dropped_cleared_by_cancel(void) {
    LeState st;

    le_init(&st, 64);
    for (int i = 0; i < LE_PEND_MAX; i++) {
        type_text(&st, "x");
        le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    }
    type_text(&st, "y");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    CHECK(le_apply(&st, key(LE_KEY_CTRL_C), NULL) == LE_EVENT_CANCEL);
    CHECK(le_pending_take_dropped(&st) == 0); /* D4：取消不再报丢弃 */
    CHECK(le_pending_count(&st) == 0);

    /* EOF 出口同理。 */
    for (int i = 0; i < LE_PEND_MAX; i++) {
        type_text(&st, "x");
        le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    }
    type_text(&st, "y");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    CHECK(le_apply(&st, key(LE_KEY_EOF), NULL) == LE_EVENT_EOF);
    CHECK(le_pending_take_dropped(&st) == 0);

    le_free(&st);
}

static void cancel_and_eof_flush_queue(void) {
    LeState st;

    le_init(&st, 64);
    type_text(&st, "a");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "b");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);
    CHECK(le_pending_count(&st) == 1);
    CHECK(le_apply(&st, key(LE_KEY_CTRL_C), NULL) == LE_EVENT_CANCEL);
    CHECK(le_pending_count(&st) == 0);

    le_clear(&st);
    type_text(&st, "a");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "b");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);
    CHECK(le_pending_count(&st) == 1);
    le_clear(&st); /* 模拟提交第一行 */
    CHECK(le_apply(&st, key(LE_KEY_EOF), NULL) == LE_EVENT_EOF);
    CHECK(le_pending_count(&st) == 0);

    le_free(&st);
}

/* ---- 行首位置提示（ADR-0110 / TC-154） ---- */

static void render_hint_counts_and_clears(void) {
    LeState    st;
    char       out[256];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    type_text(&st, "aa");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "bb");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "cc");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);

    /* 第一行：`1/3 ` 占 4 列，光标落在内容末尾的第 6 列。 */
    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r1/3 aa\x1b[K\r\x1b[6C");

    /* 提交第一行 → 预填第二行，序号推进。 */
    CHECK(le_apply(&st, key(LE_KEY_ENTER), NULL) == LE_EVENT_SUBMIT);
    le_clear(&st);
    CHECK(le_pending_prefill(&st));
    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r2/3 bb\x1b[K\r\x1b[6C");

    le_clear(&st);
    CHECK(le_pending_prefill(&st));
    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r3/3 cc\x1b[K\r\x1b[6C");

    /* 最后一行提交后队列耗尽，提示随之消失。 */
    le_clear(&st);
    CHECK(!le_pending_prefill(&st));
    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r\x1b[K\r");
    CHECK(st.pend_total == 0);
    CHECK(st.pend_shown == 0);

    le_free(&st);
}

static void render_hint_absent_for_single_line(void) {
    LeState    st;
    char       out[256];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);

    /* 单行 + 结尾换行：切出 1 行入队又立刻回填，总数仍是 1——不显示 1/1。 */
    type_text(&st, "aa");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);
    CHECK(st.pend_total == 1);
    CHECK(st.pend_shown == 1);

    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\raa\x1b[K\r\x1b[2C");

    le_free(&st);
}

static void render_hint_absent_for_manual_input(void) {
    LeState    st;
    char       out[256];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    type_text(&st, "one");

    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\rone\x1b[K\r\x1b[3C");

    le_free(&st);
}

static void render_hint_absent_after_history_recall(void) {
    LeState    st;
    char       out[256];
    TatumTheme th;
    LeHistory  h;

    theme_defaults(&th);
    le_history_init(&h);
    le_history_add(&h, "one");

    le_init(&st, 64);
    le_set_term_cols(&st, 80);
    le_apply(&st, key(LE_KEY_UP), &h);

    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\rone\x1b[K\r\x1b[3C");
    CHECK(st.pend_total == 0);

    le_history_free(&h);
    le_free(&st);
}

static void render_hint_counts_toward_wrap(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 10);
    /* 4 列提示 + 6 列内容 = 正好 10：提示计入列宽，所以这里就折行了。 */
    type_text(&st, "abcdef");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "bb");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "cc");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);

    render(&st, "", 0, &th, 0, out, sizeof out);
    CHECK_STR(out, "\r1/3 abcdef\x1b[K\r\n\x1b[K\r");
    CHECK(st.rows == 2);
    CHECK(st.cur_row == 1);
    CHECK(st.cur_col == 0);

    le_free(&st);
}

static void render_hint_narrow_term_falls_back(void) {
    LeState    st;
    char       out[512];
    TatumTheme th;

    theme_defaults(&th);
    le_init(&st, 64);
    le_set_term_cols(&st, 12);
    type_text(&st, "aa");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "bb");
    le_apply(&st, key(LE_KEY_PASTE_LINE), NULL);
    type_text(&st, "cc");
    le_apply(&st, key(LE_KEY_PASTE_END), NULL);

    /* prompt 10 列 + 提示 4 列已超 12 列：不显示提示，且渲染必须正常返回。 */
    render(&st, "0123456789", 0, &th, 0, out, sizeof out);
    CHECK(strstr(out, "1/3") == NULL);
    CHECK(st.pend_total == 3);

    le_free(&st);
}

static void stream_esc_utf8_and_ctrl_shared(void) {
    static const unsigned char in[] =
        "\x1b[A\x1b[H\x1b[3~\xe4\xb8\xad\x01";
    ByteStream s = { in, sizeof in - 1, 0 };
    LeKey      k;

    le_input_reset();
    expect_key(&s, LE_KEY_UP, 0);
    expect_key(&s, LE_KEY_HOME, 0);
    expect_key(&s, LE_KEY_DELETE, 0);
    expect_key(&s, LE_KEY_CHAR, 0x4E2D); /* 中 */
    expect_key(&s, LE_KEY_CTRL_A, 0);
    CHECK(le_read_key_stream(&k, stream_reader, &s) == 0);
}

static void stream_utf8_two_three_four_bytes(void) {
    /* é = C3 A9、中 = E4 B8 AD、😀 = F0 9F 98 80：三档宽度都要还原成原码点
     * （BUG-029：旧实现每个码点都多移了 6 位）。 */
    static const unsigned char in[] = "\xc3\xa9\xe4\xb8\xad\xf0\x9f\x98\x80";
    ByteStream s = { in, sizeof in - 1, 0 };
    LeKey      k;

    le_input_reset();
    expect_key(&s, LE_KEY_CHAR, 0xE9);
    expect_key(&s, LE_KEY_CHAR, 0x4E2D);
    expect_key(&s, LE_KEY_CHAR, 0x1F600);
    CHECK(le_read_key_stream(&k, stream_reader, &s) == 0);
}

static void run_tests(void) {
    history_basics();
    width_table();
    insert_and_move();
    backspace_delete_codepoint();
    ctrl_kill_family();
    submit_and_eof();
    history_navigation();
    truncation_is_reported();
    control_chars_become_spaces();
    tab_advances_to_next_stop();
    render_plain_single_row();
    render_wraps_at_terminal_width();
    render_wraps_wide_chars_whole();
    render_moves_up_by_previous_rows();
    render_clears_stale_rows_when_shorter();
    render_full_redraw_clears_screen();
    render_colors_the_line();
    render_colors_command_word();
    render_plain_when_color_off_on_wrap();
    stream_bracketed_paste_keeps_lines();
    stream_paste_line_boundaries();
    stream_esc_utf8_and_ctrl_shared();
    stream_utf8_two_three_four_bytes();
    paste_queue_and_prefill();
    paste_drops_blank_lines();
    paste_queue_cap_drops_rest_keeps_order();
    paste_queue_dropped_cleared_by_cancel();
    cancel_and_eof_flush_queue();
    render_hint_counts_and_clears();
    render_hint_absent_for_single_line();
    render_hint_absent_for_manual_input();
    render_hint_absent_after_history_recall();
    render_hint_counts_toward_wrap();
    render_hint_narrow_term_falls_back();
}

TEST_MAIN()
