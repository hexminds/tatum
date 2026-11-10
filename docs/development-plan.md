# tatum 开发计划

> 本文档记录项目的阶段式开发计划：已完成阶段的历史摘要、当前阶段的
> 目标、任务组与验收标准，以及后续阶段的展望。开发与测试的强制规范见
> `AGENTS.md`（第 6 节测试流程、第 12 节工作流程）与 `docs/testing.md`；
> 指令表架构演进与实施记录见 `docs/design-insn-tables.md`。
>
> 约定：每个任务组是一个独立的开发会话单元（按项目惯例"按阶段拆分
> 会话"）；组内批次按顺序推进，每批次以独立提交结束。本计划是工作安排
> 文档，不构成语言规范；语言行为以 `docs/syntax-v0.1.md` 等设计文档
> 为准。

- 更新日期：2026-11-10
- 依据：`docs/architecture.md`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`tools/insns.dat`、`tools/cpus.dat`
  与 git 历史（截至 commit 78f6d8d）

## 1. 阶段回顾与现状

阶段编号自本文档建立，历史阶段根据 git 历史与设计文档归纳。

| 阶段 | 内容 | 状态 |
| --- | --- | --- |
| P1 | `%` 宏预处理器：词法/表达式/宏系统/条件/include/上下文栈/字符串指令、诊断与展开回溯、CLI 与原子输出 | ✅ 已稳定（master） |
| P2 | 配置管理：JSONC 配置文件、`--show-config`、注释规则表、空白模式、上限键 | ✅ 已稳定 |
| P3 | 新语言前端：词法/语法分析/执行器/语句 IR（`syntax-v0.1.md` 第 1–8 节） | ✅ 已稳定 |
| P4 | 新语言汇编器：flat binary、符号表、两趟布局与分支松弛、org/section/cpu | ✅ 已稳定 |
| P5 | 指令编码逐族推进：x86-64 整数、SSE/x87 浮点、SSE2 打包整数、整数扩展、字符串/系统指令、CPU 能力表 | ✅ 已稳定 |
| P6 | 统一指令模式数据库：`insns.dat` → `lang_insn_tables.h`，六类编码规格、类型词语义表驱动（B5）、组宏（B6）、短立即数形式（C7）、A1–A4 | ✅ 已稳定 |
| P7 | AVX-512（EVEX）四批（C8）：EVEX 编码、`{k}{z}` 装饰符、disp8×N 压缩、广播 `{1toN}`、嵌入式舍入/SAE、掩码目标、转换指令；审查修复 | ✅ 已稳定 |

现状关键数字（2026-11-10）：

- `tools/insns.dat` 1023 个数据行（组宏展开后 1167 个形式、750 个
  助记符）；类型词 56 个；编码规格七类（VEX / SSE / FIXED / X87 /
  GPR / BR / EVEX）。
- `tools/cpus.dat` 中**尚无任何指令使用**的扩展键：`mmx`、
  `amd3dnow`、`sse4a`、`fma`、`f16c`、`bmi2`、`aes`、`avx512dq`、
  `avx512vl`、`avx512er`、`avx512pf`（11 个）。
- `lang_asm.c` 中仍由手写编码器处理的指令：`in`/`out`、描述符指令
  （sgdt/sidt/lgdt/lidt/invlpg、sldt/str/lldt/ltr/verr/verw、
  smsw/lmsw）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）。
- `design-insn-tables.md` 改进计划（A1–A4、B5、B6、C7、C8、D9）已
  全部实施。
- 测试基线：完整 ctest 204/204 通过（P9 之后）；`test_lang_asm`
  2898 项检查。

## 2. 当前阶段（P8）：指令集覆盖扩展与指令表基础设施收尾

### 2.1 目标

在已就位的 EVEX/VEX 编码能力上继续扩大指令覆盖：补全 AVX-512 主要
指令族（F 全集、BW/DQ/CD、VL 形式）、补齐 VEX 时代缺口（FMA3、F16C、
AES-NI、BMI2、SSE4a），完成两项必要的新编码能力（掩码寄存器指令、
gather/scatter 的 VSIB 寻址），并收尾指令表基础设施的文档欠账（D9
与两处文档滞后）。

