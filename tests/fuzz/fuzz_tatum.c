/* 覆盖率引导 fuzz 的进程内入口（ADR-0105 / TC-145）。
 *
 * 三条路径按首字节分派，比例沿用 ADR-0055 D8 的「汇编 2/3、反汇编 1/3」：
 *   data[0] % 3 == 0   asm  全前端（宏展开 + 汇编），走公共 tatum_run_stream()
 *   data[0] % 3 == 1   lang 前端（只汇编），同样走公共入口，输出选 emit_asm
 *   data[0] % 3 == 2   反汇编：逐条 lang_disasm_one()，每行渲染进 tmpfile
 *
 * 输出不落用户可见路径：汇编侧写系统临时目录下的固定文件名（按 pid 区分），
 * 反汇编侧写 tmpfile()。诊断走只计数的 sink——默认 sink 会把每条诊断刷到
 * stderr，那是 fuzz 循环里最大的 I/O 开销。
 *
 * 本文件只在 TATUM_FUZZ=ON 的 clang-cl 树里编译（tests/CMakeLists.txt），
 * 默认 MSVC 树与 CI 都看不到它。发现崩溃不在这里修：产物进
 * temp/fuzz-failures/，另开 BUG 卡（ADR-0105 D8）。
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#define FUZZ_GETPID() ((long)_getpid())
#define FUZZ_PATH_SEP '\\'
#else
#include <unistd.h>
#define FUZZ_GETPID() ((long)getpid())
#define FUZZ_PATH_SEP '/'
#endif

#include "lang_disasm.h"
#include "tatum/tatum.h"

/* 输入上界与错误上限：前者防单轮成本失控，后者防错误风暴。
 * 深度/宏递归/读缓冲一律用内置默认——它们才是防炸的关键（ADR-0105 D4）。 */
#define FUZZ_MAX_INPUT  65536
#define FUZZ_MAX_ERRORS 8

/* 反汇编一次最多解这么多条，避免 64 KB 全 0x90 把单轮拖成秒级。 */
#define FUZZ_MAX_INSNS 4096

static long g_errors;      /* ERROR 级诊断计数（契约判据用） */
static long g_diags;       /* 全部级别，仅统计用，不参与判定 */

static char g_out_path[1024];
static FILE *g_disasm_out;

/* 只计数、不落盘的诊断 sink。 */
static void count_sink(void *user, int level, const char *code, const char *file,
                       int line, int col, const char *message) {
    (void)user;
    (void)code;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    ++g_diags;
    if (level == TATUM_DIAG_ERROR) {
        ++g_errors;
    }
}

/* 汇编侧的输出路径：系统临时目录 + pid，进程退出时删掉。 */
static void cleanup_out(void) {
    if (g_out_path[0] != '\0') {
        remove(g_out_path);
    }
}

static const char *out_path(void) {
    if (g_out_path[0] != '\0') {
        return g_out_path;
    }
    const char *dir = getenv("TEMP");
    if (dir == NULL || dir[0] == '\0') {
        dir = getenv("TMP");
    }
    if (dir == NULL || dir[0] == '\0') {
        dir = ".";
    }
    snprintf(g_out_path, sizeof g_out_path, "%s%ctatum-fuzz-%ld.bin", dir,
             FUZZ_PATH_SEP, FUZZ_GETPID());
    atexit(cleanup_out);
    return g_out_path;
}

/* 汇编/语言前端：喂 tmpfile，看返回值与诊断计数是否自洽。 */
static void fuzz_front(const uint8_t *data, size_t size, int frontend) {
    FILE *in = tmpfile();
    if (in == NULL) {
        return;
    }
    if (size > 0 && fwrite(data, 1, size, in) != size) {
        fclose(in);
        return;
    }
    rewind(in);

    TatumOptions opt;
    memset(&opt, 0, sizeof opt);
    opt.frontend = frontend;
    opt.max_errors = FUZZ_MAX_ERRORS;
    opt.diag_sink = count_sink;
    /* lang 前端默认汇编成 flat bin；asm 前端的输出由 frontend 决定，
     * 不设 emit_asm（它是 lang 专用开关）。 */
    opt.format = TATUM_FORMAT_BIN;

    long before = g_errors;
    int rc = tatum_run_stream(in, "<fuzz>", out_path(), &opt);
    fclose(in);

    /* 契约（tatum.h）：ERROR 出现即令 tatum_run_* 返回非 0。反过来不成立
     * ——致命错误（OOM）也会返回非 0 而没有 ERROR 诊断，所以只查这一向。 */
    if (rc == 0 && g_errors != before) {
        abort();
    }
}

