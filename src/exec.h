/* 离线机器码执行引擎（ADR-0112 / docs/design-execution-engine.md）。
 *
 * 本批只执行 16 位整数白名单；寄存器模型一次定义到 64 位，供后续卡扩展。
 * 状态全部在调用方持有的 ExecCpu 中，没有文件级可变状态，保持可重入。
 * 不依赖宿主 CPU、不做 JIT、不产生文件 I/O。 */
#ifndef TATUM_EXEC_H
#define TATUM_EXEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EXEC_MEM_SIZE 0x10000u

/* 寄存器索引：0..7 GPR，8..11 段寄存器，12 IP，13 FLAGS。 */
enum {
    EXEC_AX = 0,
    EXEC_CX,
    EXEC_DX,
    EXEC_BX,
    EXEC_SP,
    EXEC_BP,
    EXEC_SI,
    EXEC_DI,
    EXEC_CS = 8,
    EXEC_DS,
    EXEC_ES,
    EXEC_SS,
    EXEC_IP = 12,
    EXEC_FLAGS = 13,
    EXEC_R8 = 14,
    EXEC_R9,
    EXEC_R10,
    EXEC_R11,
    EXEC_R12,
    EXEC_R13,
    EXEC_R14,
    EXEC_R15,
    EXEC_REG_COUNT = 22
};

#define EXEC_GPR_COUNT 16

/* FLAGS 位号（SDM Vol.1 §3.4.3）。 */
enum {
    EXEC_F_CF = 0,
    EXEC_F_PF = 2,
    EXEC_F_AF = 4,
    EXEC_F_ZF = 6,
    EXEC_F_SF = 7,
    EXEC_F_TF = 8,
    EXEC_F_IF = 9,
    EXEC_F_DF = 10,
    EXEC_F_OF = 11
};

typedef enum {
    EXEC_OK = 0,
    EXEC_ERR_UNSUPPORTED, /* 白名单外操作码或 ModRM 扩展 */
    EXEC_ERR_TRUNCATED,   /* 指令或立即数/位移超出镜像 */
    EXEC_ERR_BITS,        /* 本批只执行 16 位 */
    EXEC_ERR_HALTED       /* 已停机，不再取指 */
} ExecResult;

typedef struct {
    int bits;    /* 16 / 32 / 64 */
    uint64_t ip; /* IP/EIP/RIP；16 位模式只取低 16 位 */
    uint16_t flags;
    uint64_t gpr[EXEC_GPR_COUNT]; /* AX..DI + R8..R15 */
    uint16_t seg[4];              /* CS DS ES SS */
    uint8_t *mem;                 /* 调用方提供的 64 KiB 缓冲，非 NULL */
    uint16_t image_start;         /* org：取指有效范围的起点 */
    uint16_t image_len;           /* 镜像长度：取指越界即 EXEC_ERR_TRUNCATED */
    bool halted;
} ExecCpu;

/* 初始化：清零状态，IP=org，SP 按位宽取 0xFFFE/0xFFFFFFFC/0xFFFFFFFFFFFFFFF8，
 * 段寄存器全 0，mem 不接管所有权。 */
void exec_init(ExecCpu *cpu, int bits, uint16_t org, uint8_t *mem);

/* 把镜像按 org 偏移拷入内存；org + len 超出 64 KiB 时截断。 */
void exec_load_image(ExecCpu *cpu, const uint8_t *bytes, size_t len);

/* 执行一条指令（16/32/64 位）。失败时 IP、寄存器、标志与内存全部不变。 */
ExecResult exec_step(ExecCpu *cpu);

/* 诊断文案（DB012 的细分原因）。 */
const char *exec_result_message(ExecResult r);

/* 调试命令集的薄访问函数（ADR-0113 / TC-161）。
 * 内存地址按 16 位镜像内偏移读取（0..0xFFFF）；越界返回 0 且不写入。
 * 标志位操作的 bit 取 EXEC_F_*；value 非 0 即置位。两者都不改动 IP 与其它状态。 */
uint8_t exec_mem_get(const ExecCpu *cpu, uint16_t addr);
void exec_mem_set(ExecCpu *cpu, uint16_t addr, uint8_t value);
int exec_flag_get(const ExecCpu *cpu, int bit);
void exec_flag_set(ExecCpu *cpu, int bit, int value);

/* 寄存器名访问（大小写不敏感；AH/CH/DH/BH 用 high=1，R8D/R8W 亦可）。
 * exec_reg_index 返回 EXEC_* 索引，未知名返回 -1。 */
int exec_reg_index(const char *name);
int exec_reg_is_high_byte(const char *name);
uint64_t exec_reg_get(const ExecCpu *cpu, int index, int high_byte);
void exec_reg_set(ExecCpu *cpu, int index, int high_byte, uint64_t value);
const char *exec_reg_name(int index, int bits, int high_byte);

#endif /* TATUM_EXEC_H */