### 2.2 范围边界

纳入本阶段：

- 任务组 A：文档与数据一致性收尾（先行）。
- 任务组 B：AVX-512 纯数据批次（B1–B4）。
- 任务组 C：新编码能力（C1 掩码指令、C2 元组与内存目的类型词、
  C3 VSIB gather/scatter）。
- 任务组 D：VEX 时代缺口（D1–D6，以纯数据为主）。
- 任务组 E：手写编码器迁移评估（评估型，可迁移者实施）。
- 任务组 F：性能改进（可选，测量驱动）。

不纳入本阶段（防范围蔓延，见第 6 节展望）：

- 目标文件输出（ELF/COFF/Mach-O）与重定位。
- 16/32 位输出。
- 反汇编器。
- 新语言语法特性（`syntax-v0.1.md` 第 11 节无未决事项；第 10 节
  TBD 对齐项明确未纳入草案，不得自行加入）。
- MMX / 3DNow!（默认延后，D6 评估结论若为"可低成本实施"再调整）。

### 2.3 任务组总览与建议顺序

| 组 | 内容 | 依赖 | 性质 |
| --- | --- | --- | --- |
| A | 文档一致性收尾、D9、临时文件清理 | 无 | 文档 |
| B1 | AVX-512F 补全批次 | A | 数据为主（部分依赖 C2） |
| B2 | AVX-512BW/DQ 批次 | C1、C2 | 数据为主 |
| B3 | AVX-512VL 形式 | B1/B2 | 纯数据 |
| B4 | AVX-512ER/PF（可选） | C3 | 数据 |
| C1 | 掩码寄存器指令（kand/kmov 等） | 无（独立能力） | 第②层 |
| C2 | 新元组（QV/T1S/EW）与内存目的类型词 | 无（独立能力） | 第②层 |
| C3 | gather/scatter（VSIB） | 无（独立能力） | 第③层 |
| D1–D5 | FMA3/F16C/AES-NI/BMI2/SSE4a | A | 数据为主（D3/D4 有评估点） |
| D6 | MMX 评估 | 无 | 评估 |
| E | 手写编码器迁移评估 | 无 | 评估 |
| F | 性能改进（可选） | 无 | 重构 |

执行顺序建议：A →（B1 与 C1/C2 并行）→ B2/B3 → C3 → B4 →
D1–D5 → E → F。纯数据批次（B1/B3/D1/D2/D5）风险低产出高，可优先；
C3 风险最高，应最后做并先写设计说明。

## 3. 任务组 A：文档与数据一致性收尾

**目标**：消除文档与实现的已知滞后，落实 D9，清理工作区遗留物。

**涉及文件**：`tools/insns.dat`（头部注释）、`docs/design-insn-tables.md`、
`docs/syntax-v0.1.md`（9.7）、`tests/golden/`（清理）。

- [x] **A1：`insns.dat` 头部补全 EVEX 规格与新类型词说明**
  - 在编码规格说明中新增第七类 `EVEX.` 的语法与语义（flag：NDS/NDD/W/
    L0/L1/L2；`+ib`；`.T4/T8/T16/T32/T64/TFV` 元组；装饰符
    `{k}{z}`/`{1toN}`/舍入 SAE 与编码位的关系），并把"编码规格分六类"
    改为"七类"。
  - 在类型词清单补充 AVX-512 新增词：`vzx`、`vzx/mvzx`、`mvzx`、
    `zmm`、`zmm/m512`、`k`、`m32bcst`、`m64bcst`（语义与当前
    `gen_insn_tables.py` 的 `TYPE_WORDS` 词汇表一致，不得自创解释）。
  - 验收：重新运行 `python tools/gen_insn_tables.py` 后生成物与入库
    文件逐字节一致（纯注释改动）；`check_insn_tables.py` 通过。