/* 反汇编：逐条解码 + 渲染，直到字节取尽或撞上条数上限。 */
static void fuzz_disasm(const uint8_t *data, size_t size) {
    static const int bits_table[3] = {16, 32, 64};
    if (size < 2) {
        return;
    }
    if (g_disasm_out == NULL) {
        g_disasm_out = tmpfile();
        if (g_disasm_out == NULL) {
            return;
        }
    }

    int bits = bits_table[data[0] % 3];
    size_t off = 1;
    int count = 0;
    int digits = lang_disasm_addr_digits(bits);
    uint64_t addr = 0x1000;

    while (off < size && count < FUZZ_MAX_INSNS) {
        LangDisasmInsn ins;
        int n = lang_disasm_one(data + off, size - off, bits, addr, &ins);
        if (n <= 0) {
            break; /* 认不出的字节序列：解码器自己决定停在哪儿 */
        }
        lang_disasm_print_row(g_disasm_out, digits, addr, data + off, n, &ins);
        off += (size_t)n;
        addr += (uint64_t)n;
        ++count;
    }
    rewind(g_disasm_out);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0 || size > FUZZ_MAX_INPUT) {
        return 0;
    }
    switch (data[0] % 3) {
    case 0:
        fuzz_front(data + 1, size - 1, TATUM_FRONTEND_ASM);
        break;
    case 1:
        fuzz_front(data + 1, size - 1, TATUM_FRONTEND_LANG);
        break;
    default:
        fuzz_disasm(data, size);
        break;
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 结构化变异（ADR-0107 / TC-148）
 *
 * libFuzzer 的默认变异是字节级的，汇编源码大多死在第一行。这里按行与空白
 * 切 token，做「结构保持」的 token 级变异，让输入更容易穿过词法/宏/展开链。
 *
 * 纪律：
 *   - 首字节是 ADR-0105 D2 的出口选择器，变异只动 data[1..]，比例不变；
 *   - 反汇编出口要求任意字节，不切 token，整段交回 LLVMFuzzerMutate；
 *   - 所有随机决策由 libFuzzer 传入的 Seed 驱动（同 seed 必得同序列）；
 *   - token 数不足或结构解析失败时退回默认变异，不让覆盖率塌掉；
 *   - 固定栈数组，热路径零分配。
 * ------------------------------------------------------------------------- */

/* 兜底变异不调用 libFuzzer 导出的 LLVMFuzzerMutate：本机 clang-cl 链接时
 * 那个符号会把 sanitizer 的符号化对象拉进来，连带请求在本机链不上的
 * clang_rt.ubsan_standalone（ADR-0107 §8）。自带一个等价的字节级变异即可。 */

#define FUZZ_MAX_TOKENS 512

typedef struct {
    const uint8_t *p;
    size_t         n; /* 0 = 已被删除 */
} FuzzTok;

static unsigned fuzz_lcg(unsigned *state) {
    *state = *state * 1103515245u + 12345u;
    return (*state >> 16) & 0x7fffu;
}

static int fuzz_is_newline(uint8_t c) {
    return c == '\n' || c == '\r';
}

static int fuzz_is_space(uint8_t c) {
    return c == ' ' || c == '\t' || c == '\0';
}

/* 按换行与空白切分；换行单独成 token（保留行结构），空白不进 token。 */
static size_t fuzz_split(const uint8_t *p, size_t n, FuzzTok *v, size_t cap) {
    size_t k = 0;
    size_t i = 0;
    while (i < n && k < cap) {
        if (fuzz_is_newline(p[i])) {
            v[k].p = p + i;
            v[k].n = 1;
            k++;
            i++;
            continue;
        }
        if (fuzz_is_space(p[i])) {
            i++;
            continue;
        }
        size_t j = i;
        while (j < n && !fuzz_is_newline(p[j]) && !fuzz_is_space(p[j])) {
            j++;
        }
        v[k].p = p + i;
        v[k].n = j - i;
        k++;
        i = j;
    }
    return k;
}

/* 重组：词之间落一个空格，换行原样输出，已删除的 token 跳过。 */
static size_t fuzz_emit(uint8_t *out, size_t cap, const FuzzTok *v, size_t n) {
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (v[i].n == 0) {
            continue;
        }
        int nl = v[i].n == 1 && fuzz_is_newline(v[i].p[0]);
        if (!nl && w > 0 && !fuzz_is_newline(out[w - 1]) && w < cap) {
            out[w++] = ' ';
        }
        if (w + v[i].n > cap) {
            break;
        }
        memcpy(out + w, v[i].p, v[i].n);
        w += v[i].n;
    }
    return w;
}

