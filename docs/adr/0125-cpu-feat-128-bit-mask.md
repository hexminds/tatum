---
title: CpuFeat 能力掩码扩容到 128 位（两个字）
adr_id: ADR-0125
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0125 CpuFeat 能力掩码扩容到 128 位

- **状态**：Accepted（2026-11-30，用户当次指令「先做 CpuFeat 掩码扩容」）
- **日期**：2026-11-30
- **影响范围**：`tools/gen_cpu_tables.py`、`tools/gen_insn_tables.py`、
  `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`、`tests/check_insn_tables.py`、`tests/unit/test_lang_asm.c`
- **相关**：ADR-0124（`[isa]` 达 64/64 并写明扩容前置条件）、
  ADR-0003（生成物不得手改）、ADR-0029（生成期排序索引）

## 1. 背景与问题

`tools/cpus.dat` 的 `[isa]` 已有 64 个键，`CpuFeat` 是 `typedef uint64_t`，
生成器 `validate()` 在 `len(ISA_ORDER) > 64` 时以
`too many isa keys for a 64-bit mask` 失败。ADR-0124 的负面后果与复审触发
已明确：下一批只要新增一个扩展键，就必须先做掩码扩容，且扩容属独立的
L2 基础设施改动，不应与具体指令批次混在一起。

本 ADR 只解决容量问题：**不新增指令、不新增真实 ISA 键**；现有 64 个键的
位序、型号能力、诊断文案与指令字节全部保持不变。

约束：

- INV-05：只依赖 C11 标准库，不能用 `unsigned __int128`。
- INV-02：`src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h` 是生成物，
  只能改生成器后重新生成。
- 位序属于语义：`[isa]` 声明顺序即位置序，只允许末尾追加，不得插位。

## 2. 决策

### D1 表示法：两个 `uint64_t` 字的结构体

```c
#define CPU_FEAT_WORDS 2
#define CPU_FEAT_BITS  (64 * CPU_FEAT_WORDS)   /* 128 */

typedef struct {
    uint64_t w[CPU_FEAT_WORDS];   /* w[0] = 位 0..63，w[1] = 位 64..127 */
} CpuFeat;
```

- 位 `N` 落在 `w[N / 64]` 的第 `N % 64` 位。
- 结构体可赋值、可返回、可按值传参；不是数组类型，避免退化为指针。
- 容量固定为 128。超过 128 个键需要另立 ADR（不得在本结构上悄悄加字）。

### D2 生成头文件的 helper API

`src/lang_cpu_tables.h` 增加 `static inline` 辅助函数：

```c
static inline CpuFeat cpu_feat_bit(unsigned bit);   /* 越界返回全零 */
static inline CpuFeat cpu_feat_zero(void);
static inline bool cpu_feat_is_zero(CpuFeat f);
static inline bool cpu_feat_eq(CpuFeat a, CpuFeat b);
static inline bool cpu_feat_contains(CpuFeat all, CpuFeat need);
```

- `cpu_feat_contains` 的语义与旧表达式 `(all & need) == need` 完全一致：
  空需求（全零）恒为真。
- `CPU_FEAT_XXX` 宏仍保留，但展开为 `cpu_feat_bit(N)`，只用于函数体内的
  表达式；手写代码没有把这些宏用在静态初始化里（已核查 `src/*.c`）。
- 生成表（`CPU_DEFS`、`ISA_DEFS`、`REGS`、`INSN_FORMS`、`INSN_DEFS`）由
  Python 生成显式字面量 `{{0x...ull, 0x...ull}}`，既不依赖宏，也不使用
  复合字面量（`((CpuFeat){...})` 在静态初始化中不合法，且 MSVC 的 C11
  复合字面量支持不可靠）。
- `cpu_feat_name()` 的位扫描从 `b < 64` 改为 `b < CPU_FEAT_BITS`，按
  `feat.w[b / 64]` 取位；“ and ” 拼接与缓冲失败回退逻辑不变。
- 新 helper 用 `static inline`：避免在未引用它们的翻译单元
  （如 `lang_disasm.c`）触发 `-Wunused-function`。

### D3 生成器

