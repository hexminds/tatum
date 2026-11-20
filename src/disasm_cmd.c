/* `tatum --disasm` 的实现：读文件 → 逐条反汇编 → 打印。
 *
 * 版式与 `tatum-dbg` 的 `U` 命令一致：`地址  字节  文本`。地址列宽随
 * 位宽（16 位 4 位十六进制、32 位 8 位、64 位 16 位），字节列宽 23 后
 * 接两空格。字节一律大写、空格分隔，与清单（`-l`）的写法一致。
 */

#include "disasm_cmd.h"

#include "lang_disasm.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 整读一个文件；path 为 "-" 读标准输入。返回 0 成功。 */
static int read_all(const char *path, unsigned char **out, size_t *out_n) {
    FILE *fp = NULL;
    bool  close_it = false;

    if (strcmp(path, "-") == 0) {
        fp = stdin;
    } else {
        fp = fopen(path, "rb");
        close_it = true;
    }
    if (!fp) {
        fprintf(stderr, "tatum: cannot open '%s'\n", path);
        return 1;
    }

    size_t         cap = 1u << 16;
    size_t         n = 0;
    unsigned char *buf = (unsigned char *)malloc(cap);
    if (!buf) {
        fprintf(stderr, "tatum: out of memory\n");
        if (close_it) {
            fclose(fp);
        }
        return 1;
    }
    for (;;) {
        if (n == cap) {
            size_t         ncap = cap * 2;
            unsigned char *nbuf = (unsigned char *)realloc(buf, ncap);
            if (!nbuf) {
                free(buf);
                fprintf(stderr, "tatum: out of memory\n");
                if (close_it) {
                    fclose(fp);
                }
                return 1;
            }
            buf = nbuf;
            cap = ncap;
        }
        size_t got = fread(buf + n, 1, cap - n, fp);
        n += got;
        if (got == 0) {
            break;
        }
    }
    if (ferror(fp)) {
        fprintf(stderr, "tatum: read error on '%s'\n", path);
        free(buf);
        if (close_it) {
            fclose(fp);
        }
        return 1;
    }
    if (close_it) {
        fclose(fp);
    }
    *out = buf;
    *out_n = n;
    return 0;
}

/* 地址列宽（十六进制位数）。 */
static int addr_digits(int bits) {
    return lang_disasm_addr_digits(bits);
}

int disasm_run_file(const char *path, int bits, uint64_t base, FILE *out) {
    unsigned char *buf = NULL;
    size_t         n = 0;

    if (read_all(path, &buf, &n) != 0) {
        return 1;
    }
    if (n == 0) {
        free(buf);
        return 0;
    }

    int      digits = addr_digits(bits);
    size_t   off = 0;
    uint64_t addr = base;

    while (off < n) {
        LangDisasmInsn ins;
        int            len = lang_disasm_one(buf + off, n - off, bits, addr, &ins);
        if (len <= 0) {
            break;
        }
        lang_disasm_print_row(out, digits, addr, buf + off, len, &ins);
        off += (size_t)len;
        addr += (uint64_t)len;
    }

    free(buf);
    return 0;
}