- [x] **A2：实施 D9——"新增指令涉及改动范围"指引**
  - 在 `insns.dat` 头部新增一小节，按
    `docs/design-insn-tables.md` 第 2 节的"三层边界"写明：①纯数据
    （只改 `insns.dat` + 重新生成）；②新类型词（改 `TYPE_WORDS`
    词汇表，C 源码零改动——B5 已消除诊断链改动）；③新编码种类（生成器
    新增 kind + `lang_asm.c` 新增发射函数）；以及寄存器表独立于三层
    （新寄存器类只改 `regs.dat`）。
  - 同步把 `docs/design-insn-tables.md` 第 4 节状态表中 D9 从"计划"
    改为"✅ 已实施"并补实施记录条目。

- [x] **A3：修正 `syntax-v0.1.md` 9.7 的过时表述**
  - 删除/改写"AVX-512 编码尚未实现"一句，改为：AVX-512 已支持
    EVEX 首批指令（算术/位逻辑/掩码传送/移位/掩码目标比较/转换/标量
    舍入），装饰符 `{k}{z}`/`{1toN}`/`{rn-sae}` 等；剩余缺口为：更多
    AVX-512 指令族（BW/DQ/CD/VL）、掩码寄存器指令、gather/scatter、
    FMA；MMX 仍不支持。
  - 注意 `tests/check_doc_cpu_names.py` 只校验 9.3 节 cpu 名称，本项
    修改不触发它，但改动后必须重新通读 9.6/9.7 保证与实现一致。

- [x] **A4：清理 golden 目录遗留临时文件**
  - 删除 `tests/golden/` 下三个未跟踪的临时文件
    （`_temp_include_abs.tasm`、`_temp_preexist.out`、
    `_temp_same_input.tasm`，为测试运行中断的遗留物）。
  - 核对 `run_case.cmake`/`run_fail.cmake`/`run_deps.cmake` 在正常与
    失败路径都会清理自建临时文件；若存在失败路径不清理的情况，修复
    驱动脚本。
  - 实施结果（2026-11-10）：三个临时文件已不存在（工作区干净）；
    核对发现临时文件的实际创建者是 `tests/unit_tests.py`（4 处均用
    `try/finally` + `unlink(missing_ok=True)` 清理，正常与失败路径
    均覆盖；遗留物来自进程被强杀的运行）；三个 cmake 驱动不自建
    临时文件、且断言 tatum 不残留 `.tmp`（run_case/run_deps），
    run_fail 不产生输出文件。无需修复。

**测试**：本组为文档/清理改动，无行为变化预期；执行完整 ctest
（Debug + Release）确认 204/204，并确认 `git status` 无新增
未跟踪文件。

## 4. 任务组 B：AVX-512 纯数据批次

**总依据**：`design-insn-tables.md` C8 首批记录的"后续扩展"注记——
"机制均已就位，逐批加数据行即可"；`tools/cpus.dat` 中
`avx512f/avx512bw/avx512dq/avx512cd/avx512vl` 键已存在。

**通用验收标准**（适用于 B1–B4 每批）：

1. 每个新形式至少一个正向单元用例（`test_lang_asm`），编码字节经
   本机 NASM 与 iced-x86 双重交叉核对（沿用 C8 批次的核对方法）；
   装饰符组合（掩码/零合并/广播/舍入）与 xmm/ymm/zmm 三种宽度的
   disp8 压缩边界（±127/N 边界值）必须覆盖。
2. 错误路径负例：装饰符位置错误、宽度不匹配、`cpu` 未启用扩展、
   广播 N 与向量宽度不符等。
3. 每组完成后：全套 ctest Debug + Release 通过；`syntax-v0.1.md`
   9.6 指令清单同步；`design-insn-tables.md` 补实施记录。

### B1：AVX-512F 补全批次

按小组推进（每小组一个提交）：

1. **传送与广播**：`vmovdqu16`/`vmovdqu64`/`vmovdqa32`/`vmovdqa64`
   （装载/存储，EW 元组——见 C2）、`vpbroadcastd`/`vpbroadcastq`
   （`m32bcst`/`m64bcst` 已有）。
