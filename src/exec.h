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

#include "lang_cpu_tables.h"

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
    EXEC_ERR_HALTED,      /* 已停机，不再取指 */
    EXEC_ERR_MEM_RANGE,   /* 访存超出配置的平坦内存 mem_size */
    EXEC_ERR_UD           /* 指令在配置的 CPU 型号下未定义（ADR-0284 D3） */
} ExecResult;

#define EXEC_STEP_WRITE_CAP 256u

typedef void (*ExecMemWriteFn)(void *user, uint64_t addr, uint8_t old_byte, uint8_t new_byte);

typedef struct {
    uint64_t addr;
    uint8_t old_byte;
    uint8_t new_byte;
} ExecWriteSlot;

typedef struct {
    int bits;    /* 16 / 32 / 64 */
    uint64_t ip; /* IP/EIP/RIP；16 位模式只取低 16 位 */
    uint16_t flags;
    uint64_t gpr[EXEC_GPR_COUNT]; /* AX..DI + R8..R15 */
    uint16_t seg[4];              /* CS DS ES SS */
    const CpuDef *profile;        /* NULL = 不受限；否则按型号能力位门控 */
    bool segmented;               /* 仅 16 位模式：CS/DS/ES/SS 线性地址翻译 */
    bool a20_enabled;             /* 仅 segmented 生效；0 时线性地址位 20 强制 0 */
    uint8_t *mem;                 /* 调用方提供的平坦内存缓冲，非 NULL */
    size_t mem_size;              /* mem 的字节数（exec_init 为 EXEC_MEM_SIZE） */
    bool wrap_64k;                /* 仅旧 exec_init：按低 16 位掩码环绕 64 KiB */
    uint64_t image_start;         /* org：取指有效范围的起点 */
    uint64_t image_len;           /* 镜像长度：取指越界即 EXEC_ERR_TRUNCATED */
    bool halted;
    ExecMemWriteFn on_mem_write; /* 可选单步写回调（NULL 时不投递） */
    void *on_mem_write_user;
    ExecWriteSlot step_writes[EXEC_STEP_WRITE_CAP]; /* 当前步原始写入日志（回滚/合并用） */
    size_t n_step_writes;
    bool in_step;        /* 防重入 step 守卫 */
    ExecResult step_err; /* 当前步延迟访存错误（在 done 处统一提交/回滚） */
} ExecCpu;

/* 初始化：清零状态，IP=org，SP 按位宽取 0xFFFE/0xFFFFFFFC/0xFFFFFFFFFFFFFFF8，
 * 段寄存器全 0，mem 不接管所有权。 */
void exec_init(ExecCpu *cpu, int bits, uint16_t org, uint8_t *mem);
/* 可配置平坦内存初始化：bits 16/32/64，mem_size >= EXEC_MEM_SIZE；成功返回 true。
 * 失败时（参数非法）把 *cpu 清零并返回 false。exec_init 以 EXEC_MEM_SIZE 调用它。 */
bool exec_init_mem(ExecCpu *cpu, int bits, uint64_t org, uint8_t *mem, size_t mem_size);

/* 把镜像按 image_start 偏移拷入内存；超出 mem_size 的部分截断（公共嵌入包装层先做全量校验）。 */
void exec_load_image(ExecCpu *cpu, const uint8_t *bytes, size_t len);

/* 可选的指令写入回调注册（仅 exec_step 成功时投递，exec_load_image/内存 poke 不触发）。 */
void exec_set_mem_write_cb(ExecCpu *cpu, ExecMemWriteFn fn, void *user);

/* 执行一条指令（16/32/64 位）。失败时 IP、寄存器、标志与内存全部不变。 */
ExecResult exec_step(ExecCpu *cpu);

/* 诊断文案（DB012 的细分原因）。 */
const char *exec_result_message(ExecResult r);

/* 调试命令集的薄访问函数（ADR-0113 / TC-161）。
 * 内存地址按 16 位镜像内偏移读取（0..0xFFFF）；越界返回 0 且不写入。
 * 标志位操作的 bit 取 EXEC_F_*；value 非 0 即置位。两者都不改动 IP 与其它状态。 */
uint8_t exec_mem_get(const ExecCpu *cpu, uint16_t addr);
void exec_mem_set(ExecCpu *cpu, uint16_t addr, uint8_t value);
uint8_t exec_mem_peek(const ExecCpu *cpu, uint64_t addr);
bool exec_mem_poke(ExecCpu *cpu, uint64_t addr, uint8_t value);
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
