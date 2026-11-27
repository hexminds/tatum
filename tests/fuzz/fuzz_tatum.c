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
