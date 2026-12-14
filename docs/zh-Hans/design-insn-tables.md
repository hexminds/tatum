---
title: 指令模式表设计演进记录
doc_id: DESIGN-INSN
version: 0.131
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
category: design
source_of_truth: true
---

# 指令模式表设计演进记录

> **读者**：开发者、测试人员；AI Agent 按需查阅（强制约束见 `AGENTS.md`）。
>
> 本文档记录指令模式数据驱动架构的设计分析、与 NASM 实现的对比结论，以及改进计划的实施状态，为后续设计改进提供痕迹。只陈述事实与已明确的决策；未实施条目一律标注为"计划"，不得当作已实现功能引用。

- 记录日期：2026-11-10
- 参考：`docs/high-level-design.md`（模块说明）、`tools/insns.dat`（数据格式）、NASM 源码（`~/github/netwide-assembler/nasm`）与 NASM 用户手册（`~/技术资料/NASM/nasmdoc.pdf`）

## 1. 背景

最早的汇编逻辑固化在 `src/lang_asm.c` 中（手写编码函数族，迁移前该文件约 4500+ 行）。后来改为数据驱动：`tools/insns.dat` 描述指令形式，`tools/gen_insn_tables.py` 生成 `src/lang_insn_tables.h`（操作数类型枚举、`InsnForm` 模式表、`InsnDef` 助记符表），`lang_asm.c` 中的模式引擎负责匹配与编码。目标是**增加指令尽量不修改 C 源码**。

## 2. 当前架构与"三层边界"

数据流：`insns.dat`（3240 行 / 2558 个形式 / 1270 个助记符）→ `gen_insn_tables.py` → `lang_insn_tables.h` → `lang_asm.c` 模式引擎（`match_insn_op` 匹配 → `emit_*_form` 发射）。编码规格分 9 类（VEX / EVEX / SSE / FIXED / X87 / GPR / BR / FAR / MOFFS），操作数类型词 86 个。vvvv 的角色有四种：保留值、`NDS`（vvvv=第二操作数）、`NDD`（vvvv=第一操作数）、`NDS3`（vvvv=第三操作数且 ModRM.rm 前移到第二，BMI2 的 BZHI 一族）。末尾立即数由 `+ib`/`+ib2` 声明个数（1 或 2，SSE4a 的 EXTRQ/INSERTQ 用两个 imm8）；值域与字节宽度由立即数后缀区分（`ib`/`ibu`/`ibs`/`iw`/`id`/`is`/`iz`/ `io`，以及零字节的 `n1`——末尾操作数必须是常量 1，代表 `D0`/`D1` 这类「操作码自带计数」的形式）。`ibs` 的值域是「**imm8 符号扩展到操作数宽度能还原**」而不是 `-128..127`（ADR-0025 D2）；`iz` 的宽度随操作数宽度，也是「宽度随模式」的既有表达——`push imm` 的 `68` 用它单行表达三模式的宽度，不再靠 `B16`/`B32`/`B64` 分三行（ADR-0025 D3）。同签名多行按**秩表**（`IMM_RANK`）排宽窄，`n1` 秩 0 最窄、必须声明在最前；`IMM_CODES` 的既有数值不动，只在表尾追加 `n1 = 9`。新增指令的具体操作步骤、核对命令与检查清单见 `docs/guide-add-instruction.md`。

"增加指令不改 C"只在第一层成立，实际是三层边界：

| 层 | 场景 | 需要改动的文件 |
|---|---|---|
| ① 纯数据 | 新指令可用现有类型词 + 现有编码种类表达 | 只改 `insns.dat` + 重新生成 |
| ② 新类型词 | 需要新的操作数类别（如 AVX-512 的 `k`） | 只改 `TYPE_WORDS`（py）词汇表：语义、匹配类别与诊断类别随词登记（B5 已消除 C 侧诊断链改动，C 源码零改动） |
| ③ 新编码种类 | 新前缀/新 ModRM 语义（如 EVEX） | 生成器新增 kind + `lang_asm.c` 新增 `emit_*_form` + `InsnForm` 加字段 |

寄存器表（`RegDef`）不属于上述任何一层：加新寄存器类只改 `regs.dat` 并重新生成（见 4 节 A4）。

**第二份数据源：`tools/xref_access.dat`**（ADR-0065）。`-l` 的 `; xref` 要给每个引用标读/写/读改写/取地址，而访问类不是编码属性、无法从 `insns.dat` 的行推出来（`mov r,[m]` 与 `add r,[m]` 的 `/r` 完全相同）。它单独成表，键为 `(助记符, 操作数个数)`——`insns.dat` 的操作数序就是源序（目的在前），访问类只取决于位置与语义，与宽度/前缀无关，2462 个形式因此收敛到 1244 个组合；只有 33 个助记符有多个操作数个数，用 `助记符:个数`写。生成器把字母打成 `InsnForm.acc`（4 个操作数 × 3 位，0=不适用、1=`R`、2=`W`、3=`RW`、4=`A`），并在**缺项 / 字母个数不符 / 可访存位置写 `-`** 时拒绝生成——加指令忘了分类是构建失败，不是静默 `W`。表只登记「至少有一个操作数可访存」的组合（937 个），纯立即数/纯寄存器的组合不必出现：那里的符号引用一律记 `A`。

## 3. 与 NASM 的对比

NASM 数据驱动的关键机制（源码 `x86/insns.dat`、`x86/insns.pl`、`asm/assemble.c`）：

1. **数据文件的组宏展开**：`$bwdq`、`$arith`、`$shift` 等组宏经 `x86/preinsns.pl` 展开成具体行，6005 行数据覆盖 8086 至 APX/AVX-512 全部指令，数据密度远高于逐行书写。
2. **操作数布局字母 + 前缀描述符**：`MOV reg#,rm# [rm: o# 8a# /r]` 声明哪个操作数进 ModRM.reg/rm/立即数位；`evex.nf0.nd0.l0.m4.o#` 把前缀本身也写成数据，由通用编码器解释，新前缀类（rex2）只需扩展词汇。
3. **字节码中间表示**：`insns.pl` 把编码字符串编译成压缩字节码（`insnsb.c`），`assemble.c` 中的解释器执行——编码可以是任意字节序列，不受固定字段约束。
4. **首匹配 + 尺寸约束求交**：`matches()` 返回分类错误码而不是分数（`MOK_FUZZYn` 是死枚举），选择靠 `find_match()` 的 `if (m > merr)` 取先到者；真正的强项是 `smsize &= isize[i]` 对尺寸**求交再判唯一**（`!is_power2(smsize)` 就拒绝自行挑选）。另有 `OPT`/`SM`/`ND`/`SDWORD` 旗标；短立即数形式靠 `ib,s` 声明，`-O0/-O1/-Ox` + `strict` 控制（手册 2.1.24、3.7 节）。见 [`comparison/nasm-matching-model-2026-11.md`](./comparison/nasm-matching-model-2026-11.md)。
5. **寄存器数据驱动**：`x86/regs.dat` 声明寄存器及类别（含范围展开 `r8-31b`）。
6. **伪指令也在数据里**：DB/DW/RESB/INCBIN/EQU 都是 `insns.dat` 的行。
7. **单一数据源双产物**：同一数据生成汇编器与反汇编器两套表；助记符查找用生成的完美哈希（`perllib/phash.ph`），非线性扫描。

### 优劣对比

NASM 占优：

- **词汇封闭性**：操作数类少而通用，新指令几乎总能落进现有类；Tatum 70 个类型词的语义由描述符表驱动（B5），新词只需登记词汇表。`al/eax/dx`（in/out 隐式累加器）仍因 C 侧缺支持而未被模式引擎覆盖——阻断点不在类型词，而在 `/n` GPR 形式只接受 `void` 或单个 `imm`（见 §5「E」条的实测）。
- **优化模型**：NASM 的 `-O` 分三档（ADR-0213）；Tatum 自 TC-301 起同样三档——`-O0` 不缩符号扩展 imm8、`mov r64` 只走 movabs、`jmp` 恒近而 `jcc` 仍可短；`-O1` 缩 imm8、`jmp`/`jcc` 都恒近；`-O2`+（默认）全择优。实现复用既有形式选择与分支松弛，只新增数据旗标 `O2` 与一个「`jmp` 恒近」分支，不做通用多趟优化器。`push dword 33` 的 `0x66` 缺口仍不修（ADR-0181），`mov rax, 0x8000000000000000` 仍报值域错误。
- **数据密度**：组宏展开，维护成本低。
- **查找性能**：完美哈希 vs Tatum 的 853 个助记符二分查找（每个指令语句一次；`reg_lookup` 同理，仍为线性）。
- **前瞻性**：EVEX/APX 在 NASM 已是纯数据；Tatum 到 AVX-512 需要第 ③ 层改造（新 kind + `{k1}{z}` 装饰符解析 + EVEX disp8 压缩）。

Tatum 占优：

- **简单性与构建独立性**：无 Perl、无字节码解释器、构建期不依赖代码生成；生成物入库，`tests/check_insn_tables.py` 在 CI 里校验重新生成与入库文件逐字节一致，并验证生成器对非法数据的拒绝路径。
- **诊断质量**：最佳匹配错误链给出"operand N of 'x' must be …"级别的定制信息；NASM 只有 `MERR_OPSIZEMISMATCH` 类笼统错误。
- **引擎规模与历史包袱**：NASM `assemble.c` 4197 行承载三十年特殊旗标（HLE/ZU/NF!/APX/…）；Tatum 匹配/发射分层清晰。
- **数据校验更主动**：生成器校验角色约定（ModRM.reg/vvvv 必须纯寄存器等）并拒绝非法行；NASM 的很多约束只在运行时暴露。

设计取舍：

- **首匹配的两种维持方式**：两侧实际都是「表里第一个完全匹配的形式胜出」。Tatum 用数据排序 + 生成器校验（`insns.dat` 头部注释「第一条完全匹配的形式胜出，值域敏感的形式应写在前面」，A2 校验强制同签名下窄立即数在前）；NASM 的行序**只靠注释**维护，且多为反汇编服务。NASM 枚举里的 `MOK_FUZZY1..8`「评分」从未被赋值（2024-08 的重构删掉了原先那段尺寸推断回退），不能当作「NASM 有评分」的依据——详见 [`comparison/nasm-matching-model-2026-11.md`](./comparison/nasm-matching-model-2026-11.md) §2.3。
- **消除歧义的三条路线**（MASM 提供了第三种）：Tatum 靠人守行序 + 生成器校验，NASM 靠尺寸约束求交后判唯一，MASM 靠**拒绝汇编**（`A2023 instruction operand must have size`：宽度定不下来就报错，不在候选里挑一个）。三家都不做评分，MASM 连「多候选同分」这一步都不存在。代价是它拒收 `call [rax]`/`inc [rax]`/`setz [rax]`/`fld [rax]` 一类写法。见 [`comparison/masm-matching-model-2026-11.md`](./comparison/masm-matching-model-2026-11.md) §8。
- **固定字段 vs 字节码**：`InsnForm` 的 21 个字段标签联合简单直白，但字段增删脆弱（2026-11-10 修复的 `Form()` 构造参数错位即此类：头文件仍能编译、损坏静默入库）；NASM 字节码规避了结构漂移，代价是一个解释器。

## 4. 改进计划与状态

| 编号 | 内容 | 状态 |
|---|---|---|
| A1 | 生成排序助记符表 + 二分查找（替换 `insn_db_lookup` 线性扫描） | ✅ 已实施（2026-11-10） |
| A2 | 生成器形式重叠检测：同签名多行必须值域窄者在前，否则报错 | ✅ 已实施（2026-11-10） |
| A3 | 生成器改用 C11 designated initializers 输出 `InsnForm`/`InsnDef` | ✅ 已实施（2026-11-10） |
| A4 | 寄存器表数据化：新增 `tools/regs.dat`，由 `gen_cpu_tables.py` 生成 `RegDef`/`REGS[]` | ✅ 已实施（2026-11-10） |
| B5 | 类型词语义表驱动化：生成 per-type 描述符，`match_gpr_op` 与诊断链改查表，新类型词不再改 C | ✅ 已实施（2026-11-10） |
| B6 | 组宏展开（仿 `$bwdq/$arith/$shift`），降低数据冗余 | ✅ 已实施（2026-11-10） |
| C7 | 短立即数形式 + 值域回退 + `strict` 关键字（对齐 NASM `-O1` 语义） | ✅ 已实施（2026-11-10） |
| C8 | 前缀描述符化 + EVEX（AVX-512）：含 `{k}{z}` 装饰符解析、disp8×N 压缩、新寄存器类 | ✅ 首批实施（2026-11-10，后续扩展见实施记录） |
| D9 | `insns.dat` 头部补充"新增指令涉及改动范围"指引（本文第 2 节清单） | ✅ 已实施（2026-11-10） |
| C3 | VSIB 寻址（gather/scatter） | ✅ 已实施（2026-11-15，设计见 §4.1、记录见 §5） |
| B4 | 嵌入式舍入/SAE 权限分类、AVX512ER/PF、标量 `vranges` | ✅ 已实施（2026-11-15，记录见 §5） |
| B5 | VEX-only 助记符的 EVEX 形式（传送/广播、打包整数、洗牌/解包、`vpmovsx/zx`、标量比较、标量转换、k 目的比较七片） | ✅ 已实施（2026-11-16 全部完成，记录见 §5） |
| D1 | FMA3（`vfmadd/vfmsub/vfnmadd/vfnmsub` 的 132/213/231 三序 × ps/pd/ss/sd，含 `vfmaddsub/vfmsubadd`） | ✅ 已实施（2026-11-16，记录见 §5） |
| D2 | F16C（`vcvtph2ps`/`vcvtps2ph`，后者为 `/s` 存储 + imm8 舍入） | ✅ 已实施（2026-11-17，记录见 §5） |
| D3 | AES-NI（传统 SSE 六条）与 VAES（VEX/EVEX；`feat` 组合键 `vaes+avx512f`） | ✅ 已实施（2026-11-17，记录见 §5） |
| D4 | BMI2（`pdep`/`pext`/`mulx`/`rorx`/`bzhi`/`sarx`/`shlx`/`shrx`；新增 `NDS3` 角色） | ✅ 已实施（2026-11-17，记录见 §5） |
| D5 | SSE4a（`movntss`/`movntsd`/`extrq`/`insertq`；新增 `+ib2` 双立即数） | ✅ 已实施（2026-11-17，记录见 §5） |
| D6 | MMX（`mm0`–`mm7` 寄存器类 + `mm`/`mm/m64` 类型词 + 70 个助记符；`NP 0F` 编码） | ✅ 已实施（2026-11-17，评估与记录见 §5） |
| G1 | 16 位模式（`bits 16`）与 8086 基础指令：16 位寻址、rel16 分支、段寄存器类型词、`FIXED.o16/o32/m64`、`GPR.B16/B64`、`BR.sjmp` | ✅ 已实施（2026-11-18，记录见 §5） |
| G4 | `bits 32` 的模式地基（S5a）：`B32` 模式旗标（`push imm` 的 `68 id`）、`BR.A16/A32/A64` 指令级地址尺寸限定（`jcxz` 一族）、`les`/`lds` 改 `gprW,N64`；边角（S5b）：`MOFFS` 去 `o32`/`B16` 改 `n64`、`ptr1616` → `ptrfar`、`mfar` 改 `mem_w = -2` + `F_MEM_MODE` | ✅ 已实施（2026-11-18，TC-024/TC-025 / ADR-0024，记录见 §5） |

### 4.1 C3 VSIB（gather/scatter）设计说明

本节是 `plan/risks.md` RISK-04 要求的"动手前先写设计说明"产物：位布局全部由 NASM 3.02 实测反推并交叉核对，不按"看起来像"推断。

**语法形态（与 VEX 版差别很大）**。EVEX 版 gather 只有两个操作数，掩码作为目的操作数的装饰符，没有 AVX2 那个第三向量操作数：

```asm
vgatherdps xmm1{k1}, [rax+xmm2]      ; 目的{k} , VSIB 内存
vscatterdps [rax+xmm2]{k1}, xmm3     ; VSIB 内存{k} , 源
```

- 掩码是**必需**的（`aaa=0` 非法），`{z}` 不允许（`vgatherdps xmm1{k1z}` NASM 直接报 `not a valid brace token`）。
- gather 的 `vvvv` 必须为 1111（没有 NDS 源）；scatter 同。

**VSIB 位布局**（实测结论，三条）：

1. `SIB.index` 存索引向量低 3 位，与普通 SIB 相同。
2. 索引 bit3 → `EVEX.X'`（P0 bit6，补码），与普通 SIB 索引一致。
3. 索引 **bit4 → `EVEX.V'`（P2 bit3，补码）**——不是 P1 bit2。

第 3 条是本节最关键的结论。实测证据（`[rax+xmmN]`，gather/scatter 同）：

| 索引 | P0 | P2 | 解码出的索引 |
|---|---|---|---|
| `xmm6` | `f2`（X'=1，bit3=0） | `09`（V'=1，bit4=0） | 6 |
| `xmm14` | `b2`（X'=0，bit3=1） | `09`（V'=1，bit4=0） | 14 |
| `xmm22` | `f2`（X'=1，bit3=0） | `01`（V'=0，bit4=1） | 22 |
| `xmm30` | `b2`（X'=0，bit3=1） | `01`（V'=0，bit4=1） | 30 |

而 `EVEX.P1` bit2 是 AVX-512 的固定位，恒为 1（上表四条 P1 全为 `7d`）。

**现有代码的潜在缺陷**：`emit_evex_modrm` 里 `x4 = !(rm->index && (rm->index->code & 16))` 把"索引 bit4"写进了 **P1 bit2**（`emit_evex_prefix` 的 `x4 ? 0x04 : 0x00`），方向错了；同时 `v4` 恒按 `vvvv` 计算。今天不可达——GPR 索引编码最大 15，bit4 恒 0，`x4` 永远为真——所以是潜伏缺陷，VSIB 一上线就会立刻暴露（索引 ≥ 16 时产出的前缀把保留位清零，属非法编码）。修法：`x4` 去掉（P1 bit2 恒 1），VSIB 形式的 `v4` 改为取索引 bit4。

**disp8×N（元组 T1S）**：压缩比例 `N` = **数据元素字节数**（4 或 8），不是索引元素宽度。实测 `vgatherdps xmm1{k1}, [rax+xmm2+64]` → disp8 `0x10`（N=4）；`vgatherdpd xmm1{k1}, [rax+xmm2+64]` → disp8 `0x08`（N=8，dpd 取 qword 数据、dword 索引）。因此数据行直接登记 `T4`/`T8` 即可复用现有元组机制，不必新增元组种类。

**其它实测结论**：

- 无基址 + 向量索引 `[xmm2]` → ModRM `0c`、SIB `15`（base=101）、disp32 `00000000`，与既有"无基址走 SIB base=101 + disp32"路径一致。
- 显式 scale 照写进 `SIB.ss`（`*4`→`0x90`、`*8`→`0xd0`），1/2/4/8 均接受。
- 索引可以是 4 号寄存器（`[rax+xmm4]`），普通 SIB 的 "rsp/r12 不能作索引"限制对向量索引不适用。
- 向量索引不能当基址；`[rsp+xmm2]` 合法（rsp 作基址）。

**宽度组合矩阵**（`dest,index`，✅=NASM 接受，LL 随索引宽度）：

| 助记符 | 数据 | 索引 | ✅ 组合 |
|---|---|---|---|
| `vgatherdps` `vpgatherdd` | dword | dword | (xmm,xmm)=L0 (ymm,ymm)=L1 (zmm,zmm)=L2 |
| `vgatherdpd` `vpgatherdq` | qword | dword | (xmm,xmm)=L0 (ymm,xmm)=L1 (zmm,ymm)=L2 |
| `vgatherqpd` `vpgatherqq` | qword | qword | (xmm,xmm)=L0 (ymm,ymm)=L1 (zmm,zmm)=L2 |
| `vgatherqps` `vpgatherqd` | dword | qword | (xmm,xmm)=L0 (xmm,ymm)=L1 (ymm,zmm)=L2 |

注意 `dpd/dq` 的索引仍是 **dword**（目的与索引寄存器同宽），而 `qps/qd` 的索引元素是 qword，同样多元素需要更宽的索引寄存器，于是目的比索引窄一档。这两条规律不能凭"名字里有没有 q"推断，必须照表登记。

**模型改造点**（按依赖排序）：

1. `Operand` 增 `bool vsib`；`parse_mem` 允许向量寄存器作索引（跳过 64 位宽度检查与 4 号寄存器检查），并置位 `vsib`。
2. `emit_evex_modrm`：P1 bit2 恒 1；VSIB 时 `v4` 取索引 bit4 并要求 `vvvv` 未使用。
3. 类型词：新增 `vm32x`/`vm32y`/`vm32z`/`vm64x`/`vm64y`/`vm64z`（VSIB 内存 + 指定索引寄存器宽度），描述符加 `F_VSIB` 与索引宽度。gather 与 scatter 共用同一组词，scatter 另需"内存作目的"的形式表达。
4. 装饰符校验：gather/scatter 要求掩码存在、拒绝 `{z}`（新增 `MK` 旗标）。

**批次切分**：gather 的目的仍是向量寄存器，现有"ops[0] 为 reg 目的"的发射路径可直接用；scatter 是内存目的（`/s`），`reg_field` 要取自 ops[1]，属结构性改动，单独一批。故 C3a 做 gather（8 助记符 / 24 行），C3b 做 scatter（8 助记符 / 24 行）。

## 5. 实施记录

### 2026-11-30：EVEX map 5/6 地基与 AVX10 FP16/BF16（TC-189 / ADR-0133）

AVX10/AVX-512 FP16-BF16 族的首批：先打通 **EVEX map 5/6**，再落 15 个助记符 / 23 行基础算术（FP16 的 `vadd/sub/mul/div/max/min/sqrt` 与 `ph`/`sh`，BF16 的 `vdpbf16ps`）。同批记录 BUG-040（NASM 的 FP16 元组刻度错误）。

**① 根因不在数据行，而在 map 字段**。`vaddph` 的 `P0 = F5`，低三位 `101` = map 5；`vcvtph2psx` 的 `P0 = F6` → map 6。旧反汇编 `mm = p0 & 3` 只取低两位，还把 P0 bit2 当保留位拒绝，所以这两个族的字节全部退成 `db`。本批让规格/生成器认 `M5`/`M6`，`parse_evex()` 改读 3 位并只拒绝 `0/4/7` 与 bit3，`BUCKET_MAPS` 4→7。P0 bit3 仍是保留位。

**② map 与 pp 正交**。packed `ph` 是 `M5` + NP（`P1=74`），标量 `sh` 是 `M5` + F3（`P1=76`）；`vdpbf16ps` 是 F3 但走既有 `0F38`（`P1=76`、`P0=F2`）。不能按助记符或前缀猜映射，必须逐行写。

**③ ER 与 SAE 分工**。packed 512 位与标量的加/减/乘/除/开方用 `ER`（`{rn-sae}` 等，b=1、舍入码进 LL）；`vmax*`/`vmin*` 只接受裸 `{sae}`。`vsqrtsh` 是三操作数（目的、合并源进 vvvv、`m16` 源），`vsqrtph` 是两操作数——两者不因“同名同族”而形状相同。

**④ FP16 广播是 2 字节元素**。新增类型词 `m16bcst`（`mem_w=2`、`F_BCST`），广播元组写 `T2`：`[rax+2]`→`48 01`、`[rax+4]`→`48 02`。复用 `m32bcst` 会把元素当 4 字节，`{1toN}` 与 disp8 都错。

**⑤ 能力键按 CPUID 分开**。新增 `avx512fp16`（`CPUID.7.0:EDX[23]`，父 `avx512bw`）与 `avx512bf16`（`CPUID.7.1:EAX[5]`，父 `avx512f`），`[isa]` 69→71；`sapphirerapids` 挂两键，`zen4` 只挂 BF16（Zen 4 无 AVX512-FP16）。128/256 位形式仍由既有 `avx512vl` 逻辑门控，标量 `LIG` 豁免——`cpu avx512fp16` 单独存在时 `vaddph zmm` 可编、`vaddph xmm` 报 VL 缺口。

**⑥ NASM 的元组刻度错误（BUG-040）**。NASM 3.02 对 `vmaxsh`/`vminsh`/ `vsqrtsh` 与全部 `*ph` 广播按 4 字节元组压缩：`+2` 退成 disp32、`+4` 编成 `01`；SDM/iced-x86 是 T2（`+2`→`01`、`+4`→`02`）。tatum 按 SDM 编码，矩阵对两条非零位移显式登记 `diff:`，不把差异静默吃掉。

**结果**：形式 2600 → **2623**，助记符 1304 → **1319**，类型词 86 → **87**，能力键 69 → **71**；生成器与反汇编器各有一处地基改动（`MAP`/EVEX 正则/`m16bcst` 与 `parse_evex`/`BUCKET_MAPS`）。`nasm_syntax_matrix` 439 → **471 条**（30 条 `same`、2 条登记 BUG-040 的 `diff`），`test_lang_asm` 9652 → **9746**、`test_lang_disasm` 2513 → **2769**；审计两侧成功 1023 → **1028**、候选 255 → **250**、「未定」599 不变（其余 FP16 转换/FMA 尚在候选或模板未覆盖区）。

### 2026-11-30：AVX512-FP16 向量转换与 FMA（TC-190/TC-191 / ADR-0134）

在 map 5/6 地基上补两族共 52 个助记符 / 180 个形式：22 个向量转换（`vcvtph2psx`、`vcvtph2pd`、`vcvtph2dq/udq/qq/uqq/w/uw`、
`vcvttph2*` 六条、`vcvtps2phx`、`vcvtpd2ph`、`vcvtdq2ph/udq2ph/qq2ph/uqq2ph`、`vcvtw2ph/uw2ph`）
与 30 个 FMA（`vfmadd/vfmsub/ vfnmadd/vfnmsub` 的 `ph/sh`、`vfmaddsub/vfmsubadd` 的 `ph`）。同批记 BUG-041（NASM 3.02 的 FP16 转换表缺口）。

**① 转换按五种宽度形状展开**。加宽族的源是目的宽度的 1/2（A：`xmm←m64`、`ymm←m128`、`zmm←m256`）或 1/4（B：`xmm←m32`、`ymm←m64`、`zmm←m128`）；同宽族 C 目的/源同宽；收窄族目的为源的 1/2（D）或 1/4（E）。每种形状固定 3 条非广播行 + 3 条广播行，不能用 `vzx` 一行覆盖——`vzx` 只表达同宽。

**② 元组按内存一侧的实际宽度取**。A：`T8/T16/T32`，B：`T4/T8/T16`，C：`T16/T32/T64`，D/E 的源为全宽：`T16/T32/T64`。收窄转换的内存在源侧，不能套用 F16C `vcvtps2ph` 的「按窄目的取元组」。

**③ 广播数量是匹配条件**。同一助记符的 L0/L1/L2 广播行只差 `{1toN}`：A 为 `BC4/BC8/BC16`，B 为 `BC2/BC4/BC8`，C 为 `BC8/BC16/BC32`，D 为 `BC4/BC8/BC16`（`m32bcst`），E 为 `BC2/BC4/BC8`（`m64bcst`）。本批把 `BCST_FLAGS` 扩到 `BC32`，服务 512 位 `m16bcst` 的 `{1to32}`；运行时字段是整数，匹配算法不变。

**④ ER 与 SAE 分工**。舍入转换（`vcvtph2dq` 等）与 `vcvt*2ph` 用 `ER`，截断转换 `vcvttph2*` 与精确转换 `vcvtph2psx`/`vcvtph2pd` 用裸 `SAE`；两者都只在 512 位形式、且要求寄存器源。L0/L1 行不带装饰符。

**⑤ 收窄转换的源码可达性限制**。tatum 的指令宽度前缀只到 `tword`；D/E 形状中目的恒为 `xmm` 的 L1/L2 非广播内存形式（如 `vcvtqq2ph xmm, [rax]`）无法用宽度词唯一选中，只能由反汇编与带 `BC` 的广播行触达。汇编测试因此覆盖目的宽度或广播数量能唯一确定的形式；这与既有 `vcvtpd2ps xmm, ymm/m256` 的先例一致。

**⑥ FMA 是 map 6 + 66 + W0**。操作码与 ps/pd 的 FMA3 相同（`98/9A/9C/9E/96/97` 等），打包 `ph` 用 `vzx` 覆盖三宽度并带 `m16bcst`/`T2` 广播与 `ER`；标量 `sh` 为 `LIG` + `m16` + `ER`；`addsub/subadd` 没有标量。6 个 `$group` + 9 条模板展开 48 个形式。

**⑦ NASM 的转换表缺口（BUG-041）**。NASM 3.02 拒绝 5 条 128 位 `m16bcst` 广播（`vcvtph2pd/ph2qq/ph2uqq/vcvttph2qq/vcvttph2uqq`）、`vcvtuqq2ph` 的全部广播，以及 `vcvtudq2ph`/`vcvtuqq2ph` 的 512 位 `{rn-sae}`。tatum 按 SDM/iced 编码，矩阵把这 10 条排除出 `same`，由单测按 iced 字节逐条断言。

**结果**：形式 2623 → **2803**，助记符 1319 → **1371**，类型词 87 不变，能力键 71 不变；生成器只增 `BC32`，编码器/反汇编器零改动。`nasm_syntax_matrix` 471 → **652 条**（新增 85 条转换 `same` + 96 条 FMA `same`，10 条 NASM 缺口不入矩阵），`test_lang_asm` 9746 → **10284**、`test_lang_disasm` 2769 → **4013**。

### 2026-11-30：AVX512-FP16 标量转换（TC-192 / ADR-0135）

在 map 5/6 上补齐 FP16 的 10 个标量转换助记符 / 20 个形式，全部 `EVEX.LIG`（无宽度位，也不要求 `avx512vl`），W 位只区分 32/64 位整数。

**① 四个浮点互转是 `NDS` 三操作数**。`vcvtsh2ss`（`M6:13`，NP）、`vcvtss2sh`（`M5:1D`，NP）、`vcvtsh2sd`（`F3.M5:5A`）与 `vcvtsd2sh`（`F2.M5:5A`，W1）的第二个 `xmm` 源进 `vvvv`，数据行必须写 `NDS`；漏写会把 `vvvv` 置成保留值 `1111`，字节差在 `P1` 的 bit3。内存源宽度分别是 `m16`/`m32`/`m16`/`m64`，元组 `T2`/`T4`/`T2`/`T8`。

**② 精确/截断转换用裸 `SAE`，舍入转换用 `ER`**。`vcvtsh2ss`、`vcvtsh2sd`、`vcvttsh2si/usi` 不接受舍入模式，只收 `{sae}`；`vcvtss2sh`、`vcvtsd2sh`、`vcvtsh2si/usi`、`vcvtsi2sh`/`vcvtusi2sh` 收 `{rn,rd,ru,rz}-sae`。两类都要求寄存器源，内存源带装饰符由既有的 ER/SAE 权限拒绝，不需要新增判据。

**③ 整数目的/源带 `NM`，源侧按 `m32!`/`m64!` 与 `r32`/`r64` 拆行**。`vcvtsh2si/usi` 与 `vcvttsh2si/usi` 的目的为 GPR，形式没有掩码位，写 `NM` 让 `{k1}` 被拒；元组 `T2`（`xmm/m16` 的源）。`vcvtsi2sh`/ `vcvtusi2sh` 的内存形式写 `m32!`/`m64!` 并带 `T4`/`T8`，寄存器形式不写元组，这样 `ER` 只落在寄存器行——与既有 `vcvtsi2ss` 先例同形。

**结果**：形式 2803 → **2823**，助记符 1371 → **1381**，类型词 87、能力键 71 不变；编码器/反汇编器/生成器零改动。`nasm_syntax_matrix` 652 → **672 条**（20 条 `same`，0 条 `diff`），`test_lang_asm` 10284 → **10370**、`test_lang_disasm` 4013 → **4191**；审计两侧成功 1065、候选 213、「未定」599 不变（固定模板未覆盖三操作数与 GPR 目的形态，`--check` 逐字节复现）。

### 2026-11-30：AVX10.1/10.2 FP16/FP8 转换（TC-193 / ADR-0136）

补 26 个助记符 / 78 个形式（每助记符 L0/L1/L2 三行），并新增两个版本化能力键：

- `avx10-1` 父级 `avx512f,avx512vl`，`avx10-2` 父级 `avx10-1`；`[isa]` 71 → **73**。用户在 `cpu` 行写 `avx10.1`/`avx10.2` 与 `avx10-1`/`avx10-2` 等价（比较忽略 `.`/`-`/`_`）。`[isa]` 只能末尾追加，既有键位序不变；不新增 CPU 型号预设。
- **宽高形状**：FP8 单源/偏置收窄（L0 `xmm,xmm/m128`、L1 `xmm,ymm/m256`、L2 `ymm,zmm/m512`），`vcvthf82ph` 加宽（L0 `xmm,xmm/m64`、L1 `ymm,xmm/m128`、L2 `zmm,ymm/m256`），双源 `vcvt2ph2*` 与 `vcvt2ps2phx` 同宽，饱和转换同宽。
- **前缀**以 NASM 实测为准：`vcvthf82ph` 是 `F2.M5:1E`，`vcvtph2hf8(s)` 是 `F3.M5:18/1B`，`vcvtph2bf8` 是 `F3.0F38:74`、`bf8s` 是 `F3.M5:74`；`vcvt2ph2*` 同前缀但加 `NDS`，`bias*` 用 `NP` 加 `NDS`；BF16 饱和转换是 `F2.M5`。
- **装饰符**：FP8 转换只允许掩码；饱和转换仅 L2 寄存器行带 `ER`（非截断 `vcvt*`）或 `SAE`（截断 `vcvtt*`），BF16 饱和转换两者都不收。内存源带装饰符由既有规则拒绝。
- **元组**：`vcvthf82ph` 按窄源取 T8/T16/T32，其余按完整向量取 T16/T32/T64；`xmm/m64`、`xmm/m128`、`ymm/m128`、`ymm/m256`、`zmm/m512` 都已在类型词表，无新增类型词。
- **验证限制**：`iced-x86` 1.22 把本批全部字节解为 `(bad)`，逐字节以 NASM 3.02 + SDM 字段表为准；`nasm_syntax_matrix` 的 36 条新增全部 `same`。

**结果**：形式 2823 → **2901**，助记符 1381 → **1407**，类型词 87 不变，能力键 71 → **73**；生成器、编码器、反汇编器零改动。`nasm_syntax_matrix` 672 → **708 条**（688 条 NASM 通过、684 条 `same`、0 条不符），`test_lang_asm` 10370 → **10688**、`test_lang_disasm` 4191 → **4429**；审计两侧成功 1065 → **1082**、候选 213 → **196**、未定 599 不变。

### 2026-11-30：AVX512-BF16 转换与 AVX-NE-CONVERT（TC-194 / ADR-0137）

补 8 个助记符 / 18 个形式，并新增一个能力键：

- **AVX512-BF16 转换**（复用 `avx512bf16`）：`vcvtne2ps2bf16` 是双源 `NDS.F2.0F38:72`，`vcvtneps2bf16` 是单源 `F3.0F38:72`；两者 L0/L1/L2 各一行加 `m32bcst` 广播行（`BC4/BC8/BC16`），非广播用 `TFV`、广播用 `T4`。掩码 `{k}{z}` 与广播可用，ER/SAE 一律拒绝。`vcvtneps2bf16` 的 LL 决定源宽度，目的宽度随之是 xmm/xmm/ymm。
- **AVX-NE-CONVERT**（新增键 `avxneconvert`，父 `avx`，`CPUID.(EAX=7,ECX=1):EDX[5]`）：六条 VEX 128/256，源只能是内存，写 `vx,mvx`（`vcvtne{e,o}bf162ps`、`vcvtne{e,o}ph2ps`）与 `vx,m16`（`vbcstnebf162ps`、`vbcstnesh2ps`）各一行覆盖两档宽度；无掩码、无广播、无 SAE，VEX 无 disp8 压缩。`[isa]` 73 → **74**，只挂 `sapphirerapids`。
- **前缀实测**：even BF16 是 `F3`、odd BF16 是 `F2`（NASM 字节 `7A`/`7B`，对应 pp=10/11）；even PH 是 `66`、odd PH 是 `NP`。初稿把 BF16 两个前缀写反，红阶段 8 条失败后按实测修正。
- **不登记 NASM 专有拼写** `vbcstnebf16ps`：SDM Vol.2C 与 iced-x86 1.22 只有 `VBCSTNEBF162PS`，NASM 把两个拼写编成同一字节；审计候选保留这一条并写明缘由。
- **两操作数简写**由既有 NDS 路径自然支持（`vcvtne2ps2bf16xmm0, xmm1`
  = `dest=src1`），未新增行或匹配逻辑。

**结果**：形式 2901 → **2919**，助记符 1407 → **1415**，类型词 87 不变，能力键 73 → **74**；生成器、编码器、反汇编器零改动。`nasm_syntax_matrix` 708 → **724 条**（704 条 NASM 通过、700 条 `same`、0 条不符），`test_lang_asm` 10688 → **10780**、`test_lang_disasm` 4429 → **4535**；审计两侧成功 1082 → **1090**、候选 196 → **188**、未定 599 不变。本批字节 iced-x86 1.22 可解码，抽查 12 条与 NASM 逐字节一致。

### 2026-11-30：AVX10.2 浮点非转换（TC-195 / ADR-0138）

AVX10.2 的浮点非转换族一次补齐，42 个助记符 / 76 个形式，全部复用 `avx10-2`，`[isa]` 与类型词均不变：

- **BF16（30 / 61）**：二元 `vadd/sub/mul/div/max/minbf16` 走 `NDS.66.M5:58/5C/59/5E/5F/5D`，`vminmaxbf16` 走 `NDS.F2.0F3A:52`；一元 `vsqrtbf16`（`66.M5:51`）、`vgetexpbf16`（`NP.M6:42`）、`vrcpbf16`（`NP.M6:4C`）、`vrsqrtbf16`（`NP.M6:4E`）；带 imm8 的 `vgetmantbf16`（`F2.0F3A:26`）、`vreducebf16`（`F2.0F3A:56`）、`vrndscalebf16`（`F2.0F3A:08`）；三源 `vscalefbf16`（`NDS.NP.M6:2C`）；k 目的 `vcmpbf16`（`NDS.F2.0F3A:C2`）与 `vfpclassbf16`（`F2.0F3A:66`）；标量 `vcomisbf16`（`LIG.NM.66.M5:2F`，`xmm,xmm/m16`）；12 条 BF16 FMA 走 `NDS.NP.M6:98/A8/B8`、`9A/AA/BA`、`9C/AC/BC`、`9E/AE/BE`。全部允许 `{k}{z}` 与 `m16bcst` 广播（`T2`），**不接受 ER/SAE**。
- **VMINMAX（6 / 9）**：`ps` 走 `NDS.SAE.66.0F3A:52`、`pd` 加 W1、`ph` 走 `NDS.SAE.NP.0F3A:52`，各带 `m32bcst`/`m64bcst`/ `m16bcst`（`T4`/`T8`/`T2`）；标量 `ss/sd/sh` 是 `NDS.[W.]LIG.SAE.{66,NP}.0F3A:53`。只收裸 `{sae}`，打包形式由 `AS224` 限制在 512 位。
- **VCOMX/VUCOMX（6 / 6）**：两操作数、`NM`（无掩码/广播）、可带 `{sae}`；`ss`=`LIG.NM.SAE.F3.0F:2F/2E`、`sd`=`W.LIG.NM.SAE.F2.0F:2F/2E`、`sh`=`LIG.NM.SAE.F3.M5:2F/2E`，内存宽度 `T4`/`T8`/`T2`。
- **disp8 判责**：NASM 3.02 对 AVX10.2 的 `m16`/`m16bcst` 仍按 4 字节刻度压缩（BUG-042，BUG-040 同源）。数据行统一写 `.T2`，矩阵只登记零位移；单测显式断言 `T2` 字节（如 `vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}` = `... 40 20`）。`iced-x86` 1.22 对本批全部 `(bad)`，判据是 NASM 3.02 + SDM 元组规则，不拿 NASM 字节当标准。

**结果**：形式 2919 → **2995**，助记符 1415 → **1457**（+42），类型词 87 与能力键 74 不变；生成器、编码器、反汇编器零改动。`nasm_syntax_matrix` 724 → **774 条**（754 条 NASM 通过、750 条 `same`、0 条不符），`test_lang_asm` 10780 → **11006**、`test_lang_disasm` 4535 → **4854**；审计两侧成功 1090 → **1104**、候选 188 → **174**、未定 599 不变（BF16 算术原在未定的模板仍是两操作数写法，两侧都拒，故分类不动）。

### 2026-11-30：AVX10.2 整数 VNNI 与媒体（TC-196 / ADR-0139）

补 14 个助记符 / 29 个形式，并新增两个能力键：

- **VNNI-INT8（6 / 12）**：`vpdpbssd/ssds/sud/suds/uud/uuds` 走 `NDS.0F38:50/51`，pp 按元素组合区分——`ss=F2`、`su=F3`、`uu=NP`；饱和版只把 opcode 加一。每个助记符两行：`vzx,vzx,vzx/mvzx`（`TFV`）与 `vzx,vzx,m32bcst`（`T4`）。
- **VNNI-INT16（6 / 12）**：`vpdpwsud/wsuds/wusd/wusds/wuud/wuuds` 走 `NDS.0F38:D2/D3`，`wsud=F3`、`wusd=66`、`wuud=NP`；形状与广播同上。
- **两个新键**：`avx10vnniint8`（`CPUID.(EAX=7,ECX=1):EDX[4]`）与 `avx10vnniint16`（同 `EDX[10]`），父级都是 `avx10-2`，`[isa]` 74 → **76**。两键相互独立，`avx10-2` 不隐含任一个；VEX 的 AVX-VNNI-INT8/16 族本批不做，将来另建 `avxvnniint8`/`avxvnniint16`（父 `avx`）。
- **VDPPHPS（1 / 2）**：`NDS.NP.0F38:52`，两行（`TFV` 与 `T4`），挂既有 `avx10-2`。
- **VMPSADBW（1 / 3）**：VEX 128/256（`VEX.NDS.66.0F3A:42/r+ib`，分别挂 `avx`/`avx2`）两行在前，AVX10.2 EVEX（`NDS.F3.0F3A:42/r+ib`，`TFV`）一行在后。行序属于语义：xmm/ymm 无掩码时命中更短的 VEX，与 NASM 默认选择一致；带 `{k}` 或 zmm 才落到 EVEX。EVEX 行收 `{k}{z}` 但不收广播。
- **不新增 ER/SAE**：VPDPB*、VDPPHPS 与 VMPSADBW 都不收 `{sae}`/`ER`。
- **验证**：VEX `vmpsadbw` 用 NASM 3.02 + iced-x86 1.22 双判据（两者都解出 `xmm0,xmm1,xmm2,1`）；AVX10.2 EVEX 字节 iced-x86 仍为 `(bad)`，按 ADR-0136/0138 先例用 NASM + SDM 元组规则。

**结果**：形式 2995 → **3024**，助记符 1457 → **1471**，类型词 87 不变，能力键 74 → **76**；生成器、编码器、反汇编器零改动。`nasm_syntax_matrix` 774 → **803 条**（783 条 NASM 通过、779 条 `same`、0 条不符），`test_lang_asm` 11006 → **11106**、`test_lang_disasm` 4854 → **5026**；审计两侧成功 1104、候选 174、未定 599 **均不变**（固定模板只有两/三操作数形态，覆盖不到 VPDPB* 的三操作数广播与 `vmpsadbw` 的四操作数 + `imm8`）。

### 2026-11-30：VEX 修约与 EVEX 无符号转换（TC-188 / ADR-0132）

两类零命中的标量浮点形态，共 8 个助记符、12 行：`vroundss/sd`、`vroundps/pd` 与 `vcvt{s,d}2usi`、`vcvtt{s,d}2usi`；同批记录 BUG-038（NASM 装饰符漏登记）。

**① `vround*` 只有 VEX 形态**：AVX-512 的对应指令是 `vrndscale*`；NASM 对 `vroundps zmm0, zmm1, 3` 直接报错，iced 也不认。所以 `vroundps/pd` 用 `vx`（xmm/ymm）一行覆盖两档宽度，`vroundss/sd` 用显式 `xmm`；不能用 `vzx`，否则会把不存在的 512 位形式放进匹配器。

**② `vroundss/sd` 是 NDS 四操作数**：目的、源 1 进 vvvv、源 2/m32|m64、`imm8`；`vroundps/pd` 是三操作数（目的、源、`imm8`），没有 vvvv。

**③ `vcvt*2usi` 的目的为 GPR**：SDM 无掩码/广播，写 `NM`；非截断操作码 `79` 用 `ER`，截断 `78` 用 `SAE`。W 位只区分目的宽度（W0=`r32`、W1=`r64`），源元素宽度由助记符决定，元组 `ss→T4`、`sd→T8`。iced 对 `79` 的 `b=1` 解码为 `{rne-sae}`、对 `78` 解码为 `{sae}`，与数据行的 `ER`/`SAE` 一致。

**④ 装饰符对拍的边界（BUG-038）**：NASM 3.02 对这两族的 `{rn-sae}`/`{sae}` 报 `not an expected decorator`，裸字节却与 tatum 一致；矩阵只收无装饰符写法，装饰符字节由单测钉住，判责按 iced。

**结果**：形式 2588 → **2600**，助记符 1296 → **1304**，类型词仍 86，生成器/编码器/反汇编器零改动；`nasm_syntax_matrix` 414 → **439 条**（新增 25 条全 `same`），`test_lang_asm` 9567 → **9652**、`test_lang_disasm` 2404 → **2513**；审计两侧成功 1019 → **1023**、候选 259 → **255**、未定 599 不变（`vround*` 的模板形态 NASM 也拒收，`--check` 逐字节复现）。

### 2026-11-30：AVX-512 标量浮点补口（TC-187 / ADR-0131）

三组打包族的标量对应形式，共 6 个助记符、6 行：`vfixupimmss/sd`、`vfpclassss/sd`、`vgetmantss/sd`；同批修正 BUG-037。

**① 标量 `vgetmant` 的操作码是 `27`**：打包 `vgetmantps/pd` 用 `0F3A:26`，标量 `vgetmantss/sd` 用 `0F3A:27`。照抄打包行会编出另一种指令，NASM 与 iced 双向都不认。

**② 元组按元素字节**：`ss` 用 `T4`（`[rax+4]`→`01`、`[rax+64]`→`10`），`sd` 用 `T8`（`[rax+8]`→`01`、`[rax+64]`→`08`），全部 `LIG`。探测中发现既有 `vrcp28sd`/`vrsqrt28sd` 两行误写 `T4` 的 BUG-037（tatum 发 `02`/`10`，NASM 为 `01`/`08`），本批改为 `T8`。

**③ `vfpclass` 没有 `NDS`**：目的为 `k`，操作数是「k、源、imm8」三个；fixupimm/getmant 是「目的、源 1、源 2/内存、imm8」四个，第二源进 vvvv。

**④ W 位按元素宽度分族**：`ss` 为 W0、`sd` 为 W1；`vfpclass` 门控 `avx512dq`，另两组 `avx512f`。

**结果**：形式 2582 → **2588**，助记符 1290 → **1296**，类型词仍 86，生成器/编码器/反汇编器零改动；`nasm_syntax_matrix` 391 → **414 条**（新增 23 条全 `same`），`test_lang_asm` 9497 → **9567**、`test_lang_disasm` 2319 → **2404**；审计计数不变（1019/259/599，模板未覆盖 `k` 目的与标量 imm8 形态，`--check` 逐字节复现）。

### 2026-11-30：AVX-512 浮点补口（TC-186 / ADR-0130）

P19 审计候选中浮点侧的四组缺口，共 20 个助记符、24 行：插入/抽取通道（`vinsert{f32x4,f32x8,f64x4,i32x4,i32x8,i64x2,i64x4}` 与对应 `vextract*`）、修约 `vfixupimmps/pd`、标量 `vrcp14ss/sd` 与 `vrsqrt14ss/sd`。既有的 `vinsertf64x2`/`vextractf64x2`（L1/L2、T16）是编码模板。

**① 通道宽度决定元组**：128 位通道源（`xmm/m128`）是 `T16`（`[rax+16]`→`01`、`[rax+64]`→`04`），256 位通道源（`ymm/m256`）是 `T32`（`[rax+32]`→`01`、`[rax+64]`→`02`）。元组选错会整体偏一档，字节数对不上但语义仍"像对"。

**② W 位按元素宽度分族**：`ps`/`f32x*`/`i32x*` 是 W0，`pd`/`f64x*`/ `i64x*` 是 W1；漏写 `W` 会静默编出另一种形式。`i64x2` 有 L1（ymm）与 L2（zmm）两档，其余新增插入/抽取是 EVEX.512 独有，没有 128/256 位载体（NASM 同样拒绝）。

**③ 广播只属打包 `vfixupimm`**：全向量行 `TFV`（`[rax+64]`→`01`）；`m32bcst` 用 `T4`（`{1to16}` 的 `[rax+64]`→`10`），`m64bcst` 用 `T8`（`{1to8}` 的 `[rax+64]`→`08`）。插入/抽取与标量都没有广播。

**④ 标量按元素字节压缩**：`vrcp14ss`/`vrsqrt14ss` 的 `[rax+4]`→`01`、`[rax+64]`→`10`（N=4）；sd 族 `[rax+8]`→`01`、`[rax+64]`→`08`（N=8）。与既有 `vaddss/sd` 同口径，**不用** `T1`。

**结果**：形式 2558 → **2582**，助记符 1270 → **1290**，类型词仍 86，生成器/编码器/反汇编器零改动；`nasm_syntax_matrix` 360 → **391 条**（新增 31 条全 `same`），`test_lang_asm` 9416 → **9497**、`test_lang_disasm` 2150 → **2319**；审计两侧成功 1006 → **1019**、候选 272 → **259**（7 个抽取助记符不在模板覆盖内，见 ADR-0130 §3）。

### 2026-11-30：AVX-512 整数补口（TC-185 / ADR-0129）

P19 审计的候选清单里，AVX-512 整数侧有五组整族缺失，共 29 个助记符、37 行：DQ 位逻辑（`vpandq/vpandnq/vporq/vpxorq`，`0F DB/DF/EB/EF` 的 W1，含 `m64bcst`）、`vpermw`（`0F38 8D`）、VBMI2 的 `vpcompressb/w`/`vpexpandb/w`（`63`/`62`）与双寄存器移位 `vpshld*/vpshrd*`（立即数 `0F3A 70-73`、向量 `0F38 70-73`）、BITALG/VPOPCNTDQ（`0F38 54/55`）、VNNI（`0F38 50-53`，含 `m32bcst`）。

**① `8D` 的 W 位是族分界**：`W1` 才是 `vpermw`，`W0` 被 iced 解成 `vpermb`。数据行漏写 `W` 会静默编出另一条指令的字节，本批用 NASM + iced 双基线和单测钉住。

**② 新增元组 `T1`**：`vpcompressb`/`vpexpandb` 的 `disp8` 按元素 1 字节压缩（`[rax+0x10]` → `10`），而生成器原本只有 `T2/T4/T8/T16/T32/T64`。为此把 `mem_analyze()` 的「不压缩」哨兵从 **1 改成 0**（`0 = 不压缩，≥1 = 压缩`），EVEX 调用点直接传 `n`；既有行的 `tuple_n` 不是 0 就是 ≥2，改动前后走同一分支、字节不变。反汇编侧不改：它的 `disp8_scale` 是乘数，`T1` 与「无元组」都取 1。

**③ `vpexpand*` 没有存储形式**：`vpexpandb [rax]{k1}, xmm0` 被 NASM 3.02 拒收，iced-x86 也把同字节解成装载形式；SDM 无该形式，数据行只有 `vzx,vzx/mvzx`。

**④ 4 个扩展键**：`avx512vbmi2`（`ECX[6]`，父 `avx512bw`）、`avx512bitalg`（`ECX[12]`，父 `avx512bw`）、`avx512vpopcntdq`（`ECX[14]`，父 `avx512f`）、`avx512vnni`（`ECX[11]`，父 `avx512f`），并追加到 `icelake`/`sapphirerapids`/`zen4` 三个型号行。

**结果**：形式 2521 → **2558**（37 行），助记符 1241 → **1270**，`[isa]` 65 → **69**，类型词仍 86 个（只加元组，不加类型词）。`nasm_syntax_matrix` 325 → **360 条**（新增 35 条全 `same`），`test_lang_asm` 9327 → **9416**、`test_lang_disasm` 1969 → **2150**。

### 2026-11-30：操作数即地址的三条指令（TC-174 / ADR-0126）

ADR-0124 推迟的 `umonitor`/`movdir64b`/`enqcmd(s)` 的共同点是**寄存器操作数本身就是地址**：宽度由地址尺寸前缀选择，不由 `0x66` 决定。原先 `InsnForm.ia` 只服务 `BR.`（`jcxz` 一族），`0x67` 只在语句级按内存操作数的基址/变址宽度发射；纯寄存器的 `umonitor` 扫不到，内存形式也没有「目的寄存器宽度 ↔ 地址尺寸」的一致性校验。

**① `SSE.A16|A32|A64`：复用 `InsnForm.ia`**。`ENC_LEGACY_RE` 在 `SSE.` 之后允许一个 A 限定符，解析进 `ia`；`ia` 的合法 kind 从「仅 5」放宽到「1 与 5」，其余 kind 仍强制清零。A 限定符只影响地址尺寸，不产生 `0x66`：

```
umonitor    r32               SSE.A32.F3.0F:AE/6      waitpkg
movdir64b   r64,m512          SSE.A64.66.0F38:F8/r    movdir
enqcmd      r32,m512          SSE.A32.F2.0F38:F8/r    enqcmd
```

**② `m512` 类型词**。512 位内存块（`mem_w=64`、`F_MEM_ONLY`），带 `F_NOSHARE`：目的 `r32` 的 4 字节与内存的 64 字节若共享宽度会永远撞成 `MATCH_WIDTH`。宽度前缀可省略，`qword [rbx]` 按宽度不符拒绝。

**③ 发射与校验**。`emit_insn_form()` 对 `kind == 1 && f->ia`：模式门控复用 `AS202`/`AS203`；每个内存操作数的 `mem_addr_bits()` 必须等于 `ia`，否则报新码 `AS258`；没有内存操作数时（只有 `umonitor`）按 `ia != mode_addr_bits(a)` 在指令体首部补 `0x67`，并沿用 `width_needs_i386()`。有内存操作数时不在这里发——语句级 `emit_addr_prefix()` 已按地址寄存器宽度发过，校验保证两者相等。

**④ 反汇编按 `ia` 选行**。`render_kind1()` 入口要求 `f->ia ==c->adsz`：
64 位模式无 `67` 选 `r64`、有 `67` 选 `r32`；16 位模式默认 `r16`、
`67` 后 `r32`。寄存器与内存的宽度都由 `c->adsz` 给出。

**⑤ 第 65 个扩展键**。`enqcmd`（`CPUID.(EAX=7,ECX=0):ECX[29]`）与 `movdir` 的 `ECX[28]` 是两位，不能合并；`umonitor` 继续用 `waitpkg`。ADR-0125 的 128 位容量在此第一次派上用场，前 64 个键的位序不变。

**与 NASM 的两处偏离**（记入对比报告，不跟随）：`bits 16` 的 `movdir64b eax, [bx]`，NASM 发 `67 66 0F 38 F8 07`，但 `67` 后 `07` 解成 `[edi]`，与源码不符；`bits 32` 的 `enqcmd eax, [ebx]`，NASM 报 `invalid 16-bit effective address`，而 SDM 与 iced-x86 都承认该形式。本仓按地址尺寸一致性实现：前者报 `AS258`，后者编出 `66 0F 38 F8 03`。

**结果**：形式 2509 → **2521**（12 行），助记符 1237 → **1241**，类型词 85 → **86**，`[isa]` 64 → **65**，诊断码 498 → **499**（`AS258`）。`nasm_syntax_matrix` 306 → **325 条**（新增 19 条全 `same`），单测 `test_lang_asm` 9258 → **9327**、`test_lang_disasm` 1789 → **1969**；`nasm_diff` 306 例与 `iced_check` 276 例零 mismatch。

### 2026-11-30：CpuFeat 能力掩码扩容到 128 位（TC-173 / ADR-0125）

`[isa]` 的 64 个键在 TC-172 后恰好占满 `typedef uint64_t CpuFeat`，生成器 `validate()` 的 `len(ISA_ORDER) > 64` 会直接拒绝下一批新键。按 ADR-0124 的复审触发，先做独立的基础设施扩容：**不新增指令、不新增真实键**。

`CpuFeat` 改为两个 64 位字的结构体（`w[0]` 位 0–63、`w[1]` 位 64–127，位序仍等于 `[isa]` 声明顺序），容量 128。生成头提供 `cpu_feat_bit(bit)`、`cpu_feat_zero()`、`cpu_feat_is_zero()`、`cpu_feat_eq()`、`cpu_feat_contains()` 五个 `static inline` helper；`CPU_FEAT_*` 宏展开为 `cpu_feat_bit(N)`，只用于函数体表达式。`CPU_DEFS`/`ISA_DEFS`/`REGS`/`INSN_FORMS`/`INSN_DEFS` 的 `feat` 字段改由 Python 输出显式 `{{lo, hi}}` 字面量，不依赖宏、也不依赖复合字面量（静态初始化与 MSVC 兼容性）。

`src/lang_asm.c` 的判零、位包含、单键相等与清零共 15 处改用 helper；`regs.dat` 的 `cpu` 列仍只取该键自身一位（不展开父级闭包），`fs`/`gs` 的 `AS084` 与 `cr8` 的 `AS085` 文案逐字不变。

判据：生成器在临时 `cpus.dat` 追加第 65~67 个键时成功，且第 64 位落在 `w[1]`；第 129 个键以 `too many isa keys for a 128-bit mask` 干净失败。两个生成头由 `check_insn_tables.py` 逐字节复现；矩阵、审计、指令字节与诊断输出零变化。

### 2026-11-20：宽度冲突的文案族（TC-071）

`err_width` 早先清一色填 `E_VEC`。后果在日常的错误输入里就能撞到：`imul eax, al`、`movsx eax, eax`、`popcnt ax, eax` 都报 `operand 2 of … must be a xmm register`，可这些助记符的第二个操作数**根本不允许向量寄存器**。

根因两层，只改一层不够：

1. **数据层**：`r8`/`r16`/`r16/m16`/`r32/m8`/`r32/m16`/`r64/m8`/ `r64/m16`/`gprm8`/`gprmW`/`rm8`/`rm16`/`rm32` 共 **12 个词**的 `err_width` 是 `E_VEC`，`r8`/`r16` 连 `err_kind` 也是 `E_VEC_ANY`。订正为同族的 `E_GPR` / `E_GPR_REGMEM` / `E_GPR_REGMEM_RANGE` / `E_GPR_REGMEM_EXPL`。
2. **代码层**：`report_match_error()` 的 `MATCH_WIDTH` 分支另有一份只认 `OPE_GPR`/`OPE_GPR_RANGE`/`OPE_KREG` 的 switch，**其余类别全落到 default**——所以光改数据没用，照样印 xmm。现把那段 switch 抽成 `report_operand_class()`：两列诊断类别（`err_kind` / `err_width`）共用同一份文案，宽度冲突额外传 `want_vw`（= `best_vw`）与 `reg_only = true`；`OPE_VEC` 的 `reg_w ? reg_w : want_vw` 保持原行为。

**宽度路径不再提「或内存」**：操作数已经确定是通用寄存器，那半句是噪音。`reg_only`（= `best_tag == MATCH_WIDTH`）让三档 REGMEM 词在宽度路径上只保留寄存器侧的宽度要求，`setz ax` 的文案与 TC-069 一字不差；类别不符（`setz xmm0`）时照旧提内存。

**两个词不动，各有理由**：`cl`（`err_width = E_VEC_ANY`）——`MATCH_WIDTH` 对它不可达，`shl al, ch` 走 `err_kind = E_CL` 报 `must be 'cl'`，比「8-bit general register」更准；`memg` 与其余仅内存词（`m8`/`m16`/…）同理——`MATCH_WIDTH` 在 `op->kind == OP_MEM` 分支就返回 `operand size mismatch in '%s'`，`err_width` 对它们是死字段。

**编码零变化**：只动诊断列，`INSN_FORMS` 与 `INSN_OP_DESCS` 的前七列一字未改；类型词 84 / 形式 2462 / 助记符 1204 均不变；全量往返 `ok` 2719 / `bad` 5 与 TC-070 收口时一致。`test_lang_asm` 8564 → **8588**。

### 2026-11-20：宽度唯一的内存操作数放开显式标注（TC-069 / ADR-0054 D7）

ADR-0054 D7 定了「真多解必须报错、宽度唯一不强制标注」，但当时只停在口径上：`setz [rax]`、`fldcw [rax]` 仍报 `operand size required`，
`fnstsw [rax]` / `fstsw [rax]` 更差——报 `operand 1 of 'fnstsw' must be'ax'`（`ax` 形式在同一位置先失配，把诊断抢走了）。本批按 D7 收口。

**枚举口径**（`temp/mem_width_survey.py`，纯黑盒）：对全部 1204 个助记符试 `mn [rax]`，失败的再试 `byte`/`word`/`dword`/`qword` 四种前缀，取「恰好一种能编」者。

| 类别 | 助记符 | 处置 |
| --- | --- | --- |
| **宽度唯一（34）** | 30 条 `setcc`（m8）；`fldcw`/`fnstcw`/`fnstsw`/`fstsw`（m16） | 放开 |
| **真多解（29）** | `inc`/`dec`/`neg`/`not`/`imul`/`mul`/`div`/`idiv`（b/w/d/q）；`fadd`/`fcom`/`fcomp`/`fdiv`/`fdivr`/`fld`/`fmul`/`fst`/`fstp`/`fsub`/`fsubr`（d/q）；`fi*`（w/d） | 保持报错 |

其余 1099 个助记符不适用（多操作数、无内存形式、需要向量/MMX 操作数），其中多操作数场景本来没有缺口——`cmovz eax, [rax]` 靠共享宽度已可编，`movzx eax, [rax]` 报错是对的（源可为 byte 或 word）。

**落法**：

1. **新增类型词 `r8/m8`**（`K_GPATH, reg_w = 1, mem_w = 1`），只给 `$setcc` 用。**不能改 `gprm8`**：它被上表「真多解」里 8 条 GPR 助记符共用，改成「默认 8 位」会让 `inc [rax]` 静默编出 `FE 00`，与 BUG-023 同类（标注不生效且不报错）。
   - kind 必须是 **GPATH** 而不是 r 族的 VPATH：VPATH 的寄存器分支只校验、**不写共享宽度**，`setz al` 到发射阶段会因 `width == 0` 报 `operand size required`（首版就踩了这个）。
   - GPATH 的裸内存分支补一条 `if (d->mem_w > 0) *gw = d->mem_w;`。现有 GPATH 类型词的 `mem_w` **全是 0**，所以该分支只服务新词。
   - `err_width` 取 `E_GPR` 而不是同族的 `E_VEC`：后者把 `setz eax` 报成「must be a xmm register」。同族的 12 个既有词有同样瑕疵，已由 TC-071 一并订正（见上）。
2. **x87 四条数据行 `m16!` → `m16`**（`m16` 类型词早就有，语义正是「宽度前缀可省略」）；`X87_MEM_TYPES` 白名单加 `m16`，否则 `X87 /m` 形式的生成期校验直接拒绝。

**反汇编零改动**：渲染仍输出显式宽度（`sete byte [rax]`、
`fldcw word[rax]`），往返不变；
`9B DD 38` 仍被拆成 `fwait` + `fnstsw`，与 `fstsw` 的汇编结果互逆。

**计数**：类型词 83 → **84**；形式 2462、助记符 1204 均不变；`test_lang_asm` 8546 → **8564**、`test_lang_disasm` 1512 → **1524**。

### 2026-11-20：段寄存器传送的 32/64 位形式（TC-067 / ADR-0018 D3/D4）

TC-018 当时只修了「`8C` 在 `bits 64` 下漏 `66`」这条**静默错码**，`mov eax, es` / `mov rax, es` / `mov es, eax` / `mov es, rax` 及其内存形式是**报错**（没有形式可匹配），被推迟。本批补齐，**数据表加四行、生成器只加一个类型词，C 侧只改宽度推导**：

```
mov  r32/m32,sreg   GPR.NONE:8C/s          # 8C C0 / 8C 00
mov  r64/m64,sreg   GPR.NONE:8C/s          # 48 8C C0 / 48 8C 00（宽度 8 自动发 REX.W）
mov  sreg,r32/m16   GPR.N66.NONE:8E/r      # 8E C0
mov  sreg,r64/m16   GPR.D64.N66.NONE:8E/r  # 8E C0（D64：不发 REX.W）
```

**`8C` 与 `8E` 的方向不对称，是这批的核心判据。** `8C` 是「把段选择子**写出**到 r/m」，写出宽度**就是**操作数尺寸，16/32/64 是三个不同语义、必须区分；`8E` 只把源操作数的**低 16 位**写进段寄存器，源位宽**不改变编码**（`mov es, eax` 与 `mov es, rax` 都是 `8E C0`，取短者），所以 `r64/m16` 必须配 `D64`——这与 `push`/`pop` 的既有用法同源。

**新类型词 `r64/m16`**：`r32/m16` 的 64 位版（`K_VPATH`，宽度 8、内存宽度 2）。只**追加**在 `TYPE_WORDS` 末尾（声明顺序即枚举取值）。之所以不收成 `gprmW` 一行：`gprmW` 会连带接受任意宽度的内存（`mov es, dword [rax]` 不在 NASM 的口径内），不对称的形式会让「寄存器可以、内存不行」变成一条难解释的规则。

**行序是语义**：`r16/m16` 必须排在 `r32/m32`/`r64/m64` 之前，裸内存 `mov [rax], es` 的宽度归属（仍是 `66 8C 00`，即 `m16`）就靠这个顺序定。想写 32 位必须显式 `mov dword [rax], es`。

**C 侧只改一处宽度推导**：`match_insn_op` 的 `OPK_SREG` 分支原来是 `if (*gw && *gw != 2) return MATCH_WIDTH;`，把段寄存器的 16 位固有宽度当硬约束——`8C` 方向的宽度其实由 r/m 决定，于是 `mov dword [rax], es` 被误判成宽度冲突。改成「**回填不覆盖**」（`if (!*gw) *gw = 2;`）之后，`emit_gpr_form` 里再按「ModRM.reg 侧是段寄存器、rm 侧类型词自带宽度」把 `width` 改成 rm 侧的 `reg_w`（不做助记符特判）。

**解码侧的连带缺口**（`assemble(disasm(x)) == x` 判据逮到的）：`8E` 的 `r64/m16` 行不发 `REX.W`，于是 `66 8E C0` 一度被解成 `mov es, rax`、重编却吐 `8E C0`。两处修——`width_ok()` 的 `w == 8` 分支加「`66` 与 64 位操作数互斥」，全局扫描第二趟加「`66` 不与 `N66` 形式假匹配」。现在 `66 8E C0` 退成 `db 0x66, 0x8E`。

> **订正（当日稍后，TC-068）**：上面 `8C` 的两行（`r32/m32` / `r64/m64`）与「想写 32 位必须显式 `mov dword [rax], es`」都已被推翻——硬件实测内存目的恒写 2 字节（ADR-0018 §1.4），`dword` / `qword` 标注现在报错。现行数据行见下一节。

**结果**：类型词 82 → **83**、形式 2458 → **2462**、助记符 1204 不变；`test_lang_asm` 8525 → **8530**、`test_lang_disasm` 1455 → **1500**；全量往返 2692 → **2701**（残余仍是 12 条表达力边界，零回退）。

### 2026-11-20：`8C` 的内存形式收回 `m16`（TC-068 / ADR-0018 补记）

TC-067 把 `8C` 的内存形式写成 `r32/m32` / `r64/m64`，等于声明「内存写 4/8 字节」。硬件探针（`ml64` 发原始字节、C 侧填 `0xFF` 执行后读回，`temp/masm/hwprobe/`）证明 `8C 00` / `66 8C 00` / `48 8C 00` **都只写 2 字节**，`66` 与 `REX.W` 只改寄存器侧位宽。数据行改为与 `8E` 侧同构：

```
mov  r32/m16,sreg   GPR.NONE:8C/s          # 8C C0（寄存器目的）/ 66 8C 00（内存）
mov  r64/m16,sreg   GPR.NONE:8C/s          # 48 8C C0 / 66 8C 00
```

两条判据：

1. **标注必须名副其实**。`mov dword [rax], es` 被接受却不生效（写的不是 4 字节）比拒收更危险——它不报错、还编出了字节。现在报
   `operand 1 of 'mov' must be a 2-byte memory operand (explicit size is4 bytes)`，与 MASM `A2022` / NASM `invalid operand sizes` 一致。
2. **`66` 仍发**。`8C 00` 与 `66 8C 00` 在硬件上等价，Tatum 只产后者（字节自描述、与 SDM 的操作数尺寸文本一致）。代价是 `8C 00` / `48 8C 00` 成为**汇编不出**的编码，反汇编整条退 `db`——判据是「`/s` + 内存目的 + 类型词两侧宽度不等 + **不是向量类型词**」（`store_mem_width_differs`），不特判助记符。最后一条限定是实测补的：`movss xmm/m32, xmm` 的两侧宽度也不等（16/4），可它的宽度由 `F3` 与 `m32` 定、`gw` 不参与，`movss [rax], xmm0` 照常可往返——漏了这条会把整个 SSE / MMX 存储族误判成「汇编不出」。

**匹配层不需要跟着改**：`match_gpr_desc` / `match_vpath_desc` 对内存本来就按 `mem_w` 校验显式宽度，`r32/m16` 的 `mem_w = 2` 自然拒掉 `dword`。新加的只是**诊断优先级**：宽度冲突优先于「末位失配」上报，且要求其余操作数的种类都对得上（否则 `mov dword [bx], cr0` 会被误报成宽度问题）。

**结果**：类型词 **83**、形式 **2462**、助记符 **1204** 三个计数都不变（只换类型词，不加行）；`test_lang_asm` 8530 → **8546**；`test_lang_disasm` 用例数不变，检查数 1500 → **1494**（两条 db 用例跳过往返三连断言）；全量往返 `ok` 2701 → **2704**、`bad` 仍 **12**。

### 2026-11-19：3DNow! 的「后缀 imm8」编码种类（TC-049 / ADR-0043）

**这是本项目第一次遇到「ModRM 之后跟一个固定字节」的编码形状。** 3DNow! 的 `0F 0F /r` 里，`0F 0F` 两个字节本身不是指令，Reg/rm 是常规的「mm 目的 / mm 或 m64 源」，真正决定这条指令做什么的是 ModRM（含 SIB/disp）**之后**的那个 imm8（AMD 的 opcode suffix）：`pfadd … 9E`、`pfmul … B4`。

十种编码种类里没有一个表达得了：`FIXED` 没有 ModRM；`SSE` 的 `+ib` 是**用户写的立即数操作数**，而这里后缀是编码的一部分；`X87` 的指令身份在转义字节、`GPR` 在组号，位置都不对。

于是新增 `kind=10` 与规格 `3DNOW.<ss>/r`：

| 项 | 取值 |
| --- | --- |
| 生成器解析 | `ENC_3DNOW_RE = ^3DNOW\.([0-9A-Fa-f]{2})/r$` |
| 编译结果 | `kind=10, map=1, opc=0x0F, pp=0, w=0, ext=0xFF, suffix=<ss>` |
| 新字段 | `InsnForm.suffix`（`unsigned char`，designated initializer 加入，既有行零影响） |
| 发射 | 复用 `emit_legacy_modrm(map=1, opc=0x0F, …)`，随后 `put8(suffix)`——共 6 行 |
| 校验 | 操作数表必须恰为 `mm,mm/m64`；只允许 `/r` |

**为什么后缀不走 `+ib`。** `+ib` 的整条链路（「末尾操作数必须是 imm8」的校验、立即数种类与值域的匹配、`emit_trailing_imm8` 从操作数取值）都建立在「它是个操作数」上。后缀不是操作数，走 `+ib` 就要在三四处的校验里都开一个「但 3DNow! 例外」的口子；而且用户写错后缀会**静默编出另一条指令**。

**为什么复用 `emit_legacy_modrm`。** 它的职责就是「前缀 + `0F` + [38/3A] + 操作码 + ModRM + SIB + disp」，`map=1, opc=0x0F` 恰好产出 `0F 0F`。3DNow! 与 SSE 的唯一差别是尾巴多一个固定字节，复制一套 ModRM 发射只会让两边漂移。

**顺带的两个判据。** `femms` 是 `0F 0E`（无 ModRM、无后缀），走既有 `FIXED`；`prefetch` 是 AMD 的 `0F 0D /0`，走既有 `SSE`，门控用 `amd3dnow` 而非 `sse`（Intel 至今没有 `/0` 这个编码）。`pmulhrw` 是唯一没有 NASM 对拍的一条——NASM 3.02 已不认这个助记符，字节由 iced-x86 回读确认；助记符集合以 AMD APM 为准，NASM 只是逐字节对拍的基线。

**结果**：助记符 1172 → **1198**、形式 2423 → **2449**、`test_lang_asm` 8361 → **8435**；覆盖探针的 `tatum_err` 51 → **2**（`sysretq` 刻意不登记、`vgetexpss` 三操作数刻意拒收），TC-044 建立的缺口清点就此结案。

### 2026-11-18：远指针的符号求值（TC-028 / ADR-0027）

**这一批不动数据表。** `FAR.<opc>` 规格的字节序（opcode + off + seg16）与偏移宽度（随模式 2/4 字节）都没变，改的是**操作数表达式能不能含符号**：

| 侧 | 规则 | 理由 |
| --- | --- | --- |
| 偏移 | 接受常量表达式（含符号），求值为**绝对地址** | `-f bin` 下符号有确定值（`org` 参与），与 `moffs`（ADR-0016）、`[disp]` 同口径 |
| 段 | 仍必须是常量 | 标签值是地址、段基是选择子，差一个 `/16` 折算；NASM 直接拿绝对地址当段基编字节，属刻意偏离 |

**为什么不需要重定位。** `--format=elf64` 只接受 `bits 64`，而长模式没有 `ptr16:16`/`ptr16:32` 的立即远跳——形式本身不存在，就没有可重定位的字段。所以 ADR-0009 §2(5) 的「远指针的符号/重定位」里，符号落地、重定位作废。

**为什么不会破坏两趟定长。** 段恒 2 字节、偏移 2（`bits 16`）/4（`bits 32`）字节，宽度只由模式决定、与值无关；`eval_maybe_symbol()` 第一趟对含符号表达式取 0，第二趟取真实值。值域检查仍在第二趟（`0..0xFFFF` / `0..0xFFFFFFFF`），语法层不判——否则会分裂成「常量在语法层、符号在发射期」两套口径。

### 2026-11-18：80286 系统指令族的三条尾巴（TC-027 / ADR-0026）

**先说清一件事：这一族 16 条里，13 条早就实现了，只是不在数据表里。**`0F 00` 六条与 `smsw`/`lmsw` 在 `enc_desc_rm()`、`0F 01 /0../3` 与 `invlpg` 在 `enc_desc_mem()`，都是 `lang_asm.c` 的手写路径。缺口统计若只查 `insns.dat` 就会把 13 条全记成缺失（TC-027 初版卡就是这么错的）。真正缺的只有 `lar`/`lsl`/`arpl`，本次补上，并修一处门控。

**① `lar`/`lsl`：宽度由目的寄存器定，源恒 r/m16。**

```
lar         gprW,rm16s        GPR.0F:02/r              i286
lsl         gprW,rm16s        GPR.0F:03/r              i286
```

源的约束是「16 位寄存器或 16 位内存、宽度词可省、**不参与共享宽度**」。三个候选的差别（ADR-0026 D2 有完整表）：`gprmW` 把源的宽度并进共享宽度，于是 SDM 的正规写法 `lar eax, word [eax]` 被判成冲突、错误的 `lar eax, dword [eax]` 反而放过；`rm16` 属 `K_GPATH`，其 `F_FIXED_SRC` 会强制内存必须写宽度前缀（`lar eax, [eax]` 报「需要宽度」）。为此新增**类型词 `rm16s`**：`K_VPATH` + `F_NOSHARE`，宽度只做校验、内存宽度词由 `F_MEM_REQ` 缺省（未置）放行。生成器加一个词条即可，C 代码零改动。

**② `arpl`：恒 16 位、恒不发 `66`，长模式不存在。**

```
arpl        gprmW,gpr16       GPR.N64.N66.NONE:63/s    i286
```

目的写 `gprmW` 而非 `gpr16` 是 `/s` 的硬约束（生成器要求第一操作数「能落内存」）；代价只是 `arpl dword [bx], cx` 的宽度冲突报在操作数 2 上。

**③ `invlpg` 的 80386 门控（BUG-022）。** 手写路径只判了 `CPU_FEAT_I286`，`cpu 286` 下会静默编出 `0F 01 3F`。`enc_desc_mem()` 增加 `feat` 参数（0 表示无额外要求），`invlpg` 传 `CPU_FEAT_I386`；仍先判 `I286`，8086 的「0F 前缀不存在」文案不变。

**结果**：形式 2263 → **2266**、助记符 1058 → **1061**、类型词 80 → **81**；`test_lang_asm` 7886 → **7940**；三模式 66 例与 NASM 逐字节比对只剩两处刻意偏离（`lar rax, …` 的 `REX.W`、源写 `ebx`/`dword` 报错）。

**遗留**：那 13 条手写实现没迁——它们的宽度词表达的是**结构字节数**（`sgdt tword [bx]`、`invlpg byte [bx]`），数据表的宽度词只表达「发不发 `66`」。要迁得先给数据表引入「结构宽度」，属独立任务；且表查先于手写分派，重复登记会把旧路径遮蔽。

### 2026-11-19：编码长度择优（TC-033 / ADR-0032）

**两条都是「同义更短」，语义零变化。**

**① `mov gpr64, imm` 的零扩展短形式（D1）。** `B8+r id` 在长模式写的是**32 位目的寄存器**，硬件把结果零扩展进 r64，所以 `0..0xFFFF_FFFF` 的常量走这条只有 5 字节（r8–r15 加 `REX.B` 成 6 字节），且值与源码相同。新增立即数码 **`idz`**：字段 4 字节、不做符号扩展、不发 `REX.W`。一个码同时固定三件事，比给 `GPR.` 旗标组加 `Z32` 更省事——`/f`、`/o` 两条路径都只按 `width` 判 REX.W，加一个否定项即可。

行序上 `B8/o+idz` 排在 `C7/0+iz` **之前**：秩表插在 `id` 与 `is` 之间（`IMM_RANK` 是独立秩表，动它不影响 `InsnDef`/`InsnForm` 的数值），于是负数（`mov rax, -1`）由 `idz` 让位给符号扩展形式，`0x100000000` 这类仍落到 `B8/io`。匹配阶段对**符号立即数**一律 `BLOCKED`（两趟长度一致），`mov r64, sym` 因此仍旧走 `C7/iz` 的 movabs 特殊路径。

**② 无基址 `[reg*s]` 的地址压缩（D2）。** `s ∈ {2,3,5,9}` 改写成 `[reg + reg*(s-1)]`：base 与 index 取同一寄存器、比例降到 `s-1`（1/2/4/8，正是 SIB 能直接表达的四个值），省掉「无基址 + disp32」的 4 字节。改动落在解析期的地址项处理，与既有的 `[reg*1] ≡ [reg]` 紧邻，`mem_analyze` 一行未改。三条边界：`rsp`/`esp` 不能作变址的既有判据在改写**之前**生效（`[rsp*2]` 仍报错，与 NASM 一致）；`r12` 合法（REX.X 补齐第 4 位，`[r12*2]` → `4B 8B 04 24`）；**有基址时** 3/5/9 表达不了，报错。`eval_scale` 的白名单随之由 {1,2,4,8} 放宽到 {1,2,3,4,5,8,9}。

**不做（D3）**：分析稿 §3.1 的「收集前 K 个匹配形式各编码取最短」通用层。理由是本批两条缺口用「一行数据 + 一个判据」「解析期一次改写」就解决，而通用层要把发射从「首匹配即 `return emit_*_form()`」改成试编多个形式，必须重新论证 `strict` 语义、诊断文案与两趟长度一致性——正是 E 批拒绝迁移手写编码器的同一个风险。

**结果**：形式 2281 → **2282**、类型词 82 不变、助记符 1064 不变；`test_lang_asm` 8062 → **8094**；20 例 `mov`/寻址写法与 NASM 3.02 逐字节一致（含 `[r13*2]` 的 disp8=0 与 `[r12*2]` 的 X+B 同发）。

### 2026-11-19：与 NASM 对拍的补口（TC-032 / ADR-0031）

**起因**：拿 60 组写法与 NASM 3.02 逐字节对拍，缺口集中在「64 位操作数配立即数」与「同一编码的第二个助记符名」，全是**判据缺项**，不动编码骨架。

**① 64 位立即数的两条路（D1/D2）。** 原先 `mov gpr64,imm` 只有 `C7/0+iz` 一行，`mov rax, 0x100000000` 直接报「值超出范围」。补 `mov gpr64,imm GPR.NONE:B8/o+io`（10 字节）排在 `C7/0+iz` **之后**——窄立即数在前是生成器排序契约（IMM_RANK），能装进 32 位符号扩展的常量仍走 7 字节的 `C7`。

真正的坑不在数据行，而在「装得下但值不对」：`mov rax, 0xFFFFFFFF` 落 `C7/0+iz` 编成 `48 C7 C0 FF FF FF FF`，硬件符号扩展出 `-1`，与源值 `4294967295` 不同量。判据是**往返**——64 位操作数配 32 位立即数必须满足 `(int64_t)(int32_t)v == v`。落地分两处、同源：`insn_imm_selectable()` 升级成三态返回（`IMM_SEL_OK/BLOCKED/RANGE`），`RANGE` 表示「形式本身合法，只是这个值放不进去」，于是 `C7` 被挡下、`B8` 接住；发射端 `emit_gpr_form` 再判一次，给的是带值的文案而非「操作数 2 必须是通用寄存器」。

同时修掉一个**既有判据错误**：`imm8_ext_fits()` 把有效宽度夹到 `min(width,4)`，于是 `and rax, 0xFFFFFFFF` 被当成合法 imm8 编成 `48 83 E0 FF`（值错）。改成按操作数真实宽度（上限 8 字节）算掩码后，`and rax, 0xFFFFFFFF` / `test rax, 0x80000000` 都正确报错，`and rax, 0x7fffffff` 不受影响。

**偏离 NASM（D2）**：NASM 对 `and rax, -1` 只给 warning、照编 `48 83 E0 FF`（值错）。Tatum 选择报错——**值正确优先于「能编出来」**。不引入零扩展择优（`B8 id` 5 字节 + 隐式零扩展）是留给择优层的独立议题。

**② 累加器短形式的 64 位成员（D3）。** `$arith` 组只有 `ax`/`eax` 两行 `/f` 短形式，`test` 也只有 `al`/`ax`/`eax`。补 `$arith rax,imm` 与 `test rax,imm`，**位置与 `eax` 完全相同**（`83` 之后、`81` 之前），`add rax, 0x1234` 因此从 7 字节降到 6 字节的 `48 05 id`。操作数宽度由固定寄存器操作数（`OPK_FIXREG` 的 `reg_w=8`）提供，`REX.W` 由 `emit_gpr_form` 既有判定发出，`/f` 编码种类零改动。

**③ 别名（D4）。** `movsxd gpr64,rm32`（`63 /r`，与 `movsx rax, ebx` 同编码）、`pushfq`/`popfq`（`FIXED.m64.9C`/`9D`，只在长模式）、`st0`–`st7` 作为 `st(0)`–`st(7)` 的等长写法（落到 `x87_name_index()`，与 `st`/`st(N)` 共用一条路径）。`st0`–`st7` 因此进不了标签名白名单，`st0:` 会被 ADR-0015 的拒绝集挡下。

**结果**：形式 2268 → **2281**（`$arith` 组 8 行展开）、助记符 1061 → **1064**、类型词 82 不变；`test_lang_asm` 8008 → **8062**；60 组对拍里两条刻意偏离（`mov rax, 0xFFFF_FFFF` 从 5 字节变 10 字节、`and`/`add` 一类改为报错），其余逐字节一致。

**不做**：零扩展立即数的长度择优（`mov rax, imm32` 是否该发 5 字节 `B8 id`）、`B8 io` 在 bits 16/32 的门控。两条都属编码骨架层，理由见 ADR-0031 D2「后果」。

### 2026-11-19：既有小问题清理（TC-031 / ADR-0030）

**三处都是「数据/判据的补漏」，不动编码骨架。**

**① `xchg r64, rN` 的短形式（D1）。** `90+r` 短形式原先只登记了 `gpr16,ax`/`ax,gpr16` 与 `gpr32,eax`/`eax,gpr32` 四行，64 位回落到 `87 /r`（3 字节），而 NASM 用 `48 93`（2 字节）。补两行 `xchg gpr64,rax` / `xchg rax,gpr64`（`GPR.NONE:90/o`），并新增类型词 **`rax`**（`K_FIXREG`，`reg_w = 8`、`reg_code = 0`）——它直接走 `OPK_FIXREG` 的通用分支（比重与编码号），不需要新的匹配分支。`REX.W` 由发射端按操作数宽度发，数据行不写任何 w 前缀。

**② `les`/`lds` 的显式宽度词（D2）。** `mfarld` 原先 `mem_w = 2`，`dword` 一律判宽度冲突。改为 `mem_w = -3`，语义是「16 或 32，且必须等于**目的寄存器**宽度」：目的寄存器在前，匹配到源操作数时共享宽度 `*gw` 已就位，所以一致性在 `match_insn_op` 里就能判，无需碰发射端。不用 `OPF_MEM_MODE`：`les`/`lds` 的宽度由目的寄存器定，与模式无关（`bits 32` 的 `les ax, [eax]` 仍是 m16:16）。

**③ 清单 `seg:off`（D5）。** `lst_stmt_src` 逐个记号拼回源码列，冒号后面原本一律补空格，于是远指针渲染成 `0x1234: 0x5678`。判据是「冒号**之前**那个记号是数值字面量（首字符是数字）」才收紧——标签的 `msg:` 后面仍然留空格，`0x1234:target` 与 `0x1234:0x5678` 都收紧。

**结果**：形式 2266 → **2268**、类型词 81 → **82**、助记符 1061 不变；`test_lang_asm` 7980 → **8008**；三模式逐例与 NASM 3.02 一致（`xchg rax, rbx`、`les eax, dword [eax]`、`les ax, word [eax]`）。

**不做**：`xchg` 的寄存器定向（`86 D8` vs `86 C3`，等价同长）与 `rep` 与 `0x66`/`0x67` 的位次（要重构前缀发射与 `body_shift`），理由见 ADR-0030 D3/D4，偏离已在 `syntax` §9.7 登记。

### 2026-11-18：短形式与立即数宽度择优（TC-026 / ADR-0025）

**三类根因一次收口，数据层与发射层各改一处判据。**

**① 短形式去掉 `B16`（13 条数据行）**。`$arith al/ax,imm`、`testal/ax,imm`、`$incdec gpr16`、`xchg gpr16,ax`（两行）、`$shift4`/`$rot`/`sal`
的 `D0`/`D1` 原先全带 `B16`，非 16 位模式被迫退回 `80`/`F6`/`FF`/ `87`/`C0` 形式，每例长 1 字节。去掉旗标后宽度由类型词与 `want_size_prefix()` 决定；
`$incdec gpr16` 改用 **`N64`** 而不是删旗标——`40` 在长模式是 REX 前缀，`inc ax` 在那里必须回落 `66 FF C0`。`B16` 的语义由此收窄为「真的只在 `bits 16` 可选」，`n1` 也不再要求它。

**② `ibs` 的值域改为「imm8 符号扩展可还原」**。新增 `imm8_ext_fits(v, width)`，两条同时成立才算可用：

| 判据 | 作用 |
| --- | --- |
| `disp_fits(v, wb * 8)`，`wb = min(width, 4)` | 原值必须在操作数宽度内——超宽立即数仍报错，不引入 NASM 的静默截断 |
| `(v & mask)` 等于「低 8 位符号扩展」的值 | `0xFFFF`/`0xFF80`/`0xFFFFFFFF` 这类按补码写的立即数也能放进 imm8 |

`min(width, 4)` 是因为 `68` 承载的是 imm32：长模式的 `push 0xFFFFFFFF` 因此算 -1（与 NASM 一致）。`insn_imm_selectable()` 与 `emit_insn_form()` 的 `ibs` 分支用**同一个函数与同一个宽度**（`imm_target_width(a, gw)`），两趟结论一致；`gw == 0` 时按模式默认（`bits 16` 2 字节、`bits 32/64` 4 字节）。

**③ `push imm` 的 `68` 合并为单行 `iz`**。`B16`/`B32`/`B64` 三行删除，换成 `GPR.NONE:68/n+iz`：`iz` 的宽度本来就是「随操作数宽度 2/4」。同时 `iz` 的 `sgn` 从 `width == 8` 改为 `false`——`68` 的 imm32 是按位模式写入的，`0x80000000` 与 `-2147483648` 是同一个字段，原先只有长模式放行，`push 0x80000000` 因此被拒。`B32` 旗标随之**没有任何数据行使用**（保留定义，见 ADR-0025 D3）。

**结果**：`bits 32`/`bits 64` 的 12 类写法与 NASM 3.02 逐字节一致；`bits 16` 的 `push 0xFFFF`（`6A FF`）、`add ax, 0xFFFF`（`83 C0 FF`）首次与 NASM 一致。`insns.dat` 2265 → **2263** 形式（两行 `push` 合并），`test_lang_asm` 7810 → **7886**，对拍矩阵 306 例与 `iced_check` 276 例零 mismatch（`bits 16` 的既有用例无一变化），golden `lang_8086_short` 的 `bits 64` 段随之更新。

### 2026-11-18：`bits 32` 模式地基（TC-024 / ADR-0024，S5a）

**三处数据层改动，两处是新增语法，一处是改正既有行。**

**① `B32` 模式旗标（与 `B16`/`B64` 同构）**。`push imm` 的 `68` 立即数宽度跟模式默认操作数尺寸走：`bits 16` → `iw`、`bits 32` → `id`、`bits 64` → `is`。三个形式不能共用一行——共享宽度 `gw` 会按值挑宽度，`push 0xFFFF` 会被编成 4 字节。实现与 `B16`/`B64` 逐项对齐：`ENC_GPR_RE` 旗标组加 `B32\.`、`ALLOWED_FLAGS` 白名单、`Form.b32`/`InsnForm.b32` 字段、循环头清零（`kind not in (4, 8)` 时清）。**不动 `B16`/`B64` 的既有语义。**

```
push        imm               GPR.B16.NONE:68/n+iw     i80186
push        imm               GPR.B32.NONE:68/n+id     i80186   ← 新增
push        imm               GPR.B64.NONE:68/n+is     i80186
```

**② `BR.A16|A32|A64`：指令级地址尺寸（新语法，`InsnForm.ia`）**。`E3` 数哪个计数寄存器**由地址尺寸决定**，不由模式决定，而这三个助记符没有内存操作数可供 `mem_addr_bits` 推导（ADR-0023 的前提在这里失效）。偏离前 `jcxz` 的 `E3` 在 `bits 32` 编成 `jecxz`、在 `bits 64` 编成 `jrcxz`，两处都是静默错码（BUG-020）。

```regex
^BR\.(?:(A16|A32|A64)\.)?(jmp|jcc|call|sjmp):([0-9A-Fa-f]{2})(?::([0-9A-Fa-f]{2}))?$
```

`ia` 只允许与 `sjmp` 组合（生成器拒绝其它组合）。
发射侧在操作码之前按
`ia != mode_addr_bits(a)` 发 `0x67`；
`ia == 16` 在 `bits 64` 拒绝、
`ia == 64` 在非 64 位拒绝——64
位模式只有 64/32 两种地址尺寸，
`67 E3` 在那里是 `jecxz`。数据行：

```
jcxz        imm               BR.A16.sjmp:E3           -
jecxz       imm               BR.A32.sjmp:E3           i386
jrcxz       imm               BR.A64.sjmp:E3           -
loop        imm               BR.sjmp:E2               -          ← 不带限定
```

`loop`/`loope`/`loopne` 恒数默认尺寸的寄存器，**不要**跟着加限定。

**③ `les`/`lds` 由 `r16,B16,D16` 改 `gprW,N64`**。`C4`/`C5` 在 32 位模式是合法的 LES/LDS（VEX 只在 64 位模式占用这两个字节），原行的 `B16` 让它们在 `bits 32` 完全不可用。改后与同族的 `lss`/`lfs`/`lgs` 写法一致（都是 `gprW,mfarld`），`bits 16` 的 `les ax, [bx]` = `C4 07` 字节不变。

**④ `pusha`/`popa` 去 `o16`**。`60` 压的是**模式默认宽度**的寄存器组，与 `pushf`（`FIXED.9C`，ADR-0021 已按此处理）同一口径。`o16` 会把 `bits 32` 的 `pusha` 编成 `66 60`（那是 16 位压栈，NASM 在 32 位模式无法表达）。`bits 16` 字节不变、`bits 64` 仍由 `n64` 拒绝。

**⑤ 唯一形式被模式门控排除时补报错（BUG-021）**。数据层改动让「某助记符的全部形式都被 `B16`/`B32`/`B64`/`n64` 排除」这条路径变得常见（`bits 32`/`bits 64` 的 `les`），它原来走兜底 `expect_nops`——操作数个数对得上时该函数直接返回 `true`，语句零字节输出且 rc=0。匹配循环现在记 `mode_skip`，在 `best_pos < 0` 且 `same_nops` 时报 `instruction 'x' is not available in N-bit mode`。

**统计**：形式 2262 → **2265**、助记符 1056 → **1058**（+`jecxz`/`jrcxz`）、类型词 80（不变）。

**文档影响**：`insns.dat` 头部「编码规格」表加 `BR.A16|A32|A64` 说明；`guide-add-instruction.md` 的「加一个模式」步骤不变（`B32` 与 `B16`/`B64` 用法完全对称）。

### 2026-11-18：`bits 32` 的宽度随模式三处（TC-025 / ADR-0024 §8，S5b）

**共同前提**：这三处都是「同一个操作数在不同模式下宽度不同」，而 `B16`/`B32` 两行会被生成器的重复行检查判为重复（该检查只看「操作数签名 + 立即数码」，模式旗标不参与）。因此一律改成**单行数据 + 发射端按 `a->bits` 取宽度**。

**① `MOFFS` 去 `o32`/`B16`、改 `n64`，偏移宽度随模式。** 六行的 `0x66` 原本由 `o32` + `bits == 16` 专属分支决定，现在与其它形式合流到 `want_size_prefix(a, mem_w)`——这也让 `mov ax, [0x1234]` 在 `bits 32` 自动得到 `66`。偏移宽度 `bits 16` 两字节、`bits 32` 四字节，值域用 `disp_fits()`；`n64` 的匹配期判定从「只认 `kind == 4`」扩到 `kind == 8`，长模式回落 ModRM（NASM 在长模式也不用 `A0`–`A3`，**字节不变**）。

```
mov         al,moffs8         MOFFS.n64.A0             -
mov         gpr32,moffs32     MOFFS.n64.A1             i386
```

**② 远指针类型词 `ptr1616` → `ptrfar`。** 原名只描述 16 位偏移，`bits 32` 下同一个词要发 off32。`emit_far_form` 的偏移宽度取模式（2/4），段恒 2 字节；解析层门控由「`bits != 16` 拒绝」改「`bits == 64` 拒绝」（长模式的 `EA` 是 ptr16:64，属另一件事）。

**③ `mfar` 的 `mem_w` 由 2 改 -2 + 新标志 `F_MEM_MODE`（4096）。**远间接的三个形态（m16:16 / m16:32 / m16:64）与「显式宽度可覆盖」（`bits 16` 的 `dword`、`bits 32` 的 `word`、`bits 64` 的 `dword`）一行数据表达不完。匹配期 `F_MEM_MODE` 只否掉 `byte`（远指针没有 8 位形式），模式合法性留给发射期——那里才有 `a->bits`：

| 模式 | 缺省宽度 | 合法显式宽度 |
| --- | --- | --- |
| `bits 16` | 2（m16:16） | `word`(2)、`dword`(4 → `66 FF /5`) |
| `bits 32` | 4（m16:32） | `dword`(4)、`word`(2 → `66 FF /5`) |
| `bits 64` | 8（m16:64，`REX.W`） | `qword`(8)、`dword`(4 → 无 `REX.W`) |

连带效应：`bits 64` 的 `jmp far [rax]` 由报错变 `48 FF 28`、`bits 16` 的 `jmp far dword [bx]` 由报错变 `66 FF 2F`，都与 NASM 3.02 一致（缺口修复，ADR-0024 §8.3）。

**统计**：形式 2265（不变——两个 `mfar` 行只改旗标、六条 MOFFS 行只改模式限定与编码串）、助记符 1058（不变）、类型词 80（不变，`ptr1616` 只是改名）。

### 2026-11-18：控制/调试/测试寄存器（TC-022 / ADR-0022）

S3 与 S1/S2 不同：它缺的不是数据行，而是**词法层的名字**——`cr0` 在加行之前是 `undefined symbol`。所以这一段的主角是 `tools/regs.dat`。

**① 新寄存器类走既有的「标志位 + 匹配分支」形状。**段寄存器 `sreg`（宽度 2、`OPK_SREG`）就是现成的模板，本轮按同一形状加三族：`c`/`d`/`t` 三个标志字母 → `RegDef.creg/dreg/treg` → `OPK_CREG/DREG/TREG` 三个匹配分支。**宽度一律写 0**：`reg_is_gpr()`（宽 1/2/4/8）与地址寄存器解析都不会收它们，`r32` 那类类型词也不会误匹配；编码号由 `RegDef.code` 直接给 ModRM.reg，`code >= 8`（`cr8`）由 `build_rex` 自动转成 REX.R。**否决过「按名字前缀判定」**：`reg_lookup` 的结果还参与地址寄存器、标签名拒绝集等多处，字符串判定会把它们全部污染。

**② 匹配分支不碰共享宽度。**`OPK_SREG` 会 `*gw = 2`（段寄存器固有 16 位，`mov ax, es` 靠它决定 `8C` 的编码），CR/DR/TR 恰恰相反——**位宽由指令隐含**，只能来自 GPR 侧。所以三个新分支只判「是不是本族的寄存器」，不改 `gw`：

```c
case OPK_CREG:
    return (op->kind == OP_REG && op->reg && op->reg->creg) ? MATCH_OK
                                                            : MATCH_KIND;
```

**③ GPR 侧用 `gpr32`/`gpr64` + `N66`/`D64`，`r32` 不够用。**先按 `r32` 写了 10 行，实测全报「operand size required for 'mov'」——`match_vpath_desc` 的**非向量**寄存器分支只比对宽度、**不设置 `gw`**（`les`/`lds` 靠 `D16` 兜底才没暴露这一点）。改用 `gpr32`/`gpr64`（`K_GPATH`，会写 `gw`）后又撞上生成器的 `/s` 校验：它要求第一操作数在 `MEM_TYPES` 里，而 `gpr32` 是 `F_REG_ONLY`。最后把 `gpr32`/`gpr64` 加进 `MEM_TYPES`——那条校验的语义本来就是「能当 rm」，不是「一定是内存」。

字节口径：
- `bits 16` 的 `mov eax, cr0` = `0F 20 C0`，**没有 `0x66`** → `N66`；
- `bits 64` 的 `mov rax, cr0` = `0F 20 C0`，**没有 REX.W** → `D64`；
- `bits 64` 的 `mov eax, cr0` 必须拒（长模式只认 r64）→ r32 行带 `N64`；
- `mov dword [bx], cr0` 两侧都拒：`gpr32` 的 `mem_w = 0` 已经挡住。

**④ 顺带修掉 TC-020 留下的一个过宽判据。**`match_insn` 末尾那段「有 N64 形式且操作数里有 r32 → 报『64 位模式不可用』」的文案择优，原本只看「有没有 r32 操作数」。加了 `mov` 的 cr 行之后 `mov es, eax` 也被判成模式问题（`mov` 的 cr 行同样是 n64 + 2 操作数）。改成**「忽略 n64 重跑一遍匹配也成立」**才是真实判据：现在 `mov es, eax` 回到操作数形状的文案，`push eax` 仍报模式问题。

**⑤ 寄存器级能力文案不再一律说 80386。**`reg_cpu_allows` 原来硬编码 `requires 80386 or later`（当时只有 fs/gs 用它）。`cr8` 的最低层级是 `x86-64`，照旧写会说错。现在 i386 沿用 TC-017 冻结的文案，其余层级走 `cpu_feat_name`：`register 'cr8' requires x86-64, which is not enabled by cpu '386'`。

### 2026-11-18：386 新增指令（TC-021 / ADR-0021）

S2 补的是 386 引入、8086/80186/286 没有的那批助记符（`shld`/`shrd`、`lfs`/`lgs`/`lss`、`pushad`/`popad`/`pushfd`/`popfd`、`insd`/`outsd`）。数据行本身平淡，真正的收获是**两处「表达力」空白**——它们都是先有契约、后补实现的半成品。

**① `/s` 的 `cl` 尾操作数：生成器算对了，发射端没跟上。**`shld r/m, r, cl`（`0F A5`）的寄存器源在中间、`cl` 在末位，但 `cl` 没有编码字段。`gen_insn_tables.py` 的 `/s` 校验早就按「跳过 `imm`/`cl`」定下 `reg_idx` 契约：

```python
last = len(ops) - 1
while last >= 0 and ops[last] in ("imm", "cl"):
    last -= 1
```

而 `emit_gpr_form` 只跳过了 `f->imm`，于是 `cl` 会被当成 reg 字段取 `cl->code`（=1），`shld ax, bx, cl` 编成 `0F A5 C8` 而不是 `0F A5 D8`。补一句即可（**不是**给 `shld` 造新 kind：结构就是标准 `/s`，缺的只是一致性）：

```c
if (last >= 0 && (int)f->ops[last] == (int)INSN_OP_CL) {
    last--;
}
```

顺带说明为什么 `shl`/`shr` 那族没暴露这个 bug：它们用 `/N` 把 ModRM.reg 写死，`cl` 根本不参与 `reg_idx` 的计算。

**② `FIXED` 的前缀只能写一个，但语义是正交的两维。**`pushad`/`popad`/`pushfd`/`popfd` 既要「32 位操作数」（`bits 16` 下发 `0x66`）又要「64 位模式不可编码」，而 `ENC_FIXED_RE` 的前缀组是 `(?:(o16|o32|m64|n64)\.)?`——单值。改成「零个或多个」后解析改为集合查找：

```python
r"^FIXED\.((?:(?:o16|o32|m64|n64)\.)*)((?:[0-9A-Fa-f]{2}){1,4})"
r"(?:\.(rep|repc))?$"
```

组合语义无需新定义：`o16`/`o32` 管 `0x66`、`m64`/`n64` 管模式，判定仍在原有两处（`o32` 在 `emit_fixed_form`、`n64` 在 `emit_insn_form` 入口）。

**③ `pushf` 不是「16 位操作数」而是「模式默认宽度」，原来标错了。**`FIXED.o16` 的含义是「本形式的操作数宽度是 16」，于是 `bits 64` 的 `pushf` 发出 `66 9C`（压 16 位标志）。NASM 的 `pushf` 在 64 位模式是 `9C`（压 64 位 RFLAGS）。改法是去掉 `o16`（`FIXED.9C`），显式宽度另立 `pushfw`/`popfw`（`FIXED.o16.9C`，64 位模式 `66 9C`）与 `pushfd`/`popfd`（`FIXED.o32.n64.9C`）。`cbw`/`cwd` 看似同类，但它们在 `bits 64` 的 `66 98`/`66 99` 与 NASM 一致（NASM 把 `cbw` 定义成「16 位累加器」），**不要顺手一起改**。

**④ 三条远指针装载不加 `B16`。** `les`/`lds` 的 `C4`/`C5` 在 64 位模式是 VEX 前缀（TC-024 起这两行由 `B16` 改成 `gprW,N64`——`C4`/`C5` 在 32 位模式是合法的 LES/LDS，`B16` 会让 `bits 32` 完全不可用）；`0F B2`/`B4`/`B5` 没有这个问题，`lfs rax, [rbx]` = `48 0F B4 03`。操作数宽度用 `gprW`（`F_NO_BYTE`，排除 `al`）一行覆盖 16/32/64，源用既有的 `mfarld`（`F_NOSHARE`，`gw` 只由寄存器给）。

### 2026-11-18：32 位操作数尺寸（TC-020 / ADR-0020）

`bits 16` 下 `mov eax, ebx` 原先直接报 `32-bit operands are not supported`。S1 的目标是打通 `0x66`（操作数尺寸前缀）的通路，让全部既有 GPR 形式在宽度 4 上可用——**不是**只加几条 `gpr32` 数据行。

**判据收口到一处**。改前 `0x66` 的判断散落在四个地方，写法各不相同：

| 位置 | 改前 | 问题 |
| --- | --- | --- |
| `emit_gpr_form` | `width == 2 && !f->no66 && a->bits != 16` | 只认宽度 2，`bits 32` 时语义会反 |
| `enc_in_out` | `w == 2 && a->bits != 16` | 同上；另有 `bits 16 && w == 4` 一处硬报错 |
| `enc_sldt_str_smsw` | `allow_wide && op->kind == OP_REG && width == 2 && ...` | 同上，且与「允许宽」多一层耦合 |
| `emit_moffs_form` | 无 | `moffs` 宽度由类型词写死，32 位形式根本不发前缀 |

现在统一成一句「宽度不等于本模式的默认操作数尺寸」：

```c
static bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) { return false; }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}
```

`bits 32` 落地（ADR-0024）后判据**一行未改**即正确——它只比较「宽度与模式默认值是否相同」，`bits 32` 的默认值 32 天然落入条件分支。`f->no66` 仍在判据**之后**单独排除，语义不变（ADR-0018 已固定 `8C`/`8E` 两行的取值）。`moffs` 原本是唯一不经过它的地方（只有「`bits 16` 才发」一个分支）；TC-025 让六条 MOFFS 行也改走 `want_size_prefix(a, mem_w)`，`o32` 前缀随之从数据层移除（ADR-0024 §8.1）——现在**没有例外**。

**CPU 门控挂在宽度上而不是行上**。`gprW` 一行覆盖 16/32/64 三种宽度，逐行标 `feature` 做不到——与 ADR-0017 的寄存器级门控同一思路。判据收成一个函数，**三处共用**：

```c
static bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}
```

三处是 `emit_gpr_form`（数据表路径）、`enc_in_out`（`in`/`out` 的累加器）与 `enc_desc_rm`（`sldt`/`str`/`smsw` 的寄存器操作数）——后两条是**手写编码路径**，不经过数据表的 feature 门控，删掉原来那句硬报错后 `0x66` 会静默发到 8086/286 上（实测确认过：`cpu 80286` + `in eax, dx` 曾编出 `66 ED`）。

原来那句「宽度 4 或 8 一律拦」的闸门因此只剩宽度 8（`64-bit operand is not available in 16-bit mode`）。

**`N64` 是大写，与小写 `n64` 不是同一个词**。`FIXED` 的 `n64`（小写）是**编码串前缀**（`FIXED.n64.06`），`GPR` 的 `N64`（大写）是**旗标**（`GPR.N64.NONE:50/o`）；语义相同（非 64 位模式才可编码）但所在位置不同，不能复用同一个词——生成器的 `ENC_GPR_RE` 旗标组是硬编码枚举，加白名单的同时必须改正则，否则报 `unsupported encoding spec`。

`push`/`pop`/`jmp`/`call` 的 r32 形式必须带它：`50` 在 64 位模式是 `push rax`，`FF /4` 的 `jmp eax` 也不存在。

`N64` 的判定分两个阶段，这一点与 `FIXED` 不同：

| 阶段 | 范围 | 理由 |
| --- | --- | --- |
| 匹配（`match_insn`） | 只对 `f->kind == 4`（GPR） | `jmp m32` 若不在匹配阶段排除，会先接走 `bits 64` 的 `jmp [rax]`（裸内存被 `m32` 抢走，`m64` 的 `D64` 还没轮到） |
| 发射（`emit_insn_form`） | `FIXED`（kind 2）仍在此判 | `push es` 若在匹配阶段排除，诊断退化成「操作数必须是 16 位寄存器」；`FIXED` 没有操作数、接不走别的形式，留在发射阶段文案更准确（TC-014 冻结） |

**32 位累加器的短形式必须补数据行**。三条实测差异（修前 → NASM）：

| 源码 | 修前 | NASM / 修后 |
| --- | --- | --- |
| `add eax, 0x12345678` | `66 81 C0 78 56 34 12` | `66 05 78 56 34 12` |
| `inc eax` | `66 FF C0` | `66 40` |
| `xchg eax, ebx` | `66 87 D8` | `66 93` |

新增行：`$arith eax,imm`（位置与 `ax` 同：`83` 之后、`81` 之前）、`$incdec gpr32`（`{p*8+64}/o`，带 `N64`——`40` 在 64 位模式是 REX 前缀）、`xchg gpr32,eax` / `xchg eax,gpr32`（`90/o`，**不带** `N64`：`93` 在 `bits 64` 下就是 `xchg eax, ebx`）。

`xchg` 的两行让一条既有断言的值变了：`bits 64` 的 `xchg eax, r8d` 由 `44 87 C0` 变 `41 90`。修前 `90+rd` 短形式只有 `gpr16,ax` 一行，r32 走长形式；短形式补上后择优命中，字节更短，iced 解码一致。

**`moffs32` 与 `o32` 必须成对**。类型词新增 `moffs32`（`K_MOFFS`，`mem_w = 4`）与 `eax`（`K_FIXREG`，`reg_w = 4`）；`MOFFS` 编码串加可选 `o32`（语义与 `FIXED` 的 `o32` 同：`bits == 16` 时先发 `0x66`，偏移位数不变，仍是 16 位绝对地址）。生成器强制二者同时出现，缺一个报 `must be used together`——`moffs` 的宽度由类型词决定、前缀由编码串决定，只写一半必然发错前缀。

**`far` 的反向检查是既有静默错码**。`match_vpath_desc` 只校验「要求 far 的形式必须写了 `far`」，不校验反向。加了 `jmp m32` 以后 `jmp far dword [bx]` 会落到 `m32` 上**静默编成近跳转**（`66 FF 27`），`mov far word [bx], ax` 同样被静默编成 `89 07`。修法是在 `emit_insn_form` 入口统一检查（放匹配层会让该形式整条被排除，退化成第一个候选的噪声文案「operand 1 of 'mov' must be 'al'」），并新增 `OPF_FAR_OK`（2048）给 `mfarld`——`les`/`lds`/`lfs` 的内存操作数写 `far` 是允许的。

统计：形式 2214 → **2237**、助记符 1043（不变）、类型词 73 → **76**。

推迟一项：`push imm32`（`68 id`）。加 `GPR.B16.NONE:68/n+id` 后 `push 0xFFFF` 从 `6A FF` 变成 `68 FF FF`——共享宽度（`gw`）的推导把立即数选宽了，NASM 选 `6A`；而 `push 0x10000` 反而报错（NASM `6A 00`）。要先解决「立即数宽度择优」，不在本轮。

### 2026-11-18：`enter` 的双立即数形式（TC-019 / ADR-0019）

`enter` 的编码是 `C8 iw ib`——**一个 16 位立即数加一个 8 位立即数**，这与已有的立即数形状都不同：

| 现有形状 | 立即数形态 | 为什么不能直接用 |
| --- | --- | --- |
| `FIXED.<bytes>` | 无操作数 | 生成器显式校验「操作数最多一个且只能是 `ax`/段寄存器」 |
| `GPR...+ib/iw/...` | **末尾一个**，由 `InsnForm.imm` 单个码描述 | `insn_imm_selectable()` 只看 `ops[nops-1]`，装不下两个立即数 |
| `FAR.<opc>` | 一个 `ptrfar`（原名 `ptr1616`）拆两段 | 语义不同（`seg:off` 倒装） |
| `MOFFS.<opc>` | 一个 `moffs` 的偏移（宽度随模式） | 只有一个立即数 |

于是新增 `kind=9`（`ENTER.<opc>`），数据行：

```
enter       imm,imm8          ENTER.C8                 i80186
```

两个立即数的**宽度由 kind 隐含**（第一 16 位、第二 8 位），签名写成 `imm,imm8` 只为校验与诊断可读——这是 `insns.dat` 里唯一一处「签名不表达宽度」的地方，注释已写明。发射顺序是 `opc` → `le16(v1)` → `u8(v2)`，与源码书写顺序一致（不像 `FAR.` 需要倒装）。

**不需要 `B16`/`B64`**：`C8` 后的 2 + 1 字节与模式无关，`bits 16` 与 `bits 64` 产出完全相同（NASM 3.02 实测亦同），不存在需要模式限定的形式。

**值域**：帧大小 `-0x8000..0xFFFF`（与 `emit_moffs_form` 的 disp16 同口径，允许符号引用——两趟恒 3 字节）、层数 `-0x80..0xFF`（复用 `sse_imm8_operand` 的 `value_fits(v, 8, false)`）。越界**报错**而非像 NASM 那样 warning + 截断。

**与 INV-03 的关系**：`kind` 是编码形状的类别而非逐指令硬编码，选哪个 shape 仍由数据行决定——与 `FAR.`/`MOFFS.` 同处置。形式 2213 → 2214、助记符 1042 → 1043。


### 2026-11-18：`8C`/`8E` 的操作数宽度语义（TC-018 / ADR-0018）

`bits 64` 下 `mov ax, es` 编成 `8C C0`——64 位模式默认操作数尺寸是 32，这串字节实际是 `mov eax, es`（iced 判 `MOV_rm32_Sreg`），**静默写 4 字节**。根因不是缺形式，而是**同一个 `N66` 标志在两条数据行上正确取值相反**：

```
mov  r16/m16,sreg  GPR.N66.NONE:8C/s   # 修复前
mov  sreg,r16/m16  GPR.N66.NONE:8E/r
```

`emit_gpr_form` 的 `0x66` 判据本身已经是模式感知的：

```c
if (width == 2 && !f->no66 && a->bits != 16) { put8(b, 0x66); }
```

「`bits 16` 不发 `66`」已由 `a->bits != 16` 承担，所以：

| 行 | `N66` 的作用 | 结论 |
| --- | --- | --- |
| `8C`（写 r/m） | 重复抑制：`bits 16` 多余、`bits 64` 有害（16 位写少了 `66`） | **删掉** |
| `8E`（读 r/m） | 只取低 16 位，位宽不改变编码，两种模式都不该发 `66` | **保留** |

修法就是 `8C` 行删 `N66`，**没有改一行 `lang_asm.c`**，`lang_insn_tables.h` 的 diff 只有 1 行（该形式的 `no66` 位 1 → 0），类型词 / 形式 / 助记符数全不变。

**为什么不按模式拆成 `B16` / `B64` 两行**：生成器的重复行检查只看「操作数签名 + 立即数码」，`B16`/`B64`/`D16`/`D64` 不参与去重，同签名两行会被判重复行而拒绝（`push`/`pop` 就是这样被逼成 `m64+B64` / `m16+D16`）。本行的 `bits 16` 行为已由守卫覆盖，根本不需要拆行——这是「先看清守卫，再决定要不要加行」的一次提醒。

**连带变化**：裸内存 `mov [rax], es` 由 `8C 00` 变 `66 8C 00`。裸内存没有宽度操作数，宽度只能取数据行声明的 `m16`，`N66` 在时被掩盖。新行为与 `mov [rax], ax` = `66 89 00` 的既有惯例一致。

**判据不跟 NASM**：NASM 3.02 对 `8C` 的**内存**目的形式漏 `66`（`mov word [rax], es` → `8C 00`，同样写 4 字节），按既有口径（ADR-0012 §5、BUG-015）以 SDM + iced 回读为准。

### 2026-11-18：`moffs` 接受符号偏移（TC-016 / ADR-0016）

`A0`–`A3` 的绝对地址形式此前只在偏移是**常量**时匹配，符号偏移回退到 ModRM（`mov al, [msg]` → `8A 06 00 01`，NASM 是 `A0 00 01`，每处多 1 字节）。ADR-0012 D5 当初的顾虑是「要给 16 位偏移新增重定位类型」，但 `bits 16` 强制 `-f bin`，bin 输出没有重定位段，符号在第二趟就是确定值。

| 改动 | 位置 | 说明 |
| --- | --- | --- |
| 删去 `op->disp_has_symbol` 排除 | `match_moffs_desc` | 模式边界改由数据行的 `B16` 承担——`MOFFS` 只有 16 位四条行，`bits != 16` 时它们已不参与匹配 |
| 注释改为两趟口径 | `emit_moffs_form` | `eval_maybe_symbol()` 第一趟取 0 定长（3 字节），第二趟求真值并检查 disp16 值域 |

**失败语义的变化**：符号值超 `0xFFFF` 时由「静默回退 ModRM」变为报 `offset N out of range for the 16-bit absolute address form`。8086 的绝对地址本就只有 16 位，报错比悄悄换编码有用（与 BUG-016 的处置同向）。

**对照（`bits 16` + `org 0x100` + `msg: db 1`）**：`mov al, [msg]` = `A0 00 01`、`mov ax, [msg]` = `A1 00 01`、`mov [msg], al` = `A2 00 01`、`mov [msg], ax` = `A3 00 01`、`mov al, es:[msg]` = `26 A0 00 01`，与 NASM 3.02 逐字节一致；`bits 64` 零变化（走 `8A 04 25 <disp32>`）。

### 2026-11-18：`fs`/`gs` 与寄存器级 CPU 层级（TC-017 / ADR-0017）

`regs.dat` 只登记了 `es`/`cs`/`ss`/`ds`（编码 0–3），`fs`/`gs`（编码 4/5）完全缺失，`push fs` 报 `undefined symbol 'fs'`。难点不在加两行，而在**「寄存器从哪一代 CPU 起可用」
在数据层没有表达**：`mov r16/m16,sreg`（`8C /s`）是一行覆盖全部段寄存器的，行级 `feature` 是整行属性，标 `i386` 会连 `mov ax, es` 一起禁掉——与 ADR-0012 D2 是同一类陷阱。

| 改动 | 位置 | 说明 |
| --- | --- | --- |
| 新增可选第 5 列 `cpu`（isa key） | `tools/regs.dat` | `fs 2 4 s i386`、`gs 2 5 s i386`；生成器转成 `RegDef.cpu`（`CpuFeat`，缺省 0 = 无要求） |
| `REGS = load_regs()` 后移到 `load_dat()` 之后 | `tools/gen_cpu_tables.py` | 校验 `cpu` 列必须是 `cpus.dat` 的 isa key |
| `PFX_FS`/`PFX_GS` + `prefix_kind` 穷举 | `lang_asm.c` | 原实现 `default → PFX_DS` 会把 fs/gs **静默当成 DS** |
| 段前缀表改显式数组 | `emit_seg_prefix` | 原算式 `0x26 + (code & 3) * 8` 对 4/5 算出 `26`/`2E`（ES/CS） |
| `reg_cpu_allows()` + 三处调用 | `dispatch_insn` 入口、`encode_insn` 的前缀词分支、`seg:` 绑定处 | 文案 `register '%s' requires 80386 or later`；判据挂在寄存器而非助记符 |
| 四条 `FIXED.0FA0/0FA1/0FA8/0FA9` + `i386` | `tools/insns.dat` | `push`/`pop fs/gs`；**不加** `n64`（64 位模式合法） |

**两处必须同时改**：`emit_seg_prefix`（管 `seg:` 操作数）与 `prefix_byte`（管前缀词写法）各有一份前缀字节表，只改一处会让 `fs:` 与 `fs movsb` 中有一条编错。实测 `fs movsb` = `64 A4`、`gs movsb` = `65 A4`、`mov ax, fs:[bx]` = `64 8B 07`，与 NASM 3.02 一致；`gs stosb` 报「ES 段不可超越」（与 NASM 同）。

**连带**：`fs`/`gs` 进入 `reg_lookup` 后，`fs:`/`gs:` 作**顶层**标签名被 ADR-0015 的校验自动拒绝（`label name 'fs' is a register`）；`.fs:`/`.gs:` 局部标签仍可用（`90 90 EB FD`）。

### 2026-11-18：`FIXED.n64` 非 64 位限定（TC-014 / BUG-014）

`bits 64` 下 `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/ `pop ds` 七条一直编出单字节（`06`/`07`/`0E`/`16`/`17`/`1E`/`1F`），而 64 位模式整族已取消（只剩 `fs`/`gs` 的 `0F A0`/`0F A8`）。根因是 `FIXED` 的编码串只认 `o16`/`o32`/`m64` 三个前缀，其中 `m64` 表达的是「**仅** 64 位」；这七条要的恰好是反方向——「除 64 位以外都合法」。

| 改动 | 位置 |
| --- | --- |
| `ENC_FIXED_RE` 的前缀组加 `n64` | `tools/gen_insn_tables.py` |
| `InsnForm` 加 `n64` 字段、发射 `.n64 = %d` | 生成器 + `src/lang_insn_tables.h`（重生成） |
| 七行加 `n64.` 前缀（如 `FIXED.n64.06`） | `tools/insns.dat` |
| 64 位报 `not available in 64-bit mode` | `src/lang_asm.c` 的 `emit_insn_form`，与 `only64` 相邻 |

**判据是 `bits == 64`，不是「列出 16 与 32」**：64 位是唯一让这七条非法的模式；`bits 32` 落地（G4）后它们天然合法，写死 16/32 等于留下一条将来必须改的断言。

**放在发射阶段而不是匹配阶段**：`B16`/`B64` 那类模式限定是「同一操作数签名的两种形态里挑一个」，必须在匹配时筛掉；这七条没有竞争形式，若在匹配阶段跳过该形式，匹配会落到别的形式上空手，最终诊断退化成 `operand 1 of 'push' must be …`——把「这条指令不能编」误报成「操作数不对」。`only64` 的现成位置就在发射阶段，`n64` 与它对称。

**前缀写小写 `n64`**：与既有的 `FIXED.o16`/`FIXED.m64` 同风格（数据文件里 `FIXED` 的前缀一律小写）；`N64` 只是叙述里的名字。

**验证**：`test_lang_asm` 7060 → 7098 项（7 条 64 位负例、7 条 16 位正例、同族 `push`/`pop` 的 gpr/mem 形式不受波及、`push fs`/`gs` 仍报 `undefinedsymbol` 以锁住已知缺口）；
`check_insn_tables.py` 补一正一反样例（`FIXED.n64.06` 须写入 `.n64 = 1`，`GPR.n64.…` 仍须按 `unsupported encoding spec` 拒绝）；`bits 16` 字节零变化，`nasm_diff_8086` 299 例零变化（矩阵全部是 `bits 16`）。

### 2026-11-18：G6 前置 `0F` 门控与长条件分支展开（TC-010 / ADR-0012 D2/D3）

**目标**：`cpu 8086` 下不再产出 8086 上不存在的字节，同时保住「跨过 127 字节的条件分支」；`bits 64` 与 `bits 16` 默认 cpu 的字节零变化。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| 映射级门控 `f->map != 0 && f->br == 0 && !cpu_has(I286)` | `src/lang_asm.c` 的 `enc_insn_db` | `0F`/`0F38`/`0F3A` 是 80286 引入的**整段操作码空间**，按映射级判比逐行补 feature 更贴近事实，也不会漏行（含将来新增的行）。分支形式除外——`jcc` 的 rel16（`0F 8x`）与 rel8（`7x`）**共用一行**（`BR.jcc:8x:7x`），在这里挡掉会把短形式一起弄丢 |
| 手写路径的门控（`enc_desc_mem` / `enc_desc_rm`） | 同上 | `sgdt`/`lgdt`/`sldt`/`smsw` 一族是手写编码器，不经模式数据库，映射级规则抓不到，须在入口判一次 |
| 松弛三态：`branch_near[]` = 0 短 / 1 近 / 2 展开 | 同上 `relax_step` + `emit_branch_form` | 展开是**第三种布局**（5 字节），不是「更长的近分支」。加一个取值比新增并行数组简单，且两处共用同一数组，不会不同步。判据取 `cpu_has(I386)` 而不是行 feature：`jcc` 的两种形态是同一行的属性，标 `i386` 会把 rel8 也挡掉 |
| `BranchRec.expand`（仅 `f->br == 2` 且 16 位） | 同上 | 展开只对条件分支有意义：`jmp` 的 rel16 是 8086 原生 `E9`。第一版漏了这个限定，`jmp target` 被按 `opc2 ^ 1` 编成 `EA …`（`jmp far`），是「同一条数组被两类分支共用」踩出来的 |
| 42 条 `0F` 数据行的 feature 标注 | `tools/insns.dat` | `FIXED` 形式（`cpuid`/`rdtsc`/`ud2`/`clts`…）的编码串里没有 `map` 字段，映射级门控抓不到，**只能**靠 feature；其余行标注顺带让 `cpu 286`/`cpu 386` 目标更精确 |

**分工结论（写进契约）**：**「整段空间不存在」用映射级规则，「某个形式要多少扩展」用行级 feature**。两者不重复：映射级保证 8086 侧不漏，行级保证 286/386/486 侧精确。8086 侧诊断因此统一为 `requires 80286 or later (0F-prefixed opcodes do not exist on the 8086)`（映射级先触发、覆盖已记录的行级要求——对 8086 用户，「整个 0F 不存在」比「movzx 要 386」更根本），`FIXED` 行与 286+ 目标仍报具体能力位。

**展开形态**：`je far_l` → `75 03 E9 <rel16>`，即**取反**条件的短跳（`74 ^ 1 = 75`）跳过紧随的 `jmp rel16`（3 字节）。`put8` 在这里只写 3 字节操作码，位移字段由既有的 `insn_addr + b->len + rel` 公式自动算对（`b->len == 3`、`rel == 2`）。

**验证**：`test_lang_asm` 7060 项全绿（本批 +64）；`nasm_diff_8086` 299 例 `same` 249 → 275、`len` 26 → 0、`nasm_err` 2 → 0、`both_err` 13 → 15、`mismatch 0`；`iced_check_8086` 补了「两条指令 = 取反短跳 + jmp」的判据后 276 例 0 mismatch（原来只认「一条指令」，展开形态会被误报）；Golden `lang_8086_branch`（220 字节，与 NASM 逐字节一致）。

### 2026-11-18：G3 8086 短编码形式与别名（TC-009 / ADR-0012）

**目标**：`bits 16` 下补齐 8086 的原生短编码（moffs、`90+r`、`40+r`、累加器立即数）与 3 个别名（`retn`/`loopz`/`loopnz`），把 8KB BIOS 映像装进 8176 字节的代码区；`bits 64` 字节零变化。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| 第 9 类编码规格 `MOFFS.[B16.]<opc>`（`kind = 8`） | `tools/gen_insn_tables.py` | `A0`–`A3` 是「操作码 + 16 位偏移」，没有 ModRM：`GPR` 的 `/r`/`/s`/`/o` 都隐含 ModRM，`/n` 又不带操作数，都无法表达 |
| GPR 新编码后缀 `/f`（`modrm = 5`） | 同上 + `src/lang_asm.c` 的 `emit_gpr_form` | 累加器立即数（`04`/`05`/`A8`/`A9`…）操作码完全固定、无 ModRM，操作数只参与匹配。复用 `/o` 不行：`/o` 会把操作码低 3 位清零（`0x04 & ~7 = 0`） |
| 类型词 `al`、`moffs8`、`moffs16`（总 73 个） | 同上 | `al` 只是 `ax`/`cl` 那套固定寄存器机制（`K_FIXREG` + `reg_w=1`/`reg_code=0`）的又一实例；`moffs8`/`moffs16` 是新的匹配类别（绝对地址、常量偏移） |
| `/o` 取号改为「第一个 `K_GPATH` 操作数」 | `src/lang_asm.c` | `xchg ax, gpr16` 的 `ax` 是固定寄存器、不进操作码；恒取 `ops[0]` 会把 `ax` 的编号（0）编进去，`xchg ax, bx` 变 `90`（nop）。单操作数 `/o` 形式（`push`/`bswap`/`mov imm`）行为不变 |
| 30 条数据行 | `tools/insns.dat` | 短行必须**排在长行之前**（行序首匹配）：`moffs` 四行在 `mov gpr*,gprm*` 之前、两条 `xchg` 在 `xchg gprm*,gpr*` 之前、`$incdec gpr16` 在 `FF /N` 之前、`$arith al/ax,imm` 与 `test al/ax,imm` 在 `80`/`F6` 之前 |
| 组宏替换支持串联运算（`{p*8+64}`） | `tools/gen_insn_tables.py` | `inc`/`dec` 的组值是 ModRM 组号 0/1，`40+r`/`48+r` 需要「组号 × 8 + 0x40」；单步算术表达不了。串联仍向左结合，既有 `{p//8}`/`{p:X}` 不受影响 |

**行序细节（`$arith ax,imm` 的位置）**：`add ax, 0x12` 在 NASM 下是 `83 C0 12`（符号扩展 imm8 形式），而 `05 12 00` 同长——两侧都不更短，NASM 选 `83`。故 `ax` 的累加器行必须排在 `83 /N + ibs` **之后**、`81 /N + iz` **之前**：放前会抢走 `83` 的用例、放后会永远轮不到（`81` 先命中，`05` 白登记）。`al` 相反——`04 ib`（2 字节）严格短于 `80 /0 ib`（3 字节），排在最前。

**对 NASM 的两处差异**（都在 TC-009 的「不改变」清单之外，属既有行为，不是本批引入）：

1. `xor ax, 0xFFFF` 这类「无符号写法但值为 -1」的立即数：**已由 ADR-0025 D2 修掉**——`ibs` 的值域改为「imm8 符号扩展可还原」之后，Tatum 与 NASM 一样选 `83 F0 FF`。以下是修前的记录：NASM 按符号扩展理解，选 `83 F0 FF`；Tatum 的 `ibs` 值域只接受 `-128..127`，于是落到累加器形式 `35 FF FF`。两者同长（3 字节）、语义不同？——语义相同（`xor ax, 0xFFFF` 就是 `xor ax, -1`），只是 Tatum 的 `ibs` 判据更窄。
2. 符号偏移的 `mov al, [msg]`：NASM 在 64 位/16 位都直接编 `A0`，Tatum 回退 ModRM（`8A 06 …`），多 1 字节——16 位偏移的重定位未实现（ADR-0012 D5）。

**验证**：`test_lang_asm` 6970 项全绿（本批 +112）；`nasm_diff_8086` 289 例 `same` 从 210 升到 240、`len` 从 53 降到 26（只剩长条件分支与 `jmp short`，归 TC-010）；`iced_check_8086` 269 例无残留字节；Golden `lang_8086_short`（106 字节，bits 16 段与 NASM 逐字节一致、bits 64 段锁「不变」）通过；Debug/Release 各 231 项 ctest 全绿。落地效果：IBM 5150 BIOS（`temp/bios/`，3776 条语句）从 8364 字节降到 **8123 字节**，8KB ROM 一次产出，复位向量与 ROM 日期字节（`EA 5B E0 00 F0` + `04/24/81`）与原始 ROM 完全一致。

### 2026-11-18：`bits 16` 下 `push`/`pop` 的裸内存（TC-007 / BUG-013）

**目标**：让 `bits 16` 的 `push [bx]`、`pop [bx]`、`push [0x1234]` 可用（宽度由模式给、不发 `0x66`），同时保持 `bits 64` 字节零变化。纯数据，不动 C。

**改动**：`push` 与 `pop` 各 2 行，行序不变——

| 助记符 | 改前 | 改后 |
| --- | --- | --- |
| `push` | `m64 GPR.D64.NONE:FF/6` | `m64 GPR.D64.B64.NONE:FF/6` |
| `push` | `m16 GPR.NONE:FF/6` | `m16 GPR.D16.NONE:FF/6` |
| `pop` | `m64 GPR.D64.NONE:8F/0` | `m64 GPR.D64.B64.NONE:8F/0` |
| `pop` | `m16 GPR.NONE:8F/0` | `m16 GPR.D16.NONE:8F/0` |

**为什么不是两行同类型词**：第一版方案想拆成「`m16` + `D16` + `B16`」与「`m16` + `B64`」两行各自服务一个模式域，被生成器直接拒绝——`form of 'push' with operand list 'm16' duplicates line 1761 (ambiguous:identical signature and immediate)`。
**`gen_insn_tables.py` 的重复行检查只看「操作数签名 + 立即数码」，不看 `B16`/`B64`/`D16`/`D64`**，所以同一助记符不能有两条同类型词的行。正确解是让两个模式域共用 `m16` 行：`m64` 加 `B64`（64 位模式才有 r/m64 的 `push`），
`m16` 加 `D16`（裸内存按 16 位补宽度）。bits 16 里 `m64` 被 `B64` 挡掉，`m16` 接手；bits 64 里裸内存仍由 `m64` 先接走，只有显式 `word` 才落到 `m16` 并发 `0x66`。**行序不变**，靠模式门控而不是行序分工。

**验证**：`test_lang_asm` 6766 → **6822** 项；NASM 3.02 对拍 26/27 逐字节相同（唯一不同是 `push word 0x1234`——lang 前端不允许宽度前缀修饰立即数，属既有刻意规则，与 NASM 不同）；新 Golden `lang_push_pop_16`（30 字节，iced-x86 16 位反汇编核对无残留字节）；Debug/Release ctest 227/227。

### 2026-11-18：G2 收尾 16 位近间接 `jmp`/`call`（TC-006）

**目标**：补 `FF /4`（`jmp r/m16`）与 `FF /2`（`call r/m16`），使得 `bits 16` 下 `jmp ax`、`jmp [bx]`、`call [bx]` 可用；纯数据补行，不动 C。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| 4 条数据行（`jmp`/`call` × `gpr16`/`m16`） | `tools/insns.dat` | 复用既有类型词：`gpr16`（仅寄存器）与 `m16`（仅内存、宽度前缀可省）；`push gpr16`/`push m16` 是同型先例。不用 `r16/m16` 组合词——它走 VPATH 路径，`/r` 的 reg 字段是操作码扩展而非真实寄存器 |
| `mfar`/`mfarld` 的 `mem_w` 由 4 改为 2 | `tools/gen_insn_tables.py` | `mem_w` 的语义是「操作数宽度」，不是远指针的 4 字节总长。记成 4 会让 `jmp far word [bx]` 判宽度不符、落到近间接行上，`far` 被静默丢弃（编出 `FF 27` 而非 `FF 2F`） |

**行序即语义（INV-04，本批的核心）**：`gpr16` → `mfar` → `m16` → `rm64`。

1. `m16` 必须在 `rm64` **之前**：`rm64` 带 `D64`，对**未写宽度**的内存操作数会先匹配成功，
   再在 `emit_gpr_form` 撞上 `a->bits == 16 &&width == 8`
   硬报错并终止整条语句（发射失败不回退到后续形式）。这就是 `jmp [bx]` 此前报
   `64-bit operand is not available in 16-bitmode` 的根因。
2. `m16` 必须在 `mfar` **之后**：匹配器只校验「要求 `far` 的形式必须写了 `far`」，**不校验反向**。若 `m16` 在前，`jmp far word [bx]` 会被它接走，`far` 静默丢失。根因已登记 `BUG-013` 的同类问题，见 `syntax-v0.1.md` §9.7。

**验证**：`test_lang_asm` 6766 项全绿（本批 +54）；NASM 3.02 的 28 例逐字节对拍全同（含 `jmp [bp]`=FF 66 00、`jmp [bp+si]`=FF 22、
`jmp [0x1234]`=FF 26 34 12、`jmp far word [bx]`=FF 2F、`les ax,far word [bx]`=C4 07）；Golden `lang_indirect_near`（28 字节）
通过；iced-x86 1.22.0 以 16 位反汇编核对无残留字节，且近/远被正确区分（`jmp word ptr [bx]` vs `jmp far dword ptr [bx]`）。

### 2026-11-18：G2 段超越前缀与远指针（TC-002 / ADR-0009）

**目标**：把 ADR-0009 的三类 8086 写法落成数据驱动的常规路径——段超越前缀（`es:[bx]`）、远指针立即跳转（`jmp 0x1234:0x5678`）、远间接与远指针装载（`jmp far [bx]`、`call far [bx]`、`les`/`lds`）。字节与 NASM 3.02 逐字节一致。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| 第 8 类编码规格 `FAR.<opc>`（`kind = 7`、`E_FARPTR = 21`） | `tools/gen_insn_tables.py` | 远指针的「opcode + off16 + seg16」既不是立即数后缀（表达不了两段值、也不是先 off 后 seg）也不是 ModRM，塞进 GPR 会污染 `IMM_CODES` |
| 类型词 `ptr1616`、`mfar`、`mfarld`（总 70 个） | 同上 | `mfar`（强制 `far`）与 `mfarld`（可省）必须分开：`jmp far [bx]` 与 `les ax, [bx]` 的裸内存写法在 NASM 里都必须成立 |
| 标志 `F_FAR = 512`、`F_NOSHARE = 1024` | 同上 | 前者表达「必须写 `far`」；后者把远内存的宽度 4 从「内存宽度与寄存器宽度共享」里摘出来，否则 `jmp far [bx]` 被判成 64 位操作数错误、`les ax, [bx]` 被要求 `operand size required` |
| GPR 标志 `D16` | 同上 | `FF /5` 的 `reg` 字段在 16 位下不写 reg，既有 `gprmW` 校验要求 reg 宽度等于操作数宽度，`B64` 表达不了「默认 16 位」 |
| 6 条数据行（`FAR.EA`、`FAR.9A`、`FF/5`、`FF/3`、`C4/r`、`C5/r`） | `tools/insns.dat` | 门控 `i8086`，行序紧邻既有 `jmp`/`call`；`les`/`lds` 复用既有 GPR 路径决定是否发 `66`（16 位不发，将来 32 位自动发） |
| `parse_operand` 三段式：前置修饰符循环 → 段超越 → 顶层 `:` 远指针 | `src/lang_asm.c` | `far`/宽度前缀/`strict` 可任意顺序，段超越与远指针各有独立分支，互不嵌套 |
| `emit_far_form`、`emit_seg_prefix` | 同上 | 段前缀**不进** `MemEnc`：`mem_analyze` 的 mod/rm 计算一行不改，前缀只在发射层插入，16 位 8 种寻址形态与 `[bp]` 特例零风险 |

**前缀顺序**：`rep`/`lock` → 段前缀 → `0x66`/REX。段前缀必须在 `66` 之前（`eb 66 …` 非法），`emit_seg_prefix` 因此放在 `enc_insn_db` 里 `emit_insn_form` 之前、`66` 由各形式自己发的位置。

**对 NASM 的三条刻意偏离**（详见 ADR-0009 §3）：

1. 段超越必须写在方括号外（**默认方言**）：`es:[bx]` 合法，`[es:bx]` 报 `segment override must be written outside the brackets ('es:[...]')`。`--syntax=nasm` 下按 ADR-0084 也接受方括号内写法（`[es:di]` 与 `es:[di]` 同字节），段寄存器须在首位、整条指令最多一个。
2. 每条指令至多一个段超越（NASM 允许 `mov ax, es:[bx]` 与 `ds:[si]` 混写，后者被静默忽略）。
3. 远间接必须写 `far`：`jmp far [bx]` 合法，`jmp [bx]` 必须被拒绝——但它现在报的是 `64-bit operand is not available in 16-bit mode`
   而不是新加的 `operand 1 of 'jmp' must be a '<segment>:<offset>' farpointer`。原因是命中排序：`jmp rm64`（`-` 无门控）给出 `MATCH_WIDTH`，
   排在 `mfar`（缺 `far`）的 `MATCH_KIND` 之前，被选成「最佳失败候选」。`OPE_FARPTR` 当前不可达，要等 `FF /4` 近间接落地后才有意义——届时排序问题会自然消失。

**验证**：`test_lang_asm` 6712 项全绿（本批新增 29 条：19 正例 + 10 反例）；Golden `lang_seg_override`（21 字节）与 `lang_far_ptr`（27 字节）通过，期望值由 NASM 3.02 生成，并用 iced-x86 1.22.0 以 16 位模式反汇编交叉验证（`len == code length`，无残留字节，段前缀与 `EA`/`9A` 的操作数顺序均被正确识别）；Debug/Release ctest 224/225（唯一失败是并行工作线新增 `docs/compatibility/` 文档缺 frontmatter）。

### 2026-11-18：G5 补齐 8086 缺失助记符与别名（TC-005）

**目标**：把 128 项 8086 清单里最后 5 类「可编但缺写法」的项补齐：`rcl`/`rcr`、`sal`、`xlatb`、`repz`/`repnz`。纯增量，既有助记符的语义与字节零变化。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| `$group rot` 成员加 `rcl:2, rcr:3` | `tools/insns.dat` | 组宏「每成员 × 全模板」展开，天然得到 `D2`/`D3`/`D0`/`D1`/`C0`/`C1` 六个形式，行序与 `rol`/`ror` 一致 |
| `sal` 独立 6 行（`/4`） | `tools/insns.dat` | 组宏是「一键一值」，`sal` 与 `shl` 同值会重复定义同一助记符；4 行重复数据比给生成器加 `$alias` 语法更便宜 |
| `xlatb` 一行（`FIXED.D7`） | `tools/insns.dat` | `xlat` 的别名，同编码 |
| `prefix_kind` 增 `repz`/`repnz` | `src/lang_asm.c` | 复用既有前缀校验与发射路径，不新增代码路径；诊断仍用规范名 `repe`/`repne` |

**`sal` 与 `shl` 的同步约定**：两者同编码（`/4`），数据行各自独立。给 `shl` 加形式（如 TC-004 的 `n1`）时**必须同步给 `sal` 加**，否则两者在 `cpu 8086` 下行为不一致（`shl ax, 1` 编 `D1 E0`、`sal ax, 1` 落回 `C1 E0 01` 并被门控拒绝）。`C0`/`C1` 行同样须与 `shl` 一致地带 `i80186`。

**验证**：红阶段 12 条断言失败（8 条正例 + 2 条前缀反例 × 两条断言，表现为 `unsupported instruction 'rcl'/'sal'/'xlatb'` 与前缀别名不识别）；实现后 `test_lang_asm` 全绿（6636 项）；Debug/Release ctest 222/223（唯一失败是并行工作线新增 `docs/compatibility/` 文档缺 frontmatter，与本批无关）；NASM 3.02 `[BITS 16]` 对拍 17 例字节全同。

### 2026-11-18：G5 `i80186` 能力档与 186 专有形式门控（TC-003）

**目标**：让 `cpu 8086` 在**186 边界**上成为可信断言——186 专有形式报能力缺口，`cpu 80186`/`cpu 286` 正常编码，未设 `cpu` 的源码字节零变化。依据 ADR-0010 §2(1)(2)。

**分层结论**：门控**完全复用**既有逐形式路径（`enc_insn_db` 的 `cpu_has(a, f->feat)` + `cpu_allows` 的诊断），`src/lang_asm.c` 一行未改；全部改动是两处数据文件 + 重新生成（INV-02/INV-03）。

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| `[isa]` 末尾追加 `i80186  80186  i8086  base  16` | `tools/cpus.dat` | 位序即声明顺序，**只能追加**；插入会改变既有全部掩码与 `CPU_FEAT_*` 宏值 |
| `i286.parent` 由 `i8086` 改指 `i80186` | `tools/cpus.dat` | 286 硬件兼容 186；否则 `cpu 286` 编不出 `pusha` |
| `80186`/`80188` 型号行的 isa 叶子改 `i80186` | `tools/cpus.dat` | 型号闭包必须与真实能力一致；`8086`/`8088` 不动 |
| 17 条数据行末列 `-` → `i80186` | `tools/insns.dat` | 组宏展开后覆盖 23 个形式 |

**门控清单（17 行 / 23 形式）**：`pusha`/`popa`（`60`/`61`）、`insb`/`insw`/`outsb`/`outsw`（`6C`–`6F`）、`leave`（`C9`）、`push imm` 三行（`6A`、`B16 68`、`B64 68`）、`imul` 三行（`6B`/`69` 的三操作数与 `imul gprW,imm` 的 `69`）、`$shift4` 与 `$rot` 的 `C0`/`C1` 立即数模板各两行（展开 6 + 4 = 10 形式）。

**明确不门控**：`imul gprm8/gprmW`（`F6 /5`、`F7 /5`）、`shl/shr/sar/rol/ror ...,cl`（`D2`/`D3`）、`D0`/`D1` 隐式 1 形式——都是 8086 指令。286/386/586 边界（`movzx`/`cmovcc`/`cpuid`）**不在本批**（ADR-0010 §2(5) Non-goals），单元测试用 `cpu 8086` 下 `movzx ax, al` 仍可编来锁住「没有越权门控」。

**验证**：红阶段 8 条反例全部「源码被接受」（每组断言两条 → 16 条失败），数据改完后 `test_lang_asm` 全绿（6620 项）；Debug/Release ctest 223/223；NASM 3.02 `cpu 8086` / `cpu 186` 两列 12 例行为一致；`check_insn_tables.py` 增「拼错的扩展键被拒」负例。

### 2026-11-18：G5 隐式 1 形式（`n1` 后缀 + `D0`/`D1`，TC-004）

**目标**：`bits 16` 下 `shl/shr/sar/rol/ror ...,1` 改用 8086 唯一的合法编码 `D0`/`D1`（`C0`/`C1` 是 80186 新增，8086/8088 上属未定义编码），同批不改 `bits 64` 的任何字节。依据 ADR-0010 §2(3)。

**分层结论**：`D0`/`D1` 的操作数个数是 1（没有立即数字节），而源码写 `shl ax, 1` 是两个操作数——既有形式模型表达不了，因此新增第 9 个 GPR 立即数后缀 `n1`（隐式 1）：

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| `n1` 后缀（`IMM_CODES["n1"] = 9`） | `tools/gen_insn_tables.py` | 数据行 `D0/{p:X}+n1` 需要一个「零字节立即数」的词 |
| `IMM_RANK` 秩表 | `tools/gen_insn_tables.py` | 同签名排序契约按秩比较（`n1`=0 最窄），**不重排 `IMM_CODES` 的既有数值**——`InsnForm.imm` 被 emit 侧按字面量分支，改数值等于生成头文件全表位移 |
| 10 条 `n1` 数据行（`shift4`×6、`rot`×4） | `tools/insns.dat` | `B16` 限定在 16 位模式；行序在 `ibu` 行之前（首匹配） |
| `imm_code_width(IMM_N1) == 0`、可选性判定、`emit_gpr_form` 跳过立即数字节 | `src/lang_asm.c` | 约 20 行；匹配与门控仍全由数据行驱动（INV-03） |

**关键取舍**：`n1` 的匹配条件是「末尾操作数是可求值的常量 1」——符号引用与其他常量一律跳过、落回 `C1`（两趟长度稳定，同 `ibs` 的既有处理）；`strict` 出现在计数上时同样跳过（`n1` 无宽度可言）。

**验证**：红阶段先加断言，`test_lang_asm` 8 条正例逐条失败（实际 `C1 E0 01`、期望 `D1 E0`），实现后全绿（6592 项）；Debug/Release ctest 223/223；NASM 3.02 `[BITS 16]` 对拍 14 例字节全同（含 `shr`/ `sar`/`ror` 的 8/16 位与 `[bx]` 内存形式）；`insn_tables_gen` 新增「`n1` 行排在 `ibu` 行之后被拒绝」负例与「`n1` 在前被接受」正例。

**未做**：`bits 32`（G4）落地时才放宽 `B16`；`imul bx, 3` 仍编 `69` 而非 NASM 的 `6B`（同为 186 编码，不影响 8086 判定）。

### 2026-11-18：G1 16 位模式（`bits 16`）与 8086 基础指令

**目标**：支持 16 位编程（8086 系），同时不改变 64 位模式的任何字节。

**分层结论**：位宽是**编码期状态**，不是数据行属性，因此主体改动落在 `lang_asm.c` 的模式引擎，数据层只需补三类表达力：

| 改动 | 位置 | 理由 |
| --- | --- | --- |
| `bits 16|32|64` 伪指令 | `lang_asm.c`（`asm_bits`） | 位宽需要在文件内可切换；`bits 32` 由 TC-024 / ADR-0024 落地 |
| 16 位 `mem_analyze`/`emit_modrm` | `lang_asm.c` | 16 位寻址无 SIB、rm 由组合决定、位移只有 disp8/disp16 |
| 操作数大小前缀随位宽 | `emit_gpr_form`/`enc_string`/`enc_in_out` | 默认 16 位时 `66` 的语义翻转 |
| `rel16` 近分支 | `emit_branch_form` | 16 位模式的 `E8`/`E9`/`0F 8x` 后跟 2 字节位移 |
| `FIXED.o16/o32/m64` | 生成器 + `emit_insn_form` | `cbw`/`cwde`/`pushf` 的前缀随位宽翻转；`cdqe` 等只在 64 位模式成立 |
| `GPR.B16/B64` | 生成器 + `enc_insn_db` | `push imm` 的立即数在 16 位模式是 `iw`、64 位模式是 `id`，两行不能共用 |
| `sreg`/`es`/`cs`/`ss`/`ds` 类型词 | 生成器 + `regs.dat` | 段寄存器宽度同为 2 但编码域独立，且要能写 `push es` |
| `BR.sjmp` | 生成器 + `emit_branch_form` | `loop`/`jcxz` 只有 rel8，不能进入近分支松弛 |

**16 位寻址的结构事实**（SDM 表 2-2）：rm 只有 8 种组合（`bx+si`/`bx+di`/`bp+si`/`bp+di`/`si`/`di`/`bp`/`bx`），`mod=00,rm=110` 不是 `[bp]` 而是 disp16 绝对地址——因此 `[bp]` 必须编成 `mod=01` + `disp8=0`。实现中先按此写错成「bp 参与的组合一律要位移」，被 NASM 对拍发现（`[bp+si]` 是 `8B 02` 而非 `8B 42 00`），说明这类特例必须对着表逐条验，不能凭「bp 有例外」的模糊记忆。

**段寄存器与共享宽度**：`sreg` 类型词匹配时把 `*gw` 置为 2。否则 `mov ax, es` 这种「两个操作数都不提供共享宽度」的形式会落到 `operand size required`——段寄存器固有 16 位，是天然的宽度来源。

**验证**：`test_lang_asm` 6504 项（新增 94 项）；Debug/Release ctest 215/215；NASM 3.02 `[BITS 16]` 逐条对拍 122 例，其中 114 例字节完全相同，7 例是 Tatum 统一采用通用形式（`inc ax` 用 `FF C0`、`xchg ax, bx` 用 `87 D8`、`shl ax, 1` 用 `C1 E0 01`、`mov al, [disp16]` 用 ModRM、`add ax, imm16` 用 `81 /0`），1 例是 Tatum 不支持 NASM 的 `short` 关键字（Tatum 用自动松弛达到同样效果）。

**未做**（已写入 `syntax-v0.1.md` §9.7）：段超越前缀、远指针（`jmp seg:off`/`les`/`lds`）、`enter`、8086 短编码形式。（其中段超越/远指针由 TC-002 与 TC-006、短编码由 TC-009（本文 §5 上方的 G3 条）在 2026-11-18 补齐，`enter` 仍未做。）

### 2026-11-18：E 手写编码器迁移评估（结论：三类都暂不迁移）

评估前提取自 roadmap §7：**不得为迁移而迁移**，迁移必须保证**诊断消息与编码字节不变**。待评估的三类手写路径共约 200 行（含 `dispatch_insn` 分支与 `rep` 校验复用的表）：

| 项 | 手写实现 | 规模 |
|---|---|---|
| E1 `in`/`out` | `enc_in_out`（`lang_asm.c` 2259–2318） | ~60 行 + 3 行分支 |
| E2 描述符指令 | `enc_desc_mem`（2320–2357，sgdt/sidt/lgdt/lidt/invlpg）、`enc_desc_rm`（2359–2423，sldt/str/lldt/ltr/verr/verw/smsw/lmsw） | ~103 行 + 14 行分支 |
| E3 字符串指令 | `STR_INSNS` 20 行表 + `string_lookup` + `enc_string`（2097–2133） | ~37 行 + 6 行分支 |

**结论一览**

| 项 | 可迁移性 | 阻断点 | 结论 |
|---|---|---|---|
| E1 | **不可**（生成器级硬阻断） | `/n` GPR 形式只接受 `void` 或**单个 `imm`**；`out` 的端口立即数在**第一位**（引擎硬编 `imm_idx = nops-1`）；`al`/`dx`/`eax` 三个固定寄存器类型词不存在（只有 `ax`、`cl`）；`in ax, dx` 需要**强制**发射 `66`，而 GPR 规格只提供抑制开关 `N66`，没有强制开关 | 维持手写 |
| E2 | **部分**（字节可不变，诊断必变） | `sldt` 一族可用 `r16/m16` + `GPR.N66.0F:00/N` 复现；`smsw` 需拆两行（`gprW` + `m16`）；`sgdt` 一族只能用 `m` 词，会**放宽**显式宽度（NASM 接受 `sgdt qword [rax]`，Tatum 现在拒绝）；诊断文案必然从手写的定制措辞退化为通用「operand N of 'x' must be …」 | 暂不迁移，可作独立批次 |
| E3 | **可**，字节与个数诊断都能不变 | 20 个 `FIXED` 行（`movsw` = `FIXED.66A5`、`movsq` = `FIXED.48A5`）；`movsd`/`cmpsd` 的空表行**必须放在同名 SSE 形式之后**，否则「expects N operands」文案会翻面（见下第三条实测）；`rep`/`repe`/`repne` 的 `mn→cond` 表仍必须保留 | 收益边际，暂不迁移 |

**三条实测证据**

1. **生成器直接拒绝 E1 的候选行**。用 `temp/e/probe_e.py` 把 `G.DAT_PATH` 指向临时数据文件后调用生成器的 `parse()`：
   `in al,imm8 GPR.NONE:E4/n+ib -` → `unknown operand type 'al'`；把 `al` 换成 `imm8`（单操作数）
   → `/n GPR forms accept no operands ora single 'imm'`。两个错误分别落在类型词与形式形状两层，说明 E1 需要的不是「补几个词」而是给 `/n` 加隐式操作数语义。
2. **E2 的候选行全部能解析，但宽度来源不对称**。`sldt r16/m16 GPR.N66.0F:00/0 -`、`str r16/m16 GPR.N66.0F:00/1 -`、`smsw gprW|m16 GPR.N66.0F:01/4 -`、`lmsw r16/m16 GPR.N66.0F:01/6 -`、`sgdt m GPR.0F:01/0 -` 与 `movsw void FIXED.66A5 -` 均解析通过（`no66=1`、`modrm=2`、`ext` 与组号一致）。但宽度来源在两条匹配分支里不同：`r16/m16` 的**内存**分支把 `mem_w` 记入共享宽度 `gw`（`match_vpath_desc` 末段），**寄存器**分支只比对 `reg_w`、不置 `gw`。于是迁移后 `sldt ax` 仍是 `gw=0`（不发 `66`），而 `sldt word [rax]` 会变成 `gw=2`（发 `66`）——后者必须靠 `N66` 压掉才与今天一致。这正是「寄存器/内存两条路给出不同宽度」的既有语义，迁移时最容易翻车。
3. **E3 的数据布局决定诊断是否不变**。`enc_insn_db` 在无形式命中时用**首形式**的 `nops` 走 `expect_nops` 报个数。空表行排在同名 SSE 形式**之前**时，`movsd xmm0`（1 个操作数）会改报「expects 0 operands, got 1」；排在**之后**则 `movsd`（0 操作数）仍按 `nops` 相等命中空表行编出 `A5`，同时 `movsd xmm0` 的文案保持不变。故 E3 的可行性依赖数据行位置，与陷阱 46（同助记符形式必须连续）叠加。

**顺带发现的既有缺陷：SLDT/STR/SMSW 的 16 位形式缺 `66`（BUG-012）**。`enc_desc_rm` 只按 `w == 8` 发 REX.W，从不为 16 位操作数发 `0x66`；而 `sldt`/`str`/`smsw` 三个助记符都有 16/32/64 三种操作数大小（`allow_wide = true`），于是 16 位与 32 位写法编出**同一串字节**：

| 源码 | Tatum | NASM 3.02 | iced-x86 1.22.0 解码 Tatum 字节 |
|---|---|---|---|
| `sldt ax` | `0F 00 C0` | `66 0F 00 C0` | `sldt eax`（32 位目的，零扩展到 RAX） |
| `str ax` | `0F 00 C8` | `66 0F 00 C8` | `str ebx` |
| `sldt eax` | `0F 00 C0` | `0F 00 C0` | `sldt eax` ✓ |
| `sldt rax` | `48 0F 00 C0` | `0F 00 C0` | `sldt rax` ✓（NASM 丢 REX.W） |
| `smsw ax` | `0F 01 E0` | `0F 01 E0` | `smsw eax`（NASM 同样缺 `66`） |
| `smsw rax` | `48 0F 01 E0` | `0F 01 E0` | `smsw rax` ✓ |
| `lmsw ax`/`lldt ax`/`ltr ax`/`verr ax`/`verw ax` | 无 `66` | 无 `66` | 与之一致 ✓ |

即 `sldt ax` 写入的是 **EAX**，RAX 高 48 位被清零；NASM 与 iced 都按 16 位形式（`66`）区分。`lmsw`/`lldt`/`ltr`/`verr`/`verw` 只有 16 位操作数形式，不需要 `66`，行为正确。

**已修（2026-11-18，TC-008 / ADR-0011）**：修复点确实只有 `enc_desc_rm` 一处，但方向是两个而不止一个——`bits 16` 下 `sldt eax` 一族原本**漏发** `66`（编成 `sldt ax`），`sldt rax` 一族原本**静默降级**成 16 位形式。落地的规则是「寄存器目的按『宽度 != 模式默认宽度』发 `66`，内存形式一律不发」：

| 位宽 | `sldt ax` | `sldt eax` | `sldt rax` | `sldt word [rax]` |
|---|---|---|---|---|
| `bits 16` | `0F 00 C0` | `66 0F 00 C0` | 报错 | `0F 00 07`（`[bx]`） |
| `bits 64` | `66 0F 00 C0` | `0F 00 C0` | `48 0F 00 C0` | `0F 00 00` |

`smsw ax` 在 `bits 64` 发 `66` 是**刻意偏离 NASM**（NASM 漏发，`0F 01 E0` 实际是 `smsw eax`），记在 `syntax-v0.1.md` §9.7 的偏离清单。「内存不发」的依据是操作码把访存宽度固定为 r/m16，`66` 只影响寄存器目的；ADD 这条规则时不能顺手扩到 `enc_desc_mem`（sgdt 族的内存宽度由显式前缀给，与本族无关）。

**为什么三条都选「不迁移」**：三类手写路径的共同代价不在编码本身，而在**诊断质量**。手写文案（`'in' accumulator must be al, ax or eax`、`'in' port register must be dx`、`operand size mismatch in 'sgdt'`、`'smsw' requires a 16-bit register or memory operand`）比通用引擎的「operand N of 'x' must be …」更贴近用户写错的点；通用引擎诊断由类型词的 `E_*` 类别统一格式化（B5 的成果），要逐条对齐这几句就得给数据行加「自定义文案 id」——那是比迁移本身更大的改动。若将来重启迁移，前置条件是：允许诊断文案变更并同步 Golden，或先给通用引擎加数据驱动的文案钩子。

### 2026-11-17：D6 MMX（新寄存器类 `mm`，评估后实施）

- **评估结论**：roadmap 把 D6 记为「评估 mm0–mm7 寄存器类与 0F 编码成本」。实测后编码成本为零——`SSE.NP.0F:xx` 的 NP 前缀路径早已存在（comiss/andps 一族在用），REX 由 `build_rex` 按基址正常发出，`emms` 是可走 `FIXED.0F77` 的无操作数形式。真正的成本只有一处：**寄存器类**。`mm0`–`mm7` 与掩码寄存器 `k0`–`k7` 同处「宽度 0 / 编码 0..7」的编码域，而原先「宽度 0」就是 k 的判据（三处 `width == 0` 检查）；不加区分会让 `kmovb k1, mm0` 静默编成 `kmovb k1, k0`。故评估结论为「可低成本实施」，与 roadmap 的默认延后不同——本批按「实施」推进，理由记录在此。
- **改法（寄存器层）**：`RegDef` 新增 `mmx` 字段，`regs.dat` 新增 `m` 标志与 `mm0`–`mm7` 八行（宽度 0）；k 的三处判定补 `!mmx`。`reg_is_gpr`（宽度 1..8）与 `is_vec_reg`（16/32）天然排除宽度 0，无需改动。
- **改法（类型词层）**：新增 `K_MMX` 与两个类型词——`mm`（仅寄存器）与 `mm/m64`（mm 或 64 位内存，宽度前缀可省略）；`E_MMX` 追加在 `E_*` 末尾以保持 C 侧 `OPE_*` 数值一致；`REG_TYPES`/`MEM_TYPES` 各加一项。`emit_legacy_modrm` 增加 `mmx_rm` 分支（原先只有 vec 与 gpr 两条路，mm 会落进 gpr 分支报「需要通用寄存器」）。
- **数据**：82 个形式 / 70 个助记符（形式 2022→2104、助记符 995→1010；`insns.dat` 含注释 2327→2437 行）。MMX 原始集用 `mmx`，SSE 追加的 `psadbw`/`pshufw`/`pavg*`/`pmin*`/`pmax*`/`pmulhuw`/`pextrw`/ `pinsrw`/`pmovmskb`/`cvtpi2ps`/`cvtps2pi`/`cvttps2pi` 用 `sse`，`pmuludq`/`cvt*pd2pi`/`movq2dq`/`movdq2q` 用 `sse2`。
- **七条实测结论**（NASM 3.02）：
  1. MMX 形式无强制前缀（`SSE.NP.0F:xx`）；mm 只有 3 位编码、无 REX.R/B 扩展，但**内存基址仍可用 r8–r15**（`paddb mm7, [r8]` → `41 0F FC 38`）。
  2. `movd`/`movq` 的 GPR 方向是 `/s` 存储形式：`movd eax, mm3` → `0F 7E D8`（reg=mm3、rm=eax）；`movd mm3, eax` 才是 `/r`（`0F 6E D8`）。64 位 GPR 一律写 `movq`（REX.W）。
  3. NASM 把 `movd mm0, rax` 当 `movq` 收下（发 REX.W），但 `movd xmm0, rax` 它自己报错——Tatum 两个方向都按 SDM 拒绝。
  4. `pextrw`/`pmovmskb` 把 GPR 放 ModRM.reg、mm 放 rm（`pextrw eax, mm3, 3` → `0F C5 C3 03`）；`pinsrw` 相反（`0F C4 D8 03`）。
  5. 立即数移位的组号与 xmm 版一致：`psll*` `/6`、`psra*` `/4`、`psrl*` `/2`（`psllw mm3, 3` → `0F 71 F3 03`）。
  6. `emms` 是固定字节 `0F 77`，无操作数。
  7. `maskmovq` 的目的内存是隐式的 `[rdi]`（iced-x86 把它排在第 0 位并计入 op_count，源码只写两个 mm）。
- **一处数据布局约束**：生成器要求同一助记符的形式**连续**，所以与 xmm 重名的 55 个助记符（movd/movq/paddb/…）不能集中写成新小节，必须插到各自 xmm 形式之后；只有 MMX 独有的 15 个助记符留在文件末尾的 D6 段。已写进 guide 陷阱 46。
- **门控数据未改**：`cpus.dat` 的 `mmx` 仍是独立键（父级 `-`，不在 sse 台阶上），因此 `cpu sse2` 单独编不出 `paddb mm0, mm1`，要用 `cpu mmx` 或含该位的型号。本批未改这条既有语义，只在 `syntax` §9.7 写明。
- **验证**：NASM 3.02 对拍 **188 例 0 差异**（含 3 条「Tatum 更严」单侧断言与 16 条门控）；iced-x86 1.22.0 解码 25 例全一致；13 个历史对拍套件共 1500 例全 0 差异（合计 1688 例）；`test_lang_asm` 6292→**6410**；Debug/Release ctest 均 **215/215**、零告警。

### 2026-11-17：D5 SSE4a（新增 `+ib2` 双立即数）

- **起点**：D 组第五片。交接标注的评估点成立——`extrq`/`insertq` 的双立即数形式在 ModRM 之后连续两个 imm8，而 `InsnForm.ib` 此前是布尔（只有"末尾追加一个 imm8"一档），表达不了。
- **改法（表单层）**：`ib` 由布尔改为计数（0/1/2），后缀 `+ib`/`+ib2`；生成器校验"末尾 `ib` 个操作数必须都是 `imm8`"，并把 `rm_idx`/`reg_idx` 的"最后一个非 imm8 操作数"改为 `nops-1-ib`；`lang_asm.c` 的发射改为 `emit_trailing_imm8` 循环（按操作数书写顺序逐字节发出），`insn_imm_selectable` 逐个检查 `strict` 宽度。匹配逻辑零改动。
- **一处生成器坑**：输出模板原先写作 `1 if f.ib else 0`，把计数压回布尔——数据侧写 `+ib2` 后生成物仍是 `.ib = 1`，只发出第一个立即数，表现为"这条指令汇编失败"（第二个 imm8 变成多余操作数）。改为直接输出 `f.ib`。教训：**改字段语义时要连带检查输出模板**，否则生成物与数据源看起来一致、检查脚本也过。
- **数据**：6 个形式 / 4 个助记符（形式 2016→2022、助记符 991→995；`insns.dat` 含注释 2294→2327 行）。
- **七条实测结论**（NASM 3.02）：
  1. `extrq xmm, imm8, imm8` 是 `66 0F 78 /0 ib ib`——ModRM.reg 是**固定 /0**，唯一的 xmm 在 ModRM.rm；写成 `/r` 会编出 `66 0F 78 C9`（xmm1 同时进 reg 与 rm）这类错字节。
  2. `insertq xmm, xmm, imm8, imm8` 是 `F2 0F 78 /r ib ib`——reg=目的、rm=源，与它的寄存器形式同一套角色，两个助记符的唯一结构差异就在这里。
  3. 寄存器形式另用 `0F 79`（`extrq` 配 66、`insertq` 配 F2）；不存在 "寄存器双源 + 两个立即数"的混合形态。
  4. **没有内存源形式**：`extrq xmm1, [rax]`、`insertq xmm1, [rax], 3, 2` 都被 NASM 判非法（交接记录里"内存源 + 两个 imm8"的猜测被否定）。
  5. `movntss`/`movntsd` 是 `F3`/`F2 0F 2B /s`：源 xmm 在 reg、
     目的内存在 rm，各只有一种内存宽度（m32/m64），宽度写错报 `operand sizemismatch`。
  6. 高位寄存器只靠 REX 扩展：xmm8–15 合法（`66 41 0F 78 C1`），xmm16 起被拒——没有 EVEX 回退。
  7. 立即数值域的既有差异延续：NASM 把 `extrq xmm1, 256, 0` 静默截成 `0x00`，Tatum 报越界；长度语义（≤64）两侧都不校验。
- **门控**：`sse4a` 与 `sse4.1`/`sse4.2` 同挂 `sse3`，三者是**兄弟而非父子**——`cpu sse3`/`sse41`/`sse42` 一律编不出这四条，要 `cpu sse4a` 或含该键的 AMD 型号（`k10`、`zen4` 等）。
- **验证**：NASM 3.02 对拍 74 例 0 差异（含 11 条门控、3 条「Tatum 更严」单侧断言）；iced-x86 1.22.0 解码 20 例全一致（两个 imm8 分别用 `immediate8`/`immediate8_2nd` 核对）；12 个历史对拍套件（B4、B5 七片、D1、D2、D3、D4，共 1426 例）全 0 差异；`test_lang_asm` 6204→6292；Debug/Release 各 215/215、零告警。

### 2026-11-17：D4 BMI2（新增 NDS3 角色）

- **起点**：D 组第四片。交接标注的评估点成立——`bzhi`/`sarx`/`shlx`/ `shrx` 的操作数顺序是 `dest, rm源, vvvv源`，vvvv 取**第三**操作数，既有 `NDS`（vvvv=op1）与 `NDD`（vvvv=op0）都表达不了。
- **一个容易低估的连带改动**：把 vvvv 来源改成第三操作数还不够——`emit_insn_form` 里 `ModRM.rm` 取的是「最后一个非立即数操作数」，对 NDS3 形状必须前移到第二操作数。只改 vvvv 会编出 `bzhi eax, ebx, ecx` = `c4 e2 78 f5 c1`（vvvv 为保留值、rm=ecx）：字节「看着像」，语义全错，且不报错。
- **决策**：编码规格新增 `NDS3`（`role=3`），约束写成「恰三个操作数、无 `/s` 与 `+ib`」，生成器同时校验 op1 可作 rm、op2 是寄存器类型。匹配逻辑零改动——操作数类型表已经能表达两种顺序。
- **数据**：16 行 / 8 个助记符（形式 2000→2016、助记符 983→991；`insns.dat` 含注释 2258→2294 行）。每条两行（W0/W1），rm 一律写成含内存的类型词（`r32,r32/m32,r32` 这类），没有为寄存器/内存各拆行。
- **四条实测结论**（NASM 3.02）：
  1. **两种顺序并存**：`pdep`/`pext`/`mulx` 是 `dest, vvvv源, rm源`（NDS）；`bzhi`/`sarx`/`shlx`/`shrx` 是 `dest, rm源, vvvv源`（NDS3）。判据看 NASM 数据里的 `*` 标在哪一位，不按助记符语义猜。
  2. **MULX 在 NASM 数据里写作 `vex.ndd`**，但 `$dq MULX reg#,reg#*,rm#` 的 `*` 落在第二操作数——`*` 才是「进 vvvv」的标记，故 Tatum 侧是 `NDS` 而不是 `NDD`（写 NDD 会把 dest1 塞进 vvvv）。
  3. **RORX 没有 vvvv**（保留值 1111），且 imm8 是**真值**：`255` 照收、`-1` 编成 0xFF、`256` 报错（NASM 把 256 截成 0 静默编出另一条）。
  4. **四条 NDS3 的强制前缀各不相同**：`bzhi`=NP、`sarx`=F3、`shlx`=66、`shrx`=F2；`pdep`/`mulx`=F2、`pext`=F3。同一族里 pp 全不相同，按「同族同前缀」推会大面积错码。
- **一处生成器坑**：数据行的标志要过 `FLAGS` 白名单，新角色只改 `ROLE` 词典不够，生成器会直接 `unknown encoding flag 'NDS3'`。首轮还漏了 `role` 赋值里的 `NDS3` 分支（`"NDS" in flags` 是精确成员判断，`NDS3` 不命中），表现为整族按 role=0 编码。
- **验证**：NASM 3.02 对拍 91 例 0 差异（含 5 条门控与 4 条「Tatum 更严」单侧断言：imm8 越界不截断、NDS 两操作数简写不收）；iced-x86 1.22.0 解码 24 例，助记符/操作数编号/内存元素宽度全一致；10 个历史对拍套件（B5 七片、D1 FMA、D2 F16C、D3 AES/VAES，共 1230 例）全 0 差异；`test_lang_asm` 6042→6204；Debug/Release 各 215/215、零告警。

### 2026-11-17：D3 AES-NI 与 VAES（组合能力键、DAG 闭包）

- **起点**：D 组第三片。交接标注的评估点成立——VAES 要求「AVX ∧ AES」两把钥匙同时到位，而 `InsnDef.feat`/`InsnForm.feat` 是单键、`cpu` 只收一个名字（RISK-03）。本批先定语义再动手。
- **决策（用户确认）**：走**数据侧组合**。`cpus.dat` 的 `parent` 列允许逗号（DAG 闭包），`insns.dat` 的 `feat` 列允许 `a+b`（位与）；语言面只多一个 `[isa]` 键 `vaes`，`cpu` 指令语法不变。备选的两条（单父 `vaes`、新增 `cpu a + b` 拼接语法）见交接记录。
- **数据**：16 行 / 12 个助记符（形式 1984→2000、助记符 971→983；`insns.dat` 含注释 2217→2258 行）。传统 AES-NI 六条是纯数据（`SSE.66.0F38` 与 `SSE.66.0F3A`+imm8）；VAES 四条用**一行** `vx,vx,vx/mvx` 覆盖 VEX 128/256、一行 `vzx,vzx,vzx/mvzx` 覆盖 EVEX 三宽度，`vaesimc`/`vaeskeygenassist` 各一行（只有 VEX.128）。
- **六条实测结论**：
  1. **`VAESIMC`/`VAESKEYGENASSIST` 只有 VEX.128**：vvvv 为保留值（两操作数），没有 256 位与 EVEX 形式——iced-x86 的 `Code` 表同样只有 `VEX_VAESIMC_XMM_*` 与 `VEX_VAESKEYGENASSIST_XMM_*`。
  2. **EVEX VAES 不接受任何装饰符**：SDM 操作数表没有 `{k1}{z}`，NASM 3.02 报 `mask not permitted on this operand`、iced-x86 报 `instruction doesn't support opmask registers`。数据行标 `NM`。
  3. **512 位内存源按 TFV 压缩 disp8**（64 字节刻度）：`[rax±64]` 编 `48 01`/`48 FF`，`±63`/`±65` 退 disp32。
  4. **EVEX 128/256 只能由高编号寄存器触发**：`vaesenc xmm1,…` 先命中 VEX 行，只有 `xmm16`–`xmm31`/`ymm16`–`ymm31` 才走 EVEX（字节 `62 …`）；VL<512 时照常额外要求 `avx512vl`。
  5. **NASM 的 VAES 门控不可信**：它的 `VEX.128` 行标 `AVX,SANDYBRIDGE`（等于说「有 AVX 就能编 VAES」），256 位与 EVEX 行才标 `VAES`。Tatum 一律要求 `vaes`——只对齐字节，不对齐门控。
  6. **传统 AES-NI 的 pp 恒为 66**（`66 0F 38 DC..DF`、`DB`、`0F3A DF`），不是 F3/F2。
- **两处实现改动**：
  - `cpus.dat` `parent` 支持逗号 → 生成器把闭包改成 DAG 遍历（带环检测），`vaes` 写 `avx,aes`：`cpu vaes` 同时点亮 VAES/AVX/AES，既编得出 VAES 也编得出传统 AES-NI。`[isa]` 现 42 个键。
  - `insns.dat` `feat` 支持 `a+b` → 生成器按位或输出 `CPU_FEAT_VAES | CPU_FEAT_AVX512F`；`cpu_has` 的 `(mask & feat) == feat` 天然给出位与语义，C 侧无需改动判定逻辑。`cpu_feat_name` 改为按位拼名（`"AVX-512F and VAES"`）。
- **顺带修一个诊断缺陷**：形状全中、只缺扩展时（如 `cpu avx512f` 下写 `vaesenc zmm1, zmm2, zmm3`）原先报「operand 1 of 'vaesenc' must be an xmm or ymm register」，与真实原因无关。现记 `feat_full`，此类输入优先报能力缺口；影响面是整个编码器（`vaddps zmm…` 在 `cpu avx2` 下也从误导性形状错误变成 `requires AVX-512F`）。
- **顺带补数据（BUG-011）**：Intel 型号行自 Westmere 起**全都没有 `aes`**，`cpu haswell` 连 `aesenc` 都编不出；VAES 型号也缺。已补 17 个 Intel 型号的 `aes` 与 7 个型号的 `vaes`（icelake、tigerlake、alderlake、raptorlake、sapphirerapids、zen3、zen4）。Skylake-SP/ Cascade Lake 确实没有 VAES，不补。
- **验证**：NASM 3.02 对拍 75 例 0 差异（47 正例、12 例双方都拒、2 例「NASM 更宽」单侧断言、14 例 cpu 门控）；`test_lang_asm` 5888→6042（77 个新用例）；Debug/Release ctest 均 215/215。

### 2026-11-17：D2 F16C 的半精度↔单精度转换（VEX + EVEX）

- **起点**：D 系列第二片，交接判断是「纯数据片」。数据侧判断成立，但**数据行之外必须动一处 C**：存储形式的尾随 `{sae}` 取不到（见下方的潜伏缺陷）。
- **本批补 10 行**（形式 1974→1984、助记符 969→971；`insns.dat` 含注释 2188→2217 行）：载入 5 行（VEX 128/256 + EVEX `L0`/`L1`/`L2`）、存储 5 行（`/s` + imm8 的 VEX 128/256 与 EVEX `L0`/`L1`/`L2`）。两个助记符都是新登记——`cpus.dat` 的 `f16c` 键此前没有指令使用。
- **五条实测结论**：
  1. **源/目的宽度恒差一档**：载入 `xmm←m64`、`ymm←m128`、`zmm←m256`，存储反向。NASM 拒绝同宽写法（128 位目的配 m128 报 `invalid operand sizes`），Tatum 的模式表按字面宽度匹配，天然一致；两侧都不存在「猜得出对面宽度」的余地。
  2. **元组 `hvm` 按窄的一侧取**：载入看源宽、存储看目的宽，即 T8/T16/T32。同一个位移在不同宽度下落在不同 disp8 上（`[rax+8]` 在 128 位载入下是 `01`，`[rax+16]` 在 256 位载入下也是 `01`），拿向量宽度算会整体偏档。
  3. **pp 是 66，不是 F3**：NASM 源码表作 `vex.128.66.0f38.w0 13` 与 `vex.128.66.0f3a.w0 1d`。凭「浮点转换常用 F3」推会编出错前缀，且错的是强制性前缀、字节整体偏移一位。
  4. **载入侧没有广播**：NASM 对 `{1to32}` 报 `broadcast not permitted`，SDM 的 EVEX 广播列也不含 m16bcst；带 b16 的是 `vcvtph2psx`（AVX512-FP16，不在本批范围）。数据侧因此不登记 `m32bcst` 行。
  5. **`{sae}` 的可用面与位置不对称**：载入只在 512 位成立且要求寄存器源；存储的 512 位只在**寄存器目的**上成立（可与掩码并存，`62 f3 7d 19`），128/256 位一律 `unsupported mode decorator`。内存目的配舍入是两侧都没有可信字节的组合：NASM 接受，但它的 disp8 刻度取自 `include/disp8.h` 里标着「XXX: consider RC/SAE here?!」的未处理分支（`ea_evex_flags` 清 RC 时把 LL 一并清成 0，`HVM` 的 N 从 32 掉到 8，`[rax+32]` 编成 `48 04` 而非 `48 01`），iced-x86 直接判该编码为 `(bad)`。Tatum 因此**明确拒绝**（比 NASM 严格），见 FR-59。另外 `vcvtps2ph` 的舍入由 **imm8 低 2 位**承担（bit2 表示改用 MXCSR），不是 `{rn-sae}` 装饰符；越界值（8、255）NASM 与 Tatum 都按 imm8 原样收，不做值域校验。
- **顺带修掉一个潜伏缺陷**（存储形式的舍入装饰符取不到，BUG-010）：
  - 现象：`vcvtps2ph ymm1, zmm2, {sae}, 3` 编出 `62 f3 7d 48`（b 位丢失），带掩码的 `62 f3 7d 49` 同样少 b。
  - 根因：`/s` 形式的目的在 `ModRM.rm`、被转换的数据在 `ModRM.reg`；`extract_tail_decorator` 把尾随 `{sae}` 统一挂到 ops[0]（目的），而编码期取 rc 只看 `ops[reg_idx]`、位置校验却只认 `dest_idx`(=rm)。两处口径不一致，于是任何「存储形式 + 舍入」都会静默丢 b——本批之前没有这种形式，缺陷一直潜伏。
  - 修法：`rnd_idx = ops[reg_idx].rc ? reg_idx : dest_idx`；位置校验两处都收；取值一律按 `rnd_idx`；「舍入要求寄存器源」的判据改为按**真实数据操作数**取（存储形式看 reg 侧，其余看 rm 侧）。既有形式 `reg_idx == dest_idx`，行为不变。
- **验证**：`test_lang_asm` 5776→5888（新增 56 个用例 = 31 正例 + 25 反例，检查项按用例计 2 项）；NASM 3.02 对拍 76 例 0 差异（`temp/gs/cmp_d2.py`：53 正例逐字节 + 11 例双方都拒 + 9 例 cpu 门控单侧断言 + 3 例「Tatum 比 NASM 严」单侧断言）；Debug/Release 各 215/215 零告警；10 个历史对拍套件（C8 73、B4 105、B5 七片 85/71/87/141/46/87/101、FMA 461）全 0 差异。

### 2026-11-16：D1 FMA3 的 VEX 与 EVEX 形式（P8 后续，D 系列首片）

- **起点**：D 系列首片。`temp/gs/probe_fma.py` 对 60 个助记符问三件事：操作码、VEX 与 EVEX 是否并存、舍入与广播权限（`temp/gs/probe_er.py` 的既有探针）。
- **本批补 62 行**（形式 1818→1974、助记符 909→969）。12 个 `$group` 各带 2–3 行模板，展开为 **156 个形式**：打包 6 族 × 3 变体 × 2 元素 = 36 个助记符 × 3 形式（VEX / EVEX full / EVEX 广播）= 108，标量 4 族 × 3 变体 × 2 元素 = 24 个助记符 × 2 形式 = 48。`$group` 的 `{p}` 只做单步算术替换，压掉 156 行数据，是本表至今单批压缩率最高的一处（156 形式 / 62 行）。
- **六条实测结论**：
  1. **编码是三维坐标**：族（`fmadd`/`fmsub`/`fnmadd`/`fnmsub`/ `fmaddsub`/`fmsubadd`）× 变体（132→`9x`、213→`Ax`、231→`Bx`）× 元素。ps 与 pd 同操作码只差 `W` 位；**ss/sd 是 ps/pd 的操作码 +1**（`vfmadd132ps:98` 对 `vfmadd132ss:99`）。`addsub`/`subadd` 两族**没有标量**（4 个变体里只有 2 个）。生成脚本首轮给标量组沿用了 ps 的操作码，30 条对拍 DIFF 才发现——按「同形同码」推会错。
  2. **FMA 属 ER 族，与 `vaddps` 权限完全同构**：`{rn-sae}` 一族只在 512 位打包形式与 `.LIG.` 标量上成立，且要求寄存器源（广播与舍入抢 EVEX.b）；裸 `{sae}` 一律拒绝。既有规则直接覆盖，无新判据。
  3. **打包有广播、标量没有**：ps→`m32bcst`（`T4`）、pd→`m64bcst`（`T8`）；`vfmadd132ss xmm1, xmm2, dword [rax]{1to1}` 两侧都拒。
  4. **VEX 与 EVEX 靠宽度与 `W`/`LIG` 区分，不需要 `BC<N>` 约束**：VEX 行写在前面，
     低编号寄存器无装饰符时仍取 VEX 字节（`c4 e2 6998 cb`），高编号转 EVEX（`62 ..`）。
  5. **CPU 门控是混合形式助记符的地雷**：FMA 的 VEX 行要 `fma`、EVEX 行只要 `avx512f`，而 `avx512f` 的能力闭包父级是 `avx2`、**不含 `fma`**。见下方缺陷修复。
  6. **同一操作数上两个舍入装饰符**：NASM 静默接受并给出无意义字节（`vfmadd132ps zmm1, zmm2, zmm3, {rn-sae}, {rd-sae}` 编出与单装饰符相同的字节），Tatum 报 `duplicate rounding decorator`。Tatum 更严，属正确行为，对拍脚本单列 STRICT 段。
- **顺带修掉一个跨片门控缺陷**（影响所有混合 VEX/EVEX 助记符，不限本片）：
  - **现象**：`cpu avx512f` 下 `vfmadd132ps zmm1, zmm2, zmm3` 报 `requires FMA`，而 `cpu skylake-avx512` 正常。
  - **根因有两层**。其一是 `dispatch_insn` 拿 `insn_db_lookup(mn)` 的首形式 `feat` 做助记符级前置拦截，把同助记符的其它形式一并封死。其二是修掉前置拦截后仍然失败——`enc_insn_db` 的形式匹配循环里 `if (!cpu_has(...)) return false;` 立即返回，第一条 VEX 行（要 `fma`）就把整条匹配链断了，后面的 EVEX 行永远轮不到。
  - **修法**：删掉 `dispatch_insn` 的前置拦截（只留 `idf` 存在性判断）；`enc_insn_db` 改为记缺口继续试——`CpuFeat feat_blocked` 记录第一个被缺的能力，全部形式试完后若仍无命中，再用它出诊断，插在 `imm_blocked` 之前。新增 `cpu_has()` 与 `cpu_allows()` 复用同一判据（`feat == 0 || !cpu_restricted || (cpu_feat & feat) == feat`）。
  - **副产物**：`cpu avx512f` 下标量 `vfmadd132ss` 现在正确选中 EVEX 形式（`62 f2 6d 08 99 cb`）而非 VEX——这正是「逐形式检查」应有的行为，也因此单元测试里同一条汇编在 `cpu fma` 与 `cpu avx512f` 下期望字节**不同**。
- **验证**：NASM 3.02 对拍 461 例 0 差异（428 正例、22 例双方都拒、7 例 cpu 门控单侧断言、2 例 STRICT 单侧断言、2 例 Tatum 语法超集单侧断言）；`test_lang_asm` 4858→5776。门控修复后 10 个历史对拍套件（B4 105、C3 73、B5 六片 85/87/71/101/46/87/141、C8 73）全 0 差异，**没有**任何既有助记符的字节或接受集被改动。
- **本片不动解析器**：`extract_tail_decorator` 的放宽是上一片（k 目的比较）做的，FMA 只是第一个受益人——`{rn-sae}` 写在末尾的写法本来就成立，写在目的上的写法属 Tatum 超集（NASM 拒）。

### 2026-11-16：B5 标量转换的 EVEX 形式（P8 后续，第六片）

- **起点**：B5 第六片。`temp/gs/probe_b5cv.py` 对 8 个助记符问五件事：宽度（LIG？）、掩码、舍入权限（ER 还是 SAE）、内存宽度、目的类型。
- **本批补 18 行**（形式 1794→1812，助记符仍 909）：`vcvtss2sd`（1 行）、`vcvtsd2ss`（1 行）、`vcvtss2si`/`vcvttss2si`/`vcvtsd2si`/`vcvttsd2si` 各 2 行（r32/r64，源写 `xmm/m32` 或 `xmm/m64`，源宽与 W 位无关）、`vcvtsi2ss`/`vcvtsi2sd` 各 4 行（r32/r64/m32!/m64!）。起因是 B5 剩余清单里的「标量转换」，本批顺手把同族的 `vcvtsi2ss`/ `vcvtsi2sd` 一并补齐，避免留下半个族。
- **五条实测结论**：
  1. **同一族的舍入权限不一致，只能逐条查 SDM**：`vcvtss2sd`（结果精度不降）与截断版 `vcvttss2si`/`vcvttsd2si` 是 **SAE 族**（只收裸 `{sae}`）；`vcvtsd2ss`（精度下降）与不截断的 `vcvtss2si`/ `vcvtsd2si`、`vcvtsi2ss`/`vcvtsi2sd` 是 **ER 族**（只收 `{rn,rd,ru,rz}-sae`）。按「同族同权限」推会把 8 个助记符里的 4 个写错，且错向是两个方向（该 SAE 的写成 ER、该 ER 的写成 SAE）。判据是**这一步转换是否可能丢精度**：只做精度保持或纯截断的不需要选择舍入模式。
  2. **舍入/SAE 要求寄存器源**：内存源写 `{rn-sae}` 报 `embedded rounding ... only with a register source`，与 B4 一致。
  3. **掩码只在 ss2sd/sd2ss 的目的上成立**。`*2si` 目的是 GPR（无掩码语义），`vcvtsi2ss`/`vcvtsi2sd` 虽然目的是 xmm，但 SDM 的 EVEX 列没有 `{k1}{z}`——两者都标 `NM`。这是 `NM` 收窄后第一次出现「NM + ER 共存」的行，验证了收窄的正确性。
  4. **标量 `.LIG.`**：P2 的 LL 恒 `00`，xmm 档次豁免 `avx512vl`，`cpu avx512f` 下即可编。
  5. **内存宽度随助记符的源元素宽度，与 W 位无关**：
     `vcvtss2si r64,dword [rax]` 合法（源仍是 m32），
     `vcvtss2si eax, qword [rax]` 被拒。元组按源宽取 `T4`/`T8`。
- **顺带修正**：`NM` 的拒收文案由 `does not accept decorators` 改为 `does not accept mask or broadcast decorators`——收窄后旧文案会误导（`vcvtsi2ss xmm1, xmm2, eax, {rn-sae}` 明明收）。
- **验证**：NASM 3.02 对拍 87 例 0 差异（62 正例、0 单侧、2 例语法超集单侧断言、23 例双方都拒）；`test_lang_asm` 4500→4668。
- **两处既有差异（非本片引入，不修）**：NASM 收 NDS 的两操作数简写（`vcvtss2sd xmm1, xmm2`，目的兼作 vvvv 源），Tatum 要求写全三操作数；`vcvtsi2ss xmm1, xmm2, [rax]` 不带尺寸时 NASM 默认 dword，Tatum 要求显式 `dword`/`qword`（m32/m64 双形式歧义）。两者都是「明确优先于隐式」的设计选择，但对拍脚本必须写全，否则会误报。

### 2026-11-15：B5 标量比较 `vcomis*`/`vucomis*` 的 EVEX 形式（P8 后续）

- **起点**：B5 第五片。`temp/gs/probe_b5c.py` 对 4 个助记符问五件事：三宽度、装饰符能否挂、SAE 写在哪里、内存宽度、W 位。
- **本批补 4 行**（形式 1790→1794，助记符仍 909）：`vcomiss`/`vucomiss`（`EVEX.LIG.NM.SAE.NP.0F:2F`、`2E`，元组 `T4`）与 `vcomisd`/`vucomisd`（`EVEX.W.LIG.NM.SAE.66.0F:2F`、`2E`，元组 `T8`）。
- **四条实测结论**：
  1. **结果写 EFLAGS，所以没有掩码**，但新增了 `{sae}`。注意权限种类是 **SAE 而不是 ER**：`{sae}` 收，`{rn-sae}`/`{rz-sae}` 一律拒绝。
  2. **`{sae}` 要求寄存器源**：`vcomisd xmm16, [rax+8], {sae}` 被 NASM 拒绝。这与 B4 记录的「舍入/SAE 需寄存器源」一致，不是本族特例。
  3. **标量 LIG**：P2 的 LL 恒 `00`，xmm 档次不受 AVX-512VL 门控——`cpu avx512f` 下 `vcomiss xmm16, xmm2` 就能编。
  4. 内存宽度必须与助记符的元素宽度一致（ss 只收 `dword`、sd 只收 `qword`），且没有广播；低编号寄存器无装饰符时仍走 VEX，字节不变。
- **权限模型的一处收窄**：此前 `NM` 的语义是「不接受任何装饰符」，把掩码与舍入合成一个开关；而 VCOMISS 恰好是「无掩码但可 `{sae}`」的组合，两者不能合成。故把 `NM` 收窄为**只禁掩码与广播**，舍入/SAE 仍由 `ER`/`SAE` 单独声明（`lang_asm.c` 的 `f->nomask` 检查去掉 `rc` 一项）。现有 19 行 `NM` 数据均未标 `ER`/`SAE`，行为不变。这是本片唯一的 C 侧改动：数据驱动的权限表在"两个开关被误当"的情况下无处表达，只能拆开。
- **测试**：新增 82 项检查（41 用例 = 26 正例 + 15 反例）。正例含 VEX 回退字节、高编号寄存器、T4/T8 的 disp8 压缩与 disp32 回退、尾部独立 `{sae}`、等价「挂目的」写法；反例含掩码两写法、广播、ER 族舍入、ymm/zmm、内存宽度、参数个数、cpu 门控。`test_lang_asm` 4418 → 4500；NASM 对拍 46 例 0 差异。
- **仍未补**：无（B5 七片至此全部完成）。把谓词换成操作码扩展的是另一族 `VPCMP*`（`0F3A` 的 `1F`/`3F`），不属 B5 清单。

### 2026-11-16：B5 k 目的的比较形态（P8 后续，第七片）

- **起点**：B5 第七片，也是最后一片。`temp/gs/probe_b5k.py` 对四个助记符问五件事：目的寄存器类、写掩码与零化、`{sae}` 的宽度与位置、广播、谓词值域。
- **本批补 6 行**（形式 1812→1818，助记符仍 909）。4 个助记符各一或两行：`vcmpps`（`k,vzx,vzx/mvzx,imm8` + `k,vzx,m32bcst,imm8`）、`vcmppd`（同样两行，`W` + `m64bcst`）、`vcmpss`（`k,xmm,xmm/m32,imm8`，`LIG`）、`vcmpsd`（`k,xmm,xmm/m64,imm8`，`W`+`LIG`）。
- **六条实测结论**：
  1. **与 VEX 形式的区分靠目的类型**：EVEX 目的必须是掩码寄存器，VEX 目的是 xmm/ymm，因此同一助记符的两种形式共存不产生歧义——不像洗牌/广播片那样需要靠 LL 或操作数宽度区分。数据行顺序也不影响匹配结果（VEX 行仍写在前面，与实际字节选择一致）。
  2. **`{k2}` 是合并掩码，`{z}` 一律拒绝**：`vcmpps k1{k2}{z}, zmm2,zmm3, 0` 两侧都拒（NASM：`unsupported mode decorator`）。
     这与「掩码目的不能零化」的既有判断一致，`lang_asm.c` 早有一处针对 `reg->width == 0` 的 `{z}` 检查，本片是第一次真正用到它。
  3. **谓词仍是 `imm8`（低 5 位有效），不是操作码扩展**：`0F:C2` 不变，位 5-7 保留但 NASM 与本实现都不校验（`vcmpps k1, zmm2, zmm3, 255` 照收）。上一批文档里「谓词换成操作码扩展」的说法是错的，已订正；换成操作码扩展的是另一族 `VPCMP*`。
  4. **打包有广播、标量没有**：ps→`m32bcst`（元组 `T4`，`[rax+64]{1to16}` → `10`）、pd→`m64bcst`（`T8` → `08`）；`vcmpss`/`vcmpsd` 写 `{1to1}`/`{1to4}` 两侧都拒。full 向量按 64/32/16 取 `T*`，因此 `[rax+64]` 在三个宽度上**都**落在 disp8=1（不是同一个元组）。
  5. **`{sae}` 只在 512 位打包形式与 `.LIG.` 标量上成立，且要求寄存器源**：既有规则「`!lig && l != 2` 拒绝舍入」直接覆盖，无需新判据；广播与 SAE 抢 EVEX.b，所以 `{sae}` 配广播/内存一律拒。
  6. **NASM 把 `{sae}` 写在 imm8 之前**（`vcmpps k1, zmm2, zmm3, {sae},0`）。这是本片唯一的 C 侧改动：`extract_tail_decorator` 原先只认「最后一段」是独立装饰符组，遇到这种写法会把 `{sae}`
     当第五个操作数报 `too many operands`。改为按顺序找第一个以 `{` 开头的段、摘下后前移其余操作数；同时补一条「出现第二个独立装饰符组报重复」的检查。函数改名为注释里的「独立装饰符组」，参数类型由 `const Slice *` 改为 `Slice *`（需要就地前移）。
- **验证**：NASM 3.02 对拍 101 例 0 差异（66 正例、25 例双方都拒绝、7 例 cpu 门控单侧断言、3 例 Tatum 语法超集单侧断言）；`test_lang_asm` 4668→4858。B5 前六片与本片自身的回归、B4 105、C3 73、B2.5 76 全 0 差异——解析器放宽后**没有**任何既有用例改变字节。

### 2026-11-15：B5 `vpmovsx/zx` 半宽源扩展传送（P8 后续）

- **起点**：B5 第四片。`temp/gs/probe_b5x.py` 对 12 个助记符逐条问三件事：三个宽度有没有 EVEX、掩码能否加在目的、源寄存器该多宽。
- **本批补 36 行**（形式 1754→1790，助记符 906→909）：`vpmov{s,z}xbw/bd/bq/wd/wq/dq` 各 3 个宽度。形态整齐——**源是目的元素宽度的一半**，
  于是 128/256/512 三档的源寄存器依次是 `xmm/xmm/ymm`（bw、wd、dq 系）或 `xmm/xmm/xmm`（bd、bq、wq 系）。写成「全宽配全宽」
  一律拒绝（`vpmovsxbw zmm1, zmm2` → NASM 报 `invalid combination of opcode andoperands`）。
- **三条实测结论**：
  1. **没有广播**。源元素宽度与目的不同，广播一份元素填不满目的，SDM 也未给 `m32bcst`/`m64bcst` 形式；`vpmovsxbw zmm1, qword [rax]{1to8}` 两侧一致拒绝。这与「凡有内存源的 EVEX 形式就该有广播」的直觉相反。
  2. **元组按源元素宽度选，不是目的宽度**：bw/wd/dq 系 `T8/T16/T32`，bd/wq 系 `T4/T8/T16`，bq 系 `T2/T4/T8`。同一个 `[rax+64]` 因此落在不同 disp8 上（bw 系 `0x02`、bd 系 `0x04`、bq 系 `0x08`），拿目的宽度去算会全错。
  3. **ISA 归属不能按「同族同权限」推**。按 SDM 的 CPUID 列，只有 `VPMOVSXBW`/`VPMOVZXBW` 要 **AVX512BW**，其余十个（含看起来「更像 BW」的 `VPMOVSXWD`/`VPMOVZXWD`、`VPMOVSXDQ`）只要 **AVX512F**。可用的解释是**目的元素粒度**而非源元素粒度：目的产生 word 才需要 BW 的字级元素支持，产生 dword/qword 的属 F 的基本粒度。
- **门控断言的可写法**：`cpu` 指令走 `cpu_isa_lookup` 也认 feature 名，且 `avx512bw` 的掩码是累进的（含 `avx512f`）。因此「有 F 无 BW」的探针直接写 `cpu avx512f`：`vpmovsxbw` 应拒、`vpmovzxwd` 应过，正好把第 3 条钉死；`cpu avx512bw` 下 `vpmovsxbd` 应过，验证累进关系。
- **测试**：新增 132 项检查（66 个用例 = 54 正例 + 12 反例，含三宽度寄存器源、掩码、六种元组刻度的 disp8、disp32 回退、高位寄存器、源宽度错配、广播反例、内存宽度反例、cpu 门控）。`test_lang_asm` 4286 → 4418；NASM 对拍 141 例全一致（洗牌/解包 87、打包整数 71、传送 85、B4 105、C3 73、B2.5 76 回归也全绿）。
- **仍未补**：比较类（`vcmpps/pd` 的 EVEX 是 k 目的新形态，不是本片这种同构扩展）与标量转换（`vcvt*2si`、`vcvtss2sd`/`vcvtsd2ss`）。清单见 roadmap B5。

### 2026-11-15：B5 洗牌/解包片的 EVEX 形式与 dword 变量移位（P8 后续）

- **起点**：B5 第三片。`temp/gs/probe_b5s.py` 先按「512 位 / 掩码 / 广播 / imm8 与寄存器控制两形态」四问逐条探测，`temp/gs/probe_b5v.py` 补 dword 变量移位三兄弟（`vpsllvd`/`vpsrlvd`/`vpsravd`）。
- **本批补 46 行**（形式 1708→1754，助记符 906→909）：`vpshufd/hw/lw`、`vpslldq/rldq`、`vpsrad`（imm8）、`vpermilps/pd`（imm8 与寄存器控制两形态）、`vshufps/pd`、`vunpcklps/hps/lpd/hpd`，以及新登记的 `vpsllvd`/`vpsrlvd`/`vpsravd`（VEX 128/256 + EVEX + 广播）。
- **四条实测结论**：
  1. `vpslldq`/`vpsrldq` 的 EVEX 形式**没有掩码**（整向量字节移位无法按元素屏蔽），数据行必须 `NDD.NM`。漏写 `NDD` 会让目的寄存器落到 ModRM.reg 之外的语义、编出 `vvvv=0` 的字节（本轮实测出现 `62 f1 7d` vs NASM 的 `62 f1 75`）。
  2. **「broadcast not permitted」有时是假警报**：探测 `vshufps zmm1,zmm2, dword [rax]{1to16}`（缺 imm8）
     与 `vpshufd zmm1, zmm2, dword [rax]{1to16}` 都会被拒，但补上末位 imm8 后两者都合法。广播探测必须按**真实参数个数**书写，否则会把「有广播」误判成「无广播」。修正后的矩阵：
     `vpshufd` 有 `m32bcst`，`vpshufhw/lw`（按字操作）**没有**广播，`vshufps/pd`、`vpermilps/pd`、`vunpcklps/hps/lpd/hpd` 都有广播。
  3. **立即数移位形式允许内存与广播**：SDM 写作 `EVEX.NDD.512.66.0F.W0 72 /4 ib VPSRAD zmm1{k1}{z},zmm2/m512/m32bcst, imm8`（Op/En FVI）。
     此前 B1.2 只登记了寄存器形式的 EVEX 行，`vpslld zmm, [mem], 4` 会被误拒。本批把 `vpsll/rl/ra` 与 `vprol/r` 的 13 组立即数形式补齐内存 + 广播（word 形式无广播）。
  4. **广播行在 NDD 形态下是三操作数**：`vzx,m32bcst,imm8`；写成 `vzx,vzx,m32bcst,imm8` 会因子数不符被静默跳过（对拍里表现为「NASM 接受、我们拒绝」）。NDS 形态（`vshufps`、`vpternlogd`、`valignd`）才是四操作数。
- **元组与 W**：全向量 `TFV`；广播 `m32bcst`→`T4`、`m64bcst`→`T8`；pd 族（`vshufpd`、`vunpcklpd/hpd`、`vpermilpd`）用 **W1**（VEX 版 W 被忽略），ps 族 W0。
- **测试**：新增 84 项检查（32 正例 + 10 反例，含两形态 imm8/寄存器控制、掩码/零合并、广播矩阵、disp8 压缩、高位寄存器、`vpslldq` 掩码反例、字广播反例、元素宽度错配、cpu 门控）。`test_lang_asm` 4202 → 4286；NASM 对拍 87 例全一致（B5 打包整数 71、传送 85、B4 105、C3 73、B2.5 76 回归也全绿）。
- **仍未补**：`vpmovsx/zx` 12 行、比较类（`vcmpps` 的 EVEX 是 k 目的新形态）与标量转换（`vcvt*2si`）。清单见 roadmap B5。

### 2026-11-15：B5 打包整数片的 EVEX 形式（P8 后续）

- **起点**：B5 传送片之后的第二片。`temp/gs/probe_b5i.py` 对 16 个助记符逐个问 NASM「512/256/128 三个宽度有没有 EVEX」并试广播，得广播矩阵三档：F 类 dword 广播（`vpabsd`、`vpmulld`、`vpmaxsd/ud`、`vpminsd/ud`）、W1 类 qword 广播（`vpmuldq`、`vpmuludq`、`vpsubq`）、BW 类**无广播**（`vpabsb/w`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw`）。
- **本批补 24 行**（形式 1684→1708，助记符仍 906）：16 个助记符的三元形态统一写 `EVEX.NDS.<flags>.0F:xx/r.TFV`，可广播的行另加 `m32bcst`/`m64bcst` 目的行；qword 广播行带 `W`。
- **三条反直觉结论**：
  1. `vpsadbw` 的 EVEX 形式**没有掩码**——SDM 指令列写作 `EVEX.512.66.0F.WIG F6 /r VPSADBW zmm1, zmm2, zmm3/m512`，没有 `{k1}{z}`。数据行必须标 `NM`，否则会编出硬件不认的 `EVEX.aaa≠0`。同族的 `vpmullw`/`vpmaddwd` 却有掩码，不能按"同族一致"推断。
  2. **无广播的 BW 形式，内存操作数必须整宽**：
     `vpmullw zmm1, zmm2,dword [rax+64]` 被拒（`operand size mismatch`），
     只有 `m512` 或 `m512bcst` 两种写法。这与"能省字节就省"的直觉相反。
  3. **qword 广播走 W1 + T8**：`vpmuldq zmm1, zmm2, qword [rax+64]{1to8}` → disp8 为 `08`（64/8），dword 广播 `[rax+64]{1to16}` → `10`（64/4）。元组选错会让 disp8 压缩比例整体偏一档，字节数对不上但语义仍"像对"。
- **门控**：`vpabsb/w`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw` 标 `avx512bw`；其余标 `avx512f`；128/256 位由 `avx512vl` 接住。
- **测试**：新增 92 项检查（36 正例 + 10 反例，含三宽度基本形态、掩码/零合并、广播矩阵、disp8 压缩比例、高位寄存器、VEX 回退字节、`vpsadbw` 掩码反例、整宽内存反例、cpu 门控反例）。`test_lang_asm` 4110 → 4202；NASM 对拍 71 例全一致（B5 传送 85 例、B4 105 例、C3 73 例、B2.5 76 例回归也全绿）。
- **仍未补**：洗牌与解包（`vpshufd/hw/lw`、`vpslldq/rldq`、`vpermil*`、`vshuf*`、`vunpck*`）、`vpmovsx/zx` 12 行、比较类（`vcmpps` 的 EVEX 是 k 目的新形态）与标量转换（`vcvt*2si`）。清单见 roadmap B5。

### 2026-11-15：B5 数据移动与广播的 EVEX 形式（P8 后续）

- **起点**：`vmovaps` 等只有 VEX 行的助记符用到 xmm16-31 时报 "requires an EVEX form"。用 `temp/gs/vex_only.py` 把 164 个 VEX-only 助记符逐个问 NASM「512 位下有没有同名 EVEX 形式」，按结果分三类：EVEX 存在（补数据）、EVEX 不存在（保持 VEX-only）、EVEX 换了助记符（`vmovdqa`→`vmovdqa32`、`vpand`→`vpandd`，不补）。
- **本批补 28 行**（形式 1656→1684，助记符仍 906）：`vmovaps/apd/ups/upd` 各载入 + 存储；`vmovddup/sldup/shdup`；`vmovss/sd` 的合并/载入/存储；`vmovd` 双向、`vmovq` 三种形态；`vmovntps/pd/dq` 存储；`vbroadcastss`（三宽度）+ `vbroadcastsd`（256/512 两行，**没有 128 位形式**）。
- **三条反直觉结论**（都靠实测，不靠"应当一致"）：
  1. `vmovaps/ups/apd/upd` 的 EVEX 形式**没有广播**——`vmovaps zmm1{k2},dword [rax]{1to16}`
     被 NASM 拒绝（"broadcast not permitted on this operand"）。
     广播只经 `vbroadcastss/sd`、`vpbroadcast*` 等专用助记符。
  2. `vmovd`/`vmovq`/`vmovnt*` 的 EVEX 形式**不接受任何装饰符**，数据行标 `NM`；写成掩码会报 "does not accept decorators"。
  3. `vmovq xmm, xmm` 的 EVEX 形式是 **W1**（`62 e1 fe 08 7e c2`），而 VEX 版 W 被忽略、NASM 编 W0（`c5 fa 7e ca`）。同一助记符同一操作数形态，VEX 与 EVEX 的 W 位不同——照抄 VEX 行的 W 会编错字节。
- **元组**：`vmovss/sd`、`vmovd/q`、`vbroadcast*` 的 disp8 按元素压缩（dword 4、qword 8，实测 `[rax+4]`→`01`、`[rax+64]`→`10`/`08`），数据行登记 `T4`/`T8`；`vmovaps` 一族用 `TFV`。
- **门控**：`vmovss/sd` 标 `LIG`（标量、不受 VL 门控）；其余 EVEX 行由 `vzx` 自动宽度，xmm/ymm 由 B3 的 `avx512vl` 门控接住。
- **测试**：新增 64 项检查（26 正例 + 7 反例，含 VEX 回退字节不变、掩码/零合并、disp8 压缩、W1 差异、高位寄存器、广播最小宽度、VL 门控与 cpu 门控）。`test_lang_asm` 4046 → 4110；NASM 对拍 85 例全一致（B4 105 例、C3 73 例、B2.5 76 例回归也全绿）。
- **仍未补**：打包整数（`vpabs*`/`vpmul*`/`vpmax*`）、洗牌与解包（`vpshuf*`/`vpsll*`/`vshuf*`/`vunpck*`）、`vpmovsx/zx`、比较类（`vcmpps`/`vcomiss` 的 EVEX 是 k 目的新形态）、标量转换（`vcvt*2si`）。它们同属"VEX-only 助记符"清单，可照本批方法增量补。

### 2026-11-15：B4 嵌入式舍入/SAE、ER 族、PF 族、标量 range（P8）

- **两类权限必须分开声明**：`ER`（接受 `{rn,rd,ru,rz}-sae`）与 `SAE`（只接受裸 `{sae}`）不是同一件事。NASM 实测矩阵：`vaddps`/`vdivps`/`vsqrtps`/`vscalefps`/`vcvtps2dq`/`vcvtpd2dq`/ `vcvtpd2ps`/`vcvtqq2ps`/`vcvtps2qq` 只收带模式的舍入；`vmaxps`/`vminps`/`vgetexpps`/`vcvttps2dq`/`vcvttpd2dq`/ `vcvtps2pd` 只收裸 `{sae}`；`vrangess/sd`、`vrcp14`、`vfpclass`、`vcmpps` 两者都拒。生成器 `EVEX_ROUND = {"ER","SAE"}`，标记写在编码标志位（`EVEX.NDS.NP.ER.0F:58/r.TFV`），不是元组尾部。
- **三条编码约束**由 `emit_insn_form` 统一校验：打包形式只有 512 位能编码舍入模式（LL 位被占用）；源必须是寄存器（EVEX.b 已被舍入占用，与广播互斥）；`.LIG.` 标量形式不受 LL 限制。
- **装饰符位置的兜底**：此前 `rc`/`bcst` 挂在非目标操作数上会被静默丢掉（如 `vaddps zmm1, zmm2{sae}, zmm3` 直接编出无舍入字节）。现在舍入只允许目的操作数、广播只允许 `ModRM.rm` 的内存操作数，其余位置报错（BUG-008）。
- **尾部独立装饰符**：NASM 只接受 `vaddss xmm1, xmm2, xmm3, {rn-sae}` 这种"装饰符自成操作数"的写法（挂在寄存器上一律报 `{{rn-sae}} is not an expected decorator`）。`parse_operands` 因此把末位 `{...}` 切片摘掉（`extract_tail_decorator`），只允许舍入/SAE，再挂到目的操作数上——校验与编码路径与"挂在目的上"完全同一条。旧的挂目的写法保留，两种写法等价。
- **数据（27 行）**：
  - 补齐 AVX512F 打包算术的 EVEX 行：`vdivps/pd`、`vsqrtps/pd` 此前只有 VEX 行；`vsubps/pd`、`vmulpd` 缺广播行；`vminps/pd`、`vmaxps/pd` 只有 VEX 行（含标量 `vminss/sd`、`vmaxss/sd` 的 EVEX）。同时给 `vaddps/pd`、`vsubps/pd`、`vmulps/pd`、`vdivps/pd`、`vsqrtps/pd` 标 `ER`，`vmin`/`vmax` 标 `SAE`。
  - `vcvtps2dq`/`vcvttps2dq` 只有 VEX 行，补 4 行（含广播；前者 ER，后者 SAE）。
  - AVX512ER 10 行：6 个打包助记符（`vexp2ps/pd`、`vrcp28ps/pd`、`vrsqrt28ps/pd`，`66.0F38:C8/CA/CC`，W 区分 ps/pd，`{sae}`）+ 4 个标量（`vrcp28ss/sd`、`vrsqrt28ss/sd`，`LIG`）。
  - AVX512PF 16 行：单内存操作数，`ModRM.reg` 是操作码扩展（`/1`/`/2` 取、`/5`/`/6` 散），`66.0F38:C6`（dps/dpd）/`C7`（qps/qpd），`W` 选 dword/qword 数据，LL 恒 512。变址宽度与 gather 不同：`dps`→zmm、`dpd`→ymm、`qps`/`qpd`→zmm。
  - `vrangess/sd` 2 行（`66.0F3A:51+ib`，DQ）；注意它们是 4 操作数（末位 imm8），漏写 imm8 时 NASM 能过、我们报 "expects 3 operands"。
- **测试**：新增 80 例（正例覆盖 ER/SAE 两类、打包 512 与标量、转换类、补齐的 EVEX 广播行、VRANGES、ER 族、PF 族三种变址宽度与 disp8×N；反例覆盖权限错配、宽度、内存源、装饰符位置、独立装饰符载荷、cpu 门控、PF 的变址宽度与 `{z}`）。`test_lang_asm` 3966 → 4046；NASM 3.02 对拍 105 例全一致（另有 C3 73 例、B2.5 76 例回归全绿）。表规模 906 助记符 / 1629 → 1656 形式。
- **已知限制**：`vmovaps` 一类只有 VEX 行的助记符仍报 "requires an EVEX form"；FMA 未实现（其舍入权限体系与本批不同）。

### 2026-11-15：C3 gather/scatter（VSIB，P8）

- **数据（48 行 / 16 个新助记符）**：`vgather{dps,dpd,qps,qpd}`、`vpgather{dd,dq,qd,qq}`、`vscatter{dps,dpd,qps,qpd}`、`vpscatter{dd,dq,qd,qq}`，全部 `66.0F38`、AVX512F，各三行（LL 随变址宽度）。gather 用 `/r`，scatter 用 `/s`（内存目的在第一操作数）。
- **类型词**：新增 `vsibx`/`vsiby`/`vsibz`（仅内存 + `F_VSIB`），描述符加 `idx_w` 字段（变址寄存器宽度，0=非 VSIB），`flags` 由 `unsigned char` 拓宽为 `unsigned short` 以容纳 `F_VSIB=256`；新增诊断类别 `E_VSIB`（追加在末尾，已有取值不变）。
- **解析**：`Operand.vsib`；`parse_mem` 用新的 `slice_index_reg` 识别向量变址，向量寄存器只能落到 index（含无基址的 `[xmm2]`），不受 "地址寄存器必须 64 位"与"rsp/r12 不能作变址"两条 GPR 约束。
- **编码**：`emit_evex_modrm` 在 VSIB 时把索引 bit4 写入 `EVEX.V'`，并要求 `vvvv` 未使用（`form_is_vsib` 校验 `f->role == 0`）；`EVEX.P1` bit2 回归恒 1 的固定位语义（删掉原来的 `x4` 参数）；VSIB 内存跳过宽度前缀校验（NASM 接受 `dword [rax+xmm2]` 但忽略）。`{z}` 对 VSIB 形式一律拒绝。
- **配对的既有缺陷修复**（VSIB 让它们从不可达变为可达）：
  1. `regs.dat` 补 `xmm16..31`/`ymm16..31`（此前只有 0..15，AVX-512 的 32 个 128/256 位寄存器名缺失）。
  2. `match_gpr_desc` 拒绝 VSIB 内存——否则 `mov rax, [ymm0]` 会走普通 SIB 路径静默编成 `[xmm0+disp32]`。
  3. `emit_vex_modrm`/`emit_legacy_modrm` 校验 rm 向量寄存器号 ≤ 15（新增 `check_vec_rm_range`），否则 bit4 被丢弃。
  4. 高位寄存器的 EVEX 回退：匹配期跳过 kind 0/1 形式（`high_skip`），让 EVEX 形式接住；全部失败时给出 "xmm/ymm 16-31 require an EVEX form"。与 NASM 的 `vaddps xmm16,xmm1,xmm2` → `62 e1 74 08 58 c2` 一致。
- **校验规则**：`MEM_TYPES` 加三个 vsib 词（scatter 的 `/s` 首操作数必须是内存可编码类型）。`BC<N>`、`MK` 等机制无需新增。
- **测试**：新增 52 例（41 正例：三宽度基本形态、无基址、disp8×N 的 N=数据元素字节、scale、4 号变址、rsp 基址、16..31 号寄存器、高位寄存器 EVEX 回退；11 反例：VL 门控、`{z}`、GPR 变址、缺变址、变址宽度不符、源宽度不符、VSIB 漏到 GPR 路径、无 EVEX 形式）。`test_lang_asm` 3862 → 3966；NASM 3.02 对拍 73 例全一致。
- **已知限制**：掩码 `{k}` 可省略（NASM 同样允许，`aaa=0`；SDM 视为非法，本实现取字节一致优先）；只有 VEX 形式的指令（如 `vmovaps`）用 16..31 号寄存器时报 "requires an EVEX form"，补数据属 B 系列。

### 2026-11-15：B2.5 下半 DQ 族与 vfpclass 广播（P8）

- **数据（54 行 / 7 个新助记符）**：
  - 源半宽加宽（AVX512DQ，`66.0F:7A/7B/78/79`、W0）：`vcvttps2qq`(7A)、`vcvtps2qq`(7B)、`vcvttps2uqq`(78)、`vcvtps2uqq`(79)，各 L0（xmm←m64）/L1（ymm←m128）/L2（zmm←m256）
    + 三档广播。
  - 收窄（DQ，W1）：`vcvtqq2ps`（`NP.0F:5B`）、`vcvtuqq2ps`（`F2.0F:7A`），各 L2（ymm←m512）/L1（xmm←m256）/L0（xmm←m128）
    + 三档广播；L0/L1 目的同为 xmm，广播行必须靠 `BC2`/`BC4` 区分。
  - 加宽（AVX512F，`F3.0F:7A/E6`、W0）：`vcvtudq2pd`、`vcvtdq2pd`，各三宽度 + 内存 + 三档广播；`vcvtdq2pd` 的 EVEX 行须紧跟其 VEX 行（形式连续性契约）。
  - `vfpclassps`（`EVEX.66.0F3A:66/r+ib`、W0）/`vfpclasspd`（W1）：补 `{1to4}/{1to8}/{1to16}` 与 `{1to2}/{1to4}/{1to8}` 三档广播行。k 目的没有向量操作数可推宽度，此前只能编出 128 位形式。
- **校验规则修正**：半宽转换的广播数量等于「源宽度 ÷ 元素字节」，与向量宽度不等，`enc_insn_db` 里「N × 元素 == 16<<LL」的派生校验对这批行不成立（会把合法的 `{1to4}` 判错、把越界的 `{1to8}` 放过）。改为 `f->bcst` 非 0 时跳过派生校验——数量已由 `BC<N>` 在匹配期确定。
- **测试**：新增 32 例（各宽度、`{k}{z}`、disp8 压缩、三档广播、3 条 VL 门控反例、3 条广播数量反例），字节全部经 NASM 3.02 核对（76 条比对 0 差异）；`test_lang_asm` 3798 → 3862 项；套件 215/215。
- **文档**：syntax §9.7 更新覆盖范围（FR-31 转「已实现」）；requirements/traceability FR-31 转「已实现」并从缺口表移除；guide-add-instruction 陷阱第 11 条已覆盖本类问题。

### 2026-11-15：B2.5 半宽收窄转换 + 广播数量参与匹配（P8）

- **形式模型改造（`BC<N>`）**：收窄转换（`vcvttpd2udq` 等，目的宽度是源的一半）与 `vfpclass` 的同一目的宽度会跨两个 LL，例如 `xmm,m64bcst` 的 L0（`{1to2}`）与 L1（`{1to4}`）两行操作数签名完全相同。匹配按行序取首个类型匹配者，靠后那行永远不可达；而把渲染期的广播校验当作区分手段也不行（`enc_insn_db` 命中即 emit，不回溯）。
- **做法**：新增 EVEX flag `BC2/BC4/BC8/BC16` → `InsnForm.bcst`，在匹配循环里作为附加条件（`{1toN}` 的 N 必须等于 `f->bcst`）；LL 仍由每行显式声明（`L0`/`L1`/`L2`），不做推导——先试过「LL 由广播数推导」的方案，`vcvtpd2ps xmm1,[rax]{1to8}` 会被推出 L2 而 L2 的目的必须是 ymm，属误接受，故放弃。
- **生成器校验**：`BC<N>` 参与操作数签名（同签名的 BC2 与 BC4 不再被判为重复行）；同一助记符下不得同时出现 `BC<N>` 行与未约束的广播行（后者遮挡前者，直接报错）；`BC<N>` 只允许 EVEX，且每种形式至多一个。
- **诊断**：命中类型但广播数量不符时，`bcst_mismatch` 分支报 `invalid broadcast count '{1toN}' for '<mn>'`，优先于「操作数类型不符」的通用报错——否则用户看到的是「操作数必须是 xmm 或内存」，而它确实是内存，误导性很强。
- **数据（收窄族，5 个助记符 25 行）**：`vcvttpd2udq`/`vcvtpd2udq`（`0F:78/79`、W1、NP）、`vcvttpd2dq`/`vcvtpd2dq`（`0F:E6`、W1、pp=66/F2）、`vcvtpd2ps`（`0F:5A`、W1、pp=66）各补 L2/L1/L0 三行 + 内存 + 三行广播；`vcvtpd2ps` 原先只有 L2 与 L0，缺 L1。
- **顺带修正**：`vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` 的 VEX 收窄行原写 `xmm,mvx`（L1），会把**无宽度前缀**的内存源默认成 256 位，NASM 给的是 128 位（`c5 f9 5a 48 20` vs Tatum 的 `c5 fd 5a 48 20`）——静默错误字节。改为 `xmm,xmm/m128` 在前、`xmm,ymm/m256` 在后，既有单元用例 `vcvtpd2ps xmm0, [rax]` 的期望值随之更正。
- **测试**：新增 24 例（三宽度各形态、内存 disp8 压缩、三档广播、2 条广播数量反例、VL 门控反例、VEX 回退、zmm 目的反例），字节全部经 NASM 3.02 核对；`test_lang_asm` 3754 → 3798 项；套件 215/215。
- **文档**：`insns.dat` 头部补 `BC<N>`；`guide-add-instruction` 补标志行与陷阱第 11 条；syntax §9.7 更新覆盖范围；requirements/traceability FR-31 转「部分」。

### 2026-11-15：B3 AVX-512VL 门控（P8）

- **问题**：`InsnForm.feat` 按数据行登记，而一条 EVEX 数据行（如 `vaddps vzx,vzx,vzx/mvzx EVEX...TFV avx512f`）同时覆盖 xmm/ymm/zmm 三种宽度。硬件规则是「EVEX 形式的向量长度小于 512 位需要 AVX512VL」，行级 feat 表达不了这个区分，导致 `cpu avx512f` 下的 `vaddps xmm1{k1}, xmm2, xmm3` 被错误接受（RISK-01 的一个真实入口）。
- **新增 `InsnForm.lig`**：标量（LL 被忽略）形式标记。生成器新增 EVEX flag `LIG` → `InsnForm.lig = 1`（编码时 LL 恒为 0）；`LIG` 与 `L0`/`L1`/`L2` 互斥，且只允许出现在 EVEX 行。
- **数据**：10 行标量 EVEX（vaddss/vaddsd/vsubss/vsubsd/vmulss/vmulsd/ vdivss/vdivsd/vsqrtss/vsqrtsd）由 `.L0.` 改为 `.LIG.`。依据是 Intel SDM 的 CPUID 表：这些标量形式只属 AVX512F，不需要 AVX512VL——若一律门控会误拒合法输入。
- **代码**：`enc_insn_db` 在逐形式 `cpu_allows` 之后追加一条检查——`kind == 6 && !lig && form_ll(...) < 2` 时再要求 `CPU_FEAT_AVX512VL`。`emit_insn_form` 里原有的 LL 推导抽成 `form_ll()`，发射与门控共用，避免两处推导漂移。
- **不受影响的路径**：无装饰符且存在 VEX 等价形式的输入（`vaddpsxmm1, xmm2, xmm3`）
  按行序先命中 VEX 行，不进入该检查；
  未声明 `cpu` 时 `cpu_allows` 恒真，另存既有行为。
- **测试**：新增 15 个用例（VEX 回退、512 位不需 VL、标量豁免、5 条 VL 负例、4 条 VL 正向字节、`avx512vl` 不含 BW 的负例、未声明 cpu 的豁免）；既有 86 个用例把 `cpu avx512f/dq/bw/cd` 改为 `avx512vl`/`skylake-avx512`——原写法描述的是现实中不存在的「有 DQ 无 VL」目标，改后与硬件一致。全部字节经 NASM 3.02 复核。test_lang_asm 3670 → 3754 项检查；完整套件 215/215（Debug/Release）。
- **文档**：syntax-v0.1.md §9.3 新增 AVX-512VL 规则与两个例外，§9.7 移除该缺口。

### 2026-11-11：B2.1–B2.4 AVX-512BW/DQ 数据批次（P8）

- **B2.1 BW 整数算术/比较/打包**：47 个 EVEX.NDS 形式（TFV 元组；其中 `vpackssdw`/`vpackusdw` 与 `vpunpckl/h dq/qdq` 另含 m32bcst/T4、m64bcst/T8 广播形式）——`vpaddb/w`、`vpsubb/w` 及 8 个饱和变体、`vpavgb/w`、k 目的 `vpcmpeqb/w`/`vpcmpgtb/w`、`vpmin/max` 的 ub/sb/uw/sw、`vpunpckl/h bw/wd`、`vpacksswb`/`vpackssdw`/`vpackuswb`/ `vpackusdw`、`vpmaddubsw`/`vpmulhrsw`/`vpshufb`；要求 avx512bw。交叉核对确认 `vpunpckl/h dq/qdq` 属 **avx512f**（dword/qword 元素），不在 BW 组。
- **B2.2 BW 移位与掩码传送**：`vpsllw/vpsrlw/vpsraw` 的 EVEX 立即数（NDD）与 `xmm/m128` 计数形式（计数宽度固定，T16）6 行；`vpsllvw/vpsrlvw/vpsravw`（W1、TFV）与 `vpmovm2b/w`/ `vpmovb2m/w2m`（opcode 28/29、W0/W1、NM）7 个新助记符。
- **B2.3 DQ 位逻辑/分类/抽取插入/范围**：`vand/vandn/vor/vxor` 的 ps/pd EVEX 形式各 2 行（ps W0/NP、pd W1/66，均要求 avx512dq）；`vpmullq`、`vfpclassps/pd`、`vextractf64x2`/ `vinsertf64x2`、`vrangeps/pd`（打包形式）
  共 12 行。`vextract/insert f64x2` 使用 T16 元组（NASM 的 `t2` 为 16 字节，不是 Tatum 的 T2=×2）。`vfpclass` 的 2 个广播形式因只有 k 目的、无向量操作数无法推断宽度，未登记；普通内存源按 128 位（LL=0）编码。`vandps` 等 EVEX 形式属 DQ 而非 F，与计划预设一致。
- **B2.4 DQ 全宽 W1 转换**：`vcvttpd2qq`/`vcvttpd2uqq`/ `vcvtpd2qq`/`vcvtpd2uqq`/`vcvtqq2pd`/`vcvtuqq2pd` 各 2 行（寄存器/内存 TFV + m64bcst/T8）。半宽目的转换（`vcvttpd2udq` 等）因 xmm 目的无法区分 L0/L1 内存宽度，按正确性优先原则延后。
- **复核补测**：补齐 `vpackssdw`/`vpackusdw` 与 `vpunpckl/h dq/qdq` 的 6 个广播行（m32bcst/T4、m64bcst/T8）；补测此前缺少直接正例的广播行、T8 disp8 边界与 count-memory 的 LL2 覆盖。形式 1362→1462、助记符 833→853。
- **测试**：新增 52+25+33+16=126 个正例与 12+14+18+10=54 个负例；复核补测另加 28 正例 + 7 负例。全部正例期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对（xmm/ymm/zmm、
  disp8 的 ±N 与 N±1 边界、广播、掩码/零合并）。`test_lang_asm` 最终 3726 项检查；完整套件 Debug/Release 214/214。`check_insn_tables.py` 通过。

### 2026-11-11：B1.7 掩码↔向量传送（P8）

- **能力**：EVEX 发射路径支持 k 在 ModRM.rm（`vpmovm2*` 的 k 源）与 ModRM.reg（`vpmov*2m` 的 k 目的）；k0..k7 直接编码进 3 位 rm/reg 字段，P0 的 B3/B4、R3/R4 保持"未扩展"保留值。`emit_evex_modrm` 新增 `kreg_rm` 校验（复用 VEX 路径的 "requires a mask register" 文案）。
- **新形式标志 `NM`**：VPMOVM2*/VPMOV*2M 不支持装饰符（EVEX.aaa 等字段必须为保留值，NASM 拒绝、iced-x86 判定非零 aaa 为无效）。生成器新增 EVEX flag `NM` → `InsnForm.nomask`，发射期对任何 `{k}`/`{z}`/`{1toN}`/舍入装饰报 "instruction 'x' does not accept decorators"；`NM` 仅允许 EVEX 形式（VEX. 使用时报错）。
- **数据**：4 行——`vpmovm2d`/`vpmovm2q`（`vzx,k`，操作码 38）、`vpmovd2m`/`vpmovq2m`（`k,vzx`，操作码 39）；F3.0F38，D→W0、Q→W1；LL 随向量操作数宽度（xmm/ymm/zmm）；要求 avx512dq。形式 1358→1362、助记符 829→833、类型词仍 57。
- **xmm/ymm 门控**：两族 xmm/ymm 形式在真实硬件上还需 avx512vl；本批按既有约定统一登记 avx512dq，VL 门控留给 B3。
- **测试**：14 正例 + 11 负例（先确认失败再实现）；全部 14 个正向形式的期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对（覆盖 xmm/ymm/zmm、zmm16/zmm31 与 k0..k7）；负例覆盖扩展门控、操作数种类/数量、无内存形式与装饰符拒绝。test_lang_asm 3246→3296 项检查；完整套件 Debug/Release 214/214。
- **文档**：`syntax-v0.1.md` 9.6/9.7 与 `high-level-design.md` 同步。
- **后续**：B2 补 `vpmovm2b/w` 与 `vpmovb2m/w2m`（avx512bw）。

### 2026-11-11：C1 掩码寄存器指令（P8）

- **编码事实修正**：掩码指令（KAND/KMOV/KSHIFT 等）实际使用 **VEX** 编码而非 EVEX（`VEX.L1`/`VEX.L0`；B/W/D/Q 由 pp 与 W 位区分，KMOV 的 k↔GPR 形式用 F2）。计划中“EVEX 掩码形式”的预设不成立，本批不涉及 EVEX 发射路径；EVEX 的 k 在 ModRM.rm 位置（B1.7 的 `vpmovm2*`/`vpmov*2m` 需要）留待 B1.7 实施。
- **能力**：`k` 类型词放开为 ModRM.reg、ModRM.rm 与 VEX.vvvv 源；`emit_vex_modrm` 增加 `kreg_rm` 校验与编码；生成器 `RM_TYPES` 允许 k；新增诊断类别 `E_KREG`（“operand N of 'x' must be a mask register”），`k` 描述符的 err_kind/err_width 由 E_VEC3 改为 E_KREG。
- **数据**：67 行——`kmovb/w/d/q` 各 5 个形式（k↔k、k↔m8/m16/m32/ m64 双向、k↔r32/r64 双向）、`kand*`/`kandn*`/`kor*`/`kxor*`/ `kxnor*`/`kadd*`/`knot*`/`kshiftl*`/`kshiftr*` 的 b/w/d/q、`kunpckbw`/`kunpckwd`/`kunpckdq`、`ktest*`/`kortest*` 的 b/w/d/q。形式 1291→1358、助记符 778→829、类型词仍为 57。
- **扩展门控**：KMOV/KAND/KOR/KXOR/KXNOR/KNOT/KSHIFT/KORTEST 的 B→avx512dq、W→avx512f、D/Q→avx512bw；KADD 与 KTEST 的 B/W→avx512dq、D/Q→avx512bw；KUNPCKBW→avx512f、KUNPCKWD/DQ→avx512bw。
- **测试**：89 正例 + 25 负例（先确认失败再实现）；全部 67 个形式的期望字节经本机 NASM 3.02 与 iced-x86 1.22.0 双重核对（覆盖 k0/k7、高 GPR r8/r12/r13、负 disp8、省略宽度前缀）；负例覆盖扩展门控、宽度/种类不匹配、装饰符/广播拒绝、k 作地址寄存器。test_lang_asm 3018→3246 项检查；完整套件 Debug/Release 214/214。
- **遗留/后续**：B1.7 需要 EVEX k-rm 位置，随 B1.7 实施；EVEX vvvv 仍限向量寄存器（当前无 EVEX 指令需要 k 作 vvvv）。

### 2026-11-11：C2 元组/内存目的类型词 + B1.1/B1.4（P8）

- **C2 元组**：按 B1.1/B1.4 的实际需要登记字面元组，不引入随 L 变化的命名元组词——NASM 的 QV/HV/OV/T1S 在这些形式里 N 均可按行确定（窄化存储按源宽度分行、compress/expand 的 T1S 就是元素宽度 T4/T8），直接写 `T4/T8/T16/T32` 即可精确表达；仅新增 `T2`（OV 的 xmm→mem16，disp8×2）。计划中的 EW 元组经 NASM 实测不适用于 `vmovdqu*`（其内存形式为 FVM 全向量元组，即既有 TFV），不登记。
- **C2 内存目的类型词**：新增 `m256`（57 个类型词）；`/s` 存储形式的目的可位于 ModRM.rm，`MEM_TYPES` 校验同时接受固定向量寄存器（`xmm`/`ymm`/`zmm`），使窄化存储的寄存器目的与内存目的共用同一行。掩码 `{k}` 改为允许挂在存储形式的目的（rm）上；内存目的的 `{z}` 明确报错（与 NASM 一致）。标量 EVEX 行（10 行）补 T1S 元组（ss→T4、sd→T8），disp8 压缩此前恒用 disp32。
- **B1.1 数据**：12 行——`vmovdqa32`/`vmovdqa64`（W1）、`vmovdqu16`（avx512bw）/`vmovdqu64`（W1）的装载/存储形式（TFV），`vpbroadcastd`/`vpbroadcastq` 的内存源（T4/T8）、xmm 寄存器源与 r32/r64 源（操作码 7C）。
- **B1.4 数据**：4 行 compress/expand（ps T4、pd T8，目的/源可为寄存器或内存）；18 个窄化存储助记符各 6 行（3 个源宽度 × 寄存器/ 内存目的）：`vpmovdb`/`vpmovdw`/`vpmovqb`/`vpmovqd`/`vpmovqw`/ `vpmovwb` 及 `vpmovs*`/`vpmovus*` 饱和变体，目的内存宽度随源收窄（QV/HV/OV）。形式总数 1167→1291、助记符 750→778。
- **测试**：51 个正例 + 9 个负例（先确认失败再实现；经本机 NASM 3.02 与 iced-x86 双重核对，69 个交叉用例逐字节一致），覆盖三种宽度、disp8 边界（含 T2/T4/T8/T16/T32 的 N 倍数与非倍数）、掩码存储、寄存器/内存目的、`{z}` 与掩码位置错误、cpu 门控；test_lang_asm 2898→3018 项检查；完整套件 Debug/Release 214/214。
- **遗留/后续**：`vpmovsx`/`vpmovzx` 的 EVEX 形式与 B2/B3 指令族不在本批；xmm/ymm 的 EVEX 形式仍未按 `avx512vl` 门控（B3 统一处理）；T1S4/T1S8 等固定元素数元组若 B2 转换指令需要再登记。
- **文档**：syntax-v0.1.md 9.6/9.7 与 9.3 装饰符说明同步；本记录归档。

### 2026-11-10：B1.5/B1.6 AVX-512 算术扩展与 CD 计数/冲突检测（P8）

- **数据**：B1.5 新增 24 行（`vscalefps/pd` 的 EVEX.NDS 三操作数形式；`vgetexpps/pd`、`vrcp14ps/pd`、`vrsqrt14ps/pd` 的两操作数形式（vvvv 保留）；`vgetmantps/pd` 两操作数 + imm8；`valignd/q` NDS + imm8；qword 形式 W1，全部含 `m32bcst`/`m64bcst` 广播形式，要求 avx512f）。B1.6 新增 8 行（`vplzcntd/q`、`vpconflictd/q` 两操作数，qword W1，含广播形式，要求 avx512cd——`avx512cd` 键首个使用者）。两批均为纯数据：全向量 TFV 元组 + 广播 T4/T8，无需新类型词。形式总数 1135→1167、助记符 734→750。
- **测试**：B1.5 18 正例 + 6 负例、B1.6 10 正例 + 4 负例（全部先确认失败再实现；经本机 NASM 3.02 与 iced-x86 双重核对，覆盖 xmm/ymm/zmm 三种宽度、disp8×32/64 边界、广播 `{1to4}`/`{1to8}`/ `{1to16}`、两操作数 vvvv 保留、错误路径：缺 imm8、imm8 越界、广播 N 不符、cpu 门控（avx512cd 单独启用）、操作数个数）；test_lang_asm 2822→2898 项检查；完整套件 Debug/Release 204/204。
- **提交方式**：B1.5 与 B1.6 两个小组并为一个提交（数据行与生成头已交织，拆分需两次临时回退与重生成，成本高于收益；消息中明确注明两个小组）。

### 2026-11-10：B1.3 AVX-512 三目逻辑与洗牌（P8）

- **数据**：新增 52 行（`vpternlogd`/`vpternlogq` 的 EVEX.NDS+imm8 形式，W0/W1；`vshufi32x4`/`vshufi64x2` 仅 ymm/zmm，NDS+imm8；`vpermd`/`vpermq`/`vpermps`/`vpermpd` 的 EVEX 变量计数 NDS 形式（仅 ymm/zmm）与 `vpermq`/`vpermpd` 的 imm8 形式；`vpermi2d/q/ps/pd`、`vpermt2d/q/ps/pd` 的 EVEX.NDS 形式；全部含 `m32bcst`/`m64bcst` 广播形式），要求 avx512f；qword 形式 W1。内存操作数均为全向量元组（TFV），广播按元素宽度压缩（T4/T8），无需新类型词或元组。形式总数 1083→1135、助记符 722→734。
- **行序**：`vpermd`/`vpermps`/`vpermq`(imm8)/`vpermpd`(imm8) 的 ymm EVEX 形式与既有 VEX 形式同签名并存（A2 kind 例外），VEX 行在前——无装饰符命中 VEX、出现装饰符命中 EVEX（交叉验证覆盖两条路径）。
- **测试**：31 个正例 + 8 个负例（先确认失败再实现；全部经本机 NASM 3.02 与 iced-x86 双重核对，覆盖 xmm/ymm/zmm 三种宽度、disp8×16/32/64 正负边界、广播 `{1to8}`/`{1to16}`、VEX/EVEX 自动选择与错误路径：缺 imm8、imm8 越界、无 xmm 形式、广播 N 不符、cpu 门控、操作数个数）；test_lang_asm 2744→2822 项检查；完整套件 Debug/Release 204/204。
- **已知缺口（留给 B3）**：xmm/ymm 的 EVEX 形式仍未按 avx512vl 门控（沿用 B1.2 约定，vzx 行只登记 avx512f）；NASM 交叉核对时 xmm/ymm EVEX 形式以 `cpu avx512vl` 汇编，字节与 Tatum 一致。

### 2026-11-10：B1.2 AVX-512 移位与旋转（P8）

- **数据**：新增 21 行（`vpsllq`/`vpsrlq`/`vpsraq` 的 EVEX.NDD.W imm8 形式；`vpsllvq`/`vpsrlvq`/`vpsravq` 与 `vprolvd`/`vprorvd`/ `vprolvq`/`vprorvq` 的 EVEX.NDS 形式及 `m32bcst`/`m64bcst` 广播形式；`vprold`/`vprord`/`vprolq`/`vprorq` 的 EVEX.NDD imm8 形式），全部要求 avx512f；形式总数 1062→1083、助记符 710→722。
- **修复既有 bug**：装饰符把同个数的非 EVEX 形式全部过滤掉、且无匹配 EVEX 形式时（如 `vpsllq xmm0, xmm1{k1}, xmm2`），`expect_nops` 因 got==want 静默返回 true——语句不报错、零字节输出。现在报 `decorator is only valid on EVEX forms...` 错误。
- **测试**：24 个正例 + 6 个负例（先确认失败再实现；全部经本机 NASM 2.16+ 与 iced-x86 双重核对，覆盖 xmm/ymm/zmm 三种宽度、disp8×64 边界、广播 `{1to8}`/`{1to16}`、VEX/EVEX 自动选择与装饰符错误路径）；test_lang_asm 2721→2744 项检查；完整套件 204/204。

### 2026-11-10：D9 `insns.dat` 头部"新增指令涉及改动范围"指引

- 在 `insns.dat` 头部新增改动范围小节，按三层边界写明：①纯数据只改 `insns.dat` + 重新生成；②新类型词只改 `TYPE_WORDS` 词汇表（C 源码零改动）；③新编码种类改生成器 kind + `lang_asm.c` 发射函数；寄存器类独立于三层（只改 `regs.dat`）。
- 同步修正本文第 2/3 节的滞后表述（编码规格 6→7 类、类型词 48→56、②层改动范围按 B5 收尾、形式数 1005→1062、助记符 702→710、查找方式线性→二分）。
- 纯注释/文档改动：重新生成产物逐字节一致，`check_insn_tables.py` 通过。

### 2026-11-10：C8 第四批（标量 EVEX 与嵌入式舍入/SAE）

- **嵌入式舍入/SAE**：`{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}`/ `{sae}` 装饰符（目标操作数，Tatum 语法与 NASM 的尾部独立装饰符等价）；`Operand.rc`（1..4=RC 值、5=sae）；编码进 EVEX.b=1 与 LL 位（rn=00..rz=11，sae=00）；仅标量（l==0）形式、与广播互斥。`parse_decorators` 重构为多记号装饰符（`rn-sae` 词法上是 IDENT '-' IDENT 三个记号，按拼接文本识别）。
- **标量 EVEX 行**（10 行，L0 强制）：vaddss/vaddsd/vsubss/vsubsd/ vmulss/vmulsd/vdivss/vdivsd/vsqrtss/vsqrtsd——同签名与 VEX 行并存（A2 kind 例外），装饰符（含舍入）强制 EVEX。交叉验证发现 sd 族 EVEX 为 W1（5 行补 W 标志）。
- **测试**：新增 16 个单元用例（舍入四种模式、sae、掩码/零合并组合、内存形式；全部经 NASM/iced 核对 + 4 个错误路径），test_lang_asm 2648 → 2680 项检查；完整套件 199/199。
- **文档**：syntax-v0.1.md（SAE 装饰符、标量 EVEX 形式）；本记录归档。

### 2026-11-10：C8 第三批（广播 {1toN}、W1 修正）

- **广播 `{1toN}`**：新类型词 `m32bcst`/`m64bcst`（`F_BCST` 标志：广播词与 `{1toN}` 装饰符互为前提，普通内存不匹配广播词、装饰过的内存不匹配普通向量词）；`Operand.bcst` 记录 N；EVEX 发射增加 b 位（P2 bit4）；N × 元素字节数必须等于形式向量宽度（128/256/512 → 1to4/8/16 等），不符报错；disp8 按元素大小压缩（T4/T8 字面元组）。词法器为 `1to16` 增加整体记号扫描（1toN 以数字开头，原实现按"数字后跟标识符"直接报错）。新增 7 行（vaddps/vaddpd/ vmulps/vpaddd/vpaddq/vpandd/vpcmpeqd 的广播形式）。
- **W1 修正**：交叉验证发现批 1 的 EVEX pd/q 形式缺 W 标志（vaddpd/vsubpd/vmulpd 修正；vpaddq 的 EVEX 行整体缺失，补上）。
- **测试**：新增 18 个单元用例（广播全部经 NASM/iced 核对 + 4 个错误路径：N 不符、广播词缺装饰符、装饰符位置错误、元素不符），test_lang_asm 2612 → 2648 项检查；完整套件 199/199。
- **文档**：syntax-v0.1.md 补充 `{1toN}` 语法与广播元组规则；本记录归档。

### 2026-11-10：C8 第二批（掩码目标、转换、TFV 元组）

- **掩码目标形式**：新类型词 `k`（K_KREG 匹配类别：宽度 0 的特殊寄存器，k0..k7，不可作 ModRM.rm/vvvv）；比较/测试类指令（vpcmpeqd/vpcmpeqq/vpcmpgtd/vpcmpgtq/vptestmd/vptestmq）的 k 目的编码进 ModRM.reg、写掩码 `{kN}` 进 aaa；k 目的与 `{z}` 互斥（与 NASM 一致）。新增 8 行。
- **TFV 全向量元组**：修复批 1 的隐患——宽度共享行（vzx）固定 T64 会使 xmm/ymm 形式的 disp8 按错误元组压缩（`[rax+64]` 误编为 disp8×64）。新增 `TFV` 后缀（tuple=0xFF），发射时按形式宽度缩放（N=16<<l）；全部 vzx 行改 TFV。交叉验证含 xmm/ymm/zmm 三种宽度的 disp8 压缩。
- **转换指令**：vcvtdq2ps（等宽 TFV）、vcvtps2pd（源半宽：T32 的 512 形式 + L0/T8、L1/T16 的 128/256 形式）、vcvtpd2ps（目的半宽：L2 强制 512 的 EVEX.W1 形式 + L0/T16 的 128 形式）。新增 4 行。
- **A2 规则细化**：同签名但不同 kind 的形式允许并存（VEX 与 EVEX 的 xmm/ymm 转换形式），非 EVEX 形式必须在前——无装饰符时按顺序取前者，装饰符只允许 EVEX 使后者可达。校验器正确拦截了初次添加时的"歧义"冲突，规则随语义细化。
- **测试**：新增 23 个单元用例（字节全部经 NASM/iced 核对 + 4 个错误路径），test_lang_asm 2566 → 2612 项检查；完整套件 199/199。
- **文档**：syntax-v0.1.md 的 AVX-512 段重写（掩码目标、转换、TFV/元组规则、VEX/EVEX 自动选择语义）；本记录归档。

### 2026-11-10：C8 首批 EVEX/AVX-512

- **寄存器**：`regs.dat` 增加 zmm0..31（宽度 64）与 k0..7（宽度 0，不可作地址寄存器）；寄存器编码范围放宽到 0..31。
- **新类型词**：`vzx`/`vzx/mvzx`/`mvzx`/`zmm`/`zmm/m512`（`F_VEC_ANY` 标志：xmm/ymm/zmm 等宽族）+ 新诊断类别 `E_VEC3`。
- **EVEX 编码规格**（kind=6）：`EVEX.[NDS|NDD|W|L0|L1|L2]<pp>.
  <map>:<opc>(/r|/N|/s)[+ib][.T4|T8|T16|T32|T64]`，`InsnForm` 增加
  `tuple` 字段；EVEX 前缀发射按 NASM/Intel 权威位布局（P0 的 R3/X3/B3/R4 补码位、向量 rm 的 B4 占用 X3 槽、索引 X4 在 P1 bit2、vvvv V4 在 P2 bit3），全部期望字节经本机 NASM + iced-x86 双重核对（20 个交叉验证用例逐字节一致，含 zmm16..31 高寄存器）。
- **装饰符**：`{k1}..{k7}{z}`（`{z}` 必须与掩码同时出现，`{k0}` 拒绝）；lang 解析器允许语句内平衡的 `{..}` 分组（未闭合报错）；装饰符只允许 EVEX 形式的目标操作数，出现装饰符时 xmm/ymm 也强制 EVEX 编码。
- **disp8×N 压缩**：`mem_analyze` 增加 `disp8_scale` 参数，disp8 仅当位移为 N 的倍数且商落在有符号 8 位时选用，写入压缩值；符号引用恒用 disp32（两趟长度稳定）。
- **逐形式能力检查**：`InsnForm` 增加 `feat` 字段（生成器发射），`enc_insn_db` 在匹配成功后按形式检查扩展要求——修复了同一助记符混有 VEX/EVEX 形式时 `InsnDef.feat`（只取首形式）漏检的设计缺陷。
- **数据**：首批 17 行 AVX-512 指令（`vaddps`/`vaddpd`/`vsubps`/ `vsubpd`/`vmulps`/`vmulpd`/`vpaddd`/`vpsubd`/`vpandd`/`vpord`/ `vpxord`/`vmovdqu32`/`vmovdqu8`/`vpslld`/`vpsrld`），形式总数 1015 → 1032；`avx512f`/`avx512bw` 键在 cpus.dat 中已存在。
- **测试**：新增 26 个单元用例（编码字节全部经 NASM/iced 验证 + 错误路径），test_lang_asm 2514 → 2566 项检查；完整套件 199/199。
- **后续扩展**（本阶段未含）：EVEX 广播 `{1toN}`、嵌入式舍入/SAE（b 位）、掩码目标形式（比较类指令的 k 目的）、`avx512vl` 等更多指令与元组类型（HV/QV/T1S…）——机制均已就位，逐批加数据行即可。
- **文档**：syntax-v0.1.md（装饰符/寄存器/AVX-512 首批指令）、high-level-design.md（EVEX 形式说明）同步；本记录归档。

### 2026-11-10：C7 短立即数形式 + 值域回退 + `strict`

- **数据**：`IMM_CODES` 重编号（按值域宽窄排序，新增 `ibs`=符号扩展 imm8 短形式，值 3）；`insns.dat` 新增 10 行短形式（`$arith` 组的 `83/N+ibs` 模板 ×8、`push 6A/n+ibs`、`imul 6B/r+ibs`），形式总数 1005 → 1015。
- **匹配语义**（`insn_imm_selectable`，文档见 syntax-v0.1.md 9.6）：
  - `ibs` 短形式仅当立即数为**常量**且值域满足时匹配；含符号引用（含 `$`）一律跳过 → 宽形式恒可用，两趟长度稳定、语句大小与符号值无关；
  - `strict byte/word/dword/qword`（解析于 `parse_operand`，新增 `Operand.strict`）只匹配对应编码宽度的立即数形式，`strict` 仅允许立即数操作数；单独出现的 `strict` 标识符仍按普通符号处理。
- **语义变化**（计划内）：`add eax, 5` → `83 C0 05`（原 `81`）、`push 33` → `6A 21`（原 `68`）、`imul eax, ebx, 5` → `6B C3 05`（原 `69`）；符号立即数行为不变（恒用宽形式）。既有测试与 golden 期望（lang_basic.hex）按新语义更新并逐字节核对。
- **测试**：新增/更新 27 个单元用例（短形式选择、超值域回退、符号立即数确定性、strict 全组合与错误路径），先确认失败再实现；`tests/check_insn_tables.py` 与完整套件（199/199）保障无回归。
- **文档**：`docs/syntax-v0.1.md` 9.6 节重写立即数形式选择规则并新增 `strict` 说明；本记录同步。

### 2026-11-10：B5 类型词语义表驱动化 + B6 组宏展开

- **B5**：`gen_insn_tables.py` 的 `OPERAND_TYPES` 重构为 `TYPE_WORDS` 词汇表（每个词条带 kind/flags/reg_w/reg_code/mem_w/err_kind/ err_width/size_hint 八个语义字段），生成 `INSN_OP_DESCS` 描述符表（`InsnOpDesc`）与枚举；`lang_asm.c` 的 `match_gpr_op`/ `match_insn_op`/`op_type_is_vec`/`op_type_reg_w`/`op_type_mem_w`/ `op_type_is_mem_only` 删除，替换为描述符驱动的 `match_gpr_desc`/`match_vpath_desc`/`match_insn_op`；约 130 行的按类型词硬编码诊断链替换为 `report_match_error`（按 `err_kind`/ `err_width` 类别格式化，消息文本逐字不变——GPR 类消息按位宽显示、宽度值取自描述符）。**新增类型词 = 只改 `TYPE_WORDS` 登记 + 重新生成，`lang_asm.c` 零改动**（第 ② 层边界消除）。
- **B6**：生成器新增组宏预处理器（`expand_groups`）：`$group <名称> {<助记符>:<十六进制值>, ...}` 定义成员，`$<名称> <操作数表> <编码模板> <扩展>` 模板行按"成员 × 模板"展开，`{p}`/`{p:X}`/`{p+8}`/`{p//8}` 等单步算术替换；展开在四字段解析前完成，产物参与既有全部校验。数据文件转换 6 个指令族：`$arith`（8 大算术）、`$jcc`（含全部别名，30 成员）、`$cmovcc`、`$setcc`、`$shift4`/`$rot`、`$incdec`/`$negnot`——`insns.dat` 从 1278 行降至 1152 行，展开后仍为 702 助记符/1005 形式（与转换前逐行等价；期间 `sub`/`xor` 值写反被单元测试当场捕获并修正）。
- **测试**：`tests/check_insn_tables.py` 新增 2 个组宏拒绝用例（未知组、模板未紧跟定义）与 1 个正向用例（展开产物校验），连同 B5 的语义等价性由完整测试套件保障（199/199，含既有指令字节级断言与诊断消息回归）。
- **文档**：`tools/insns.dat` 头部新增组宏语法说明；本记录同步。

### 2026-11-10：审查发现修复 + 回归测试补强

对 2026-11-10 代码审查发现的剩余问题逐项修复，并为每个问题补上回归测试（先写测试确认失败、再修复、确认通过）：

- **RIP 相对位移**（`[rel]` + 尾随立即数/前缀）：`emit_modrm` 改为记录 `RipFix` 回填项（disp32 占位），`encode_insn` 在指令完整拼装后（含 lock/rep 前缀）统一求值并回填，
  `resolve_rip_fixes` 负责值域检查与错误定位。回归测试：`mov dword [rel b], 1`、`vpshufd xmm0,[rel f], 0`、`lock add dword [rel a], eax`（修复前分别编出 disp=4/1/1）。
- **分支松弛 `$` 求值**：`Asm` 增加 `cur_override`/`has_cur_override`，`relax_step` 对每个 `BranchRec` 按分支自身位置覆盖 `$`。回归测试：`jmp $-127`（此前被错误拒绝）与 `jmp $+5`。
- **VEX 移位立即数形式**：10 行数据 `vx,vx/mvx,imm8` 改为 `vx,vx,imm8`（Intel 无内存编码；此前 `vpslld ymm2, [rbx], 4` 编出 #UD 字节）。回归测试：内存源全部 asm_fail + 寄存器源正例 `vpslld ymm1, ymm2, 4` = `C5 F5 72 F2 04`。
- **vmovss/vmovsd 操作数模型**：三操作数 merge 改 `xmm,xmm,xmm`、两操作数 load 改 `xmm,m32|m64`（此前内存 merge 编出 #UD、寄存器 load 编出隐式 xmm0 merge）。回归测试：四种错误形式全部 asm_fail。
- **孤儿文档注释**：删除 `lang_asm.c` 中描述已删除手写编码器的注释。
- **生成器正向用例**：`tests/check_insn_tables.py` 增加 2 个正向用例（同签名值域窄在前被接受、N66 标志写入 `.no66 = 1`），防止校验过严或标志解析回归。
- **验证**：Debug/Release 零警告，完整 ctest 199/199 通过，test_lang_asm 单测 2474 项检查全部通过。

### 2026-11-10：A1–A4

- **A1 排序助记符表 + 二分查找**：`gen_insn_tables.py` 的 `generate()` 按助记符（忽略大小写）排序 `INSN_DEFS`；生成头文件中的 `insn_mn_eq` + 线性扫描替换为 `insn_mn_cmp` + 二分查找。形式顺序不变，匹配语义不变（纯性能重构，无行为测试新增）。
- **A2 形式重叠检测**：`gen_insn_tables.py` 的 `parse()` 新增同签名校验：签名与立即数后缀都相同 → 报"ambiguous"；值域窄的形式声明在后 → 报"narrower … declare narrower forms first"。`tests/check_insn_tables.py` 新增 2 个拒绝用例（先写测试、确认失败、再实现）。
- **A3 designated initializers**：`INSN_FORMS`/`INSN_DEFS` 全部改为 C99 designated initializers 输出，字段增删不再静默错位（背景：2026-11-10 修复的 `Form()` 构造参数错位事故，正是位置绑定的后果）。
- **A4 寄存器表数据化**：新增 `tools/regs.dat`（名称/宽度/编码/标志，100 个寄存器，含 high8 与 force_rex 标志），`gen_cpu_tables.py` 读取并生成 `RegDef`/`REGS[]` 到 `lang_cpu_tables.h`；`lang_asm.c` 删除手写 `RegDef`/`REGS[]`（约 60 行），保留 `ST_REGS` 与 `reg_lookup`。寄存器语义与顺序完全不变（原有 100 个寄存器逐一对应）。
- **测试基础设施**：`tests/check_insn_tables.py` 扩展为同时校验 `lang_insn_tables.h` 与 `lang_cpu_tables.h` 的重新生成一致性（临时目录执行、不修改源码树），非法数据行拒绝用例增至 7 个。
- **验证**：Debug 构建零警告，完整 ctest 199/199 通过（含新增 `insn_tables_gen` 用例）。
- **文档**：`docs/high-level-design.md` 同步更新（寄存器表来源、排序查找、生成物校验说明），并修正"SSE4.1 插入/提取仍由手写编码器处理"的过时描述（实际已由模式引擎编码）；`tools/insns.dat` 头部注释补充生成器对排序契约的校验说明。

### 2026-11-30：AVX-512 FP16 遗留非转换（TC-197 / ADR-0140）

补 10 个助记符 / 14 行数据，全部复用 `avx512fp16`：

- **比较族（2 / 2）**：`vcomish`/`vucomish` 为 `EVEX.LIG.NM.SAE.NP.M5:2F/2E/r.T2`，`xmm,xmm/m16`，元组 `T2`；`NM` 使 vvvv 保留，SDM 无写掩码，`{sae}` 是唯一的 EVEX.b 用途，因此一行覆盖两种写法。
- **归约/缩放（4 / 6）**：`vreduceph`/`vrndscaleph` 走 `NP.0F3A:56/08`，两行分别为 `vzx,vzx/mvzx,imm8`（`TFV`）与 `vzx,m16bcst,imm8`（`T2`）；`vreducesh`/`vrndscalesh` 走 `57/0A` 的 `xmm,xmm,xmm/m16,imm8`（三操作数 NDS，TC-256 / ADR-0193，`T2`）。标量 `vreduce*`/`vrndscale*` 的 vvvv 是真实源（不保留）；NASM 的「目的兼中位」简写由 ADR-0074 D3 的既有路径补齐，展开后 vvvv=目的。收 `{k}{z}`，不收 SAE。
- **复数乘法（4 / 6）**：`vfcmulcsh`/`vfmulcsh` 走 `NDS.LIG.F2/F3.MAP6:D7`，`xmm,xmm,xmm/m32`（`T4`）；`vfcmulcph`/`vfmulcph` 走 `D6`，两行 `TFV` 与 `m32bcst`（`T4`）。共轭版 pp=F2、非共轭版 pp=F3；一对 FP16 占 32 位，所以广播与标量内存都用 `T4`。两操作数简写由 ADR-0074 D3 的既有路径按 `dest,dest,src` 补齐，字节一致。
- SDM 只列 512 位的 `{sae}`/`{er}`，NASM 3.02 全部拒绝；按「可逐字节核验」口径不登记，等真实场景再开 ADR。

### 2026-11-30：HINT_NOP 保留 NOP 族（TC-198 / ADR-0141）

- 补 `hint_nop21`～`hint_nop43` 共 23 个助记符 / 69 个形式，`SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F` 三种宽度各一行，操作数写 `r16/m16`、`r32/m32`、`r64/m64`；固定 `/reg` 由编号映射，与 `rdrand` 的 `SSE.*.0F:C7/6` 三行写法同构。空能力键 `-`，xref 分类 `a`（NOP 不读写内存）。
- **生成器偏离 D4**：`gen_insn_tables.py` 原校验助记符必须 `isalnum()`，拒绝 NASM 名称里的 `_`；`src/lang_lexer.c` 的标识符规则本就允许任意位置下划线，生成物里助记符仅为字符串键，故改为「小写字母数字或 `_`」。既有行判定不变，编码器与反汇编器源码零改动。
- 红阶段 `test_lang_asm` 33 失败（11209 项）、`test_lang_disasm` 14 失败（5174 项）、矩阵 13 条不符；绿阶段 **11242 / 5262** 全绿，矩阵 835 条（811 条 `same`）；`check_insn_tables.py` 3107 形式 / 1504 助记符 / 76 键；审计两侧成功 1132、候选 146、未定 599（`--check` 复现）。Debug/Release 各 0 warning/0 error。

### 2026-11-30：XSAVE64 与 MOVRS/PREFETCH 访存小族（TC-199 / ADR-0142）

- 补 8 个助记符 / 11 个形式：XSAVE64 四条沿用 `SSE.W.NP.0F` 的固定 `/reg` 与 `xsave` 键；`prefetchit0/1`/`prefetchrst2` 落 `SSE.NP.0F:18` 的 `/7`、`/6`、`/4`；`movrs` 四宽度中 8 位用 `SSE.NP.0F38:8A/r`，其余用 `SSE.66.NP.0F38:8B/r` 等。
- 新增 `prefetchi`、`movrs` 两键（`cpus.dat` `[isa]`，父 `-`），依据 NASM 3.02 手册附录 F 的特性标记；XSAVE64 仍挂 `xsave`。访存分类 XSAVE64 `w`、三条预取 `a`、MOVRS `- r`。
- 生成器对 `/r` 描述符要求首操作数是纯寄存器类型，故 MOVRS 写 `r8,m8` 等而不是 `r8/m8`；`m8`～`m64` 让反汇编显式渲染宽度词，往返文本按此写，字节不变。
- 红阶段 `test_lang_asm` 15 失败（11269 项）、`test_lang_disasm` 13 失败（5287 项）、矩阵 12 条不符；绿阶段 **11284 / 5371** 全绿，矩阵 847 条（823 条 `same`）；`check_insn_tables.py` 3118 形式 / 1512 助记符 / 78 键；审计两侧成功 1140、候选 138、未定 599（`--check` 复现）。Debug/Release 各 0 warning/0 error。

验证：红阶段 `test_lang_asm` 21 失败（11141 项）、`test_lang_disasm` 15 失败（5055 项）；绿阶段 **11162 / 5147** 全绿；`nasm_syntax_matrix` 822 条（802 条 NASM 通过、798 条 `same`、0 条不符）；`check_insn_tables.py` 3038 形式 / 1481 助记符 / 76 键；审计两侧成功 1109、候选 169、未定 599（`--check` 复现）。Debug/Release 各 0 warning/0 error。

### 2026-12-01：NASM `{vex}` 语句前缀（TC-200 / ADR-0143）

- `{vex}` 不是新的编码种类，而是**形式选择输入**：`asm_body()` 在 NASM 方言剥掉语句头的 `{`/`vex`/`}`（大小写不敏感、重复幂等），`force_vex` 经 `encode_insn()`/`dispatch_insn()` 传到 `enc_insn_db()`；不写进 `Operand`，不进 `Asm` 全局状态，两趟组装行为一致。
- 生成器事实：`VEX.*` 描述符生成 `.kind = 0`，`EVEX.*` 生成 `.kind = 6`。强制 VEX 时先扫该助记符是否有 kind 0 形式，没有则报 `AS259`；匹配循环跳过 `kind != 0` 的行，VEX 行之间仍按 INV-04 首匹配，发射阶段与字节不变。
- 只识别 NASM 方言；`{vex}` 后接伪指令、语句前缀或单独成句报 `AS259`，默认方言仍报 `AS165`。重复 `{vex}` 幂等接受，不仿 NASM 的冗余前缀 warning（已登记偏离）。本批不新增指令数据行、能力键或类型词；指令表仍是 3118 形式 / 1512 助记符 / 78 键，审计候选仍是 138。
- 红阶段 `test_lang_asm` 6 失败（11304 项）、矩阵 `tc200-*` 4 条全不符；绿阶段 **11308** 全绿，矩阵 851 条（827 条 `same`），`diag_codes_check` 500 码 / 856 调用点。

## 2026-12-01：AVX-VNNI VEX 族（TC-201 / ADR-0144）

- 新增 16 行 `vx,vx,vx/mvx` 的 `VEX.NDS.<pp>.0F38:<op>/r` 形式，全部贴在对应助记符既有 EVEX 行**之后**：默认 `cpu all` 仍按 INV-04 命中 EVEX，`{vex}` 由 ADR-0143 过滤掉 EVEX 后取 VEX。VEX 行操作数词 `vx` 与 EVEX 行 `vzx` 签名不同，不触发生成器的同签名行序校验；16 个助记符本来就存在，故助记符仍 1512，形式 3118→**3134**。
- 新增 `avxvnni`/`avxvnniint8`/`avxvnniint16` 三键（父 `avx`），`alderlake`/`raptorlake`/`sapphirerapids`/`zen4` 追加 `avxvnni`；`xref_access.dat` 已有 16 条 `- - r`，本批不重复追加。能力键 78→**81**。
- 手册 F.1.79～F.1.81 的 32 个 xmm/ymm 形态由 `vx` + VEX.L 覆盖，不写固定宽度双行；编码器、反汇编器与诊断码零改动，反汇编靠 `insns.dat` 唯一源自动获得 VEX 解码。
- 审计模板集仍无三向量操作数模板，报告计数保持 138 候选 / 599 未定；逐字节判据由 NASM 矩阵与单测承担。红阶段 `test_lang_asm` 67/11393、`test_lang_disasm` 17/5404 失败、矩阵 `tc201-*` 32 条不符；绿阶段 **11460** / **5449**，矩阵 887 条（863 条 `same`）。

## 2026-12-01：零扩展部分向量拷贝（TC-202 / ADR-0145）

- `insns.dat` 新增四行，全部挂现有 `avx10-2`，不新增能力键/ 型号/类型词/诊断码：`vmovd xmm,xmm` 用 `EVEX.NM.F3.0F:7E/r.T4`；`vmovw xmm,xmm` 用 `EVEX.NM.F3.M5:6E/r.T2`；`vmovw xmm,r16/m16` 与 `vmovw r16/m16,xmm` 分别用 `EVEX.NM.66.M5:6E/r.T2` 与 `EVEX.NM.66.M5:7E/s.T2`。向量源用 pp=F3 与既有 EVEX(66) 的 r/m 源行区分，固定 `xmm` 决定 LL=0，`NM` 拒绝掩码/广播；默认 VEX 短形与既有行序不变。反汇编靠唯一源自动获得四行。
- `xref_access.dat` 新增 `vmovw   w r`；`vmovd` 已有 `w r` 不改。助记符 1512→**1513**，形式 3134→**3138**，键仍 81。
- 取证时原计划用 NASM 的 `r16w` 写高位 GPR，但 tatum 词法层不接受这个别名（属既有寄存器命名差异，非本批缺陷），改用 `r9w`，NASM 与 tatum 同为 `62 45 7D 08 6E F9`；已同步修正矩阵与单测用例，不扩本批范围。
- 审计重生成：两侧成功 1140→**1142**、候选 138→**136**、未定仍 599，`--check` 逐字节一致。红阶段 `test_lang_asm` 12/11490、`test_lang_disasm` 5/5458 失败、矩阵 `tc202-*` 10 条不符；绿阶段 **11502** / **5489** 全绿，矩阵 887→**900** 条（876 条 `same`、2 条既有登记 `diff`、4 条 `gap`、不符 0）。

## 2026-12-01：AVX-512 FP16 遗留非转换（第二批）（TC-203 / ADR-0146）

- 追加 20 行 / 11 个助记符，全部挂既有 `avx512fp16`，不新增能力键、型号、类型词或诊断码。这一族的 map 是 **M6**（`P0=F6`），不是同族算术的 M5；打包形式用 `TFV`，16 位元素用 `T2`/`m16bcst`。
- `vgetexpsh` 按 SDM 三操作数 NDS 登记（`EVEX.NDS.LIG.SAE.66.M6:43/r.T2`，`xmm,xmm,xmm/m16`，vvvv=op1）；旧 `vgetexpss`/`vgetexpsd` 的两操作数口径与字节不动，登记为既有已注册偏离、另案评估。
- 装饰符按 SDM 收窄：`vgetexpph`/`vgetexpsh` 收 `{sae}`（512/标量），`vscalefph`/`vscalefsh` 收 `{rn,rd,ru,rz}-sae`（`ER`）；`vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` 不收 `{sae}`——NASM 3.02 标量接受 `{sae}`，属其自身扩展，不跟随。
- `vfpclassph` 是 `NP.0F3A:66`（`vfpclassps`/`vfpclasspd` 是 66），目的为 `k`，广播行必须显式写 `L0/L1/L2` 与 `BC8/BC16/BC32`，元组 `T2`；`vfpclasssh` 是 `NP.0F3A:67`。
- `vmovsh` 三行：`NDS.LIG.F3.M5:10`（三操作数寄存器）、`LIG.F3.M5:10`（load）、`LIG.F3.M5:11/s`（store）。两操作数寄存器简写与 `vmovss` 同口径拒收；两操作数内存 load 在 NASM 语法前置端受既有简写规则限制，矩阵不登记。
- `xref_access.dat` 追加 10 条：`vgetexpph`/`vrcpph`/`vrcpsh`/ `vrsqrtph`/`vrsqrtsh` 为 `- r`；`vgetexpsh`/`vscalefph`/ `vscalefsh` 为 `- - r`；`vfpclassph`/`vfpclasssh` 为 `- r -`；`vmovsh:2` 为 `w r`。
- 助记符 1513→**1524**、形式 3138→**3158**、键仍 81、数据行 3835→**3857**（含注释）。审计重生成：两侧成功 1142、候选 136、未定 599 均不变（模板未覆盖这批形态），`--check` 逐字节一致。红阶段 `test_lang_asm` 31/11553、`test_lang_disasm` 21/5530 失败、矩阵 `tc203-*` 22 条不符；绿阶段 **11584** / **5670**，矩阵 900→**921** 条（897 条 `same`、不符 0）。
## 2026-12-01：HINT_NOP 前半段（TC-206 / ADR-0149）

- 接 ADR-0141 预留，追加 60 行 / 20 个助记符：`hint_nop1`～`7` 落 `0F18 /1`～`/7`，`hint_nop8`～`15` 落 `0F19 /0`～`/7`，`hint_nop16`～`20` 落 `0F1A /0`～`/4`；`SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F` 三宽度各一行，与 TC-198 同构。空能力键 `-`，xref 分类 `a`。
- `0F 18 /1`～`/4`、`/6`、`/7` 与既有 prefetch 六行共用编码：助记符不同，汇编匹配互不干扰；反汇编按行序，无 66 的内存形命中更早的 prefetch 行，寄存器形与 `0F18 /5` 命中本族，往返字节不变。
- `hint_nop0` 与 `hint_nop44`～`hint_nop63` 当时不在本批：前者与 `PREFETCHNTA` 共用 `0F18 /0`，后两者不在 NASM 文档 1～43 清单内；后由 TC-209 / ADR-0152 收尾。
- 红阶段 `test_lang_asm` 31/11791、`test_lang_disasm` 13/6006 失败、矩阵 `tc206-*` 31 条不符；绿阶段 **11822** / **6087** 全绿，矩阵 979→**1010** 条（986 条 `same`、不符 0）；助记符 1542→**1562**、形式 3208→**3268**；审计两侧成功 1156、候选 122、未定 599 均不变（`--check` 逐字节一致）。
## 2026-12-01：掩码 VMOVW 加载（TC-207 / ADR-0150）

- 把 `vmovw xmm,r16/m16` 的 `EVEX.NM.66.M5:6E/r.T2` 改为 `EVEX.66.M5:6E/r.T2`。生成器禁止同助记符、同操作数签名的重复形式（会判 ambiguous），所以不能让 `NM` 行与新行并存，只能单行改写。
- 掩码只落在加载方向；存储（`EVEX.NM.66.M5:7E/s.T2`）与向量-向量（`EVEX.NM.F3.M5:6E/r.T2`）保持 `NM`，NASM 3.02 对这两个方向均报 `mask not permitted`。
- 反汇编：无 aaa 渲染无装饰符，aaa≠0 渲染 `{k}`/`{k}{z}`；`{1toN}` 由 `m16` 类型词拒绝，`{z}` 无 `{k}` 由既有 EVEX 校验拒绝。
- 验证：红阶段 `test_lang_asm` 7/11833、`test_lang_disasm` 5/6096 失败、矩阵 6 条不符；绿阶段 **11840** / **6127** 全绿，矩阵 1016 条（992 条 `same`、不符 0）；形式仍 3268；审计 1156 / 122 / 599 不变（`--check` 一致）。

## 2026-12-01：x87 零操作数隐式形式（TC-208 / ADR-0151）

- 22 个助记符各加 1 条 `void FIXED.<bytes> -`：`fld`/`fst`/`fstp`、`ffree`/`fcomi`/`fcomip`/`fucomi`/`fucomip` 与 8 条 `fcmov*` 的隐含操作数是 `st(1)`；`fadd`/`fmul`/`fsub`/`fsubr`/`fdiv`/`fdivr` 的隐含操作数是 `p` 形式的 `st(1), st(0)`（`DE C1`/`DE C9`/`DE E9`/`DE E1`/`DE F9`/`DE F1`）。
- 沿用既有 `fcom void`/`faddp void` 的 `FIXED` 模式，不改编码器、匹配器、类型词与诊断码；能力键写 `-`，与全部 x87 行一致。
- `fld`/`fst`/`fstp` 因此多出 0 操作数个数，`xref_access.dat` 的三个既有键改写为 `fld:1`/`fst:1`/`fstp:1`；零操作数形式无可访存操作数，不需要新条目。
- 反汇编：`FIXED` 行以 rank 0 且同字节按行序取靠前行，22 个字节模式统一渲染零操作数文本（含 `DE C1` 的 `fadd` 而非 `faddp`）；重编字节不变，22 条 DecCase + 整段往返覆盖。
- 验证：红阶段 `test_lang_asm` 22/11862、`test_lang_disasm` 17/6260 失败、矩阵 22 条不符；绿阶段 **11884** / **6329**，矩阵 1038 条（1014 条 `same`、不符 0）；Debug/Release 各 284/284；审计两侧成功 1176、候选 102、未定 599。

## 2026-12-01：XOP 编码种类地基与 TBM/LWP（TC-210 / ADR-0153）

- 新增编码种类 `kind=11`：三字节 XOP 前缀 `8F R̄X̄B̄|map | W v̄vvv L pp`，map 取 8/9/10。生成器新增 `XOP.<flags>.<pp>.M8/M9/M10:<opc>/(/r|/N)[+ib]` 规格，`InsnForm` 不加字段；`XOP` 进 `check_insn_tables.py` 的编码首词表，头文件 kind/map/w/l 注释同步。
- 编码器新增 `emit_xop_prefix()`，`emit_vex_modrm()` 加 `xop` 参数换前缀；XOP 不额外发 REX，R/X/B 扩展仍由前缀承载。反汇编新增 `parse_xop()`：`0x8F` 后第二字节低 5 位为 8/9/10 才按 XOP 解析，失败复位游标回退 `pop r/m`（`pop` 的 ModRM.reg 恒为 0，低 5 位恒 0–7，不与 XOP 冲突）；XOP 归 VEX 索引类，`BUCKET_MAPS` 7→**11**，`render_form` 的 `case 11` 复用 `render_kind0`，第二趟「66 当宽度」跳过 11。
- 数据 22 行：TBM 9 个助记符各 `r32,r32/m32` 与 `r64,r64/m64` 两行（`XOP.NDD[.W].NP.M9:<opc>/<ext>`，目的在 vvvv、源在 rm）；`llwpcb`/`slwpcb` 各 `r32`/`r64`（`XOP[.W].NP.M9:12/0`、`/1`，纯寄存器 rm）。`xref_access.dat` 追加 9 条 `- r`；LWP 无可访存操作数不登记。
- 能力键新增 `tbm`（`CPUID 8000_0001H:ECX[21]`）与 `lwp`（bit 15），型号 `bulldozer`/`piledriver`/`steamroller`/`excavator` 追加；键 81→**83**。不建单一 `xop` 键：XOP 是编码前缀，向量族另批按 bit 11 建键。
- 验证：红阶段 `test_lang_asm` 23 条失败、`test_lang_disasm` 23 条失败、矩阵 `tc210-*` 21 条不符；绿阶段 **12032** / **6676** 全绿，矩阵 1070→**1091** 条（1067 条 `same`、不符 0）；助记符 1583→**1594**、形式 3353→**3375**、`insns.dat` 4062→**4086** 行；审计两侧成功 1176→**1187**、候选 102→**91**、未定 599，`--check` 逐字节一致；Debug/Release 各 **284/284**。22 个形式的字节与 NASM 3.02、iced-x86 1.22 三方一致。
- 已知边界（已由 TC-211 收口）：VEX 与 XOP 共用的匹配层原先未按模式拒绝 `r64`（`bits 32` 的 `blcfill rax, rbx` 被接受，NASM 拒绝；既有 VEX 形式同样如此）。TC-211 在 `dispatch_insn` 的统一入口对 `kind=0/6/11` 补 `AS185` 门控：只查 `OP_REG` 通用寄存器宽度 8，不看 `f->w`（`m64` 内存形式合法），SSE/legacy 的既有诊断不变。

## 2026-12-01：XOP 比较族（TC-213 / ADR-0155）

- 追加 8 行 / 8 个助记符，全部挂既有 `xop` 键、同一签名 `xmm,xmm,xmm/m128,imm8`：`vpcomb`/`vpcomw`/`vpcomd`/`vpcomq` 用 map 8 的 `CC`/`CD`/`CE`/`CF`，无符号版 `vpcomub`/`vpcomuw`/`vpcomud`/`vpcomuq` 用 `EC`/`ED`/`EE`/`EF`；规格统一 `XOP.NDS.NP.M8:<opc>/r+ib`（`pp=NP`、`W=0`、`L=0`）。
- 操作数角色：目的进 ModRM.reg、第二源进 vvvv（`NDS`）、第三源在 ModRM.rm，`imm8` 谓词尾随；`last = nops-1-ib = 2` 让 rm 落在第三操作数，编码器与反汇编器**零改动**。
- 省略第二源（`vpcomb xmm0, xmm2, 3` ≡ `vpcomb xmm0, xmm0, xmm2, 3`）由 ADR-0074 D3 的「`f->nops == ol->n + 1` 且 `role != 0`」自动生效，NASM 字节为 `8F E8 78 CC C2 03`；tatum 方言仍按个数拒绝。
- `xref_access.dat` 追加 8 条 `- - r -`：只有第三操作数可访存且只读。
- 该族**没有** 256 位、W=1 或 `/is4` 形式：NASM 3.02 拒绝 `vpcomb ymm0, ymm1, ymm2, 3`，iced-x86 1.22 把 `CC`–`CF`/`EC`–`EF` 全部解回 `vpcom*`。`/is4`（`vpcmov`/`vpperm`/`vpmac*`）另开卡。
- 验证：红阶段 `test_lang_asm` 14/12184、`test_lang_disasm` 11/6887 失败、矩阵 13 条 `tc213-*` 在 tatum 侧 `AS121`；绿阶段 **12198** / **6957** 全绿，矩阵 1118→**1131** 条（1107 条 `same`、不符 0）；助记符 1625→**1633**、形式 3422→**3430**、`insns.dat` 4138→**4149** 行；审计计数 1218/60/599 **不变**（试探模板集无四操作数形态，`vpcom*` 归「未定」），`--check` 内容一致；Debug/Release 各 **284/284**。8 条寄存器形与 3 条内存/简写代表字节与 NASM 3.02、iced-x86 1.22 三方一致。

## 2026-12-01：XOP /is4 四操作数族（TC-214 / ADR-0156）

- 追加 16 行 / 14 个助记符，全部挂既有 `xop` 键：`vpcmov`（`M8:A2`，`vx` 共享 128/256）与 `vpperm`（`M8:A3`，128 位）各 W0/W1 两行，12 条 `vpmac*`（`85`/`86`/`87`/`8E`/`8F`/`95`/`96`/`97`/`9E`/`9F`/`A6`/`B6`，仅 W0）。`/is4` 的第四个**寄存器**操作数编码在尾随 `imm8[7:4]`（低 4 位为 0），不是用户书写的立即数，故不能复用 `+ib`。
- 新增生成器旗标 `IS4`（仅 XOP；须与 `NDS` 同用，不得与 `NDD`/`NDS3` 混用），并给 `Form`/生成头 `InsnForm` 增加 `is4` 字段（designated initializer 加入，既有行零影响）。`IS4` 形式必须恰 4 个操作数、无 `/s`、无 `+ib`。
- **W 位是操作数顺序选择器**：W0 时 `rm` = 第三操作数、`imm8[7:4]` = 第四；W1 时相反。编码器 `emit_insn_form` 的 kind=11 路径据此算 `rm_idx`/`imm4_idx`（不再用「末尾」默认值），在 `emit_vex_modrm` 之后追加 `imm8 = code(imm4) << 4`；`imm4` 寄存器号 > 15 报 `AS187`。反汇编 `render_kind0` 在 `decode_modrm` 后读一个 `imm8`，低 4 位非 0 则不解（退 `db` 保往返），高 4 位按 W 还原到第三/第四操作数。
- 行序：`vpcmov` 先 W0（第三位可访存）、`vpperm` 先 W1（第四位可访存），两寄存器写法才与 NASM 的默认 W 位一致；`vpmac*` 的 W=1 无有效编码（iced `Code=0`、NASM 拒绝第四位内存），只写 W0。`vpcmov` 的 `L` 由 `form_ll` 从 `vx` 宽度推出，其余固定 128 位。
- `xref_access.dat`：`vpcmov`/`vpperm` 各 `- - r r`（W 变体共用一条按助记符+操作数个数索引的分录，两个源都可能成为 `rm`）；12 条 `vpmac*` 各 `- - r -`。
- 验证：红阶段新增 22 条汇编用例、12 条反汇编用例失败（数据未引入的基线），负例保持拒绝；绿阶段 `test_lang_asm` **12258**、`test_lang_disasm` **7054** 全绿，矩阵 1131→**1143** 条（1119 条 `same`、不符 0）；助记符 1633→**1647**、形式 3430→**3446**、`insns.dat` 4149→**4169** 行、键仍 84；审计 1218/60/599 **不变**（试探模板集无「四操作数 + imm4 寄存器」形态），`--check` 内容一致；Debug/Release 各 **284/284**。23 条代表形式与 NASM 3.02、iced-x86 1.22 三方一致（W0/W1 在 iced 中对应不同 `Code`）。

## 2026-12-01：XOP 向量族（TC-212 / ADR-0154）

- 追加 47 行 / 31 个助记符，全部挂新能力键 `xop`：`vfrczps`/`vfrczpd` 用 `vx,vx/mvx` 一行覆盖 xmm 与 ymm（L 由操作数宽度推出，与 VEX 族同口径），`vfrczss`/`vfrczsd` 用 `xmm,xmm/m32`、`xmm,xmm/m64`；`vphadd*` 12 条与 `vphsub*` 3 条用 `xmm,xmm/m128`，map 9 的 `C1-C3`/`C6-C7`/`CB`/`D1-D3`/`D6-D7`/`DB`/`E1-E3`。
- `vprotb/w/d/q` 各 3 行：rmv（`XOP.NDS3.NP.M9:90-93/r`，W=0）、rvm（`XOP.NDS.W.NP.M9:90-93/r`，W=1）与 imm8（`XOP.NP.M8:C0-C3/r+ib`）；`vpshab/w/d/q` 与 `vpshlb/w/d/q` 各 2 行（rmv/rvm）。`vprot`/`vpsha`/`vpshl` 的 W 位是源顺序选择位而非数据宽度；rmv 行必须排在 rvm 行前，寄存器-寄存器写法才取 W=0 并与 NASM 一致。
- `vpsha`/`vpshl` **没有立即数形式**：NASM 3.02 对 `vpshab xmm0, xmm1, 5` 报 `invalid combination`，iced-x86 1.22 把 `8F E8 78 C8..CB` 解为 `(bad)`（`CC..CF` 是 `vpcom*`）。
- 两操作数简写（`vprotb xmm0, xmm1` ≡ `vprotb xmm0, xmm0, xmm1`）由既有 ADR-0074 D3 规则自动生效，编码器与匹配器零改动；`vprotb xmm0, [rax]` 自动落到 rvm 行（W=1）。反汇编沿用 `kind=11` 的 `parse_xop`/`render_kind0`，本批**零代码改动**。
- `xref_access.dat`：两操作数族 19 条 `- r`；三操作数族 12 条 `- r r`（rmv/rvm 的内存可能落在第二或第三位，两个位置都记读）。
- 能力键新增 `xop`（`CPUID 8000_0001H:ECX[11]`），型号 `bulldozer`/`piledriver`/`steamroller`/`excavator` 追加；键 83→**84**。
- 验证：红阶段 `test_lang_asm` 46/12114、`test_lang_disasm` 19/6713 失败、矩阵 `tc212-*` 不符；绿阶段 **12160** / **6866** 全绿，矩阵 1091→**1118** 条（1094 条 `same`、不符 0）；助记符 1594→**1625**、形式 3375→**3422**、`insns.dat` 4086→**4138** 行；审计两侧成功 1187→**1218**、候选 91→**60**、未定 599，`--check` 逐字节一致；Debug/Release 各 **284/284**。80 条代表形式与 NASM 3.02、iced-x86 1.22 三方一致。

## 2026-12-01：HINT_NOP 收尾（TC-209 / ADR-0152）

- 追加 63 行 / 21 个助记符：`hint_nop0` 落 `0F18 /0`、`hint_nop44`～`47` 落 `0F1D /4`～`/7`、`hint_nop48`～`55` 落 `0F1E /0`～`/7`、`hint_nop56`～`63` 落 `0F1F /0`～`/7`；`SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F` 三宽度各一行，空能力键 `-`，xref 分类 `a`。
- 接受范围判据由「NASM 文档 1～43 清单」升格为「NASM 3.02 实际接受集 0～63」：`preinsns.pl` 生成 0～63，实测拒绝 `hint_nop64`。
- `hint_nop0` 与 `prefetchnta`（`0F18 /0`，仅 `m`、`NP`）按行序裁决：无 66 的内存形仍命中 `prefetchnta`，带 66 的内存形与全部寄存器形命中本族；`0F 1F /0` 即 SDM 的多字节 `NOP`，`nop` 仍只承载 `90`。
- 红阶段 `test_lang_asm` 42/11934、`test_lang_disasm` 17/6368 失败、矩阵 `tc209-*` 32 条不符；绿阶段 **11974** / **6483** 全绿，矩阵 1038→**1070** 条（1046 条 `same`、不符 0）；助记符 1562→**1583**、形式 3290→**3353**；审计候选 102、未定 599 均不变（`--check` 一致）。

## 2026-12-01：TBM `bextr` 立即数形式（TC-215 / ADR-0157）

- 追加 2 行，挂既有 `tbm` 键：`bextr r32,r32/m32,imm32`（`XOP.L0.NP.M10:10/r+id`）与 `bextr r64,r64/m64,imm32`（`XOP.L0.W.NP.M10:10/r+id`），紧接 BMI1 的同名两行（同助记符必须连续）；BMI1 的寄存器控制形式保持在先，首匹配与既有字节不变。第三操作数是立即数时 BMI1 行种类失配，落到 TBM 行。
- 生成器新增 XOP 尾随立即数后缀 `+id`（32 位）与类型词 `imm32`（`K_IMM`、`E_IMM`），并给 `Form`/生成头 `InsnForm` 增加 `ibw`（尾随立即数字节宽度，`+ib`/`+ib2` 为 1、`+id` 为 4）；`ib` 仍是「尾随操作数个数」，`last = nops-1-ib` 与 `+ib2` 循环不受影响。生成期校验 `+id` 仅 XOP、末位必须是 `imm32`、`imm32` 必须带 `+id`，`RM_TYPES` 排除 `imm32`。
- 编码器 `emit_trailing_imm8` 泛化为 `emit_trailing_imm`，按 `f->ibw` 发射；`+id` 走 `xop_imm32_operand()`：常量按 32 位无符号值域检查（越界 `AS023`），对象格式符号引用报 `AS199`。`insn_imm_selectable` 的 `strict` 判据改用 `f->ibw`。反汇编 `render_kind0` 按 `f->ibw` 读回（4 字节）。
- `L0` 显式写出（LZ）：编码恒 `L=0`，反汇编借 `form_l_expected()` 拒绝 `L=1`（iced-x86 1.22 同判无效）。`pp=NP`、map M10、opcode `10`、`vvvv` 保留、`ModRM.reg` = 目的、`rm` = 源。
- `xref_access.dat` 既有 `bextr - r -` 同时覆盖两族（第三操作数在 BMI1 是寄存器、在 TBM 是立即数，都不访存），**不新增行**；能力键、型号、诊断码均不变。
- 验证：红阶段 `test_lang_asm` 10/12278、`test_lang_disasm` 8/7069 失败；绿阶段 **12286** / **7115** 全绿，矩阵 1143→**1150** 条（1126 条 `same`、不符 0）；助记符 1647 **不变**、形式 3446→**3448**、`insns.dat` 4169→**4179** 行（+2 数据行、+2 注释、+5 XOP 规格块、+1 类型词）、类型词 87→**88**、键仍 84；审计 1218/60/599 **不变**（报告未列 `bextr`），`--check` 内容一致；Debug/Release 各 **284/284**。7 条代表形式与 NASM 3.02、iced-x86 1.22 三方一致（`Code=4171/4172`）。

## 2026-12-01：Intel Key Locker（TC-216 / ADR-0158）

- 追加 11 行 / 11 个助记符，全部走既有 `SSE`（`F3 0F 38`）传统编码，`lang_asm.c`/`lang_disasm.c` **零改动**：`encodekey128`/`encodekey256`（`r32,r32`，`FA`/`FB`）、`loadiwkey`（`xmm,xmm`，`DC`）、`aesenc/dec128kl`（`xmm,m384`，`DC`/`DD`）、`aesenc/dec256kl`（`xmm,m512`，`DE`/`DF`）、`aesenc/decwide128kl`（`m384`，`D8 /0`/`/1`）与 `aesenc/decwide256kl`（`m512`，`D8 /2`/`/3`）。
- 新增类型词 `m384`（`K_VPATH`、`F_MEM_ONLY | F_NOSHARE`、48 字节、`E_MEM/E_VEC_ANY/H_DWQ`）：`aes*kl` 的句柄是 384 位内存块，`aes*256kl` 复用既有 `m512`。裸内存可省略宽度前缀，显式宽度不符报 `AS235`（与 `m512` 同口径）。
- `DC` 的寄存器/内存二义由助记符分组与 `form_rm_ok` 消解：`loadiwkey` 的 `rm` 是 `xmm`（`mod=3`），`aesenc128kl` 的 `rm` 是 `m384`（必须访存）；反汇编 `render_kind1` 无需特判，`m384` 不落任何宽度关键字，输出裸 `[mem]`。
- 能力键新增 `kl`（`CPUID.07H:ECX[23]`）、`aeskle`（`CPUID.19H:EBX[0]`，父 `kl`）与 `widekl`（`CPUID.19H:EBX[2]`，父 `aeskle`）；数据行按 SDM 分级：`loadiwkey` 用 `kl`，`encodekey*`/`aes*kl` 用 `kl+aeskle`，四个 wide 形式再用 `kl+aeskle+widekl`。`CR4.KL` 是 OS 开关，不建模。型号只挂证据明确的 `tigerlake`/`alderlake`/`raptorlake`；`sapphirerapids` 待数据表逐项证据（ADR-0158 §6）。键 84→**87**。
- `xref_access.dat` 追加 8 条：四个 `aes*kl` 是 `- r`，四个 wide 是 `r`；`encodekey*` 与 `loadiwkey` 无可访存操作数，不登记。
- NASM 3.02 对这批行的显式宽度前缀完全不校验（`oword`/`dword` 都接受），且 `cpu ivybridge` 也接受、`tigerlake` 等型号名不认识；能力与宽度口径均按 SDM 自定，不跟随 NASM。
- 验证：红阶段 `test_lang_asm` 25 条 FAIL、`test_lang_disasm` 17/7149 失败；绿阶段 **12350** / **7149** 全绿，矩阵 1150→**1166** 条（1142 条 `same`、不符 0）；助记符 1647→**1658**、形式 3448→**3459**、`insns.dat` 4179→**4196** 行、类型词 88→**89**、键 84→**87**；审计两侧成功 1218→**1229**、候选 60→**49**、未定 599，`--check` 逐字节一致；Debug/Release 各 **284/284**。17 条代表形式与 NASM 3.02、iced-x86 1.22 三方一致（`Code` 4283～4293）。

## 2026-12-01：Intel AMX（TC-217 / ADR-0159）

- 追加 25 行 / 25 个助记符，覆盖 AMX-TILE、AMX-INT8、AMX-BF16、AMX-FP16、AMX-FP8、AMX-TRANSPOSE、AMX-MOVRS。全部走既有 VEX 路径：3 操作数形式用既有 `NDS3`（`ModRM.reg`=目的、`ModRM.rm`=第二源、`VEX.vvvv`=第三源），`tilestored` 用既有 `/s`；新增的只有寄存器类、类型词与两处形式旗标。
- 新寄存器类 `tmm0`–`tmm7`（宽度 0、code 0..7、新 `regs.dat` 旗标 `T`），`RegDef` 增加 `tmm` 位；类型词 `tmm`（`K_TMM=15`、`F_REG_ONLY`）。`k` 的匹配同时排除 `tmm`，避免 `kand tmm0` 被接受。
- 新类型词 `m512sib`（`K_VPATH`、`F_MEM_ONLY | F_NOSHARE | F_SIB`、`mem_w=64`）与 C 侧操作数标志 `OPF_SIB`：地址编码在 `mem_analyze` 后补 `has_sib=true`（无变址写 index=4，即步长 0），比例/位移/REX 位仍走既有逻辑。
- 生成器与形式表：VEX 规格接受 `B64` 旗标（仅长模式）与 `M5`/`M6` 映射（FP8 四条用 `C4 E5`）；新增 `R0` 形式旗标（`ModRM` 固定 `mod=11`、`rm=0`，`reg`=op0，无操作数时为 0）。`tilerelease` 实测 `C4 E2 78 49 C0` 含固定 ModRM `C0`，故写作 `/n.R0`；`tilezero` 写作 `/r.R0`（`tilezero tmm7` = `F8`）。生成头 `InsnForm` 增加 `r0` 字段，VEX `b64` 复用既有 `b64` 字段。
- 反汇编：`parse_vex` 放行 map 5/6；`tmm` 渲染为 `tmm%d`（cls=11，code>7 拒绝）；`render_kind0` 增加 `b64` 模式校验与 `R0` 分支（读并校验 `mod=11`、`rm=0`，无操作数时要求 `reg=0`）。
- 能力键新增 7 个：`amx-tile`（根）、`amx-int8`/`amx-bf16`/`amx-fp16`/`amx-fp8`/`amx-transpose`/`amx-movrs`（父级 `amx-tile`）；型号只把前三者挂到 `sapphirerapids`。`xref_access.dat` 追加 24 条（`tilerelease` 无操作数不登记）。
- 验证：红阶段 `test_lang_asm` 36 项失败、`test_lang_disasm` 30 条 DecCase 全失败；绿阶段 **12438** / **7397** 全绿，矩阵 1166→**1197** 条（1173 条逐字节相同、与 EXPECT 不符 0）；助记符 1658→**1683**、形式 3459→**3484**、`insns.dat` 4196→**4237** 行、类型词 89→**91**、键 87→**94**、寄存器 204→**212**；审计两侧成功 1229→**1231**、候选 49→**47**、未定 599，`--check` 逐字节一致；Debug/Release 各 **284/284**。30 条 DecCase 与 NASM 3.02 逐字节一致。

## 2026-12-01：Intel AMX-COMPLEX 与 AMX-TF32（TC-218 / ADR-0160）

- 追加 3 行 / 3 个助记符：`tcmmimfp16ps`/`tcmmrlfp16ps`（AMX-COMPLEX，`VEX.B64.NDS3.L0.66/NP.0F38:6C`）与 `tmmultf32ps`（AMX-TF32，`VEX.B64.NDS3.L0.66.0F38:48`）。编码器、反汇编与生成器零改动：复用 ADR-0159 的 `tmm`、`NDS3`、`B64` 与 VEX map 2（`0F38:48` 未被占用，`0F38:6C` 仅 `ttdpbf16ps` 的 F3）。
- 能力键新增 `amx-complex`、`amx-tf32`（父级 `amx-tile`，`[isa]` 94→**96**），不挂任何型号；`sapphirerapids` 仍只具 `amx-tile`/`amx-int8`/`amx-bf16`，因此拒绝这三条。
- 更正 ADR-0159 的事实前提：本机 NASM 3.02 能汇编这三条，`ndisasm -b 64` 也能原样解回。NASM 对 `tmmultf32ps`（以及既有 `tdpbf8ps`、`ttransposed`）缺 `LONG` 元数据，`bits 16`/`bits 32` 误接受；本仓按 SDM 用 `B64` 拒绝，记 BUG-045。
- 验证：红阶段 `test_lang_asm` 8 项失败、`test_lang_disasm` 3 条 DecCase 失败；绿阶段 **12466** / **7415** 全绿，矩阵 1197→**1203** 条（1179 条逐字节相同、与 EXPECT 不符 0）；助记符 1683→**1686**、形式 3484→**3487**、`insns.dat` 4237→**4241** 行、类型词 91 不变、键 94→**96**、寄存器 212 不变；审计候选 47、两侧成功 1231、未定 599 均不变（试探模板不含 `tmm` 操作数，三条归「未定」），`--check` 逐字节一致。

## 2026-12-01：Intel AMX-AVX512（TC-219 / ADR-0161）

- 追加 12 行 / 6 个助记符：`tcvtrowd2ps`/`tcvtrowps2bf16h/l`/`tcvtrowps2phh/phl`/`tilemovrow`，每个含 `zmm,tmm,r32`（GPR 在 `EVEX.vvvv`）与 `zmm,tmm,imm8`（`vvvv` 保留）。`zmm` 在 `ModRM.reg`、`tmm` 在 `ModRM.rm`；全部 `B64.NM`，`P2=48`（LL=2、`V'=1`、aaa=0）。
- 首次在 EVEX 上使用 `B64`、GPR `vvvv` 与 tmm `rm`：生成器放行 EVEX 的 `B64`；`emit_evex_modrm` 放行 `RegDef.tmm`（code≤7）；EVEX `vvvv` 检查放行 `reg_is_gpr()`；反汇编 `render_reg` 的 GPR 分支拒绝 code>15。
- pp 编码为 `00=NP/01=66/10=F3/11=F2`；实测 `rowd`/`bf16l` 为 F3，`bf16h`/`phl-imm` 为 F2，`phh` 为 NP，`phl-reg`/`tilemovrow` 为 66。初稿曾把 F2/F3 写反，红阶段字节比对发现后已订正。
- 能力键 `amx-avx512`（父级 `amx-tile,avx512f`，键 96→**97**），不挂型号；`sapphirerapids` 仍拒绝。
- 无内存操作数，不新增 xref 条目。NASM 对 `AMXAVX512` 缺 `LONG` 元数据，`bits 16/32` 误接受，本仓按 SDM 用 `B64` 拒绝，记 BUG-046。
- 验证：红阶段 `test_lang_asm` 19 项失败（17 条正例 + 2 条能力负例）、`test_lang_disasm` 12 条 DecCase 失败；绿阶段 **12520** / **7487** 全绿，矩阵 1203→**1219** 条（1195 条逐字节相同、与 EXPECT 不符 0）；助记符 1686→**1692**、形式 3487→**3499**、`insns.dat` 4241→**4256** 行、类型词 91 不变、键 96→**97**、寄存器 212 不变；审计候选 47、两侧成功 1231、未定 599 不变（试探模板不含 `zmm`+`tmm`），`--check` 逐字节一致。

## 2026-12-01：SHA512 / SM3 / SM4（TC-225 / ADR-0165）

- 追加 8 行 / 8 个助记符，全部走既有 VEX 路径，编码器、反汇编与生成器零改动：`vsha512msg1`（`ymm,xmm`，`VEX.F2.0F38:CC`）、`vsha512msg2`（`ymm,ymm`，`CD`）、`vsha512rnds2`（`ymm,ymm,xmm`，`VEX.NDS.F2.0F38:CB`）、`vsm3msg1`/`vsm3msg2`（`xmm,xmm,xmm`，`NP`/`66`，`DA`）、`vsm3rnds2`（加 imm8，`VEX.NDS.66.0F3A:DE`）、`vsm4key4`（`vx,vx,vx/mvx`，`F3`）、`vsm4rnds4`（同形，`F2`）。
- 宽度取向：SHA512 目的恒为 ymm 且源宽度混合，`vx` 的等宽约束无法表达，改用固定宽度类型词 `ymm`/`xmm`，VEX.L 由第一操作数推出；SM3 只有 128 位，同样写固定 `xmm` 以免误收 ymm；SM4 用 `vx` 共享宽度，一行覆盖 xmm/ymm 与同宽内存。
- pp 实测为 SHA512=`F2`、SM3 msg1=`NP` / msg2 与 rnds2=`66`、SM4 key4=`F3` / rnds4=`F2`；初稿曾把 SHA512 写成 `66`，红阶段字节比对与 iced-x86 解码均报 `(bad)`，已订正。
- 能力键新增 `sha512`/`sm3`/`sm4`（父级 `avx`，`[isa]` 97→**100**），不挂任何型号；`xref_access.dat` 只追加 SM4 两条（`- r r`），SHA512/SM3 无内存源。
- NASM 3.02 的两处宽松行为不跟随：`vsm4key4 zmm` 被它编成 EVEX（SDM 无此形态），`vsm3rnds2 ..., 0x100` 被截成 `00`；本仓分别报宽度与值域错误。
- 验证：红阶段 8 个助记符全部 `AS121`；绿阶段 `test_lang_asm` 12610→**12674**、`test_lang_disasm` 7583→**7679**，矩阵新增 `tc225-*` 16 条全 `same`；助记符 1692→**1700**、形式 3503→**3511**、`insns.dat` 4260→**4272** 行、类型词 91 不变、键 97→**100**；审计候选 44→**43**、两侧成功 1234→**1235**、未定 599，`--check` 一致。

## 2026-12-01：Intel RAO-INT（TC-226 / ADR-0166）

- 追加 4 个助记符 / 8 个形式，全部走既有 SSE 路径、C 代码零改动：`aadd`/`aand`/`aor`/`axor` 共用操作码 `0F 38 FC`，pp 依次 `NP`/`66`/`F2`/`F3`；每个助记符 `m32,r32` 与 `m64,r64` 两行，编码规格用存储形式 `/s`（ModRM.reg=源、rm=目的），64 位行的 REX.W 由 `SSE.W` 显式给出。
- 目的用 `m32`/`m64`（仅内存），源用 `r32`/`r64`；内存宽度前缀可省略、由源操作数推出，因此 `aadd [rax], eax` 是合法的 32 位形态（与 NASM/iced 一致），但寄存器不能作目的、也没有 16 位形式。
- 模式口径：NASM 3.02 在 `bits 32`/`bits 16` 拒绝（元数据含 `LONG`），而 LLVM 的 `i686` MC 测试与 iced 的 16/32/64 位解码都接受；本仓按「编码无模式限制」处理，不新增 SSE 的 `B64`。
- 能力键新增 `rao-int`（父级 `i686`、`ortho`、`min_bits 32`，`[isa]` 100→**101**），不挂任何型号；`xref_access.dat` 追加四条 `x r`（目的先读后写）。
- 验证：红阶段 4 个助记符全部 `AS121`；绿阶段 `test_lang_asm` 12674→**12710**、`test_lang_disasm` 7679→**7751**，矩阵新增 `tc226-*` 12 条全 `same`；助记符 1700→**1704**、形式 3511→**3519**、`insns.dat` 4272→**4284** 行、类型词 91 不变、键 100→**101**；审计候选 43→**39**、两侧成功 1235→**1239**、未定 599，`--check` 一致。

## 2026-12-01：NASM 别名与 movsxd r32（TC-227 / ADR-0167）

- 数据层只追加 1 行：`movsxd gpr32,rm32 GPR.B64.NONE:63/r`，即 SDM 的 `MOVSXD r32, r/m32`（无 `REX.W`、仅长模式）；与 `arpl` 的 `N64` 互补，`bits 32` 的 `63 /r` 仍解为 `arpl`。
- 别名层在 `lang_asm.c` 新增 6 项静态表：4 个宽度固定别名（`movsxb`/`movsxw`/`movzxb`/`movzxw`）在匹配前把源操作数的 `width` 补成 1/2（内存源等价写 `byte`/`word`），寄存器源校验同宽；2 个纯改名别名（`salx`→`shlx`、`vbcstnebf16ps`→`vbcstnebf162ps`）只换助记符后走既有数据表。两者都只在源码层接受，反汇编仍输出基础助记符，`lang_is_mnemonic()` 同步识别。
- 不登记 SDM 未定义的 `MOVSX/MOVZX r16, r/m16`：`movsx ax, bx`（`66 0F BF`）虽被 NASM 与 iced 接受，但 Intel SDM 没有该形式；`movsxw ax, *`/`movzxw ax, *` 因此报 `AS105`，审计里这两条 16 位目标留作候选。
- 判责：`bswap ax` 被 NASM 编成 `86 C4`（`xchg al, ah`）、`jmpe ax` 编成 `66 0F 00 F0`（`0F 00 /6` 未分配，iced 解 `(bad)`），记入 `docs/external-tools/nasm-bugs.md` BUG-048，本仓维持拒绝。
- 验证：红阶段 6 个别名 `AS121`、`movsxd eax` `AS105`；绿阶段 `test_lang_asm` 12710→**12771**、`test_lang_disasm` 7751→**7763**，矩阵新增 `tc227-*` 15 条全 `same`；助记符 1704 不变、形式 3519→**3520**、`insns.dat` 4284→**4287** 行、类型词 91 不变、键 101 不变；审计候选 39→**34**、两侧成功 1239→**1244**、未定 599，`--check` 一致。
## 2026-12-01：未来 ISA 三条 MSR 与位反转（TC-229 / ADR-0169）

- 数据层追加 3 行：`urdmsr r64,r64 SSE.F2.0F38:F8/s`（首操作数在 ModRM.rm）与 `uwrmsr r64,r64 SSE.F3.0F38:F8/r`（首操作数在 ModRM.reg）挂现有 `x86-64` 键，两者方向相反、只差 F2/F3；`vbitrev vzx,vzx/mvzx EVEX.NP.M6:81/r.TFV` 挂新键 `avx512bmm`。编码器、反汇编器、词法层零改动。
- 新增能力键 `avx512bmm`（手册 F.1.115；`CPUID.(EAX=7,ECX=1):EAX[6]`）双父级 `avx512f,avx512vl`：`vbitrev` 的 `vzx` 三档含 xmm/ymm，只挂 `avx512f` 会在 `cpu avx512bmm` 下报「requires AVX-512VL」（与 `avx10-1` 同构）。键必须写在 `[isa]` 末尾（`rao-int` 之后、`[cpu]` 之前），插入到中间会重排后续所有掩码位、放大生成物 diff。不挂任何现有 CPU 型号。
- `vbitrev` 的 disp8 实测按 TFV 缩放（xmm/ymm/zmm 的 `[rax+128]` 分别是 disp8 `08`/`04`/`02`），`{k}{z}` 由 EVEX.aaa/z 承载，不加 `NM`；`xref_access.dat` 记 `w r`。
- `URDMSR reg64,imm32` 与 `UWRMSR imm32,reg64` 是 VEX 编码且立即数在前的方向，本仓形式模型不能表达，审计模板也未覆盖，留白不补。
- 验证：红阶段 12 项汇编失败、矩阵 `tc229-*` 11 条不符；绿阶段 `test_lang_asm` 12815→**12848**、`test_lang_disasm` 7763→**7816**，矩阵 1296→**1307**（1283 `same`、不符 0）；助记符 1704→**1707**、形式 3520→**3523**、键 101→**102**；审计候选 23→20、两侧成功 1255→1258，未定 599，`--check` 一致。

## 2026-12-02：APX EVEX map4 四条（TC-230 / ADR-0170）

- 首批只做 `push2`/`push2p`/`pop2`/`pop2p` 的 R0–R15 形式：`EVEX.LIG.NDD.B1.[W.]NP.M4:FF/6`（push）与 `8F/0`（pop），W 位区分 p 后缀，新增 `apx` 键（`x86-64` 父级，不挂型号）追加 `[isa]` 末尾。生成器 `MAP`/`ENC_EVEX_RE` 放行 `M4`；`parse_evex()` 不再拒绝 `mm==4`，`BUCKET_MAPS=11` 已覆盖 map4，无需扩容。
- `NDD`（role=2）对应实测字段归属：vvvv=首操作数，ModRM.rm=次操作数；固定 `/6`/`/0` 不能写 `/r`。**两个实现期新增标志**：`B1` 使 EVEX.b 恒为 1（NASM 实测 P2=`18`，非广播/舍入），在 `InsnForm` 增加 `evexb` 字段并让反汇编不渲染 `{sae}`；`LIG` 避免 GPR 操作数被推导成 LL=0 而误报需 AVX-512VL。仅 B1 行输出新字段，生成表 diff 保持很小。
- `pushp`/`popp` 的 REX2 `D5 <payload> <opc>` 路径与 EGPR R16–R31 另批；冒号别名（`pop2 rax:rbx` 与逗号字节不同）与显式 `{evex}`/`{rex2}` 留白。
- 验证：红阶段 8 项汇编失败、6 项反汇编失败、矩阵 `tc230-*` 6 条不符；绿阶段 `test_lang_asm` 12848→**12881**、`test_lang_disasm` 7816→**7865**，矩阵 1307→**1313**（1289 `same`、不符 0）；助记符 1707→**1711**、形式 3523→**3527**、键 102→**103**、`insns.dat` 4292→**4300** 行；审计 1258/20/599→**1262/16/599**，`--check` 一致。

## 2026-12-02：APX REX2 两条（TC-231 / ADR-0171）

- 新增**第十二种编码种类** `kind=12`（`REX2.<base>/r`），对应 `D5 <payload> <base|reg3>`：payload 的 bit3 是 W（恒 1）、bit0 是 reg 的 bit3，操作码低 3 位是 reg 的 bit2:0。`pushp`/`popp` 各一行（`opc` 存基操作码 `50`/`58`），挂现有 `apx` 键、单 `r64` 操作数，不加能力键也不改 `InsnForm` 字段。
- 生成器新增 `ENC_REX2_RE` 与 kind=12 的校验；编码器 `emit_rex2_form()` 只在 64 位模式发射并检查 `code < 16`（EGPR 批次未开，不能静默截断）。反汇编 `parse_rex2()` 严格只收 payload `08`/`09`，把 `c->opc` 归一成**基操作码**再查桶；因 `50`/`58` 与传统 push/pop 重叠，索引 `BUCKET_CLASSES` 由 4 扩到 5，kind=12 独占 class 4，`render_kind12()` 用 `render_reg()` 渲染 r64，不经过 ModRM。
- 取证（`temp/probe_rex2.py`）：`pushp rax`=`d5 08 50`、`pushp r8`=`d5 09 50`、`popp r15`=`d5 09 5f`；`pushp r16`=`d5 18 50` 说明 payload bit4 是 reg[4]，本批按 ADR-0171 D4 拒绝（`db`），留给 EGPR 批次。NASM 的双操作数 `pushp rax,rbx` 实为 `push2p` 改名，不在审计模板内，登记为已知偏离。
- 验证：红阶段 8 项汇编失败、6 项反汇编失败、矩阵 `tc231-*` 6 条不符；绿阶段 `test_lang_asm` 12881→**12911**、`test_lang_disasm` 7865→**7923**，矩阵 1313→**1319**（1295 `same`、不符 0）；助记符 1711→**1713**、形式 3527→**3529**、键 103 不变、`insns.dat` 4300→**4302** 行；审计 1262/16/599→**1264/14/599**，`--check` 一致；Debug/Release 各 **284/284**、0 warning。

## 2026-12-02：APX EGPR R16–R31（TC-232 / ADR-0172）

- 只加数据行与扩展位，不加助记符/形式/能力键：`tools/regs.dat` 新增 `r16`–`r31` 十六行（宽度 8、编码 16–31、第 5 列 `apx`），生成表 `REGS[]` 由 212 增到 **228** 个寄存器。为让「无标志但带 cpu 列」可写，`gen_cpu_tables.py` 接受 `-` 作无标志占位（与 `xref_access.dat` 同口径）。不登记 `r16d`/`r16w`/`r16b`：NASM 在本族拒收，且 `regs.dat` 是全局名字表，加进去会打开其它指令的非预期编码路径。
- EVEX map4 的扩展位落点与向量形式不同（NASM 3.02 实测）：vvvv 的 bit4 仍由 P2 bit3（V'，补码）承载；`ModRM.rm` 的 bit4 落 **P0 bit3**（B4，**非补码**：`r16`/`r31` 为 1、`rax` 为 0），该映射下 X3（bit6）恒置 1。`emit_evex_prefix()` 的 P0 掩码按 `map == 4` 取 `0xF8`，其它映射仍 `0xF0`（bit3 恒 0，字节不变）；`parse_evex()` 反向只对 map4 放行 bit3 并据此还原 rm 的 bit4。
- REX2 放开高位：payload 公式加 `(code >> 4) << 4`，即 `08/09`（R0–15）与 `18/19`（R16–31）；反汇编 `parse_rex2()` 接受这两种并还原 `reg = (opc & 7) | ((payload & 1) << 3) | (payload & 0x10)`。
- 反汇编只在 APX 上下文放行 GPR `code > 15`：新增 `render_reg_apx()`（`kind=12` 与 `map == 4` 的 GPR 路径各一处），`render_reg()` 的 0..15 口径与所有既有调用点不变——否则普通解码会把非法字节解成 `r16`–`r31`，破坏「解码结果能重编」。
- 内存寻址仍不支持（ADR-0172 §6）：`emit_modrm()` 只发 `code & 7`，EGPR 作基址/变址会静默编成错误地址，因此在 `dispatch_insn()` 统一入口拦下并报新诊断 `AS264`（只针对宽度 1/2/4/8 的通用寄存器，VSIB 的向量变址可达 31 不受影响）。
- 验证：红阶段 11 条矩阵不符、23 项汇编与 8 项反汇编失败；绿阶段 `test_lang_asm` 12911→**12949**、`test_lang_disasm` 7923→**8023**，矩阵 1319→**1330**（1306 `same`、不符 0）；
  助记符 1713 / 形式 3529 不变、`insns.dat` 仍 4300 行、键仍 103，诊断码 504→**505**（覆盖 882/882）；审计 1264/14/599 与 `--check` 均不变（模板只用 R0–R15）；Debug/Release 各 **284/284**、0 warning。

## 2026-12-02：movsx / movzx 的 r16 目的形式（TC-233 / ADR-0173）

- 只加两行数据：`movsx gpr16,rm16 GPR.0F:BF/r i386`
  与 `movzx gpr16,rm16 GPR.0F:B7/r i386`，
  各自紧贴同助记符的 `gpr16,rm8` 之后，
  保持「同助记符形式相邻」的生成器约束。形式 3529→**3531**、
  助记符 1713 不变、能力键 103 不变、
  `insns.dat` 4302→**4307** 行（含两段注释）。
  编码器路径零改动：
  16 位目的走既有 66 前缀逻辑（`movsx ax, bl` 早已验证可用）。
- 删掉 `src/lang_asm.c` 宽度别名分支里的一段硬编码拒绝，
  其注释断言「SDM 没有 r16,r/m16 形式」
  **不成立**——SDM Vol.2B 的 MOVSX/MOVZX
  条目明确列出 `0F BF /r MOVSX r16, r/m16`
  与 `0F B7 /r MOVZX r16, r/m16`，
  NASM 手册附录 F 与实际字节三方一致。保留它会与数据表自相矛盾（表里有形式、
  汇编器却拒），也让 `movsxw`/`movzxw` 两个别名继续误报。
- 反汇编不改匹配器：新行在第一趟就以 `width_ok(2)` 命中。
  此前 `66 0F BF C3` 在第一趟无行可命中，
  落到第二趟「把 66 当纯前缀」匹配 `gpr32,rm16`，
  输出 `movsx eax, bx`，
  重编得 `0F BF C3`——**往返断裂**；
  补行后同一字节解成 `movsx ax, bx`，
  往返恢复。这是本批顺带修掉的缺陷，单列了往返用例。
- 同批翻转两条依据同一错误前提的旧断言：
  `movzx ax, ax`（原判「目标宽度必须大于源」）
  与 `movsxw ax, bx`/`movzxw ax, bx`（原判「SDM 无该形式」）。
  NASM 对 `movzx ax, ax` 编 `66 0F B7 C0`，
  写法无意义但编码合法，与「同宽扩展」没有任何判据冲突。
- 裸内存仍要求显式宽度词：
  `movsx ax, [rbx]` 报 `AS119`（目的 16 位下 rm8 与 rm16 都可能，
  必须指定），与 NASM 的 `invalid operand sizes` 同口径；
  不做「按目的宽度推源宽度」的推断。
- 验证：红阶段 8 项汇编失败、16 项反汇编失败（含两条往返断裂）、9 条矩阵不符；
  绿阶段 `test_lang_asm` 12949→**12981**、
  `test_lang_disasm` 8023→**8090**，
  矩阵 1330→**1340**（1316 `same`、1320 条 NASM 通过、
  不符 0）；审计 1264/14/599→**1268/10/599** 且 `--check` 一致；
  诊断调用点 882→**881**（删掉一处 `AS105` 调用点，覆盖率仍 100%）、
  码仍 505；Debug/Release 各 **284/284**、0 warning。

## 2026-12-02：APX 整数 `add` 的 EVEX 形式与 `{evex}`/`{nf}`（TC-235 / ADR-0174）

- 生成器侧撤 `B1`、改由 role 推导 `EVEX.b`：
  `evexb=1` 只在 `kind == EVEX && role == NDD && map == M4` 成立。
  此前写 `role == NDD` 就置 1 会误伤 AVX-512 的 NDD
  组形式（`vprold`/`vpslld` 等 25 条，它们的 b 必须为 0），
  限定 map4 后 `evexb = 1` 只剩 `push2`/`push2p`/`pop2`/`pop2p` 四条。
- 新增两个行标志与两个 `InsnForm` 字段：
  `NFOK`（本形式允许 `EVEX.aaa` bit2）、
  `SEL`（只能由显式装饰符选中，隐式匹配跳过）。
  `SEL` 解决的是「同助记符、同操作数签名、只能靠行序分流」
  的隐患：APX 行按生成器要求在传统行之后，正常情况下隐式匹配会先命中传统行，
  但只要传统行因模式门控、CPU 门控或操作数（如 EGPR）落空，
  匹配就会继续往后走、**静默发出 APX 字节**。
  加 `SEL` 后这 8 行只在带 `{evex}`/`{nf}` 时才参与匹配，
  行序不再承担语义（INV-04 的安全边界也随之明确）。
- `add` 从 `$group arith` 拆出：
  组宏按「成员 × 模板」交错展开，
  无法让某成员的 EVEX 行紧贴该成员的传统行——插在组前报
  `forms of 'add' must be consecutive`，
  插在组后报 `EVEX form ... must follow the non-EVEX form`。
  拆组后 11 行传统形式改为按模板逐行显式书写（与模板逐行同构），
  EVEX 8 行紧随其后。
  代价是 `add` 之后的形式下标整体后移（生成物 diff 约 2100 行，语义可比）。
- 宽度**逐档写**：
  `gprW`/`gprmW` 在 EVEX 路径不通（后者反汇编解不出寄存器宽度），
  `rm64` 对显式 `qword` 报 `AS120`，
  最终装载用 `r64/m64`、存储用 `m64`，两种方向都接受显式宽度词。
  8 行 = 4 装载（`02`/`03`，
  `66` 与 W 区分宽度）+ 4 存储（`00`/`01` + `/s`）。
- 反汇编只在 map4 上按 `aaa` bit2 解释 NF：
  AVX-512 的 `aaa` 是完整三位掩码，
  一把抓会让 `{k7}` 的字节（`62 B2 FD 47 C7 34 38`）
  退化成 5 字节 `db`。`nomask` 判定与掩码渲染同步改为 `nf ? 3 : 7`。
  渲染规则：`nf` → `{nf} `；
  否则 map4 且非 `evexb` 且操作数 ≤ 2 → `{evex} `（不带就无法往返，重编会落回传统行）。
- 新增诊断 `AS265`（`{nf}` 落在不写标志的形式上）
  与 `AS266`（`{evex}` 落在无 EVEX 形式的助记符上）；
  `{evex}`/`{nf}` 两种方言都收（反汇编输出必须能被默认方言重编），
  `{vex}` 仍限 NASM。
  装饰符支持两种位置（语句头与紧邻助记符之后），
  后者通过切片前移实现，不再报 `AS122`。
- 验证：`test_lang_asm` 12991→**13026**、
  `test_lang_disasm` 8099→**8140**，矩阵 1343→**1355**（1324 `same`、
  不符 0）；形式 3531→**3539**、助记符 1713 / 键 103 不变；
  诊断码 505→**507**（覆盖 883/883）；审计 1268/10/599 与 `--check` 一致；
  Debug/Release 各 **284/284**、0 warning。

## 2026-12-02：APX 三操作数 ND 与 `NOOPT`（TC-236 / ADR-0175）

- role 扩到 6 个值：`4 = NDD3`（`vvvv=op0`、
  `reg=op1`、`rm=op2`）与 `5 = NDM`（`vvvv=op0`、
  `rm=op1`、`reg=op2`）。编码器与反汇编各有一份索引推导，
  本批统一成「按 role 取」：`rm_idx` 对 role 3/5 前移一格，
  `reg_idx` 对 4 取 1、对 5 取末位，
  `vvvv_idx` 对 2/4/5 取 `op0`。
  `reg_field` 随之由 `ops[0]` 改为 `ops[reg_idx]`——这是本批唯一「一行改动波及所有
  VEX/EVEX 形式」的地方，回归靠矩阵的 1340 条 NASM 通过用例兜住。
- `EVEX.b` 的 ND 判据从 `role == NDD` 扩成
  `role in (NDD, NDD3, NDM)`（仍限 `map == M4`）。
  反汇编侧的 `bcst` 必须同步排除 ND：
  `add rax, [rbx], rcx`（`62 f4 fc 18 01 0b`）
  的 `b=1` 且 `rm` 是内存，按广播判会要求 `m64` 带 BC 标记，
  整条退成 5 字节 `db`。`rnd` 早已排除 `f->evexb`，`bcst` 这次补上。
- 新行标志 `NOOPT`（负向）：
  APX 三操作数形式**不参与** NASM 的可省略操作数规则（ADR-0074 D3）。
  那条规则按「存在 `nops == n + 1` 且 `role != 0` 的形式」
  触发，且在匹配**之前**改写操作数列表——不加 `NOOPT`，
  `add rax, rbx` 会被补成 `add rax, rax, rbx`，
  静默发出 `62 f4 fc 18 03 c3` 而 NASM 给 `48 01 d8`。
  行序与 `SEL` 都救不了（前者不参与，后者语义是「只由装饰符选中」）。
- 漏标兜底的边界：方案原写「`role != 0` + 三操作数 + `op0` 是 GPR」，
  实测会误伤 BMI2——`bzhi`/`sarx`/`shlx` 正是这个形状，
  且**合法依赖**可省略规则（`shlx rax, rbx` ≡ `shlx rax, rax, rbx`）。
  兜底改为「`kind == EVEX && map == M4 && role != 0 && 操作数 ≥ 3`」，只覆盖
  APX。
- `xref_access.dat` 要按操作数个数拆档：
  `add` 同时有 2/3 操作数形式时报
  `'add' has 2 operand counts; write 'add:<n>'`，
  改成 `add:2  x r` 与 `add:3  x r r`。访存分类表是生成器的硬输入，加形式前先想清楚这一位。
- 验证：形式 3539→**3547**；`test_lang_asm` 13071、
  `test_lang_disasm` 8219；矩阵 1370（1335 `same`、
  不符 0）；Debug/Release 各 284/284、
  0 warning；审计 1268/10/599 与 `--check` 一致。

## 2026-12-02：APX REX2 与 EGPR 自动选择（TC-239 / ADR-0177）

- REX2 **不新增形式**：它是同一传统形式的 REX 前缀替换（`D5 payload`，
  `payload = M0 R4 X4 B4 W R3 X3 B3`），
  `0x66` 仍在 `D5` 之前。因此 `add` 的 8/16/32/64 位、
  寄存器/内存/累加器/`ibs`/`iz` 择优全部自动复用既有行序，
  形式数 3561、助记符 1713、能力键 103 均不变。
- `InsnForm` 加 `r2ok` 字段，GPR 规格新增 `R2OK` 旗标；
  本批只给 `add` 的 11 条传统行打标。匹配阶段两条规则：
  `{rex2}` 只允许 `r2ok` 形式；出现 EGPR（GPR `code >= 16`）
  时跳过「非 EVEX、非 kind 12、非 `r2ok`」的形式。
  后者让 `add rax, r16` 落到 REX2（`D5 48 01 C0`），
  也让 `mov rax, r16` / `push r16` 从静默编成 `r8` 改为报 `AS269`。
- 编码器在 `emit_gpr_form()` 里按 `enc_rex2 || 有 EGPR` 分支：
  `build_rex()` 只用于 W/high-byte 判定，
  实际发 `D5` + payload；
  high-byte 寄存器一律 `AS166`（REX2 同样夺走 ah/bh/ch/dh），
  REX2 只允许 64 位模式（`AS270`），显式 `{rex2}` 还要求 `cpu apx`。
- 反汇编 `parse_rex2()` 从「固定 payload + 操作码 50–5F」
  扩成通用 REX2（本批只收 `M0=0`）：合成 `c->rex`（低 4 位同 REX）
  与 `ext4_r/ext4_x`（R4/B4），
  沿用既有 `decode_modrm()`/宽度/渲染路径；
  通用 REX2 走 class 0 传统桶，
  `payload` 形状属于 `pushp`/`popp` 时才走 class 4。
  候选只放行 `r2ok` 形式；`kind4` 的 REX2 文本恒带 `{rex2} `（即使操作数全是 r0–r15），
  内存操作数带 B4/X4（EGPR 基址/变址）直接退 `db`。
- 新增诊断 `AS267`（`{rex2}` 无同操作数个数的 REX2 形式）、
  `AS268`（与 `{evex}`/`{nf}` 冲突）、`AS269`（EGPR 无 REX2 形式）、
  `AS270`（非 64 位模式）；诊断码 507→**511**，覆盖率 892/892。
- 取证时发现 ADR-0175 §6 把 `add rax, r16`
  的目标字节写成 `D5 18 03 C0`（`03/r` 读方向），
  而 tatum 的 `add rax, rbx` 既有首选是 `01/s`（`48 01 D8`），
  NASM 3.02 也编 `D5 48 01 C0`。按 ADR-0002（行序即语义）
  与 ADR-0054（字节以 NASM 为准），本批采用 `D5 48 01 C0`，
  旧 ADR 冻结不改，差异在 ADR-0177 §2 登记。
- 验证：`test_lang_asm` 13026→**13211**、
  `test_lang_disasm` 8140→**8436**；矩阵 1355→**1419**（1368 `same`、
  1383 条 NASM 通过、不符 0）；Debug/Release 各 **284/284**、
  0 warning；审计 1268/10/599 与 `--check` 一致（模板不含 EGPR/REX2）。

## 2026-12-02：APX arith 其余成员的 EVEX 与 REX2 扩面（TC-240 / ADR-0178）

- `$group arith` 拆成 `arithnf`（`or`/`and`/`sub`/`xor`，
  EVEX 行带 `NFOK`）与 `arithcc`（`adc`/`sbb`，
  不带）两个组，各 11 条传统 + 30 条 EVEX 模板；
  `cmp` 的 11 条传统行显式书写、不新增 EVEX。
  组宏按「成员 × 模板」交错展开，所以同一助记符的形式仍连续；
  两组与 `cmp` 的成员不重叠，`INSN_DEFS` 的二分查找前提不变。
- 模板里的 opcode 用 `{p}`/`{p+1}`/`{p+2}`/`{p+3}`，
  立即数组号必须写 `{p//8:X}`（`or`=/1、`adc`=/2、
  `sbb`=/3、`and`=/4、`sub`=/5、`xor`=/6、
  `cmp`=/7）；照搬 `add` 的 `/0` 会在生成期通过、只在逐字节对拍时暴露。
- `xref_access.dat` 里 `or`/`and`/`sub`/`xor`/`adc`/`sbb` 同时出现 2/3 操作数形式，按 TC-236 的先例拆成 `adc:2  x r` 与 `adc:3  x r r`；`cmp` 仍只有 2 操作数。
- `R2OK` 从 `add` 扩到七条 arith 的 11 条传统行（共 77 行），编码器与反汇编的 REX2 路径零改动，`cmp {rex2}` 因此可用。
- 验证：形式 3561→**3741**，助记符 1713 / 能力键 103 不变；`test_lang_asm` 13211→**13307**、`test_lang_disasm` 8436→**8641**；矩阵 1419→**1470**（1410 `same`、1427 条 NASM 通过、与 EXPECT 不符 0）；iced 276 例 0 mismatch；Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：APX 一元与移位的 EVEX 形式（TC-241 / ADR-0179）

- `$incdec` 追加 4 条 EVEX 模板（`FE`/`FF` 的 `/p`，`NFOK`+`SEL`）；
  `$negnot` 拆成显式 `neg`（`NFOK`）与 `not`（无 `NFOK`）各 2 条传统 + 4 条 EVEX；
  `$shift4` 与 `$rot` 各追加 12 条 EVEX 模板，`sal` 按同形追加 12 行。
- 移位 12 个形状 = 三档计数 × 四宽度：`cl`（`D2`/`D3`）、
  隐式 1（`D0`/`D1` + `n1`）、imm8（`C0`/`C1` + `ibu`）；
  `D0/D1` 行排在 `C0/C1` 前，保证 `shl {evex} rax, 1` 选更短的隐式 1。
- **rm 在前、`cl` 在后**：既有 EVEX 路径假设「末位操作数是 rm」。本批在三处补同一口径——生成器校验的 `rm_idx` 跳过末尾 `cl`；`emit_evex` 用 `rm_last` 定位 ModRM.rm；
  EVEX 解码同样用 `rm_last`，渲染仍覆盖 `cl`。`n1` 在编码侧不写字节，解码侧不读字节、直接输出 `1`（与 legacy `roles_of` 一致）。
- EVEX 编码规格补 `+ibu`/`+n1` 后缀（此前只有 `+ibs`/`+iz`），与 ADR-0176 的 `+ibs`/`+iz` 同分支校验；`+n1` 的 `ib` 仍为 1（参与 rm 定位），字节数由 `imm == IMM_N1` 归零。
- 验证：形式 3741→**3853**，助记符 1713 / 能力键 103 不变；
  `test_lang_asm` 13307→**13423**、`test_lang_disasm` 8641→**8861**；
  矩阵 1470→**1524**（1455 `same`、1479 条 NASM 通过、与 EXPECT 不符 0，
  含 3 条 `diff` 与 4 条 `gap`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：APX `mov`/`jmp`/`call` 的 REX2 扩面（TC-242 / ADR-0180）

- `mov` 的 12 条传统 GPR 行与 `jmp rm64`/`call rm64` 加 `R2OK`；
  形式 3853 / 助记符 1713 / 能力键 103 不变，
  `r2ok` 置 1 的形式 88→**102**（ADR-0180 原写 77→91，漏计了 `add` 的 11 行；以生成表实测为准）。
- 编码器只在 elf64 的 `mov r64, sym` movabs 特例里新增判断：
  `{rex2}` 或 EGPR 时把 `48 B8` 换成 `D5 <08|B3|B4> B8`，
  8 字节字段与 `R_X86_64_64` 重定位不变；通用 GPR 路径零改动。
- 反汇编补三处：`/o` 操作码寄存器的 bit4 取 payload.B4；
  `imm_len` 增加 `idz` → 4；`idz` 只在 REX2 且 W=0、无 `0x66` 时成立，
  立即数按无符号打印（`D5 10 B8 FF FF FF FF` → `{rex2} mov r16, 0xffffffff`），
  保证重编落回同一条 `idz` 行。非 REX2 的 `B8` 仍由 `gpr32,imm` 先命中，
  `REX.W B8` 仍走 `io`，既有字节不受影响。
- 留白：EGPR 内存基址（`AS264`）、`mov` 的段寄存器行、
  `{rex2} jmp rel`（`AS105`）、传统 `push`/`pop` 的 REX2；
  `M0=1` 的 `D5` 字节先被传统 `aad`（`D5 /n+ib`）接走，属既有行为。
- 验证：`test_lang_asm` 13423→**13505**、`test_lang_disasm` 8861→**9090**、
  `test_lang_obj` 702→**713**；矩阵 1524→**1558**（1488 `same`、
  1513 条 NASM 通过、与 EXPECT 不符 0，含 3 条 `gap`）；iced 全绿；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：传统 `push`/`pop` 的 REX2 扩面（TC-243 / ADR-0181）

- `push`/`pop` 的 8 条传统行（gpr16、gpr64、m16、
  m64）加 `R2OK`；形式 3853 / 助记符 1713 / 能力键 103 不变，
  `r2ok` 置 1 的形式 102→**110**。
- 纯数据行：编码器与反汇编零改动。通用 REX2 分支按 D64/D16 发 W=0，
  `/o` 的操作码低 3 位与 payload.B3/B4 已由 TC-242 就绪；
  反汇编仍走 class 0 的 `f->r2ok` 门禁。传统 `push`/`pop`（W=0）
  与 `pushp`/`popp`（W=1，kind=12）以 payload bit3 分界。
- 留白：`push`/`pop` 立即数（`{rex2} push 1` = `D5 00 6A 01`，
  本仓 `AS105`）、段寄存器 `FIXED` 行、EGPR 内存基址（`AS264`）。
- 验证：`test_lang_asm` 13505→**13555**、`test_lang_disasm` 9090→**9214**；
  矩阵 1558→**1578**（1507 `same`、1533 条 NASM 通过、
  与 EXPECT 不符 0，含既有 `gap` 与 `diff`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：REX2 的 M0=1 0F 映射与同族扩面（TC-244 / ADR-0182）

- `test`/`imul`/`mul`/`div`/`idiv` 的 16 条传统行与
  `mov cr/dr` 的 4 条 gpr64 行加 `R2OK`；
  形式 3853 / 助记符 1713 / 能力键 103 不变，`r2ok` 置 1 的形式 110→**130**。
- 生成器：删除「`R2OK` 只允许 map0」
  的防御校验（ADR-0177 时代因反汇编未实现 M0=1 而加），允许 `NONE` 与 `0F` 两种映射。
- 编码器零改动：通用 REX2 分支按 `f->map != 0` 发 payload bit7 并跳过 `0x0F`，
  `/o`、`/N`、`/r`、`/s` 与立即数形状全部复用。
- 反汇编 `parse_rex2()` 接受 M0=1（`c->map = 1`）；`D5 88 AF C3` → `{rex2} imul rax, rbx`、
  `D5 80 22 C0` → `{rex2} mov cr0, rax`，其余 `r2ok` 门禁与 `{rex2}` 渲染不变。
- `test` 的 `A8`/`A9` 累加器行不标 `R2OK`：REX2 走 `F6/0`/`F7/0`，
  与 NASM 3.02 一致；非 REX2 的 `48 A9 …` 字节不变。
- 留白与偏离：EGPR 内存基址（`AS264`）；2 操作数 `imul` 立即数的 `69/iz`
  与 NASM `6B/ibs` 差异登记 `diff`（既有择短，ADR-0182 D7）。
- 验证：`test_lang_asm` 13600→**13625**、`test_lang_disasm` 9265→**9416**；
  矩阵 1578→**1607**（1534 `same`、1562 条 NASM 通过、
  与 EXPECT 不符 0，含既有 `gap`/`diff`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：传统一元与移位的 REX2 扩面（TC-245 / ADR-0183）

- `inc`/`dec`/`neg`/`not` 的 8 条与
  `shl`/`shr`/`sar`/`sal`/`rol`/`ror`/`rcl`/`rcr` 的 48 条传统 GPR 行加 `R2OK`；
  形式 3853 / 助记符 1713 / 能力键 103 不变，`r2ok` 置 1 的形式 130→**186**。
- 编码器零改动：这三族的操作码都在 map0、`/X` 组号 < 8，通用 REX2 分支按 `width` 发 W、按寄存器号发 B3/B4，`0x66` 仍在 `D5` 之前；隐式 1 的 `D0`/`D1` 择优与 `ibu` 立即数路径全部复用。
- 反汇编零改动：`parse_rex2()` 的 map0 路径直接解码，
  `D5 08 FF C0` → `{rex2} inc rax`、
  `D5 18 D1 E0` → `{rex2} shl r16, 1`、`D5 08 D1 50 08` →
  `{rex2} rcl qword [rax+0x8], 1`；`sal` 与 `shl` 同编码，按行序渲染成 `shl`。
- `inc`/`dec` 的 `40+r` 短形式是 `N64`，未标；长模式 `inc ax` 走
  `FF /0`（`66 D5 00 FF C0`）。
- 留白与偏离：EGPR 内存基址（`AS264`）；`shld`/`shrd`、`bt` 族另批。
- 验证：`test_lang_asm` 13625→**13723**、`test_lang_disasm` 9416→**9732**；
  矩阵 1607→**1654**（1576 `same`、1606 条 NASM 通过、
  与 EXPECT 不符 0，含既有 `gap`/`diff`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：EGPR 内存基址/变址与 push 立即数（TC-246 / ADR-0184）

- `push imm` 的 `GPR.NONE:6A/n+ibs` 与 `GPR.NONE:68/n+iz` 两行加 `R2OK`；
  形式 3853 / 助记符 1713 / 能力键 103 不变，
  `r2ok` 置 1 的形式 186→**188**。W 由既有宽度推导自然为 0（`ibs` 行宽度 0、
  `iz` 行 `imm_target_width()` 在 bits 64 得 4）。
- 编码器删掉入口的 `AS264` 拦截，改为对内存基址/变址的 EGPR 调 `reg_cpu_allows()`（能力缺口复用 `AS085`）；匹配阶段新增「内存 EGPR 只放行 kind 4 且 `r2ok`」
  过滤——EVEX/VEX 的内存基址只有 3 位，不能静默截断。未命中时内存 EGPR 报 `AS264`（形式无 B4/X4），寄存器 EGPR 仍报 `AS269`。
- `emit_gpr_form()` 的 EGPR 检测扩到内存基址/变址；
  payload 按 `code & 8` / `code & 16` 分别发 B3/X3 与
  B4/X4（不能用只表示 `code >= 8` 的 `me.rex_b`/`rex_x`，
  否则 r16–r23 会把 B3 误置 1）。`[reg*s]` 地址压缩与基址低 3 位=5 的 disp8 强制原样复用。
- 反汇编 `parse_rex2()` 把 payload bit4/bit5 记为 `mem_base4`/`mem_index4`；`decode_modrm()` 在 SIB/无 SIB 基址与变址上补这两位，
  变址低 3 位=4 时按 X4 判定为 EGPR 变址；`render_mem()` 在 REX2 上下文用 `render_reg_apx()`。`mod=00 rm=101 + B4` 与 SIB base=101 + B4 直接拒解，避免丢掉无法重编的位。
- 留白与偏离：`lea`、`shld`/`shrd`、`bt` 族的 EGPR 内存形式；
  `push`/`pop` 段寄存器与 32 位 EGPR 地址（`0x67`）另批。
- 验证：`test_lang_asm` 13723→**13785**、`test_lang_disasm` 9732→**9946**；
  矩阵 1654→**1685**（1611 `same`、1636 条 NASM 通过、
  与 EXPECT 不符 0，含既有 `gap`/`diff`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

## 2026-12-02：`lea` 与 `shld`/`shrd`/`bt` 族的 REX2 扩面（TC-247 / ADR-0185）

- `lea gprW,memg` 一行、`bt`/`bts`/`btr`/`btc`
  的 `/s` 与 `0F BA/4..7+ib` 共 8 行、
  `shld`/`shrd` 的 `/s` 与 `+ib` 共 4 行加 `R2OK`；
  `R2OK` 形式数 188→**201**，形式 3853 / 助记符 1713 / 能力键 103 均不变。
- 纯数据行：四族都是 `kind == 4` 的传统 GPR 形式，编码器与反汇编零改动。`/s` 的 reg/rm 两侧、`BA/4..7` 的 imm8、
  `shld`/`shrd` 的 `cl` 与 imm 都在既有发射与渲染路径里；EGPR 的 bit4 进 payload 的 R4/B4/X4，低 3 位仍在 ModRM/SIB。
- 反汇编候选过滤只要求 `f->r2ok`，因此 `D5 8D`、
  以及 `D5 0F A3/AB/B3/BB/BA/A4/A5/AC/AD` 现在解成带 `{rex2}` 的可重编文本；
  `lea` 的 `memg` 宽度共享照旧渲染成 `qword`。
- 留白与偏离：`push`/`pop` 段寄存器、`bt` 族的 APX EVEX/NF 形状、
  32 位 EGPR 地址（`0x67`）与 `{rex2}` + `{vex}`/`{evex}` 组合另批。
- 验证：`test_lang_asm` 13785→**13851**、`test_lang_disasm` 9946→**10214**；
  矩阵 1685→**1709**（1634 `same`、1658 条 NASM 通过、与 EXPECT 不符 0，
  含既有 `gap`/`diff`）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；`check_insn_tables.py` 通过。

## 2026-12-02：段寄存器 push/pop 的 REX2（TC-248 / ADR-0186）

- `push fs`/`push gs`/`pop fs`/`pop gs` 四行的编码规格改为
  `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`；
  `R2OK` 形式数 201→**205**，形式 3853 / 助记符 1713 / 能力键 103 均不变。
- `R2OK` 从 GPR 旗标扩展为 FIXED 前缀旗标：`ENC_FIXED_RE` 前缀组加入 `R2OK`，
  并要求固定字节以操作码开头（不能是 `0x66`/`F2`/`F3` 或 REX `0x40-0x4F`），
  否则 payload 的 M0 与「跳过 0F」会错位。
- 汇编器 `kind == 2` 路径发 `D5 <payload>`：
  `fix[0] == 0x0F` 时 payload 为 `0x80` 并跳过该字节，否则 `0x00`；`66`（若有）仍在 `D5` 之前。
- 反汇编 `render_kind2()` 允许合成 REX，
  按 `fixed_split()` 的 map 校验 payload 为 `0x80`/`0x00`，
  文本前补 `{rex2} `；`D5 88 A0`（W=1）仍退 `db`。
- 留白与偏离：es/cs/ss/ds 不加 `R2OK`（长模式与 NASM 均拒绝）；`bt` 族 APX EVEX/NF、
  32 位 EGPR 地址与 `{rex2}` + `{vex}`/`{evex}` 组合另批。
- 验证：`test_lang_asm` 13851→**13871**、`test_lang_disasm` 10214→**10257**；
  矩阵 1709→**1715**（1639 `same`、1663 条 NASM 通过、
  与 EXPECT 不符 0）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；`check_insn_tables.py` 通过。

### TC-249 / ADR-0187：32 位 EGPR 地址（`r16d`–`r31d` 与 `0x67`）

- 背景：此前 `regs.dat` 只注册 `r16`–`r31`，注释称「NASM 拒收 r16d」；
  NASM 3.02 实测接受 `r16d`–`r31d` 作通用寄存器与 32 位地址寄存器。
- 数据：`regs.dat` 新增 16 行（宽度 4、编码 16–31、cpu `apx`），
  重生成 `lang_cpu_tables.h`（228→**244** 条寄存器）；注释口径同步改写。
- 汇编器零改动：地址尺寸由基址/变址宽度决定（ADR-0023），4 字节寄存器令 `0x67` 发在 `D5` 之前；
  `R2OK` 与 payload 的 B4/X4 复用既有路径。`mov eax, [r16d]` = `67 D5 10 8B 00`、
  `mov eax, [r16d*4]` = `67 D5 20 8B 04 85 00000000`、
  `mov r16d, eax` = `D5 10 89 C0`。
- 反汇编：`render_reg_apx()` 放行 `width == 4`（`r<code>d`），
  寄存器操作数与 32 位地址共用；`mod=00 rm=101` 上的 B4 仍拒解。
- 文本变化：`B8+rd id`（W=0）现在先命中 `gpr32` 形式，
  `D5 10 B8 FF FF FF FF` 由 `{rex2} mov r16, 0xffffffff`
  改为 `{rex2} mov r16d, -0x1`（与 `mov eax, -0x1` 同口径，
  字节往返不变）；ADR-0180 D3 的 idz 渲染口径由本批取代。
- 留白：`bt` 族 APX EVEX/NF、`r16w`/`r16b` 名字、`{rex2}` + `{vex}`/
  `{evex}` 组合。
- 验证：`test_lang_asm` 13871→**13923**、`test_lang_disasm` 10257→**10348**；
  矩阵 1715→**1726**（1672 条 NASM 通过、1648 逐字节相同、
  与 EXPECT 不符 0）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；`check_insn_tables.py` 通过。

### TC-250 / ADR-0188：8/16 位 EGPR 名字（`r16w`–`r31w`、`r16b`–`r31b`）

- 背景：ADR-0187 D4 把 `r16w`/`r16b` 留白；
  NASM 3.02 接受这两个宽度名字，本仓此前把 `mov r16w, ax` 报成 `AS105`，
  反汇编 `66 D5 10 89 C0` 在第二趟丢弃
  `66` 后解成 `mov r16d, eax`（往返丢字节）。
- 数据：`regs.dat` 新增 32 行（16 个宽度 2、16 个宽度 1，编码 16–31、
  cpu `apx`），重生成 `lang_cpu_tables.h`（244→**276** 条寄存器）。
- 汇编器零改动：16 位由 `want_size_prefix()` 发 `0x66`（在 `D5` 之前），
  8 位无额外前缀；payload 只在 `width == 8` 置 W，
  二者恒 W=0；`AS166`（高 8 位与 REX2 互斥）
  照旧。`mov r16w, ax` = `66 D5 10 89 C0`、
  `mov r16b, al` = `D5 10 88 C0`、
  `push r16w` = `66 D5 10 50`。
- 反汇编：`render_reg_apx()` 放行
  `width == 2` / `1`（`r<code>w` /`r<code>b`）；
  这一步同时修掉「第二趟丢 `66`」的潜在往返缺陷。
- 留白：`{rex2}` + `{vex}`/`{evex}` 组合已由 TC-253 /
  ADR-0190 定为冲突诊断（`AS268`）；`xchg` 等未标 `R2OK` 的行继续拒收。
  `bt` 族没有 EVEX/NF 形状，见 TC-251 / ADR-0189。
- 验证：`test_lang_asm` 13923→**14007**、`test_lang_disasm` 10348→**10595**；
  矩阵 1726→**1752**（1693 条 NASM 通过、1668 逐字节相同、
  与 EXPECT 不符 0）；iced 276 例 0 mismatch；
  Debug/Release 各 **284/284**、0 warning；`check_insn_tables.py` 通过。

### TC-251 / ADR-0189：`bt` 族没有 EVEX/NF 形状（关闭留白）

- 背景：ADR-0183 D5、ADR-0185 D5、
  ADR-0187 D4 与 status 曾把「`bt` 族的 APX EVEX/NF 形状」
  列为留白/未开工，但一直没有字节依据。
- 取证：Intel APX 规范 **355828-007US Rev 7.0**
  §3.1.5「List of EVEX-Promoted Intel APX Instructions」
  是完整清单；表的 `ICLASS` 列没有 `BT`/`BTS`/`BTR`/`BTC`，
  全文对这四个词与 `0F A3`/`AB`/`B3`/`BB` 的检索均 0 命中。
  NASM 3.02 同样拒绝 `{evex} bt`。
- 结论：`bt` 族没有 EVEX/NF 形状；
  APX 支持只有 REX2（ADR-0185）。本仓不改源码/数据/生成物，
  `{evex}`/`{nf}` 继续由 `AS266` 拒绝。
- 测试：`test_lang_asm` 新增 5 条 `AS266` 负例与 1 条 REX2 回归；
  矩阵新增 `tc251-*` 5 条（全部 `nasm_err`）。
- 验证：`test_lang_asm` 14007→**14019**；
  矩阵 1752→**1757**（两侧拒绝一致）；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-253 / ADR-0190：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 冲突诊断收口

- 背景：ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、
  ADR-0188 D4 把「`{rex2}` 与 `{vex}`/`{evex}` 组合」
  列为留白。此前判定分散在 `enc_insn_db()`，
  同一类冲突按写法落到 `AS259`（缺 VEX 形式）或 `AS267`（缺 REX2 形式），
  `AS268` 文案也只提 `{evex}`/`{nf}`。
- 取证：NASM 3.02 对六种写法（两种顺序、有无对应形式、助记符前后）
  全部报 `instruction has conflicting prefixes`；
  改动前本仓分别为 `AS259`×3、`AS267`×1、`AS268`×2。
- 结论：冲突是装饰符之间的关系，不依赖助记符有没有某种形式。
  判定前移到 `encode_insn()` 的 `parse_operands()` 之后、
  分派之前——此时语句头与助记符后的 `{rex2}` 都已记录，
  且覆盖数据库/手写/字符串指令全部路径；
  `{nf}` 已置 `enc_evex`，只看 `enc_evex`。
  `enc_insn_db()` 的旧 `AS268` 分支删除。
- 文案：`AS268` 改为
  `'{rex2}' cannot be combined with '{vex}','{evex}' or '{nf}'`；
  `diag_codes.def` 描述同步，`diagnostics.md` 重新生成。
- 测试：`test_lang_asm` 14019→**14029**（5 条组合负例）；
  矩阵 1757→**1767**→本批 **1773**，新增 `tc253-*` 6 条全部 `nasm_err`。
- 验证：完整矩阵 1773 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-254 / ADR-0191：`vcmpeq_oq*` 的 k 目标形式（关闭接受缺口）

- 背景：ADR-0118 D3 把 `eq_oq` 整族排除在谓词别名表外，
  因为它的 VEX 形式被 NASM 3.02 拒绝；
  但 NASM 接受 k 目标（EVEX）形式，
  形成 `ps`/`pd`/`ss`/`sd` 4 个名字的已知接受缺口。
- 取证：NASM 3.02 `-f bin` 对五种 k 目标写法给出
  `62 F1 7C 08 C2 C900`（ps/xmm）、
  `62 F1 7C 28 C2 C9 00`（ps/ymm）、
  `62 F1 FD 48 C2 D100`（pd/zmm）、`62 F1 7E 08 C2 C9 00`（ss）、
  `62 F1 FF 08 C2 D9 00`（sd）；VEX 三操作数与两种错误操作数个数均被拒。
- 结论：`eq_oq` 入谓词表并标 `CMP_TOK_KONLY`，
  `InsnAlias` 增加 `k_only`；
  分派处要求恰为 3 个操作数且第 1 个是掩码寄存器（判据同 `OPK_KREG`），
  否则沿用 `AS121`，VEX 形式继续拒收。
  编码复用基础 `vcmpps` 的 EVEX 形式，不改 `insns.dat`、生成表与既有字节。
- 测试：`test_lang_asm` 14029→**14038**（5 条 k 目标正例、
  1 条 VEX 目的负例与 `lang_is_mnemonic` 断言）；
  矩阵 1773→**1779**（新增 `tc254-*` 6 条，
  k 目标 `same`、VEX 目的 `nasm_err`）。
- 验证：完整矩阵 1779 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-255 / ADR-0192：标量 `vgetexpss`/`vgetexpsd` 改为三操作数 NDS

- 背景：TC-048 把两条按两操作数（vvvv 保留）登记；
  ADR-0146 复核 `vgetexpsh` 时发现 SDM/NASM 都是三操作数，
  但旧两条留作另案。本批用 iced-x86 回读确认旧字节
  `62 F2 7D 08 43 C1` 解成
  `vgetexpss xmm0, xmm0, xmm1`：
  vvvv=0 是真实源寄存器，不是「无第三操作数」，旧口径会静默算错源。
- 数据：两行改为 `xmm,xmm,xmm/m32` 与 `xmm,xmm,xmm/m64`，
  编码规格 `EVEX.NDS.LIG.SAE.NOOPT.66.0F38:43/r.T4`
  与 `EVEX.NDS.LIG.W.SAE.NOOPT.66.0F38:43/r.T8`；
  能力键、元组、SAE 不变。
  `NOOPT` 关闭 NASM
  方言的省略中位展开（NASM 对这两条拒收两操作数）。
- xref：两条 `- r` 改 `- - r`（第 2 个操作数是 vvvv 寄存器源）。
- 反汇编：随唯一源自动变三操作数；
  旧字节仍可解码并往返。
- 测试：`test_lang_asm` 14038→**14044**（4 条三操作数正例 + 2 条两操作数负例）；
  `test_lang_disasm` 10595→**10644**（4 条解码 + 1 条旧字节渲染，
  另加整段往返）；矩阵 1779→**1785**，
  新增 `tc255-*` 6 条（4 条 `same`、2 条 `nasm_err`）。
- 验证：完整矩阵 1785 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-256 / ADR-0193：标量 `vreduce*`/`vrndscale*` 改三操作数 NDS

- 背景：六条标量归约/舍入（`vreducess/sd`、
  `vrndscaless/sd`、`vreducesh`、
  `vrndscalesh`）沿 TC-048/TC-197 的两操作数口径登记，
  vvvv 固定为 0；SDM/NASM 都是三操作数 NDS。
  `--syntax nasm` 的「目的兼中位」简写按目的填 vvvv，
  旧行只有目的恰为 `xmm0` 时碰巧相同。
  另发现 `vgetmantss/sd/sh` 与 `vgetexpsh` 已正确写成 NDS，
  但没标 `NOOPT`，会把 NASM 拒绝的简写静默补成目的源。
- 数据：六条归约/舍入改为 `xmm,xmm,xmm/m32|m64|m16,imm8` 并加 `NDS`；
  `vgetmantss/sd/sh` 与 `vgetexpsh` 加 `NOOPT`。
  能力键、元组、pp、W 不变。
- xref：六条 `- r -` 改 `- - r -`（第 2 个操作数是 vvvv 寄存器源）。
- 反汇编：随唯一源自动变四操作数；旧字节（vvvv=0）
  重解为 `xmm0` 源并可往返。
- 测试：`test_lang_asm` 14044→**14052**；`test_lang_disasm`
  10644→**10711**；矩阵 1785→**1800**，新增 `tc256-*` 15 条
  （11 条 `same`、4 条 `nasm_err`）。
- 验证：完整矩阵 1800 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-257 / ADR-0194：VPCLMULQDQ 的 EVEX 128/256 位

- 背景：`vpclmulqdq` 的 EVEX 行写死 `zmm`，
  只覆盖 512 位；SDM/NASM 的 EVEX 形式覆盖 128/256/512，
  128/256 需要 `AVX512VL`。
  同族 VAES 早已用一条 `vzx` EVEX 行覆盖三种宽度，VPCLMULQDQ 的建模与之不一致。
- 数据：EVEX 行由 `zmm,zmm,zmm/m512,imm8` 改为 `vzx,vzx,vzx/mvzx,imm8`，
  编码规格 `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`
  与能力键 `vpclmulqdq+avx512f` 不变。
- 行序：VEX 行保持在前，默认 xmm/ymm 首匹配 VEX；
  `{evex}` 装饰符限定 EVEX 行。
  128/256 的 `avx512vl` 由 `lang_asm.c`
  的 EVEX 宽度检查自动追加，不写进能力键。
- 反汇编：128/256 位可解码，但文本与 VEX 相同、
  重编按默认落回 VEX，
  属 `design-disassembler.md` §8 的文本表达力边界；
  测试用 `no_rt` 只验解码，zmm 照常往返。
- 测试：`test_lang_asm` 14052→**14060**；`test_lang_disasm`
  10711→**10726**；矩阵 1800→**1806**，新增 `tc257-*` 6 条（全 `same`）。
- 验证：完整矩阵 1806 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-259 / ADR-0196：APX 条件族 `ccmp`/`ctest` 的 map4 SCC

- 背景：`ccmp<cc>`/`ctest<cc>` 是 APX 的条件比较/测试，
  编码在 EVEX map4；
  `crosscheck` 曾误记为 map7（map7 实为 MSR 立即数族）。
- 数据：`insns.dat` 追加 23 行基础助记符 `ccmp`/`ctest`，
  覆盖 `gprm8,gpr8`（`38/s`、`84/s`）、
  16/32/64 位 `39/s`、`85/s`、`3A/r`、`3B/r`，
  以及 `83 /7+ibs`、`80 /7+ib`、`81 /7+iz`、
  `F6 /0+ib`、`F7 /0+iz`；条件后缀不在数据行，由别名表映射为 SCC。
- 标志与类型词：`gen_insn_tables.py` 新增 `SCC` 标志（仅 map4、
  与 `NFOK`/role 标志/`L1`/`L2` 互斥、
  `pp` 仅 0/1）；`InsnForm` 增加 `scc` 字段；
  `TYPE_WORDS` 末尾追加共享宽度的 `gprm16/32/64`。
- 编码：`{dfv=...}` 或首个 `0..15` 常量被摘为语句级 `enc_dfv`，
  不进入操作数表；`emit_evex_modrm()` 在 SCC
  形式下发 `P1 = W|0x04|(dfv<<3)|pp`、
  `P2 = scc & 0x0F`，其余 EVEX 装饰符位保持为 0。
  非法 DFV/错位/缺失/越界分别报 `AS271`–`AS274`。
- 已知边界：EGPR 只支持寄存器形式；
  `[r16]`/`[r31]` 等内存基址/变址仍按既有 APX EVEX 限制报 `AS264`，
  本批不扩展；`ctest /1` 立即数形式 XED 未定义，
  汇编不生成、反汇编保持 `db`。
- 测试：`test_lang_asm` 14060→**14202**；
  `test_lang_disasm` 10771→**11073**；矩阵 1806→**1835**，
  新增 `tc259-*` 29 条（18 条 `same`、1 条 `gap:AS271`、10 条 `nasm_err`）；
  新增 Golden `golden_apx_ccmp` 与 `golden_apx_ccmp_listing`。
- 验证：完整矩阵 1835 条、与 EXPECT 不符 0；
  Debug/Release 全量 CTest 与文档门禁见交接记录。

### TC-280 / ADR-0197：AMD FMA4 无数字名（VEX `/is4` 四操作数）

- 背景：`vfmaddps` 等 20 个无数字名不是 FMA3 别名，而是 AMD FMA4：
  VEX map 0F3A、pp=66、四操作数，第 4 个寄存器在尾随 `is4` 字节（`imm8[7:4]`，
  低 4 位为 0）。三操作数写法 `dst, src2, src3`
  是 `src1=dst` 的糖衣（NDD，`vvvv=dst`）。
- 生成器：`IS4` 从仅 XOP 放开到 VEX，
  允许与 `NDS` 或 `NDD` 组合；校验 3/4 操作数、
  不得与 `/s`/`+ib` 同用、is4 操作数必须是 `vx`/`xmm`、
  rm 操作数必须可访存。`InsnForm.is4` 的注释改为 VEX/XOP 通用，
  并写明三/四操作数的 W0/W1 位置。
- 数据：20 助记符 × 4 形式 = 80 行；
  打包族用 `$group`（6 组），
  标量族逐条写（ss 用 `m32`、sd 用 `m64`）。
  四操作数行在前，作为反汇编规范形式；三操作数行在后，仅汇编。
- 门控：`cpus.dat` 的 `[isa]` 新增 `fma4`，
  只加到 `bulldozer`/`piledriver`/`steamroller`/`excavator`；
  Zen 与 Intel 不加。`xref_access.dat`：四操作数 `- - r r`，三操作数 `- r r`。
- 编码/反汇编：复用既有 `is4` 逻辑；
  `rm_idx`/`is4_idx` 由 W 与操作数个数推导（四操作数 W0：
  rm=op2、is4=op3；三操作数 W0：rm=op1、is4=op2；
  W1 相反）。反汇编对三操作数源码输出四操作数文本（如
  `vfmaddps xmm0,xmm0,xmm1,xmm2`），字节可往返。
- 测试：`test_lang_asm` 14285→**14323**；
  `test_lang_disasm` 11073→**11109**；矩阵 1835→**1910**（新增 `tc280-*` 11 条，
  全 `same`）；`unit_tests.py` **434** 条。
  生成表 1740→**1760** 助记符 / 3912→**3992** 形式；保留表 587→**567**。
- 验证：20 个助记符普查 `probe_one` 在 bits 16/32/64 全部 `same`；
  Release/Debug 全量 CTest 各 287/287；文档门禁见交接记录。

## 2026-12-03：APX REX2 立即数与 FP16/4FMAPS/AMX 补口（TC-276 / ADR-0201）

- 新增**第十三种编码种类** `kind=13`（`REX2.<opc>+io`），
  对应 `D5 00 <opc> <imm64>`：payload 恒 0（无寄存器、
  W=0），后跟 8 字节小端绝对地址，只存在于 64 位模式；
  `jmpabs` 是首条用户。生成器新增 `ENC_REX2_IMM_RE`，
  要求恰有一个 `imm` 操作数；编码器新增 `emit_rex2_imm_form()`；
  kind 13 与 kind 12 同口径只在长模式可选。
- 反汇编 `parse_rex2()` 识别 `payload==0 && opc==0xA1` 为 kind 13，
  `BUCKET_CLASSES` 由 5 扩到 6，kind 13 独占 class 5；
  `render_kind13()` 读 8 字节并输出 `jmpabs 0x…`。
  `D5 00` 的普通 REX2 字节只在操作码不是 `A1` 时保持原路径。
- 同批补 26 行 / 23 助记符：FP16 复数加法（`vfmaddcph/csh`、
  `vfcmaddcph/csh`，map6 `56/57`）、`vendscaleph/sh`（`0F3A 08/0A`）、
  4FMAPS（`v4fmaddps/ss`、`v4fnmaddps/ss`，
  `9A/AA/9B/AB`）、4VNNIW（`vp4dpwssd/s`，`52/53`）、
  AMX 转置/复数 10 条。4FMAPS/4VNNIW 内存恒 `m128`，
  disp8 元组 `.T16`；FP16 复数打包形式带 `ER`（`!lig && l != 2` 拒绝 128/256 的舍入）；
  AMX 复用 `B64` 与既有 map5/`NDS3` 规格。
- 能力键新增 `avx5124fmaps`、`avx5124vnniw`（父级 `avx512f`），
  104→**106** 键；只追加在 `[isa]` 末尾。`xref_access.dat` 补 16 条。
- 已知偏离：NASM 3.02 对 16 位广播（`m16bcst`）
  误用 4 字节 disp8 刻度（BUG-040），
  本仓按 SDM 的 Tuple1 Scalar 用 N=2；
  矩阵以 `tc276-vfcmaddcph-bcst-disp` 的 `diff` 标签锁定。
- 测试：`test_lang_asm` **14395**、`test_lang_disasm` 11109→**11115**；
  矩阵 2010→**2040**（`tc276-*` 30 条，29 条 NASM 通过、
  28 `same`、1 `diff`、1 `nasm_err`）；`unit_tests.py` 439→**443**。
  生成表 1815→**1838** 助记符 / 4081→**4107** 形式；
  保留表 512→**489**。Release/Debug 全量 CTest 各 287/287。

## 2026-12-03：系统/虚拟化/厂商扩展的范围决策（TC-277 / ADR-0202）

- 支持 21 个助记符 / 22 行，全部复用 `FIXED`/`SSE`：Intel `serialize`、
  `invpcid r32/r64`、`wbnoinvd`；
  AMD SVM `vmrun/vmmcall/vmload/vmsave/stgi/clgi/skinit/invlpga/vmgexit`；
  SGX `encls/enclu/enclv`；SEV `rmpadjust/pvalidate`；
  AMD 其它 `clzero/rdpru/mwaitx/monitorx`。
- `skinit` 用 `FIXED.m64`；
  `invlpga` 不加 `m64`（NASM 的无操作数形式在 32 位也可编）。
  `vmgexit` 只收 `F2 0F01C1`；`F3` 变体未支持。
- `invpcid` 两行同编码，`r64` 在前：
  64 位反汇编优先渲染 `rax`，
  32 位因 `r64` 不可用回落到 `r32`。
  64 位下接受 `invpcid eax` 是有意放宽（NASM 标 `NOLONG`）。
- 非目标：MPX、RTM/HLE、Cyrix EMMI/SMM、VIA PadLock、287/LOADALL、
  AMD LWP、Intel FRED/UINTR/MSRLIST/TSXLDTRK/HRESET/PCONFIG/PBNDKB/
  WRMSRNS、TXT `getsec`、SMM `rsm`、`pcommit`、
  `udb/udw`。维持 `AS121`，写入 `charter.md` §3。
  Key Locker 宽形式已由 TC-216 / ADR-0158 实现，ADR-0207 将其移出本清单。
- 能力键新增 `invpcid`、`serialize`、`wbnoinvd`、`svm`、`sgx`、
  `sev`（父 `svm`）、`clzero`、`monitorx`、`rdpru`，106→**115**。
- 验证：生成表 1838→**1859** 助记符 / 4107→**4129** 形式；
  保留表 489→**470**；矩阵 2040→**2071**（`tc277-*` 31 条：
  22 `same`、1 `diff`、8 `gap`）；Python 443→**445**；
  普查 `--only-missing` 492→**473**（383 same / 83 reject /
  1 diff / 6 no_accept）。Release/Debug 全量 CTest 各 287/287。

## 2026-12-10：`push imm` 的显式操作数尺寸（TC-302 / ADR-0214）

- 背景：`iz` 的宽度只取模式默认，NASM 方言的 `word`/`dword`/`qword` 被当成字段宽度过滤，
  导致 `bits 16` 的 `push dword`、
  `bits 32/64` 的 `push word` 漏 `0x66`，
  `push word 0x1234` 误报 `AS105`；
  `push qword`（16/32 位）与 `push dword`（64 位）被静默接受。
- 数据：两条 `push imm` 行加 `STK`（`GPR.R2OK.STK.NONE`），
  形式数与助记符数不变（1870 / 4240）；
  生成器 `ENC_GPR_RE` 与旗标白名单认 `STK`，
  `InsnForm` 增加 `stk` 字段（仅在为真时写入初始化器）。
- 语义：`STK` 表示立即数的宽度声明是**操作数尺寸**——word→2、
  dword→4、qword→8（字段仍 imm32、
  无 REX.W）、byte→只走 `6A`。发射端按声明设 `width`，
  `iz` 的字段宽与 `ibs` 的值域目标宽度随之下调；
  未写声明时保持既有的模式默认（ADR-0025 D3）。
- 模式边界：qword 在 16/32 位报 `AS185`；
  长模式没有 32 位栈操作数，`push dword` 报新增的 `AS281`。
  不复制 NASM 按值域摇摆的行为（BUG-055）。
- 留白：
  反汇编仍不渲染 `push imm` 的操作数尺寸（tatum 语法没有对应写法），
  往返缺口继续由 ADR-0181 D6 承载。
- 验证：`test_lang_asm` **14615** 项通过；
  矩阵新增 `tc302-*` 25 条（22 条 NASM 通过、19 `same`、3 `gap`、
  3 `nasm_err`）；`check_insn_tables.py`、
  `gen_diag_codes.py --check` 通过；Debug/Release 全量 CTest 各 287/287。