2. **移位与旋转**：`vpsllq`/`vpsrlq`/`vpsraq`（EVEX.NDD + imm8）、
   `vpsllvq`/`vpsrlvq`/`vpsravq`（变量计数）、`vprold`/`vprord`/
   `vprolq`/`vprorq`（imm8 与变量两种形式）。
3. **三目逻辑与洗牌**：`vpternlogd`/`vpternlogq`（imm8）、
   `vshufi32x4`/`vshufi64x2`（imm8，T8/T4）、`vpermd`/`vpermq`/
   `vpermps`/`vpermpd` 的 EVEX 形式、`vpermi2d/q`、`vpermt2d/q`、
   `vpermi2ps/pd`、`vpermt2ps/pd`（T8/T4）。
4. **压缩/扩展/截断存储**：`vcompressps/pd`、`vexpandps/pd`
   （内存目的 + `/s` + 掩码）、`vpmovdb/dw/qb/qd/qw/wb` 及
   `vpmovs*`/`vpmovus*` 截断存储（目的内存宽度窄于向量——需要 C2 的
   内存目的类型词，本小组排在 C2 之后）。
5. **算术扩展**：`vscalefps/pd`、`vgetexpps/pd`、`vgetmantps/pd`
   （imm8）、`vrcp14ps/pd`、`vrsqrt14ps/pd`、`valignd`/`valignq`
   （imm8，T4/T8）。
6. **AVX-512CD**：`vplzcntd/q`、`vpconflictd/q`。
7. **掩码↔向量传送**：`vpmovm2d/q`、`vpmovd2m/q`（k 在源/目的位置
   ——依赖 C1 的 k 位置能力，随 C1 落地后补齐）。

### B2：AVX-512BW/DQ 批次

1. **BW**（`avx512bw`，byte/word 宽度）：`vpaddb/w`、`vpsubb/w`
   及饱和变体、`vpavgb/w`、`vpcmpeqb/w`、`vpcmpgtb/w`、`vpmin*`/
   `vpmax*`（ub/sb/uw/sw）、`vpunpck*`、`vpack*`、`vpmaddubsw`/
   `vpmulhrsw`、`vpshufb`、`vpsllw`/`vpsrlw`/`vpsraw`（EVEX NDD）、
   `vpsllvw`/`vpsrlvw`/`vpsravw`（变量形式）、`vmovdqu8` 存储形式、
   `vpmovm2b/w` 与 `vpmovb2m/w2m`（依赖 C1）。
2. **DQ**（`avx512dq`）：`vpmullq`、`vandpd`/`vandnpd`/`vorpd`/
   `vxorpd` 的 512 位形式（W1）、`vfpclasspd/ps`（imm8）、
   `vcvttpd2qq`/`vcvttpd2udq` 等 W1 转换、`vextractf64x2`/
   `vinsertf64x2`（imm8）、`vrange*`（imm8）。
3. 需要的元组：QV、T1S、T1S8 等按需登记（C2）。

### B3：AVX-512VL 形式

- 对 B1/B2 中已实现的 512 位指令补 xmm/ymm 形式（`avx512vl` 键）。
  数据行使用 `vzx` 类型词（已含 xmm/ymm/zmm）即可，`vzx` 行本身
  不锁 L，L 由操作数宽度决定。
- 行序规则：同一助记符的 VEX 形式声明在前、EVEX 形式在后（A2 kind
  例外允许同签名并存）；无装饰符时优先命中 VEX 形式，出现装饰符时
  只允许 EVEX 形式使其可达。每批交叉核对必须同时覆盖"无装饰符 →
  VEX 字节"与"有装饰符 → EVEX 字节"两条路径。
- 注意：xmm/ymm 的 EVEX 形式仅当 `avx512vl` 启用才合法，形式级
  `feat` 检查已支持（C8 首批）。

### B4：AVX-512ER/PF（可选小批次）

- ER（`avx512er`）：`vexp2ps/pd`、`vrcp28ps/pd`、`vrsqrt28ps/pd`
  （嵌入式舍入/SAE 语义与 C8 第四批机制相同）。
