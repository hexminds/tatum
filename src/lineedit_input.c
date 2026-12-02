#include "lineedit.h"

#include "compat.h"

#include <stdlib.h>
#include <string.h>

/* lineedit_input.c: 按键解析、括号粘贴与 Windows/POSIX 平台层
 * （TC-271 从 lineedit.c 拆出）。 */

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

int term_cols_now(void) {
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

int term_cols_now(void) {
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