/* 字节级兜底变异：翻转 / 替换 / 插入 / 删除，够用且零外部符号依赖。 */
static size_t fuzz_byte_mutate(uint8_t *p, size_t n, size_t cap, unsigned *s) {
    if (n == 0) {
        if (cap == 0) {
            return 0;
        }
        p[0] = (uint8_t)fuzz_lcg(s);
        return 1;
    }
    switch (fuzz_lcg(s) % 4) {
    case 0: { /* 翻转一位 */
        size_t i = fuzz_lcg(s) % n;
        p[i] ^= (uint8_t)(1u << (fuzz_lcg(s) % 8));
        return n;
    }
    case 1: { /* 替换一个字节 */
        size_t i = fuzz_lcg(s) % n;
        p[i] = (uint8_t)fuzz_lcg(s);
        return n;
    }
    case 2: { /* 插入一个字节 */
        if (n >= cap) {
            return n;
        }
        size_t i = fuzz_lcg(s) % n;
        memmove(p + i + 1, p + i, n - i);
        p[i] = (uint8_t)fuzz_lcg(s);
        return n + 1;
    }
    default: { /* 删除一个字节 */
        size_t i = fuzz_lcg(s) % n;
        memmove(p + i, p + i + 1, n - i - 1);
        return n - 1;
    }
    }
}

/* 兜底：只变异 body，出口选择器原样写回。 */
static size_t fuzz_mutate_body(uint8_t *data, size_t size, size_t max_size,
                               unsigned seed) {
    unsigned s = seed ? seed : 1u;
    size_t   n = fuzz_byte_mutate(data + 1, size - 1, max_size - 1, &s);
    return n + 1;
}

size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size, size_t max_size,
                               unsigned int seed) {
    if (size == 0 || max_size < 2) {
        unsigned s = seed ? seed : 1u;
        return fuzz_byte_mutate(data, size, max_size, &s);
    }
    const uint8_t selector = data[0];
    /* 反汇编出口要的是任意字节，按词切分对它没有意义。 */
    if (selector % 3 == 2 || size <= 2) {
        return fuzz_mutate_body(data, size, max_size, seed);
    }

    FuzzTok  tok[FUZZ_MAX_TOKENS];
    size_t   words[FUZZ_MAX_TOKENS];
    size_t   n = fuzz_split(data + 1, size - 1, tok, FUZZ_MAX_TOKENS);
    size_t   nw = 0;
    for (size_t i = 0; i < n; i++) {
        if (!(tok[i].n == 1 && fuzz_is_newline(tok[i].p[0]))) {
            words[nw++] = i;
        }
    }
    if (nw < 1 || n >= FUZZ_MAX_TOKENS) {
        return fuzz_mutate_body(data, size, max_size, seed);
    }

    unsigned s = seed ? seed : 1u;
    /* 先复制一份 body：变异器允许原地写，但 token 指向 data 内部，
     * 边读边写会踩到还没被处理过的 token。 */
    uint8_t  body[FUZZ_MAX_INPUT];
    size_t   body_n = size - 1 < sizeof body ? size - 1 : sizeof body;
    memcpy(body, data + 1, body_n);
    FuzzTok  local[FUZZ_MAX_TOKENS];
    for (size_t i = 0; i < n; i++) {
        local[i].p = body + (size_t)(tok[i].p - (data + 1));
        local[i].n = tok[i].n;
    }

    size_t a = words[fuzz_lcg(&s) % nw];
    switch (fuzz_lcg(&s) % 4) {
    case 0: /* 替换：拿另一个词覆盖它 */
        local[a] = local[words[fuzz_lcg(&s) % nw]];
        break;
    case 1: /* 删除：清掉一个词，换行结构不变 */
        local[a].n = 0;
        break;
    case 2: /* 插入：把某个词复制到另一个位置之后 */
        if (n + 1 < FUZZ_MAX_TOKENS) {
            FuzzTok src = local[words[fuzz_lcg(&s) % nw]];
            memmove(local + a + 2, local + a + 1, (n - a - 1) * sizeof *local);
            local[a + 1] = src;
            n++;
        }
        break;
    default: /* 交换两个词 */
    {
        size_t b = words[fuzz_lcg(&s) % nw];
        FuzzTok tmp = local[a];
        local[a] = local[b];
        local[b] = tmp;
        break;
    }
    }

    size_t out_n = fuzz_emit(data + 1, max_size - 1, local, n);
    data[0] = selector;
    return out_n + 1;
}