- PF（`avx512pf`）：`vgatherpf*`/`vscatterpf*`——依赖 C3 的 VSIB，
  排在 C3 之后；PF 指令无输出操作数、语义为预取，可在 C3 完成后
  按数据行加入。

## 5. 任务组 C：新编码能力（第②/③层改造）

**总依据**：`design-insn-tables.md` 第 2 节三层边界——新类型词只改
`TYPE_WORDS` 词汇表（B5 已消除 C 侧诊断链改动）；新编码语义涉及
`gen_insn_tables.py` 与 `lang_asm.c` 的发射函数。

### C1：掩码寄存器指令（kand/kmov 等）

- 范围：`kand`/`kandn`/`kor`/`kxor`/`kxnor`/`knot`/`kadd`/
  `kshiftl`/`kshiftr`/`kunpck`（b/w/d/q 形式）、`ktest`/`kortest`
  （b/w/d/q）、`kmov`（k↔k、k↔m8..m64、k↔r32/r64，方向两种）。
- 需要的改动（评估后实施，最小化）：
  - `TYPE_WORDS` 新增 k 源位置与内存/通用寄存器形式所需的类型词
    （如 `k/m8`、`k/m16`、`k/m32`、`k/m64`、`k/r32`、`k/r64`），
    并把 `k` 从 `RM_TYPES` 排除名单中放开（当前 `k` 只允许作目的）。
  - EVEX 发射路径支持无 vvvv 的掩码指令形式（vvvv 保留值）与 k 在
    ModRM.rm 的编码（含高 16 位寄存器的扩展位布局）。
- 涉及文件：`tools/gen_insn_tables.py`（TYPE_WORDS、校验规则）、
  `src/lang_asm.c`（匹配与 `emit_evex_modrm`）。
- 测试：四种宽度逐字节交叉核对（NASM/iced）、kmov 内存与寄存器
  往返形式、错误路径（`{k0}`、宽度不匹配）。
- 完成后 B1/B2 中的掩码↔向量传送行随之补齐。

### C2：新元组与内存目的类型词

- 元组词表扩展（按 B1/B2 的实际需要逐个登记）：`QV`（disp8×8，qword
  元素）、`T1S`（disp8 不压缩，标量 1 元素）、`T1S4`/`T1S8`（固定
  元素数不压缩）、`EW`（按形式元素宽度缩放，用于 vmovdqu 族）。
- 内存目的形式：`vcompress`/`vexpand`/`vpmov*` 需要"仅内存、宽度由
  形式决定"的目的操作数类型词；评估复用现有 `mK` 词或新增
  （如 `m256s`/`m512s`），以最少新词为准。
- 涉及文件：`tools/gen_insn_tables.py`（TUPLE 表、TYPE_WORDS、
  校验）、`src/lang_asm.c`（EVEX disp8 元组分支、`/s` 角色内存目的
  的匹配）。
- 测试：disp8 压缩按新元组的边界值（N 的倍数与非倍数）交叉核对。

### C3：gather/scatter（VSIB 寻址）

本阶段最大的单一改造，**动手前先在 `docs/design-insn-tables.md`
补一条设计说明**（EVEX VSIB 位布局：P2 bit3 为索引寄存器高 4 位
V'；disp8×N 按索引元素宽度压缩；无基址 + 向量索引 = VSIB，基址与
向量索引同现为非法组合；scatter 用 `/s` 内存目的）。

- 指令范围：`vgatherdps/dpd/qps/qpd`、`vpgatherdd/dq/qd/qq`、
  `vscatterdps/dpd/qps/qpd`、`vpscatterdd/dq/qd/qq`。
- 改动点（预估）：`parse_mem` 允许向量索引并标记 VSIB；
  `mem_analyze` 的 disp8 压缩按索引宽度；`emit_evex_modrm` 发射 V'；
  生成器校验（VSIB 形式的操作数约束）。
- 测试：全部字节交叉核对（含高 16 位索引寄存器、disp8 边界）、
  错误路径（基址+向量索引同现、索引宽度与元素宽度不符、gather 的
  掩码要求）。
