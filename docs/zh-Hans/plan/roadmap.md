---
title: 开发路线图
doc_id: PLAN-ROADMAP
version: 0.208
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
source_of_truth: true
---

# 开发路线图

> 本文件是**阶段与任务组安排的唯一出处**。风险登记见 [`risks.md`](./risks.md)；当前快照见 [`../development-status.md`](../development-status.md)；完整编年见 [`../development-log.md`](../development-log.md)。
>
> 本文件不复制运行数字（用例数、形式数会漂移），也不写实施记录。

约定：一个任务组是一个独立会话单元；组内批次按顺序推进，每批次以独立提交结束。本文件是工作安排，不构成语言规范——语言行为以 `../syntax-v0.1.md` 等设计文档为准。

## 1. 阶段总览

| 阶段 | 内容 | 状态 |
| --- | --- | --- |
| P1 | `%` 宏预处理器：词法/表达式/宏系统/条件/include/上下文栈/字符串指令、诊断与展开回溯、CLI 与原子输出 | 已稳定 |
| P2 | 配置管理：JSONC 配置、`--show-config`、注释规则、空白模式、上限键 | 已稳定 |
| P3 | 新语言前端：词法/语法分析/执行器/语句 IR | 已稳定 |
| P4 | 新语言汇编器：flat binary、符号表、两趟布局与分支松弛、`org`/`section`/`cpu` | 已稳定 |
| P5 | 指令编码逐族推进：x86-64 整数、SSE/x87、SSE2、整数扩展、字符串/系统指令、CPU 能力表 | 已稳定 |
| P6 | 统一指令模式数据库：`insns.dat` → `lang_insn_tables.h`，七类编码规格、类型词表驱动、组宏、短立即数 | 已稳定 |
| P7 | AVX-512（EVEX）四批：编码、`{k}{z}`、disp8×N、广播、舍入/SAE、掩码目标、转换 | 已稳定 |
| P8 | 指令集覆盖扩展与指令表基础设施收尾 | 已稳定 |
| P9 | 目标文件输出 | 已完成（`-f elf64` / `-f win64` / `-f macho64` 与符号 `type` 全部落地） |
| P10 | 32 位目标文件输出 | 已完成（`-f elf32` / `-f win32` / `-f macho32`，格式强制对应位宽） |
| P23 | `matum` 全链路自举护航（M1–M4）：端到端自举验证、去 SDK 导入库、COFF64/PE32+ 与 SEH 加固、入库回归矩阵 | 已完成（`TC-369`、`TC-371`、`TC-372`、`TC-373`） |
| P24 | `matum` 进阶自举与多模块/跨平台护航（M5–M8）：COFF `.lib` 归档与导入库、COMDAT 与大栈帧 SEH、跨平台 ELF64/Mach-O 64、`rom8086` | Windows 已完成（`TC-374`、`TC-376`、`TC-377`；M7 暂缓） |
| P25 | `matum` 自举加固与 MASM/Win64 缺口清零（M1–M3）：下游联动实测与站点同步、MASM x64 系统/内核指令与伪指令审计、多模块 `.lib`/SEH 压力覆盖 | 已完成（`TC-379`、`TC-380`、`TC-381`） |
| P26 | 裸机 ELF 内核链接（M1–M2）：基址/LMA 溢出护栏、`--lma-base` VMA/LMA 分离、轻量链接脚本 | M1–M2 已完成（`TC-382`、`TC-463` / `ADR-0279`） |
| P27 | 现代 `lang` 前端补全（M1a–M5）：`#include` + `-M`、`#import` + `::` 命名空间、`LangIrStmt` 宏展开链、`reg`/`mem`/`imm` 操作数类别、可选 `#ident`，以及单定义表 + 内存管道 | M1a–M3、M5 已完成（`TC-384`、`TC-385` / `ADR-0241`；`TC-386` / `ADR-0242`；`TC-387` / `ADR-0243`；`TC-388`）；M4 由 `ADR-0244` 收口（未纳入） |
| P28 | OS 内核与 Ring-3 Shell 工具链使能（M1–M5，详见 [`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md)）：`sysretq`/64 位上下文指令、链接器边界符号、`--oformat=binary` 与轻量节序、ELF64 `.symtab`/DWARF 透传、ELF64 `.a` 归档 | M1–M5 已完成（`TC-390`、`TC-391`、`TC-392`、`TC-393`、`TC-394` / `ADR-0248`） |
| P29 | OS 内核与 Ring-3 Shell 联合交付——Tatum 侧支持与协同（M1–M3，详见 [`p29-os-kernel-shell-support.md`](./p29-os-kernel-shell-support.md)）：跨仓能力对齐与完成回执、下游消费回归护栏、工具链缺口接入协议 | M1–M3 已完成（`TC-395`、`TC-396`、`TC-397`） |
| P30 | 工具链成熟度与 NASM/MASM 缺口收口（批次 1A–3D，详见 [`p30-toolchain-maturity-plan.md`](./p30-toolchain-maturity-plan.md)）：治理与 CI、原生 `tatum` 补全（`#struct`、浮点表达式、COMDAT）、链接脚本、PIE/`-shared`、CFI 与 `-g` 透传、数据/TLS 导入、Mach-O/OMF 归档与 `tatum-nm` 覆盖 | 已完成（`TC-455`–`TC-466`、`ADR-0276`–`ADR-0283`） |

## 2. 已完成阶段（P8）

> P8 于 2026-11-19 由 TC-049 收尾（3DNow! 是计划外的覆盖补口）。本章保留原计划与范围边界供追溯；**当前唯一在办阶段是 P17**（交互式调试器体验，见 §12 首条），其余候选在 §12 展望里，启动前各自先补设计文档与 ADR。

### 2.1 目标

在已就位的 EVEX/VEX 编码能力上扩大指令覆盖：补全 AVX-512 主要指令族（F 全集、BW/DQ/CD、VL 形式），补齐 VEX 时代缺口（FMA3、F16C、AES-NI、BMI2、SSE4a），完成两项新编码能力（掩码寄存器指令、gather/scatter 的 VSIB 寻址），并收尾指令表文档欠账。

> **覆盖轴补记（2026-12-03）**：D1–D6 的「VEX 时代缺口」只列了 FMA3/F16C/AES-NI/BMI2/SSE4a/MMX 六个新族，**不含已支持 SSE 指令的 VEX 形式**（如 `vblendps`、`vpextrb`、`vpmovmskb`）。后者是独立编码轴，由普查批次 TC-273…TC-279 承接；D 组完成不等于 VEX 编码全覆盖。

### 2.2 范围边界

纳入：任务组 A（文档一致性）、B（AVX-512 数据批次）、C（新编码能力）、D（VEX 时代缺口）、E（手写编码器迁移评估）、F（性能改进，可选）。

不纳入（防范围蔓延，见 §5 展望）：目标文件输出的其它格式（COFF/Mach-O）与重定位、16/32 位输出、反汇编器、新语言语法特性、3DNow!（MMX 已按 D6 的「可低成本实施」结论于 2026-11-17 落地）。

### 2.3 任务组总览

| 组 | 内容 | 依赖 | 性质 |
| --- | --- | --- | --- |
| A | 文档一致性收尾、D9、临时文件清理 | 无 | 文档 |
| B1 | AVX-512F 补全 | A | 数据为主（部分依赖 C2） |
| B2 | AVX-512BW/DQ | C1、C2 | 数据为主 |
| B3 | AVX-512VL 形式与门控 | B1/B2 | 数据 + 门控 |
| B4 | AVX-512ER/PF 与舍入/SAE 权限（已完成） | C3 | 数据 + 校验 |
| B5 | VEX-only 助记符的 EVEX 形式（七片全部完成：传送/广播、打包整数、洗牌/解包、vpmovsx/zx、标量比较、标量转换、k 目的比较） | B3 | 数据 |
| C1 | 掩码寄存器指令（kand/kmov 等） | 无 | 第②层 |
| C2 | 新元组（QV/T1S/EW）与内存目的类型词 | 无 | 第②层 |
| C3 | gather/scatter（VSIB） | 无 | 第③层 |
| D1–D6 | FMA3/F16C/AES-NI/BMI2/SSE4a/MMX（六片全部完成） | A | 数据为主（D3–D6 各有一个评估点） |
| E | 手写编码器迁移评估（已完成：三类均暂不迁移） | 无 | 评估 |
| G1–G6 | 16 位模式与 8086（G1/G2/G3/G4/G5/G6 均已完成） | ADR-0009（G2）、ADR-0010（G5）、ADR-0012（G3/G6）、ADR-0024（G4） | 第①/②/③层 + 语法扩展 |
| H1 | 清单（listing）输出（已完成） | 无 | 工具链输出 |
| F | 性能改进（已完成：F1 二分落地、F2 测量后不做） | 无 | 重构 |

执行顺序：A →（B1 与 C1/C2 并行）→ B2/B3 → C3 → B4 → D1–D6 → E → G1 →（G5 → G2 → G3 → G6 按需）→ F。D1 于 2026-11-16，D2/D3/D4/D5/D6 于 2026-11-17 完成，D 组收口；E 于 2026-11-18 评估完毕（结论：三类均暂不迁移）；G1（16 位模式地基与 8086 基础指令）于 2026-11-18 完成；H1（清单输出）于 2026-11-18 完成。G5（8086 编码正确性，ADR-0010）于 2026-11-18 完成：TC-004（`D0`/`D1`）、TC-003（`i80186` 门控）与 TC-005（缺失助记符）均已落地；G2（段超越前缀与远指针，ADR-0009 / TC-002）同日完成；G3（8086 短编码与别名，ADR-0012 / TC-009）同日完成——IBM 5150 BIOS 全量移植据此从 8364 字节降到 8123 字节、8KB ROM 一次产出；G6（`0F` 映射门控与长条件分支展开，ADR-0012 D2/D3 / TC-010）同日完成，8086 对拍矩阵的 `len` 与 `nasm_err` 两类缺口归零；同日的 TC-016（`moffs` 接受符号偏移，ADR-0016）与 TC-017（`fs`/`gs` 段寄存器与寄存器级 CPU 层级，ADR-0017）把 ADR-0012 §4「已知不覆盖」里的 `fs`/`gs`、`moffs` 符号重定位一并清掉；TC-018（ADR-0018）修正 `8C` 在 `bits 64` 下的操作数宽度（当时推迟的32/64 位补形式由 **TC-067** 于 2026-11-20 落地：`mov eax, es`=`8C C0`、`mov rax, es`=`48 8C C0`、`mov es, rax`=`8E C0`），TC-019（ADR-0019）补上 `enter` 的双立即数形式（`C8 iw ib`）；TC-024（ADR-0024）落地 `bits 32` 的模式地基（G4 的 S5a），TC-025（ADR-0024 §8）补齐 S5b 的三处边角（`moffs` 的 32 位偏移、远指针 `seg:off32`、`jmp`/`call far[mem]` 的 m16:32/m16:64），该清单的 `bits 32` 一项已清零；TC-026（ADR-0025）把「短形式与立即数宽度择优」一并做完（13 条数据行去 `B16`、`ibs` 改用符号扩展判据、`push imm` 的 `68` 合并为 `iz`），ADR-0020 §7 回滚的 `push imm32` 随之落地。TC-027（ADR-0026）补上 80286 系统指令族最后三条（`lar`/`lsl`/`arpl`，新增类型词 `rm16s`），并修掉 `invlpg` 的 80386 门控（BUG-022）——**286 族 16 条全部可编**，其中 13 条仍由手写编码器承担（迁移属独立任务）。TC-028（ADR-0027）补上远指针的符号求值（偏移侧收符号、求值为绝对地址，段侧仍须常量）——ADR-0009 §2(5) 的「符号」一项落地，「重定位」一项作废（`elf64` 恒为 `bits 64`，长模式无 `ptr16:16`/`ptr16:32`，没有可重定位的字段）。**指令集与语言侧均已无已知缺口**。TC-029（ADR-0028）给 `-l` 的清单补上符号表与交叉引用附录，H1 的可选后续只剩统计信息与「来自宏」标注。TC-030（ADR-0029）收口 F 组：先建可复现基线（`tools/bench/bench_assemble.py`），据此把 `reg_lookup` 从线性扫描改为生成期排序索引 + 二分（Release 200k 行合成负载中位耗时 −23.7%），并按实测数据判定 F2 **不做**（形式匹配每语句只扫 4.67 个 form）。TC-031（ADR-0030）随后清掉三条挂账的小问题：`xchg r64` 的短形式（3 → 2 字节）、`les`/`lds` 的显式宽度词、清单 `seg:off` 的排版；另两条等价编码（`xchg` 定向、`rep` 位次）明确不做。TC-032（ADR-0031）是按 NASM 3.02 对拍做的一批**正确性**补口（不在原计划内，用户插入）：`mov rax, imm64`、64 位操作数的 32 位立即数往返判据（含 `imm8_ext_fits` 的宽度口径修正）、64 位累加器短形式、`movsxd`/`pushfq`/`popfq`/`st0`–`st7` 别名、长模式 `fs:`/`gs:` 段超越、多字节字符常量与各宽度字符串、ELF64 节对齐、`%assign` 误告警。TC-033（ADR-0032）随后补上「同义更短」的两类：`mov reg64, imm32` 的零扩展短形式（`B8+r id`，5/6 字节）与无基址 `[reg*s]` 的地址压缩（省 4 字节），编码长度与 NASM 3.02 对齐；通用「多匹配取最短」层明确不做。TC-034（ADR-0033）开始第三档（架构与性能）：符号表桶数动态扩容、`global` 应用与重定位下标的排序二分（三档大输入 −36%～−47%，产物零变化）。TC-035（ADR-0034）收掉同批的最后一条纯按名查表路径——`--list`的 xref 去重（10 万引用 10.658s → 0.212s，清单产物逐字节不变），并把该轮的分析稿转正为受控报告[`../comparison/nasm-gap-analysis-2026-11.md`](../comparison/nasm-gap-analysis-2026-11.md)，确立「对比/对拍类文档一律进 `comparison/`」的登记规则。TC-036（ADR-0035）收掉同批最后一条局部路径——`#const` 作用域查找改混合策略（> 16 项建开放寻址索引、宏帧保持线性），16k 常量 0.713s → 0.042s，解析结果零变化。TC-037（ADR-0036）收掉收益最高的一条：松弛轮收敛时的 `Asm` 直接作为第一趟结果，不再销毁重算（20 万行无分支 0.498s → 0.382s、有分支 0.470s → 0.361s，−23%），复用前提写进新增的[`../design-assembler-passes.md`](../design-assembler-passes.md)。第三档只剩「记号驻留 + arena」（内存 597MB → 120–180MB，覆盖词法与 IR 两层），按 ADR-0033 D4 另立卡。**P8 计划内各项已全部收口**。纯数据批次（B1/B3/D1/D2/D5）风险低产出高；C3 风险最高，最后做且先写设计说明（见 `risks.md` RISK-04）。

## 3. 任务组 A：文档与数据一致性收尾（已完成）

- **A1**：`insns.dat` 头部补全 EVEX 规格（NDS/NDD/W/L0-L2、`+ib`、`.T4…TFV` 元组、装饰符与编码位）与 AVX-512 类型词；「六类」改「七类」。
- **A2**：落实 D9「新增指令涉及改动范围」：①纯数据 ②新类型词 ③新编码种类；寄存器表独立于三层（只改 `regs.dat`）。
- **A3**：修正 `syntax-v0.1.md` §9.6 的过时表述。
- **A4**：清理 golden 遗留临时文件，核对驱动脚本的失败路径清理。

四项均已完成，细节见 `../development-log.md` 的 A 组条目。

## 4. 任务组 B：AVX-512 纯数据批次

**通用验收**（B1–B4 每批）：每个新形式至少一个正例（`test_lang_asm`），字节经 NASM 与 iced-x86 双核对；装饰符组合与 xmm/ymm/zmm 三宽度的 disp8 边界必须覆盖；负例覆盖装饰符位置错误、宽度不匹配、`cpu` 未启用、广播 N 不符；完成后同步 `syntax-v0.1.md` §9.5 与实施记录。

### B1 AVX-512F 补全（已完成 B1.1–B1.7）

传送与广播、移位与旋转、三目逻辑与洗牌（`vpternlog*`、`vperm*`）、压缩/扩展/截断存储、算术扩展（`vscalef*`、`vgetexp*`、`vgetmant*`、`vrcp14*`、`vrsqrt14*`、`valign*`）、AVX-512CD（`vplzcnt*`、`vpconflict*`）、掩码↔向量传送（`vpmovm2*`/`vpmov*2m`）。

### B2 AVX-512BW/DQ（已完成 B2.1–B2.4）

BW：加减与饱和、`vpavg*`、比较、`vpmin/max*`、`vpunpck*`、`vpack*`、`vpmaddubsw`、`vpmulhrsw`、`vpshufb`、移位（NDD 与变量）、`vmovdqu8/16` 存储、掩码↔向量 BW 变体。DQ：`vpmullq`、512 位 W1 位逻辑、`vfpclass*`（imm8）、W1 转换、`vextractf64x2`/`vinsertf64x2`、`vrange*`。

### B2.5 半宽转换与 `vfpclass` 广播（已完成）

**形式模型已改**：广播数量升级为匹配条件（数据行 `BC2/BC4/BC8/BC16`，`InsnForm.bcst`）。起因是收窄转换与 `vfpclass` 的同一目的宽度跨两个 LL，`xmm,m64bcst` 的 L0 与 L1 行操作数签名完全相同，靠行序只能命中一行；`BC<N>` 让「N 相符」成为匹配的一部分，LL 仍由每行显式声明。

已完成：
- F 族收窄：`vcvttpd2udq`/`vcvtpd2udq`/`vcvttpd2dq`/`vcvtpd2dq`/`vcvtpd2ps`的 EVEX 三宽度 + 内存 + 广播；顺带修正 VEX 收窄行（`vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq`）把无宽度前缀内存默认成 256 位的静默错编码（NASM 为 128 位）。
- DQ 族：`vcvttps2qq`/`vcvtps2qq`/`vcvttps2uqq`/`vcvtps2uqq`（源半宽加宽）与 `vcvtqq2ps`/`vcvtuqq2ps`（收窄）各三宽度 + 内存 + 三档广播。
- F 族加宽：`vcvtudq2pd`/`vcvtdq2pd` 的 EVEX 三宽度 + 内存 + 广播。
- `vfpclassps`/`vfpclasspd` 的 `{1toN}` 广播行（BC4/8/16 与 BC2/4/8）。

**实现要点**：半宽转换的广播数量等于「源宽度 ÷ 元素」，与向量宽度不等，所以 `enc_insn_db` 里「N × 元素 == 16<<LL」的派生校验对这批行不成立，改由数据行的 `BC<N>` 在匹配期确定数量，`f->bcst` 非 0 时跳过派生校验。

### B3 AVX-512VL 门控（已完成）

- **数据**：xmm/ymm 形式无需新增行——B1/B2 用的 `vzx`类型词本身就能匹配 xmm/ymm/zmm，L 由操作数宽度决定。计划中「补 xmm/ymm 形式」一项实际已由 B1/B2 完成，B3 只剩门控。
- **门控**：EVEX 形式的有效向量长度小于 512 位时要求 `avx512vl`；LL 被忽略的标量形式（数据行新增 `.LIG.` 标记，10 行）豁免——它们只属 `avx512f`，一律门控会误拒合法输入。
- 行序规则：同助记符 VEX 形式声明在前、EVEX 在后；无装饰符优先命中 VEX，有装饰符只允许 EVEX。核对须同时覆盖两条路径。

### B4 AVX-512ER/PF 与舍入/SAE（已完成）

ER：`vexp2ps/pd`、`vrcp28*`、`vrsqrt28*`。PF：`vgatherpf*`/ `vscatterpf*`，依赖 C3。

**完成情况**（2026-11-15）：

- **权限分类**：`ER`（只收 `{rn,rd,ru,rz}-sae`）与 `SAE`（只收裸 `{sae}`）是两种权限，逐族用 NASM 探测确定后再标数据行；`vaddps/vdivps/vsqrtps/vscalefps/vcvtps2dq` 属 ER，`vmaxps/vminps/ vgetexpps/vcvttps2dq/vcvtps2pd` 属 SAE，`vrangess/sd` 两者都不收。
- **编码约束**：打包舍入只在 512 位、源须为寄存器（EVEX.b 被占用）、`.LIG.` 标量不受限。数据行只标 `ER`/`SAE`，不为窄宽度拆行。
- **语法**：新增 NASM的尾部独立装饰符写法（`vaddss xmm1, xmm2, xmm3, {rn-sae}`）——NASM 不接受挂在寄存器上的写法；两种位置在实现里归一到目的操作数。装饰符挂错位置改为报错（BUG-008）。
- **数据**：27 行（补齐 `vdivps/pd`、`vsqrtps/pd`、`vminps/pd`、`vmaxps/pd` 与标量 min/max 的 EVEX 行，`vcvtps2dq/vcvttps2dq` 的 EVEX 行；ER 族 10 行、PF 族 16 行、`vrangess/sd` 2 行）。
- **验证**：新增 80 例；NASM 3.02 对拍 105 例全一致；`test_lang_asm` 3966→4046，Debug/Release 215/215。

### B5 VEX-only 助记符的 EVEX 形式（七片全部完成）

背景：`vmovaps` 等只有 VEX 数据行的助记符，用 xmm16-31/ymm16-31 时报 `requires an EVEX form`。本批按"逐个问 NASM"的方法分批补：

- **已完成（2026-11-15）**：传送与广播片 28 行——`vmovaps/apd/ups/upd`、`vmovddup/sldup/shdup`、`vmovss/sd`、`vmovd/q`、`vmovntps/pd/dq`、`vbroadcastss/sd`。三条实测结论见 `design-insn-tables.md` §5：传送类 EVEX 无广播、`vmovd/q`/`vmovnt*` 不接受装饰符、`vmovq xmm,xmm` 的 EVEX 是 W1（VEX 是 W0）。
- **已完成（2026-11-15）**：打包整数片 24 行——`vpabsb/w/d`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw`、`vpsubq`、`vpmuldq`、`vpmuludq`、`vpmulld`、`vpmaxsd/ud`、`vpminsd/ud`。三条实测结论：`vpsadbw` 的 EVEX **无掩码**（须 `NM`）；BW 类无广播且内存操作数必须整宽；qword 广播走 W1 + T8（disp8×8），dword 走 T4（disp8×4）。
- **已完成（2026-11-15）**：洗牌/解包片 46 行——`vpshufd/hw/lw`、`vpslldq/rldq`、`vpsrad`（imm8）、`vpermilps/pd`（imm8 与寄存器控制两形态）、`vshufps/pd`、`vunpcklps/hps/lpd/hpd`，并新登记 `vpsllvd`/`vpsrlvd`/`vpsravd`（dword 变量移位，VEX 128/256 + EVEX + 广播）。四条实测结论见 `design-insn-tables.md` §5：`vpslldq/rldq` 无掩码；`vpshufhw/lw` 无广播而 `vpshufd` 有；「broadcast not permitted」可能只是参数个数不对；立即数移位形式本身允许内存与广播。
- **已完成（2026-11-15）**：`vpmovsx/zx` 片 36行——`bw`/`bd`/`bq`/`wd`/ `wq`/`dq` 各有 s、z 两个助记符，各三种宽度。三条实测结论见 `design-insn-tables.md` §5：半宽源（bw/wd/dq 系依次接 xmm/xmm/ymm，bd/bq/wq 系依次接 xmm/xmm/xmm，写全宽源一律拒绝）；**无广播**；元组按**源元素宽度**选（T8/T16/T32、T4/T8/T16、T2/T4/T8），且 ISA 归属只有 `VPMOVSXBW`/`VPMOVZXBW` 要 `avx512bw`。
- **已完成（2026-11-15）**：标量比较片 4行——`vcomiss`/`vucomiss`/`vcomisd`/`vucomisd`。四条实测结论：结果写 EFLAGS 故**无掩码**，但新增 `{sae}` 且属 SAE 族（`{rn-sae}` 拒绝）；`{sae}` 要求寄存器源；标量 `.LIG.` 使 xmm 档次豁免 `avx512vl`；内存宽度随助记符元素宽度。顺带把 `NM` 旗标语义从「不接受任何装饰符」收窄为「不接受掩码与广播」，否则「无掩码但可 `{sae}`」的组合无处表达。
- **已完成（2026-11-16）**：标量转换片 18 行——`vcvtss2sd`、`vcvtsd2ss`、`vcvt{t,}ss2si`/`vcvt{t,}sd2si`（r32/r64 各一）、`vcvtsi2ss`/`vcvtsi2sd`（寄存器与内存源各二）。五条实测结论：舍入权限**逐条不同**（精度保持与纯截断的形式只收 `{sae}`，会丢精度的只收 `{rn,rd,ru,rz}-sae`，判据是「这一步转换是否可能丢精度」）；舍入/SAE 要求寄存器源；掩码只在 ss2sd/sd2ss 目的上成立，其余标 `NM`；标量 `.LIG.` 豁免 `avx512vl`；内存宽度随**源**元素宽度、元组按源宽取 `T4`/`T8`，与 W 位无关。
- **已完成（2026-11-16）**：k 目的比较片 6 行——`vcmpps`/`vcmppd`（各两行：full 向量 + 广播）、`vcmpss`/`vcmpsd`（各一行，`LIG`）。六条实测结论：与 VEX 形式靠目的类型区分（k vs xmm），共存不歧义；`{k2}` 是合并掩码故 `{z}` 一律拒绝；谓词仍是 `imm8`（位 5-7 保留但不校验）；打包有广播（`T4`/`T8`）而标量没有；`{sae}` 只在 512 位打包与 `LIG` 标量上成立且要求寄存器源；NASM 把 `{sae}` 写在 **imm8 之前**，因此把独立装饰符组的位置从「只能最后一段」放宽到「任意操作数之后」。**B5 至此全部完成**，无待续项。
- **不该补的**：`vaddsubps/pd`、`vhadd/hsub`、`vphadd/phsub`、`vpsign*`、`vaddsub*`（无 EVEX 形式）；`vpand/vpor/vpxor/vpandn`、`vmovdqa/dqu`（EVEX 改名 `vpandd/q`、`vmovdqa32/64`、`vmovdqu8/16/32/64`，已单独登记）；`vmaskmov*`/`vpmaskmov*` /`vmovmskps/pd`/`vptest`/`vtestps/pd`（EVEX 换成掩码传送与 k 目的形态）；`vextractf128`/`vinsertf128`/`vperm2f128`/`...i128`（EVEX 换成 `...f32x4/i32x4`）；`vzeroall`/ `vzeroupper`（仅 VEX）；`k*` 掩码指令（VEX 编码）。

## 5. 任务组 C：新编码能力（第②/③层改造）

### C1 掩码寄存器指令（已完成）

`kand`/`kandn`/`kor`/`kxor`/`kxnor`/`knot`/`kadd`/`kshiftl`/ `kshiftr`/`kunpck`/`ktest`/`kortest`/`kmov`（k↔k、k↔m、k↔GPR）。**实施发现**：掩码指令是 **VEX 编码**而非 EVEX，因此在 VEX 发射路径放开 k 的位置，未改 EVEX 路径。

### C2 新元组与内存目的类型词（已完成）

元组：`QV`、`T1S`、`T1S4`/`T1S8`、`EW`。内存目的：`vcompress`/`vexpand`/ `vpmov*` 需要「仅内存、宽度由形式决定」的类型词。

### C3 gather/scatter（已完成）

**动手前先在 `design-insn-tables.md` 补设计说明**：EVEX VSIB 位布局（P2 bit3 为索引寄存器高 4 位 V'）、disp8×N 按索引元素宽度压缩、无基址 + 向量索引 = VSIB、基址与向量索引同现非法、scatter 用 `/s` 内存目的。指令：`vgather{dps,dpd,qps,qpd}`、`vpgather{dd,dq,qd,qq}`、`vscatter*`、`vpscatter*`。改动点：`parse_mem` 允许向量索引、`mem_analyze` 按索引宽度压缩、`emit_evex_modrm` 发射 V'、生成器校验。

**设计说明已完成**（2026-11-15）：见 `design-insn-tables.md` §4.1，位布局由 NASM 3.02 实测反推。两处结论与本节旧描述不同，以 §4.1 为准：

- disp8×N 的 N 是**数据元素**字节数（4/8），不是索引元素宽度——`vgatherdpd` 用 dword 索引但 N=8。数据行直接登记 `T4`/`T8` 即可。
- 索引 bit4 落在 `EVEX.V'`（P2 bit3），而 `EVEX.P1` bit2 是恒为 1 的固定位。现有 `emit_evex_modrm` 把索引 bit4 写进 P1 bit2，是**潜伏缺陷**（GPR 索引 bit4 恒 0，今天不可达）。

**批次切分**：C3a gather（目的仍是向量寄存器，8 助记符 / 24 行，现有发射路径可用）；C3b scatter（内存目的，`reg_field` 取自 ops[1]，属结构性改动，8 助记符 / 24 行）。

**完成情况**（2026-11-15，一次做完 C3a + C3b）：

- **数据**：16 个助记符 / 48 个形式（助记符 862→878，形式 1547→1595）。gather 与 scatter 各 8 个助记符，每个三行（LL 随**变址**宽度）。
- **scatter 无需结构性改动**：`/s` 存储形式早已支持"ModRM.reg = 最后一个非立即数操作数、rm = 第一操作数"，`reg_field` 自动取自 ops[1]；原计划的 C3b 拆分因此没必要，同批完成。
- **模型**：`Operand.vsib` + `InsnOpDesc.idx_w` + 新类型词`vsibx/vsiby/vsibz`（VSIB 内存，变址分别要求 xmm/ymm/zmm）；`parse_mem` 接受向量变址（`slice_index_reg`），向量寄存器只能作变址；`emit_evex_modrm` 的索引 bit4 改走 `EVEX.V'`，并去掉原先误把该位写进 `EVEX.P1` bit2 的逻辑。
- **顺带修掉的既有缺陷**（都是 VSIB 把它们变成可达路径后才暴露）：
  1. `regs.dat` 缺 `xmm16..31`/`ymm16..31`——AVX-512的 32 个 128/256 位寄存器只登记了 16 个。
  2. `match_gpr_desc` 不拒绝 VSIB 内存，`mov rax, [ymm0]` 会静默编成 `[xmm0+disp32]`（错误字节，无诊断）。
  3. `emit_vex_modrm`/`emit_legacy_modrm` 不校验 rm 向量寄存器号，`vaddps xmm0, xmm1, xmm16` 会把 bit4 丢掉。
  4. 高位寄存器没有 EVEX 回退：`vaddps xmm16, xmm1, xmm2`原先硬报 "invalid VEX register encoding"，NASM 是按寄存器号自动选 EVEX。现在匹配期跳过 VEX/legacy 形式，让同名 EVEX 形式接住。
- **校验**：Debug/Release 215/215、零告警；`test_lang_asm` 3862 → 3966 项；与 NASM 3.02 逐字节对拍 73 例全一致（含 1 例双方都拒绝）；B2.5 批次的 76 例回归 0 差异。


## 6. 任务组 D：VEX 时代缺口（D1–D6 全部完成）

依据：`cpus.dat` 中`fma`/`f16c`/`aes`/`bmi2`/`sse4a` 键已存在且无指令使用。

| 批次 | 范围 | 备注 |
| --- | --- | --- |
| D1 FMA3 | `vfmadd/vfmsub/vfnmadd/vfnmsub` + `vfmaddsub/vfmsubadd` × 132/213/231 × ps/pd/ss/sd（60 助记符，**已完成**） | 纯数据，可用 `$group` 组宏 |
| D2 F16C | `vcvtph2ps`、`vcvtps2ph`（含 imm8 舍入，**已完成**） | 数据为主（顺带修了一处存储形式的舍入缺陷） |
| D3 AES-NI 与 VAES | `aesenc` 等 SSE 类；`vaes*` VEX 类（**已完成**） | 评估点已落地：`feat` 现支持 `a+b` 组合、`cpus.dat` 的 `parent` 支持逗号（`vaes` = `avx,aes`） |
| D4 BMI2 | `pdep`/`pext`/`mulx`/`rorx`；`bzhi`/`sarx`/`shlx`/`shrx`（**已完成**） | 评估点已落地：新增 `NDS3` 角色（vvvv=第三操作数、rm 前移） |
| D5 SSE4a | `movntss`/`movntsd`；`extrq`/`insertq`（**已完成**） | 评估点已落地：新增 `+ib2` 双立即数（`InsnForm.ib` 由布尔改为计数） |
| D6 MMX | `mm0`–`mm7` 寄存器类、`mm`/`mm/m64` 类型词、70 个助记符（**已完成**） | 评估点落地：编码侧零成本（NP 已支持、REX.B 可用、emms 走 FIXED），真正成本是「宽度 0」编码域与 k 冲突——`RegDef` 加 `mmx` 标志区分 |

**D1 完成情况**（2026-11-16）：

- **范围修正**：原计划写「48 助记符」，漏了 `vfmaddsub`/`vfmsubadd` 两族。按 SDM 实为 60 个（打包 6 族 × 3 序 × 2 元素 = 36，标量 4 族 × 3 序 × 2 元素 = 24）——`addsub`/`subadd` 没有标量形式。
- **数据**：62 行（12 个 `$group` + 30 行模板）展开 156 个形式（助记符 909→969，形式 1818→1974）。压缩率是本表最高的一处。
- **顺带修掉一个跨片门控缺陷**：混合 VEX/EVEX 的助记符此前按首个形式做助记符级扩展拦截，且形式匹配遇能力不足即返回，导致 `cpu avx512f` 编不出任何 EVEX FMA（`avx512f` 的闭包父级是 `avx2`、不含 `fma`）。改为逐形式检查、记缺口继续试。属 FR-57。
- **验证**：NASM 3.02 对拍 461 例 0 差异；`test_lang_asm` 4858→5776；10 个历史对拍套件全 0 差异。细节见 `design-insn-tables.md` §5。

**D2 完成情况**（2026-11-17）：

- **范围确认**：两个助记符 × 三档宽度，VEX 与 EVEX 并存，10 行数据（形式 1974→1984，助记符 969→971）。仍是纯数据片，无新类型词。
- **数据侧的三个坑**：源/目的宽度恒差一档（同宽写法两侧都拒）；`hvm` 元组按**窄的一侧**取（载入看源、存储看目的），`[rax+8]` 与 `[rax+16]` 会在不同宽度下落在同一个 disp8；两族强制前缀是 **66 而非 F3**。
- **装饰符不对称**：载入无广播、`{sae}` 只属 512 位且要求寄存器源；存储的 512 位 `{sae}` 只支持寄存器目的（可与掩码并存），内存目的配舍入被明确拒绝（NASM 的字节来自 `disp8.h` 的未处理分支、iced 判非法，两侧都不可信）。`vcvtps2ph` 的舍入由 imm8 低 2 位承担，不是 `{rn-sae}`。
- **顺带修掉一个潜伏缺陷**：`/s` 形式的舍入装饰符落在目的位、取值却在 reg 位，导致 b 位被静默丢弃（本批之前没有「存储 + 舍入」的指令，故一直未暴露）。属 FR-59 / BUG-010。
- **验证**：NASM 3.02 对拍 76 例 0 差异；`test_lang_asm` 5776→5888；10 个历史对拍套件全 0 差异。细节见 `design-insn-tables.md` §5。

**D3 完成情况**（2026-11-17）：

- **评估点落地**：VAES 要「AVX ∧ AES」。经用户确认走**数据侧组合**：`cpus.dat` 的 `parent` 列允许逗号（DAG 闭包），`insns.dat` 的 `feat` 列允许 `a+b`（位与）；`cpu` 指令语法不变，语言面只多一个 `[isa]` 键 `vaes`。备选方案（单父 `vaes`、`cpu a + b` 拼接语法）被否：前者让 `cpu vaes` 编不出传统 AES-NI，后者把组合语义塞进语言面。
- **数据**：16 行 / 12 个助记符（形式 1984→2000、助记符 971→983）。传统六条是纯数据；VAES 四条各用一行 `vx`/`vzx` 覆盖 VEX 128/256 与 EVEX 三宽度，`vaesimc`/`vaeskeygenassist` 只有 VEX.128。
- **三条易错事实**：EVEX VAES **不接受任何装饰符**（标 `NM`，漏标会静默接受 `{k1}` 并编出非法编码）；512 位内存按 TFV 压缩 disp8（64 字节刻度）；EVEX 128/256 只能由高编号寄存器触发。
- **门控不抄 NASM**：NASM 把 VEX.128 VAES 标成只要 `AVX`，Tatum 一律要求 `vaes`（只对齐字节，不对齐门控）。
- **顺带修两处**：① 形状全中、只缺扩展时改报能力缺口（原先给「操作数必须是 xmm/ymm」，误导）；② Intel 型号行自 Westmere 起全缺 `aes`、VAES 型号缺 `vaes`（BUG-011），已补齐 17 + 7 个型号。
- **验证**：NASM 3.02 对拍 75 例 0 差异；`test_lang_asm` 5888→6042；Debug/Release ctest 均 215/215。细节见 `design-insn-tables.md` §5。

评估结论记录到 `design-insn-tables.md` §5。

**D4 完成情况**（2026-11-17）：

- **评估点落地**：`bzhi`/`sarx`/`shlx`/`shrx` 的 vvvv 取**第三**操作数，ModRM.rm 退到第二操作数，既有 NDS/NDD 表达不了。新增编码角色 `NDS3`（`role=3`），生成器约束「恰三操作数、无 `/s` 与 `+ib`」并校验 op1 可作 rm、op2 为寄存器类型；匹配逻辑零改动。
- **连带改动比预想大**：发射器里 rm 原取「最后一个非立即数操作数」，NDS3 必须同步前移。只改 vvvv 会编出 `c4 e2 78 f5 c1`（vvvv 保留、rm=第三操作数）——不报错、语义全错。
- **数据**：16 行 / 8 个助记符（形式 2000→2016、助记符 983→991）。每条两行 W0/W1，rm 统一写 `r32,r32/m32,r32` 这类含内存的类型词。
- **四条易错事实**：两种操作数顺序并存（PDEP/PEXT/MULX 是 NDS，BZHI 一族是 NDS3）；NASM 给 MULX 标 `vex.ndd` 但 `*` 在第二操作数，故 Tatum 侧是 NDS；RORX 无 vvvv 且 imm8 是真值（`-1`→0xFF、`256` 报错）；四条 NDS3 的 pp 全不相同（NP/F3/66/F2）。
- **验证**：NASM 3.02 对拍 91 例 0 差异（含 4 条「Tatum 更严」单侧断言）；iced-x86 1.22.0 解码 24 例全一致；10 个历史套件全 0 差异；`test_lang_asm` 6042→6204；Debug/Release ctest 均 215/215。细节见 `design-insn-tables.md` §5。

**D5 完成情况**（2026-11-17）：

- **评估点落地**：`extrq`/`insertq` 的双立即数形式在 ModRM 之后连续两个 imm8，而 `InsnForm.ib` 此前只是布尔。改法：`ib` 改为计数（0/1/2）、新增后缀 `+ib2`，发射走 `emit_trailing_imm8` 循环，「最后一个非 imm8 操作数」的索引统一写成 `nops-1-ib`。
- **数据**：6 个形式 / 4 个助记符（形式 2016→2022、助记符 991→995）。四条都是传统 SSE 编码，没有 VEX/EVEX、没有 16 位与内存源形式。
- **两条结构事实**：`extrq` 的双立即数形式 ModRM.reg 是**固定 `/0`**（唯一 xmm 在 rm），`insertq` 的同位置是目的寄存器（`/r`）；`movntss`/`movntsd` 是 `F3`/`F2 0F 2B /s`，只有 m32/m64 一种宽度。
- **门控**：`sse4a` 与 `sse4.1`/`sse4.2` 同挂 `sse3`，是兄弟而非父子，`cpu sse4.1` 编不出这四条。
- **验证**：NASM 3.02 对拍 74 例 0 差异（含 11 条门控）；iced-x86 1.22.0 解码 20 例全一致；12 个历史套件 1426 例全 0 差异；`test_lang_asm` 6204→6292；Debug/Release ctest 均 215/215。细节见 `design-insn-tables.md` §5。

**D6 完成情况**（2026-11-17）：

- **评估结论**：编码成本为零——`SSE.NP.0F` 的 NP 前缀路径早已存在（comiss 一族在用），REX 由 `build_rex` 按基址发出（`paddb mm7, [r8]` → `41 0F FC 38`），`emms` 走 `FIXED.0F77`。唯一成本是寄存器类：`mm0`–`mm7` 与 `k0`–`k7` 同处「宽度 0 / 编码 0..7」，而「宽度 0」正是原先 k 的判据，不加区分会让 `kmovb k1, mm0` 静默编成 k0。故结论为「可低成本实施」，未按默认延后。
- **改法**：`RegDef` 新增 `mmx` 字段（`regs.dat` 的 `m` 标志），k 的三处判定补 `!mmx`；新增 `K_MMX` 与类型词 `mm`/`mm/m64`；`emit_legacy_modrm` 增加 `mmx_rm` 分支。
- **数据**：82 个形式 / 70 个助记符（形式 2022→2104、助记符 995→1010）。MMX 原始集用 `mmx`、SSE 追加的形式用 `sse`、SSE2 追加的用 `sse2`。
- **验证**：NASM 3.02 对拍 188 例 0 差异（含 3 条「Tatum 更严」与 16 条门控）；iced-x86 1.22.0 解码 25 例全一致；13 个历史套件 1500 例零回归；`test_lang_asm` 6292→6410；Debug/Release ctest 均 215/215。细节见 `design-insn-tables.md` §5。

## 7. 任务组 E：手写编码器迁移评估（已完成，2026-11-18）

**不得为迁移而迁移**：迁移必须保证诊断消息与编码字节不变。

| 项 | 内容 | 评估结论 |
| --- | --- | --- |
| E1 | `in`/`out` | **不可迁移**。生成器的 `/n` GPR 形式只接受 `void` 或单个 `imm`；`out` 的端口立即数在第一位（引擎硬编 `imm_idx = nops-1`）；`al`/`dx`/`eax` 三个固定寄存器词不存在；`in ax, dx` 需**强制**发 `66`，而规格只有抑制开关 `N66` |
| E2 | 描述符指令（`sgdt`/`sldt`/`smsw` 等） | **可迁移但不做**。`r16/m16` + `GPR.N66` 能复现字节，`smsw` 需拆两行，`sgdt` 用 `m` 会放宽显式宽度；诊断文案必然退化为通用措辞，与「诊断不变」前提冲突 |
| E3 | 字符串指令（`movs`/`stos`/`lods`/`cmps`/`scas` 的 b/w/d/q） | **可迁移但收益边际**。20 个 `FIXED` 行即可，字节与个数诊断都能不变（空表行须排在同名 SSE 形式之后）；但 `rep` 的 `mn→cond` 表仍须保留，净删代码有限 |

三项共同的成本是**诊断质量**：手写路径的定制文案比通用引擎的「operand N of 'x' must be …」更贴近用户错误，逐条对齐需给数据行加文案钩子。若将来重启，前置条件是「允许文案变更并同步 Golden」或「先加数据驱动文案钩子」。评估中顺带发现 SLDT/STR/SMSW 的 16 位形式缺 `66`（BUG-012，字节与 NASM/iced 不一致），待决策修复。

技术细节与实测证据见 `design-insn-tables.md` §5「E」条。

## 8. 任务组 G：16 位模式与 8086 支持（G1、G2、G3、G5、G6 已完成）

**目标**：让 `lang` 前端能产出 16 位代码（8086 系），服务 `.COM`/引导扇区一类实模式程序；64 位模式的字节零变化。

| 项 | 内容 | 状态 |
| --- | --- | --- |
| G1 | 位宽基础设施与 8086 基础指令：`bits 16|64` 伪指令、16 位寻址（SDM 表 2-2）、操作数大小前缀随位宽、rel16 分支、段寄存器（`mov`/`push`/`pop`）、8086 无操作数指令、`loop`/`jcxz`、`cpu` 按位宽门控 | ✅ 已完成（2026-11-18；`fs`/`gs` 与
寄存器级 `cpu` 层级由 TC-017 / ADR-0017 同日补上） |
| G2 | 段超越前缀（`es:[bx]`）与远指针（`jmp 0x1234:0x5678`、`call far`、`les`/`lds`） | ✅ 已完成（TC-002 / ADR-0009 + TC-006，2026-11-18：段前缀、远指针与近间接 `FF /4`/`FF /2` 全部落地） |
| G3 | 8086 短编码形式（`inc ax` 用 `40`、`xchg ax, bx` 用 `93`、`A0`–`A3` moffs、累加器短形式 `04/05/0C/0D/...`）与别名（`retn`/`loopz`/`loopnz`） | ✅ 已完成（TC-009 / ADR-0012，2026-11-18：只在 `bits 16` 生效，`bits 64` 字节零变化；对拍矩阵 `same` 210→240、`len` 53→26；
`moffs` 的符号偏移由 TC-016 / ADR-0016 同日补上，每处省 1 字节） |
| G4 | 32 位模式（`bits 32`）：默认操作数 32、默认地址 32、无 REX、`67`/`66` 前缀、`push imm` 的 `68 id`、`pusha`/`popa` 的模式默认宽度、jcxz 一族的地址尺寸、`moffs`/远指针/远间接的宽度随模式 | ✅ 已完成（S5a = TC-024，S5b = TC-025 / ADR-0024，2026-11-18：S5a 22 例目标表与 NASM 3.02 逐字节一致、S5b 13 例同样一致；`test_lang_asm` 7664 → 7806；`bits 16`/`bits 64` 既有字节零变化。仍留 `bits 64` 的 moffs 一件明确不做的事；短形式择优已由 TC-026 / ADR-0025 落地，见 ADR-0024 §8.4） |
| G5 | 8086 目标的编码正确性（ADR-0010）：`i80186` 能力档与 186 专有形式门控、`D0`/`D1` 隐式 1 形式（`n1` 后缀）、缺失助记符与别名（`rcl`/`rcr`/`sal`/`xlatb`/`repz`/`repnz`） | 已完成（TC-003 门控、TC-004 `D0`/`D1`、TC-005 助记符，2026-11-18；186 专有形式里的最后一条 `enter` 由 TC-019 / ADR-0019 补上，同为 `i80186`） |
| G6 | 8086 侧的能力边界与长分支：`0F`/`0F38`/`0F3A` 映射级门控（整段 80286 空间在 `cpu 8086` 下不存在）、286 以上助记符的行级 feature 标注、长条件分支在无 386 时展开为「取反短跳 + `jmp rel16`」 | ✅ 已完成（TC-010 / ADR-0012 D2/D3，2026-11-18：`len` 与 `nasm_err` 两类缺口归零；对拍矩阵 `same` 240→275、`len` 26→0） |

**边界**：G 组只做「能正确产码」，不改语法里的既有语义；`bits` 是新增伪指令，默认值保持 64，因此现有源码与全部 Golden 不受影响。

## 9. 任务组 H：开发工具输出（H1 已完成）

**目标**：让汇编结果可被人核对——把每条语句与它产出的字节、地址对上。清单只读汇编器的既有布局信息，不改变任何输出字节。

| 项 | 内容 | 状态 |
| --- | --- | --- |
| H1 | 清单（listing）：`-l/--list <file>` 写清单文件（`-` 为标准输出），逐语句列出行号、段内地址、机器码字节与规范化源码；含表头与段切换标记，超 8 字节续行；地址列宽随位宽；仅限 `--frontend=lang`，与 `--emit-asm`/`--dump-tokens` 互斥，不得与 `-o` 同文件或同为 stdout | ✅ 已完成（2026-11-18） |

**边界**：清单是派生输出，不参与布局决策；`LangAsmOptions.listing` 为 NULL 时零额外开销（不分配记录数组）。格式定义见 `../design-frontends.md` §2.1。未做项：符号表/交叉引用附录。

**补测记录（同日）**：H1 落地后补测时发现同文件保护对「尚未创建的目标文件」无效（`outfile_same` 依赖两侧 stat 成功），`-o a.bin -l a.bin` 会让清单覆盖二进制；新增 `outfile_same_path` 修正，并以 golden `golden_lang_list_same_output` 钉住。CLI 诊断现有 7 条失败用例覆盖：缺 lang 前端、`--emit-asm`/`--dump-tokens` 互斥、同 stdout、同文件、重复 `-l`、空文件名。

## 10. 任务组 F：性能改进（已完成）

- **F1**：`reg_lookup` 线性查找 → 生成期排序索引 + 二分（ADR-0029）。实测 Release 200k 行合成负载：`int` 画像 0.752s → 0.574s（−23.7%），`vec` 画像 0.894s → 0.595s（−33.4%）。
- **F2**：**已测量，结论是不改**。插桩计数显示形式匹配每语句只检查 4.67 个 form（最热的 `mov` 13 个），属噪声级；而这条链承载 ADR-0019/0020/0024 的模式判定，改动风险远大于收益。后人不必重测。
- 基线脚本 `tools/bench/bench_assemble.py`（不入 CTest，口径见 ADR-0029 §4）。
- 不引入完美哈希（生成复杂、收益未验证，与「简单优先」冲突）。

## 11. 每批次通用执行规范

操作步骤与核对命令见 [`../guide-add-instruction.md`](../guide-add-instruction.md)；强制要求见 [`../testing.md`](../testing.md) §1.1 与[`../process/definition-of-done.md`](../process/definition-of-done.md)。

1. **数据批次流程**：改 `insns.dat` → 重新生成 → 检查 diff 只含预期变化→ `check_insn_tables.py` → 先写失败用例 → 实现 → 全套测试。
2. **交叉核对**：NASM 与 iced-x86 双核对；EVEX 行覆盖三种宽度与 disp8 边界。8086/16 位相关的改动跑入库对拍矩阵 `tests/compare_nasm/nasm_diff.py`（CTest: `nasm_diff_8086`），缺口修掉后同步改脚本里的期望标签。
3. **测试覆盖**：正例、负例、交互（装饰符×宽度×前缀）、回归。
4. **文档同步**：`syntax-v0.1.md` §9.5/§9.6、`design-insn-tables.md` 实施记录、`high-level-design.md`（模块能力变化时）。
5. **提交**：每批次一个独立提交，格式见 `AGENTS.md` §9。
6. **报告**：按 `../process/definition-of-done.md` §7 输出。

## 12. 后续阶段展望与在办阶段

**P17 已进入实施**（本节第一条，三张卡已落地）；其余为展望，不承诺时间，启动前需各自先补设计文档。

- **P17 交互式调试器体验（在办，2026-11-28 起）**：范围是 `tatum-dbg` 的**输入与显示**——真终端里的行编辑、粘贴、重绘与配色。不改命令集语义（`A/D/O/B/W/Q/?`）、不改任何产物字节、不改 `LeReadLine` 的外部签名；执行（`G`/`T`/`R`）原本不在项目定位内，ADR-0112 于 2026-11-29 经用户批准后，`T`/`R` 的 16 位整数子集移入 P18（TC-159），P17 本身仍只管输入与显示。
  - **已落地**：TC-150 / ADR-0104 系修 BUG-027（折行重绘残影——先按上次行数清旧画面再画，每轮重取列宽）；TC-152 / ADR-0108 把 Windows raw 输入改走VT 字节流（`ENABLE_VIRTUAL_TERMINAL_INPUT` + `ReadFile(CONIN$)`），与 POSIX 共用同一个字节解析器 `le_read_key_stream()`，初始化失败退回原生，并在同批修 BUG-029（UTF-8 首字节把宽度算多 1）；TC-153 / ADR-0109 把粘贴里的换行变成**行边界**（会话内 FIFO 上限 256 行，粘贴仍不触发送出，缓冲内不含 `\n`）；TC-154 / ADR-0110 在排队行首显示灰色 `n/total`，宽度并入 `layout()`/`seg_end()` 共用的起始列，§D7 要求提交/取消/EOF 切换行前先重绘回无提示形态；TC-156 / ADR-0111 把队列饱和时的收尾从「新开一行合并成空格」改为**整行丢弃 + 保序 + `warning[DB011]`**（旧行为把第 257 行之后全并成一行，甚至抢在已排队的 256 行之前送出，见 BUG-030）。真终端回执：`BUG-028`、三行粘贴与提示在 Windows Terminal 与 legacy conhost 均通过（conhost 也接受该 VT 旗标，推翻了此前「conhost 只能逐行送出」的判断）。
  - **未完成（已登记，不单独排卡）**：`auto` 降级 / `DB010` / `CL024`真终端分支无测试环境（2026-12-05 用户回执「C 没有测试环境」，确定性探针字节证据仍在，不宣称真终端回执）。Linux 真终端清单 1–13 与 legacy conhost 双终端同序列运行收到 2026-12-05 回执「AB 都正常」，含粘贴空行与 `Ctrl-C` 丢弃剩余行两条边界；未提供终端名与版本。
  - **边界**：提示是主题角色 `hint`（默认 `90`），不是 CLI 开关；配色走既有主题体系，不新增配置键；所有改动必须守住「管道输入零 `ESC`」与「重定向流逐字节不变」两条硬验收。
- **P18 离线执行引擎（已完成，2026-11-29 起）**：由 ADR-0112 授权，设计见 `docs/design-execution-engine.md`。TC-159 交付 16 位整数白名单的单步 `T` 与寄存器查看/设置 `R`（DB012）；TC-160 扩到 32/64 位整数并实现 `G` 连续执行（DB013）；TC-161 补完 `E`/`P`/`F` 命令并统一 `D` 的数据源；TC-162 交付条件断点与内存观察点（ADR-0113）。向量、系统 I/O 与 JIT 不在授权内。
- **P19 指令覆盖审计（已完成，2026-11-30 起）**：由 ADR-0115 授权、TC-163 实施。现行三判据只覆盖已选语料，本阶段以 NASM 3.02 手册 Appendix F 为手册层级候选全集，用固定操作数模板做黑盒双重汇编（`nasm` 与 `tatum --syntax nasm` 两边都编），产出「NASM 接受、tatum 拒绝」的候选清单与三类计数；`tools/probes/audit_insn_coverage.py` 支持 `--check` 复核，报告落在 `comparison/`。只读产出：不加指令，三判据不变；补码要另开 ADR/TC，按逐条判据走。**首批补码 TC-164 / ADR-0116 已落地**：20 条 SSE 谓词比较别名（`cmp<cc>{ps,pd,ss,sd}`）在源码层注入 imm8 并复用基础指令编码，判据是与 NASM 3.02 逐字节相同。
- **P20 补码（已完成，2026-11-30 起）**：按 ADR-0115 D5「候选不等于缺陷，补码须另开卡」逐批处理审计候选。首批 TC-165 / ADR-0117 补 8 个近似倒数与倒数平方根形式（`0F 52/53` 的 SSE 与 VEX 形态），只加 `insns.dat` 数据行与访存分类，反汇编随唯一源自动获得解码；第二批 TC-166 / ADR-0118把 SSE 谓词别名扩到全族（传统 8 短名 ×4 + VEX 45 token ×4，含 k 目的形式），实现从静态表改成「前缀解析 + 谓词表」；第三批 TC-167 / ADR-0119 补 `pcmpgtq` 全族（SSE4.2 两操作数与 VEX 三操作数，2 行数据 + 1 条访存分类）；同批探针发现的诊断缺陷由 TC-168 / ADR-0120 / BUG-031 收口（内存缺显式尺寸改报 `AS119`，与 VEX 形态同口径）；第四批 TC-169 / ADR-0121 补 PCLMULQDQ 的 8 个别名（4 个传统名 + 4 个 `v` 名），纯源码层注入固定 imm8，`insns.dat`/生成器/反汇编零改动；第五批 TC-170 / ADR-0122 补x87 的 `fstcw`/`ficom`/`ficomp`/`fbld`/`fbstp`（7 行 + 新类型词 `m80`），并修 WAIT 的 `0x9B` 排在 `0x67` 之后的前缀序缺陷（BUG-032）。第六批 TC-171 / ADR-0123 补 VEX 遗留移动与 MXCSR状态族（`vmovhlps`/`vmovlhps`/`vmovhpd`/`vmovhps`/`vmovlpd`/`vmovlps` /`vmovntdqa`/`vmaskmovdqu`/`vldmxcsr`/`vstmxcsr`，14 行数据，全部 VEX.128、门控 `avx`；两操作数缩写沿用 `--syntax nasm` 的省略中位规则）。第七批 TC-172 / ADR-0124补系统新指令小族（`rdpid`/`cldemote`/`movdiri`/`ptwrite`/`senduipi`/`umwait`/`tpause`/`lkgs`，13行数据，全部传统前缀；新增 7 个 CPUID 粒度扩展键，`[isa]` 达 64/64；随后 TC-173 / ADR-0125 把 `CpuFeat` 扩到 128 位，解除 64 键上限）。第八批 TC-174 / ADR-0126 补「操作数即地址」的三条（`umonitor` 与 `movdir64b`/`enqcmd`/`enqcmds`，各 r16/r32/r64 + `m512`，共 12 行）：传统 SSE 编码规格新增 `A16/A32/A64`地址尺寸限定符（复用 `InsnForm.ia`），类型词新增 `m512`，汇编器补地址尺寸一致性校验（`AS258`）与纯寄存器形式的 `0x67`，反汇编按 `ia` 选行；新增第 65 个扩展键 `enqcmd`。第九批 TC-185 / ADR-0129 补 AVX-512 整数五族（29 个助记符 / 37 行：DQ 位逻辑 `vpandq/vpandnq/vporq/vpxorq`、`vpermw`、VBMI2 的 `vpcompressb/w`/`vpexpandb/w` 与双寄存器移位 `vpshld*`/`vpshrd*`、BITALG/VPOPCNTDQ `vpopcntb/w/d/q`、VNNI `vpdpbusd/ds/vpdpwssd/ds`）。EVEX 元组新增 `T1`（字节族 `disp8×1`），`mem_analyze()` 的「不压缩」哨兵由 1 改为 0（对既有行语义等价）；新增 4个扩展键（`avx512vbmi2`/`avx512bitalg`/`avx512vpopcntdq`/`avx512vnni`，`[isa]` 69）并挂到 `icelake`/`sapphirerapids`/`zen4`；`0F38 8D` 的 W 位区分 `vpermb`/`vpermw`，`vpexpand*` 无存储形式（SDM、NASM 与 iced 三方一致）；审计候选 301 → 272。第十批 TC-186 / ADR-0130 补AVX-512 浮点四组（20 个助记符 / 24 行：插入/抽取通道`vinsert{f32x4,f32x8,f64x4,i32x4,i32x8,i64x2,i64x4}` 与对应 `vextract*`、修约 `vfixupimmps/pd`（含广播）、标量 `vrcp14ss/sd` 与 `vrsqrt14ss/sd`）：128 位通道源 `T16`、256 位 `T32`，`i64x2` 有 L1/L2 两档，标量按元素字节 `T4/T8`；复用既有 `EVEX.L1/L2`、`NDS`、`/s`、`+ib` 与全部类型词，生成器/编码器/反汇编器零改动；审计候选 272 → 259（7 个抽取助记符不在模板覆盖内，另见 ADR-0130 §3）。第十一批 TC-187 / ADR-0131 补三组打包族的标量对应形式（6 个助记符 / 6 行：`vfixupimmss/sd`、`vfpclassss/sd`、`vgetmantss/sd`）：标量 `vgetmant` 的操作码是 `0F3A:27`（不是打包的 `26`），`ss`/`sd` 用 W0/W1 与元素字节 `T4/T8`，`vfpclass` 无 `NDS`（`k` 目的三操作数）；同批修 BUG-037（`vrcp28sd`/`vrsqrt28sd` 的 sd 元组 `T4`→`T8`）。生成器/编码器/反汇编器零改动；审计计数不变（模板未覆盖 `k` 目的与标量 imm8 形态）。第十二批 TC-188 / ADR-0132 补 VEX 修约与 EVEX 无符号转换（8 个助记符 / 12 行）：`vroundss/sd`（`VEX.NDS.66.0F3A:0A/0B` 四操作数 + `imm8`）、`vroundps/pd`（`VEX.66.0F3A:08/09`，`vx` 覆盖 128/256，无 EVEX 形态）、`vcvt{s,d}2usi`（`EVEX.LIG.NM.ER.F{3,2}.0F:79`）与 `vcvtt{s,d}2usi`（同前缀 `78` + `SAE`），W0/W1 区分目的 `r32`/`r64`、元组 `T4`/`T8`；AVX10.2 的 4 条饱和转换需 EVEX map 5，留待 AVX10 批次；同批记 BUG-038（NASM 3.02 漏登记这两族的 `{er}`/`{sae}` 装饰符）。审计候选 259 → **255**。第十三批 TC-189 / ADR-0133 打通 **EVEX map 5/6** 并补 AVX10 FP16/BF16基础算术（15 个助记符 / 23 行）：规格/生成器新增 `M5`/`M6` 映射，反汇编 `parse_evex()` 改读 P0 低三位、只拒 `0/4/7` 与 bit3，`BUCKET_MAPS` 4→7；新增 2 字节广播类型词 `m16bcst`（`T2`，`[rax+2]`→`01`、`[rax+4]`→`02`）与两个 CPUID 键 `avx512fp16`/`avx512bf16`（`[isa]` 69→71，`sapphirerapids` 双键、`zen4` 仅 BF16）；数据为 FP16 的`vadd/sub/mul/div/max/min/sqrt` 的 `ph`/`sh`（packed NP、标量 F3，`ER` 与裸 `SAE` 分开）与 `vdpbf16ps`（`0F38`+F3，含 `m32bcst`）；同批记 BUG-040（NASM 3.02 把 FP16 标量/16 位广播按 4 字节元组算 disp8）。审计两侧成功 1023 → 1028、候选 255 → **250**。第十四批 TC-190/TC-191 / ADR-0134补 **AVX512-FP16 向量转换与 FMA**（52 个助记符 / 180 个形式）：22 个转换按 A–E 五种宽度形状各展开 3 条非广播 + 3 条广播，元组按内存一侧取，广播用 `BC2/4/8/16/32` 区分；30 个 FMA 用 6 个 `$group` 压成 48 个形式（map 6、66、W0，`ph` 带 `m16bcst`/`T2` 广播与 `ER`，`sh` 为 `LIG`/`m16`）；生成器只新增 `BC32`，编码器/反汇编器零改动；同批记 BUG-041（NASM 3.02 的 5 条 128 位广播、`vcvtuqq2ph` 全部广播与两条无符号 ER 缺口）。形式 2623 → **2803**、助记符 1319 → **1371**；审计候选 250 → **213**（两侧成功 1028 → 1065，未定 599 不变：模板只覆盖 37 个新形式）。第十五批 TC-192 / ADR-0135 补 **AVX512-FP16标量转换**（10 个助记符 / 20 个形式）：四个浮点互转 `vcvtsh2ss`/`vcvtss2sh`/`vcvtsh2sd`/`vcvtsd2sh`为 `NDS` 三操作数（map 6 NP / map 5 NP、F3、F2，W1 仅 `vcvtsd2sh`），六个整数互转 `vcvtsh2si/usi`、`vcvttsh2si/usi`、`vcvtsi2sh`/`vcvtusi2sh` 写 `NM`，整数源再按 `m32!`/`m64!` 与 `r32`/`r64` 拆行；全部 `EVEX.LIG`，W 位选 32/64 位；不新增类型词、CPUID 键与诊断码。形式 2803 → **2823**、助记符 1371 → **1381**；审计 1065/213/599 不变（模板未覆盖三操作数与 GPR 目的形态）。第十六批 TC-193 / ADR-0136补 **AVX10.1/10.2 FP16/FP8 转换**（26 个助记符 / 78 个形式）：`vcvt2ps2phx`（AVX10.1 双源），AVX10.2 的 13 个 FP8 转换（含双源、偏置与 `vcvthf82ph`）与 12 个饱和整数转换（PH/PS/BF16 → int8）；新增版本化能力键 `avx10-1`（父 `avx512f,avx512vl`）与 `avx10-2`（父 `avx10-1`），`[isa]` 71 → **73**，不新增型号预设；FP8 只收掩码，饱和转换仅 L2 寄存器行带 `ER`/`SAE`（BF16 无）。形式 2823 → **2901**、助记符 1381 → **1407**；审计两侧成功 1065 → **1082**、候选 213 → **196**、未定 599。`iced-x86` 1.22 不能解码本批字节，逐字节以 NASM 3.02 + SDM 字段表为准。第十七批 TC-194 / ADR-0137 补 **AVX512-BF16 转换与 AVX-NE-CONVERT**（8 个助记符 / 18 个形式）：`vcvtne2ps2bf16`、`vcvtneps2bf16` 走 EVEX（掩码 + `m32bcst` 广播，无 ER/SAE）；`vcvtne{e,o}bf162ps`、`vcvtne{e,o}ph2ps`、`vbcstnebf162ps`、`vbcstnesh2ps` 是 VEX 128/256、源仅内存。新增能力键 `avxneconvert`（父 `avx`），`[isa]` 73 → **74**，只挂 `sapphirerapids`；NASM 专有拼写 `vbcstnebf16ps` 不登记。形式 2901 → **2919**、助记符 1407 → **1415**；审计两侧成功 1082 → **1090**、候选 196 → **188**、未定 599。本批字节 iced-x86 1.22 可解码，恢复 NASM + iced 双判据。第十八批 TC-195 / ADR-0138 补 **AVX10.2 浮点非转换**（42 个助记符 / 76 个形式）：BF16 算术与比较 30 条（含 `vminmaxbf16` 与 12 条 BF16 FMA）、`vminmaxps/pd/ph/ss/sd/sh` 6 条、`vcomxss/sd/sh` 与 `vucomxss/sd/sh` 6 条；全部复用 `avx10-2`，不新增能力键。BF16 收掩码与 `m16bcst` 广播但不收 ER/SAE；VMINMAX 只收裸 `{sae}`（打包仅 512 位）；VCOMX 为 `NM.SAE` 两操作数。形式 2919 → **2995**、助记符 1415 → **1457**；矩阵 724 → **774**（750 条 `same`）；审计两侧成功 1090 → **1104**、候选 188 → **174**、未定 599。iced 1.22 对本批全部 `(bad)`，判据为 NASM 3.02 + SDM 元组规则；NASM 的 16 位 disp8 刻度缺陷另记 BUG-042。第十九批 TC-196 / ADR-0139 补 **AVX10.2 整数 VNNI 与媒体**（14 个助记符 / 29 个形式）：VNNI-INT8 六条、VNNI-INT16 六条、`vdpphps` 与 `vmpsadbw` 的 VEX 128/256 + EVEX 三行；新增 `avx10vnniint8`/`avx10vnniint16` 两键（父 `avx10-2`），`[isa]` 74 → **76**。形式 2995 → **3024**、助记符 1457 → **1471**；矩阵 774 → **803**（779 条 `same`）；审计 1104 / 174 / 599 不变。其余候选（x87 剩余族、TBM、XOP、KeyLocker、`movrs`、`prefetchit0/1`、AMX、AVX-VNNI-INT8/16 的 VEX 族与零扩展拷贝等）按族另开 ADR/TC。第二十批 TC-197 / ADR-0140 补 **AVX-512 FP16 遗留非转换**（10 个助记符 / 14 个形式）：`vcomish`/`vucomish`、`vreduce(ph/sh)`、`vrndscale(ph/sh)` 与`vfcmulc/vfmulc(ph/sh)`，全部复用 `avx512fp16`；形式 3024 → **3038**、助记符 1471 → **1481**；矩阵 803 → **822**（798 条 `same`）；审计候选 174 → **169**、两侧成功 1109。其余 FP16 遗留（`vgetexpph` 等）、复数 FMA、TBM/XOP、KeyLocker、AMX 按族另开 ADR/TC。第二十一批 TC-198 / ADR-0141 补 **HINT_NOP 保留 NOP族**（23 个助记符 / 69 个形式）：`hint_nop21`～`hint_nop43` 各 3 宽度，空能力键、xref `a`；形式 3038 → **3107**、助记符 1481 → **1504**；矩阵 822 → **835**（811 条 `same`）；审计候选 169 → **146**、两侧成功 1132。生成器放行助记符中的 `_`。第二十二批 TC-199 / ADR-0142 补 **XSAVE64 遗留与MOVRS/PREFETCH 小族**（8 个助记符 / 11 个形式）：XSAVE64 四条挂 `xsave`，`prefetchit0/1`/`prefetchrst2`/`movrs` 挂新增的 `prefetchi`/`movrs` 键；形式 3107 → **3118**、助记符 1504 → **1512**、键 76 → **78**；矩阵 835 → **847**（823 条 `same`）；审计候选 146 → **138**、两侧成功 1140。其余候选（AVX-VNNI VEX 族、零扩展拷贝、TBM/XOP、KeyLocker、AMX）按族另开 ADR/TC。P20 前置 TC-200 / ADR-0143 先补 NASM `{vex}` 语句前缀：NASM 方言强制选 VEX（`.kind == 0`）形式，新增 `AS259`，不改指令表/能力键，审计候选仍 138；矩阵 847 → **851**（827 条 `same`）。第二十三批 TC-201 / ADR-0144 补 **AVX-VNNI VEX 族**：16 助记符 / 16 形式（手册 32 个 xmm/ymm 形态由 `vx` + VEX.L 覆盖），新增 `avxvnni`/`avxvnniint8`/`avxvnniint16` 三键并给四个型号预设加 `avxvnni`；VEX 行置于 EVEX 之后，默认字节不变，`{vex}` 取 VEX。形式 3118 → **3134**、助记符仍 1512、键 78 → **81**；矩阵 851 → **887**（863 条 `same`）；审计因模板缺三向量操作数而候选 138 / 未定 599 不变。第二十四批 TC-202 / ADR-0145 补 **零扩展部分向量拷贝**：四行（`vmovd xmm,xmm`、`vmovw xmm,xmm`、`vmovw xmm,r16/m16`、`vmovw r16/m16,xmm`），全部挂现有 `avx10-2`，xref 新增 `vmovw w r`，不改能力键/型号/源码；F3 区分向量源与既有 EVEX(66) 的 r/m 源。形式 3134 → **3138**、助记符 1513、键仍 81；矩阵 887 → **900**（876 条 `same`、2 条既有登记 `diff`、4 条 `gap`、不符 0）；审计两侧成功 1140 → **1142**、候选 138 → **136**、未定 599。掩码 VMOVW（F.1.103）另开 ADR/TC。第二十五批 TC-203 / ADR-0146 补 **AVX-512 FP16 遗留非转换（第二批）**：11 助记符 / 20 形式（`vgetexpph`/`vgetexpsh`/`vscalefph`/`vscalefsh`/ `vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh`/`vfpclassph`/`vfpclasssh`/`vmovsh`），全挂既有 `avx512fp16`；这批在 **MAP6**（`P0=F6`），`vfpclassph/sh` 用 NP 前缀。`vgetexpsh` 按 SDM 三操作数登记；旧 `vgetexpss/sd` 的两操作数口径登记为既有已注册偏离、另案评估。`vrcp*`/`vrsqrt*` 按 SDM 不收 NASM 多给的 `{sae}`。形式 3138 → **3158**、助记符 1514、键仍 81；矩阵 900 → **921**（897 条 `same`、不符 0）；审计 1142 / 136 / 599 均不变（模板未覆盖这批形态）。第二十六批 TC-204 / ADR-0147 补AVX-512 FP16 收尾的 4 个助记符 / 6 个形式（`vgetmantph` 两行、`vgetmantsh` 按 SDM 三操作数、`vcmpph` 两行与 `vcmpsh`；`vgetmant*`/`vcmpph` 用 NP、`vcmpsh` 用 F3，`{sae}` 只在 512/标量，广播 T2）。形式 3158 → **3164**、助记符 1528、键仍 81；矩阵 921 → **942**（918 条 `same`、不符 0）；审计 1142 / 136 / 599 均不变。第二十七批 TC-205 / ADR-0148 补 **AVX10.2 饱和转换与 AVX-512F 无符号转换**（14 个助记符 / 44 个形式）：`vcvttpd2{dqs,qqs,udqs,uqqs}`、`vcvttps2{dqs,qqs,udqs,uqqs}`与标量 `vcvttss/sd2{sis,usis}` 挂既有 `avx10-2`，`vcvtps2udq`/`vcvttps2udq` 挂既有 `avx512f`；收窄/加宽显式 `L0/L1/L2`、同宽复用 `TFV`、广播 `BC2/4/8`，512 行按 SDM 标 `SAE`/`ER`；形式 3164 → **3208**、助记符 1542、键仍 81；矩阵 942 → **979**（955 条 `same`、不符 0）；审计两侧成功 1142 → **1156**、候选 136 → **122**、未定 599。第二十八批 TC-206 / ADR-0149 补 **HINT_NOP 前半段**（20 个助记符 / 60 个形式）：`hint_nop1`～`7` 落 `0F18 /1`～`/7`、`hint_nop8`～`15` 落 `0F19 /0`～`/7`、`hint_nop16`～`20` 落 `0F1A /0`～`/4`，三宽度各一行，空能力键、xref 记 `a`；与既有 prefetch 行按行序裁决，往返字节不变；形式 3208 → **3268**、助记符 1562、键仍 81；矩阵 979 → **1010**（986 条 `same`、不符 0）；审计 1156 / 122 / 599 均不变。第二十九批 TC-207 / ADR-0150 补 **掩码 VMOVW 加载方向**：把既有 `vmovw xmm,r16/m16` 的 `NM` 去掉，支持 `{k}{z}`（生成器禁止同签名重复行，故单行改写）；存储与向量-向量方向保持 `NM`；形式仍 3268、助记符仍 1562；矩阵 1010 → **1016**（992 条 `same`、不符 0）；审计 1156 / 122 / 599 不变。第三十批 TC-208 / ADR-0151 补 **x87 零操作数隐式形式**：22 个助记符各 1 条 `void FIXED.<bytes> -`（字节全部按 NASM 3.02 实测），`fld`/`fst`/`fstp` 的 xref 键改写为 `:1`；形式 3268 → **3290**，矩阵 1016 → **1038**（1014 条 `same`、不符 0），审计候选 122 → **102**。第三十一批 TC-209 / ADR-0152 补 **HINT_NOP 收尾**（21 个助记符 / 63 个形式）：`hint_nop0` 落 `0F18 /0`、`hint_nop44`～`47` 落 `0F1D /4`～`/7`、`hint_nop48`～`55` 落 `0F1E /0`～`/7`、`hint_nop56`～`63` 落 `0F1F /0`～`/7`，三宽度各一行，空能力键、xref 记 `a`；接受范围判据升格为 NASM 3.02 实际接受集 0～63（实测拒绝 `hint_nop64`）；形式 3290 → **3353**、助记符 1583；矩阵 1038 → **1070**（1046 条 `same`、不符 0）；审计 102 / 599 不变。第三十二批 TC-210 / ADR-0153 补 **XOP 编码种类地基与TBM/LWP**（11 个助记符 / 22 个形式）：新增 `kind=11`（`8F` + map 8/9/10）与生成器 `XOP.<flags>.<pp>.M9:<opc>/<ext>` 规格，反汇编按第二字节低 5 位 ≥ 8 识别 XOP、复用 `render_kind0`、`BUCKET_MAPS` 7→11；TBM 9条（`blcfill`/`blci`/`blcic`/`blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`）与 LWP 2 条（`llwpcb`/`slwpcb`），新增 `tbm`/`lwp` 两键；形式 3353 → **3375**、助记符 1594、键 81 → **83**；矩阵 1070 → **1091**（1067 条 `same`、不符 0）；审计两侧成功 1176 → **1187**、候选 102 → **91**、未定 599。TC-211 / BUG-043 收口 XOP 批遗留的 `bits 32`/`16` 下 r64 匹配缺口：在 `dispatch_insn` 统一入口对 `kind=0/6/11` 的 `OP_REG` 通用寄存器补模式门（非64 位模式宽度 8 报 `AS185`），`m64` 内存形式与 SSE 的具体诊断不变；`test_lang_asm` 12032 → **12050**，矩阵与审计不变。第三十三批 TC-212 / ADR-0154 补 **XOP 向量族**（31 个助记符 / 47 个形式）：`vfrczps/pd`（`vx,vx/mvx`，map 9 `80/81`）、`vfrczss/sd`（`m32`/`m64`，`82/83`）、`vphadd*` 12 条与 `vphsub*` 3 条（`xmm,xmm/m128`，`C1-C3/C6-C7/CB/D1-D3/D6-D7/DB/E1-E3`）、`vprotb/w/d/q` 各 3 行（rmv=`NDS3` W0、rvm=`NDS.W`、imm8=map 8 `C0-C3+ib`）、`vpsha*`/`vpshl*` 各 2 行（rmv/rvm，无立即数形式）；新增 `xop` 键（`CPUID 8000_0001H:ECX[11]`）并挂 4 个 F15h 型号，`[isa]` 83→**84**；两操作数简写由 ADR-0074 D3 自动生效，反汇编复用 `kind=11` 零改动；形式 3375→**3422**、助记符 1594→**1625**；矩阵 1091→**1118**（1094 条 `same`、不符 0）；审计两侧成功 1187→**1218**、候选 91→**60**、未定 599。第三十四批 TC-213 / ADR-0155 补 **XOP 比较族**（8 个助记符 / 8 个形式）：`vpcomb/w/d/q`（map 8 `CC`–`CF`）与 `vpcomub/uw/ud/uq`（`EC`–`EF`），统一 `xmm,xmm,xmm/m128,imm8`、`XOP.NDS.NP.M8:<opc>/r+ib`，挂既有 `xop` 键；省略第二源由 ADR-0074 D3 自动生效，反汇编复用 `kind=11` 零改动；形式 3422→**3430**、助记符 1625→**1633**；矩阵 1118→**1131**（1107 条 `same`、不符 0）；审计计数 1218/60/599 不变（试探模板无四操作数形态）。第三十五批 TC-214 / ADR-0156 补**XOP `/is4` 四操作数族**（14 个助记符 / 16 个形式）：`vpcmov`（map 8 `A2`，`vx` 共享 128/256）与 `vpperm`（`A3`，128 位）各 W0/W1 两行、12 条 `vpmac*`（`85/86/87/8E/8F/95/96/97/9E/9F/A6/B6`）仅 W0，第四寄存器在 `imm8[7:4]`（新增 `IS4` 旗标与 `InsnForm.is4`，编码器/反汇编按 W 定位）；形式 3430→**3446**、助记符 1633→**1647**；矩阵 1131→**1143**（1119 条 `same`、不符 0）；审计 1218/60/599 不变。第三十六批 TC-215 / ADR-0157 补 **TBM `bextr` 立即数形式**（2 个形式，`XOP.L0[.W].NP.M10:10/r+id`，生成器新增 `+id` 后缀与 `imm32` 类型词）；形式 3446→**3448**，矩阵 1143→**1150**（1126 条 `same`、不符 0），审计 1218/60/599 不变。第三十七批 TC-216 / ADR-0158 补 **Intel Key Locker**（11 个助记符 / 11 个形式，`F3 0F 38` 传统映射；新增类型词 `m384` 与能力键 `kl`/`aeskle`/`widekl`，挂 `tigerlake`/`alderlake`/`raptorlake`；C 代码零改动）；形式 3448→**3459**，矩阵 1150→**1166**（1142 条 `same`、不符 0），审计 1218/60/599→**1229/49/599**。第三十八批 TC-217 / ADR-0159 补 **Intel AMX**（25 个助记符 / 25 个形式，新增 `tmm` 寄存器类、`tmm`/`m512sib` 类型词、VEX `B64`/`MAP5` 与 `R0` 固定 ModRM；能力键 87→**94**，`sapphirerapids` 只挂 `amx-tile`/`amx-int8`/`amx-bf16`）；形式 3459→**3484**，矩阵 1166→**1197**（1173 条逐字节相同、不符 0），审计 1229/49/599→**1231/47/599**。第三十九批 TC-218 / ADR-0160 补 3 条AMX-COMPLEX/AMX-TF32（`tcmmimfp16ps`/`tcmmrlfp16ps`/`tmmultf32ps`；实测 NASM 3.02 可汇编，更正本批前的「NASM 不认」前提；键 94→**96**，不挂型号），形式 3484→**3487**，矩阵 1197→**1203**（1179 条逐字节相同、不符 0），审计计数不变（试探模板不含 `tmm` 操作数）。第四十批 TC-219 / ADR-0161 补 6 助记符 / 12 形式AMX-AVX512（`tcvtrowd2ps`/`tcvtrowps2bf16h/l`/`tcvtrowps2phh/phl`/`tilemovrow`；每个含 `zmm,tmm,r32` 与 `zmm,tmm,imm8`；首次在 EVEX 放行 GPR `vvvv`、tmm `rm` 与 `B64`；键 96→**97**，不挂型号），形式 3487→**3499**，矩阵 1203→**1219**（1195 条逐字节相同、不符 0），审计计数不变（试探模板不含 `zmm`+`tmm`）。第四十一批 TC-224 / ADR-0164 收口 AVX-512 EVEX 尾差（6 个 move 放开寄存器源、vpalignr EVEX、可变计数移位 xmm/m128，审计候选 47→44）；第四十二批 TC-225 / ADR-0165补 SHA512 / SM3 / SM4 指令族（8 个形式，新增 `sha512`/`sm3`/`sm4` 三键且不挂型号，审计候选 44→**43**、两侧成功 1234→**1235**）；第四十三批 TC-226 / ADR-0166 补Intel RAO-INT 指令族（`aadd`/`aand`/`aor`/`axor`，8 个形式，新增 `rao-int` 键且不挂型号，审计候选 43→**39**、成功 1235→**1239**）；第四十四批 TC-227 / ADR-0167 补 NASM别名（`movsxb`/`movsxw`/`movzxb`/`movzxw` 宽度固定别名、`salx`→`shlx`、`vbcstnebf16ps`→`vbcstnebf162ps` 纯改名）与 `movsxd r32`，形式 3519→**3520**，矩阵 1263→**1278**（逐字节相同 1254、不符 0），审计候选 39→**34**、成功 1239→**1244**。第四十五批 TC-228 / ADR-0168 收口 11 条前端候选：8 条空 `d*` 声明、1 条空 `org`、2 条独立 `o16`/`o32` 前缀行；`src/lang_asm.c` 三处改动、编码表与生成物零改动；矩阵 1278→**1296**（1272 条逐字节相同、不符 0），审计候选 34→**23**、成功 1244→**1255**，诊断调用点 883→**881**（码仍 504）。第四十六批 TC-229 / ADR-0169 补未来 ISA 三条：`urdmsr`/`uwrmsr`（SSE 0F38 F8，F2/F3 区分，`/s` 与 `/r` 方向相反）与 `vbitrev`（EVEX.M6:81/r.TFV，`vzx` 三档 + 掩码），新增 `avx512bmm` 键（双父级 `avx512f,avx512vl`，不挂型号）；形式 3520→**3523**、助记符 1707、键 101→**102**，矩阵 1296→**1307**（1283 条 `same`、不符 0），审计两侧成功 1258、候选 23→**20**、未定 599。第四十七批首批 TC-230 / ADR-0170 补 APX `push2`/`push2p`/`pop2`/`pop2p` 四条（EVEX map4，`NDD` + 固定 `/6`/`/0`，`B1` 固定 EVEX.b、`LIG` 免 VL 门控），新增 `apx` 键并放行生成器/`parse_evex()` 的 map4；形式 3523→**3527**、助记符 1711、键 102→**103**，矩阵 1307→**1313**（1289 条 `same`、不符 0），审计两侧成功 1262、候选 20→**16**。更正：这六条 APX 只需 EVEX map4 + REX2，不需 map12。第四十七批批次二 TC-231 / ADR-0171 补 `pushp`/`popp` 两条 REX2（新 kind=12，payload=`08|reg[3]`、操作码 `50|58+reg[2:0]`，反汇编单开 class 4 识别 `D5`），只做 R0–R15；助记符 1713、形式 3529，键 103 不变，矩阵 1313→**1319**（1295 条 `same`、不符 0），审计两侧成功 1264、候选 16→**14**。第四十七批批次三 TC-232 / ADR-0172 接 EGPR `r16`–`r31`：`regs.dat` 加十六个 r64 名字（`REGS[]` 212→**228**），map4 的 rm bit4 落 P0 bit3（非补码）、X3 恒 1，REX2 payload 扩到 `18/19`，反汇编只在 APX 上下文放行 `code > 15`，新增 `AS264` 拦下「EGPR 作内存基址/变址」（否则 `emit_modrm()` 只发 `code & 7` 会静默编错）；助记符/形式/键不变，矩阵 1319→**1330**（1306 条 `same`、不符 0），审计 1264/14/599 不变（模板只用 R0–R15）。第四十八批 TC-233 / ADR-0173 补`movsx`/`movzx` 的 r16 目的形式（`0F BF`/`0F B7` 各一行 `gpr16,rm16`），并删掉 `lang_asm.c` 里「SDM 无 r16,r/m16 形式」的硬编码拒绝（该断言不成立，SDM/NASM/字节三方一致），顺带修掉 `66 0F BF C3` 解成 `movsx eax, bx` 的往返断裂；形式 3529→**3531**，矩阵 1330→**1340**（1316 条 `same`、不符 0），审计 1268/10/599。剩余 10 条候选：`cvtsi2s*`/`vcvtsi2s*` 的缺省宽度（4 条，与 ADR-0122 D6 的口径绑定决策）、x87 `fiadd`/`ficom`（2 条，已登记意向偏离）、`bswap ax` / `lea eax,1` / `movabs eax,1`（3 条 NASM 放宽或改写）、`jmpe`（1 条真指令 `0F 00 /6`，无 CPU 支持）。
- **P9 目标文件输出**：**全部完成**。ELF64 ET_REL、COFF AMD64（`-f win64`，TC-053 / ADR-0045）、Mach-O x86-64（`-f macho64`，TC-055 / ADR-0047）共用一个 `LangObj` 中间表示；符号 `type` 指示符（TC-054 / ADR-0046）也已落地。
- **P10 32 位目标文件输出**：**已落地**（TC-056 / ADR-0048，2026-11-19）。`-f elf32`（ELF32 ET_REL，`Elf32_Sym` 16 字节、`Rel` 8 字节独立 `.rel.*` 节）、`-f win32`（COFF i386，`DIR32`/`REL32`，无 8/16 位重定位）、`-f macho32`（Mach-O i386，28 字节头、`LC_SEGMENT` 56+68×N，addend 写 0）。三种格式与 ELF64/win64/macho64的写出器共用一套实现（`coff_write(is64)` / `macho_write(is64)`）。**格式反过来钉住位宽**：三种 32 位格式默认 `bits 32`，遇 `bits 64` 报错。`[sym]` 在 32 位下走绝对`disp32`（`mov eax,[g]` 命中 `A1` moffs）。16 位模式与 16 位目标文件仍不支持。
- **P11 3DNow!**：**已落地**（TC-049 / ADR-0043，2026-11-19）。MMX 已随 D6 落地（2026-11-17）；3DNow! 采用独立编码种类 `kind=10`（`0F 0F /r`之后接 AMD 操作码后缀 imm8），`femms` 与 `prefetch` 同批登记，26 个助记符、28 行数据。`pmulhrw` 只用 iced 验证（NASM 3.02 已删该条目）。
- **P12 反汇编器**：与汇编器共享 `insns.dat` 单一数据源（ADR-0053）。**第一批已落地**（TC-063，2026-11-20）：传统映射（kind 1/2/3/4/5/7/8/9/10）加手写分派族（字符串、`in`/`out`、`0F 00`/`0F 01` 描述符组）全部可解，两个出口 `tatum --disasm` 与 `tatum-dbg` 的 `U` 共用同一渲染函数。判据是「反汇编文本能被 Tatum 原样重编回同一字节」——522 条单元测试断言加 67 条 golden 的逐语句往返全部通过。**第二批前半 VEX 已落地**（TC-064，2026-11-20）：`C5`/`C4` 前缀、四种 `role`（NDS/NDD/NDS3/无 vvvv）、`/s`、`L0`/`L1`/`L_AUTO`、`ib` 与严格 `W` 比较；单元测试 737，并对 `test_lang_asm` 的 3116 个源码做全量扫描，往返成功从 959 升到 **1494**。**后半 EVEX 已落地**（TC-065，2026-11-20）：`62` 四字节前缀、32 个向量寄存器（第五位来自 `R̄'`/`X̄`/`V'`）、`disp8 × N` 元组压缩（含 `.TFV`）、VSIB 变址、五类装饰符（`{kN}`/`{z}`/`{1toN}`/`{rn-sae}`..`{rz-sae}`/`{sae}`），以及「寄存器形式与内存形式共用同一编码」的裁决（`form_rm_ok()`）；单元测试 **1019**，同一扫描脚本把往返成功从 1494 推高到 **2574**，分母仍是 2806，只剩 1 条以 `62` 开头不可往返（`vfmadd132ss` 的 cpu 门控歧义，见 `design-disassembler.md` §8）。**P12 的三个批次到此收口**；随后 **TC-066**（2026-11-20）第一次收缺陷：把 133 条往返不符逐条定性后，**131 条是真缺陷**（传统映射 12 个族：`REX.W` 不参与形式匹配、`F2`/`F3` 双重身份、模式限制旗标未校验、固定源宽度词、`n1` 立即数、x87 WAIT 变体、`cr`/`dr`/`sreg` 无渲染分支……），按族修完后剩 **12** 条，全是文本表达力边界（7 条立即数择优、4 条 `rip-rel`、1 条 cpu 门控，见同文 §8.1）。单元测试 1019 → **1455**。扫描口径同时订正：旧脚本按单空格切分字节域，超过 8 字节的指令被截断（`vgatherdps` 等被误判成解码失败）；新脚本合并清单续行、按「≤8 字节」一组切分，并拒绝用 `db` 拆解来还原字节（那等于「没认出来」）。新口径下 4622 条语句：**2692** 成功、12 条失败、1918 条是数据指示符、3 条源码汇编失败。两套口径的数字不可比。
- **P13 语言侧对齐项**：**已定案**（TC-057 / ADR-0049，2026-11-20）。`%rotate`、`%00`、`%?` 与字符串宏指令在 lang 前端**不纳入**：`#for` 已覆盖 `%rotate` 的主要用法（`tokens` 参数按顶层逗号切分、逐项绑定），`#local` 覆盖 `%00`，而大小写敏感宏名下的 `%?` 恒等于声明名；三者又都依赖 `%+` 记号拼接与 `%imacro` 匹配，这两样 lang 里都没有。`syntax-v0.1.md` §10 因此没有 TBD 剩余；preproc 前端的同名关键字不受影响，要重开得另提议案 + 另开 ADR。
- **P14 前端内存**：**已落地**（TC-038 / ADR-0037文本驻留 + TC-039 / ADR-0038 切片别名）。20 万行峰值内存 159 MB → **74.3 MB**（−53%），已进 100 MB 以内。当时估的三份 `LangTok` 与容量倍增并无收益——收益全在「别名」而非「精确容量」（后者实测零收益，ADR-0038 D2）；剩下的下限是语句节点与 IR 结构本身，再压要重构构建顺序，暂缓。
- **P15 交互式汇编前端**：**已落地**（TC-061 / ADR-0052，2026-11-20）。新增可执行目标 `tatum-dbg`（DOS DEBUG 式 `A` 模式）：命令集 `A/D/O/B/W/Q/?`，默认 `bits 16` + `org 0x100`；每条提交行整体重汇编缓冲，只回显新语句的地址与字节，出错的行回滚；逐语句字节由汇编器新增的 `LangAsmSpans` 导出（不靠解析清单文本）。`U`（反汇编）随 P12 第一批落地，执行（`G`/`T`/`R`）不在项目定位内。命令参考见 [`../reference/tatum-dbg.md`](../reference/tatum-dbg.md)。
- **P16 NASM 兼容（已收口，2026-11-25）**：判据是**产物与 `nasm -f bin|elf32|elf64` 逐字节相同**，开关 `--syntax=nasm`（默认方言一字不改），决策见 ADR-0074。
  - **已落地**：TC-108 词法 + 基础伪指令（语料 0 → 69/71）；TC-109 `struc` 一族（**71/71**，`KNOWN_GAP` 清空），矩阵 67 条 / NASM 有效 58 / 逐字节相同 52。
  - **宏与预处理器层（TC-110～TC-117 已完成）**：2026-11-23 按 NASM 3.02 手册第 5/6/7 章建130 条探针（取证见 [`../comparison/nasm-macro-gap-2026-11.md`](../comparison/nasm-macro-gap-2026-11.md)），登记时`same` 38 / 静默 `bytes_diff` 18 / `gap` 73。**TC-110 把它升格成门禁**（CTest `nasm_macro_matrix`，每条按实际类别注册，Debug 约 4.3 s）；**TC-111 后 136 条：63 `same` / 59 `gap` / 13 `diff`**（新增 6 条钉住新定义，19 条已登记项转 `same`）；**TC-112 后 142 条：77 `same` / 51 `gap` / 13 `diff`**；**TC-113 后 155 条：117 `same` / 24 `gap` / 13 `diff`**（5.5 节 26→39 全 `same`、5.3 到 31/31、5.14 的 `%!ENV` 转 `same`）；**TC-114 后 161 条：129 `same` / 17 `gap` / 13 `diff` / 2 `nasm_err`**（5.7 的 `%ifdirective`/`%iffile`、5.12 `%note`、5.13 的三条 `%pragma`、5.14 `%line` 均转 `same`）；**TC-115 后 172 条：146 `same` / 11 `gap` / 13 `diff` / 2 `nasm_err`**（5.10 12/12、5.11 7/7）；**TC-116 后 176 条：166 `same` / 8 `gap` / 0 `diff` / 2 `nasm_err`**（6.x 21/21，`diff` 归零）；**TC-117 后 186 条：183 `same` / 0 `gap` / 0 `diff` / 3 `nasm_err`**（7.x 14/14，`gap` 归零）。分批如下，**每张卡的验收统一写成「宏矩阵里对应行由 `gap:`/`diff:` 转 `same`」**：

    | 卡 | 范围 | 依赖 |
    | --- | --- | --- |
    | TC-110 | **已完成**：宏矩阵转正（`tests/compare_nasm/nasm_macro_matrix.py` + `EXPECT` + CTest），91 条缺口逐条登记 | — |
    | TC-111 | **已完成**（ADR-0075）：单行宏机制 `%[...]`、`%?` 族、`%,`、`%clear`、`%defalias` 家族、`%idefstr`/`%ideftok`、`=`/`<>` 比较、`%strcat`/`%substr` 的逗号与缺省/负长度、`f()` 一空实参；5.3 29/31 `same`、5.4 7/7。`a+` 贪婪转 112（用例卡在 `%count`） | 110 |
    | TC-112 | **已完成**（ADR-0076）：`1+` 贪婪、`1-*` 无上界、`%{A:B}`/`%{A}` 范围、`%+N`/`%-N` 条件码、`%unimacro`，并修正默认值补齐下的 `%0` 口径（破坏性）；5.6 节 25/25 `same` | 111 |
    | TC-113 | **已完成**（ADR-0077）：26 个预处理器函数 + `%is*()` 谓词族 26 个；顺带落地 `%define` 的形参声明修饰符（`&`/`&&`/`!`）与贪婪 `a+`、`%!NAME`、`%ifnum` 正负号口径；5.5 节 39/39 `same`、5.3 转 31/31 | 111 |
    | TC-114 | **已完成**（ADR-0078）：`%ifdirective`/`%ifndirective` 与 `%iffile`/`%ifnfile` 各成一个条件种类，`%is*()` 四个对应项、`%note`（只进预处理清单）、`%pragma`（`ignore`/`preproc`/`limit`，其余静默）、`%line`（只改报告）、`%!` 引号形态；`%limit` 的 current/reset 分开、maximum 改 4294967295。5.7 9/11、5.12 1/1、5.13 5/6（1 条 `nasm_err`）、5.14 3/3。**`%ifusable`/`%ifusing` 移交 TC-117**（没有 `%use` 时答 1 是谎报能力、答 0 是静默 `diff`） | 110、113 |
    | TC-115 | **已完成**（ADR-0079）：`%$`/`%$$` 局部名（未命中降级为 `..@<序号>.` 标识符）、`%pop name` 大小写不敏感且不匹配不弹栈、匿名 `%push`/`%repl`、`%stacksize`/`%arg`/`%local NAME:SIZE`（照抄 NASM 的内建实现，只定义 `(寄存器±偏移)` 宏、不生成代码） | 111 |
    | TC-116 | **已完成**（ADR-0080）：27 个 `__?…?__` + 日期时间族 + **`struc NAME, base` 修正**、`alignb`、`sectalign`；6.x 21/21 same、`diff` 清零，新增 `AS248` | 111 |
    | TC-117 | **已完成**（ADR-0081）：`%use` + `altreg`/`smartalign`/`fp`/`ifunc`/`masm`/`vtern`，以及随 `%use` 一起才成立的 `%ifusable`/`%ifusing`/`%isusable`/`%isusing`；7.x 14/14，`gap` 归零 | 112、113、114 |

    顺序理由：**110 必须最先**（没有 EXPECT 表，
    后续每卡都可能把别的行从 `same` 改成 `diff` 而无人察觉）；
    **111 第二**（18 条静默错字节里 17 条在这一卡）；113 只碰函数分派，
    与 111/112 的宏引擎改动不重叠，可与之互换；
    117 最后（实际落地时确认 `fp` 依赖本卡新增的 `floatize` 内建 token；
    `masm` 包里的 `default rel` 仅在加载时吞掉，用户侧仍未实现，§4.2 的缺口表不变）。
  - **已补的兼容缺口**：TC-118 / ADR-0082 补 `-f bin` 多节对齐填充，`diff:bin-section-align` 已消除；TC-119 / ADR-0083 补 `default rel|abs`，矩阵保留回切、显式覆盖与 32 位接受正例；TC-120 / ADR-0084 补 `[es:di]` 括号内段超越（默认方言仍 AS029），矩阵保留 disp/32 位/远间接/`les` 正例与错位、冲突反例；TC-121 / ADR-0085 补 `incbin "file"[, skip[, count]]`，汇编层读文件、`-I` 回退搜索，skip/count 布局期求值且非负，`%ifdirective incbin` 转 1；`-M` 不含被嵌文件是登记偏离；    TC-122 / ADR-0086 补 `-f bin` 无类型`global`/`extern`（默认方言仍 `AS155`，带类型报 `AS253`）；TC-123 / ADR-0087 补 `db`/`dw` 的 8/16 位浮点；TC-124 / ADR-0088 把舍入改为 round-half-even（上界中点 clamp 到 maxfinite），中点值与 NASM 逐字节相同、矩阵 diff 归零；TC-125 / ADR-0089 补对象格式的`global sym:type`（ELF 四类型词、COFF 仅 function、Mach-O 拒收），复用 ADR-0046 的 TypeDecl 路径并新增 `AS255`；TC-126 / ADR-0090 补 ELF 的 `wrt ..gotpc`（非 PC 相对发`R_386_GOTPC` / `R_X86_64_GOTPC32`，PC 相对发 `R_X86_64_GOTPCREL`），窄字段与同族修饰显式拒收并登记，新增 `AS256`；TC-127 / ADR-0091 补 `-O<level>`（≥2 接受且不改变产物，纯短选项）；**TC-301 / ADR-0213 补齐 `-O0`/`-O1` 三档编码**（`-O0` 不缩符号扩展 imm8、`mov r64` 只走 movabs、`jmp` 恒近而 `jcc` 可短；`-O1` 缩 imm8、分支全近；矩阵 44 条两侧同档）；TC-128 / ADR-0092 补`wrt ..gotoff/..got/..plt/..sym`（重定位类型、符号与字段/加数按 NASM 3.02 实测对齐；不合法格式/宽度/上下文/符号报 `AS256`，ELF32 局部 `..plt` 与 `dq` 配本族修饰登记为 gap）；TC-129 / ADR-0093 补 ELF `weak`/`hidden`/`protected`/`internal`/ `default`/`gnu_ifunc` 与 Mach-O `private_extern`（一个符号一个特殊词，异词报 `AS257`；COFF 与跨格式词仍 `AS255`）；TC-130 / ADR-0094 补 Mach-O `%pragma macho subsections_via_symbols`（头flags `0x2000` + 关闭跳转短形择优，多余实参报 `PP104`）。
  - **剩余项均为登记的有意偏离（ADR-0074 §4.2 表内单列，不再排卡）**：64 位 `es:`/`cs:`/`ss:`/`ds:` 前缀维持拒绝（ADR-0031 D5，矩阵登记 `gap`）；`-f bin` 带类型 `global` 的早拒（ADR-0086 D3）；`wrt ..gotpc` 窄字段拒收（ADR-0090 D6）；`%pragma macho no_dead_strip`（3.02 恒报错）与空 `%pragma macho`（3.02 崩溃）不造语义（ADR-0094 D5）。
- **持续项**：性能（F 组遗留）、诊断质量、跨平台验证。
  - **跨平台验证**：**编译器维度**已覆盖（TC-099 / ADR-0067——clang-cl 作为验证基线，全量测试与 golden 逐字节一致）；**操作系统维度**（Linux/macOS）仍未做，是持续项里唯一没动过的那一半。2026-11-25 复核：本机做不了（`wsl.exe` 在安全策略黑名单里、无 docker、无远程 Linux 主机），要动得先有环境，届时按「CMake 补 POSIX 分支 + golden 逐字节相同」立卡。
  - **诊断质量已收口**（TC-073…084，ADR-0056 `0.2` + 0057 / 0058 / 0059）：码空间 `<两字母前缀><三位序号>` 全量落地，**442 个码 / 641 个调用点全部带码**、11 个前缀都有实例、无码输出路径已删除；`warning`/`note` 可按码或前缀抑制（`error` 不可抑制，`--show-suppressed` 按命中的码末尾统计），`--disasm` 与 `tatum-dbg` 各自有前缀与 sink。诊断体系**无已知待办**；按文件抑制**维持不做**——Tatum 一次只编一个文件，抑制本来就是单文件粒度。2026-11-22 补了两条（ADR-0068）：收窄点的 `--number-overflow` 两档（新码 `AS241`，warning 级、可抑制）与字符常量转义口径统一（新码 `EX055`），码空间 440 → 442、调用点 635 → 641。
  - **内存安全部分落地**（TC-072 / ADR-0055 + **TC-099 / ADR-0067**）：`-DTATUM_SANITIZE=address` 的 ASan 构建 + CTest 用例 `fuzz_smoke`的确定性变异 fuzz（TC-085 起**两条出口都打**：汇编 2/3、反汇编 1/3），实测 ASan 与本机静态 CRT 可共存；**压力基线已补**（TC-086，源文本 ×19 + 9.7 MB 地板、反汇编 ×2，`%rep` 上限内 9.9 MB）；**UBSan 已补**（clang-cl 验证树 + `-fsanitize-trap=undefined` 陷阱模式，全量 262 用例零触发，代价是无源码行定位）。**仍缺**：libFuzzer 的覆盖率引导（**运行时是有的**——clang 与 MSVC 都带 `clang_rt.fuzzer*`，缺的是进程内 harness；2026-11-25 复核：`~/tools/llvm/c` 里`clang_rt.fuzzer{,_no_main}-x86_64.lib` 齐备，harness 用 `tmpfile()` 喂 `run_pipeline` 即可）、泄漏检测（Windows 版 ASan 无 LSan）。
  - **诊断位置（TC-131 / ADR-0095，TC-133 / ADR-0097，TC-134 / ADR-0098，2026-11-25）**：默认前端的 lang 阶段诊断从此报源坐标（`AS…`/`PA…`/ `EX…` 全部），`%include` 内的错误报被包含文件；TC-133 又把 `LX001`–`LX004` 接进同一口径（lex 前静默试扫建早表，lex 后换回 ADR-0095 的正式表）。TC-134 补齐 NASM 那条「`… from macro 'x' definedhere`」附注（新码 `PP105`，按外层→内层指向各层宏体中实际产生/转交诊断的行；`#def` 后缀走 `%line`，不改链串），ADR-0095 D5 的 gap 到此收口。带 `%line` 输入的双扫开销已量化（ADR-0097 §7）；超长输入若成为热点，另开卡改增量建表。
  - **预处理读入（TC-132 / ADR-0096，2026-11-25）**：`--read-buffer <N>`（配置键 `read-buffer`）在 `N=0` 时保持原 `fgets` 按行路径，`N>0` 走环形流读入，满且未遇换行时翻倍扩容。两条路径长期并存，后续任何读入语义变更都必须同时守住「双模式逐字节恒等」。基准 `tools/bench/preproc_read.py`（不入 CTest）在 Release / 71 文件语料上相对 `N=0` 仅 ±1%，合成语料 ±7% 内，没有普遍提速证据，默认不改。含 NUL 的源码不在支持范围（ADR-0096 D5）。
  - **性能**：反汇编四档经 TC-087…090（定位）→ TC-097（归因）→ **TC-098 / ADR-0066 收口**：roundtrip **11.3 MB/s** / known-repeat **21.4** / random **8.5** / prefix-dense **123.1**，行/秒 3.47–5.59 M（改前 4.4 / 6.6 / 3.1 / 12.4、1.22–1.80 M）。判据是新增的 **NFR-08**（`bench_disasm.py` 四档 + `--shapes`，Release 中位、**无 CI 门槛**、文本逐字节不变）。组扩展族那条 4–6 倍差距已由 TC-090 的 `form_def` 平坦查表吃掉，**没有第二个热点藏在后面**（`design-disassembler.md` §8.5/§8.6；§8.4 把差距记在 `render_kind4` 名下，已被隔离实验推翻）。再往上走要先说清「输出量本身就是成本」，**先立需求再动**。
  - **`lang` 前端宏/`#expr` 名哈希（已搁置 — ADR-0035 D4）**：典型的几十个宏定义下线性扫描可忽略，故 `MacroDefNode`/`ExprDefNode` 查找的哈希化需待超大型宏库的实测触发后另开。
  - **MASM 方言构造已搁置（ADR-0217 D4）**：`--syntax masm` 首批不含宏/条件汇编（`MACRO`/`ENDM`、`IF`/`ELSEIF`/`ENDIF`）、`INCLUDE`/`INCLUDELIB`、`.MODEL` 与简化段、`STRUCT`/`UNION`/`RECORD`/ `TYPEDEF`、`PROC` 参数/`LOCAL`/`INVOKE`，以及无 `AT` 的 `SEGMENT` 链接器属性——这些一律报`AS282`，待后续批次放开。

## 13. 阶段 P23：`matum` 全链路自举护航（M1–M4）

> 目标：让 `matum` 在不依赖 MSVC `ml64.exe`、`link.exe`、`lib.exe` 及（M2 后）Windows SDK `.lib` 导入库的情况下，使用 `tatum` + `tatum-link` + `tatum-ar` 稳定完成全量测试与 Stage 1 → Stage 2 → 不动点自举。

| 批次 | 范围 | 级别 | 验收标准 |
| --- | --- | --- | --- |
| **M1** | 全量自举链路实测与诊断闭环：在 `MATUM_TOOLCHAIN=tatum` 下跑通 `matum` `bootstrap.ps1 -Toolchain tatum` 与全分类测试；记录并修复暴露的汇编/链接缺陷（跨仓问题走 `.ai/inbox/`） | L0/L1 | `bootstrap.ps1 -Toolchain tatum` 一次完成 Stage 1 → Stage 2 且 `stage1.asm == stage2.asm`；`matum` 全量测试 0 回归 |
| **M2** | 去 Windows SDK `.lib` 依赖（直接 DLL / `.def` 导入）：核查并补全 `src/link/link_import.c` 对系统 DLL 导出表（含转发导出）的直接解析，按需补齐 `.def` / COFF 导入支持 | L1/L2 | 不传入 Windows SDK `LIB` 路径，仅用 `tatum-link` + 系统 DLL 目录即可链接运行 `matum` `stage2.exe` 与测试集 |
| **M3** | COFF64 / PE32+ 与 SEH 运行期加固：核查 `link_coff.c` / `link_pe.c` 对 `IMAGE_REL_AMD64_*`（`ADDR32NB`/`SECREL`/`SECTION`）、大对象合并及 `.pdata`/`.xdata` 异常目录生成的处理 | L1 | Debug / Release 全量 `ctest` 通过；SEH 展开与跨段重定位用例覆盖 `matum` 规模对象 |
| **M4** | 入库回归矩阵与文档同步：将 M1–M3 暴露的代表性 MASM/COFF64/PE32+ 模式沉淀为 `tests/` 单元与 Golden 用例；同步中英文文档 | L0 | 全部文档门禁（`check_docs.py`、`doc_version.py --check`、`gen_ai_index.py --check`）与 Debug/Release `ctest` 全绿 |

## 14. 阶段 P24：`matum` 进阶自举与多模块/跨平台护航（M5–M8）

> 目标：将 `tatum` 从单文件 x64 自举升级到支撑**多模块/静态库编译、复杂大栈帧 SEH 与 16 位 `rom8086` 全替代**。**优先完成 Windows 平台批次（M5 → M6 → M8）；M7（Linux/macOS 实机验证）暂缓至具备外部宿主环境后启动。**

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M5** | COFF `.lib` 静态归档与导入库支持：`tatum-link` PE 模式支持读取 COFF `.lib`（`!<arch>\n` 第 1/2 链接成员、`//` 长名表、COFF `.obj` 按需拉取与 `short import` 头）；`tatum-ar`（`src/ar/`）支持打包/维护 COFF `.lib`（`r`/`d`/`t`/`x`） | L2（需 ADR） | `tatum-ar` 打包 `-f win64`/`win32` COFF `.obj` 成 `.lib` 后可由 `tatum-link -l` 按需拉取，产物与直接传 `.obj` 一致；支持消费标准 COFF 导入库 `.lib`；Debug/Release `ctest` 全绿 |
| **M6** | 多模块 COFF64 COMDAT 与大栈帧 SEH：`link_coff.c` 支持 `IMAGE_SCN_LNK_COMDAT` 选择规则；`lang_asm_masm_proc.c` 补齐 `UWOP_ALLOC_LARGE`（`.ALLOCSTACK > 128`）、`.SAVEREG` 与 `UWOP_SET_FPREG`（`.SETFRAME`）；核查 `link_pe.c` 96 节上限 | L1 | 多 `.obj` COMDAT 合并单测与大栈帧 `PROC FRAME` 运行时 `RtlLookupFunctionEntry` 端到端用例通过；Debug/Release `ctest` 全绿 |
| **M7** | 跨平台自举通道（Linux ELF64 / macOS Mach-O 64）：打通非 Windows 目标格式路径、补齐 CMake POSIX 分支并在 Linux/macOS 实机验证 `elf64_e2e`/`macho64_e2e`/`elf32_e2e` | L2（需 ADR） | **暂缓**（待外部 Linux/macOS 宿主就绪后启动，优先完成 Windows 平台 M5/M6/M8） |
| **M8** | `matum` `rom8086` 16 位对接与回归沉淀：用 `tatum --syntax=nasm -f bin` 对拍 `matum/tests/rom8086`（跨仓联动走 `.ai/inbox/`），沉淀 P24 回归用例并同步中英文文档 | **已完成（`TC-377`）**：`matum` `rom8086` 14 个用例在 `tatum --syntax=nasm -f bin` + Bochs 下 `14/14 PASS`，新增 `test_rom8086_64k_bios`，中英文文档已同步 |

## 15. 阶段 P25：`matum` 自举加固与 MASM/Win64 缺口清零（M1–M3）

> 目标：围绕 `matum` OS/内核/多模块测试暴露的 MASM/COFF64/PE32+ 边角进行收口，保持`tatum.hexminds.com` 文档站点同步，并加固多模块 `.lib` 与大栈帧 SEH 链接覆盖。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M1** | 下游联动实测与文档站点同步：使用最新 `build-release/bin/Release/`（含 `TC-376`–`TC-378`）在 `matum` 实测 `bootstrap.ps1 -Toolchain tatum`、无 SDK 链接与全分类测试；部署最新文档到 `tatum.hexminds.com` | L0 | **已完成（`TC-381`）**：重建含 `TC-379` 的 Release；`matum` HEAD 导出到临时副本（零写入）：L1 自举不动点 `stage1.asm == stage2.asm`（`14553AE1…`）、L2 12/12 模块不动点、无 SDK `-L C:\Windows\System32 -l kernel32` 链接 `rc=0` 且哈希一致、全量测试 32 分类 **326/326**；文档站重建并部署 |
| **M2** | MASM x64 系统/内核指令与伪指令审计：核查 `--syntax=masm -f win64` 下系统/特权指令（`lgdt`/`lidt`/`ltr`/`invlpg`/`rdmsr`/`wrmsr`/`mov cr*`/`sysret` 等）及 `EXTERNDEF`/`ALIGN`/结构体/多模块符号边界，逐项补齐并入库回归 | L0/L1 | **已完成（`TC-379` / ADR-0239）**：点名目标均已支持；`(type PTR [mem]).field` 缺口已修；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 与 `check_insn_tables.py` 全绿 |
| **M3** | 多模块 `.lib` / COFF64 链接器压力与边界补齐：补充混合 `.obj` + 静态 `.lib` + 导入 `.lib` 链接、大规模 SEH `.pdata`/`.xdata` 与符号表边界用例（`tatum-ar` / `tatum-link`） | L0/L1 | **已完成（`TC-380`）**：在 `test_link_coff` / `test_link_pe` / `pe64_e2e` 新增多函数 SEH `.pdata`、COFF 长符号名、双库解析用例；Debug/Release ctest 308/308、全部文档与预算门禁通过 |

## 16. 阶段 P26：裸机 ELF 内核链接（M1–M2）

> 目标：让 `tatum-link` 能为裸机与高半核目标产出静态 ELF 内核镜像（`matum` T-19 ②）：安全的基址处理、VMA/LMA 分离，以及仅在消费方明确需要时的轻量链接脚本。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M1** | 裸机 / 高半核 ELF 内核链接：`--image-base` / `--lma-base` 的位宽溢出护栏（`LK008`）、新 `--lma-base` 实现静态 ELF 的 VMA/LMA 分离（`PT_LOAD` `p_paddr = lma_base + 偏移`，`p_vaddr` 不变）、高半核 `--image-base` 回归锁定、全宿主结构端到端校验 | L2（需 ADR） | **已完成（`TC-382` / ADR-0240）**：验证并锁定高半核 `--image-base 0xFFFFFFFF80100000`；`0xFFFFFFFFFFFFF000` 回绕与 LMA 越界报 `LK008`；`--lma-base` 对非 ELF/动态/非法数值报 `LK009`；`test_link_elf` 117/117、`elf64_e2e` 全宿主结构 PASS、Debug/Release ctest -E "^web_demo_smoke$" 308/308 |
| **M2** | 轻量链接脚本 / 自定义节名与节序（仅作展望，待消费方需求触发） | L2（需 ADR） | **已完成（`TC-463` / ADR-0279）**：`-T`/`--script` 声明式子集（`ENTRY`、`SECTIONS`、逐节 VMA/LMA、`AT`、`ALIGN`、表达式、`.`/符号赋值）与 `--keep-section`；`LK031`–`LK033`；单测 `test_link_script` 104 检查与 E2E `link_script_e2e` 全绿；不带新选项时既有输出逐字节不变 |

## 17. 阶段 P27：现代 `lang` 前端补全（M1a–M5）

> 目标：把原生 `--syntax=tatum` 方言升级为完整的现代手写汇编前端，与 `matum` 生态对齐（`#import` + `::` 静态命名空间、完整宏回溯、操作数语义契约），同时保持 `--syntax=nasm`/`masm` 对 `matum` 后端可互换的即插即用兼容，且不引入 Package 清单或汇编符号改写。每批次在通过 Debug/Release `ctest` 与全部仓库门禁后以独立提交结束。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M1a** | 多文件 `#include "<path>"` AST 级片段内嵌（`-I` 搜索、`--max-include`、共享 `LangPool`、`owned=true` 子 token）、逐语句 `LangIrStmt.file` 归属（`lang_asm` / `-l` / `-g`），以及 `--frontend=lang -M` Makefile 依赖输出 | L2（`ADR-0241`） | **已完成（`TC-384` / `ADR-0241`）**：解析器/执行器/CLI/列表/依赖测试 + Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| **M1b** | `tools/lexer-dfa.json` 与 `lang_lexer` 中的 `LANG_TOK_SCOPE`（`::`），以及 `#import "<path>" [as alias]`（幂等、环检测、仅声明护栏、隔离只读命名空间、`home_scope` 词法闭包） | L2（`ADR-0241`） | **已完成（`TC-385` / `ADR-0241`）**：`check_lexer_dfa.py` + C/JS 差异、命名空间/闭包/护栏测试（`test_lang_lexer` 330、`test_lang_parser` 322、`test_lang_exec` 150、`TestLangImportNamespaces` 5/5）+ Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| **M2** | `LangIrStmt` `#macro` 展开链池（`LangExpNode` / `exp_id`），把 `#macro` 调用/定义栈传播进 `lang_asm` 诊断、`-l` 列表与 `-g` 行表，与 `%line` `LangSrcMap` 并列 | L2（`ADR-0242`） | **已完成（`TC-386` / `ADR-0242`）**：`LangExpNode`/`LangIr.exp_pool`/`LangIrStmt.exp_id`、`lang_asm` `EX015`/`PP105` 附注、`-l` `#name (file:line)` 链（8 级上限）、共享 `lang_ir_debug_line` DWARF/CodeView 解析器；`test_lang_exec` 174、`test_lang_asm` 14899、`TestLangMacroExpansionChain` 4/4 + ELF/CodeView 行测试；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |
| **M3** | 操作数语义参数类别（`reg` / `mem` / `imm`）与编译期谓词（`is_reg` / `is_mem` / `is_imm`），复用只读 `lang_cpu_tables` | L2（`ADR-0243`） | **已完成（`TC-387` / `ADR-0243`）**：共享 `lang_operand_classify()` 作为参数绑定与谓词的唯一真值源、`reg`/`mem`/`imm` 仅宏类别（`PA026`、`EX064`–`EX066`、逐字 `LVAL_TOKENS` 替换）、捕获原始 token 的 `is_reg`/`is_mem`/`is_imm`（`EX067`）、段寄存器辅助；`test_lang_parser` 396、`test_lang_exec` 296、`TestLangOperandCategories` 5/5；583 编码 / 1555/1555；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |
| **M4** | 可选、受控的卫生标识符合成（`#ident(...)`，触发 `ADR-0049` §5 复核） | L2（需 ADR） | **收口（`ADR-0244`，仅决策）**：未纳入——`#local` + `#for` 已覆盖逐展开命名，逐迭代场景无消费方（matum 语料：零 `%+`/`%%`/`&`/`LOCAL`），完整设计冻结在 ADR-0244 附录 A 并附复核触发器；零代码/测试改动 |
| **M5** | 基础设施优化：`lang_insn_tables`/`lang_cpu_tables` 单定义 `.c` 表、内存 `SBuf` `preproc → lang` 管道（消除临时文件，保留早期静默词法趟——见下），以及展开语句上限 | L1 | **已完成（`TC-388`）**：`lang_cpu_tables.{c,h}` / `lang_insn_tables.{c,h}` 拆为每表一个定义 + `extern` 头（`check_insn_tables.py` 对两个 `.c`/`.h` 字节校验）、`PP.out_mem` + `run_stream_into(..., SBuf*)` + 新增 `lang_run_text()` 从管道移除 `tatum_tmpfile_near()`、`LangIr.max_stmts`（`LANG_IR_MAX_STMTS`，10,000,000）+ `EX068` + `exec_list()` 停止；早期静默词法趟被**保留**，因为它是带 `%line` 标记的词法级 `LX…` 诊断的唯一重映射机制（既有 LX 坐标护栏用例）；`test_lang_exec` 305、584 编码 / 1554/1554；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 |

## 18. 阶段 P28：OS 内核与用户态 Shell 工具链使能（M1–M5）

> 目标：补齐 `matum` T-20–T-22（实用 x86-64 OS 内核，含 PMM/VMM/高半核/多任务 + 独立 Ring-3 命令行Shell）所需的剩余五个工具链缺口。详细规格、契约、验证计划与 AI 交接协议见[`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md)。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M1** | 64 位 OS 特权指令补齐：`sysretq`（`FIXED.m64.480F07`）+ 64 位 FPU/XSAVE 形式审计（`fxsave64`/`fxrstor64`/`xsave64`/`xrstor64`） | L1 | **已完成（`TC-390`）**：`sysretq` 注册为 `48 0F 07`（仅 64 位）、全部八条 FPU/XSAVE 64 位行已审计、`xrstor64` 测试缺口已闭——`sysretq` 曾是临时例外，已由 `TC-398` / ADR-0249 退役，改用 `o64` 前缀 |
| **M2** | `tatum-link` 链接器合成边界符号（`__image_start`、`__text_*`、`__rodata_*`、`__data_*`、`__bss_*`、`_end`、`__kernel_end`），带 `PROVIDE` 覆盖语义 | L2（需 ADR） | **已完成（`TC-391` / ADR-0245）**：对静态 ELF 与 COFF→PE 在布局后解析；用户定义优先；零长度区间；无 CLI、无新代码 |
| **M3** | `tatum-link` 扁平二进制输出（`--oformat=binary`）与轻量节序（`--section-first`；`--keep-section` 按 ADR-0246 D5 搁置），收口 P26-M2 / ADR-0240 §5 | L2（需 ADR） | **已完成（`TC-392` / ADR-0246）**：静态 ELF64/ELF32 与 COFF64/COFF32 的 `--oformat=binary` 从 `--image-base`（默认 0）按 `.text`→`.rodata`/`.rdata`→`.data`→`.bss` 布局，省略 `.bss` 字节，解析 ADR-0245 边界符号，并以 `LK009` 拒绝 `-l`/`--dynamic-linker`/Mach-O/OMF/`--subsystem`/`--lma-base`；`--section-first` 把指定节（如 `.multiboot`）强制放到文件偏移 0 |
| **M4** | `tatum-link` ELF64 `.symtab`/`.strtab` 发射与 DWARF `.debug_*` 透传/重定位，用于 QEMU + GDB 源码级内核调试 | L2（需 ADR） | **已完成（`TC-393` / ADR-0247）**：可选 `-g`/`--emit-symtab` 发射合并的 `.symtab`/`.strtab` 与静态 ELF64 的非 alloc 重定位 `.debug_*`；默认输出逐字节一致；`-l`/ELF32/PE/Mach-O/OMF/binary 以 `LK009` 拒绝 |
| **M5** | `tatum-ar`（`ar_elf.c`）中的 ELF64 `.a` 静态归档与 `tatum-link` 中的按需成员拉取（Ring-3 Shell 与用户应用的 `libuser.a`） | L2（需 ADR） | **已完成（`TC-394` / `ADR-0248`）**：`tatum-ar` 接受 ELF64 `ET_REL` 成员并写出 GNU/SVR4 归档（单个 `/` 索引、`//` `name/\n` 长名、`name/` 或 `/offset` 字段；混合类型 `AR008`）；静态 ELF64 的 `tatum-link -l` 从 `.so` 回退到 `lib<name>.a`，仅拉取被引用成员至不动点（`LK014`/`LK030`），输出与直接链接一致；诊断描述泛化，无新编码 |

## 19. 阶段 P29：OS 内核与 Ring-3 Shell 联合交付——Tatum 侧支持与协同（M1–M3）

> 目标：支持 `matum` 的 x86-64 OS 内核 + Ring-3 Shell 联合交付（其 `T-19c`–`T-22b`），而不拥有OS/Shell 代码。详细规格、切片↔能力对齐矩阵与 AI 交接协议见[`p29-os-kernel-shell-support.md`](./p29-os-kernel-shell-support.md)。P28 交付了工具链能力；P29对它们进行对齐、取证与回归护栏，并定义新工具链缺口的接入方式。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **M1** | 跨仓能力对齐与完成回执：维护切片↔能力矩阵，并对已满足的请求向 `matum/.ai/inbox/` 写入回执（首个：`T-19e` 高半核 / ELF64 独立链接） | L0 | **已完成（`TC-395`）** 2026-12-18：`T-19e` 回执写入 `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md`；`p29-os-kernel-shell-support.md` §1.1 矩阵已同步；除该回执外未触碰 `matum/` 路径 |
| **M2** | 下游消费回归护栏：按精确的 `matum` 链接形态（多 `.o`、高半核、扁平二进制、`.multiboot` 优先、边界符号、`.a` 拉取）审计 P28 e2e/单元覆盖；仅当某形态未覆盖时新增一个整合夹具 | L0/L1 | **已完成（`TC-396`）**：逐形态结论记录在 `p29-os-kernel-shell-support.md` §1.1.1；在 `tests/link/bin_e2e.py` 新增一个整合夹具（多 `.o` + 高半核 + `.multiboot` 优先 + 边界符号）；`.a`-拉取 + 扁平二进制组合为 N/A（`LK009`、ADR-0246 D2、§10 偏差）；无新 CLI；Debug/Release `ctest` 全绿 |
| **M3** | 工具链缺口接入与待命批次协议：`matum/.ai/inbox/` 请求 → 分诊 → L1 任务卡或 L2 ADR + 任务卡 → 新 `P29-Mxx` 批次 → 回执；待命候选清单不绑定批次号 | L0 | **已完成（`TC-397`）** 2026-12-18：§3.3 复核通过——接入链完整、待命清单不携带已承诺批次号；§1/§19 + 状态 + 日志已同步；仅文档 |

## 20. 阶段 P30：工具链成熟度与 NASM/MASM 缺口收口（批次 1A–3D）

> 目标：围绕成熟汇编器与生产工具链，收口 `tatum` 汇编器与其周边工具链的剩余缺口。各批次范围、验证方案与逐批结果见 [`p30-toolchain-maturity-plan.md`](./p30-toolchain-maturity-plan.md)（该计划第 4 阶段保留待决策的 L3 事项）。

| 批次 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **1A–1C** | 治理与 CI：`ADR-0270` 文档偏差与 GCC 15 / MSVC 零告警清理（`TC-455`）、T0 门禁 7 → 8 与 `unit_python` 分片（`TC-456`）、三平台 CI 矩阵与 sanitizer 修复及三处内存安全缺陷修复（`TC-459`、`TC-460`） | L1 | **已完成**（`TC-455`、`TC-456`、`TC-459`、`TC-460`） |
| **2A** | 收口待定 `ADR-0261` 并交付 `ADR-0256`：自省内置、`#ident`/`#sym`、`LVAL_STR` 文档同步 | L2 | **已完成（`TC-457`）** |
| **2B** | 原生 `#struct` 布局伪指令（`ADR-0276`） | L2 | **已完成（`TC-458`）**；`--emit-doc` 结构体字段由 `TC-467` / `ADR-0277` 跟进 |
| **2C** | 浮点常量表达式与 COFF COMDAT 节声明（`ADR-0278`） | L2 | **已完成（`TC-462`）**；`LARGEST` 合并缺陷由 `TC-468` 修复 |
| **3A** | 声明式链接脚本子集（`-T`/`--script`）与 `--keep-section`（`ADR-0279`，收口 P26-M2） | L2 | **已完成（`TC-463`）** |
| **3B** | PE ASLR / DLL 导出与 ELF64 PIE / `-shared`（`ADR-0280`） | L2 | **已完成（`TC-464`）** |
| **3C** | `.cfi_*` / `.eh_frame` 与多格式 `-g` 透传（`ADR-0282`） | L2 | **已完成（`TC-465`）** |
| **3D** | 数据/TLS 导入、`tatum-ar` Mach-O 归档、`tatum-nm` Mach-O/OMF（`ADR-0283`） | L2 | **已完成（`TC-466`）**；关闭 FR-105 |


## 23. 嵌入 API 阶段 25：段寄存器收尾（ADR-0326）

> 目标：收口 `ExecCpu` 中剩余的段寄存器缺口（阶段 25），记录于 `ADR-0326`（`Proposed`）与任务卡 `TC-566`。本批次同时纠正 `ADR-0325` §2「Not in this batch」中关于 64 位模式的前提，并修复 `BUG-098`（`0x8C` 寄存器目的宽度）。实现前须由 owner 批准 `ADR-0326`（`Accepted`）与 `TC-566`（`Confirmed`）。

| 项目 | 范围 | 级别 | 状态 / 验收标准 |
| --- | --- | --- | --- |
| **阶段 25** | `0x8C`/`0x8E` 的 FS/GS 选择子槽与 `0x8C` 寄存器目的按操作数尺寸写（`BUG-098`）；保护模式 32 位 `LFS`/`LGS`/`LSS`（`m16:32`、`66` 为 `m16:16`）；64 位下执行 `PUSH`/`POP FS/GS`（`0F A0/A1/A8/A9`）并对 `PUSH`/`POP ES/CS/SS/DS`（`06/07/0E/16/17/1E/1F`）投递架构 `#UD`（`ADR-0326` D1–D3） | L2 | **已完成**（`ADR-0326` / `TC-566`）；TDD 先红后绿 + Debug/Release ctest + 文档同步；`BUG-098` 已 `Fixed`。推迟项见 `ADR-0326` §2「Not in this batch」：64 位 `LFS`/`LGS`/`LSS`、flat32 非 PM 形式、PM32 `0x64`/`0x65` 前缀与描述符 base/limit 翻译、`0x8E` 的 CS 与保留 reg 6/7 的 `#UD`、`LAR`/`LSL`/`VERR`/`VERW`、`CLTS`/`INVD`/`WBINVD`/`ARPL`、hint NOP/CET、`MOVDIRI`/`MOVDIR64B`、M6 |