- `tools/gen_cpu_tables.py`：
  - 定义 `MASK_WORDS = 2`、`MASK_BITS = 64 * MASK_WORDS`。
  - 新增 `feat_init(mask)`：输出 `{{lo, hi}}` 字面量。
  - 新增 `feat_mask_of(keys)` / `feat_mask_of_bits(keys)` 供指令表生成器复用。
  - `validate()` 改为 `len(ISA_ORDER) > MASK_BITS`，文案
    `too many isa keys for a 128-bit mask`。
  - `CPU_DEFS`/`ISA_DEFS`/`RegDef.cpu` 全部改用 `feat_init(...)`。
- `tools/gen_insn_tables.py`：
  - `feat_expr(keys)` 改为返回 `feat_init(mask)`（`None` 返回 `{{0, 0}}`），
    不再生成 `CPU_FEAT_A | CPU_FEAT_B` 形式的静态初始化。
  - 更新 `InsnForm.feat`/`InsnDef.feat` 注释为“全零 = 不限制”。

### D4 汇编器消费点改写

`src/lang_asm.c` 中所有对 `CpuFeat` 的算术/比较改为 helper：

| 语义 | 旧 | 新 |
| --- | --- | --- |
| 空需求 | `feat == 0` | `cpu_feat_is_zero(feat)` |
| 位包含 | `(all & need) == need` | `cpu_feat_contains(all, need)` |
| 单键相等 | `feat == CPU_FEAT_I286` | `cpu_feat_eq(feat, CPU_FEAT_I286)` |
| 清零 | `a->cpu_feat = 0` | `a->cpu_feat = cpu_feat_zero()` |
| 三元回退 | `cond ? 0 : d->feat` | `cond ? cpu_feat_zero() : d->feat` |

其余传参与结构体整体赋值（`a->cpu_feat = d->feat`）保持不变。

### D5 判据

- 生成器容量用例：合成 65/66/67 号键时生成成功，且第 64 位落在 `w[1]`；
  合成第 129 个键时以 `too many isa keys for a 128-bit mask` 干净失败。
- 单元测试：`cpu_feat_bit(64).w[1] == 1`、`cpu_feat_bit(127)` 最高位、
  `cpu_feat_contains`/`cpu_feat_eq`/`cpu_feat_is_zero` 的边界。
- 回归：两个生成头由 `check_insn_tables.py` 逐字节复现；现有指令字节、
  矩阵、审计与诊断文案零变化。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `unsigned __int128` | 非 C11 标准，MSVC 无此类型，违反 INV-05 的可移植前提 |
| `typedef uint64_t CpuFeat[2]` | 数组不可赋值/返回，`==` 失效，调用方必须全部改成指针运算 |
| 保持 64 位，把新键合并或复用 | ADR-0124 已否决：不同 CPUID 位不能合并，会让门控漏放或误拒 |
| 宏展开为复合字面量 `((CpuFeat){...})` | 静态初始化不合法；MSVC 对 C11 复合字面量支持不可靠 |
| 直接扩到 256 位或动态长度 | 当前需求只需解除 64 上限；超出 128 的场景不存在，先保持最小复杂度 |

## 4. 后果

**正面**：`[isa]` 可继续在末尾追加键（上限 128），下一批指令补码不再被
基础设施阻塞；生成器与汇编器的能力位模型集中在一处，型号表、寄存器表、
指令形式表共用同一套 helper。

**负面**：`CpuFeat` 从 8 字节变为 16 字节，按值传参的函数（`cpu_has`、
`cpu_allows`、`enc_insn_db` 等）有轻微拷贝开销；生成头与指令表会出现
大范围机械 diff（每个 `feat` 字段从单值变成 `{{lo, hi}}`）；超过 128 个键
时仍需再次扩容并另立 ADR。

**复审触发**：① `[isa]` 键数达到 120 个以上时；② 需要按位运算以外的新
能力模型（如稀疏集合）时；③ 编译器对 16 字节结构体传参产生显著性能
回归时。

**验收**：容量用例与单测通过；两个生成头经 `check_insn_tables.py` 逐字节
复现；Debug/Release CTest 全绿、构建零 warning；矩阵、审计与诊断文案
与扩容前一致。