- B4 的 PF 预取指令在此之后以数据行加入。

## 6. 任务组 D：VEX 时代缺口

**总依据**：`tools/cpus.dat` 中 `fma`/`f16c`/`aes`/`bmi2`/`sse4a`
键已存在且无指令使用；`syntax-v0.1.md` 9.7 列融合乘加为缺口。

### D1：FMA3（纯数据，优先）

- `vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub` × `132`/`213`/`231` ×
  `ps`/`pd`/`ss`/`sd` 共 48 个助记符：`VEX.NDS`，全部位于 map 0F38
  （如 `vfmadd132ps` 为 `VEX.NDS.66.0F38:98/r`），`pd`/`sd` 形式
  `W1`，`ss`/`sd` 标量形式由 xmm 操作数自动取 L=0。现有 VEX 类
  完全可表达。
- 可用 `$group` 组宏压缩数据行（132/213/231 的操作码有规律）。

### D2：F16C（纯数据）

- `vcvtph2ps`（xmm/ymm 目的，半宽源 m64/m128；W0）、`vcvtps2ph`
  （三操作数 + imm8 舍入模式，存储形式 `VEX.NDS.66.0F3A:1D/s+ib`：
  ModRM.reg = 源、rm = 目的，源同时进 vvvv）。

### D3：AES-NI 与 VAES

- AES-NI（SSE 类，纯数据）：`aesenc`/`aesenclast`/`aesdec`/
  `aesdeclast`（`SSE.66.0F38:/r`）、`aesimc`（`SSE.66.0F38:DB/r`）、
  `aeskeygenassist`（`SSE.66.0F3A:DF/r+ib`）。
- VAES（VEX 类）：`vaesenc`/`vaesenclast`/`vaesdec`/`vaesdeclast`/
  `vaesimc`/`vaeskeygenassist`。
- **评估点**：VAES 的扩展要求是 AVX ∧ AES 的**组合**，而
  `InsnForm.feat` 目前是单一键（`aes` 的 parent 链挂在 sse42 之后，
  不经过 `avx`）。需评估：a）`insns.dat` 支持组合键（如
  `avx+aes`）并生成特征集合；b）或延后 VAES 到 EVEX VAES 批次。
  结论记录到 `design-insn-tables.md`。EVEX 的 `vaes*` 随 AVX-512
  批次推进（本阶段默认不做）。

### D4：BMI2

- 纯数据部分：`pdep`/`pext`（NDS）、`mulx`（NDS，操作数表为
  `r32,r32,r32/m32`，隐式 edx/rdx 源不参与操作数表——模式引擎
  尚无隐式操作数先例，生成器校验若有障碍则评估延后）、`rorx`（无
  vvvv，r/m + imm8）。
- **评估点**：`bzhi`/`sarx`/`shlx`/`shrx` 的第三操作数（计数/索引）
  进 vvvv，现有角色只有 NDS（第二操作数）与 NDD（第一操作数），
  需要新角色标志（如 NDS3 或等价物）——小改造，随 C 组机制实施
  （生成器角色校验 + VEX 发射），或在评估后延后。

### D5：SSE4a（AMD 扩展，优先级最低）

- 纯数据部分：`movntss`/`movntsd`（`SSE.F3/F2.0F2B:/r`）。
- **评估点**：`extrq`/`insertq` 需要**双立即数**（两个 imm8 字节），
  现有 SSE 类只支持单个 `+ib`——评估新增 `+ib2` 或延后，结论记录
  到 `design-insn-tables.md`。

### D6：MMX 评估（默认延后）

- 评估新寄存器类 mm0..7 的成本：`regs.dat` 新增 + 匹配类别 +
  传统 0F 编码发射。`syntax-v0.1.md` 9.7 当前明确"MMX 暂不支持"，
  若决定实施必须先改该文档（属语言可见行为变化，需先与用户确认）。
- 结论写入 `design-insn-tables.md`；默认归入第 8 节后续阶段。

## 7. 任务组 E：手写编码器迁移评估

**目标**：对仍手写的三类指令逐一评估迁移到模式引擎的可行性，可迁移
者实施，不可迁移者记录原因。**不得为迁移而迁移**：迁移必须保证诊断
消息与编码字节不变（既有单元测试锁定行为）。

- [ ] **E1 `in`/`out`**：评估新增固定寄存器类型词 `al`/`ax`/`eax`/
  `dx`（`design-insn-tables.md` 第 3 节已记录这是与 NASM 相比的已知
  差距）与 GPR 类表达 E4–E7/EC–EF 的可能性。
- [ ] **E2 描述符指令**：sgdt/sidt/lgdt/lidt/invlpg（内存，0F 01
  /ext）、sldt/str/lldt/ltr/verr/verw（0F 00 /ext，rm 为 r16/r32
  或内存）、smsw/lmsw（0F 01 /ext）。评估 GPR 类或新 kind 表达。
- [ ] **E3 字符串指令**：movs/stos/lods/cmps/scas 的 b/w/d/q
  （无操作数 + 66/REX.W 前缀变化）。现有 kind 不表达"宽度相关
  前缀"，评估新增形式或保留手写。

每个评估项产出结论（可迁移/不可迁移 + 理由 + 成本）记录到
`design-insn-tables.md`；可迁移项按小批次实施。

## 8. 任务组 F：性能改进（可选）

- [ ] **F1**：`reg_lookup` 线性查找 → 生成排序寄存器表 + 二分查找
  （`regs.dat` 数据已就位，仿 A1 助记符二分的先例；纯性能重构，
  无行为变化）。
- [ ] **F2**：测量 `dispatch_insn` 的形式匹配热点；如 1083 个形式的
  顺序匹配构成实际开销再考虑索引，未测量不优化。
- 不引入完美哈希（生成复杂、收益未验证，与"简单优先"原则冲突）。

## 9. 每批次通用执行规范

1. **数据批次流程**：修改 `tools/insns.dat` →
   `python tools/gen_insn_tables.py` 重新生成 → 检查生成物 diff 只
   含预期变化 → `check_insn_tables.py`（CTest `insn_tables_gen`）
   通过 → 编写单元用例（先确认失败）→ 实现 → 全套测试。
2. **交叉核对**：所有新指令字节经本机 NASM
   （`C:\Users\marcv\github\netwide-assembler\nasm`）与 iced-x86
   双重核对，沿用 C8 批次的核对方式；涉及 EVEX 的行必须覆盖
   xmm/ymm/zmm 三种宽度与 disp8×N 边界。
3. **测试覆盖**（AGENTS.md 6.2）：正例（正常路径）、负例（错误路径
   与边界）、交互（装饰符×宽度×前缀组合）、回归（既有行为不变）。
   错误用例断言退出码与关键消息。
4. **文档同步**（AGENTS.md 第 9 节）：`syntax-v0.1.md` 9.6 指令
   清单与 9.7 限制、`design-insn-tables.md` 实施记录、
   `architecture.md`（模块能力变化时）必须随代码同步更新；
   `docs/testing.md` 的规模数字如有变化一并更新。
5. **提交**：每批次一个独立提交，消息风格与既有提交一致（如
   "新增新语言 XXX 指令编码"）。
6. **报告**：每批次按 AGENTS.md 6.4 的格式报告修改内容、范围、
   新增测试、执行命令与测试结果。

## 10. 后续阶段展望

以下为方向性预告，不承诺时间；启动前需各自先补设计文档：

- **P9 目标文件输出**：已实施（2026-11-10，exp/elf64 分支）：ELF64
  ET_REL、global/extern、节属性、重定位。设计见
  `docs/design-object-files.md`（定稿），语言行为见
  `docs/syntax-v0.1.md` 第 9 节；COFF/Mach-O 与符号 `type` 指令
  留待后续。
- **P10 16/32 位输出**：`cpus.dat` 已备 `max_bits` 数据；需要操作数
  默认宽度、`67` 地址前缀、段寄存器等，规模大。
- **P11 MMX / 3DNow!**：若 D6 结论为延后。
- **P12 反汇编器**：与汇编器共享 `insns.dat` 单一数据源
  （`design-insn-tables.md` 第 3 节 NASM 对比）。
- **P13 语言侧对齐项**：`%rotate`/`%00`/`%?` 的等价物
  （`syntax-v0.1.md` 第 10 节标注 TBD，未纳入草案，需先设计）。
- 持续项：性能（F 组遗留）、诊断质量、跨平台验证。

## 11. 风险与注意事项

1. **首匹配语义与行序**：VEX/EVEX 同签名并存的行序（A2 kind 例外）
   与值域窄者在前是静默编码错误的来源；每批交叉核对必须覆盖装饰符
   与无装饰符两条路径。
2. **disp8×N 元组错误**是 EVEX 编码最高发错误区：交叉验证必须含
   三种向量宽度与 ±127/N 边界位移。
3. **扩展要求组合**（VAES 的 avx+aes）：单键 `feat` 的限制在 D3 评估，
   若引入组合键表达则涉及生成器与 `lang_cpu_tables` 结构，属语言
   可见行为（`cpu` 门控）变化，需先明确语义再实现。
4. **C3 VSIB 改造**风险最高：必须先写设计说明、逐位核对
   （NASM + iced），不得边写边猜位布局。
5. **文档一致性**：AGENTS.md 第 9 节强制文档与实现一致；
   `check_doc_cpu_names.py` 保护 9.3 节 cpu 名称，改动该节必须同步。
6. **范围蔓延**：本阶段不含目标文件输出/16-32 位/语法特性；出现
   新需求先记录到第 10 节展望区，经确认后再排期。

## 12. 实施记录

阶段 P8 期间逐批归档（批次详细记录在 `docs/design-insn-tables.md`
第 5 节；AGENTS.md §6.4 报告中的遗留问题一并记录在“遗留问题”列）：

| 日期 | 任务组/批次 | 内容摘要 | 测试结果 | 状态 | 遗留问题 |
| --- | --- | --- | --- | --- | --- |
| 2026-11-10 | A1–A4 | `insns.dat` 头部 EVEX 规格/类型词、D9 改动范围指引、`syntax-v0.1.md` 9.7 表述、golden 临时文件核对 | ctest 204/204 | 完成 | 无 |
| 2026-11-10 | B1.2 | 移位与旋转 21 行（imm8/变量计数/广播）；修复装饰符静默成功 bug | test_lang_asm 2721→2744；204/204 | 完成 | xmm/ymm 的 EVEX 形式未按 `avx512vl` 门控（留 B3）；纯 avx512f 下可编出需 VL 的指令 |
| 2026-11-10 | B1.3 | 三目逻辑、洗牌、双源排列 52 行 | 2744→2822；204/204 | 完成 | 同上（VL 门控留 B3） |
| 2026-11-10 | B1.5/B1.6 | 算术扩展 24 行 + CD 计数/冲突 8 行 | 2822→2898；204/204 | 完成 | 同上（VL 门控留 B3）；B1.5 与 B1.6 合为一个提交 |
| 2026-11-11 | C2 + B1.1 + B1.4 | 新元组 T2/`m256`、`/s` 掩码目的与内存目的 `{z}` 校验、标量 T1S；传送/广播 12 行、压缩/扩展与窄化存储 112 行 | 2898→3018；Debug/Release 214/214；NASM 3.02 + iced-x86 69 用例逐字节一致 | 完成 | EW 元组未登记（NASM 实测为 FVM/TFV）；T1S4/T1S8 待 B2 按需；`vpmovsx/zx` 的 EVEX 形式未纳入本批；VL 门控留 B3 |

前置批次（非 P8）：`empty_ws`（空宏空白删除、`whitespace` 默认
preserve）与词法 DFA 文档/`--dump-tokens` 计划同于
`70a21bc` 入库；后者完整实施记录、最终审查修复与 4 条 deferred
minors 见 `docs/superpowers/plans/2026-11-11-lexer-dfa-docs.md`
末尾「实施记录」。
